#include "geom_mesh.h"

enum {
    TURN_MAX = 30000,
    /* Bounds for the work on one line. A line of a real board needs less than
     * one hundredth. */
    LINE_STEPS = 262144,
    SETTLE_ROUNDS = 256
};

/* Rounding of the circle test, as a part of its largest term. */
static const double circle_error = 1e-14;

/* One corner of a new triangle with the side that starts there. */
typedef struct {
    int32_t vertex;
    int32_t next;
    int16_t turn;
} Corner;

/* The two triangles of one side and all that is around them:
 *   first  = a, b, c     second = b, a, d */
typedef struct {
    int32_t first;
    int32_t second;
    int16_t turn;
    Corner a; /* a to d */
    Corner b; /* b to c */
    Corner c; /* c to a */
    Corner d; /* d to b */
} Pair;

typedef struct {
    int32_t from;
    int32_t to;
} Ends;

/* What is in the direction of a line: a vertex on it, or a side that it
 * crosses. The other one is CP_GEOM_NONE. */
typedef struct {
    int32_t vertex;
    CpGeomEdge edge;
} Hit;

/* The small functions of geom_math.h that run for each triangle around a new point. A compiler
 * can only put them in place of the call if they are in this file. */
static int32_t after(int32_t index)
{
    return index == 2 ? 0 : index + 1;
}

static int32_t before(int32_t index)
{
    return index == 0 ? 2 : index - 1;
}

static int64_t side_of(CpGeomSide line, CpBoardPoint point)
{
    const int64_t dx = (int64_t)line.to.x - line.from.x;
    const int64_t dy = (int64_t)line.to.y - line.from.y;
    return dx * ((int64_t)point.y - line.from.y) - dy * ((int64_t)point.x - line.from.x);
}

bool cp_geom_fail(CpGeomMesh *mesh, CpGeomStatus status)
{
    if (mesh->status == CP_GEOM_NOT_READY) {
        mesh->status = status;
    }
    return false;
}

static CpBoardPoint at(const CpGeomMesh *mesh, int32_t vertex)
{
    return mesh->vertices[vertex].at;
}

static CpGeomSide line_of(const CpGeomMesh *mesh, Ends ends)
{
    CpGeomSide line = {at(mesh, ends.from), at(mesh, ends.to)};
    return line;
}

static uint32_t vertex_room(const CpGeomMesh *mesh)
{
    return mesh->memory->vertex_capacity - mesh->memory->vertices_used
        - mesh->vertex_count;
}

static uint32_t triangle_room(const CpGeomMesh *mesh)
{
    return mesh->memory->triangle_capacity - mesh->memory->triangles_used
        - mesh->triangle_count;
}

static void put(CpGeomMesh *mesh, int32_t index, const Corner corners[3])
{
    CpGeomTriangle *triangle = &mesh->triangles[index];
    for (int i = 0; i < 3; ++i) {
        triangle->vertex[i] = corners[i].vertex;
        triangle->next[i] = corners[i].next;
        triangle->turn[i] = corners[i].turn;
        mesh->vertices[corners[i].vertex].triangle = index;
    }
}

static int32_t add_triangle(CpGeomMesh *mesh)
{
    int32_t index = (int32_t)mesh->triangle_count;
    CpGeomTriangle empty = {
        .next = {CP_GEOM_NONE, CP_GEOM_NONE, CP_GEOM_NONE},
        .port = CP_GEOM_NONE, .back = CP_GEOM_NONE
    };
    mesh->triangles[index] = empty;
    mesh->triangle_count++;
    return index;
}

static int32_t add_vertex(CpGeomMesh *mesh, CpBoardPoint point)
{
    int32_t index = (int32_t)mesh->vertex_count;
    CpGeomVertex vertex = {
        .at = point, .back = CP_GEOM_NONE, .triangle = CP_GEOM_NONE,
        .before = CP_GEOM_NONE, .after = CP_GEOM_NONE
    };
    mesh->vertices[index] = vertex;
    mesh->vertex_count++;
    return index;
}

int32_t cp_geom_tri_copy(CpGeomMesh *mesh, int32_t vertex)
{
    if (vertex_room(mesh) == 0U) {
        (void)cp_geom_fail(mesh, CP_GEOM_FULL);
        return CP_GEOM_NONE;
    }
    return add_vertex(mesh, at(mesh, vertex));
}

