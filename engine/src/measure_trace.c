#include "measure_length.h"
#include <math.h>
#include "geom_math.h"

/* The length of the tracks of a net, as KiCad 10.0.9 calculates it for its rule "length".
 *
 * A trace is a chain of tracks on one layer. It ends where not exactly two tracks meet. The
 * part of a chain in a via, and in a pad that has its middle at the end of the chain, is
 * replaced by a straight line from the middle to the edge. */

enum {
    /* KiCad has lines for the round edges of a pad. They are inside of the edge by up to
     * 5000 nm, and by up to 5624 nm where it rounds the number of the lines down to 8. The rest
     * is for the rounding of their points. */
    PAD_CURVE = 5700,
    /* It rounds the corners of a turned pad, so a point on the edge can be in the pad or not. */
    PAD_TURNED = 2,
    /* The rounding of the point where a trace crosses the edge of a pad: 1 nm for the point,
     * and 1 nm for each of the two pieces that end there. */
    CUT_ERROR = 3,
    /* KiCad rounds the center of a circle in its own way, by up to 100 nm for a flat arc.
     * The length changes much less: the tests with KiCad found at most 2 nm. */
    ARC_ERROR = 4,
    WAY_PART = 20, /* See measure_chain. */
    HALVINGS = 48,
    BACK_STEPS = 8,
    /* KiCad takes a chord that is almost a tangent as one point, and accepts a point that is
     * this square of a distance from a line. */
    TANGENT = 4,
    NEAR = 3,
    MOST_VIAS = 3
};

/* The points of an arc are this far beside it. */
static const double POINT_BESIDE = (double)CP_MEASURE_ROUTE_ERROR / 2.0;
/* KiCad has at least eight sides for a circle: each one is turned by up to 22.5 degrees. */
static const double ROUND_TURN = 0.39269908169872415;

/* KiCad goes through the objects in the order of their addresses in its memory. This is almost
 * always the order in the file. So calculate the other order also where it has an effect. Each
 * way is one bit. */
typedef enum {
    WAY_KICAD = 0,
    WAY_CURVES = 1,  /* The edges of the pads that are not exact are inside: PAD_CURVE. */
    WAY_TURNED = 2,  /* The chain has the other direction. */
    WAY_REVERSE = 4, /* Take the vias and pads from the last to the first one. */
    WAY_EARLY = 8,   /* A track crosses the edge of a pad where it comes to it, and not where it
                      * leaves it. KiCad takes the first side of the pad that it finds. */
    WAY_CORNER = 16  /* An end of the chain on an edge that is not exact is not in the pad. */
} Way;

typedef struct {
    const CpBoardNet *record;
    CpBoardLayer layer;
    unsigned way;
    unsigned unsure; /* The ways that can have another result. */
    uint32_t cuts;
    int64_t back; /* The sum of back_error for all cuts. */
    uint32_t first_round; /* The number of the first line of this chain. */
    uint32_t round;
    CpBoardRef last[2]; /* What cut the end and the start of the chain. */
    /* The vias that can cut the chain, by their numbers in the net, and the one that KiCad takes
     * first. */
    uint32_t vias[MOST_VIAS];
    uint32_t via_count;
    uint32_t first_via;
} Chain;

static bool same(CpBoardPoint one, CpBoardPoint two)
{
    return (bool)(one.x == two.x && one.y == two.y);
}

static int64_t square(CpBoardPoint one, CpBoardPoint two)
{
    const CpGeomSide side = {one, two};
    return cp_geom_square(side);
}

static CpBoardRef net_track(const CpMeasure *m, const CpBoardNet *record, uint32_t i)
{
    return m->index->net_items[record->first_item + record->pad_count + i];
}

CpBoardRef cp_measure_trace_via(const CpMeasure *m, const CpBoardNet *record, uint32_t i)
{
    return m->index->net_items[record->first_item + record->pad_count + record->track_count + i];
}

/* ---- The ends of the tracks ------------------------------------------------------------ */

static bool is_before(const CpMeasureRouteEnd *one, const CpMeasureRouteEnd *two)
{
    if (one->at.x != two->at.x) {
        return (bool)(one->at.x < two->at.x);
    }
    if (one->at.y != two->at.y) {
        return (bool)(one->at.y < two->at.y);
    }
    if (one->layer != two->layer) {
        return (bool)(one->layer < two->layer);
    }
    return (bool)(one->track < two->track);
}

