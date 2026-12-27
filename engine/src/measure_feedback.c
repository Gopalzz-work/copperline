#include "measure_work.h"
#include <math.h>
#include "geom_math.h"

/* The distance from the feedback net of a converter to its switch node and its inductor.
 *
 * Copper with a ground plane between it and the feedback net does not count. A plane is
 * between two places if the straight line from one to the other stays above its copper, and
 * the copper goes at least MARGIN past this line on each side. So a narrow bridge of copper
 * beside a slot is no plane.
 *
 * Without a plane between the layers the distance is exact. With a plane, the program compares
 * each piece of the copper of one net with each piece of the other one, not only with the nearest
 * one. If the plane goes so far past the line between the middles of the two pieces that this is
 * also correct for all their other places, it hides the two pieces. If not, the program divides
 * the longer piece, down to some micrometres. So it does not miss a narrow opening. For the smallest pieces,
 * it can stay open if the plane goes far enough past the line. Such a pair only makes the range of the
 * distance larger. All places of a trace count, not only those on its middle line. */

enum {
    SUBJECT = 1 << CP_OBL_ROLE_SUBJECT,
    AWAY = 1 << CP_OBL_ROLE_AWAY_FROM,
    MARGIN = 100000,
    SMALL = 2500,   /* Half of the length of the smallest piece, for a distance of 0. */
    PART = 200,     /* This part of the distance is added to it. */
    LOOKS = 500000, /* For one search. */
    PIECES = 128,
    FIRST = 1000000, /* The first search looks for pairs up to this distance. */
    CORNERS = 4
};

/* Some copper: a net, or the area of an inductor, which is above the copper of its side. */
typedef struct {
    const CpGeomShape *shapes;
    const CpBoardBox *boxes;
    const CpMeasureCounted *copper; /* NULL for a part. */
    CpBoardRef part;
    CpBoardLayer side;
    uint32_t count;
} Body;

/* The feedback net and the other copper, or the other way around. */
typedef struct {
    const Body *own;
    const Body *other;
} Bodies;

/* The nearest pair of places. steps is the error of the search, or 0 for an exact distance. */
typedef struct {
    CpMeasureGap gap;
    double steps;
} Near;

/* sure is the nearest copper that counts. perhaps is nearer, but it is not certain that it counts: a plane of
 * a net that the obligation does not name as the ground can be between, or the edge of an opening is near
 * the line, or two planes have openings at different places. */
typedef struct {
    uint32_t net;
    uint32_t ground;
    uint32_t planes; /* The layers with a ground plane, or all planes without a ground net. */
    Near sure;
    Near perhaps;
} Feedback;

static const Near nothing = {{.found = false}, 0.0};

/* ---- Copper ------------------------------------------------------------------------------ */

static CpBoardLayer layer_of(const Body *body, uint32_t shape)
{
    return body->copper != NULL ? body->copper->layers[shape] : body->side;
}

static CpBoardRef ref_of(const Body *body, uint32_t shape)
{
    return body->copper != NULL ? body->copper->refs[shape] : body->part;
}

/* A trace that is all fan-out does not count. */
static bool counts(const Body *body, uint32_t shape)
{
    const CpMeasureCounted *copper = body->copper;
    return (bool)(copper == NULL || copper->refs[shape].kind != CP_BOARD_KIND_TRACK
                  || copper->from[shape] <= copper->to[shape]);
}

static Body net_body(const CpMeasureCounted *copper)
{
    const Body body = {copper->shapes, copper->boxes, copper, {CP_BOARD_KIND_NONE, 0U}, 0U,
                       copper->list.shape_count};
    return body;
}

/* The distance is smaller than the one that was found before. */
static bool is_nearer(double distance, const Near *best)
{
    return (bool)(!best->gap.found || distance < (double)best->gap.distance);
}

/* The planes between the two layers. The own layer of a part counts, because the part is
 * above it. */
