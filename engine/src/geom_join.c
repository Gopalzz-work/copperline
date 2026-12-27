#include "geom_mesh.h"

/* Join shapes to one area of copper.
 *
 * All outlines go counterclockwise into a first mesh, so that the area on the
 * left of each outline has a positive count. A triangle with a sum above 0 is
 * copper. An outline that can cross itself is first examined in a mesh of its
 * own, because other shapes can hide a wrong sum. The lines between copper and no
 * copper then make a second mesh. It has no line in the copper: not the outline
 * of a pad in a zone, and not the double line from a zone to its holes. */

/* Rounding can leave a gap of this height between two shapes that touch. It is
 * no gap on a board, in nanometres. The filled copper is never farther than
 * fill_nm from the copper of the shapes. */
static const double thin_nm = 3.0;
static const double fill_nm = 12.0;

/* Draw one closed line. */
typedef struct {
    CpGeomMesh *mesh;
    CpBoardPoint first;
    CpBoardPoint last;
    bool started;
} Pen;

void cp_geom_memory_reset(CpGeomMemory *memory)
{
    memory->vertices_used = 0U;
    memory->triangles_used = 0U;
    memory->lines_used = 0U;
    memory->building = false;
}

/* The arrays have a size that an index of 32 bits with a sign can count, also
 * for the three sides of each triangle. */
static bool memory_is_good(const CpGeomMemory *memory)
{
    const uint32_t most = (uint32_t)INT32_MAX / 4U;
    return (bool)(memory->vertices != NULL && memory->triangles != NULL
        && memory->lines != NULL && memory->vertex_capacity <= most
        && memory->triangle_capacity <= most && memory->line_capacity <= most
        && memory->vertices_used <= memory->vertex_capacity
        && memory->triangles_used <= memory->triangle_capacity);
}

CpGeomStatus cp_geom_mesh_begin(CpGeomMesh *mesh, CpGeomMemory *memory)
{
    const CpGeomMesh empty = {
        .memory = memory,
        .status = CP_GEOM_NOT_READY,
        .box = {{INT32_MAX, INT32_MAX}, {INT32_MIN, INT32_MIN}}
    };
    *mesh = empty;
    if (!memory_is_good(memory)) {
        return CP_GEOM_BAD_INPUT;
    }
    if (memory->building) {
        return CP_GEOM_NOT_READY;
    }
    memory->lines_used = 0U;
    mesh->vertices = memory->vertices + memory->vertices_used;
    mesh->triangles = memory->triangles + memory->triangles_used;
    if (!cp_geom_tri_start(mesh)) {
        return mesh->status;
    }
    memory->building = true;
    mesh->building = true;
    return CP_GEOM_OK;
}

/* ---- Count the outlines ------------------------------------------------ */

/* A triangle by its sides: x and y of each side, from its corner to the next one. */
typedef struct {
    int64_t x[3];
    int64_t y[3];
} Sides;

static Sides sides_of(const CpGeomMesh *mesh, int32_t index)
{
    const int32_t *corners = mesh->triangles[index].vertex;
    const CpBoardPoint a = mesh->vertices[corners[0]].at;
    const CpBoardPoint b = mesh->vertices[corners[1]].at;
    const CpBoardPoint c = mesh->vertices[corners[2]].at;
    const Sides sides = {
        {(int64_t)b.x - a.x, (int64_t)c.x - b.x, (int64_t)a.x - c.x},
        {(int64_t)b.y - a.y, (int64_t)c.y - b.y, (int64_t)a.y - c.y}};
    return sides;
}

/* The height above the longest side. longest gets this side. */
static double height_of(const CpGeomMesh *mesh, int32_t triangle, int32_t *longest)
{
    const Sides sides = sides_of(mesh, triangle);
    const double area = (double)(sides.x[0] * sides.y[1] - sides.y[0] * sides.x[1]);
    int64_t best = 1;
    for (int32_t i = 0; i < 3; ++i) {
        const int64_t square = sides.x[i] * sides.x[i] + sides.y[i] * sides.y[i];
        if (i == 0 || square > best) {
            best = square > 1 ? square : 1;
            *longest = i;
        }
    }
    return area / sqrt((double)best);
}

/* Give the triangles beside this one the sum of the outlines around them. */
static void count_beside(CpGeomMesh *mesh, CpGeomQueue *queue, int32_t index)
{
    const CpGeomTriangle *triangle = &mesh->triangles[index];
    for (int side = 0; side < 3; ++side) {
        int32_t next = triangle->next[side];
        if (next >= 0 && mesh->triangles[next].back < 0) {
            mesh->triangles[next].part = triangle->part - triangle->turn[side];
            mesh->triangles[next].back = 0;
            cp_geom_queue_add(mesh, queue, next);
        }
    }
}

