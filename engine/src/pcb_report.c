#include "copperline/copperline.h"
#include "json_write.h"
#include "pcb.h"
#include "rail_math.h"
#include "text.h"

/* The report copperline.constraints.v1. Each number of a result is in mm. The
 * tables reasons and assumptions explain each word one time. */

typedef struct {
    CpJsonWriter *w;
    const CpPcbRun *run;
} Report;

static const char *review_name(CpRailReview review)
{
    switch (review) {
    case CP_RAIL_REVIEW_CURRENT: return "current";
    case CP_RAIL_REVIEW_STALE: return "stale";
    case CP_RAIL_REVIEW_MISSING:
    default: return "missing";
    }
}

static const char *kind_name(CpPcbResultKind kind)
{
    static const char *const names[] = {"process_limit", "price_preference",
        "default_via", "track_width", "no_routing", "clearance", "creepage",
        "net_class", "obligation"};
    return (size_t)kind < sizeof names / sizeof names[0] ? names[kind] : "";
}

static void write_length(CpJsonWriter *w, const char *key, int64_t value)
{
    if (value < 0) {
        cp_json_write_null(w, key);
    } else {
        cp_json_write_micro(w, key, value);
    }
}

static void write_value(CpJsonWriter *w, const char *key, int64_t value,
                        CpDimension dimension)
{
    char text[CP_RAIL_VALUE_CAP] = {0};
    if (value >= 0 && cp_rail_format(value, dimension, text)) {
        cp_json_write_text(w, key, text);
    } else {
        cp_json_write_null(w, key);
    }
}

static const char *item_id(const Report *r, int class_index)
{
    const CpPcbModel *m = &r->run->model;
    return class_index < 0 ? "" : m->items[m->classes[class_index].item].id;
}

static const char *net_name(const Report *r, int net)
{
    return net < 0 ? "" : r->run->rail.facts.graph.nets[net].name;
}

static void write_error(const Report *r)
{
    const CpError *error = &r->run->error;
    if (error->status == CP_STATUS_OK) {
        cp_json_write_null(r->w, "error");
        return;
    }
    cp_json_write_object(r->w, "error");
    cp_json_write_text(r->w, "category", error->category);
    cp_json_write_text(r->w, "reason", error->reason);
    cp_json_write_optional(r->w, "file", r->run->file);
    cp_json_write_optional(r->w, "path", r->run->path);
    cp_json_write_text(r->w, "message", error->message);
    cp_json_write_text(r->w, "recovery", error->recovery);
    cp_json_write_end(r->w);
}

/* Traces */

static void write_item_name(CpJsonWriter *w, const char *key,
                            const CpPcbItem *item)
{
    char name[CP_PCB_ID_CAP] = {0};
    CpText text;
    cp_text_init(&text, name, sizeof name);
    cp_text_add(&text, cp_pcb_item_name(item->kind));
    cp_text_char(&text, ':');
    cp_text_add(&text, item->id);
    cp_json_write_text(w, key, name);
}

static void write_trace(const Report *r, const CpPcbTrace *trace)
{
    char digest[32] = {0};
    cp_json_write_array(r->w, "assumptions");
    for (unsigned i = 0U; i < (unsigned)CP_PCB_ASSUME_COUNT; ++i) {
        if ((trace->assumptions & (1U << i)) != 0U) {
            cp_json_write_text(r->w, NULL, cp_pcb_assumption_name(i));
        }
    }
    cp_json_write_end(r->w);
    cp_json_write_uint(r->w, "blocker_count",
                       (unsigned long long)trace->blocker_count);
    cp_json_write_array(r->w, "blockers");
    for (size_t i = 0U; i < trace->blocker_count
                        && i < (size_t)CP_PCB_MAX_BLOCKERS; ++i) {
        cp_json_write_object(r->w, NULL);
        cp_json_write_text(r->w, "code",
                           cp_pcb_code_name(trace->blockers[i].code));
        cp_json_write_text(r->w, "subject", trace->blockers[i].subject);
        cp_json_write_end(r->w);
    }
    cp_json_write_end(r->w);
    cp_json_write_array(r->w, "inputs");
    for (size_t i = 0U; i < r->run->model.item_count; ++i) {
        if ((trace->used[i / 32U] & (1U << (unsigned)(i % 32U))) != 0U) {
            write_item_name(r->w, NULL, &r->run->model.items[i]);
        }
    }
    cp_json_write_end(r->w);
    cp_json_write_optional(r->w, "digest",
        cp_hash_format(digest, trace->digest) ? digest : "");
}