static uint32_t planes_between(const Feedback *work, const Body *other, CpBoardLayer own,
                               CpBoardLayer far)
{
    const CpBoardLayer low = own < far ? own : far;
    const CpBoardLayer high = own < far ? far : own;
    uint32_t between = 0U;
    for (CpBoardLayer i = low; own != far && i <= high; ++i) {
        const bool inner = (bool)(i != low && i != high);
        between |= inner || (other->copper == NULL && i == far) ? 1U << i : 0U;
    }
    return between & work->planes;
}

/* Compare one shape of each body. */
static void compare_shapes(const Bodies *bodies, uint32_t i, uint32_t k, Near *best)
{
    const Body *own = bodies->own;
    const Body *other = bodies->other;
    const CpBoardLayer one = layer_of(own, i);
    CpGeomGap gap = {0, {0, 0}, {0, 0}};
    if (!is_nearer(cp_measure_box_gap(own->boxes[i], other->boxes[k]), best)
        || cp_geom_distance(&own->shapes[i], &other->shapes[k], &gap) != CP_GEOM_OK
        || !is_nearer((double)gap.distance, best)) {
        return;
    }
    const Near next = {{true, gap.distance, gap.from, gap.to,
                        one == layer_of(other, k) ? one : (CpBoardLayer)CP_BOARD_NO_LAYER,
                        ref_of(own, i), ref_of(other, k), false,
                        gap.distance - (int64_t)CP_GEOM_ROUND_ERROR_NM}, 0.0};
    *best = next;
}

/* The smallest distance of all copper that has no plane between, or of all copper that has
 * one. */
static void compare_open(const Feedback *work, const Bodies *bodies, bool planes, Near *best)
{
    const Body *own = bodies->own;
    const Body *other = bodies->other;
    for (uint32_t i = 0U; i < own->count * other->count; ++i) {
        const uint32_t one = i / other->count;
        const uint32_t two = i % other->count;
        if (counts(own, one) && counts(other, two)
            && (planes_between(work, other, layer_of(own, one), layer_of(other, two)) != 0U)
                == planes) {
            compare_shapes(bodies, one, two, best);
        }
    }
}

/* ---- Pieces of a shape ------------------------------------------------------------------ */

/* A part of a line of a shape, or a square of a filled shape. The line is then the diagonal of the
 * square. */
typedef struct {
    CpGeomSide line;
    int32_t radius; /* Of the line. */
    bool square;
} Piece;

/* A piece of the copper of each net. */
typedef struct {
    Piece own;
    Piece other;
    CpGeomGap gap; /* Between the two pieces, thus also in a place without copper. */
} Twins;

/* The pairs of pieces of two shapes that still need a look. The nearest of the last ones is at the
 * end. */
typedef struct {
    Twins list[PIECES];
    uint32_t count;
} Pieces;

static CpBoardPoint middle_of(const Piece *piece)
{
    return cp_geom_at(piece->line, 0.5);
}

/* The distance from the middle of a piece to its farthest place. */
static double reach_of(const Piece *piece)
{
    return cp_geom_span(piece->line) / 2.0 + (double)piece->radius;
}

/* The points must stay as long as the shape. */
static CpGeomShape shape_of(const Piece *piece, CpBoardPoint points[CORNERS])
{
    const CpBoardPoint from = piece->line.from;
    const CpBoardPoint to = piece->line.to;
    const CpGeomShape line = {points, cp_geom_is_point(piece->line) ? 1U : 2U, piece->radius,
                              false};
    const CpGeomShape square = {points, (uint32_t)CORNERS, 0, true};
    points[0] = from;
    points[1] = to;
    if (!piece->square) {
        return line;
    }
    points[1].y = from.y;
    points[2] = to;
    points[3].x = from.x;
    points[3].y = to.y;
    return square;
}

static bool touches(const CpGeomShape *one, const CpGeomShape *two)
{
    CpGeomGap gap = {1, {0, 0}, {0, 0}};
    return (bool)(cp_geom_distance(one, two, &gap) == CP_GEOM_OK && gap.distance == 0);
}

