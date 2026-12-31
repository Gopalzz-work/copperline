#include "circuit.h"
#include "circuit_internal.h"
#include "text.h"

static const char *const RECOVERY_FIX =
    "Provide a valid Circuit JSON array matching docs/circuit-json.md.";
static const char *const RECOVERY_LIMIT =
    "Reduce the circuit size, nesting or record count below the limits in docs/circuit-json.md.";

static bool graph_fail(CpError *error, const char *reason, const char *message,
                       const char *recovery)
{
    cp_error_set(error, CP_STATUS_INPUT, "invalid_input", reason, message,
                 recovery);
    return false;
}

static void copy_field(char *dst, size_t cap, const char *src)
{
    if (dst == NULL || cap == 0U) {
        return;
    }
    size_t i = 0U;
    while (i + 1U < cap && src[i] != '\0') {
        dst[i] = src[i];
        i++;
    }
    dst[i] = '\0';
}

typedef struct {
    unsigned items[CP_CIRCUIT_MAX_HIERARCHY];
    unsigned depth;
} GroupChain;

typedef struct {
    size_t start;
    size_t end;
} PinSpan;

void cp_circuit_graph_init(CpCircuitGraph *graph)
{
    if (graph == NULL) {
        return;
    }
    graph->component_count = 0U;
    graph->pin_count = 0U;
    graph->net_count = 0U;
    graph->net_pin_count = 0U;
    graph->statement_count = 0U;
}

static int find_group_index(const CpCircuitWorkspace *workspace,
                            const char *id)
{
    for (size_t i = 0U; i < workspace->group_count; ++i) {
        if (cp_text_is(workspace->groups[i].source_group_id, id)) {
            return (int)i;
        }
    }
    return -1;
}

static int find_graph_component_id(const CpCircuitGraph *graph,
                                   const char *id)
{
    for (size_t i = 0U; i < graph->component_count; ++i) {
        if (cp_text_is(graph->components[i].source_component_id, id)) {
            return (int)i;
        }
    }
    return -1;
}

static int find_graph_component_key(const CpCircuitGraph *graph,
                                    const char *instance_path,
                                    const char *id)
{
    for (size_t i = 0U; i < graph->component_count; ++i) {
        if (cp_text_is(graph->components[i].instance_path, instance_path)
            && cp_text_is(graph->components[i].source_component_id, id)) {
            return (int)i;
        }
    }
    return -1;
}

static int find_graph_port(const CpCircuitGraph *graph, const char *port_id)
{
    for (size_t i = 0U; i < graph->pin_count; ++i) {
        if (cp_text_is(graph->pins[i].source_port_id, port_id)) {
            return (int)i;
        }
    }
    return -1;
}

static int find_graph_net_id(const CpCircuitGraph *graph, const char *net_id)
{
    for (size_t i = 0U; i < graph->net_count; ++i) {
        if (cp_text_is(graph->nets[i].source_net_id, net_id)) {
            return (int)i;
        }
    }
    return -1;
}

static bool count_root_groups(const CpCircuitWorkspace *workspace,
                              int *root_index)
{
    int found = -1;
    unsigned count = 0U;
    for (size_t i = 0U; i < workspace->group_count; ++i) {
        if (!workspace->groups[i].has_parent) {
            count++;
            found = (int)i;
        }
    }
    *root_index = found;
    return (bool)(count <= 1U);
}

static bool build_group_path_text(const CpCircuitWorkspace *workspace,
                                  const GroupChain *chain, char *out,
                                  size_t cap, CpError *error)
{
    CpText path;
    cp_text_init(&path, out, cap);
    cp_text_char(&path, '/');
    for (unsigned i = chain->depth; i > 0U; --i) {
        const CpCircuitGroupRecord *item =
            &workspace->groups[chain->items[i - 1U]];
        if (path.len > 1U) {
            cp_text_char(&path, '/');
        }
        cp_text_add(&path, item->name);
    }
    if (path.failed) {
        return graph_fail(error, "limit_exceeded",
            "A group instance path exceeds the documented budget.",
            RECOVERY_LIMIT);
    }
    return true;
}

static bool finish_group_chain(int current, int root_index, CpError *error)
{
    if (current != root_index) {
        return graph_fail(error, "invalid_hierarchy",
            "A source_group has no root group.", RECOVERY_FIX);
    }
    return true;
}

