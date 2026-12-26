#include "fab.h"
#include "text.h"
#include <math.h>

/* The outline of the board and the lines of its file. Each of them becomes straight sides.
 * The two are the same when each side is covered by the sides of the other one, from its
 * start to its end. */

enum {
    /* KiCad calculates the points of an arc again. */
    OUTLINE_STEP_NM = 1500,
    /* The most sides of one arc. */
    ARC_SIDES = 4096,
    /* The sides that are tried first, on both sides of the last one that was found. */
    NEAR_SIDES = 3
};

/* The straight sides of an arc are at most this far from it, if there are not too many. */
static const double arc_bend = 250.0;
static const double pi = 3.14159265358979323846;
/* Two parts of a side with a gap that is not larger than this touch. */
static const double touch = 1.0;

/* The most comparisons of two sides. It is a few seconds. */
#define MAX_WORK 500000000ULL

typedef CpFabLocal Point;
typedef CpFabOutlineSide Side;

/* The two sets of sides. */
typedef enum {
    IN_FILE = 0,
    ON_BOARD
} Set;

/* A side that the other set must cover. The parts from its start to front, and from back to
 * its end, have a cover. */
typedef struct {
    Side side;
    Set set;
    int32_t width;
    double length;
    double front;
    double back;
    /* The last side of the other set that covered a part. */
    size_t element;
    uint32_t index;
} Cover;

static Point board_point(const CpFabWork *work, const CpBoardShape *shape, uint32_t index)
{
    CpBoardPoint at = work->board.points[shape->first_point + index % shape->point_count];
    Point point = {(double)at.x - (double)work->origin.x, (double)work->origin.y - (double)at.y};
    return point;
}

static double distance(Point left, Point right)
{
    return hypot(right.x - left.x, right.y - left.y);
}

static void add_side(CpFabWork *work, Point a, Point b, double bend)
{
    CpFabOutline *outline = &work->board_outline;
    if (outline->side_count >= (size_t)CP_FAB_OUTLINE_SIDES) {
        outline->full = true;
        return;
    }
    const Side side = {a, b, bend};
    outline->sides[outline->side_count] = side;
    outline->side_count++;
}

/* A part of a circle, from a direction. */
typedef struct {
    Point middle;
    double radius;
    double from;
    double sweep;
} Arc;

static Point arc_point(const Arc *arc, double part)
{
    double angle = arc->from + arc->sweep * part;
    Point point = {arc->middle.x + arc->radius * cos(angle), arc->middle.y + arc->radius * sin(angle)};
    return point;
}

static void add_arc(CpFabWork *work, const Arc *arc)
{
    double step = arc->radius > arc_bend ? 2.0 * acos(1.0 - arc_bend / arc->radius) : pi / 4.0;
    int count = (int)fmin(fmax(ceil(fabs(arc->sweep) / step), 1.0), (double)ARC_SIDES);
    double bend = arc->radius * (1.0 - cos(arc->sweep / (2.0 * (double)count)));
    Point last = arc_point(arc, 0.0);
    for (int i = 1; i <= count; ++i) {
        Point next = arc_point(arc, (double)i / (double)count);
        add_side(work, last, next, bend);
        last = next;
    }
}