bool cp_geom_tri_start(CpGeomMesh *mesh)
{
    static const CpBoardPoint corners[4] = {
        {-CP_GEOM_CORNER, -CP_GEOM_CORNER}, {CP_GEOM_CORNER, -CP_GEOM_CORNER},
        {CP_GEOM_CORNER, CP_GEOM_CORNER}, {-CP_GEOM_CORNER, CP_GEOM_CORNER}
    };
    mesh->vertex_count = 0U;
    mesh->triangle_count = 0U;
    mesh->last = 0;
    mesh->recent = CP_GEOM_NONE;
    mesh->hint = CP_GEOM_NONE;
    mesh->near = CP_GEOM_NONE;
    mesh->unsettled = false;
    if (vertex_room(mesh) < 4U || triangle_room(mesh) < 2U) {
        return cp_geom_fail(mesh, CP_GEOM_FULL);
    }
    for (int i = 0; i < 4; ++i) {
        (void)add_vertex(mesh, corners[i]);
    }
    int32_t first = add_triangle(mesh);
    int32_t second = add_triangle(mesh);
    const Corner lower[3] = {{0, CP_GEOM_NONE, 0}, {1, CP_GEOM_NONE, 0}, {2, second, 0}};
    const Corner upper[3] = {{0, first, 0}, {2, CP_GEOM_NONE, 0}, {3, CP_GEOM_NONE, 0}};
    put(mesh, first, lower);
    put(mesh, second, upper);
    return true;
}

CpGeomSide cp_geom_tri_side(const CpGeomMesh *mesh, CpGeomEdge edge)
{
    const CpGeomTriangle *triangle = &mesh->triangles[edge.triangle];
    CpGeomSide side = {at(mesh, triangle->vertex[edge.side]),
                       at(mesh, triangle->vertex[after(edge.side)])};
    return side;
}

int32_t cp_geom_tri_corner(const CpGeomTriangle *triangle, int32_t vertex)
{
    for (int32_t i = 0; i < 3; ++i) {
        if (triangle->vertex[i] == vertex) {
            return i;
        }
    }
    return CP_GEOM_NONE;
}

CpGeomEdge cp_geom_tri_mate(const CpGeomMesh *mesh, CpGeomEdge edge)
{
    CpGeomEdge mate = {mesh->triangles[edge.triangle].next[edge.side], CP_GEOM_NONE};
    if (mate.triangle >= 0) {
        int32_t end = mesh->triangles[edge.triangle].vertex[after(edge.side)];
        mate.side = cp_geom_tri_corner(&mesh->triangles[mate.triangle], end);
    }
    return mate;
}

/* ---- Find a point ------------------------------------------------------ */

/* One look at a triangle. */
typedef struct {
    CpBoardPoint point;
    uint32_t first; /* The look starts at this side: 0 to 2, or a multiple of 3 more. */
    int32_t before; /* The triangle from which the walk came, or CP_GEOM_MANY. */
} Here;

/* The side with the point on its outer side, or CP_GEOM_NONE. The point is never on the outer side
 * of the side that the walk came through. */
static int32_t outer_side(const CpGeomMesh *mesh, int32_t triangle, const Here *here)
{
    for (uint32_t i = 0U; i < 3U; ++i) {
        const CpGeomEdge edge = {triangle, (int32_t)((here->first + i) % 3U)};
        if (mesh->triangles[triangle].next[edge.side] != here->before
            && side_of(cp_geom_tri_side(mesh, edge), here->point) < 0) {
            return edge.side;
        }
    }
    return CP_GEOM_NONE;
}

/* The triangle whose first corner is the nearest one to the point in a sample of all. */
static int32_t near_triangle(const CpGeomMesh *mesh, CpBoardPoint point)
{
    enum { SAMPLES = 32 };
    const uint32_t step = mesh->triangle_count / (uint32_t)SAMPLES + 1U;
    int32_t best = mesh->last;
    double least = HUGE_VAL;
    for (uint32_t i = 0U; i < mesh->triangle_count; i += step) {
        const CpBoardPoint corner = at(mesh, mesh->triangles[i].vertex[0]);
        const double x = (double)corner.x - (double)point.x;
        const double y = (double)corner.y - (double)point.y;
        const double square = x * x + y * y;
        best = square < least ? (int32_t)i : best;
        least = square < least ? square : least;
    }
    return best;
}

/* Go from a triangle in the direction of the point. found is true if the last triangle has the
 * point. The last one is CP_GEOM_NONE if the point is outside. */
static int32_t walk(const CpGeomMesh *mesh, int32_t triangle, CpBoardPoint point, uint32_t steps,
                    bool *found)
{
    Here here = {point, 0U, CP_GEOM_MANY};
    *found = false;
    for (; triangle >= 0 && here.first < steps; ++here.first) {
        const int32_t side = outer_side(mesh, triangle, &here);
        if (side < 0) {
            *found = true;
            return triangle;
        }
        here.before = triangle;
        triangle = mesh->triangles[triangle].next[side];
    }
    return triangle;
}

/* While a mesh grows, the point is often near to the last one. If not, a sample of the triangles
 * gives a start that is much nearer in a large mesh. */
