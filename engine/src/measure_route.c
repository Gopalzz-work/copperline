#include "measure_route.h"
#include <float.h>
#include <math.h>
#include "geom_math.h"

/* The steps follow the behaviour of KiCad 10.0.9, also where it is not exact: see
 * cp_measure_route_cut. */

enum {
    FEWEST_SIDES = 8,
    FEWEST_ARC_SIDES = 2,
    FEWEST_CORNERS = 3,
    CENTER_REST = 100
};

#define FULL 360.0
#define RADIAN (3.14159265358979323846 / 180.0)

/* ---- Arcs ------------------------------------------------------------------------- */

static bool same(CpBoardPoint one, CpBoardPoint two)
{
    return (bool)(one.x == two.x && one.y == two.y);
}

/* The center of a flat arc can be far outside the board, so use no integers here. */
static double line_length(CpBoardPoint from, CpBoardPoint to)
{
    const double x = (double)to.x - from.x;
    const double y = (double)to.y - from.y;
    return sqrt(x * x + y * y);
}

/* Angles are in degrees from 0 to 360, and exact along the axes and the diagonals: the
 * number of points of an arc of 90 degrees depends on it. */
static double angle_of(CpBoardPoint center, CpBoardPoint point)
{
    const double x = (double)point.x - center.x;
    const double y = (double)point.y - center.y;
    double angle = atan2(y, x) / RADIAN;
    if (x == 0.0 || y == 0.0 || x == y || x == -y) {
        angle = 45.0 * floor(angle / 45.0 + 0.5);
    }
    return angle < 0.0 ? angle + FULL : angle;
}

/* A number with its largest error, as KiCad estimates it. */
typedef struct {
    double value;
    double error;
} Rough;

/* The error of a product or of a quotient, from the parts of the errors. */
static double product_error(double value, double one, double two)
{
    return value * sqrt(one * one + two * two);
}

/* The slope of a line. A line without a slope has no error that KiCad can calculate. */
static Rough slope_of(CpBoardPoint from, CpBoardPoint to, double upright)
{
    const double dy = (double)to.y - from.y;
    const double dx = to.x == from.x ? upright : (double)to.x - from.x;
    Rough slope = {dy / dx, 0.0};
    if (dy == 0.0) {
        slope.value = 1e-10;
        slope.error = (double)NAN;
    } else {
        slope.error = product_error(slope.value, 0.5 / dy, 0.5 / dx);
    }
    return slope;
}

/* KiCad takes a round number for the center if it is inside its error: whole 100 nm, or else
 * whole 10 nm. */
static double round_to(double value, double step)
{
    return floor((value + step / 2.0) / step) * step;
}

static double limited(double value)
{
    const double low = (double)INT32_MIN + (double)CENTER_REST;
    const double high = (double)INT32_MAX - (double)CENTER_REST;
    return fmax(low, fmin(value, high));
}

/* A center outside the coordinates of KiCad goes to their limit. The arc is then a part of the
 * wrong circle, but the length in KiCad is that of this part. Return false for such a center. */
static bool round_center(Rough x, Rough y, CpBoardPoint *center)
{
    static const double steps[] = {100.0, 10.0};
    double at_x = x.value;
    double at_y = y.value;
    for (size_t i = 0U; i < sizeof steps / sizeof steps[0]; ++i) {
        const double round_x = round_to(x.value, steps[i]);
        const double round_y = round_to(y.value, steps[i]);
        if (fabs(round_x - x.value) < x.error && fabs(round_y - y.value) < y.error) {
            at_x = round_x;
            at_y = round_y;
            break;
        }
    }
    center->x = (int32_t)cp_geom_round(limited(at_x));
    center->y = (int32_t)cp_geom_round(limited(at_y));
    return (bool)(limited(at_x) == at_x && limited(at_y) == at_y);
}

/* A quotient. Two lines with almost the same direction meet very far away. */
static double divided(double value, double by)
{
    if (by != 0.0) {
        return value / by;
    }
    return value < 0.0 ? -(double)INFINITY : (double)INFINITY;
}

