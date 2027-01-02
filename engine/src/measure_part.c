#include "measure_work.h"

/* The area of a part: a rectangle that is turned with the part. */

/* The box in the coordinates of the part, before its rotation. */
typedef struct {
    const CpBoardFootprint *part;
    CpBoardBox box;
    bool found;
} Frame;

static int32_t smaller(int32_t one, int32_t two)
{
    return one < two ? one : two;
}

static int32_t larger(int32_t one, int32_t two)
{
    return one > two ? one : two;
}

static int32_t limited(int64_t value)
{
    const int64_t low = value < INT32_MIN ? (int64_t)INT32_MIN : value;
    return (int32_t)(low > INT32_MAX ? (int64_t)INT32_MAX : low);
}

CpBoardPoint cp_measure_moved(CpBoardPoint at, CpBoardPoint by)
{
    const CpBoardPoint result = {limited((int64_t)at.x + by.x), limited((int64_t)at.y + by.y)};
    return result;
}

CpBoardPoint cp_measure_apart(CpBoardPoint from, CpBoardPoint to)
{
    const CpBoardPoint result = {limited((int64_t)to.x - from.x), limited((int64_t)to.y - from.y)};
    return result;
}

/* Add a circle. The radius can be 0. */
static void add_point(Frame *frame, CpBoardPoint at, int64_t radius)
{
    const CpBoardPoint local = cp_board_rotate(cp_measure_apart(frame->part->position, at),
                                               -frame->part->angle);
    const CpBoardBox box = {{limited(local.x - radius), limited(local.y - radius)},
                            {limited(local.x + radius), limited(local.y + radius)}};
    if (!frame->found) {
        frame->box = box;
        frame->found = true;
        return;
    }
    frame->box.min.x = smaller(frame->box.min.x, box.min.x);
    frame->box.min.y = smaller(frame->box.min.y, box.min.y);
    frame->box.max.x = larger(frame->box.max.x, box.max.x);
    frame->box.max.y = larger(frame->box.max.y, box.max.y);
}

/* Add the shapes of the list from first, with more width, and take them off again. */
static void add_shapes(Frame *frame, CpGeomShapes *list, CpGeomShapes mark, int32_t more)
{
    for (uint32_t i = mark.shape_count; i < list->shape_count; ++i) {
        const CpGeomShape *shape = &list->shapes[i];
        for (uint32_t k = 0U; k < shape->count; ++k) {
            add_point(frame, shape->points[k], (int64_t)shape->radius + more);
        }
    }
    *list = mark;
}

bool cp_measure_hole(const CpMeasure *m, uint32_t pad, CpMeasureHole *hole)
{
    const CpBoardPad *record = &m->index->pads[pad];
    const int32_t across = smaller(record->drill.x, record->drill.y);
    if (across <= 0) {
        return false;
    }
    const CpBoardPoint half = {(record->drill.x - across) / 2, (record->drill.y - across) / 2};
    const CpBoardPoint end = cp_board_rotate(half, record->angle);
    const CpBoardPoint start = {-end.x, -end.y};
    hole->points[0] = cp_measure_moved(record->position, start);
    hole->points[1] = cp_measure_moved(record->position, end);
    hole->shape.points = hole->points;
    hole->shape.count = 2U;
    hole->shape.radius = across / 2;
    hole->shape.filled = false;
    return true;
}

/* The copper of a pad on all layers, and its hole. */
static bool add_pad(CpMeasure *m, Frame *frame, uint32_t pad)
{
    const CpBoardRef ref = {CP_BOARD_KIND_PAD, pad};
    CpGeomShapes *list = &m->others;
    const CpGeomShapes mark = *list;
    if (!cp_measure_all_shapes(m, ref, list)) {
        *list = mark;
        return false;
    }
    add_shapes(frame, list, mark, 0);
    CpMeasureHole hole;
    if (cp_measure_hole(m, pad, &hole)) {
        add_point(frame, hole.points[0], hole.shape.radius);
        add_point(frame, hole.points[1], hole.shape.radius);
    }
    return true;
}

/* All shapes on a courtyard layer, or all shapes with the width of their lines. */
static bool add_lines(CpMeasure *m, Frame *frame, bool courtyard)
{
    const CpBoardFootprint *part = frame->part;
    const CpBoardLayer yards[2] = {cp_board_layer_find(m->index, "F.CrtYd"),
                                   cp_board_layer_find(m->index, "B.CrtYd")};
    CpGeomShapes *list = &m->others;
    bool found = false;
    for (uint32_t i = 0U; i < part->shape_count; ++i) {
        const CpBoardShape *shape = &m->index->shapes[part->first_shape + i];
        const bool yard = (bool)(shape->layer == yards[0] || shape->layer == yards[1]);
        if (shape->parent.kind != CP_BOARD_KIND_FOOTPRINT
            || shape->layer == (CpBoardLayer)CP_BOARD_NO_LAYER || (courtyard && !yard)) {
            continue;
        }
        const CpGeomShapes mark = *list;
        if (cp_geom_board_line(m->index, part->first_shape + i, list) != CP_GEOM_OK) {
            *list = mark;
            cp_measure_skipped(m, 1U); /* The area can be larger. */
            continue;
        }
        add_shapes(frame, list, mark, courtyard ? 0 : shape->width / 2);
        found = true;
    }
    return found;
}

/* A rectangle around the frame, turned with the part. */
static void turn(const Frame *frame, CpMeasureArea *area)
{
    const CpBoardFootprint *part = frame->part;
    const CpBoardPoint corners[4] = {
        frame->box.min, {frame->box.max.x, frame->box.min.y}, frame->box.max,
        {frame->box.min.x, frame->box.max.y}};
    for (uint32_t i = 0U; i < 4U; ++i) {
        area->corners[i] = cp_measure_moved(part->position,
                                            cp_board_rotate(corners[i], part->angle));
    }
    area->shape.points = area->corners;
    area->shape.count = 4U;
    area->shape.radius = 0;
    area->shape.filled = true;
    area->bottom = part->bottom;
}

static bool add_pads(CpMeasure *m, Frame *frame)
{
    for (uint32_t i = 0U; i < frame->part->pad_count; ++i) {
        if (!add_pad(m, frame, frame->part->first_pad + i)) {
            return false;
        }
    }
    return true;
}

bool cp_measure_area(CpMeasure *m, uint32_t part, CpMeasureArea *area)
{
    Frame frame = {&m->index->footprints[part], {{0, 0}, {0, 0}}, false};
    cp_measure_reads_part(m, part);
    const bool good = (bool)((add_lines(m, &frame, true) || add_lines(m, &frame, false))
                             && add_pads(m, &frame));
    cp_measure_step(m, CP_MEASURE_STEP_PART, good);
    if (good) {
        turn(&frame, area);
    }
    return good;
}

bool cp_measure_body(CpMeasure *m, uint32_t part, CpMeasureArea *area)
{
    Frame frame = {&m->index->footprints[part], {{0, 0}, {0, 0}}, false};
    (void)add_lines(m, &frame, true);
    const bool good = (bool)(add_pads(m, &frame) && frame.found);
    cp_measure_step(m, CP_MEASURE_STEP_PART, good);
    if (good) {
        turn(&frame, area);
    }
    return good;
}