/* Give each triangle the sum of the outlines around it. */
static void count_outlines(CpGeomMesh *mesh)
{
    CpGeomQueue queue = {CP_GEOM_NONE};
    for (uint32_t i = 0U; i < mesh->triangle_count; ++i) {
        mesh->triangles[i].back = CP_GEOM_NONE;
    }
    int32_t start = mesh->vertices[0].triangle;
    mesh->triangles[start].part = 0;
    mesh->triangles[start].back = 0;
    cp_geom_queue_add(mesh, &queue, start);
    for (uint32_t i = 0U; i <= mesh->triangle_count; ++i) {
        int32_t index = cp_geom_queue_take(mesh, &queue);
        if (index < 0) {
            break;
        }
        count_beside(mesh, &queue, index);
    }
}

/* An outline goes around no area in the wrong direction. A thin one comes from
 * rounding. */
static bool check_outline(CpGeomMesh *mesh)
{
    count_outlines(mesh);
    for (uint32_t i = 0U; i < mesh->triangle_count; ++i) {
        int32_t longest = 0;
        if (mesh->triangles[i].part < 0
            && height_of(mesh, (int32_t)i, &longest) > 2.0 * thin_nm) {
            return cp_geom_fail(mesh, CP_GEOM_CROSSED);
        }
    }
    return true;
}

/* ---- Outlines ---------------------------------------------------------- */

static bool pen_line(const Pen *pen, CpBoardPoint to)
{
    const CpGeomLine line = {.from = pen->last, .to = to, .turn = 1};
    return cp_geom_tri_line(pen->mesh, &line);
}

static bool pen_to(Pen *pen, CpBoardPoint point)
{
    bool done = !pen->started || pen_line(pen, point);
    pen->first = pen->started ? pen->first : point;
    pen->last = point;
    pen->started = true;
    return done;
}

static bool pen_close(const Pen *pen)
{
    return !pen->started || pen_line(pen, pen->first);
}

/* The points of a line come before the line. First come points that are far from
 * each other, and then the points between them. This needs much less work than
 * the order of the line, and most lines are then sides of a triangle already. */
typedef struct {
    uint32_t place;
    uint32_t stride;
    uint32_t count;
} Order;

static Order order_start(uint32_t count)
{
    Order order = {0U, 1U, count};
    while (order.stride < count) {
        order.stride *= 2U;
    }
    return order;
}

/* After the start come the odd multiples of each stride. */
static bool order_next(Order *order)
{
    order->place += 2U * order->stride;
    while (order->place >= order->count && order->stride > 1U) {
        order->stride /= 2U;
        order->place = order->stride;
    }
    return (bool)(order->place < order->count);
}

/* The line bends to one side only, so it goes around no area in the wrong
 * direction. */
static bool bends_one_way(const CpGeomShape *shape, int direction)
{
    for (uint32_t i = 0U; i < shape->count; ++i) {
        CpGeomSide side = cp_geom_shape_side(shape, i);
        CpBoardPoint next = cp_geom_shape_side(shape, (i + 1U) % shape->count).to;
        int64_t turn = cp_geom_side_of(side, next);
        if (cp_geom_is_point(side) || turn == 0 || (turn > 0) != (direction > 0)) {
            return false;
        }
    }
    return true;
}

/* How many points come before this place in the order. */
static uint32_t rank_of(uint32_t count, uint32_t place)
{
    uint32_t stride = 1U;
    while (place > 0U && (place & stride) == 0U) {
        stride *= 2U;
    }
    /* First come all multiples of the next larger stride, then the odd multiples of this one. */
    return place == 0U ? 0U : (count + 2U * stride - 1U) / (2U * stride) + place / (2U * stride);
}

/* The points of an outline became vertices in this order, from the vertex first on. So the place of
 * a point shows where its vertex is, if no earlier outline had the point already. */
static void expect_place(CpGeomMesh *mesh, uint32_t first, uint32_t count, uint32_t place)
{
    mesh->hint = (int32_t)(first + rank_of(count, place));
}

/* The point one stride before this one in the outline became a vertex earlier. */
static void expect_near(CpGeomMesh *mesh, uint32_t first, const Order *order)
{
    mesh->near = order->place == 0U ? CP_GEOM_NONE
        : (int32_t)(first + rank_of(order->count, order->place - order->stride));
}

static bool draw_polygon(CpGeomMesh *mesh, const CpGeomShape *shape, int direction)
{
    Pen pen = {.mesh = mesh, .started = false};
    bool done = true;
    const uint32_t first = mesh->vertex_count;
    Order order = order_start(shape->count);
    for (bool more = true; done && more; more = order_next(&order)) {
        expect_near(mesh, first, &order);
        done = (bool)(cp_geom_tri_point(mesh, shape->points[order.place]) >= 0);
    }
    for (uint32_t i = 0U; done && i < shape->count; ++i) {
        const uint32_t place = direction >= 0 ? i : shape->count - 1U - i;
        expect_place(mesh, first, shape->count, place);
        done = pen_to(&pen, shape->points[place]);
    }
    expect_place(mesh, first, shape->count, direction >= 0 ? 0U : shape->count - 1U);
    return (bool)(done && pen_close(&pen));
}

