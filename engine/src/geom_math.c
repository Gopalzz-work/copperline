#include "geom_math.h"

int64_t cp_geom_side_of(CpGeomSide line, CpBoardPoint point)
{
    int64_t dx = (int64_t)line.to.x - line.from.x;
    int64_t dy = (int64_t)line.to.y - line.from.y;
    return dx * ((int64_t)point.y - line.from.y) - dy * ((int64_t)point.x - line.from.x);
}

int64_t cp_geom_along(CpGeomSide line, CpBoardPoint point)
{
    int64_t dx = (int64_t)line.to.x - line.from.x;
    int64_t dy = (int64_t)line.to.y - line.from.y;
    return dx * ((int64_t)point.x - line.from.x) + dy * ((int64_t)point.y - line.from.y);
}

int64_t cp_geom_square(CpGeomSide line)
{
    return cp_geom_along(line, line.to);
}

double cp_geom_span(CpGeomSide line)
{
    return sqrt((double)cp_geom_square(line));
}

bool cp_geom_is_point(CpGeomSide line)
{
    return (bool)(line.from.x == line.to.x && line.from.y == line.to.y);
}

int64_t cp_geom_round(double value)
{
    return (int64_t)(value < 0.0 ? value - 0.5 : value + 0.5);
}

CpBoardPoint cp_geom_at(CpGeomSide line, double part)
{
    double dx = (double)((int64_t)line.to.x - line.from.x) * part;
    double dy = (double)((int64_t)line.to.y - line.from.y) * part;
    CpBoardPoint point = {
        (int32_t)(line.from.x + cp_geom_round(dx)),
        (int32_t)(line.from.y + cp_geom_round(dy))
    };
    return point;
}

bool cp_geom_in_range(CpBoardPoint point)
{
    return (bool)(point.x >= -CP_GEOM_MAX_NM && point.x <= CP_GEOM_MAX_NM
        && point.y >= -CP_GEOM_MAX_NM && point.y <= CP_GEOM_MAX_NM);
}

int32_t cp_geom_after(int32_t index)
{
    return index == 2 ? 0 : index + 1;
}

int32_t cp_geom_before(int32_t index)
{
    return index == 0 ? 2 : index - 1;
}