/* The arc through three points. An arc that ends at its start is a circle. */
static void add_points(CpFabWork *work, Point start, Point mid, Point end) // NOLINT(bugprone-easily-swappable-parameters)
{
    double bx = mid.x - start.x;
    double by = mid.y - start.y;
    double cx = end.x - start.x;
    double cy = end.y - start.y;
    double turn = 2.0 * (bx * cy - by * cx);
    bool circle = (bool)(!(fabs(cx) > 0.0) && !(fabs(cy) > 0.0));
    if (!circle && fabs(turn) < 1.0) {
        add_side(work, start, end, 0.0);
        return;
    }
    Arc arc = {{start.x + bx / 2.0, start.y + by / 2.0}, 0.0, 0.0, 2.0 * pi};
    if (!circle) {
        double b2 = bx * bx + by * by;
        double c2 = cx * cx + cy * cy;
        arc.middle.x = start.x + (cy * b2 - by * c2) / turn;
        arc.middle.y = start.y + (bx * c2 - cx * b2) / turn;
        double to_x = start.x - arc.middle.x;
        double to_y = start.y - arc.middle.y;
        double end_x = end.x - arc.middle.x;
        double end_y = end.y - arc.middle.y;
        arc.sweep = atan2(to_x * end_y - to_y * end_x, to_x * end_x + to_y * end_y);
        arc.sweep += turn > 0.0 && arc.sweep < 0.0 ? 2.0 * pi : 0.0;
        arc.sweep -= turn < 0.0 && arc.sweep > 0.0 ? 2.0 * pi : 0.0;
    }
    /* KiCad writes the middle relative to the start as a whole number with 32 bits. */
    if (fabs(arc.middle.x - start.x) > 2147483646.0 || fabs(arc.middle.y - start.y) > 2147483646.0) {
        work->board_outline.far_arc = true;
    }
    arc.radius = distance(arc.middle, start);
    arc.from = atan2(start.y - arc.middle.y, start.x - arc.middle.x);
    add_arc(work, &arc);
}

/* The sides of a polygon. An arc of it uses three of its points. */
static void add_polygon(CpFabWork *work, const CpBoardShape *shape)
{
    const CpBoardIndex *board = &work->board;
    uint32_t arc = 0U;
    uint32_t i = 0U;
    while (i < shape->point_count) {
        Point a = board_point(work, shape, i);
        Point b = board_point(work, shape, i + 1U);
        if (arc < shape->arc_count && board->arcs[shape->first_arc + arc] == i) {
            add_points(work, a, b, board_point(work, shape, i + 2U));
            arc++;
            i += 2U;
            continue;
        }
        if (distance(a, b) > 0.0) {
            add_side(work, a, b, 0.0);
        }
        i++;
    }
}

static Point point_at(Point a, Point b, double distance_to)
{
    double part = distance_to / distance(a, b);
    Point point = {a.x + part * (b.x - a.x), a.y + part * (b.y - a.y)};
    return point;
}

/* A rectangle with round corners. The middle of each corner arc is at 1 - 1 / sqrt(2)
 * of the radius from both sides. */
static void add_round_rect(CpFabWork *work, const CpBoardShape *shape)
{
    double radius = (double)shape->corner_radius;
    double cut = radius * (1.0 - sqrt(0.5));
    for (uint32_t i = 0U; i < 4U; ++i) {
        Point before = board_point(work, shape, i + 3U);
        Point corner = board_point(work, shape, i);
        Point after = board_point(work, shape, i + 1U);
        if (!(distance(before, corner) > 0.0) || !(distance(after, corner) > 0.0)) {
            continue;
        }
        Point side = point_at(corner, before, cut);
        Point other = point_at(corner, after, cut);
        const Point mid = {side.x + other.x - corner.x, side.y + other.y - corner.y};
        Point end = point_at(corner, after, radius);
        Point next = point_at(after, corner, radius);
        add_points(work, point_at(corner, before, radius), mid, end);
        if (distance(end, next) > 0.0) {
            add_side(work, end, next, 0.0);
        }
    }
}

/* KiCad draws a curve with straight lines. */
static void add_bend(CpFabWork *work, const CpBoardShape *shape)
{
    const Point zero = {0.0, 0.0};
    CpFabLines lines;
    lines.first = 0U;
    lines.count = 1U;
    while (lines.count > 0U && !work->board_outline.full) {
        (void)cp_fab_shape_lines(&work->board, shape, zero, &lines);
        for (uint32_t i = 0U; i < lines.count; ++i) {
            Point a = {lines.from[i].x - (double)work->origin.x, (double)work->origin.y - lines.from[i].y};
            Point b = {lines.to[i].x - (double)work->origin.x, (double)work->origin.y - lines.to[i].y};
            add_side(work, a, b, lines.bend[i]);
        }
        lines.first += lines.count;
    }
}

