#include "geom_board.h"
#include "geom_mesh.h"

/* Positions on a line a little inside the edge of a pad or via, for a path that starts at the
 * edge. Each shape of the pad has its own line. */

static const double pi = 3.14159265358979323846;
/* The mesh of a round pad is up to CP_GEOM_ROUND_ERROR_NM smaller than the pad. */
static const double inside = (double)CP_GEOM_ROUND_ERROR_NM + (double)CP_GEOM_GRID_ERROR_NM;

enum {
    POSITIONS_MIN = 8
};

/* The edge of a shape: a closed line of points, and all around it the distance
 * out. A track goes forward and back. When out is negative, the line around the edge
 * is in the shape, and has no arcs at the corners. */
typedef struct {
    const CpBoardPoint *points;
    uint32_t count;
    bool backwards;
    double out;
} Edge;

typedef struct {
    double x;
    double y;
} Vector;

/* The line around a shape, with the distance out from its edge. The last point is
 * connected to the first one. */
typedef struct {
    CpBoardPoint *points;
    uint32_t capacity;
    uint32_t count;
    double out;
    double length;
} Line;

static CpGeomSide side_at(const Edge *edge, uint32_t index)
{
    const uint32_t count = edge->count > 0U ? edge->count : 1U;
    const uint32_t first = index % count;
    const uint32_t second = (index + 1U) % count;
    const uint32_t last = count - 1U;
    const CpGeomSide side = {
        edge->points[edge->backwards ? last - first : first],
        edge->points[edge->backwards ? last - second : second]};
    return side;
}

/* The direction out of the shape, with the length 1. The side has a length. */
static Vector normal_of(CpGeomSide side)
{
    const double size = cp_geom_span(side);
    const Vector normal = {
        ((double)side.to.y - (double)side.from.y) / size,
        ((double)side.from.x - (double)side.to.x) / size};
    return normal;
}

/* The angle between two sides of the edge. It is 0 where the edge bends to the inside. */
static double bend_between(Vector first, Vector second)
{
    const double turn = first.x * second.y - first.y * second.x;
    const double same = first.x * second.x + first.y * second.y;
    return same < 0.0 && fabs(turn) < 1e-9 ? pi : fmax(atan2(turn, same), 0.0);
}

static CpBoardPoint point_out(CpBoardPoint from, Vector way, double distance)
{
    const CpBoardPoint point = {
        (int32_t)cp_geom_round((double)from.x + way.x * distance),
        (int32_t)cp_geom_round((double)from.y + way.y * distance)};
    return point;
}

/* ---- The line around a shape -------------------------------------------------- */

static bool add_point(Line *line, CpBoardPoint point)
{
    if (line->count >= line->capacity) {
        return false;
    }
    line->points[line->count] = point;
    line->count++;
    return true;
}

/* A part of a circle around a point, from the direction way. */
static bool add_arc(Line *line, CpBoardPoint middle, Vector way, double angle)
{
    if (!(line->out > 0.0)) {
        return true;
    }
    const double sides = (double)cp_geom_round_sides(line->out);
    const uint32_t steps = (uint32_t)ceil(sides * angle / (2.0 * pi));
    bool done = true;
    for (uint32_t i = 1U; done && i <= steps; ++i) {
        const double turn = angle * (double)i / (double)steps;
        const Vector next = {
            way.x * cos(turn) - way.y * sin(turn), way.x * sin(turn) + way.y * cos(turn)};
        done = add_point(line, point_out(middle, next, line->out));
    }
    return done;
}

/* The outline of a pad can have the same point two times. A side without a length has
 * no direction, so the line does not use it. */
static bool draw_line(Line *line, const Edge *edge)
{
    const Vector right = {1.0, 0.0};
    Vector before = right;
    line->count = 0U;
    line->out = edge->out;
    bool dot = true; /* A round pad can be an outline with only one place. */
    for (uint32_t i = 0U; i < edge->count; ++i) {
        const CpGeomSide side = side_at(edge, i);
        dot = (bool)(dot && cp_geom_is_point(side));
        before = cp_geom_is_point(side) ? before : normal_of(side);
    }
    bool done = !dot
        || (add_point(line, point_out(edge->points[0], right, line->out))
            && add_arc(line, edge->points[0], right, 2.0 * pi));
    for (uint32_t i = 0U; done && i < edge->count; ++i) {
        const CpGeomSide side = side_at(edge, i);
        if (!cp_geom_is_point(side)) {
            const Vector normal = normal_of(side);
            const double angle = bend_between(before, normal);
            done = add_arc(line, side.from, before, angle)
                && add_point(line, point_out(side.from, normal, line->out))
                && add_point(line, point_out(side.to, normal, line->out));
            before = normal;
        }
    }
    line->length = 0.0;
    for (uint32_t i = 0U; i < line->count; ++i) {
        const CpGeomSide side = {line->points[i], line->points[(i + 1U) % line->count]};
        line->length += cp_geom_span(side);
    }
    return done;
}

