#include "copperline/copperline.h"
#include "json_write.h"
#include "stress.h"
#include "text.h"

/* The report copperline.stress-check.v1. A result refers to its declarations
 * by their index. The tables reasons and assumptions explain each word one
 * time. */

typedef struct {
    CpJsonWriter *w;
    const CpRailFacts *rails;
    const CpRailCheck *rail_check;
    const CpStressModel *model;
    const CpStressCheck *check;
} Report;

static void write_value(CpJsonWriter *w, const char *key, int64_t value,
                        CpDimension dimension)
{
    char text[CP_RAIL_VALUE_CAP] = {0};
    if (cp_stress_format(value, dimension, text)) {
        cp_json_write_text(w, key, text);
    } else {
        cp_json_write_null(w, key);
    }
}

static const char *review_name(CpRailReview review)
{
    switch (review) {
    case CP_RAIL_REVIEW_CURRENT: return "current";
    case CP_RAIL_REVIEW_STALE: return "stale";
    case CP_RAIL_REVIEW_MISSING:
    default: return "missing";
    }
}

static void write_error(CpJsonWriter *w, const CpRailError *error)
{
    if (error->error.status == CP_STATUS_OK) {
        cp_json_write_null(w, "error");
        return;
    }
    cp_json_write_object(w, "error");
    cp_json_write_text(w, "category", error->error.category);
    cp_json_write_text(w, "reason", error->error.reason);
    cp_json_write_optional(w, "file", error->file);
    cp_json_write_optional(w, "path", error->path);
    cp_json_write_text(w, "message", error->error.message);
    cp_json_write_text(w, "recovery", error->error.recovery);
    cp_json_write_end(w);
}

/* The kind and the identifier. An exclusion also has the kind of its fault,
 * because one component can have several, or the word net or pin. */
static void declaration_id(const CpStressDeclaration *d,
                           char out[CP_RAIL_ID_CAP])
{
    CpText text;
    cp_text_init(&text, out, (size_t)CP_RAIL_ID_CAP);
    cp_text_add(&text, cp_stress_kind_name(d->kind));
    cp_text_char(&text, ':');
    cp_text_add(&text, d->id);
    if (d->kind == CP_STRESS_DECL_EXCLUSION) {
        cp_text_char(&text, '/');
        cp_text_add(&text, d->choice == 0U ? "derating"
            : d->choice == (unsigned)CP_STRESS_EXCLUDED_NET
                ? "net"
            : d->choice == (unsigned)CP_STRESS_EXCLUDED_PIN
                ? "pin" : cp_stress_choice_name(d));
    }
}

/* Citations */

static void write_cases(CpJsonWriter *w, unsigned cases)
{
    cp_json_write_array(w, "cases");
    for (int i = 0; i < CP_OPERATING_COUNT; ++i) {
        if ((cases & (1U << (unsigned)i)) != 0U) {
            cp_json_write_text(w, NULL,
                               cp_operating_point_name((CpOperatingPoint)i));
        }
    }
    cp_json_write_end(w);
}

/* The source of a limit: the named rating or the stated evidence. */
static void write_number(const Report *r, const char *key, int index)
{
    if (index < 0) {
        cp_json_write_null(r->w, key);
        return;
    }
    const CpStressNumber *n = &r->model->numbers[index];
    CpDimension dimension = cp_stress_slot_dimension(n->slot);
    cp_json_write_object(r->w, key);
    write_cases(r->w, n->cases);
    if (n->has_low) {
        write_value(r->w, "min", n->low, dimension);
    }
    if (n->has_high) {
        write_value(r->w, "max", n->high, dimension);
    }
    if (n->points.count > 0U) {
        cp_json_write_array(r->w, "points");
        for (size_t i = 0U; i < n->points.count; ++i) {
            const CpStressPoint *p = &r->model->points[n->points.start + i];
            cp_json_write_object(r->w, NULL);
            write_value(r->w, "temperature", p->temperature,
                        CP_DIM_TEMPERATURE);
            write_value(r->w, "limit", p->limit, dimension);
            cp_json_write_end(r->w);
        }
        cp_json_write_end(r->w);
    }
    cp_json_write_optional(r->w, "rating", n->rating);
    cp_json_write_bool(r->w, "absolute_maximum", n->absolute);
    cp_json_write_optional(r->w, "conditions", n->conditions);
    cp_json_write_optional(r->w, "evidence", n->evidence);
    cp_json_write_end(r->w);
}

