#include "fab.h"
#include <math.h>

/* The gaps in one layer are collected for each object first. So the report has
 * one finding for two objects, also if they are near each other at many
 * places. */
static void clear_near(CpFabWork *work, const CpFabLayer *layer)
{
    for (size_t i = layer->first; i < layer->end; ++i) {
        work->near_gap[i] = INT32_MAX;
        work->near_object[i] = CP_GERBER_NO_OBJECT;
    }
}

static int32_t whole(double gap)
{
    return (int32_t)floor(fmax(fmin(gap, (double)CP_GERBER_MAX_NM), -(double)CP_GERBER_MAX_NM));
}

static void keep_near(CpFabWork *work, uint32_t object, uint32_t other, int32_t gap, // NOLINT(bugprone-easily-swappable-parameters)
                      CpGerberPoint at)
{
    if (gap < work->near_gap[object]) {
        work->near_gap[object] = gap;
        work->near_object[object] = other;
        work->near_point[object] = at;
    }
}

/* Report the collected gaps. Two objects that are the nearest of each other
 * are one finding. */
static void judge_near(CpFabWork *work, const CpFabLayer *layer, CpFabCheckId check)
{
    for (size_t i = layer->first; i < layer->end; ++i) {
        uint32_t other = work->near_object[i];
        if (work->near_gap[i] == INT32_MAX) {
            continue;
        }
        bool inside = (bool)(other >= layer->first && other < layer->end);
        if (inside && other < i && work->near_object[other] == (uint32_t)i) {
            continue;
        }
        CpFabMeasure measure = {check, work->near_gap[i], work->near_point[i],
                                check == CP_FAB_SILK_CLEARANCE ? "legend"
                                    : cp_fab_net_name(work, (uint32_t)i),
                                inside ? cp_fab_net_name(work, other)
                                    : work->files.files[layer->file].name};
        cp_fab_judge(work, &measure);
    }
}

static void layer_clearance(CpFabWork *work, const CpFabLayer *layer)
{
    int32_t reach = cp_fab_reach(work, CP_FAB_CLEARANCE, CP_FAB_CLEARANCE);
    CpGerberPairs pairs;
    clear_near(work, layer);
    cp_gerber_pairs_start(&pairs);
    while (cp_gerber_pairs_next(&work->grid, &pairs)) {
        uint32_t left = work->store.shapes[work->store.owners[pairs.a]].object;
        uint32_t right = work->store.shapes[work->store.owners[pairs.b]].object;
        bool doubt = cp_fab_doubtful_pin(work, left, right);
        if (!doubt && cp_fab_one_net(work, left, right)) {
            continue;
        }
        int32_t gap = whole(cp_gerber_pair_gap(&work->grid, &pairs));
        if (gap > reach) {
            continue;
        }
        if (doubt) {
            cp_fab_block(&work->results, CP_FAB_CLEARANCE, CP_FAB_MISSING_INPUT, cp_fab_pin_input(work));
            continue;
        }
        keep_near(work, left, right, gap, work->store.points[pairs.a]);
        keep_near(work, right, left, gap, work->store.points[pairs.a]);
    }
    judge_near(work, layer, CP_FAB_CLEARANCE);
}

static CpFabCheckId clearance_check(const CpFabWork *work, const CpDrillHole *hole, size_t layer)
{
    bool outer = (bool)(layer == 0U || layer + 1U == work->layer_count);
    if (!hole->plated) {
        return CP_FAB_NPTH_HOLE_CLEARANCE;
    }
    if (outer) {
        return hole->via ? CP_FAB_VIA_HOLE_CLEARANCE : CP_FAB_HOLE_CLEARANCE;
    }
    return hole->via ? CP_FAB_INNER_VIA_HOLE_CLEARANCE : CP_FAB_INNER_HOLE_CLEARANCE;
}

/* What the copper of one layer is for one hole. */
typedef struct {
    double ring;
    double gap;
    uint32_t nearest;
    bool pad;
    /* Nothing says if near copper is a pad of the same part. */
    bool doubt;
} Around;

/* The pad of a hole is the copper that it is connected to. For a hole without
 * plating it is a pad around the hole that has no net. */