/* A line that is not longer than its width becomes a square. */
static void make_square(Piece *piece)
{
    const CpBoardPoint from = piece->line.from;
    const CpBoardPoint to = piece->line.to;
    const int32_t radius = piece->radius;
    if (piece->square || cp_geom_span(piece->line) > 2.0 * (double)radius) {
        return;
    }
    piece->line.from.x = (from.x < to.x ? from.x : to.x) - radius;
    piece->line.from.y = (from.y < to.y ? from.y : to.y) - radius;
    piece->line.to.x = (from.x > to.x ? from.x : to.x) + radius;
    piece->line.to.y = (from.y > to.y ? from.y : to.y) + radius;
    piece->radius = 0;
    piece->square = true;
}

/* ---- Openings in a plane ----------------------------------------------------------------- */

/* The search for the nearest pair of places with an opening of one plane between them. */
typedef struct {
    const CpMeasureCover *cover;
    const CpGeomShape *own;
    const CpGeomShape *other;
    CpBoardLayer one;
    CpBoardLayer two;
    Near perhaps;  /* The nearest pair of the smallest pieces for which it is not clear. */
    double radius; /* Pairs that are not nearer than this get no look. */
    bool missed;   /* A pair got no look, because it is not nearer than the radius. */
    bool failed;
    uint32_t looks;
} Search;

/* The copper of the plane is beneath the complete line, and beneath all lines at this distance. */
static bool is_hidden(CpMeasure *m, Search *search, CpGeomSide line, double more)
{
    const CpBoardPoint points[2] = {line.from, line.to};
    const CpGeomShape shape = {points, cp_geom_is_point(line) ? 1U : 2U, 0, false};
    CpGeomGap gap = {0, {0, 0}, {0, 0}};
    bool found = false;
    if (!cp_measure_plane_edge(m, search->cover, &shape, &gap, &found)) {
        search->failed = true;
        return true;
    }
    return (bool)(found && (double)gap.distance >= (double)MARGIN + more);
}

/* The error of the search. */
static double small_of(const Search *search, const Near *best)
{
    const double distance = best->gap.found ? (double)best->gap.distance : search->radius;
    return (double)SMALL + fmin(distance, search->radius) / (double)PART;
}

/* A pair of places at this distance can be the nearest one. */
static bool is_wanted(Search *search, double distance, const Near *best)
{
    const bool nearer = is_nearer(distance, best);
    search->missed = (bool)(search->missed || (nearer && distance >= search->radius));
    return (bool)(nearer && distance < search->radius);
}

/* The place is on the copper of the shape. */
static bool is_on(const CpGeomShape *shape, CpBoardPoint at)
{
    const CpGeomShape point = {&at, 1U, 0, false};
    return touches(&point, shape);
}

/* Add two pieces if they have copper, and if it can be nearer than the best pair. first is the number
 * of pairs that were there before the last piece was divided. */
static void add_twins(Search *search, Pieces *pieces, uint32_t first, Twins twins, const Near *best)
{
    CpBoardPoint own_points[CORNERS] = {{0, 0}, {0, 0}, {0, 0}, {0, 0}};
    CpBoardPoint other_points[CORNERS] = {{0, 0}, {0, 0}, {0, 0}, {0, 0}};
    const CpGeomShape own = shape_of(&twins.own, own_points);
    const CpGeomShape other = shape_of(&twins.other, other_points);
    if (cp_geom_distance(&own, &other, &twins.gap) != CP_GEOM_OK
        || !is_wanted(search, (double)twins.gap.distance + small_of(search, best), best)
        || (twins.own.square && !touches(&own, search->own))
        || (twins.other.square && !touches(&other, search->other))) {
        return;
    }
    if (pieces->count == (uint32_t)PIECES) {
        search->looks = (uint32_t)LOOKS;
        return;
    }
    uint32_t place = pieces->count;
    for (; place > first && pieces->list[place - 1U].gap.distance < twins.gap.distance; --place) {
        pieces->list[place] = pieces->list[place - 1U];
    }
    pieces->list[place] = twins;
    pieces->count++;
}

/* Divide the longer piece. Each piece is almost half as long as the one before it, so the list is
 * never full. */
