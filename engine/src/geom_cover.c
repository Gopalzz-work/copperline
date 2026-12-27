#include "geom_mesh.h"

/* Questions about the copper of one finished mesh. */

/* The next triangle around a point that is a corner of this one. After some steps, the first
 * triangle comes again. Areas that only touch there have a vertex each, so compare the
 * position. */
static int32_t next_around(const CpGeomMesh *mesh, int32_t index, CpBoardPoint point)
{
    for (int32_t i = 0; i < 3; ++i) {
        const CpBoardPoint at = mesh->vertices[mesh->triangles[index].vertex[i]].at;
        if (at.x == point.x && at.y == point.y) {
            return mesh->triangles[index].next[cp_geom_before(i)];
        }
    }
    return CP_GEOM_NONE;
}

int32_t cp_geom_tri_best(const CpGeomMesh *mesh, CpBoardPoint point)
{
    return cp_geom_tri_best_from(mesh, CP_GEOM_NONE, point);
}

int32_t cp_geom_tri_best_from(const CpGeomMesh *mesh, int32_t near, CpBoardPoint point)
{
    const int32_t first = cp_geom_tri_find_from(mesh, near, point);
    int32_t index = first;
    int32_t best = index;
    bool corner = false;
    for (int32_t i = 0; i < 3; ++i) {
        CpGeomEdge edge = {index, i};
        CpGeomSide side = cp_geom_tri_side(mesh, edge);
        int32_t next = mesh->triangles[index].next[i];
        if (cp_geom_side_of(side, point) == 0 && next >= 0
            && mesh->triangles[next].part > mesh->triangles[best].part) {
            best = next;
        }
        corner = (bool)(corner || (side.from.x == point.x && side.from.y == point.y));
    }
    for (uint32_t i = 0U; corner && index >= 0 && i < mesh->triangle_count; ++i) {
        best = mesh->triangles[index].part > mesh->triangles[best].part ? index : best;
        index = next_around(mesh, index, point);
        corner = (bool)(index != first);
    }
    return best;
}

static int32_t part_at(const CpGeomMesh *mesh, CpBoardPoint point)
{
    return mesh->triangles[cp_geom_tri_best(mesh, point)].part;
}

CpGeomStatus cp_geom_part_at(const CpGeomMesh *mesh, CpBoardPoint point,
                             int32_t *part)
{
    if (mesh->status != CP_GEOM_OK) {
        return mesh->status;
    }
    if (part == NULL) {
        return CP_GEOM_BAD_INPUT;
    }
    if (!cp_geom_in_range(point)) {
        return CP_GEOM_OUT_OF_RANGE;
    }
    *part = part_at(mesh, point);
    return CP_GEOM_OK;
}

/* ---- Distances ----------------------------------------------------------- */

/* The edges that count. closed is NULL, or it has one entry for each hole: the edge of a
 * hole with an entry other than 0 does not count. */
typedef struct {
    bool outer;
    const uint8_t *closed;
} Want;

static bool is_closed(const uint8_t *closed, int32_t part)
{
    return (bool)(closed != NULL && part < 0 && closed[-(part + 1)] != 0U);
}

/* The part on the other side of an edge: 0 or a hole. */
static int32_t part_beside(const CpGeomMesh *mesh, CpGeomEdge edge)
{
    const int32_t next = mesh->triangles[edge.triangle].next[edge.side];
    return next < 0 ? 0 : mesh->triangles[next].part;
}

static bool is_edge(const CpGeomMesh *mesh, CpGeomEdge edge, Want want)
{
    const CpGeomTriangle *triangle = &mesh->triangles[edge.triangle];
    if (triangle->part <= 0 || triangle->turn[edge.side] == 0) {
        return false;
    }
    const int32_t beside = part_beside(mesh, edge);
    return (bool)((!want.outer || beside == 0) && !is_closed(want.closed, beside));
}

/* The space between the box of a shape and an edge. */
static int64_t box_space(const CpBoardBox *box, CpGeomSide side)
{
    int64_t left = (int64_t)box->min.x - (side.from.x > side.to.x ? side.from.x : side.to.x);
    int64_t right = (int64_t)(side.from.x < side.to.x ? side.from.x : side.to.x) - box->max.x;
    int64_t low = (int64_t)box->min.y - (side.from.y > side.to.y ? side.from.y : side.to.y);
    int64_t high = (int64_t)(side.from.y < side.to.y ? side.from.y : side.to.y) - box->max.y;
    int64_t x = left > right ? left : right;
    int64_t y = low > high ? low : high;
    return x > y ? x : y;
}

/* The nearest edge of the copper. distance is -1 when there is none. beside is the part on
 * its other side. */
