#include "fab.h"
#include <math.h>

/* The free shapes of a custom pad and of the outline, as straight lines. */

enum {
    /* The straight lines of KiCad for the round parts. */
    EDGE_STEP_NM = 6000,
    /* The time of one line here, in steps of the other searches. */
    LINE_STEPS = 16
};

typedef CpFabLocal Point;
typedef CpFabLines Lines;

/* The lines of a shape, seen from one point: the distance to the nearest one,
 * and if the lines are around the point. keep
 * can be NULL, or it gets some of the lines. */
typedef struct {
    Point at;
    double nearest;
    bool inside;
    uint32_t lines;
    Lines *keep;
    /* How far the curve is from the next lines, and the distance of the point less
     * this value. */
    double bend;
    double outside;
} View;

static Point point_of(const CpBoardIndex *board, const CpBoardShape *shape, uint32_t index)
{
    CpBoardPoint at = board->points[shape->first_point + index % shape->point_count];
    Point point = {(double)at.x, (double)at.y};
    return point;
}

static Point point_at(Point a, Point b, double part)
{
    Point point = {a.x + part * (b.x - a.x), a.y + part * (b.y - a.y)};
    return point;
}

static void see_line(View *view, Point a, Point b) // NOLINT(bugprone-easily-swappable-parameters)
{
    double x = b.x - a.x;
    double y = b.y - a.y;
    double square = x * x + y * y;
    /* This has no calls, because a shape can have very many lines. */
    double part = (view->at.x - a.x) * x + (view->at.y - a.y) * y;
    part = part > 0.0 && square > 0.0 ? part / square : 0.0;
    part = part < 1.0 ? part : 1.0;
    double away_x = view->at.x - a.x - part * x;
    double away_y = view->at.y - a.y - part * y;
    double gap = sqrt(away_x * away_x + away_y * away_y);
    view->nearest = gap < view->nearest ? gap : view->nearest;
    view->outside = gap - view->bend < view->outside ? gap - view->bend : view->outside;
    Lines *keep = view->keep;
    if (keep != NULL && view->lines >= keep->first && keep->count < (uint32_t)CP_FAB_LINES_PART) {
        keep->from[keep->count] = a;
        keep->to[keep->count] = b;
        keep->bend[keep->count] = view->bend;
        keep->count++;
    }
    view->lines++;
    if ((a.y > view->at.y) != (b.y > view->at.y)
        && view->at.x < a.x + (view->at.y - a.y) / y * x) {
        view->inside = (bool)!view->inside;
    }
}

/* The arc through three points as straight lines. */
static void see_arc(View *view, Point start, Point mid, Point end) // NOLINT(bugprone-easily-swappable-parameters)
{
    double bx = mid.x - start.x;
    double by = mid.y - start.y;
    double cx = end.x - start.x;
    double cy = end.y - start.y;
    double turn = 2.0 * (bx * cy - by * cx);
    /* An arc that ends at its start is a circle, and mid is opposite of the start. */
    bool circle = (bool)(!(fabs(cx) > 0.0) && !(fabs(cy) > 0.0));
    if (!circle && fabs(turn) < 1.0) {
        see_line(view, start, end);
        return;
    }
    double b2 = bx * bx + by * by;
    double c2 = cx * cx + cy * cy;
    Point center = {start.x + bx / 2.0, start.y + by / 2.0};
    if (!circle) {
        center.x = start.x + (cy * b2 - by * c2) / turn;
        center.y = start.y + (bx * c2 - cx * b2) / turn;
    }
    double full = 2.0 * 3.14159265358979323846;
    double radius = hypot(start.x - center.x, start.y - center.y);
    double from = atan2(start.y - center.y, start.x - center.x);
    double sweep = circle ? full : atan2(end.y - center.y, end.x - center.x) - from;
    sweep += turn > 0.0 && sweep < 0.0 ? full : 0.0;
    sweep -= turn < 0.0 && sweep > 0.0 ? full : 0.0;
    Point last = start;
    view->bend = (double)EDGE_STEP_NM
        + radius * (1.0 - cos(sweep / (2.0 * (double)CP_FAB_ROUND_PARTS)));
    /* Turn the first direction again and again: this needs only one sine. */
    Point way = {start.x - center.x, start.y - center.y};
    const double cosine = cos(sweep / (double)CP_FAB_ROUND_PARTS);
    const double sine = sin(sweep / (double)CP_FAB_ROUND_PARTS);
    for (int i = 1; i <= (int)CP_FAB_ROUND_PARTS; ++i) {
        const Point turned = {way.x * cosine - way.y * sine, way.x * sine + way.y * cosine};
        way = turned;
        Point next = {center.x + way.x, center.y + way.y};
        next = i == (int)CP_FAB_ROUND_PARTS ? end : next;
        see_line(view, last, next);
        last = next;
    }
    view->bend = 0.0;
}