static void write_policy(const Report *r, int index)
{
    if (index < 0) {
        cp_json_write_null(r->w, "policy");
        return;
    }
    const CpStressDeclaration *d = &r->model->items[index];
    cp_json_write_object(r->w, "policy");
    cp_json_write_text(r->w, "id", d->id);
    if (d->choice == (unsigned)CP_STRESS_TEMPERATURE + 1U) {
        write_value(r->w, "margin", d->margin, CP_DIM_TEMPERATURE);
    } else {
        cp_json_write_micro(r->w, "factor", d->factor);
    }
    cp_json_write_optional(r->w, "evidence", d->evidence);
    cp_json_write_end(r->w);
}

static void write_citations(const Report *r, const CpStressResult *item)
{
    cp_json_write_object(r->w, "citations");
    write_number(r, "limit", item->number);
    write_number(r, "curve", item->curve);
    write_policy(r, item->policy);
    cp_json_write_end(r->w);
}

/* Results */

static void write_measure(CpJsonWriter *w, const CpStressResult *item)
{
    if (!item->measured) {
        cp_json_write_null(w, "value");
        cp_json_write_null(w, "limit");
        cp_json_write_null(w, "margin");
        return;
    }
    write_value(w, "value", item->value, item->dimension);
    if (item->has_nominal) {
        write_value(w, "nominal_limit", item->nominal, item->dimension);
    }
    write_value(w, item->limit_is_minimum ? "limit_min" : "limit_max",
                item->limit, item->dimension);
    write_value(w, "margin", item->margin, item->dimension);
}

static void write_place(CpJsonWriter *w, const CpRailPlace *place)
{
    if (place->component[0] == '\0' && place->net[0] == '\0') {
        cp_json_write_null(w, "limiting");
        return;
    }
    cp_json_write_object(w, "limiting");
    cp_json_write_optional(w, "component", place->component);
    cp_json_write_optional(w, "pin", place->pin);
    cp_json_write_optional(w, "net", place->net);
    cp_json_write_end(w);
}

/* The path has nets and components by turns. */
static void write_fault(const Report *r, const CpStressResult *item)
{
    const CpCircuitGraph *g = &r->rails->graph;
    if (item->fault < 0) {
        return;
    }
    cp_json_write_text(r->w, "fault", r->model->items[item->fault].id);
    cp_json_write_optional(r->w, "protection", item->protection < 0
        ? "" : r->model->items[item->protection].id);
    cp_json_write_array(r->w, "path");
    for (size_t i = 0U; i < item->hop_count; ++i) {
        int at = item->hops[i];
        bool net = (bool)(i % 2U == 0U);
        if (at < 0) {
            continue;
        }
        cp_json_write_object(r->w, NULL);
        cp_json_write_text(r->w, net ? "net" : "component",
                           net ? g->nets[at].name
                               : g->components[at].source_component_id);
        cp_json_write_end(r->w);
    }
    cp_json_write_end(r->w);
    cp_json_write_bool(r->w, "path_cut", item->path_cut);
}

static void write_assumed(const Report *r, const CpStressTrace *trace)
{
    cp_json_write_array(r->w, "assumptions");
    for (unsigned i = 0U; i < (unsigned)CP_STRESS_ASSUME_COUNT; ++i) {
        if ((trace->assumptions & (1U << i)) != 0U) {
            cp_json_write_text(r->w, NULL, cp_stress_assumption_name(i));
        }
    }
    cp_json_write_end(r->w);
    cp_json_write_array(r->w, "rail_assumptions");
    for (unsigned i = 0U; i < (unsigned)CP_RAIL_ASSUME_COUNT; ++i) {
        if ((trace->rail_assumptions & (1U << i)) != 0U) {
            cp_json_write_text(r->w, NULL, cp_rail_assumption_name(i));
        }
    }
    cp_json_write_end(r->w);
}