int32_t cp_geom_tri_find(const CpGeomMesh *mesh, CpBoardPoint point)
{
    enum { FEW = 24 };
    bool found = false;
    int32_t triangle = walk(mesh, mesh->last, point, mesh->building ? (uint32_t)FEW : 0U, &found);
    if (!found && triangle >= 0) {
        triangle = walk(mesh, near_triangle(mesh, point), point, mesh->triangle_count + 1U,
                        &found);
    }
    if (found || triangle < 0) {
        return triangle;
    }
    /* Edges can send the walk in a circle. Look at each triangle then. */
    const Here anywhere = {point, 0U, CP_GEOM_MANY};
    for (uint32_t i = 0U; i < mesh->triangle_count; ++i) {
        if (outer_side(mesh, (int32_t)i, &anywhere) < 0) {
            return (int32_t)i;
        }
    }
    return CP_GEOM_NONE;
}

/* The search is short from a triangle that is near. If the point is inside a triangle and not on
 * its edge, each search finds this triangle. Else the start has an effect on the result, so the
 * search is the same as without near. */
int32_t cp_geom_tri_find_from(const CpGeomMesh *mesh, int32_t near, CpBoardPoint point)
{
    enum { FEW = 32 };
    bool found = false;
    const int32_t triangle = near >= 0 ? walk(mesh, near, point, (uint32_t)FEW, &found) : near;
    for (int32_t i = 0; found && i < 3; ++i) {
        const CpGeomEdge edge = {triangle, i};
        found = (bool)(side_of(cp_geom_tri_side(mesh, edge), point) > 0);
    }
    return found ? triangle : cp_geom_tri_find(mesh, point);
}

/* ---- Change triangles -------------------------------------------------- */

void cp_geom_queue_add(CpGeomMesh *mesh, CpGeomQueue *queue, int32_t triangle)
{
    CpGeomTriangle *item = &mesh->triangles[triangle];
    if (item->queued == 0) {
        item->queued = 1;
        item->port = queue->head;
        queue->head = triangle;
    }
}

int32_t cp_geom_queue_take(CpGeomMesh *mesh, CpGeomQueue *queue)
{
    int32_t triangle = queue->head;
    if (triangle >= 0) {
        CpGeomTriangle *item = &mesh->triangles[triangle];
        queue->head = item->port;
        item->port = CP_GEOM_NONE;
        item->queued = 0;
    }
    return triangle;
}

static Corner corner_of(const CpGeomTriangle *triangle, int32_t index)
{
    Corner corner = {triangle->vertex[index], triangle->next[index], triangle->turn[index]};
    return corner;
}

static Pair pair_of(const CpGeomMesh *mesh, CpGeomEdge edge)
{
    CpGeomEdge mate = cp_geom_tri_mate(mesh, edge);
    const CpGeomTriangle *first = &mesh->triangles[edge.triangle];
    const CpGeomTriangle *second = &mesh->triangles[mate.triangle];
    Pair pair = {
        .first = edge.triangle, .second = mate.triangle,
        .turn = first->turn[edge.side],
        .a = corner_of(second, after(mate.side)),
        .b = corner_of(first, after(edge.side)),
        .c = corner_of(first, before(edge.side)),
        .d = corner_of(second, before(mate.side))
    };
    return pair;
}

/* The outer side at a corner now belongs to another triangle. */
static void attach(CpGeomMesh *mesh, const Corner *corner, int32_t triangle)
{
    if (corner->next >= 0) {
        CpGeomTriangle *outer = &mesh->triangles[corner->next];
        int32_t end = cp_geom_tri_corner(outer, corner->vertex);
        outer->next[before(end)] = triangle;
    }
}

/* Replace the side a-b by the side c-d. */
static void flip(CpGeomMesh *mesh, const Pair *pair)
{
    const Corner first[3] = {pair->a, {pair->d.vertex, pair->second, 0}, pair->c};
    const Corner second[3] = {pair->d, pair->b, {pair->c.vertex, pair->first, 0}};
    put(mesh, pair->first, first);
    put(mesh, pair->second, second);
    attach(mesh, &pair->a, pair->first);
    attach(mesh, &pair->b, pair->second);
}

/* The four corners make a shape where both diagonals are inside. */
static bool can_flip(const CpGeomMesh *mesh, const Pair *pair)
{
    CpBoardPoint c = at(mesh, pair->c.vertex);
    CpBoardPoint d = at(mesh, pair->d.vertex);
    CpGeomSide low = {at(mesh, pair->a.vertex), d};
    CpGeomSide high = {d, at(mesh, pair->b.vertex)};
    return (bool)(side_of(low, c) > 0 && side_of(high, c) > 0);
}

/* The way from one point to another one. */
typedef struct {
    int64_t x;
    int64_t y;
} Arrow;

static Arrow arrow(CpBoardPoint from, CpBoardPoint to)
{
    const Arrow way = {(int64_t)to.x - from.x, (int64_t)to.y - from.y};
    return way;
}

static double square_of(Arrow way)
{
    return (double)(way.x * way.x + way.y * way.y);
}

static double turn_between(Arrow first, Arrow second)
{
    return (double)(first.x * second.y - first.y * second.x);
}

