#include "measure_work.h"
#include <math.h>

/* Free places on the board for a part or for new copper. */

enum {
    CLEARANCE = 200000,
    EDGE_CLEARANCE = 500000,
    MASK_WORD = 64
};

static CpBoardLayerSet all_layers(const CpMeasure *m)
{
    CpBoardLayerSet set = {{0U, 0U}};
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        set.bits[i / (uint32_t)MASK_WORD] |= 1ULL << (i % (uint32_t)MASK_WORD);
    }
    return set;
}

/* ---- Read the obstacles ------------------------------------------------------------ */

/* Add the shapes of the list from first as obstacles of this kind. */
static bool add_obstacles(CpMeasure *m, uint32_t first, const CpMeasureObstacle *kind)
{
    for (uint32_t i = first; i < m->others.shape_count; ++i) {
        CpMeasureObstacle next = *kind;
        next.shape = i;
        if (m->room_count >= (uint32_t)CP_MEASURE_ROOM
            || cp_geom_box(&m->others.shapes[i], &next.box) != CP_GEOM_OK) {
            return false;
        }
        m->room[m->room_count] = next;
        m->room_count++;
    }
    return true;
}

bool cp_measure_add_shape(CpGeomShapes *list, const CpGeomShape *shape)
{
    if (list->shape_count >= list->shape_capacity
        || shape->count > list->point_capacity - list->point_count) {
        return false;
    }
    CpGeomShape copy = *shape;
    copy.points = &list->points[list->point_count];
    for (uint32_t i = 0U; i < shape->count; ++i) {
        list->points[list->point_count] = shape->points[i];
        list->point_count++;
    }
    list->shapes[list->shape_count] = copy;
    list->shape_count++;
    return true;
}

/* The outline of a rule area. An arc in it counts as the line between its points. */
static bool add_rule_area(CpMeasure *m, uint32_t zone)
{
    const CpBoardZone *record = &m->index->zones[zone];
    if (!record->rule_area || record->outline_count == 0U || record->keepout == 0U) {
        return true;
    }
    const CpBoardPolygon *polygon = &m->index->polygons[record->first_polygon];
    const CpGeomShape shape = {&m->index->points[polygon->first_point], polygon->point_count, 0,
                               true};
    const CpMeasureObstacle kind = {.layers = record->layers, .net = CP_BOARD_NONE,
                                    .keepout = record->keepout};
    const uint32_t first = m->others.shape_count;
    return (bool)(cp_measure_add_shape(&m->others, &shape) && add_obstacles(m, first, &kind));
}

static bool add_hole(CpMeasure *m, uint32_t pad)
{
    CpMeasureHole hole;
    const CpMeasureObstacle kind = {
        .layers = all_layers(m), .net = m->index->pads[pad].net, .hole = true};
    const uint32_t first = m->others.shape_count;
    return (bool)(!cp_measure_hole(m, pad, &hole)
                  || (cp_measure_add_shape(&m->others, &hole.shape)
                      && add_obstacles(m, first, &kind)));
}

static bool add_copper(CpMeasure *m, CpBoardRef ref, const CpBoardFacts *facts)
{
    const CpMeasureObstacle kind = {
        .layers = facts->layers, .net = facts->net,
        .hole = (bool)(ref.kind == CP_BOARD_KIND_VIA)};
    const uint32_t first = m->others.shape_count;
    return (bool)(cp_measure_all_shapes(m, ref, &m->others) && add_obstacles(m, first, &kind)
                  && (ref.kind != CP_BOARD_KIND_PAD || add_hole(m, ref.index)));
}

static bool add_parts(CpMeasure *m, CpBoardBox box, uint32_t skip)
{
    for (uint32_t i = 0U; i < m->index->counts.footprints; ++i) {
        const CpBoardRef ref = {CP_BOARD_KIND_FOOTPRINT, i};
        CpBoardFacts facts;
        CpMeasureArea area;
        if (i == skip || !cp_board_facts(m->index, ref, &facts)
            || !cp_measure_boxes_near(facts.box, box, 0) || !cp_measure_body(m, i, &area)) {
            continue;
        }
        const CpMeasureObstacle kind = {.layers = facts.layers, .net = CP_BOARD_NONE,
                                        .part = true};
        const uint32_t first = m->others.shape_count;
        if (!cp_measure_add_shape(&m->others, &area.shape) || !add_obstacles(m, first, &kind)) {
            return false;
        }
    }
    return true;
}

/* Nothing can go into the part of this box that is in the area, on this layer. */
static bool add_box(CpMeasure *m, CpBoardBox area, CpBoardBox box, CpBoardLayer layer)
{
    const CpBoardPoint low = {box.min.x > area.min.x ? box.min.x : area.min.x,
                              box.min.y > area.min.y ? box.min.y : area.min.y};
    const CpBoardPoint high = {box.max.x < area.max.x ? box.max.x : area.max.x,
                               box.max.y < area.max.y ? box.max.y : area.max.y};
    const CpBoardPoint points[4] = {low, {high.x, low.y}, high, {low.x, high.y}};
    const CpGeomShape shape = {points, 4U, 0, true};
    const CpMeasureObstacle kind = {.layers = cp_measure_layer_set(1U << layer),
                                    .net = CP_BOARD_NONE};
    const uint32_t first = m->others.shape_count;
    return (bool)(low.x >= high.x || low.y >= high.y
                  || (cp_measure_add_shape(&m->others, &shape) && add_obstacles(m, first, &kind)));
}

