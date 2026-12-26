#include <math.h>
#include "measure_sense_line.h"

/* Objects of other nets between two sense lines: CP_OBL_SENSE_PARTS_BETWEEN. The two lines and
 * the two short lines between their ends go around the area between them. */

enum {
    PAIRS = 16,
    NAMED = 4 /* Objects in the note. */
};

/* An object is between the lines if it is this deep in the area, in nanometres. Less is only an
 * effect of the rounding, for example at the pin between the two pins that measure. */
static const double INSIDE = 2000.0;
/* Two lines with a smaller sine of their angle have no clear crossing. */
static const double PARALLEL = 1e-6;

/* ---- The area ---------------------------------------------------------------------------- */

static uint32_t corner_count(const CpMeasureSense *sense)
{
    return sense->point_count[0] + sense->point_count[1];
}

/* Go along line 0 from the resistor to its pin, and along line 1 back. */
static CpMeasurePosition corner(const CpMeasureSense *sense, uint32_t i)
{
    const uint32_t at = i % corner_count(sense);
    return at < sense->point_count[0]
        ? sense->points[0][at] : sense->points[1][corner_count(sense) - 1U - at];
}

static double along(const CpMeasurePosition from, const CpMeasurePosition edge[2])
{
    const double x = edge[1].x - edge[0].x;
    const double y = edge[1].y - edge[0].y;
    const double square = x * x + y * y;
    const double part = square > 0.0
        ? ((from.x - edge[0].x) * x + (from.y - edge[0].y) * y) / square : 0.0;
    return fmax(0.0, fmin(1.0, part));
}

/* The point is in the area, and not directly at its edge. */
static bool is_inside(const CpMeasureSense *sense, CpMeasurePosition point)
{
    bool inside = false;
    double nearest = INFINITY;
    for (uint32_t i = 0U; i < corner_count(sense); ++i) {
        const CpMeasurePosition edge[2] = {corner(sense, i), corner(sense, i + 1U)};
        const double part = along(point, edge);
        const CpMeasurePosition foot = {edge[0].x + (edge[1].x - edge[0].x) * part,
                                        edge[0].y + (edge[1].y - edge[0].y) * part};
        nearest = fmin(nearest, cp_measure_position_distance(point, foot));
        if ((edge[0].y > point.y) != (edge[1].y > point.y)) {
            const double x = edge[0].x + (edge[1].x - edge[0].x) * (point.y - edge[0].y)
                / (edge[1].y - edge[0].y);
            inside = x > point.x ? (bool)!inside : inside;
        }
    }
    return (bool)(inside && nearest >= INSIDE);
}

static CpBoardBox area_box(const CpMeasureSense *sense)
{
    const CpBoardPoint first = cp_measure_position_point(corner(sense, 0U));
    CpBoardBox box = {first, first};
    for (uint32_t i = 1U; i < corner_count(sense); ++i) {
        const CpBoardPoint at = cp_measure_position_point(corner(sense, i));
        box.min.x = at.x < box.min.x ? at.x : box.min.x;
        box.min.y = at.y < box.min.y ? at.y : box.min.y;
        box.max.x = at.x > box.max.x ? at.x : box.max.x;
        box.max.y = at.y > box.max.y ? at.y : box.max.y;
    }
    return box;
}

/* ---- The objects ---------------------------------------------------------------------------- */

/* The layer of the nearest part of one line. */
static CpBoardLayer layer_near(const CpMeasure *m, uint32_t line, CpMeasurePosition point)
{
    double nearest = INFINITY;
    CpBoardLayer layer = CP_BOARD_NO_LAYER;
    for (uint32_t i = 0U; i < m->beside.piece_count; ++i) {
        const CpMeasureStretch *piece = &m->beside.pieces[i];
        const CpMeasurePosition foot =
            cp_measure_stretch_at(piece, cp_measure_stretch_nearest(piece, point));
        const double distance = cp_measure_position_distance(point, foot);
        if (piece->line == line && distance < nearest) {
            nearest = distance;
            layer = piece->layer;
        }
    }
    return layer;
}

