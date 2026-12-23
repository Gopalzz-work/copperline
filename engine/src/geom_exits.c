#include "geom_board.h"
#include "geom_math.h"

/* The places where copper leaves a pad.
 *
 * Positions with equal distances go around each shape of the pad, a little outside
 * its edge. Copper at such a position is not copper of the pad. */

static const double pi = 3.14159265358979323846;
/* The mesh of a round pad is up to CP_GEOM_ROUND_ERROR_NM smaller than the pad. */
static const double outside = 2.0 * (double)CP_GEOM_ROUND_ERROR_NM;

enum {
    POSITIONS_MIN = 8,
    POSITIONS_MAX = 64
};

/* The edge of a shape: a closed line of points, and all around it the distance
 * out. A track goes forward and back. */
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

typedef struct {
    const CpGeomMesh *mesh;
    const CpGeomShapes *pad;
    CpGeomPort *ports;
    uint32_t capacity;
    uint32_t count;
    uint32_t layer;
} Exits;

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

/* The direction out of the shape, with the length 1. It is 0 for a side without a
 * length. */
static Vector normal_of(CpGeomSide side)
{
    const double size = cp_geom_span(side);
    const Vector none = {0.0, 0.0};
    if (!(size > 0.0)) {
        return none;
    }
    const Vector normal = {
        ((double)side.to.y - (double)side.from.y) / size,
        ((double)side.from.x - (double)side.to.x) / size};
    return normal;
}

/* The angle at the end of a side. It is 0 where the edge bends to the inside. */
static double bend_at(const Edge *edge, uint32_t index)
{
    const Vector first = normal_of(side_at(edge, index));
    const Vector second = normal_of(side_at(edge, index + 1U));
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

/* The position after this distance along the edge. */
static CpBoardPoint position_at(const Edge *edge, double distance)
{
    if (edge->count == 1U) {
        const Vector way = {cos(distance / edge->out), sin(distance / edge->out)};
        return point_out(edge->points[0], way, edge->out);
    }
    double left = distance;
    for (uint32_t i = 0U; i < edge->count; ++i) {
        const CpGeomSide side = side_at(edge, i);
        const Vector normal = normal_of(side);
        const double size = cp_geom_span(side);
        if (left < size) {
            return point_out(cp_geom_at(side, left / size), normal, edge->out);
        }
        left -= size;
        const double angle = left / edge->out;
        if (angle < bend_at(edge, i)) {
            const Vector way = {
                normal.x * cos(angle) - normal.y * sin(angle),
                normal.x * sin(angle) + normal.y * cos(angle)};
            return point_out(side.to, way, edge->out);
        }
        left -= bend_at(edge, i) * edge->out;
    }
    const CpGeomSide start = side_at(edge, 0U);
    return point_out(start.from, normal_of(start), edge->out);
}

/* The position is in the copper of the pad. */
static bool is_in_pad(const CpGeomShapes *pad, CpBoardPoint point)
{
    for (uint32_t i = 0U; i < pad->shape_count; ++i) {
        int64_t depth = -1;
        if (cp_geom_depth(&pad->shapes[i], point, &depth) == CP_GEOM_OK && depth >= 0) {
            return true;
        }
    }
    return false;
}

static CpGeomStatus add_exit(Exits *exits, CpBoardPoint point)
{
    int32_t part = 0;
    if (!cp_geom_in_range(point) || is_in_pad(exits->pad, point)) {
        return CP_GEOM_OK;
    }
    const CpGeomStatus status = cp_geom_part_at(exits->mesh, point, &part);
    if (status != CP_GEOM_OK || part <= 0) {
        return status;
    }
    if (exits->count >= exits->capacity) {
        return CP_GEOM_FULL;
    }
    const CpGeomPort port = {point, exits->layer};
    exits->ports[exits->count] = port;
    exits->count++;
    return CP_GEOM_OK;
}

/* Go around one edge. For a rectangle, the area divided by half of the length of
 * the edge is not larger than its width. */
static CpGeomStatus go_around(Exits *exits, const Edge *edge)
{
    double length = 0.0;
    double area = 0.0;
    for (uint32_t i = 0U; edge->count > 1U && i < edge->count; ++i) {
        const CpGeomSide side = side_at(edge, i);
        length += cp_geom_span(side) + bend_at(edge, i) * edge->out;
        area += cp_geom_span(side) * edge->out
            + 0.5 * (double)cp_geom_side_of((CpGeomSide){edge->points[0], side.from}, side.to);
    }
    length = edge->count > 1U ? length : 2.0 * pi * edge->out;
    area += pi * edge->out * edge->out;
    const double wanted = fmax((double)POSITIONS_MIN, 0.5 * length * length / area);
    const uint32_t count = (uint32_t)ceil(fmin(wanted, (double)POSITIONS_MAX));
    CpGeomStatus status = CP_GEOM_OK;
    for (uint32_t i = 0U; status == CP_GEOM_OK && i < count; ++i) {
        const double distance = length * ((double)i + 0.5) / (double)count;
        status = add_exit(exits, position_at(edge, distance));
    }
    return status;
}

static CpGeomStatus add_exits(Exits *exits, const CpGeomShape *shape)
{
    const double out = (double)shape->radius + outside;
    if (shape->filled) {
        const Edge edge = {
            shape->points, shape->count,
            cp_geom_direction(shape->points, shape->count) < 0, out};
        return go_around(exits, &edge);
    }
    CpGeomStatus status = CP_GEOM_OK;
    for (uint32_t i = 0U; status == CP_GEOM_OK && i < cp_geom_side_count(shape); ++i) {
        const CpGeomSide side = cp_geom_shape_side(shape, i);
        const CpBoardPoint points[2] = {side.from, side.to};
        const Edge edge = {points, cp_geom_is_point(side) ? 1U : 2U, false, out};
        status = go_around(exits, &edge);
    }
    return status;
}

CpGeomStatus cp_geom_board_exits(const CpBoardIndex *index, CpBoardRef ref,
                                 const CpGeomMesh *meshes, CpGeomShapes *list,
                                 CpGeomPort *ports, uint32_t capacity, uint32_t *count)
{
    CpGeomStatus status = cp_geom_board_ports(index, ref, list, ports, capacity, count);
    const uint32_t middles = *count;
    for (uint32_t i = 0U; status == CP_GEOM_OK && i < middles; ++i) {
        const uint32_t layer = ports[i].layer;
        Exits exits = {&meshes[layer], list, ports, capacity, *count, layer};
        cp_geom_shapes_clear(list);
        status = cp_geom_board_shapes(index, ref, (CpBoardLayer)layer, list);
        for (uint32_t j = 0U; status == CP_GEOM_OK && j < list->shape_count; ++j) {
            status = add_exits(&exits, &list->shapes[j]);
        }
        *count = exits.count;
    }
    return status;
}
