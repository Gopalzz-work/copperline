#include "schem.h"
#include "schem_values.h"
#include "text.h"
#include "uuid.h"

enum { MAX_REWRITES = 64, MAX_DEPTH = CP_CIRCUIT_MAX_HIERARCHY };

typedef struct {
    CpSchematic *design;
    const CpSchemPlan *plan;
    CpSchemError *error;
} Build;

static size_t length_of(const char *text)
{
    size_t length = 0U;
    while (text[length] != '\0') {
        length++;
    }
    return length;
}

static void put(char *out, size_t cap, const char *text)
{
    CpText writer;
    cp_text_init(&writer, out, cap);
    cp_text_add(&writer, text);
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
bool cp_schem_refuse(CpSchemError *error, const char *reason,
                     const char *subject, const char *message)
{
    if (error->error.status == CP_STATUS_OK) {
        cp_error_set(&error->error, CP_STATUS_INPUT, "invalid_input", reason,
            message,
            "Correct the plan or the design and run the command again. See docs/schematic-generation.md.");
        put(error->subject, sizeof error->subject, subject);
    }
    return false;
}

bool cp_schem_limit(CpSchemError *error, const char *subject)
{
    return cp_schem_refuse(error, "limit_exceeded", subject,
        "The design exceeds a documented budget.");
}

/* A subject such as "/LEFT c_r1" or "/LEFT c_r1 pin 2". */
static bool refuse_component(const Build *b, size_t index, const char *reason, // NOLINT(bugprone-easily-swappable-parameters)
                             const char *message)
{
    const CpCircuitComponent *c = &b->design->graph.components[index];
    char subject[CP_SCHEM_SUBJECT_CAP];
    CpText text;
    cp_text_init(&text, subject, sizeof subject);
    cp_text_add(&text, c->instance_path);
    cp_text_char(&text, ' ');
    cp_text_add(&text, c->source_component_id);
    return cp_schem_refuse(b->error, reason, subject, message);
}

static bool refuse_pin(const Build *b, size_t pin, const char *reason, // NOLINT(bugprone-easily-swappable-parameters)
                       const char *message)
{
    const CpCircuitPin *p = &b->design->graph.pins[pin];
    const CpCircuitComponent *c =
        &b->design->graph.components[p->component_index];
    char subject[CP_SCHEM_SUBJECT_CAP];
    CpText text;
    cp_text_init(&text, subject, sizeof subject);
    cp_text_add(&text, c->instance_path);
    cp_text_char(&text, ' ');
    cp_text_add(&text, c->source_component_id);
    cp_text_add(&text, " pin ");
    cp_text_add(&text, p->number);
    return cp_schem_refuse(b->error, reason, subject, message);
}

bool cp_schem_uuid(const CpSchematic *design, const char *kind, // NOLINT(bugprone-easily-swappable-parameters)
                   const char *const *identity, size_t count,
                   char out[CP_UUID_CAP])
{
    const char *parts[8] = {"copperline.schematic.v1", design->project, kind};
    if (count > sizeof parts / sizeof parts[0] - 3U) {
        return false;
    }
    for (size_t i = 0U; i < count; ++i) {
        parts[3U + i] = identity[i];
    }
    return cp_uuid_v5(parts, count + 3U, out);
}

int cp_schem_graph_pin(const CpSchematic *design, size_t component, // NOLINT(bugprone-easily-swappable-parameters)
                       const char *number)
{
    for (size_t i = 0U; i < design->graph.pin_count; ++i) {
        if ((size_t)design->graph.pins[i].component_index == component
            && cp_text_is(design->graph.pins[i].number, number)) {
            return (int)i;
        }
    }
    return CP_SCHEM_NONE;
}

/* Components */

static bool pins_agree(const Build *b, size_t index, const CpSchemPart *part)
{
    const CpSchematic *d = b->design;
    size_t found = 0U;
    for (size_t i = 0U; i < d->graph.pin_count; ++i) {
        const CpCircuitPin *pin = &d->graph.pins[i];
        if ((size_t)pin->component_index != index) {
            continue;
        }
        bool known = false;
        for (size_t k = 0U; k < part->record_pin_count && !known; ++k) {
            known = cp_text_is(
                d->record_pins[part->record_pin_start + k].number, pin->number);
        }
        if (!known) {
            return refuse_pin(b, i, "unknown_pin",
                "The part record does not have this pin of the circuit. For a number such as A1, add a copperline_pin_numbers record to the circuit.");
        }
        found++;
    }
    if (found != part->record_pin_count) {
        return refuse_component(b, index, "missing_pin",
            "The circuit does not have each pin of the part record. State each physical pin, also an open pin.");
    }
    return true;
}

/* Pins with the same unit in the circuit must have the same unit in the record,
 * and the other way round. A pin with record unit 0 is common to all units. */
static bool units_agree(const Build *b, size_t index, const CpSchemPart *part)
{
    const CpSchematic *d = b->design;
    unsigned circuit_of[CP_PART_MAX_UNIT + 1] = {0U};
    unsigned record_of[CP_CIRCUIT_MAX_UNITS + 1] = {0U};
    for (size_t k = 0U; k < part->record_pin_count; ++k) {
        const CpSchemRecordPin *pin = &d->record_pins[part->record_pin_start + k];
        int graph = cp_schem_graph_pin(d, index, pin->number);
        if (graph < 0 || pin->unit == 0U) {
            continue;
        }
        unsigned unit = d->graph.pins[graph].unit;
        if ((circuit_of[pin->unit] != 0U && circuit_of[pin->unit] != unit)
            || (record_of[unit] != 0U && record_of[unit] != pin->unit)) {
            return refuse_pin(b, (size_t)graph, "unit_mapping_conflict",
                "The units of the circuit do not agree with the units of the part record. Add or correct the copperline_unit_mapping record.");
        }
        circuit_of[pin->unit] = unit;
        record_of[unit] = pin->unit;
    }
    return true;
}

static bool take_component(const Build *b, size_t index)
{
    CpSchematic *d = b->design;
    const char *id = d->graph.components[index].source_component_id;
    size_t at = cp_schem_plan_component(b->plan, id);
    if (at >= b->plan->component_count) {
        return refuse_component(b, index, "missing_component",
            "The plan does not assign a part to this component of the circuit.");
    }
    const CpPlanComponent *planned = &b->plan->components[at];
    CpSchemComponent *c = &d->components[index];
    c->part = cp_schem_plan_part(b->plan, planned->part);
    if (c->part >= d->part_count) {
        return refuse_component(b, index, "unknown_part",
            "The plan assigns a part that it does not define.");
    }
    const CpSchemPart *part = &d->parts[c->part];
    c->fitted = planned->fitted;
    put(c->reference, sizeof c->reference, planned->reference);
    return (bool)(pins_agree(b, index, part) && units_agree(b, index, part)
                  && cp_schem_take_values(d, b->plan, index, b->error));
}

static bool take_components(const Build *b)
{
    const CpSchematic *d = b->design;
    for (size_t i = 0U; i < d->graph.component_count; ++i) {
        if (!take_component(b, i)) {
            return false;
        }
    }
    for (size_t i = 0U; i < b->plan->component_count; ++i) {
        const char *id = b->plan->components[i].component;
        if (cp_circuit_find_component_id(&d->graph, id) < 0) {
            return cp_schem_refuse(b->error, "unknown_component", id,
                "The circuit does not have this component of the plan.");
        }
    }
    for (size_t i = 0U; i < d->part_count; ++i) {
        bool used = false;
        for (size_t k = 0U; k < d->graph.component_count && !used; ++k) {
            used = (bool)(d->components[k].part == i);
        }
        if (!used) {
            return cp_schem_refuse(b->error, "unused_part", d->parts[i].id,
                "No component uses this part of the plan.");
        }
    }
    return true;
}

static bool record_no_connect(const CpSchematic *d, const CpCircuitPin *pin)
{
    const CpSchemPart *part =
        &d->parts[d->components[pin->component_index].part];
    for (size_t k = 0U; k < part->record_pin_count; ++k) {
        const CpSchemRecordPin *r =
            &d->record_pins[part->record_pin_start + k];
        if (cp_text_is(r->number, pin->number) && r->no_connect) {
            return true;
        }
    }
    return false;
}

/* An open pin gets a no-connect mark only if the plan or the part record states
 * that it is not used. All other open pins stay visible as open. */
static bool take_no_connects(const Build *b)
{
    CpSchematic *d = b->design;
    for (size_t i = 0U; i < b->plan->no_connect_count; ++i) {
        const char *id = b->plan->no_connects[i];
        int pin = cp_circuit_find_port(&d->graph, id);
        if (pin < 0) {
            return cp_schem_refuse(b->error, "unknown_port", id,
                "The circuit does not have this port of no_connects.");
        }
        if (d->no_connect[pin]) {
            return refuse_pin(b, (size_t)pin, "duplicate_no_connect",
                "The plan states this pin more than once in no_connects.");
        }
        d->no_connect[pin] = true;
    }
    for (size_t i = 0U; i < d->graph.pin_count; ++i) {
        const CpCircuitPin *pin = &d->graph.pins[i];
        if (record_no_connect(d, pin)) {
            d->no_connect[i] = true;
        }
        if (d->no_connect[i] && pin->net_index >= 0) {
            return refuse_pin(b, i, "no_connect_conflict",
                "A pin that must stay open is connected to a net.");
        }
    }
    return true;
}

static bool stated_flag(const CpSchemPlan *plan, size_t count,
                        const char *name)
{
    for (size_t i = 0U; i < count; ++i) {
        if (cp_text_is(plan->power_flags[i], name)) {
            return true;
        }
    }
    return false;
}

static bool check_nets(const Build *b)
{
    const CpCircuitGraph *g = &b->design->graph;
    for (size_t i = 0U; i < g->net_count; ++i) {
        if (cp_schem_net_problem(g->nets[i].name) != NULL) {
            return cp_schem_refuse(b->error, "unsupported_net_name",
                g->nets[i].name,
                "KiCad reads this net name as a bus, a variable or an escape token, so the name could join or split nets.");
        }
        if (g->nets[i].pin_count == 0U) {
            return cp_schem_refuse(b->error, "net_without_pins",
                g->nets[i].name,
                "The net has no pins. Remove it or connect it.");
        }
    }
    for (size_t i = 0U; i < b->plan->power_flag_count; ++i) {
        const char *name = b->plan->power_flags[i];
        if (cp_circuit_find_net(g, name) < 0) {
            return cp_schem_refuse(b->error, "unknown_net", name,
                "The circuit does not have this net of power_flags.");
        }
        if (stated_flag(b->plan, i, name)) {
            return cp_schem_refuse(b->error, "duplicate_power_flag", name,
                "The plan states this net more than once in power_flags.");
        }
    }
    return true;
}

/* Instances */

static int find_instance(const CpSchematic *d, const char *path)
{
    for (size_t i = 0U; i < d->instance_count; ++i) {
        if (cp_text_is(d->instances[i].path, path)) {
            return (int)i;
        }
    }
    return CP_SCHEM_NONE;
}

/* Keep the instances in byte order, so that a parent is before its children. */
static bool add_instance(const Build *b, const char *path)
{
    CpSchematic *d = b->design;
    if (find_instance(d, path) >= 0) {
        return true;
    }
    if (d->instance_count >= (size_t)CP_SCHEM_MAX_SHEETS) {
        return cp_schem_limit(b->error, path);
    }
    size_t at = d->instance_count;
    while (at > 0U && cp_string_compare(d->instances[at - 1U].path, path) > 0) {
        d->instances[at] = d->instances[at - 1U];
        at--;
    }
    cp_zero_bytes(&d->instances[at], sizeof d->instances[at]);
    put(d->instances[at].path, sizeof d->instances[at].path, path);
    d->instance_count++;
    return true;
}

static bool add_path(const Build *b, const char *path)
{
    char prefix[CP_CIRCUIT_INSTANCE_CAP] = {0};
    if (cp_text_is(path, "/")) {
        return true;
    }
    for (size_t i = 0U; path[i] != '\0'; ++i) {
        prefix[i] = path[i];
        if (i > 0U && (path[i + 1U] == '/' || path[i + 1U] == '\0')
            && !add_instance(b, prefix)) {
            return false;
        }
    }
    return true;
}

static void parent_path(const char *path, char out[CP_CIRCUIT_INSTANCE_CAP])
{
    put(out, CP_CIRCUIT_INSTANCE_CAP, path);
    size_t last = 0U;
    for (size_t i = 0U; out[i] != '\0'; ++i) {
        last = out[i] == '/' ? i : last;
    }
    out[last == 0U ? 1U : last] = '\0';
}

static bool make_instances(const Build *b)
{
    CpSchematic *d = b->design;
    d->instance_count = 0U;
    if (!add_instance(b, "/")) {
        return false;
    }
    for (size_t i = 0U; i < d->graph.component_count; ++i) {
        const char *path = d->graph.components[i].instance_path;
        if (cp_schem_text_problem(path) != NULL) {
            return cp_schem_refuse(b->error, "unsupported_text", path,
                "KiCad reads a part of this group name as a variable or an escape token.");
        }
        if (!add_path(b, path)) {
            return false;
        }
    }
    for (size_t i = 0U; i < d->instance_count; ++i) {
        char parent[CP_CIRCUIT_INSTANCE_CAP];
        parent_path(d->instances[i].path, parent);
        d->instances[i].parent = i == 0U ? CP_SCHEM_NONE
                                         : find_instance(d, parent);
    }
    for (size_t i = 0U; i < d->graph.component_count; ++i) {
        d->components[i].instance = (size_t)find_instance(d,
            d->graph.components[i].instance_path);
    }
    return true;
}

const char *cp_schem_instance_name(const CpSchematic *design,
                                   const CpSchemInstance *instance)
{
    if (instance->parent < 0) {
        return design->project;
    }
    size_t last = 0U;
    for (size_t i = 0U; instance->path[i] != '\0'; ++i) {
        last = instance->path[i] == '/' ? i : last;
    }
    return &instance->path[last + 1U];
}

/* Sheets */

/* True when path is the root path or below it. rest gets the place after the
 * root path. */
static bool below(const char *path, const char *root, size_t *rest) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t i = 0U;
    while (root[i] != '\0' && path[i] == root[i]) {
        i++;
    }
    *rest = i;
    return (bool)(root[i] == '\0' && (path[i] == '\0' || path[i] == '/'
                                      || (i == 1U && root[0] == '/')));
}

