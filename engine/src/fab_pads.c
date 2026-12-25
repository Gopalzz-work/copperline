#include "fab.h"
#include <math.h>

/* The shapes of the pads and of their openings.
 *
 * There is one rule for each shape: the image in the file must contain the shape of
 * the board made smaller by the tolerance, and it must be inside this shape made
 * larger by the tolerance. Each point can be tested alone, because the rule needs
 * only its distance from the two edges. The tested points are on both sides of the
 * edge of the shape and of the edge of the image, so a missing corner, a notch, a
 * hole and other copper all have a tested point.
 *
 * One function for each shape gives its body: a point, a line or a polygon with a
 * radius around it. */

enum {
    /* The straight lines for a round corner next to a cut corner. */
    CORNER_PARTS = 32,
    BODY_POINTS = 4 * (CORNER_PARTS + 1),
    /* A tested point is this much farther from the edge than the tolerance. */
    LOOK_NM = 500,
    /* The tested directions around a corner or a circle. */
    DIRECTIONS = 16,
    /* The tested places on a line. An edge with many lines needs fewer of them. */
    LINE_PARTS = 8,
    DENSE_PARTS = 2,
    DENSE_LINES = 32,
    /* A shape with more steps for one point has fewer tested points. */
    FAST_STEPS = 4096,
    /* The shapes of a custom pad with kept lines. */
    KEPT_SHAPES = 32,
    /* The time of one kept line, in steps of a search. */
    KEPT_STEPS = 4
};

#define PI 3.14159265358979323846

typedef CpFabLocal Point;

typedef struct {
    Point points[BODY_POINTS];
    size_t count;
    double radius;
} Body;

/* The kept lines of one free shape, and the box around them. count is 0 for a circle and
 * for a shape without a place for its lines. */
typedef struct {
    size_t first;
    size_t count;
    Point low;
    Point high;
} Kept;

/* A shape of the board and its image in a file. */
typedef struct {
    CpFabWork *work;
    const CpBoardCopper *copper;
    CpFabImage image;
    /* The pad, or the anchor of a custom pad, in the coordinates of the board. */
    Body body;
    /* How much the opening is larger than the body and the shapes. */
    double grow;
    /* The tolerance, and the distance of a tested point from an edge. */
    double step;
    double away;
    uint64_t steps;
    /* The steps of a look without the shapes with kept lines. Most looks need only the
     * box of these shapes. */
    uint64_t look_steps;
    CpFabFit fit;
    Kept kept[KEPT_SHAPES];
} Compare;

int32_t cp_fab_nm(double value)
{
    double most = (double)CP_GERBER_MAX_NM;
    return (int32_t)lround(fmin(fmax(value, -most), most));
}

static void add_point(Body *body, double x, double y) // NOLINT(bugprone-easily-swappable-parameters)
{
    Point point = {x, y};
    if (body->count < (size_t)BODY_POINTS) {
        body->points[body->count] = point;
        body->count++;
    }
}

static void add_corners(Body *body, double width, double height) // NOLINT(bugprone-easily-swappable-parameters)
{
    add_point(body, -width, -height);
    add_point(body, width, -height);
    add_point(body, width, height);
    add_point(body, -width, height);
}

static void circle_body(Body *body, Point size)
{
    body->radius = size.x / 2.0;
    add_point(body, 0.0, 0.0);
}

static void oval_body(Body *body, Point size)
{
    body->radius = fmin(size.x, size.y) / 2.0;
    double width = size.x / 2.0 - body->radius;
    double height = size.y / 2.0 - body->radius;
    add_point(body, -width, -height);
    add_point(body, width, height);
}

/* A rectangle, also with round corners. */
static void rect_body(Body *body, Point size, double radius)
{
    body->radius = fmin(radius, fmin(size.x, size.y) / 2.0);
    add_corners(body, size.x / 2.0 - body->radius, size.y / 2.0 - body->radius);
}

static void trapezoid_body(Body *body, Point size, CpBoardPoint delta)
{
    double width = size.x / 2.0;
    double height = size.y / 2.0;
    double x = (double)delta.x / 2.0;
    double y = (double)delta.y / 2.0;
    add_point(body, -width - y, height + x);
    add_point(body, width + y, height - x);
    add_point(body, width - y, -height + x);
    add_point(body, -width + y, -height - x);
}