static void write_state(const Report *r, const CpPcbResult *item)
{
    cp_json_write_text(r->w, "state", cp_evidence_state_name(item->state));
    cp_json_write_optional(r->w, "reason", cp_pcb_code_name(item->reason));
}

/* Limits */

static void write_minima(const Report *r, const CpPcbResult *item)
{
    cp_json_write_text(r->w, "unit", "mm");
    write_length(r->w, "minimum", item->minimum);
    cp_json_write_optional(r->w, "limited_by",
                           item->minimum < 0 ? ""
                                             : cp_pcb_basis_name(item->basis));
    cp_json_write_object(r->w, "electrical_minimum");
    write_length(r->w, "temperature_rise", item->by_heating);
    write_length(r->w, "voltage_drop", item->by_drop);
    write_length(r->w, "voltage_difference", item->by_voltage);
    cp_json_write_end(r->w);
    write_length(r->w, "process_minimum", item->by_process);
    write_length(r->w, "maximum", item->maximum);
    write_length(r->w, "preferred", item->preferred);
}

static void write_classes_of(const Report *r, const CpPcbResult *item)
{
    const bool layer = (bool)(item->kind == CP_PCB_RESULT_WIDTH
                              || item->kind == CP_PCB_RESULT_LAYER);
    const bool pair = (bool)(item->kind == CP_PCB_RESULT_CLEARANCE
                             || item->kind == CP_PCB_RESULT_CREEPAGE);
    cp_json_write_array(r->w, "classes");
    if (layer || pair) {
        cp_json_write_text(r->w, NULL, item_id(r, item->index));
    }
    if (pair) {
        cp_json_write_text(r->w, NULL, item_id(r, item->other));
    }
    cp_json_write_end(r->w);
    cp_json_write_optional(r->w, "layer",
                           layer ? cp_pcb_layer_name((size_t)item->other) : "");
}

/* The value that sets the limit, and its nets. */
static void write_cause(const Report *r, const CpPcbResult *item)
{
    write_value(r->w, "current", item->current, CP_DIM_CURRENT);
    write_value(r->w, "voltage_difference", item->difference, CP_DIM_VOLTAGE);
    cp_json_write_array(r->w, "limiting_nets");
    if (item->net >= 0) {
        cp_json_write_text(r->w, NULL, net_name(r, item->net));
    }
    if (item->other_net >= 0) {
        cp_json_write_text(r->w, NULL, net_name(r, item->other_net));
    }
    cp_json_write_end(r->w);
    cp_json_write_optional(r->w, "rail_result", item->source);
    cp_json_write_optional(r->w, "method", cp_pcb_method_name(item));
}

static void write_verification(CpJsonWriter *w, const char *rule)
{
    cp_json_write_object(w, "verification");
    cp_json_write_text(w, "method", rule[0] == '\0' ? "engine" : "kicad_drc");
    cp_json_write_optional(w, "rule", rule);
    cp_json_write_end(w);
}

static void write_result(const Report *r, const CpPcbResult *item)
{
    char rule[CP_PCB_RULE_CAP] = {0};
    if (!cp_pcb_rule_name(r->run, item, rule)) {
        rule[0] = '\0';
    }
    cp_json_write_object(r->w, NULL);
    cp_json_write_text(r->w, "id", item->id);
    cp_json_write_text(r->w, "kind", kind_name(item->kind));
    write_state(r, item);
    write_classes_of(r, item);
    write_minima(r, item);
    write_cause(r, item);
    cp_json_write_text(r->w, "severity", "error");
    write_verification(r->w, rule);
    write_trace(r, &item->trace);
    cp_json_write_end(r->w);
}