static const char *first_of(const CpSchemPlan *plan, const CpPlanSheet *sheet)
{
    const char *first = plan->instances[sheet->instance_start];
    for (size_t i = 1U; i < sheet->instance_count; ++i) {
        const char *path = plan->instances[sheet->instance_start + i];
        first = cp_string_compare(path, first) < 0 ? path : first;
    }
    return first;
}

/* Replace one instance of a reused sheet by the first instance. */
static bool rewrite_sheet(const CpSchemPlan *plan, const CpPlanSheet *sheet,
                          char path[CP_CIRCUIT_INSTANCE_CAP], bool *failed)
{
    const char *first = first_of(plan, sheet);
    for (size_t i = 0U; i < sheet->instance_count; ++i) {
        const char *item = plan->instances[sheet->instance_start + i];
        size_t rest = 0U;
        if (cp_text_is(item, first) || !below(path, item, &rest)) {
            continue;
        }
        char next[CP_CIRCUIT_INSTANCE_CAP];
        CpText text;
        cp_text_init(&text, next, sizeof next);
        cp_text_add(&text, first);
        cp_text_add(&text, &path[rest]);
        put(path, CP_CIRCUIT_INSTANCE_CAP, next);
        *failed = text.failed;
        return true;
    }
    return false;
}

static bool rewrite_once(const CpSchemPlan *plan,
                         char path[CP_CIRCUIT_INSTANCE_CAP], bool *failed)
{
    for (size_t s = 0U; s < plan->sheet_count; ++s) {
        if (rewrite_sheet(plan, &plan->sheets[s], path, failed)) {
            return true;
        }
    }
    return false;
}