static bool collect_group_chain(const CpCircuitWorkspace *workspace,
                                size_t index, GroupChain *out,
                                int root_index, CpError *error)
{
    bool seen[CP_CIRCUIT_MAX_GROUPS] = {false};
    size_t current = index;
    for (unsigned step = 0U; step <= workspace->group_count; ++step) {
        if (seen[current]) {
            return graph_fail(error, "invalid_hierarchy",
                "source_group parent links contain a cycle.", RECOVERY_FIX);
        }
        seen[current] = true;
        const CpCircuitGroupRecord *item = &workspace->groups[current];
        if (!item->has_parent) {
            return finish_group_chain((int)current, root_index, error);
        }
        if (out->depth >= (unsigned)CP_CIRCUIT_MAX_HIERARCHY) {
            return graph_fail(error, "limit_exceeded",
                "The source_group hierarchy exceeds 32 levels.", RECOVERY_LIMIT);
        }
        out->items[out->depth] = (unsigned)current;
        out->depth++;
        int parent = find_group_index(workspace, item->parent_id);
        if (parent < 0) {
            return graph_fail(error, "missing_group",
                "A source_group parent_source_group_id is missing.",
                RECOVERY_FIX);
        }
        current = (size_t)parent;
    }
    return graph_fail(error, "invalid_hierarchy",
        "source_group parent links do not reach the root group.", RECOVERY_FIX);
}

static bool compute_group_path(CpCircuitWorkspace *workspace, size_t index,
                               CpError *error, int root_index)
{
    CpCircuitGroupRecord *group = &workspace->groups[index];
    if ((int)index == root_index) {
        copy_field(group->path, sizeof group->path, "/");
        return true;
    }
    GroupChain chain;
    chain.depth = 0U;
    if (!collect_group_chain(workspace, index, &chain, root_index, error)) {
        return false;
    }
    return build_group_path_text(workspace, &chain, group->path,
                                 sizeof group->path, error);
}

static bool path_matches_previous(const CpCircuitWorkspace *workspace,
                                  size_t index)
{
    for (size_t j = 0U; j < index; ++j) {
        if (cp_text_is(workspace->groups[j].path,
                       workspace->groups[index].path)) {
            return true;
        }
    }
    return false;
}

static bool resolve_group_paths(CpCircuitWorkspace *workspace, CpError *error)
{
    int root_index = -1;
    if (!count_root_groups(workspace, &root_index)) {
        return graph_fail(error, "ambiguous_group",
            "More than one source_group has no parent_source_group_id.",
            RECOVERY_FIX);
    }
    for (size_t i = 0U; i < workspace->group_count; ++i) {
        if (!compute_group_path(workspace, i, error, root_index)) {
            return false;
        }
        if (path_matches_previous(workspace, i)) {
            return graph_fail(error, "ambiguous_group",
                "Two source_group records resolve to the same instance path.",
                RECOVERY_FIX);
        }
    }
    return true;
}

/* Compare a stated ID with the nearest group that states one. */
static bool check_subcircuit_owner(const CpCircuitWorkspace *workspace,
                                   const char *stated, int owner,
                                   CpError *error)
{
    if (stated[0] == '\0') {
        return true;
    }
    if (owner < 0) {
        return graph_fail(error, "unsupported_construct",
            "A stated subcircuit ID is not resolved by the source_group hierarchy.",
            RECOVERY_FIX);
    }
    if (!cp_text_is(workspace->groups[(size_t)owner].subcircuit_id, stated)) {
        return graph_fail(error, "ambiguous_group",
            "A stated subcircuit ID conflicts with the source_group hierarchy.",
            RECOVERY_FIX);
    }
    return true;
}

/* Find the nearest group, from index to the root, that states an ID.
   resolve_group_paths already rejected missing parents and cycles. */
static int nearest_subcircuit_group(const CpCircuitWorkspace *workspace,
                                    int index)
{
    int current = index;
    for (size_t step = 0U; step < workspace->group_count && current >= 0;
         ++step) {
        const CpCircuitGroupRecord *item = &workspace->groups[(size_t)current];
        if (item->subcircuit_id[0] != '\0') {
            return current;
        }
        current = item->has_parent
            ? find_group_index(workspace, item->parent_id) : -1;
    }
    return -1;
}