static void write_results(const Report *r)
{
    cp_json_write_array(r->w, "results");
    for (size_t i = 0U; i < r->run->check.result_count; ++i) {
        const CpPcbResult *item = &r->run->check.results[i];
        if (item->kind != CP_PCB_RESULT_NET
            && item->kind != CP_PCB_RESULT_OBLIGATION) {
            write_result(r, item);
        }
    }
    cp_json_write_end(r->w);
}

/* Classes and nets */

static void write_class(const Report *r, size_t index)
{
    const CpPcbClass *c = &r->run->model.classes[index];
    cp_json_write_object(r->w, NULL);
    cp_json_write_text(r->w, "id", item_id(r, (int)index));
    cp_json_write_text(r->w, "role", c->role);
    cp_json_write_optional(r->w, "voltage_reference", c->reference);
    cp_json_write_array(r->w, "layers");
    for (size_t i = 0U; i < (size_t)CP_PCB_LAYER_COUNT; ++i) {
        if (c->layers[i]) {
            cp_json_write_text(r->w, NULL, cp_pcb_layer_name(i));
        }
    }
    cp_json_write_end(r->w);
    cp_json_write_object(r->w, "router_defaults");
    cp_json_write_text(r->w, "unit", "mm");
    if (r->run->check.ok) {
        write_length(r->w, "track_width", cp_pcb_default_width(r->run, index));
        write_length(r->w, "clearance",
                     cp_pcb_default_clearance(r->run, index));
        write_length(r->w, "via_diameter", cp_pcb_via_diameter(r->run));
        write_length(r->w, "via_hole", cp_pcb_via_hole(&r->run->model));
    }
    cp_json_write_end(r->w);
    cp_json_write_end(r->w);
}

static void write_pin(const Report *r, int pin)
{
    const CpCircuitGraph *graph = &r->run->rail.facts.graph;
    const CpCircuitPin *item = &graph->pins[pin];
    const size_t component = (size_t)item->component_index;
    cp_json_write_object(r->w, NULL);
    cp_json_write_text(r->w, "component",
                       graph->components[component].source_component_id);
    if (r->run->file_count > 0U) {
        cp_json_write_text(r->w, "reference", r->run->references[component]);
    }
    cp_json_write_text(r->w, "pin", item->number);
    cp_json_write_optional(r->w, "net", net_name(r, item->net_index));
    cp_json_write_end(r->w);
}

static void write_net(const Report *r, const CpPcbResult *item)
{
    const CpCircuitGraph *graph = &r->run->rail.facts.graph;
    const size_t net = (size_t)item->index;
    cp_json_write_object(r->w, NULL);
    cp_json_write_text(r->w, "net", net_name(r, item->index));
    if (r->run->file_count > 0U) {
        cp_json_write_text(r->w, "kicad_name", r->run->nets[net].name);
    }
    cp_json_write_optional(r->w, "class", item_id(r, item->other));
    write_state(r, item);
    cp_json_write_array(r->w, "pins");
    for (size_t i = 0U; i < (size_t)graph->nets[net].pin_count; ++i) {
        int pin = cp_circuit_net_pin(graph, net, i);
        if (pin >= 0) {
            write_pin(r, pin);
        }
    }
    cp_json_write_end(r->w);
    write_trace(r, &item->trace);
    cp_json_write_end(r->w);
}

static void write_nets(const Report *r)
{
    cp_json_write_array(r->w, "classes");
    for (size_t i = 0U; i < r->run->model.class_count; ++i) {
        write_class(r, i);
    }
    cp_json_write_end(r->w);
    cp_json_write_array(r->w, "nets");
    for (size_t i = 0U; i < r->run->check.result_count; ++i) {
        if (r->run->check.results[i].kind == CP_PCB_RESULT_NET) {
            write_net(r, &r->run->check.results[i]);
        }
    }
    cp_json_write_end(r->w);
}