static Around look_around(CpFabWork *work, const CpGerberProbe *probe, uint32_t own)
{
    Around around = {-(double)CP_GERBER_MAX_NM, (double)CP_GERBER_MAX_NM,
                     CP_GERBER_NO_OBJECT, false, false};
    for (size_t i = 0U; i < work->hits.count; ++i) {
        uint32_t object = work->hits.objects[i];
        double gap = cp_gerber_probe_gap(&work->grid, probe, object);
        double ring = cp_gerber_probe_ring(&work->grid, probe, object);
        bool bare = (bool)(work->store.objects[object].kind == CP_GERBER_FLASH
                           && work->store.objects[object].net == 0U);
        bool mine = own == CP_GERBER_NO_OBJECT ? (bool)(bare && ring >= 0.0)
            : cp_fab_one_net(work, object, own);
        if (own != CP_GERBER_NO_OBJECT && cp_fab_doubtful_pin(work, object, own)) {
            around.doubt = true;
        } else if (mine && gap <= (double)CP_GERBER_TOUCH_NM) {
            around.pad = true;
            around.ring = fmax(around.ring, ring);
        } else if (!mine && gap < around.gap) {
            around.gap = gap;
            around.nearest = object;
        }
    }
    return around;
}

static void judge_ring(CpFabWork *work, const CpDrillHole *hole, const Around *around,
                       const CpFabLayer *layer, uint32_t own)
{
    CpFabMeasure measure = {hole->via ? CP_FAB_VIA_ANNULAR_WIDTH : CP_FAB_ANNULAR_WIDTH,
                            whole(around->ring), cp_fab_hole_middle(hole),
                            cp_fab_net_name(work, own), work->files.files[layer->file].name};
    cp_fab_count(work, measure.check, 1U);
    cp_fab_judge(work, &measure);
    if (!hole->via) {
        measure.check = CP_FAB_PLATED_HOLE_TOLERANCE;
        cp_fab_judge_tolerance(work, &measure);
    }
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static void layer_hole(CpFabWork *work, size_t index, size_t layer, int32_t reach)
{
    const CpDrillHole *hole = &work->drills.holes[index];
    uint32_t own = hole->plated ? work->hole_objects[index] : CP_GERBER_NO_OBJECT;
    CpGerberProbe probe = cp_fab_hole_probe(hole);
    cp_gerber_find(&work->grid, &probe, reach, &work->hits);
    Around around = look_around(work, &probe, own);
    if (work->grid.incomplete) {
        return;
    }
    CpFabMeasure measure = {clearance_check(work, hole, layer), whole(around.gap),
                            cp_fab_hole_middle(hole),
                            hole->plated ? cp_fab_net_name(work, own) : "hole without plating",
                            cp_fab_net_name(work, around.nearest)};
    cp_fab_count(work, measure.check, 1U);
    if (around.doubt) {
        cp_fab_block(&work->results, measure.check, CP_FAB_MISSING_INPUT, cp_fab_pin_input(work));
    }
    if (around.nearest != CP_GERBER_NO_OBJECT) {
        cp_fab_judge(work, &measure);
    } else if (cp_fab_check_limit(&work->profile, measure.check) == NULL) {
        cp_fab_block(&work->results, measure.check, CP_FAB_MISSING_LIMIT,
                     cp_fab_check_name(measure.check));
    }
    if (!hole->plated) {
        measure.check = CP_FAB_NPTH_HOLE_TOLERANCE;
        cp_fab_judge_tolerance(work, &measure);
    } else if (around.pad) {
        judge_ring(work, hole, &around, &work->layers[layer], own);
    }
}

static void edge_near(CpFabWork *work, const CpGerberProbe *probe, int32_t reach)
{
    cp_gerber_find(&work->grid, probe, reach, &work->hits);
    for (size_t i = 0U; i < work->hits.count; ++i) {
        uint32_t hit = work->hits.objects[i];
        double gap = cp_gerber_probe_gap(&work->grid, probe, hit);
        keep_near(work, hit, CP_GERBER_NO_OBJECT, whole(gap), probe->a);
    }
}

/* The outline as probes: one for each straight part. */
static void layer_edge(CpFabWork *work, const CpFabLayer *layer)
{
    int32_t reach = cp_fab_reach(work, CP_FAB_EDGE_CLEARANCE, CP_FAB_EDGE_CLEARANCE);
    clear_near(work, layer);
    for (size_t i = work->outline.first; i < work->outline.end; ++i) {
        const CpGerberObject *object = &work->store.objects[i];
        const CpGerberShape *shape = &work->store.shapes[object->shape];
        for (uint32_t k = 0U; object->shapes > 0U && k + 1U < shape->count; ++k) {
            CpGerberProbe probe = {work->store.points[shape->first + k],
                                   work->store.points[shape->first + k + 1U], 0};
            edge_near(work, &probe, reach);
        }
    }
    judge_near(work, layer, CP_FAB_EDGE_CLEARANCE);
}

static bool to_the_right(CpGerberPoint at, CpGerberPoint a, CpGerberPoint b)
{
    if ((a.y > at.y) == (b.y > at.y)) {
        return false;
    }
    double x = (double)a.x + ((double)at.y - (double)a.y)
        * ((double)b.x - (double)a.x) / ((double)b.y - (double)a.y);
    return (bool)((double)at.x < x);
}

/* Count the edges of the outline to the right of a point. */
static bool outside(CpFabWork *work, CpGerberPoint at)
{
    bool inside = false;
    if (!cp_gerber_step(&work->grid, work->outline.end - work->outline.first)) {
        return false;
    }
    for (size_t i = work->outline.first; i < work->outline.end; ++i) {
        const CpGerberObject *object = &work->store.objects[i];
        const CpGerberShape *shape = &work->store.shapes[object->shape];
        uint32_t edges = object->shapes == 0U ? 0U : shape->count - 1U;
        if (at.y < shape->box.bottom || at.y > shape->box.top || at.x > shape->box.right) {
            continue;
        }
        if (!cp_gerber_step(&work->grid, edges)) {
            return false;
        }
        for (uint32_t k = 0U; k < edges; ++k) {
            CpGerberPoint a = work->store.points[shape->first + k];
            CpGerberPoint b = work->store.points[shape->first + k + 1U];
            inside = to_the_right(at, a, b) ? !inside : inside;
        }
    }
    return !inside;
}

static void layer_outside(CpFabWork *work, const CpFabLayer *layer)
{
    for (size_t i = layer->first; i < layer->end; ++i) {
        const CpGerberObject *object = &work->store.objects[i];
        if (object->shapes == 0U) {
            continue;
        }
        CpGerberPoint at = work->store.points[work->store.shapes[object->shape].first];
        if (outside(work, at)) {
            CpFabFinding finding;
            cp_fab_finding_init(&finding, CP_FAB_EDGE_CLEARANCE, CP_FAB_OUTSIDE_BOARD);
            cp_fab_text(finding.object, cp_fab_net_name(work, (uint32_t)i));
            cp_fab_text(finding.other, work->files.files[layer->file].name);
            cp_fab_place(&finding, at);
            cp_fab_fail(&work->results, &finding);
        }
    }
}

static void need_limit(CpFabWork *work, CpFabCheckId check)
{
    if (cp_fab_check_limit(&work->profile, check) == NULL) {
        cp_fab_block(&work->results, check, CP_FAB_MISSING_LIMIT, cp_fab_check_name(check));
    }
}

static void layer_spacing(CpFabWork *work, size_t index, int32_t reach)
{
    const CpFabLayer *layer = &work->layers[index];
    size_t objects = layer->end - layer->first;
    if (objects > 0U) {
        cp_fab_count(work, CP_FAB_CLEARANCE, objects);
        need_limit(work, CP_FAB_CLEARANCE);
        layer_clearance(work, layer);
    }
    for (size_t i = 0U; i < work->drills.count; ++i) {
        const CpDrillHole *hole = &work->drills.holes[i];
        if (index + 1U >= (size_t)hole->from && index < (size_t)hole->to) {
            layer_hole(work, i, index, reach);
        }
    }
    if (work->outline.complete && objects > 0U) {
        cp_fab_count(work, CP_FAB_EDGE_CLEARANCE, objects);
        need_limit(work, CP_FAB_EDGE_CLEARANCE);
        layer_edge(work, layer);
        if (work->outline_closed) {
            layer_outside(work, layer);
        }
    }
}

static void block_spacing(CpFabWork *work, size_t layer)
{
    for (size_t i = (size_t)CP_FAB_CLEARANCE; i < (size_t)CP_FAB_CHECK_COUNT; ++i) {
        cp_fab_block(&work->results, (CpFabCheckId)i, CP_FAB_LIMIT_REACHED,
                     work->files.files[work->layers[layer].file].name);
    }
}

/* Without one of the drill files, the holes in it are not examined. */
static void block_holes(CpFabWork *work)
{
    static const CpFabCheckId checks[] = {
        CP_FAB_ANNULAR_WIDTH, CP_FAB_VIA_ANNULAR_WIDTH, CP_FAB_HOLE_CLEARANCE,
        CP_FAB_VIA_HOLE_CLEARANCE, CP_FAB_NPTH_HOLE_CLEARANCE, CP_FAB_INNER_HOLE_CLEARANCE,
        CP_FAB_INNER_VIA_HOLE_CLEARANCE, CP_FAB_PLATED_HOLE_TOLERANCE,
        CP_FAB_NPTH_HOLE_TOLERANCE};
    for (size_t i = 0U; i < sizeof checks / sizeof checks[0]; ++i) {
        cp_fab_block(&work->results, checks[i], CP_FAB_BLOCKED_BY_FILE, "drill");
    }
}

void cp_fab_check_spacing(CpFabWork *work)
{
    int32_t reach = cp_fab_reach(work, CP_FAB_HOLE_CLEARANCE, CP_FAB_INNER_VIA_HOLE_CLEARANCE);
    int32_t npth = cp_fab_reach(work, CP_FAB_CLEARANCE, CP_FAB_EDGE_CLEARANCE);
    if (!work->copper_ready) {
        return;
    }
    for (size_t i = (size_t)CP_FAB_ANNULAR_WIDTH; i <= (size_t)CP_FAB_VIA_ANNULAR_WIDTH; ++i) {
        cp_fab_count(work, (CpFabCheckId)i, 0U);
    }
    for (size_t i = (size_t)CP_FAB_HOLE_CLEARANCE; i <= (size_t)CP_FAB_INNER_VIA_HOLE_CLEARANCE; ++i) {
        cp_fab_count(work, (CpFabCheckId)i, 0U);
    }
    cp_fab_count(work, CP_FAB_PLATED_HOLE_TOLERANCE, 0U);
    cp_fab_count(work, CP_FAB_NPTH_HOLE_TOLERANCE, 0U);
    if (!work->drills_ready) {
        block_holes(work);
    }
    for (size_t i = 0U; i < work->layer_count; ++i) {
        if (!cp_gerber_grid_build(&work->grid, &work->store, work->layers[i].first,
                                  work->layers[i].end, npth)) {
            block_spacing(work, i);
            return;
        }
        layer_spacing(work, i, reach);
    }
}

static bool in_layer(const CpFabLayer *layer, uint32_t object)
{
    return (bool)(object >= layer->first && object < layer->end);
}

/* A small legend in a large opening has no edge near it. */
static void legend_inside(CpFabWork *work, const CpFabLayer *mask, uint32_t object)
{
    CpGerberPoint at = work->store.points[
        work->store.shapes[work->store.objects[object].shape].first];
    CpGerberProbe probe = {at, at, 0};
    cp_gerber_find(&work->grid, &probe, 0, &work->hits);
    for (size_t i = 0U; i < work->hits.count; ++i) {
        uint32_t hit = work->hits.objects[i];
        if (in_layer(mask, hit)) {
            keep_near(work, object, hit, whole(cp_gerber_probe_gap(&work->grid, &probe, hit)), at);
        }
    }
}

/* A large legend over a small opening. */
static void opening_inside(CpFabWork *work, const CpFabLayer *silk, uint32_t object)
{
    CpGerberPoint at = work->store.points[
        work->store.shapes[work->store.objects[object].shape].first];
    CpGerberProbe probe = {at, at, 0};
    cp_gerber_find(&work->grid, &probe, 0, &work->hits);
    for (size_t i = 0U; i < work->hits.count; ++i) {
        uint32_t hit = work->hits.objects[i];
        if (in_layer(silk, hit)) {
            keep_near(work, hit, object, whole(cp_gerber_probe_gap(&work->grid, &probe, hit)), at);
        }
    }
}

/* The least gap between a legend and the openings of its mask. */
static void legend_openings(CpFabWork *work, const CpFabLayer *mask, const CpFabLayer *silk)
{
    int32_t reach = cp_fab_reach(work, CP_FAB_SILK_CLEARANCE, CP_FAB_SILK_CLEARANCE);
    CpGerberPairs pairs;
    if (!cp_gerber_grid_build(&work->grid, &work->store, mask->first, silk->end, reach)) {
        cp_fab_block(&work->results, CP_FAB_SILK_CLEARANCE, CP_FAB_LIMIT_REACHED, "");
        return;
    }
    clear_near(work, silk);
    cp_gerber_pairs_start(&pairs);
    while (cp_gerber_pairs_next(&work->grid, &pairs)) {
        uint32_t left = work->store.shapes[work->store.owners[pairs.a]].object;
        uint32_t right = work->store.shapes[work->store.owners[pairs.b]].object;
        bool order = in_layer(silk, left);
        if (in_layer(mask, left) == in_layer(mask, right)) {
            continue;
        }
        int32_t gap = whole(cp_gerber_pair_gap(&work->grid, &pairs));
        if (gap <= reach) {
            keep_near(work, order ? left : right, order ? right : left, gap,
                      work->store.points[order ? pairs.a : pairs.b]);
        }
    }
    for (size_t i = silk->first; i < silk->end; ++i) {
        if (work->store.objects[i].shapes > 0U) {
            legend_inside(work, mask, (uint32_t)i);
        }
    }
    for (size_t i = mask->first; i < mask->end; ++i) {
        if (work->store.objects[i].shapes > 0U) {
            opening_inside(work, silk, (uint32_t)i);
        }
    }
    judge_near(work, silk, CP_FAB_SILK_CLEARANCE);
}

static void legend_lines(CpFabWork *work, const CpFabLayer *silk)
{
    cp_fab_find_edges(work, silk);
    if (work->grid.incomplete) {
        cp_fab_block(&work->results, CP_FAB_SILK_LINE_WIDTH, CP_FAB_LIMIT_REACHED, "legend");
        return;
    }
    for (size_t i = silk->first; i < silk->end; ++i) {
        const CpGerberObject *object = &work->store.objects[i];
        bool line = (bool)(object->kind == CP_GERBER_LINE || object->kind == CP_GERBER_ARC);
        if (line && !work->matched[i]) {
            CpFabMeasure measure = {CP_FAB_SILK_LINE_WIDTH, cp_fab_line_width(work, silk, i),
                                    object->a, "line",
                                    work->files.files[silk->file].name};
            cp_fab_count(work, CP_FAB_SILK_LINE_WIDTH, 1U);
            cp_fab_judge(work, &measure);
        }
    }
}

void cp_fab_check_silk(CpFabWork *work)
{
    cp_fab_count(work, CP_FAB_SILK_LINE_WIDTH, 0U);
    cp_fab_count(work, CP_FAB_SILK_CLEARANCE, 0U);
    for (size_t i = 0U; i < 2U; ++i) {
        const CpFabLayer *mask = &work->masks[i];
        const CpFabLayer *silk = &work->silks[i];
        const char *name = i == 0U ? "silk_top" : "silk_bottom";
        if (!silk->complete) {
            cp_fab_block_layer(work, CP_FAB_SILK_LINE_WIDTH, silk, name);
            cp_fab_block_layer(work, CP_FAB_SILK_CLEARANCE, silk, name);
            continue;
        }
        legend_lines(work, silk);
        if (!mask->complete) {
            cp_fab_block_layer(work, CP_FAB_SILK_CLEARANCE, mask, i == 0U ? "mask_top" : "mask_bottom");
            continue;
        }
        if (silk->end > silk->first) {
            cp_fab_count(work, CP_FAB_SILK_CLEARANCE, silk->end - silk->first);
            need_limit(work, CP_FAB_SILK_CLEARANCE);
            legend_openings(work, mask, silk);
        }
    }
}