/* The point at a length from the first point. */
static CpBoardPoint point_on(const Line *line, double length)
{
    double left = length < 0.0 ? length + line->length : length;
    left = left > line->length ? left - line->length : left;
    for (uint32_t i = 0U; i < line->count; ++i) {
        const CpGeomSide side = {line->points[i], line->points[(i + 1U) % line->count]};
        const double size = cp_geom_span(side);
        if (left < size) {
            return cp_geom_at(side, left / size);
        }
        left -= size;
    }
    return line->points[0];
}

/* ---- One shape ---------------------------------------------------------------- */

/* One edge of a shape: its outline, or one of its lines. */
typedef struct {
    CpBoardPoint ends[2];
    Edge edge;
} ShapeEdge;

static uint32_t edge_count(const CpGeomShape *shape)
{
    return shape->filled ? 1U : cp_geom_side_count(shape);
}

/* more is the distance from the edge of the copper. */
static void edge_of(const CpGeomShape *shape, uint32_t index, ShapeEdge *result, double more)
{
    const CpGeomSide side = cp_geom_shape_side(shape, index);
    const double out = (double)shape->radius + more;
    const Edge outline = {
        shape->points, shape->count, cp_geom_direction(shape->points, shape->count) < 0, out};
    const Edge line = {result->ends, cp_geom_is_point(side) ? 1U : 2U, false, fmax(out, 0.0)};
    result->ends[0] = side.from;
    result->ends[1] = side.to;
    result->edge = shape->filled ? outline : line;
}

typedef struct {
    CpGeomRim *rim;
    Line line;
    uint32_t layer;
    double length;  /* The lines of all shapes of the pad together. */
    double spacing; /* The largest one. 0 for the calculation of the length. */
    bool places;    /* Add the positions, not only the length. */
} Rim;

static CpGeomStatus add_rim(Rim *work, const Edge *edge)
{
    CpGeomRim *rim = work->rim;
    if (!draw_line(&work->line, edge)) {
        return CP_GEOM_FULL;
    }
    const double length = work->line.length;
    if (!work->places) {
        work->length += length;
        return CP_GEOM_OK;
    }
    const double share = work->length > 0.0 ? length / work->length : 1.0;
    const uint32_t count =
        (uint32_t)fmax((double)POSITIONS_MIN, floor(0.5 * share * (double)rim->capacity));
    if (count > rim->capacity - rim->count) {
        return CP_GEOM_FULL;
    }
    for (uint32_t i = 0U; i < count; ++i) {
        const double at = length * ((double)i + 0.5) / (double)count;
        const CpGeomPort port = {point_on(&work->line, at), work->layer, 0};
        rim->ports[rim->count] = port;
        rim->count++;
    }
    work->spacing = fmax(work->spacing, length / (double)count);
    return CP_GEOM_OK;
}

static CpGeomStatus add_rims(Rim *work, const CpGeomShape *shape)
{
    CpGeomStatus status = CP_GEOM_OK;
    for (uint32_t i = 0U; status == CP_GEOM_OK && i < edge_count(shape); ++i) {
        ShapeEdge part;
        edge_of(shape, i, &part, -inside);
        status = add_rim(work, &part.edge);
    }
    return status;
}

CpGeomStatus cp_geom_board_rim(const CpBoardIndex *index, CpBoardRef ref, CpBoardLayer layer,
                               CpGeomShapes *list, CpGeomRim *rim)
{
    cp_geom_shapes_clear(list);
    CpGeomStatus status = cp_geom_board_shapes(index, ref, layer, list);
    const Line line = {
        list->points + list->point_count, list->point_capacity - list->point_count, 0U, 0.0,
        0.0};
    Rim work = {rim, line, layer, 0.0, 0.0, false};
    rim->count = 0U;
    for (uint32_t pass = 0U; pass < 2U; ++pass) {
        work.places = (bool)(pass == 1U);
        for (uint32_t i = 0U; status == CP_GEOM_OK && i < list->shape_count; ++i) {
            status = add_rims(&work, &list->shapes[i]);
        }
    }
    rim->error = (int64_t)ceil(0.5 * work.spacing + 2.0 * inside);
    return status;
}