/* Obligations */

static void write_names(const Report *r, const char *key,
                        const CpRailSpan *span)
{
    cp_json_write_array(r->w, key);
    for (size_t i = 0U; i < span->count; ++i) {
        cp_json_write_text(r->w, NULL, r->run->model.nets[span->start + i]);
    }
    cp_json_write_end(r->w);
}

static void write_cases(const Report *r, unsigned cases)
{
    cp_json_write_array(r->w, "cases");
    for (int i = 0; i < CP_OPERATING_COUNT; ++i) {
        if ((cases & (1U << (unsigned)i)) != 0U) {
            cp_json_write_text(r->w, NULL,
                               cp_operating_point_name((CpOperatingPoint)i));
        }
    }
    cp_json_write_end(r->w);
}

static void write_obligation_limits(const Report *r, size_t index)
{
    const CpPcbObligation *o = &r->run->model.obligations[index];
    cp_json_write_array(r->w, "limits");
    for (size_t i = 0U; i < (size_t)CP_PCB_LIMIT_KINDS; ++i) {
        char rule[CP_PCB_RULE_CAP] = {0};
        const bool vias = (bool)(i == (size_t)CP_PCB_MAX_VIAS);
        if (!o->limits[i].stated) {
            continue;
        }
        if (!cp_pcb_limit_rule_name(r->run, index, i, rule)) {
            rule[0] = '\0';
        }
        cp_json_write_object(r->w, NULL);
        cp_json_write_text(r->w, "quantity",
                           cp_pcb_quantity_name((CpPcbObligationLimit)i));
        if (vias) {
            cp_json_write_uint(r->w, "maximum",
                               (unsigned long long)o->limits[i].high);
        } else {
            cp_json_write_micro(r->w, "maximum", o->limits[i].high);
        }
        cp_json_write_optional(r->w, "unit", vias ? "" : "mm");
        cp_json_write_optional(r->w, "evidence", o->limits[i].evidence);
        cp_json_write_optional(r->w, "kicad_rule", rule);
        cp_json_write_end(r->w);
    }
    cp_json_write_end(r->w);
}

static void write_obligation(const Report *r, const CpPcbResult *item)
{
    const CpRailFacts *f = &r->run->rail.facts;
    const CpPcbModel *m = &r->run->model;
    const CpPcbObligation *o = &m->obligations[item->index];
    cp_json_write_object(r->w, NULL);
    cp_json_write_text(r->w, "id", m->items[o->item].id);
    cp_json_write_text(r->w, "kind", cp_pcb_obligation_name(o->kind));
    write_state(r, item);
    cp_json_write_text(r->w, "stage", "board");
    cp_json_write_text(r->w, "severity", "error");
    cp_json_write_text(r->w, "statement", o->statement);
    cp_json_write_array(r->w, "pins");
    for (size_t i = 0U; i < o->pins.count; ++i) {
        const CpPcbPin *pin = &m->pins[o->pins.start + i];
        int at = cp_rail_pin(f, cp_rail_component(f, pin->component), pin->pin);
        if (at >= 0) {
            write_pin(r, at);
        }
    }
    cp_json_write_end(r->w);
    write_names(r, "nets", &o->nets);
    write_names(r, "away_from", &o->away);
    cp_json_write_optional(r->w, "reference_net", o->reference);
    cp_json_write_optional(r->w, "requirement", o->requirement);
    write_cases(r, o->cases != 0U ? o->cases : f->model.cases);
    write_obligation_limits(r, (size_t)item->index);
    cp_json_write_object(r->w, "verification");
    cp_json_write_text(r->w, "method", cp_pcb_means_name(o->means));
    cp_json_write_text(r->w, "by", o->verifier);
    cp_json_write_end(r->w);
    write_trace(r, &item->trace);
    cp_json_write_end(r->w);
}