static int parent_subcircuit_group(const CpCircuitWorkspace *workspace,
                                   const CpCircuitGroupRecord *group)
{
    if (!group->has_parent) {
        return -1;
    }
    return nearest_subcircuit_group(workspace,
        find_group_index(workspace, group->parent_id));
}

/* A group that repeats the ID of its nearest outer subcircuit is a member of
   it. Each other group with an ID starts a subcircuit, and needs its own ID. */
static bool starts_subcircuit(const CpCircuitWorkspace *workspace,
                              const CpCircuitGroupRecord *group)
{
    int outer = parent_subcircuit_group(workspace, group);
    return (bool)(outer < 0
        || !cp_text_is(workspace->groups[(size_t)outer].subcircuit_id,
                       group->subcircuit_id));
}

static bool subcircuit_repeats(const CpCircuitWorkspace *workspace,
                               size_t index)
{
    const CpCircuitGroupRecord *group = &workspace->groups[index];
    if (group->subcircuit_id[0] == '\0'
        || !starts_subcircuit(workspace, group)) {
        return false;
    }
    for (size_t j = 0U; j < index; ++j) {
        const CpCircuitGroupRecord *other = &workspace->groups[j];
        if (cp_text_is(other->subcircuit_id, group->subcircuit_id)
            && starts_subcircuit(workspace, other)) {
            return true;
        }
    }
    return false;
}

static bool resolve_subcircuits(CpCircuitWorkspace *workspace, CpError *error)
{
    for (size_t i = 0U; i < workspace->group_count; ++i) {
        CpCircuitGroupRecord *group = &workspace->groups[i];
        group->subcircuit_group = nearest_subcircuit_group(workspace, (int)i);
        if (!check_subcircuit_owner(workspace, group->parent_subcircuit_id,
                parent_subcircuit_group(workspace, group), error)) {
            return false;
        }
        if (subcircuit_repeats(workspace, i)) {
            return graph_fail(error, "ambiguous_group",
                "Two separate source_group records state the same subcircuit_id.",
                RECOVERY_FIX);
        }
    }
    return true;
}

static bool component_before(const CpCircuitComponent *left,
                             const CpCircuitComponent *right)
{
    int order = cp_string_compare(left->instance_path, right->instance_path);
    if (order != 0) {
        return (bool)(order < 0);
    }
    return (bool)(cp_string_compare(left->source_component_id,
                                    right->source_component_id) < 0);
}

static size_t best_component_from(const CpCircuitGraph *graph, size_t start)
{
    size_t best = start;
    for (size_t j = start + 1U; j < graph->component_count; ++j) {
        if (component_before(&graph->components[j],
                             &graph->components[best])) {
            best = j;
        }
    }
    return best;
}

static void sort_components(CpCircuitGraph *graph)
{
    for (size_t i = 0U; i < graph->component_count; ++i) {
        size_t best = best_component_from(graph, i);
        if (best != i) {
            CpCircuitComponent temp = graph->components[i];
            graph->components[i] = graph->components[best];
            graph->components[best] = temp;
        }
    }
}

static bool fill_component(const CpCircuitWorkspace *workspace,
                           const CpCircuitComponentRecord *src,
                           CpCircuitComponent *part, CpError *error)
{
    const char *path = "/";
    if (src->has_group) {
        int gi = find_group_index(workspace, src->group_id);
        if (gi < 0) {
            return graph_fail(error, "missing_group",
                "A component source_group_id is missing.", RECOVERY_FIX);
        }
        if (!check_subcircuit_owner(workspace, src->subcircuit_id,
                workspace->groups[(size_t)gi].subcircuit_group, error)) {
            return false;
        }
        path = workspace->groups[(size_t)gi].path;
    }
    copy_field(part->source_component_id, sizeof part->source_component_id,
               src->source_component_id);
    copy_field(part->instance_path, sizeof part->instance_path, path);
    copy_field(part->display_reference, sizeof part->display_reference,
               src->name);
    part->unit_count = src->unit_count;
    part->stated_numbers = false;
    part->statement_start = 0U;
    part->statement_count = 0U;
    return true;
}

