#include "measure_outline.h"
#include "geom_math.h"
#include "measure_box.h"

enum {
    /* KiCad joins the ends of two lines of the outline in this distance. */
    JOIN = 10000,
    NO_LINE = CP_MEASURE_EDGES
};

static const CpBoardBox empty_box = {{INT32_MAX, INT32_MAX}, {INT32_MIN, INT32_MIN}};

static int32_t smaller(int32_t one, int32_t two)
{
    return one < two ? one : two;
}

static int32_t larger(int32_t one, int32_t two)
{
    return one > two ? one : two;
}

static void box_add(CpBoardBox *box, CpBoardBox other)
{
    box->min.x = smaller(box->min.x, other.min.x);
    box->min.y = smaller(box->min.y, other.min.y);
    box->max.x = larger(box->max.x, other.max.x);
    box->max.y = larger(box->max.y, other.max.y);
}

/* ---- Loops ----------------------------------------------------------------- */

/* A line of the list in one of its two directions. */
typedef struct {
    uint32_t line;
    bool back;
} Step;

static CpBoardPoint start_of(const CpMeasureOutline *outline, Step step)
{
    const CpGeomShape *line = &outline->lines[step.line];
    return line->points[step.back ? line->count - 1U : 0U];
}

static CpBoardPoint end_of(const CpMeasureOutline *outline, Step step)
{
    const Step other = {step.line, (bool)!step.back};
    return start_of(outline, other);
}

static bool near(CpBoardPoint one, CpBoardPoint two)
{
    const CpGeomSide side = {one, two};
    return (bool)(cp_geom_square(side) <= (int64_t)JOIN * JOIN);
}

/* Two times the area between the line and the origin of the box, with its sign. */
static double swept(CpBoardPoint from, CpBoardPoint to, CpBoardPoint origin)
{
    const double ax = (double)from.x - (double)origin.x;
    const double ay = (double)from.y - (double)origin.y;
    const double bx = (double)to.x - (double)origin.x;
    const double by = (double)to.y - (double)origin.y;
    return ax * by - bx * ay;
}

static double line_swept(const CpMeasureOutline *outline, Step step)
{
    const CpGeomShape *line = &outline->lines[step.line];
    double sum = 0.0;
    for (uint32_t i = 0U; i + 1U < line->count; ++i) {
        sum += swept(line->points[i], line->points[i + 1U], outline->box.min);
    }
    return step.back ? -sum : sum;
}

/* The nearest line without a loop that starts or ends at this point. next is
 * NO_LINE for such a line. It must be nearer than the start of the loop: a side of the board can be
 * shorter than the distance of two ends that join. */
static bool find_step(const CpMeasureOutline *outline, CpGeomSide back, Step *found)
{
    const CpBoardPoint at = back.from;
    const double most = near(back.from, back.to) ? cp_geom_span(back) : (double)JOIN + 1.0;
    double best = most;
    for (uint32_t i = 0U; i < 2U * outline->list.shape_count; ++i) {
        const Step step = {i / 2U, (bool)(i % 2U != 0U)};
        const CpGeomSide side = {at, start_of(outline, step)};
        const bool free = (bool)(outline->next[step.line] == (uint32_t)NO_LINE);
        const double away = free && near(side.from, side.to) ? cp_geom_span(side) : best;
        if (away < best) {
            best = away;
            *found = step;
        }
    }
    return (bool)(best < most);
}

/* Add a short line between the ends of two lines of a loop. */
static void add_joint(CpMeasureOutline *outline, CpGeomSide side, uint32_t line)
{
    CpGeomShapes *list = &outline->list;
    const uint32_t next = list->shape_count;
    if (cp_geom_is_point(side)) {
        return;
    }
    if (next >= list->shape_capacity || list->point_capacity - list->point_count < 2U) {
        outline->complete = false;
        return;
    }
    CpBoardPoint *points = &list->points[list->point_count];
    const CpGeomShape joint = {points, 2U, 0, false};
    points[0] = side.from;
    points[1] = side.to;
    list->shapes[next] = joint;
    list->shape_count++;
    list->point_count += 2U;
    outline->shape[next] = outline->shape[line];
    outline->owner[next] = line;
    outline->next[next] = outline->next[line];
    (void)cp_geom_box(&joint, &outline->boxes[next]);
}

