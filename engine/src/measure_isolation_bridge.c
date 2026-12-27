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
static bool can_touch(CpMeasure *m)
{
    CpBoardRef ref = {CP_BOARD_KIND_NONE, 0U};
    bool found = false;
    for (uint32_t i = 0U; !found && i < m->index->counts.footprints; ++i) {
        found = m->index->footprints[i].net_tie;
    }
    while (!found && object_next(m, &ref)) {
        found = (bool)(net_of(m, ref) == CP_BOARD_NONE);
    }
    return found;
}

/* A piece is possibly between the sides if its net has copper that is nearer to the first side and
 * copper that is nearer to the second one. It can be the same object or not: a division of a track has
 * no effect. CpMeasure.joined has these sides of each net, before it has the pieces. */
static void find_sides(CpMeasure *m, Barrier *barrier)
{
    CpBoardRef ref = {CP_BOARD_KIND_NONE, 0U};
    for (uint32_t i = 0U; i < m->index->net_count; ++i) {
        m->joined[i] = 0U;
    }
    while (object_next(m, &ref)) {
        const uint32_t net = net_of(m, ref);
        m->joined[net] |= m->joined[net] == (uint32_t)CP_ISO_BOTH
            ? 0U : (uint32_t)sides_of_object(m, barrier, ref);
    }
}

/* If copper of two nets can touch, a piece can go from one side to the other through nets that are not near
 * a side, at any distance. So all copper without a side counts then. */
static bool read_pieces(CpMeasure *m, Barrier *barrier, bool all)
{
    CpBoardRef ref = {CP_BOARD_KIND_NONE, 0U};
    if (!all) {
        find_sides(m, barrier);
    }
    cp_piece_clear(m);
    while (object_next(m, &ref)) {
        const bool wanted = (bool)(all || m->joined[net_of(m, ref)] == (uint32_t)CP_ISO_BOTH);
        if (wanted && !add_object(m, ref)) {
            return false;
        }
    }
    barrier->compared += m->counted[0].list.shape_count;
    return true;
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

/* The number of pieces between the sides. say adds their places to the answer. */
static size_t count_pieces(CpMeasure *m, const Barrier *barrier, bool say)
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
        if (shape != CP_BOARD_NONE && say) {
            place_piece(m, barrier, shape, (bool)(pieces == 0U));
        }
        pieces += shape != CP_BOARD_NONE ? 1U : 0U;
    }
    return pieces;
}

/* A counterbore cuts copper of a side. The bits of a shape can only change if this is the copper that is
 * nearest to the shape, or copper of the other side that is as near to this place as the barrier is wide. */
static bool changes_bits(const CpMeasure *m, const Barrier *barrier, const CpIsoOutline *shape,
                         const CpMeasureStrange *cut)
{
    static const unsigned both[2] = {(unsigned)CP_ISO_FIRST, (unsigned)CP_ISO_SECOND};
    const unsigned own = cp_iso_side(m, cut->net);
    bool found = false;
    for (int i = 0; !found && i < 2; ++i) {
        CpGeomGap gap = {0, {0, 0}, {0, 0}};
        CpGeomGap width = {0, {0, 0}, {0, 0}};
        if (!nearest(m, barrier, shape, both[i], &gap)) {
            continue; /* read_sides found copper of both sides. */
        }
        const CpBoardBox place = {gap.to, gap.to};
        const CpGeomShape point = {&gap.to, 1U, 0, false};
        const CpIsoOutline outline = {&point, place, CP_BOARD_NONE};
        const bool has_width = nearest(m, barrier, &outline, both[1 - i], &width);
        const int64_t far = own == both[i] || !has_width ? 0 : width.distance;
        found = cp_measure_boxes_touch(cp_measure_larger_box(place, far), cut->box);
    }
    return found;
}