static void divide(Search *search, Pieces *pieces, Twins twins, const Near *best)
{
    const uint32_t first = pieces->count;
    const bool own = (bool)(reach_of(&twins.own) >= reach_of(&twins.other));
    Piece *piece = own ? &twins.own : &twins.other;
    make_square(piece);
    const CpGeomSide line = piece->line;
    const CpBoardPoint middle = middle_of(piece);
    const CpGeomSide parts[CORNERS] = {
        {line.from, middle}, {middle, line.to},
        {{middle.x, line.from.y}, {line.to.x, middle.y}},
        {{line.from.x, middle.y}, {middle.x, line.to.y}}};
    for (uint32_t i = 0U; i < (piece->square ? (uint32_t)CORNERS : 2U); ++i) {
        piece->line = parts[i];
        add_twins(search, pieces, first, twins, best);
    }
}

/* Take these two places if they are nearer than the best pair. steps is the error of the distance. */
static void take(const CpGeomGap *gap, double steps, Near *best)
{
    if (is_nearer((double)gap->distance, best)) {
        const Near next = {{true, gap->distance, gap->from, gap->to,
                            (CpBoardLayer)CP_BOARD_NO_LAYER, best->gap.one, best->gap.two, false,
                            gap->distance - (int64_t)CP_GEOM_ROUND_ERROR_NM}, steps};
        *best = next;
    }
}

/* Look at two pieces. Return true if a smaller part of them can still have a pair that is nearer. */
static bool look_at(CpMeasure *m, Search *search, const Twins *twins, Near *best)
{
    const CpGeomGap *gap = &twins->gap;
    const CpGeomSide line = {middle_of(&twins->own), middle_of(&twins->other)};
    const CpGeomSide nearest = {gap->from, gap->to};
    const double reach = fmax(reach_of(&twins->own), reach_of(&twins->other));
    const CpGeomGap middle = {(int64_t)ceil(cp_geom_span(line)), line.from, line.to};
    const double small = small_of(search, best);
    const bool last = (bool)(reach <= small);
    if (is_hidden(m, search, line, reach)) {
        return false;
    }
    /* No distance is smaller than 0, so this one has no error. */
    const double steps = gap->distance == 0 ? 0.0 : small;
    if (is_on(search->own, gap->from) && is_on(search->other, gap->to)
        && !is_hidden(m, search, nearest, 0.0)) {
        take(gap, steps, best);
        return false;
    }
    if (is_on(search->own, line.from) && is_on(search->other, line.to)
        && is_nearer((double)middle.distance, best) && !is_hidden(m, search, line, 0.0)) {
        take(&middle, last ? 4.0 * small : small, best);
    }
    /* The plane is not far enough past the middles of the smallest pieces to hide all their places. */
    if (last && is_nearer((double)gap->distance, best)) {
        take(gap, 4.0 * small, &search->perhaps);
    }
    return (bool)!last;
}

/* Look at all pieces of two shapes. */
static void scan_twins(CpMeasure *m, Search *search, const Twins *first, Near *best)
{
    Pieces pieces = {.count = 0U};
    add_twins(search, &pieces, 0U, *first, best);
    while (!search->failed && pieces.count > 0U) {
        const Twins twins = pieces.list[pieces.count - 1U];
        pieces.count--;
        search->looks++;
        if (search->looks > (uint32_t)LOOKS) {
            search->failed = true;
            cp_measure_give_up(m, "The plane has too many openings near the feedback net or the "
                                     "switch node for this check.");
        } else if (is_wanted(search, (double)twins.gap.distance + small_of(search, best), best)
                   && look_at(m, search, &twins, best)) {
            divide(search, &pieces, twins, best);
        }
    }
}

/* The complete shape: the square around a filled one, or a side of a trace. */
static Piece piece_of(const Body *body, uint32_t shape, uint32_t side)
{
    const CpBoardBox box = body->boxes[shape];
    const Piece square = {{box.min, box.max}, 0, true};
    const Piece line = {cp_geom_shape_side(&body->shapes[shape], side),
                        body->shapes[shape].radius, false};
    return body->shapes[shape].filled ? square : line;
}