/* Follow the lines from one line until its start. All lines of a loop get the
 * number of the first line. Return two times the area, or 0 for an open line. */
static double loop_area(CpMeasureOutline *outline, uint32_t first)
{
    Step step = {first, false};
    const CpBoardPoint start = start_of(outline, step);
    double sum = line_swept(outline, step);
    outline->next[first] = first;
    for (uint32_t i = 0U; i < outline->list.shape_count; ++i) {
        const CpBoardPoint end = end_of(outline, step);
        const CpGeomSide back = {end, start};
        const uint32_t last = step.line;
        if (!find_step(outline, back, &step)) {
            add_joint(outline, near(end, start) ? back : (CpGeomSide){end, end}, last);
            return near(end, start) ? fabs(sum + swept(end, start, outline->box.min)) : 0.0;
        }
        outline->next[step.line] = first;
        add_joint(outline, (CpGeomSide){end, start_of(outline, step)}, step.line);
        sum += swept(end, start_of(outline, step), outline->box.min) + line_swept(outline, step);
    }
    return 0.0;
}

/* The line crosses the ray from the point to the right. */
static bool crosses(CpBoardPoint from, CpBoardPoint to, CpBoardPoint point)
{
    const CpGeomSide side = {from, to};
    const int64_t turn = cp_geom_side_of(side, point);
    return (bool)((from.y > point.y) != (to.y > point.y) && (to.y > from.y ? turn > 0 : turn < 0));
}

/* The loop goes around the point. */
static bool loop_has(const CpMeasureOutline *outline, uint32_t loop, CpBoardPoint point)
{
    bool inside = false;
    for (uint32_t i = 0U; i < outline->list.shape_count; ++i) {
        const CpGeomShape *line = &outline->lines[i];
        for (uint32_t k = 0U; outline->next[i] == loop && k + 1U < line->count; ++k) {
            inside = crosses(line->points[k], line->points[k + 1U], point) ? (bool)!inside : inside;
        }
    }
    return inside;
}

/* The largest loop is the edge of the board. The loops in it are cutouts, and
 * the others are more boards of the same panel. */
static double total_area(CpMeasureOutline *outline)
{
    double largest = 0.0;
    double sum = 0.0;
    uint32_t outer = (uint32_t)NO_LINE;
    double *areas = outline->areas;
    for (uint32_t i = 0U; i < outline->list.shape_count; ++i) {
        areas[i] = 0.0;
        if (outline->next[i] == (uint32_t)NO_LINE) {
            areas[i] = loop_area(outline, i);
            outline->closed = (bool)(outline->closed && areas[i] > 0.0);
            outer = areas[i] > largest ? i : outer;
            largest = fmax(largest, areas[i]);
        }
    }
    for (uint32_t i = 0U; i < outline->list.shape_count; ++i) {
        const bool cut = (bool)(i != outer && areas[i] > 0.0
                                && loop_has(outline, outer, outline->lines[i].points[0]));
        sum += cut ? -areas[i] : areas[i];
    }
    return 0.5 * sum;
}

/* ---- Lines ----------------------------------------------------------------- */

static void add_line(CpMeasureOutline *outline, const CpBoardIndex *index, uint32_t shape)
{
    CpGeomShapes *list = &outline->list;
    const uint32_t line = list->shape_count;
    const CpGeomStatus status = cp_geom_board_line(index, shape, list);
    if (status != CP_GEOM_OK || list->shape_count != line + 1U
        || cp_geom_box(&outline->lines[line], &outline->boxes[line]) != CP_GEOM_OK) {
        list->shape_count = line;
        outline->complete = false;
        return;
    }
    outline->shape[line] = shape;
    outline->next[line] = (uint32_t)NO_LINE;
    box_add(&outline->box, outline->boxes[line]);
}

