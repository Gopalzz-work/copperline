#include "measure_current.h"
#include <math.h>
#include "geom_mesh.h"
#include "geom_net.h"

/* The copper of a net as a graph of passages: see measure_passage.h. */

/* The width of a circle without a limit. All real widths are smaller. */
static const double no_limit = 1e30;
/* The first width that a search for a wide circle stops at. */
static const double first_width = 1e6;

enum {
    SIDES = 3,
    WIDTH_STEPS = 16, /* The width gets four times larger: this is more than any board. */
    NONE = 0 /* No number in a list that starts from 1. */
};

/* ---- Nodes ------------------------------------------------------------------------------ */

CpBoardLayer cp_measure_node_layer(const CpMeasurePassages *graph, uint32_t node)
{
    uint32_t layer = 0U;
    while (layer + 1U < graph->net->layer_count && node >= graph->first[layer + 1U]) {
        layer++;
    }
    return (CpBoardLayer)layer;
}

uint32_t cp_measure_first_link(const CpMeasurePassages *graph)
{
    return graph->first[graph->net->layer_count];
}

void cp_measure_sets_start(uint32_t *root, uint32_t count)
{
    for (uint32_t i = 0U; i < count; ++i) {
        root[i] = i;
    }
}

/* Each step also makes the way shorter for the next search. */
uint32_t cp_measure_set_of(uint32_t *root, uint32_t node)
{
    while (root[node] != node) {
        root[node] = root[root[node]];
        node = root[node];
    }
    return node;
}

/* ---- Passages --------------------------------------------------------------------------- */

static bool add_passage(CpMeasure *m, CpGeomStep step)
{
    CpMeasurePassages *graph = &m->passages;
    /* The other half of the array is for the sort. */
    if (graph->passage_count >= m->memory.step_capacity / 2U) {
        cp_measure_geom_failed(m, CP_GEOM_FULL);
        return false;
    }
    m->steps[graph->passage_count] = step;
    graph->passage_count++;
    return true;
}

/* A side between two triangles with copper. The triangle with the smaller number adds the
 * side. */
static bool add_side(CpMeasure *m, uint32_t layer, CpGeomEdge edge)
{
    const CpGeomMesh *mesh = &m->passages.net->layers[layer];
    const int32_t first = (int32_t)m->passages.first[layer];
    const CpGeomTriangle *triangle = &mesh->triangles[edge.triangle];
    const int32_t next = triangle->next[edge.side];
    if (triangle->part <= 0 || triangle->turn[edge.side] != 0 || next <= edge.triangle) {
        return true;
    }
    const CpGeomStep step = {.key = cp_geom_span(cp_geom_tri_side(mesh, edge)),
                             .root = first + edge.triangle, .left = first + next};
    return add_passage(m, step);
}

static bool add_sides(CpMeasure *m, uint32_t layer)
{
    const uint32_t count = m->passages.net->layers[layer].triangle_count;
    for (uint32_t i = 0U; i < (uint32_t)SIDES * count; ++i) {
        const CpGeomEdge edge = {(int32_t)(i / (uint32_t)SIDES), (int32_t)(i % (uint32_t)SIDES)};
        if (!add_side(m, layer, edge)) {
            return false;
        }
    }
    return true;
}

/* The circle in the copper around a via. The search stops at the width enough. */
static CpGeomCircle link_circle(const CpGeomNet *net, uint32_t state, double enough)
{
    return cp_geom_circle_at(&net->layers[state % net->layer_count], net->state[state].triangle,
                             net->links[state / net->layer_count].at, enough);
}

/* The circles of one via. The narrower one of two layers limits a way through the via. So a
 * circle that is wider than those of all other layers does not need its real width. In a large
 * plane, this saves most of the time. layers has one bit for each layer with copper. Widths that
 * are proportional to scales are equal in the order of the passages. */
typedef struct {
    uint32_t link;
    uint32_t layers;
    double scales[CP_GEOM_MAX_LAYERS];
    CpGeomCircle circles[CP_GEOM_MAX_LAYERS];
} Joints;

/* Return the layers with a circle that can be wider than enough. */
static uint32_t measure_joints(const CpGeomNet *net, double enough, Joints *joints)
{
    uint32_t open = 0U;
    for (uint32_t i = 0U; i < net->layer_count; ++i) {
        if ((joints->layers & (1U << i)) != 0U) {
            const double limit = enough * joints->scales[i];
            joints->circles[i] = link_circle(net, joints->link * net->layer_count + i,
                                             limit);
            open |= joints->circles[i].width < limit ? 0U : 1U << i;
        }
    }
    return open;
}