/* Move an end forward, in steps of gap. */
static void insert_end(CpMeasureRouteEnd *ends, uint32_t gap, const CpMeasureRouteEnd *moved)
{
    const CpMeasureRouteEnd end = *moved;
    size_t place = (size_t)(moved - ends);
    while (place >= gap && is_before(&end, &ends[place - gap])) {
        ends[place] = ends[place - gap];
        place -= gap;
    }
    ends[place] = end;
}

/* A shell sort: it needs no more memory, and the number of its steps has a limit. */
static void sort_ends(CpMeasureRoute *route)
{
    uint32_t gap = 1U;
    while (gap < route->end_count / 3U) {
        gap = 3U * gap + 1U;
    }
    for (; gap > 0U; gap /= 3U) {
        for (uint32_t i = gap; i < route->end_count; ++i) {
            insert_end(route->ends, gap, &route->ends[i]);
        }
    }
}

uint32_t cp_measure_trace_find(const CpMeasure *m, CpBoardPoint at)
{
    const CpMeasureRoute *route = &m->route;
    const CpMeasureRouteEnd key = {at, 0U, 0U};
    uint32_t low = 0U;
    uint32_t high = route->end_count;
    while (low < high) {
        const uint32_t middle = low + (high - low) / 2U;
        if (is_before(&route->ends[middle], &key)) {
            low = middle + 1U;
        } else {
            high = middle;
        }
    }
    return low;
}

static bool in_range(const CpMeasure *m, const CpBoardNet *record)
{
    bool good = true;
    for (uint32_t i = 0U; i < record->track_count; ++i) {
        const CpBoardSegment *track = &m->index->tracks[net_track(m, record, i).index];
        good = (bool)(good && cp_geom_in_range(track->start) && cp_geom_in_range(track->mid)
                      && cp_geom_in_range(track->end));
    }
    for (uint32_t i = 0U; i < record->via_count; ++i) {
        const CpBoardRef via = cp_measure_trace_via(m, record, i);
        good = (bool)(good && cp_geom_in_range(m->index->vias[via.index].position));
    }
    return good;
}

bool cp_measure_trace_ends(CpMeasure *m, const CpBoardNet *record)
{
    CpMeasureRoute *route = &m->route;
    route->end_count = 0U;
    route->full = false;
    if (record->track_count > (uint32_t)CP_MEASURE_ROUTE_ENDS / 2U || !in_range(m, record)) {
        cp_measure_geom_failed(m, record->track_count > (uint32_t)CP_MEASURE_ROUTE_ENDS / 2U
                                  ? CP_GEOM_FULL : CP_GEOM_OUT_OF_RANGE);
        return false;
    }
    for (uint32_t i = 0U; i < record->track_count; ++i) {
        const CpBoardSegment *track = &m->index->tracks[net_track(m, record, i).index];
        const CpMeasureRouteEnd start = {track->start, i, track->layer};
        const CpMeasureRouteEnd end = {track->end, i, track->layer};
        route->used[i] = 0U;
        if ((uint32_t)track->layer < m->index->copper_count) {
            route->ends[route->end_count] = start;
            route->ends[route->end_count + 1U] = end;
            route->end_count += 2U;
        }
    }
    sort_ends(route);
    return true;
}

/* ---- Chains ------------------------------------------------------------------------------ */

static CpMeasureRouteTrack track_of(const CpMeasure *m, const Chain *chain, uint32_t i)
{
    const CpBoardSegment *track = &m->index->tracks[net_track(m, chain->record, i).index];
    const CpMeasureRouteTrack result = {track->start, track->mid, track->end, track->width,
                                        track->arc};
    return result;
}

static bool is_free(const CpMeasure *m, const Chain *chain, uint32_t track)
{
    const uint32_t round = m->route.used[track];
    return (bool)(round == 0U || (round >= chain->first_round && round < chain->round));
}

