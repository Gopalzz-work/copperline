#include "view_cover.h"
#include <stdbool.h>

/* A corner of the copper, from the top left of the area. */
typedef struct {
    double x;
    double y;
} Spot;

static double smaller(double left, double right)
{
    return left < right ? left : right;
}

static double larger(double left, double right)
{
    return left > right ? left : right;
}

/* The point of an edge at a position x between its ends. */
static Spot point_at(Spot from, Spot to, double x)
{
    Spot result = {x, from.y};
    double part = x - from.x;
    double rise = to.y - from.y;
    double product = part * rise;
    double width = to.x - from.x;
    double change = product / width;
    result.y = from.y + change;
    return result;
}

/* The area between an edge and the line y = 0, but only up to y = limit. An
 * edge that goes to the left counts with a minus. Each statement has one
 * multiplication or division, so that each compiler gives the same result. */
static double area_below(Spot from, Spot to, double limit)
{
    double width = to.x - from.x;
    double low = smaller(from.y, to.y);
    double high = larger(from.y, to.y);
    if (high <= limit) {
        double sum = low + high;
        double twice = sum * width;
        return twice / 2.0;
    }
    double all = limit * width;
    if (low >= limit) {
        return all;
    }
    double height = limit - low;
    double square = height * height;
    double corner = square * width;
    double twice_rise = (high - low) * 2.0;
    double missing = corner / twice_rise;
    return all - missing;
}

/* The area between an edge and the top of the area, inside of the area. size has
 * the bottom right of the area. */
static double edge_area(Spot from, Spot to, Spot size)
{
    double left = larger(smaller(from.x, to.x), 0.0);
    double right = smaller(larger(from.x, to.x), size.x);
    if (left >= right) {
        return 0.0;
    }
    bool forward = (bool)(from.x < to.x);
    Spot start = point_at(from, to, forward ? left : right);
    Spot end = point_at(from, to, forward ? right : left);
    double inside = area_below(start, end, size.y);
    double above = area_below(start, end, 0.0);
    return inside - above;
}

/* The filled copper is one closed line. A hole is connected to it by a line that
 * occurs two times, so the areas on both sides of the line cancel out. */
static double polygon_area(const CpBoardIndex *index, const CpBoardPolygon *polygon,
                           const CpViewArea *area)
{
    const CpBoardPoint *points = index->points + polygon->first_point;
    const Spot size = {(double)(area->right - area->left), (double)(area->bottom - area->top)};
    double sum = 0.0;
    for (uint32_t i = 0U; i < polygon->point_count; ++i) {
        CpBoardPoint a = points[i];
        CpBoardPoint b = points[i + 1U < polygon->point_count ? i + 1U : 0U];
        Spot from = {(double)((int64_t)a.x - area->left), (double)((int64_t)a.y - area->top)};
        Spot to = {(double)((int64_t)b.x - area->left), (double)((int64_t)b.y - area->top)};
        sum += edge_area(from, to, size);
    }
    return sum < 0.0 ? -sum : sum;
}

int32_t cp_view_cover(const CpBoardIndex *index, const CpBoardZone *zone, CpBoardLayer layer,
                      const CpViewArea *area, uint64_t *work)
{
    const CpBoardPolygon *fills = index->polygons + zone->first_polygon + zone->outline_count;
    double width = (double)(area->right - area->left);
    double height = (double)(area->bottom - area->top);
    double all = width * height;
    double copper = 0.0;
    for (uint32_t i = 0U; i < zone->fill_count; ++i) {
        if (fills[i].layer == layer) {
            copper += polygon_area(index, &fills[i], area);
            *work += fills[i].point_count;
        }
    }
    /* Less than one square micrometre is the error of the sum. */
    if (!(copper >= 1000000.0)) {
        return -1;
    }
    double scaled = copper * 1000.0;
    double thousandths = scaled / all;
    double rounded = thousandths + 0.000001;
    return rounded >= 1000.0 ? 1000 : (int32_t)rounded;
}
