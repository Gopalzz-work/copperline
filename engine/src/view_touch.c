#include "view_touch.h"
#include <math.h>

enum {
    SIDES = 4,
    /* A round corner of an outline that also has a cut corner gets this number
     * of points. */
    ROUND_POINTS = CP_VIEW_SOLID_CORNERS / SIDES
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
    return solid->count > 2U ? solid->count : 1U;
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
    if (solid->count < 3U) {
        return false;
    }
    for (uint32_t i = 0U; i < solid->count; ++i) {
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

int32_t cp_view_corner(const CpBoardCopper *copper, double ratio)
{
    int32_t side = copper->size.x < copper->size.y ? copper->size.x : copper->size.y;
    double limit = ratio > 0.5 ? 0.5 : ratio;
    double length = (double)side * limit;
    return length > 0.0 ? (int32_t)length : 0;
}

static int32_t limited(int64_t value)
{
    if (value > INT32_MAX) {
        return INT32_MAX;
    }
    return value < INT32_MIN ? INT32_MIN : (int32_t)value;
}

void cp_view_trapezoid(const CpBoardCopper *copper, CpBoardPoint corners[4])
{
    int64_t x = copper->size.x / 2;
    int64_t y = copper->size.y / 2;
    int64_t dx = copper->delta.x / 2;
    int64_t dy = copper->delta.y / 2;
    const CpBoardPoint result[SIDES] = {
        {limited(-x - dy), limited(y + dx)}, {limited(x + dy), limited(y - dx)},
        {limited(x - dy), limited(-y + dx)}, {limited(-x + dy), limited(-y - dx)}
    };
    for (size_t i = 0U; i < (size_t)SIDES; ++i) {
        corners[i] = result[i];
    }
}

static CpViewSolid trapezoid(const Placement *placement, const CpBoardCopper *copper)
{
    CpBoardPoint corners[SIDES];
    CpViewSolid solid = {{{0.0, 0.0}}, (uint32_t)SIDES, 0.0};
    cp_view_trapezoid(copper, corners);
    for (size_t i = 0U; i < (size_t)SIDES; ++i) {
        solid.corners[i] = placed(placement, corners[i].x, corners[i].y);
    }
    return solid;
}

/* A rectangle with sharp or round corners. */
static CpViewSolid rectangle(const Placement *placement, const CpBoardCopper *copper)
{
    int64_t x = copper->size.x / 2;
    int64_t y = copper->size.y / 2;
    int32_t radius = copper->outline == CP_BOARD_OUTLINE_ROUNDRECT
        ? cp_view_corner(copper, copper->round_ratio) : 0;
    CpViewSolid solid = {{{0.0, 0.0}}, (uint32_t)SIDES, (double)radius};
    x -= radius;
    y -= radius;
    solid.corners[0] = placed(placement, -x, -y);
    solid.corners[1] = placed(placement, x, -y);
    solid.corners[2] = placed(placement, x, y);
    solid.corners[3] = placed(placement, -x, y);
    return solid;
}

/* A rectangle with one or more cut corners. The parts of a round corner are
 * the cosine and sine of 0, 30, 60 and 90 degrees. */
static CpViewSolid cut_rectangle(const Placement *placement, const CpBoardCopper *copper)
{
    static const int32_t right[SIDES] = {-1, 1, 1, -1};
    static const int32_t down[SIDES] = {-1, -1, 1, 1};
    static const uint32_t names[SIDES] = {
        CP_BOARD_CHAMFER_TOP_LEFT, CP_BOARD_CHAMFER_TOP_RIGHT,
        CP_BOARD_CHAMFER_BOTTOM_RIGHT, CP_BOARD_CHAMFER_BOTTOM_LEFT
    };
    static const double parts[ROUND_POINTS] = {1.0, 0.8660254037844386, 0.5, 0.0};
    int32_t cut = cp_view_corner(copper, copper->chamfer_ratio);
    int32_t radius = copper->outline == CP_BOARD_OUTLINE_ROUNDRECT
        ? cp_view_corner(copper, copper->round_ratio) : 0;
    CpViewSolid solid = {{{0.0, 0.0}}, (uint32_t)CP_VIEW_SOLID_CORNERS, 0.0};
    for (size_t i = 0U; i < (size_t)CP_VIEW_SOLID_CORNERS; ++i) {
        size_t corner = i / (size_t)ROUND_POINTS;
        size_t step = i % (size_t)ROUND_POINTS;
        /* The corners go around the rectangle, so each second one starts at the
         * other side. */
        size_t across = corner % 2U == 0U ? step : (size_t)ROUND_POINTS - 1U - step;
        bool is_cut = (bool)((copper->chamfer & names[corner]) != 0U);
        int32_t size = is_cut ? cut : radius;
        double x = (double)size * parts[across];
        double y = (double)size * parts[(size_t)ROUND_POINTS - 1U - across];
        if (is_cut) {
            x = across < 2U ? (double)size : 0.0;
            y = across < 2U ? 0.0 : (double)size;
        }
        int64_t from_middle_x = ((int64_t)(copper->size.x / 2) - size) + (int64_t)x;
        int64_t from_middle_y = ((int64_t)(copper->size.y / 2) - size) + (int64_t)y;
        solid.corners[i] = placed(placement, right[corner] * from_middle_x,
                                  down[corner] * from_middle_y);
    }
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

bool cp_view_solid_hole(const CpBoardIndex *index, CpBoardRef ref, CpBoardLayer layer,
                        CpViewSolid *solid)
{
    const CpBoardDrills *drills = ref.kind == CP_BOARD_KIND_VIA
        ? &index->vias[ref.index].drills : &index->pads[ref.index].drills;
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
    if (cp_board_layer_has(drills->layers, layer) && !drills->tertiary) {
        size.x = drills->size;
        size.y = drills->size;
    }
    size.y = size.y > 0 ? size.y : size.x;
    *solid = oval(&placement, size);
    return (bool)(size.x >= 0);
}

CpViewSolid cp_view_solid_copper(const CpBoardIndex *index, CpBoardRef ref,
                                 const CpBoardCopper *copper)
{
    const Placement placement = {copper->center, ref.kind == CP_BOARD_KIND_PAD
        ? index->pads[ref.index].angle : 0.0};
    if (copper->outline == CP_BOARD_OUTLINE_CIRCLE || copper->outline == CP_BOARD_OUTLINE_OVAL) {
        return oval(&placement, copper->size);
    }
    if (copper->outline == CP_BOARD_OUTLINE_TRAPEZOID) {
        return trapezoid(&placement, copper);
    }
    if ((copper->outline == CP_BOARD_OUTLINE_RECT || copper->outline == CP_BOARD_OUTLINE_ROUNDRECT)
        && copper->chamfer != 0U && cp_view_corner(copper, copper->chamfer_ratio) > 0) {
        return cut_rectangle(&placement, copper);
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

/* The nearest point of a line to an arc is one of its ends, the point nearest
 * to the center of the circle, a point where it crosses the circle, or a point
 * near an end of the arc. */
static bool arc_touches(const CpBoardSegment *arc, const Circle *circle,
                        const CpViewSolid *solid)
{
    double reach = solid->radius + ((double)arc->width / 2.0);
    const Edge edge = {solid->corners[0], solid->corners[solid->count - 1U]};
    CpViewSpot line = minus(edge.to, edge.from);
    CpViewSpot offset = minus(circle->center, edge.from);
    double length = dot(line, line);
    double nearest = length > 0.0 ? dot(line, offset) / length : 0.0;
    double x = line.x * nearest;
    double y = line.y * nearest;
    const CpViewSpot rest = {offset.x - x, offset.y - y};
    double square = circle->radius * circle->radius;
    double inside = square - dot(rest, rest);
    double half = inside > 0.0 && length > 0.0 ? sqrt(inside / length) : 0.0;
    const double parts[5] = {0.0, 1.0, nearest, nearest - half, nearest + half};
    if (in_reach(distance_to(edge, spot(arc->start)), reach)
        || in_reach(distance_to(edge, spot(arc->end)), reach)) {
        return true;
    }
    for (size_t i = 0U; i < 5U; ++i) {
        double part = parts[i] < 0.0 ? 0.0 : smaller(parts[i], 1.0);
        double along = line.x * part;
        double down = line.y * part;
        const CpViewSpot point = {edge.from.x + along, edge.from.y + down};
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
    const CpViewSolid line = {{spot(track->start), spot(track->end)},
                              2U, (double)track->width / 2.0};
    return cp_view_solids_touch(&line, solid);
}