static void measure_link(const CpGeomNet *net, Joints *joints)
{
    const uint32_t layers = joints->layers;
    double enough = first_width;
    /* The loop ends when at most one circle can be wider. */
    for (int i = 0; i < (int)WIDTH_STEPS && (joints->layers & (joints->layers - 1U)) != 0U; ++i) {
        joints->layers = measure_joints(net, enough, joints);
        enough *= 4.0;
    }
    joints->layers = layers;
}

/* The places where one via touches the copper of each layer. */
static bool add_link(CpMeasure *m, uint32_t link)
{
    const CpMeasurePassages *graph = &m->passages;
    const CpGeomNet *net = graph->net;
    Joints joints = {.link = link};
    for (uint32_t i = 0U; i < net->layer_count; ++i) {
        joints.layers |= net->state[link * net->layer_count + i].triangle >= 0 ? 1U << i : 0U;
        joints.scales[i] = graph->thick
            ? (double)m->stack.copper[0] / (double)m->stack.copper[i] : 1.0;
    }
    if ((joints.layers & (joints.layers - 1U)) == 0U) {
        return true; /* The via connects no two layers. */
    }
    measure_link(net, &joints);
    for (uint32_t i = 0U; i < net->layer_count; ++i) {
        const CpGeomStep step = {
            .key = joints.circles[i].width, .root = (int32_t)(cp_measure_first_link(graph) + link),
            .left = (int32_t)graph->first[i] + joints.circles[i].triangle};
        if ((joints.layers & (1U << i)) != 0U && !add_passage(m, step)) {
            return false;
        }
    }
    return true;
}

bool cp_measure_passages(CpMeasure *m, CpGeomNet *net, bool thick)
{
    CpMeasurePassages *graph = &m->passages;
    uint64_t count = 0U;
    graph->net = net;
    graph->thick = thick;
    graph->passage_count = 0U;
    graph->end_count = 0U;
    graph->door_count = 0U;
    graph->join_count = 0U;
    for (uint32_t i = 0U; i < net->layer_count; ++i) {
        graph->first[i] = (uint32_t)count;
        count += net->layers[i].triangle_count;
    }
    /* One more node is for cp_measure_find_ways. */
    if (count + net->link_count >= (uint64_t)CP_MEASURE_PASS_NODES - (uint64_t)CP_MEASURE_ENDS) {
        cp_measure_geom_failed(m, CP_GEOM_FULL);
        return false;
    }
    graph->first[net->layer_count] = (uint32_t)count;
    graph->first_end = (uint32_t)count + net->link_count;
    graph->node_count = graph->first_end;
    for (uint32_t i = 0U; i < net->layer_count; ++i) {
        if (!add_sides(m, i)) {
            return false;
        }
    }
    for (uint32_t i = 0U; i < net->link_count; ++i) {
        if (!add_link(m, i)) {
            return false;
        }
    }
    return true;
}

/* ---- Ends ------------------------------------------------------------------------------- */

bool cp_measure_end_next(const CpMeasure *m, const CpMeasureEnd *end, uint32_t *pad)
{
    const CpBoardPad *first = &m->index->pads[end->pad.index];
    if (!end->pin || first->footprint == CP_BOARD_NONE) {
        *pad = *pad <= end->pad.index ? end->pad.index : CP_BOARD_NONE;
        return (bool)(*pad != CP_BOARD_NONE);
    }
    const CpBoardFootprint *part = &m->index->footprints[first->footprint];
    *pad = *pad < end->pad.index ? end->pad.index : *pad;
    while (*pad < part->first_pad + part->pad_count) {
        const CpBoardPad *other = &m->index->pads[*pad];
        if (other->net == first->net
            && cp_board_text_equal(m->index, other->number, first->number)) {
            return true;
        }
        (*pad)++;
    }
    return false;
}

