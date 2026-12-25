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
 * Without a plane between the layers the distance is exact. With a plane, the program looks
 * for a pair of places with an opening between them. It compares the middle of each piece of the
 * copper of both nets with the nearest place of the other net. If the edge of the plane is so far
 * from this line that it cannot come between for any other place of the piece, the plane hides the
 * complete piece. If not, the program divides the piece, down to some micrometres. So it does not
 * miss a narrow opening. */

enum {
    SUBJECT = 1 << CP_OBL_ROLE_SUBJECT,
    AWAY = 1 << CP_OBL_ROLE_AWAY_FROM,
    MARGIN = 100000,
    SMALL = 2500,   /* Half of the length of the smallest piece. */
    LOOKS = 200000, /* For one plane and one direction. */
    PIECES = 128,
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

/* The nearest pair of places. steps is the largest distance to a place that was not
 * examined, or 0 for an exact distance. */
typedef struct {
    CpMeasureGap gap;
    double steps;
} Near;

/* sure is the nearest copper that counts. perhaps is nearer, but a plane of a net that the
 * obligation does not name as the ground can be between. */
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
                        ref_of(own, i), ref_of(other, k), false, true}, 0.0};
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
    bool square;
} Piece;

/* The pieces of one shape that still need a look. */
typedef struct {
    Piece list[PIECES];
    uint32_t count;
} Pieces;

static CpBoardPoint middle_of(const Piece *piece)
{
    return cp_geom_at(piece->line, 0.5);
}

/* The distance from the middle of a piece to its farthest place. */
static double reach_of(const Piece *piece)
{
    return cp_geom_span(piece->line) / 2.0;
}

