#include "measure_current.h"

/* All ways between ends, and not only the widest one.
 *
 * A way through no node two times between two ends uses a passage if both nodes of the
 * passage stay in one piece with both ends after the removal of any other node. So one
 * additional node with a passage to each end makes blocks with all of these passages. The
 * search goes through the graph in depth from this node. order is the number of a node in this
 * search, low is the smallest order that its branch of the search reaches in another way, up
 * is the passage to the node, and head is the next passage to try. A branch that reaches
 * nothing before its first node is not in a block with the additional node. */

enum {
    SIDES = 3
};

/* The passages at a node are a list through right and side: right for the node root, and side
 * for the node left. A place in the list is a passage + 1. */
static uint32_t next_passage(const CpGeomStep *step, uint32_t node)
{
    return (uint32_t)((uint32_t)step->root == node ? step->right : step->side);
}

/* The node on the other side of a passage. */
static uint32_t node_behind(const CpGeomStep *step, uint32_t node)
{
    return (uint32_t)((uint32_t)step->root == node ? step->left : step->root);
}

static uint32_t smaller(uint32_t one, uint32_t two)
{
    return one < two ? one : two;
}

/* The ways are between two ends, or between any two ends if ways is NULL. */
static bool is_end_of(const CpMeasureTie *ways, uint32_t end)
{
    return (bool)(ways == NULL || end == ways->one || end == ways->two);
}

/* The passage goes to a position outside the edge of a pad that also has one in its middle. The
 * ways start in the middle here. With a start outside the edge, a way could go back through the
 * pad, and the start of a track to a third pad would be a part of it. */
static bool is_exit(const CpMeasurePassages *graph, const CpGeomStep *step)
{
    const CpMeasureEnd *end = &graph->ends[(uint32_t)step->root - graph->first_end];
    bool own = false;
    bool other = false;
    for (uint32_t i = end->first_door; i < end->first_door + end->door_count; ++i) {
        const CpMeasureDoor *door = &graph->doors[i];
        own = (bool)(own || (door->middle && door->node == (uint32_t)step->left));
        other = (bool)(other || door->middle);
    }
    return (bool)(other && !own);
}

static void list_passage(CpMeasure *m, uint32_t passage)
{
    CpMeasurePassages *graph = &m->passages;
    CpGeomStep *step = &m->steps[passage];
    step->right = (int32_t)graph->head[step->root];
    step->side = (int32_t)graph->head[step->left];
    graph->head[step->root] = passage + 1U;
    graph->head[step->left] = passage + 1U;
}

static void list_passages(CpMeasure *m, const CpMeasureTie *ways)
{
    CpMeasurePassages *graph = &m->passages;
    cp_measure_clear(graph->head, graph->node_count);
    for (uint32_t i = 0U; i < graph->passage_count; ++i) {
        const CpGeomStep *step = &m->steps[i];
        const uint32_t root = (uint32_t)step->root;
        /* A way does not go through the part of another end. */
        if (root < graph->first_end
            || (is_end_of(ways, root - graph->first_end) && !is_exit(graph, step))) {
            list_passage(m, i);
        }
    }
}

/* Add the passages between the ends and the additional node, behind all others. */
static void list_ends(CpMeasure *m, const CpMeasureTie *ways)
{
    CpMeasurePassages *graph = &m->passages;
    uint32_t count = graph->passage_count;
    graph->head[graph->node_count] = 0U;
    for (uint32_t i = 0U; i < graph->end_count; ++i) {
        if (is_end_of(ways, i)) {
            const CpGeomStep step = {.root = (int32_t)(graph->first_end + i),
                                     .left = (int32_t)graph->node_count};
            m->steps[count] = step;
            list_passage(m, count);
            count++;
        }
    }
}

/* ---- The blocks --------------------------------------------------------------------------- */

/* The search is at the last node of the stack. */
typedef struct {
    uint32_t node;
    uint32_t count;   /* Of the numbers in order. */
    uint32_t stacked; /* The nodes that can still be in a block. */
} Search;

static void enter(CpMeasurePassages *graph, Search *search, uint32_t node, uint32_t passage)
{
    search->node = node;
    search->count++;
    graph->order[node] = search->count;
    graph->low[node] = search->count;
    graph->up[node] = passage;
    graph->stack[search->stacked] = node;
    search->stacked++;
}

/* All passages of the node were tried. mark is 1 for the nodes that are not in a block with
 * the additional node. */
static void leave(CpMeasure *m, Search *search)
{
    CpMeasurePassages *graph = &m->passages;
    const uint32_t node = search->node;
    const uint32_t before = node_behind(&m->steps[graph->up[node]], node);
    if (before != graph->node_count && graph->low[node] >= graph->order[before]) {
        uint32_t last = CP_BOARD_NONE;
        while (last != node) {
            search->stacked--;
            last = graph->stack[search->stacked];
            graph->mark[last] = 1U;
        }
    }
    graph->low[before] = smaller(graph->low[before], graph->low[node]);
    search->node = before;
}

