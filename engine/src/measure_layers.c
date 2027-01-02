#include "measure_current.h"
#include <math.h>

/* The layer changes of a current: how many vias are in parallel.
 *
 * The rule is for the widest way. Copper that is as wide as this way is an area, and the way
 * goes from area to area through vias. A narrower track can be beside the vias of a layer
 * change: it does not make the layer change larger. But a via can also have narrow copper
 * between it and the area, and it is still in parallel with the others. So:
 *
 *   1. Join the copper that is as wide as the way. This gives the areas.
 *   2. Find the areas on the widest way, and on the ways beside it that are as wide.
 *   3. Join all narrower copper too, the widest first, but never two areas of step 2.
 *   4. The layer change with the fewest vias is the smallest number of vias that divides the
 *      two ends. Find it as the largest number of ways that share no via.
 *
 * The lists use the fields of measure_passage.h: head and right are the vias at an area, head
 * and side are the areas at a via. */

enum {
    /* Widths that are nearer than their error are equal. */
    EQUAL = 2 * CP_GEOM_ROUND_ERROR_NM + 2 * CP_GEOM_GRID_ERROR_NM,
    /* Marks of an area. */
    START = 1,  /* The first end touches it. */
    GOAL = 2,   /* The second end touches it. */
    ON_WAY = 4,
    BETWEEN = 8, /* Narrow copper between two areas. */
    /* The two sides of a via in the search: the way comes in, or goes out. */
    OUT = 0x40000000
};

/* ---- Areas -------------------------------------------------------------------------------- */

static bool is_side(const CpMeasurePassages *graph, const CpGeomStep *step)
{
    return (bool)((uint32_t)step->root < cp_measure_first_link(graph));
}

/* The passage goes from a via to the copper of a layer. */
static bool is_joint(const CpMeasurePassages *graph, const CpGeomStep *step)
{
    return (bool)((uint32_t)step->root >= cp_measure_first_link(graph)
                  && (uint32_t)step->root < graph->first_end);
}

/* Step 1. Return the number of the passages that are wide. */
static uint32_t join_wide(CpMeasure *m, double width)
{
    CpMeasurePassages *graph = &m->passages;
    uint32_t i = 0U;
    cp_measure_sets_start(graph->area, graph->node_count);
    for (i = 0U; i < graph->passage_count && m->steps[i].key >= width; ++i) {
        const CpGeomStep *step = &m->steps[i];
        if (is_side(graph, step)) {
            const uint32_t one = cp_measure_set_of(graph->area, (uint32_t)step->root);
            const uint32_t two = cp_measure_set_of(graph->area, (uint32_t)step->left);
            graph->area[two] = one;
        }
    }
    return i;
}

/* A search. The nodes that it found are in the stack. */
typedef struct {
    uint32_t count; /* Of the entries in the stack. */
    uint32_t goal;  /* The area at the end of the way, or CP_BOARD_NONE. */
} Search;

/* Mark the areas that an end touches. Return true if one of them has the mark of the other
 * end. */
typedef struct {
    uint32_t end;
    uint32_t mark;
} Marked;

static bool mark_end(CpMeasurePassages *graph, Marked marked, double width)
{
    const uint32_t mark = marked.mark;
    const uint32_t other = mark == (uint32_t)START ? (uint32_t)GOAL : (uint32_t)START;
    const CpMeasureEnd *end = &graph->ends[marked.end];
    bool both = false;
    for (uint32_t i = end->first_door; i < end->first_door + end->door_count; ++i) {
        const uint32_t area = cp_measure_set_of(graph->area, graph->doors[i].node);
        if (graph->doors[i].width >= width) {
            graph->mark[area] |= mark;
            both = (bool)(both || (graph->mark[area] & other) != 0U);
        }
    }
    return both;
}

/* ---- The areas on the way ----------------------------------------------------------------- */

/* Put the wide joints into the lists of their area and of their via. */
static void list_joints(CpMeasure *m, uint32_t *area, uint32_t count)
{
    CpMeasurePassages *graph = &m->passages;
    cp_measure_clear(graph->head, graph->node_count);
    for (uint32_t i = 0U; i < count; ++i) {
        CpGeomStep *step = &m->steps[i];
        if (is_joint(graph, step)) {
            const uint32_t node = cp_measure_set_of(area, (uint32_t)step->left);
            step->right = (int32_t)graph->head[node];
            step->side = (int32_t)graph->head[step->root];
            graph->head[node] = i + 1U;
            graph->head[step->root] = i + 1U;
        }
    }
}

