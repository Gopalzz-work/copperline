#include "geom.h"
#include "geom_math.h"

/* Distances between shapes. The signs are exact. Only the square root and the
 * division round, and the result is in whole nanometres. */

enum {
    ROUND_LIMIT = 524288,
    SINE_TERMS = 8
};

static const double pi = 3.14159265358979323846;
/* Two arc points that are nearer than this are one point, in nanometres. */
static const double same_point = 1.0;

/* The shortest line between two center lines, without the radius. */
typedef struct {
    double distance;
    CpBoardPoint first;
    CpBoardPoint second;
} Near;

/* The small functions of geom_math.h that run for each pair of sides. A compiler can only put them
 * in place of the call if they are in this file. */
static int64_t along_of(CpGeomSide line, CpBoardPoint point)
{
    const int64_t dx = (int64_t)line.to.x - line.from.x;
    const int64_t dy = (int64_t)line.to.y - line.from.y;
    return dx * ((int64_t)point.x - line.from.x) + dy * ((int64_t)point.y - line.from.y);
}

static int64_t side_of(CpGeomSide line, CpBoardPoint point)
{
    const int64_t dx = (int64_t)line.to.x - line.from.x;
    const int64_t dy = (int64_t)line.to.y - line.from.y;
    return dx * ((int64_t)point.y - line.from.y) - dy * ((int64_t)point.x - line.from.x);
}

CpGeomStatus cp_geom_shape_check(const CpGeomShape *shape)
{
    if (shape == NULL || shape->points == NULL || shape->count == 0U
        || shape->radius < 0 || shape->radius > CP_GEOM_MAX_RADIUS_NM
        || (shape->filled && shape->count < 3U)
        || shape->count > (uint32_t)INT32_MAX) {
        return CP_GEOM_BAD_INPUT;
    }
    int32_t limit = CP_GEOM_MAX_NM - shape->radius;
    for (uint32_t i = 0U; i < shape->count; ++i) {
        CpBoardPoint point = shape->points[i];
        if (point.x < -limit || point.x > limit || point.y < -limit || point.y > limit) {
            return CP_GEOM_OUT_OF_RANGE;
        }
    }
    return CP_GEOM_OK;
}

uint32_t cp_geom_side_count(const CpGeomShape *shape)
{
    return shape->filled || shape->count == 1U ? shape->count : shape->count - 1U;
}

CpGeomSide cp_geom_shape_side(const CpGeomShape *shape, uint32_t index)
{
    uint32_t next = index + 1U < shape->count ? index + 1U : 0U;
    CpGeomSide side = {shape->points[index], shape->points[next]};
    return side;
}

int cp_geom_direction(const CpBoardPoint *points, uint32_t count)
{
    /* The sum of all parts can need more than 64 bits. So it has two sums, and is
     * high * unit + low. */
    const int64_t unit = (int64_t)1 << 32U;
    int64_t high = 0;
    int64_t low = 0;
    for (uint32_t i = 2U; i < count; ++i) {
        const CpGeomSide side = {points[0], points[i - 1U]};
        const int64_t part = cp_geom_side_of(side, points[i]);
        high += part / unit;
        low += part % unit;
    }
    high += low / unit;
    low %= unit;
    const int64_t sign = high != 0 ? high : low;
    return (sign > 0) - (sign < 0);
}

static Near nearest_on_side(CpBoardPoint point, CpGeomSide side)
{
    int64_t along = along_of(side, point);
    int64_t square = along_of(side, side.to);
    Near near = {0.0, point, side.from};
    if (along > 0 && along >= square) {
        near.second = side.to;
    } else if (along > 0) {
        int64_t area = side_of(side, point);
        near.distance = fabs((double)area) / sqrt((double)square);
        near.second = cp_geom_at(side, (double)along / (double)square);
        return near;
    }
    CpGeomSide line = {point, near.second};
    near.distance = sqrt((double)along_of(line, line.to));
    return near;
}

CpBoardPoint cp_geom_nearest(CpGeomSide side, CpBoardPoint point)
{
    return nearest_on_side(point, side).second;
}

static bool opposite(int64_t left, int64_t right)
{
    return (bool)((left < 0 && right > 0) || (left > 0 && right < 0));
}

