#include "geom_net.h"

/* The shortest path in the copper.
 *
 * A shortest path is straight between corners of the copper. The search looks
 * from a root, which is a port, a link or a corner, through the triangles. Its
 * view is limited by two corners. All tests of the view are exact, because they
 * compare corners and never a calculated point. The search takes the shortest
 * possible total length first, so the first path to a port is the shortest. */

enum {
    STEP_ROOT = -1,
    STEP_GOAL = -2,
    EXACT_GOALS = 4,
    LIMIT_FACTOR = 64
};

/* A smaller improvement is rounding, in nanometres. */
static const double same_cost = 1e-6;
static const double no_cost = 1e30;

/* Roots have one number each: the corners of each layer, then the places where
 * a link touches a layer, then the ports of the start. */
typedef struct {
    CpGeomNet *net;
    const CpGeomEnds *ends;
    CpGeomPlaces places;
    CpGeomHeap heap;
    int32_t first[CP_GEOM_MAX_LAYERS];
    int32_t first_joint;
    int32_t first_port;
    CpBoardPoint goals[CP_GEOM_MAX_PORTS];
    uint32_t goal_count;
    bool last_known; /* The last point of to_goal and its distance. */
    CpBoardPoint last;
    double last_distance;
    bool full;
} Search;

typedef struct {
    int32_t id;
    int32_t layer;
    CpBoardPoint at;
    double cost;
    int32_t back;
} Root;

/* A view from a root through a side of a triangle. left and right are vertices
 * of the layer. */
typedef struct {
    CpGeomEdge edge;
    int32_t left;
    int32_t right;
} View;

static CpGeomMesh *mesh_of(const Search *search, const Root *root)
{
    return &search->net->layers[root->layer];
}

static Root root_of(const Search *search, int32_t id)
{
    const CpGeomNet *net = search->net;
    Root root = {.id = id, .back = CP_GEOM_NONE};
    if (id >= search->first_port) {
        const CpGeomPort *port = &search->ends->from[id - search->first_port];
        root.layer = (int32_t)port->layer;
        root.at = port->at;
    } else if (id >= search->first_joint) {
        uint32_t place = (uint32_t)(id - search->first_joint);
        root.layer = (int32_t)(place % net->layer_count);
        root.at = net->links[place / net->layer_count].at;
        root.cost = net->state[place].cost;
        root.back = net->state[place].back;
    } else {
        for (uint32_t i = 1U; i < net->layer_count; ++i) {
            root.layer = id >= search->first[i] ? (int32_t)i : root.layer;
        }
        const CpGeomVertex *vertex =
            &net->layers[root.layer].vertices[id - search->first[root.layer]];
        root.at = vertex->at;
        root.cost = vertex->cost;
        root.back = vertex->back;
    }
    return root;
}

static double distance_to(CpBoardPoint from, CpBoardPoint to)
{
    CpGeomSide line = {from, to};
    return cp_geom_span(line);
}

/* The search asks for this at each step, and it can have hundreds of goals. So it compares the exact
 * squares and needs only one square root. It keeps the answer for the last point, because it looks in many
 * directions from one root. */
static double to_goal(Search *search, CpBoardPoint point)
{
    if (search->last_known && point.x == search->last.x && point.y == search->last.y) {
        return search->last_distance;
    }
    int64_t best = INT64_MAX;
    for (uint32_t i = 0U; i < search->goal_count; ++i) {
        const int64_t x = (int64_t)search->goals[i].x - point.x;
        const int64_t y = (int64_t)search->goals[i].y - point.y;
        const int64_t square = x * x + y * y;
        best = square < best ? square : best;
    }
    search->last_known = true;
    search->last = point;
    search->last_distance = search->goal_count > 0U ? sqrt((double)best) : no_cost;
    return search->last_distance;
}

static void push(Search *search, const CpGeomStep *step)
{
    if (!cp_geom_heap_push(&search->heap, step)) {
        search->full = true;
    }
}

/* A corner or a joint is reached. via is the triangle where the path arrives. */
typedef struct {
    int32_t id;
    int32_t via;
    double distance;
} Arrival;

