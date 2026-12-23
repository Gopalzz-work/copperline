#include "measure_isolation.h"
#include "measure_piece.h"

/* Copper without a side in the space between the two sides.
 *
 * Such a piece makes the insulation shorter, because it conducts. A piece is between the two
 * sides if it is nearer to each side than the copper of the other side is at this place:
 *
 *     S1 |----------- width ----------| S2
 *        |--- d1 ---| piece |--- d2 ---|
 *
 * d2 is compared with the width at the nearest copper of S2, and d1 with the width at that of S1.
 * Thus a piece behind the copper of a side does not count, because it is farther away.
 *
 * CpMeasure.counted[1] has the copper of both sides, the first side first. CpMeasure.counted[0]
 * has the pieces, and from[i] is not 0 for a shape between the sides. */

enum {
    SAME = 1000 /* A shape at the edge of a side is not between the sides. */
};

typedef struct {
    uint32_t second; /* The first shape of the second side. */
    size_t compared;
} Barrier;

/* ---- One shape ----------------------------------------------------------------------- */

/* The nearest copper of one side. */
static bool nearest(const CpMeasure *m, const Barrier *barrier, const CpGeomShape *shape,
                    unsigned side, CpGeomGap *gap)
{
    const CpMeasureCounted *kept = &m->counted[1];
    const bool first = (bool)(side == (unsigned)CP_ISO_FIRST);
    const uint32_t start = first ? 0U : barrier->second;
    const uint32_t end = first ? barrier->second : kept->list.shape_count;
    const CpGeomGap none = {INT64_MAX, {0, 0}, {0, 0}};
    CpBoardBox box = {{0, 0}, {0, 0}};
    *gap = none;
    if (cp_geom_box(shape, &box) != CP_GEOM_OK) {
        return false;
    }
    for (uint32_t i = start; i < end; ++i) {
        CpGeomGap next = none;
        if (cp_measure_boxes_touch(cp_iso_reach(box, gap->distance), kept->boxes[i])
            && cp_geom_distance(shape, &kept->shapes[i], &next) == CP_GEOM_OK
            && next.distance < gap->distance) {
            *gap = next;
        }
    }
    return (bool)(gap->distance < INT64_MAX);
}

/* The width of the barrier at the nearest copper of a side is larger than the distance. */
static bool is_nearer(const CpMeasure *m, const Barrier *barrier, const CpGeomGap *gap,
                      unsigned other)
{
    const CpGeomShape point = {&gap->to, 1U, 0, false};
    CpGeomGap width = {0, {0, 0}, {0, 0}};
    return (bool)(nearest(m, barrier, &point, other, &width)
                  && gap->distance + (int64_t)SAME <= width.distance);
}

/* at is the point of the shape that is nearest to the second side. */
static bool is_between(const CpMeasure *m, const Barrier *barrier, const CpGeomShape *shape,
                       CpBoardPoint *at)
{
    CpGeomGap one = {0, {0, 0}, {0, 0}};
    CpGeomGap two = {0, {0, 0}, {0, 0}};
    if (!nearest(m, barrier, shape, (unsigned)CP_ISO_SECOND, &two)
        || !is_nearer(m, barrier, &two, (unsigned)CP_ISO_FIRST)
        || !nearest(m, barrier, shape, (unsigned)CP_ISO_FIRST, &one)
        || !is_nearer(m, barrier, &one, (unsigned)CP_ISO_SECOND)) {
        return false;
    }
    *at = two.from;
    return true;
}

/* ---- The copper without a side ------------------------------------------------------- */

static uint32_t net_of(const CpMeasure *m, CpBoardRef ref)
{
    CpBoardFacts facts;
    return cp_board_facts(m->index, ref, &facts) ? facts.net : CP_BOARD_NONE;
}

/* One of the shapes of the object is between the sides. */
static bool object_between(CpMeasure *m, Barrier *barrier, CpBoardRef ref)
{
    CpBoardPoint at = {0, 0};
    bool between = false;
    cp_geom_shapes_clear(&m->shapes);
    if (!cp_measure_all_shapes(m, ref, &m->shapes)) {
        return false;
    }
    for (uint32_t i = 0U; !between && i < m->shapes.shape_count; ++i) {
        barrier->compared++;
        between = is_between(m, barrier, &m->shapes.shapes[i], &at);
    }
    return between;
}

/* Step through the objects without a side. */
static bool object_next(CpMeasure *m, CpBoardRef *ref)
{
    static const CpBoardBox all = {{INT32_MIN, INT32_MIN}, {INT32_MAX, INT32_MAX}};
    const CpBoardSearch search = {cp_measure_layer_set(cp_measure_all_layers(m)), all};
    while (cp_board_search_next(m->index, &search, ref)) {
        if (cp_iso_side_of(m, *ref) == 0U) {
            return true;
        }
    }
    return false;
}

/* Add the object on all layers to the pieces. */
static void add_object(CpMeasure *m, CpBoardRef ref)
{
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        (void)cp_piece_add(m, ref, (CpBoardLayer)i, NULL);
    }
}

/* All copper of a net with an object between the sides is a part of the pieces: a trace can go
 * out of the space and come back. CpMeasure.joined marks these nets before it has the pieces. */