/* The point where two lines cross each other, not only touch. */
static bool crossing(CpGeomSide a, CpGeomSide b, CpBoardPoint *point)
{
    int64_t start = side_of(b, a.from);
    int64_t end = side_of(b, a.to);
    if (!opposite(start, end) || !opposite(side_of(a, b.from), side_of(a, b.to))) {
        return false;
    }
    *point = cp_geom_at(a, (double)start / ((double)start - (double)end));
    return true;
}

static Near swapped(Near near)
{
    Near result = {near.distance, near.second, near.first};
    return result;
}

static Near between_sides(CpGeomSide a, CpGeomSide b)
{
    CpBoardPoint cross = {0, 0};
    if (crossing(a, b, &cross)) {
        Near near = {0.0, cross, cross};
        return near;
    }
    Near best = nearest_on_side(a.from, b);
    Near others[3] = {
        nearest_on_side(a.to, b),
        swapped(nearest_on_side(b.from, a)),
        swapped(nearest_on_side(b.to, a))
    };
    for (int i = 0; i < 3; ++i) {
        if (others[i].distance < best.distance) {
            best = others[i];
        }
    }
    return best;
}

static CpBoardBox side_box(CpGeomSide side)
{
    CpBoardBox box = {
        {side.from.x < side.to.x ? side.from.x : side.to.x,
         side.from.y < side.to.y ? side.from.y : side.to.y},
        {side.from.x > side.to.x ? side.from.x : side.to.x,
         side.from.y > side.to.y ? side.from.y : side.to.y}
    };
    return box;
}

/* The boxes show that the distance is at least limit. */
static bool apart(const CpBoardBox *a, const CpBoardBox *b, double limit)
{
    return (bool)((double)((int64_t)b->min.x - a->max.x) >= limit
                  || (double)((int64_t)a->min.x - b->max.x) >= limit
                  || (double)((int64_t)b->min.y - a->max.y) >= limit
                  || (double)((int64_t)a->min.y - b->max.y) >= limit);
}

/* The number of times that a line from the point to the right crosses the
 * outline is odd inside. A point on the outline has any result. */
static bool inside(const CpGeomShape *shape, CpBoardPoint point)
{
    bool odd = false;
    for (uint32_t i = 0U; i < shape->count && shape->filled; ++i) {
        CpGeomSide side = cp_geom_shape_side(shape, i);
        bool up = (bool)(side.from.y <= point.y && side.to.y > point.y);
        bool down = (bool)(side.from.y > point.y && side.to.y <= point.y);
        int64_t left = up || down ? cp_geom_side_of(side, point) : 0;
        if ((up && left > 0) || (down && left < 0)) {
            odd = !odd;
        }
    }
    return odd;
}

/* The box of all points of a shape, without its radius. */
static CpBoardBox points_box(const CpGeomShape *shape)
{
    CpBoardBox box = {shape->points[0], shape->points[0]};
    for (uint32_t i = 1U; i < shape->count; ++i) {
        const CpBoardPoint point = shape->points[i];
        box.min.x = point.x < box.min.x ? point.x : box.min.x;
        box.min.y = point.y < box.min.y ? point.y : box.min.y;
        box.max.x = point.x > box.max.x ? point.x : box.max.x;
        box.max.y = point.y > box.max.y ? point.y : box.max.y;
    }
    return box;
}

/* The nearer one of best and the distance between a line and an outline. all is the box of the outline:
 * if the line is too far from it, it is too far from each side. */
static Near nearer(Near best, CpGeomSide side, const CpGeomShape *shape, const CpBoardBox *all)
{
    const uint32_t sides = cp_geom_side_count(shape);
    const CpBoardBox own = side_box(side);
    if (apart(&own, all, best.distance)) {
        return best;
    }
    for (uint32_t i = 0U; i < sides; ++i) {
        const CpGeomSide other = cp_geom_shape_side(shape, i);
        const CpBoardBox box = side_box(other);
        if (!apart(&own, &box, best.distance)) {
            Near near = between_sides(side, other);
            best = near.distance < best.distance ? near : best;
        }
    }
    return best;
}