static void reach(Search *search, const Root *root, Arrival arrival)
{
    CpGeomNet *net = search->net;
    double cost = root->cost + arrival.distance;
    double *best = NULL;
    int32_t *back = NULL;
    if (arrival.id >= search->first_joint) {
        CpGeomLinkState *state = &net->state[arrival.id - search->first_joint];
        best = &state->cost;
        back = &state->back;
    } else {
        CpGeomVertex *vertex =
            &mesh_of(search, root)->vertices[arrival.id - search->first[root->layer]];
        best = &vertex->cost;
        back = &vertex->back;
    }
    if (cost >= *best - same_cost) {
        return;
    }
    *best = cost;
    *back = root->id;
    CpBoardPoint at = root_of(search, arrival.id).at;
    const CpGeomStep step = {
        .key = cost + to_goal(search, at), .cost = cost, .root = arrival.id,
        .left = CP_GEOM_NONE, .right = arrival.via, .side = STEP_ROOT
    };
    push(search, &step);
}

static void reach_goal(Search *search, const Root *root, uint32_t goal)
{
    double cost = root->cost + distance_to(root->at, search->ends->to[goal].at);
    const CpGeomStep step = {
        .key = cost, .cost = cost, .root = root->id, .left = (int32_t)goal,
        .right = CP_GEOM_NONE, .side = STEP_GOAL
    };
    push(search, &step);
}

/* ---- What a root sees ------------------------------------------------------ */

/* A shortest path can bend at a corner only when the copper around the corner
 * is more than half a circle. */
static bool can_bend(const CpGeomMesh *mesh, int32_t index)
{
    const CpGeomVertex *vertex = &mesh->vertices[index];
    if (vertex->before < 0 || vertex->after < 0) {
        return false;
    }
    CpGeomSide side = {mesh->vertices[vertex->before].at, vertex->at};
    return (bool)(cp_geom_side_of(side, mesh->vertices[vertex->after].at) < 0);
}

/* A corner where no path can bend still gets its cost, for is_worse. */
static void see_corner(Search *search, const Root *root, CpGeomEdge corner)
{
    const CpGeomMesh *mesh = mesh_of(search, root);
    int32_t index = mesh->triangles[corner.triangle].vertex[corner.side];
    CpGeomVertex *vertex = &mesh->vertices[index];
    double distance = distance_to(root->at, vertex->at);
    if (can_bend(mesh, index)) {
        Arrival arrival = {search->first[root->layer] + index, corner.triangle, distance};
        reach(search, root, arrival);
    } else if (root->cost + distance < vertex->cost) {
        vertex->cost = root->cost + distance;
    }
}

/* The point is in the view, or on its limit. */
static bool in_view(const CpGeomMesh *mesh, const Root *root, const View *view,
                    CpBoardPoint point)
{
    if (view->left < 0) {
        return true;
    }
    CpGeomSide left = {root->at, mesh->vertices[view->left].at};
    CpGeomSide right = {root->at, mesh->vertices[view->right].at};
    return (bool)(cp_geom_side_of(left, point) <= 0 && cp_geom_side_of(right, point) >= 0);
}

/* The ports and the links in the triangle of the view. */
static void see_places(Search *search, const Root *root, const View *view)
{
    const CpGeomNet *net = search->net;
    const CpGeomMesh *mesh = mesh_of(search, root);
    int32_t triangle = view->edge.triangle;
    for (uint32_t i = 0U; i < search->ends->to_count; ++i) {
        if (search->places.to[i] == triangle
            && search->ends->to[i].layer == (uint32_t)root->layer
            && in_view(mesh, root, view, search->ends->to[i].at)) {
            reach_goal(search, root, i);
        }
    }
    int32_t place = mesh->triangles[triangle].port;
    for (uint32_t i = 0U; place >= 0 && i < net->joints; ++i) {
        CpBoardPoint at = net->links[(uint32_t)place / net->layer_count].at;
        if (in_view(mesh, root, view, at)) {
            Arrival arrival = {
                search->first_joint + place, triangle, distance_to(root->at, at)};
            reach(search, root, arrival);
        }
        place = net->state[place].next;
    }
}

/* Where the limit of a view crosses a side, as a part of the side. */
static double limit_at(CpGeomSide ray, CpGeomSide side, double other)
{
    double start = (double)cp_geom_side_of(ray, side.from);
    double end = (double)cp_geom_side_of(ray, side.to);
    double part = start != end ? start / (start - end) : other;
    part = part < 0.0 ? 0.0 : part;
    return part > 1.0 ? 1.0 : part;
}