static bool canonical(const Build *b, const char *path,
                      char out[CP_CIRCUIT_INSTANCE_CAP])
{
    put(out, CP_CIRCUIT_INSTANCE_CAP, path);
    bool failed = false;
    for (size_t step = 0U; step < (size_t)MAX_REWRITES; ++step) {
        if (!rewrite_once(b->plan, out, &failed)) {
            return true;
        }
        if (failed) {
            break;
        }
    }
    return cp_schem_limit(b->error, path);
}

/* True when the instance is below another instance of the same sheet. */
static bool inside_itself(const CpSchemPlan *plan, const CpPlanSheet *sheet,
                          size_t index)
{
    const char *item = plan->instances[sheet->instance_start + index];
    for (size_t k = 0U; k < sheet->instance_count; ++k) {
        size_t rest = 0U;
        if (k != index
            && below(item, plan->instances[sheet->instance_start + k],
                     &rest)) {
            return true;
        }
    }
    return false;
}

static bool check_recursion(const Build *b, const CpPlanSheet *sheet)
{
    for (size_t i = 0U; i < sheet->instance_count; ++i) {
        if (inside_itself(b->plan, sheet, i)) {
            return cp_schem_refuse(b->error, "recursive_sheet",
                b->plan->instances[sheet->instance_start + i],
                "A sheet cannot be an instance of itself.");
        }
    }
    return true;
}