static Near between_shapes(const CpGeomShape *first, const CpGeomShape *second)
{
    Near best = between_sides(cp_geom_shape_side(first, 0U), cp_geom_shape_side(second, 0U));
    if (inside(first, second->points[0])) {
        Near near = {0.0, second->points[0], second->points[0]};
        return near;
    }
    if (inside(second, first->points[0])) {
        Near near = {0.0, first->points[0], first->points[0]};
        return near;
    }
    const uint32_t sides = cp_geom_side_count(first);
    if (sides == 1U && cp_geom_side_count(second) == 1U) {
        return best; /* The one pair of lines. */
    }
    const CpBoardBox all = points_box(second);
    for (uint32_t i = 0U; i < sides; ++i) {
        best = nearer(best, cp_geom_shape_side(first, i), second, &all);
    }
    return best;
}

/* Move the ends of the line from the center lines to the edges of the copper.
 * When the shapes overlap, both ends are the same point in both shapes. */
static void add_radius(const Near *near, double first, double second, CpGeomGap *gap)
{
    CpGeomSide line = {near->first, near->second};
    double distance = near->distance;
    gap->from = near->first;
    gap->to = near->second;
    if (distance > first + second) {
        gap->distance = cp_geom_round(distance - first - second);
        gap->from = cp_geom_at(line, first / distance);
        gap->to = cp_geom_at(line, (distance - second) / distance);
        return;
    }
    gap->distance = 0;
    if (distance > 0.0) {
        double low = distance > second ? distance - second : 0.0;
        double high = distance < first ? distance : first;
        gap->from = cp_geom_at(line, 0.5 * (low + high) / distance);
    }
    gap->to = gap->from;
}

CpGeomStatus cp_geom_distance(const CpGeomShape *first, const CpGeomShape *second,
                              CpGeomGap *gap)
{
    CpGeomStatus status = cp_geom_shape_check(first);
    if (status == CP_GEOM_OK) {
        status = cp_geom_shape_check(second);
    }
    if (status != CP_GEOM_OK || gap == NULL) {
        return status != CP_GEOM_OK ? status : CP_GEOM_BAD_INPUT;
    }
    Near near = between_shapes(first, second);
    add_radius(&near, (double)first->radius, (double)second->radius, gap);
    return CP_GEOM_OK;
}

/* The distance is a whole number of nanometres, because its line is parallel to an axis. */
static bool is_exact(CpBoardPoint point, CpGeomSide side)
{
    const int64_t along = cp_geom_along(side, point);
    if (along > 0 && along < cp_geom_square(side)) {
        return (bool)(side.from.x == side.to.x || side.from.y == side.to.y);
    }
    const CpBoardPoint end = along > 0 ? side.to : side.from;
    return (bool)(point.x == end.x || point.y == end.y);
}

/* No end of one of the sides is as near to the other side as this and at a distance that is not exact. */
static bool are_exact(CpGeomSide a, CpGeomSide b, double distance)
{
    const CpBoardPoint points[4] = {a.from, a.to, b.from, b.to};
    bool good = true;
    for (uint32_t i = 0U; good && i < 4U; ++i) {
        const CpGeomSide side = i < 2U ? b : a;
        good = (bool)(nearest_on_side(points[i], side).distance > distance || is_exact(points[i], side));
    }
    return good;
}

bool cp_geom_exact(const CpGeomShape *first, const CpGeomShape *second, int64_t distance)
{
    /* The distance is a rounded number, so a slanted line that is up to half a nanometre longer can be the nearest one. The
     * error of the calculation is much smaller than the rest. */
    const double most = (double)distance + (double)first->radius + (double)second->radius + 0.501;
    bool good = (bool)(distance > 0);
    for (uint32_t i = 0U; good && i < cp_geom_side_count(first); ++i) {
        const CpGeomSide side = cp_geom_shape_side(first, i);
        const CpBoardBox own = side_box(side);
        for (uint32_t k = 0U; good && k < cp_geom_side_count(second); ++k) {
            const CpGeomSide other = cp_geom_shape_side(second, k);
            const CpBoardBox box = side_box(other);
            good = (bool)(apart(&own, &box, most) || are_exact(side, other, most));
        }
    }
    return good;
}

