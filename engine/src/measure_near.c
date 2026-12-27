#include "measure_piece.h"
#include <math.h>

/* Straight distances between copper. */

enum {
    RADIUS_FIRST = 500000,
    RADIUS_STEP = 4,
    RADIUS_ROUNDS = 7,
    CURVES_NM = 2 * CP_GEOM_ROUND_ERROR_NM /* The largest error of a distance. */
};

static const CpGeomGap no_gap = {0, {0, 0}, {0, 0}};

/* Compare one shape with all shapes of a list. */
static CpGeomStatus shape_gap(const CpGeomShape *shape, const CpGeomShapes *list,
                              CpGeomGap *gap, bool *found)
{
    CpBoardBox box = {{0, 0}, {0, 0}};
    CpGeomStatus status = cp_geom_box(shape, &box);
    for (uint32_t i = 0U; status == CP_GEOM_OK && i < list->shape_count; ++i) {
        CpBoardBox other = {{0, 0}, {0, 0}};
        CpGeomGap next = no_gap;
        status = cp_geom_box(&list->shapes[i], &other);
        if (status != CP_GEOM_OK
            || (*found && cp_measure_box_gap(box, other) >= (double)gap->distance)) {
            continue;
        }
        status = cp_geom_distance(shape, &list->shapes[i], &next);
        if (status == CP_GEOM_OK && (!*found || next.distance < gap->distance)) {
            *gap = next;
            *found = true;
        }
    }
    return status;
}

bool cp_measure_list_gap(CpMeasure *m, const CpGeomShapes *one, const CpGeomShapes *two,
                         CpGeomGap *gap, bool *found)
{
    CpGeomStatus status = CP_GEOM_OK;
    for (uint32_t i = 0U; status == CP_GEOM_OK && i < one->shape_count; ++i) {
        status = shape_gap(&one->shapes[i], two, gap, found);
    }
    if (status != CP_GEOM_OK) {
        cp_measure_geom_failed(m, status);
        return false;
    }
    return true;
}

/* The first copper layer that both objects have, or no layer. */
static CpBoardLayer common_layer(const CpMeasure *m, CpBoardRef one, CpBoardRef two)
{
    CpBoardFacts first;
    CpBoardFacts second;
    if (!cp_board_facts(m->index, one, &first) || !cp_board_facts(m->index, two, &second)) {
        return (CpBoardLayer)CP_BOARD_NO_LAYER;
    }
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        if (cp_board_layer_has(first.layers, (CpBoardLayer)i)
            && cp_board_layer_has(second.layers, (CpBoardLayer)i)) {
            return (CpBoardLayer)i;
        }
    }
    return (CpBoardLayer)CP_BOARD_NO_LAYER;
}

/* The way of the part of a pad by the edits of the fix. */
static CpBoardPoint way_of_part(const CpMeasure *m, CpBoardRef ref)
{
    const uint32_t part = ref.kind == CP_BOARD_KIND_PAD ? m->index->pads[ref.index].footprint
                                                        : CP_BOARD_NONE;
    CpBoardPoint way = {0, 0};
    for (uint32_t i = 0U; part != CP_BOARD_NONE && i < m->fix.count; ++i) {
        CpBoardRef object;
        if (m->fix.edits[i].kind == CP_MEASURE_EDIT_MOVE
            && cp_measure_edit_object(m, &m->fix.edits[i], &object)
            && object.kind == CP_BOARD_KIND_FOOTPRINT && object.index == part) {
            way = cp_measure_apart(m->index->footprints[part].position, m->fix.edits[i].at);
        }
    }
    return way;
}

/* The shapes of an object, at its new place if the edits count. */
static bool read_shapes(CpMeasure *m, CpBoardRef ref, CpGeomShapes *list)
{
    cp_geom_shapes_clear(list);
    if (!cp_measure_all_shapes(m, ref, list)) {
        return false;
    }
    if (m->parts_moved) {
        const CpBoardPoint way = way_of_part(m, ref);
        for (uint32_t i = 0U; i < list->point_count; ++i) {
            list->points[i] = cp_measure_moved(list->points[i], way);
        }
    }
    return true;
}