/* The other corner at the side is in the circle around the triangle. Rounding
 * can only select one of two triangle pairs that are almost equally good. */
static bool in_circle(const CpGeomMesh *mesh, const CpGeomTriangle *triangle, int32_t other)
{
    const CpBoardPoint d = at(mesh, other);
    const Arrow a = arrow(d, at(mesh, triangle->vertex[0]));
    const Arrow b = arrow(d, at(mesh, triangle->vertex[1]));
    const Arrow c = arrow(d, at(mesh, triangle->vertex[2]));
    const double first = square_of(a) * turn_between(b, c);
    const double second = square_of(b) * turn_between(c, a);
    const double third = square_of(c) * turn_between(a, b);
    const double size = fabs(first) + fabs(second) + fabs(third);
    return (bool)(first + second + third > circle_error * size);
}

/* Flip the side if it is no edge and the other triangle pair is better. */
static bool improve(CpGeomMesh *mesh, CpGeomEdge edge, Pair *pair)
{
    const CpGeomTriangle *triangle = &mesh->triangles[edge.triangle];
    if (triangle->turn[edge.side] != 0 || triangle->next[edge.side] < 0) {
        return false;
    }
    const CpGeomEdge mate = cp_geom_tri_mate(mesh, edge);
    const int32_t other = mesh->triangles[mate.triangle].vertex[before(mate.side)];
    if (!in_circle(mesh, triangle, other)) {
        return false;
    }
    *pair = pair_of(mesh, edge);
    if (!can_flip(mesh, pair)) {
        return false;
    }
    flip(mesh, pair);
    return true;
}

/* Improve at most one side of the triangle. */
static void improve_one(CpGeomMesh *mesh, CpGeomQueue *queue, int32_t triangle)
{
    for (int32_t side = 0; side < 3; ++side) {
        CpGeomEdge edge = {triangle, side};
        Pair pair = {0};
        if (improve(mesh, edge, &pair)) {
            cp_geom_queue_add(mesh, queue, pair.first);
            cp_geom_queue_add(mesh, queue, pair.second);
            return;
        }
    }
}

/* The new vertex is corner 2 of each triangle in the queue, and stays it. */
static void improve_around(CpGeomMesh *mesh, CpGeomQueue *queue)
{
    for (uint32_t i = 0U; i < (uint32_t)INT32_MAX; ++i) {
        CpGeomEdge edge = {cp_geom_queue_take(mesh, queue), 0};
        Pair pair = {0};
        if (edge.triangle < 0) {
            return;
        }
        if (improve(mesh, edge, &pair)) {
            cp_geom_queue_add(mesh, queue, pair.first);
            cp_geom_queue_add(mesh, queue, pair.second);
        }
    }
}

/* A new vertex improves the sides around it. So only the changes that set unsettled can leave a
 * side that is not the best one. */
bool cp_geom_tri_settle(CpGeomMesh *mesh)
{
    CpGeomQueue queue = {CP_GEOM_NONE};
    if (!mesh->unsettled) {
        return true;
    }
    mesh->unsettled = false;
    for (uint32_t i = mesh->triangle_count; i > 0U; --i) {
        cp_geom_queue_add(mesh, &queue, (int32_t)(i - 1U));
    }
    uint64_t limit = (uint64_t)mesh->triangle_count * (uint64_t)SETTLE_ROUNDS;
    for (uint64_t i = 0U; i <= limit; ++i) {
        int32_t triangle = cp_geom_queue_take(mesh, &queue);
        if (triangle < 0) {
            return true;
        }
        improve_one(mesh, &queue, triangle);
    }
    return cp_geom_fail(mesh, CP_GEOM_LIMIT);
}

static void split_face(CpGeomMesh *mesh, int32_t face, int32_t vertex)
{
    const CpGeomTriangle old = mesh->triangles[face];
    int32_t second = add_triangle(mesh);
    int32_t third = add_triangle(mesh);
    Corner a = corner_of(&old, 0);
    Corner b = corner_of(&old, 1);
    Corner c = corner_of(&old, 2);
    const Corner one[3] = {a, {b.vertex, second, 0}, {vertex, third, 0}};
    const Corner two[3] = {b, {c.vertex, third, 0}, {vertex, face, 0}};
    const Corner three[3] = {c, {a.vertex, face, 0}, {vertex, second, 0}};
    put(mesh, face, one);
    put(mesh, second, two);
    put(mesh, third, three);
    attach(mesh, &b, second);
    attach(mesh, &c, third);
    CpGeomQueue queue = {CP_GEOM_NONE};
    cp_geom_queue_add(mesh, &queue, face);
    cp_geom_queue_add(mesh, &queue, second);
    cp_geom_queue_add(mesh, &queue, third);
    improve_around(mesh, &queue);
}