/* The center of the circle through the three points, where the two lines meet that divide the
 * lines from start to mid and from mid to end. The steps and their order are those of KiCad,
 * because its result is some nanometres from the exact center, and much more for a flat arc. */
static bool find_center(const CpMeasureRouteTrack *track, CpBoardPoint *center)
{
    Rough a = slope_of(track->start, track->mid, DBL_EPSILON);
    Rough b = slope_of(track->mid, track->end, -DBL_EPSILON);
    const double part_a = a.error / a.value;
    const double part_b = b.error / b.value;
    const double high = (double)track->start.y - track->end.y;
    const double left = (double)track->start.x + track->mid.x;
    const double right = (double)track->mid.x + track->end.x;
    if (!(a.value < b.value) && !(a.value > b.value)) {
        a.value += DBL_EPSILON;
        b.value -= DBL_EPSILON;
    }
    const double one = a.value * b.value * high;
    const double two = b.value * left;
    const double three = a.value * right;
    const double both = sqrt(part_a * part_a + part_b * part_b);
    const double errors[3] = {product_error(one, both, divided(sqrt(0.5), high)),
                              product_error(two, part_b, divided(sqrt(0.5), left)),
                              product_error(three, part_a, divided(sqrt(0.5), right))};
    const Rough top = {one + two - three, sqrt(errors[0] * errors[0] + errors[1] * errors[1]
                                               + errors[2] * errors[2])};
    const Rough base = {2.0 * (b.value - a.value),
                        2.0 * sqrt(b.error * b.error + a.error * a.error)};
    Rough x = {divided(top.value, base.value), 0.0};
    x.error = product_error(x.value, divided(top.error, top.value),
                            divided(base.error, base.value));
    const Rough rise = {left / 2.0 - x.value, sqrt(0.125 + x.error * x.error)};
    Rough y = {rise.value / a.value, 0.0};
    y.error = product_error(y.value, divided(rise.error, rise.value), part_a);
    y.error = sqrt(y.error * y.error + 0.125);
    y.value += ((double)track->start.y + track->mid.y) / 2.0;
    return round_center(x, y, center);
}

/* Two lines at right angles along the axes, and a full circle, have a center that is easy to
 * find. */
static bool find_circle(const CpMeasureRouteTrack *track, CpBoardPoint *center)
{
    const CpBoardPoint start = track->start;
    const CpBoardPoint mid = track->mid;
    const CpBoardPoint end = track->end;
    const CpBoardPoint other = same(start, end) ? mid : end;
    if (same(start, end) || (start.x == mid.x && mid.y == end.y)
        || (start.y == mid.y && mid.x == end.x)) {
        center->x = (int32_t)cp_geom_round(((double)start.x + other.x) / 2.0);
        center->y = (int32_t)cp_geom_round(((double)start.y + other.y) / 2.0);
        return true;
    }
    return find_center(track, center);
}

/* The arc through three points. Return false for an arc that KiCad reads from a file as a
 * straight track: its points are on one line, or almost. */
static bool arc_through(const CpMeasureRouteTrack *track, CpMeasureRouteArc *arc)
{
    const CpGeomSide chord = {track->start, track->end};
    const int64_t side = cp_geom_side_of(chord, track->mid);
    const bool near = find_circle(track, &arc->center);
    arc->start = track->start;
    arc->end = track->end;
    arc->width = track->width;
    arc->radius = line_length(arc->center, track->start);
    arc->from = angle_of(arc->center, track->start);
    arc->angle = angle_of(arc->center, track->end) - arc->from;
    if (same(track->start, track->end)) {
        arc->angle = FULL;
        return true;
    }
    if (side < 0 && arc->angle < 0.0) {
        arc->angle += FULL;
    } else if (side >= 0 && arc->angle > 0.0) {
        arc->angle -= FULL;
    }
    return (bool)(near && side != 0);
}

/* The arc of a track. Return false for an arc that is a straight line for KiCad: it is nearer to
 * its chord than half of the largest error of its points. */
