#include "measure_work.h"
#include <math.h>

/* Free places on the board for a part or for new copper.
 *
 * The room has the board after the edits that CpMeasure.fix has now: the objects that they
 * change are not there, and their new copper is. So a second edit keeps its distance to the
 * first one, and each rule gets this without its own check. */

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

/* Add a point of the outline, or the points of the arc that starts there. count is the number of
 * points of the polygon that this used, or 0 if there is no space. */
static uint32_t add_corner(CpGeomShapes *list, const CpBoardPoint *points, bool curved)
{
    enum { ARC_POINTS = 3 };
    const uint32_t space = list->point_capacity - list->point_count;
    CpBoardPoint *end = &list->points[list->point_count];
    uint32_t count = 0U;
    if (curved) {
        const CpGeomArc arc = {points[0], points[1], points[2]};
        const bool good = (bool)(cp_geom_arc(&arc, end, space, &count) == CP_GEOM_OK);
        list->point_count += good ? count : 0U;
        return good ? (uint32_t)ARC_POINTS : 0U;
    }
    if (space == 0U) {
        return 0U;
    }
    *end = points[0];
    list->point_count++;
    return 1U;
}

/* The outline of a polygon with the points of its arcs. The lines between these points can be
 * inside of the curve, so the shape gets the largest error of them as its radius. */
static bool add_outline(CpMeasure *m, const CpBoardPolygon *polygon)
{
    CpGeomShapes *list = &m->others;
    const CpBoardPoint *points = &m->index->points[polygon->first_point];
    const uint32_t first = list->point_count;
    uint32_t arc = 0U;
    uint32_t used = 1U;
    for (uint32_t i = 0U; used > 0U && i < polygon->point_count; i += used) {
        const bool curved = (bool)(arc < polygon->arc_count
                                   && m->index->arcs[polygon->first_arc + arc] == i
                                   && polygon->point_count - i > 2U);
        used = add_corner(list, &points[i], curved);
        arc += curved ? 1U : 0U;
    }
    const CpGeomShape shape = {&list->points[first], list->point_count - first,
                               arc > 0U ? (int32_t)CP_GEOM_ROUND_ERROR_NM : 0, true};
    if (used == 0U || list->shape_count >= list->shape_capacity) {
        return false;
    }
    list->shapes[list->shape_count] = shape;
    list->shape_count++;
    return true;
}

/* The outline of a rule area. Its holes also count as the area. */
static bool add_rule_area(CpMeasure *m, uint32_t zone)
{
    const CpBoardZone *record = &m->index->zones[zone];
    if (!record->rule_area || record->outline_count == 0U || record->keepout == 0U) {
        return true;
    }
    const CpMeasureObstacle kind = {.layers = record->layers, .net = CP_BOARD_NONE,
                                    .keepout = record->keepout};
    const uint32_t first = m->others.shape_count;
    return (bool)(add_outline(m, &m->index->polygons[record->first_polygon])
                  && add_obstacles(m, first, &kind));
}

/* New copper keeps its distance to the hole, and no part goes over it: a pin can be in it, also of
 * a part on the other side. */
