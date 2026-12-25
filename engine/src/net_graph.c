#include "net_graph.h"
#include "index_sort.h"
#include "net_bus.h"
#include "text.h"

void cp_graph_start(CpNetGraph *graph, const CpSnapshot *snapshot)
{
    graph->lost = false;
    graph->locals = false;
    graph->aliases = false;
    graph->name_count = 0U;
    graph->node_count = snapshot->net_count;
    for (size_t i = 0U; i < graph->node_count; ++i) {
        graph->above[i] = (uint32_t)i;
    }
    cp_index_order(graph->component_order, snapshot->component_count,
                   cp_snap_order_reference, snapshot);
    cp_index_order(graph->pin_order, snapshot->pin_count, cp_snap_order_pin,
                   snapshot);
}

uint32_t cp_graph_top(CpNetGraph *graph, uint32_t node)
{
    uint32_t at = node;
    while (graph->above[at] != at) {
        graph->above[at] = graph->above[graph->above[at]];
        at = graph->above[at];
    }
    return at;
}

void cp_graph_join(CpNetGraph *graph, uint32_t left, uint32_t right) // NOLINT(bugprone-easily-swappable-parameters)
{
    const uint32_t a = cp_graph_top(graph, left);
    const uint32_t b = cp_graph_top(graph, right);
    graph->above[a < b ? b : a] = a < b ? a : b;
}

void cp_graph_number(CpNetGraph *graph, const CpNetSheet *x, unsigned kinds)
{
    cp_zero_bytes(graph->compact, sizeof graph->compact);
    graph->compact_count = 0U;
    for (size_t node = cp_net_first(x); node < cp_net_limit(x);
         node = cp_net_next(x, node)) {
        uint32_t *number = &graph->compact[cp_rv_group(node)];
        if ((cp_net_kind(x, node) & kinds) != 0U && *number == 0U) {
            graph->compact_count++;
            *number = (uint32_t)graph->compact_count;
        }
    }
}

uint32_t cp_graph_node(const CpNetGraph *graph, const CpNetSheet *x,
                       size_t node)
{
    return (uint32_t)(graph->base[x->sheet]
                      + graph->compact[cp_rv_group(node)] - 1U);
}

/* Names */

/* Names with one hash are one net. An equal hash of two names only makes the net
 * larger. */
void cp_graph_add_name(CpNetGraph *graph, uint64_t hash, uint32_t node, // NOLINT(bugprone-easily-swappable-parameters)
                       CpGraphReach reach)
{
    if (graph->name_count >= (size_t)CP_GRAPH_MAX_NAMES) {
        graph->lost = true;
        return;
    }
    graph->names[graph->name_count].hash = hash;
    graph->names[graph->name_count].node = node;
    graph->names[graph->name_count].reach = (uint32_t)reach;
    graph->name_count++;
}

static int order_name(const void *context, size_t left, size_t right) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpNetGraph *graph = context;
    const uint64_t a = graph->names[left].hash;
    const uint64_t b = graph->names[right].hash;
    if (a == b) {
        return cp_net_by_number((int64_t)graph->names[left].reach,
                                (int64_t)graph->names[right].reach);
    }
    return a < b ? -1 : 1;
}

/* The global names come before the labels with the same text. Labels without a
 * global name are not one net. */
void cp_graph_finish(CpNetGraph *graph)
{
    bool global = false;
    cp_index_order(graph->name_order, graph->name_count, order_name, graph);
    for (size_t i = 0U; i < graph->name_count; ++i) {
        const CpGraphName *own = &graph->names[graph->name_order[i]];
        const CpGraphName *last = &graph->names[graph->name_order[i > 0U
            ? i - 1U : 0U]];
        if (i == 0U || own->hash != last->hash) {
            global = (bool)(own->reach == (uint32_t)CP_GRAPH_GLOBAL
                || (own->reach == (uint32_t)CP_GRAPH_ALIAS && graph->aliases));
        } else if (global) {
            cp_graph_join(graph, last->node, own->node);
        }
    }
}

/* A port of a child sheet has the path of the sheet, and so does the pin of the
 * sheet symbol. */