/* A rectangle with cut corners. The other corners can be round. */
static void chamfer_body(Body *body, Point size, const CpBoardCopper *copper)
{
    static const uint32_t cuts[4] = {CP_BOARD_CHAMFER_TOP_LEFT, CP_BOARD_CHAMFER_TOP_RIGHT,
                                     CP_BOARD_CHAMFER_BOTTOM_RIGHT, CP_BOARD_CHAMFER_BOTTOM_LEFT};
    static const Point signs[4] = {{-1.0, -1.0}, {1.0, -1.0}, {1.0, 1.0}, {-1.0, 1.0}};
    double least = fmin(size.x, size.y);
    double radius = least * copper->round_ratio;
    double chamfer = least * copper->chamfer_ratio;
    for (size_t i = 0U; i < 4U; ++i) {
        bool cut = (bool)((copper->chamfer & cuts[i]) != 0U);
        double back = cut ? chamfer : radius;
        double x = signs[i].x * (size.x / 2.0 - back);
        double y = signs[i].y * (size.y / 2.0 - back);
        /* The first side of a corner is the left one or the right one in turn. */
        double from = PI * (1.0 + (double)i / 2.0);
        size_t parts = cut ? 1U : (size_t)CORNER_PARTS;
        for (size_t k = 0U; k <= parts; ++k) {
            double turn = from + PI / 2.0 * (double)k / (double)parts;
            add_point(body, x + back * cos(turn), y + back * sin(turn));
        }
    }
}

/* How an opening differs from its pad. With equal margins KiCad moves the edge of
 * the pad, so a corner of a larger opening is round. With other margins the pad gets
 * another size and keeps its ratios. A free shape uses only the first margin, and a
 * pad with cut corners always keeps its ratios when it becomes smaller. */
static bool moves_edge(const CpBoardCopper *copper, CpFabMargin margin)
{
    if (copper->outline == CP_BOARD_OUTLINE_CUSTOM || copper->outline == CP_BOARD_OUTLINE_TRAPEZOID) {
        return true;
    }
    bool cut = (bool)(copper->outline == CP_BOARD_OUTLINE_ROUNDRECT && copper->chamfer != 0U);
    return (bool)(margin.x == margin.y && (!cut || margin.x > 0));
}

static void make_body(Compare *compare, CpFabMargin margin)
{
    const CpBoardCopper *copper = compare->copper;
    Body *body = &compare->body;
    bool custom = (bool)(copper->outline == CP_BOARD_OUTLINE_CUSTOM);
    bool moves = moves_edge(copper, margin);
    CpBoardOutline outline = custom ? copper->anchor : copper->outline;
    Point size = {(double)copper->size.x, (double)copper->size.y};
    body->count = 0U;
    body->radius = 0.0;
    compare->grow = moves ? (double)margin.x : 0.0;
    size.x += moves ? 0.0 : 2.0 * (double)margin.x;
    size.y += moves ? 0.0 : 2.0 * (double)margin.y;
    if (outline == CP_BOARD_OUTLINE_CIRCLE) {
        circle_body(body, size);
    } else if (outline == CP_BOARD_OUTLINE_OVAL) {
        oval_body(body, size);
    } else if (outline == CP_BOARD_OUTLINE_TRAPEZOID) {
        trapezoid_body(body, size, copper->delta);
    } else if (outline == CP_BOARD_OUTLINE_ROUNDRECT && copper->chamfer != 0U) {
        chamfer_body(body, size, copper);
    } else if (outline == CP_BOARD_OUTLINE_ROUNDRECT) {
        rect_body(body, size, copper->round_ratio * fmin(size.x, size.y));
    } else {
        rect_body(body, size, moves ? 0.0 : fmax((double)margin.x, 0.0));
    }
}