/* Examine the outline in a mesh of its own, which uses the free memory after
 * this mesh for a short time. */
static bool is_good_alone(CpGeomMesh *mesh, const CpGeomShape *shape, int direction)
{
    CpGeomMemory *memory = mesh->memory;
    CpGeomMesh alone = {
        .memory = memory,
        .vertices = mesh->vertices + mesh->vertex_count,
        .triangles = mesh->triangles + mesh->triangle_count,
        .status = CP_GEOM_NOT_READY,
        .building = true /* So each search starts near the last point. */
    };
    memory->vertices_used += mesh->vertex_count;
    memory->triangles_used += mesh->triangle_count;
    const bool good = (bool)(cp_geom_tri_start(&alone) && draw_polygon(&alone, shape, direction)
        && check_outline(&alone));
    memory->vertices_used -= mesh->vertex_count;
    memory->triangles_used -= mesh->triangle_count;
    return good || cp_geom_fail(mesh, alone.status);
}

static bool add_polygon(CpGeomMesh *mesh, const CpGeomShape *shape)
{
    /* The order of a line with the area 0 does not matter. When it crosses
     * itself, one of its areas is on the wrong side in each order. */
    const int direction = cp_geom_direction(shape->points, shape->count);
    if (!(direction != 0 && bends_one_way(shape, direction))
        && !is_good_alone(mesh, shape, direction)) {
        return false;
    }
    return draw_polygon(mesh, shape, direction);
}

/* radius is that of the shape without the distance that the mesh adds. */
static void make_round(CpGeomRound *round, int32_t radius)
{
    CpGeomVector point = {1.0, 0.0};
    round->count = cp_geom_round_sides((double)radius);
    const CpGeomTurn turn = cp_geom_turn_step(round->count);
    for (uint32_t i = 0U; i < round->count; ++i) {
        round->points[i] = point;
        point.x = round->points[i].x * turn.cosine - round->points[i].y * turn.sine;
        point.y = round->points[i].x * turn.sine + round->points[i].y * turn.cosine;
    }
}

static double cross_of(CpGeomVector first, CpGeomVector second)
{
    return first.x * second.y - first.y * second.x;
}

static CpBoardPoint offset(CpBoardPoint point, CpGeomVector direction, int32_t radius)
{
    CpBoardPoint moved = {
        (int32_t)(point.x + cp_geom_round(direction.x * (double)radius)),
        (int32_t)(point.y + cp_geom_round(direction.y * (double)radius))
    };
    return moved;
}

/* The direction to the right of a side, with length 1. */
static CpGeomVector outward(CpGeomSide side)
{
    double length = cp_geom_span(side);
    CpGeomVector normal = {
        (double)((int64_t)side.to.y - side.from.y) / length,
        (double)((int64_t)side.from.x - side.to.x) / length
    };
    return normal;
}

typedef struct {
    CpBoardPoint at;
    int32_t radius;
    CpGeomVector start;
    CpGeomVector end;
} Bend;

/* The direction is after start and before end, for a bend of up to half a
 * circle counterclockwise. */
static bool in_bend(const Bend *bend, CpGeomVector direction)
{
    static const double same = 1e-9;
    bool half = (bool)(bend->start.x * bend->end.x + bend->start.y * bend->end.y < 0.0
        && fabs(cross_of(bend->start, bend->end)) < same);
    return (bool)(cross_of(bend->start, direction) > same
        && (half || cross_of(direction, bend->end) > same));
}

static bool draw_bend(Pen *pen, const Bend *bend, const CpGeomRound *round)
{
    uint32_t first = 0U;
    bool done = pen_to(pen, offset(bend->at, bend->start, bend->radius));
    for (uint32_t i = 0U; i < round->count; ++i) {
        uint32_t previous = (i == 0U ? round->count : i) - 1U;
        if (in_bend(bend, round->points[i]) && !in_bend(bend, round->points[previous])) {
            first = i;
        }
    }
    for (uint32_t i = 0U; done && i < round->count; ++i) {
        CpGeomVector direction = round->points[(first + i) % round->count];
        if (!in_bend(bend, direction)) {
            break;
        }
        done = pen_to(pen, offset(bend->at, direction, bend->radius));
    }
    return (bool)(done && pen_to(pen, offset(bend->at, bend->end, bend->radius)));
}