static uint64_t hash_port(const CpNetSheet *x, const CpRvItem *item)
{
    uint64_t hash = CP_HASH_START;
    cp_hash_fnv1a_text(&hash, cp_snap_text(x->s, x->s->sheets[x->sheet].path));
    if (item->kind == CP_RV_SHEET_PIN) {
        cp_hash_fnv1a_text(&hash, "/");
        cp_hash_fnv1a_text(&hash, cp_rv_word(x->map,
            x->map->items[item->parent].uuid));
    }
    cp_hash_fnv1a_text(&hash, "\n");
    cp_hash_fnv1a_text(&hash, cp_rv_word(x->map, item->name));
    return hash;
}

uint64_t cp_graph_global(const char *name)
{
    uint64_t hash = CP_HASH_START;
    cp_hash_fnv1a_text(&hash, "\n");
    cp_hash_fnv1a_text(&hash, name);
    return hash;
}

/* The first number of the notation [1,2] or [1-4]. */
static void first_number(const char *number, char out[CP_PART_NUMBER_CAP])
{
    size_t used = 0U;
    const size_t start = number[0] == '[' ? 1U : 0U;
    while (used + 1U < (size_t)CP_PART_NUMBER_CAP
           && number[start + used] != '\0'
           && (start == 0U || (number[start + used] != ','
                               && number[start + used] != '-'
                               && number[start + used] != ']'))) {
        out[used] = number[start + used];
        used++;
    }
    out[used] = '\0';
}

/* The netlist does not have a power symbol. The name of its net can be the name
 * of a global label that has no pin. */
static void add_pin(CpNetGraph *graph, const CpNetSheet *x, size_t node)
{
    const CpRvPin *pin = cp_net_pin(x, node);
    const CpRvItem *item = cp_net_item(x, node);
    char number[CP_PART_NUMBER_CAP];
    if (!cp_net_is_used(x, node)) {
        return;
    }
    const bool local = (bool)(item->power && item->power_local);
    if (pin->names_net && (!local || graph->locals)) {
        cp_graph_add_name(graph,
            cp_graph_global(cp_rv_word(x->map, pin->net_name)),
            cp_graph_node(graph, x, node),
            local ? CP_GRAPH_LOCAL : CP_GRAPH_GLOBAL);
    }
    const int part = cp_snap_find_reference(x->s, graph->component_order,
                                            cp_net_reference(x, pin->item));
    if (part < 0) {
        return;
    }
    first_number(cp_rv_word(x->map, pin->number), number);
    const int own = cp_snap_find_pin(x->s, graph->pin_order, (size_t)part,
                                     number);
    if (own >= 0) {
        const size_t net = x->s->pins[own].net;
        cp_graph_join(graph, (uint32_t)net, cp_graph_node(graph, x, node));
        cp_graph_add_name(graph,
            cp_graph_global(cp_snap_text(x->s, x->s->nets[net].name)),
            (uint32_t)net, CP_GRAPH_GLOBAL);
    }
}

void cp_graph_add(CpNetGraph *graph, const CpNetSheet *x)
{
    if (graph->lost || graph->compact_count
            > (size_t)CP_GRAPH_MAX_NODES - graph->node_count) {
        graph->lost = true;
        return;
    }
    graph->base[x->sheet] = graph->node_count;
    for (size_t i = 0U; i < graph->compact_count; ++i) {
        graph->above[graph->node_count] = (uint32_t)graph->node_count;
        graph->node_count++;
    }
    for (size_t i = 0U; i < x->map->item_count; ++i) {
        const CpRvItem *item = &x->map->items[i];
        const bool local = (bool)(item->kind == CP_RV_LABEL);
        if (item->kind == CP_RV_GLOBAL || (local && graph->locals)) {
            cp_graph_add_name(graph,
                cp_graph_global(cp_rv_word(x->map, item->name)),
                cp_graph_node(graph, x, i),
                local ? CP_GRAPH_LOCAL : CP_GRAPH_GLOBAL);
        } else if (item->kind == CP_RV_PORT || item->kind == CP_RV_SHEET_PIN) {
            cp_graph_add_name(graph, hash_port(x, item),
                cp_graph_node(graph, x, i), CP_GRAPH_GLOBAL);
        }
    }
    for (size_t i = 0U; i < x->map->pin_count; ++i) {
        add_pin(graph, x, (size_t)CP_RV_FIRST_PIN + i);
    }
    if (graph->locals) {
        cp_bus_add(graph, x);
    }
}