/* Both halves of an edge stay an edge. */
static void split_side(CpGeomMesh *mesh, CpGeomEdge edge, int32_t vertex)
{
    const Pair pair = pair_of(mesh, edge);
    int32_t third = add_triangle(mesh);
    int32_t fourth = add_triangle(mesh);
    int16_t back = (int16_t)-pair.turn;
    const Corner one[3] = {
        pair.c, {pair.a.vertex, fourth, pair.turn}, {vertex, third, 0}};
    const Corner two[3] = {
        pair.b, {pair.c.vertex, pair.first, 0}, {vertex, pair.second, pair.turn}};
    const Corner three[3] = {
        pair.d, {pair.b.vertex, third, back}, {vertex, fourth, 0}};
    const Corner four[3] = {
        pair.a, {pair.d.vertex, pair.second, 0}, {vertex, pair.first, back}};
    put(mesh, pair.first, one);
    put(mesh, third, two);
    put(mesh, pair.second, three);
    put(mesh, fourth, four);
    attach(mesh, &pair.b, third);
    attach(mesh, &pair.a, fourth);
    CpGeomQueue queue = {CP_GEOM_NONE};
    cp_geom_queue_add(mesh, &queue, pair.first);
    cp_geom_queue_add(mesh, &queue, pair.second);
    cp_geom_queue_add(mesh, &queue, third);
    cp_geom_queue_add(mesh, &queue, fourth);
    improve_around(mesh, &queue);
}

static bool is_here(const CpGeomMesh *mesh, int32_t vertex, CpBoardPoint point)
{
    return (bool)(vertex >= 0 && vertex < (int32_t)mesh->vertex_count
                  && at(mesh, vertex).x == point.x && at(mesh, vertex).y == point.y);
}

/* An outline is one line after the other, so the start of a line is the end of the last one. The
 * caller can also know the vertex. In both cases, no search is necessary if the last triangle has
 * this vertex. With another triangle, the next search would start at another place. */
int32_t cp_geom_tri_point(CpGeomMesh *mesh, CpBoardPoint point)
{
    const int32_t known = is_here(mesh, mesh->recent, point) ? mesh->recent : mesh->hint;
    if (is_here(mesh, known, point)
        && cp_geom_tri_corner(&mesh->triangles[mesh->last], known) >= 0) {
        mesh->recent = known;
        return known;
    }
    const int32_t near = mesh->near >= 0 && mesh->near < (int32_t)mesh->vertex_count
        ? mesh->vertices[mesh->near].triangle : CP_GEOM_NONE;
    int32_t triangle = cp_geom_tri_find_from(mesh, near, point);
    mesh->near = CP_GEOM_NONE;
    if (triangle < 0) {
        (void)cp_geom_fail(mesh, CP_GEOM_OUT_OF_RANGE);
        return CP_GEOM_NONE;
    }
    mesh->last = triangle;
    CpGeomEdge on = {triangle, CP_GEOM_NONE};
    for (int32_t i = 0; i < 3; ++i) {
        CpGeomEdge edge = {triangle, i};
        CpGeomSide side = cp_geom_tri_side(mesh, edge);
        if (side.from.x == point.x && side.from.y == point.y) {
            mesh->recent = mesh->triangles[triangle].vertex[i];
            return mesh->recent;
        }
        on.side = side_of(side, point) == 0 ? i : on.side;
    }
    if (vertex_room(mesh) < 1U || triangle_room(mesh) < 2U) {
        (void)cp_geom_fail(mesh, CP_GEOM_FULL);
        return CP_GEOM_NONE;
    }
    int32_t vertex = add_vertex(mesh, point);
    if (on.side >= 0) {
        split_side(mesh, on, vertex);
    } else {
        split_face(mesh, triangle, vertex);
    }
    mesh->last = mesh->vertices[vertex].triangle;
    mesh->recent = vertex;
    return vertex;
}

/* ---- Add a line -------------------------------------------------------- */

static Hit look(const CpGeomMesh *mesh, Ends ends)
{
    CpGeomSide line = line_of(mesh, ends);
    int32_t triangle = mesh->vertices[ends.from].triangle;
    Hit hit = {CP_GEOM_NONE, {CP_GEOM_NONE, CP_GEOM_NONE}};
    for (uint32_t i = 0U; i < mesh->triangle_count && triangle >= 0; ++i) {
        const CpGeomTriangle *item = &mesh->triangles[triangle];
        int32_t corner = cp_geom_tri_corner(item, ends.from);
        int32_t vertex = item->vertex[after(corner)];
        CpBoardPoint right = at(mesh, vertex);
        CpBoardPoint left = at(mesh, item->vertex[before(corner)]);
        int64_t right_side = side_of(line, right);
        if (right_side == 0 && cp_geom_along(line, right) > 0) {
            hit.vertex = vertex;
            return hit;
        }
        if (right_side < 0 && side_of(line, left) > 0) {
            hit.edge.triangle = triangle;
            hit.edge.side = after(corner);
            return hit;
        }
        triangle = item->next[before(corner)];
    }
    return hit;
}

