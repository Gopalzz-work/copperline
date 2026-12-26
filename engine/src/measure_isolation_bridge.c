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
 * d2 is compared with the width at the nearest copper of S2, and d1 with the width at that of S1. The
 * two distances can be those of two objects, if all copper of the piece connects.
 * Thus a piece behind the copper of a side does not count, because it is farther away.
 *
 * CpMeasure.counted[1] has the copper of both sides, the first side first. CpMeasure.counted[0]
 * has the pieces, and from[i] has the bits of nearer_sides. */

enum {
    SAME = 1000 /* A shape at the edge of a side is not between the sides. */
};

typedef struct {
    uint32_t second; /* The first shape of the second side. */
    size_t compared;
} Barrier;

/* ---- One shape ----------------------------------------------------------------------- */

/* The nearest copper of one side. */
static bool nearest(const CpMeasure *m, const Barrier *barrier, const CpIsoOutline *outline,
                    unsigned side, CpGeomGap *gap)
{
    const bool first = (bool)(side == (unsigned)CP_ISO_FIRST);
    const CpIsoRange range = {1U, first ? 0U : barrier->second,
                              first ? barrier->second : m->counted[1].list.shape_count};
    CpIsoGap best = {.gap = {.distance = INT64_MAX}};
    const bool good = cp_iso_nearest_in(m, outline, range, &best);
    *gap = best.gap;
    return (bool)(good && best.found);
}

/* The width of the barrier at the nearest copper of a side is larger than the distance. */
static bool is_nearer(const CpMeasure *m, const Barrier *barrier, const CpGeomGap *gap,
                      unsigned other)
{
    const CpGeomShape point = {&gap->to, 1U, 0, false};
    const CpIsoOutline outline = {&point, {gap->to, gap->to}, CP_BOARD_NONE};
    CpGeomGap width = {0, {0, 0}, {0, 0}};
    return (bool)(nearest(m, barrier, &outline, other, &width)
                  && gap->distance + (int64_t)SAME <= width.distance);
}

/* A bit for each side to which the shape is nearer than the copper of the other side is there. at is the
 * point of the shape that is nearest to the second side. */
static unsigned nearer_sides(CpMeasure *m, const Barrier *barrier, const CpGeomShape *shape,
                             CpBoardPoint *at)
{
    CpGeomGap one = {0, {0, 0}, {0, 0}};
    CpGeomGap two = {0, {0, 0}, {0, 0}};
    CpBoardBox box = {{0, 0}, {0, 0}};
    unsigned sides = 0U;
    if (cp_geom_box(shape, &box) != CP_GEOM_OK) {
        return 0U;
    }
    const CpIsoOutline outline = cp_iso_outline(m, shape, box);
    if (nearest(m, barrier, &outline, (unsigned)CP_ISO_SECOND, &two)
        && is_nearer(m, barrier, &two, (unsigned)CP_ISO_FIRST)) {
        sides |= (unsigned)CP_ISO_SECOND;
        *at = two.from;
    }
    if (nearest(m, barrier, &outline, (unsigned)CP_ISO_FIRST, &one)
        && is_nearer(m, barrier, &one, (unsigned)CP_ISO_SECOND)) {
        sides |= (unsigned)CP_ISO_FIRST;
    }
    return sides;
}

/* ---- The copper without a side ------------------------------------------------------- */

static uint32_t net_of(const CpMeasure *m, CpBoardRef ref)
{
    CpBoardFacts facts;
    return cp_board_facts(m->index, ref, &facts) ? facts.net : CP_BOARD_NONE;
}