/* Add a position to the last end. */
static bool add_door(CpMeasure *m, const CpGeomPort *port, bool middle)
{
    CpMeasurePassages *graph = &m->passages;
    const CpGeomMesh *mesh = &graph->net->layers[port->layer];
    const int32_t triangle = cp_geom_tri_best(mesh, port->at);
    if (mesh->triangles[triangle].part <= 0) {
        return true;
    }
    if (graph->door_count >= (uint32_t)CP_MEASURE_DOORS) {
        cp_measure_incomplete(m, "The net has too many pads for this check.");
        return false;
    }
    const CpGeomCircle circle = cp_geom_circle_at(
        mesh, triangle, port->at, port->width > 0 ? (double)port->width : no_limit);
    const CpMeasureDoor door = {
        port->at, graph->first[port->layer] + (uint32_t)circle.triangle, middle, port->width,
        circle.width};
    const CpGeomStep step = {
        .key = door.width, .root = (int32_t)(graph->first_end + graph->end_count - 1U),
        .left = (int32_t)door.node};
    graph->doors[graph->door_count] = door;
    graph->door_count++;
    graph->ends[graph->end_count - 1U].door_count++;
    return add_passage(m, step);
}

static bool add_pad(CpMeasure *m, uint32_t pad)
{
    const CpBoardRef ref = {CP_BOARD_KIND_PAD, pad};
    uint32_t count = 0U;
    uint32_t middles = 0U;
    CpGeomStatus status = cp_geom_board_ports(m->index, ref, &m->others, m->ports[0],
                                              (uint32_t)CP_GEOM_MAX_PORTS, &middles);
    if (status == CP_GEOM_OK) {
        /* These are the same positions, and then those outside the edge. */
        status = cp_geom_board_exits(m->index, ref, m->passages.net->layers, &m->others,
                                     m->ports[0], (uint32_t)CP_GEOM_MAX_PORTS, &count);
    }
    if (status != CP_GEOM_OK) {
        cp_measure_geom_failed(m, status);
        return false;
    }
    for (uint32_t i = 0U; i < count; ++i) {
        if (!add_door(m, &m->ports[0][i], (bool)(i < middles))) {
            return false;
        }
    }
    return true;
}

/* The pad has other copper at its edge on more than one layer. */
static bool leaves_layers(const CpMeasurePassages *graph, const CpMeasureEnd *end)
{
    uint32_t first = CP_BOARD_NONE;
    for (uint32_t i = end->first_door; i < end->first_door + end->door_count; ++i) {
        const CpMeasureDoor *door = &graph->doors[i];
        const uint32_t layer = (uint32_t)cp_measure_node_layer(graph, door->node);
        if (!door->middle && first != CP_BOARD_NONE && layer != first) {
            return true;
        }
        first = door->middle ? first : layer;
    }
    return false;
}

bool cp_measure_end(CpMeasure *m, uint32_t pad, bool pin)
{
    CpMeasurePassages *graph = &m->passages;
    if (graph->end_count >= (uint32_t)CP_MEASURE_ENDS) {
        cp_measure_incomplete(m, "The net has too many pads for this check.");
        return false;
    }
    CpMeasureEnd *end = &graph->ends[graph->end_count];
    const CpMeasureEnd empty = {.pad = {CP_BOARD_KIND_PAD, pad}, .pin = pin,
                                .first_door = graph->door_count};
    uint32_t pads = 0U;
    *end = empty;
    graph->end_count++;
    graph->node_count++;
    for (uint32_t i = 0U; cp_measure_end_next(m, end, &i); ++i) {
        if (!add_pad(m, i)) {
            return false;
        }
        pads++;
    }
    end->apart = (bool)(pads > 1U || leaves_layers(graph, end));
    return true;
}

/* ---- Order ------------------------------------------------------------------------------ */

/* The number that makes a cross-section from a width. */
static int32_t thickness_of(const CpMeasure *m, const CpGeomStep *step)
{
    const CpMeasurePassages *graph = &m->passages;
    return graph->thick ? m->stack.copper[cp_measure_node_layer(graph, (uint32_t)step->left)] : 1;
}

double cp_measure_passage_size(const CpMeasure *m, uint32_t passage)
{
    return m->steps[passage].key * (double)thickness_of(m, &m->steps[passage]);
}

/* The widest passage is first. The numbers of the nodes decide between equal ones. During the
 * sort, right is the thickness. */
static bool is_before(const CpGeomStep *one, const CpGeomStep *two)
{
    const double sizes[2] = {one->key * (double)one->right, two->key * (double)two->right};
    if (sizes[0] > sizes[1] || sizes[0] < sizes[1]) {
        return (bool)(sizes[0] > sizes[1]);
    }
    return (bool)(one->root < two->root || (one->root == two->root && one->left < two->left));
}

/* Two sorted parts of the list: from start to middle, and from middle to end. */
typedef struct {
    uint32_t start;
    uint32_t middle;
    uint32_t end;
} Parts;

