#include "measure_piece.h"

/* Pieces of copper in an area. CpMeasure.joined has the number of the first shape of each
 * piece, or of a shape nearer to it. */

enum {
    SHAPES_MAX = 512 /* More shapes are not compared with each other. */
};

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
    if (!cp_measure_shapes(m, ref, layer, &kept->list)) {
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

static bool is_via(const CpMeasure *m, uint32_t shape)
{
    return (bool)(m->counted[0].refs[shape].kind == CP_BOARD_KIND_VIA);
}

static uint32_t net_of(const CpMeasure *m, uint32_t shape)
{
    CpBoardFacts facts;
    return cp_board_facts(m->index, m->counted[0].refs[shape], &facts) ? facts.net : CP_BOARD_NONE;
}

/* Two shapes. */
typedef struct {
    uint32_t one;
    uint32_t two;
} Pair;

/* Copper of one net on one layer that touches. */
static bool is_touching(const CpMeasure *m, Pair pair)
{
    const CpMeasureCounted *kept = &m->counted[0];
    CpGeomGap gap = {0, {0, 0}, {0, 0}};
    return (bool)(kept->layers[pair.one] == kept->layers[pair.two]
                  && net_of(m, pair.one) == net_of(m, pair.two)
                  && cp_geom_distance(&kept->shapes[pair.one], &kept->shapes[pair.two], &gap)
                         == CP_GEOM_OK
                  && gap.distance == 0);
}

static bool same_via(const CpMeasure *m, Pair pair)
{
    return (bool)(is_via(m, pair.one) && is_via(m, pair.two)
                  && m->counted[0].refs[pair.one].index == m->counted[0].refs[pair.two].index);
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
        if (same_via(m, pair)
            || (!is_via(m, shape) && !is_via(m, i) && is_touching(m, pair))) {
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

/* A shape of a via touches other copper of its net. */
static bool touches_piece(const CpMeasure *m, uint32_t shape)
{
    bool touches = false;
    for (uint32_t i = 0U; !touches && i < m->counted[0].list.shape_count; ++i) {
        const Pair pair = {shape, i};
        touches = (bool)(!is_via(m, i) && is_touching(m, pair));
    }
    return touches;
}

/* One of the shapes of the via belongs to a piece. */
static bool has_piece(const CpMeasure *m, uint32_t via)
{
    bool found = false;
    for (uint32_t i = 0U; !found && i < m->counted[0].list.shape_count; ++i) {
        const Pair pair = {via, i};
        found = (bool)(same_via(m, pair) && touches_piece(m, i));
    }
    return found;
}

bool cp_piece_next(const CpMeasure *m, uint32_t *shape)
{
    while (*shape < m->counted[0].list.shape_count) {
        if (root_of(m, *shape) == *shape && (!is_via(m, *shape) || !has_piece(m, *shape))) {
            return true;
        }
        *shape += 1U;
    }
    return false;
}

bool cp_piece_has(const CpMeasure *m, uint32_t piece, uint32_t shape)
{
    const uint32_t root = root_of(m, piece);
    bool has = (bool)(root_of(m, shape) == root);
    for (uint32_t i = 0U; !has && is_via(m, shape) && i < m->counted[0].list.shape_count; ++i) {
        const Pair pair = {shape, i};
        has = (bool)(root_of(m, i) == root && !is_via(m, i) && is_touching(m, pair));
    }
    return has;
}