/* Join the track that is alone with the chain at its start or end. */
static bool join_next(CpMeasure *m, const Chain *chain, bool at_start)
{
    CpMeasureRoute *route = &m->route;
    const CpBoardPoint at = cp_measure_route_end(route, at_start);
    uint32_t count = 0U;
    uint32_t last = CP_BOARD_NONE;
    uint32_t next = CP_BOARD_NONE;
    for (uint32_t i = cp_measure_trace_find(m, at);
         i < route->end_count && same(route->ends[i].at, at); ++i) {
        const CpMeasureRouteEnd *end = &route->ends[i];
        if (end->layer == chain->layer && end->track != last) {
            count++;
            last = end->track;
            next = is_free(m, chain, last) ? last : next;
        }
    }
    if (count != 2U || next == CP_BOARD_NONE || route->full) {
        return false;
    }
    const CpMeasureRouteTrack track = track_of(m, chain, next);
    route->used[next] = chain->round;
    cp_measure_route_join(route, &track, at_start);
    return true;
}

static void build_chain(CpMeasure *m, const Chain *chain, uint32_t first)
{
    const CpMeasureRouteTrack track = track_of(m, chain, first);
    cp_measure_route_start(&m->route, &track,
                           (bool)((chain->way & (unsigned)WAY_TURNED) != 0U));
    m->route.used[first] = chain->round;
    bool joined = true;
    while (joined) {
        joined = join_next(m, chain, true);
        joined = (bool)(join_next(m, chain, false) || joined);
    }
}

/* ---- Cut the chain in a via -------------------------------------------------------------- */

/* A via with a back drill has the size of this drill there. */
CpMeasureDisc cp_measure_trace_disc(const CpMeasure *m, CpBoardRef via, CpBoardLayer layer)
{
    const CpBoardVia *record = &m->index->vias[via.index];
    const CpBoardCopper *copper = cp_board_copper_at(m->index, via, layer);
    const int32_t size = copper != NULL ? copper->size.x : record->size;
    const bool drilled = cp_board_layer_has(record->drills.layers, layer);
    const CpMeasureDisc disc = {record->position, (drilled ? record->drills.size : size) / 2};
    return disc;
}

bool cp_measure_trace_in(const CpMeasureDisc *disc, CpBoardPoint point)
{
    const int64_t distance = square(disc->center, point);
    return (bool)(distance == 0 || distance < disc->radius * disc->radius);
}

static int32_t resized(int32_t part, double scale)
{
    const double length = floor(sqrt(floor(scale * part * part + 0.5)) + 0.5);
    return (int32_t)(part < 0 ? -length : length);
}

/* The point on the edge of the disc that is the nearest one to the outer end of a line. KiCad
 * finds it from the middle of the chord, and does not take a point outside the line. */
static bool cross_disc(const CpMeasureDisc *disc, CpGeomSide line, CpBoardPoint *crossing)
{
    const double way = (double)cp_geom_square(line);
    const double part = (double)cp_geom_along(line, disc->center) / way;
    const CpBoardPoint middle = {
        (int32_t)cp_geom_round(line.from.x + part * ((double)line.to.x - line.from.x)),
        (int32_t)cp_geom_round(line.from.y + part * ((double)line.to.y - line.from.y))};
    const CpGeomSide height = {middle, disc->center};
    const int64_t distance = cp_geom_round(cp_geom_span(height));
    int64_t half = 0;
    if (distance < disc->radius - (int64_t)TANGENT) {
        half = (int64_t)sqrt((double)(disc->radius * disc->radius - distance * distance));
    }
    const double scale = (double)half * (double)half / way;
    const int32_t dx = resized(line.to.x - line.from.x, scale);
    const int32_t dy = resized(line.to.y - line.from.y, scale);
    const CpBoardPoint points[2] = {{middle.x - dx, middle.y - dy}, {middle.x + dx, middle.y + dy}};
    for (uint32_t i = 0U; i < 2U; ++i) {
        const int64_t along = cp_geom_along(line, points[i]);
        if ((along >= 0 && (double)along <= way) || square(points[i], line.from) <= NEAR
            || square(points[i], line.to) <= NEAR) {
            *crossing = points[i];
            return true;
        }
    }
    return false;
}

/* The place of point i, counted from one end. */
static uint32_t place_of(const CpMeasureRouteLine *line, uint32_t i, bool at_start)
{
    return at_start ? i : line->count - 1U - i;
}