/* The next side that the line crosses after an edge. Its first corner is right
 * of the line and its second corner is left. vertex is the corner after the
 * edge, and place is the side of the line where it is: 0 for a corner on the
 * line. */
typedef struct {
    CpGeomEdge edge;
    int32_t vertex;
    int place;
} Step;

static Step step_over(const CpGeomMesh *mesh, Ends ends, CpGeomEdge edge)
{
    CpGeomEdge mate = cp_geom_tri_mate(mesh, edge);
    int32_t vertex = mesh->triangles[mate.triangle].vertex[before(mate.side)];
    int64_t place = side_of(line_of(mesh, ends), at(mesh, vertex));
    Step step = {
        {mate.triangle, place > 0 ? after(mate.side) : before(mate.side)},
        vertex, (place > 0) - (place < 0)
    };
    return step;
}

/* Follow the line up to the first corner on it or the first edge. */
static Hit follow(const CpGeomMesh *mesh, Ends ends, CpGeomEdge first)
{
    Hit hit = {CP_GEOM_NONE, first};
    for (uint32_t i = 0U; i < mesh->triangle_count; ++i) {
        if (mesh->triangles[hit.edge.triangle].turn[hit.edge.side] != 0) {
            return hit;
        }
        Step step = step_over(mesh, ends, hit.edge);
        if (step.place == 0) {
            hit.vertex = step.vertex;
            return hit;
        }
        hit.edge = step.edge;
    }
    return hit;
}

/* ---- Put a line through triangles --------------------------------------- */

typedef enum {
    LEFT = 0,
    RIGHT = 1
} Hand;

/* A line that crosses sides, but no edge and no corner. The triangles on it are
 * removed one after the other. Each side around them then waits for a new triangle:
 * those on the left of the line in one chain, and those on the right in another one.
 * Each chain starts at the start of the line, and each other corner has the side to
 * the corner before it. When the last three corners of a chain can be a triangle on
 * its side of the line, they become one, and only its side to the line waits. At the
 * end, only the line itself waits in both chains.
 *
 * Each corner that waits is farther from the line than the one before it. Without
 * this, the chain would cover the later corner from the line. So a corner that
 * comes back to an earlier one, along the same side, first closes a triangle at this
 * side, and the later triangle on its other side is still there to know it.
 *
 * The chains use the free lines of the memory: the left one from the start, the
 * right one from the end. The new triangles use the places of the old ones: there are
 * never more, because each corner after the first two gives at most one triangle. */
typedef struct {
    CpGeomMesh *mesh;
    CpGeomQueue unused;
    uint32_t count[2];
} Cut;

static CpGeomLine *waiting_at(const Cut *cut, Hand hand, uint32_t index)
{
    const CpGeomMemory *memory = cut->mesh->memory;
    return &memory->lines[hand == LEFT ? memory->lines_used + index
                                       : memory->line_capacity - 1U - index];
}

/* The side from this corner to the corner before it, in the direction of its
 * triangle. */
static Corner waiting_side(const Cut *cut, Hand hand, uint32_t index)
{
    const CpGeomLine *line = waiting_at(cut, hand, index);
    const Corner side = {
        waiting_at(cut, hand, hand == LEFT ? index : index - 1U)->vertex,
        line->next, (int16_t)line->turn};
    return side;
}

static void put_waiting(Cut *cut, Hand hand, const Corner *corner)
{
    CpGeomLine *line = waiting_at(cut, hand, cut->count[hand]);
    line->vertex = corner->vertex;
    line->next = corner->next;
    line->turn = corner->turn;
    cut->count[hand]++;
}

/* Make a triangle from the last three corners, if it is on this side of the chain.
 * Its long side waits then. */
static bool close_corner(Cut *cut, Hand hand)
{
    CpGeomMesh *mesh = cut->mesh;
    if (cut->count[hand] < 3U || cut->unused.head < 0) {
        return false;
    }
    const uint32_t last = cut->count[hand] - 1U;
    const int32_t end = waiting_at(cut, hand, last)->vertex;
    const int32_t start = waiting_at(cut, hand, last - 2U)->vertex;
    const Corner after = waiting_side(cut, hand, last);
    const Corner before = waiting_side(cut, hand, last - 1U);
    const Corner corners[3] = {
        hand == LEFT ? after : before, hand == LEFT ? before : after,
        {hand == LEFT ? start : end, CP_GEOM_NONE, 0}};
    const CpGeomSide side = {at(mesh, corners[0].vertex), at(mesh, corners[1].vertex)};
    if (side_of(side, at(mesh, corners[2].vertex)) <= 0) {
        return false;
    }
    const Corner closed = {end, cp_geom_queue_take(mesh, &cut->unused), 0};
    put(mesh, closed.next, corners);
    attach(mesh, &after, closed.next);
    attach(mesh, &before, closed.next);
    cut->count[hand] = last - 1U;
    put_waiting(cut, hand, &closed);
    return true;
}