static bool add_circle(CpGeomMesh *mesh, const CpGeomShape *shape, const CpGeomRound *round)
{
    Pen pen = {.mesh = mesh, .started = false};
    bool done = true;
    const uint32_t first = mesh->vertex_count;
    Order order = order_start(round->count);
    for (bool more = true; done && more; more = order_next(&order)) {
        CpBoardPoint point = offset(shape->points[0], round->points[order.place], shape->radius);
        expect_near(mesh, first, &order);
        done = (bool)(cp_geom_tri_point(mesh, point) >= 0);
    }
    for (uint32_t i = 0U; done && i < round->count; ++i) {
        expect_place(mesh, first, round->count, i);
        done = pen_to(&pen, offset(shape->points[0], round->points[i], shape->radius));
    }
    expect_place(mesh, first, round->count, 0U);
    return (bool)(done && pen_close(&pen));
}

/* The outline around corners without a bend to the inside. Two points are the
 * outline of a track. direction is the direction of the points. */
static bool add_hull(CpGeomMesh *mesh, const CpGeomShape *shape, int direction,
                     const CpGeomRound *round)
{
    Pen pen = {.mesh = mesh, .started = false};
    bool done = true;
    uint32_t count = shape->count;
    for (uint32_t i = 0U; done && i < count; ++i) {
        uint32_t place = direction >= 0 ? i : count - 1U - i;
        CpBoardPoint low = shape->points[(place + (direction >= 0 ? count - 1U : 1U)) % count];
        CpBoardPoint high = shape->points[(place + (direction >= 0 ? 1U : count - 1U)) % count];
        CpBoardPoint corner = shape->points[place];
        CpGeomSide before = {low, corner};
        CpGeomSide after = {corner, high};
        Bend bend = {corner, shape->radius, outward(before), outward(after)};
        done = draw_bend(&pen, &bend, round);
    }
    return (bool)(done && pen_close(&pen));
}

/* No corner bends to the inside, and the line goes around only once. */
static bool is_hull(const CpGeomShape *shape, int direction)
{
    uint32_t changes = 0U;
    int last = 0;
    for (uint32_t i = 0U; i < 2U * shape->count; ++i) {
        CpGeomSide side = cp_geom_shape_side(shape, i % shape->count);
        CpBoardPoint next = cp_geom_shape_side(shape, (i + 1U) % shape->count).to;
        int64_t turn = cp_geom_side_of(side, next);
        int way = (side.to.x > side.from.x) - (side.to.x < side.from.x);
        if (cp_geom_is_point(side) || (direction > 0 ? turn < 0 : turn > 0)
            || (turn == 0 && cp_geom_along(side, next) < cp_geom_square(side))) {
            return false;
        }
        changes += way != 0 && last != 0 && way != last ? 1U : 0U;
        last = way != 0 ? way : last;
    }
    return (bool)(direction != 0 && changes <= 4U);
}

static bool add_round_shape(CpGeomMesh *mesh, const CpGeomShape *shape)
{
    CpGeomRound *round = &mesh->memory->round;
    make_round(round, shape->radius - mesh->larger);
    if (shape->count == 1U) {
        return add_circle(mesh, shape, round);
    }
    int direction = cp_geom_direction(shape->points, shape->count);
    if (shape->filled && is_hull(shape, direction)) {
        return add_hull(mesh, shape, direction, round);
    }
    bool done = !shape->filled || add_polygon(mesh, shape);
    uint32_t sides = cp_geom_side_count(shape);
    for (uint32_t i = 0U; done && i < sides; ++i) {
        CpGeomSide side = cp_geom_shape_side(shape, i);
        const CpBoardPoint points[2] = {side.from, side.to};
        CpGeomShape part = {points, cp_geom_is_point(side) ? 1U : 2U, shape->radius, false};
        done = part.count == 1U ? add_circle(mesh, &part, round)
                                : add_hull(mesh, &part, 1, round);
    }
    return done;
}

CpGeomStatus cp_geom_mesh_add(CpGeomMesh *mesh, const CpGeomShape *shape)
{
    if (!mesh->building || mesh->status != CP_GEOM_NOT_READY) {
        return mesh->status == CP_GEOM_OK ? CP_GEOM_BAD_INPUT : mesh->status;
    }
    const bool possible =
        (bool)(mesh->larger >= 0 && mesh->larger <= (int32_t)CP_GEOM_MAX_RADIUS_NM);
    CpGeomStatus status = possible ? cp_geom_shape_check(shape) : CP_GEOM_BAD_INPUT;
    CpGeomShape larger = {NULL, 0U, 0, false};
    if (status == CP_GEOM_OK) {
        larger = *shape;
        larger.radius += mesh->larger;
        status = cp_geom_shape_check(&larger);
    }
    if (status != CP_GEOM_OK) {
        (void)cp_geom_fail(mesh, status);
        return status;
    }
    mesh->shape_count++;
    if (larger.radius > 0) {
        (void)add_round_shape(mesh, &larger);
    } else if (larger.filled) {
        (void)add_polygon(mesh, &larger);
    }
    return mesh->status == CP_GEOM_NOT_READY ? CP_GEOM_OK : mesh->status;
}