static CpBoardPoint point_of(const CpMeasureRouteLine *line, uint32_t place)
{
    return line->points[line->first + place].at;
}

static void cut_in_via(CpMeasure *m, Chain *chain, const CpMeasureDisc *disc, bool at_start)
{
    const CpMeasureRouteLine *line = cp_measure_route_line(&m->route);
    uint32_t i = 1U;
    while (i < line->count
           && cp_measure_trace_in(disc, point_of(line, place_of(line, i, at_start)))) {
        i++;
    }
    if (i >= line->count) {
        return;
    }
    const CpGeomSide side = {point_of(line, place_of(line, i, at_start)),
                             point_of(line, place_of(line, i - 1U, at_start))};
    CpMeasureRouteCut cut = {disc->center, disc->center, place_of(line, i, at_start), at_start};
    (void)cross_disc(disc, side, &cut.crossing);
    cp_measure_route_cut(&m->route, &cut);
    chain->cuts++;
}

/* The via contains this end of the chain, and it is not the one that cut it last. In KiCad it
 * can cut the end before the other via. first is the position of the end before all cuts. */
static bool is_other(const CpMeasure *m, const Chain *chain, CpBoardRef via, bool at_start,
                     CpBoardPoint first)
{
    const CpMeasureDisc disc = cp_measure_trace_disc(m, via, chain->layer);
    return (bool)((cp_measure_trace_in(&disc, cp_measure_route_end(&m->route, at_start))
                   || cp_measure_trace_in(&disc, first))
                  && chain->last[at_start ? 1 : 0].index != via.index);
}

/* Keep a via that can cut the chain. */
static void keep_via(Chain *chain, uint32_t via)
{
    bool found = false;
    for (uint32_t i = 0U; i < chain->via_count; ++i) {
        found = (bool)(found || chain->vias[i] == via);
    }
    if (!found && chain->via_count < (uint32_t)MOST_VIAS) {
        chain->vias[chain->via_count] = via;
        chain->via_count++;
    }
}

static void cut_vias(CpMeasure *m, Chain *chain)
{
    const uint32_t count = chain->record->via_count;
    const bool reverse = (bool)((chain->way & (unsigned)WAY_REVERSE) != 0U);
    const CpBoardPoint first = cp_measure_route_end(&m->route, true);
    const CpBoardPoint last = cp_measure_route_end(&m->route, false);
    for (uint32_t i = 0U; i < count; ++i) {
        const uint32_t via = (chain->first_via + (reverse ? count - 1U - i : i)) % count;
        const CpBoardRef ref = cp_measure_trace_via(m, chain->record, via);
        const CpMeasureDisc disc = cp_measure_trace_disc(m, ref, chain->layer);
        const bool start = cp_measure_trace_in(&disc, cp_measure_route_end(&m->route, true));
        const bool end = cp_measure_trace_in(&disc, cp_measure_route_end(&m->route, false));
        if (start || end) {
            cut_in_via(m, chain, &disc, start);
            chain->last[start ? 1 : 0] = ref;
            keep_via(chain, via);
        }
    }
    for (uint32_t i = 0U; i < count; ++i) {
        const CpBoardRef ref = cp_measure_trace_via(m, chain->record, i);
        if (is_other(m, chain, ref, true, first) || is_other(m, chain, ref, false, last)) {
            keep_via(chain, i);
        }
    }
    /* Each cut calculates the arcs again, so the order of two cuts always has an effect. */
    chain->unsure |= chain->via_count > 1U ? (unsigned)WAY_REVERSE : 0U;
}

/* ---- Cut the chain in a pad -------------------------------------------------------------- */

typedef struct {
    const CpGeomShapes *list;
    bool rough;    /* Each edge can be round: its shape does not tell where. */
    bool turned;   /* Its sides are not level. */
    bool early;    /* See WAY_EARLY. */
    int64_t curve; /* The round edges are this far inside: see WAY_CURVES and WAY_CORNER. */
} PadCopper;