static CpGeomGap nearest_edge(const CpGeomMesh *mesh, const CpGeomShape *shape, Want want,
                              int32_t *beside)
{
    CpGeomGap best = {-1, {0, 0}, {0, 0}};
    CpBoardBox box = {{0, 0}, {0, 0}};
    (void)cp_geom_box(shape, &box);
    for (uint32_t i = 0U; i < 3U * mesh->triangle_count && best.distance != 0; ++i) {
        CpGeomEdge edge = {(int32_t)(i / 3U), (int32_t)(i % 3U)};
        if (!is_edge(mesh, edge, want)) {
            continue;
        }
        CpGeomSide side = cp_geom_tri_side(mesh, edge);
        if (best.distance > 0 && box_space(&box, side) >= best.distance) {
            continue;
        }
        const CpBoardPoint points[2] = {side.from, side.to};
        const CpGeomShape line = {points, 2U, 0, false};
        CpGeomGap gap = {0, {0, 0}, {0, 0}};
        if (cp_geom_distance(shape, &line, &gap) == CP_GEOM_OK
            && (best.distance < 0 || gap.distance < best.distance)) {
            best = gap;
            *beside = part_beside(mesh, edge);
        }
    }
    return best;
}

CpGeomStatus cp_geom_mesh_distance(const CpGeomMesh *mesh, const CpGeomShape *shape,
                                   CpGeomGap *gap)
{
    if (mesh->status != CP_GEOM_OK) {
        return mesh->status;
    }
    CpGeomStatus status = cp_geom_shape_check(shape);
    if (status != CP_GEOM_OK || gap == NULL) {
        return status != CP_GEOM_OK ? status : CP_GEOM_BAD_INPUT;
    }
    if (mesh->piece_count == 0U) {
        return CP_GEOM_NOT_CONNECTED;
    }
    if (part_at(mesh, shape->points[0]) > 0) {
        gap->distance = 0;
        gap->from = shape->points[0];
        gap->to = shape->points[0];
        return CP_GEOM_OK;
    }
    const Want any = {false, NULL};
    int32_t beside = 0;
    *gap = nearest_edge(mesh, shape, any, &beside);
    return CP_GEOM_OK;
}

CpGeomStatus cp_geom_edge_distance(const CpGeomMesh *mesh, const CpGeomShape *shape,
                                   CpGeomEdgeKind kind, CpGeomGap *gap)
{
    if (mesh->status != CP_GEOM_OK) {
        return mesh->status;
    }
    CpGeomStatus status = cp_geom_shape_check(shape);
    if (status != CP_GEOM_OK || gap == NULL) {
        return status != CP_GEOM_OK ? status : CP_GEOM_BAD_INPUT;
    }
    const Want any = {false, NULL};
    const Want outer = {true, NULL};
    int32_t beside = 0;
    CpGeomGap best = nearest_edge(mesh, shape, any, &beside);
    if (best.distance != 0 && part_at(mesh, shape->points[0]) <= 0) {
        return CP_GEOM_OFF_COPPER;
    }
    if (kind == CP_GEOM_EDGE_OUTER) {
        best = nearest_edge(mesh, shape, outer, &beside);
    }
    *gap = best;
    return CP_GEOM_OK;
}

CpGeomStatus cp_geom_plane_edge(const CpGeomMesh *mesh, const CpGeomShape *shape,
                                const uint8_t *closed, CpGeomGap *gap, int32_t *beside)
{
    if (mesh->status != CP_GEOM_OK) {
        return mesh->status;
    }
    CpGeomStatus status = cp_geom_shape_check(shape);
    if (status != CP_GEOM_OK || gap == NULL || beside == NULL) {
        return status != CP_GEOM_OK ? status : CP_GEOM_BAD_INPUT;
    }
    if (mesh->piece_count == 0U) {
        return CP_GEOM_NOT_CONNECTED;
    }
    const int32_t part = part_at(mesh, shape->points[0]);
    if (part <= 0 && !is_closed(closed, part)) {
        const CpGeomGap none = {0, shape->points[0], shape->points[0]};
        *gap = none;
        *beside = part;
        return CP_GEOM_OK;
    }
    const Want want = {false, closed};
    *gap = nearest_edge(mesh, shape, want, beside);
    return CP_GEOM_OK;
}

/* ---- Openings ------------------------------------------------------------ */

/* The state of a walk along a line of points. */
typedef struct {
    const CpGeomMesh *mesh;
    CpGeomCover *cover;
    CpGeomOpening opening;
    double opening_length;
    double open_length;
    bool open;
} Walk;

/* The side where a line leaves a triangle. A corner on the line counts as left
 * of it, so exactly one side has its first corner right and its second corner
 * left. CP_GEOM_NONE when the line does not go through the triangle. */
static int32_t exit_side(const CpGeomMesh *mesh, CpGeomSide line, int32_t triangle)
{
    for (int32_t i = 0; i < 3; ++i) {
        CpGeomEdge edge = {triangle, i};
        CpGeomSide side = cp_geom_tri_side(mesh, edge);
        if (cp_geom_side_of(line, side.from) < 0 && cp_geom_side_of(line, side.to) >= 0) {
            return i;
        }
    }
    return CP_GEOM_NONE;
}

/* The start of a line can be on a corner or a side, and the line can go into
 * another triangle there. Look at the triangles around it. */