static void add_sides(CpFabWork *work, const CpBoardShape *shape)
{
    if (shape->point_count < 2U) {
        return;
    }
    Point first = board_point(work, shape, 0U);
    Point second = board_point(work, shape, 1U);
    if (shape->kind == CP_BOARD_SHAPE_LINE) {
        add_side(work, first, second, 0.0);
    } else if (shape->kind == CP_BOARD_SHAPE_ARC) {
        add_points(work, first, second, board_point(work, shape, 2U));
    } else if (shape->kind == CP_BOARD_SHAPE_CIRCLE) {
        const Arc arc = {first, distance(first, second), 0.0, 2.0 * pi};
        add_arc(work, &arc);
    } else if (shape->kind == CP_BOARD_SHAPE_CURVE) {
        add_bend(work, shape);
    } else if (shape->kind == CP_BOARD_SHAPE_RECT && shape->corner_radius > 0) {
        add_round_rect(work, shape);
    } else {
        add_polygon(work, shape);
    }
}

/* Add a shape with its sides and the box around them. */
static void add_shape(CpFabWork *work, const CpBoardShape *shape)
{
    CpFabOutline *outline = &work->board_outline;
    if (outline->shape_count >= (size_t)CP_FAB_MAX_OUTLINE) {
        outline->full = true;
        return;
    }
    CpFabOutlineShape *added = &outline->shapes[outline->shape_count];
    added->first = (uint32_t)outline->side_count;
    added->width = shape->width;
    added->bend = 0.0;
    added->low = (Point){INFINITY, INFINITY};
    added->high = (Point){-INFINITY, -INFINITY};
    add_sides(work, shape);
    outline->far_arc = (bool)(outline->far_arc || cp_fab_far_arc(&work->board, shape));
    added->count = (uint32_t)outline->side_count - added->first;
    outline->shape_count++;
    for (uint32_t i = 0U; i < added->count; ++i) {
        const Side *side = &outline->sides[added->first + i];
        added->bend = fmax(added->bend, side->bend);
        added->low.x = fmin(added->low.x, fmin(side->a.x, side->b.x));
        added->low.y = fmin(added->low.y, fmin(side->a.y, side->b.y));
        added->high.x = fmax(added->high.x, fmax(side->a.x, side->b.x));
        added->high.y = fmax(added->high.y, fmax(side->a.y, side->b.y));
    }
}

static Point file_point(const CpFabWork *work, const CpGerberShape *shape, uint32_t index)
{
    CpGerberPoint at = work->store.points[shape->first + index];
    Point point = {(double)at.x, (double)at.y};
    return point;
}

/* A side of an object in the file. The points of an arc have equal distances, so three of
 * them show how far the arc is from its sides. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static Side file_side(const CpFabWork *work, size_t object, uint32_t index)
{
    const CpGerberShape *shape = &work->store.shapes[work->store.objects[object].shape];
    uint32_t last = shape->count - 1U;
    Side side = {file_point(work, shape, index), file_point(work, shape, index < last ? index + 1U : last),
                 0.0};
    if (work->store.objects[object].kind == CP_GERBER_ARC) {
        uint32_t middle = index > 0U ? index : 1U;
        side.bend = (double)CP_GERBER_ARC_ERROR_NM;
        if (middle < last) {
            Point a = file_point(work, shape, middle - 1U);
            Point b = file_point(work, shape, middle);
            Point c = file_point(work, shape, middle + 1U);
            side.bend = fmax(side.bend, hypot(a.x - 2.0 * b.x + c.x, a.y - 2.0 * b.y + c.y) / 8.0);
        }
    }
    return side;
}

/* The number of the sides of an object, or of a shape. */
static uint32_t sides_of(const CpFabWork *work, Set set, size_t element) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (set == ON_BOARD) {
        return work->board_outline.shapes[element].count;
    }
    const CpGerberObject *object = &work->store.objects[element];
    uint32_t points = object->shapes == 0U ? 0U : work->store.shapes[object->shape].count;
    return points > 1U ? points - 1U : points;
}