static void merge(const CpGeomStep *from, CpGeomStep *to, Parts parts)
{
    uint32_t left = parts.start;
    uint32_t right = parts.middle;
    for (uint32_t i = parts.start; i < parts.end; ++i) {
        const bool first = (bool)(right >= parts.end || (left < parts.middle
                                                         && !is_before(&from[right], &from[left])));
        to[i] = first ? from[left] : from[right];
        left += first ? 1U : 0U;
        right += first ? 0U : 1U;
    }
}

static uint32_t smaller(uint32_t one, uint32_t two)
{
    return one < two ? one : two;
}

static uint32_t larger(uint32_t one, uint32_t two)
{
    return one > two ? one : two;
}

static void sort_passages(CpMeasure *m)
{
    const uint32_t count = m->passages.passage_count;
    CpGeomStep *from = m->steps;
    CpGeomStep *to = &m->steps[count];
    for (uint32_t i = 0U; i < count; ++i) {
        from[i].right = thickness_of(m, &from[i]);
    }
    for (uint32_t size = 1U; size < count; size *= 2U) {
        for (uint32_t i = 0U; i < count; i += 2U * size) {
            const Parts parts = {i, smaller(i + size, count), smaller(i + 2U * size, count)};
            merge(from, to, parts);
        }
        CpGeomStep *other = from;
        from = to;
        to = other;
    }
    for (uint32_t i = 0U; from != m->steps && i < count; ++i) {
        m->steps[i] = from[i];
    }
}

/* ---- Joins ------------------------------------------------------------------------------ */

/* The passages join the nodes to sets, the widest passage first. When a passage joins two sets
 * that both have an end, it limits the widest way between these ends. These joins make a tree.
 * The narrowest way between any two ends goes along the tree, so it is one of the joins.
 *
 * The same is true for the fewest vias, but only for ends that are on one side of each layer
 * change. A plated pad with copper on two layers can be a part of the layer change itself. Two
 * pads of one pin can also be on two sides, and a way does not go through a part. These ends
 * have the mark apart. They are no ends of a set, and get a join with the first other end that
 * they can reach. Without such an end, they need a join with each other one. */

/* The end is at this area of copper, with at least this width. */
static bool is_at(CpMeasurePassages *graph, uint32_t end, uint32_t area, double width)
{
    const CpMeasureEnd *record = &graph->ends[end];
    for (uint32_t i = record->first_door; i < record->first_door + record->door_count; ++i) {
        if (graph->doors[i].width >= width
            && cp_measure_set_of(graph->area, graph->doors[i].node) == area) {
            return true;
        }
    }
    return false;
}

/* Copper of at least this width on one layer goes from one end to the other. */
static bool is_flat(CpMeasurePassages *graph, const CpMeasureTie *join, double width)
{
    const CpMeasureEnd *one = &graph->ends[join->one];
    for (uint32_t i = one->first_door; i < one->first_door + one->door_count; ++i) {
        const uint32_t area = cp_measure_set_of(graph->area, graph->doors[i].node);
        if (graph->doors[i].width >= width && is_at(graph, join->two, area, width)) {
            return true;
        }
    }
    return false;
}

static bool add_join(CpMeasure *m, CpMeasureTie join)
{
    CpMeasurePassages *graph = &m->passages;
    if (graph->join_count >= (uint32_t)CP_MEASURE_JOINS) {
        cp_measure_incomplete(m, "The net has too many pads for this check.");
        return false;
    }
    join.flat = is_flat(graph, &join, m->steps[join.passage].key);
    graph->joins[graph->join_count] = join;
    graph->join_count++;
    return true;
}

/* Work of the loop below. head has the first end of a set + 1. order has the list of the ends
 * that wait in a set without an end: the passages from them, each + 1. The next one is in
 * right. */

/* This end is the first one that the waiting ends can reach. */
static bool join_waiting(CpMeasure *m, uint32_t set, const CpMeasureTie *with)
{
    CpMeasurePassages *graph = &m->passages;
    for (uint32_t i = graph->order[set]; i != (uint32_t)NONE;
         i = (uint32_t)m->steps[i - 1U].right) {
        const uint32_t other = (uint32_t)m->steps[i - 1U].root - graph->first_end;
        const CpMeasureTie join = {smaller(with->one, other), larger(with->one, other),
                                    with->passage, false};
        if (!graph->ends[other].joined && !add_join(m, join)) {
            return false;
        }
        graph->ends[other].joined = true;
    }
    graph->order[set] = (uint32_t)NONE;
    return true;
}