/* The part of a side that a view sees. */
typedef struct {
    CpGeomSide side;
    double low;
    double high;
} Window;

static Window window_of(const CpGeomMesh *mesh, const Root *root, const View *view)
{
    CpGeomSide left = {root->at, mesh->vertices[view->left].at};
    CpGeomSide right = {root->at, mesh->vertices[view->right].at};
    Window window = {cp_geom_tri_side(mesh, view->edge), 0.0, 1.0};
    window.low = limit_at(left, window.side, 0.0);
    window.high = limit_at(right, window.side, 1.0);
    return window;
}

/* The length from the root to a point on the side. */
static double to_side(const Window *window, CpBoardPoint root, double part)
{
    double x = (double)window->side.from.x - (double)root.x
        + part * ((double)window->side.to.x - (double)window->side.from.x);
    double y = (double)window->side.from.y - (double)root.y
        + part * ((double)window->side.to.y - (double)window->side.from.y);
    return sqrt(x * x + y * y);
}

/* Each point of the window has a shorter path along the side from one of its
 * ends. It is sufficient to compare the point that is farthest from this end:
 * nearer to the end, the path along the side only gets better. So the shortest
 * path does not go through this window. */
static bool is_worse(const CpGeomMesh *mesh, const Root *root, const View *view,
                     const Window *window)
{
    static const double margin = 1e-3;
    const CpGeomTriangle *triangle = &mesh->triangles[view->edge.triangle];
    double from = mesh->vertices[triangle->vertex[view->edge.side]].cost;
    double to = mesh->vertices[triangle->vertex[cp_geom_after(view->edge.side)]].cost;
    double length = cp_geom_span(window->side);
    double high = root->cost + to_side(window, root->at, window->high) - margin;
    double low = root->cost + to_side(window, root->at, window->low) - margin;
    return (bool)(from + window->high * length < high
        || to + (1.0 - window->low) * length < low);
}

/* The shortest line from the root through the window to a goal. */
static double through(const Window *window, CpBoardPoint root, CpBoardPoint goal)
{
    double square = (double)cp_geom_square(window->side);
    double length = sqrt(square);
    double root_height = fabs((double)cp_geom_side_of(window->side, root)) / length;
    double goal_height = fabs((double)cp_geom_side_of(window->side, goal)) / length;
    double root_part = (double)cp_geom_along(window->side, root) / square;
    double goal_part = (double)cp_geom_along(window->side, goal) / square;
    double sum = root_height + goal_height;
    double part = sum > 0.0
        ? (root_part * goal_height + goal_part * root_height) / sum : goal_part;
    part = part < window->low ? window->low : part;
    part = part > window->high ? window->high : part;
    double first = (part - root_part) * length;
    double second = (part - goal_part) * length;
    return sqrt(root_height * root_height + first * first)
        + sqrt(goal_height * goal_height + second * second);
}

/* The lowest possible length of a path through the window. */
static double lowest(Search *search, const Root *root, const Window *window)
{
    if (search->goal_count > (uint32_t)EXACT_GOALS) {
        return to_goal(search, root->at);
    }
    double best = no_cost;
    for (uint32_t i = 0U; i < search->goal_count; ++i) {
        double length = through(window, root->at, search->goals[i]);
        best = length < best ? length : best;
    }
    return best;
}

/* Look through a side into the next triangle. */
static void look_through(Search *search, const Root *root, const View *view)
{
    const CpGeomMesh *mesh = mesh_of(search, root);
    if (mesh->triangles[view->edge.triangle].turn[view->edge.side] != 0) {
        return;
    }
    const View next = {cp_geom_tri_mate(mesh, view->edge), view->left, view->right};
    const Window window = window_of(mesh, root, &next);
    if (is_worse(mesh, root, &next, &window)) {
        return;
    }
    const CpGeomStep step = {
        .key = root->cost + lowest(search, root, &window), .cost = root->cost,
        .root = root->id, .left = view->left, .right = view->right,
        .side = 3 * next.edge.triangle + next.edge.side
    };
    push(search, &step);
}