/* The geometry has lines in place of the curve. */
static bool has_curve(const CpMeasure *m, CpBoardRef ref)
{
    if (ref.kind == CP_BOARD_KIND_SHAPE) {
        const CpBoardShape *shape = &m->index->shapes[ref.index];
        return (bool)(shape->kind == CP_BOARD_SHAPE_ARC || shape->kind == CP_BOARD_SHAPE_CIRCLE
                      || shape->kind == CP_BOARD_SHAPE_CURVE || shape->corner_radius > 0 || shape->arc_count > 0U);
    }
    if (ref.kind == CP_BOARD_KIND_PAD) {
        const CpBoardPad *pad = &m->index->pads[ref.index];
        bool curve = false;
        for (uint32_t i = 0U; i < pad->copper_count; ++i) {
            const CpBoardCopper *copper = &m->index->copper[pad->first_copper + i];
            curve = (bool)(curve || copper->outline == CP_BOARD_OUTLINE_CUSTOM || copper->chamfer != 0U);
        }
        return curve;
    }
    return (bool)(ref.kind == CP_BOARD_KIND_TRACK && m->index->tracks[ref.index].arc);
}

static bool is_even(CpBoardPoint size)
{
    return (bool)(size.x % 2 == 0 && size.y % 2 == 0);
}

/* Each corner of the shape has the position of the file, and each radius is the half of a size of the file. */
static bool has_exact_shape(const CpMeasure *m, CpBoardRef ref)
{
    if (ref.kind == CP_BOARD_KIND_TRACK) {
        return (bool)(m->index->tracks[ref.index].width % 2 == 0);
    }
    if (ref.kind == CP_BOARD_KIND_VIA) {
        const CpBoardVia *via = &m->index->vias[ref.index];
        return (bool)(via->copper_count <= 1U && via->size % 2 == 0 && via->drill % 2 == 0);
    }
    if (ref.kind == CP_BOARD_KIND_PAD) {
        const CpBoardPad *pad = &m->index->pads[ref.index];
        bool good = (bool)(is_even(pad->drill) && fmod(pad->angle, 90.0) == 0.0);
        for (uint32_t i = 0U; i < pad->copper_count; ++i) {
            const CpBoardCopper *copper = &m->index->copper[pad->first_copper + i];
            good = (bool)(good && is_even(copper->size) && copper->outline != CP_BOARD_OUTLINE_TRAPEZOID);
        }
        return good;
    }
    /* A fill has no curves, and no kind is a straight line of the edge. */
    return (bool)(ref.kind == CP_BOARD_KIND_ZONE || ref.kind == CP_BOARD_KIND_NONE);
}

int64_t cp_measure_curve_error(const CpMeasure *m, CpBoardRef one, CpBoardRef two)
{
    return has_curve(m, one) && has_curve(m, two) ? (int64_t)CURVES_NM
                                                  : (int64_t)CP_GEOM_ROUND_ERROR_NM;
}

int64_t cp_measure_pair_error(const CpMeasure *m, CpBoardRef one, CpBoardRef two, bool exact)
{
    enum { CORNERS = 2 };
    if (has_curve(m, one) || has_curve(m, two)) {
        return cp_measure_curve_error(m, one, two);
    }
    return exact && has_exact_shape(m, one) && has_exact_shape(m, two) ? 0 : (int64_t)CORNERS;
}

bool cp_measure_can_be_near(const CpMeasureGap *gap, double boxes)
{
    return (bool)(!gap->found || boxes <= (double)(gap->distance + (int64_t)CURVES_NM));
}