/* The nearest edge of the shape is round: the nearest point of its inner line is a corner. */
static bool is_round(const CpGeomShape *shape, CpBoardPoint point)
{
    const CpGeomShape inner = {shape->points, shape->count, 0, shape->filled};
    const CpGeomShape dot = {&point, 1U, 0, false};
    CpGeomGap gap = {0};
    if (shape->radius == 0 || cp_geom_distance(&inner, &dot, &gap) != CP_GEOM_OK) {
        return false;
    }
    for (uint32_t i = 0U; i < shape->count; ++i) {
        if (same(shape->points[i], gap.from)) {
            return true;
        }
    }
    return false;
}

/* The point is this deep in the copper of the pad, or deeper where the edge is not exact. */
static bool is_deep(const PadCopper *pad, CpBoardPoint point, int64_t least)
{
    for (uint32_t i = 0U; i < pad->list->shape_count; ++i) {
        const CpGeomShape *shape = &pad->list->shapes[i];
        int64_t depth = 0;
        if (cp_geom_depth(shape, point, &depth) == CP_GEOM_OK && depth >= least
            && (depth >= pad->curve
                || (!pad->rough && !is_round(shape, point)
                    && (!pad->turned || depth >= (int64_t)PAD_TURNED)))) {
            return true;
        }
    }
    return false;
}

static bool on_pad(const PadCopper *pad, CpBoardPoint point)
{
    return is_deep(pad, point, 0);
}

/* The same for a corner of a trace. In KiCad, a corner on the upper or right edge is not in the
 * pad, but one on the lower or left edge is. */
static bool in_pad(const PadCopper *pad, CpBoardPoint point)
{
    const CpBoardPoint beside = {point.x + 1, point.y - 1};
    return pad->turned ? is_deep(pad, point, -(int64_t)PAD_TURNED)
                       : (bool)(on_pad(pad, point) && on_pad(pad, beside));
}

/* The edge at this point is round, or can be: KiCad has a line inside of it. */
static bool at_round_edge(const PadCopper *pad, CpBoardPoint point)
{
    bool found = pad->rough;
    for (uint32_t i = 0U; !found && i < pad->list->shape_count; ++i) {
        const CpGeomShape *shape = &pad->list->shapes[i];
        int64_t depth = 0;
        found = (bool)(cp_geom_depth(shape, point, &depth) == CP_GEOM_OK
                       && depth >= -(int64_t)PAD_TURNED && depth <= (int64_t)PAD_CURVE
                       && is_round(shape, point));
    }
    return found;
}

static bool at_edge(const PadCopper *pad, CpBoardPoint point)
{
    for (uint32_t i = 0U; i < pad->list->shape_count; ++i) {
        int64_t depth = 0;
        if (cp_geom_depth(&pad->list->shapes[i], point, &depth) == CP_GEOM_OK
            && depth >= -(int64_t)PAD_TURNED && depth <= (int64_t)PAD_TURNED) {
            return true;
        }
    }
    return false;
}

/* KiCad can have another edge at this point. */
static bool at_rough_edge(const PadCopper *pad, CpBoardPoint point)
{
    return (bool)((pad->turned && at_edge(pad, point)) || at_round_edge(pad, point));
}

/* A piece of the chain: a line or a part of an arc. */
typedef struct {
    CpGeomSide side;
    const CpMeasureRouteArc *arc;
    double from;
    double to;
} Piece;

static CpBoardPoint piece_at(const Piece *piece, double part)
{
    if (piece->arc != NULL) {
        return cp_measure_route_arc_at(piece->arc, piece->from + part * (piece->to - piece->from));
    }
    const CpBoardPoint point = {
        (int32_t)cp_geom_round(piece->side.from.x
                               + part * ((double)piece->side.to.x - piece->side.from.x)),
        (int32_t)cp_geom_round(piece->side.from.y
                               + part * ((double)piece->side.to.y - piece->side.from.y))};
    return point;
}

/* The points of the line are up to POINT_BESIDE beside the arc. So the arc can cross the edge a
 * little before the inner point or behind the outer one, and KiCad then takes this place. Make the
 * piece longer by one step at such an end. */
static bool reach_edge(const PadCopper *pad, Piece *piece)
{
    const double step = piece->to - piece->from;
    if (!on_pad(pad, piece_at(piece, 0.0))) {
        piece->from = fmax(0.0, fmin(1.0, piece->from - step));
    }
    if (on_pad(pad, piece_at(piece, 1.0))) {
        piece->to = fmax(0.0, fmin(1.0, piece->to + step));
    }
    return (bool)(on_pad(pad, piece_at(piece, 0.0)) && !on_pad(pad, piece_at(piece, 1.0)));
}