static bool resolve_components(const CpCircuitWorkspace *workspace,
                               CpCircuitGraph *graph, CpError *error)
{
    if (workspace->component_count == 0U) {
        return graph_fail(error, "missing_component",
            "Circuit JSON contains no source_component records.", RECOVERY_FIX);
    }
    for (size_t i = 0U; i < workspace->component_count; ++i) {
        CpCircuitComponent *part = &graph->components[graph->component_count];
        if (!fill_component(workspace, &workspace->components[i], part, error)) {
            return false;
        }
        graph->component_count++;
    }
    sort_components(graph);
    return true;
}

static bool pin_before(const CpCircuitPin *left, const CpCircuitPin *right)
{
    if (left->component_index != right->component_index) {
        return (bool)(left->component_index < right->component_index);
    }
    return (bool)(left->pin_number < right->pin_number);
}

static size_t best_pin_from(const CpCircuitGraph *graph, size_t start)
{
    size_t best = start;
    for (size_t j = start + 1U; j < graph->pin_count; ++j) {
        if (pin_before(&graph->pins[j], &graph->pins[best])) {
            best = j;
        }
    }
    return best;
}

static void sort_pins(CpCircuitGraph *graph)
{
    for (size_t i = 0U; i < graph->pin_count; ++i) {
        size_t best = best_pin_from(graph, i);
        if (best != i) {
            CpCircuitPin temp = graph->pins[i];
            graph->pins[i] = graph->pins[best];
            graph->pins[best] = temp;
        }
    }
}

static bool check_distinct_pin_numbers(const CpCircuitGraph *graph,
                                       CpError *error)
{
    for (size_t i = 1U; i < graph->pin_count; ++i) {
        const CpCircuitPin *prev = &graph->pins[i - 1U];
        const CpCircuitPin *cur = &graph->pins[i];
        if (prev->component_index == cur->component_index
            && prev->pin_number == cur->pin_number) {
            return graph_fail(error, "ambiguous_port",
                "A component has more than one port with the same pin_number.",
                RECOVERY_FIX);
        }
    }
    return true;
}

static bool check_component_ports(const CpCircuitGraph *graph, CpError *error)
{
    size_t pos = 0U;
    for (size_t ci = 0U; ci < graph->component_count; ++ci) {
        size_t start = pos;
        while (pos < graph->pin_count
               && graph->pins[pos].component_index == (unsigned)ci) {
            pos++;
        }
        if (pos == start) {
            return graph_fail(error, "missing_port",
                "A source_component has no source_port records.", RECOVERY_FIX);
        }
    }
    if (pos != graph->pin_count || graph->pin_count == 0U) {
        return graph_fail(error, "missing_port",
            "Circuit JSON contains no source_port records.", RECOVERY_FIX);
    }
    return true;
}

/* The owner of a port is the group of its component. fill_component already
   compared the ID of the component with that group. */
static bool check_port_subcircuit(const CpCircuitWorkspace *workspace,
                                  const CpCircuitPortRecord *port,
                                  CpError *error)
{
    int owner = -1;
    if (port->subcircuit_id[0] == '\0') {
        return true;
    }
    for (size_t i = 0U; i < workspace->component_count; ++i) {
        const CpCircuitComponentRecord *item = &workspace->components[i];
        if (cp_text_is(item->source_component_id, port->component_id)) {
            int gi = item->has_group
                ? find_group_index(workspace, item->group_id) : -1;
            owner = gi < 0 ? -1
                : workspace->groups[(size_t)gi].subcircuit_group;
            break;
        }
    }
    return check_subcircuit_owner(workspace, port->subcircuit_id, owner,
                                  error);
}

static bool resolve_pins(const CpCircuitWorkspace *workspace,
                         CpCircuitGraph *graph, CpError *error)
{
    for (size_t i = 0U; i < workspace->port_count; ++i) {
        const CpCircuitPortRecord *src = &workspace->ports[i];
        int ci = find_graph_component_id(graph, src->component_id);
        if (ci < 0) {
            return graph_fail(error, "missing_component",
                "A source_port references a missing source_component_id.",
                RECOVERY_FIX);
        }
        if (!check_port_subcircuit(workspace, src, error)) {
            return false;
        }
        CpCircuitPin *pin = &graph->pins[graph->pin_count];
        copy_field(pin->source_port_id, sizeof pin->source_port_id,
                   src->source_port_id);
        pin->pin_number = src->pin_number;
        CpText number;
        cp_text_init(&number, pin->number, sizeof pin->number);
        cp_text_uint(&number, (unsigned long long)src->pin_number);
        pin->unit = 0U;
        pin->component_index = (unsigned)ci;
        pin->net_index = -1;
        graph->pin_count++;
    }
    sort_pins(graph);
    if (!check_distinct_pin_numbers(graph, error)) {
        return false;
    }
    return check_component_ports(graph, error);
}

