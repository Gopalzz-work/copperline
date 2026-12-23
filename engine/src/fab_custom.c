#include "fab.h"
#include <math.h>

/* A custom pad is an anchor and free shapes. KiCad writes all of them as one
 * polygon, so each corner of the flash is on the edge of one of them and in
 * none of them. */

enum {
    /* The straight lines of KiCad for the round parts. */
    EDGE_STEP_NM = 6000,
    /* The distance of a point outside of the pad from its edge. */
    OUTSIDE_NM = 20000,
    /* The measured points of a line. A shape with many lines needs one of them. */
    LINE_POINTS = 4,
    MANY_LINES = 64,
    /* The time of one line here, in steps of the other searches. */
    LINE_STEPS = 8,
    CIRCLE_POINTS = 16
};

typedef CpFabLocal Point;
typedef CpFabLines Lines;

/* The lines of a shape, seen from one point: the distance to the nearest one,
 * and if the lines are around the point. low and high are the box of the lines. keep
 * can be NULL, or it gets some of the lines. */
typedef struct {
    Point at;
    double nearest;
    bool inside;
    Point low;
    Point high;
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
    double part = square > 0.0
        ? ((view->at.x - a.x) * x + (view->at.y - a.y) * y) / square : 0.0;
    Point near = point_at(a, b, fmin(fmax(part, 0.0), 1.0));
    double gap = hypot(view->at.x - near.x, view->at.y - near.y);
    view->nearest = fmin(view->nearest, gap);
    view->outside = fmin(view->outside, gap - view->bend);
    view->low.x = fmin(view->low.x, fmin(a.x, b.x));
    view->low.y = fmin(view->low.y, fmin(a.y, b.y));
    view->high.x = fmax(view->high.x, fmax(a.x, b.x));
    view->high.y = fmax(view->high.y, fmax(a.y, b.y));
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
    if (fabs(turn) < 1.0) {
        see_line(view, start, end);
        return;
    }
    double b2 = bx * bx + by * by;
    double c2 = cx * cx + cy * cy;
    Point center = {start.x + (cy * b2 - by * c2) / turn, start.y + (bx * c2 - cx * b2) / turn};
    double full = 2.0 * 3.14159265358979323846;
    double radius = hypot(start.x - center.x, start.y - center.y);
    double from = atan2(start.y - center.y, start.x - center.x);
    double sweep = atan2(end.y - center.y, end.x - center.x) - from;
    sweep += turn > 0.0 && sweep < 0.0 ? full : 0.0;
    sweep -= turn < 0.0 && sweep > 0.0 ? full : 0.0;
    Point last = start;
    view->bend = (double)EDGE_STEP_NM
        + radius * (1.0 - cos(sweep / (2.0 * (double)CP_FAB_ROUND_PARTS)));
    for (int i = 1; i <= (int)CP_FAB_ROUND_PARTS; ++i) {
        double angle = from + sweep * (double)i / (double)CP_FAB_ROUND_PARTS;
        Point next = {center.x + radius * cos(angle), center.y + radius * sin(angle)};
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
    Point last = point_of(board, shape, 0U);
    /* The second derivative of the curve is at most 6 times the larger bow. */
    double most = fmax(bow(last, point_of(board, shape, 1U), point_of(board, shape, 2U)),
                       bow(point_of(board, shape, 1U), point_of(board, shape, 2U),
                           point_of(board, shape, 3U)));
    view->bend = (double)EDGE_STEP_NM
        + 0.75 * most / ((double)CP_FAB_ROUND_PARTS * (double)CP_FAB_ROUND_PARTS);
    for (int i = 1; i <= (int)CP_FAB_ROUND_PARTS; ++i) {
        double t = (double)i / (double)CP_FAB_ROUND_PARTS;
        Point ab = point_at(point_of(board, shape, 0U), point_of(board, shape, 1U), t);
        Point bc = point_at(point_of(board, shape, 1U), point_of(board, shape, 2U), t);
        Point cd = point_at(point_of(board, shape, 2U), point_of(board, shape, 3U), t);
        Point next = point_at(point_at(ab, bc, t), point_at(bc, cd, t), t);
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

/* The lines of a polygon. An arc of it uses three of its points. */
static void see_polygon(View *view, const CpBoardIndex *board, const CpBoardShape *shape)
{
    uint32_t arc = 0U;
    uint32_t i = 0U;
    while (i < shape->point_count) {
        bool round = (bool)(arc < shape->arc_count
                            && board->arcs[shape->first_arc + arc] == i);
        if (round) {
            see_arc(view, point_of(board, shape, i), point_of(board, shape, i + 1U),
                    point_of(board, shape, i + 2U));
            arc++;
            i += 2U;
            continue;
        }
        see_line(view, point_of(board, shape, i), point_of(board, shape, i + 1U));
        i++;
    }
}

static View view_from(Point at)
{
    double far = (double)CP_GERBER_MAX_NM * 4.0;
    View view = {at, far, false, {far, far}, {-far, -far}, 0U, NULL, 0.0, far};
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

/* The gap between one shape of the pad and a point. It is negative inside. */
static double shape_gap(const CpBoardIndex *board, const CpBoardShape *shape, Point at)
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

/* The index has a box that can be larger than a curve or a turned rectangle
 * with round corners. The box of their lines is never larger than the copper. */
CpBoardBox cp_fab_custom_box(const CpBoardIndex *board, const CpBoardCopper *copper, double angle)
{
    CpBoardCopper anchor = *copper;
    anchor.outline = copper->anchor;
    CpBoardBox box = cp_fab_pad_box(&anchor, angle);
    for (uint32_t i = 0U; i < copper->primitive_count; ++i) {
        const CpBoardShape *shape = &board->shapes[copper->first_primitive + i];
        double half = (double)shape->width / 2.0;
        Point zero = {0.0, 0.0};
        View view = view_from(zero);
        if (shape->point_count == 0U) {
            continue;
        }
        if (shape->kind == CP_BOARD_SHAPE_CIRCLE) {
            Point edge = point_of(board, shape, 1U);
            zero = point_of(board, shape, 0U);
            half += hypot(edge.x - zero.x, edge.y - zero.y);
            see_line(&view, zero, zero);
        } else {
            see_shape(&view, board, shape);
        }
        box.min.x = cp_fab_nm(fmin((double)box.min.x, view.low.x - half));
        box.min.y = cp_fab_nm(fmin((double)box.min.y, view.low.y - half));
        box.max.x = cp_fab_nm(fmax((double)box.max.x, view.high.x + half));
        box.max.y = cp_fab_nm(fmax((double)box.max.y, view.high.y + half));
    }
    return box;
}

/* The gap between all copper of the pad and a point of the board. */
static double copper_gap(const CpBoardIndex *board, const CpBoardCopper *copper, double angle, Point at)
{
    CpBoardCopper anchor = *copper;
    CpBoardPoint moved = {cp_fab_nm(at.x - (double)copper->center.x),
                          cp_fab_nm(at.y - (double)copper->center.y)};
    CpBoardPoint turned = cp_board_rotate(moved, angle > 0.0 ? 360.0 - angle : -angle);
    CpFabLocal local = {(double)turned.x, (double)turned.y};
    anchor.outline = copper->anchor;
    double gap = cp_fab_pad_gap(&anchor, local);
    for (uint32_t i = 0U; i < copper->primitive_count; ++i) {
        gap = fmin(gap, shape_gap(board, &board->shapes[copper->first_primitive + i], at));
    }
    return gap;
}

/* The steps of the lines of a shape. */
static uint64_t shape_steps(const CpBoardShape *shape)
{
    uint64_t lines = (uint64_t)shape->point_count
        + ((uint64_t)shape->arc_count + 1U) * (uint64_t)CP_FAB_ROUND_PARTS;
    return (uint64_t)LINE_STEPS * lines;
}

/* The steps of the comparison of one point. */
uint64_t cp_fab_custom_steps(const CpBoardIndex *board, const CpBoardCopper *copper)
{
    uint64_t steps = 1U;
    for (uint32_t i = 0U; i < copper->primitive_count; ++i) {
        steps += shape_steps(&board->shapes[copper->first_primitive + i]);
    }
    return steps;
}

/* KiCad connects a hole in a polygon to its edge with a line that it writes two
 * times, once in each direction. */
static bool double_line(const CpGerberStore *store, const CpGerberShape *shape, uint32_t index)
{
    const CpGerberPoint *points = &store->points[shape->first];
    CpGerberPoint a = points[index];
    CpGerberPoint b = points[(index + 1U) % shape->count];
    for (uint32_t i = 0U; i < shape->count; ++i) {
        CpGerberPoint c = points[i];
        CpGerberPoint d = points[(i + 1U) % shape->count];
        if (a.x == d.x && a.y == d.y && b.x == c.x && b.y == c.y) {
            return true;
        }
    }
    return false;
}

/* A custom pad and its flash. steps is the time of one measured point. */
typedef struct {
    CpFabWork *work;
    const CpBoardCopper *copper;
    double angle;
    uint32_t object;
    uint64_t steps;
} Free;

/* How to look at the lines of one shape: the distance to a line, and the number
 * of the points on it. */
typedef struct {
    double away;
    int points;
} Look;

/* A point that is outside of all copper of the pad has no copper of the flash. */
static bool free_at(const Free *pad, Point at)
{
    CpFabWork *work = pad->work;
    if (!cp_gerber_step(&work->grid, pad->steps)) {
        return false;
    }
    if (copper_gap(&work->board, pad->copper, pad->angle, at)
        < (double)(OUTSIDE_NM - EDGE_STEP_NM)) {
        return true;
    }
    CpBoardPoint point = {cp_fab_nm(at.x), cp_fab_nm(at.y)};
    CpGerberPoint to = cp_fab_to_gerber(work->origin, point);
    CpGerberProbe probe = {to, to, 0};
    return (bool)(cp_gerber_probe_gap(&work->grid, &probe, pad->object) > 0.0);
}

/* Look on both sides of a line of a shape. One of them can be a hole. */
static bool free_line(const Free *pad, const Lines *lines, uint32_t index, const Look *look)
{
    Point from = lines->from[index];
    Point to = lines->to[index];
    double x = to.x - from.x;
    double y = to.y - from.y;
    double length = hypot(x, y);
    bool same = true;
    for (int i = 0; i < look->points && same && length > 0.0; ++i) {
        Point at = point_at(from, to, ((double)i + 0.5) / (double)look->points);
        Point left = {at.x - y / length * look->away, at.y + x / length * look->away};
        Point right = {at.x + y / length * look->away, at.y - x / length * look->away};
        same = (bool)(free_at(pad, left) && free_at(pad, right));
    }
    return same;
}

static bool free_circle(const Free *pad, const CpBoardShape *shape, double away)
{
    const CpBoardIndex *board = &pad->work->board;
    Point middle = point_of(board, shape, 0U);
    Point edge = point_of(board, shape, 1U);
    double radius = hypot(edge.x - middle.x, edge.y - middle.y);
    bool same = true;
    for (int i = 0; i < (int)CIRCLE_POINTS && same; ++i) {
        double turn = 2.0 * 3.14159265358979323846 * (double)i / (double)CIRCLE_POINTS;
        double inner = fmax(radius - away, 0.0);
        Point in = {middle.x + inner * cos(turn), middle.y + inner * sin(turn)};
        Point out = {middle.x + (radius + away) * cos(turn), middle.y + (radius + away) * sin(turn)};
        same = (bool)(free_at(pad, in) && free_at(pad, out));
    }
    return same;
}

/* The edge of the flash can be correct while it has no edge around a hole. So
 * look along all lines of the shapes for copper that the pad does not have. */
static bool free_shape(const Free *pad, const CpBoardShape *shape)
{
    const CpBoardIndex *board = &pad->work->board;
    double away = (double)shape->width / 2.0 + (double)OUTSIDE_NM;
    Point zero = {0.0, 0.0};
    if (shape->point_count == 0U) {
        return true;
    }
    if (shape->kind == CP_BOARD_SHAPE_CIRCLE) {
        return free_circle(pad, shape, away);
    }
    Look look = {away, (int)LINE_POINTS};
    Lines lines;
    lines.first = 0U;
    bool more = true;
    bool same = true;
    while (more && same) {
        View view = view_from(zero);
        lines.count = 0U;
        view.keep = &lines;
        if (!cp_gerber_step(&pad->work->grid, shape_steps(shape))) {
            return false;
        }
        see_shape(&view, board, shape);
        look.points = view.lines > (uint32_t)MANY_LINES ? 1 : (int)LINE_POINTS;
        for (uint32_t i = 0U; i < lines.count && same; ++i) {
            same = free_line(pad, &lines, i, &look);
        }
        lines.first += lines.count;
        more = (bool)(lines.count > 0U && lines.first < view.lines);
    }
    return same;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
bool cp_fab_same_custom_edge(CpFabWork *work, const CpBoardCopper *copper, double angle,
                             uint32_t object)
{
    const CpGerberStore *store = &work->store;
    const CpGerberObject *flash = &store->objects[object];
    const CpGerberShape *shape = &store->shapes[flash->shape];
    uint64_t steps = 2U * (cp_fab_custom_steps(&work->board, copper) + (uint64_t)shape->count);
    bool same = (bool)(flash->shapes == 1U && shape->radius == 0);
    for (uint32_t i = 0U; same && i < shape->count; ++i) {
        CpGerberPoint a = store->points[shape->first + i];
        CpGerberPoint b = store->points[shape->first + (i + 1U) % shape->count];
        Point corner = {(double)a.x + (double)work->origin.x, (double)work->origin.y - (double)a.y};
        Point next = {(double)b.x + (double)work->origin.x, (double)work->origin.y - (double)b.y};
        if (!cp_gerber_step(&work->grid, steps)) {
            return false;
        }
        double gap = copper_gap(&work->board, copper, angle, corner);
        double middle = copper_gap(&work->board, copper, angle, point_at(corner, next, 0.5));
        same = (bool)(fabs(gap) <= (double)EDGE_STEP_NM
            && middle <= (double)EDGE_STEP_NM
            && (middle >= -(double)EDGE_STEP_NM || double_line(store, shape, i)));
    }
    const Free pad = {work, copper, angle, object, cp_fab_custom_steps(&work->board, copper)};
    for (uint32_t i = 0U; same && i < copper->primitive_count; ++i) {
        same = free_shape(&pad, &work->board.shapes[copper->first_primitive + i]);
    }
    return same;
}
