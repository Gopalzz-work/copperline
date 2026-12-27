#include <math.h>
#include "geom_mesh.h"

/* The copper of a mesh without a rectangle.
 *
 * Two corners of a triangle stay connected in it if the rectangle does not divide the triangle. Both are convex, so the
 * rectangle divides the triangle only if it touches its border at more than one place. Two sides that it touches at
 * their common corner are one place. Then only the corners of a side that it does not touch stay connected. */

/* The part of the side between these two places, in one direction. */
static bool cut_range(double from, double step, double low, double high, double range[2])
{
    if (step == 0.0) {
        return (bool)(from >= low && from <= high);
    }
    const double one = (low - from) / step;
    const double two = (high - from) / step;
    const double first = one < two ? one : two;
    const double last = one < two ? two : one;
    range[0] = first > range[0] ? first : range[0];
    range[1] = last < range[1] ? last : range[1];
    return (bool)(range[0] <= range[1]);
}

static bool touches_side(CpGeomSide side, CpBoardBox box)
{
    double range[2] = {0.0, 1.0};
    return (bool)(cut_range((double)side.from.x, (double)side.to.x - (double)side.from.x, (double)box.min.x,
                            (double)box.max.x, range)
                  && cut_range((double)side.from.y, (double)side.to.y - (double)side.from.y, (double)box.min.y,
                               (double)box.max.y, range));
}

static bool is_inside(CpBoardPoint at, CpBoardBox box)
{
    return (bool)(at.x >= box.min.x && at.x <= box.max.x && at.y >= box.min.y && at.y <= box.max.y);
}

static int32_t root_of(int32_t *groups, int32_t vertex)
{
    while (groups[vertex] != vertex) {
        groups[vertex] = groups[groups[vertex]];
        vertex = groups[vertex];
    }
    return vertex;
}

static void join(int32_t *groups, int32_t one, int32_t two)
{
    const int32_t first = root_of(groups, one);
    const int32_t second = root_of(groups, two);
    groups[first > second ? first : second] = first > second ? second : first;
}

static void join_triangle(const CpGeomMesh *mesh, int32_t index, CpBoardBox box, int32_t *groups)
{
    const CpGeomTriangle *triangle = &mesh->triangles[index];
    bool side[3];
    bool inside[3];
    int32_t places = 0;
    for (int32_t i = 0; i < 3; ++i) {
        side[i] = touches_side(cp_geom_tri_side(mesh, (CpGeomEdge){index, i}), box);
        inside[i] = is_inside(mesh->vertices[triangle->vertex[i]].at, box);
        places += side[i] ? 1 : 0;
    }
    for (int32_t i = 0; i < 3; ++i) {
        places -= inside[i] ? 1 : 0; /* Its two sides are one place. */
    }
    for (int32_t i = 0; i < 3; ++i) {
        const int32_t next = cp_geom_after(i);
        if (!inside[i] && !inside[next] && (places <= 1 || !side[i])) {
            join(groups, triangle->vertex[i], triangle->vertex[next]);
        }
    }
}

void cp_geom_cut(const CpGeomMesh *mesh, CpBoardBox box, int32_t *groups)
{
    for (uint32_t i = 0U; i < mesh->vertex_count; ++i) {
        groups[i] = (int32_t)i;
    }
    for (uint32_t i = 0U; i < mesh->triangle_count; ++i) {
        if (mesh->triangles[i].part > 0) {
            join_triangle(mesh, (int32_t)i, box, groups);
        }
    }
}

int32_t cp_geom_cut_group(const CpGeomMesh *mesh, CpBoardBox box, int32_t *groups, CpBoardPoint at)
{
    const int32_t index = is_inside(at, box) ? CP_GEOM_NONE : cp_geom_tri_best(mesh, at);
    int32_t found = CP_GEOM_NONE;
    if (index < 0 || mesh->triangles[index].part <= 0) {
        return CP_GEOM_NONE;
    }
    for (int32_t i = 0; i < 3; ++i) {
        const int32_t vertex = mesh->triangles[index].vertex[i];
        const CpBoardPoint corner = mesh->vertices[vertex].at;
        const CpGeomSide way = {at, corner};
        found = found < 0 && !touches_side(way, box) ? root_of(groups, vertex) : found;
    }
    return found;
}

/* The group of all corners of the triangle that are not in the box, or CP_GEOM_NONE if the box divides it. */
static int32_t group_of(const CpGeomMesh *mesh, int32_t index, CpBoardBox box, int32_t *groups)
{
    const CpGeomTriangle *triangle = &mesh->triangles[index];
    int32_t found = CP_GEOM_NONE;
    bool divided = false;
    for (int32_t i = 0; i < 3; ++i) {
        if (!is_inside(mesh->vertices[triangle->vertex[i]].at, box)) {
            const int32_t group = root_of(groups, triangle->vertex[i]);
            divided = (bool)(divided || (found >= 0 && group != found));
            found = group;
        }
    }
    return divided ? CP_GEOM_NONE : found;
}

static double double_area(const CpGeomMesh *mesh, int32_t index)
{
    const CpBoardPoint third = mesh->vertices[mesh->triangles[index].vertex[2]].at;
    return fabs((double)cp_geom_side_of(cp_geom_tri_side(mesh, (CpGeomEdge){index, 0}), third));
}

/* If one group has more than a half, it stays after each other group took away as much as it has itself. */
static int32_t possible_largest(const CpGeomMesh *mesh, CpBoardBox box, int32_t *groups, int32_t part)
{
    int32_t best = CP_GEOM_NONE;
    double left = 0.0;
    for (int32_t i = 0; i < (int32_t)mesh->triangle_count; ++i) {
        if (mesh->triangles[i].part != part) {
            continue;
        }
        const double area = double_area(mesh, i);
        const int32_t group = group_of(mesh, i, box, groups);
        const bool more = (bool)(group != best && left < area);
        left = group == best ? left + area : fabs(left - area);
        best = more ? group : best;
    }
    return best;
}

int32_t cp_geom_cut_largest(const CpGeomMesh *mesh, CpBoardBox box, int32_t *groups, int32_t part)
{
    const int32_t best = possible_largest(mesh, box, groups, part);
    double own = 0.0;
    double all = 0.0;
    for (int32_t i = 0; i < (int32_t)mesh->triangle_count; ++i) {
        const double area = mesh->triangles[i].part == part ? double_area(mesh, i) : 0.0;
        all += area;
        own += area > 0.0 && group_of(mesh, i, box, groups) == best ? area : 0.0;
    }
    return own > 0.5 * all ? best : CP_GEOM_NONE;
}