/* The points must stay as long as the shape. */
static CpGeomShape shape_of(const Piece *piece, int32_t radius, CpBoardPoint points[CORNERS])
{
    const CpBoardPoint from = piece->line.from;
    const CpBoardPoint to = piece->line.to;
    const CpGeomShape line = {points, cp_geom_is_point(piece->line) ? 1U : 2U, radius, false};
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

static void add_piece(Pieces *pieces, CpGeomSide line, bool square)
{
    const Piece piece = {line, square};
    if (pieces->count < (uint32_t)PIECES) {
        pieces->list[pieces->count] = piece;
        pieces->count++;
    }
}

/* Each piece on the list is half as long as the one before it, so the list is never full. */
static void divide(Pieces *pieces, const Piece *piece)
{
    const CpBoardPoint from = piece->line.from;
    const CpBoardPoint to = piece->line.to;
    const CpBoardPoint middle = middle_of(piece);
    add_piece(pieces, (CpGeomSide){middle, to}, piece->square);
    if (piece->square) {
        const CpGeomSide right = {{middle.x, from.y}, {to.x, middle.y}};
        const CpGeomSide left = {{from.x, middle.y}, {middle.x, to.y}};
        add_piece(pieces, right, true);
        add_piece(pieces, left, true);
    }
    add_piece(pieces, (CpGeomSide){from, middle}, piece->square);
}

/* ---- Openings in a plane ----------------------------------------------------------------- */

/* The search for a pair of places with an opening of one plane between them. */
typedef struct {
    const CpMeasureCover *cover;
    CpBoardLayer one;
    CpBoardLayer two;
    bool failed;
    uint32_t looks;
} Search;

/* For the lines near one line: most is the largest distance of a shape that can have the nearest
 * place for one of them, and more is the distance between the lines. */
typedef struct {
    double most;
    double more;
} Limits;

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

/* An opening is so near to the shape that it can be between the shape and nearer copper. */
static bool can_be_open(CpMeasure *m, Search *search, const CpGeomShape *shape, const Near *best)
{
    CpGeomGap gap = {0, {0, 0}, {0, 0}};
    bool found = false;
    if (!cp_measure_plane_edge(m, search->cover, shape, &gap, &found)) {
        search->failed = true;
        return false;
    }
    return (bool)(!found || is_nearer((double)gap.distance - (double)MARGIN, best));
}

/* The nearest place of the other copper on the layer to a part of the own copper. */
static double nearest_shape(const Search *search, const Body *other, const CpGeomShape *own,
                            Near *next)
{
    CpBoardBox box = {{0, 0}, {0, 0}};
    *next = nothing;
    if (cp_geom_box(own, &box) != CP_GEOM_OK) {
        return HUGE_VAL;
    }
    for (uint32_t i = 0U; i < other->count; ++i) {
        CpGeomGap gap = {0, {0, 0}, {0, 0}};
        if (layer_of(other, i) != search->two || !counts(other, i)
            || !is_nearer(cp_measure_box_gap(box, other->boxes[i]), next)
            || cp_geom_distance(own, &other->shapes[i], &gap) != CP_GEOM_OK
            || !is_nearer((double)gap.distance, next)) {
            continue;
        }
        const CpMeasureGap nearer = {true, gap.distance, own->points[0], gap.to,
                                     (CpBoardLayer)CP_BOARD_NO_LAYER, {CP_BOARD_KIND_NONE, 0U},
                                     ref_of(other, i), false, true};
        next->gap = nearer;
    }
    return next->gap.found ? (double)next->gap.distance : HUGE_VAL;
}

/* A plane is beneath the lines from all places near the middle of a piece to this shape, or the
 * shape is too far for the nearest place. No place is farther than more from the middle, so no line
 * is farther than this from the line of the middle. */
static bool hides_shape(CpMeasure *m, Search *search, const CpGeomShape *round,
                        const CpGeomShape *shape, Limits limits)
{
    CpGeomGap gap = {0, {0, 0}, {0, 0}};
    if (cp_geom_distance(round, shape, &gap) != CP_GEOM_OK
        || (double)gap.distance > limits.most) {
        return true;
    }
    const CpGeomSide line = {round->points[0], gap.to};
    return is_hidden(m, search, line, limits.more);
}

/* The same for each side of an outline, because each of them can have the nearest place. */
static bool hides_sides(CpMeasure *m, Search *search, const CpGeomShape *round,
                        const CpGeomShape *shape, Limits limits)
{
    const uint32_t count = shape->filled ? cp_geom_side_count(shape) : 0U;
    bool hidden = true;
    for (uint32_t i = 0U; hidden && i < count; ++i) {
        const CpGeomSide side = cp_geom_shape_side(shape, i);
        const CpBoardPoint ends[2] = {side.from, side.to};
        const CpGeomShape line = {ends, 2U, shape->radius, false};
        hidden = hides_shape(m, search, round, &line, limits);
    }
    return hidden;
}

/* A plane is between all places of the piece and their nearest places on the other copper. */
static bool hides_all(CpMeasure *m, Search *search, const Body *other, const CpGeomShape *round,
                      Limits limits)
{
    bool hidden = true;
    CpBoardBox box = {{0, 0}, {0, 0}};
    if (cp_geom_box(round, &box) != CP_GEOM_OK) {
        return false;
    }
    for (uint32_t i = 0U; hidden && i < other->count; ++i) {
        hidden = (bool)(layer_of(other, i) != search->two || !counts(other, i)
                        || cp_measure_box_gap(box, other->boxes[i]) > limits.most
                        || (hides_shape(m, search, round, &other->shapes[i], limits)
                            && hides_sides(m, search, round, &other->shapes[i], limits)));
    }
    return hidden;
}

/* Look at the middle of the piece. Return true if a smaller part of the piece can still be nearer
 * without a plane between. */
static bool look_at(CpMeasure *m, Search *search, const Bodies *bodies, uint32_t shape,
                    const Piece *piece, Near *best)
{
    const CpGeomShape *own = &bodies->own->shapes[shape];
    const double reach = reach_of(piece);
    CpBoardPoint corners[CORNERS] = {{0, 0}, {0, 0}, {0, 0}, {0, 0}};
    const CpGeomShape part = shape_of(piece, own->radius, corners);
    const CpBoardPoint middle = middle_of(piece);
    const CpGeomShape round = {&middle, 1U, own->radius, false};
    Near next;
    if ((piece->square && !touches(&part, own))
        || !is_nearer(nearest_shape(search, bodies->other, &part, &next) + (double)SMALL, best)) {
        return false;
    }
    const double near = nearest_shape(search, bodies->other, &round, &next);
    const Limits limits = {near + 2.0 * reach + (double)SMALL, reach};
    if (hides_all(m, search, bodies->other, &round, limits)) {
        return false;
    }
    /* The last piece is so small that the error of its place in the plane decides. */
    const bool last = (bool)(reach <= (double)SMALL);
    const CpGeomSide line = {middle, next.gap.to};
    if ((!piece->square || touches(&round, own)) && is_nearer(near, best)
        && (last || !is_hidden(m, search, line, 0.0))) {
        next.gap.from = middle;
        next.gap.one = ref_of(bodies->own, shape);
        next.steps = (double)(4 * SMALL);
        *best = next;
    }
    return !last;
}

/* Look at all pieces of one line or square. */
static void scan_piece(CpMeasure *m, Search *search, const Bodies *bodies, uint32_t shape,
                       const Piece *first, Near *best)
{
    Pieces pieces = {.count = 0U};
    add_piece(&pieces, first->line, first->square);
    while (!search->failed && pieces.count > 0U) {
        const Piece piece = pieces.list[pieces.count - 1U];
        pieces.count--;
        if (look_at(m, search, bodies, shape, &piece, best)) {
            divide(&pieces, &piece);
        }
        search->looks++;
        if (search->looks > (uint32_t)LOOKS && !search->failed) {
            search->failed = true;
            cp_measure_incomplete(m, "The plane has too many openings near the feedback net or the "
                                     "switch node for this check.");
        }
    }
}

/* Compare all places of one body with the nearest places of the other one. */
static void scan(CpMeasure *m, Search *search, const Bodies *bodies, Near *best)
{
    const Body *own = bodies->own;
    for (uint32_t i = 0U; !search->failed && i < own->count; ++i) {
        const CpGeomShape *shape = &own->shapes[i];
        const CpBoardBox box = own->boxes[i];
        if (layer_of(own, i) != search->one || !counts(own, i)
            || !can_be_open(m, search, shape, best)) {
            continue;
        }
        const Piece square = {{box.min, box.max}, true};
        if (shape->filled) {
            scan_piece(m, search, bodies, i, &square, best);
        }
        for (uint32_t k = 0U; !search->failed && k < cp_geom_side_count(shape); ++k) {
            const Piece line = {cp_geom_shape_side(shape, k), false};
            scan_piece(m, search, bodies, i, &line, best);
        }
    }
}

/* Exchange the two ends of a pair. */
static void turn(Near *pair)
{
    const CpMeasureGap gap = pair->gap;
    pair->gap.from = gap.to;
    pair->gap.to = gap.from;
    pair->gap.one = gap.two;
    pair->gap.two = gap.one;
}

/* The nearest pair on two layers with an opening of one plane between. Look from both sides,
 * because the opening can be beneath each of the two. steps is less than 0 without a pair. */
static bool search_plane(CpMeasure *m, const Feedback *work, const Bodies *bodies,
                         const Search *layers, CpBoardLayer plane, Near *best)
{
    CpMeasureCover cover;
    const Bodies back = {bodies->other, bodies->own};
    if (!cp_measure_cover(m, work->ground, plane, NULL, &cover)) {
        return false;
    }
    Search first = {&cover, layers->one, layers->two, false, 0U};
    Search second = {&cover, layers->two, layers->one, false, 0U};
    best->steps = -1.0;
    scan(m, &first, bodies, best);
    Near other = *best;
    other.steps = -1.0;
    scan(m, &second, &back, &other);
    if (other.steps >= 0.0) {
        turn(&other);
        *best = other;
    }
    return (bool)(!first.failed && !second.failed);
}

/* The pair is also open for these other planes between the layers. */
static bool is_open_for_all(CpMeasure *m, const Feedback *work, const Near *pair, uint32_t planes)
{
    const CpGeomSide line = {pair->gap.from, pair->gap.to};
    bool open = true;
    for (uint32_t i = 0U; open && i < m->index->copper_count; ++i) {
        CpMeasureCover cover;
        Search search = {&cover, 0U, 0U, false, 0U};
        if ((planes & (1U << i)) != 0U) {
            open = (bool)(cp_measure_cover(m, work->ground, (CpBoardLayer)i, NULL, &cover)
                          && !is_hidden(m, &search, line, (double)SMALL));
        }
    }
    return open;
}

/* The copper on two layers with ground planes between. If each plane has openings, the pair
 * must go through all of them. The largest of the distances for one plane is not larger than
 * the distance for all planes. */
static bool search_layers(CpMeasure *m, Feedback *work, const Bodies *bodies,
                          const Search *layers, uint32_t planes)
{
    Near widest = nothing;
    uint32_t others = planes;
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        Near next = work->sure;
        if ((planes & (1U << i)) == 0U) {
            continue;
        }
        if (!search_plane(m, work, bodies, layers, (CpBoardLayer)i, &next)) {
            return false;
        }
        if (next.steps < 0.0) {
            return true;
        }
        if (!widest.gap.found || next.gap.distance > widest.gap.distance) {
            widest = next;
            others = planes & ~(1U << i);
        }
    }
    if (is_open_for_all(m, work, &widest, others)) {
        work->sure = widest;
    } else if (is_nearer((double)widest.gap.distance, &work->perhaps)) {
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
        Search search = {NULL, (CpBoardLayer)(i / m->index->copper_count),
                         (CpBoardLayer)(i % m->index->copper_count), false, 0U};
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

/* The layers with a ground plane. */
static uint32_t ground_planes(CpMeasure *m, uint32_t ground)
{
    uint32_t planes = cp_measure_plane_layers(m);
    for (uint32_t i = 0U; ground != CP_BOARD_NONE && i < m->index->copper_count; ++i) {
        const CpGeomMesh *mesh = (planes & (1U << i)) != 0U
            ? cp_measure_mesh(m, ground, (CpBoardLayer)i) : NULL;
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

/* The range of the distance. A place between two steps can be nearer by the diagonal of a half
 * step to each side. */
static CpMeasureRange range_of(const CpMeasure *m, const Near *low, const Near *high)
{
    const int64_t more = low->steps > 0.0 ? (int64_t)ceil(low->steps * sqrt(0.5)) : 0;
    const int64_t first = low->gap.distance > more ? low->gap.distance - more : 0;
    const int64_t half = (high->gap.distance - first + 1) / 2;
    const CpMeasureRange range = {
        first + half, first + half,
        half + cp_measure_gap_error(m, &low->gap) + cp_measure_gap_error(m, &high->gap)};
    return range;
}

void cp_measure_feedback(CpMeasure *m)
{
    const uint32_t net = find_net(m);
    if (net == CP_BOARD_NONE) {
        return;
    }
    Feedback work = {net, cp_measure_ground(m), 0U, nothing, nothing};
    work.planes = ground_planes(m, work.ground);
    if (!compare_all(m, &work) || m->answer->value.examined == 0U) {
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
                       : " The planes between them have openings at different places.");
    }
    if (work.sure.gap.found) {
        say_pair(m, &work.sure);
        const CpMeasureRange exact = {work.sure.gap.distance, work.sure.gap.distance,
                                      cp_measure_gap_error(m, &work.sure.gap)};
        cp_measure_value(m, unsure || work.sure.steps > 0.0
                         ? range_of(m, unsure ? &work.perhaps : &work.sure, &work.sure) : exact);
    } else if (unsure) {
        m->answer->value.incomplete = true;
    } else {
        cp_measure_none_found(m, "A ground plane is between the feedback net and all copper of "
                                 "the switch node and the inductor.");
    }
}