CpGeomStatus cp_geom_depth(const CpGeomShape *shape, CpBoardPoint point,
                           int64_t *depth)
{
    CpGeomStatus status = cp_geom_shape_check(shape);
    if (status != CP_GEOM_OK || depth == NULL) {
        return status != CP_GEOM_OK ? status : CP_GEOM_BAD_INPUT;
    }
    if (!cp_geom_in_range(point)) {
        return CP_GEOM_OUT_OF_RANGE;
    }
    double best = nearest_on_side(point, cp_geom_shape_side(shape, 0U)).distance;
    uint32_t sides = cp_geom_side_count(shape);
    for (uint32_t i = 1U; i < sides; ++i) {
        double distance = nearest_on_side(point, cp_geom_shape_side(shape, i)).distance;
        best = distance < best ? distance : best;
    }
    *depth = cp_geom_round((double)shape->radius + (inside(shape, point) ? best : -best));
    return CP_GEOM_OK;
}

CpGeomStatus cp_geom_box(const CpGeomShape *shape, CpBoardBox *box)
{
    CpGeomStatus status = cp_geom_shape_check(shape);
    if (status != CP_GEOM_OK || box == NULL) {
        return status != CP_GEOM_OK ? status : CP_GEOM_BAD_INPUT;
    }
    *box = points_box(shape);
    box->min.x -= shape->radius;
    box->min.y -= shape->radius;
    box->max.x += shape->radius;
    box->max.y += shape->radius;
    return CP_GEOM_OK;
}

CpGeomStatus cp_geom_length(const CpBoardPoint *points, uint32_t count,
                            int64_t *length)
{
    const CpGeomShape line = {points, count, 0, false};
    CpGeomStatus status = cp_geom_shape_check(&line);
    if (status != CP_GEOM_OK || length == NULL) {
        return status != CP_GEOM_OK ? status : CP_GEOM_BAD_INPUT;
    }
    double sum = 0.0;
    for (uint32_t i = 1U; i < count; ++i) {
        sum += cp_geom_span(cp_geom_shape_side(&line, i - 1U));
    }
    *length = cp_geom_round(sum);
    return CP_GEOM_OK;
}

/* ---- Circles and arcs -------------------------------------------------- */

uint32_t cp_geom_round_sides(double radius)
{
    /* The middle of a side is radius * pi^2 / (2 * sides^2) from the circle. A
     * multiple of 8 gives the same outline after a rotation by 45 degrees. */
    static const double error = 0.99 * (double)CP_GEOM_ROUND_ERROR_NM;
    double sides = pi * sqrt(radius / (2.0 * error));
    double groups = ceil(sides / 8.0);
    groups = groups < (double)ROUND_LIMIT ? groups : (double)ROUND_LIMIT;
    uint32_t count = 8U * (uint32_t)groups;
    return count > (uint32_t)CP_GEOM_ROUND_MIN ? count : (uint32_t)CP_GEOM_ROUND_MIN;
}

/* The series is exact to the last bit for an angle up to 0.4, and it gives the
 * same bits on each machine. sin and cos of the C library do not. */
CpGeomTurn cp_geom_turn_step(uint32_t sides)
{
    double angle = 2.0 * pi / (double)sides;
    double square = angle * angle;
    double sine_term = angle;
    double cosine_term = 1.0;
    CpGeomTurn turn = {.cosine = 1.0, .sine = angle};
    for (int i = 1; i <= SINE_TERMS; ++i) {
        double twice = 2.0 * (double)i;
        cosine_term = -cosine_term * square / (twice * (twice - 1.0));
        sine_term = -sine_term * square / (twice * (twice + 1.0));
        turn.cosine += cosine_term;
        turn.sine += sine_term;
    }
    return turn;
}

typedef struct {
    double x;
    double y;
} Vector;

typedef struct {
    Vector center; /* From the start point. */
    Vector end;    /* The end point from the center. */
    double radius;
    bool left;
    bool full;
} Circle;