static bool check_plan_instances(const Build *b)
{
    const CpSchemPlan *plan = b->plan;
    for (size_t i = 0U; i < plan->instance_count; ++i) {
        if (find_instance(b->design, plan->instances[i]) < 0) {
            return cp_schem_refuse(b->error, "unknown_instance",
                plan->instances[i],
                "The circuit does not have a group with components at this path.");
        }
    }
    for (size_t s = 0U; s < plan->sheet_count; ++s) {
        if (!check_recursion(b, &plan->sheets[s])) {
            return false;
        }
    }
    return true;
}

static bool add_sheet(const Build *b, size_t instance)
{
    CpSchematic *d = b->design;
    CpSchemSheet *sheet = &d->sheets[d->sheet_count];
    cp_zero_bytes(sheet, sizeof *sheet);
    sheet->first = instance;
    sheet->plan = CP_SCHEM_NONE;
    d->sheet_count++;
    return true;
}

static bool make_sheets(const Build *b)
{
    CpSchematic *d = b->design;
    d->sheet_count = 0U;
    for (size_t i = 0U; i < d->instance_count; ++i) {
        char path[CP_CIRCUIT_INSTANCE_CAP];
        if (!canonical(b, d->instances[i].path, path)) {
            return false;
        }
        int first = find_instance(d, path);
        if (first < 0 || (size_t)first > i) {
            return cp_schem_refuse(b->error, "sheet_instances_differ",
                d->instances[i].path,
                "The first instance of this reused sheet does not have this group.");
        }
        if ((size_t)first == i) {
            d->instances[i].sheet = d->sheet_count;
            (void)add_sheet(b, i);
        } else {
            d->instances[i].sheet = d->instances[first].sheet;
        }
        d->sheets[d->instances[i].sheet].instance_count++;
    }
    for (size_t i = 0U; i < d->graph.component_count; ++i) {
        d->components[i].sheet =
            d->instances[d->components[i].instance].sheet;
    }
    return true;
}

static bool name_file(const Build *b, CpSchemSheet *sheet)
{
    CpSchematic *d = b->design;
    char stem[CP_STEM_CAP];
    const CpSchemInstance *first = &d->instances[sheet->first];
    put(sheet->title, sizeof sheet->title, cp_schem_instance_name(d, first));
    if (first->parent < 0) {
        put(stem, sizeof stem, d->project);
    } else if (sheet->plan >= 0) {
        const CpPlanSheet *planned = &b->plan->sheets[sheet->plan];
        put(stem, sizeof stem, planned->file);
        if (planned->title[0] != '\0') {
            put(sheet->title, sizeof sheet->title, planned->title);
        }
    } else if (!cp_schem_sheet_stem(first->path, stem)) {
        return cp_schem_refuse(b->error, "sheet_name_limit", first->path,
            "The group path is too long for a file name. State a file for this instance in sheets.");
    }
    CpText file;
    cp_text_init(&file, sheet->file, sizeof sheet->file);
    cp_text_add(&file, stem);
    cp_text_add(&file, ".kicad_sch");
    return true;
}

static bool free_file(const Build *b, size_t index)
{
    const CpSchematic *d = b->design;
    for (size_t k = 0U; k < index; ++k) {
        if (cp_schem_same_name(d->sheets[k].file, d->sheets[index].file)) {
            return cp_schem_refuse(b->error, "sheet_name_conflict",
                d->instances[d->sheets[index].first].path,
                "Two sheets have the same file name on a file system that ignores case. State a file for one of them in sheets.");
        }
    }
    return true;
}