/* ---- Find the copper ---------------------------------------------------- */

/* A thin triangle next to copper: is it a gap that comes from rounding? cost is
 * how far the filled copper is from the old copper. */
static void fill_gap(CpGeomMesh *mesh, CpGeomQueue *queue, int32_t index)
{
    CpGeomTriangle *triangle = &mesh->triangles[index];
    int32_t side = 0;
    if (triangle->part > 0) {
        return;
    }
    double height = height_of(mesh, index, &side);
    int32_t next = triangle->next[side];
    if (height > thin_nm || next < 0 || mesh->triangles[next].part <= 0
        || mesh->triangles[next].cost + height > fill_nm) {
        return;
    }
    triangle->part = 1;
    triangle->cost = mesh->triangles[next].cost + height;
    cp_geom_queue_add(mesh, queue, index);
}

static void fill_beside(CpGeomMesh *mesh, CpGeomQueue *queue, int32_t index)
{
    for (int side = 0; side < 3; ++side) {
        int32_t next = mesh->triangles[index].next[side];
        if (next >= 0) {
            fill_gap(mesh, queue, next);
        }
    }
}

/* Fill the gaps. A gap between two long lines can have a chain of triangles. */
static void fill_gaps(CpGeomMesh *mesh)
{
    CpGeomQueue queue = {CP_GEOM_NONE};
    for (uint32_t i = 0U; i < mesh->triangle_count; ++i) {
        mesh->triangles[i].cost = 0.0;
    }
    for (uint32_t i = 0U; i < mesh->triangle_count; ++i) {
        fill_gap(mesh, &queue, (int32_t)i);
    }
    for (uint32_t i = 0U; i <= mesh->triangle_count; ++i) {
        int32_t index = cp_geom_queue_take(mesh, &queue);
        if (index < 0) {
            break;
        }
        fill_beside(mesh, &queue, index);
    }
}

static bool save_edges_of(CpGeomMesh *mesh, int32_t index)
{
    CpGeomMemory *memory = mesh->memory;
    for (int32_t i = 0; i < 3; ++i) {
        const CpGeomEdge edge = {index, i};
        const int32_t next = mesh->triangles[index].next[i];
        if (next >= 0 && mesh->triangles[next].part > 0) {
            continue;
        }
        if (memory->lines_used >= memory->line_capacity) {
            return cp_geom_fail(mesh, CP_GEOM_FULL);
        }
        const CpGeomSide side = cp_geom_tri_side(mesh, edge);
        const CpGeomLine line = {.from = side.from, .to = side.to, .turn = 1};
        memory->lines[memory->lines_used] = line;
        memory->lines_used++;
    }
    return true;
}

/* Save each line with copper on its left and no copper on its right. */
static bool save_edges(CpGeomMesh *mesh)
{
    bool done = true;
    for (uint32_t i = 0U; done && i < mesh->triangle_count; ++i) {
        done = mesh->triangles[i].part <= 0 || save_edges_of(mesh, (int32_t)i);
    }
    return done;
}

static bool draw_edges(CpGeomMesh *mesh)
{
    CpGeomLine *lines = mesh->memory->lines;
    uint32_t count = mesh->memory->lines_used;
    bool done = cp_geom_tri_start(mesh);
    Order order = order_start(count);
    bool more = (bool)(count > 0U);
    for (; done && more; more = order_next(&order)) {
        CpGeomLine *line = &lines[order.place];
        mesh->near = order.place == 0U ? CP_GEOM_NONE : lines[order.place - order.stride].vertex;
        line->vertex = cp_geom_tri_point(mesh, line->from);
        done = (bool)(line->vertex >= 0);
    }
    for (uint32_t i = 0U; done && i < count; ++i) {
        const CpGeomLine line = lines[i];
        mesh->hint = line.vertex;
        done = cp_geom_tri_line(mesh, &line);
    }
    mesh->memory->lines_used = 0U;
    return done;
}

/* ---- Corners opposite an edge ------------------------------------------- */

/* A neck is always between two corners or between a corner and an edge. Give
 * the edge a corner at the nearest point. Each neck is then a side of a
 * triangle, because no other corner is in the circle on it. */

static bool save_foot(CpGeomMesh *mesh, CpBoardPoint foot)
{
    CpGeomMemory *memory = mesh->memory;
    if (memory->lines_used >= memory->line_capacity) {
        return cp_geom_fail(mesh, CP_GEOM_FULL);
    }
    const CpGeomLine line = {.from = foot, .to = foot};
    memory->lines[memory->lines_used] = line;
    memory->lines_used++;
    return true;
}