static size_t stored_blockers(const CpStressTrace *trace)
{
    return trace->blocker_count < (size_t)CP_STRESS_MAX_BLOCKERS
        ? trace->blocker_count : (size_t)CP_STRESS_MAX_BLOCKERS;
}

static void write_blockers(const Report *r, const CpStressTrace *trace)
{
    cp_json_write_array(r->w, "blockers");
    for (size_t i = 0U; i < stored_blockers(trace); ++i) {
        const CpStressBlocker *b = &trace->blockers[i];
        cp_json_write_object(r->w, NULL);
        cp_json_write_text(r->w, "code", cp_stress_code_name(b->code));
        cp_json_write_optional(r->w, "rail_reason",
                               cp_rail_code_name(b->rail));
        cp_json_write_text(r->w, "subject", b->subject);
        cp_json_write_end(r->w);
    }
    cp_json_write_end(r->w);
    cp_json_write_bool(r->w, "more_blockers",
        (bool)(trace->blocker_count > (size_t)CP_STRESS_MAX_BLOCKERS));
}

static bool bit(const uint32_t *words, size_t index)
{
    return (bool)((words[index / 32U] & (1U << (unsigned)(index % 32U)))
                  != 0U);
}

static void write_used(const Report *r, const CpStressTrace *trace)
{
    cp_json_write_array(r->w, "declarations");
    for (size_t i = 0U; i < r->model->count; ++i) {
        if (bit(trace->used, i)) {
            cp_json_write_uint(r->w, NULL, (unsigned long long)i);
        }
    }
    cp_json_write_end(r->w);
    cp_json_write_array(r->w, "rail_inputs");
    for (size_t i = 0U; i < r->rail_check->input_count; ++i) {
        if (bit(trace->rail_used, i)) {
            cp_json_write_uint(r->w, NULL, (unsigned long long)i);
        }
    }
    cp_json_write_end(r->w);
}

static void write_results(const Report *r)
{
    cp_json_write_array(r->w, "results");
    for (size_t i = 0U; i < r->check->result_count; ++i) {
        const CpStressResult *item = &r->check->results[i];
        cp_json_write_object(r->w, NULL);
        cp_json_write_text(r->w, "id", item->id);
        cp_json_write_text(r->w, "state", cp_evidence_state_name(item->state));
        cp_json_write_optional(r->w, "reason",
                               cp_stress_code_name(item->reason));
        cp_json_write_optional(r->w, "case", item->point < 0 ? ""
            : cp_operating_point_name((CpOperatingPoint)item->point));
        write_measure(r->w, item);
        write_place(r->w, &item->limiting);
        write_citations(r, item);
        write_fault(r, item);
        write_assumed(r, &item->trace);
        write_blockers(r, &item->trace);
        write_used(r, &item->trace);
        cp_json_write_end(r->w);
    }
    cp_json_write_end(r->w);
}

/* Coverage */

static CpRailCounts fault_counts(const Report *r, size_t fault, bool *lost)
{
    *lost = false;
    CpRailCounts counts = {0U, 0U, 0U, 0U};
    for (size_t i = 0U; i < r->check->result_count; ++i) {
        const CpStressResult *item = &r->check->results[i];
        if (item->fault != (int)fault) {
            continue;
        }
        counts.pass += item->state == CP_EVIDENCE_PASS ? 1U : 0U;
        counts.fail += item->state == CP_EVIDENCE_FAIL ? 1U : 0U;
        counts.not_checked += item->state == CP_EVIDENCE_NOT_CHECKED ? 1U : 0U;
        counts.not_applicable +=
            item->state == CP_EVIDENCE_NOT_APPLICABLE ? 1U : 0U;
        *lost = (bool)(*lost || item->reason == CP_STRESS_CODE_SUPPLY_LOST
                       || item->reason == CP_STRESS_CODE_SIGNAL_LOST);
    }
    return counts;
}