/* One object on one layer. at gets a place between the lines. */
typedef struct {
    CpBoardBox box; /* Of the area between the lines. */
    CpBoardLayer layer;
    CpMeasurePosition at;
} Look;

/* The point is between the lines, and both lines are on this layer there. */
static bool is_between(const CpMeasure *m, Look *look, CpMeasurePosition point)
{
    if (point.x < (double)look->box.min.x || point.x > (double)look->box.max.x
        || point.y < (double)look->box.min.y || point.y > (double)look->box.max.y
        || !is_inside(&m->sense, point) || layer_near(m, 0U, point) != look->layer
        || layer_near(m, 1U, point) != look->layer) {
        return false;
    }
    look->at = point;
    return true;
}

/* Where the line of an object crosses an edge of the area, look a little before and behind this
 * place. */
static bool crosses(const CpMeasure *m, Look *look, const CpMeasurePosition line[2])
{
    const double x = line[1].x - line[0].x;
    const double y = line[1].y - line[0].y;
    const double length = hypot(x, y);
    for (uint32_t i = 0U; i < corner_count(&m->sense); ++i) {
        const CpMeasurePosition from = corner(&m->sense, i);
        const CpMeasurePosition to = corner(&m->sense, i + 1U);
        const double edge[2] = {to.x - from.x, to.y - from.y};
        const double sine = (x * edge[1] - y * edge[0]) / (length * hypot(edge[0], edge[1]));
        if (!(fabs(sine) > PARALLEL)) {
            continue;
        }
        const double cross = x * edge[1] - y * edge[0];
        const double part = ((from.x - line[0].x) * edge[1] - (from.y - line[0].y) * edge[0])
            / cross;
        const double other = ((from.x - line[0].x) * y - (from.y - line[0].y) * x) / cross;
        const double more = 2.0 * INSIDE / (fabs(sine) * length);
        const CpMeasurePosition before = {line[0].x + x * (part - more),
                                          line[0].y + y * (part - more)};
        const CpMeasurePosition behind = {line[0].x + x * (part + more),
                                          line[0].y + y * (part + more)};
        if (other >= 0.0 && other <= 1.0 && part >= 0.0 && part <= 1.0
            && ((part - more >= 0.0 && is_between(m, look, before))
                || (part + more <= 1.0 && is_between(m, look, behind)))) {
            return true;
        }
    }
    return false;
}

static bool boxes_meet(const CpBoardBox *box, const CpMeasurePosition line[2])
{
    return (bool)(fmin(line[0].x, line[1].x) <= (double)box->max.x
                  && fmax(line[0].x, line[1].x) >= (double)box->min.x
                  && fmin(line[0].y, line[1].y) <= (double)box->max.y
                  && fmax(line[0].y, line[1].y) >= (double)box->min.y);
}

/* The middle line of a trace, the middle of a round pad or via, and the outline of each other
 * object decide. */
static bool shape_between(const CpMeasure *m, Look *look, const CpGeomShape *shape)
{
    const uint32_t lines = shape->filled ? shape->count : shape->count - 1U;
    for (uint32_t i = 0U; i < shape->count; ++i) {
        const CpBoardPoint next = shape->points[(i + 1U) % shape->count];
        const CpMeasurePosition line[2] = {
            {(double)shape->points[i].x, (double)shape->points[i].y},
            {(double)next.x, (double)next.y}};
        if (is_between(m, look, line[0])
            || (i < lines && boxes_meet(&look->box, line) && crosses(m, look, line))) {
            return true;
        }
    }
    return false;
}

/* ---- The count ---------------------------------------------------------------------------- */

typedef struct {
    uint32_t count;
    uint32_t traces; /* In CpMeasure.joined: each net and layer with a trace counts one time. */
    uint32_t named;
    bool report;
} Count;