/* Return false when the three points are on one line. */
static bool find_circle(const CpGeomArc *arc, Circle *circle)
{
    CpGeomSide chord = {arc->start, arc->mid};
    int64_t area = cp_geom_side_of(chord, arc->end);
    Vector mid = {(double)((int64_t)arc->mid.x - arc->start.x),
                  (double)((int64_t)arc->mid.y - arc->start.y)};
    Vector end = {(double)((int64_t)arc->end.x - arc->start.x),
                  (double)((int64_t)arc->end.y - arc->start.y)};
    if (end.x == 0.0 && end.y == 0.0 && !cp_geom_is_point(chord)) {
        circle->center.x = 0.5 * mid.x;
        circle->center.y = 0.5 * mid.y;
        circle->radius = 0.5 * cp_geom_span(chord);
        circle->left = true;
        circle->full = true;
        return true;
    }
    if (area == 0) {
        return false;
    }
    double mid_square = mid.x * mid.x + mid.y * mid.y;
    double end_square = end.x * end.x + end.y * end.y;
    double twice = 2.0 * (double)area;
    circle->center.x = (end.y * mid_square - mid.y * end_square) / twice;
    circle->center.y = (mid.x * end_square - end.x * mid_square) / twice;
    circle->end.x = end.x - circle->center.x;
    circle->end.y = end.y - circle->center.y;
    circle->radius = sqrt(circle->center.x * circle->center.x
                          + circle->center.y * circle->center.y);
    circle->left = (bool)(area > 0);
    return true;
}

/* A turn from first to second in the direction of the arc is less than half a
 * circle. */
static bool less_than_half(Vector first, Vector second, bool left)
{
    double cross = first.x * second.y - first.y * second.x;
    return left ? (bool)(cross > 0.0) : (bool)(cross < 0.0);
}

/* The point comes before the end of the arc. */
static bool before_end(Vector start, Vector point, const Circle *circle)
{
    bool point_first = less_than_half(start, point, circle->left);
    bool end_first = less_than_half(start, circle->end, circle->left);
    if (point_first != end_first) {
        return point_first;
    }
    return less_than_half(point, circle->end, circle->left);
}

/* The array of the caller. */
typedef struct {
    CpBoardPoint *points;
    uint32_t capacity;
    uint32_t count;
} Points;

static CpGeomStatus add_point(Points *list, CpBoardPoint point)
{
    if (list->count >= list->capacity) {
        return CP_GEOM_FULL;
    }
    list->points[list->count] = point;
    list->count++;
    return CP_GEOM_OK;
}

static CpGeomStatus add_near(Points *list, CpBoardPoint start, Vector move)
{
    double x = (double)start.x + move.x;
    double y = (double)start.y + move.y;
    if (fabs(x) > (double)CP_GEOM_MAX_NM || fabs(y) > (double)CP_GEOM_MAX_NM) {
        return CP_GEOM_OUT_OF_RANGE;
    }
    CpBoardPoint point = {(int32_t)cp_geom_round(x), (int32_t)cp_geom_round(y)};
    return add_point(list, point);
}

/* The arc is so flat that its middle point is sufficient, also if this point is near
 * one end. */
static bool is_flat(const CpGeomArc *arc, const Circle *circle)
{
    CpGeomSide chord = {arc->start, arc->end};
    Vector start = {-circle->center.x, -circle->center.y};
    const double quarter = 0.25 * (double)cp_geom_square(chord);
    const double middle = sqrt(fmax(0.0, circle->radius * circle->radius - quarter));
    const double height = quarter / (circle->radius + middle);
    return (bool)(!circle->full && height <= 0.99 * (double)CP_GEOM_ROUND_ERROR_NM
        && less_than_half(start, circle->end, circle->left));
}

/* A walk along the circle in equal steps from the start of the arc. */
typedef struct {
    Vector start;
    Vector ray;
    CpGeomTurn step;
    double angle;
} Turn;

static Turn turn_start(const Circle *circle, uint32_t sides)
{
    Turn turn = {
        .start = {-circle->center.x, -circle->center.y},
        .ray = {-circle->center.x, -circle->center.y},
        .step = cp_geom_turn_step(sides), .angle = 2.0 * pi / (double)sides
    };
    turn.step.sine = circle->left ? turn.step.sine : -turn.step.sine;
    return turn;
}

