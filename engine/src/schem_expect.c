#include "schem_expect.h"
#include "schem_write.h"
#include "status.h"
#include "text.h"

typedef struct {
    const CpSchematic *d;
    CpSnapshot *s;
} Expect;

static bool add_sheets(const Expect *x)
{
    const CpSchematic *d = x->d;
    for (size_t i = 0U; i < d->instance_count; ++i) {
        const CpSchemInstance *instance = &d->instances[i];
        char path[CP_INSTANCE_CAP];
        CpSnapSheet *sheet = cp_snap_add_sheet(x->s);
        if (sheet == NULL || !cp_write_instance_path(d, i, path)) {
            return false;
        }
        sheet->path = cp_snap_store(x->s, path);
        sheet->name = cp_snap_store(x->s, instance->parent < 0 ? d->project
            : cp_schem_instance_name(d, instance));
        sheet->file = cp_snap_store(x->s, d->sheets[instance->sheet].file);
    }
    return true;
}

/* The placed symbols belong to the first instance of the sheet file. */
static bool add_units(const Expect *x, size_t component)
{
    const CpSchematic *d = x->d;
    const CpSchemComponent *item = &d->components[component];
    const size_t first = d->sheets[item->sheet].first;
    char path[CP_INSTANCE_CAP];
    const int source = first == item->instance ? (int)component
        : cp_schem_counterpart(d, d->instances[first].path,
              d->graph.components[component].display_reference);
    if (source < 0 || !cp_write_instance_path(d, item->instance, path)) {
        return false;
    }
    for (unsigned u = 1U; u <= d->parts[item->part].unit_count; ++u) {
        char uuid[CP_UUID_CAP];
        CpSnapUnit *unit = cp_snap_add_unit(x->s);
        if (unit == NULL
            || !cp_write_unit_uuid(d, (size_t)source, u, uuid)) {
            return false;
        }
        unit->path = cp_snap_store_path(x->s, path, uuid);
        unit->number = u;
    }
    return true;
}

static bool add_field(const Expect *x, const char *name, const char *value) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpSnapField *field = cp_snap_add_field(x->s);
    if (field == NULL) {
        return false;
    }
    field->name = cp_snap_store(x->s, name);
    field->value = cp_snap_store(x->s, value);
    return true;
}

static bool add_components(const Expect *x)
{
    const CpSchematic *d = x->d;
    for (size_t i = 0U; i < d->graph.component_count; ++i) {
        const CpSchemComponent *item = &d->components[i];
        const CpSchemPart *part = &d->parts[item->part];
        CpSnapComponent *out = cp_snap_add_component(x->s);
        if (out == NULL) {
            return false;
        }
        out->reference = cp_snap_store(x->s, item->reference);
        out->value = cp_snap_store(x->s, item->value);
        out->footprint = cp_snap_store(x->s, part->footprint);
        out->library = cp_snap_store(x->s, part->library_id);
        out->fitted = item->fitted;
        out->in_bom = part->use.in_bom;
        out->on_board = part->use.on_board;
        if (!add_units(x, i)
            || !add_field(x, "Manufacturer", part->manufacturer)
            || !add_field(x, "MPN", part->orderable_id)) {
            return false;
        }
    }
    return true;
}

/* Nets */

static size_t depth_of(const CpSchematic *d, size_t instance)
{
    size_t depth = 0U;
    int at = d->instances[instance].parent;
    while (at >= 0 && depth < d->instance_count) {
        depth++;
        at = d->instances[at].parent;
    }
    return depth;
}

/* The local net of this graph net in one instance, or NONE. */
static int local_net(const CpSchematic *d, const CpSchemInstance *instance,
                     size_t net)
{
    const CpSchemSheet *sheet = &d->sheets[instance->sheet];
    for (size_t i = 0U; i < sheet->net_count; ++i) {
        const size_t first = d->nets[sheet->net_start + i].net;
        if (instance->net_of[first] == (short)net) {
            return (int)(sheet->net_start + i);
        }
    }
    return CP_SCHEM_NONE;
}

/* KiCad names a net after the label on the highest sheet, with the names of
 * the sheets before it. */
static CpSnapText store_net_name(const Expect *x, size_t instance, // NOLINT(bugprone-easily-swappable-parameters)
                                 int local)
{
    const CpSchematic *d = x->d;
    size_t chain[CP_SCHEM_MAX_SHEETS];
    size_t count = 0U;
    char name[CP_INSTANCE_CAP * 2];
    CpText text;
    int at = (int)instance;
    while (at >= 0 && d->instances[at].parent >= 0
           && count < (size_t)CP_SCHEM_MAX_SHEETS) {
        chain[count] = (size_t)at;
        count++;
        at = d->instances[at].parent;
    }
    cp_text_init(&text, name, sizeof name);
    cp_text_char(&text, '/');
    while (count > 0U) {
        count--;
        cp_text_add(&text, cp_schem_instance_name(d,
                                                  &d->instances[chain[count]]));
        cp_text_char(&text, '/');
    }
    cp_text_add(&text, d->nets[local].name);
    return text.failed ? 0U : cp_snap_store(x->s, name);
}

