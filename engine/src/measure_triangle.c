#include "measure_work.h"
#include <math.h>
#include "geom_math.h"

/* One triangle of a mesh as a shape. */

/* An area with straight sides and no corner to the inside. A triangle gets at most four
 * corners more, one for each side of a box. */
typedef struct {
    double x[CP_MEASURE_CORNERS];
    double y[CP_MEASURE_CORNERS];
    uint32_t count;
} Area;

/* The triangle without its rim. Each side goes toward the middle of the inner circle by the
 * same distance. The area is empty for a triangle that is only a rim. */
static Area inner_triangle(const CpGeomMesh *mesh, const CpGeomTriangle *triangle, double rim)
{
    Area area = {.count = 0U};
    CpBoardPoint corners[3];
    double x = 0.0;
    double y = 0.0;
    double around = 0.0;
    for (uint32_t i = 0U; i < 3U; ++i) {
        corners[i] = mesh->vertices[triangle->vertex[i]].at;
    }
    for (uint32_t i = 0U; i < 3U; ++i) {
        const CpGeomSide opposite = {corners[(i + 1U) % 3U], corners[(i + 2U) % 3U]};
        const double length = cp_geom_span(opposite);
        x += length * (double)corners[i].x;
        y += length * (double)corners[i].y;
        around += length;
    }
    const CpGeomSide first = {corners[0], corners[1]};
    const double radius = (double)cp_geom_side_of(first, corners[2]) / around;
    if (!(radius > rim)) {
        return area;
    }
    const double scale = 1.0 - rim / radius;
    for (uint32_t i = 0U; i < 3U; ++i) {
        area.x[i] = x / around + scale * ((double)corners[i].x - x / around);
        area.y[i] = y / around + scale * ((double)corners[i].y - y / around);
    }
    area.count = 3U;
    return area;
}

/* Keep the points with across * x + down * y <= most. */
typedef struct {
    double across;
    double down;
    double most;
} Cut;

static double past(const Area *area, uint32_t corner, Cut cut)
{
    return cut.across * area->x[corner] + cut.down * area->y[corner] - cut.most;
}

/* Add the corner, or a point on the side after it. */
static void add_point(Area *area, const Area *from, uint32_t corner, double part)
{
    const uint32_t next = (corner + 1U) % from->count;
    if (area->count < (uint32_t)CP_MEASURE_CORNERS) {
        area->x[area->count] = from->x[corner] + part * (from->x[next] - from->x[corner]);
        area->y[area->count] = from->y[corner] + part * (from->y[next] - from->y[corner]);
        area->count++;
    }
}

static Area cut_area(const Area *area, Cut cut)
{
    Area result = {.count = 0U};
    for (uint32_t i = 0U; i < area->count; ++i) {
        const uint32_t next = (i + 1U) % area->count;
        const double here = past(area, i, cut);
        const double there = past(area, next, cut);
        if (here <= 0.0) {
            add_point(&result, area, i, 0.0);
        }
        if ((here < 0.0 && there > 0.0) || (here > 0.0 && there < 0.0)) {
            add_point(&result, area, i, here / (here - there));
        }
    }
    return result;
}

/* All corners are on one outer side of the box. */
static bool is_outside(const CpGeomMesh *mesh, const CpGeomTriangle *triangle, CpBoardBox box)
{
    const CpBoardPoint a = mesh->vertices[triangle->vertex[0]].at;
    const CpBoardPoint b = mesh->vertices[triangle->vertex[1]].at;
    const CpBoardPoint c = mesh->vertices[triangle->vertex[2]].at;
    return (bool)((a.x < box.min.x && b.x < box.min.x && c.x < box.min.x)
                  || (a.x > box.max.x && b.x > box.max.x && c.x > box.max.x)
                  || (a.y < box.min.y && b.y < box.min.y && c.y < box.min.y)
                  || (a.y > box.max.y && b.y > box.max.y && c.y > box.max.y));
}

bool cp_measure_triangle(const CpGeomMesh *mesh, uint32_t index, CpMeasureWindow window,
                         CpMeasureTriangle *part)
{
    if (is_outside(mesh, &mesh->triangles[index], window.box)) {
        return false;
    }
    const Cut cuts[4] = {
        {1.0, 0.0, (double)window.box.max.x}, {-1.0, 0.0, -(double)window.box.min.x},
        {0.0, 1.0, (double)window.box.max.y}, {0.0, -1.0, -(double)window.box.min.y}};
    Area area = inner_triangle(mesh, &mesh->triangles[index], (double)window.rim);
    for (uint32_t i = 0U; i < 4U; ++i) {
        area = cut_area(&area, cuts[i]);
    }
    for (uint32_t i = 0U; i < area.count; ++i) {
        const CpBoardPoint point = {(int32_t)cp_geom_round(area.x[i]),
                                    (int32_t)cp_geom_round(area.y[i])};
        part->points[i] = point;
    }
    const CpGeomShape shape = {part->points, area.count, 0, true};
    part->shape = shape;
    return (bool)(area.count >= 3U && cp_geom_box(&part->shape, &part->box) == CP_GEOM_OK);
}