void cp_measure_outline_read(CpMeasureOutline *outline, const CpBoardIndex *index)
{
    const CpBoardLayer layer = cp_board_layer_find(index, "Edge.Cuts");
    CpGeomShapes *list = &outline->list;
    list->shapes = outline->lines;
    list->shape_capacity = (uint32_t)CP_MEASURE_EDGES;
    list->points = outline->points;
    list->point_capacity = (uint32_t)CP_MEASURE_EDGE_POINTS;
    cp_geom_shapes_clear(list);
    outline->complete = true;
    outline->closed = true;
    outline->box = empty_box;
    outline->area = 0;
    for (uint32_t i = 0U; i < index->counts.shapes; ++i) {
        const CpBoardShape *shape = &index->shapes[i];
        if (shape->layer == layer && layer != (CpBoardLayer)CP_BOARD_NO_LAYER) {
            add_line(outline, index, i);
        }
    }
    outline->drawn = list->shape_count;
    if (list->shape_count == 0U) {
        outline->closed = false;
        return;
    }
    const double area = total_area(outline);
    const double width = (double)outline->box.max.x - (double)outline->box.min.x;
    const double height = (double)outline->box.max.y - (double)outline->box.min.y;
    outline->closed = (bool)(outline->closed && outline->complete);
    outline->area = cp_geom_round(outline->closed ? area : width * height);
}

bool cp_measure_outline_follow(CpMeasureOutline *outline, const CpBoardIndex *index)
{
    const CpBoardLayer layer = cp_board_layer_find(index, "Edge.Cuts");
    uint32_t count = 0U;
    for (uint32_t i = 0U; outline->complete && i < index->counts.shapes; ++i) {
        if (index->shapes[i].layer != layer || layer == (CpBoardLayer)CP_BOARD_NO_LAYER) {
            continue;
        }
        if (count >= outline->drawn) {
            return false;
        }
        outline->shape[count] = i;
        count++;
    }
    for (uint32_t i = outline->drawn; i < outline->list.shape_count; ++i) {
        outline->shape[i] = outline->shape[outline->owner[i]];
    }
    return (bool)(outline->complete && count == outline->drawn);
}

bool cp_measure_outline_is_around(const CpMeasureOutline *outline, const CpBoardIndex *index)
{
    uint32_t inside = 0U;
    for (uint32_t i = 0U; i < index->counts.pads; ++i) {
        inside += cp_measure_box_has(outline->box, index->pads[i].position) ? 1U : 0U;
    }
    return (bool)(outline->list.shape_count == 0U || inside >= index->counts.pads - inside);
}

bool cp_measure_outline_distance(const CpMeasureOutline *outline, const CpGeomShape *shape,
                                 CpGeomGap *gap, uint32_t *edge)
{
    CpBoardBox box = empty_box;
    bool found = false;
    if (cp_geom_box(shape, &box) != CP_GEOM_OK) {
        return false;
    }
    for (uint32_t i = 0U; i < outline->list.shape_count; ++i) {
        CpGeomGap next = {0, {0, 0}, {0, 0}};
        if (found && cp_measure_box_gap(box, outline->boxes[i]) > (double)gap->distance) {
            continue;
        }
        if (cp_geom_distance(shape, &outline->lines[i], &next) != CP_GEOM_OK) {
            return false;
        }
        if (!found || next.distance < gap->distance) {
            *gap = next;
            *edge = outline->shape[i];
            found = true;
        }
    }
    return found;
}

bool cp_measure_outline_has(const CpMeasureOutline *outline, CpBoardPoint point)
{
    bool inside = false;
    for (uint32_t i = 0U; i < outline->list.shape_count; ++i) {
        const CpGeomShape *line = &outline->lines[i];
        for (uint32_t k = 0U; k + 1U < line->count; ++k) {
            inside = crosses(line->points[k], line->points[k + 1U], point) ? (bool)!inside : inside;
        }
    }
    return inside;
}
