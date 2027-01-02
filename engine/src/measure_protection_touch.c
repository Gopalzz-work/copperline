#include "measure_protection.h"
#include <math.h>
#include "geom_math.h"
#include "measure_box.h"

/* Does a pad touch a trace of a path, before the path leaves this trace? This is the definition of "Order of the path" in
 * docs/measurements/protection.md.
 *
 * A trace is straight or an arc. A place on it has a distance along its middle line and a distance beside it. */

enum {
    STEPS = 48,   /* Straight lines in the place of a part of an arc. */
    SIDES = 2,
    CUTS_MAX = 8, /* A straight line crosses the edges and the ends of an arc at most six times. */
    FLUSH = 1,    /* A pad on the edge of a trace touches it. This is the error of a rounded point. */
    APART = 1000, /* A pad that is farther from the trace does not touch it: the error of a round edge. */
    PLACE = 50000 /* The error of the place where a path leaves a trace, at a corner with a round edge. */
};

/* A path with a smaller cosine of its angle to the trace goes across the trace, and not along it. Between the two values it is
 * not sure. */
static const double ALONG = 0.9;
static const double ACROSS = 0.5;
static const double FULL_TURN = 6.283185307179586;

/* A point or a direction. */
typedef struct {
    double x;
    double y;
} Vector;

/* The middle line of a trace. */
typedef struct {
    Vector origin; /* The start, or the center of the arc. */
    double length;
    double half;   /* Half the width. */
    double radius; /* 0 for a straight trace. */
    double angle;  /* The direction, or the start of the arc. */
    double turn;   /* 1 or -1 for an arc. */
} Trace;

/* A part of the trace, from a place to another one in the direction of the path. */
typedef struct {
    double from;
    double to;
    double over; /* The path goes on over the end of the trace by this distance. */
    bool sure;   /* The path goes along the trace. */
} Piece;

/* Where a straight part of the path goes across an edge or an end of a trace: from 0 to 1. */
typedef struct {
    double at[CUTS_MAX];
    uint32_t count;
} Cuts;

typedef struct {
    CpBoardLayer layer;
    uint32_t pad;
    bool before; /* A trace counts only up to the place where the path leaves it. */
} Target;

/* ---- A trace ------------------------------------------------------------------------- */

static Vector between(CpBoardPoint from, CpBoardPoint to)
{
    const Vector way = {(double)to.x - (double)from.x, (double)to.y - (double)from.y};
    return way;
}

static double cross(Vector one, Vector two)
{
    return one.x * two.y - one.y * two.x;
}

static double dot(Vector one, Vector two)
{
    return one.x * two.x + one.y * two.y;
}

/* The turn from one direction to another one, from 0 to a full circle. */
static double turn_to(double from, double to)
{
    const double turn = fmod(to - from, FULL_TURN);
    return turn < 0.0 ? turn + FULL_TURN : turn;
}

static Trace trace_of(const CpBoardSegment *segment)
{
    const Vector mid = between(segment->start, segment->mid);
    const Vector end = between(segment->start, segment->end);
    const double twice = 2.0 * cross(mid, end);
    Trace trace = {{(double)segment->start.x, (double)segment->start.y}, hypot(end.x, end.y), 0.5 * (double)segment->width, 0.0,
                   atan2(end.y, end.x), 1.0};
    if (!segment->arc || !(fabs(twice) > 0.0)) {
        return trace;
    }
    const Vector center = {(end.y * dot(mid, mid) - mid.y * dot(end, end)) / twice,
                           (mid.x * dot(end, end) - end.x * dot(mid, mid)) / twice};
    const double start = atan2(-center.y, -center.x);
    const double stop = atan2(end.y - center.y, end.x - center.x);
    trace.origin.x += center.x;
    trace.origin.y += center.y;
    trace.radius = hypot(center.x, center.y);
    trace.angle = start;
    trace.turn = twice > 0.0 ? 1.0 : -1.0;
    trace.length = trace.radius * (trace.turn > 0.0 ? turn_to(start, stop) : turn_to(stop, start));
    return trace;
}