void cp_measure_gap_low(CpMeasureGap *gap, int64_t distance, int64_t error)
{
    const int64_t low = distance - error;
    gap->low = !gap->found || low < gap->low ? low : gap->low;
}

/* No two shapes of CpMeasure.shapes and CpMeasure.others have a distance that is only about this one. */
static bool are_exact(const CpMeasure *m, int64_t distance)
{
    bool good = true;
    for (uint32_t i = 0U; good && i < m->shapes.shape_count; ++i) {
        for (uint32_t k = 0U; good && k < m->others.shape_count; ++k) {
            good = cp_geom_exact(&m->shapes.shapes[i], &m->others.shapes[k], distance);
        }
    }
    return good;
}

/* Before the comparison with the best distance. A pair that is farther away has no effect on the error. */
static void take_low(CpMeasure *m, const CpMeasureGap *next, CpMeasureGap *gap)
{
    enum { NEAR = 2 };
    const bool near = (bool)(!gap->found || next->distance <= gap->distance + (int64_t)NEAR);
    cp_measure_gap_low(gap, next->distance,
                       cp_measure_pair_error(m, next->one, next->two, (bool)(near && are_exact(m, next->distance))));
}

bool cp_measure_gap(CpMeasure *m, CpBoardRef one, CpBoardRef two, CpMeasureGap *gap)
{
    CpGeomGap next = no_gap;
    bool found = false;
    const bool good = (bool)(read_shapes(m, one, &m->shapes) && read_shapes(m, two, &m->others)
                             && cp_measure_list_gap(m, &m->shapes, &m->others, &next, &found));
    cp_measure_step(m, CP_MEASURE_STEP_NEAR, good);
    if (!good) {
        return false;
    }
    if (found) {
        CpMeasureGap better = {
            true, next.distance, next.from, next.to, common_layer(m, one, two), one, two, false, 0};
        /* The true distance to an object with a curve can be the smallest one. */
        take_low(m, &better, gap);
        better.low = gap->low;
        *gap = !gap->found || next.distance < gap->distance ? better : *gap;
    }
    return true;
}

int64_t cp_measure_gap_error(const CpMeasureGap *gap)
{
    return gap->distance > gap->low ? gap->distance - gap->low : 0;
}

void cp_measure_gap_cut(CpMeasure *m, const CpMeasureGap *gap)
{
    for (uint32_t i = 0U; gap->found && i < m->stranges.count; ++i) {
        const CpMeasureStrange *strange = &m->stranges.list[i];
        const bool cut = (bool)(strange->kind == (unsigned)CP_MEASURE_STRANGE_CUT
                                && (cp_measure_box_has(strange->box, gap->from)
                                    || cp_measure_box_has(strange->box, gap->to)));
        m->unknown |= cut ? (unsigned)CP_MEASURE_STRANGE_CUT : 0U;
    }
}

void cp_measure_gap_place(CpMeasure *m, const CpMeasureGap *gap)
{
    const CpMeasurePlace place = {gap->from, gap->layer, gap->one, gap->two};
    cp_measure_place(m, &place);
}

/* ---- The nearest object -------------------------------------------------------- */

CpBoardLayerSet cp_measure_layer_set(uint32_t layers)
{
    const CpBoardLayerSet set = {{layers, 0U}};
    return set;
}

uint32_t cp_measure_all_layers(const CpMeasure *m)
{
    return m->index->copper_count == 0U
        ? 0U : UINT32_MAX >> ((uint32_t)CP_GEOM_MAX_LAYERS - m->index->copper_count);
}

/* The step of a search for one layer of the subject. */
typedef struct {
    const CpMeasureSearch *search;
    CpBoardLayer layer;
    CpBoardLayerSet near;
    CpBoardBox box; /* Of the subject. */
    CpMeasureGap *gap;
    bool compared; /* The subject has another object near. */
} Look;

/* The distance to the copper of the other object on the layers of the search. A zone can have a
 * different fill on each layer. */