/* The arc itself crosses the edge at another point than the line between its points. */
static Piece piece_of(const CpMeasure *m, const PadCopper *pad, uint32_t inner, uint32_t outer)
{
    const CpMeasureRouteLine *line = cp_measure_route_line(&m->route);
    const CpBoardPoint in = point_of(line, inner);
    const CpBoardPoint out = point_of(line, outer);
    const int32_t number = cp_measure_route_arc(line, inner > outer ? inner : outer);
    Piece piece = {{in, out}, NULL, 0.0, 1.0};
    if (number != CP_MEASURE_ROUTE_STRAIGHT
        && m->route.arcs[number].radius < (double)INT32_MAX / 2.0) {
        const CpMeasureRouteArc *arc = &m->route.arcs[number];
        piece.from = same(in, arc->start) ? 0.0 : cp_measure_route_arc_part(arc, in);
        piece.from = same(in, arc->end) ? 1.0 : piece.from;
        piece.to = same(out, arc->end) ? 1.0 : cp_measure_route_arc_part(arc, out);
        piece.to = same(out, arc->start) ? 0.0 : piece.to;
        piece.arc = arc;
        if (!reach_edge(pad, &piece)) {
            piece.arc = NULL;
        }
    }
    return piece;
}

static CpBoardPoint cross_pad(const PadCopper *pad, const Piece *piece)
{
    double low = 0.0;
    double high = 1.0;
    for (int i = 0; i < (int)HALVINGS && !same(piece_at(piece, low), piece_at(piece, high)); ++i) {
        const double middle = (low + high) / 2.0;
        if (on_pad(pad, piece_at(piece, middle))) {
            low = middle;
        } else {
            high = middle;
        }
    }
    return piece_at(piece, low);
}

/* KiCad goes from the place where the arc crosses the edge to its next point outside of the pad.
 * This point is up to POINT_BESIDE beside the arc, so it can be before this place, and the way then
 * goes back. This is longer by up to POINT_BESIDE / tan(angle / 2), with the angle between the arc
 * and the edge. At a round edge the place in KiCad is not exact, so this can occur or not, for the
 * length and for the difference of the ways: twice. The sides of the edge in KiCad are turned by up
 * to ROUND_TURN. For a smaller angle, the limit is the part of the arc where the edge can be. */
static int64_t back_error(const PadCopper *pad, const Piece *piece, CpBoardPoint crossing)
{
    PadCopper inner = *pad;
    Piece longer = *piece;
    inner.curve = (int64_t)PAD_CURVE;
    if (piece->arc == NULL) {
        return 0;
    }
    for (int i = 0; i < (int)BACK_STEPS && !on_pad(&inner, piece_at(&longer, 0.0)); ++i) {
        longer.from = fmax(0.0, fmin(1.0, longer.from - (piece->to - piece->from)));
    }
    const CpGeomSide way = {cross_pad(&inner, &longer), crossing};
    const double part = cp_geom_span(way);
    const double angle = asin(fmin(1.0, (double)PAD_CURVE / fmax(1.0, part))) - ROUND_TURN;
    const double most = 2.0 * part + 2.0 * POINT_BESIDE;
    const double back = angle > 0.0 ? fmin(most, POINT_BESIDE / tan(angle / 2.0)) : most;
    return (int64_t)ceil(2.0 * back);
}

static void cut_in_pad(CpMeasure *m, Chain *chain, const PadCopper *pad, CpMeasureRouteCut *cut)
{
    const CpMeasureRouteLine *line = cp_measure_route_line(&m->route);
    uint32_t i = 1U;
    while (i < line->count && in_pad(pad, point_of(line, place_of(line, i, cut->at_start)))) {
        i++;
    }
    const uint32_t inner = place_of(line, i - 1U, cut->at_start);
    if (i >= line->count) {
        return;
    }
    cut->keep = place_of(line, i, cut->at_start);
    const Piece piece = piece_of(m, pad, inner, cut->keep);
    const bool edge = at_edge(pad, point_of(line, inner));
    chain->unsure |= edge ? (unsigned)WAY_EARLY : 0U;
    cut->crossing = edge && pad->early ? point_of(line, inner) : cross_pad(pad, &piece);
    chain->unsure |= at_rough_edge(pad, cut->crossing) ? (unsigned)WAY_CURVES : 0U;
    chain->back += at_round_edge(pad, cut->crossing) ? back_error(pad, &piece, cut->crossing) : 0;
    cp_measure_route_cut(&m->route, cut);
    chain->cuts++;
}