static void write_obligations(const Report *r)
{
    cp_json_write_array(r->w, "obligations");
    for (size_t i = 0U; i < r->run->check.result_count; ++i) {
        if (r->run->check.results[i].kind == CP_PCB_RESULT_OBLIGATION) {
            write_obligation(r, &r->run->check.results[i]);
        }
    }
    cp_json_write_end(r->w);
}

/* Declarations and explanations */

static void write_declarations(const Report *r)
{
    cp_json_write_array(r->w, "declarations");
    for (size_t i = 0U; i < r->run->model.item_count; ++i) {
        const CpPcbItem *item = &r->run->model.items[i];
        cp_json_write_object(r->w, NULL);
        write_item_name(r->w, "id", item);
        cp_json_write_text(r->w, "file",
            item->kind >= CP_PCB_ITEM_COPPER ? "profile" : "model");
        cp_json_write_text(r->w, "review", review_name(item->review));
        cp_json_write_text(r->w, "digest", item->digest);
        cp_json_write_optional(r->w, "reviewer", item->reviewer);
        cp_json_write_optional(r->w, "date", item->date);
        cp_json_write_optional(r->w, "evidence", item->evidence);
        cp_json_write_end(r->w);
    }
    cp_json_write_end(r->w);
}

static bool result_has(const CpPcbResult *item, CpPcbCode code)
{
    bool found = (bool)(item->reason == code);
    for (size_t i = 0U; i < item->trace.blocker_count
                        && i < (size_t)CP_PCB_MAX_BLOCKERS; ++i) {
        found = (bool)(found || item->trace.blockers[i].code == code);
    }
    return found;
}

static bool code_used(const CpPcbCheck *check, CpPcbCode code)
{
    for (size_t i = 0U; i < check->result_count; ++i) {
        if (result_has(&check->results[i], code)) {
            return true;
        }
    }
    return false;
}

static void write_explanation(CpJsonWriter *w, const char *code, // NOLINT(bugprone-easily-swappable-parameters)
                              const char *message)
{
    cp_json_write_object(w, NULL);
    cp_json_write_text(w, "code", code);
    cp_json_write_text(w, "message", message);
    cp_json_write_end(w);
}

static void write_explanations(const Report *r)
{
    unsigned used = 0U;
    cp_json_write_array(r->w, "reasons");
    for (int i = 1; i < CP_PCB_CODE_COUNT; ++i) {
        if (code_used(&r->run->check, (CpPcbCode)i)) {
            write_explanation(r->w, cp_pcb_code_name((CpPcbCode)i),
                              cp_pcb_code_message((CpPcbCode)i));
        }
    }
    cp_json_write_end(r->w);
    for (size_t i = 0U; i < r->run->check.result_count; ++i) {
        used |= r->run->check.results[i].trace.assumptions;
    }
    cp_json_write_array(r->w, "assumptions");
    for (unsigned i = 0U; i < (unsigned)CP_PCB_ASSUME_COUNT; ++i) {
        if ((used & (1U << i)) != 0U) {
            write_explanation(r->w, cp_pcb_assumption_name(i),
                              cp_pcb_assumption_message(i));
        }
    }
    cp_json_write_end(r->w);
}

