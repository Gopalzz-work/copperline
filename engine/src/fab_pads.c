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
    FAST_STEPS = 8192,
    /* The shapes of a custom pad with kept lines. */
    KEPT_SHAPES = 32,
    /* The smallest cells of a circle in a custom pad, and the cells that wait. */
    CELL_NM = 3000,
    CELLS = 64,
    /* The place directly behind an edge, and the looks for another shape there. */
    SEAM_NM = 20,
    SEAM_LOOKS = 4,
    /* The coordinates of two shapes of a turned pad are rounded, so shapes that touch can
     * have a slit of this size. */
    ROUND_NM = 3,
    /* The tolerances at a sharp turn of a curve. KiCad 10.0.9 cut off 0.027 mm there. */
    SHARP_STEPS = 8,
    /* The time of one kept line, in steps of a search. */
    KEPT_STEPS = 4,
    /* The edge of two round shapes that cross with a small angle moves by not more than
     * this. */
    CROSSING_NM = 24000,
    /* The most points of a pad with a simple form. */
    FORM_POINTS = 8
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
    /* The round shapes are smaller by this, or 0. */
    double slack;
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

/* KiCad draws the round parts of a shape with straight lines. */
static bool is_round(const CpBoardShape *shape)
{
    /* Without a width, an arc and a curve have no copper. */
    return (bool)(shape->width > 0 || shape->corner_radius > 0 || shape->arc_count > 0U
                  || shape->kind == CP_BOARD_SHAPE_CIRCLE);
}

/* The distance from the copper of the pad. Inside a custom pad it can be too near to 0,
 * because a point can be on the edge of one shape and inside another. */