static bool name_sheets(const Build *b)
{
    CpSchematic *d = b->design;
    for (size_t s = 0U; s < b->plan->sheet_count; ++s) {
        int at = find_instance(d,
            b->plan->instances[b->plan->sheets[s].instance_start]);
        CpSchemSheet *sheet = &d->sheets[d->instances[at].sheet];
        if (sheet->plan >= 0) {
            return cp_schem_refuse(b->error, "duplicate_sheet",
                b->plan->sheets[s].file,
                "Two entries of sheets describe the same sheet.");
        }
        sheet->plan = (int)s;
    }
    for (size_t i = 0U; i < d->sheet_count; ++i) {
        if (!name_file(b, &d->sheets[i]) || !free_file(b, i)) {
            return false;
        }
    }
    return true;
}

/* Reused sheets */

/* The component at the same place in another instance: the same path below the
 * instance and the same name. */
int cp_schem_counterpart(const CpSchematic *d, const char *path, // NOLINT(bugprone-easily-swappable-parameters)
                         const char *name)
{
    int found = CP_SCHEM_NONE;
    for (size_t i = 0U; i < d->graph.component_count; ++i) {
        const CpCircuitComponent *c = &d->graph.components[i];
        if (!cp_text_is(c->instance_path, path)
            || !cp_text_is(c->display_reference, name)) {
            continue;
        }
        if (found >= 0) {
            return CP_SCHEM_NONE;
        }
        found = (int)i;
    }
    return found;
}

typedef struct {
    size_t left;
    size_t right;
} Pair;

/* Both components must be equal, and their nets must correspond one to one. */
static bool same_component(const Build *b, const Pair *instances,
                           const Pair *pair)
{
    CpSchematic *d = b->design;
    const CpSchemComponent *left = &d->components[pair->left];
    const CpSchemComponent *right = &d->components[pair->right];
    if (left->part != right->part || left->fitted != right->fitted
        || !cp_text_is(left->value, right->value)
        || d->graph.components[pair->left].unit_count
            != d->graph.components[pair->right].unit_count) {
        return refuse_component(b, pair->right, "sheet_instances_differ",
            "The part, the value, the fitted state or the units differ from the first instance of this sheet.");
    }
    short *net_of = d->instances[instances->right].net_of;
    for (size_t i = 0U; i < d->graph.pin_count; ++i) {
        const CpCircuitPin *p = &d->graph.pins[i];
        if ((size_t)p->component_index != pair->left) {
            continue;
        }
        int other = cp_schem_graph_pin(d, pair->right, p->number);
        const CpCircuitPin *q = other < 0 ? NULL : &d->graph.pins[other];
        if (q == NULL || p->unit != q->unit
            || d->no_connect[i] != d->no_connect[other]
            || (p->net_index < 0) != (q->net_index < 0)) {
            return refuse_pin(b, other < 0 ? i : (size_t)other,
                "sheet_instances_differ",
                "The pin does not have the same unit and connection state as in the first instance of this sheet.");
        }
        if (p->net_index < 0) {
            continue;
        }
        if (net_of[p->net_index] < 0) {
            net_of[p->net_index] = (short)q->net_index;
        }
        if (net_of[p->net_index] != (short)q->net_index) {
            return refuse_pin(b, (size_t)other, "sheet_instances_differ",
                "The pin connects other pins than in the first instance of this sheet. Use separate sheets or correct the circuit.");
        }
    }
    return true;
}

static bool one_to_one(const Build *b, size_t instance)
{
    const CpSchematic *d = b->design;
    const short *net_of = d->instances[instance].net_of;
    bool seen[CP_CIRCUIT_MAX_NETS] = {false};
    for (size_t i = 0U; i < d->graph.net_count; ++i) {
        if (net_of[i] < 0) {
            continue;
        }
        if (seen[net_of[i]]) {
            char subject[CP_SCHEM_SUBJECT_CAP];
            CpText text;
            cp_text_init(&text, subject, sizeof subject);
            cp_text_add(&text, d->instances[instance].path);
            cp_text_char(&text, ' ');
            cp_text_add(&text, d->graph.nets[net_of[i]].name);
            return cp_schem_refuse(b->error, "sheet_instances_differ", subject,
                "One net of this instance is two nets in the first instance of this sheet.");
        }
        seen[net_of[i]] = true;
    }
    return true;
}

static size_t count_below(const CpSchematic *d, const char *path)
{
    size_t count = 0U;
    for (size_t i = 0U; i < d->graph.component_count; ++i) {
        size_t rest = 0U;
        count += below(d->graph.components[i].instance_path, path, &rest)
            ? 1U : 0U;
    }
    return count;
}

/* Compare the complete content below both instances. */
static bool compare_instances(const Build *b, const Pair *instances)
{
    const CpSchematic *d = b->design;
    const char *first = d->instances[instances->left].path;
    const char *other = d->instances[instances->right].path;
    for (size_t i = 0U; i < d->graph.component_count; ++i) {
        const CpCircuitComponent *c = &d->graph.components[i];
        size_t rest = 0U;
        if (!below(c->instance_path, first, &rest)) {
            continue;
        }
        char path[CP_CIRCUIT_INSTANCE_CAP];
        CpText text;
        cp_text_init(&text, path, sizeof path);
        cp_text_add(&text, other);
        cp_text_add(&text, &c->instance_path[rest]);
        int match = cp_schem_counterpart(d, path, c->display_reference);
        if (text.failed || match < 0
            || cp_schem_counterpart(d, c->instance_path, c->display_reference) < 0) {
            return refuse_component(b, i, "sheet_instances_differ",
                "Another instance of this sheet does not have exactly one component with this name at this place.");
        }
        const Pair pair = {i, (size_t)match};
        if (!same_component(b, instances, &pair)) {
            return false;
        }
    }
    if (count_below(d, first) != count_below(d, other)) {
        return cp_schem_refuse(b->error, "sheet_instances_differ", other,
            "This instance has more components than the first instance of the sheet.");
    }
    return one_to_one(b, instances->right);
}

