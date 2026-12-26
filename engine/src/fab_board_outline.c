#include "fab.h"
#include "text.h"
#include <math.h>

enum {
    /* KiCad calculates the points of an arc again. */
    OUTLINE_STEP_NM = 1500,
    /* No curve is farther from its straight lines than this distance and this
     * part of the size of its shape. */
    BEND_STEP_NM = 8000,
    BEND_PART = 1600,
    /* The distance between two points of the comparison, and the most of them
     * on one straight line. */
    SAMPLE_NM = 100000,
    MAX_SAMPLES = 5000,
    /* The time of one line of a curve, in comparisons with a side. */
    BEND_WORK = 8
};

/* The most comparisons of a point with a side of a shape. It is a few seconds. */
#define MAX_WORK 500000000ULL

/* The two sides of the comparison. */
typedef enum {
    IN_FILE = 0,
    ON_BOARD
} Side;

/* A line with its width, and how far from it a point can be. */
typedef struct {
    CpGerberPoint a;
    CpGerberPoint b;
    int32_t step;
    int32_t width;
} Line;

static CpGerberPoint shape_point(const CpFabWork *work, const CpBoardShape *shape, uint32_t index)
{
    return cp_fab_to_gerber(work->origin,
                            work->board.points[shape->first_point + index % shape->point_count]);
}

static double distance(CpGerberPoint left, CpGerberPoint right)
{
    return hypot((double)right.x - (double)left.x, (double)right.y - (double)left.y);
}

static bool in_box(const CpGerberBox *box, CpGerberPoint at, int32_t step_nm)
{
    int64_t step = step_nm;
    return (bool)((int64_t)at.x >= box->left - step && (int64_t)at.x <= box->right + step
                  && (int64_t)at.y >= box->bottom - step && (int64_t)at.y <= box->top + step);
}

/* The middle of a line of the file with this width goes through this point. */
static bool in_file(CpFabWork *work, CpGerberPoint at, int32_t step, int32_t width) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpGerberProbe probe = {at, at, 0};
    for (size_t i = work->outline.first;
         i < work->outline.end && work->outline_work <= MAX_WORK; ++i) {
        const CpGerberObject *object = &work->store.objects[i];
        const CpGerberShape *shape = &work->store.shapes[object->shape];
        work->outline_work++;
        if (object->shapes == 0U || object->width != width || !in_box(&shape->box, at, step)) {
            continue;
        }
        work->outline_work += shape->count;
        if (cp_gerber_probe_gap(&work->grid, &probe, (uint32_t)i)
            <= (double)step - ((double)object->width / 2.0)) {
            return true;
        }
    }
    return false;
}

static bool on_line(CpGerberPoint at, const Line *line)
{
    CpGerberProbe point = {at, at, 0};
    CpGerberProbe other = {line->a, line->b, 0};
    return (bool)(cp_gerber_probe_distance(&point, &other) <= (double)line->step);
}

/* The product shows on which side of the line a point is. */
static double side_of(const Line *line, CpGerberPoint at)
{
    return ((double)line->b.x - (double)line->a.x) * ((double)at.y - (double)line->a.y)
        - ((double)line->b.y - (double)line->a.y) * ((double)at.x - (double)line->a.x);
}

/* The arc is the part of its circle on the same side as its middle point. */
static bool on_arc(const CpFabWork *work, const CpBoardShape *shape, CpGerberPoint at)
{
    CpGerberPoint start = shape_point(work, shape, 0U);
    CpGerberPoint mid = shape_point(work, shape, 1U);
    CpGerberPoint end = shape_point(work, shape, 2U);
    Line chord = {start, end, OUTLINE_STEP_NM, shape->width};
    double bx = (double)mid.x - (double)start.x;
    double by = (double)mid.y - (double)start.y;
    double cx = (double)end.x - (double)start.x;
    double cy = (double)end.y - (double)start.y;
    double turn = 2.0 * (bx * cy - by * cx);
    if (distance(at, start) <= (double)OUTLINE_STEP_NM
        || distance(at, end) <= (double)OUTLINE_STEP_NM) {
        return true;
    }
    if (fabs(turn) < 1.0) {
        return on_line(at, &chord);
    }
    double b2 = bx * bx + by * by;
    double c2 = cx * cx + cy * cy;
    double x = (cy * b2 - by * c2) / turn;
    double y = (bx * c2 - cx * b2) / turn;
    double gap = hypot((double)at.x - (double)start.x - x, (double)at.y - (double)start.y - y)
        - hypot(x, y);
    bool same = (bool)((side_of(&chord, at) > 0.0) == (side_of(&chord, mid) > 0.0));
    return (bool)(same && fabs(gap) <= (double)OUTLINE_STEP_NM);
}

/* The number of straight sides of a shape, or zero for a shape with arcs. */
static uint32_t straight_sides(const CpBoardShape *shape)
{
    if (shape->point_count < 2U) {
        return 0U;
    }
    if (shape->kind == CP_BOARD_SHAPE_LINE) {
        return 1U;
    }
    bool closed = (bool)((shape->kind == CP_BOARD_SHAPE_RECT && shape->corner_radius == 0)
                         || (shape->kind == CP_BOARD_SHAPE_POLYGON && shape->arc_count == 0U));
    return closed ? shape->point_count : 0U;
}