static CpBoardPoint place_on(const Trace *trace, double along, double beside)
{
    const bool arc = (bool)(trace->radius > 0.0);
    const double angle = arc ? trace->angle + trace->turn * along / trace->radius : trace->angle;
    const double ahead = arc ? fmax(trace->radius + beside, 0.0) : along;
    const double left = arc ? 0.0 : beside;
    const CpBoardPoint point = {(int32_t)cp_geom_round(trace->origin.x + cos(angle) * ahead - sin(angle) * left),
                                (int32_t)cp_geom_round(trace->origin.y + sin(angle) * ahead + cos(angle) * left)};
    return point;
}

/* The place of a point along the trace. It is less than 0 before the start, and more than the length behind the end. */
static double along_of(const Trace *trace, Vector point)
{
    const Vector way = {point.x - trace->origin.x, point.y - trace->origin.y};
    if (!(trace->radius > 0.0)) {
        return way.x * cos(trace->angle) + way.y * sin(trace->angle);
    }
    const double circle = trace->radius * FULL_TURN;
    const double angle = atan2(way.y, way.x);
    const double along = trace->radius * (trace->turn > 0.0 ? turn_to(trace->angle, angle) : turn_to(angle, trace->angle));
    return along > 0.5 * (trace->length + circle) ? along - circle : along;
}

/* The distance of a point from the middle line. */
static double beside_of(const Trace *trace, Vector point)
{
    const Vector way = {point.x - trace->origin.x, point.y - trace->origin.y};
    return trace->radius > 0.0 ? hypot(way.x, way.y) - trace->radius
                               : way.y * cos(trace->angle) - way.x * sin(trace->angle);
}

static double inside(const Trace *trace, double along)
{
    return fmin(fmax(along, 0.0), trace->length);
}

/* ---- The path on a trace ------------------------------------------------------------- */

static void add_cut(Cuts *cuts, double at)
{
    uint32_t i = cuts->count;
    if (!(at > 0.0 && at < 1.0) || i >= (uint32_t)CUTS_MAX) {
        return;
    }
    for (; i > 0U && cuts->at[i - 1U] > at; --i) {
        cuts->at[i] = cuts->at[i - 1U];
    }
    cuts->at[i] = at;
    cuts->count++;
}

/* Where the line start + t * way crosses a straight line through the origin with this direction. */
static void cut_line(Cuts *cuts, Vector start, Vector way, double angle)
{
    const Vector line = {cos(angle), sin(angle)};
    const double speed = cross(way, line);
    if (fabs(speed) > 0.0) {
        add_cut(cuts, -cross(start, line) / speed);
    }
}

static void cut_circle(Cuts *cuts, Vector start, Vector way, double radius)
{
    const double size = dot(way, way);
    const double half = dot(start, way);
    const double rest = half * half - size * (dot(start, start) - radius * radius);
    if (radius > 0.0 && rest > 0.0 && size > 0.0) {
        add_cut(cuts, (-half - sqrt(rest)) / size);
        add_cut(cuts, (-half + sqrt(rest)) / size);
    }
}

/* The places where a straight part of the path comes to the trace or leaves it. */
static void find_cuts(const Trace *trace, CpGeomSide part, double most, Cuts *cuts)
{
    const Vector way = between(part.from, part.to);
    const Vector start = {(double)part.from.x - trace->origin.x, (double)part.from.y - trace->origin.y};
    const double side = 0.25 * FULL_TURN;
    cuts->count = 0U;
    if (trace->radius > 0.0) {
        cut_circle(cuts, start, way, trace->radius - most);
        cut_circle(cuts, start, way, trace->radius + most);
        cut_line(cuts, start, way, trace->angle);
        cut_line(cuts, start, way, trace->angle + trace->turn * trace->length / trace->radius);
        return;
    }
    const Vector ahead = {cos(trace->angle), sin(trace->angle)};
    const Vector end = {start.x - ahead.x * trace->length, start.y - ahead.y * trace->length};
    const Vector left = {start.x + ahead.y * most, start.y - ahead.x * most};
    const Vector right = {start.x - ahead.y * most, start.y + ahead.x * most};
    cut_line(cuts, start, way, trace->angle + side);
    cut_line(cuts, end, way, trace->angle + side);
    cut_line(cuts, left, way, trace->angle);
    cut_line(cuts, right, way, trace->angle);
}