static void add_object(CpMeasure *m, Count *count, CpBoardRef ref, const Look *look)
{
    count->count++;
    if (count->report) {
        const CpMeasurePlace place = {cp_measure_position_point(look->at), look->layer, ref,
                                      {CP_BOARD_KIND_NONE, 0U}};
        cp_measure_place(m, &place);
        if (count->named < (uint32_t)NAMED) {
            cp_measure_say(m, count->named == 0U ? " " : ", ");
            cp_measure_say_object(m, ref);
        }
        count->named++;
    }
}

/* The other tracks of the net on this layer belong to the same trace. */
static bool is_new_trace(CpMeasure *m, Count *count, uint32_t net, CpBoardLayer layer)
{
    const uint32_t name = net * (uint32_t)CP_GEOM_MAX_LAYERS + layer;
    for (uint32_t i = 0U; i < count->traces; ++i) {
        if (m->joined[i] == name) {
            return false;
        }
    }
    if (count->traces < (uint32_t)CP_MEASURE_AREAS) {
        m->joined[count->traces] = name;
        count->traces++;
    }
    return true;
}

/* Each filled area of a zone counts. A pad, a via or a shape counts one time for all layers. */
static bool count_object(CpMeasure *m, Count *count, CpBoardRef ref, Look *look)
{
    bool found = false;
    cp_geom_shapes_clear(&m->shapes);
    if (!cp_measure_shapes(m, ref, look->layer, &m->shapes)) {
        return false;
    }
    for (uint32_t i = 0U; i < m->shapes.shape_count; ++i) {
        const bool counts = (bool)((!found || ref.kind == CP_BOARD_KIND_ZONE)
                                   && shape_between(m, look, &m->shapes.shapes[i]));
        if (counts && (ref.kind != CP_BOARD_KIND_TRACK
                       || is_new_trace(m, count, m->index->tracks[ref.index].net, look->layer))) {
            add_object(m, count, ref, look);
        }
        found = (bool)(found || counts);
    }
    return (bool)(found && ref.kind != CP_BOARD_KIND_ZONE);
}

/* The layers that both lines use. */
static uint32_t common_layers(const CpMeasureBeside *beside)
{
    uint32_t layers[2] = {0U, 0U};
    for (uint32_t i = 0U; i < beside->piece_count; ++i) {
        layers[beside->pieces[i].line] |= 1U << beside->pieces[i].layer;
    }
    return layers[0] & layers[1];
}

/* Look at the object on each of these layers. */
static void look_at(CpMeasure *m, Count *count, CpBoardRef ref, CpBoardLayerSet layers)
{
    Look look = {area_box(&m->sense), 0U, {0.0, 0.0}};
    bool counted = false;
    for (uint32_t i = 0U; !counted && i < m->index->copper_count; ++i) {
        look.layer = (CpBoardLayer)i;
        counted = (bool)(cp_board_layer_has(layers, look.layer)
                         && count_object(m, count, ref, &look));
    }
}

/* Count all objects of nets without the current mark. */
static void count_objects(CpMeasure *m, Count *count)
{
    const CpBoardSearch search = {{{(uint64_t)common_layers(&m->beside), 0U}},
                                  area_box(&m->sense)};
    CpBoardRef ref = {CP_BOARD_KIND_NONE, 0U};
    cp_measure_reads_area(m, search.layers, search.area);
    while (cp_board_search_next(m->index, &search, &ref)) {
        CpBoardFacts facts;
        if (cp_board_facts(m->index, ref, &facts) && facts.net != CP_BOARD_NONE
            && m->net_marks[facts.net] != m->last_mark) {
            const CpBoardLayerSet layers = {{facts.layers.bits[0] & search.layers.bits[0], 0U}};
            look_at(m, count, ref, layers);
        }
    }
}

/* ---- The pairs of lines ------------------------------------------------------------------ */

typedef struct {
    uint32_t count;
    uint32_t missed; /* Pairs without a place in the list. */
    uint32_t pairs[PAIRS][2];
} Pairs;