static bool find_arc(const CpMeasureRouteTrack *track, int32_t error, CpMeasureRouteArc *arc)
{
    const CpGeomSide chord = {track->start, track->end};
    const int32_t half = error / 2;
    const double flat = (double)half;
    return (bool)(track->arc && arc_through(track, arc)
                  && line_length(cp_geom_nearest(chord, track->mid), track->mid) >= flat
                  && arc->radius + arc->width / 2.0 >= flat);
}

static double arc_length(const CpMeasureRouteArc *arc)
{
    return arc->radius * fabs(arc->angle) * RADIAN;
}

/* The points of an arc: its start, count points outside the arc, and its end. */
typedef struct {
    int32_t count;
    double radius;
} Sides;

/* error is the largest distance between the arc and its points. */
static Sides find_sides(const CpMeasureRouteArc *arc, int32_t error)
{
    const double outer = floor(arc->radius + arc->width / 2.0);
    const double part = 1.0 - (double)error / outer;
    const double turn = fabs(arc->angle);
    const double step = fmin(2.0 * acos(fmax(part, -1.0)) / RADIAN,
                             FULL / (double)FEWEST_SIDES);
    int32_t count = (int32_t)cp_geom_round(turn / step);
    count = count < (int32_t)FEWEST_ARC_SIDES ? (int32_t)FEWEST_ARC_SIDES : count;
    /* The points are outside the arc by half of the largest distance to it. */
    const double corners = fmax(floor(count * FULL / turn), (double)FEWEST_CORNERS);
    const double half = cos(FULL / 2.0 / corners * RADIAN);
    const double most = floor(fabs(outer * (1.0 - 1.0 / half)) + 0.5);
    const Sides sides = {count, arc->radius + most / 2.0};
    return sides;
}

CpBoardPoint cp_measure_route_arc_at(const CpMeasureRouteArc *arc, double part)
{
    const double angle = (arc->from + arc->angle * part) * RADIAN;
    const CpBoardPoint point = {
        (int32_t)cp_geom_round(arc->center.x + arc->radius * cos(angle)),
        (int32_t)cp_geom_round(arc->center.y + arc->radius * sin(angle))};
    return point;
}

/* Point i from 0 to sides->count + 1. */
static CpBoardPoint arc_point(const CpMeasureRouteArc *arc, const Sides *sides, int32_t i)
{
    if (i == 0) {
        return arc->start;
    }
    if (i > sides->count) {
        return arc->end;
    }
    CpMeasureRouteArc outer = *arc;
    outer.radius = sides->radius;
    return cp_measure_route_arc_at(&outer, (2.0 * i - 1.0) / (2.0 * sides->count));
}

bool cp_measure_route_round(const CpMeasureRouteTrack *track, int32_t error, CpGeomShapes *list)
{
    CpMeasureRouteArc arc = {.start = track->start, .end = track->end};
    Sides sides = {0, 0.0};
    if (find_arc(track, error, &arc)) {
        sides = find_sides(&arc, error);
    }
    const uint32_t count = (uint32_t)sides.count + 2U;
    if (list->shape_count >= list->shape_capacity
        || count > list->point_capacity - list->point_count) {
        return false;
    }
    const CpGeomShape shape = {&list->points[list->point_count], count, 0, false};
    for (uint32_t i = 0U; i < count; ++i) {
        list->points[list->point_count] = arc_point(&arc, &sides, (int32_t)i);
        list->point_count++;
    }
    list->shapes[list->shape_count] = shape;
    list->shape_count++;
    return true;
}

double cp_measure_route_arc_part(const CpMeasureRouteArc *arc, CpBoardPoint point)
{
    double turn = (angle_of(arc->center, point) - arc->from) * (arc->angle < 0.0 ? -1.0 : 1.0);
    turn = turn < 0.0 ? turn + FULL : turn;
    turn = turn >= FULL ? turn - FULL : turn;
    return turn / fabs(arc->angle);
}

/* ---- The line ------------------------------------------------------------------------ */