static double pad_gap(const Compare *compare, Point at)
{
    const CpBoardCopper *copper = compare->copper;
    const CpBoardIndex *board = &compare->work->board;
    double gap = body_gap(&compare->body, at) + (compare->body.radius > 0.0 ? compare->slack : 0.0);
    for (uint32_t i = 0U; i < copper->primitive_count; ++i) {
        const CpBoardShape *shape = &board->shapes[copper->first_primitive + i];
        bool kept = (bool)(i < (uint32_t)KEPT_SHAPES && compare->kept[i].count > 0U);
        double slack = is_round(shape) ? compare->slack : 0.0;
        gap = kept ? kept_gap(compare->work, &compare->kept[i], shape, at, gap - slack) + slack
            : least(gap, cp_fab_primitive_gap(board, shape, at) + slack);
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

/* If a circle is completely in the union of the shapes of a custom pad. */
typedef enum {
    DEPTH_NO = 0,
    DEPTH_YES,
    /* Two shapes are so near that they can touch or not. */
    DEPTH_UNKNOWN
} Depth;

typedef struct {
    Point middle;
    double half;
} Cell;

/* One look at the pad with its steps. After the last step, each point is outside. */
static double counted_gap(Compare *compare, Point at)
{
    return cp_gerber_step(&compare->work->grid, compare->look_steps) ? pad_gap(compare, at)
        : (double)CP_GERBER_MAX_NM;
}

/* The direction to the nearest edge from a point inside a shape. */
static Point edge_way(Compare *compare, Point at, double gap)
{
    Point right = {at.x + 1.0, at.y};
    Point below = {at.x, at.y + 1.0};
    Point way = {counted_gap(compare, right) - gap, counted_gap(compare, below) - gap};
    double length = hypot(way.x, way.y);
    way.x = length > 0.0 ? way.x / length : 1.0;
    way.y = length > 0.0 ? way.y / length : 0.0;
    return way;
}

/* A point is inside a shape, and the edge of this shape is near. Look directly behind
 * the edge: if another shape begins there, the edge is only a seam. The result has the
 * place that is outside. */
static Depth behind_edge(Compare *compare, Point *at, double gap)
{
    for (int i = 0; i < (int)SEAM_LOOKS && gap <= (double)ROUND_NM; ++i) {
        *at = moved(*at, edge_way(compare, *at, gap), (double)SEAM_NM - gap);
        gap = counted_gap(compare, *at);
        if (gap <= 0.01 - (double)SEAM_NM) {
            return DEPTH_YES;
        }
        if (gap <= (double)ROUND_NM - (double)SEAM_NM) {
            return DEPTH_UNKNOWN;
        }
    }
    return gap > (double)ROUND_NM ? DEPTH_NO : DEPTH_UNKNOWN;
}

/* What the part of the circle in one cell says. YES means that the cell needs no parts. */
static Depth look_cell(Compare *compare, const Cell *cell, Point at, double radius, bool *parts)
{
    double beside = fmax(fabs(cell->middle.x - at.x) - cell->half, 0.0);
    double above = fmax(fabs(cell->middle.y - at.y) - cell->half, 0.0);
    *parts = false;
    if (hypot(beside, above) >= radius) {
        return DEPTH_YES;
    }
    double gap = counted_gap(compare, cell->middle);
    bool in_circle = (bool)(hypot(cell->middle.x - at.x, cell->middle.y - at.y) < radius);
    if (gap <= -cell->half * sqrt(2.0) || (gap > (double)ROUND_NM && in_circle)) {
        return gap > 0.0 ? DEPTH_NO : DEPTH_YES;
    }
    if (cell->half > (double)CELL_NM) {
        *parts = true;
        return DEPTH_YES;
    }
    Point place = cell->middle;
    Depth depth = gap > (double)ROUND_NM ? DEPTH_YES : behind_edge(compare, &place, gap);
    return hypot(place.x - at.x, place.y - at.y) < radius ? depth : DEPTH_YES;
}

/* The distance to the nearest edge of one shape is too small at a seam between two
 * shapes. So divide the circle into cells until each cell is in one shape or very small. */
static Depth depth_of(Compare *compare, Point at, double radius)
{
    Cell cells[CELLS];
    size_t count = 1U;
    double gap = counted_gap(compare, at);
    if (gap > (double)ROUND_NM) {
        return DEPTH_NO;
    }
    /* Most circles without the depth end behind the nearest edge. */
    if (counted_gap(compare, moved(at, edge_way(compare, at, gap), radius * 0.999)) > (double)ROUND_NM) {
        return DEPTH_NO;
    }
    Depth result = DEPTH_YES;
    cells[0] = (Cell){at, radius};
    while (count > 0U) {
        bool parts = false;
        const Cell cell = cells[count - 1U];
        count--;
        Depth depth = look_cell(compare, &cell, at, radius, &parts);
        if (depth == DEPTH_NO) {
            return DEPTH_NO;
        }
        result = depth == DEPTH_UNKNOWN ? depth : result;
        if (parts && count + 4U > (size_t)CELLS) {
            return DEPTH_UNKNOWN;
        }
        double half = cell.half / 2.0;
        for (int i = 0; i < 4 && parts; ++i) {
            cells[count].middle.x = cell.middle.x + (i % 2 == 0 ? -half : half);
            cells[count].middle.y = cell.middle.y + (i < 2 ? -half : half);
            cells[count].half = half;
            count++;
        }
    }
    return result;
}

/* If a point is in the shape that the margin made larger or smaller, at least this far
 * from its edge. gap is the distance from the copper of the pad. */
static Depth in_shape(Compare *compare, Point at, double gap, double depth) // NOLINT(bugprone-easily-swappable-parameters)
{
    double radius = depth - compare->grow;
    if (gap <= -radius) {
        return DEPTH_YES;
    }
    return compare->copper->primitive_count > 0U && radius > 0.0 && gap <= (double)ROUND_NM
        ? depth_of(compare, at, radius) : DEPTH_NO;
}

/* If the image must have this point. The round shapes of KiCad are a little smaller, so
 * two of them that only just overlap can have a slit. Then nothing says if the image is
 * correct. Near the end of such an overlap the edge moves by more than the tolerance, so
 * only a point that is deeper by one tolerance counts there. */
static Depth must_have(Compare *compare, Point at, double gap, bool far)
{
    double depth = far ? 0.0 : compare->step;
    if (gap <= compare->grow - depth) {
        return DEPTH_YES;
    }
    compare->slack = compare->step;
    Depth sure = in_shape(compare, at, gap, depth);
    compare->slack = 0.0;
    if (sure == DEPTH_YES || !far) {
        return sure == DEPTH_YES ? DEPTH_YES : DEPTH_NO;
    }
    return in_shape(compare, at, gap, compare->step) == DEPTH_NO ? DEPTH_NO : DEPTH_UNKNOWN;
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
    double gap = pad_gap(compare, at);
    double image = image_gap(compare, at);
    Depth missing = DEPTH_NO;
    if (image > 0.0) {
        missing = must_have(compare, at, gap, (bool)(image > step));
    }
    /* KiCad flashes an aperture without a size when nothing of a pad is left. */
    bool extra = (bool)(image < 0.0 && in_shape(compare, at, gap, -step) == DEPTH_NO);
    if (compare->work->grid.incomplete || missing == DEPTH_UNKNOWN) {
        compare->fit = CP_FAB_FIT_UNKNOWN;
    } else if (missing == DEPTH_YES || extra) {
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

/* One of the curves turns by more than 60 degrees at one point. */
static bool has_sharp_turn(const CpBoardIndex *board, const CpBoardCopper *copper)
{
    const Point zero = {0.0, 0.0};
    bool sharp = false;
    for (uint32_t i = 0U; i < copper->primitive_count; ++i) {
        const CpBoardShape *shape = &board->shapes[copper->first_primitive + i];
        CpFabLines lines;
        lines.first = 0U;
        lines.count = 0U;
        if (shape->kind == CP_BOARD_SHAPE_CURVE) {
            (void)cp_fab_shape_lines(board, shape, zero, &lines);
        }
        for (uint32_t k = 1U; k < lines.count; ++k) {
            Point a = {lines.to[k - 1U].x - lines.from[k - 1U].x, lines.to[k - 1U].y - lines.from[k - 1U].y};
            Point b = {lines.to[k].x - lines.from[k].x, lines.to[k].y - lines.from[k].y};
            sharp = (bool)(sharp || a.x * b.x + a.y * b.y < 0.5 * hypot(a.x, a.y) * hypot(b.x, b.y));
        }
    }
    return sharp;
}

/* KiCad draws an arc of one of the polygons in another way. */
static bool has_far_arc(const CpBoardIndex *board, const CpBoardCopper *copper)
{
    bool found = false;
    for (uint32_t i = 0U; i < copper->primitive_count; ++i) {
        found = (bool)(found || cp_fab_far_arc(board, &board->shapes[copper->first_primitive + i]));
    }
    return found;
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

/* Add an outline to the exact comparison: a contour with a radius, or a thick line. */
static void sweep_points(Compare *compare, CpFabSet set, const Body *body, double radius)
{
    CpFabSweep *sweep = &compare->work->sweep;
    size_t count = body->count;
    if (count == 1U) {
        cp_fab_sweep_ring(sweep, set, body->points[0], radius, 0.0);
        return;
    }
    if (count > 2U) {
        cp_fab_sweep_outline(sweep, set, true, 0.0);
        for (size_t i = 0U; i < count; ++i) {
            cp_fab_sweep_side(sweep, body->points[i], body->points[(i + 1U) % count]);
        }
        cp_fab_sweep_end(sweep);
    }
    if (radius > 0.0 && count > 0U) {
        cp_fab_sweep_outline(sweep, set, false, radius);
        for (size_t i = 0U; i < (count > 2U ? count : 1U); ++i) {
            cp_fab_sweep_side(sweep, body->points[i], body->points[(i + 1U) % count]);
        }
        cp_fab_sweep_end(sweep);
    }
}

/* The contour of an area, or the points of a thick line, of the image. */
static void sweep_image_sides(Compare *compare, const CpGerberShape *shape, bool filled)
{
    const CpFabWork *work = compare->work;
    CpFabSweep *sweep = &compare->work->sweep;
    const CpGerberPoint *points = &work->store.points[shape->first];
    uint32_t sides = shape->area ? shape->count : shape->count - 1U;
    cp_fab_sweep_outline(sweep, CP_FAB_SET_IMAGE, filled, (double)shape->radius);
    for (uint32_t i = 0U; i < sides; ++i) {
        cp_fab_sweep_side(sweep, board_point(work, points[i]),
                          board_point(work, points[(i + 1U) % shape->count]));
    }
    cp_fab_sweep_end(sweep);
}

static void sweep_image_shape(Compare *compare, const CpGerberShape *shape)
{
    CpFabWork *work = compare->work;
    if (shape->count == 1U) {
        cp_fab_sweep_ring(&work->sweep, CP_FAB_SET_IMAGE, board_point(work, work->store.points[shape->first]),
                          (double)shape->radius, 0.0);
        return;
    }
    if (shape->area) {
        sweep_image_sides(compare, shape, true);
    }
    if (shape->radius > 0) {
        sweep_image_sides(compare, shape, false);
    }
}

static void sweep_image(Compare *compare)
{
    const CpGerberStore *store = &compare->work->store;
    for (size_t i = 0U; i < compare->image.count; ++i) {
        const CpGerberObject *object = &store->objects[compare->image.objects[i]];
        for (uint32_t s = 0U; s < object->shapes; ++s) {
            sweep_image_shape(compare, &store->shapes[object->shape + s]);
        }
    }
}

static void sweep_lines(Compare *compare, const CpBoardShape *shape, bool filled, double radius)
{
    CpFabSweep *sweep = &compare->work->sweep;
    Point zero = {0.0, 0.0};
    CpFabLines lines;
    lines.first = 0U;
    lines.count = (uint32_t)CP_FAB_LINES_PART;
    cp_fab_sweep_outline(sweep, CP_FAB_SET_BOARD, filled, radius);
    while (lines.count == (uint32_t)CP_FAB_LINES_PART
           && cp_gerber_step(&compare->work->grid, compare->steps)) {
        (void)cp_fab_shape_lines(&compare->work->board, shape, zero, &lines);
        for (uint32_t i = 0U; i < lines.count; ++i) {
            cp_fab_sweep_side(sweep, lines.from[i], lines.to[i]);
        }
        lines.first += lines.count;
    }
    cp_fab_sweep_end(sweep);
}

/* One shape of a custom pad. grow is not negative. */
static void sweep_primitive(Compare *compare, const CpBoardShape *shape, double grow)
{
    const CpBoardIndex *board = &compare->work->board;
    double radius = (double)shape->width / 2.0 + grow - compare->slack;
    bool filled = (bool)(shape->fill != CP_BOARD_FILL_NONE);
    if (shape->point_count == 0U) {
        return;
    }
    if (shape->kind == CP_BOARD_SHAPE_CIRCLE) {
        CpBoardPoint middle = board->points[shape->first_point];
        CpBoardPoint edge = board->points[shape->first_point + 1U % shape->point_count];
        Point at = {(double)middle.x, (double)middle.y};
        double reach = hypot((double)edge.x - at.x, (double)edge.y - at.y);
        if (filled || radius > 0.0) {
            cp_fab_sweep_ring(&compare->work->sweep, CP_FAB_SET_BOARD, at, reach + radius,
                              filled ? 0.0 : reach - radius);
        }
        return;
    }
    if (filled && (shape->kind == CP_BOARD_SHAPE_POLYGON || shape->kind == CP_BOARD_SHAPE_RECT)) {
        sweep_lines(compare, shape, true, 0.0);
    }
    if (radius > 0.0) {
        sweep_lines(compare, shape, false, radius);
    }
}

/* The exact comparison of the image and the shape of the board. */
static CpFabSwept sweep_once(Compare *compare, unsigned kinds, double step)
{
    CpFabWork *work = compare->work;
    const CpBoardCopper *copper = compare->copper;
    const Point middle = {(double)copper->center.x, (double)copper->center.y};
    double grow = fmax(compare->grow, 0.0);
    CpFabSwept result = CP_FAB_SWEEP_FLAT;
    for (int way = 0; way < (int)CP_FAB_SWEEP_WAYS && result == CP_FAB_SWEEP_FLAT; ++way) {
        cp_fab_sweep_start(&work->sweep, &work->grid, middle, way);
        sweep_image(compare);
        sweep_points(compare, CP_FAB_SET_BOARD, &compare->body, compare->body.radius + grow - compare->slack);
        for (uint32_t i = 0U; i < copper->primitive_count; ++i) {
            sweep_primitive(compare, &work->board.shapes[copper->first_primitive + i], grow);
        }
        result = cp_fab_sweep_compare(&work->sweep, kinds, fmax(-compare->grow, 0.0),
                                      step + (double)LOOK_NM);
    }
    return result;
}

/* The round shapes of KiCad are a little smaller. Where two of them cross with a small
 * angle, the edge of the union moves by more than that. So a place without copper counts
 * only when it is also in the union of the smaller shapes. When KiCad moved the edge, this
 * is also correct for other copper: it counts only outside a shape with a larger margin.
 *
 * The smaller and the larger shapes can have other pieces and holes than the shape of the
 * board: a strip that is narrower than two times the tolerance is not in the smaller ones.
 * So the pieces and the holes of the image must always be those of the exact shape, and each
 * difference must be near the exact edge. */
static bool sweep_all(Compare *compare, double step, double least_step) // NOLINT(bugprone-easily-swappable-parameters)
{
    const double grow = compare->grow;
    if (sweep_once(compare, CP_FAB_SWEEP_ALL, step) == CP_FAB_SWEEP_SAME) {
        return true;
    }
    if (compare->copper->primitive_count == 0U
        || sweep_once(compare, CP_FAB_SWEEP_ALL, (double)CROSSING_NM) != CP_FAB_SWEEP_SAME) {
        return false;
    }
    if (fabs(grow) > 0.0) {
        double larger = grow + (double)CP_FAB_SHAPE_NM;
        compare->grow = grow < 0.0 ? fmin(larger, 0.0) : larger;
    }
    bool extra = (bool)(sweep_once(compare, CP_FAB_SWEEP_EXTRA, least_step) != CP_FAB_SWEEP_SAME);
    compare->grow = grow;
    if (extra) {
        return false;
    }
    compare->slack = (double)CP_FAB_SHAPE_NM;
    bool same = (bool)(sweep_once(compare, CP_FAB_SWEEP_MISSING, least_step) == CP_FAB_SWEEP_SAME);
    compare->slack = 0.0;
    return same;
}

/* The image is one shape with the same points in the same order and the same radius. A
 * place that is farther from the edge than the largest difference is then in both of them
 * or in none. */
static bool same_form(const Compare *compare)
{
    const CpFabWork *work = compare->work;
    const Body *body = &compare->body;
    double radius = body->radius + compare->grow;
    if (compare->copper->primitive_count > 0U || compare->image.count != 1U || radius < 0.0
        || (compare->grow < 0.0 && !(body->radius > 0.0)) || body->count > (size_t)FORM_POINTS) {
        return false;
    }
    const CpGerberObject *object = &work->store.objects[compare->image.objects[0]];
    const CpGerberShape *shape = &work->store.shapes[object->shape];
    if (object->shapes != 1U || shape->count != body->count) {
        return false;
    }
    const CpGerberPoint *points = &work->store.points[shape->first];
    double best = INFINITY;
    for (size_t start = 0U; start < 2U * body->count; ++start) {
        double most = 0.0;
        for (size_t i = 0U; i < body->count; ++i) {
            /* The first half has the same direction, and the second half the other one. */
            size_t at = start < body->count ? start + i : start + body->count - i;
            Point other = board_point(work, points[at % body->count]);
            most = fmax(most, hypot(other.x - body->points[i].x, other.y - body->points[i].y));
        }
        best = fmin(best, most);
    }
    return (bool)(best + fabs(radius - (double)shape->radius) <= (double)CP_FAB_SHAPE_NM);
}

CpFabFit cp_fab_fit(CpFabWork *work, const CpFabExpected *expected, const CpFabImage *image)
{
    Compare compare;
    const CpBoardCopper *copper = expected->copper;
    const double step = (double)CP_FAB_SHAPE_NM;
    compare.work = work;
    compare.slack = 0.0;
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
    double wide = curve || moved_edge ? 2.0 * step : step;
    if (same_form(&compare) || sweep_all(&compare, wide, curve ? wide : step)) {
        return CP_FAB_FIT_SAME;
    }
    /* Only the exact comparison can say that the image is correct. The tested points find
     * out if it is another one, or if nothing says it. */
    CpFabFit fit = fit_with(&compare, wide);
    /* The lines for a very narrow curve can be farther from it. */
    double most = curve && has_sharp_turn(&work->board, copper) ? (double)SHARP_STEPS : 4.0;
    if (fit == CP_FAB_FIT_OTHER && curve && fit_with(&compare, most * step) == CP_FAB_FIT_SAME) {
        return CP_FAB_FIT_UNKNOWN;
    }
    if (fit == CP_FAB_FIT_OTHER && has_far_arc(&work->board, copper)) {
        return CP_FAB_FIT_UNKNOWN;
    }
    return fit == CP_FAB_FIT_SAME ? CP_FAB_FIT_UNKNOWN : fit;
}
