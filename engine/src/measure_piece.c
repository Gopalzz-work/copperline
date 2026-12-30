#include "measure_piece.h"

/* Pieces of copper in an area. CpMeasure.joined has the number of the first shape of each
 * piece, or of a shape nearer to it. */

enum {
    SHAPES_MAX = 8192 /* More shapes are not compared with each other. */
};

bool cp_piece_shapes(CpMeasure *m, CpBoardRef ref, CpBoardLayer layer, CpGeomShapes *list)
{
    const uint32_t first = list->shape_count;
    if (!cp_measure_shapes(m, ref, layer, list)) {
        return false;
    }
    if (list->shape_count == first && ref.kind != CP_BOARD_KIND_ZONE && !cp_measure_add_wall(m, ref, layer, list)) {
        cp_measure_geom_failed(m, CP_GEOM_FULL);
        return false;
    }
    return true;
}

void cp_piece_clear(CpMeasure *m)
{
    CpMeasureCounted *kept = &m->counted[0];
    const CpGeomShapes list = {
        .shapes = kept->shapes, .shape_capacity = (uint32_t)CP_MEASURE_COUNTED,
        .points = kept->points, .point_capacity = (uint32_t)CP_MEASURE_COUNTED_POINTS};
    kept->list = list;
}

bool cp_piece_add(CpMeasure *m, CpBoardRef ref, CpBoardLayer layer, const CpGeomShape *area)
{
    CpMeasureCounted *kept = &m->counted[0];
    uint32_t count = kept->list.shape_count;
    const uint32_t first = count;
    if (!cp_piece_shapes(m, ref, layer, &kept->list)) {
        kept->list.shape_count = first;
        return false;
    }
    for (uint32_t i = first; i < kept->list.shape_count; ++i) {
        CpGeomGap gap = {0, {0, 0}, {0, 0}};
        const CpGeomStatus status = area == NULL ? CP_GEOM_OK
                                                 : cp_geom_distance(&kept->shapes[i], area, &gap);
        if (status != CP_GEOM_OK) {
            cp_measure_geom_failed(m, status);
            kept->list.shape_count = count;
            return false;
        }
        if (gap.distance == 0) {
            kept->shapes[count] = kept->shapes[i];
            kept->refs[count] = ref;
            kept->layers[count] = layer;
            (void)cp_geom_box(&kept->shapes[count], &kept->boxes[count]);
            count++;
        }
    }
    kept->list.shape_count = count;
    return true;
}

static uint32_t root_of(const CpMeasure *m, uint32_t shape)
{
    uint32_t root = shape;
    while (m->joined[root] != root) {
        root = m->joined[root];
    }
    return root;
}

/* Two shapes. */
typedef struct {
    uint32_t one;
    uint32_t two;
} Pair;

/* The net and the net tie part of a shape. */
typedef struct {
    uint32_t net;
    uint32_t tie; /* Or CP_BOARD_NONE. */
} Owner;

static Owner owner_of(const CpMeasure *m, uint32_t shape)
{
    CpBoardFacts facts;
    Owner owner = {CP_BOARD_NONE, CP_BOARD_NONE};
    if (cp_board_facts(m->index, m->counted[0].refs[shape], &facts)) {
        owner.net = facts.net;
        owner.tie = facts.footprint != CP_BOARD_NONE && m->index->footprints[facts.footprint].net_tie
            ? facts.footprint : CP_BOARD_NONE;
    }
    return owner;
}

/* Copper that touches is connected if it has one net, if a drawing without a net is a part of it, or if
 * both are in one net tie. Other copper of two nets that touches is an error of the board. */
static bool can_connect(const CpMeasure *m, Pair pair)
{
    const Owner one = owner_of(m, pair.one);
    const Owner two = owner_of(m, pair.two);
    return (bool)(one.net == two.net || one.net == CP_BOARD_NONE || two.net == CP_BOARD_NONE
                  || (one.tie == two.tie && one.tie != CP_BOARD_NONE));
}

/* Copper on one layer that touches. */
static bool is_touching(const CpMeasure *m, Pair pair)
{
    const CpMeasureCounted *kept = &m->counted[0];
    CpGeomGap gap = {0, {0, 0}, {0, 0}};
    return (bool)(kept->layers[pair.one] == kept->layers[pair.two]
                  && cp_measure_boxes_touch(kept->boxes[pair.one], kept->boxes[pair.two])
                  && can_connect(m, pair)
                  && cp_geom_distance(&kept->shapes[pair.one], &kept->shapes[pair.two], &gap)
                         == CP_GEOM_OK
                  && gap.distance == 0);
}

/* Two layers of one via, or of one pad with a plated hole. */
static bool is_through(const CpMeasure *m, Pair pair)
{
    const CpBoardRef one = m->counted[0].refs[pair.one];
    const CpBoardRef two = m->counted[0].refs[pair.two];
    CpGeomLink link;
    return (bool)(one.kind == two.kind && one.index == two.index
                  && cp_geom_board_link(m->index, one, &link));
}

/* The smallest number stays. */
static void join(CpMeasure *m, Pair pair)
{
    const uint32_t first = root_of(m, pair.one);
    const uint32_t second = root_of(m, pair.two);
    m->joined[first < second ? second : first] = first < second ? first : second;
}

/* Join a shape with those that come before it. */
static void join_before(CpMeasure *m, uint32_t shape)
{
    for (uint32_t i = 0U; i < shape; ++i) {
        const Pair pair = {shape, i};
        if (is_through(m, pair) || is_touching(m, pair)) {
            join(m, pair);
        }
    }
}

bool cp_piece_join(CpMeasure *m)
{
    const uint32_t count = m->counted[0].list.shape_count;
    for (uint32_t i = 0U; i < count; ++i) {
        m->joined[i] = i;
    }
    if (count > (uint32_t)SHAPES_MAX) {
        return false;
    }
    for (uint32_t i = 0U; i < count; ++i) {
        join_before(m, i);
    }
    return true;
}

bool cp_piece_next(const CpMeasure *m, uint32_t *shape)
{
    while (*shape < m->counted[0].list.shape_count && root_of(m, *shape) != *shape) {
        *shape += 1U;
    }
    return (bool)(*shape < m->counted[0].list.shape_count);
}

bool cp_piece_has(const CpMeasure *m, uint32_t piece, uint32_t shape)
{
    return (bool)(root_of(m, shape) == root_of(m, piece));
}