/* The index does not have the outline of a text on copper, and also not the place of a table or
 * a similar object. */
static bool add_texts(CpMeasure *m, CpBoardBox area, uint32_t skip)
{
    const CpBoardLayer layers = (CpBoardLayer)m->index->copper_count;
    bool good = true;
    for (uint32_t i = 0U; good && i < m->index->counts.labels; ++i) {
        const CpBoardLabel *label = &m->index->labels[i];
        if (label->layer < layers && !label->hidden
            && (label->footprint != skip || skip == CP_BOARD_NONE)) {
            good = add_box(m, area, cp_measure_text_box(m->index, label), label->layer);
        }
    }
    for (uint32_t i = 0U; good && i < m->index->counts.others; ++i) {
        const CpBoardOther *other = &m->index->others[i];
        good = (bool)(other->layer >= layers || !cp_measure_has_copper(m->index, other)
                      || add_box(m, area, area, other->layer));
    }
    return good;
}

bool cp_measure_room_read(CpMeasure *m, CpBoardBox box, uint32_t skip)
{
    const CpBoardSearch search = {all_layers(m), box};
    CpBoardRef ref = {CP_BOARD_KIND_NONE, 0U};
    cp_measure_reads_area(m, search.layers, box);
    cp_measure_reads(m, (unsigned)CP_MEASURE_READ_EDGE);
    cp_geom_shapes_clear(&m->others);
    m->room_count = 0U;
    while (cp_board_search_next(m->index, &search, &ref)) {
        CpBoardFacts facts;
        if (!cp_board_facts(m->index, ref, &facts)
            || (facts.footprint == skip && skip != CP_BOARD_NONE)) {
            continue;
        }
        const bool fits = ref.kind == CP_BOARD_KIND_ZONE ? add_rule_area(m, ref.index)
                                                         : add_copper(m, ref, &facts);
        if (!fits) {
            return false;
        }
    }
    return (bool)(add_texts(m, box, skip) && add_parts(m, box, skip));
}

/* ---- Compare ------------------------------------------------------------------------- */

/* The distance to the edge is at least this, and the shape is on the board. */
static bool on_board(const CpMeasure *m, const CpGeomShape *shape, int64_t distance)
{
    CpGeomGap gap = {0, {0, 0}, {0, 0}};
    uint32_t edge = 0U;
    if (m->outline.list.shape_count == 0U) {
        return true;
    }
    return (bool)(cp_measure_outline_distance(&m->outline, shape, &gap, &edge)
                  && gap.distance >= distance
                  && (!m->outline.closed
                      || cp_measure_outline_has(&m->outline, shape->points[0])));
}

static bool is_nearer(const CpMeasure *m, const CpMeasureObstacle *obstacle,
                      const CpGeomShape *shape, int64_t distance)
{
    CpGeomGap gap = {0, {0, 0}, {0, 0}};
    return (bool)(cp_geom_distance(shape, &m->others.shapes[obstacle->shape], &gap) != CP_GEOM_OK
                  || gap.distance < distance);
}

/* The new copper can touch the object. */
static bool is_own(const CpMeasureObstacle *obstacle, const CpMeasureNew *copper)
{
    return (bool)(obstacle->net != CP_BOARD_NONE && obstacle->net == copper->net
                  && (!obstacle->hole
                      || (copper->keepout & (unsigned)CP_BOARD_KEEPOUT_TRACKS) != 0U));
}

bool cp_measure_room_copper(const CpMeasure *m, const CpMeasureNew *copper)
{
    CpBoardBox box = {{0, 0}, {0, 0}};
    if (cp_geom_box(copper->shape, &box) != CP_GEOM_OK) {
        return false;
    }
    for (uint32_t i = 0U; i < m->room_count; ++i) {
        const CpMeasureObstacle *obstacle = &m->room[i];
        const bool area = (bool)(obstacle->keepout != 0U);
        const int64_t distance = area ? 1 : (int64_t)CLEARANCE;
        if (obstacle->part || !cp_measure_boxes_near(box, obstacle->box, distance)
            || !cp_board_layer_overlap(obstacle->layers, copper->layers)
            || (area && (obstacle->keepout & copper->keepout) == 0U)
            || is_own(obstacle, copper)) {
            continue;
        }
        if (is_nearer(m, obstacle, copper->shape, distance)) {
            return false;
        }
    }
    return on_board(m, copper->shape, (int64_t)EDGE_CLEARANCE);
}

bool cp_measure_room_part(const CpMeasure *m, const CpMeasureArea *area)
{
    const uint32_t layer = area->bottom ? m->index->copper_count - 1U : 0U;
    CpBoardBox box = {{0, 0}, {0, 0}};
    if (cp_geom_box(&area->shape, &box) != CP_GEOM_OK) {
        return false;
    }
    for (uint32_t i = 0U; i < m->room_count; ++i) {
        const CpMeasureObstacle *obstacle = &m->room[i];
        const bool blocks = (bool)(obstacle->part
            || (obstacle->keepout & (unsigned)CP_BOARD_KEEPOUT_FOOTPRINTS) != 0U);
        if (blocks && cp_measure_boxes_near(box, obstacle->box, 0)
            && cp_board_layer_has(obstacle->layers, (CpBoardLayer)layer)
            && is_nearer(m, obstacle, &area->shape, 1)) {
            return false;
        }
    }
    return on_board(m, &area->shape, 1);
}
