#include "schem_overview.h"
#include "schem_layout.h"
#include "text.h"

/* The blocks of an overview and the direction of each connection. */

typedef struct {
    CpOverview *o;
    const CpSchematic *design;
    const CpSchemSheet *sheet;
    CpSchemError *error;
} Collect;

bool cp_overview_wanted(const CpSchematic *design, size_t sheet)
{
    for (size_t i = 0U; i < design->instance_count; ++i) {
        if (design->instances[i].parent
            == (int)design->sheets[sheet].first) {
            return true;
        }
    }
    return false;
}

CpPinType cp_overview_pin_type(const CpSchematic *design, size_t pin)
{
    const CpCircuitPin *p = &design->graph.pins[pin];
    const CpSchemPart *part =
        &design->parts[design->components[p->component_index].part];
    for (size_t i = 0U; i < part->record_pin_count; ++i) {
        const CpSchemRecordPin *r =
            &design->record_pins[part->record_pin_start + i];
        if (cp_text_is(r->number, p->number)) {
            return r->type;
        }
    }
    return CP_PIN_TYPE_NONE;
}

static bool drives(CpPinType type)
{
    return (bool)(type == CP_PIN_OUTPUT || type == CP_PIN_POWER_OUT
                  || type == CP_PIN_TRI_STATE
                  || type == CP_PIN_OPEN_COLLECTOR
                  || type == CP_PIN_OPEN_EMITTER);
}

static bool receives(CpPinType type)
{
    return (bool)(type == CP_PIN_INPUT || type == CP_PIN_POWER_IN);
}

static CpOverviewRank type_rank(CpPinType type)
{
    if (drives(type)) {
        return CP_RANK_DRIVER;
    }
    return receives(type) ? CP_RANK_INPUT : CP_RANK_PASSIVE;
}

static CpOverviewRank higher(CpOverviewRank a, CpOverviewRank b)
{
    if (a > b) {
        return a;
    }
    return b;
}

/* The rank of an end that has the pins of two ends. The ranks from CP_RANK_INPUT
 * to CP_RANK_MIXED have an input. */
static CpOverviewRank joined(CpOverviewRank a, CpOverviewRank b)
{
    CpOverviewRank high = higher(a, b);
    if (high == CP_RANK_PASSIVE && a != b && a != CP_RANK_NONE
        && b != CP_RANK_NONE) {
        return CP_RANK_MIXED;
    }
    return high;
}

static size_t net_pin(const CpSchematic *d, size_t net, unsigned at) // NOLINT(bugprone-easily-swappable-parameters)
{
    return (size_t)d->graph.net_pins[d->graph.nets[net].pin_start + at];
}

static bool flag_in(const CpSchematic *d, const CpSchemInstance *use,
                    size_t net)
{
    const CpSchemSheet *sheet = &d->sheets[use->sheet];
    for (size_t i = 0U; i < sheet->net_count; ++i) {
        const CpSchemLocalNet *local = &d->nets[sheet->net_start + i];
        if (local->power_flag && (int)use->net_of[local->net] == (int)net) {
            return true;
        }
    }
    return false;
}

/* True if a sheet shows a power flag on the net. */
static bool flagged(const CpSchematic *d, size_t net)
{
    bool found = false;
    for (size_t i = 0U; i < d->instance_count && !found; ++i) {
        found = flag_in(d, &d->instances[i], net);
    }
    return found;
}

bool cp_overview_power_net(const CpSchematic *design, size_t net)
{
    for (unsigned i = 0U; i < design->graph.nets[net].pin_count; ++i) {
        CpPinType type = cp_overview_pin_type(design,
                                              net_pin(design, net, i));
        if (type == CP_PIN_POWER_IN || type == CP_PIN_POWER_OUT) {
            return true;
        }
    }
    return flagged(design, net);
}

bool cp_overview_inside(const CpSchematic *design, size_t component, // NOLINT(bugprone-easily-swappable-parameters)
                        size_t instance)
{
    int step = (int)design->components[component].instance;
    for (size_t i = 0U; i <= (size_t)CP_CIRCUIT_MAX_HIERARCHY && step >= 0;
         ++i) {
        if (step == (int)instance) {
            return true;
        }
        step = design->instances[step].parent;
    }
    return false;
}