/* Return false at the end of the arc. A full circle ends with its last step. */
static bool turn_next(Turn *turn, const Circle *circle)
{
    const Vector ray = turn->ray;
    const CpGeomTurn step = turn->step;
    const Vector next = {ray.x * step.cosine - ray.y * step.sine,
                         ray.x * step.sine + ray.y * step.cosine};
    bool at_end = (bool)(fabs(next.x - circle->end.x) < same_point
        && fabs(next.y - circle->end.y) < same_point);
    if (!circle->full && (at_end || !before_end(turn->start, next, circle))) {
        return false;
    }
    turn->ray = next;
    return true;
}

static CpGeomStatus add_circle_points(Points *list, const CpGeomArc *arc,
                                      const Circle *circle)
{
    uint32_t sides = cp_geom_round_sides(circle->radius);
    Turn turn = turn_start(circle, sides);
    CpGeomStatus status = CP_GEOM_OK;
    for (uint32_t i = 1U; status == CP_GEOM_OK && i < sides; ++i) {
        if (!turn_next(&turn, circle)) {
            break;
        }
        Vector move = {circle->center.x + turn.ray.x, circle->center.y + turn.ray.y};
        status = add_near(list, arc->start, move);
    }
    return status;
}

static bool same(CpBoardPoint first, CpBoardPoint second)
{
    return (bool)(first.x == second.x && first.y == second.y);
}

CpGeomStatus cp_geom_arc(const CpGeomArc *arc, CpBoardPoint *points,
                         uint32_t capacity, uint32_t *count)
{
    Circle circle = {.radius = 0.0};
    Points list = {points, capacity, 0U};
    if (arc == NULL || points == NULL || count == NULL) {
        return CP_GEOM_BAD_INPUT;
    }
    *count = 0U;
    if (!cp_geom_in_range(arc->start) || !cp_geom_in_range(arc->mid)
        || !cp_geom_in_range(arc->end)) {
        return CP_GEOM_OUT_OF_RANGE;
    }
    bool bent = find_circle(arc, &circle);
    CpGeomStatus status = add_point(&list, arc->start);
    if (status == CP_GEOM_OK && bent && !is_flat(arc, &circle)) {
        status = add_circle_points(&list, arc, &circle);
    } else if (status == CP_GEOM_OK && !same(arc->mid, arc->start)
               && !same(arc->mid, arc->end)) {
        status = add_point(&list, arc->mid);
    }
    status = status == CP_GEOM_OK ? add_point(&list, arc->end) : status;
    *count = list.count;
    return status;
}

/* The length of an arc with this chord. The arc is at most 1/16 of a circle, so
 * the first terms of the series for the arc sine are sufficient. */
static double small_arc(double chord, double radius)
{
    double x = chord / (2.0 * radius);
    double square = x * x;
    double series = 1.0 + square * (1.0 / 6.0 + square * (3.0 / 40.0
        + square * (15.0 / 336.0 + square * (105.0 / 3456.0 + square * (945.0 / 42240.0)))));
    return chord * series;
}

CpGeomStatus cp_geom_arc_length(const CpGeomArc *arc, int64_t *length)
{
    Circle circle = {.radius = 0.0};
    if (arc == NULL || length == NULL) {
        return CP_GEOM_BAD_INPUT;
    }
    if (!cp_geom_in_range(arc->start) || !cp_geom_in_range(arc->mid)
        || !cp_geom_in_range(arc->end)) {
        return CP_GEOM_OUT_OF_RANGE;
    }
    if (!find_circle(arc, &circle)) {
        const CpBoardPoint points[3] = {arc->start, arc->mid, arc->end};
        return cp_geom_length(points, 3U, length);
    }
    uint32_t sides = cp_geom_round_sides(circle.radius);
    Turn turn = turn_start(&circle, sides);
    double total = 0.0;
    for (uint32_t i = 1U; i < sides; ++i) {
        if (!turn_next(&turn, &circle)) {
            break;
        }
        total += circle.radius * turn.angle;
    }
    Vector rest = {circle.end.x - turn.ray.x, circle.end.y - turn.ray.y};
    if (circle.full) {
        rest.x = turn.start.x - turn.ray.x;
        rest.y = turn.start.y - turn.ray.y;
    }
    total += small_arc(sqrt(rest.x * rest.x + rest.y * rest.y), circle.radius);
    *length = cp_geom_round(total);
    return CP_GEOM_OK;
}