/* The box of a shape is a first and rough comparison with a curve. */
static int32_t bend_step(const CpBoardShape *shape)
{
    double width = (double)shape->box.max.x - (double)shape->box.min.x;
    double height = (double)shape->box.max.y - (double)shape->box.min.y;
    return cp_fab_nm((double)BEND_STEP_NM + fmax(width, height) / (double)BEND_PART);
}

static bool on_bend(const CpFabWork *work, const CpBoardShape *shape, CpGerberPoint at)
{
    CpFabLocal point = {(double)at.x + (double)work->origin.x, (double)work->origin.y - (double)at.y};
    return (bool)(shape->point_count > 0U
        && cp_fab_shape_lines(&work->board, shape, point, NULL) <= (double)OUTLINE_STEP_NM);
}

static bool on_shape(const CpFabWork *work, const CpBoardShape *shape, CpGerberPoint at)
{
    uint32_t sides = straight_sides(shape);
    if (shape->kind == CP_BOARD_SHAPE_CIRCLE && shape->point_count > 1U) {
        CpGerberPoint center = shape_point(work, shape, 0U);
        double radius = distance(center, shape_point(work, shape, 1U));
        return (bool)(fabs(distance(center, at) - radius) <= (double)OUTLINE_STEP_NM);
    }
    if (shape->kind == CP_BOARD_SHAPE_ARC && shape->point_count > 2U) {
        return on_arc(work, shape, at);
    }
    if (sides == 0U) {
        return on_bend(work, shape, at);
    }
    bool found = false;
    for (uint32_t i = 0U; i < sides && !found; ++i) {
        Line line = {shape_point(work, shape, i), shape_point(work, shape, i + 1U),
                     OUTLINE_STEP_NM, shape->width};
        found = on_line(at, &line);
    }
    return found;
}

/* The time of one look at a shape. */
static uint64_t shape_sides(const CpBoardShape *shape)
{
    uint64_t sides = shape->point_count;
    if (straight_sides(shape) == 0U) {
        sides += ((uint64_t)shape->arc_count + 1U) * (uint64_t)CP_FAB_ROUND_PARTS;
        sides *= (uint64_t)BEND_WORK;
    }
    return sides;
}

static bool on_board(CpFabWork *work, CpGerberPoint at, int32_t width)
{
    CpBoardPoint origin = work->origin;
    for (size_t i = 0U; i < work->outline_shape_count && work->outline_work <= MAX_WORK; ++i) {
        const CpBoardShape *shape = &work->board.shapes[work->outline_shapes[i]];
        CpBoardPoint low = {shape->box.min.x, shape->box.max.y};
        CpBoardPoint high = {shape->box.max.x, shape->box.min.y};
        CpGerberPoint corner = cp_fab_to_gerber(origin, low);
        CpGerberPoint other = cp_fab_to_gerber(origin, high);
        CpGerberBox box = {corner.x, corner.y, other.x, other.y};
        int32_t step = straight_sides(shape) == 0U ? bend_step(shape) : (int32_t)OUTLINE_STEP_NM;
        work->outline_work++;
        if (shape->width != width || !in_box(&box, at, step)) {
            continue;
        }
        work->outline_work += shape_sides(shape);
        if (on_shape(work, shape, at)) {
            return true;
        }
    }
    return false;
}