/* The arc that starts at the point, or the one that has it. */
static int32_t arc_of(const CpMeasureRoutePoint *point)
{
    return point->second != CP_MEASURE_ROUTE_STRAIGHT ? point->second : point->first;
}

int32_t cp_measure_route_arc(const CpMeasureRouteLine *line, uint32_t i)
{
    const CpMeasureRoutePoint *point = &line->points[line->first + i];
    if (i == 0U || i >= line->count) {
        return CP_MEASURE_ROUTE_STRAIGHT;
    }
    const int32_t arc = arc_of(point - 1);
    return arc == point->first ? arc : CP_MEASURE_ROUTE_STRAIGHT;
}

const CpMeasureRouteLine *cp_measure_route_line(const CpMeasureRoute *route)
{
    return &route->lines[route->now];
}

CpBoardPoint cp_measure_route_end(const CpMeasureRoute *route, bool at_start)
{
    const CpMeasureRouteLine *line = cp_measure_route_line(route);
    return line->points[line->first + (at_start ? 0U : line->count - 1U)].at;
}

/* Add a point behind the line or before it. */
static void add_point(CpMeasureRoute *route, CpMeasureRouteLine *line,
                      const CpMeasureRoutePoint *point, bool before)
{
    if (before && line->first > 0U) {
        line->first--;
        line->points[line->first] = *point;
        line->count++;
    } else if (!before && line->first + line->count < (uint32_t)CP_MEASURE_ROUTE_POINTS) {
        line->points[line->first + line->count] = *point;
        line->count++;
    } else {
        route->full = true;
    }
}

/* Two arcs share the point where they meet. */
static void share_point(CpMeasureRoutePoint *point, int32_t arc, bool before)
{
    if (point->first == CP_MEASURE_ROUTE_STRAIGHT) {
        point->first = arc;
    } else if (before) {
        point->second = point->first;
        point->first = arc;
    } else {
        point->second = arc;
    }
}

/* Add the points of an arc that starts or ends at the end of the line. A line that does not
 * reach it gets a straight piece. */
static void add_arc(CpMeasureRoute *route, CpMeasureRouteLine *line, int32_t number, bool before)
{
    const CpMeasureRouteArc *arc = &route->arcs[number];
    const Sides sides = find_sides(arc, (int32_t)CP_MEASURE_ROUTE_ERROR);
    const uint32_t last = line->first + (before ? 0U : line->count - 1U);
    if (line->count > 0U && same(line->points[last].at, before ? arc->end : arc->start)) {
        share_point(&line->points[last], number, before);
    } else {
        const CpMeasureRoutePoint point = {before ? arc->end : arc->start, number,
                                           CP_MEASURE_ROUTE_STRAIGHT};
        add_point(route, line, &point, before);
    }
    for (int32_t i = 1; i <= sides.count + 1; ++i) {
        const CpMeasureRoutePoint point = {
            arc_point(arc, &sides, before ? sides.count + 1 - i : i), number,
            CP_MEASURE_ROUTE_STRAIGHT};
        add_point(route, line, &point, before);
    }
}

/* A point without an arc. The same point does not come two times. */
static void add_corner(CpMeasureRoute *route, CpMeasureRouteLine *line, CpBoardPoint at)
{
    const CpMeasureRoutePoint point = {at, CP_MEASURE_ROUTE_STRAIGHT, CP_MEASURE_ROUTE_STRAIGHT};
    if (line->count == 0U || !same(line->points[line->first + line->count - 1U].at, at)) {
        add_point(route, line, &point, false);
    }
}

/* Keep an arc in the list, in the direction of the line. The center is that of the arc in the
 * direction of the file, because the rounding of KiCad is not the same in both. */
static bool keep_arc(CpMeasureRoute *route, const CpMeasureRouteTrack *track, bool turned,
                     int32_t *number)
{
    if (route->arc_count >= (uint32_t)CP_MEASURE_ROUTE_ARCS) {
        route->full = (bool)(route->full || track->arc);
        return false;
    }
    *number = (int32_t)route->arc_count;
    CpMeasureRouteArc *arc = &route->arcs[route->arc_count];
    if (!find_arc(track, (int32_t)CP_MEASURE_ROUTE_ERROR, arc)) {
        return false;
    }
    if (turned) {
        arc->start = track->end;
        arc->end = track->start;
        arc->from = angle_of(arc->center, arc->start);
        arc->angle = -arc->angle;
    }
    route->arc_count++;
    return true;
}

