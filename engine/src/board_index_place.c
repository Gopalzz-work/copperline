#include "board_index_build.h"
#include <math.h>

/* The radius of an arc that is almost straight can be very large. Its box then
 * uses only its three points. */
static const double max_radius = 1.0e12;

static int32_t limit(int64_t value)
{
    if (value > INT32_MAX) {
        return INT32_MAX;
    }
    return value < INT32_MIN ? INT32_MIN : (int32_t)value;
}

/* Round half away from zero, as KiCad does. */
static int32_t round_nm(double value)
{
    double moved = value < 0.0 ? value - 0.5 : value + 0.5;
    if (!(moved < 2147483647.0)) {
        return INT32_MAX;
    }
    return moved > -2147483648.0 ? (int32_t)moved : INT32_MIN;
}

/* Multiply and round. In one expression, a compiler can join a product and a
 * sum to one step with another rounding. The result would then depend on the
 * processor, so no expression in this file has both. */
static double times(double left, double right)
{
    double product = left * right;
    return product;
}

CpBoardPoint cp_board_add(CpBoardPoint left, CpBoardPoint right)
{
    CpBoardPoint sum = {limit((int64_t)left.x + right.x), limit((int64_t)left.y + right.y)};
    return sum;
}

typedef struct {
    double sine;
    double cosine;
} Turn;

/* KiCad uses exact values for the multiples of 45 degrees. */
static Turn turn_of(double angle)
{
    static const double root = 0.70710678118654752440;
    static const double radians = 3.14159265358979323846 / 180.0;
    Turn turn = {root, root};
    if (angle == 45.0 || angle == 135.0 || angle == 225.0 || angle == 315.0) {
        turn.sine = angle > 180.0 ? -root : root;
        turn.cosine = angle > 90.0 && angle < 270.0 ? -root : root;
        return turn;
    }
    turn.sine = sin(angle * radians);
    turn.cosine = cos(angle * radians);
    return turn;
}

CpBoardPoint cp_board_rotate(CpBoardPoint point, double angle)
{
    int64_t x = point.x;
    int64_t y = point.y;
    CpBoardPoint result = point;
    if (angle == 0.0) {
        return result;
    }
    if (angle == 90.0) {
        result.x = limit(y);
        result.y = limit(-x);
    } else if (angle == 180.0) {
        result.x = limit(-x);
        result.y = limit(-y);
    } else if (angle == 270.0) {
        result.x = limit(-y);
        result.y = limit(x);
    } else {
        Turn turn = turn_of(angle);
        result.x = round_nm(times((double)y, turn.sine) + times((double)x, turn.cosine));
        result.y = round_nm(times((double)y, turn.cosine) - times((double)x, turn.sine));
    }
    return result;
}

CpBoardPoint cp_board_place(const CpBoardFootprint *footprint, CpBoardPoint point)
{
    return cp_board_add(footprint->position, cp_board_rotate(point, footprint->angle));
}

int64_t cp_board_distance(CpBoardPoint left, CpBoardPoint right)
{
    double x = (double)left.x - (double)right.x;
    double y = (double)left.y - (double)right.y;
    return (int64_t)ceil(sqrt(times(x, x) + times(y, y)));
}

CpBoardBox cp_board_box_empty(void)
{
    static const CpBoardBox empty = {{INT32_MAX, INT32_MAX}, {INT32_MIN, INT32_MIN}};
    return empty;
}

void cp_board_box_point(CpBoardBox *box, CpBoardPoint point)
{
    box->min.x = point.x < box->min.x ? point.x : box->min.x;
    box->min.y = point.y < box->min.y ? point.y : box->min.y;
    box->max.x = point.x > box->max.x ? point.x : box->max.x;
    box->max.y = point.y > box->max.y ? point.y : box->max.y;
}

void cp_board_box_merge(CpBoardBox *box, CpBoardBox other)
{
    if (other.min.x <= other.max.x) {
        cp_board_box_point(box, other.min);
        cp_board_box_point(box, other.max);
    }
}

void cp_board_box_grow(CpBoardBox *box, int64_t distance)
{
    if (box->min.x <= box->max.x) {
        box->min.x = limit(box->min.x - distance);
        box->min.y = limit(box->min.y - distance);
        box->max.x = limit(box->max.x + distance);
        box->max.y = limit(box->max.y + distance);
    }
}

typedef struct {
    double x;
    double y;
} Vector;

static Vector vector_from(CpBoardPoint origin, CpBoardPoint point)
{
    Vector vector = {(double)point.x - (double)origin.x, (double)point.y - (double)origin.y};
    return vector;
}

static double cross(Vector left, Vector right)
{
    return times(left.x, right.y) - times(left.y, right.x);
}

/* Add the outermost points of the circle that are on the arc: those on the
 * same side of the line from start to end as the middle point. */
void cp_board_box_arc(CpBoardBox *box, const CpBoardPoint points[3])
{
    static const Vector sides[] = {{1.0, 0.0}, {-1.0, 0.0}, {0.0, 1.0}, {0.0, -1.0}};
    Vector middle = vector_from(points[0], points[1]);
    Vector end = vector_from(points[0], points[2]);
    double side = cross(end, middle);
    double middle_square = times(middle.x, middle.x) + times(middle.y, middle.y);
    double end_square = times(end.x, end.x) + times(end.y, end.y);
    bool circle = (bool)(end_square == 0.0);
    Vector center = {middle.x / 2.0, middle.y / 2.0};
    for (size_t i = 0U; i < 3U; ++i) {
        cp_board_box_point(box, points[i]);
    }
    if (!circle && side == 0.0) {
        return;
    }
    if (!circle) {
        center.x = (times(end_square, middle.y) - times(middle_square, end.y))
            / times(2.0, side);
        center.y = (times(middle_square, end.x) - times(end_square, middle.x))
            / times(2.0, side);
    }
    double radius = sqrt(times(center.x, center.x) + times(center.y, center.y));
    if (!(radius < max_radius)) {
        return;
    }
    for (size_t i = 0U; i < 4U; ++i) {
        Vector outer = {center.x + times(sides[i].x, radius),
                        center.y + times(sides[i].y, radius)};
        if (circle || cross(end, outer) * side >= 0.0) {
            CpBoardPoint offset = {round_nm(outer.x + sides[i].x),
                                   round_nm(outer.y + sides[i].y)};
            cp_board_box_point(box, cp_board_add(points[0], offset));
        }
    }
}

void cp_board_box_line(CpBoardBox *box, const CpBoardIndex *index,
                       uint32_t first_point, CpBoardRun run, uint32_t first_arc)
{
    for (uint32_t i = 0U; i < run.points; ++i) {
        cp_board_box_point(box, index->points[first_point + i]);
    }
    for (uint32_t i = 0U; i < run.arcs; ++i) {
        cp_board_box_arc(box, &index->points[first_point + index->arcs[first_arc + i]]);
    }
}