static int64_t curve_of(unsigned way)
{
    if ((way & (unsigned)WAY_CURVES) != 0U) {
        return (int64_t)PAD_CURVE;
    }
    return (way & (unsigned)WAY_CORNER) != 0U ? (int64_t)PAD_TURNED : -(int64_t)PAD_TURNED;
}

/* The shape of a pad with round and cut corners has points for its arcs. */
static bool has_rough_edge(const CpBoardCopper *copper)
{
    return (bool)(copper->outline == CP_BOARD_OUTLINE_CUSTOM
                  || (copper->chamfer != 0U && copper->round_ratio > 0.0));
}

/* Only a pad with its middle exactly at an end of the chain cuts it. */
static bool cut_pad(CpMeasure *m, Chain *chain, CpBoardRef ref)
{
    const CpBoardPad *pad = &m->index->pads[ref.index];
    const CpBoardPoint start = cp_measure_route_end(&m->route, true);
    const CpBoardPoint end = cp_measure_route_end(&m->route, false);
    const CpBoardCopper *copper = cp_board_copper_at(m->index, ref, chain->layer);
    if (copper == NULL || (!same(start, pad->position) && !same(end, pad->position))) {
        return true;
    }
    cp_geom_shapes_clear(&m->shapes);
    const CpGeomStatus status = cp_geom_board_shapes(m->index, ref, chain->layer, &m->shapes);
    if (status != CP_GEOM_OK) {
        cp_measure_geom_failed(m, status);
        return false;
    }
    const PadCopper shape = {&m->shapes, has_rough_edge(copper),
                             (bool)(fmod(pad->angle, 90.0) != 0.0),
                             (bool)((chain->way & (unsigned)WAY_EARLY) != 0U),
                             curve_of(chain->way)};
    const bool at_start = in_pad(&shape, start);
    chain->unsure |= at_rough_edge(&shape, start) || at_rough_edge(&shape, end)
        ? (unsigned)WAY_CURVES | (unsigned)WAY_CORNER : 0U;
    if (at_start || in_pad(&shape, end)) {
        CpMeasureRouteCut cut = {pad->position, pad->position, 0U, at_start};
        const int side = at_start ? 1 : 0;
        chain->unsure |= chain->last[0].kind == CP_BOARD_KIND_PAD
            || chain->last[1].kind == CP_BOARD_KIND_PAD ? (unsigned)WAY_REVERSE : 0U;
        cut_in_pad(m, chain, &shape, &cut);
        chain->last[side] = ref;
    }
    return true;
}

static bool cut_pads(CpMeasure *m, Chain *chain)
{
    const uint32_t count = chain->record->pad_count;
    const bool reverse = (bool)((chain->way & (unsigned)WAY_REVERSE) != 0U);
    bool good = true;
    for (uint32_t i = 0U; i < count; ++i) {
        const uint32_t item = chain->record->first_item + (reverse ? count - 1U - i : i);
        good = (bool)(cut_pad(m, chain, m->index->net_items[item]) && good);
    }
    return good;
}

/* ---- The traces ---------------------------------------------------------------------------- */

static bool chain_length(CpMeasure *m, Chain *chain, uint32_t first, CpMeasureSum *length)
{
    const CpBoardRef none = {CP_BOARD_KIND_NONE, CP_BOARD_NONE};
    uint32_t arcs = 0U;
    chain->round++;
    chain->cuts = 0U;
    chain->back = 0;
    chain->last[0] = none;
    chain->last[1] = none;
    build_chain(m, chain, first);
    chain->unsure |= m->route.mixed ? (unsigned)WAY_TURNED : 0U;
    cut_vias(m, chain);
    const bool good = cut_pads(m, chain);
    length->total = cp_measure_route_length(&m->route, &arcs);
    length->error = (int64_t)chain->cuts * (int64_t)CUT_ERROR + (int64_t)arcs * (int64_t)ARC_ERROR
        + chain->back;
    if (m->route.full) {
        cp_measure_geom_failed(m, CP_GEOM_FULL);
    }
    return (bool)(good && !m->route.full);
}

