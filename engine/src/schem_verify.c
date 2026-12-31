#include "schem_verify.h"
#include "schem_symbol.h"
#include "schem_write.h"
#include "text.h"

/* Compare what the files say with what the input says. */

#define NO_NET 0xFFFFFFFFU

/* What a group of connected nodes is: a net of the design, or the point of one
 * symbol with one or more open pins. */
typedef struct {
    bool used;
    int net;
    size_t symbol;
    size_t instance;
    int64_t x;
    int64_t y;
} Owner;

typedef struct {
    const CpSchematic *design;
    CpReadProject *project;
    CpSchemProof *proof;
    CpSchemError *error;
    size_t instance_of[CP_SCHEM_MAX_SHEETS];
    bool pin_seen[CP_CIRCUIT_MAX_PINS];
    unsigned net_of[CP_CIRCUIT_MAX_NETS];
    Owner owners[CP_READ_MAX_NODES];
    bool mark_used[CP_READ_MAX_POINTS];
    size_t uses;
} Verify;

/* Too large for the stack. One process runs one command. */
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
static Verify verify_state;

static bool differs(const Verify *v, const char *subject, const char *message) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpSchemError *error = v->error;
    if (error->error.status == CP_STATUS_OK) {
        cp_error_set(&error->error, CP_STATUS_INTERNAL, "internal",
            "readback_mismatch", message,
            "Copperline did not publish the files. Report this input as a defect.");
        CpText text;
        cp_text_init(&text, error->subject, sizeof error->subject);
        cp_text_add(&text, subject);
    }
    return false;
}

/* Hierarchy and files */

static bool match_instances(Verify *v)
{
    const CpSchematic *d = v->design;
    const CpReadProject *p = v->project;
    if (p->instance_count != d->instance_count
        || p->file_count != d->sheet_count) {
        return differs(v, d->project, "The number of sheets differs.");
    }
    for (size_t i = 0U; i < d->instance_count; ++i) {
        char path[CP_INSTANCE_CAP];
        size_t at = 0U;
        if (!cp_write_instance_path(d, i, path)) {
            return differs(v, d->instances[i].path, "The path is not valid.");
        }
        while (at < p->instance_count
               && !cp_text_is(p->instances[at].path, path)) {
            at++;
        }
        if (at >= p->instance_count
            || !cp_text_is(p->files[p->instances[at].file].name,
                           d->sheets[d->instances[i].sheet].file)
            || (d->instances[i].parent >= 0
                && !cp_text_is(p->children[p->instances[at].child].name,
                               cp_schem_instance_name(d, &d->instances[i])))) {
            return differs(v, d->instances[i].path,
                           "An instance of a sheet differs.");
        }
        v->instance_of[i] = at;
        v->proof->instances++;
    }
    return true;
}

static bool match_definition(Verify *v, const CpReadSymbol *s,
                             const CpSchemPart *part)
{
    char hash[32];
    const CpReadDefinition *d = &v->project->definitions[s->definition];
    if (!cp_symbol_token_hash(&v->design->definitions[part->embedded.start],
                              part->embedded.length, hash)
        || !cp_text_is(d->id, part->library_id)
        || !cp_text_is(d->hash, hash)) {
        return differs(v, part->library_id,
                       "The embedded definition differs from the library.");
    }
    return true;
}

/* The symbol is this unit of this component in this instance. */
typedef struct {
    const char *path;
    const char *reference;
    unsigned unit;
} Sought;

static size_t count_uses(const CpReadProject *p, const CpReadSymbol *s,
                         const Sought *sought)
{
    size_t count = 0U;
    for (size_t k = 0U; k < s->uses.count; ++k) {
        const CpReadUse *use = &p->uses[s->uses.start + k];
        if (use->unit == sought->unit && s->unit == sought->unit
            && cp_text_is(use->path, sought->path)
            && cp_text_is(use->reference, sought->reference)) {
            count++;
        }
    }
    return count;
}