static bool match_instances(const Build *b)
{
    CpSchematic *d = b->design;
    for (size_t i = 0U; i < d->instance_count; ++i) {
        size_t first = d->sheets[d->instances[i].sheet].first;
        for (size_t n = 0U; n < (size_t)CP_CIRCUIT_MAX_NETS; ++n) {
            d->instances[i].net_of[n] = (short)(first == i ? (int)n
                                                          : CP_SCHEM_NONE);
        }
        const Pair pair = {first, i};
        if (first != i && !compare_instances(b, &pair)) {
            return false;
        }
    }
    return true;
}

/* Nets of the sheets */

static void count_inside(CpSchematic *d)
{
    for (size_t p = 0U; p < d->graph.pin_count; ++p) {
        int net = d->graph.pins[p].net_index;
        int at = (int)d->components[d->graph.pins[p].component_index].instance;
        for (size_t depth = 0U; net >= 0 && at >= 0
                                && depth <= (size_t)MAX_DEPTH; ++depth) {
            d->instances[at].pins_inside[net]++;
            at = d->instances[at].parent;
        }
    }
}

/* True when an instance of this sheet has the net of the first instance also
 * outside. */
static bool is_port(const CpSchematic *d, size_t sheet, size_t net) // NOLINT(bugprone-easily-swappable-parameters)
{
    for (size_t i = 0U; i < d->instance_count; ++i) {
        const CpSchemInstance *instance = &d->instances[i];
        int own = instance->net_of[net];
        if (instance->sheet == sheet && own >= 0
            && (unsigned)instance->pins_inside[own] > 0U
            && (unsigned)instance->pins_inside[own]
                < d->graph.nets[own].pin_count) {
            return true;
        }
    }
    return false;
}

static bool has_direct_pin(const CpSchematic *d, size_t instance, size_t net) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpCircuitNet *n = &d->graph.nets[net];
    for (unsigned i = 0U; i < n->pin_count; ++i) {
        const CpCircuitPin *pin =
            &d->graph.pins[d->graph.net_pins[n->pin_start + i]];
        if (d->components[pin->component_index].instance == instance) {
            return true;
        }
    }
    return false;
}

static bool child_port(const CpSchematic *d, const CpSchemInstance *child,
                       size_t net)
{
    for (size_t n = 0U; n < d->graph.net_count; ++n) {
        if ((int)child->net_of[n] == (int)net && is_port(d, child->sheet, n)) {
            return true;
        }
    }
    return false;
}

/* True when a child sheet of this instance has a port for the net. */
static bool child_uses(const CpSchematic *d, size_t instance, size_t net) // NOLINT(bugprone-easily-swappable-parameters)
{
    for (size_t i = instance + 1U; i < d->instance_count; ++i) {
        const CpSchemInstance *child = &d->instances[i];
        if (child->parent == (int)instance && child_port(d, child, net)) {
            return true;
        }
    }
    return false;
}

static bool same_net_everywhere(const CpSchematic *d, size_t sheet, size_t net) // NOLINT(bugprone-easily-swappable-parameters)
{
    for (size_t i = 0U; i < d->instance_count; ++i) {
        if (d->instances[i].sheet == sheet
            && (int)d->instances[i].net_of[net] != (int)net) {
            return false;
        }
    }
    return true;
}

/* The first pin of the net below the first instance gives the name, for example
 * R1_2 or INNER_R1_2. */
static void name_from_pin(const CpSchematic *d, const char *path, size_t net, // NOLINT(bugprone-easily-swappable-parameters)
                          CpText *out)
{
    const CpCircuitNet *n = &d->graph.nets[net];
    for (unsigned i = 0U; i < n->pin_count; ++i) {
        const CpCircuitPin *pin =
            &d->graph.pins[d->graph.net_pins[n->pin_start + i]];
        const CpCircuitComponent *c = &d->graph.components[pin->component_index];
        size_t rest = 0U;
        if (!below(c->instance_path, path, &rest)) {
            continue;
        }
        for (size_t k = c->instance_path[rest] == '/' ? rest + 1U : rest;
             c->instance_path[k] != '\0'; ++k) {
            bool divider = (bool)(c->instance_path[k] == '/');
            cp_text_char(out, (char)(divider ? '_' : c->instance_path[k]));
        }
        if (c->instance_path[rest] != '\0') {
            cp_text_char(out, '_');
        }
        cp_text_add(out, c->display_reference);
        cp_text_char(out, '_');
        cp_text_add(out, pin->number);
        return;
    }
}

/* A label of the plan names the net of one component pin of the sheet. */
static bool stated_label(const Build *b, const CpSchemSheet *sheet,
                         const CpSchemLocalNet *net, const char **out)
{
    const CpSchematic *d = b->design;
    *out = NULL;
    if (sheet->plan < 0) {
        return true;
    }
    const CpPlanSheet *planned = &b->plan->sheets[sheet->plan];
    for (size_t i = 0U; i < planned->label_count; ++i) {
        const CpPlanLabel *label = &b->plan->labels[planned->label_start + i];
        int component = cp_schem_counterpart(d, d->instances[sheet->first].path,
                                    label->component);
        int pin = component < 0 ? CP_SCHEM_NONE
            : cp_schem_graph_pin(d, (size_t)component, label->pin);
        if (pin < 0 || d->graph.pins[pin].net_index < 0) {
            return cp_schem_refuse(b->error, "unknown_label", label->name,
                "The label does not name a connected pin of exactly one component in this sheet.");
        }
        if ((size_t)d->graph.pins[pin].net_index != net->net) {
            continue;
        }
        if (*out != NULL) {
            return cp_schem_refuse(b->error, "duplicate_label", label->name,
                "Two labels of the plan name the same net of this sheet.");
        }
        *out = label->name;
    }
    return true;
}