static uint32_t pieces_of(const CpGeomShape *shape)
{
    return shape->filled ? 1U : cp_geom_side_count(shape);
}

/* A shape of each net. */
typedef struct {
    uint32_t own;
    uint32_t other;
} Couple;

/* Name the objects of a pair that is new. before is the pair of the last look. */
static void name_pair(const Bodies *bodies, Couple shapes, const Near *before, Near *pair)
{
    if (pair->steps >= 0.0 && pair->gap.found
        && (before->steps < 0.0 || !before->gap.found || pair->gap.distance != before->gap.distance)) {
        pair->gap.one = ref_of(bodies->own, shapes.own);
        pair->gap.two = ref_of(bodies->other, shapes.other);
    }
}

/* Compare all places of two shapes. */
static void scan_shapes(CpMeasure *m, Search *search, const Bodies *bodies, Couple shapes,
                        Near *best)
{
    search->own = &bodies->own->shapes[shapes.own];
    search->other = &bodies->other->shapes[shapes.other];
    const uint32_t count = pieces_of(search->other);
    for (uint32_t n = 0U; !search->failed && n < pieces_of(search->own) * count; ++n) {
        const Twins first = {piece_of(bodies->own, shapes.own, n / count),
                             piece_of(bodies->other, shapes.other, n % count),
                             {0, {0, 0}, {0, 0}}};
        const Near before[2] = {*best, search->perhaps};
        scan_twins(m, search, &first, best);
        name_pair(bodies, shapes, &before[0], best);
        name_pair(bodies, shapes, &before[1], &search->perhaps);
    }
}

/* Compare one shape of the first net with all shapes of the other one that are nearer than the radius. */
static void scan_shape(CpMeasure *m, Search *search, const Bodies *bodies, uint32_t own, Near *best)
{
    const Body *other = bodies->other;
    for (uint32_t i = 0U; !search->failed && i < other->count; ++i) {
        if (layer_of(other, i) == search->two && counts(other, i)
            && is_wanted(search, cp_measure_box_gap(bodies->own->boxes[own], other->boxes[i]), best)) {
            scan_shapes(m, search, bodies, (Couple){own, i}, best);
        }
    }
}

static void scan(CpMeasure *m, Search *search, const Bodies *bodies, Near *best)
{
    for (uint32_t i = 0U; !search->failed && i < bodies->own->count; ++i) {
        if (layer_of(bodies->own, i) == search->one && counts(bodies->own, i)) {
            scan_shape(m, search, bodies, i, best);
        }
    }
}

/* The nearest pair on two layers with an opening of one plane between. steps is less than 0 without
 * a pair. A pair that is nearer than the radius is the nearest one, so the first search has a
 * small radius. */
static bool search_plane(CpMeasure *m, Search *search, const Bodies *bodies, Near *best)
{
    best->steps = -1.0;
    search->perhaps = nothing;
    search->looks = 0U;
    search->radius = (double)FIRST;
    do {
        search->missed = false;
        scan(m, search, bodies, best);
        search->missed = (bool)(search->missed && is_nearer(search->radius, best));
        search->radius *= 2.0;
    } while (search->missed && !search->failed);
    return (bool)!search->failed;
}

/* The pair is also open for these other planes between the layers. */
static bool is_open_for_all(CpMeasure *m, const Feedback *work, const Near *pair, uint32_t planes)
{
    const CpGeomSide line = {pair->gap.from, pair->gap.to};
    bool open = true;
    for (uint32_t i = 0U; open && i < m->index->copper_count; ++i) {
        CpMeasureCover cover;
        Search search = {.cover = &cover};
        if ((planes & (1U << i)) != 0U) {
            open = (bool)(cp_measure_cover(m, work->ground, (CpBoardLayer)i, NULL, &cover)
                          && !is_hidden(m, &search, line, (double)SMALL));
        }
    }
    return open;
}

/* The nearest pair that possibly goes through an opening of each plane. The largest of the distances for
 * one plane is not larger than the distance for all planes. steps is less than 0 if a plane has no
 * opening for a nearer pair. A pair that goes through all openings goes to Feedback.sure. */