static size_t find_symbol(const Verify *v, size_t instance, // NOLINT(bugprone-easily-swappable-parameters)
                          const char *reference, unsigned unit, size_t *count)
{
    const CpReadProject *p = v->project;
    const CpReadInstance *place = &p->instances[instance];
    const CpReadRange symbols = p->files[place->file].symbols;
    const Sought sought = {place->path, reference, unit};
    size_t found = 0U;
    *count = 0U;
    for (size_t i = 0U; i < symbols.count; ++i) {
        size_t uses = count_uses(p, &p->symbols[symbols.start + i], &sought);
        found = uses > 0U ? symbols.start + i : found;
        *count += uses;
    }
    return found;
}

/* Pins */

static size_t count_marks(Verify *v, const CpReadSheet *file, int64_t x, // NOLINT(bugprone-easily-swappable-parameters)
                          int64_t y)
{
    size_t count = 0U;
    for (size_t i = 0U; i < file->points.count; ++i) {
        const CpReadPoint *p = &v->project->points[file->points.start + i];
        if (p->kind == CP_POINT_NO_CONNECT && p->x == x && p->y == y) {
            v->mark_used[file->points.start + i] = true;
            count++;
        }
    }
    return count;
}

static int graph_pin(const Verify *v, size_t component, const char *number)
{
    const CpSchematic *d = v->design;
    const CpSchemPart *part = &d->parts[d->components[component].part];
    for (size_t i = 0U; i < part->pad_count; ++i) {
        const CpSchemPad *pad = &d->pads[part->pad_start + i];
        if (cp_text_is(pad->number, number)) {
            return cp_schem_graph_pin(d, component,
                                      d->record_pins[pad->record].number);
        }
    }
    return CP_SCHEM_NONE;
}

/* True when this instance has the label in this group of points. */
static bool label_in_group(const Verify *v, size_t place, const char *name, // NOLINT(bugprone-easily-swappable-parameters)
                           unsigned group)
{
    const CpReadSheet *file =
        &v->project->files[v->project->instances[place].file];
    for (size_t i = 0U; i < file->points.count; ++i) {
        size_t at = file->points.start + i;
        const CpReadPoint *point = &v->project->points[at];
        if (point->kind == CP_POINT_LABEL && cp_text_is(point->name, name)
            && cp_read_point_net(v->project, place, at) == group) {
            return true;
        }
    }
    return false;
}

/* The local net of a design net in this instance, or NULL. */
static const CpSchemLocalNet *local_of(const CpSchematic *d, size_t instance, // NOLINT(bugprone-easily-swappable-parameters)
                                       int net)
{
    const CpSchemSheet *sheet = &d->sheets[d->instances[instance].sheet];
    for (size_t n = 0U; n < sheet->net_count; ++n) {
        const CpSchemLocalNet *local = &d->nets[sheet->net_start + n];
        if ((int)d->instances[instance].net_of[local->net] == net) {
            return local;
        }
    }
    return NULL;
}

/* The label at the net of the pin has the name that the design gives. */
static bool has_label(const Verify *v, size_t component, int net, // NOLINT(bugprone-easily-swappable-parameters)
                      unsigned group)
{
    size_t instance = v->design->components[component].instance;
    const CpSchemLocalNet *local = local_of(v->design, instance, net);
    return (bool)(local != NULL
                  && label_in_group(v, v->instance_of[instance], local->name,
                                    group));
}

/* Each place of a pin counts, because a pin can be in more than one unit. The
 * first place gives the group its owner. */
static bool own_net(Verify *v, unsigned group, const Owner *place)
{
    const CpCircuitNet *net = &v->design->graph.nets[place->net];
    Owner *owner = &v->owners[group];
    if (v->net_of[place->net] == NO_NET) {
        v->net_of[place->net] = group;
        v->proof->nets++;
    }
    if (v->net_of[place->net] != group) {
        return differs(v, net->name, "The files divide a net into parts.");
    }
    if (owner->used && owner->net != place->net) {
        return differs(v, net->name, owner->net < 0
            ? "The files connect an open pin." : "The files join two nets.");
    }
    *owner = *place;
    return true;
}

/* KiCad connects the pins at one point of a symbol. Open pins at one point are
 * one group, and no other pin is in it. */
static bool own_open(Verify *v, unsigned group, const Owner *place,
                     const char *port)
{
    Owner *owner = &v->owners[group];
    if (owner->used
        && (owner->net >= 0 || owner->symbol != place->symbol
            || owner->instance != place->instance || owner->x != place->x
            || owner->y != place->y)) {
        return differs(v, port, "The files connect an open pin.");
    }
    *owner = *place;
    return true;
}