static bool pin_range(const CpCircuitGraph *graph, unsigned component_index,
                      PinSpan *span)
{
    size_t first = graph->pin_count;
    size_t last = graph->pin_count;
    for (size_t i = 0U; i < graph->pin_count; ++i) {
        if (graph->pins[i].component_index == component_index) {
            first = first == graph->pin_count ? i : first;
            last = i + 1U;
        }
    }
    if (first == graph->pin_count) {
        return false;
    }
    span->start = first;
    span->end = last;
    return true;
}

static int find_component_pin(const CpCircuitGraph *graph, size_t start,
                              size_t end, unsigned pin_number)
{
    size_t lo = start;
    size_t hi = end;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2U;
        unsigned value = graph->pins[mid].pin_number;
        if (value < pin_number) {
            lo = mid + 1U;
        } else if (value > pin_number) {
            hi = mid;
        } else {
            return (int)mid;
        }
    }
    return -1;
}

static bool map_one_entry(CpCircuitGraph *graph,
                          const CpCircuitUnitPinRecord *entry, unsigned ci,
                          const PinSpan *span, bool *unit_seen, CpError *error)
{
    const CpCircuitComponent *part = &graph->components[ci];
    if (entry->unit < 1U || entry->unit > part->unit_count) {
        return graph_fail(error, "ambiguous_unit_mapping",
            "A unit mapping uses a unit outside the declared unit_count.",
            RECOVERY_FIX);
    }
    unit_seen[entry->unit - 1U] = true;
    int pi = find_component_pin(graph, span->start, span->end,
                                entry->pin_number);
    if (pi < 0) {
        return graph_fail(error, "ambiguous_unit_mapping",
            "A unit mapping references a pin that is not on the component.",
            RECOVERY_FIX);
    }
    if (graph->pins[(size_t)pi].unit != 0U) {
        return graph_fail(error, "ambiguous_unit_mapping",
            "A unit mapping assigns one physical pin twice.", RECOVERY_FIX);
    }
    graph->pins[(size_t)pi].unit = entry->unit;
    return true;
}

static bool check_mapping_coverage(const CpCircuitGraph *graph, unsigned ci,
                                   const PinSpan *span,
                                   const bool *unit_seen, CpError *error)
{
    const CpCircuitComponent *part = &graph->components[ci];
    for (size_t p = span->start; p < span->end; ++p) {
        if (graph->pins[p].unit == 0U) {
            return graph_fail(error, "missing_unit_mapping",
                "A unit mapping does not cover every physical pin.",
                RECOVERY_FIX);
        }
    }
    for (unsigned u = 0U; u < part->unit_count; ++u) {
        if (!unit_seen[u]) {
            return graph_fail(error, "missing_unit_mapping",
                "A unit mapping does not cover every declared unit.",
                RECOVERY_FIX);
        }
    }
    return true;
}

static bool check_mapping_pins(const CpCircuitWorkspace *workspace,
                               CpCircuitGraph *graph, unsigned ci,
                               const PinSpan *span, CpError *error)
{
    const CpCircuitComponent *part = &graph->components[ci];
    bool unit_seen[CP_CIRCUIT_MAX_UNITS] = {false};
    for (size_t i = 0U; i < workspace->unit_pin_count; ++i) {
        const CpCircuitUnitPinRecord *entry = &workspace->unit_pins[i];
        if (!cp_text_is(entry->component_id, part->source_component_id)) {
            continue;
        }
        if (!map_one_entry(graph, entry, ci, span, unit_seen, error)) {
            return false;
        }
    }
    return check_mapping_coverage(graph, ci, span, unit_seen, error);
}

