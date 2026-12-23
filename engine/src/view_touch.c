#include "view_touch.h"
#include <math.h>

/* An arc is compared with this number of points on the line of a hole. */
enum {
    LINE_POINTS = 17
};

/* A line between two points, which can be equal. */
typedef struct {
    CpViewSpot from;
    CpViewSpot to;
} Edge;

static double smaller(double a, double b)
{
    return a < b ? a : b;
}

static CpViewSpot spot(CpBoardPoint point)
{
    const CpViewSpot result = {(double)point.x, (double)point.y};
    return result;
}

static CpViewSpot minus(CpViewSpot a, CpViewSpot b)
{
    const CpViewSpot result = {a.x - b.x, a.y - b.y};
    return result;
}

static double dot(CpViewSpot a, CpViewSpot b)
{
    double xx = a.x * b.x;
    double yy = a.y * b.y;
    return xx + yy;
}

/* Positive, zero or negative for a point on one side, on or on the other side
 * of an edge. */
static double side_of(Edge edge, CpViewSpot point)
{
    CpViewSpot line = minus(edge.to, edge.from);
    CpViewSpot offset = minus(point, edge.from);
    double first = line.x * offset.y;
    double second = line.y * offset.x;
    return first - second;
}

/* The square of the distance from a point to an edge. */
static double distance_to(Edge edge, CpViewSpot point)
{
    CpViewSpot line = minus(edge.to, edge.from);
    CpViewSpot offset = minus(point, edge.from);
    double length = dot(line, line);
    double part = length > 0.0 ? dot(line, offset) / length : 0.0;
    part = part < 0.0 ? 0.0 : smaller(part, 1.0);
    double x = line.x * part;
    double y = line.y * part;
    const CpViewSpot rest = {offset.x - x, offset.y - y};
    return dot(rest, rest);
}

static bool edges_cross(Edge a, Edge b)
{
    double a_from = side_of(b, a.from);
    double a_to = side_of(b, a.to);
    double b_from = side_of(a, b.from);
    double b_to = side_of(a, b.to);
    return (bool)(((a_from > 0.0 && a_to < 0.0) || (a_from < 0.0 && a_to > 0.0))
                  && ((b_from > 0.0 && b_to < 0.0) || (b_from < 0.0 && b_to > 0.0)));
}

/* As in KiCad, forms that only touch with their round edges are apart, but
 * straight edges connect when they touch. */
static bool in_reach(double square, double reach)
{
    return (bool)(!(square > 0.0) || square < reach * reach);
}

static bool edges_near(Edge a, Edge b, double reach)
{
    double nearest = smaller(distance_to(a, b.from), distance_to(a, b.to));
    nearest = smaller(nearest, smaller(distance_to(b, a.from), distance_to(b, a.to)));
    return (bool)(in_reach(nearest, reach) || edges_cross(a, b));
}

static uint32_t edge_count(const CpViewSolid *solid)
{
    return solid->count == 4U ? 4U : 1U;
}

static Edge edge_at(const CpViewSolid *solid, uint32_t at)
{
    const Edge edge = {solid->corners[at], solid->corners[(at + 1U) % solid->count]};
    return edge;
}

/* The corners of a polygon can go in both directions. */
static bool contains(const CpViewSolid *solid, CpViewSpot point)
{
    bool left = false;
    bool right = false;
    if (solid->count != 4U) {
        return false;
    }
    for (uint32_t i = 0U; i < 4U; ++i) {
        double side = side_of(edge_at(solid, i), point);
        left = (bool)(left || side > 0.0);
        right = (bool)(right || side < 0.0);
    }
    return (bool)(left != right);
}

static bool edge_near(Edge edge, const CpViewSolid *solid, double reach)
{
    for (uint32_t i = 0U; i < edge_count(solid); ++i) {
        if (edges_near(edge, edge_at(solid, i), reach)) {
            return true;
        }
    }
    return false;
}

bool cp_view_solids_touch(const CpViewSolid *a, const CpViewSolid *b)
{
    double reach = a->radius + b->radius;
    if (contains(a, b->corners[0]) || contains(b, a->corners[0])) {
        return true;
    }
    for (uint32_t i = 0U; i < edge_count(a); ++i) {
        if (edge_near(edge_at(a, i), b, reach)) {
            return true;
        }
    }
    return false;
}

/* The place of an outline on the board. */
typedef struct {
    CpBoardPoint center;
    double angle;
} Placement;

static CpViewSpot placed(const Placement *placement, int64_t x, int64_t y)
{
    const CpBoardPoint local = {(int32_t)x, (int32_t)y};
    CpViewSpot turned = spot(cp_board_rotate(local, placement->angle));
    turned.x += (double)placement->center.x;
    turned.y += (double)placement->center.y;
    return turned;
}

/* A line with round ends in the longer direction of the size. */
static CpViewSolid oval(const Placement *placement, CpBoardPoint size)
{
    int64_t half_x = size.x / 2;
    int64_t half_y = size.y / 2;
    int64_t radius = half_x < half_y ? half_x : half_y;
    CpViewSolid solid = {{{0.0, 0.0}}, 2U, (double)radius};
    solid.corners[0] = placed(placement, radius - half_x, radius - half_y);
    solid.corners[1] = placed(placement, half_x - radius, half_y - radius);
    return solid;
}

