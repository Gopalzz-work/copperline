#include "fab.h"
#include "text.h"
#include <math.h>

enum {
    /* A stack-up of KiCad has the sum of its layers, for example 1.6003 mm. */
    THICKNESS_STEP_NM = 10000,
    /* The time of one complete comparison of two holes, in steps of a search. */
    PAIR_STEPS = 64,
    /* The time of one finding. */
    FINDING_STEPS = 1024,
    /* The measured points of a line in an area. */
    EDGE_PARTS = 32,
    /* KiCad draws an arc of an area again when it changes the area. */
    EDGE_STEP_NM = 6000,
    /* The coordinates and the middle of an arc in a file are rounded. */
    CIRCLE_STEP_NM = 10
};

void cp_fab_count(CpFabWork *work, CpFabCheckId check, size_t count)
{
    work->results.checks[check].run = true;
    work->results.checks[check].examined += count;
}

const char *cp_fab_net_name(const CpFabWork *work, uint32_t object)
{
    if (object >= work->store.object_count) {
        return "";
    }
    uint32_t net = work->store.objects[object].net;
    return net == 0U ? "no net" : &work->store.names[net];
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static void report(CpFabWork *work, const CpFabMeasure *measure, CpFabCode code, int32_t limit)
{
    CpFabFinding finding;
    cp_fab_finding_init(&finding, measure->check, code);
    cp_fab_text(finding.object, measure->object);
    cp_fab_text(finding.other, measure->other);
    cp_fab_place(&finding, measure->at);
    finding.has_values = true;
    finding.measured = measure->value;
    finding.limit = limit;
    cp_fab_fail(&work->results, &finding);
    (void)cp_gerber_step(&work->grid, FINDING_STEPS);
}

static bool offered(const CpFabLimit *limit, int32_t value)
{
    bool found = (bool)(limit->value_count == 0U);
    for (size_t i = 0U; i < limit->value_count; ++i) {
        int64_t difference = (int64_t)limit->values[i] - value;
        found = (bool)(found || (difference <= (int64_t)THICKNESS_STEP_NM
                                 && difference >= -(int64_t)THICKNESS_STEP_NM));
    }
    return found;
}

static void keep_least(CpFabCheckResult *result, int32_t value)
{
    if (!result->has_least || value < result->least) {
        result->has_least = true;
        result->least = value;
    }
}

void cp_fab_judge(CpFabWork *work, const CpFabMeasure *measure)
{
    CpFabCheckResult *result = &work->results.checks[measure->check];
    const CpFabLimit *limit = cp_fab_check_limit(&work->profile, measure->check);
    int64_t value = (int64_t)measure->value + CP_FAB_MEASURE_NM;
    result->run = true;
    keep_least(result, measure->value);
    if (limit == NULL) {
        cp_fab_block(&work->results, measure->check, CP_FAB_MISSING_LIMIT,
                     cp_fab_check_name(measure->check));
        return;
    }
    if (limit->min.given && value < limit->min.value) {
        report(work, measure, CP_FAB_BELOW_LIMIT, limit->min.value);
    } else if (limit->max.given
               && (int64_t)measure->value - CP_FAB_MEASURE_NM > limit->max.value) {
        report(work, measure, CP_FAB_ABOVE_LIMIT, limit->max.value);
    } else if (!offered(limit, measure->value)) {
        report(work, measure, CP_FAB_NOT_OFFERED, limit->values[0]);
    } else if (limit->recommended.given && value < limit->recommended.value) {
        result->advised++;
    }
}

void cp_fab_judge_tolerance(CpFabWork *work, const CpFabMeasure *measure)
{
    CpFabMeasure worst = *measure;
    const CpFabLimit *size = cp_fab_check_limit(&work->profile, measure->check);
    const CpFabLimit *position = cp_fab_profile_limit(&work->profile, CP_FAB_HOLE_POSITION);
    cp_fab_count(work, measure->check, 1U);
    if (size == NULL || position == NULL) {
        cp_fab_block(&work->results, measure->check, CP_FAB_MISSING_LIMIT,
                     size == NULL ? cp_fab_check_name(measure->check)
                         : "hole_position_tolerance");
        return;
    }
    /* No copper is near enough for the largest tolerance. */
    if (measure->value >= (int32_t)CP_GERBER_MAX_NM) {
        return;
    }
    /* The largest hole at the end of its position tolerance. */
    int64_t least = (int64_t)measure->value - size->plus.value / 2 - position->max.value;
    worst.value = least < -(int64_t)CP_GERBER_MAX_NM ? -(int32_t)CP_GERBER_MAX_NM : (int32_t)least;
    keep_least(&work->results.checks[measure->check], worst.value);
    if ((int64_t)worst.value + CP_FAB_MEASURE_NM < 0) {
        report(work, &worst, CP_FAB_BELOW_LIMIT, 0);
    }
}

int32_t cp_fab_reach(const CpFabWork *work, CpFabCheckId first, CpFabCheckId last)
{
    int32_t reach = 0;
    for (size_t i = (size_t)first; i <= (size_t)last; ++i) {
        const CpFabLimit *limit = cp_fab_check_limit(&work->profile, (CpFabCheckId)i);
        if (limit != NULL) {
            reach = limit->min.value > reach ? limit->min.value : reach;
            reach = limit->recommended.value > reach ? limit->recommended.value : reach;
        }
    }
    const CpFabLimit *size = cp_fab_check_limit(&work->profile, CP_FAB_NPTH_HOLE_TOLERANCE);
    const CpFabLimit *position = cp_fab_profile_limit(&work->profile, CP_FAB_HOLE_POSITION);
    bool holes = (bool)(first <= CP_FAB_NPTH_HOLE_CLEARANCE && last >= CP_FAB_NPTH_HOLE_CLEARANCE);
    if (holes && size != NULL && position != NULL) {
        int32_t worst = size->plus.value / 2 + position->max.value;
        reach = worst > reach ? worst : reach;
    }
    return reach;
}

static bool same_point(CpGerberPoint left, CpGerberPoint right)
{
    return (bool)(left.x == right.x && left.y == right.y);
}

/* The first line of the closed line that ends directly before an area, or the area
 * if there is no such line. */
static size_t closed_line(const CpGerberStore *store, const CpFabLayer *layer, size_t area)
{
    size_t first = area;
    if (area == layer->first) {
        return area;
    }
    const CpGerberObject *last = &store->objects[area - 1U];
    for (size_t i = area; i > layer->first; --i) {
        const CpGerberObject *line = &store->objects[i - 1U];
        bool next = (bool)(i == area || same_point(line->b, store->objects[i].a));
        bool drawn = (bool)(line->kind == CP_GERBER_LINE || line->kind == CP_GERBER_ARC);
        if (!drawn || !next || line->width != last->width) {
            break;
        }
        first = same_point(line->a, last->b) ? i - 1U : first;
    }
    return first;
}

/* The areas of one drawing, and the side that is probably the next one. */
typedef struct {
    uint32_t first;
    uint32_t end;
    uint32_t object;
    uint32_t next;
} Area;

/* The line is one side of this area. */
static bool is_side(CpFabWork *work, const CpGerberPoint line[2], Area *area, uint32_t object)
{
    const CpGerberShape *shape = &work->store.shapes[work->store.objects[object].shape];
    const CpGerberPoint *points = &work->store.points[shape->first];
    uint32_t start = object == area->object ? area->next : 0U;
    for (uint32_t i = 0U; i < shape->count; ++i) {
        uint32_t side = (start + i) % shape->count;
        CpGerberPoint a = points[side];
        CpGerberPoint b = points[(side + 1U) % shape->count];
        if (!cp_gerber_step(&work->grid, 1U)) {
            return false;
        }
        if ((same_point(a, line[0]) && same_point(b, line[1]))
            || (same_point(b, line[0]) && same_point(a, line[1]))) {
            area->object = object;
            area->next = side + 1U;
            return true;
        }
    }
    return false;
}

static bool has_point(CpFabWork *work, CpGerberPoint at, const Area *area)
{
    CpGerberProbe probe = {at, at, 0};
    bool found = false;
    for (uint32_t i = area->first; i < area->end && !found; ++i) {
        found = (bool)(cp_gerber_probe_ring(&work->grid, &probe, i) >= -(double)EDGE_STEP_NM);
    }
    return found;
}

/* The line is a side of one area, or it is inside of them. When a drawing crosses
 * or touches itself, KiCad writes one or more areas without some of its sides. */
static bool line_in_area(CpFabWork *work, const CpGerberPoint line[2], Area *area)
{
    if (is_side(work, line, area, area->object)) {
        return true;
    }
    for (uint32_t i = area->first; i < area->end; ++i) {
        if (i != area->object && is_side(work, line, area, i)) {
            return true;
        }
    }
    bool inside = true;
    for (int i = 0; i <= (int)EDGE_PARTS && inside; ++i) {
        double part = (double)i / (double)EDGE_PARTS;
        CpGerberPoint at = {
            cp_fab_nm((double)line[0].x + part * ((double)line[1].x - (double)line[0].x)),
            cp_fab_nm((double)line[0].y + part * ((double)line[1].y - (double)line[0].y))};
        inside = has_point(work, at, area);
    }
    return inside;
}

/* The same for each part of a line or an arc. */
static bool in_area(CpFabWork *work, const CpGerberObject *object, Area *area)
{
    const CpGerberShape *shape = &work->store.shapes[object->shape];
    const CpGerberPoint *points = &work->store.points[shape->first];
    bool inside = (bool)(object->net == work->store.objects[area->first].net
                         && object->shapes == 1U && !shape->area && shape->count > 0U);
    for (uint32_t i = 0U; inside && (i == 0U || i + 1U < shape->count); ++i) {
        const CpGerberPoint line[2] = {points[i], points[shape->count > 1U ? i + 1U : i]};
        inside = line_in_area(work, line, area);
    }
    return inside;
}

/* An area with the net of the drawing. */
static bool is_area(const CpGerberObject *object, uint32_t net)
{
    return (bool)(object->kind == CP_GERBER_REGION && object->shapes == 1U && object->net == net);
}

/* KiCad writes the sides of a filled drawing as thin lines and arcs, and then its
 * areas. Such a line is a part of the area and has no width of its own. */
void cp_fab_find_edges(CpFabWork *work, const CpFabLayer *layer)
{
    const CpGerberStore *store = &work->store;
    for (size_t i = layer->first; i < layer->end; ++i) {
        work->matched[i] = false;
    }
    size_t i = layer->first;
    while (i < layer->end) {
        uint32_t net = store->objects[i].net;
        size_t end = i;
        while (end < layer->end && is_area(&store->objects[end], net)) {
            end++;
        }
        Area area = {(uint32_t)i, (uint32_t)end, (uint32_t)i, 0U};
        for (size_t k = end > i ? closed_line(store, layer, i) : i; k < i; ++k) {
            work->matched[k] = in_area(work, &store->objects[k], &area);
        }
        i = end > i ? end : i + 1U;
    }
}

/* The two objects are the two halves of one circle without a hole. */
static bool is_disc(const CpGerberStore *store, const CpGerberObject *left, const CpGerberObject *right)
{
    const CpGerberObject *halves[2] = {left, right};
    double side[2] = {0.0, 0.0};
    double x = ((double)left->a.x + (double)left->b.x) / 2.0;
    double y = ((double)left->a.y + (double)left->b.y) / 2.0;
    double across = (double)left->b.x - (double)left->a.x;
    double down = (double)left->b.y - (double)left->a.y;
    double radius = hypot(across, down) / 2.0;
    bool disc = (bool)(left->kind == CP_GERBER_ARC && right->kind == CP_GERBER_ARC
                       && same_point(left->a, right->b) && same_point(left->b, right->a)
                       && left->width == right->width && left->net == right->net
                       && left->shapes == 1U && right->shapes == 1U
                       && radius <= (double)left->width / 2.0 + (double)CIRCLE_STEP_NM);
    for (size_t i = 0U; i < 2U && disc; ++i) {
        const CpGerberShape *shape = &store->shapes[halves[i]->shape];
        for (uint32_t k = 0U; k < shape->count && disc; ++k) {
            CpGerberPoint at = store->points[shape->first + k];
            double dx = (double)at.x - x;
            double dy = (double)at.y - y;
            double off = across * dy - down * dx;
            disc = (bool)(fabs(hypot(dx, dy) - radius) <= (double)CIRCLE_STEP_NM);
            side[i] = fabs(off) > fabs(side[i]) ? off : side[i];
        }
    }
    return (bool)(disc && ((side[0] < 0.0 && side[1] > 0.0) || (side[0] > 0.0 && side[1] < 0.0)));
}

/* KiCad writes a filled circle as two arcs. Their width is half of its diameter. */
int32_t cp_fab_line_width(const CpFabWork *work, const CpFabLayer *layer, size_t index)
{
    const CpGerberObject *object = &work->store.objects[index];
    bool disc = (bool)((index + 1U < layer->end && is_disc(&work->store, object, object + 1))
                       || (index > layer->first && is_disc(&work->store, object - 1, object)));
    double length = hypot((double)object->b.x - (double)object->a.x,
                          (double)object->b.y - (double)object->a.y);
    return disc ? cp_fab_nm((double)object->width + length) : object->width;
}

static void copper_sizes(CpFabWork *work, const CpFabLayer *layer)
{
    cp_fab_find_edges(work, layer);
    if (work->grid.incomplete) {
        cp_fab_block(&work->results, CP_FAB_TRACK_WIDTH, CP_FAB_LIMIT_REACHED, "track");
        cp_fab_block(&work->results, CP_FAB_VIA_DIAMETER, CP_FAB_LIMIT_REACHED, "via");
        return;
    }
    for (size_t i = layer->first; i < layer->end; ++i) {
        const CpGerberObject *object = &work->store.objects[i];
        bool pad = (bool)(object->kind == CP_GERBER_FLASH
                          && object->function == CP_GERBER_FUNCTION_VIA_PAD);
        bool line = (bool)(object->kind == CP_GERBER_LINE || object->kind == CP_GERBER_ARC);
        if (pad || (line && !work->matched[i])) {
            CpFabMeasure measure = {pad ? CP_FAB_VIA_DIAMETER : CP_FAB_TRACK_WIDTH,
                                    pad ? object->width : cp_fab_line_width(work, layer, i), object->a, cp_fab_net_name(work, (uint32_t)i),
                                    work->files.files[layer->file].name};
            cp_fab_count(work, measure.check, 1U);
            cp_fab_judge(work, &measure);
        }
    }
}

static CpFabCheckId hole_check(const CpDrillHole *hole)
{
    bool slot = (bool)(hole->a.x != hole->b.x || hole->a.y != hole->b.y);
    if (hole->plated) {
        return slot ? CP_FAB_SLOT_WIDTH : CP_FAB_HOLE_SIZE;
    }
    return slot ? CP_FAB_NPTH_SLOT_WIDTH : CP_FAB_NPTH_HOLE_SIZE;
}

static void run_checks(CpFabWork *work, CpFabCheckId first, CpFabCheckId last)
{
    for (size_t i = (size_t)first; i <= (size_t)last; ++i) {
        cp_fab_count(work, (CpFabCheckId)i, 0U);
    }
}

void cp_fab_check_sizes(CpFabWork *work)
{
    run_checks(work, CP_FAB_HOLE_SIZE, CP_FAB_NPTH_SLOT_WIDTH);
    for (size_t i = 0U; i < work->drills.count; ++i) {
        const CpDrillHole *hole = &work->drills.holes[i];
        CpFabMeasure measure = {hole_check(hole), hole->diameter, cp_fab_hole_middle(hole),
                                hole->via ? "via" : "hole", work->files.files[hole->file].name};
        cp_fab_count(work, measure.check, 1U);
        cp_fab_judge(work, &measure);
    }
    if (!work->drills_ready) {
        for (size_t i = (size_t)CP_FAB_HOLE_SIZE; i <= (size_t)CP_FAB_NPTH_SLOT_WIDTH; ++i) {
            cp_fab_block(&work->results, (CpFabCheckId)i, CP_FAB_BLOCKED_BY_FILE, "drill");
        }
    }
    cp_fab_count(work, CP_FAB_TRACK_WIDTH, 0U);
    cp_fab_count(work, CP_FAB_VIA_DIAMETER, 0U);
    for (size_t i = 0U; i < work->layer_count; ++i) {
        copper_sizes(work, &work->layers[i]);
    }
    /* A file can have vias but not say which pads they have. */
    for (size_t i = 0U; i < work->drills.count; ++i) {
        if (work->drills.holes[i].via && work->results.checks[CP_FAB_VIA_DIAMETER].examined == 0U) {
            cp_fab_block(&work->results, CP_FAB_VIA_DIAMETER, CP_FAB_NOTHING_EXAMINED, "via pads");
        }
    }
    if (work->thickness > 0) {
        CpFabMeasure measure = {CP_FAB_BOARD_THICKNESS, work->thickness, {0, 0}, "board", ""};
        cp_fab_count(work, CP_FAB_BOARD_THICKNESS, 1U);
        cp_fab_judge(work, &measure);
    } else {
        cp_fab_block(&work->results, CP_FAB_BOARD_THICKNESS, CP_FAB_BLOCKED_BY_FILE, "gerber_job");
    }
}

/* The largest distance from the middle of a hole to its edge. */
static int32_t hole_reach(const CpFabWork *work)
{
    double largest = 0.0;
    for (size_t i = 0U; i < work->drills.count; ++i) {
        const CpDrillHole *hole = &work->drills.holes[i];
        double length = hypot((double)hole->a.x - (double)hole->b.x,
                              (double)hole->a.y - (double)hole->b.y);
        largest = fmax(largest, (length + (double)hole->diameter) / 2.0);
    }
    return (int32_t)ceil(fmin(largest, (double)CP_GERBER_MAX_NM));
}

static void hole_pair(CpFabWork *work, const CpDrillHole *left, const CpDrillHole *right)
{
    CpGerberProbe a = cp_fab_hole_probe(left);
    CpGerberProbe b = cp_fab_hole_probe(right);
    CpFabCheckId check = left->via || right->via ? CP_FAB_VIA_HOLE_TO_HOLE : CP_FAB_HOLE_TO_HOLE;
    double gap = cp_gerber_probe_distance(&a, &b);
    if (left->to <= right->from || right->to <= left->from
        || gap > (double)cp_fab_reach(work, check, check)) {
        return;
    }
    CpFabMeasure measure = {check, (int32_t)floor(gap), cp_fab_hole_middle(left),
                            left->via ? "via" : "hole", right->via ? "via" : "hole"};
    cp_fab_judge(work, &measure);
}

/* The holes are in the order of x, so stop at the first one that is too far. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static void hole_pairs(CpFabWork *work, size_t index, int64_t window)
{
    const CpDrillHole *hole = &work->drills.holes[work->hole_order[index]];
    CpGerberPoint at = cp_fab_hole_middle(hole);
    for (size_t i = index + 1U; i < work->drills.count; ++i) {
        const CpDrillHole *other = &work->drills.holes[work->hole_order[i]];
        CpGerberPoint to = cp_fab_hole_middle(other);
        int64_t y = (int64_t)to.y - at.y;
        bool near = (bool)(y <= window && y >= -window);
        if ((int64_t)to.x - at.x > window
            || !cp_gerber_step(&work->grid, near ? (uint64_t)PAIR_STEPS : 1U)) {
            return;
        }
        if (near) {
            hole_pair(work, hole, other);
        }
    }
}

void cp_fab_check_hole_pairs(CpFabWork *work)
{
    int64_t window = 2LL * hole_reach(work)
        + cp_fab_reach(work, CP_FAB_HOLE_TO_HOLE, CP_FAB_VIA_HOLE_TO_HOLE);
    size_t vias = 0U;
    for (size_t i = 0U; i < work->drills.count; ++i) {
        vias += work->drills.holes[work->hole_order[i]].via ? 1U : 0U;
        hole_pairs(work, i, window);
    }
    size_t holes = work->drills.count - vias;
    cp_fab_check_search(work);
    bool one = (bool)(work->drills.count < 2U);
    cp_fab_count(work, CP_FAB_VIA_HOLE_TO_HOLE, one ? 0U : vias);
    cp_fab_count(work, CP_FAB_HOLE_TO_HOLE, holes < 2U ? 0U : holes);
    for (size_t i = (size_t)CP_FAB_HOLE_TO_HOLE; i <= (size_t)CP_FAB_VIA_HOLE_TO_HOLE; ++i) {
        CpFabCheckId check = (CpFabCheckId)i;
        if (!work->drills_ready) {
            cp_fab_block(&work->results, check, CP_FAB_BLOCKED_BY_FILE, "drill");
        } else if (work->results.checks[check].examined > 0U
                   && cp_fab_check_limit(&work->profile, check) == NULL) {
            cp_fab_block(&work->results, check, CP_FAB_MISSING_LIMIT, cp_fab_check_name(check));
        }
    }
}