void cp_measure_route_join(CpMeasureRoute *route, const CpMeasureRouteTrack *track, bool at_start)
{
    CpMeasureRouteLine *line = &route->lines[route->now];
    const CpBoardPoint end = cp_measure_route_end(route, at_start);
    const bool turned = !same(at_start ? track->end : track->start, end);
    int32_t number = 0;
    route->mixed = (bool)(route->mixed || turned);
    if (keep_arc(route, track, turned, &number)) {
        add_arc(route, line, number, at_start);
    } else {
        const CpMeasureRoutePoint point = {turned == at_start ? track->end : track->start,
                                           CP_MEASURE_ROUTE_STRAIGHT, CP_MEASURE_ROUTE_STRAIGHT};
        add_point(route, line, &point, at_start);
    }
}

void cp_measure_route_start(CpMeasureRoute *route, const CpMeasureRouteTrack *track, bool turned)
{
    CpMeasureRouteLine *line = &route->lines[0];
    const CpMeasureRoutePoint point = {turned ? track->end : track->start,
                                       CP_MEASURE_ROUTE_STRAIGHT, CP_MEASURE_ROUTE_STRAIGHT};
    route->now = 0U;
    route->arc_count = 0U;
    route->mixed = false;
    route->wrong = false;
    line->first = (uint32_t)CP_MEASURE_ROUTE_POINTS / 2U;
    line->count = 0U;
    add_point(route, line, &point, false);
    cp_measure_route_join(route, track, false);
    route->mixed = false;
}

/* ---- Cut an end ------------------------------------------------------------------------ */

/* The points i and i + 1 are on one arc, and i is its start. */
static bool starts_arc(const CpMeasureRoute *route, const CpMeasureRouteLine *line, uint32_t i)
{
    const CpMeasureRoutePoint *point = &line->points[line->first + i];
    return (bool)(cp_measure_route_arc(line, i + 1U) != CP_MEASURE_ROUTE_STRAIGHT
                  && (point->second != CP_MEASURE_ROUTE_STRAIGHT
                      || same(route->arcs[point->first].start, point->at)));
}

/* The last point of the arc that starts at i. */
static uint32_t arc_end(const CpMeasureRouteLine *line, uint32_t i)
{
    const int32_t arc = arc_of(&line->points[line->first + i]);
    uint32_t end = i + 1U;
    while (end + 1U < line->count && line->points[line->first + end].first == arc
           && arc_of(&line->points[line->first + end]) == arc
           && line->points[line->first + end + 1U].first == arc) {
        end++;
    }
    return end;
}

/* Move an end of an arc along its circle to a point near it. Return true if the arc is then
 * longer than before. */
static bool shorten(CpMeasureRouteArc *arc, CpBoardPoint start, CpBoardPoint end)
{
    const double from = angle_of(arc->center, start);
    double angle = angle_of(arc->center, end) - from;
    if (arc->angle < 0.0 && angle > 0.0) {
        angle -= FULL;
    } else if (arc->angle > 0.0 && angle < 0.0) {
        angle += FULL;
    }
    const CpMeasureRouteArc turn = {.center = arc->center, .angle = angle, .from = from,
                                    .radius = line_length(arc->center, start)};
    const CpMeasureRouteTrack rest = {start, cp_measure_route_arc_at(&turn, 0.5), end, 0, true};
    const double length = arc_length(arc);
    (void)arc_through(&rest, arc);
    return (bool)(arc_length(arc) > length + (double)CP_MEASURE_ROUTE_ERROR);
}