/* The sides of nearer_sides for all shapes of the object. */
static unsigned sides_of_object(CpMeasure *m, Barrier *barrier, CpBoardRef ref)
{
    CpBoardPoint at = {0, 0};
    unsigned sides = 0U;
    cp_geom_shapes_clear(&m->shapes);
    if (!cp_iso_shapes(m, ref, cp_measure_all_layers(m), &m->shapes, NULL)) {
        return 0U;
    }
    for (uint32_t i = 0U; sides != (unsigned)CP_ISO_BOTH && i < m->shapes.shape_count; ++i) {
        barrier->compared++;
        sides |= nearer_sides(m, barrier, &m->shapes.shapes[i], &at);
    }
    return sides;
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
static bool add_object(CpMeasure *m, CpBoardRef ref)
{
    bool good = true;
    for (uint32_t i = 0U; good && i < m->index->copper_count; ++i) {
        good = cp_piece_add(m, ref, (CpBoardLayer)i, NULL);
    }
    return good;
}

/* Copper of two nets can touch: a net tie, or a drawing without a net. */
static bool has_ties(const CpMeasure *m)
{
    bool found = false;
    for (uint32_t i = 0U; !found && i < m->index->counts.footprints; ++i) {
        found = m->index->footprints[i].net_tie;
    }
    return found;
}

/* A piece is possibly between the sides if its net has copper that is nearer to the first side and
 * copper that is nearer to the second one. It can be the same object or not: a division of a track has
 * no effect. All copper without a net is like one net here. If copper of two nets can touch, each net
 * that is nearer to one side counts. CpMeasure.joined marks these nets before it has the pieces. */
static bool read_pieces(CpMeasure *m, Barrier *barrier)
{
    CpBoardRef ref = {CP_BOARD_KIND_NONE, 0U};
    unsigned loose = 0U;
    cp_piece_clear(m);
    for (uint32_t i = 0U; i < m->index->net_count; ++i) {
        m->joined[i] = 0U;
    }
    while (object_next(m, &ref)) {
        const uint32_t net = net_of(m, ref);
        const unsigned known = net == CP_BOARD_NONE ? loose : m->joined[net];
        const unsigned sides = known == (unsigned)CP_ISO_BOTH
            ? known : known | sides_of_object(m, barrier, ref);
        if (net == CP_BOARD_NONE) {
            loose = sides;
        } else {
            m->joined[net] = sides;
        }
    }
    const CpBoardRef start = {CP_BOARD_KIND_NONE, 0U};
    const unsigned least = loose != 0U || has_ties(m) ? 1U : (unsigned)CP_ISO_BOTH;
    ref = start;
    while (object_next(m, &ref)) {
        const uint32_t net = net_of(m, ref);
        const unsigned sides = net == CP_BOARD_NONE ? loose : m->joined[net];
        if (sides >= least && !add_object(m, ref)) {
            return false;
        }
    }
    return true;
}

/* ---- Text on copper ------------------------------------------------------------------ */

/* A text on copper that is possibly between the sides. Its letters have no outline in the
 * index. */
static bool text_between(CpMeasure *m, const Barrier *barrier)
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
        found = (bool)(nearer_sides(m, barrier, &circle, &at) == (unsigned)CP_ISO_BOTH);
    }
    return found;
}

/* ---- The rule ------------------------------------------------------------------------ */

static bool read_sides(CpMeasure *m, Barrier *barrier)
{
    static const CpBoardBox all = {{INT32_MIN, INT32_MIN}, {INT32_MAX, INT32_MAX}};
    CpIsoSearch search = {all, cp_measure_all_layers(m), (unsigned)CP_ISO_FIRST, false, false};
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
    m->blocks.count = 0U;
    cp_iso_group(m, 1U);
    return true;
}

/* A shape of the piece for its place, or CP_BOARD_NONE if the piece is not between the sides. A shape
 * that is nearer to both sides comes first, and then one that is nearer to the second side. */
static uint32_t between_in(const CpMeasure *m, uint32_t piece)
{
    const CpMeasureCounted *kept = &m->counted[0];
    unsigned sides = 0U;
    unsigned best = 0U;
    uint32_t shape = CP_BOARD_NONE;
    for (uint32_t i = 0U; i < kept->list.shape_count; ++i) {
        const unsigned own = (unsigned)kept->from[i];
        if (own != 0U && cp_piece_has(m, piece, i)) {
            sides |= own;
            shape = own > best ? i : shape;
            best = own > best ? own : best;
        }
    }
    return sides == (unsigned)CP_ISO_BOTH ? shape : CP_BOARD_NONE;
}

static void place_piece(CpMeasure *m, const Barrier *barrier, uint32_t shape, bool first)
{
    const CpMeasureCounted *kept = &m->counted[0];
    CpMeasurePlace place = {{0, 0}, kept->layers[shape], kept->refs[shape],
                            {CP_BOARD_KIND_NONE, 0U}};
    (void)nearer_sides(m, barrier, &kept->shapes[shape], &place.at);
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
        kept->from[i] = (double)nearer_sides(m, barrier, &kept->shapes[i], &at);
    }
    if (!cp_piece_join(m)) {
        cp_measure_give_up(m, "There are too many pieces of copper to count them.");
        return 0U;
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
    if (!read_pieces(m, &barrier)) {
        cp_measure_give_up(m, "The pieces of copper are not all known.");
        return;
    }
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
