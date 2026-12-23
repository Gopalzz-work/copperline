#include "dsn_build.h"
#include "ses_geom.h"

/* The outline of the board for the router. KiCad joins the lines and arcs of the
 * layer "Edge.Cuts" when their ends are near each other. */

enum {
    JOIN_NM = 10000,
    /* The time grows with the square of this number. */
    MAX_EDGES = 16384
};

typedef struct {
    CpDsnBuild *build;
    CpBoardLayer layer;
    unsigned char *used;
} Edges;

/* The ends of a line, arc or curve. */
static CpBoardPoint end_of(const Edges *edges, uint32_t shape, bool last)
{
    const CpBoardIndex *index = edges->build->index;
    const CpBoardShape *item = &index->shapes[shape];
    return index->points[item->first_point + (last ? item->point_count - 1U : 0U)];
}

static double square(CpBoardPoint a, CpBoardPoint b)
{
    double x = (double)a.x - (double)b.x;
    double y = (double)a.y - (double)b.y;
    return x * x + y * y;
}

static bool is_open_shape(const CpBoardShape *shape)
{
    return (bool)(shape->kind == CP_BOARD_SHAPE_LINE || shape->kind == CP_BOARD_SHAPE_ARC
                  || shape->kind == CP_BOARD_SHAPE_CURVE);
}

/* Find the free line with the nearest end. */
static uint32_t next_edge(const Edges *edges, CpBoardPoint from, bool *reverse)
{
    const CpBoardIndex *index = edges->build->index;
    double best = (double)JOIN_NM * (double)JOIN_NM;
    uint32_t found = CP_BOARD_NONE;
    for (uint32_t i = 0U; i < index->counts.shapes; ++i) {
        if (edges->used[i] != 0U || index->shapes[i].layer != edges->layer
            || !is_open_shape(&index->shapes[i])) {
            continue;
        }
        double start = square(from, end_of(edges, i, false));
        double end = square(from, end_of(edges, i, true));
        double nearest = start <= end ? start : end;
        if (nearest < best || (nearest <= best && found == CP_BOARD_NONE)) {
            best = nearest;
            found = i;
            *reverse = (bool)(end < start);
        }
    }
    return found;
}

/* Add a line, arc or curve to the open path. */
static void add_edge(const Edges *edges, uint32_t shape, bool reverse)
{
    const CpBoardIndex *index = edges->build->index;
    const CpBoardShape *item = &index->shapes[shape];
    const CpBoardPoint *points = &index->points[item->first_point];
    CpBoardPoint turned[4] = {{0, 0}, {0, 0}, {0, 0}, {0, 0}};
    uint32_t count = item->kind == CP_BOARD_SHAPE_LINE ? 2U : 4U;
    count = item->kind == CP_BOARD_SHAPE_ARC ? 3U : count;
    for (uint32_t i = 0U; i < count; ++i) {
        turned[i] = points[reverse ? count - 1U - i : i];
    }
    if (item->kind == CP_BOARD_SHAPE_ARC) {
        cp_dsn_path_arc(edges->build, turned);
    } else if (item->kind == CP_BOARD_SHAPE_CURVE) {
        cp_dsn_path_curve(edges->build, turned);
    } else {
        cp_dsn_path_line(edges->build, turned[1]);
    }
}

static bool put_contour(CpDsnBuild *build)
{
    CpDsnContour contour = {build->path.first, cp_dsn_path_corners(build), true};
    cp_dsn_put(build, CP_DSN_LIST_CONTOURS, &contour);
    return (bool)(contour.point_count >= 3U);
}

/* Follow the lines from this one until it is a closed line. */
static bool follow_edges(const Edges *edges, uint32_t first)
{
    CpBoardPoint start = end_of(edges, first, false);
    uint32_t shape = first;
    bool reverse = false;
    cp_dsn_path_start(edges->build, start);
    CpBoardPoint at = start;
    while (shape != CP_BOARD_NONE) {
        edges->used[shape] = 1U;
        add_edge(edges, shape, reverse);
        at = end_of(edges, shape, (bool)!reverse);
        shape = next_edge(edges, at, &reverse);
    }
    if (square(at, start) > (double)JOIN_NM * (double)JOIN_NM) {
        return false;
    }
    /* The last point is the first point, not a point beside it. */
    cp_dsn_path_end(edges->build);
    return put_contour(edges->build);
}