/* Put the waiting ends of the second set behind those of the first one. */
static void wait_together(CpMeasure *m, uint32_t one, uint32_t two)
{
    CpMeasurePassages *graph = &m->passages;
    uint32_t last = graph->order[one];
    while (last != (uint32_t)NONE && m->steps[last - 1U].right != (int32_t)NONE) {
        last = (uint32_t)m->steps[last - 1U].right;
    }
    if (last == (uint32_t)NONE) {
        graph->order[one] = graph->order[two];
    } else {
        m->steps[last - 1U].right = (int32_t)graph->order[two];
    }
}

/* The passage of an end with the mark apart. */
static bool reach_apart(CpMeasure *m, uint32_t passage)
{
    CpMeasurePassages *graph = &m->passages;
    CpGeomStep *step = &m->steps[passage];
    const uint32_t set = cp_measure_set_of(graph->root, (uint32_t)step->left);
    step->right = (int32_t)graph->order[set];
    graph->order[set] = passage + 1U;
    const CpMeasureTie with = {graph->head[set] - 1U, 0U, passage, false};
    return (bool)(graph->head[set] == (uint32_t)NONE || join_waiting(m, set, &with));
}

/* All other passages. */
static bool join_sets(CpMeasure *m, uint32_t passage)
{
    CpMeasurePassages *graph = &m->passages;
    const uint32_t one = cp_measure_set_of(graph->root, (uint32_t)m->steps[passage].root);
    const uint32_t two = cp_measure_set_of(graph->root, (uint32_t)m->steps[passage].left);
    const uint32_t ends[2] = {graph->head[one], graph->head[two]};
    const uint32_t first = ends[0] == (uint32_t)NONE || ends[1] == (uint32_t)NONE
        ? ends[0] + ends[1] : smaller(ends[0], ends[1]);
    if (one == two) {
        return true;
    }
    if (first != (uint32_t)NONE) {
        const CpMeasureTie with = {first - 1U, 0U, passage, false};
        const CpMeasureTie join = {first - 1U, larger(ends[0], ends[1]) - 1U, passage, false};
        if (!join_waiting(m, one, &with) || !join_waiting(m, two, &with)
            || (first != ends[0] + ends[1] && !add_join(m, join))) {
            return false;
        }
    }
    wait_together(m, one, two);
    graph->root[two] = one;
    graph->head[one] = first;
    return true;
}

/* area joins the triangles of a layer only. Add the passage if it is between two triangles. */
static void join_area(CpMeasurePassages *graph, const CpGeomStep *step)
{
    if ((uint32_t)step->root < cp_measure_first_link(graph)) {
        graph->area[cp_measure_set_of(graph->area, (uint32_t)step->root)] =
            cp_measure_set_of(graph->area, (uint32_t)step->left);
    }
}

/* The passage that limits the widest way between two ends, or CP_BOARD_NONE. No way goes
 * through the node of a third end. After it, area has the copper that is at least as wide as
 * this passage, because add_join needs it. */
static uint32_t find_limit(CpMeasure *m, const CpMeasureTie *join)
{
    enum { BOTH = 3 };
    CpMeasurePassages *graph = &m->passages;
    const uint32_t nodes[2] = {graph->first_end + join->one, graph->first_end + join->two};
    cp_measure_sets_start(graph->root, graph->node_count);
    cp_measure_sets_start(graph->area, graph->node_count);
    cp_measure_clear(graph->mark, graph->node_count);
    for (uint32_t i = 0U; i < graph->passage_count; ++i) {
        const uint32_t node = (uint32_t)m->steps[i].root;
        const uint32_t other = cp_measure_set_of(graph->root, (uint32_t)m->steps[i].left);
        uint32_t marks = graph->mark[other];
        join_area(graph, &m->steps[i]);
        if (node >= graph->first_end) {
            marks |= node == nodes[0] ? 1U : 0U;
            marks |= node == nodes[1] ? 2U : 0U;
        } else {
            const uint32_t set = cp_measure_set_of(graph->root, node);
            marks |= graph->mark[set];
            graph->root[set] = other;
        }
        graph->mark[other] = marks;
        if (marks == (uint32_t)BOTH) {
            return i;
        }
    }
    return CP_BOARD_NONE;
}