static bool search_planes(CpMeasure *m, Feedback *work, const Bodies *bodies,
                          Search *search, uint32_t planes, Near *widest)
{
    *widest = nothing;
    for (uint32_t i = 0U; widest->steps >= 0.0 && i < m->index->copper_count; ++i) {
        CpMeasureCover cover;
        Search own = *search;
        Near next = work->sure;
        if ((planes & (1U << i)) == 0U) {
            continue;
        }
        own.cover = &cover;
        if (!cp_measure_cover(m, work->ground, (CpBoardLayer)i, NULL, &cover)
            || !search_plane(m, &own, bodies, &next)) {
            search->failed = own.failed;
            return false;
        }
        const Near low = own.perhaps.gap.found && is_nearer((double)own.perhaps.gap.distance, &next)
            ? own.perhaps : next;
        if (next.steps >= 0.0 && is_open_for_all(m, work, &next, planes & ~(1U << i))) {
            work->sure = next;
        }
        if (low.steps < 0.0 || !widest->gap.found || low.gap.distance > widest->gap.distance) {
            *widest = low;
        }
    }
    return true;
}

/* The copper on two layers with ground planes between. */
static bool search_layers(CpMeasure *m, Feedback *work, const Bodies *bodies, Search *search,
                          uint32_t planes)
{
    Near widest = nothing;
    if (!search_planes(m, work, bodies, search, planes, &widest)) {
        return false;
    }
    if (widest.steps >= 0.0 && is_nearer((double)widest.gap.distance, &work->sure)
        && is_nearer((double)widest.gap.distance, &work->perhaps)) {
        work->perhaps = widest;
    }
    return true;
}

/* ---- One object ---------------------------------------------------------------------------- */

/* Compare the feedback net with one body. */
static bool compare(CpMeasure *m, Feedback *work, const Bodies *bodies)
{
    const Body *other = bodies->other;
    compare_open(work, bodies, false, &work->sure);
    if (work->ground == CP_BOARD_NONE) {
        compare_open(work, bodies, true, &work->perhaps);
        return true;
    }
    for (uint32_t i = 0U; i < m->index->copper_count * m->index->copper_count; ++i) {
        Search search = {.one = (CpBoardLayer)(i / m->index->copper_count),
                         .two = (CpBoardLayer)(i % m->index->copper_count)};
        const uint32_t planes = other->copper != NULL || search.two == other->side
            ? planes_between(work, other, search.one, search.two) : 0U;
        if (planes != 0U && !search_layers(m, work, bodies, &search, planes)) {
            return false;
        }
    }
    return true;
}

/* Read the copper of the feedback net and of another net, without the fan-out of each part with
 * both nets. */
static bool read_nets(CpMeasure *m, const Feedback *work, uint32_t other)
{
    const CpBoardLayerSet all = cp_measure_layer_set(cp_measure_all_layers(m));
    const CpMeasureNetSearch search = {work->net, all, all, false, 0U};
    const bool before = m->answer->value.incomplete;
    CpMeasureGap gap = {.found = false};
    m->answer->value.incomplete = false;
    (void)cp_measure_net_gap(m, &search, other, &gap);
    const bool good = (bool)!m->answer->value.incomplete;
    m->answer->value.incomplete = (bool)(before || !good);
    return good;
}

static bool compare_net(CpMeasure *m, Feedback *work, uint32_t other)
{
    if (other == work->net) {
        cp_measure_say(m, "The feedback net cannot stay away from itself.");
        return false;
    }
    if (!read_nets(m, work, other)) {
        return false;
    }
    const Body own = net_body(&m->counted[0]);
    const Body far = net_body(&m->counted[1]);
    const Bodies bodies = {&own, &far};
    return compare(m, work, &bodies);
}