static Side side_at(const CpFabWork *work, Set set, size_t element, uint32_t index)
{
    return set == ON_BOARD
        ? work->board_outline.sides[work->board_outline.shapes[element].first + index]
        : file_side(work, element, index);
}

/* The element has the width of the side, and its box is near the side. */
static bool is_near(const CpFabWork *work, const Cover *cover, size_t element)
{
    Point low = {fmin(cover->side.a.x, cover->side.b.x), fmin(cover->side.a.y, cover->side.b.y)};
    Point high = {fmax(cover->side.a.x, cover->side.b.x), fmax(cover->side.a.y, cover->side.b.y)};
    double step = (double)OUTLINE_STEP_NM + cover->side.bend;
    if (cover->set == ON_BOARD) {
        const CpFabOutlineShape *shape = &work->board_outline.shapes[element];
        step += shape->bend;
        return (bool)(shape->width == cover->width && shape->low.x <= high.x + step
                      && shape->high.x >= low.x - step && shape->low.y <= high.y + step
                      && shape->high.y >= low.y - step);
    }
    const CpGerberObject *object = &work->store.objects[element];
    if (object->shapes == 0U || object->width != cover->width) {
        return false;
    }
    const CpGerberBox *box = &work->store.shapes[object->shape].box;
    /* The bend of an arc with very many points is more than its usual bend. */
    step += object->kind == CP_GERBER_ARC ? (double)OUTLINE_STEP_NM + (double)CP_GERBER_ARC_ERROR_NM : 0.0;
    return (bool)((double)box->left <= high.x + step && (double)box->right >= low.x - step
                  && (double)box->bottom <= high.y + step && (double)box->top >= low.y - step);
}

/* A part of a side, from its start. */
typedef struct {
    double low;
    double high;
} Part;

/* Keep the part where start + slope * place is from 0 to most. */
static Part clip(Part part, double start, double slope, double most) // NOLINT(bugprone-easily-swappable-parameters)
{
    const Part none = {INFINITY, -INFINITY};
    if (fabs(slope) < 1e-12) {
        return start >= 0.0 && start <= most ? part : none;
    }
    double one = -start / slope;
    double other = (most - start) / slope;
    part.low = fmax(part.low, fmin(one, other));
    part.high = fmin(part.high, fmax(one, other));
    return part.low <= part.high ? part : none;
}

/* The part of the line of a side that is in a circle. along is the place of the middle of
 * the circle, and beside is its distance from the line. */
static Part in_circle(double along, double beside, double radius) // NOLINT(bugprone-easily-swappable-parameters)
{
    Part part = {INFINITY, -INFINITY};
    if (fabs(beside) <= radius) {
        double half = sqrt(radius * radius - beside * beside);
        part.low = along - half;
        part.high = along + half;
    }
    return part;
}

/* The part of a side that is not farther than step from another side. The places near a side
 * have no gap, so this is one part. */
static Part covered_part(const Cover *cover, const Side *other, double step)
{
    double x = (cover->side.b.x - cover->side.a.x) / cover->length;
    double y = (cover->side.b.y - cover->side.a.y) / cover->length;
    double ax = other->a.x - cover->side.a.x;
    double ay = other->a.y - cover->side.a.y;
    double bx = other->b.x - cover->side.a.x;
    double by = other->b.y - cover->side.a.y;
    double length = hypot(bx - ax, by - ay);
    Part first = in_circle(ax * x + ay * y, ax * y - ay * x, step);
    Part last = in_circle(bx * x + by * y, bx * y - by * x, step);
    Part part = {fmin(first.low, last.low), fmax(first.high, last.high)};
    if (length > 0.0) {
        double way_x = (bx - ax) / length;
        double way_y = (by - ay) / length;
        const Part all = {-INFINITY, INFINITY};
        Part band = clip(all, -(ax * way_x + ay * way_y), x * way_x + y * way_y, length);
        band = clip(band, step + ax * way_y - ay * way_x, y * way_x - x * way_y, 2.0 * step);
        part.low = fmin(part.low, band.low);
        part.high = fmax(part.high, band.high);
    }
    return part;
}