/* Two times the distance of the middle point from the middle of the others. */
static double bow(Point a, Point b, Point c) // NOLINT(bugprone-easily-swappable-parameters)
{
    return hypot(a.x - 2.0 * b.x + c.x, a.y - 2.0 * b.y + c.y);
}

static void see_curve(View *view, const CpBoardIndex *board, const CpBoardShape *shape)
{
    const Point a = point_of(board, shape, 0U);
    const Point b = point_of(board, shape, 1U);
    const Point c = point_of(board, shape, 2U);
    const Point d = point_of(board, shape, 3U);
    /* The curve is a + t * (one + t * (two + t * three)). */
    const Point one = {3.0 * (b.x - a.x), 3.0 * (b.y - a.y)};
    const Point two = {3.0 * (c.x - b.x) - one.x, 3.0 * (c.y - b.y) - one.y};
    const Point three = {d.x - a.x - one.x - two.x, d.y - a.y - one.y - two.y};
    Point last = a;
    /* The second derivative of the curve is at most 6 times the larger bow. */
    double largest = fmax(bow(a, b, c), bow(b, c, d));
    view->bend = (double)EDGE_STEP_NM
        + 0.75 * largest / ((double)CP_FAB_ROUND_PARTS * (double)CP_FAB_ROUND_PARTS);
    for (int i = 1; i <= (int)CP_FAB_ROUND_PARTS; ++i) {
        double t = (double)i / (double)CP_FAB_ROUND_PARTS;
        const Point next = {a.x + t * (one.x + t * (two.x + t * three.x)),
                            a.y + t * (one.y + t * (two.y + t * three.y))};
        see_line(view, last, next);
        last = next;
    }
    view->bend = 0.0;
}

/* A rectangle with round corners. The middle of each corner arc is at 1 - 1 / sqrt(2)
 * of the radius from both sides. */
static void see_round_rect(View *view, const CpBoardIndex *board, const CpBoardShape *shape)
{
    double radius = (double)shape->corner_radius;
    for (uint32_t i = 0U; i < 4U; ++i) {
        Point before = point_of(board, shape, i + 3U);
        Point corner = point_of(board, shape, i);
        Point after = point_of(board, shape, i + 1U);
        double back = hypot(before.x - corner.x, before.y - corner.y);
        double forth = hypot(after.x - corner.x, after.y - corner.y);
        if (!(back > 0.0) || !(forth > 0.0)) {
            continue;
        }
        double cut = radius * (1.0 - sqrt(0.5));
        Point start = point_at(corner, before, radius / back);
        Point end = point_at(corner, after, radius / forth);
        Point side = point_at(corner, before, cut / back);
        Point other = point_at(corner, after, cut / forth);
        Point mid = {side.x + other.x - corner.x, side.y + other.y - corner.y};
        see_arc(view, start, mid, end);
        see_line(view, end, point_at(after, corner, radius / forth));
    }
}

/* The lines of a polygon. An arc of it uses three of its points. A point that is there
 * again directly after itself gives no line, but the last line is always there. */