static bool changes_object(CpMeasure *m, const Barrier *barrier, CpBoardRef ref,
                           const CpMeasureStrange *cut)
{
    bool found = false;
    cp_geom_shapes_clear(&m->shapes);
    if (!cp_iso_shapes(m, ref, cp_measure_all_layers(m), &m->shapes, NULL)) {
        return true;
    }
    for (uint32_t i = 0U; !found && i < m->shapes.shape_count; ++i) {
        CpBoardBox box = {{0, 0}, {0, 0}};
        if (cp_geom_box(&m->shapes.shapes[i], &box) == CP_GEOM_OK) {
            const CpIsoOutline outline = cp_iso_outline(m, &m->shapes.shapes[i], box);
            found = changes_bits(m, barrier, &outline, cut);
        }
    }
    return found;
}

/* Look at each counterbore that cuts copper of a side, also for objects that are not between the sides. */
static void check_cuts(CpMeasure *m, const Barrier *barrier)
{
    for (uint32_t i = 0U; i < m->stranges.count; ++i) {
        const CpMeasureStrange *cut = &m->stranges.list[i];
        CpBoardRef ref = {CP_BOARD_KIND_NONE, 0U};
        const bool wanted = (bool)(cut->kind == (unsigned)CP_MEASURE_STRANGE_CUT
                                   && cp_iso_side(m, cut->net) != 0U);
        while (wanted && (m->unknown & (unsigned)CP_MEASURE_STRANGE_CUT) == 0U && object_next(m, &ref)) {
            m->unknown |= changes_object(m, barrier, ref, cut) ? (unsigned)CP_MEASURE_STRANGE_CUT : 0U;
        }
    }
}

/* A text, a hatched drawing or a zone without a fill can have copper anywhere in its box. If the number of
 * pieces is then different, it is not known. */
static void check_strange(CpMeasure *m, const Barrier *barrier, size_t pieces)
{
    bool full = false;
    const unsigned kinds = cp_iso_add_strange(m, &full);
    if (kinds != 0U && (full || count_pieces(m, barrier, false) != pieces)) {
        cp_measure_unknown(m, kinds, "A text, a hatched drawing or a zone without a fill is possibly "
                                     "between the two sides.");
    }
}

void cp_iso_bridges(CpMeasure *m)
{
    Barrier barrier = {0U, 0U};
    m->quiet = true; /* See check_strange. */
    cp_measure_reads(m, (unsigned)CP_MEASURE_READ_ALL);
    if (!cp_iso_read_sides(m) || !read_sides(m, &barrier)) {
        return;
    }
    if (!read_pieces(m, &barrier, can_touch(m))) {
        cp_measure_give_up(m, "The pieces of copper are not all known.");
        return;
    }
    /* The space between the sides was examined, also if there is nothing in it. */
    cp_measure_examined(m, barrier.compared + 1U);
    const size_t pieces = count_pieces(m, &barrier, true);
    cp_measure_count(m, pieces);
    check_cuts(m, &barrier);
    check_strange(m, &barrier, pieces);
    if (pieces == 0U && !m->answer->value.incomplete) {
        cp_measure_say(m, "No copper without a side is between the two sides.");
    }
}

/* ---- A zone without a fill ------------------------------------------------------------- */

/* The first shape of the second side in CpMeasure.counted[1]. */
static Barrier barrier_of(CpMeasure *m)
{
    const CpMeasureCounted *list = &m->counted[1];
    Barrier barrier = {0U, 0U};
    while (barrier.second < list->list.shape_count
           && cp_iso_side_of(m, list->refs[barrier.second]) != (unsigned)CP_ISO_SECOND) {
        barrier.second++;
    }
    return barrier;
}

bool cp_iso_pieces_start(CpMeasure *m)
{
    Barrier barrier = barrier_of(m);
    if (!read_pieces(m, &barrier, true)) {
        return false;
    }
    (void)count_pieces(m, &barrier, false);
    return (bool)!m->no_value;
}

/* The copper of the zone can be nearer to the shape than the other copper of its side, or it can make the barrier
 * narrower at this place. */