static Vector point_at(CpGeomSide part, double at)
{
    const Vector way = between(part.from, part.to);
    const Vector point = {(double)part.from.x + way.x * at, (double)part.from.y + way.y * at};
    return point;
}

/* Place number i of the cuts. 0 is the start of this part of the path, and the last one is its end. */
static double cut_at(const Cuts *cuts, uint32_t i)
{
    const double at = i > 0U && i <= cuts->count ? cuts->at[i - 1U] : 1.0;
    return i == 0U ? 0.0 : at;
}

/* The path is on the trace between cut number i and the next one. */
static bool is_on(const Trace *trace, CpGeomSide part, const Cuts *cuts, uint32_t i)
{
    const Vector middle = point_at(part, 0.5 * (cut_at(cuts, i) + cut_at(cuts, i + 1U)));
    const double along = along_of(trace, middle);
    return (bool)(along >= 0.0 && along <= trace->length && fabs(beside_of(trace, middle)) <= trace->half + (double)APART);
}

/* The next part of the trace that the path is on, from cut number first on. Return the number of the cut behind it, or 0 if there
 * is no more. */
static uint32_t next_piece(const Trace *trace, CpGeomSide part, const Cuts *cuts, uint32_t first, Piece *piece)
{
    uint32_t start = first;
    while (start <= cuts->count && !is_on(trace, part, cuts, start)) {
        ++start;
    }
    if (start > cuts->count) {
        return 0U;
    }
    uint32_t end = start + 1U;
    while (end <= cuts->count && is_on(trace, part, cuts, end)) {
        ++end;
    }
    piece->from = inside(trace, along_of(trace, point_at(part, cut_at(cuts, start))));
    piece->to = inside(trace, along_of(trace, point_at(part, cut_at(cuts, end))));
    const bool at_end = (bool)(piece->to <= (double)FLUSH || piece->to >= trace->length - (double)FLUSH);
    piece->over = at_end ? (1.0 - cut_at(cuts, end)) * cp_geom_span(part) : 0.0;
    return end;
}

/* The path goes along this part of the trace, or perhaps. */
static bool goes_along(const Trace *trace, CpGeomSide part, Piece *piece)
{
    const Vector line = between(place_on(trace, piece->from, 0.0), place_on(trace, piece->to, 0.0));
    const Vector way = between(part.from, part.to);
    const double size = hypot(line.x, line.y) * hypot(way.x, way.y);
    piece->sure = (bool)(dot(line, way) >= ALONG * size);
    return (bool)(size > 0.0 && dot(line, way) >= ACROSS * size);
}

/* ---- The pad ------------------------------------------------------------------------- */

static bool is_near(CpMeasure *m, const CpGeomShape *shape, const Target *target, double most)
{
    return (bool)((double)cp_protect_gap(m, shape, target->layer, target->pad) <= most);
}

/* The pad is near the round end of the trace at a place. */
static bool is_near_end(CpMeasure *m, const Trace *trace, double along, const Target *target, double most)
{
    const CpBoardPoint point = place_on(trace, along, 0.0);
    const CpGeomShape end = {&point, 1U, (int32_t)trace->half, false};
    return is_near(m, &end, target, most);
}