/* A fault with a failure and a gap is in both lists. */
static void write_fault_list(const Report *r, const char *key, unsigned list)
{
    cp_json_write_array(r->w, key);
    for (size_t i = 0U; i < r->model->count; ++i) {
        if (r->model->items[i].kind != CP_STRESS_DECL_FAULT) {
            continue;
        }
        bool lost = false;
        const CpRailCounts c = fault_counts(r, i, &lost);
        bool nothing = (bool)(c.pass + c.fail + c.not_checked == 0U);
        const bool in[5] = {
            (bool)(c.pass > 0U && c.fail == 0U && c.not_checked == 0U),
            (bool)(nothing && lost), (bool)(nothing && !lost),
            (bool)(c.fail > 0U), (bool)(c.not_checked > 0U)};
        if (in[list]) {
            cp_json_write_text(r->w, NULL, r->model->items[i].id);
        }
    }
    cp_json_write_end(r->w);
}

static void write_gaps(const Report *r)
{
    cp_json_write_array(r->w, "missing_model");
    for (size_t i = 0U; i < r->check->result_count; ++i) {
        if (r->check->results[i].state == CP_EVIDENCE_NOT_CHECKED) {
            cp_json_write_text(r->w, NULL, r->check->results[i].id);
        }
    }
    cp_json_write_end(r->w);
}

static void write_test(const Report *r, const char *test, const char *subject, // NOLINT(bugprone-easily-swappable-parameters)
                       const char *standard)
{
    cp_json_write_object(r->w, NULL);
    cp_json_write_text(r->w, "test", test);
    cp_json_write_text(r->w, "subject", subject);
    cp_json_write_optional(r->w, "standard", standard);
    cp_json_write_end(r->w);
}

static bool thermal_result(const Report *r, size_t part)
{
    for (size_t i = 0U; i < r->check->result_count; ++i) {
        const CpStressTrace *trace = &r->check->results[i].trace;
        if (bit(trace->used, part)
            && (trace->assumptions
                & (unsigned)CP_STRESS_ASSUME_THERMAL_BOARD) != 0U) {
            return true;
        }
    }
    return false;
}

/* The calculation does not replace these tests, also when it passes. */
static void write_tests(const Report *r)
{
    static const char *const tests[] = {"", "open_circuit", "short_circuit",
        "reverse_input", "surge", "electrostatic_discharge"};
    cp_json_write_array(r->w, "required_physical_tests");
    for (size_t i = 0U; i < r->model->count; ++i) {
        const CpStressDeclaration *d = &r->model->items[i];
        if (d->kind == CP_STRESS_DECL_PART && thermal_result(r, i)) {
            write_test(r, "temperature_measurement", d->id, "");
        }
        if (d->kind == CP_STRESS_DECL_FAULT
            && d->choice < sizeof tests / sizeof tests[0]) {
            write_test(r, tests[d->choice], d->id, d->standard);
        }
    }
    cp_json_write_end(r->w);
}

static void write_coverage(const Report *r)
{
    cp_json_write_object(r->w, "coverage");
    write_fault_list(r, "demonstrated_by_calculation", 0U);
    write_fault_list(r, "supply_lost_only", 1U);
    write_fault_list(r, "without_comparison", 2U);
    write_fault_list(r, "failed", 3U);
    write_fault_list(r, "incomplete", 4U);
    write_gaps(r);
    write_tests(r);
    cp_json_write_end(r->w);
    cp_json_write_object(r->w, "compliance");
    cp_json_write_text(r->w, "emc", "not_assessed");
    cp_json_write_text(r->w, "safety", "not_assessed");
    cp_json_write_end(r->w);
}

/* Declarations */

static void write_declarations(const Report *r)
{
    cp_json_write_array(r->w, "declarations");
    for (size_t i = 0U; i < r->model->count; ++i) {
        const CpStressDeclaration *d = &r->model->items[i];
        char id[CP_RAIL_ID_CAP] = {0};
        declaration_id(d, id);
        cp_json_write_object(r->w, NULL);
        cp_json_write_uint(r->w, "index", (unsigned long long)i);
        cp_json_write_text(r->w, "id", id);
        cp_json_write_text(r->w, "review", review_name(d->review));
        cp_json_write_text(r->w, "digest", d->digest);
        cp_json_write_optional(r->w, "reviewer", d->reviewer);
        cp_json_write_optional(r->w, "date", d->date);
        cp_json_write_optional(r->w, "standard", d->standard);
        cp_json_write_optional(r->w, "evidence", d->evidence);
        cp_json_write_optional(r->w, "reason", d->reason);
        cp_json_write_end(r->w);
    }
    cp_json_write_end(r->w);
}