static bool changes_shape(CpMeasure *m, const Barrier *barrier, const CpMeasureStrange *zone, uint32_t shape)
{
    const CpMeasureCounted *kept = &m->counted[0];
    const unsigned own = cp_iso_side(m, zone->net);
    const unsigned other = (unsigned)CP_ISO_BOTH - own;
    CpGeomGap near = {0, {0, 0}, {0, 0}};
    CpGeomGap far = {0, {0, 0}, {0, 0}};
    CpGeomGap width = {0, {0, 0}, {0, 0}};
    const CpIsoOutline outline = cp_iso_outline(m, &kept->shapes[shape], kept->boxes[shape]);
    if (!nearest(m, barrier, &outline, own, &near) || !nearest(m, barrier, &outline, other, &far)) {
        return true;
    }
    if (cp_measure_box_gap(zone->box, kept->boxes[shape]) <= (double)near.distance + (double)SAME) {
        return true;
    }
    const CpBoardBox place = {far.to, far.to};
    const CpGeomShape point = {&far.to, 1U, 0, false};
    const CpIsoOutline end = {&point, place, CP_BOARD_NONE};
    return (bool)(!nearest(m, barrier, &end, own, &width)
                  || cp_measure_box_gap(zone->box, place) <= (double)width.distance);
}

/* A new zone of one side only makes the barrier narrower. So a piece that is behind all copper of the other side stays
 * there, and it is not between the sides. */
bool cp_iso_pieces_change(CpMeasure *m, const CpMeasureStrange *zone, unsigned side)
{
    const CpMeasureCounted *kept = &m->counted[0];
    const unsigned other = (unsigned)CP_ISO_BOTH - side;
    const Barrier barrier = barrier_of(m);
    bool found = false;
    for (uint32_t piece = 0U; !found && cp_piece_next(m, &piece); ++piece) {
        bool nearer = false;
        for (uint32_t i = 0U; !nearer && i < kept->list.shape_count; ++i) {
            nearer = (bool)(((unsigned)kept->from[i] & other) != 0U && cp_piece_has(m, piece, i));
        }
        for (uint32_t i = 0U; nearer && !found && i < kept->list.shape_count; ++i) {
            found = (bool)(cp_piece_has(m, piece, i) && changes_shape(m, &barrier, zone, i));
        }
    }
    return found;
}

/* The bits of nearer_sides for all copper that can be in the box. The copper can be only in a part of the box, so each
 * part has its own bits. */
static unsigned bits_of_box(CpMeasure *m, const Barrier *barrier, CpBoardBox box)
{
    enum { PARTS = 8 };
    const double wide = ((double)box.max.x - (double)box.min.x) / (double)PARTS;
    const double high = ((double)box.max.y - (double)box.min.y) / (double)PARTS;
    unsigned sides = 0U;
    for (int i = 0; sides != (unsigned)CP_ISO_BOTH && i < (int)PARTS * (int)PARTS; ++i) {
        const int row = i / (int)PARTS;
        const double left = (double)box.min.x + (double)(i - row * (int)PARTS) * wide;
        const double top = (double)box.min.y + (double)row * high;
        const CpBoardPoint from = {(int32_t)left, (int32_t)top};
        const CpBoardPoint to = {(int32_t)(left + wide), (int32_t)(top + high)};
        const CpBoardPoint corners[4] = {from, {to.x, from.y}, to, {from.x, to.y}};
        const CpGeomShape part = {corners, 4U, 0, true};
        CpBoardPoint at = {0, 0};
        sides |= nearer_sides(m, barrier, &part, &at);
    }
    return sides;
}

bool cp_iso_pieces_more(CpMeasure *m, const CpMeasureStrange *zone)
{
    const CpMeasureCounted *kept = &m->counted[0];
    const Barrier barrier = barrier_of(m);
    unsigned sides = bits_of_box(m, &barrier, zone->box);
    for (uint32_t piece = 0U; sides != (unsigned)CP_ISO_BOTH && cp_piece_next(m, &piece); ++piece) {
        unsigned own = 0U;
        bool near = false;
        for (uint32_t i = 0U; i < kept->list.shape_count; ++i) {
            const bool part = cp_piece_has(m, piece, i);
            own |= part ? (unsigned)kept->from[i] : 0U;
            near = (bool)(near || (part && cp_measure_boxes_touch(kept->boxes[i], zone->box)));
        }
        sides |= near ? own : 0U;
    }
    return (bool)(sides == (unsigned)CP_ISO_BOTH);
}