/* The pad is near the copper of the trace between two places, with straight ends. less makes the trace narrower. */
static bool is_near_piece(CpMeasure *m, const Trace *trace, const Piece *piece, const Target *target, const double limits[2])
{
    const uint32_t steps = trace->radius > 0.0 ? (uint32_t)STEPS : 1U;
    const double half = fmax(trace->half - limits[0], 0.0);
    CpBoardPoint points[(STEPS + 1) * SIDES];
    const CpGeomShape shape = {points, 2U * (steps + 1U), 0, true};
    for (uint32_t i = 0U; i <= steps; ++i) {
        const double along = piece->from + (piece->to - piece->from) * (double)i / (double)steps;
        points[i] = place_on(trace, along, half);
        points[shape.count - 1U - i] = place_on(trace, along, -half);
    }
    return is_near(m, &shape, target, limits[1]);
}

/* The same part with another end, and for a distance above 0 also with an earlier start: at a corner, the path goes along the
 * inner edge, and the copper of the corner is before it. */
static Piece moved(const Trace *trace, const Piece *piece, double by)
{
    const double way = piece->to > piece->from ? 1.0 : -1.0;
    Piece result = *piece;
    result.to = inside(trace, piece->to + way * by);
    result.to = (result.to - piece->from) * way < 0.0 ? piece->from : result.to;
    result.from = by > 0.0 ? inside(trace, piece->from - way * 2.0 * trace->half) : piece->from;
    return result;
}

static CpProtectTouch touches_piece(CpMeasure *m, const Trace *trace, const Piece *piece, const Target *target)
{
    const double step = trace->radius > 0.0 ? (piece->to - piece->from) / trace->radius / (double)STEPS : 0.0;
    const double error = (trace->radius + trace->half) * step * step / 8.0;
    const double close[2] = {error, (double)FLUSH};
    const double wide[2] = {0.0, 4.0 * error + (double)APART};
    const bool end = (bool)(!target->before || piece->over >= trace->half);
    const Piece least = target->before && !end ? moved(trace, piece, -(double)PLACE) : *piece;
    const Piece most = target->before ? moved(trace, piece, (double)PLACE) : *piece;
    if (piece->sure
        && ((end && is_near_end(m, trace, piece->to, target, close[1])) || is_near_piece(m, trace, &least, target, close))) {
        return CP_PROTECT_TOUCHES;
    }
    return is_near_end(m, trace, most.from, target, wide[1])
            || ((end || piece->over > 0.0) && is_near_end(m, trace, piece->to, target, wide[1]))
            || is_near_piece(m, trace, &most, target, wide)
        ? CP_PROTECT_MAYBE : CP_PROTECT_APART;
}

static CpProtectTouch touches_trace(CpMeasure *m, const Trace *trace, CpGeomSide part, const Target *target)
{
    CpProtectTouch best = CP_PROTECT_APART;
    Cuts cuts;
    Piece piece = {0.0, 0.0, 0.0, false};
    find_cuts(trace, part, trace->half + (double)APART, &cuts);
    for (uint32_t next = next_piece(trace, part, &cuts, 0U, &piece); next > 0U && best != CP_PROTECT_TOUCHES;
         next = next_piece(trace, part, &cuts, next, &piece)) {
        const CpProtectTouch touch = goes_along(trace, part, &piece) ? touches_piece(m, trace, &piece, target) : CP_PROTECT_APART;
        best = touch > best ? touch : best;
    }
    return best;
}