/* The number of connected pins, or 0 for a part with passive pins only. */
static size_t connected_pins(const CpSchematic *d, size_t component)
{
    size_t count = 0U;
    bool active = false;
    for (size_t i = 0U; i < d->graph.pin_count; ++i) {
        if ((size_t)d->graph.pins[i].component_index != component
            || d->graph.pins[i].net_index < 0) {
            continue;
        }
        count++;
        active = (bool)(active
                        || cp_overview_pin_type(d, i) != CP_PIN_PASSIVE);
    }
    return active ? count : 0U;
}

int cp_overview_controller(const CpSchematic *design, bool *stated)
{
    *stated = (bool)(design->overview.controller >= 0);
    if (*stated) {
        return design->overview.controller;
    }
    int best = CP_SCHEM_NONE;
    size_t most = 0U;
    for (size_t i = 0U; i < design->graph.component_count; ++i) {
        size_t count = connected_pins(design, i);
        if (count > most
            || (count == most && count > 0U
                && cp_natural_compare(design->components[i].reference,
                       design->components[best].reference) < 0)) {
            best = (int)i;
            most = count;
        }
    }
    return best;
}

/* Blocks */

static bool full(const Collect *c)
{
    return cp_schem_limit(c->error, c->sheet->file);
}

static CpOverviewBlock *add_block(const Collect *c, CpOverviewBlockKind kind)
{
    CpOverview *o = c->o;
    if (o->block_count >= (size_t)CP_OVERVIEW_MAX_BLOCKS) {
        (void)full(c);
        return NULL;
    }
    CpOverviewBlock *block = &o->blocks[o->block_count];
    cp_zero_bytes(block, sizeof *block);
    block->kind = kind;
    block->pin_start = o->pin_count;
    o->block_count++;
    return block;
}

/* Add the pin to the block with the last number and to its net. */
static CpOverviewPin *add_pin(const Collect *c, size_t net)
{
    CpOverview *o = c->o;
    if (o->pin_count >= (size_t)CP_OVERVIEW_MAX_PINS) {
        (void)full(c);
        return NULL;
    }
    CpOverviewPin *pin = &o->pins[o->pin_count];
    cp_zero_bytes(pin, sizeof *pin);
    pin->block = o->block_count - 1U;
    pin->net = net;
    pin->name = net;
    pin->next = CP_SCHEM_NONE;
    CpOverviewNet *item = &o->nets[net - c->sheet->net_start];
    int *link = &item->first;
    for (size_t i = 0U; i < item->pin_count; ++i) {
        link = &o->pins[*link].next;
    }
    *link = (int)o->pin_count;
    item->pin_count++;
    o->pin_count++;
    o->blocks[pin->block].pin_count++;
    return pin;
}

/* What the pins of the parts say about the net, inside an instance or outside of
 * it. */
static CpOverviewRank read_net(const Collect *c, size_t net, // NOLINT(bugprone-easily-swappable-parameters)
                               size_t instance, bool inside)
{
    const CpSchematic *d = c->design;
    CpOverviewRank rank = CP_RANK_NONE;
    for (unsigned i = 0U; i < d->graph.nets[net].pin_count; ++i) {
        size_t at = net_pin(d, net, i);
        size_t component = (size_t)d->graph.pins[at].component_index;
        if (cp_overview_inside(d, component, instance) == inside) {
            rank = joined(rank, type_rank(cp_overview_pin_type(d, at)));
        }
    }
    return rank;
}

/* A reused overview has one drawing, so the pins outside of each instance are
 * one end. An instance can have no pin there. */
static CpOverviewRank read_outside(const Collect *c, size_t local)
{
    const CpSchematic *d = c->design;
    CpOverviewRank rank = CP_RANK_NONE;
    for (size_t i = 0U; i < d->instance_count; ++i) {
        const CpSchemInstance *use = &d->instances[i];
        int net = use->net_of[d->nets[local].net];
        if (use->sheet == c->o->sheet && net >= 0) {
            rank = joined(rank, read_net(c, (size_t)net, i, false));
        }
    }
    return rank;
}

