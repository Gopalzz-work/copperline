#include "measure_work.h"
#include "geom_math.h"

/* The distance of many shapes to the edge of one plane. It reads the mesh of the plane one time
 * for all of them. */

/* The search. boxes has the box of each shape, and all is the box around them. */
typedef struct {
    const CpMeasureCover *cover;
    const CpGeomShapes *list;
    const CpBoardBox *boxes;
    CpBoardBox all;
    CpMeasureRim best;
} Search;

/* The space between a box and a line, or a smaller number. */
static int64_t box_space(CpBoardBox box, CpGeomSide side)
{
    const int64_t left = (int64_t)box.min.x - (side.from.x > side.to.x ? side.from.x : side.to.x);
    const int64_t right = (int64_t)(side.from.x < side.to.x ? side.from.x : side.to.x) - box.max.x;
    const int64_t low = (int64_t)box.min.y - (side.from.y > side.to.y ? side.from.y : side.to.y);
    const int64_t high = (int64_t)(side.from.y < side.to.y ? side.from.y : side.to.y) - box.max.y;
    const int64_t x = left > right ? left : right;
    const int64_t y = low > high ? low : high;
    return x > y ? x : y;
}

/* Compare one edge with each shape. Look into the hole beside it only if it is the nearest edge:
 * most holes are too far away. The edge of a closed hole does not count. */
static void compare_edge(CpMeasure *m, Search *search, CpGeomSide side, int32_t beside)
{
    const CpBoardPoint points[2] = {side.from, side.to};
    const CpGeomShape line = {points, 2U, 0, false};
    CpMeasureRim best = search->best;
    for (uint32_t i = 0U; i < search->list->shape_count; ++i) {
        CpGeomGap gap = {0, {0, 0}, {0, 0}};
        if ((!best.found || box_space(search->boxes[i], side) < best.gap.distance)
            && cp_geom_distance(&search->list->shapes[i], &line, &gap) == CP_GEOM_OK
            && (!best.found || gap.distance < best.gap.distance)) {
            best.found = true;
            best.gap = gap;
            best.shape = i;
        }
    }
    const bool nearer = (bool)(best.found && (!search->best.found
        || best.gap.distance < search->best.gap.distance));
    if (nearer && !cp_measure_is_closed(m, search->cover, beside)) {
        search->best = best;
    }
}

/* Compare the edges of one triangle, if it is copper. */
static void compare_triangle(CpMeasure *m, Search *search, const CpGeomTriangle *triangle)
{
    const CpGeomMesh *mesh = search->cover->mesh;
    if (triangle->part <= 0) {
        return;
    }
    for (int32_t i = 0; i < 3; ++i) {
        const int32_t next = triangle->next[i];
        const int32_t beside = next < 0 ? 0 : mesh->triangles[next].part;
        const CpGeomSide side = {mesh->vertices[triangle->vertex[i]].at,
                                 mesh->vertices[triangle->vertex[cp_geom_after(i)]].at};
        if (triangle->turn[i] != 0 && beside <= 0
            && (!search->best.found
                || box_space(search->all, side) < search->best.gap.distance)) {
            compare_edge(m, search, side, beside);
        }
    }
}

/* A shape can be completely beside the plane. */
static bool find_open_shape(CpMeasure *m, Search *search)
{
    for (uint32_t i = 0U; i < search->list->shape_count; ++i) {
        const CpBoardPoint at = search->list->shapes[i].points[0];
        if (!cp_measure_is_covered(m, search->cover, at)) {
            const CpMeasureRim open = {true, i, {0, at, at}};
            search->best = open;
            return true;
        }
    }
    return false;
}

/* The answer needs the mesh, and also the area of each hole that the search looks into. The
 * look into a hole records its area. */
bool cp_measure_plane_rim(CpMeasure *m, const CpMeasureCover *cover, const CpGeomShapes *list,
                          const CpBoardBox *boxes, CpMeasureRim *rim)
{
    const CpGeomMesh *mesh = cover->mesh;
    Search search = {.cover = cover, .list = list, .boxes = boxes, .best = {.found = false}};
    *rim = search.best;
    const bool good = (bool)(mesh->status == CP_GEOM_OK
                             && cp_measure_list_box(list->shapes, list->shape_count, &search.all));
    cp_measure_step(m, CP_MEASURE_STEP_PLANE, good);
    if (!good) {
        return false;
    }
    if (mesh->piece_count == 0U) {
        return true;
    }
    if (!find_open_shape(m, &search)) {
        for (uint32_t i = 0U; i < mesh->triangle_count
             && !(search.best.found && search.best.gap.distance == 0); ++i) {
            compare_triangle(m, &search, &mesh->triangles[i]);
        }
    }
    *rim = search.best;
    return true;
}
