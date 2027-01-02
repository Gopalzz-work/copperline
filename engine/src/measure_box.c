#include "measure_box.h"
#include <math.h>

double cp_measure_box_gap(CpBoardBox one, CpBoardBox two)
{
    const double x = fmax(0.0, fmax((double)one.min.x - (double)two.max.x,
                                    (double)two.min.x - (double)one.max.x));
    const double y = fmax(0.0, fmax((double)one.min.y - (double)two.max.y,
                                    (double)two.min.y - (double)one.max.y));
    return sqrt(x * x + y * y);
}

bool cp_measure_boxes_touch(CpBoardBox one, CpBoardBox two)
{
    return (bool)(one.min.x <= two.max.x && two.min.x <= one.max.x && one.min.y <= two.max.y
                  && two.min.y <= one.max.y);
}

bool cp_measure_boxes_near(CpBoardBox one, CpBoardBox two, int64_t distance)
{
    return (bool)((int64_t)one.min.x - two.max.x <= distance
                  && (int64_t)two.min.x - one.max.x <= distance
                  && (int64_t)one.min.y - two.max.y <= distance
                  && (int64_t)two.min.y - one.max.y <= distance);
}

bool cp_measure_box_has(CpBoardBox box, CpBoardPoint at)
{
    return (bool)(at.x >= box.min.x && at.x <= box.max.x && at.y >= box.min.y
                  && at.y <= box.max.y);
}

static int32_t limited(int64_t value)
{
    const int64_t low = value < INT32_MIN ? (int64_t)INT32_MIN : value;
    return (int32_t)(low > INT32_MAX ? (int64_t)INT32_MAX : low);
}

CpBoardBox cp_measure_larger_box(CpBoardBox box, int64_t more)
{
    const CpBoardBox result = {
        {limited(box.min.x - more), limited(box.min.y - more)},
        {limited(box.max.x + more), limited(box.max.y + more)}};
    return result;
}

CpBoardBox cp_measure_both_boxes(CpBoardBox one, CpBoardBox two)
{
    const CpBoardBox result = {{one.min.x < two.min.x ? one.min.x : two.min.x,
                                one.min.y < two.min.y ? one.min.y : two.min.y},
                               {one.max.x > two.max.x ? one.max.x : two.max.x,
                                one.max.y > two.max.y ? one.max.y : two.max.y}};
    return result;
}

CpBoardBox cp_measure_line_box(CpGeomSide line)
{
    const CpBoardBox box = {
        {line.from.x < line.to.x ? line.from.x : line.to.x,
         line.from.y < line.to.y ? line.from.y : line.to.y},
        {line.from.x > line.to.x ? line.from.x : line.to.x,
         line.from.y > line.to.y ? line.from.y : line.to.y}};
    return box;
}

bool cp_measure_is_before(CpBoardPoint one, CpBoardPoint two)
{
    return (bool)(one.x < two.x || (one.x == two.x && one.y < two.y));
}

bool cp_measure_same_point(CpBoardPoint one, CpBoardPoint two)
{
    return (bool)(one.x == two.x && one.y == two.y);
}