static int32_t first_triangle(const CpGeomMesh *mesh, CpGeomSide line)
{
    const int32_t first = cp_geom_tri_find(mesh, line.from);
    int32_t index = first;
    if (exit_side(mesh, line, index) >= 0) {
        return index;
    }
    bool corner = false;
    for (int32_t i = 0; i < 3; ++i) {
        CpGeomEdge edge = {index, i};
        CpGeomSide side = cp_geom_tri_side(mesh, edge);
        int32_t next = mesh->triangles[index].next[i];
        if (cp_geom_side_of(side, line.from) == 0 && next >= 0
            && exit_side(mesh, line, next) >= 0) {
            return next;
        }
        corner = (bool)(corner || (side.from.x == line.from.x && side.from.y == line.from.y));
    }
    for (uint32_t i = 0U; corner && index >= 0 && i < mesh->triangle_count; ++i) {
        if (exit_side(mesh, line, index) >= 0) {
            return index;
        }
        index = next_around(mesh, index, line.from);
        corner = (bool)(index != first);
    }
    return CP_GEOM_NONE;
}

static void close_opening(Walk *walk)
{
    CpGeomCover *cover = walk->cover;
    if (!walk->open) {
        return;
    }
    walk->open = false;
    walk->opening.length = cp_geom_round(walk->opening_length);
    if (walk->opening.length == 0) {
        return;
    }
    walk->open_length += walk->opening_length;
    if (cover->count < cover->capacity) {
        cover->openings[cover->count] = walk->opening;
    }
    cover->count++;
}

/* The line is in a triangle with this part, from low to high as a part of its
 * length. */
typedef struct {
    double low;
    double high;
    int32_t part;
} Stretch;

static void add_stretch(Walk *walk, CpGeomSide line, Stretch stretch)
{
    if (stretch.part > 0) {
        if (stretch.high > stretch.low) {
            close_opening(walk);
        }
        return;
    }
    if (!walk->open) {
        walk->open = true;
        walk->opening_length = 0.0;
        walk->opening.part = stretch.part;
        walk->opening.from = cp_geom_at(line, stretch.low);
    }
    walk->opening.to = cp_geom_at(line, stretch.high);
    walk->opening_length += (stretch.high - stretch.low) * cp_geom_span(line);
}

/* The copper beneath a line in a triangle. A line on the edge of the copper is on
 * the copper, in each direction. */
static int32_t part_below(const CpGeomMesh *mesh, CpGeomSide line, int32_t index)
{
    const CpGeomTriangle *triangle = &mesh->triangles[index];
    int32_t part = triangle->part;
    for (int32_t i = 0; i < 3; ++i) {
        CpGeomEdge edge = {index, i};
        CpGeomSide side = cp_geom_tri_side(mesh, edge);
        int32_t next = triangle->next[i];
        if (next >= 0 && mesh->triangles[next].part > part
            && cp_geom_side_of(line, side.from) == 0 && cp_geom_side_of(line, side.to) == 0) {
            part = mesh->triangles[next].part;
        }
    }
    return part;
}

static bool walk_line(Walk *walk, CpGeomSide line)
{
    const CpGeomMesh *mesh = walk->mesh;
    int32_t index = first_triangle(mesh, line);
    double low = 0.0;
    for (uint32_t i = 0U; index >= 0 && i <= mesh->triangle_count; ++i) {
        CpGeomEdge edge = {index, exit_side(mesh, line, index)};
        if (edge.side < 0) {
            return false;
        }
        CpGeomSide side = cp_geom_tri_side(mesh, edge);
        double start = (double)cp_geom_side_of(side, line.from);
        double end = (double)cp_geom_side_of(side, line.to);
        bool last = (bool)(end >= 0.0);
        double high = last ? 1.0 : start / (start - end);
        high = high > low ? high : low;
        Stretch stretch = {low, high, part_below(mesh, line, index)};
        add_stretch(walk, line, stretch);
        if (last) {
            return true;
        }
        low = high;
        index = mesh->triangles[index].next[edge.side];
    }
    return false;
}

CpGeomStatus cp_geom_cover(const CpGeomMesh *mesh, const CpBoardPoint *points,
                           uint32_t count, CpGeomCover *cover)
{
    const CpGeomShape shape = {points, count, 0, false};
    if (mesh->status != CP_GEOM_OK) {
        return mesh->status;
    }
    CpGeomStatus status = cp_geom_length(points, count, &cover->length);
    if (status != CP_GEOM_OK) {
        return status;
    }
    if (cover->length == 0 || (cover->capacity > 0U && cover->openings == NULL)) {
        return CP_GEOM_BAD_INPUT;
    }
    Walk walk = {.mesh = mesh, .cover = cover};
    cover->count = 0U;
    cover->open_length = 0;
    for (uint32_t i = 1U; i < count; ++i) {
        CpGeomSide line = cp_geom_shape_side(&shape, i - 1U);
        if (!cp_geom_is_point(line) && !walk_line(&walk, line)) {
            return CP_GEOM_LIMIT;
        }
    }
    close_opening(&walk);
    cover->open_length = cp_geom_round(walk.open_length);
    return cover->count > cover->capacity ? CP_GEOM_CUT : CP_GEOM_OK;
}
