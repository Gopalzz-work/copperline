#include "measure_kicad.h"
#include <float.h>
#include <math.h>
#include "../src/measure_route.h"

/* The distance that KiCad 10.0.9 has from an arc to a round pad, a via or another arc.
 *
 * It is not always the smallest one. KiCad does not always find the end of an arc in the arc,
 * because it calculates the angle of the end in two ways. For two arcs, it can also replace a
 * smaller distance by a larger one. These are the steps of SHAPE_ARC::NearestPoints and
 * SHAPE_ARC::sliceContainsPoint in shape_arc.cpp. */

enum {
    EPSILON = 500, /* KiCad takes this from the limit. */
    ROUNDING = 3   /* The points of KiCad are whole nanometres. */
};

typedef struct {
    double x;
    double y;
} Point;

typedef struct {
    Point ends[2];
    Point center;
    double radius;
    double half; /* Half of the width. */
    double from; /* The direction of the start, from 0 to 360 degrees. */
    double turn;
} Arc;

static Point point(CpBoardPoint from)
{
    const Point result = {(double)from.x, (double)from.y};
    return result;
}

static double distance(Point one, Point two)
{
    return hypot(one.x - two.x, one.y - two.y);
}

static double direction(Point center, Point at)
{
    return atan2(at.y - center.y, at.x - center.x) / (acos(-1.0) / 180.0);
}

static double positive(double angle)
{
    return angle < 0.0 ? angle + 360.0 : angle;
}

static bool read_arc(const MkBoard *board, CpBoardRef ref, Arc *arc)
{
    static CpMeasureRoute route;
    if (ref.kind != CP_BOARD_KIND_TRACK || !board->index.tracks[ref.index].arc) {
        return false;
    }
    const CpBoardSegment *file = &board->index.tracks[ref.index];
    const CpMeasureRouteTrack track = {file->start, file->mid, file->end, file->width, true};
    cp_measure_route_start(&route, &track, false);
    if (route.arc_count != 1U) {
        return false;
    }
    const Point mid = point(file->mid);
    arc->ends[0] = point(file->start);
    arc->ends[1] = point(file->end);
    arc->center = point(route.arcs[0].center);
    arc->radius = route.arcs[0].radius;
    arc->half = (double)file->width / 2.0;
    const double start = direction(arc->center, arc->ends[0]);
    const double cross = (arc->ends[1].x - mid.x) * (arc->ends[0].y - mid.y)
                         - (arc->ends[1].y - mid.y) * (arc->ends[0].x - mid.x);
    arc->from = positive(start);
    arc->turn = direction(arc->center, arc->ends[1]) - start;
    if (cross > 0.0) {
        arc->turn += arc->turn < 0.0 ? 360.0 : 0.0;
    } else {
        arc->turn -= arc->turn > 0.0 ? 360.0 : 0.0;
    }
    return true;
}

/* The point is between the start and the end of the arc, seen from its center. */
static bool in_arc(const Arc *arc, Point at)
{
    double place = positive(direction(arc->center, at));
    if (arc->turn >= 0.0) {
        place += place < arc->from ? 360.0 : 0.0;
        return (bool)(place <= arc->from + arc->turn);
    }
    place -= place > arc->from ? 360.0 : 0.0;
    return (bool)(place >= arc->from + arc->turn);
}

/* The point of the circle of the arc that is the nearest one to a point, or the farthest one. */
static Point on_circle(const Arc *arc, Point at, bool far)
{
    const double part = (far ? -arc->radius : arc->radius) / distance(arc->center, at);
    const Point result = {arc->center.x + part * (at.x - arc->center.x),
                          arc->center.y + part * (at.y - arc->center.y)};
    return result;
}

static double to_disc(const Arc *arc, Point center, double radius)
{
    const Point points[3] = {arc->ends[0], arc->ends[1], on_circle(arc, center, false)};
    double nearest = DBL_MAX;
    for (int i = 0; i < 3; ++i) {
        nearest = in_arc(arc, points[i]) ? fmin(nearest, distance(points[i], center)) : nearest;
    }
    return nearest - radius - arc->half;
}

/* The distance from the ends of the arcs. The last end that is beside the other arc replaces all
 * others, also if it is farther. */
static double from_ends(const Arc *const arcs[2])
{
    double nearest = DBL_MAX;
    for (int i = 0; i < 4; ++i) {
        nearest = fmin(nearest, distance(arcs[0]->ends[i / 2], arcs[1]->ends[i % 2]));
    }
    for (int i = 0; i < 4; ++i) {
        const Arc *other = arcs[1 - i / 2];
        const Point end = arcs[i / 2]->ends[i % 2];
        nearest = in_arc(other, end) ? fabs(distance(end, other->center) - other->radius)
                                     : nearest;
    }
    return nearest;
}

static double between(const Arc *one, const Arc *two)
{
    const Arc *const arcs[2] = {one, two};
    const double centers = distance(one->center, two->center);
    const bool inside = (bool)(centers < fabs(one->radius - two->radius));
    const Point points[2] = {
        on_circle(one, two->center, (bool)(inside && one->radius <= two->radius)),
        on_circle(two, one->center, (bool)(inside && one->radius > two->radius))};
    const bool in[2] = {in_arc(one, points[0]), in_arc(two, points[1])};
    double nearest = from_ends(arcs);
    if (in[0] && in[1]) {
        nearest = fmin(nearest, distance(points[0], points[1]));
    }
    for (int i = 0; i < 4 && in[0] != in[1]; ++i) {
        const int k = i / 2;
        nearest = in[1 - k] ? fmin(nearest, distance(arcs[k]->ends[i % 2], points[1 - k]))
                            : nearest;
    }
    return nearest - one->half - two->half;
}

bool mk_other_arc(const MkBoard *board, const MkCheck *check)
{
    Arc arcs[2];
    const bool is[2] = {read_arc(board, check->places[0], &arcs[0]),
                        read_arc(board, check->places[1], &arcs[1])};
    const CpBoardRef other = check->places[is[0] ? 1 : 0];
    const Arc *arc = &arcs[is[0] ? 0 : 1];
    double kicad = 0.0;
    if (!is[0] && !is[1]) {
        return false;
    }
    if (is[0] && is[1]) {
        kicad = fmax(between(&arcs[0], &arcs[1]), between(&arcs[1], &arcs[0]));
    } else if (other.kind == CP_BOARD_KIND_VIA || other.kind == CP_BOARD_KIND_PAD) {
        const CpBoardRef track = check->places[is[0] ? 0 : 1];
        const CpBoardCopper *copper =
            cp_board_copper_at(&board->index, other, board->index.tracks[track.index].layer);
        const CpBoardPoint center = other.kind == CP_BOARD_KIND_VIA
            ? board->index.vias[other.index].position : board->index.pads[other.index].position;
        kicad = copper != NULL && copper->outline == CP_BOARD_OUTLINE_CIRCLE
            ? to_disc(arc, point(center), (double)copper->size.x / 2.0) : 0.0;
    }
    return (bool)(kicad + (double)ROUNDING
                  >= (double)(check->limits[MK_LOW].min - (int64_t)EPSILON));
}