/* Copy the points of an arc from the point i to the point to, without its other points. */
static uint32_t copy_part(CpMeasureRoute *route, uint32_t i, uint32_t to)
{
    const CpMeasureRouteLine *line = &route->lines[route->now];
    CpMeasureRouteLine *copy = &route->lines[1U - route->now];
    const int32_t arc = arc_of(&line->points[line->first + i]);
    while (i <= to && arc_of(&line->points[line->first + i]) == arc) {
        const CpMeasureRoutePoint point = {line->points[line->first + i].at, arc,
                                           CP_MEASURE_ROUTE_STRAIGHT};
        add_point(route, copy, &point, false);
        i++;
    }
    return i;
}

/* Copy the points from the point i to the point to. KiCad makes the points of each arc again
 * without the width of the track. When it cuts an arc, the last point of the arc is lost if
 * another arc starts there: the last piece of the arc then counts two times. */
static void copy_points(CpMeasureRoute *route, uint32_t i, uint32_t to)
{
    const CpMeasureRouteLine *line = &route->lines[route->now];
    CpMeasureRouteLine *copy = &route->lines[1U - route->now];
    if (cp_measure_route_arc(line, i + 1U) != CP_MEASURE_ROUTE_STRAIGHT
        && !starts_arc(route, line, i)) {
        CpMeasureRouteArc *arc = &route->arcs[arc_of(&line->points[line->first + i])];
        const CpBoardPoint start = line->points[line->first + i].at;
        i = copy_part(route, i, line->count - 1U);
        route->wrong = (bool)(shorten(arc, start, arc->end) || route->wrong);
    }
    while (i <= to) {
        const int32_t arc = arc_of(&line->points[line->first + i]);
        const bool starts = (bool)(i < to && starts_arc(route, line, i));
        const uint32_t end = starts ? arc_end(line, i) : i;
        const CpBoardPoint last = line->points[line->first + (end > to ? to : end)].at;
        if (end > to) {
            (void)copy_part(route, i, to);
            route->wrong = (bool)(shorten(&route->arcs[arc], route->arcs[arc].start, last)
                                  || route->wrong);
            return;
        }
        if (starts) {
            route->arcs[arc].width = 0;
            add_arc(route, copy, arc, false);
        } else {
            add_corner(route, copy, last);
        }
        i = starts && starts_arc(route, line, end) ? end : end + 1U;
    }
}

void cp_measure_route_cut(CpMeasureRoute *route, const CpMeasureRouteCut *cut)
{
    const CpMeasureRouteLine *line = &route->lines[route->now];
    CpMeasureRouteLine *copy = &route->lines[1U - route->now];
    copy->first = 0U;
    copy->count = 0U;
    if (cut->at_start) {
        add_corner(route, copy, cut->center);
        add_corner(route, copy, cut->crossing);
        copy_points(route, cut->keep, line->count - 1U);
    } else {
        copy_points(route, 0U, cut->keep);
        add_corner(route, copy, cut->crossing);
        add_corner(route, copy, cut->center);
    }
    route->now = 1U - route->now;
}

/* ---- The length ----------------------------------------------------------------------- */

/* KiCad rounds each straight piece, and it cuts the length of an arc to whole
 * nanometres. */
int64_t cp_measure_route_length(const CpMeasureRoute *route, uint32_t *arc_count)
{
    const CpMeasureRouteLine *line = cp_measure_route_line(route);
    int32_t last = CP_MEASURE_ROUTE_STRAIGHT;
    int64_t length = 0;
    *arc_count = 0U;
    for (uint32_t i = 0U; i < line->count; ++i) {
        const CpMeasureRoutePoint *point = &line->points[line->first + i];
        const int32_t arc = arc_of(point);
        if (arc != CP_MEASURE_ROUTE_STRAIGHT && arc != last) {
            length += (int64_t)floor(arc_length(&route->arcs[arc]));
            *arc_count += 1U;
        }
        last = arc;
        if (i > 0U && cp_measure_route_arc(line, i) == CP_MEASURE_ROUTE_STRAIGHT) {
            length += cp_geom_round(line_length((point - 1)->at, point->at));
        }
    }
    return length;
}