/* Turn the body and move it to its place on the board. */
static void place_body(Body *body, CpBoardPoint middle, double angle)
{
    double turn = angle * PI / 180.0;
    for (size_t i = 0U; i < body->count; ++i) {
        Point at = body->points[i];
        body->points[i].x = (double)middle.x + at.x * cos(turn) + at.y * sin(turn);
        body->points[i].y = (double)middle.y + at.y * cos(turn) - at.x * sin(turn);
    }
}

static Point between(Point a, Point b, double part)
{
    Point point = {a.x + part * (b.x - a.x), a.y + part * (b.y - a.y)};
    return point;
}

static double least(double left, double right) // NOLINT(bugprone-easily-swappable-parameters)
{
    return left < right ? left : right;
}

static double line_gap(Point at, Point a, Point b)
{
    double x = b.x - a.x;
    double y = b.y - a.y;
    double square = x * x + y * y;
    /* This has no calls, because each image needs it very often. */
    double part = (at.x - a.x) * x + (at.y - a.y) * y;
    part = part > 0.0 && square > 0.0 ? part / square : 0.0;
    part = part < 1.0 ? part : 1.0;
    double away_x = at.x - a.x - part * x;
    double away_y = at.y - a.y - part * y;
    return sqrt(away_x * away_x + away_y * away_y);
}

/* The distance of a point from the edge of a body. It is negative inside. */
static double body_gap(const Body *body, Point at)
{
    double gap = (double)CP_GERBER_MAX_NM * 4.0;
    bool inside = false;
    for (size_t i = 0U; i < body->count; ++i) {
        Point a = body->points[i];
        Point b = body->points[(i + 1U) % body->count];
        gap = least(gap, line_gap(at, a, b));
        if ((a.y > at.y) != (b.y > at.y)
            && at.x < a.x + (at.y - a.y) / (b.y - a.y) * (b.x - a.x)) {
            inside = (bool)!inside;
        }
    }
    return (inside ? -gap : gap) - body->radius;
}

static void keep_shape(CpFabEdges *edges, const CpBoardIndex *board, const CpBoardShape *shape,
                       Kept *kept)
{
    const double far = (double)CP_GERBER_MAX_NM * 4.0;
    Point zero = {0.0, 0.0};
    CpFabLines lines;
    *kept = (Kept){edges->count, 0U, {far, far}, {-far, -far}};
    if (shape->point_count == 0U || shape->kind == CP_BOARD_SHAPE_CIRCLE) {
        return;
    }
    lines.first = 0U;
    lines.count = (uint32_t)CP_FAB_LINES_PART;
    while (lines.count == (uint32_t)CP_FAB_LINES_PART) {
        (void)cp_fab_shape_lines(board, shape, zero, &lines);
        if (lines.count > (size_t)CP_FAB_EDGES - edges->count) {
            edges->count = kept->first;
            kept->count = 0U;
            return;
        }
        for (uint32_t i = 0U; i < lines.count; ++i) {
            const Point *a = &lines.from[i];
            edges->from[edges->count] = *a;
            edges->to[edges->count] = lines.to[i];
            edges->count++;
            kept->low.x = least(kept->low.x, least(a->x, lines.to[i].x));
            kept->low.y = least(kept->low.y, least(a->y, lines.to[i].y));
            kept->high.x = -least(-kept->high.x, least(-a->x, -lines.to[i].x));
            kept->high.y = -least(-kept->high.y, least(-a->y, -lines.to[i].y));
        }
        lines.first += lines.count;
        kept->count += lines.count;
    }
}

static void keep_shapes(Compare *compare)
{
    const CpBoardCopper *copper = compare->copper;
    const CpBoardIndex *board = &compare->work->board;
    compare->work->edges.count = 0U;
    for (uint32_t i = 0U; i < (uint32_t)KEPT_SHAPES; ++i) {
        compare->kept[i] = (Kept){0U, 0U, {0.0, 0.0}, {0.0, 0.0}};
        if (i < copper->primitive_count && cp_gerber_step(&compare->work->grid, compare->steps)) {
            const CpBoardShape *shape = &board->shapes[copper->first_primitive + i];
            keep_shape(&compare->work->edges, board, shape, &compare->kept[i]);
        }
    }
    compare->look_steps = (uint64_t)compare->body.count + 1U;
    for (uint32_t i = 0U; i < copper->primitive_count; ++i) {
        bool kept = (bool)(i < (uint32_t)KEPT_SHAPES && compare->kept[i].count > 0U);
        compare->look_steps += kept ? 1U
            : cp_fab_shape_steps(&board->shapes[copper->first_primitive + i]);
    }
}