/* The view enters a triangle through a side. The first corner of the side is on
 * the left. */
static void expand_view(Search *search, const Root *root, const CpGeomStep *step)
{
    const CpGeomMesh *mesh = mesh_of(search, root);
    const View view = {{step->side / 3, step->side % 3}, step->left, step->right};
    CpGeomEdge corner = {view.edge.triangle, cp_geom_before(view.edge.side)};
    int32_t index = mesh->triangles[corner.triangle].vertex[corner.side];
    CpBoardPoint point = mesh->vertices[index].at;
    CpGeomSide left = {root->at, mesh->vertices[view.left].at};
    CpGeomSide right = {root->at, mesh->vertices[view.right].at};
    const Window window = window_of(mesh, root, &view);
    if (is_worse(mesh, root, &view, &window)) {
        return;
    }
    int64_t from_left = cp_geom_side_of(left, point);
    int64_t from_right = cp_geom_side_of(right, point);
    see_places(search, root, &view);
    if (from_left <= 0 && from_right >= 0) {
        see_corner(search, root, corner);
    }
    if (from_right > 0) {
        const View next = {{corner.triangle, cp_geom_after(view.edge.side)},
                           from_left <= 0 ? index : view.left, view.right};
        look_through(search, root, &next);
    }
    if (from_left < 0) {
        const View next = {corner, view.left, from_right >= 0 ? index : view.right};
        look_through(search, root, &next);
    }
}

/* ---- Roots ----------------------------------------------------------------- */

/* The previous point of the path and the edges at a corner. Only a direction
 * where the path bends around the edge can be a part of a shortest path. */
typedef struct {
    bool known;
    CpGeomSide arrival;
    CpBoardPoint before;
    CpBoardPoint after;
} Bend;

static Bend bend_at(const Search *search, const Root *root)
{
    const CpGeomMesh *mesh = mesh_of(search, root);
    Bend bend = {.known = false};
    if (root->id >= search->first_joint || root->back < 0) {
        return bend;
    }
    const CpGeomVertex *vertex = &mesh->vertices[root->id - search->first[root->layer]];
    bend.arrival.from = root_of(search, root->back).at;
    bend.arrival.to = root->at;
    bend.known = (bool)(vertex->before >= 0 && vertex->after >= 0
        && !cp_geom_is_point(bend.arrival));
    if (bend.known) {
        bend.before = mesh->vertices[vertex->before].at;
        bend.after = mesh->vertices[vertex->after].at;
    }
    return bend;
}

static bool is_bend(const Bend *bend, CpGeomSide side)
{
    bool to_left = (bool)(cp_geom_side_of(bend->arrival, bend->before) >= 0
        && cp_geom_side_of(bend->arrival, side.to) >= 0);
    bool to_right = (bool)(cp_geom_side_of(bend->arrival, bend->after) <= 0
        && cp_geom_side_of(bend->arrival, side.from) <= 0);
    return (bool)(!bend->known || to_left || to_right);
}

/* Look from a corner of a triangle through its opposite side. */
static void look_from_corner(Search *search, const Root *root, CpGeomEdge corner,
                             const Bend *bend)
{
    const CpGeomMesh *mesh = mesh_of(search, root);
    const CpGeomTriangle *triangle = &mesh->triangles[corner.triangle];
    CpGeomEdge first = {corner.triangle, cp_geom_after(corner.side)};
    CpGeomEdge second = {corner.triangle, cp_geom_before(corner.side)};
    const View all = {corner, CP_GEOM_NONE, CP_GEOM_NONE};
    see_places(search, root, &all);
    if (is_bend(bend, cp_geom_tri_side(mesh, first))) {
        const View view = {first, triangle->vertex[second.side], triangle->vertex[first.side]};
        see_corner(search, root, first);
        see_corner(search, root, second);
        look_through(search, root, &view);
    }
}

/* Look from a corner of the copper in all directions that are connected to the
 * triangle where the path arrives. */
