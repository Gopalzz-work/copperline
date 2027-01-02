#include "measure_work.h"
#include <math.h>
#include "geom_mesh.h"

/* The copper in an area of the board.
 *
 * A check of a few pads needs only the copper near them, and the mesh of a ground net with many
 * vias needs much time. So cp_measure_trial_area cuts the filled copper at the edge of an area. Two
 * pieces of copper can then be connected outside of the area, and an opening can end there. So the
 * reader must ask cp_measure_leaves_area before it uses that a piece of copper has an end. */

enum { CUTS = 4 };

/* ---- One outline ------------------------------------------------------------------------- */

/* The new points of an outline, at the end of the list of points. */
typedef struct {
    const CpBoardBox *area;
    CpBoardPoint *points;
    uint32_t count;
    uint32_t capacity;
} Outline;

static bool is_same(CpBoardPoint one, CpBoardPoint two)
{
    return (bool)(one.x == two.x && one.y == two.y);
}

/* All three points are on one side of the area. */
static bool on_one_side(const CpBoardBox *area, CpBoardPoint one, CpBoardPoint two,
                        CpBoardPoint three)
{
    const bool upright = (bool)(one.x == two.x && two.x == three.x
                                && (one.x == area->min.x || one.x == area->max.x));
    const bool flat = (bool)(one.y == two.y && two.y == three.y
                             && (one.y == area->min.y || one.y == area->max.y));
    return (bool)(upright || flat);
}

/* A line that goes along a side of the area and back is no line. */
static bool add_point(Outline *outline, CpBoardPoint point)
{
    while (outline->count >= 2U
           && on_one_side(outline->area, outline->points[outline->count - 2U],
                          outline->points[outline->count - 1U], point)) {
        outline->count--;
    }
    if (outline->count > 0U && is_same(outline->points[outline->count - 1U], point)) {
        return true;
    }
    if (outline->count >= outline->capacity) {
        return false;
    }
    outline->points[outline->count] = point;
    outline->count++;
    return true;
}

static int32_t inside(int64_t value, int32_t least, int32_t most)
{
    return value < least ? least : value > most ? most : (int32_t)value;
}

/* The place in the area that is the nearest one to a point. */
static CpBoardPoint moved_in(const CpBoardBox *area, int64_t x, int64_t y)
{
    const CpBoardPoint point = {inside(x, area->min.x, area->max.x),
                                inside(y, area->min.y, area->max.y)};
    return point;
}

/* Add the place where a side goes over a line, as a part of its length, in their order. */
static void add_cut(double cuts[CUTS], uint32_t *count, int64_t from, int64_t to, int64_t line)
{
    const double part = from == to ? 0.0 : (double)(line - from) / (double)(to - from);
    uint32_t place = *count;
    if (part <= 0.0 || part >= 1.0) {
        return;
    }
    while (place > 0U && cuts[place - 1U] > part) {
        cuts[place] = cuts[place - 1U];
        place--;
    }
    cuts[place] = part;
    (*count)++;
}

/* Both ends are outside of the area, on the same side of it. */
static bool is_outside(const CpBoardBox *area, CpBoardPoint from, CpBoardPoint to)
{
    return (bool)((from.x <= area->min.x && to.x <= area->min.x)
                  || (from.x >= area->max.x && to.x >= area->max.x)
                  || (from.y <= area->min.y && to.y <= area->min.y)
                  || (from.y >= area->max.y && to.y >= area->max.y));
}

/* Add a side of the outline. Between two cuts it is on one side of each line, so when each point
 * moves to the nearest place in the area, the side stays straight and never goes over the
 * inner part. So the inner part keeps its copper. */
static bool add_side(Outline *outline, CpBoardPoint from, CpBoardPoint to)
{
    const CpBoardBox *area = outline->area;
    double cuts[CUTS];
    uint32_t count = 0U;
    bool good = true;
    /* Such a side goes along one side of the area, so it needs no other point. */
    if (!is_outside(area, from, to)
        && !(cp_measure_box_has(*area, from) && cp_measure_box_has(*area, to))) {
        add_cut(cuts, &count, from.x, to.x, area->min.x);
        add_cut(cuts, &count, from.x, to.x, area->max.x);
        add_cut(cuts, &count, from.y, to.y, area->min.y);
        add_cut(cuts, &count, from.y, to.y, area->max.y);
    }
    for (uint32_t i = 0U; good && i < count; ++i) {
        const double x = (double)from.x + cuts[i] * ((double)to.x - (double)from.x);
        const double y = (double)from.y + cuts[i] * ((double)to.y - (double)from.y);
        good = add_point(outline, moved_in(area, (int64_t)llround(x), (int64_t)llround(y)));
    }
    return (bool)(good && add_point(outline, moved_in(area, to.x, to.y)));
}

/* The part of an outline in the area. shape gets the new points, or no points if it has no copper
 * there. Return false without space. */
static bool cut_outline(const CpBoardBox *area, CpGeomShapes *list, CpGeomShape *shape)
{
    Outline outline = {area, list->points + list->point_count, 0U,
                       list->point_capacity - list->point_count};
    bool good = true;
    for (uint32_t i = 0U; good && i < shape->count; ++i) {
        good = add_side(&outline, shape->points[i], shape->points[(i + 1U) % shape->count]);
    }
    shape->points = outline.points;
    shape->count = outline.count >= 3U ? outline.count : 0U;
    return good;
}

/* ---- The mesh ------------------------------------------------------------------------------ */

static bool is_inside(const CpBoardBox *area, const CpGeomShape *shape)
{
    bool good = true;
    for (uint32_t i = 0U; good && i < shape->count; ++i) {
        good = cp_measure_box_has(*area, shape->points[i]);
    }
    return good;
}

CpGeomStatus cp_measure_add_in_area(CpGeomMesh *mesh, const CpBoardBox *area, CpGeomShapes *list)
{
    CpGeomStatus status = CP_GEOM_OK;
    for (uint32_t i = 0U; status == CP_GEOM_OK && i < list->shape_count; ++i) {
        CpGeomShape shape = list->shapes[i];
        const bool cut = (bool)(area != NULL && shape.filled && shape.radius == 0
                                && !is_inside(area, &shape));
        if (cut && !cut_outline(area, list, &shape)) {
            return CP_GEOM_FULL;
        }
        status = shape.count > 0U ? cp_geom_mesh_add(mesh, &shape) : status;
    }
    return status;
}

bool cp_measure_leaves_area(const CpGeomMesh *mesh, int32_t part, const CpBoardBox *area)
{
    const CpBoardBox inner = cp_measure_larger_box(*area, -1);
    bool leaves = false;
    for (uint32_t i = 0U; !leaves && i < 3U * mesh->triangle_count; ++i) {
        const CpGeomEdge edge = {(int32_t)(i / 3U), (int32_t)(i % 3U)};
        leaves = (bool)(mesh->triangles[edge.triangle].part == part
                        && !cp_measure_box_has(inner, cp_geom_tri_side(mesh, edge).from));
    }
    return leaves;
}
