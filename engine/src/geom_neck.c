#include "geom_net.h"

/* The widest way between two ports.
 *
 * All corners of the triangles are on edges of the copper. So a circle that moves
 * in the copper can go through a side of a triangle only when the side is not
 * shorter than its diameter. Each neck of the copper is also a side of a triangle:
 * see add_feet in geom_join.c. Thus the shortest side on the way of a center limits
 * the circle. The way starts and ends with a circle that covers the port, and it
 * goes through a link with circles that cover the link: see geom_room.c. The search
 * takes the widest way first. */

/* The width of a link without a limit. All real widths are smaller. */
static const double no_limit = 1e30;

enum {
    GOAL = -2,
    /* The number for entry 0 of the link state in the field back of a triangle.
     * Entry 1 has the number below it. */
    FIRST_ENTRY = -2
};

/* A triangle on a layer. */
typedef struct {
    int32_t triangle;
    int32_t layer;
} Spot;

/* from and to have one circle for each port. They are in the memory of the net, because
 * they are too large for the stack. */
typedef struct {
    CpGeomNet *net;
    const CpGeomEnds *ends;
    CpGeomPlaces places;
    CpGeomHeap heap;
    CpGeomCircle *from;
    CpGeomCircle *to;
} Search;

/* One function can use 16 KB of the stack: see docs/requirements.md. */
_Static_assert(sizeof(Search) <= 8192U, "a search is too large for the stack");

static CpGeomTriangle *triangle_at(const Search *search, Spot spot)
{
    return &search->net->layers[spot.layer].triangles[spot.triangle];
}

/* ---- Ports and links ---------------------------------------------------- */

/* A circle needs no more space than enough. Return the largest width of a circle. */
static double measure_ports(const Search *search, double enough, const CpGeomPort *ports,
                            const int32_t *triangles, uint32_t count, CpGeomCircle *circles)
{
    double most = 0.0;
    static const CpGeomCircle none = {.triangle = CP_GEOM_NONE};
    for (uint32_t i = 0U; i < count; ++i) {
        const CpGeomMesh *mesh = &search->net->layers[ports[i].layer];
        circles[i] = triangles[i] < 0
            ? none : cp_geom_circle_at(mesh, triangles[i], ports[i].at, enough);
        if (ports[i].width > 0) {
            circles[i].width = fmin(circles[i].width, (double)ports[i].width);
        }
        most = fmax(most, circles[i].width);
    }
    return most;
}

/* Measure the copper at each link one time, and put the circles into the lists of
 * their triangles. A circle is not wider than its link. */
static void measure_links(CpGeomNet *net)
{
    const uint32_t count = net->measured ? 0U : net->link_count * net->layer_count;
    for (uint32_t i = 0U; i < count; ++i) {
        const CpGeomLink *link = &net->links[i / net->layer_count];
        const CpGeomMesh *mesh = &net->layers[i % net->layer_count];
        CpGeomLinkState *state = &net->state[i];
        if (state->triangle >= 0) {
            state->circle = cp_geom_circle_at(
                mesh, state->triangle, link->at,
                link->width == INT32_MAX ? no_limit : (double)link->width);
            CpGeomTriangle *triangle = &mesh->triangles[state->circle.triangle];
            state->circle.next = triangle->circle;
            triangle->circle = (int32_t)i;
        }
    }
    net->measured = true;
}

/* ---- Search ------------------------------------------------------------- */

/* The width of a way and where it comes from: 3 * triangle + side in the same
 * layer, or FIRST_ENTRY - entry. */
typedef struct {
    double width;
    int32_t back;
} Way;

static bool reach(Search *search, Spot spot, Way way)
{
    CpGeomTriangle *triangle = triangle_at(search, spot);
    if (way.width <= triangle->cost) {
        return true;
    }
    triangle->cost = way.width;
    triangle->back = way.back;
    const CpGeomStep step = {
        .key = -way.width, .cost = way.width, .root = spot.triangle, .left = spot.layer
    };
    return cp_geom_heap_push(&search->heap, &step);
}

static bool cross_sides(Search *search, Spot spot, double width)
{
    const CpGeomMesh *mesh = &search->net->layers[spot.layer];
    const CpGeomTriangle *triangle = triangle_at(search, spot);
    bool done = true;
    for (int32_t i = 0; done && i < 3; ++i) {
        const CpGeomEdge edge = {spot.triangle, i};
        const Spot next = {triangle->next[i], spot.layer};
        if (triangle->turn[i] == 0 && next.triangle >= 0) {
            const double span = cp_geom_span(cp_geom_tri_side(mesh, edge));
            const Way way = {fmin(width, span), 3 * spot.triangle + i};
            done = reach(search, next, way);
        }
    }
    return done;
}