static bool rail_input_used(const Report *r, size_t index)
{
    for (size_t i = 0U; i < r->check->result_count; ++i) {
        if (bit(r->check->results[i].trace.rail_used, index)) {
            return true;
        }
    }
    return false;
}

static void write_rail_inputs(const Report *r)
{
    cp_json_write_array(r->w, "rail_inputs");
    for (size_t i = 0U; i < r->rail_check->input_count; ++i) {
        char digest[32] = {0};
        if (!rail_input_used(r, i)
            || !cp_hash_format(digest, r->rail_check->inputs[i].digest)) {
            continue;
        }
        cp_json_write_object(r->w, NULL);
        cp_json_write_uint(r->w, "index", (unsigned long long)i);
        cp_json_write_text(r->w, "id", r->rail_check->inputs[i].id);
        cp_json_write_text(r->w, "digest", digest);
        cp_json_write_end(r->w);
    }
    cp_json_write_end(r->w);
}

static void write_files(const Report *r, const char *hash)
{
    cp_json_write_array(r->w, "files");
    cp_json_write_object(r->w, NULL);
    cp_json_write_text(r->w, "role", "stress_model");
    cp_json_write_null(r->w, "path");
    cp_json_write_text(r->w, "hash", hash);
    cp_json_write_end(r->w);
    for (size_t i = 0U; i < r->rails->file_count; ++i) {
        const CpRailFile *file = &r->rails->files[i];
        cp_json_write_object(r->w, NULL);
        cp_json_write_text(r->w, "role", file->role);
        cp_json_write_optional(r->w, "path", file->path);
        cp_json_write_text(r->w, "hash", file->hash);
        cp_json_write_end(r->w);
    }
    cp_json_write_end(r->w);
}

/* Explanations */

