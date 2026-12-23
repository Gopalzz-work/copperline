#include "fab.h"
#include "text.h"
#include <math.h>

enum {
    /* KiCad calculates the points of an arc again. */
    OUTLINE_STEP_NM = 1500,
    /* The distance between two points of the comparison, and the most of them
     * on one straight line. */
    SAMPLE_NM = 100000,
    MAX_SAMPLES = 5000
};

/* The most comparisons of a point with a side of a shape. It is a few seconds. */
#define MAX_WORK 500000000ULL

/* The two sides of the comparison. */
typedef enum {
    IN_FILE = 0,
    ON_BOARD
} Side;

typedef struct {
    CpGerberPoint a;
    CpGerberPoint b;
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

static bool in_box(const CpGerberBox *box, CpGerberPoint at)
{
    int64_t step = OUTLINE_STEP_NM;
    return (bool)((int64_t)at.x >= box->left - step && (int64_t)at.x <= box->right + step
                  && (int64_t)at.y >= box->bottom - step && (int64_t)at.y <= box->top + step);
}

/* The middle of a line of the file goes through this point. */
static bool in_file(const CpFabWork *work, CpGerberPoint at)
{
    CpGerberProbe probe = {at, at, 0};
    for (size_t i = work->outline.first; i < work->outline.end; ++i) {
        const CpGerberObject *object = &work->store.objects[i];
        if (object->shapes > 0U && in_box(&work->store.shapes[object->shape].box, at)
            && cp_gerber_probe_gap(&work->store, &probe, (uint32_t)i)
                <= (double)OUTLINE_STEP_NM - ((double)object->width / 2.0)) {
            return true;
        }
    }
    return false;
}

static bool on_line(CpGerberPoint at, const Line *line)
{
    CpGerberProbe point = {at, at, 0};
    CpGerberProbe other = {line->a, line->b, 0};
    return (bool)(cp_gerber_probe_distance(&point, &other) <= (double)OUTLINE_STEP_NM);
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
    Line chord = {start, end};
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
    /* For a curve and for round corners, the box is the only comparison. */
    bool found = (bool)(sides == 0U && shape->point_count > 0U);
    for (uint32_t i = 0U; i < sides && !found; ++i) {
        Line line = {shape_point(work, shape, i), shape_point(work, shape, i + 1U)};
        found = on_line(at, &line);
    }
    return found;
}

static bool on_board(const CpFabWork *work, CpGerberPoint at)
{
    CpBoardPoint origin = work->origin;
    for (size_t i = 0U; i < work->outline_shape_count; ++i) {
        const CpBoardShape *shape = &work->board.shapes[work->outline_shapes[i]];
        CpBoardPoint low = {shape->box.min.x, shape->box.max.y};
        CpBoardPoint high = {shape->box.max.x, shape->box.min.y};
        CpGerberPoint corner = cp_fab_to_gerber(origin, low);
        CpGerberPoint other = cp_fab_to_gerber(origin, high);
        CpGerberBox box = {corner.x, corner.y, other.x, other.y};
        if (in_box(&box, at) && on_shape(work, shape, at)) {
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
        work->outline_work += work->outline_sides;
        if (work->outline_work > MAX_WORK) {
            cp_fab_block(&work->results, CP_FAB_OUTLINE, CP_FAB_LIMIT_REACHED, "outline");
            return false;
        }
        bool found = side == IN_FILE ? in_file(work, at) : on_board(work, at);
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

static bool follow_point(CpFabWork *work, CpGerberPoint at, Side side)
{
    Line line = {at, at};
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
        ok = follow_point(work, points[i], IN_FILE);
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
    for (uint32_t i = 0U; i < sides && ok; ++i) {
        Line line = {shape_point(work, shape, i), shape_point(work, shape, i + 1U)};
        ok = follow(work, &line, IN_FILE);
    }
    for (uint32_t i = 0U; i < shape->point_count && sides == 0U && ok; ++i) {
        CpGerberPoint at = shape_point(work, shape, i);
        CpGerberPoint next = shape_point(work, shape, i + 1U);
        if (shape->kind == CP_BOARD_SHAPE_RECT) {
            /* The middle of a side is also on a rectangle with round corners. */
            at.x = (int32_t)(((int64_t)at.x + next.x) / 2);
            at.y = (int32_t)(((int64_t)at.y + next.y) / 2);
        }
        /* The other points of a curve are not on the curve. */
        if (shape->kind != CP_BOARD_SHAPE_CURVE || i == 0U || i + 1U == shape->point_count) {
            ok = follow_point(work, at, IN_FILE);
        }
    }
}

static void compare_object(CpFabWork *work, const CpGerberObject *object)
{
    const CpGerberShape *shape = &work->store.shapes[object->shape];
    const CpGerberPoint *points = &work->store.points[shape->first];
    bool ok = object->shapes > 0U;
    if (ok && (object->kind != CP_GERBER_LINE && object->kind != CP_GERBER_REGION)) {
        for (uint32_t i = 0U; i < shape->count && ok; ++i) {
            ok = follow_point(work, points[i], ON_BOARD);
        }
        return;
    }
    for (uint32_t i = 0U; ok && i + 1U < shape->count; ++i) {
        Line line = {points[i], points[i + 1U]};
        ok = follow(work, &line, ON_BOARD);
    }
}

/* Find the shapes of the board outline. It is false if there are too many. */
static bool find_shapes(CpFabWork *work, CpBoardLayer edge)
{
    work->outline_shape_count = 0U;
    work->outline_work = 0U;
    work->outline_sides = 0U;
    for (uint32_t i = 0U; i < work->board.counts.shapes; ++i) {
        if (work->board.shapes[i].layer != edge) {
            continue;
        }
        if (work->outline_shape_count >= (size_t)CP_FAB_MAX_OUTLINE) {
            return false;
        }
        work->outline_shapes[work->outline_shape_count] = i;
        work->outline_shape_count++;
        work->outline_sides += (uint64_t)work->board.shapes[i].point_count + 1U;
    }
    for (size_t i = work->outline.first; i < work->outline.end; ++i) {
        const CpGerberObject *object = &work->store.objects[i];
        work->outline_sides += object->shapes == 0U ? 1U : work->store.shapes[object->shape].count;
    }
    return true;
}

void cp_fab_check_board_outline(CpFabWork *work)
{
    CpBoardLayer edge = cp_board_layer_find(&work->board, "Edge.Cuts");
    if (!work->outline.complete || edge == CP_BOARD_NO_LAYER) {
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
}