static CpGeomStatus near_gap(CpMeasure *m, const Look *look, CpBoardRef other, CpGeomGap *gap,
                             bool *found)
{
    CpGeomStatus status = CP_GEOM_OK;
    cp_geom_shapes_clear(&m->others);
    for (uint32_t i = 0U; status == CP_GEOM_OK && i < m->index->copper_count; ++i) {
        const uint32_t first = m->others.shape_count;
        if (cp_board_layer_has(look->near, (CpBoardLayer)i)) {
            status = cp_geom_board_shapes(m->index, other, (CpBoardLayer)i, &m->others);
            status = status == CP_GEOM_OK && m->others.shape_count == first
                    && !cp_measure_add_wall(m, other, (CpBoardLayer)i, &m->others)
                ? CP_GEOM_FULL : status;
        }
    }
    for (uint32_t i = 0U; status == CP_GEOM_OK && i < m->shapes.shape_count; ++i) {
        status = shape_gap(&m->shapes.shapes[i], &m->others, gap, found);
    }
    return status;
}

static void compare(CpMeasure *m, Look *look, CpBoardRef other)
{
    CpGeomGap next = no_gap;
    bool found = false;
    const CpGeomStatus status = near_gap(m, look, other, &next, &found);
    look->gap->unknown = (bool)(look->gap->unknown || status != CP_GEOM_OK
                                || m->others.hatched > 0U || m->others.unfilled > 0U
                                || other.kind == CP_BOARD_KIND_ZONE);
    if (status != CP_GEOM_OK) {
        return;
    }
    look->compared = (bool)(look->compared || found);
    if (found) {
        CpMeasureGap better = {true, next.distance, next.from, next.to, look->layer,
                               look->search->subject, other, look->gap->unknown, 0};
        take_low(m, &better, look->gap);
        better.low = look->gap->low;
        *look->gap = !look->gap->found || next.distance < look->gap->distance ? better : *look->gap;
    }
}

/* The object is on a net that counts. */
static bool is_right(CpMeasure *m, const Look *look, uint32_t net)
{
    return (bool)(net != CP_BOARD_NONE
                  && !(look->search->skip_marked && m->net_marks[net] == m->last_mark)
                  && (look->search->kinds & (1U << (unsigned)cp_measure_net_kind(m, net))) != 0U);
}

/* Compare all objects of the right nets with a box in this distance. */
static void compare_near(CpMeasure *m, Look *look, int64_t radius)
{
    const CpBoardSearch search = {look->near, cp_measure_larger_box(look->box, radius)};
    CpBoardRef other = {CP_BOARD_KIND_NONE, 0U};
    while (cp_board_search_next(m->index, &search, &other)) {
        CpBoardFacts facts;
        if (cp_board_facts(m->index, other, &facts) && is_right(m, look, facts.net)
            && cp_measure_can_be_near(look->gap, cp_measure_box_gap(look->box, facts.box))) {
            compare(m, look, other);
        }
    }
}

/* Say which copper is not known, now that the distance is there. Which farther objects the
 * search compared depends on the order of the objects in the file, so they have no effect. The box
 * of the nearest object can have the same distance as its copper, and this object always counts. */
static void say_unknown(CpMeasure *m, const Look *look, int64_t distance)
{
    const CpBoardSearch search = {look->near, cp_measure_larger_box(look->box, distance)};
    CpBoardRef other = {CP_BOARD_KIND_NONE, 0U};
    while (cp_board_search_next(m->index, &search, &other)) {
        CpBoardFacts facts;
        CpGeomGap gap = no_gap;
        bool found = false;
        if (!cp_board_facts(m->index, other, &facts) || !is_right(m, look, facts.net)
            || (look->gap->found
                && cp_measure_box_gap(look->box, facts.box) > (double)distance)) {
            continue;
        }
        bool known = true;
        cp_geom_shapes_clear(&m->others);
        for (uint32_t i = 0U; known && i < m->index->copper_count; ++i) {
            known = (bool)(!cp_board_layer_has(look->near, (CpBoardLayer)i)
                           || cp_piece_shapes(m, other, (CpBoardLayer)i, &m->others));
        }
        if (!known || !cp_measure_list_gap(m, &m->shapes, &m->others, &gap, &found)) {
            cp_measure_skipped(m, 1U);
        }
    }
}