static void find_blocks(CpMeasure *m)
{
    CpMeasurePassages *graph = &m->passages;
    const uint32_t start = graph->node_count;
    Search search = {start, 0U, 0U};
    cp_measure_clear(graph->order, start + 1U);
    cp_measure_clear(graph->mark, start + 1U);
    enter(graph, &search, start, CP_BOARD_NONE);
    /* Each step uses one passage from one side, or goes back. */
    const uint64_t limit = 2U * ((uint64_t)graph->passage_count + graph->end_count) + start + 2U;
    for (uint64_t i = 0U; i < limit; ++i) {
        const uint32_t node = search.node;
        const uint32_t place = graph->head[node];
        if (place == 0U && node == start) {
            break;
        }
        if (place == 0U) {
            leave(m, &search);
            continue;
        }
        const CpGeomStep *step = &m->steps[place - 1U];
        const uint32_t next = node_behind(step, node);
        graph->head[node] = next_passage(step, node);
        if (graph->order[next] == 0U) {
            enter(graph, &search, next, place - 1U);
        } else if (place - 1U != graph->up[node]) {
            graph->low[node] = smaller(graph->low[node], graph->order[next]);
        }
    }
}

static bool is_in_block(const CpMeasurePassages *graph, uint32_t node)
{
    return (bool)(graph->order[node] != 0U && graph->mark[node] == 0U);
}

/* Both nodes of the passage are in a block, and it is a side between two triangles. */
static bool is_branch(const CpMeasurePassages *graph, const CpGeomStep *step)
{
    return (bool)((uint32_t)step->root < cp_measure_first_link(graph)
                  && is_in_block(graph, (uint32_t)step->root)
                  && is_in_block(graph, (uint32_t)step->left));
}

/* The two triangles beside the passage are in the pads of an end. */
static bool is_in_pad(CpMeasure *m, uint32_t end, uint32_t passage)
{
    const CpMeasurePassages *graph = &m->passages;
    const uint32_t nodes[2] = {(uint32_t)m->steps[passage].root,
                               (uint32_t)m->steps[passage].left};
    const CpBoardLayer layer = cp_measure_node_layer(graph, nodes[0]);
    const CpGeomMesh *mesh = &graph->net->layers[layer];
    for (uint32_t i = 0U; i < 2U * (uint32_t)SIDES; ++i) {
        const CpGeomTriangle *triangle =
            &mesh->triangles[nodes[i / (uint32_t)SIDES] - graph->first[layer]];
        if (!cp_measure_in_end(m, end, layer,
                               mesh->vertices[triangle->vertex[i % (uint32_t)SIDES]].at)) {
            return false;
        }
    }
    return true;
}

static bool is_in_any_pad(CpMeasure *m, const CpMeasureTie *ways, uint32_t passage)
{
    for (uint32_t i = 0U; i < m->passages.end_count; ++i) {
        if (is_end_of(ways, i) && is_in_pad(m, i, passage)) {
            return true;
        }
    }
    return false;
}

void cp_measure_find_ways(CpMeasure *m, const CpMeasureTie *ways)
{
    list_passages(m, ways);
    list_ends(m, ways);
    find_blocks(m);
}

bool cp_measure_narrow_branch(CpMeasure *m, const CpMeasureTie *ways, double size,
                              CpMeasureNeck *neck)
{
    const CpMeasurePassages *graph = &m->passages;
    /* The last passage is the narrowest one. */
    for (uint32_t i = graph->passage_count;
         i > 0U && cp_measure_passage_size(m, i - 1U) < size; --i) {
        if (is_branch(graph, &m->steps[i - 1U]) && !is_in_any_pad(m, ways, i - 1U)) {
            cp_measure_passage_neck(m, i - 1U, neck);
            return true;
        }
    }
    return false;
}

/* ---- What the ways use ----------------------------------------------------------------------- */

/* A way can go through the hole of this pad to another layer. The pads of the two ends start
 * the way on each layer, so it needs no hole there. */
static bool is_pad_used(const CpMeasure *m, const CpMeasureTie *ways, uint32_t pad)
{
    const CpMeasurePassages *graph = &m->passages;
    for (uint32_t i = 0U; i < graph->end_count; ++i) {
        uint32_t own = pad;
        if (cp_measure_end_next(m, &graph->ends[i], &own) && own == pad) {
            return ways == NULL ? graph->ends[i].apart : (bool)!is_end_of(ways, i);
        }
    }
    return true;
}

/* The links have the order of the items of the net. A new via has no item. */
static bool uses_holes(const CpMeasure *m, uint32_t net, const CpMeasureTie *ways)
{
    const CpMeasurePassages *graph = &m->passages;
    const CpBoardNet *record = &m->index->nets[net];
    uint32_t node = cp_measure_first_link(graph);
    for (uint32_t i = 0U; i < record->item_count && node < graph->first_end; ++i) {
        const CpBoardRef ref = m->index->net_items[record->first_item + i];
        CpGeomLink link;
        if (!cp_geom_board_link(m->index, ref, &link)) {
            continue;
        }
        if (is_in_block(graph, node)
            && (ref.kind == CP_BOARD_KIND_VIA || is_pad_used(m, ways, ref.index))) {
            return true;
        }
        node++;
    }
    for (; node < graph->first_end; ++node) {
        if (is_in_block(graph, node)) {
            return true;
        }
    }
    return false;
}

void cp_measure_ways_use(CpMeasure *m, uint32_t net, const CpMeasureTie *ways,
                         CpMeasureWaysUse *use)
{
    const CpMeasurePassages *graph = &m->passages;
    use->layers = 0U;
    use->holes = uses_holes(m, net, ways);
    for (uint32_t i = 0U; i < graph->passage_count; ++i) {
        const CpGeomStep *step = &m->steps[i];
        if (!is_branch(graph, step)) {
            continue;
        }
        const uint32_t bit = 1U << cp_measure_node_layer(graph, (uint32_t)step->root);
        /* The pad of an end can have copper on layers without a way. */
        if ((use->layers & bit) == 0U && !is_in_any_pad(m, ways, i)) {
            use->layers |= bit;
        }
    }
}