static bool add_waiting(Cut *cut, Hand hand, const Corner *corner)
{
    const CpGeomMemory *memory = cut->mesh->memory;
    if (memory->line_capacity - memory->lines_used <= cut->count[LEFT] + cut->count[RIGHT]) {
        return cp_geom_fail(cut->mesh, CP_GEOM_FULL);
    }
    put_waiting(cut, hand, corner);
    bool more = true;
    for (uint32_t i = cut->count[hand]; more && i > 2U; --i) {
        more = close_corner(cut, hand);
    }
    return true;
}

/* Remove a triangle that the line enters through edge. The first corner of edge is
 * left of the line and the second is right. The sides that the line does not cross
 * wait. edge gets the side where the line enters the next triangle. At the end of
 * the line it has no triangle. */
static bool cut_triangle(Cut *cut, Ends ends, CpGeomEdge *edge)
{
    CpGeomMesh *mesh = cut->mesh;
    const CpGeomTriangle old = mesh->triangles[edge->triangle];
    const Corner left = corner_of(&old, before(edge->side));
    Corner right = corner_of(&old, after(edge->side));
    right.vertex = left.vertex;
    const int64_t place = side_of(line_of(mesh, ends), at(mesh, left.vertex));
    cp_geom_queue_add(mesh, &cut->unused, edge->triangle);
    const bool done = (bool)((place < 0 || add_waiting(cut, LEFT, &left))
        && (place > 0 || add_waiting(cut, RIGHT, &right)));
    if (!done || place == 0) {
        edge->triangle = CP_GEOM_NONE;
        return done;
    }
    edge->triangle = place > 0 ? right.next : left.next;
    edge->side = cp_geom_tri_corner(&mesh->triangles[edge->triangle],
                                    place > 0 ? left.vertex : old.vertex[edge->side]);
    return true;
}

/* Make the line a side of two triangles. edge is the first side that it crosses. */
static bool carve(CpGeomMesh *mesh, Ends ends, CpGeomEdge edge)
{
    Cut cut = {mesh, {CP_GEOM_NONE}, {0U, 0U}};
    mesh->unsettled = true;
    const CpGeomTriangle first = mesh->triangles[edge.triangle];
    const Corner start = {ends.from, CP_GEOM_NONE, 0};
    const Corner left = corner_of(&first, after(edge.side));
    Corner right = corner_of(&first, before(edge.side));
    right.vertex = first.vertex[edge.side];
    CpGeomEdge next = cp_geom_tri_mate(mesh, edge);
    cp_geom_queue_add(mesh, &cut.unused, edge.triangle);
    bool done = (bool)(add_waiting(&cut, LEFT, &start) && add_waiting(&cut, RIGHT, &start)
        && add_waiting(&cut, LEFT, &left) && add_waiting(&cut, RIGHT, &right));
    for (uint32_t i = 0U; done && next.triangle >= 0 && i < mesh->triangle_count; ++i) {
        done = cut_triangle(&cut, ends, &next);
    }
    if (!done || cut.count[LEFT] != 2U || cut.count[RIGHT] != 2U) {
        return cp_geom_fail(mesh, CP_GEOM_LIMIT);
    }
    const Corner back = waiting_side(&cut, LEFT, 1U);
    const Corner forward = waiting_side(&cut, RIGHT, 1U);
    attach(mesh, &back, forward.next);
    attach(mesh, &forward, back.next);
    return true;
}

static bool push_line(CpGeomMesh *mesh, CpGeomSide side, int32_t turn)
{
    CpGeomMemory *memory = mesh->memory;
    if (cp_geom_is_point(side) || turn == 0) {
        return true;
    }
    if (memory->lines_used >= memory->line_capacity) {
        return cp_geom_fail(mesh, CP_GEOM_FULL);
    }
    const CpGeomLine line = {.from = side.from, .to = side.to, .turn = turn};
    memory->lines[memory->lines_used] = line;
    memory->lines_used++;
    return true;
}

void cp_geom_tri_clear(CpGeomMesh *mesh, CpGeomEdge edge)
{
    CpGeomEdge mate = cp_geom_tri_mate(mesh, edge);
    mesh->triangles[edge.triangle].turn[edge.side] = 0;
    mesh->triangles[mate.triangle].turn[mate.side] = 0;
    mesh->unsettled = true;
}