/* The distance to a shape with kept lines, or best if the shape is not nearer. */
static double kept_gap(CpFabWork *work, const Kept *kept, const CpBoardShape *shape, Point at,
                       double best)
{
    const CpFabEdges *edges = &work->edges;
    double half = (double)shape->width / 2.0;
    double left = kept->low.x - at.x;
    double top = kept->low.y - at.y;
    double beside = left > at.x - kept->high.x ? left : at.x - kept->high.x;
    double above = top > at.y - kept->high.y ? top : at.y - kept->high.y;
    double gap = (double)CP_GERBER_MAX_NM * 4.0;
    bool inside = false;
    if (beside - half > best || above - half > best
        || !cp_gerber_step(&work->grid, (uint64_t)KEPT_STEPS * kept->count)) {
        return best;
    }
    for (size_t i = kept->first; i < kept->first + kept->count; ++i) {
        const Point a = edges->from[i];
        const Point b = edges->to[i];
        gap = least(gap, line_gap(at, a, b));
        if ((a.y > at.y) != (b.y > at.y)
            && at.x < a.x + (at.y - a.y) / (b.y - a.y) * (b.x - a.x)) {
            inside = (bool)!inside;
        }
    }
    bool filled = (bool)(inside && shape->fill != CP_BOARD_FILL_NONE);
    return least(best, (filled ? -gap : gap) - half);
}

/* The distance from the copper of the pad. Inside a custom pad it can be too near to 0,
 * because a point can be on the edge of one shape and inside another. */
static double pad_gap(const Compare *compare, Point at)
{
    const CpBoardCopper *copper = compare->copper;
    const CpBoardIndex *board = &compare->work->board;
    double gap = body_gap(&compare->body, at);
    for (uint32_t i = 0U; i < copper->primitive_count; ++i) {
        const CpBoardShape *shape = &board->shapes[copper->first_primitive + i];
        bool kept = (bool)(i < (uint32_t)KEPT_SHAPES && compare->kept[i].count > 0U);
        gap = kept ? kept_gap(compare->work, &compare->kept[i], shape, at, gap)
            : least(gap, cp_fab_primitive_gap(board, shape, at));
    }
    return gap;
}

static double image_gap(const Compare *compare, Point at)
{
    CpBoardPoint point = {cp_fab_nm(at.x), cp_fab_nm(at.y)};
    CpGerberPoint place = cp_fab_to_gerber(compare->work->origin, point);
    CpGerberProbe probe = {place, place, 0};
    double gap = (double)CP_GERBER_MAX_NM * 4.0;
    for (size_t i = 0U; i < compare->image.count; ++i) {
        gap = fmin(gap, cp_gerber_probe_gap(&compare->work->grid, &probe, compare->image.objects[i]));
    }
    return gap;
}

static Point moved(Point at, Point way, double distance)
{
    Point point = {at.x + way.x * distance, at.y + way.y * distance};
    return point;
}

static Point direction(int index)
{
    double turn = 2.0 * PI * (double)index / (double)DIRECTIONS;
    Point way = {cos(turn), sin(turn)};
    return way;
}

/* A point belongs to a smaller opening when the pad has copper in a circle around it
 * with the size of the margin. This is also correct where the shapes of a custom pad
 * touch. */
static bool deep_inside(Compare *compare, Point at)
{
    double radius = -compare->grow - compare->step;
    bool inside = (bool)(compare->copper->primitive_count > 0U && compare->grow < 0.0
        && cp_gerber_step(&compare->work->grid, (uint64_t)DIRECTIONS * compare->look_steps));
    for (int i = 0; i < (int)DIRECTIONS && inside; ++i) {
        inside = (bool)(pad_gap(compare, moved(at, direction(i), fmax(radius, 0.0))) <= 0.0);
    }
    return inside;
}

