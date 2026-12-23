#include "schem_overview.h"
#include "text.h"

/* Select the order of the blocks from left to right. The first aim is that no
 * signal goes back to an earlier block. The second aim is short connections.
 *
 * The start is a topological order where the design has one: the next block is
 * the one with the least input from the blocks that have no place yet. Then
 * the search moves one block at a time while the cost becomes lower. */

enum {
    BLOCKS = CP_OVERVIEW_MAX_BLOCKS,
    /* One path back to the controller is feedback. It costs less than any
     * other path back, for all blocks together. */
    BACK_TO_CONTROLLER = 1,
    BACK = 2 * CP_OVERVIEW_MAX_BLOCKS,
    MAX_PASSES = 64
};

typedef struct {
    size_t from;
    size_t to;
    int64_t back;
    int64_t signals;
    int64_t loose;
    int64_t power;
} Edge;

typedef struct {
    unsigned signals[BLOCKS][BLOCKS];
    unsigned loose[BLOCKS][BLOCKS];
    unsigned power[BLOCKS][BLOCKS];
    Edge edges[BLOCKS * BLOCKS];
    size_t edge_count;
    int64_t work;
    int controller;
    bool placed[BLOCKS];
} Search;

/* Too large for the stack. One process runs one command. */
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
static Search search_state;

/* Connections between two blocks */

static void connect(Search *s, const CpOverviewNet *net,
                    const CpOverviewPin *a, const CpOverviewPin *b)
{
    if (a->block == b->block) {
        return;
    }
    if (net->known) {
        unsigned (*table)[BLOCKS] = net->power ? s->power : s->signals;
        if (a->source && !b->source) {
            table[a->block][b->block]++;
        }
        if (b->source && !a->source) {
            table[b->block][a->block]++;
        }
    } else if (!net->power) {
        s->loose[a->block][b->block]++;
    }
}

static void connect_net(Search *s, const CpOverview *o,
                        const CpOverviewNet *net)
{
    int a = net->first;
    for (size_t i = 0U; i < net->pin_count; ++i) {
        int b = o->pins[a].next;
        for (size_t k = i + 1U; k < net->pin_count; ++k) {
            connect(s, net, &o->pins[a], &o->pins[b]);
            b = o->pins[b].next;
        }
        a = o->pins[a].next;
    }
}

static int64_t back_cost(const Search *s, size_t from, size_t to) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (s->signals[from][to] == 0U) {
        return 0;
    }
    return s->controller == (int)to ? (int64_t)BACK_TO_CONTROLLER
                                    : (int64_t)BACK;
}

static void add_edge(Search *s, size_t a, size_t b) // NOLINT(bugprone-easily-swappable-parameters)
{
    const Edge edge = {a, b, back_cost(s, a, b), (int64_t)s->signals[a][b],
        (int64_t)s->loose[a][b], (int64_t)s->power[a][b]};
    if (edge.signals + edge.loose + edge.power > 0) {
        s->edges[s->edge_count] = edge;
        s->edge_count++;
    }
}

static void list_edges(Search *s, size_t count)
{
    for (size_t a = 0U; a < count; ++a) {
        for (size_t b = 0U; b < count; ++b) {
            add_edge(s, a, b);
        }
    }
}

static int controller_block(const CpOverview *o)
{
    bool stated = false;
    int controller = cp_overview_controller(o->design, &stated);
    for (size_t i = 0U; i < o->block_count && controller >= 0; ++i) {
        if (o->blocks[i].kind == CP_BLOCK_SHEET
            && cp_overview_inside(o->design, (size_t)controller,
                                  o->blocks[i].instance)) {
            return (int)i;
        }
    }
    return CP_SCHEM_NONE;
}

/* Start */

/* True if a block without a place must be before this one. */
static bool waits(const Search *s, const CpOverview *o, size_t block)
{
    const CpOverviewBlock *own = &o->blocks[block];
    for (size_t i = 0U; i < o->block_count; ++i) {
        const CpOverviewBlock *other = &o->blocks[i];
        if (i == block || s->placed[i]) {
            continue;
        }
        if (other->kind == CP_BLOCK_PORTS_IN
            || own->kind == CP_BLOCK_PORTS_OUT
            || (own->stated > 0U && other->stated > 0U
                && other->stated < own->stated)) {
            return true;
        }
    }
    return false;
}

typedef struct {
    int64_t in;
    int64_t out;
} Flow;

static Flow flow_of(const Search *s, const CpOverview *o, size_t block)
{
    Flow flow = {0, 0};
    for (size_t i = 0U; i < o->block_count; ++i) {
        if (!s->placed[i] && i != block) {
            flow.in += back_cost(s, i, block);
            flow.out += back_cost(s, block, i);
        }
    }
    return flow;
}