/* What neither the engine nor a rule of the output examines. */
static void write_not_checked(CpJsonWriter *w)
{
    static const struct {
        const char *code;
        const char *message;
    } items[] = {
        {"board", "No board was examined. The limits apply when KiCad does the design rule check of the board."},
        {"operating_cases", "An operating case that the rail model does not state. The member cases gives the stated cases."},
        {"zones", "The width of zones, necks and thermal spokes. The width rule of KiCad examines tracks only."},
        {"zone_fills", "The distance between two zones whose fill is old. KiCad examines the stored fill and does not report the clearance between two zones. Fill all zones again before each design rule check."},
        {"effective_classes", "The class that KiCad gives to each net. Copperline reads the sheets with its own reader. After a person or a program changes a sheet outside KiCad, compare the classes in the netlist of KiCad with nets."},
        {"local_clearances", "A pad or a footprint with its own clearance. KiCad uses that value in place of the clearance rule, and it shows no violation. The creepage rule still applies."},
        {"pads_without_class", "The distance to a pad without a net or with a net outside the circuit, such as an unused pin. Only the limits of the process apply there."},
        {"copper_graphics", "Copper lines, shapes and text that are not tracks or zones. Their width is not examined. Without a net they have the clearance of the process only, and they can make a creepage path shorter."},
        {"creepage_between_sides", "The creepage distance between copper on one side of the board and copper on the other side, around an edge or through a slot. KiCad shows no violation there."},
        {"narrow_slots", "The width of a slot in a creepage path. KiCad adds the way around each slot, also around one that is too narrow for the applicable standard."},
        {"signal_numbers", "The stated current and voltage of a signal. Copperline does not compare them with the circuit, and a change of the circuit does not make their review old."},
        {"part_values", "The values and part numbers in the sheets, the variants of a design, and a sheet or a part that is marked as not on the board or a complete sheet that is marked as not fitted. Only the connections and the not fitted mark of each part are compared."},
        {"pulsed_current", "The current pulses at the input and the output of a switching converter. Their heating effect can be larger than that of the stated current. Examine the conductors between the converter and its capacitors."},
        {"via_current", "The current, the resistance and the number of vias that share a current."},
        {"routed_length", "The routed length and the voltage drop of the finished copper."},
        {"board_temperature", "The temperature of the board material and the heat of adjacent conductors and parts."},
        {"fault_current", "The current of a short circuit or of a device that limits the current."},
        {"transients", "A voltage or a current that the models do not state, such as surge and ringing."},
        {"component_pins", "If the distance between the pads of one component is possible for the selected part. The rules report these pads as each other pad."},
        {"obligations", "Each open obligation. A rule for one of its limits does not close it."},
        {"missing_obligations", "Obligations that the model does not state. An empty list is not a proof that the layout has none."},
        {"source_documents", "Copperline did not read the documents that the evidence names."},
        {"reviewers", "Copperline did not verify who wrote a review. A digest is not a signature or an approval."}};
    cp_json_write_array(w, "not_checked");
    for (size_t i = 0U; i < sizeof items / sizeof items[0]; ++i) {
        write_explanation(w, items[i].code, items[i].message);
    }
    cp_json_write_end(w);
}

/* Sources */

static void write_file(CpJsonWriter *w, const char *role, const char *name, // NOLINT(bugprone-easily-swappable-parameters)
                       const char *hash)
{
    cp_json_write_object(w, NULL);
    cp_json_write_text(w, "role", role);
    cp_json_write_optional(w, "path", name);
    cp_json_write_text(w, "hash", hash);
    cp_json_write_end(w);
}

static void write_sources(const Report *r)
{
    const CpRailFacts *f = &r->run->rail.facts;
    cp_json_write_array(r->w, "sources");
    write_file(r->w, "constraint_model", "", r->run->model_hash);
    write_file(r->w, "process_profile", r->run->model.profile,
               r->run->profile_hash);
    for (size_t i = 0U; i < f->file_count; ++i) {
        const bool model = cp_text_is(f->files[i].role, "model");
        write_file(r->w, model ? "rail_model" : f->files[i].role,
                   model ? r->run->model.rails : f->files[i].path,
                   f->files[i].hash);
    }
    if (r->run->manifest_hash[0] != '\0') {
        write_file(r->w, "schematic_manifest", "copperline-schematic.json",
                   r->run->manifest_hash);
    }
    cp_json_write_end(r->w);
    cp_json_write_array(r->w, "files");
    for (size_t i = 0U; i < r->run->file_count; ++i) {
        cp_json_write_object(r->w, NULL);
        cp_json_write_text(r->w, "name", r->run->files[i].name);
        cp_json_write_text(r->w, "hash", r->run->files[i].hash);
        cp_json_write_end(r->w);
    }
    cp_json_write_end(r->w);
}