static void look_around(Search *search, const Root *root, CpGeomEdge corner)
{
    const CpGeomMesh *mesh = mesh_of(search, root);
    const Bend bend = bend_at(search, root);
    int32_t vertex = mesh->triangles[corner.triangle].vertex[corner.side];
    CpGeomEdge place = corner;
    bool closed = false;
    for (uint32_t i = 0U; i <= mesh->triangle_count; ++i) {
        const CpGeomTriangle *triangle = &mesh->triangles[place.triangle];
        look_from_corner(search, root, place, &bend);
        if (triangle->turn[cp_geom_before(place.side)] != 0) {
            break;
        }
        place.triangle = triangle->next[cp_geom_before(place.side)];
        place.side = cp_geom_tri_corner(&mesh->triangles[place.triangle], vertex);
        closed = (bool)(place.triangle == corner.triangle);
        if (closed) {
            return;
        }
    }
    place = corner;
    for (uint32_t i = 0U; i <= mesh->triangle_count; ++i) {
        const CpGeomTriangle *triangle = &mesh->triangles[place.triangle];
        if (triangle->turn[place.side] != 0) {
            break;
        }
        place.triangle = triangle->next[place.side];
        place.side = cp_geom_tri_corner(&mesh->triangles[place.triangle], vertex);
        look_from_corner(search, root, place, &bend);
    }
}

/* Look from a point in a triangle. */
static void look_from_point(Search *search, const Root *root, int32_t index)
{
    const CpGeomMesh *mesh = mesh_of(search, root);
    const CpGeomTriangle *triangle = &mesh->triangles[index];
    for (int32_t i = 0; i < 3; ++i) {
        CpGeomEdge corner = {index, i};
        CpBoardPoint at = mesh->vertices[triangle->vertex[i]].at;
        if (at.x == root->at.x && at.y == root->at.y) {
            look_around(search, root, corner);
            return;
        }
    }
    const View all = {{index, 0}, CP_GEOM_NONE, CP_GEOM_NONE};
    see_places(search, root, &all);
    for (int32_t i = 0; i < 3; ++i) {
        const View view = {
            {index, i}, triangle->vertex[cp_geom_after(i)], triangle->vertex[i]};
        CpGeomEdge corner = {index, i};
        see_corner(search, root, corner);
        look_through(search, root, &view);
    }
}

static void expand_joint(Search *search, const Root *root)
{
    const CpGeomNet *net = search->net;
    uint32_t place = (uint32_t)(root->id - search->first_joint);
    uint32_t base = place - (uint32_t)root->layer;
    for (uint32_t i = 0U; i < net->layer_count; ++i) {
        if (i != (uint32_t)root->layer && net->state[base + i].triangle >= 0) {
            double depth = fabs((double)(net->depth[i] - net->depth[root->layer]));
            Arrival arrival = {search->first_joint + (int32_t)(base + i), CP_GEOM_NONE, depth};
            reach(search, root, arrival);
        }
    }
    look_from_point(search, root, net->state[place].triangle);
}

static void expand_root(Search *search, const Root *root, int32_t via)
{
    if (root->id >= search->first_port) {
        look_from_point(search, root, search->places.from[root->id - search->first_port]);
    } else if (root->id >= search->first_joint) {
        expand_joint(search, root);
    } else {
        const CpGeomMesh *mesh = mesh_of(search, root);
        CpGeomEdge corner = {via, cp_geom_tri_corner(&mesh->triangles[via],
            root->id - search->first[root->layer])};
        look_around(search, root, corner);
    }
}

/* ---- Search ---------------------------------------------------------------- */

static CpGeomStatus start(Search *search)
{
    CpGeomNet *net = search->net;
    int32_t next = 0;
    for (uint32_t layer = 0U; layer < net->layer_count; ++layer) {
        CpGeomMesh *mesh = &net->layers[layer];
        search->first[layer] = next;
        next += (int32_t)mesh->vertex_count;
        for (uint32_t i = 0U; i < mesh->vertex_count; ++i) {
            mesh->vertices[i].cost = no_cost;
            mesh->vertices[i].back = CP_GEOM_NONE;
        }
    }
    uint32_t joints = net->link_count * net->layer_count;
    for (uint32_t i = 0U; i < joints; ++i) {
        net->state[i].cost = no_cost;
        net->state[i].back = CP_GEOM_NONE;
    }
    search->first_joint = next;
    search->first_port = next + (int32_t)joints;
    for (uint32_t i = 0U; i < search->ends->to_count; ++i) {
        if (search->places.to[i] >= 0) {
            search->goals[search->goal_count] = search->ends->to[i].at;
            search->goal_count++;
        }
    }
    for (uint32_t i = 0U; i < search->ends->from_count; ++i) {
        const CpGeomStep step = {
            .key = to_goal(search, search->ends->from[i].at), .cost = 0.0,
            .root = search->first_port + (int32_t)i, .left = CP_GEOM_NONE,
            .right = CP_GEOM_NONE, .side = STEP_ROOT
        };
        if (search->places.from[i] >= 0) {
            push(search, &step);
        }
    }
    return search->full ? CP_GEOM_FULL : CP_GEOM_OK;
}