/* The pad touches a trace of this straight part of the path. */
static CpProtectTouch touches_part(CpMeasure *m, uint32_t net, CpGeomSide part, const Target *target)
{
    const CpBoardNet *record = &m->index->nets[net];
    const CpBoardBox box = cp_measure_larger_box(m->index->pads[target->pad].box, (int64_t)PLACE);
    const CpBoardBox way = cp_measure_line_box(part);
    CpProtectTouch best = CP_PROTECT_APART;
    for (uint32_t i = 0U; best != CP_PROTECT_TOUCHES && i < record->track_count; ++i) {
        const CpBoardSegment *segment = &m->index->tracks[m->index->net_items[record->first_item + record->pad_count + i].index];
        if (segment->layer != target->layer || !cp_measure_boxes_touch(segment->box, box)
            || !cp_measure_boxes_near(way, box, 2 * (int64_t)segment->width)) {
            continue;
        }
        const Trace trace = trace_of(segment);
        const CpProtectTouch touch = touches_trace(m, &trace, part, target);
        best = touch > best ? touch : best;
    }
    return best;
}

/* The path goes over the ring of a via, or it changes its layer there, and the pad touches this ring. So the path comes to both at the
 * same time. */
static CpProtectTouch touches_ring(CpMeasure *m, CpGeomSide part, const Target *target)
{
    const CpBoardNet *record = &m->index->nets[m->index->pads[target->pad].net];
    const CpBoardBox box = cp_measure_larger_box(m->index->pads[target->pad].box, (int64_t)APART);
    const CpBoardPoint line[2] = {part.from, part.to};
    const CpGeomShape way = {line, 2U, 0, false};
    CpProtectTouch best = CP_PROTECT_APART;
    for (uint32_t i = 0U; best != CP_PROTECT_TOUCHES && i < record->via_count; ++i) {
        const CpBoardRef ref = m->index->net_items[record->first_item + record->pad_count + record->track_count + i];
        const CpBoardCopper *copper = cp_board_copper_at(m->index, ref, target->layer);
        CpGeomGap gap = {0, {0, 0}, {0, 0}};
        if (copper == NULL) {
            continue;
        }
        const CpGeomShape ring = {&copper->center, 1U, copper->size.x / 2, false};
        const CpBoardBox around = cp_measure_larger_box((CpBoardBox){copper->center, copper->center}, ring.radius);
        if (!cp_measure_boxes_touch(around, box) || cp_geom_distance(&way, &ring, &gap) != CP_GEOM_OK || gap.distance > 0) {
            continue;
        }
        const double space = (double)cp_protect_gap(m, &ring, target->layer, target->pad);
        const CpProtectTouch near = space <= (double)APART ? CP_PROTECT_MAYBE : CP_PROTECT_APART;
        const CpProtectTouch touch = space <= (double)FLUSH ? CP_PROTECT_TOUCHES : near;
        best = touch > best ? touch : best;
    }
    return best;
}

/* The pad touches a trace or a ring on this straight part of the path. */
static CpProtectTouch touches_copper(CpMeasure *m, CpGeomSide part, const Target *target)
{
    const CpProtectTouch trace = touches_part(m, m->index->pads[target->pad].net, part, target);
    const CpProtectTouch ring = touches_ring(m, part, target);
    if (trace == CP_PROTECT_TOUCHES || ring == CP_PROTECT_TOUCHES) {
        return CP_PROTECT_TOUCHES;
    }
    return trace == CP_PROTECT_MAYBE || ring == CP_PROTECT_MAYBE ? CP_PROTECT_MAYBE : CP_PROTECT_APART;
}

CpProtectTouch cp_protect_touches(CpMeasure *m, const CpProtectPath *path, uint32_t pad, bool before)
{
    CpProtectTouch best = cp_protect_goes_over(m, path, pad) ? CP_PROTECT_TOUCHES : CP_PROTECT_APART;
    for (uint32_t i = 0U; best != CP_PROTECT_TOUCHES && i + 1U < path->count; ++i) {
        const CpGeomSide part = {path->stops[i].at, path->stops[i + 1U].at};
        const Target target = {(CpBoardLayer)path->stops[i].layer, pad, before};
        if (path->stops[i].layer == path->stops[i + 1U].layer) {
            const CpProtectTouch touch = touches_copper(m, part, &target);
            best = touch > best ? touch : best;
        }
    }
    return best;
}