static double point_gap(Point at, const Side *side)
{
    double x = side->b.x - side->a.x;
    double y = side->b.y - side->a.y;
    double square = x * x + y * y;
    double part = square > 0.0 ? ((at.x - side->a.x) * x + (at.y - side->a.y) * y) / square : 0.0;
    part = fmin(fmax(part, 0.0), 1.0);
    return hypot(at.x - side->a.x - part * x, at.y - side->a.y - part * y);
}

static bool is_covered(const Cover *cover)
{
    return (bool)(cover->front >= cover->back - touch);
}

/* Use one side of the other set. Return true when it covers a new part. */
static bool use_side(CpFabWork *work, Cover *cover, size_t element, uint32_t index)
{
    const Side other = side_at(work, cover->set, element, index);
    double step = (double)OUTLINE_STEP_NM + cover->side.bend + other.bend;
    double front = cover->front;
    double back = cover->back;
    work->outline_work++;
    if (fmin(other.a.x, other.b.x) - step > fmax(cover->side.a.x, cover->side.b.x)
        || fmax(other.a.x, other.b.x) + step < fmin(cover->side.a.x, cover->side.b.x)
        || fmin(other.a.y, other.b.y) - step > fmax(cover->side.a.y, cover->side.b.y)
        || fmax(other.a.y, other.b.y) + step < fmin(cover->side.a.y, cover->side.b.y)) {
        return false;
    }
    if (!(cover->length > 0.0)) {
        cover->front = point_gap(cover->side.a, &other) <= step ? 0.0 : cover->front;
    } else {
        const Part part = covered_part(cover, &other, step);
        cover->front = part.low <= front + touch ? fmax(front, part.high) : front;
        cover->back = part.high >= back - touch ? fmin(back, part.low) : back;
    }
    bool used = (bool)(cover->front > front || cover->back < back);
    if (used) {
        cover->element = element;
        cover->index = index;
    }
    return used;
}

/* The next side of a line is mostly near the last one that was found. */
static void use_near(CpFabWork *work, Cover *cover)
{
    size_t element = cover->element;
    size_t count = cover->set == ON_BOARD ? work->board_outline.shape_count : work->outline.end;
    if (element >= count || !is_near(work, cover, element)) {
        return;
    }
    uint32_t sides = sides_of(work, cover->set, element);
    uint32_t first = cover->index > (uint32_t)NEAR_SIDES ? cover->index - (uint32_t)NEAR_SIDES : 0U;
    uint32_t end = cover->index + (uint32_t)NEAR_SIDES + 1U;
    for (uint32_t i = first; i < end && i < sides && !is_covered(cover); ++i) {
        (void)use_side(work, cover, element, i);
    }
}

/* Use all sides of the other set one time. */
static bool use_all(CpFabWork *work, Cover *cover)
{
    size_t first = cover->set == ON_BOARD ? 0U : work->outline.first;
    size_t end = cover->set == ON_BOARD ? work->board_outline.shape_count : work->outline.end;
    bool used = false;
    for (size_t i = first; i < end && !is_covered(cover) && work->outline_work <= MAX_WORK; ++i) {
        work->outline_work++;
        if (!is_near(work, cover, i)) {
            continue;
        }
        uint32_t sides = sides_of(work, cover->set, i);
        for (uint32_t k = 0U; k < sides && !is_covered(cover); ++k) {
            used = (bool)(use_side(work, cover, i, k) || used);
        }
    }
    return used;
}

