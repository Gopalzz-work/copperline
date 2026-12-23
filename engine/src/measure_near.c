#include "measure_work.h"
#include <math.h>

/* Straight distances between copper. */

enum {
    RADIUS_FIRST = 500000,
    RADIUS_STEP = 4,
    RADIUS_ROUNDS = 7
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

bool cp_measure_gap(CpMeasure *m, CpBoardRef one, CpBoardRef two, CpMeasureGap *gap)
{
    CpGeomGap next = no_gap;
    bool found = false;
    cp_geom_shapes_clear(&m->shapes);
    cp_geom_shapes_clear(&m->others);
    if (!cp_measure_all_shapes(m, one, &m->shapes) || !cp_measure_all_shapes(m, two, &m->others)
        || !cp_measure_list_gap(m, &m->shapes, &m->others, &next, &found)) {
        return false;
    }
    if (found && (!gap->found || next.distance < gap->distance)) {
        const CpMeasureGap better = {
            true, next.distance, next.from, next.to, common_layer(m, one, two), one, two};
        *gap = better;
    }
    return true;
}

static bool is_custom(const CpMeasure *m, const CpBoardPad *pad)
{
    bool custom = false;
    for (uint32_t i = 0U; i < pad->copper_count; ++i) {
        custom = (bool)(custom || m->index->copper[pad->first_copper + i].outline
                                      == CP_BOARD_OUTLINE_CUSTOM);
    }
    return custom;
}

static bool has_arcs(const CpMeasure *m, CpBoardRef ref)
{
    return (bool)(ref.kind == CP_BOARD_KIND_SHAPE
                  || (ref.kind == CP_BOARD_KIND_TRACK && m->index->tracks[ref.index].arc)
                  || (ref.kind == CP_BOARD_KIND_PAD && is_custom(m, &m->index->pads[ref.index])));
}

int64_t cp_measure_gap_error(const CpMeasure *m, const CpMeasureGap *gap)
{
    enum { CORNERS = 2 };
    return has_arcs(m, gap->one) || has_arcs(m, gap->two) ? (int64_t)CP_GEOM_ROUND_ERROR_NM
                                                         : (int64_t)CORNERS;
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
    size_t compared;
} Look;

/* The copper of the other object on the layers of the search. A zone can have a different
 * fill on each layer. */
static bool read_near(CpMeasure *m, const Look *look, CpBoardRef other)
{
    cp_geom_shapes_clear(&m->others);
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        if (cp_board_layer_has(look->near, (CpBoardLayer)i)
            && !cp_measure_shapes(m, other, (CpBoardLayer)i, &m->others)) {
            return false;
        }
    }
    return true;
}

static void compare(CpMeasure *m, Look *look, CpBoardRef other)
{
    CpGeomGap next = no_gap;
    bool found = false;
    if (!read_near(m, look, other)
        || !cp_measure_list_gap(m, &m->shapes, &m->others, &next, &found)) {
        cp_measure_skipped(m, 1U);
        return;
    }
    look->compared += found ? 1U : 0U;
    if (found && (!look->gap->found || next.distance < look->gap->distance)) {
        const CpMeasureGap better = {
            true, next.distance, next.from, next.to, look->layer, look->search->subject, other};
        *look->gap = better;
    }
}

/* Compare all objects of the right nets with a box in this distance. */
static void compare_near(CpMeasure *m, Look *look, int64_t radius)
{
    const CpBoardSearch search = {look->near, cp_measure_larger_box(look->box, radius)};
    CpBoardRef other = {CP_BOARD_KIND_NONE, 0U};
    look->compared = 0U;
    while (cp_board_search_next(m->index, &search, &other)) {
        CpBoardFacts facts;
        if (cp_board_facts(m->index, other, &facts) && facts.net != CP_BOARD_NONE
            && !(look->search->skip_marked && m->net_marks[facts.net] == m->last_mark)
            && (look->search->kinds & (1U << (unsigned)cp_measure_net_kind(m, facts.net))) != 0U
            && !(look->gap->found
                 && cp_measure_box_gap(look->box, facts.box) >= (double)look->gap->distance)) {
            compare(m, look, other);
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
        if (look->gap->found && look->gap->distance <= radius) {
            break;
        }
        radius *= RADIUS_STEP;
    }
    /* An object that is farther away cannot change the result. */
    cp_measure_reads_area(m, look->near, cp_measure_larger_box(
        look->box, look->gap->found ? look->gap->distance : INT32_MAX));
}

size_t cp_measure_nearest(CpMeasure *m, const CpMeasureSearch *search, CpMeasureGap *gap)
{
    CpBoardFacts facts;
    size_t compared = 0U;
    if (!cp_board_facts(m->index, search->subject, &facts)) {
        return 0U;
    }
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        Look look = {search, (CpBoardLayer)i, search->near, facts.box, gap, 0U};
        if (!cp_board_layer_has(search->on, look.layer)
            || !cp_board_layer_has(facts.layers, look.layer)) {
            continue;
        }
        if (search->same_layer) {
            const CpBoardLayerSet none = {{0U, 0U}};
            look.near = none;
            look.near.bits[look.layer / 64U] = 1ULL << (look.layer % 64U);
        }
        cp_geom_shapes_clear(&m->shapes);
        if (cp_measure_shapes(m, search->subject, look.layer, &m->shapes)
            && m->shapes.shape_count > 0U) {
            look_around(m, &look);
            compared += look.compared;
        }
    }
    return compared;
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
    if (m->outline.list.shape_count == 0U) {
        cp_measure_incomplete(m, "The board has no edge.");
        return false;
    }
    if (!m->outline.closed) {
        cp_measure_incomplete(m, "The edge of the board is not a closed line.");
    }
    return true;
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
        if (!gap->found || next.distance < gap->distance) {
            const CpMeasureGap better = {
                true, next.distance, next.from, next.to, common_layer(m, subject, subject),
                subject, {CP_BOARD_KIND_SHAPE, edge}};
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