static bool code_used(const CpStressCheck *check, CpStressCode code)
{
    for (size_t i = 0U; i < check->result_count; ++i) {
        const CpStressResult *item = &check->results[i];
        bool found = (bool)(item->reason == code);
        for (size_t k = 0U; k < stored_blockers(&item->trace); ++k) {
            found = (bool)(found || item->trace.blockers[k].code == code);
        }
        if (found) {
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
    unsigned rail_used = 0U;
    cp_json_write_array(r->w, "reasons");
    for (int i = 1; i < CP_STRESS_CODE_COUNT; ++i) {
        if (code_used(r->check, (CpStressCode)i)) {
            write_explanation(r->w, cp_stress_code_name((CpStressCode)i),
                              cp_stress_code_message((CpStressCode)i));
        }
    }
    cp_json_write_end(r->w);
    for (size_t i = 0U; i < r->check->result_count; ++i) {
        used |= r->check->results[i].trace.assumptions;
        rail_used |= r->check->results[i].trace.rail_assumptions;
    }
    cp_json_write_array(r->w, "assumptions");
    for (unsigned i = 0U; i < (unsigned)CP_STRESS_ASSUME_COUNT; ++i) {
        if ((used & (1U << i)) != 0U) {
            write_explanation(r->w, cp_stress_assumption_name(i),
                              cp_stress_assumption_message(i));
        }
    }
    cp_json_write_end(r->w);
    cp_json_write_array(r->w, "rail_assumptions");
    for (unsigned i = 0U; i < (unsigned)CP_RAIL_ASSUME_COUNT; ++i) {
        if ((rail_used & (1U << i)) != 0U) {
            write_explanation(r->w, cp_rail_assumption_name(i),
                              cp_rail_assumption_message(i));
        }
    }
    cp_json_write_end(r->w);
}

static void write_not_checked(CpJsonWriter *w)
{
    static const CpRailLimit limits[] = {
        {"compliance",
         "EMC, ESD, surge and safety compliance. A pass is not a test result."},
        {"waveforms",
         "Rise time, inductance, clamp overshoot, reaction time and repeated pulses."},
        {"return_voltage",
         "The voltage rise of a return, a chassis or a cable shield."},
        {"paths_inside_parts",
         "The path of a fault through a part with more than two pins that the rail model does not state as a source. The model states only what each pin survives."},
        {"other_voltages",
         "A second voltage of one part, for example drain to source beside gate to source. Each part has one voltage comparison."},
        {"pull_up_backfeed",
         "The current that a fault on a signal sends into a supply through a pull-up or through a pin."},
        {"upstream_dip",
         "The voltage of a shared supply while a short is downstream."},
        {"combined_faults",
         "Two faults at the same time, and an open or shorted protection part."},
        {"heat_of_neighbors",
         "Heat from other parts, self-heating of a network, and changes of the thermal resistance."},
        {"transient_stress",
         "Pulse power, ripple current, inrush, and safe operating areas."},
        {"fault_heating",
         "The loss and the temperature of a part during a fault that continues, for example of a regulator at its current limit."},
        {"lifetime", "Wear and lifetime, except for a stated aging of a resistor."},
        {"source_documents",
         "Copperline did not read the documents that the evidence names."},
        {"reviewers",
         "Copperline did not verify who wrote a review. A digest is not a signature or an approval."}};
    cp_json_write_array(w, "not_checked");
    for (size_t i = 0U; i < sizeof limits / sizeof limits[0]; ++i) {
        write_explanation(w, limits[i].code, limits[i].message);
    }
    cp_json_write_end(w);
}

static void write_counts(const Report *r)
{
    const CpRailCounts *counts = &r->check->counts;
    cp_json_write_object(r->w, "counts");
    cp_json_write_uint(r->w, "pass", (unsigned long long)counts->pass);
    cp_json_write_uint(r->w, "fail", (unsigned long long)counts->fail);
    cp_json_write_uint(r->w, "not_checked",
                       (unsigned long long)counts->not_checked);
    cp_json_write_uint(r->w, "not_applicable",
                       (unsigned long long)counts->not_applicable);
    cp_json_write_end(r->w);
    write_cases(r->w, r->rails->model.cases);
    cp_json_write_object(r->w, "rails");
    cp_json_write_text(r->w, "model", r->model->rails);
    cp_json_write_bool(r->w, "ok", r->rail_check->ok);
    cp_json_write_bool(r->w, "complete", r->rail_check->complete);
    cp_json_write_end(r->w);
}

static void write_body(CpJsonWriter *w, const CpStressRun *run)
{
    const Report report = {w, &run->rails.facts, &run->rails.check,
                           &run->facts.model, &run->check};
    write_counts(&report);
    write_coverage(&report);
    write_results(&report);
    write_explanations(&report);
    write_declarations(&report);
    write_rail_inputs(&report);
    write_files(&report, run->facts.hash);
}

bool cp_stress_report_write_sink(const CpStressRun *run, CpSink *sink)
{
    if (run == NULL || sink == NULL) {
        return false;
    }
    CpJsonWriter w;
    bool failed = (bool)(run->error.error.status != CP_STATUS_OK);
    cp_json_write_init_sink(&w, sink);
    cp_json_write_object(&w, NULL);
    cp_json_write_text(&w, "schema", COPPERLINE_STRESS_REPORT_SCHEMA);
    cp_json_write_text(&w, "engine_version", COPPERLINE_VERSION);
    cp_json_write_text(&w, "operation", "check_stress");
    cp_json_write_bool(&w, "ok", (bool)(!failed && run->check.ok));
    cp_json_write_bool(&w, "complete", (bool)(!failed && run->check.complete));
    cp_json_write_bool(&w, "changed", false);
    cp_json_write_bool(&w, "design_verified", false);
    cp_json_write_text(&w, "summary", failed ? run->error.error.message
                                             : cp_stress_summary(&run->check));
    write_error(&w, &run->error);
    if (!failed) {
        write_body(&w, run);
    }
    write_not_checked(&w);
    cp_json_write_end(&w);
    return cp_json_write_finish(&w);
}

bool cp_stress_report_write(const CpStressRun *run, FILE *out)
{
    CpSink sink;
    if (run == NULL || out == NULL) {
        return false;
    }
    cp_sink_file(&sink, out);
    return cp_stress_report_write_sink(run, &sink);
}