/* Report the first place of a side without a cover. */
static void report(CpFabWork *work, const Cover *cover)
{
    CpFabFinding finding;
    double part = cover->length > 0.0 ? fmin(fmax(cover->front, 0.0), cover->length) / cover->length : 0.0;
    double x = cover->side.a.x + part * (cover->side.b.x - cover->side.a.x);
    double y = cover->side.a.y + part * (cover->side.b.y - cover->side.a.y);
    cp_fab_finding_init(&finding, CP_FAB_OUTLINE,
                        cover->set == IN_FILE ? CP_FAB_OUTLINE_MISSING : CP_FAB_OUTLINE_EXTRA);
    cp_fab_text(finding.object, "outline");
    cp_fab_text(finding.other, work->files.files[work->outline.file].name);
    finding.has_position = true;
    finding.x = cp_fab_nm(x + (double)work->origin.x);
    finding.y = cp_fab_nm((double)work->origin.y - y);
    cp_fab_fail(&work->results, &finding);
}

/* Compare each side of an object of the file with the board, or of a shape of the board with
 * the file. set is the set that covers it. */
static void compare_sides(CpFabWork *work, Set set, size_t element, int32_t width) // NOLINT(bugprone-easily-swappable-parameters)
{
    const Set own = set == ON_BOARD ? IN_FILE : ON_BOARD;
    uint32_t sides = sides_of(work, own, element);
    Cover cover;
    cover.set = set;
    cover.width = width;
    cover.element = SIZE_MAX;
    cover.index = 0U;
    for (uint32_t i = 0U; i < sides; ++i) {
        cover.side = side_at(work, own, element, i);
        cover.length = distance(cover.side.a, cover.side.b);
        cover.front = cover.length > 0.0 ? 0.0 : -INFINITY;
        cover.back = cover.length;
        use_near(work, &cover);
        bool used = true;
        while (used && !is_covered(&cover) && work->outline_work <= MAX_WORK) {
            used = use_all(work, &cover);
        }
        if (work->outline_work > MAX_WORK) {
            return;
        }
        if (!is_covered(&cover)) {
            report(work, &cover);
            return;
        }
    }
}

/* Find the shapes of the board outline. It is false if there are too many. */
static bool find_shapes(CpFabWork *work, CpBoardLayer edge)
{
    CpFabOutline *outline = &work->board_outline;
    outline->shape_count = 0U;
    outline->side_count = 0U;
    outline->full = false;
    outline->far_arc = false;
    work->outline_work = 0U;
    for (uint32_t i = 0U; i < work->board.counts.shapes && !outline->full; ++i) {
        if (work->board.shapes[i].layer == edge) {
            add_shape(work, &work->board.shapes[i]);
        }
    }
    return (bool)!outline->full;
}

void cp_fab_check_board_outline(CpFabWork *work)
{
    CpBoardLayer edge = cp_board_layer_find(&work->board, "Edge.Cuts");
    if (!work->outline.complete) {
        cp_fab_block_layer(work, CP_FAB_OUTLINE, &work->outline, "outline");
        return;
    }
    if (edge == CP_BOARD_NO_LAYER) {
        cp_fab_block(&work->results, CP_FAB_OUTLINE, CP_FAB_BLOCKED_BY_FILE, "outline");
        return;
    }
    if (!find_shapes(work, edge)) {
        cp_fab_block(&work->results, CP_FAB_OUTLINE, CP_FAB_LIMIT_REACHED, "outline");
        return;
    }
    if (work->board_outline.far_arc) {
        cp_fab_block(&work->results, CP_FAB_OUTLINE, CP_FAB_ARC_RADIUS, "outline");
        return;
    }
    cp_fab_count(work, CP_FAB_OUTLINE,
                 work->board_outline.shape_count + (work->outline.end - work->outline.first));
    for (size_t i = 0U; i < work->board_outline.shape_count; ++i) {
        compare_sides(work, IN_FILE, i, work->board_outline.shapes[i].width);
    }
    for (size_t i = work->outline.first; i < work->outline.end; ++i) {
        compare_sides(work, ON_BOARD, i, work->store.objects[i].width);
    }
    if (work->outline_work > MAX_WORK) {
        cp_fab_block(&work->results, CP_FAB_OUTLINE, CP_FAB_LIMIT_REACHED, "outline");
    }
}