static bool all_closed(const Edges *edges)
{
    const CpBoardIndex *index = edges->build->index;
    uint32_t count = 0U;
    for (uint32_t i = 0U; i < index->counts.shapes; ++i) {
        const CpBoardShape *shape = &index->shapes[i];
        edges->used[i] = 0U;
        count += shape->layer == edges->layer ? 1U : 0U;
    }
    if (count > (uint32_t)MAX_EDGES) {
        return false;
    }
    for (uint32_t i = 0U; i < index->counts.shapes; ++i) {
        const CpBoardShape *shape = &index->shapes[i];
        if (shape->layer != edges->layer || edges->used[i] != 0U) {
            continue;
        }
        bool closed = false;
        if (is_open_shape(shape)) {
            closed = follow_edges(edges, i);
        } else {
            CpBoardShape line = *shape;
            line.fill = CP_BOARD_FILL_NONE;
            closed = (bool)(cp_dsn_graphic_path(edges->build, &line)
                            && put_contour(edges->build));
        }
        if (!closed) {
            return false;
        }
    }
    return true;
}

static bool near_origin(const CpBoardPoint *points, uint32_t count)
{
    for (uint32_t i = 0U; i < count; ++i) {
        if (points[i].x < -CP_DSN_MAX_NM || points[i].x > CP_DSN_MAX_NM
            || points[i].y < -CP_DSN_MAX_NM || points[i].y > CP_DSN_MAX_NM) {
            return false;
        }
    }
    return true;
}

/* The contour with the point that is farthest to the left can contain the
 * others. */
static uint32_t leftmost(const CpDsnContour *contours, uint32_t count,
                         const CpBoardPoint *points)
{
    uint32_t best = 0U;
    int32_t left = INT32_MAX;
    for (uint32_t i = 0U; i < count; ++i) {
        for (uint32_t k = 0U; k < contours[i].point_count; ++k) {
            int32_t x = points[contours[i].first_point + k].x;
            best = x < left ? i : best;
            left = x < left ? x : left;
        }
    }
    return best;
}

static bool is_inside(const CpDsnContour *hole, const CpDsnContour *outer,
                      const CpBoardPoint *points)
{
    for (uint32_t i = 0U; i < hole->point_count; ++i) {
        if (!cp_ses_inside(&points[outer->first_point], outer->point_count,
                           points[hole->first_point + i])) {
            return false;
        }
    }
    return true;
}

/* All other contours must be holes in the outer one. */
static bool find_outer(CpDsnBuild *build)
{
    CpDsnContour *contours = build->lists[CP_DSN_LIST_CONTOURS].bytes;
    const CpDsnList *list = &build->lists[CP_DSN_LIST_POINTS];
    const CpBoardPoint *points = cp_dsn_points(build);
    uint32_t count = build->lists[CP_DSN_LIST_CONTOURS].count;
    if (contours == NULL || points == NULL) {
        return true;
    }
    uint32_t outer = leftmost(contours, count, points);
    if (!near_origin(points, list->count)) {
        return false;
    }
    contours[outer].hole = false;
    for (uint32_t i = 0U; i < count; ++i) {
        if (i != outer && !is_inside(&contours[i], &contours[outer], points)) {
            return false;
        }
    }
    return true;
}

bool cp_dsn_edges(CpDsnBuild *build)
{
    CpBoardLayer layer = cp_board_layer_find(build->index, "Edge.Cuts");
    const Edges edges = {build, layer, build->used_shapes};
    if (layer == CP_BOARD_NO_LAYER || !all_closed(&edges)
        || build->lists[CP_DSN_LIST_CONTOURS].count == 0U || !find_outer(build)) {
        return cp_dsn_refuse(build, "invalid_route_outline",
                             "The router needs a board with one closed outline.");
    }
    return true;
}