static int64_t larger(int64_t one, int64_t two)
{
    return one > two ? one : two;
}

static int64_t distance(int64_t one, int64_t two)
{
    return one > two ? one - two : two - one;
}

/* Three vias have six orders. Start with each of them, in both directions. */
static bool measure_orders(CpMeasure *m, Chain *chain, uint32_t first, const CpMeasureSum *sum,
                           int64_t *order)
{
    bool good = true;
    for (uint32_t i = 2U; good && chain->via_count > 2U && i < 2U * chain->via_count; ++i) {
        CpMeasureSum other = {0, 0};
        chain->way = i % 2U == 0U ? (unsigned)WAY_KICAD : (unsigned)WAY_REVERSE;
        chain->first_via = chain->vias[i / 2U];
        good = chain_length(m, chain, first, &other);
        *order = larger(*order, distance(other.total, sum->total));
    }
    chain->first_via = 0U;
    return good;
}

/* The length of a chain, with the differences of the ways that are possible in KiCad. */
static bool measure_chain(CpMeasure *m, Chain *chain, uint32_t first, CpMeasureSum *sum)
{
    static const unsigned ways[] = {
        WAY_CURVES, WAY_CORNER, WAY_TURNED, WAY_REVERSE,
        (unsigned)WAY_TURNED | (unsigned)WAY_REVERSE,
        WAY_EARLY, (unsigned)WAY_EARLY | (unsigned)WAY_TURNED,
        (unsigned)WAY_EARLY | (unsigned)WAY_REVERSE,
        (unsigned)WAY_EARLY | (unsigned)WAY_TURNED | (unsigned)WAY_REVERSE};
    int64_t curves = 0;
    int64_t order = 0;
    chain->first_round = chain->round + 1U;
    chain->way = (unsigned)WAY_KICAD;
    chain->unsure = 0U;
    chain->via_count = 0U;
    bool good = chain_length(m, chain, first, sum);
    const unsigned unsure = chain->unsure;
    const bool wrong = m->route.wrong;
    for (size_t k = 0U; good && k < sizeof ways / sizeof ways[0]; ++k) {
        CpMeasureSum other = {0, 0};
        if ((unsure & ways[k]) == ways[k]) {
            chain->way = ways[k];
            good = chain_length(m, chain, first, &other);
            const int64_t more = distance(other.total, sum->total);
            curves = k < 2U ? larger(curves, more) : curves;
            order = k < 2U ? order : larger(order, more);
        }
    }
    good = (bool)(good && measure_orders(m, chain, first, sum, &order));
    /* KiCad rounds the sloped edges of a pad in its own way, for example those of a trapezoid. If an
     * arc crosses such an edge at a small angle, a difference of the ways is then larger by up to
     * 2.5 %, as tests with KiCad on random arcs show. The part has two times this. */
    sum->error += curves + order + (curves + order + (int64_t)WAY_PART - 1) / (int64_t)WAY_PART;
    m->route.wrong = wrong;
    return good;
}

bool cp_measure_trace_sum(CpMeasure *m, const CpBoardNet *record, CpMeasureSum *sum)
{
    Chain chain = {.record = record, .round = 0U};
    bool good = true;
    bool wrong = false;
    for (uint32_t i = 0U; good && i < record->track_count; ++i) {
        CpMeasureSum one = {0, 0};
        chain.layer = m->index->tracks[net_track(m, record, i).index].layer;
        if (m->route.used[i] == 0U && (uint32_t)chain.layer < m->index->copper_count) {
            good = measure_chain(m, &chain, i, &one);
            wrong = (bool)(m->route.wrong || wrong);
            sum->total += one.total;
            sum->error += one.error;
        }
    }
    if (wrong) {
        cp_measure_incomplete(m, "KiCad has a wrong length for an arc that ends in a via or a pad "
                                 "of ");
        cp_measure_say_net(m, (uint32_t)(record - m->index->nets));
        cp_measure_say(m, ".");
    }
    return (bool)(good && !wrong);
}