static CpGeomStatus run(Search *search, CpGeomStep *last)
{
    uint64_t limit = (uint64_t)search->heap.capacity * (uint64_t)LIMIT_FACTOR;
    for (uint64_t i = 0U; i <= limit; ++i) {
        if (search->full) {
            return CP_GEOM_FULL;
        }
        if (!cp_geom_heap_pop(&search->heap, last)) {
            return CP_GEOM_NOT_CONNECTED;
        }
        if (last->side == STEP_GOAL) {
            return CP_GEOM_OK;
        }
        const Root root = root_of(search, last->root);
        if (last->cost > root.cost) {
            continue;
        }
        if (last->side == STEP_ROOT) {
            expand_root(search, &root, last->right);
        } else {
            expand_view(search, &root, last);
        }
    }
    return CP_GEOM_LIMIT;
}

/* ---- Result ---------------------------------------------------------------- */

/* Go back from the goal. Two roots at the same place are one stop. */
typedef struct {
    CpGeomPath *path;
    CpGeomStop last;
    uint32_t left;
    bool write;
} Trail;

static void add_stop(Trail *trail, CpGeomStop stop)
{
    if (trail->write) {
        trail->left--;
        trail->path->stops[trail->left] = stop;
    } else {
        trail->path->stop_count++;
    }
    trail->last = stop;
}

static void follow_back(const Search *search, const CpGeomStep *goal, Trail *trail)
{
    const CpGeomPort *port = &search->ends->to[goal->left];
    CpGeomStop stop = {port->at, port->layer};
    int32_t id = goal->root;
    int32_t limit = search->first_port + CP_GEOM_MAX_PORTS;
    add_stop(trail, stop);
    for (int32_t i = 0; id >= 0 && i <= limit; ++i) {
        const Root root = root_of(search, id);
        stop.at = root.at;
        stop.layer = (uint32_t)root.layer;
        if (stop.layer != trail->last.layer && !trail->write) {
            int64_t depth = search->net->depth[stop.layer] - search->net->depth[trail->last.layer];
            trail->path->vertical += depth < 0 ? -depth : depth;
            trail->path->link_count++;
        }
        if (stop.layer != trail->last.layer || stop.at.x != trail->last.at.x
            || stop.at.y != trail->last.at.y) {
            add_stop(trail, stop);
        }
        id = root.back;
    }
}

CpGeomStatus cp_geom_path(CpGeomNet *net, const CpGeomEnds *ends, CpGeomPath *path)
{
    Search search = {.net = net, .ends = ends};
    CpGeomStep last = {.key = 0.0};
    CpGeomStatus status = cp_geom_ends_find(net, ends, &search.places);
    path->ports_skipped = search.places.skipped;
    if (status != CP_GEOM_OK) {
        return status;
    }
    if (path->stop_capacity > 0U && path->stops == NULL) {
        return CP_GEOM_BAD_INPUT;
    }
    search.heap = cp_geom_heap(net);
    status = start(&search);
    if (status == CP_GEOM_OK) {
        status = run(&search, &last);
    }
    if (status != CP_GEOM_OK) {
        return status;
    }
    path->stop_count = 0U;
    path->link_count = 0U;
    path->vertical = 0;
    path->length = cp_geom_round(last.cost);
    Trail trail = {.path = path, .write = false};
    follow_back(&search, &last, &trail);
    if (path->stop_count > path->stop_capacity) {
        return CP_GEOM_CUT;
    }
    trail.write = true;
    trail.left = path->stop_count;
    follow_back(&search, &last, &trail);
    return CP_GEOM_OK;
}