static void see_polygon(View *view, const CpBoardIndex *board, const CpBoardShape *shape)
{
    uint32_t arc = 0U;
    uint32_t i = 0U;
    Point last = point_of(board, shape, 0U);
    while (i < shape->point_count) {
        bool round = (bool)(arc < shape->arc_count
                            && board->arcs[shape->first_arc + arc] == i);
        if (round) {
            Point end = point_of(board, shape, i + 2U);
            see_arc(view, last, point_of(board, shape, i + 1U), end);
            last = end;
            arc++;
            i += 2U;
            continue;
        }
        i++;
        Point next = point_of(board, shape, i);
        if (i == shape->point_count || last.x != next.x || last.y != next.y) {
            see_line(view, last, next);
        }
        last = next;
    }
}

static View view_from(Point at)
{
    double far = (double)CP_GERBER_MAX_NM * 4.0;
    View view = {at, far, false, 0U, NULL, 0.0, far};
    return view;
}

/* The lines of each shape but a circle. */
static void see_shape(View *view, const CpBoardIndex *board, const CpBoardShape *shape)
{
    Point first = point_of(board, shape, 0U);
    if (shape->kind == CP_BOARD_SHAPE_ARC) {
        see_arc(view, first, point_of(board, shape, 1U), point_of(board, shape, 2U));
    } else if (shape->kind == CP_BOARD_SHAPE_CURVE) {
        see_curve(view, board, shape);
    } else if (shape->kind == CP_BOARD_SHAPE_LINE) {
        see_line(view, first, point_of(board, shape, 1U));
    } else if (shape->kind == CP_BOARD_SHAPE_RECT && shape->corner_radius > 0) {
        see_round_rect(view, board, shape);
    } else {
        see_polygon(view, board, shape);
    }
}

double cp_fab_primitive_gap(const CpBoardIndex *board, const CpBoardShape *shape, CpFabLocal at)
{
    View view = view_from(at);
    bool fill = (bool)(shape->fill != CP_BOARD_FILL_NONE);
    if (shape->point_count == 0U) {
        return view.nearest;
    }
    if (shape->kind == CP_BOARD_SHAPE_CIRCLE) {
        Point middle = point_of(board, shape, 0U);
        Point edge = point_of(board, shape, 1U);
        double gap = hypot(at.x - middle.x, at.y - middle.y)
            - hypot(edge.x - middle.x, edge.y - middle.y);
        return (fill ? gap : fabs(gap)) - (double)shape->width / 2.0;
    }
    see_shape(&view, board, shape);
    return (fill && view.inside ? -view.nearest : view.nearest) - (double)shape->width / 2.0;
}

double cp_fab_shape_lines(const CpBoardIndex *board, const CpBoardShape *shape, CpFabLocal at,
                          CpFabLines *lines)
{
    View view = view_from(at);
    view.keep = lines;
    if (lines != NULL) {
        lines->count = 0U;
    }
    see_shape(&view, board, shape);
    return view.outside;
}

/* The steps of the lines of a shape. */
uint64_t cp_fab_shape_steps(const CpBoardShape *shape)
{
    bool round = (bool)(shape->kind == CP_BOARD_SHAPE_ARC || shape->kind == CP_BOARD_SHAPE_CURVE
                        || (shape->kind == CP_BOARD_SHAPE_RECT && shape->corner_radius > 0));
    uint64_t lines = (uint64_t)shape->point_count
        + ((uint64_t)shape->arc_count + (round ? 1U : 0U)) * (uint64_t)CP_FAB_ROUND_PARTS;
    return (uint64_t)LINE_STEPS * lines;
}

/* The steps of the comparison of one point. */
uint64_t cp_fab_custom_steps(const CpBoardIndex *board, const CpBoardCopper *copper)
{
    uint64_t steps = 1U;
    for (uint32_t i = 0U; i < copper->primitive_count; ++i) {
        steps += cp_fab_shape_steps(&board->shapes[copper->first_primitive + i]);
    }
    return steps;
}