/* The nearest point of the side is between its ends. */
static bool faces(const CpGeomMesh *mesh, CpGeomEdge edge, CpBoardPoint point)
{
    const CpGeomTriangle *triangle = &mesh->triangles[edge.triangle];
    const CpBoardPoint from = mesh->vertices[triangle->vertex[edge.side]].at;
    const CpBoardPoint to = mesh->vertices[triangle->vertex[edge.side == 2 ? 0 : edge.side + 1]].at;
    const int64_t dx = (int64_t)to.x - from.x;
    const int64_t dy = (int64_t)to.y - from.y;
    const int64_t x = (int64_t)point.x - from.x;
    const int64_t y = (int64_t)point.y - from.y;
    const int64_t along = dx * x + dy * y;
    return (bool)(along > 0 && along < dx * dx + dy * dy && dx * y - dy * x > 0);
}

/* The corner is in the circle with the line as its diameter. */
static bool in_way(CpGeomSide line, CpBoardPoint corner)
{
    CpGeomSide ray = {corner, line.from};
    return (bool)(cp_geom_along(ray, line.to) < 0);
}

/* The side of the next triangle that faces the corner too, or no triangle. The corner is not in the
 * circle around the last triangle, and the third corner of the next one is not in it either. So the
 * angles at the two ends of the side between them are together at least 180 degrees, and only one of
 * the two other sides can face the corner. */
static CpGeomEdge go_through(const CpGeomMesh *mesh, CpGeomEdge edge, CpBoardPoint corner)
{
    const CpGeomEdge none = {CP_GEOM_NONE, CP_GEOM_NONE};
    const CpGeomEdge mate = cp_geom_tri_mate(mesh, edge);
    const CpGeomEdge first = {mate.triangle, cp_geom_after(mate.side)};
    const CpGeomEdge second = {mate.triangle, cp_geom_before(mate.side)};
    if (faces(mesh, second, corner)) {
        return second;
    }
    return faces(mesh, first, corner) ? first : none;
}

/* Look from a corner through its opposite side for an edge that faces it. The start faces it. */
static bool seek_feet(CpGeomMesh *mesh, CpGeomEdge start)
{
    const CpGeomSide base = cp_geom_tri_side(mesh, start);
    const CpGeomEdge other = {start.triangle, cp_geom_after(start.side)};
    const CpBoardPoint corner = cp_geom_tri_side(mesh, other).to;
    CpGeomEdge edge = start;
    for (uint32_t i = 0U; edge.triangle >= 0 && i <= mesh->triangle_count; ++i) {
        if (mesh->triangles[edge.triangle].turn[edge.side] != 0) {
            const CpGeomSide side = cp_geom_tri_side(mesh, edge);
            const double part =
                (double)cp_geom_along(side, corner) / (double)cp_geom_square(side);
            const CpGeomSide line = {corner, cp_geom_at(side, part)};
            return in_way(line, base.from) || in_way(line, base.to) || save_foot(mesh, line.to);
        }
        edge = go_through(mesh, edge, corner);
    }
    return edge.triangle < 0 || cp_geom_fail(mesh, CP_GEOM_LIMIT);
}

/* Add the corner to the edge next to it. The point is rounded, so the edge
 * moves by less than 1 nm. No edge is next to the point only when another
 * corner is there already. */
static bool add_foot(CpGeomMesh *mesh, CpBoardPoint foot)
{
    CpGeomEdge edge = {cp_geom_tri_find(mesh, foot), CP_GEOM_NONE};
    if (edge.triangle < 0) {
        return cp_geom_fail(mesh, CP_GEOM_OUT_OF_RANGE);
    }
    mesh->last = edge.triangle;
    for (int32_t i = 0; i < 3; ++i) {
        CpGeomEdge one = {edge.triangle, i};
        CpGeomSide side = cp_geom_tri_side(mesh, one);
        int64_t along = cp_geom_along(side, foot);
        double height = (double)cp_geom_side_of(side, foot) / cp_geom_span(side);
        if (mesh->triangles[one.triangle].turn[i] != 0 && along > 0
            && along < cp_geom_square(side) && height <= 1.0) {
            edge.side = i;
        }
    }
    if (edge.side < 0) {
        return true;
    }
    int32_t turn = mesh->triangles[edge.triangle].turn[edge.side];
    CpGeomSide side = cp_geom_tri_side(mesh, edge);
    const CpGeomLine low = {.from = side.from, .to = foot, .turn = turn};
    const CpGeomLine high = {.from = foot, .to = side.to, .turn = turn};
    cp_geom_tri_clear(mesh, edge);
    return (bool)(cp_geom_tri_line(mesh, &low) && cp_geom_tri_line(mesh, &high));
}

/* The angle between two sides, the second one after the first one, is smaller than 90 degrees. */
static bool is_sharp(const Sides *sides, int32_t first, int32_t second)
{
    return (bool)(sides->x[first] * sides->x[second] + sides->y[first] * sides->y[second] < 0);
}