static size_t next_block(const Search *s, const CpOverview *o)
{
    size_t best = o->block_count;
    Flow least = {0, 0};
    for (size_t i = 0U; i < o->block_count; ++i) {
        if (s->placed[i] || waits(s, o, i)) {
            continue;
        }
        const Flow flow = flow_of(s, o, i);
        if (best == o->block_count || flow.in < least.in
            || (flow.in == least.in && flow.out > least.out)) {
            best = i;
            least = flow;
        }
    }
    return best;
}

static void start_order(Search *s, CpOverview *o)
{
    for (size_t i = 0U; i < o->block_count; ++i) {
        size_t block = next_block(s, o);
        s->placed[block] = true;
        o->order[i] = block;
        o->blocks[block].column = i;
    }
}

/* Search */

typedef struct {
    int64_t back;
    int64_t length;
} Cost;

static int64_t gap(int64_t distance)
{
    return (distance < 0 ? -distance : distance) - 1;
}

static Cost cost_of(Search *s, const CpOverview *o)
{
    Cost cost = {0, 0};
    for (size_t i = 0U; i < s->edge_count; ++i) {
        const Edge *e = &s->edges[i];
        int64_t distance = (int64_t)o->blocks[e->to].column
            - (int64_t)o->blocks[e->from].column;
        cost.back += distance < 0 ? e->back : 0;
        cost.length += (e->signals + e->loose) * gap(distance);
        cost.length += distance < 0 ? 2 * e->power : 0;
    }
    s->work += (int64_t)s->edge_count;
    return cost;
}

static bool lower(const Cost *a, const Cost *b)
{
    return (bool)(a->back < b->back
                  || (a->back == b->back && a->length < b->length));
}

/* Move the block at one place to another place. */
static void shift(CpOverview *o, size_t from, size_t to) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t block = o->order[from];
    size_t at = from;
    while (at != to) {
        size_t next = at < to ? at + 1U : at - 1U;
        o->order[at] = o->order[next];
        o->blocks[o->order[at]].column = at;
        at = next;
    }
    o->order[to] = block;
    o->blocks[block].column = to;
}

/* The stated order, and the ports at the two ends. */
static bool allowed(const CpOverview *o)
{
    unsigned last = 0U;
    for (size_t i = 0U; i < o->block_count; ++i) {
        const CpOverviewBlock *block = &o->blocks[o->order[i]];
        if ((block->stated > 0U && block->stated < last)
            || (block->kind == CP_BLOCK_PORTS_IN && i > 0U)
            || (block->kind == CP_BLOCK_PORTS_OUT
                && i + 1U < o->block_count)) {
            return false;
        }
        last = block->stated > 0U ? block->stated : last;
    }
    return true;
}

/* True if the order is permitted and better than the best one. */
static bool better(Search *s, const CpOverview *o, Cost *best)
{
    if (!allowed(o)) {
        return false;
    }
    const Cost cost = cost_of(s, o);
    if (!lower(&cost, best)) {
        return false;
    }
    *best = cost;
    return true;
}

/* Try each other place for the block at this place. Keep the best one. */
static bool improve(Search *s, CpOverview *o, size_t from, Cost *best)
{
    size_t target = from;
    for (size_t to = 0U; to < o->block_count; ++to) {
        if (to == from) {
            continue;
        }
        shift(o, from, to);
        target = better(s, o, best) ? to : target;
        shift(o, to, from);
    }
    shift(o, from, target);
    return (bool)(target != from);
}

void cp_overview_select_order(CpOverview *overview)
{
    Search *s = &search_state;
    cp_zero_bytes(s, sizeof *s);
    size_t nets = overview->design->sheets[overview->sheet].net_count;
    for (size_t i = 0U; i < nets; ++i) {
        connect_net(s, overview, &overview->nets[i]);
    }
    s->controller = controller_block(overview);
    list_edges(s, overview->block_count);
    start_order(s, overview);
    Cost best = cost_of(s, overview);
    bool moved = true;
    for (size_t pass = 0U; pass < (size_t)MAX_PASSES && moved; ++pass) {
        moved = false;
        for (size_t i = 0U; i < overview->block_count
                 && s->work < (int64_t)CP_OVERVIEW_ORDER_BUDGET; ++i) {
            moved = (bool)(improve(s, overview, i, &best) || moved);
        }
    }
    overview->order_complete = (bool)(!moved
        && s->work < (int64_t)CP_OVERVIEW_ORDER_BUDGET);
}