static bool name_net(const Build *b, size_t sheet, CpSchemLocalNet *net)
{
    const CpSchematic *d = b->design;
    const CpSchemSheet *s = &d->sheets[sheet];
    const char *stated = NULL;
    if (!stated_label(b, s, net, &stated)) {
        return false;
    }
    CpText name;
    cp_text_init(&name, net->name, sizeof net->name);
    if (stated != NULL) {
        cp_text_add(&name, stated);
    } else if (same_net_everywhere(d, sheet, net->net)) {
        cp_text_add(&name, d->graph.nets[net->net].name);
    } else {
        name_from_pin(d, d->instances[s->first].path, net->net, &name);
    }
    if (name.failed || cp_schem_net_problem(net->name) != NULL) {
        return cp_schem_refuse(b->error, "unsupported_label", net->name,
            "The sheet needs a shorter or simpler name for this net. State it in labels.");
    }
    for (const CpSchemLocalNet *other = &d->nets[s->net_start]; other != net;
         ++other) {
        if (cp_text_is(other->name, net->name)) {
            return cp_schem_refuse(b->error, "ambiguous_label", net->name,
                "Two nets of one sheet get the same name. State a name for one of them in labels.");
        }
    }
    return true;
}

static bool add_net(const Build *b, size_t index, size_t net) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpSchematic *d = b->design;
    CpSchemSheet *sheet = &d->sheets[index];
    if ((unsigned)d->instances[sheet->first].pins_inside[net] == 0U
        || (!has_direct_pin(d, sheet->first, net)
            && !child_uses(d, sheet->first, net))) {
        return true;
    }
    if (d->net_count >= (size_t)CP_SCHEM_MAX_LOCAL_NETS) {
        return cp_schem_limit(b->error, sheet->file);
    }
    CpSchemLocalNet *item = &d->nets[d->net_count];
    cp_zero_bytes(item, sizeof *item);
    item->net = net;
    item->port = is_port(d, index, net);
    if (!name_net(b, index, item)) {
        return false;
    }
    d->net_count++;
    sheet->net_count++;
    return true;
}

static bool make_sheet_nets(const Build *b, size_t index)
{
    CpSchematic *d = b->design;
    CpSchemSheet *sheet = &d->sheets[index];
    sheet->net_start = d->net_count;
    sheet->net_count = 0U;
    for (size_t n = 0U; n < d->graph.net_count; ++n) {
        if (!add_net(b, index, n)) {
            return false;
        }
    }
    return true;
}

static bool make_nets(const Build *b)
{
    CpSchematic *d = b->design;
    d->net_count = 0U;
    for (size_t s = 0U; s < d->sheet_count; ++s) {
        if (!make_sheet_nets(b, s)) {
            return false;
        }
    }
    return true;
}

int cp_schem_local_net(const CpSchematic *design, const CpSchemSheet *sheet,
                       size_t net)
{
    for (size_t i = 0U; i < sheet->net_count; ++i) {
        if (design->nets[sheet->net_start + i].net == net) {
            return (int)(sheet->net_start + i);
        }
    }
    return CP_SCHEM_NONE;
}

/* A flag in a reused sheet is a flag in each instance of the sheet. */
static bool check_flag(const Build *b, const CpSchemInstance *instance,
                       size_t net)
{
    const CpSchematic *d = b->design;
    for (size_t i = 0U; i < d->instance_count; ++i) {
        const CpSchemInstance *other = &d->instances[i];
        if (other->sheet != instance->sheet || other->net_of[net] < 0) {
            continue;
        }
        const char *name = d->graph.nets[other->net_of[net]].name;
        if (!stated_flag(b->plan, b->plan->power_flag_count, name)) {
            return cp_schem_refuse(b->error, "power_flag_conflict", name,
                "A reused sheet shows the power flag of each instance. State all these nets in power_flags or none.");
        }
    }
    return true;
}

/* The deepest instance that has each pin of the net shows the flag. */
static bool place_flag(const Build *b, size_t net)
{
    CpSchematic *d = b->design;
    size_t top = 0U;
    for (size_t i = 0U; i < d->instance_count; ++i) {
        if ((unsigned)d->instances[i].pins_inside[net]
            == d->graph.nets[net].pin_count) {
            top = i;
        }
    }
    const CpSchemInstance *instance = &d->instances[top];
    for (size_t n = 0U; n < d->graph.net_count; ++n) {
        if ((int)instance->net_of[n] != (int)net) {
            continue;
        }
        if (!check_flag(b, instance, n)) {
            return false;
        }
        int local = cp_schem_local_net(d, &d->sheets[instance->sheet], n);
        if (local >= 0) {
            d->nets[local].power_flag = true;
            return true;
        }
    }
    return cp_schem_refuse(b->error, "power_flag_conflict",
        d->graph.nets[net].name, "No sheet can show the power flag.");
}