/* A side faces the corner opposite to it if the angles at its two ends are sharp. */
static bool seek_from(CpGeomMesh *mesh, int32_t index)
{
    const Sides sides = sides_of(mesh, index);
    const bool sharp[3] = {is_sharp(&sides, 2, 0), is_sharp(&sides, 0, 1), is_sharp(&sides, 1, 2)};
    bool done = true;
    for (int32_t side = 0; done && side < 3; ++side) {
        const CpGeomEdge edge = {index, side};
        done = !sharp[side] || !sharp[cp_geom_after(side)] || seek_feet(mesh, edge);
    }
    return done;
}

static bool add_feet(CpGeomMesh *mesh)
{
    bool done = true;
    for (uint32_t i = 0U; done && i < mesh->triangle_count; ++i) {
        done = mesh->triangles[i].part <= 0 || seek_from(mesh, (int32_t)i);
    }
    uint32_t count = mesh->memory->lines_used;
    for (uint32_t i = 0U; done && i < count; ++i) {
        done = add_foot(mesh, mesh->memory->lines[i].from);
    }
    mesh->memory->lines_used = 0U;
    return done;
}

/* ---- Pieces and holes --------------------------------------------------- */

static void join_corners(CpGeomMesh *mesh, const CpGeomTriangle *triangle, int32_t side)
{
    if (triangle->turn[side] == 0) {
        return;
    }
    int32_t from = triangle->vertex[side];
    int32_t to = triangle->vertex[cp_geom_after(side)];
    CpGeomVertex *start = &mesh->vertices[from];
    CpGeomVertex *end = &mesh->vertices[to];
    start->after = start->after == CP_GEOM_NONE ? to : CP_GEOM_MANY;
    end->before = end->before == CP_GEOM_NONE ? from : CP_GEOM_MANY;
    mesh->box.min.x = start->at.x < mesh->box.min.x ? start->at.x : mesh->box.min.x;
    mesh->box.min.y = start->at.y < mesh->box.min.y ? start->at.y : mesh->box.min.y;
    mesh->box.max.x = start->at.x > mesh->box.max.x ? start->at.x : mesh->box.max.x;
    mesh->box.max.y = start->at.y > mesh->box.max.y ? start->at.y : mesh->box.max.y;
}

/* Give the corner of an area a vertex of its own. The area starts at this side, and
 * ends at the next edge around the corner. */
static bool split_corner(CpGeomMesh *mesh, CpGeomEdge edge)
{
    const int32_t old = mesh->triangles[edge.triangle].vertex[edge.side];
    const int32_t made = cp_geom_tri_copy(mesh, old);
    if (made < 0) {
        return false;
    }
    CpGeomVertex *vertex = &mesh->vertices[made];
    vertex->after = mesh->triangles[edge.triangle].vertex[cp_geom_after(edge.side)];
    for (uint32_t i = 0U; vertex->before < 0 && i <= mesh->triangle_count; ++i) {
        CpGeomTriangle *triangle = &mesh->triangles[edge.triangle];
        const int32_t last = cp_geom_before(edge.side);
        triangle->vertex[edge.side] = made;
        if (triangle->turn[last] != 0) {
            vertex->before = triangle->vertex[last];
        } else {
            edge.triangle = triangle->next[last];
            edge.side = cp_geom_tri_corner(&mesh->triangles[edge.triangle], old);
        }
    }
    return true;
}

/* A split changes the corner next to the corners beside it. So join all corners again when
 * each one is the start of only one edge. */
static void join_again(CpGeomMesh *mesh)
{
    for (uint32_t i = 0U; i < mesh->vertex_count; ++i) {
        mesh->vertices[i].before = CP_GEOM_NONE;
        mesh->vertices[i].after = CP_GEOM_NONE;
    }
    for (uint32_t i = 0U; i < 3U * mesh->triangle_count; ++i) {
        const CpGeomTriangle *triangle = &mesh->triangles[i / 3U];
        if (triangle->part > 0) {
            join_corners(mesh, triangle, (int32_t)(i % 3U));
        }
    }
}

/* Areas of copper can touch at one corner. No path goes from one to the other there, so
 * each area gets a vertex of its own. */
static bool split_corners(CpGeomMesh *mesh)
{
    const uint32_t before = mesh->vertex_count;
    bool done = true;
    for (uint32_t i = 0U; done && i < 3U * mesh->triangle_count; ++i) {
        const CpGeomEdge edge = {(int32_t)(i / 3U), (int32_t)(i % 3U)};
        const CpGeomTriangle *triangle = &mesh->triangles[edge.triangle];
        if (triangle->part > 0 && triangle->turn[edge.side] != 0
            && mesh->vertices[triangle->vertex[edge.side]].after == CP_GEOM_MANY) {
            done = split_corner(mesh, edge);
        }
    }
    if (done && mesh->vertex_count > before) {
        join_again(mesh);
    }
    return done;
}