static bool match_pin(Verify *v, size_t component, size_t symbol, size_t index) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpSchematic *d = v->design;
    CpReadProject *p = v->project;
    const CpReadSymbol *s = &p->symbols[symbol];
    const CpReadPin *pin =
        &p->pins[p->definitions[s->definition].pins.start + index];
    size_t place = v->instance_of[d->components[component].instance];
    int graph = graph_pin(v, component, pin->number);
    if (graph < 0) {
        return differs(v, pin->number, "A placed symbol has an unknown pin.");
    }
    unsigned group = cp_read_pin_net(p, place, symbol, index);
    int net = d->graph.pins[graph].net_index;
    const Owner owner = {true, net, symbol, place, s->x + pin->x,
                         s->y - pin->y};
    v->pin_seen[graph] = true;
    if (!(net >= 0 ? own_net(v, group, &owner)
                   : own_open(v, group, &owner,
                              d->graph.pins[graph].source_port_id))) {
        return false;
    }
    size_t marks = count_marks(v, &p->files[p->instances[place].file],
                               owner.x, owner.y);
    if (marks != (d->no_connect[graph] ? 1U : 0U)) {
        return differs(v, d->graph.pins[graph].source_port_id,
                       "The no-connect mark of a pin differs.");
    }
    if (net >= 0 && !has_label(v, component, net, group)) {
        return differs(v, d->graph.nets[net].name,
                       "A pin has no label with the name of its net.");
    }
    return true;
}

/* Components */

static bool same_fields(const Verify *v, size_t component,
                        const CpReadSymbol *s)
{
    const CpSchemComponent *c = &v->design->components[component];
    const CpSchemPart *part = &v->design->parts[c->part];
    const CpKlibUse *use = &v->project->definitions[s->definition].use;
    return (bool)(s->use.exclude_from_sim == use->exclude_from_sim
                  && s->use.in_bom == use->in_bom
                  && s->use.on_board == use->on_board
                  && s->use.in_pos_files == use->in_pos_files
                  && cp_text_is(s->id, part->library_id)
                  && cp_text_is(s->value, c->value)
                  && cp_text_is(s->footprint, part->footprint)
                  && cp_text_is(s->manufacturer, part->manufacturer)
                  && cp_text_is(s->mpn, part->orderable_id)
                  && s->fitted == c->fitted);
}

static bool match_unit(Verify *v, size_t component, unsigned unit)
{
    const CpSchematic *d = v->design;
    const CpSchemComponent *c = &d->components[component];
    size_t count = 0U;
    size_t at = find_symbol(v, v->instance_of[c->instance], c->reference, unit,
                            &count);
    if (count != 1U || !same_fields(v, component, &v->project->symbols[at])) {
        return differs(v, c->reference,
            "A unit, its library, value, footprint, part number, fitted state or use differs.");
    }
    const CpReadSymbol *s = &v->project->symbols[at];
    const CpReadRange pins = v->project->definitions[s->definition].pins;
    if (!match_definition(v, s, &d->parts[c->part])) {
        return false;
    }
    for (size_t i = 0U; i < pins.count; ++i) {
        if (cp_read_pin_used(&v->project->pins[pins.start + i], unit)
            && !match_pin(v, component, at, i)) {
            return false;
        }
    }
    v->uses++;
    v->proof->units++;
    return true;
}

static bool match_component(Verify *v, size_t index)
{
    const CpSchematic *d = v->design;
    const CpSchemPart *part = &d->parts[d->components[index].part];
    for (unsigned u = 1U; u <= part->unit_count; ++u) {
        if (!match_unit(v, index, u)) {
            return false;
        }
    }
    v->proof->components++;
    return true;
}

static bool match_components(Verify *v)
{
    const CpSchematic *d = v->design;
    for (size_t i = 0U; i < d->graph.net_count; ++i) {
        v->net_of[i] = NO_NET;
    }
    for (size_t i = 0U; i < d->graph.component_count; ++i) {
        if (!match_component(v, i)) {
            return false;
        }
    }
    return true;
}