static bool add_hole(CpMeasure *m, uint32_t pad)
{
    CpMeasureHole hole;
    const CpMeasureObstacle copper = {
        .layers = all_layers(m), .net = m->index->pads[pad].net, .hole = true};
    const CpMeasureObstacle pin = {
        .layers = all_layers(m), .net = CP_BOARD_NONE, .part = true, .hole = true};
    const uint32_t first = m->others.shape_count;
    return (bool)(!cp_measure_hole(m, pad, &hole)
                  || (cp_measure_add_shape(&m->others, &hole.shape)
                      && add_obstacles(m, first, &copper) && add_obstacles(m, first, &pin)));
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

/* The area of a part. layers has the layer of its side. */
static bool add_body(CpMeasure *m, uint32_t part, CpBoardLayerSet layers)
{
    CpMeasureArea area;
    const CpMeasureObstacle kind = {.layers = layers, .net = CP_BOARD_NONE, .part = true};
    if (!cp_measure_body(m, part, &area)) {
        return true;
    }
    const uint32_t first = m->others.shape_count;
    return (bool)(cp_measure_add_shape(&m->others, &area.shape) && add_obstacles(m, first, &kind));
}

/* Objects that are not in the room: those that an edit changes, and a part of the caller. */
typedef struct {
    CpBoardRef refs[CP_MEASURE_EDITS + 1];
    uint32_t count;
} Without;

/* The object, or the part that has it, is not in the room. */
static bool is_without(const Without *without, CpBoardRef ref, uint32_t part)
{
    bool found = false;
    for (uint32_t i = 0U; !found && i < without->count; ++i) {
        const CpBoardRef *gone = &without->refs[i];
        found = (bool)((gone->kind == ref.kind && gone->index == ref.index)
                       || (gone->kind == CP_BOARD_KIND_FOOTPRINT && gone->index == part));
    }
    return found;
}

static bool add_parts(CpMeasure *m, CpBoardBox box, const Without *without)
{
    bool good = true;
    for (uint32_t i = 0U; good && i < m->index->counts.footprints; ++i) {
        const CpBoardRef ref = {CP_BOARD_KIND_FOOTPRINT, i};
        CpBoardFacts facts;
        if (!is_without(without, ref, i) && cp_board_facts(m->index, ref, &facts)
            && cp_measure_boxes_near(facts.box, box, 0)) {
            good = add_body(m, i, facts.layers);
        }
    }
    return good;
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
static bool add_texts(CpMeasure *m, CpBoardBox area, const Without *without)
{
    const CpBoardLayer layers = (CpBoardLayer)m->index->copper_count;
    bool good = true;
    for (uint32_t i = 0U; good && i < m->index->counts.labels; ++i) {
        const CpBoardLabel *label = &m->index->labels[i];
        const CpBoardRef ref = {CP_BOARD_KIND_LABEL, i};
        if (label->layer < layers && !label->hidden
            && !is_without(without, ref, label->footprint)) {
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

/* Read the board without some objects. */
static bool read_board(CpMeasure *m, CpBoardBox box, const Without *without)
{
    const CpBoardSearch search = {all_layers(m), box};
    CpBoardRef ref = {CP_BOARD_KIND_NONE, 0U};
    cp_measure_reads_area(m, search.layers, box);
    cp_measure_reads(m, (unsigned)CP_MEASURE_READ_EDGE);
    cp_geom_shapes_clear(&m->others);
    m->room_count = 0U;
    while (cp_board_search_next(m->index, &search, &ref)) {
        CpBoardFacts facts;
        if (!cp_board_facts(m->index, ref, &facts) || is_without(without, ref, facts.footprint)) {
            continue;
        }
        const bool fits = ref.kind == CP_BOARD_KIND_ZONE ? add_rule_area(m, ref.index)
                                                         : add_copper(m, ref, &facts);
        if (!fits) {
            return false;
        }
    }
    return (bool)(add_texts(m, box, without) && add_parts(m, box, without));
}

/* ---- The copper of the edits ---------------------------------------------------------- */

bool cp_measure_edit_object(const CpMeasure *m, const CpMeasureEdit *edit, CpBoardRef *ref)
{
    const CpBoardRef none = {CP_BOARD_KIND_NONE, 0U};
    const bool track = (bool)(edit->kind == CP_MEASURE_EDIT_TRACK);
    *ref = none;
    if (track || edit->kind == CP_MEASURE_EDIT_VIA) {
        return (bool)(cp_board_net_find(m->index, edit->net) != CP_BOARD_NONE
                      && (!track || cp_board_layer_find(m->index, edit->layer)
                                        < (CpBoardLayer)m->index->copper_count));
    }
    return (bool)(cp_board_uuid_find(m->index, edit->uuid, ref) == 1U);
}

/* A new via or a new track. */
static bool add_new(CpMeasure *m, const CpMeasureEdit *edit)
{
    const bool via = (bool)(edit->kind == CP_MEASURE_EDIT_VIA);
    const CpBoardPoint points[2] = {edit->at, edit->end};
    const CpGeomShape shape = {points, via ? 1U : 2U, edit->width / 2, false};
    const CpBoardLayerSet layers = via ? all_layers(m)
        : cp_measure_layer_set(1U << cp_board_layer_find(m->index, edit->layer));
    const CpMeasureObstacle kind = {
        .layers = layers, .net = cp_board_net_find(m->index, edit->net), .hole = via};
    const uint32_t first = m->others.shape_count;
    return (bool)(cp_measure_add_shape(&m->others, &shape) && add_obstacles(m, first, &kind));
}

/* A track with its new width. */
static bool add_wider(CpMeasure *m, const CpMeasureEdit *edit, uint32_t track)
{
    const CpBoardRef ref = {CP_BOARD_KIND_TRACK, track};
    const CpBoardSegment *record = &m->index->tracks[track];
    const CpMeasureObstacle kind = {.layers = cp_measure_layer_set(1U << record->layer),
                                    .net = record->net};
    const uint32_t first = m->others.shape_count;
    if (!cp_measure_shapes(m, ref, record->layer, &m->others)) {
        return false;
    }
    for (uint32_t i = first; i < m->others.shape_count; ++i) {
        m->others.shapes[i].radius = edit->width / 2;
    }
    return add_obstacles(m, first, &kind);
}

/* The part has a text or a zone of its own on copper. Their new places are not known here. */
static bool has_more_copper(const CpMeasure *m, uint32_t part)
{
    const CpBoardFootprint *record = &m->index->footprints[part];
    const CpBoardLayer layers = (CpBoardLayer)m->index->copper_count;
    bool found = (bool)(record->zone_count > 0U);
    for (uint32_t i = 0U; !found && i < record->label_count; ++i) {
        const CpBoardLabel *label = &m->index->labels[record->first_label + i];
        found = (bool)(label->layer < layers && !label->hidden);
    }
    for (uint32_t i = 0U; !found && i < m->index->counts.others; ++i) {
        const CpBoardOther *other = &m->index->others[i];
        found = (bool)(other->footprint == part && cp_measure_has_copper(m->index, other));
    }
    return found;
}

/* All copper, all holes and the area of a part at its place on the board. */
static bool add_part(CpMeasure *m, uint32_t part)
{
    const CpBoardFootprint *record = &m->index->footprints[part];
    const CpBoardRef own = {CP_BOARD_KIND_FOOTPRINT, part};
    CpBoardFacts facts;
    bool good = (bool)!has_more_copper(m, part);
    for (uint32_t i = 0U; good && i < record->pad_count; ++i) {
        const CpBoardRef ref = {CP_BOARD_KIND_PAD, record->first_pad + i};
        good = (bool)(cp_board_facts(m->index, ref, &facts) && add_copper(m, ref, &facts));
    }
    for (uint32_t i = 0U; good && i < record->shape_count; ++i) {
        const CpBoardRef ref = {CP_BOARD_KIND_SHAPE, record->first_shape + i};
        const CpBoardShape *shape = &m->index->shapes[ref.index];
        if (shape->parent.kind == CP_BOARD_KIND_FOOTPRINT
            && shape->layer < (CpBoardLayer)m->index->copper_count) {
            good = (bool)(cp_board_facts(m->index, ref, &facts) && add_copper(m, ref, &facts));
        }
    }
    return (bool)(good && cp_board_facts(m->index, own, &facts)
                  && add_body(m, part, facts.layers));
}

/* A part or a via at its new place. */
static bool add_moved(CpMeasure *m, const CpMeasureEdit *edit, CpBoardRef ref)
{
    const uint32_t point = m->others.point_count;
    const uint32_t first = m->room_count;
    const bool via = (bool)(ref.kind == CP_BOARD_KIND_VIA);
    CpBoardFacts facts;
    if (!cp_board_facts(m->index, ref, &facts)
        || !(via ? add_copper(m, ref, &facts) : add_part(m, ref.index))) {
        return false;
    }
    const CpBoardPoint by = cp_measure_apart(via ? m->index->vias[ref.index].position
                                                 : m->index->footprints[ref.index].position,
                                             edit->at);
    for (uint32_t i = point; i < m->others.point_count; ++i) {
        m->others.points[i] = cp_measure_moved(m->others.points[i], by);
    }
    for (uint32_t i = first; i < m->room_count; ++i) {
        m->room[i].box.min = cp_measure_moved(m->room[i].box.min, by);
        m->room[i].box.max = cp_measure_moved(m->room[i].box.max, by);
    }
    return true;
}

bool cp_measure_room_edit(CpMeasure *m, uint32_t edit)
{
    const CpMeasureEdit *change = &m->fix.edits[edit];
    CpBoardRef ref;
    if (!cp_measure_edit_object(m, change, &ref)) {
        return false;
    }
    switch (change->kind) {
    case CP_MEASURE_EDIT_VIA:
    case CP_MEASURE_EDIT_TRACK:
        return add_new(m, change);
    case CP_MEASURE_EDIT_WIDTH:
        return (bool)(ref.kind == CP_BOARD_KIND_TRACK && add_wider(m, change, ref.index));
    case CP_MEASURE_EDIT_MOVE:
        return (bool)((ref.kind == CP_BOARD_KIND_VIA || ref.kind == CP_BOARD_KIND_FOOTPRINT)
                      && add_moved(m, change, ref));
    case CP_MEASURE_EDIT_DELETE:
    default:
        return true;
    }
}

bool cp_measure_room_edits(CpMeasure *m, const CpMeasureRoom *room)
{
    const CpBoardRef part = {CP_BOARD_KIND_FOOTPRINT, room->skip};
    Without without = {.count = 0U};
    bool good = true;
    for (uint32_t i = 0U; good && i < m->fix.count; ++i) {
        good = cp_measure_edit_object(m, &m->fix.edits[i], &without.refs[without.count]);
        without.count += without.refs[without.count].kind != CP_BOARD_KIND_NONE ? 1U : 0U;
    }
    if (room->skip != CP_BOARD_NONE) {
        without.refs[without.count] = part;
        without.count++;
    }
    good = (bool)(good && read_board(m, room->box, &without));
    for (uint32_t i = 0U; good && i < m->fix.count; ++i) {
        good = (bool)((room->edits & (1U << i)) == 0U || cp_measure_room_edit(m, i));
    }
    return good;
}

bool cp_measure_room_read(CpMeasure *m, CpBoardBox box, uint32_t skip)
{
    const CpMeasureRoom room = {box, skip, UINT32_MAX};
    return cp_measure_room_edits(m, &room);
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

/* The shape touches nothing of the room that blocks a part on these layers. */
static bool is_beside_parts(const CpMeasure *m, const CpGeomShape *shape, CpBoardLayerSet layers)
{
    CpBoardBox box = {{0, 0}, {0, 0}};
    if (cp_geom_box(shape, &box) != CP_GEOM_OK) {
        return false;
    }
    for (uint32_t i = 0U; i < m->room_count; ++i) {
        const CpMeasureObstacle *obstacle = &m->room[i];
        const bool blocks = (bool)(obstacle->part
            || (obstacle->keepout & (unsigned)CP_BOARD_KEEPOUT_FOOTPRINTS) != 0U);
        if (blocks && cp_measure_boxes_near(box, obstacle->box, 0)
            && cp_board_layer_overlap(obstacle->layers, layers)
            && is_nearer(m, obstacle, shape, 1)) {
            return false;
        }
    }
    return true;
}

bool cp_measure_room_part(const CpMeasure *m, const CpMeasureArea *area)
{
    const uint32_t layer = area->bottom ? m->index->copper_count - 1U : 0U;
    return (bool)(is_beside_parts(m, &area->shape, cp_measure_layer_set(1U << layer))
                  && on_board(m, &area->shape, 1));
}

bool cp_measure_room_hole(const CpMeasure *m, const CpGeomShape *shape)
{
    return is_beside_parts(m, shape, all_layers(m));
}