static bool take_sheet(const Collect *c, size_t instance)
{
    CpOverviewBlock *block = add_block(c, CP_BLOCK_SHEET);
    if (block == NULL) {
        return false;
    }
    block->instance = instance;
    block->stated = c->design->overview.blocks[instance].order;
    for (size_t i = 0U; i < (size_t)CP_CIRCUIT_MAX_NETS; ++i) {
        size_t port = 0U;
        int net = cp_layout_sheet_pin(c->design, instance, i, &port);
        if (net < 0) {
            return true;
        }
        CpOverviewPin *pin = add_pin(c, (size_t)net);
        if (pin == NULL) {
            return false;
        }
        pin->index = i;
        pin->name = port;
        pin->rank = read_net(c, c->design->nets[net].net, instance, true);
    }
    return true;
}

/* The next child sheet after last in the natural order of the names. */
static int next_child(const Collect *c, int last)
{
    const CpSchematic *d = c->design;
    int best = CP_SCHEM_NONE;
    for (size_t i = 0U; i < d->instance_count; ++i) {
        const char *name = d->instances[i].path;
        if (d->instances[i].parent != (int)c->sheet->first
            || (last >= 0
                && cp_natural_compare(name, d->instances[last].path) <= 0)) {
            continue;
        }
        if (best < 0
            || cp_natural_compare(name, d->instances[best].path) < 0) {
            best = (int)i;
        }
    }
    return best;
}

static bool take_sheets(const Collect *c)
{
    int last = CP_SCHEM_NONE;
    for (size_t i = 0U; i < c->design->instance_count; ++i) {
        last = next_child(c, last);
        if (last < 0) {
            return true;
        }
        if (!take_sheet(c, (size_t)last)) {
            return false;
        }
    }
    return true;
}

/* The next pin of a part on the overview from this place in the list of the
 * graph net, or the count of the net. */
static unsigned next_part_pin(const Collect *c, size_t net, unsigned start) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpSchematic *d = c->design;
    unsigned i = start;
    while (i < d->graph.nets[net].pin_count
           && d->components[d->graph.pins[net_pin(d, net, i)].component_index]
                      .instance != c->sheet->first) {
        i++;
    }
    return i;
}

/* The highest rank of a pin of the parts on the overview. */
static CpOverviewRank part_rank(const Collect *c, size_t graph)
{
    unsigned count = c->design->graph.nets[graph].pin_count;
    CpOverviewRank rank = CP_RANK_NONE;
    for (unsigned i = next_part_pin(c, graph, 0U); i < count;
         i = next_part_pin(c, graph, i + 1U)) {
        rank = higher(rank, type_rank(cp_overview_pin_type(c->design,
                                net_pin(c->design, graph, i))));
    }
    return rank;
}

/* Power in one instance of a reused overview is power in its drawing. */
static bool power_net(const Collect *c, size_t local)
{
    const CpSchematic *d = c->design;
    bool power = false;
    for (size_t i = 0U; i < d->instance_count && !power; ++i) {
        int net = d->instances[i].net_of[d->nets[local].net];
        power = (bool)(d->instances[i].sheet == c->o->sheet && net >= 0
                       && cp_overview_power_net(d, (size_t)net));
    }
    return power;
}

/* A passive part on a supply is not a source of power. */
static bool has_sources(CpOverviewRank rank, bool power)
{
    return (bool)(rank == CP_RANK_DRIVER || (rank > CP_RANK_INPUT && !power));
}

/* A port leaves the overview if its source is inside and not outside. The rule
 * for a source is that of resolve_net. */
static bool leaves(const Collect *c, size_t net)
{
    const CpSchematic *d = c->design;
    size_t graph = d->nets[net].net;
    CpOverviewRank rank = part_rank(c, graph);
    for (size_t i = 0U; i < d->instance_count; ++i) {
        if (d->instances[i].parent == (int)c->sheet->first
            && d->instances[i].pins_inside[graph] > 0U) {
            rank = higher(rank, read_net(c, graph, i, true));
        }
    }
    return (bool)(rank > read_outside(c, net)
                  && has_sources(rank, power_net(c, net)));
}