/* A way from the first end to the second one goes through no area and through no via two times.
 * An area is on the way if one of these ways goes through it. So an island beside the way is
 * not on it, also if its vias have copper on several layers.
 *
 * Think of a line between the two ends. Then these ways and the line make rings. All rings with
 * the line together are one block: a part that stays in one piece without any one of its nodes.
 * One search through all nodes finds this block. order is the number of a node in the search,
 * up the node before it, and low the first node that a ring from the nodes behind it reaches. */

/* root is a copy of area with one set for all areas of the first end, and one for the second. */
static void join_ends(CpMeasurePassages *graph, uint32_t ends[2])
{
    ends[0] = CP_BOARD_NONE;
    ends[1] = CP_BOARD_NONE;
    for (uint32_t i = 0U; i < graph->node_count; ++i) {
        graph->root[i] = graph->area[i];
    }
    for (uint32_t i = 0U; i < cp_measure_first_link(graph); ++i) {
        if (graph->mark[i] != 0U) {
            uint32_t *end = &ends[(graph->mark[i] & (uint32_t)START) != 0U ? 0 : 1];
            *end = *end == CP_BOARD_NONE ? i : *end;
            graph->root[i] = *end;
        }
    }
}

/* Take the next joint of a node out of its list. Return the node at its other side, or
 * CP_BOARD_NONE at the end of the list. */
static uint32_t next_node(CpMeasure *m, uint32_t node)
{
    CpMeasurePassages *graph = &m->passages;
    const uint32_t joint = graph->head[node];
    if (joint == 0U) {
        return CP_BOARD_NONE;
    }
    const CpGeomStep *step = &m->steps[joint - 1U];
    const bool link = (bool)(node >= cp_measure_first_link(graph));
    graph->head[node] = (uint32_t)(link ? step->side : step->right);
    return link ? cp_measure_set_of(graph->root, (uint32_t)step->left) : (uint32_t)step->root;
}

static uint32_t smaller(uint32_t one, uint32_t two)
{
    return one < two ? one : two;
}

/* The search starts at the second end, as if it came from the first one. The stack gets the
 * nodes in their order. Return their number. */
static uint32_t search_block(CpMeasure *m, const uint32_t ends[2])
{
    CpMeasurePassages *graph = &m->passages;
    const uint64_t most = (uint64_t)graph->node_count + 2ULL * graph->passage_count;
    uint32_t count = 1U;
    uint32_t node = ends[1];
    cp_measure_clear(graph->order, graph->node_count);
    graph->order[ends[0]] = 1U;
    graph->low[ends[0]] = 1U;
    graph->order[node] = 2U;
    graph->low[node] = 2U;
    graph->up[node] = ends[0];
    graph->stack[0] = node;
    /* Each round uses one joint of a node, or leaves a node. */
    for (uint64_t i = 0U; i < most && node != ends[0]; ++i) {
        const uint32_t next = next_node(m, node);
        if (next == CP_BOARD_NONE) {
            const uint32_t before = graph->up[node];
            graph->low[before] = smaller(graph->low[before], graph->low[node]);
            node = before;
        } else if (graph->order[next] != 0U) {
            graph->low[node] = smaller(graph->low[node], graph->order[next]);
        } else {
            graph->stack[count] = next;
            count++;
            graph->order[next] = count + 1U;
            graph->low[next] = count + 1U;
            graph->up[next] = node;
            node = next;
        }
    }
    return count;
}

/* Step 2. */
static void find_way_areas(CpMeasure *m, uint32_t wide)
{
    CpMeasurePassages *graph = &m->passages;
    uint32_t ends[2];
    join_ends(graph, ends);
    if (ends[0] == CP_BOARD_NONE || ends[1] == CP_BOARD_NONE) {
        return;
    }
    list_joints(m, graph->root, wide);
    const uint32_t count = search_block(m, ends);
    graph->mark[ends[1]] |= (uint32_t)ON_WAY;
    for (uint32_t i = 1U; i < count; ++i) {
        const uint32_t node = graph->stack[i];
        const uint32_t before = graph->up[node];
        /* Without the node before it, this node reaches a node that is still before that. */
        if ((graph->mark[before] & (uint32_t)ON_WAY) != 0U
            && graph->low[node] < graph->order[before]) {
            graph->mark[node] |= (uint32_t)ON_WAY;
        }
    }
}