/* Apply the rule to one point. */
static void look(Compare *compare, Point at)
{
    if (compare->fit != CP_FAB_FIT_SAME) {
        return;
    }
    if (!cp_gerber_step(&compare->work->grid, compare->look_steps)) {
        compare->fit = CP_FAB_FIT_UNKNOWN;
        return;
    }
    double step = compare->step;
    double shape = pad_gap(compare, at) - compare->grow;
    double image = image_gap(compare, at);
    if (compare->work->grid.incomplete) {
        compare->fit = CP_FAB_FIT_UNKNOWN;
        return;
    }
    bool missing = (bool)((image > 0.0 && shape <= -step) || (image > step && shape <= 0.0));
    /* KiCad flashes an aperture without a size when nothing of a pad is left. */
    bool extra = (bool)(image < 0.0 && shape > step && !deep_inside(compare, at));
    if (missing || extra) {
        compare->fit = CP_FAB_FIT_OTHER;
    }
}

/* Look at both sides of the edge that is at this distance from a place. */
static void look_both(Compare *compare, Point at, Point way, double distance)
{
    look(compare, moved(at, way, distance + compare->away));
    /* Without a radius, the opposite direction has the other point. */
    if (fabs(distance) > 0.0) {
        look(compare, moved(at, way, distance - compare->away));
    }
}

static void look_around(Compare *compare, Point at, double distance)
{
    for (int i = 0; i < (int)DIRECTIONS; ++i) {
        look_both(compare, at, direction(i), distance);
    }
}

/* Look along both sides of a line with this radius. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static void look_along(Compare *compare, Point a, Point b, double radius, int parts)
{
    double length = hypot(b.x - a.x, b.y - a.y);
    for (int i = 0; i < parts && length > 0.0; ++i) {
        Point at = between(a, b, ((double)i + 0.5) / (double)parts);
        Point left = {(a.y - b.y) / length, (b.x - a.x) / length};
        Point right = {-left.x, -left.y};
        look_both(compare, at, left, radius);
        look_both(compare, at, right, radius);
    }
}

/* An edge with many lines has enough points without the corners and the finer parts. */
static bool is_dense(const Compare *compare, size_t lines)
{
    return (bool)(lines > (size_t)DENSE_LINES || compare->steps > (uint64_t)FAST_STEPS);
}

static int parts_of(const Compare *compare, size_t lines)
{
    if (compare->steps > (uint64_t)FAST_STEPS) {
        return 1;
    }
    return is_dense(compare, lines) ? (int)DENSE_PARTS : (int)LINE_PARTS;
}

static void look_body(Compare *compare)
{
    const Body *body = &compare->body;
    double radius = body->radius + compare->grow;
    for (size_t i = 0U; i < body->count; ++i) {
        look_along(compare, body->points[i], body->points[(i + 1U) % body->count], radius,
                   parts_of(compare, body->count));
        if (body->count <= 4U) {
            look_around(compare, body->points[i], radius);
        }
    }
}

/* The edges of one shape of a custom pad. */
static void look_primitive(Compare *compare, const CpBoardShape *shape)
{
    const CpBoardIndex *board = &compare->work->board;
    double radius = (double)shape->width / 2.0 + compare->grow;
    Point zero = {0.0, 0.0};
    CpFabLines lines;
    if (shape->point_count == 0U) {
        return;
    }
    if (shape->kind == CP_BOARD_SHAPE_CIRCLE) {
        CpBoardPoint middle = board->points[shape->first_point];
        CpBoardPoint edge = board->points[shape->first_point + 1U % shape->point_count];
        Point at = {(double)middle.x, (double)middle.y};
        double reach = hypot((double)edge.x - at.x, (double)edge.y - at.y);
        look_around(compare, at, reach + radius);
        look_around(compare, at, reach - radius);
        return;
    }
    lines.first = 0U;
    lines.count = (uint32_t)CP_FAB_LINES_PART;
    while (lines.count == (uint32_t)CP_FAB_LINES_PART && compare->fit == CP_FAB_FIT_SAME
           && cp_gerber_step(&compare->work->grid, compare->steps)) {
        (void)cp_fab_shape_lines(board, shape, zero, &lines);
        for (uint32_t i = 0U; i < lines.count; ++i) {
            look_along(compare, lines.from[i], lines.to[i], radius, parts_of(compare, lines.count));
        }
        lines.first += lines.count;
    }
}