/* Two lines that go to two nets of the resistor. With same_part, both pins are on one part. */
static void find_pairs(const CpMeasureSenseLines *lines, bool same_part, Pairs *pairs)
{
    pairs->count = 0U;
    pairs->missed = 0U;
    for (uint32_t i = 0U; i < lines->count * lines->count; ++i) {
        const uint32_t one = i / lines->count;
        const uint32_t two = i % lines->count;
        const bool wanted = (bool)(one < two
            && cp_measure_sense_net(&lines->lines[one]) != cp_measure_sense_net(&lines->lines[two])
            && (!same_part || lines->lines[one].pin->part == lines->lines[two].pin->part));
        if (wanted && pairs->count < (uint32_t)PAIRS) {
            pairs->pairs[pairs->count][0] = one;
            pairs->pairs[pairs->count][1] = two;
            pairs->count++;
        } else if (wanted) {
            pairs->missed++;
        }
    }
}

/* The nets of all lines are no other nets. */
static void mark_nets(CpMeasure *m, const CpMeasureSenseLines *lines)
{
    m->last_mark++;
    for (uint32_t i = 0U; i < lines->count; ++i) {
        for (uint32_t k = 0U; k < lines->lines[i].nets.count; ++k) {
            m->net_marks[lines->lines[i].nets.nets[k]] = m->last_mark;
        }
    }
}

static bool find_area(CpMeasure *m, const CpMeasureSenseLines *lines, const uint32_t pair[2])
{
    cp_measure_sense_start(m);
    if (!cp_measure_sense_line(m, &lines->lines[pair[0]], 0U)
        || !cp_measure_sense_line(m, &lines->lines[pair[1]], 1U)) {
        return false;
    }
    if (common_layers(&m->beside) == 0U) {
        cp_measure_incomplete(m, "The two lines have no trace on the same layer.");
        return false;
    }
    return true;
}

static void say_pair(CpMeasure *m, const CpMeasureSenseLines *lines, const uint32_t pair[2],
                     uint32_t count)
{
    cp_measure_say_count(m, count, "object");
    cp_measure_say(m, " of other nets between the lines of ");
    cp_measure_say_object(m, lines->lines[pair[0]].pin->ref);
    cp_measure_say(m, " and ");
    cp_measure_say_object(m, lines->lines[pair[1]].pin->ref);
    cp_measure_say(m, count > 0U ? ":" : ".");
}

void cp_measure_sense_between(CpMeasure *m)
{
    CpMeasureSenseLines lines;
    Pairs pairs = {.count = 0U};
    Count worst = {0U, 0U, 0U, true};
    uint32_t number = 0U;
    if (!cp_measure_sense_two_lines(m, &lines)) {
        return;
    }
    /* A test point on a line has no other line beside it, so an IC with both pins decides. */
    find_pairs(&lines, true, &pairs);
    if (pairs.count == 0U) {
        find_pairs(&lines, false, &pairs);
    }
    if (pairs.missed > 0U) {
        cp_measure_skipped(m, pairs.missed);
        cp_measure_say_count(m, pairs.missed, "pair");
        cp_measure_say(m, " of lines more than the check can compare.");
    }
    for (uint32_t i = 0U; i < pairs.count; ++i) {
        Count next = {0U, 0U, 0U, false};
        if (!find_area(m, &lines, pairs.pairs[i])) {
            cp_measure_skipped(m, pairs.count - i);
            return;
        }
        mark_nets(m, &lines);
        count_objects(m, &next);
        cp_measure_examined(m, 1U);
        number = next.count > worst.count ? i : number;
        worst.count = next.count > worst.count ? next.count : worst.count;
    }
    cp_measure_count(m, worst.count);
    say_pair(m, &lines, pairs.pairs[number], worst.count);
    if (worst.count > 0U && find_area(m, &lines, pairs.pairs[number])) {
        worst.count = 0U;
        count_objects(m, &worst);
        cp_measure_say(m, worst.named > (uint32_t)NAMED ? " and more." : ".");
    }
}