/* Give the triangles beside this one, without an edge between them, its number. */
static void number_beside(CpGeomMesh *mesh, CpGeomQueue *queue, const CpGeomTriangle *triangle)
{
    for (int side = 0; side < 3; ++side) {
        int32_t next = triangle->next[side];
        if (next >= 0 && triangle->turn[side] == 0 && mesh->triangles[next].back < 0) {
            mesh->triangles[next].part = triangle->part;
            mesh->triangles[next].back = 0;
            cp_geom_queue_add(mesh, queue, next);
        }
    }
}

/* Give all triangles that are connected to the first one the same number. back
 * is 0 for a triangle that has its number. */
static void number_part(CpGeomMesh *mesh, int32_t first, int32_t part)
{
    CpGeomQueue queue = {CP_GEOM_NONE};
    mesh->triangles[first].part = part;
    mesh->triangles[first].back = 0;
    cp_geom_queue_add(mesh, &queue, first);
    for (uint32_t i = 0U; i <= mesh->triangle_count; ++i) {
        int32_t index = cp_geom_queue_take(mesh, &queue);
        if (index < 0) {
            return;
        }
        number_beside(mesh, &queue, &mesh->triangles[index]);
    }
}

static void number_parts(CpGeomMesh *mesh)
{
    for (uint32_t i = 0U; i < mesh->triangle_count; ++i) {
        mesh->triangles[i].back = CP_GEOM_NONE;
    }
    number_part(mesh, mesh->vertices[0].triangle, 0);
    for (uint32_t i = 0U; i < mesh->triangle_count; ++i) {
        CpGeomTriangle *triangle = &mesh->triangles[i];
        if (triangle->back < 0 && triangle->part > 0) {
            mesh->piece_count++;
            number_part(mesh, (int32_t)i, (int32_t)mesh->piece_count);
        } else if (triangle->back < 0) {
            mesh->hole_count++;
            number_part(mesh, (int32_t)i, -(int32_t)mesh->hole_count);
        }
        for (int32_t side = 0; triangle->part > 0 && side < 3; ++side) {
            join_corners(mesh, triangle, side);
        }
    }
}

/* The area is a whole number: two times the area of a triangle with whole
 * coordinates is whole, and the edges of a part are closed lines. */
static int64_t area_of(const CpGeomMesh *mesh, int32_t part, bool all_copper)
{
    int64_t twice = 0;
    for (uint32_t i = 0U; i < mesh->triangle_count; ++i) {
        int32_t number = mesh->triangles[i].part;
        if (all_copper ? number > 0 : number == part) {
            CpGeomEdge edge = {(int32_t)i, 0};
            CpGeomEdge next = {(int32_t)i, 1};
            twice += cp_geom_side_of(cp_geom_tri_side(mesh, edge),
                                     cp_geom_tri_side(mesh, next).to);
        }
    }
    return twice / 2;
}

CpGeomStatus cp_geom_part_area(const CpGeomMesh *mesh, int32_t part, int64_t *area)
{
    if (mesh->status != CP_GEOM_OK) {
        return mesh->status;
    }
    if (area == NULL || part == 0 || part > (int32_t)mesh->piece_count
        || part < -(int32_t)mesh->hole_count) {
        return CP_GEOM_BAD_INPUT;
    }
    *area = area_of(mesh, part, false);
    return CP_GEOM_OK;
}

static bool build(CpGeomMesh *mesh)
{
    if (mesh->status != CP_GEOM_NOT_READY) {
        return false;
    }
    count_outlines(mesh);
    for (uint32_t i = 0U; i < mesh->triangle_count; ++i) {
        mesh->triangles[i].part = mesh->triangles[i].part > 0 ? 1 : 0;
    }
    fill_gaps(mesh);
    if (!save_edges(mesh) || !draw_edges(mesh) || !cp_geom_tri_settle(mesh)) {
        return false;
    }
    count_outlines(mesh);
    if (!add_feet(mesh)) {
        return false;
    }
    if (mesh->unsettled) {
        if (!cp_geom_tri_settle(mesh)) {
            return false;
        }
        count_outlines(mesh);
    }
    number_parts(mesh);
    return split_corners(mesh);
}

CpGeomStatus cp_geom_mesh_finish(CpGeomMesh *mesh)
{
    if (!mesh->building) {
        return mesh->status == CP_GEOM_OK ? CP_GEOM_BAD_INPUT : mesh->status;
    }
    bool done = build(mesh);
    mesh->building = false;
    mesh->memory->building = false;
    mesh->memory->lines_used = 0U;
    if (!done) {
        return mesh->status;
    }
    mesh->status = CP_GEOM_OK;
    mesh->area = area_of(mesh, 0, true);
    mesh->memory->vertices_used += mesh->vertex_count;
    mesh->memory->triangles_used += mesh->triangle_count;
    return CP_GEOM_OK;
}