/* Each pin of the design has a place in the files. */
static bool match_pins(Verify *v)
{
    const CpCircuitGraph *g = &v->design->graph;
    for (size_t i = 0U; i < g->pin_count; ++i) {
        if (!v->pin_seen[i]) {
            return differs(v, g->pins[i].source_port_id,
                           "The files do not have this pin.");
        }
        v->proof->pins++;
        if (g->pins[i].net_index < 0) {
            v->proof->open_pins++;
            v->proof->no_connects += v->design->no_connect[i] ? 1U : 0U;
        }
    }
    return true;
}

/* Power flags */

static bool match_flag(Verify *v, size_t instance, size_t local)
{
    const CpSchematic *d = v->design;
    char reference[CP_NAME_CAP];
    CpText text;
    cp_text_init(&text, reference, sizeof reference);
    cp_text_add(&text, "#FLG");
    cp_text_uint(&text, (unsigned long long)cp_write_flag_number(d, instance,
                                                                 local));
    size_t place = v->instance_of[instance];
    size_t count = 0U;
    size_t at = find_symbol(v, place, reference, 1U, &count);
    int net = d->instances[instance].net_of[d->nets[local].net];
    if (count != 1U || net < 0
        || !match_definition(v, &v->project->symbols[at],
                             &d->parts[d->part_count])
        || cp_read_pin_net(v->project, place, at, 0U) != v->net_of[net]) {
        return differs(v, d->nets[local].name,
                       "The power flag of a net differs.");
    }
    v->uses++;
    v->proof->power_flags++;
    return true;
}

static bool match_sheet_flags(Verify *v, size_t instance)
{
    const CpSchematic *d = v->design;
    const CpSchemSheet *sheet = &d->sheets[d->instances[instance].sheet];
    for (size_t n = 0U; n < sheet->net_count; ++n) {
        size_t local = sheet->net_start + n;
        if (d->nets[local].power_flag && !match_flag(v, instance, local)) {
            return false;
        }
    }
    return true;
}

static bool match_flags(Verify *v)
{
    for (size_t i = 0U; i < v->design->instance_count; ++i) {
        if (!match_sheet_flags(v, i)) {
            return false;
        }
    }
    return true;
}

/* Nothing that the design does not have */

static bool definition_used(const CpReadProject *p, const CpReadSheet *file,
                            size_t definition)
{
    for (size_t s = 0U; s < file->symbols.count; ++s) {
        if (p->symbols[file->symbols.start + s].definition == definition) {
            return true;
        }
    }
    return false;
}

static bool match_file_definitions(Verify *v, const CpReadSheet *file)
{
    const CpReadProject *p = v->project;
    for (size_t k = 0U; k < file->definitions.count; ++k) {
        size_t at = file->definitions.start + k;
        if (!definition_used(p, file, at)) {
            return differs(v, p->definitions[at].id,
                           "A sheet has a definition without a symbol.");
        }
        v->proof->definitions++;
    }
    return true;
}

/* A label, a port or a sheet pin is on a net of the design. A label and a port
 * have the name that this sheet gives to the net. */
static bool match_point(Verify *v, size_t instance, size_t index)
{
    const CpReadPoint *point = &v->project->points[index];
    size_t place = v->instance_of[instance];
    if (point->kind == CP_POINT_NO_CONNECT) {
        return v->mark_used[index] ? true
            : differs(v, v->design->instances[instance].path,
                      "A no-connect mark is not at an open pin.");
    }
    const Owner *owner =
        &v->owners[cp_read_point_net(v->project, place, index)];
    if (!owner->used || owner->net < 0 || point->kind == CP_POINT_GLOBAL) {
        return differs(v, point->name,
            "The files have a label or a junction that the design does not have.");
    }
    if (point->kind != CP_POINT_LABEL && point->kind != CP_POINT_PORT) {
        return true;
    }
    const CpSchemLocalNet *local = local_of(v->design, instance, owner->net);
    return (bool)((local != NULL && cp_text_is(local->name, point->name)
                   && (point->kind == CP_POINT_LABEL || local->port))
                  || differs(v, point->name,
                             "A label has a name that the design does not give."));
}