/* Look in larger and larger areas, because most boards have something near. */
static void look_around(CpMeasure *m, Look *look)
{
    int64_t radius = RADIUS_FIRST;
    for (int i = 0; i < RADIUS_ROUNDS; ++i) {
        const bool last = (bool)(i + 1 == RADIUS_ROUNDS);
        compare_near(m, look, last ? INT32_MAX : radius);
        if (look->gap->found && look->gap->distance + (int64_t)CURVES_NM <= radius) {
            break;
        }
        radius *= RADIUS_STEP;
    }
    /* An object that is farther away cannot change the result. */
    const int64_t distance = look->gap->found ? look->gap->distance + (int64_t)CURVES_NM : INT32_MAX;
    cp_measure_reads_area(m, look->near, cp_measure_larger_box(look->box, distance));
}

/* The look from this layer of the subject. Return false if the subject is not on it. */
static bool start_look(const CpMeasureSearch *search, const CpBoardFacts *facts, uint32_t layer,
                       CpMeasureGap *gap, Look *look)
{
    const Look start = {search, (CpBoardLayer)layer, search->near, facts->box, gap, false};
    *look = start;
    if (search->same_layer) {
        const CpBoardLayerSet none = {{0U, 0U}};
        look->near = none;
        look->near.bits[layer / 64U] = 1ULL << (layer % 64U);
    }
    return (bool)(cp_board_layer_has(search->on, look->layer)
                  && cp_board_layer_has(facts->layers, look->layer));
}

bool cp_measure_nearest(CpMeasure *m, const CpMeasureSearch *search, CpMeasureGap *gap)
{
    CpBoardFacts facts;
    bool compared = false;
    bool good = true;
    if (!cp_board_facts(m->index, search->subject, &facts)) {
        cp_measure_step(m, CP_MEASURE_STEP_NEAR, false);
        return false;
    }
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        Look look;
        if (!start_look(search, &facts, i, gap, &look)) {
            continue;
        }
        cp_geom_shapes_clear(&m->shapes);
        const bool read = cp_piece_shapes(m, search->subject, look.layer, &m->shapes);
        good = (bool)(good && read);
        if (read && m->shapes.shape_count > 0U) {
            look_around(m, &look);
            compared = (bool)(compared || look.compared);
        }
    }
    cp_measure_step(m, CP_MEASURE_STEP_NEAR, good);
    return compared;
}

void cp_measure_nearest_unknown(CpMeasure *m, const CpMeasureSearch *search,
                                const CpMeasureGap *gap)
{
    CpBoardFacts facts;
    CpMeasureGap last = *gap;
    if (!gap->unknown || !cp_board_facts(m->index, search->subject, &facts)) {
        return;
    }
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        Look look;
        if (!start_look(search, &facts, i, &last, &look)) {
            continue;
        }
        cp_geom_shapes_clear(&m->shapes);
        /* The search already told if the subject has no known shape. */
        if (cp_geom_board_shapes(m->index, search->subject, look.layer, &m->shapes) == CP_GEOM_OK
            && (m->shapes.shape_count > 0U
                || cp_measure_add_wall(m, search->subject, look.layer, &m->shapes))
            && m->shapes.shape_count > 0U) {
            say_unknown(m, &look, gap->found ? gap->distance : INT32_MAX);
        }
    }
}

/* Copper outside the board is not away from its edge. */
static void check_side(const CpMeasure *m, const CpGeomShape *shape, CpGeomGap *gap)
{
    if (m->outline.closed && gap->distance > 0
        && !cp_measure_outline_has(&m->outline, shape->points[0])) {
        gap->distance = 0;
        gap->to = gap->from;
    }
}