/* Go from one layer of a link to the others. */
static bool cross_link(Search *search, uint32_t entry, double width)
{
    const CpGeomNet *net = search->net;
    const uint32_t first = entry - entry % net->layer_count;
    const double most = fmin(width, net->state[entry].circle.width);
    bool done = true;
    for (uint32_t i = 0U; done && i < net->layer_count; ++i) {
        const CpGeomLinkState *there = &net->state[first + i];
        if (there->triangle >= 0 && first + i != entry) {
            const Spot next = {there->circle.triangle, (int32_t)i};
            const Way way = {fmin(most, there->circle.width), FIRST_ENTRY - (int32_t)entry};
            done = reach(search, next, way);
        }
    }
    return done;
}

static bool cross_links(Search *search, Spot spot, double width)
{
    const CpGeomNet *net = search->net;
    int32_t entry = triangle_at(search, spot)->circle;
    bool done = true;
    for (uint32_t i = 0U; done && entry >= 0 && i < net->joints; ++i) {
        done = cross_link(search, (uint32_t)entry, width);
        entry = net->state[entry].circle.next;
    }
    return done;
}

/* The way can end in this triangle. The end is a step of its own, because the
 * copper at the port can be the narrowest place. */
static bool reach_goals(Search *search, Spot spot, double width)
{
    const uint32_t count =
        triangle_at(search, spot)->queued != 0 ? search->ends->to_count : 0U;
    bool done = true;
    for (uint32_t i = 0U; done && i < count; ++i) {
        const double end = fmin(width, search->to[i].width);
        const CpGeomStep step = {.key = -end, .cost = end, .root = (int32_t)i, .left = GOAL};
        done = search->to[i].triangle != spot.triangle
            || search->ends->to[i].layer != (uint32_t)spot.layer
            || cp_geom_heap_push(&search->heap, &step);
    }
    return done;
}

static bool leave_ports(Search *search)
{
    bool done = true;
    for (uint32_t i = 0U; done && i < search->ends->from_count; ++i) {
        const Spot spot = {search->from[i].triangle, (int32_t)search->ends->from[i].layer};
        const Way way = {search->from[i].width, CP_GEOM_NONE};
        done = spot.triangle < 0 || reach(search, spot, way);
    }
    return done;
}

static CpGeomStatus widest_way(Search *search, CpGeomStep *goal)
{
    const uint64_t limit = (uint64_t)search->heap.capacity * 64U;
    bool done = leave_ports(search);
    for (uint64_t i = 0U; done && i <= limit; ++i) {
        if (!cp_geom_heap_pop(&search->heap, goal)) {
            return CP_GEOM_NOT_CONNECTED;
        }
        const Spot spot = {goal->root, goal->left};
        if (goal->left == GOAL) {
            return CP_GEOM_OK;
        }
        if (goal->cost < triangle_at(search, spot)->cost) {
            continue;
        }
        done = reach_goals(search, spot, goal->cost) && cross_sides(search, spot, goal->cost)
            && cross_links(search, spot, goal->cost);
    }
    return done ? CP_GEOM_LIMIT : CP_GEOM_FULL;
}

/* ---- Result ------------------------------------------------------------- */

/* A circle at a port or at a link limits the way. */
static void use_circle(const Search *search, const CpGeomCircle *circle, uint32_t layer,
                       CpGeomNeck *neck)
{
    const CpGeomSide touch = cp_geom_circle_touch(&search->net->layers[layer], circle);
    neck->from = touch.from;
    neck->to = touch.to;
    neck->layer = layer;
}

/* The copper around a port limits the way, or the contact there. */
static void use_port(const Search *search, const CpGeomPort *port, const CpGeomCircle *circle,
                     CpGeomNeck *neck)
{
    use_circle(search, circle, port->layer, neck);
    if (port->width > 0 && circle->width >= (double)port->width) {
        neck->from = port->at;
        neck->to = port->at;
    }
}

/* The link before this triangle limits the way, or the copper around it on one of
 * the two layers. */
static void use_link(const Search *search, Spot spot, CpGeomNeck *neck)
{
    const CpGeomNet *net = search->net;
    const uint32_t entry = (uint32_t)(FIRST_ENTRY - triangle_at(search, spot)->back);
    const uint32_t link = entry / net->layer_count;
    const uint32_t layer = entry % net->layer_count;
    const CpGeomCircle *here = &net->state[entry].circle;
    const CpGeomCircle *there = &net->state[entry - layer + (uint32_t)spot.layer].circle;
    if (fmin(here->width, there->width) >= (double)net->links[link].width) {
        neck->from = net->links[link].at;
        neck->to = net->links[link].at;
        neck->layer = layer;
        neck->link = (int32_t)link;
    } else if (here->width <= there->width) {
        use_circle(search, here, layer, neck);
    } else {
        use_circle(search, there, (uint32_t)spot.layer, neck);
    }
}