static bool has_sheet_pin(const CpReadProject *p, const CpReadInstance *item,
                          const char *name)
{
    if (item->parent < 0) {
        return false;
    }
    const CpReadRange points =
        p->files[p->instances[item->parent].file].points;
    for (size_t i = 0U; i < points.count; ++i) {
        const CpReadPoint *pin = &p->points[points.start + i];
        if (pin->kind == CP_POINT_SHEET_PIN && pin->child == item->child
            && cp_text_is(pin->name, name)) {
            return true;
        }
    }
    return false;
}

/* A hierarchical label without a pin of its sheet symbol connects nothing. */
static bool match_port(Verify *v, size_t place, const CpReadPoint *port)
{
    return (bool)(has_sheet_pin(v->project, &v->project->instances[place],
                                port->name)
                  || differs(v, port->name,
                        "A hierarchical label has no pin on its sheet symbol."));
}

static bool match_elements(Verify *v, size_t instance)
{
    CpReadProject *p = v->project;
    size_t place = v->instance_of[instance];
    const CpReadSheet *file = &p->files[p->instances[place].file];
    for (size_t i = 0U; i < file->points.count; ++i) {
        size_t at = file->points.start + i;
        if (!match_point(v, instance, at)
            || (p->points[at].kind == CP_POINT_PORT
                && !match_port(v, place, &p->points[at]))) {
            return false;
        }
    }
    for (size_t i = 0U; i < file->wires.count; ++i) {
        const Owner *owner = &v->owners[cp_read_wire_net(p, place,
            file->wires.start + i)];
        if (!owner->used || owner->net < 0) {
            return differs(v, v->design->instances[instance].path,
                           "A wire is not on a net of the design.");
        }
    }
    return true;
}

static bool match_drawn(Verify *v)
{
    for (size_t i = 0U; i < v->design->instance_count; ++i) {
        if (!match_elements(v, i)) {
            return false;
        }
    }
    return true;
}

static bool match_totals(Verify *v)
{
    const CpReadProject *p = v->project;
    if (p->use_count != v->uses) {
        return differs(v, v->design->project,
                       "The files have a symbol that the design does not have.");
    }
    for (size_t i = 0U; i < p->file_count; ++i) {
        if (!match_file_definitions(v, &p->files[i])) {
            return false;
        }
    }
    return true;
}

static void sift_uuid(CpReadProject *p, size_t index, size_t gap) // NOLINT(bugprone-easily-swappable-parameters)
{
    char item[CP_UUID_CAP];
    (void)cp_copy(item, sizeof item, p->uuids[index]);
    size_t k = index;
    while (k >= gap && cp_string_compare(p->uuids[k - gap], item) > 0) {
        (void)cp_copy(p->uuids[k], CP_UUID_CAP, p->uuids[k - gap]);
        k -= gap;
    }
    (void)cp_copy(p->uuids[k], CP_UUID_CAP, item);
}

static void sort_uuids(CpReadProject *p)
{
    for (size_t gap = p->uuid_count / 2U; gap > 0U; gap /= 2U) {
        for (size_t i = gap; i < p->uuid_count; ++i) {
            sift_uuid(p, i, gap);
        }
    }
}

static bool match_identifiers(Verify *v)
{
    CpReadProject *p = v->project;
    sort_uuids(p);
    for (size_t i = 1U; i < p->uuid_count; ++i) {
        if (cp_text_is(p->uuids[i - 1U], p->uuids[i])) {
            return differs(v, p->uuids[i],
                           "Two elements have the same identifier.");
        }
    }
    v->proof->identifiers = p->uuid_count;
    return true;
}

bool cp_schem_verify(const CpSchematic *design, CpReadProject *project,
                     CpSchemProof *proof, CpSchemError *error)
{
    if (design == NULL || project == NULL || proof == NULL || error == NULL) {
        return false;
    }
    Verify *v = &verify_state;
    cp_zero_bytes(v, sizeof *v);
    cp_zero_bytes(proof, sizeof *proof);
    v->design = design;
    v->project = project;
    v->proof = proof;
    v->error = error;
    return (bool)(match_instances(v) && match_components(v) && match_pins(v)
                  && match_flags(v) && match_drawn(v) && match_totals(v)
                  && match_identifiers(v));
}