/* The switch net of the inductor. Without one, its first net. */
static uint32_t net_of_part(const CpMeasure *m, uint32_t part)
{
    const CpBoardFootprint *record = &m->index->footprints[part];
    uint32_t net = CP_BOARD_NONE;
    for (uint32_t i = 0U; i < record->pad_count; ++i) {
        const uint32_t own = m->index->pads[record->first_pad + i].net;
        net = net == CP_BOARD_NONE ? own : net;
        for (uint32_t k = 0U; cp_measure_object_next(m, (unsigned)AWAY, &k); ++k) {
            net = own != CP_BOARD_NONE && m->objects[k].net == own ? own : net;
        }
    }
    return net;
}

/* Compare with the area of the inductor. The fan-out of the converter is that for the switch
 * net of the inductor. */
static bool compare_part(CpMeasure *m, Feedback *work, uint32_t part)
{
    CpMeasureArea area;
    CpBoardBox box = {{0, 0}, {0, 0}};
    const CpBoardRef ref = {CP_BOARD_KIND_FOOTPRINT, part};
    const uint32_t net = net_of_part(m, part);
    if (net == CP_BOARD_NONE) {
        cp_measure_say_object(m, ref);
        cp_measure_say(m, " has no net.");
        return false;
    }
    if (!read_nets(m, work, net)) {
        return false;
    }
    if (!cp_measure_area(m, part, &area) || cp_geom_box(&area.shape, &box) != CP_GEOM_OK) {
        cp_measure_skipped(m, 1U);
        cp_measure_say_object(m, ref);
        cp_measure_say(m, " has neither a courtyard nor shapes, so its area is not known.");
        return true;
    }
    const Body own = net_body(&m->counted[0]);
    const Body far = {&area.shape, &box, NULL, ref,
                      area.bottom ? (CpBoardLayer)(m->index->copper_count - 1U) : 0U, 1U};
    const Bodies bodies = {&own, &far};
    return compare(m, work, &bodies);
}

/* ---- The rule --------------------------------------------------------------------------- */

/* The layers with a ground plane. good is false if they are not all known: a zone without a fill can make
 * another plane, and a plane can be too large for the memory. */
static uint32_t ground_planes(CpMeasure *m, uint32_t ground, bool *good)
{
    uint32_t planes = 0U;
    *good = cp_measure_plane_layers(m, &planes);
    /* If the plane layers are not known, each layer can hide the switch net where it has ground copper. A pair
     * that is open then is open for each possible set of planes, so the distance is not larger. */
    planes = *good ? planes : cp_measure_all_layers(m);
    for (uint32_t i = 0U; ground != CP_BOARD_NONE && i < m->index->copper_count; ++i) {
        const CpGeomMesh *mesh = (planes & (1U << i)) != 0U
            ? cp_measure_mesh(m, ground, (CpBoardLayer)i) : NULL;
        *good = (bool)(*good && (mesh != NULL || (planes & (1U << i)) == 0U));
        planes &= mesh != NULL && mesh->area > 0 ? UINT32_MAX : ~(1U << i);
    }
    return planes;
}

static bool has_net(const CpMeasure *m, const CpBoardFootprint *record, uint32_t net)
{
    bool found = false;
    for (uint32_t i = 0U; i < record->pad_count; ++i) {
        found = (bool)(found || m->index->pads[record->first_pad + i].net == net);
    }
    return found;
}

/* The feedback net is a net of the inductor, so the converter senses at its output. */
static bool is_output(const CpMeasure *m, uint32_t net)
{
    bool found = false;
    for (uint32_t i = 0U; cp_measure_object_next(m, (unsigned)AWAY, &i); ++i) {
        found = (bool)(found || (m->objects[i].object->kind == CP_OBL_OBJECT_PART
                                 && has_net(m, &m->index->footprints[m->objects[i].part], net)));
    }
    return found;
}

/* The feedback net, or CP_BOARD_NONE with a reason. */
static uint32_t find_net(CpMeasure *m)
{
    uint32_t net = CP_BOARD_NONE;
    for (uint32_t i = 0U; cp_measure_object_next(m, (unsigned)SUBJECT, &i); ++i) {
        const uint32_t own = m->objects[i].net;
        if (own == CP_BOARD_NONE || (net != CP_BOARD_NONE && own != net)) {
            cp_measure_incomplete(m, "The subject must be one feedback net.");
            return CP_BOARD_NONE;
        }
        net = own;
    }
    if (net != CP_BOARD_NONE && is_output(m, net)) {
        m->answer->value.not_applicable = true;
        cp_measure_say_net(m, net);
        cp_measure_say(m, " is a net of the inductor, so the converter senses at its output. "
                          "Ask a person to check this trace.");
        return CP_BOARD_NONE;
    }
    return net;
}