static bool assign_component_units(const CpCircuitWorkspace *workspace,
                                   CpCircuitGraph *graph, unsigned ci,
                                   bool has_mapping, CpError *error)
{
    PinSpan span;
    if (!pin_range(graph, ci, &span)) {
        return graph_fail(error, "missing_port",
            "A component has no connected or open ports.", RECOVERY_FIX);
    }
    if (!has_mapping) {
        if (graph->components[ci].unit_count > 1U) {
            return graph_fail(error, "missing_unit_mapping",
                "A multi-unit component requires an explicit copperline_unit_mapping record.",
                RECOVERY_FIX);
        }
        for (size_t p = span.start; p < span.end; ++p) {
            graph->pins[p].unit = 1U;
        }
        return true;
    }
    return check_mapping_pins(workspace, graph, ci, &span, error);
}

static bool check_mapping_owners(const CpCircuitWorkspace *workspace,
                                 const CpCircuitGraph *graph,
                                 bool *has_map, CpError *error)
{
    for (size_t i = 0U; i < workspace->mapping_count; ++i) {
        int ci = find_graph_component_id(graph, workspace->mapping_ids[i]);
        if (ci < 0) {
            return graph_fail(error, "missing_component",
                "A unit mapping references a missing source_component_id.",
                RECOVERY_FIX);
        }
        if (has_map[(size_t)ci]) {
            return graph_fail(error, "duplicate_identity",
                "More than one unit mapping references the same component.",
                RECOVERY_FIX);
        }
        has_map[(size_t)ci] = true;
    }
    return true;
}

static bool assign_units(const CpCircuitWorkspace *workspace,
                         CpCircuitGraph *graph, CpError *error)
{
    bool has_map[CP_CIRCUIT_MAX_COMPONENTS] = {false};
    if (!check_mapping_owners(workspace, graph, has_map, error)) {
        return false;
    }
    for (size_t ci = 0U; ci < graph->component_count; ++ci) {
        if (!assign_component_units(workspace, graph, (unsigned)ci,
                                    has_map[ci], error)) {
            return false;
        }
    }
    return true;
}

static bool check_pin_texts(const CpCircuitGraph *graph, const PinSpan *span,
                            CpError *error)
{
    for (size_t i = span->start; i < span->end; ++i) {
        if (graph->pins[i].number[0] == '\0') {
            return graph_fail(error, "missing_pin_number",
                "A copperline_pin_numbers record does not name every pin of its component.",
                RECOVERY_FIX);
        }
        if (i > span->start && cp_text_is(graph->pins[i - 1U].number,
                                          graph->pins[i].number)) {
            return graph_fail(error, "ambiguous_port",
                "A component has more than one pin with the same physical number.",
                RECOVERY_FIX);
        }
    }
    return true;
}

static size_t first_pin_text(const CpCircuitGraph *graph, size_t start, // NOLINT(bugprone-easily-swappable-parameters)
                             size_t end)
{
    size_t best = start;
    for (size_t j = start + 1U; j < end; ++j) {
        if (cp_natural_compare(graph->pins[j].number,
                               graph->pins[best].number) < 0) {
            best = j;
        }
    }
    return best;
}

/* Put A2 before A10. Decimal numbers are already in this order. */
static void sort_pin_texts(CpCircuitGraph *graph, const PinSpan *span)
{
    for (size_t i = span->start; i < span->end; ++i) {
        size_t best = first_pin_text(graph, i, span->end);
        if (best != i) {
            CpCircuitPin temp = graph->pins[i];
            graph->pins[i] = graph->pins[best];
            graph->pins[best] = temp;
        }
    }
}

static bool name_component_pins(const CpCircuitWorkspace *workspace,
                                CpCircuitGraph *graph, const char *owner,
                                CpError *error)
{
    PinSpan span;
    int ci = find_graph_component_id(graph, owner);
    if (ci < 0 || !pin_range(graph, (unsigned)ci, &span)) {
        return graph_fail(error, "missing_component",
            "A copperline_pin_numbers record references a missing source_component_id.",
            RECOVERY_FIX);
    }
    for (size_t i = span.start; i < span.end; ++i) {
        graph->pins[i].number[0] = '\0';
    }
    for (size_t i = 0U; i < workspace->pin_text_count; ++i) {
        const CpCircuitPinTextRecord *entry = &workspace->pin_texts[i];
        if (!cp_text_is(entry->component_id, owner)) {
            continue;
        }
        int pi = find_component_pin(graph, span.start, span.end,
                                    entry->pin_number);
        if (pi < 0 || graph->pins[(size_t)pi].number[0] != '\0') {
            return graph_fail(error, "ambiguous_pin_number",
                "A copperline_pin_numbers record names a pin twice or a pin that is not on the component.",
                RECOVERY_FIX);
        }
        copy_field(graph->pins[(size_t)pi].number,
                   sizeof graph->pins[(size_t)pi].number, entry->number);
    }
    graph->components[(size_t)ci].stated_numbers = true;
    sort_pin_texts(graph, &span);
    return check_pin_texts(graph, &span, error);
}