/* The ports of the overview at one side. There is no block without a port. */
static bool take_ports(const Collect *c, CpOverviewBlockKind kind)
{
    const CpSchematic *d = c->design;
    bool out = (bool)(kind == CP_BLOCK_PORTS_OUT);
    bool started = false;
    for (size_t i = 0U; i < c->sheet->net_count; ++i) {
        size_t net = c->sheet->net_start + i;
        if (!d->nets[net].port || leaves(c, net) != out) {
            continue;
        }
        if (!started && add_block(c, kind) == NULL) {
            return false;
        }
        started = true;
        CpOverviewPin *pin = add_pin(c, net);
        if (pin == NULL) {
            return false;
        }
        pin->rank = read_outside(c, net);
    }
    return true;
}

/* Nets */

/* If all ends are equal, the direction is not known. */
bool cp_overview_part_source(const CpSchematic *design,
                             const CpOverviewNet *net, size_t pin)
{
    return (bool)(has_sources(net->rank, net->power)
                  && type_rank(cp_overview_pin_type(design, pin))
                         == net->rank);
}

/* The number of sources. This also counts the pins of the parts. */
static size_t part_sources(const Collect *c, CpOverviewNet *net,
                           size_t graph)
{
    unsigned count = c->design->graph.nets[graph].pin_count;
    size_t sources = 0U;
    for (unsigned i = next_part_pin(c, graph, 0U); i < count;
         i = next_part_pin(c, graph, i + 1U)) {
        net->part_pins++;
        sources += cp_overview_part_source(c->design, net,
                       net_pin(c->design, graph, i)) ? 1U : 0U;
    }
    return sources;
}

static void resolve_net(const Collect *c, CpOverviewNet *net, size_t graph)
{
    CpOverview *o = c->o;
    net->rank = part_rank(c, graph);
    int at = net->first;
    for (size_t i = 0U; i < net->pin_count; ++i) {
        net->rank = higher(net->rank, o->pins[at].rank);
        at = o->pins[at].next;
    }
    size_t sources = part_sources(c, net, graph);
    at = net->first;
    for (size_t i = 0U; i < net->pin_count; ++i) {
        CpOverviewPin *pin = &o->pins[at];
        pin->source = (bool)(has_sources(net->rank, net->power)
                             && pin->rank == net->rank);
        sources += pin->source ? 1U : 0U;
        at = pin->next;
    }
    net->known = (bool)(sources > 0U
                        && sources < net->pin_count + net->part_pins);
}

static void resolve_nets(const Collect *c)
{
    for (size_t i = 0U; i < c->sheet->net_count; ++i) {
        size_t local = c->sheet->net_start + i;
        c->o->nets[i].power = power_net(c, local);
        resolve_net(c, &c->o->nets[i], c->design->nets[local].net);
    }
}

bool cp_overview_build(const CpSchematic *design, size_t sheet,
                       CpOverview *overview, CpSchemError *error)
{
    if (design == NULL || overview == NULL || error == NULL
        || sheet >= design->sheet_count) {
        return false;
    }
    cp_zero_bytes(overview, sizeof *overview);
    overview->design = design;
    overview->sheet = sheet;
    const Collect c = {overview, design, &design->sheets[sheet], error};
    if (c.sheet->net_count > (size_t)CP_CIRCUIT_MAX_NETS) {
        return full(&c);
    }
    for (size_t i = 0U; i < c.sheet->net_count; ++i) {
        overview->nets[i].first = CP_SCHEM_NONE;
    }
    if (!take_ports(&c, CP_BLOCK_PORTS_IN) || !take_sheets(&c)
        || !take_ports(&c, CP_BLOCK_PORTS_OUT)) {
        return false;
    }
    resolve_nets(&c);
    cp_overview_select_order(overview);
    return true;
}