static void write_counts(const Report *r)
{
    const CpPcbCounts *counts = &r->run->check.counts;
    const CpRailCheck *rail = &r->run->rail.check;
    cp_json_write_object(r->w, "counts");
    cp_json_write_uint(r->w, "pass", (unsigned long long)counts->pass);
    cp_json_write_uint(r->w, "fail", (unsigned long long)counts->fail);
    cp_json_write_uint(r->w, "not_checked",
                       (unsigned long long)counts->not_checked);
    cp_json_write_uint(r->w, "open_obligations",
                       (unsigned long long)counts->obligations);
    cp_json_write_end(r->w);
    cp_json_write_object(r->w, "rail_check");
    cp_json_write_bool(r->w, "ok", rail->ok);
    cp_json_write_bool(r->w, "complete", rail->complete);
    cp_json_write_end(r->w);
    write_cases(r, rail->result_count > 0U ? r->run->rail.facts.model.cases : 0U);
    cp_json_write_object(r->w, "process");
    cp_json_write_text(r->w, "name", r->run->model.process);
    cp_json_write_text(r->w, "revision", r->run->model.revision);
    cp_json_write_end(r->w);
    cp_json_write_object(r->w, "environment");
    cp_json_write_text(r->w, "condition",
                       r->run->model.environment.condition);
    cp_json_write_optional(r->w, "creepage_not_applicable",
                           r->run->model.environment.no_creepage);
    cp_json_write_end(r->w);
}

static const char *summary(const CpPcbRun *run)
{
    if (run->error.status != CP_STATUS_OK) {
        return run->error.message;
    }
    if (run->check.counts.fail > 0U) {
        return "One or more limits conflict. No file was written.";
    }
    if (!run->check.complete) {
        return "One or more limits have missing or unverified inputs. No file was written.";
    }
    return run->file_count > 0U
        ? "The net classes and the custom rules are complete. The board and the obligations are not checked."
        : "Each limit is complete and has no conflict. The board and the obligations are not checked.";
}

bool cp_pcb_report_write_sink(const CpPcbRun *run, CpSink *sink)
{
    if (run == NULL || sink == NULL) {
        return false;
    }
    CpJsonWriter w;
    const Report report = {&w, run};
    const bool failed = (bool)(run->error.status != CP_STATUS_OK);
    cp_json_write_init_sink(&w, sink);
    cp_json_write_object(&w, NULL);
    cp_json_write_text(&w, "schema", COPPERLINE_CONSTRAINT_REPORT_SCHEMA);
    cp_json_write_text(&w, "engine_version", COPPERLINE_VERSION);
    cp_json_write_text(&w, "operation", run->generate ? "generate_constraints"
                                                      : "check_constraints");
    cp_json_write_bool(&w, "ok", (bool)(!failed && run->check.ok));
    cp_json_write_bool(&w, "complete", (bool)(!failed && run->check.complete));
    cp_json_write_bool(&w, "changed",
                       (bool)(!failed && run->file_count > 0U));
    cp_json_write_bool(&w, "design_verified", false);
    cp_json_write_text(&w, "summary", summary(run));
    write_error(&report);
    if (!failed) {
        write_counts(&report);
        write_results(&report);
        write_nets(&report);
        write_obligations(&report);
        write_explanations(&report);
        write_declarations(&report);
        write_sources(&report);
    }
    write_not_checked(&w);
    cp_json_write_end(&w);
    return cp_json_write_finish(&w);
}

bool cp_pcb_report_write(const CpPcbRun *run, FILE *out)
{
    CpSink sink;
    if (run == NULL || out == NULL) {
        return false;
    }
    cp_sink_file(&sink, out);
    return cp_pcb_report_write_sink(run, &sink);
}