/* ---- Narrower copper ---------------------------------------------------------------------- */

/* The widest narrower copper comes first. Copper that has the same width to two marked areas is
 * between them: a via in it is beside both layer changes, or beside none. It stays an area of
 * its own, so it makes no layer change larger. The order of the passages has no effect.
 *
 * order is the marked area next to a set, + 1, or CP_BOARD_NONE for more than one. */

/* The passages from first up to end have the same width. Each one joins two sets. */
typedef struct {
    uint32_t first;
    uint32_t end;
} Group;

/* The sets at the two sides of a passage. A set with a mark is the second one. Return false for
 * one set, and if both have a mark. */
static bool read_sides(CpMeasure *m, uint32_t passage, uint32_t sets[2])
{
    CpMeasurePassages *graph = &m->passages;
    const CpGeomStep *step = &m->steps[passage];
    if (!is_side(graph, step)) {
        return false;
    }
    const uint32_t one = cp_measure_set_of(graph->root, (uint32_t)step->root);
    const uint32_t two = cp_measure_set_of(graph->root, (uint32_t)step->left);
    const bool marked = (bool)(graph->mark[one] != 0U);
    sets[0] = marked ? two : one;
    sets[1] = marked ? one : two;
    return (bool)(one != two && graph->mark[sets[0]] == 0U);
}

/* Join the sets of a group, first without the marked areas. */
static void join_group(CpMeasure *m, Group group)
{
    CpMeasurePassages *graph = &m->passages;
    uint32_t sets[2];
    for (uint32_t i = group.first; i < group.end; ++i) {
        if (read_sides(m, i, sets) && graph->mark[sets[1]] == 0U) {
            graph->root[sets[0]] = sets[1];
        }
    }
    for (uint32_t i = group.first; i < group.end; ++i) {
        if (read_sides(m, i, sets)) {
            uint32_t *next = &graph->order[sets[0]];
            *next = *next == 0U || *next == sets[1] + 1U ? sets[1] + 1U : CP_BOARD_NONE;
        }
    }
    for (uint32_t i = group.first; i < group.end; ++i) {
        if (!read_sides(m, i, sets)) {
            continue;
        }
        if (graph->order[sets[0]] == CP_BOARD_NONE) {
            graph->mark[sets[0]] = (uint32_t)BETWEEN;
        } else {
            graph->root[sets[0]] = sets[1];
        }
    }
}

/* Step 3. root starts as area. The marks are at the first node of each set. */
static void join_narrow(CpMeasure *m, uint32_t wide)
{
    CpMeasurePassages *graph = &m->passages;
    Group group = {wide, wide};
    for (uint32_t i = 0U; i < graph->node_count; ++i) {
        graph->root[i] = graph->area[i];
    }
    cp_measure_clear(graph->order, graph->node_count);
    for (uint32_t i = wide; i < graph->passage_count; ++i) {
        if (m->steps[i].key < m->steps[group.first].key - (double)EQUAL) {
            join_group(m, group);
            group.first = i;
        }
        group.end = i + 1U;
    }
    join_group(m, group);
}

/* ---- Ways without a common via ---------------------------------------------------------- */

/* One search goes from area to via to area. Each via has a side IN and a side OUT, and only
 * one way can go from IN to OUT. For a via with a way, mark has the area where it comes from
 * and up the area where it goes to, each + 1. order has the step before an area or before the
 * side IN of a via, and low that before the side OUT, each + 1. A search can also take back a
 * part of an earlier way. */

/* One step of a search. */
typedef struct {
    uint32_t from;
    uint32_t to;
} Step;

static void visit(CpMeasurePassages *graph, Search *search, Step step)
{
    uint32_t *seen = (step.to & (uint32_t)OUT) != 0U ? graph->low : graph->order;
    const uint32_t node = step.to & ~(uint32_t)OUT;
    if (seen[node] == 0U) {
        seen[node] = step.from + 1U;
        graph->stack[search->count] = step.to;
        search->count++;
    }
}