/* The circle where the way starts. */
static void use_start(const Search *search, Spot spot, CpGeomNeck *neck)
{
    const CpGeomPort *ports = search->ends->from;
    uint32_t best = 0U;
    for (uint32_t i = 0U; i < search->ends->from_count; ++i) {
        if (search->from[i].triangle == spot.triangle && ports[i].layer == (uint32_t)spot.layer
            && search->from[i].width >= triangle_at(search, spot)->cost) {
            best = i;
        }
    }
    use_port(search, &ports[best], &search->from[best], neck);
}

/* The step before this one on the way, or no triangle at the start. */
static Spot spot_before(const Search *search, Spot spot)
{
    const CpGeomNet *net = search->net;
    const int32_t back = triangle_at(search, spot)->back;
    Spot before = {CP_GEOM_NONE, spot.layer};
    if (back >= 0) {
        before.triangle = back / 3;
    } else if (back != CP_GEOM_NONE) {
        const uint32_t entry = (uint32_t)(FIRST_ENTRY - back);
        before.triangle = net->state[entry].circle.triangle;
        before.layer = (int32_t)(entry % net->layer_count);
    }
    return before;
}

/* The step to this triangle made the way narrower. */
static void use_step(const Search *search, Spot spot, CpGeomNeck *neck)
{
    const int32_t back = triangle_at(search, spot)->back;
    if (back < 0) {
        use_link(search, spot, neck);
    } else {
        const CpGeomEdge edge = {back / 3, back % 3};
        const CpGeomSide side = cp_geom_tri_side(&search->net->layers[spot.layer], edge);
        neck->from = side.from;
        neck->to = side.to;
        neck->layer = (uint32_t)spot.layer;
    }
}

/* Go back from the goal to the start. The neck is the last place that made the
 * way narrower. */
static void find_neck(const Search *search, const CpGeomStep *goal, CpGeomNeck *neck)
{
    const CpGeomCircle *end = &search->to[goal->root];
    const uint32_t layer = search->ends->to[goal->root].layer;
    const uint32_t limit = search->net->layers[0].memory->triangles_used;
    Spot spot = {end->triangle, (int32_t)layer};
    neck->width = cp_geom_round(goal->cost);
    if (triangle_at(search, spot)->cost > goal->cost) {
        use_port(search, &search->ends->to[goal->root], end, neck);
        return;
    }
    Spot before = spot_before(search, spot);
    for (uint32_t i = 0U; i <= limit && before.triangle >= 0; ++i) {
        if (triangle_at(search, before)->cost > goal->cost) {
            use_step(search, spot, neck);
            return;
        }
        spot = before;
        before = spot_before(search, spot);
    }
    use_start(search, spot, neck);
}

static void forget_ways(const CpGeomNet *net)
{
    for (uint32_t layer = 0U; layer < net->layer_count; ++layer) {
        for (uint32_t i = 0U; i < net->layers[layer].triangle_count; ++i) {
            net->layers[layer].triangles[i].cost = -1.0;
            net->layers[layer].triangles[i].back = CP_GEOM_NONE;
            net->layers[layer].triangles[i].queued = 0;
        }
    }
}

/* A triangle where a way can end has queued = 1. */
static void mark_goals(const Search *search)
{
    for (uint32_t i = 0U; i < search->ends->to_count; ++i) {
        const Spot spot = {search->to[i].triangle, (int32_t)search->ends->to[i].layer};
        if (spot.triangle >= 0) {
            triangle_at(search, spot)->queued = 1;
        }
    }
}

CpGeomStatus cp_geom_neck(CpGeomNet *net, const CpGeomEnds *ends, CpGeomNeck *neck)
{
    Search search = {.net = net, .ends = ends};
    const CpGeomNeck none = {.link = CP_GEOM_NONE};
    CpGeomStep goal = {.key = 0.0};
    CpGeomStatus status = cp_geom_ends_find(net, ends, &search.places);
    *neck = none;
    neck->ports_skipped = search.places.skipped;
    if (status != CP_GEOM_OK) {
        return status;
    }
    search.heap = cp_geom_heap(net);
    search.from = net->layers[0].memory->circles[0];
    search.to = net->layers[0].memory->circles[1];
    /* No way is wider than the widest place where it can start. With two times this width, a goal is never as
     * narrow as the way. If two places of a way have about the same width, the search can give the other one of
     * them, so the width can change by some micrometres. */
    const double most = measure_ports(&search, no_limit, ends->from, search.places.from, ends->from_count,
                                      search.from);
    (void)measure_ports(&search, 2.0 * most, ends->to, search.places.to, ends->to_count, search.to);
    measure_links(net);
    forget_ways(net);
    mark_goals(&search);
    status = widest_way(&search, &goal);
    if (status == CP_GEOM_OK) {
        find_neck(&search, &goal, neck);
    }
    return status;
}