/* The order of the pins changes here, so this follows each step that needs the
 * order of pin_number. */
static bool name_pins(const CpCircuitWorkspace *workspace,
                      CpCircuitGraph *graph, CpError *error)
{
    for (size_t i = 0U; i < workspace->numbered_count; ++i) {
        if (!name_component_pins(workspace, graph, workspace->numbered_ids[i],
                                 error)) {
            return false;
        }
    }
    return true;
}

static bool net_before(const CpCircuitNet *left, const CpCircuitNet *right)
{
    int order = cp_string_compare(left->name, right->name);
    if (order != 0) {
        return (bool)(order < 0);
    }
    return (bool)(cp_string_compare(left->source_net_id,
                                    right->source_net_id) < 0);
}

static size_t best_net_from(const CpCircuitGraph *graph, size_t start)
{
    size_t best = start;
    for (size_t j = start + 1U; j < graph->net_count; ++j) {
        if (net_before(&graph->nets[j], &graph->nets[best])) {
            best = j;
        }
    }
    return best;
}

static void sort_nets(CpCircuitGraph *graph)
{
    for (size_t i = 0U; i < graph->net_count; ++i) {
        size_t best = best_net_from(graph, i);
        if (best != i) {
            CpCircuitNet temp = graph->nets[i];
            graph->nets[i] = graph->nets[best];
            graph->nets[best] = temp;
        }
    }
}

static bool check_distinct_nets(const CpCircuitGraph *graph, CpError *error)
{
    for (size_t i = 1U; i < graph->net_count; ++i) {
        if (cp_text_is(graph->nets[i - 1U].name, graph->nets[i].name)
            || cp_text_is(graph->nets[i - 1U].source_net_id,
                          graph->nets[i].source_net_id)) {
            return graph_fail(error, "duplicate_identity",
                "A source_net_id or net name appears more than once.",
                RECOVERY_FIX);
        }
    }
    return true;
}

static bool resolve_nets(const CpCircuitWorkspace *workspace,
                         CpCircuitGraph *graph, CpError *error)
{
    for (size_t i = 0U; i < workspace->net_count; ++i) {
        CpCircuitNet *net = &graph->nets[graph->net_count];
        copy_field(net->source_net_id, sizeof net->source_net_id,
                   workspace->nets[i].source_net_id);
        copy_field(net->name, sizeof net->name, workspace->nets[i].name);
        net->pin_start = 0U;
        net->pin_count = 0U;
        graph->net_count++;
    }
    sort_nets(graph);
    return check_distinct_nets(graph, error);
}

static bool resolve_traces(const CpCircuitWorkspace *workspace,
                           CpCircuitGraph *graph, CpError *error)
{
    for (size_t i = 0U; i < workspace->trace_count; ++i) {
        const CpCircuitTraceRecord *trace = &workspace->traces[i];
        int pi = find_graph_port(graph, trace->port_id);
        if (pi < 0) {
            return graph_fail(error, "missing_port",
                "A source_trace references a missing source_port_id.",
                RECOVERY_FIX);
        }
        int ni = find_graph_net_id(graph, trace->net_id);
        if (ni < 0) {
            return graph_fail(error, "missing_net",
                "A source_trace references a missing source_net_id.",
                RECOVERY_FIX);
        }
        if (graph->pins[(size_t)pi].net_index != -1) {
            return graph_fail(error, "ambiguous_port",
                "A source_port is connected by more than one source_trace.",
                RECOVERY_FIX);
        }
        graph->pins[(size_t)pi].net_index = ni;
    }
    return true;
}