static CpSnapText net_name(const Expect *x, size_t net)
{
    const CpSchematic *d = x->d;
    size_t best = d->instance_count;
    int local = CP_SCHEM_NONE;
    for (size_t i = 0U; i < d->instance_count; ++i) {
        const int found = local_net(d, &d->instances[i], net);
        if (found >= 0 && (best == d->instance_count
                           || depth_of(d, i) < depth_of(d, best))) {
            best = i;
            local = found;
        }
    }
    return local < 0 ? cp_snap_store(x->s, d->graph.nets[net].name)
                     : store_net_name(x, best, local);
}

static bool add_nets(const Expect *x)
{
    for (size_t n = 0U; n < x->d->graph.net_count; ++n) {
        CpSnapNet *net = cp_snap_add_net(x->s);
        if (net == NULL) {
            return false;
        }
        net->name = net_name(x, n);
    }
    return true;
}

/* The connection point of a pin in the symbol of its part, or NULL. */
static const CpSchemSymbolPin *symbol_pin(const CpSchematic *d,
                                          const CpCircuitPin *pin)
{
    const CpSchemPart *part = &d->parts[d->components[pin->component_index]
                                            .part];
    for (size_t i = 0U; i < part->symbol_pin_count; ++i) {
        const CpSchemSymbolPin *item =
            &d->symbol_pins[part->symbol_pin_start + i];
        if (cp_text_is(item->number, pin->number)) {
            return item;
        }
    }
    return NULL;
}

/* One graphic pin can have the numbers of more than one pad. Separate pins at
 * one point are also one net, but not if the type is no_connect. */
static bool same_point(const CpSchemSymbolPin *left,
                       const CpSchemSymbolPin *right)
{
    if (left == NULL || right == NULL) {
        return false;
    }
    if (left->identity_start == right->identity_start) {
        return true;
    }
    return (bool)(left->type != CP_PIN_NO_CONNECT
                  && right->type != CP_PIN_NO_CONNECT
                  && left->unit == right->unit && left->x == right->x
                  && left->y == right->y);
}

/* A pin without a trace is on a net without a real name. It is alone there,
 * but the symbol connects the pins that it has at the same point. */
static bool open_net(const Expect *x, size_t pin, size_t *net)
{
    const CpCircuitGraph *graph = &x->d->graph;
    const CpSchemSymbolPin *point = symbol_pin(x->d, &graph->pins[pin]);
    for (size_t i = 0U; i < pin; ++i) {
        const CpCircuitPin *other = &graph->pins[i];
        if (other->net_index < 0
            && other->component_index == graph->pins[pin].component_index
            && same_point(point, symbol_pin(x->d, other))) {
            *net = x->s->pins[i].net;
            return true;
        }
    }
    CpSnapNet *item = cp_snap_add_net(x->s);
    if (item == NULL) {
        return false;
    }
    item->name = cp_snap_store(x->s, "unconnected-(no trace)");
    *net = x->s->net_count - 1U;
    return true;
}

static bool add_pins(const Expect *x)
{
    const CpSchematic *d = x->d;
    for (size_t i = 0U; i < d->graph.pin_count; ++i) {
        const CpCircuitPin *source = &d->graph.pins[i];
        size_t net = source->net_index < 0 ? 0U : (size_t)source->net_index;
        const CpSchemSymbolPin *point = symbol_pin(d, source);
        CpSnapPin *pin = cp_snap_add_pin(x->s);
        if (pin == NULL
            || (source->net_index < 0 && !open_net(x, i, &net))) {
            return false;
        }
        pin->component = source->component_index;
        pin->net = net;
        pin->number = cp_snap_store(x->s, source->number);
        pin->type = cp_snap_store(x->s, point == NULL
            ? "" : cp_pin_type_name(point->type));
        pin->no_connect = (bool)(d->no_connect[i]
            || (point != NULL && point->type == CP_PIN_NO_CONNECT));
        x->s->nets[net].pins++;
    }
    return true;
}

/* A new project of KiCad 10 does not use these rules. The file of the
 * expectation shows them, so a review sees them. */
static const char *const default_ignored[] = {"footprint_filter",
    "four_way_junction", "simulation_model_issue", "single_global_label"};

enum { DEFAULT_IGNORED = sizeof default_ignored / sizeof default_ignored[0] };

bool cp_schem_default_ignored(const char *rule)
{
    bool found = false;
    for (size_t i = 0U; i < (size_t)DEFAULT_IGNORED; ++i) {
        found = (bool)(found || cp_text_is(rule, default_ignored[i]));
    }
    return found;
}

static bool add_ignored(CpSnapshot *s)
{
    for (size_t i = 0U; i < (size_t)DEFAULT_IGNORED; ++i) {
        if (!cp_snap_add_ignored(s, default_ignored[i])) {
            return false;
        }
    }
    return true;
}

bool cp_schem_expect(const CpSchematic *design, CpSnapshot *snapshot)
{
    if (design == NULL || snapshot == NULL) {
        return false;
    }
    const Expect x = {design, snapshot};
    cp_snap_reset(snapshot);
    return (bool)(add_sheets(&x) && add_components(&x) && add_nets(&x)
                  && add_pins(&x) && add_ignored(snapshot) && !snapshot->overflow);
}