/* Compare with each net and each part that the feedback net must stay away from. */
static bool compare_all(CpMeasure *m, Feedback *work)
{
    bool good = cp_measure_routed(m, work->net);
    for (uint32_t i = 0U; cp_measure_object_next(m, (unsigned)AWAY, &i); ++i) {
        const CpMeasureObject *object = &m->objects[i];
        const bool part = (bool)(object->object->kind == CP_OBL_OBJECT_PART);
        if (!part && object->net == CP_BOARD_NONE) {
            cp_measure_skipped(m, 1U);
            continue;
        }
        cp_measure_examined(m, 1U);
        good = (bool)((part ? compare_part(m, work, object->part)
                            : cp_measure_routed(m, object->net)
                              && compare_net(m, work, object->net)) && good);
        cp_measure_compared(m, object);
        cp_measure_compared_net(m, work->net);
    }
    return good;
}

static void say_pair(CpMeasure *m, const Near *pair)
{
    cp_measure_gap_place(m, &pair->gap);
    cp_measure_say_object(m, pair->gap.one);
    cp_measure_say(m, " is ");
    cp_measure_say_mm(m, pair->gap.distance);
    cp_measure_say(m, " from ");
    cp_measure_say_object(m, pair->gap.two);
    cp_measure_say(m, ".");
}

/* The range of the distance. */
static CpMeasureRange range_of(const Near *low, const Near *high)
{
    const int64_t less = (int64_t)ceil(low->steps);
    const int64_t more = (int64_t)ceil(high->steps);
    const int64_t first = low->gap.distance > less ? low->gap.distance - less : 0;
    const int64_t half = (high->gap.distance + more - first + 1) / 2;
    const CpMeasureRange range = {
        first + half, first + half,
        half + cp_measure_gap_error(&low->gap) + cp_measure_gap_error(&high->gap)};
    return range;
}

void cp_measure_feedback(CpMeasure *m)
{
    const uint32_t net = find_net(m);
    if (net == CP_BOARD_NONE) {
        return;
    }
    Feedback work = {net, cp_measure_ground(m), 0U, nothing, nothing};
    bool good = false;
    work.planes = ground_planes(m, work.ground, &good);
    const bool compared = compare_all(m, &work);
    /* The planes and all pairs of copper are known. */
    cp_measure_step(m, CP_MEASURE_STEP_PLANE, (bool)(good && compared));
    if (!compared || m->answer->value.examined == 0U) {
        cp_measure_say(m, "No distance is known for the feedback net.");
        m->answer->value.incomplete = true;
        return;
    }
    const bool unsure = (bool)(work.perhaps.gap.found
                               && is_nearer((double)work.perhaps.gap.distance, &work.sure));
    if (unsure) {
        say_pair(m, &work.perhaps);
        cp_measure_say(m, work.ground == CP_BOARD_NONE
                       ? " A plane is between them. Name the ground net to say if it hides them."
                       : " The planes between them have openings at different places, or the edge of an "
                         "opening is near this line, so it is not certain that they hide it.");
    }
    if (work.sure.gap.found) {
        say_pair(m, &work.sure);
        const CpMeasureRange exact = {work.sure.gap.distance, work.sure.gap.distance,
                                      cp_measure_gap_error(&work.sure.gap)};
        cp_measure_value(m, unsure || work.sure.steps > 0.0
                         ? range_of(unsure ? &work.perhaps : &work.sure, &work.sure) : exact);
    } else if (unsure) {
        m->answer->value.incomplete = true;
    } else {
        cp_measure_none_found(m, "A ground plane is between the feedback net and all copper of "
                                 "the switch node and the inductor.");
    }
}