static bool place_flags(const Build *b)
{
    for (size_t i = 0U; i < b->plan->power_flag_count; ++i) {
        int net = cp_circuit_find_net(&b->design->graph,
                                      b->plan->power_flags[i]);
        if (net < 0 || !place_flag(b, (size_t)net)) {
            return false;
        }
    }
    return true;
}

/* References */

/* Split R12 into the length of R and the number 12. */
static bool split_reference(const char *text, size_t *prefix, unsigned *number)
{
    size_t length = length_of(text);
    size_t at = length;
    while (at > 0U && text[at - 1U] >= '0' && text[at - 1U] <= '9') {
        at--;
    }
    if (at == 0U || at == length || length - at > 5U || text[at] == '0') {
        return false;
    }
    for (size_t i = 0U; i < at; ++i) {
        char c = text[i];
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_')) {
            return false;
        }
    }
    unsigned value = 0U;
    for (size_t i = at; i < length; ++i) {
        value = value * 10U + (unsigned)(text[i] - '0');
    }
    *prefix = at;
    *number = value;
    return true;
}

static size_t count_name(const CpCircuitGraph *g, const char *name)
{
    size_t count = 0U;
    for (size_t i = 0U; i < g->component_count; ++i) {
        count += cp_schem_same_name(g->components[i].display_reference, name)
            ? 1U : 0U;
    }
    return count;
}

/* A name that occurs one time stays. A repeated name gets the page number of
 * its sheet: R1 on page 2 becomes R201. */
static bool derive_reference(const Build *b, size_t index)
{
    CpSchematic *d = b->design;
    CpSchemComponent *c = &d->components[index];
    const char *name = d->graph.components[index].display_reference;
    size_t prefix = 0U;
    unsigned number = 0U;
    if (!split_reference(name, &prefix, &number)) {
        return refuse_component(b, index, "invalid_reference",
            "KiCad needs a reference with letters and a number. State a reference for this component in the plan.");
    }
    if (count_name(&d->graph, name) == 1U) {
        put(c->reference, sizeof c->reference, name);
        return true;
    }
    unsigned page = (unsigned)c->instance + 1U;
    CpText text;
    cp_text_init(&text, c->reference, sizeof c->reference);
    for (size_t i = 0U; i < prefix; ++i) {
        cp_text_char(&text, name[i]);
    }
    unsigned long long scale = number < 100U ? 100ULL : 100000ULL;
    cp_text_uint(&text, (unsigned long long)page * scale + number);
    return text.failed ? cp_schem_limit(b->error, name) : true;
}

static bool free_reference(const Build *b, size_t index)
{
    const CpSchematic *d = b->design;
    for (size_t k = 0U; k < index; ++k) {
        if (cp_schem_same_name(d->components[k].reference,
                               d->components[index].reference)) {
            return refuse_component(b, index, "duplicate_reference",
                "Two components get the same reference. State a reference for one of them in the plan.");
        }
    }
    return true;
}

static bool make_references(const Build *b)
{
    CpSchematic *d = b->design;
    for (size_t i = 0U; i < d->graph.component_count; ++i) {
        if (d->components[i].reference[0] == '\0'
            && !derive_reference(b, i)) {
            return false;
        }
    }
    for (size_t i = 0U; i < d->graph.component_count; ++i) {
        if (!free_reference(b, i)) {
            return false;
        }
    }
    return true;
}

/* The path of an instance in the file is the list of the sheet identifiers. The
 * identifier of a sheet symbol is the same in each instance of its parent. */
static bool instance_uuid(const CpSchematic *d, CpSchemInstance *instance)
{
    if (instance->parent < 0) {
        const char *const root[] = {"/"};
        return cp_schem_uuid(d, "root", root, 1U, instance->uuid);
    }
    const CpSchemSheet *parent =
        &d->sheets[d->instances[instance->parent].sheet];
    const char *const identity[] = {d->instances[parent->first].path,
        cp_schem_instance_name(d, instance)};
    return cp_schem_uuid(d, "sheet", identity, 2U, instance->uuid);
}

static bool make_uuids(const Build *b)
{
    CpSchematic *d = b->design;
    for (size_t i = 0U; i < d->instance_count; ++i) {
        if (!instance_uuid(d, &d->instances[i])) {
            return cp_schem_limit(b->error, d->instances[i].path);
        }
    }
    return true;
}

bool cp_schem_model_build(CpSchematic *design, const CpSchemPlan *plan,
                          CpSchemError *error)
{
    if (design == NULL || plan == NULL || error == NULL) {
        return false;
    }
    const Build b = {design, plan, error};
    put(design->project, sizeof design->project, plan->project);
    put(design->revision, sizeof design->revision, plan->revision);
    if (design->graph.component_count == 0U) {
        return cp_schem_refuse(error, "empty_design", design->project,
            "The circuit has no components.");
    }
    if (!take_components(&b) || !take_no_connects(&b) || !check_nets(&b)
        || !make_instances(&b) || !check_plan_instances(&b)
        || !make_sheets(&b) || !name_sheets(&b) || !match_instances(&b)
        || !cp_schem_join_layouts(design, plan, error)
        || !cp_schem_join_overview(design, plan, error)) {
        return false;
    }
    count_inside(design);
    return (bool)(make_nets(&b) && place_flags(&b) && make_references(&b)
                  && make_uuids(&b));
}