static Point board_point(const CpFabWork *work, CpGerberPoint point)
{
    Point result = {(double)point.x + (double)work->origin.x, (double)work->origin.y - (double)point.y};
    return result;
}

/* The edges of one shape of the image. */
static void look_shape(Compare *compare, const CpGerberShape *shape)
{
    const CpFabWork *work = compare->work;
    const CpGerberPoint *points = &work->store.points[shape->first];
    double radius = (double)shape->radius;
    for (uint32_t i = 0U; i < shape->count && compare->fit == CP_FAB_FIT_SAME; ++i) {
        Point a = board_point(work, points[i]);
        Point b = board_point(work, points[(i + 1U) % shape->count]);
        if (shape->area || i + 1U < shape->count) {
            look_along(compare, a, b, radius, parts_of(compare, shape->count));
        }
        if (!is_dense(compare, shape->count)) {
            look_around(compare, a, radius);
        }
    }
}

static void look_object(Compare *compare, uint32_t index)
{
    const CpGerberStore *store = &compare->work->store;
    const CpGerberObject *object = &store->objects[index];
    for (uint32_t s = 0U; s < object->shapes; ++s) {
        look_shape(compare, &store->shapes[object->shape + s]);
    }
}

static bool has_curve(const CpBoardIndex *board, const CpBoardCopper *copper)
{
    bool curve = false;
    for (uint32_t i = 0U; i < copper->primitive_count; ++i) {
        curve = (bool)(curve || board->shapes[copper->first_primitive + i].kind == CP_BOARD_SHAPE_CURVE);
    }
    return curve;
}

static CpFabFit fit_with(Compare *compare, double step)
{
    const CpFabWork *work = compare->work;
    const CpBoardCopper *copper = compare->copper;
    compare->step = step;
    compare->away = step + (double)LOOK_NM;
    compare->fit = CP_FAB_FIT_SAME;
    /* The middle is a fast test for an image at another place. */
    look(compare, board_point(work, cp_fab_to_gerber(work->origin, copper->center)));
    look_body(compare);
    for (uint32_t i = 0U; i < copper->primitive_count && compare->fit == CP_FAB_FIT_SAME; ++i) {
        look_primitive(compare, &work->board.shapes[copper->first_primitive + i]);
    }
    for (size_t i = 0U; i < compare->image.count && compare->fit == CP_FAB_FIT_SAME; ++i) {
        look_object(compare, compare->image.objects[i]);
    }
    return compare->fit;
}

CpFabFit cp_fab_fit(CpFabWork *work, const CpFabExpected *expected, const CpFabImage *image)
{
    Compare compare;
    const CpBoardCopper *copper = expected->copper;
    const double step = (double)CP_FAB_SHAPE_NM;
    compare.work = work;
    compare.copper = copper;
    compare.image = *image;
    make_body(&compare, expected->margin);
    place_body(&compare.body, copper->center, expected->angle);
    compare.steps = (uint64_t)compare.body.count + cp_fab_custom_steps(&work->board, copper);
    keep_shapes(&compare);
    /* KiCad draws a curve with straight lines and each of them with round ends. It also
     * moves the edge of a free shape after it made straight lines of its round parts.
     * Such a shape has two errors. */
    bool curve = has_curve(&work->board, copper);
    bool moved_edge = (bool)(copper->outline == CP_BOARD_OUTLINE_CUSTOM && fabs(compare.grow) > 0.0);
    CpFabFit fit = fit_with(&compare, curve || moved_edge ? 2.0 * step : step);
    /* The lines for a very narrow curve can be farther from it. */
    if (fit == CP_FAB_FIT_OTHER && curve && fit_with(&compare, 4.0 * step) == CP_FAB_FIT_SAME) {
        return CP_FAB_FIT_UNKNOWN;
    }
    return fit;
}