bool cp_measure_edge_known(CpMeasure *m)
{
    cp_measure_reads(m, (unsigned)CP_MEASURE_READ_EDGE);
    cp_measure_step(m, CP_MEASURE_STEP_EDGE, (bool)(m->outline.closed && m->outline.around));
    if (m->outline.list.shape_count == 0U) {
        cp_measure_incomplete(m, "The board has no edge.");
        return false;
    }
    if (m->outline.closed && !m->outline.around) {
        cp_measure_incomplete(m, "Most of the pads are outside of the lines on Edge.Cuts, so the board has no edge.");
        return false;
    }
    if (!m->outline.closed) {
        cp_measure_incomplete(m, "The edge of the board is not a closed line.");
    }
    return true;
}

/* The error of the distance from a shape of the subject to the edge. Only lines of the edge that can be the nearest one
 * have an effect. */
static int64_t edge_error(const CpMeasure *m, const CpGeomShape *shape, CpBoardRef subject, int64_t distance)
{
    const double most = (double)distance + 2.0 * (double)CP_GEOM_ROUND_ERROR_NM;
    CpBoardBox box = {{0, 0}, {0, 0}};
    bool exact = (bool)(cp_geom_box(shape, &box) == CP_GEOM_OK);
    CpBoardRef line = {CP_BOARD_KIND_NONE, 0U};
    for (uint32_t i = 0U; i < m->outline.list.shape_count; ++i) {
        const CpBoardRef edge = {CP_BOARD_KIND_SHAPE, m->outline.shape[i]};
        if (cp_measure_box_gap(box, m->outline.boxes[i]) > most) {
            continue;
        }
        line = has_curve(m, edge) ? edge : line;
        exact = (bool)(exact && m->index->shapes[edge.index].parent.kind == CP_BOARD_KIND_NONE
                       && cp_geom_exact(shape, &m->outline.lines[i], distance));
    }
    return cp_measure_pair_error(m, subject, line, exact);
}

bool cp_measure_edge_gap(CpMeasure *m, CpBoardRef subject, CpMeasureGap *gap)
{
    cp_measure_reads(m, (unsigned)CP_MEASURE_READ_EDGE);
    cp_geom_shapes_clear(&m->shapes);
    if (!cp_measure_all_shapes(m, subject, &m->shapes)) {
        return false;
    }
    for (uint32_t i = 0U; i < m->shapes.shape_count; ++i) {
        CpGeomGap next = no_gap;
        uint32_t edge = 0U;
        if (!cp_measure_outline_distance(&m->outline, &m->shapes.shapes[i], &next, &edge)) {
            continue;
        }
        check_side(m, &m->shapes.shapes[i], &next);
        cp_measure_gap_low(gap, next.distance, edge_error(m, &m->shapes.shapes[i], subject, next.distance));
        if (!gap->found || next.distance < gap->distance) {
            const CpMeasureGap better = {
                true, next.distance, next.from, next.to, common_layer(m, subject, subject),
                subject, {CP_BOARD_KIND_SHAPE, edge}, false, gap->low};
            *gap = better;
        }
    }
    return true;
}

int64_t cp_measure_depth_in(CpMeasure *m, CpBoardRef ref, CpBoardLayer layer, CpBoardPoint at)
{
    int64_t deepest = INT64_MIN;
    cp_geom_shapes_clear(&m->others);
    if (!cp_measure_shapes(m, ref, layer, &m->others)) {
        return INT64_MIN;
    }
    for (uint32_t i = 0U; i < m->others.shape_count; ++i) {
        int64_t depth = 0;
        if (cp_geom_depth(&m->others.shapes[i], at, &depth) == CP_GEOM_OK && depth > deepest) {
            deepest = depth;
        }
    }
    return deepest;
}