static void leave_area(CpMeasure *m, Search *search, uint32_t area)
{
    CpMeasurePassages *graph = &m->passages;
    for (uint32_t i = graph->head[area]; i != 0U; i = (uint32_t)m->steps[i - 1U].right) {
        const uint32_t link = (uint32_t)m->steps[i - 1U].root;
        visit(graph, search, (Step){area, link});
        if (graph->up[link] == area + 1U) {
            visit(graph, search, (Step){area, link | (uint32_t)OUT});
        }
    }
}

static void leave_via(CpMeasure *m, Search *search, uint32_t entry)
{
    CpMeasurePassages *graph = &m->passages;
    const uint32_t link = entry & ~(uint32_t)OUT;
    const bool used = (bool)(graph->mark[link] != 0U);
    if ((entry & (uint32_t)OUT) == 0U) {
        const Step inside = {entry, used ? graph->mark[link] - 1U : link | (uint32_t)OUT};
        visit(graph, search, inside);
        return;
    }
    if (used) {
        visit(graph, search, (Step){entry, link});
    }
    for (uint32_t i = graph->head[link]; i != 0U; i = (uint32_t)m->steps[i - 1U].side) {
        const uint32_t area = cp_measure_set_of(graph->root, (uint32_t)m->steps[i - 1U].left);
        const bool fresh = (bool)(graph->order[area] == 0U);
        visit(graph, search, (Step){entry, area});
        if (fresh && (graph->mark[area] & (uint32_t)GOAL) != 0U
            && search->goal == CP_BOARD_NONE) {
            search->goal = area;
        }
    }
}

/* Search one more way. */
static bool find_way(CpMeasure *m, Search *search)
{
    CpMeasurePassages *graph = &m->passages;
    const Search empty = {0U, CP_BOARD_NONE};
    *search = empty;
    cp_measure_clear(graph->order, graph->node_count);
    cp_measure_clear(graph->low, graph->node_count);
    for (uint32_t i = 0U; i < cp_measure_first_link(graph); ++i) {
        if (graph->root[i] == i && (graph->mark[i] & (uint32_t)START) != 0U) {
            visit(graph, search, (Step){i, i});
        }
    }
    for (uint32_t next = 0U; next < search->count && search->goal == CP_BOARD_NONE; ++next) {
        const uint32_t entry = graph->stack[next];
        if ((entry & ~(uint32_t)OUT) < cp_measure_first_link(graph)) {
            leave_area(m, search, entry);
        } else {
            leave_via(m, search, entry);
        }
    }
    return (bool)(search->goal != CP_BOARD_NONE);
}

/* The way comes to the area next through one via. Keep this step, and return the area before
 * the via. Only one end of an earlier way changes if the way does not use both sides. */
static uint32_t keep_step(CpMeasurePassages *graph, uint32_t next)
{
    const uint32_t entry = graph->order[next] - 1U;
    const uint32_t link = entry & ~(uint32_t)OUT;
    const bool out = (bool)((entry & (uint32_t)OUT) != 0U);
    uint32_t before = (out ? graph->low[link] : graph->order[link]) - 1U;
    if (before < cp_measure_first_link(graph)) {
        uint32_t *changed = out ? &graph->up[link] : &graph->mark[link];
        *changed = (out ? next : before) + 1U;
        return before;
    }
    /* The way uses the two sides of the via, or takes back an earlier way through it. */
    before = (out ? graph->order[link] : graph->low[link]) - 1U;
    graph->mark[link] = out ? before + 1U : 0U;
    graph->up[link] = out ? next + 1U : 0U;
    return before;
}

/* Keep the way that ends at the goal. */
static void keep_way(CpMeasurePassages *graph, uint32_t goal)
{
    uint32_t area = goal;
    for (uint32_t i = 0U; i < graph->node_count && graph->order[area] != area + 1U; ++i) {
        area = keep_step(graph, area);
    }
}

/* ---- The result ------------------------------------------------------------------------------ */

/* The last search came to this via, but not through it. */
static bool is_in_change(const CpMeasurePassages *graph, uint32_t link)
{
    return (bool)(graph->order[link] != 0U && graph->low[link] == 0U);
}

/* Put all areas of a via into the stack that are not there yet. */
static void add_areas(CpMeasure *m, uint32_t link, Search *search)
{
    CpMeasurePassages *graph = &m->passages;
    for (uint32_t i = graph->head[link]; i != 0U; i = (uint32_t)m->steps[i - 1U].side) {
        const uint32_t area = cp_measure_set_of(graph->root, (uint32_t)m->steps[i - 1U].left);
        if (graph->low[area] == 0U) {
            graph->low[area] = 1U;
            graph->stack[search->count] = area;
            search->count++;
        }
    }
}