/* Follow a straight line and compare each point of it. */
static bool follow(CpFabWork *work, const Line *line, Side side)
{
    double steps = fmin(ceil(distance(line->a, line->b) / (double)SAMPLE_NM), (double)MAX_SAMPLES);
    uint32_t count = steps < 1.0 ? 1U : (uint32_t)steps;
    for (uint32_t i = 0U; i <= count; ++i) {
        double part = (double)i / (double)count;
        double x = (double)line->a.x + part * ((double)line->b.x - (double)line->a.x);
        double y = (double)line->a.y + part * ((double)line->b.y - (double)line->a.y);
        CpGerberPoint at = {(int32_t)lround(x), (int32_t)lround(y)};
        bool found = side == IN_FILE ? in_file(work, at, line->step, line->width)
            : on_board(work, at, line->width);
        if (work->outline_work > MAX_WORK) {
            return false;
        }
        if (!found) {
            CpFabFinding finding;
            cp_fab_finding_init(&finding, CP_FAB_OUTLINE,
                                side == IN_FILE ? CP_FAB_OUTLINE_MISSING : CP_FAB_OUTLINE_EXTRA);
            cp_fab_text(finding.object, "outline");
            cp_fab_text(finding.other, work->files.files[work->outline.file].name);
            finding.has_position = true;
            finding.x = at.x + work->origin.x;
            finding.y = work->origin.y - at.y;
            cp_fab_fail(&work->results, &finding);
            return false;
        }
    }
    return true;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool follow_point(CpFabWork *work, CpGerberPoint at, int32_t width, Side side)
{
    Line line = {at, at, OUTLINE_STEP_NM, width};
    return follow(work, &line, side);
}

/* The four points of a circle in the directions of the axes. */
static void follow_circle(CpFabWork *work, const CpBoardShape *shape)
{
    CpGerberPoint center = shape_point(work, shape, 0U);
    double length = distance(center, shape_point(work, shape, 1U));
    int32_t radius = (int32_t)lround(fmin(length, (double)CP_GERBER_MAX_NM / 2.0));
    const CpGerberPoint points[4] = {{center.x + radius, center.y}, {center.x, center.y + radius},
                                     {center.x - radius, center.y}, {center.x, center.y - radius}};
    bool ok = true;
    for (size_t i = 0U; i < 4U && ok; ++i) {
        ok = follow_point(work, points[i], shape->width, IN_FILE);
    }
}

/* Follow the lines of a curve or of a shape with round parts. */
static void follow_bend(CpFabWork *work, const CpBoardShape *shape)
{
    CpFabLocal zero = {0.0, 0.0};
    CpFabLines lines;
    lines.first = 0U;
    bool ok = shape->point_count > 0U;
    while (ok && work->outline_work <= MAX_WORK) {
        work->outline_work += shape_sides(shape);
        (void)cp_fab_shape_lines(&work->board, shape, zero, &lines);
        for (uint32_t i = 0U; i < lines.count && ok; ++i) {
            CpBoardPoint from = {cp_fab_nm(lines.from[i].x), cp_fab_nm(lines.from[i].y)};
            CpBoardPoint to = {cp_fab_nm(lines.to[i].x), cp_fab_nm(lines.to[i].y)};
            Line line = {cp_fab_to_gerber(work->origin, from), cp_fab_to_gerber(work->origin, to),
                         cp_fab_nm((double)OUTLINE_STEP_NM + lines.bend[i]), shape->width};
            ok = follow(work, &line, IN_FILE);
        }
        lines.first += lines.count;
        ok = (bool)(ok && lines.count > 0U);
    }
}

static void compare_shape(CpFabWork *work, const CpBoardShape *shape)
{
    uint32_t sides = straight_sides(shape);
    bool ok = true;
    if (shape->kind == CP_BOARD_SHAPE_CIRCLE && shape->point_count > 1U) {
        follow_circle(work, shape);
        return;
    }
    if (sides == 0U && shape->kind != CP_BOARD_SHAPE_ARC) {
        follow_bend(work, shape);
        return;
    }
    for (uint32_t i = 0U; i < sides && ok; ++i) {
        Line line = {shape_point(work, shape, i), shape_point(work, shape, i + 1U),
                     OUTLINE_STEP_NM, shape->width};
        ok = follow(work, &line, IN_FILE);
    }
    for (uint32_t i = 0U; i < shape->point_count && sides == 0U && ok; ++i) {
        ok = follow_point(work, shape_point(work, shape, i), shape->width, IN_FILE);
    }
}

static void compare_object(CpFabWork *work, const CpGerberObject *object)
{
    const CpGerberShape *shape = &work->store.shapes[object->shape];
    const CpGerberPoint *points = &work->store.points[shape->first];
    bool ok = object->shapes > 0U;
    /* The points of an arc are near each other, and its other places are not on them. */
    for (uint32_t i = 0U; i < shape->count && ok && object->kind == CP_GERBER_ARC; ++i) {
        ok = follow_point(work, points[i], object->width, ON_BOARD);
    }
    if (object->kind == CP_GERBER_ARC) {
        return;
    }
    if (ok && shape->count == 1U) {
        ok = follow_point(work, points[0], object->width, ON_BOARD);
    }
    for (uint32_t i = 0U; ok && i + 1U < shape->count; ++i) {
        Line line = {points[i], points[i + 1U], OUTLINE_STEP_NM, object->width};
        ok = follow(work, &line, ON_BOARD);
    }
}

/* Find the shapes of the board outline. It is false if there are too many. */
static bool find_shapes(CpFabWork *work, CpBoardLayer edge)
{
    work->outline_shape_count = 0U;
    work->outline_work = 0U;
    for (uint32_t i = 0U; i < work->board.counts.shapes; ++i) {
        if (work->board.shapes[i].layer != edge) {
            continue;
        }
        if (work->outline_shape_count >= (size_t)CP_FAB_MAX_OUTLINE) {
            return false;
        }
        work->outline_shapes[work->outline_shape_count] = i;
        work->outline_shape_count++;
    }
    return true;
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
    cp_fab_count(work, CP_FAB_OUTLINE,
                 work->outline_shape_count + (work->outline.end - work->outline.first));
    for (size_t i = 0U; i < work->outline_shape_count; ++i) {
        compare_shape(work, &work->board.shapes[work->outline_shapes[i]]);
    }
    for (size_t i = work->outline.first; i < work->outline.end; ++i) {
        compare_object(work, &work->store.objects[i]);
    }
    if (work->outline_work > MAX_WORK) {
        cp_fab_block(&work->results, CP_FAB_OUTLINE, CP_FAB_LIMIT_REACHED, "outline");
    }
}