static CpViewSolid rectangle(const Placement *placement, const CpBoardCopper *copper)
{
    int64_t x = copper->size.x / 2;
    int64_t y = copper->size.y / 2;
    double least = (double)(x < y ? x : y);
    double radius = copper->outline == CP_BOARD_OUTLINE_ROUNDRECT
        ? smaller(2.0 * least * copper->round_ratio, least) : 0.0;
    CpViewSolid solid = {{{0.0, 0.0}}, 4U, radius};
    x -= (int64_t)radius;
    y -= (int64_t)radius;
    solid.corners[0] = placed(placement, -x, -y);
    solid.corners[1] = placed(placement, x, -y);
    solid.corners[2] = placed(placement, x, y);
    solid.corners[3] = placed(placement, -x, y);
    return solid;
}

static CpViewSolid whole_box(CpBoardBox box)
{
    const double left = (double)box.min.x;
    const double top = (double)box.min.y;
    const double right = (double)box.max.x;
    const double bottom = (double)box.max.y;
    const CpViewSolid solid = {{{left, top}, {right, top}, {right, bottom}, {left, bottom}},
                               4U, 0.0};
    return solid;
}

bool cp_view_solid_hole(const CpBoardIndex *index, CpBoardRef ref, CpViewSolid *solid)
{
    Placement placement = {{0, 0}, 0.0};
    CpBoardPoint size = {0, 0};
    if (ref.kind == CP_BOARD_KIND_VIA) {
        const CpBoardVia *via = &index->vias[ref.index];
        placement.center = via->position;
        size.x = via->drill;
    } else {
        const CpBoardPad *pad = &index->pads[ref.index];
        placement.center = pad->position;
        placement.angle = pad->angle;
        size = pad->drill;
    }
    size.y = size.y > 0 ? size.y : size.x;
    *solid = oval(&placement, size);
    return (bool)(size.x > 0);
}

CpViewSolid cp_view_solid_copper(const CpBoardIndex *index, CpBoardRef ref,
                                 const CpBoardCopper *copper)
{
    const Placement placement = {copper->center, ref.kind == CP_BOARD_KIND_PAD
        ? index->pads[ref.index].angle : 0.0};
    if (copper->outline == CP_BOARD_OUTLINE_CIRCLE || copper->outline == CP_BOARD_OUTLINE_OVAL) {
        return oval(&placement, copper->size);
    }
    if (copper->outline == CP_BOARD_OUTLINE_RECT || copper->outline == CP_BOARD_OUTLINE_ROUNDRECT) {
        return rectangle(&placement, copper);
    }
    return whole_box(copper->box);
}

/* A circle through three points. */
typedef struct {
    CpViewSpot center;
    double radius;
} Circle;

static bool find_circle(const CpBoardSegment *arc, Circle *circle)
{
    CpViewSpot start = spot(arc->start);
    CpViewSpot middle = minus(spot(arc->mid), start);
    CpViewSpot end = minus(spot(arc->end), start);
    double first = middle.x * end.y;
    double second = middle.y * end.x;
    double twice = 2.0 * (first - second);
    if (!(twice > 0.0) && !(twice < 0.0)) {
        return false;
    }
    double middle_square = dot(middle, middle);
    double end_square = dot(end, end);
    double x_first = end.y * middle_square;
    double x_second = middle.y * end_square;
    double y_first = middle.x * end_square;
    double y_second = end.x * middle_square;
    const CpViewSpot offset = {(x_first - x_second) / twice, (y_first - y_second) / twice};
    circle->center.x = start.x + offset.x;
    circle->center.y = start.y + offset.y;
    circle->radius = sqrt(dot(offset, offset));
    return true;
}

/* The distance from a point to an arc. A point whose direction is not on the
 * arc is nearest to one of the ends. */
static double arc_distance(const CpBoardSegment *arc, const Circle *circle, CpViewSpot point)
{
    const Edge ends = {spot(arc->start), spot(arc->end)};
    const Edge from = {ends.from, ends.from};
    const Edge to = {ends.to, ends.to};
    CpViewSpot offset = minus(point, circle->center);
    double length = sqrt(dot(offset, offset));
    double to_end = sqrt(smaller(distance_to(from, point), distance_to(to, point)));
    if (!(length > 0.0)) {
        return circle->radius;
    }
    double scale = circle->radius / length;
    double x = offset.x * scale;
    double y = offset.y * scale;
    const CpViewSpot on_circle = {circle->center.x + x, circle->center.y + y};
    bool same_side = (bool)((side_of(ends, on_circle) >= 0.0)
                            == (side_of(ends, spot(arc->mid)) >= 0.0));
    return same_side ? fabs(length - circle->radius) : to_end;
}

static bool arc_touches(const CpBoardSegment *arc, const Circle *circle,
                        const CpViewSolid *solid)
{
    double reach = solid->radius + ((double)arc->width / 2.0);
    CpViewSpot line = minus(solid->corners[solid->count - 1U], solid->corners[0]);
    for (int i = 0; i < (int)LINE_POINTS; ++i) {
        double part = (double)i / (double)((int)LINE_POINTS - 1);
        double x = line.x * part;
        double y = line.y * part;
        const CpViewSpot point = {solid->corners[0].x + x, solid->corners[0].y + y};
        if (arc_distance(arc, circle, point) < reach) {
            return true;
        }
    }
    return false;
}

bool cp_view_track_touches(const CpBoardSegment *track, const CpViewSolid *solid)
{
    Circle circle;
    bool full = (bool)(track->start.x == track->end.x && track->start.y == track->end.y);
    if (track->arc && !full && find_circle(track, &circle)) {
        return arc_touches(track, &circle, solid);
    }
    const CpViewSolid line = {{spot(track->start), spot(track->end), {0.0, 0.0}, {0.0, 0.0}},
                              2U, (double)track->width / 2.0};
    return cp_view_solids_touch(&line, solid);
}