static void build_net_pins(CpCircuitGraph *graph)
{
    unsigned cursor[CP_CIRCUIT_MAX_NETS] = {0};
    graph->net_pin_count = 0U;
    for (size_t ni = 0U; ni < graph->net_count; ++ni) {
        graph->nets[ni].pin_start = 0U;
        graph->nets[ni].pin_count = 0U;
    }
    for (size_t pi = 0U; pi < graph->pin_count; ++pi) {
        int ni = graph->pins[pi].net_index;
        if (ni >= 0) {
            graph->nets[(size_t)ni].pin_count++;
            graph->net_pin_count++;
        }
    }
    unsigned running = 0U;
    for (size_t ni = 0U; ni < graph->net_count; ++ni) {
        graph->nets[ni].pin_start = running;
        cursor[ni] = running;
        running += graph->nets[ni].pin_count;
    }
    for (size_t pi = 0U; pi < graph->pin_count; ++pi) {
        int ni = graph->pins[pi].net_index;
        if (ni >= 0) {
            graph->net_pins[cursor[(size_t)ni]] = (unsigned)pi;
            cursor[(size_t)ni]++;
        }
    }
}

bool cp_circuit_build_graph(CpCircuitWorkspace *workspace,
                            CpCircuitGraph *graph, CpError *error)
{
    if (workspace == NULL || graph == NULL) {
        return graph_fail(error, "invalid_argument",
            "The graph builder requires workspace and graph storage.",
            RECOVERY_FIX);
    }
    cp_circuit_graph_init(graph);
    cp_error_clear(error);
    if (!resolve_group_paths(workspace, error)
        || !resolve_subcircuits(workspace, error)) {
        cp_circuit_graph_init(graph);
        return false;
    }
    if (!resolve_components(workspace, graph, error)
        || !resolve_pins(workspace, graph, error)
        || !assign_units(workspace, graph, error)
        || !name_pins(workspace, graph, error)
        || !resolve_nets(workspace, graph, error)
        || !resolve_traces(workspace, graph, error)) {
        cp_circuit_graph_init(graph);
        return false;
    }
    build_net_pins(graph);
    return true;
}

int cp_circuit_find_component(const CpCircuitGraph *graph,
                              const char *instance_path,
                              const char *component_id)
{
    if (graph == NULL || instance_path == NULL || component_id == NULL) {
        return -1;
    }
    return find_graph_component_key(graph, instance_path, component_id);
}

int cp_circuit_find_component_id(const CpCircuitGraph *graph,
                                 const char *component_id)
{
    if (graph == NULL || component_id == NULL) {
        return -1;
    }
    return find_graph_component_id(graph, component_id);
}

int cp_circuit_find_pin(const CpCircuitGraph *graph,
                        const char *instance_path,
                        const char *component_id, unsigned pin_number)
{
    if (graph == NULL || instance_path == NULL || component_id == NULL) {
        return -1;
    }
    int ci = find_graph_component_key(graph, instance_path, component_id);
    if (ci < 0) {
        return -1;
    }
    for (size_t i = 0U; i < graph->pin_count; ++i) {
        if (graph->pins[i].component_index == (unsigned)ci
            && graph->pins[i].pin_number == pin_number) {
            return (int)i;
        }
    }
    return -1;
}

int cp_circuit_find_port(const CpCircuitGraph *graph, const char *source_port_id)
{
    if (graph == NULL || source_port_id == NULL) {
        return -1;
    }
    return find_graph_port(graph, source_port_id);
}

int cp_circuit_find_net(const CpCircuitGraph *graph, const char *name)
{
    if (graph == NULL || name == NULL) {
        return -1;
    }
    for (size_t i = 0U; i < graph->net_count; ++i) {
        if (cp_text_is(graph->nets[i].name, name)) {
            return (int)i;
        }
    }
    return -1;
}

int cp_circuit_net_pin(const CpCircuitGraph *graph, size_t net_index, // NOLINT(bugprone-easily-swappable-parameters)
                       size_t position)
{
    if (graph == NULL || net_index >= graph->net_count) {
        return -1;
    }
    const CpCircuitNet *net = &graph->nets[net_index];
    if (position >= (size_t)net->pin_count) {
        return -1;
    }
    size_t index = (size_t)net->pin_start + position;
    if (index >= graph->net_pin_count) {
        return -1;
    }
    return (int)graph->net_pins[index];
}