static void read_pieces(CpMeasure *m, Barrier *barrier)
{
    CpBoardRef ref = {CP_BOARD_KIND_NONE, 0U};
    cp_piece_clear(m);
    for (uint32_t i = 0U; i < m->index->net_count; ++i) {
        m->joined[i] = 0U;
    }
    while (object_next(m, &ref)) {
        const uint32_t net = net_of(m, ref);
        const bool known = (bool)(net != CP_BOARD_NONE && m->joined[net] != 0U);
        if (known || !object_between(m, barrier, ref)) {
            continue;
        }
        if (net == CP_BOARD_NONE) {
            add_object(m, ref);
        } else {
            m->joined[net] = 1U;
        }
    }
    const CpBoardRef start = {CP_BOARD_KIND_NONE, 0U};
    ref = start;
    while (object_next(m, &ref)) {
        const uint32_t net = net_of(m, ref);
        if (net != CP_BOARD_NONE && m->joined[net] != 0U) {
            add_object(m, ref);
        }
    }
}

/* ---- Text on copper ------------------------------------------------------------------ */

/* A text on copper that is possibly between the sides. Its letters have no outline in the
 * index. */
static bool text_between(const CpMeasure *m, const Barrier *barrier)
{
    const CpBoardLayerSet layers = cp_measure_layer_set(cp_measure_all_layers(m));
    static const CpBoardBox nowhere = {{INT32_MAX, INT32_MAX}, {INT32_MAX, INT32_MAX}};
    bool found = cp_measure_text_near(m, layers, nowhere);
    for (uint32_t i = 0U; !found && i < m->index->counts.labels; ++i) {
        const CpBoardLabel *label = &m->index->labels[i];
        if (label->hidden || !cp_board_layer_has(layers, label->layer)) {
            continue;
        }
        const CpBoardBox box = cp_measure_text_box(m->index, label);
        const int64_t reach = (int64_t)box.max.x - label->position.x;
        const int64_t most = (int64_t)CP_GEOM_MAX_RADIUS_NM;
        const CpGeomShape circle = {&label->position, 1U, (int32_t)(reach < most ? reach : most),
                                    false};
        CpBoardPoint at = {0, 0};
        found = is_between(m, barrier, &circle, &at);
    }
    return found;
}

/* ---- The rule ------------------------------------------------------------------------ */

static bool read_sides(CpMeasure *m, Barrier *barrier)
{
    static const CpBoardBox all = {{INT32_MIN, INT32_MIN}, {INT32_MAX, INT32_MAX}};
    CpIsoSearch search = {all, cp_measure_all_layers(m), (unsigned)CP_ISO_FIRST, false};
    CpMeasureCounted *list = &m->counted[1];
    cp_iso_clear(list);
    if (!cp_iso_read_copper(m, list, &search)) {
        return false;
    }
    barrier->second = list->list.shape_count;
    search.side = (unsigned)CP_ISO_SECOND;
    if (!cp_iso_read_copper(m, list, &search)) {
        return false;
    }
    if (barrier->second == 0U || barrier->second == list->list.shape_count) {
        cp_measure_incomplete(m, "One side has no copper.");
        return false;
    }
    return true;
}

/* The first shape of the piece that is between the sides, or CP_BOARD_NONE. */
static uint32_t between_in(const CpMeasure *m, uint32_t piece)
{
    const CpMeasureCounted *kept = &m->counted[0];
    for (uint32_t i = 0U; i < kept->list.shape_count; ++i) {
        if (kept->from[i] > 0.0 && cp_piece_has(m, piece, i)) {
            return i;
        }
    }
    return CP_BOARD_NONE;
}

static void place_piece(CpMeasure *m, const Barrier *barrier, uint32_t shape, bool first)
{
    const CpMeasureCounted *kept = &m->counted[0];
    CpMeasurePlace place = {{0, 0}, kept->layers[shape], kept->refs[shape],
                            {CP_BOARD_KIND_NONE, 0U}};
    (void)is_between(m, barrier, &kept->shapes[shape], &place.at);
    cp_measure_place(m, &place);
    if (first) {
        cp_measure_say_object(m, kept->refs[shape]);
        cp_measure_say(m, " on ");
        cp_measure_say_layer(m, kept->layers[shape]);
        cp_measure_say(m, " is between the two sides and has no side.");
    }
}

static size_t count_pieces(CpMeasure *m, const Barrier *barrier)
{
    CpMeasureCounted *kept = &m->counted[0];
    size_t pieces = 0U;
    for (uint32_t i = 0U; i < kept->list.shape_count; ++i) {
        CpBoardPoint at = {0, 0};
        kept->from[i] = is_between(m, barrier, &kept->shapes[i], &at) ? 1.0 : 0.0;
    }
    if (!cp_piece_join(m)) {
        cp_measure_incomplete(m, "There are too many pieces of copper to count them.");
        return 1U;
    }
    for (uint32_t i = 0U; cp_piece_next(m, &i); ++i) {
        const uint32_t shape = between_in(m, i);
        if (shape != CP_BOARD_NONE) {
            place_piece(m, barrier, shape, (bool)(pieces == 0U));
            pieces++;
        }
    }
    return pieces;
}

void cp_iso_bridges(CpMeasure *m)
{
    Barrier barrier = {0U, 0U};
    cp_measure_reads(m, (unsigned)CP_MEASURE_READ_ALL);
    if (!cp_iso_read_sides(m) || !read_sides(m, &barrier)) {
        return;
    }
    read_pieces(m, &barrier);
    /* The space between the sides was examined, also if there is nothing in it. */
    cp_measure_examined(m, barrier.compared + 1U);
    const size_t pieces = count_pieces(m, &barrier);
    cp_measure_count(m, pieces);
    if (text_between(m, &barrier)) {
        cp_measure_incomplete(m, "A text on copper is possibly between the two sides.");
    }
    if (pieces == 0U && !m->answer->value.incomplete) {
        cp_measure_say(m, "No copper without a side is between the two sides.");
    }
}