/* An end that still waits needs a join with each other end that has the mark apart. */
static bool join_apart(CpMeasure *m, uint32_t end)
{
    CpMeasurePassages *graph = &m->passages;
    for (uint32_t i = 0U; i < graph->end_count; ++i) {
        const CpMeasureEnd *other = &graph->ends[i];
        CpMeasureTie join = {smaller(i, end), larger(i, end), 0U, false};
        if (!other->apart || i == end || (!other->joined && i < end)) {
            continue; /* The other end has this join already. */
        }
        join.passage = find_limit(m, &join);
        if (join.passage != CP_BOARD_NONE && !add_join(m, join)) {
            return false;
        }
    }
    return true;
}

bool cp_measure_passages_ready(CpMeasure *m)
{
    CpMeasurePassages *graph = &m->passages;
    bool done = true;
    sort_passages(m);
    cp_measure_sets_start(graph->root, graph->node_count);
    cp_measure_sets_start(graph->area, graph->node_count);
    cp_measure_clear(graph->order, graph->node_count);
    for (uint32_t i = 0U; i < graph->node_count; ++i) {
        graph->head[i] = i < graph->first_end || graph->ends[i - graph->first_end].apart
            ? (uint32_t)NONE : i - graph->first_end + 1U;
    }
    for (uint32_t i = 0U; done && i < graph->passage_count; ++i) {
        const uint32_t root = (uint32_t)m->steps[i].root;
        join_area(graph, &m->steps[i]);
        done = root >= graph->first_end && graph->ends[root - graph->first_end].apart
            ? reach_apart(m, i) : join_sets(m, i);
    }
    for (uint32_t i = 0U; done && i < graph->end_count; ++i) {
        done = !graph->ends[i].apart || graph->ends[i].joined || join_apart(m, i);
    }
    return done;
}

/* ---- Places ----------------------------------------------------------------------------- */

static void side_neck(const CpMeasurePassages *graph, const CpGeomStep *step, CpMeasureNeck *neck)
{
    const uint32_t first = graph->first[neck->layer];
    const CpGeomMesh *mesh = &graph->net->layers[neck->layer];
    const int32_t index = step->root - (int32_t)first;
    for (int32_t i = 0; i < (int32_t)SIDES; ++i) {
        const CpGeomEdge edge = {index, i};
        const CpGeomSide side = cp_geom_tri_side(mesh, edge);
        if (mesh->triangles[index].next[i] == step->left - (int32_t)first
            && !(cp_geom_span(side) > step->key)) {
            neck->from = side.from;
            neck->to = side.to;
        }
    }
}

static void circle_neck(const CpMeasurePassages *graph, const CpGeomCircle *circle,
                        CpMeasureNeck *neck)
{
    const CpGeomSide touch = cp_geom_circle_touch(&graph->net->layers[neck->layer], circle);
    neck->from = touch.from;
    neck->to = touch.to;
}

/* The contact of the pad limits the way, or the copper beside it. */
static void door_neck(const CpMeasurePassages *graph, const CpGeomStep *step, CpMeasureNeck *neck)
{
    const uint32_t number = (uint32_t)step->root - graph->first_end;
    const CpMeasureEnd *end = &graph->ends[number];
    const CpGeomMesh *mesh = &graph->net->layers[neck->layer];
    for (uint32_t i = end->first_door; i < end->first_door + end->door_count; ++i) {
        const CpMeasureDoor *door = &graph->doors[i];
        if (door->node != (uint32_t)step->left || door->width < step->key) {
            continue;
        }
        if (door->contact > 0 && door->width >= (double)door->contact) {
            neck->from = door->at;
            neck->to = door->at;
            neck->end = number;
        } else {
            const CpGeomCircle circle = cp_geom_circle_at(
                mesh, cp_geom_tri_best(mesh, door->at), door->at, no_limit);
            circle_neck(graph, &circle, neck);
        }
        return;
    }
}

void cp_measure_passage_neck(const CpMeasure *m, uint32_t passage, CpMeasureNeck *neck)
{
    const CpMeasurePassages *graph = &m->passages;
    const CpGeomStep *step = &m->steps[passage];
    const uint32_t node = (uint32_t)step->root;
    neck->width = step->key;
    neck->layer = cp_measure_node_layer(graph, (uint32_t)step->left);
    neck->end = CP_BOARD_NONE;
    if (node >= graph->first_end) {
        door_neck(graph, step, neck);
    } else if (node >= cp_measure_first_link(graph)) {
        const uint32_t state =
            (node - cp_measure_first_link(graph)) * graph->net->layer_count + neck->layer;
        const CpGeomCircle circle = link_circle(graph->net, state, no_limit);
        circle_neck(graph, &circle, neck);
    } else {
        side_neck(graph, step, neck);
    }
}