/* Go through all vias of the area that are not in the layer change. */
static void leave_behind(CpMeasure *m, uint32_t area, Search *search)
{
    const CpMeasurePassages *graph = &m->passages;
    for (uint32_t i = graph->head[area]; i != 0U; i = (uint32_t)m->steps[i - 1U].right) {
        const uint32_t link = (uint32_t)m->steps[i - 1U].root;
        if (!is_in_change(graph, link)) {
            add_areas(m, link, search);
        }
    }
}

/* Find the areas behind the layer change: low is 1 there. A via also has copper on layers that
 * lead nowhere, at least its own pad. */
static void find_behind(CpMeasure *m)
{
    CpMeasurePassages *graph = &m->passages;
    Search search = {0U, CP_BOARD_NONE};
    for (uint32_t i = 0U; i < cp_measure_first_link(graph); ++i) {
        const bool goal = (bool)(graph->root[i] == i
                                 && (graph->mark[i] & (uint32_t)GOAL) != 0U);
        graph->low[i] = goal ? 1U : 0U;
        graph->stack[search.count] = i;
        search.count += goal ? 1U : 0U;
    }
    for (uint32_t next = 0U; next < search.count; ++next) {
        leave_behind(m, graph->stack[next], &search);
    }
}

/* The layers of a via on the two sides of the layer change. */
static void read_layers(CpMeasure *m, uint32_t link, CpMeasureChange *change)
{
    CpMeasurePassages *graph = &m->passages;
    for (uint32_t i = graph->head[link]; i != 0U; i = (uint32_t)m->steps[i - 1U].side) {
        const uint32_t node = (uint32_t)m->steps[i - 1U].left;
        const uint32_t area = cp_measure_set_of(graph->root, node);
        const CpBoardLayer layer = cp_measure_node_layer(graph, node);
        change->from = graph->order[area] != 0U ? layer : change->from;
        change->to = graph->low[area] != 0U ? layer : change->to;
    }
}

/* The last search stopped at these vias. */
static void read_change(CpMeasure *m, CpMeasureChange *change)
{
    CpMeasurePassages *graph = &m->passages;
    uint32_t listed = 0U;
    find_behind(m);
    for (uint32_t link = cp_measure_first_link(graph); link < graph->first_end; ++link) {
        if (!is_in_change(graph, link)) {
            continue;
        }
        if (listed == 0U) {
            read_layers(m, link, change);
        }
        if (listed < (uint32_t)CP_MEASURE_PLACES) {
            change->vias[listed] = link - cp_measure_first_link(graph);
        }
        listed++;
    }
}

bool cp_measure_layer_change(CpMeasure *m, const CpMeasureTie *way, CpMeasureChange *change)
{
    CpMeasurePassages *graph = &m->passages;
    const double least = m->steps[way->passage].key - (double)EQUAL;
    const uint32_t links = cp_measure_first_link(graph);
    const CpMeasureChange none = {.found = false, .width = least};
    *change = none;
    if (way->flat) {
        return true;
    }
    if ((uint64_t)graph->node_count + graph->net->link_count > (uint64_t)CP_MEASURE_PASS_NODES) {
        cp_measure_geom_failed(m, CP_GEOM_FULL);
        return false;
    }
    const uint32_t wide = join_wide(m, least);
    cp_measure_clear(graph->mark, graph->node_count);
    (void)mark_end(graph, (Marked){way->one, (uint32_t)START}, least);
    if (mark_end(graph, (Marked){way->two, (uint32_t)GOAL}, least)) {
        return true;
    }
    find_way_areas(m, wide);
    join_narrow(m, wide);
    list_joints(m, graph->root, graph->passage_count);
    for (uint32_t i = links; i < graph->first_end; ++i) {
        graph->mark[i] = 0U;
        graph->up[i] = 0U;
    }
    Search search = {0U, CP_BOARD_NONE};
    while (change->count < graph->net->link_count && find_way(m, &search)) {
        keep_way(graph, search.goal);
        change->count++;
    }
    if (search.goal != CP_BOARD_NONE) {
        (void)find_way(m, &search);
    }
    change->found = true;
    read_change(m, change);
    return true;
}