/* Add the turn to the side between two corners that are next to each other. */
static bool add_turn(CpGeomMesh *mesh, Ends ends, int32_t turn)
{
    CpGeomEdge edge = {mesh->vertices[ends.from].triangle, CP_GEOM_NONE};
    for (uint32_t i = 0U; i < mesh->triangle_count && edge.triangle >= 0; ++i) {
        const CpGeomTriangle *item = &mesh->triangles[edge.triangle];
        edge.side = cp_geom_tri_corner(item, ends.from);
        if (item->vertex[after(edge.side)] == ends.to) {
            break;
        }
        edge.triangle = item->next[before(edge.side)];
    }
    if (edge.triangle < 0) {
        return cp_geom_fail(mesh, CP_GEOM_LIMIT);
    }
    int32_t sum = mesh->triangles[edge.triangle].turn[edge.side] + turn;
    if (sum > TURN_MAX || sum < -TURN_MAX) {
        return cp_geom_fail(mesh, CP_GEOM_LIMIT);
    }
    CpGeomEdge mate = cp_geom_tri_mate(mesh, edge);
    mesh->triangles[edge.triangle].turn[edge.side] = (int16_t)sum;
    mesh->triangles[mate.triangle].turn[mate.side] = (int16_t)-sum;
    mesh->unsettled = (bool)(mesh->unsettled || sum == 0);
    return true;
}

static bool is_at(CpGeomSide side, CpBoardPoint point)
{
    return (bool)((side.from.x == point.x && side.from.y == point.y)
        || (side.to.x == point.x && side.to.y == point.y));
}

/* A corner next to the point, also diagonally. */
static bool is_next_to(CpBoardPoint corner, CpBoardPoint point)
{
    CpGeomSide line = {corner, point};
    return (bool)(cp_geom_square(line) <= 2);
}

/* Where a line and an edge cross. The point is rounded. A new corner next to an
 * old one would make another edge of the old corner cross the line again, one
 * nanometre farther, and so on. So the old corner then takes its place. */
static CpBoardPoint crossing_of(CpGeomSide side, CpGeomSide other)
{
    double start = (double)side_of(other, side.from);
    double end = (double)side_of(other, side.to);
    const CpBoardPoint cross = cp_geom_at(side, start / (start - end));
    const CpBoardPoint corners[4] = {other.from, other.to, side.from, side.to};
    for (int i = 0; i < 4; ++i) {
        if (is_next_to(corners[i], cross)) {
            return corners[i];
        }
    }
    return cross;
}

/* The line crosses an edge. Give both a common corner. Both can move by less
 * than 2 nm. */
static bool cross_edge(CpGeomMesh *mesh, const CpGeomLine *line, CpGeomEdge edge)
{
    CpGeomSide side = {line->from, line->to};
    CpGeomSide other = cp_geom_tri_side(mesh, edge);
    int32_t turn = mesh->triangles[edge.triangle].turn[edge.side];
    const CpBoardPoint cross = crossing_of(side, other);
    CpGeomSide first = {side.from, cross};
    CpGeomSide second = {cross, side.to};
    bool done = true;
    if (!is_at(other, cross)) {
        CpGeomSide low = {other.from, cross};
        CpGeomSide high = {cross, other.to};
        cp_geom_tri_clear(mesh, edge);
        done = (bool)(push_line(mesh, low, turn) && push_line(mesh, high, turn));
    }
    return (bool)(done && push_line(mesh, second, line->turn)
        && push_line(mesh, first, line->turn));
}

/* Add the first part of a line. What is left goes back to the stack. */
static bool add_part(CpGeomMesh *mesh, const CpGeomLine *line)
{
    Ends ends = {cp_geom_tri_point(mesh, line->from), CP_GEOM_NONE};
    ends.to = ends.from >= 0 ? cp_geom_tri_point(mesh, line->to) : CP_GEOM_NONE;
    if (ends.to < 0) {
        return false;
    }
    Hit hit = look(mesh, ends);
    if (hit.vertex < 0 && hit.edge.triangle >= 0) {
        const CpGeomEdge first = hit.edge;
        hit = follow(mesh, ends, first);
        if (hit.vertex < 0) {
            return cross_edge(mesh, line, hit.edge);
        }
        ends.to = hit.vertex;
        if (!carve(mesh, ends, first)) {
            return false;
        }
    }
    if (hit.vertex < 0) {
        return cp_geom_fail(mesh, CP_GEOM_LIMIT);
    }
    ends.to = hit.vertex;
    CpGeomSide rest = {at(mesh, hit.vertex), line->to};
    return (bool)(add_turn(mesh, ends, line->turn) && push_line(mesh, rest, line->turn));
}

bool cp_geom_tri_line(CpGeomMesh *mesh, const CpGeomLine *line)
{
    CpGeomMemory *memory = mesh->memory;
    uint32_t base = memory->lines_used;
    CpGeomSide side = {line->from, line->to};
    bool done = push_line(mesh, side, line->turn);
    for (uint32_t i = 0U; done && memory->lines_used > base; ++i) {
        memory->lines_used--;
        CpGeomLine part = memory->lines[memory->lines_used];
        done = i < (uint32_t)LINE_STEPS ? add_part(mesh, &part)
                                       : cp_geom_fail(mesh, CP_GEOM_LIMIT);
    }
    memory->lines_used = base;
    return done;
}
