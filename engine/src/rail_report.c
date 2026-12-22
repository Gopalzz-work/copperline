#include "copperline/copperline.h"
#include "json_write.h"
#include "rail.h"
#include "rail_math.h"
#include "text.h"

/* The report copperline.rail-check.v1. A result refers to its inputs by their
 * index. The tables reasons and assumptions explain each word one time. */

typedef struct {
    CpJsonWriter *w;
    const CpRailFacts *facts;
    const CpRailCheck *check;
} Report;

static void write_value(CpJsonWriter *w, const char *key, int64_t value,
                        CpDimension dimension)
{
    char text[CP_RAIL_VALUE_CAP] = {0};
    if (cp_rail_format(value, dimension, text)) {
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

/* Sources */

static void write_files(const Report *r)
{
    cp_json_write_array(r->w, "files");
    for (size_t i = 0U; i < r->facts->file_count; ++i) {
        const CpRailFile *file = &r->facts->files[i];
        cp_json_write_object(r->w, NULL);
        cp_json_write_text(r->w, "role", file->role);
        cp_json_write_optional(r->w, "path", file->path);
        cp_json_write_text(r->w, "hash", file->hash);
        cp_json_write_end(r->w);
    }
    cp_json_write_end(r->w);
}

static void write_components(const Report *r, bool fitted)
{
    const CpRailFacts *f = r->facts;
    cp_json_write_array(r->w, fitted ? "components" : "not_fitted");
    for (size_t i = 0U; i < f->graph.component_count; ++i) {
        const CpCircuitComponent *c = &f->graph.components[i];
        if (f->components[i].fitted != fitted) {
            continue;
        }
        size_t at = cp_schem_plan_component(&f->plan, c->source_component_id);
        const char *reference = at < f->plan.component_count
                && f->plan.components[at].reference[0] != '\0'
            ? f->plan.components[at].reference : c->display_reference;
        cp_json_write_object(r->w, NULL);
        cp_json_write_text(r->w, "component", c->source_component_id);
        cp_json_write_optional(r->w, "reference", reference);
        cp_json_write_optional(r->w, "instance_path", c->instance_path);
        cp_json_write_optional(r->w, "part",
            f->components[i].part < f->plan.part_count
                ? f->plan.parts[f->components[i].part].id : "");
        cp_json_write_end(r->w);
    }
    cp_json_write_end(r->w);
}

static void write_declarations(const Report *r)
{
    const CpRailModel *m = &r->facts->model;
    cp_json_write_array(r->w, "declarations");
    for (size_t i = 0U; i < m->count; ++i) {
        const CpRailDeclaration *d = &m->items[i];
        cp_json_write_object(r->w, NULL);
        cp_json_write_text(r->w, "id", r->check->inputs[i].id);
        cp_json_write_optional(r->w, "role",
                               cp_rail_choice_name(d->kind, d->choice));
        cp_json_write_text(r->w, "review", review_name(d->review));
        cp_json_write_text(r->w, "digest", d->digest);
        cp_json_write_optional(r->w, "reviewer", d->reviewer);
        cp_json_write_optional(r->w, "date", d->date);
        cp_json_write_optional(r->w, "evidence", d->evidence);
        cp_json_write_optional(r->w, "reason", d->reason);
        cp_json_write_end(r->w);
    }
    cp_json_write_end(r->w);
}

/* Inputs */

static void write_statement(CpJsonWriter *w, const CpRailStatement *s)
{
    CpDimension dimension = cp_rail_slot_dimension(s->slot);
    cp_json_write_array(w, "cases");
    for (int i = 0; i < CP_OPERATING_COUNT; ++i) {
        if ((s->cases & (1U << (unsigned)i)) != 0U) {
            cp_json_write_text(w, NULL,
                               cp_operating_point_name((CpOperatingPoint)i));
        }
    }
    cp_json_write_end(w);
    if (s->scaled) {
        cp_json_write_micro(w, "of_supply", s->of_supply);
    }
    if (s->has_low) {
        write_value(w, "min", s->low, dimension);
    }
    if (s->has_high) {
        write_value(w, "max", s->high, dimension);
    }
    if (s->rating[0] != '\0') {
        cp_json_write_text(w, "rating", s->rating);
    }
    cp_json_write_optional(w, "conditions", s->conditions);
    cp_json_write_optional(w, "evidence", s->evidence);
}

static bool input_used(const CpRailCheck *check, size_t index)
{
    for (size_t i = 0U; i < check->result_count; ++i) {
        if ((check->results[i].trace.used[index / 32U]
             & (1U << (unsigned)(index % 32U))) != 0U) {
            return true;
        }
    }
    return false;
}

static void write_inputs(const Report *r)
{
    const CpRailCheck *check = r->check;
    size_t first = check->input_start[CP_RAIL_INPUT_STATEMENT];
    size_t last = check->input_start[CP_RAIL_INPUT_NET];
    cp_json_write_array(r->w, "inputs");
    for (size_t i = 0U; i < check->input_count; ++i) {
        char digest[32] = {0};
        bool statement = (bool)(i >= first && i < last);
        if (!cp_hash_format(digest, check->inputs[i].digest)
            || (!statement && !input_used(check, i))) {
            continue;
        }
        cp_json_write_object(r->w, NULL);
        cp_json_write_uint(r->w, "index", (unsigned long long)i);
        cp_json_write_text(r->w, "id", check->inputs[i].id);
        cp_json_write_text(r->w, "digest", digest);
        if (statement) {
            cp_json_write_bool(r->w, "used", input_used(check, i));
            write_statement(r->w, &r->facts->model.statements[i - first]);
        }
        cp_json_write_end(r->w);
    }
    cp_json_write_end(r->w);
}

/* Results */

static void write_place(CpJsonWriter *w, const char *key,
                        const CpRailPlace *place)
{
    if (place->component[0] == '\0' && place->net[0] == '\0') {
        cp_json_write_null(w, key);
        return;
    }
    cp_json_write_object(w, key);
    cp_json_write_optional(w, "component", place->component);
    cp_json_write_optional(w, "pin", place->pin);
    cp_json_write_optional(w, "net", place->net);
    cp_json_write_end(w);
}

static void write_measure(CpJsonWriter *w, const CpRailResult *item)
{
    if (!item->measured) {
        cp_json_write_null(w, "value");
        cp_json_write_null(w, "limit");
        cp_json_write_null(w, "margin");
        return;
    }
    write_value(w, "value", item->value, item->dimension);
    write_value(w, item->limit_is_minimum ? "limit_min" : "limit_max",
                item->limit, item->dimension);
    write_value(w, "margin", item->margin, item->dimension);
}

static void write_requirements(const Report *r, const CpRailResult *item)
{
    cp_json_write_array(r->w, "requirements");
    if (item->requirement[0] != '\0') {
        cp_json_write_text(r->w, NULL, item->requirement);
    } else if (item->requirements >= 0) {
        const CpRailSpan *span =
            &r->facts->model.items[item->requirements].requirements;
        for (size_t i = 0U; i < span->count; ++i) {
            cp_json_write_text(r->w, NULL, cp_rail_name(r->facts, span, i));
        }
    }
    cp_json_write_end(r->w);
}

static void write_trace(const Report *r, const CpRailTrace *trace)
{
    cp_json_write_array(r->w, "assumptions");
    for (unsigned i = 0U; i < (unsigned)CP_RAIL_ASSUME_COUNT; ++i) {
        if ((trace->assumptions & (1U << i)) != 0U) {
            cp_json_write_text(r->w, NULL, cp_rail_assumption_name(i));
        }
    }
    cp_json_write_end(r->w);
    cp_json_write_uint(r->w, "blocker_count",
                       (unsigned long long)trace->blocker_count);
    cp_json_write_array(r->w, "blockers");
    for (size_t i = 0U; i < trace->blocker_count
                        && i < (size_t)CP_RAIL_MAX_BLOCKERS; ++i) {
        cp_json_write_object(r->w, NULL);
        cp_json_write_text(r->w, "code",
                           cp_rail_code_name(trace->blockers[i].code));
        cp_json_write_text(r->w, "subject", trace->blockers[i].subject);
        cp_json_write_end(r->w);
    }
    cp_json_write_end(r->w);
    cp_json_write_array(r->w, "inputs");
    for (size_t i = 0U; i < r->check->input_count; ++i) {
        if ((trace->used[i / 32U] & (1U << (unsigned)(i % 32U))) != 0U) {
            cp_json_write_uint(r->w, NULL, (unsigned long long)i);
        }
    }
    cp_json_write_end(r->w);
}

static void write_results(const Report *r)
{
    cp_json_write_array(r->w, "results");
    for (size_t i = 0U; i < r->check->result_count; ++i) {
        const CpRailResult *item = &r->check->results[i];
        cp_json_write_object(r->w, NULL);
        cp_json_write_text(r->w, "id", item->id);
        cp_json_write_text(r->w, "state", cp_evidence_state_name(item->state));
        cp_json_write_optional(r->w, "reason", cp_rail_code_name(item->reason));
        cp_json_write_optional(r->w, "case", item->point < 0 ? ""
            : cp_operating_point_name((CpOperatingPoint)item->point));
        write_measure(r->w, item);
        write_place(r->w, "limiting", &item->limiting);
        write_place(r->w, "counterpart", &item->counterpart);
        write_requirements(r, item);
        write_trace(r, &item->trace);
        cp_json_write_end(r->w);
    }
    cp_json_write_end(r->w);
}

/* Explanations */

static bool result_has_code(const CpRailResult *item, CpRailCode code)
{
    if (item->reason == code) {
        return true;
    }
    for (size_t i = 0U; i < item->trace.blocker_count
                        && i < (size_t)CP_RAIL_MAX_BLOCKERS; ++i) {
        if (item->trace.blockers[i].code == code) {
            return true;
        }
    }
    return false;
}

static bool code_used(const CpRailCheck *check, CpRailCode code)
{
    for (size_t i = 0U; i < check->result_count; ++i) {
        if (result_has_code(&check->results[i], code)) {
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
    for (int i = 1; i < CP_RAIL_CODE_COUNT; ++i) {
        if (code_used(r->check, (CpRailCode)i)) {
            write_explanation(r->w, cp_rail_code_name((CpRailCode)i),
                              cp_rail_code_message((CpRailCode)i));
        }
    }
    cp_json_write_end(r->w);
    for (size_t i = 0U; i < r->check->result_count; ++i) {
        used |= r->check->results[i].trace.assumptions;
    }
    cp_json_write_array(r->w, "assumptions");
    for (unsigned i = 0U; i < (unsigned)CP_RAIL_ASSUME_COUNT; ++i) {
        if ((used & (1U << i)) != 0U) {
            write_explanation(r->w, cp_rail_assumption_name(i),
                              cp_rail_assumption_message(i));
        }
    }
    cp_json_write_end(r->w);
}

static const CpRailLimit limits[] = {
    {"thermal", "Temperature, power loss and derating."},
    {"transient_response",
     "Voltage dips, overshoot, inrush waveforms and the duration of a peak."},
    {"conductor_drop",
     "The voltage drop and the current limit of copper, vias and single connector contacts."},
    {"signal_integrity",
     "Rise time, reflections, crosstalk, timing, and the strength of drivers and pull-ups."},
    {"negative_levels", "Signal levels below 0 V and the minimum input voltage."},
    {"power_down", "The order and the decay of the rails at power-down."},
    {"faults", "Component tolerances that the model does not state, and faults."},
    {"no_load_parts",
     "The voltage rating of a part that states no load and no supply range."},
    {"source_documents",
     "Copperline did not read the documents that the evidence names."},
    {"reviewers",
     "Copperline did not verify who wrote a review. A digest is not a signature or an approval."}};

const CpRailLimit *cp_rail_report_limits(size_t *count)
{
    *count = sizeof limits / sizeof limits[0];
    return limits;
}

static void write_not_checked(CpJsonWriter *w)
{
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
    cp_json_write_array(r->w, "cases");
    for (int i = 0; i < CP_OPERATING_COUNT; ++i) {
        if ((r->facts->model.cases & (1U << (unsigned)i)) != 0U) {
            cp_json_write_text(r->w, NULL,
                               cp_operating_point_name((CpOperatingPoint)i));
        }
    }
    cp_json_write_end(r->w);
}

static void write_body(CpJsonWriter *w, const CpRailRun *run)
{
    const Report report = {w, &run->facts, &run->check};
    write_counts(&report);
    write_results(&report);
    write_explanations(&report);
    write_declarations(&report);
    write_inputs(&report);
    write_components(&report, true);
    write_components(&report, false);
    write_files(&report);
}

bool cp_rail_report_write_sink(const CpRailRun *run, CpSink *sink)
{
    if (run == NULL || sink == NULL) {
        return false;
    }
    CpJsonWriter w;
    bool failed = (bool)(run->error.error.status != CP_STATUS_OK);
    cp_json_write_init_sink(&w, sink);
    cp_json_write_object(&w, NULL);
    cp_json_write_text(&w, "schema", COPPERLINE_RAIL_REPORT_SCHEMA);
    cp_json_write_text(&w, "engine_version", COPPERLINE_VERSION);
    cp_json_write_text(&w, "operation", "check_rails");
    cp_json_write_bool(&w, "ok", (bool)(!failed && run->check.ok));
    cp_json_write_bool(&w, "complete", (bool)(!failed && run->check.complete));
    cp_json_write_bool(&w, "changed", false);
    cp_json_write_bool(&w, "design_verified", false);
    cp_json_write_text(&w, "summary", failed ? run->error.error.message
                                             : cp_rail_summary(&run->check));
    write_error(&w, &run->error);
    if (!failed) {
        write_body(&w, run);
    }
    write_not_checked(&w);
    cp_json_write_end(&w);
    return cp_json_write_finish(&w);
}

bool cp_rail_report_write(const CpRailRun *run, FILE *out)
{
    CpSink sink;
    if (run == NULL || out == NULL) {
        return false;
    }
    cp_sink_file(&sink, out);
    return cp_rail_report_write_sink(run, &sink);
}
