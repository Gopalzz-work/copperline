#include "json_write.h"
#include "text.h"
#include "vary_run.h"

/* The report of a study. A value is written as an exact decimal number, so the
 * language of the computer has no effect. */

static void write_quantity(CpJsonWriter *w, const char *key,
                           const CpQuantity *value, bool present)
{
    if (!present) {
        cp_json_write_null(w, key);
        return;
    }
    cp_json_write_object(w, key);
    cp_json_write_micro(w, "value", value->value_micro);
    cp_json_write_text(w, "unit", cp_unit_name(value->unit));
    cp_json_write_end(w);
}

static const char *verdict_name(CpEvidenceState state)
{
    if (state == CP_EVIDENCE_PASS) {
        return "pass";
    }
    return state == CP_EVIDENCE_FAIL ? "fail" : "incomplete";
}

static const char *status_name(CpVaryStatus status)
{
    static const char *const names[] = {"complete", "cancelled", "time_limit",
                                        "not_run"};
    return names[status];
}

/* Study */

static void write_parameter(CpJsonWriter *w, const CpVaryParameter *p)
{
    cp_json_write_object(w, NULL);
    cp_json_write_text(w, "component", p->component);
    cp_json_write_text(w, "unit", cp_unit_name(p->nominal.unit));
    cp_json_write_micro(w, "nominal", p->nominal.value_micro);
    cp_json_write_micro(w, "min", p->min.value_micro);
    cp_json_write_micro(w, "max", p->max.value_micro);
    cp_json_write_object(w, "distribution");
    cp_json_write_text(w, "kind",
                       p->kind == CP_VARY_NORMAL ? "normal" : "uniform");
    if (p->kind == CP_VARY_NORMAL) {
        cp_json_write_micro(w, "mean", p->mean.value_micro);
        cp_json_write_micro(w, "standard_deviation",
                            p->deviation.value_micro);
    }
    cp_json_write_end(w);
    cp_json_write_text(w, "evidence", p->evidence);
    cp_json_write_end(w);
}

static void write_correlation(CpJsonWriter *w, const CpVaryStudy *s)
{
    cp_json_write_object(w, "correlation");
    cp_json_write_text(w, "assumption",
                       s->correlated ? "correlated" : "independent");
    cp_json_write_text(w, "reason", s->correlation_reason);
    cp_json_write_array(w, "pairs");
    for (size_t i = 0U; i < s->pair_count; ++i) {
        const CpVaryPair *pair = &s->pairs[i];
        const double micro = pair->coefficient * (double)CP_VARY_PAIR_MICRO;
        cp_json_write_object(w, NULL);
        cp_json_write_array(w, "between");
        cp_json_write_text(w, NULL, s->parameters[pair->first].component);
        cp_json_write_text(w, NULL, s->parameters[pair->second].component);
        cp_json_write_end(w);
        cp_json_write_micro(w, "coefficient",
                            (int64_t)(micro < 0.0 ? micro - 0.5 : micro + 0.5));
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
    cp_json_write_end(w);
}

static void write_study(CpJsonWriter *w, const CpVariation *v)
{
    static const char *const reviews[] = {"missing", "stale", "current"};
    const CpVaryStudy *s = &v->run.study;
    if (!v->has_study) {
        cp_json_write_null(w, "study");
        return;
    }
    cp_json_write_object(w, "study");
    cp_json_write_text(w, "file", v->study_file);
    cp_json_write_text(w, "digest", s->digest);
    cp_json_write_text(w, "review", reviews[s->review]);
    cp_json_write_optional(w, "reviewer", s->reviewer);
    cp_json_write_optional(w, "review_date", s->date);
    cp_json_write_text(w, "test", s->test);
    cp_json_write_text(w, "operating_point", cp_operating_point_name(s->point));
    cp_json_write_array(w, "conditions");
    for (size_t i = 0U; i < s->condition_count; ++i) {
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "name", s->conditions[i].name);
        cp_json_write_micro(w, "value", s->conditions[i].value.value_micro);
        cp_json_write_text(w, "unit",
                           cp_unit_name(s->conditions[i].value.unit));
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
    cp_json_write_array(w, "parameters");
    for (size_t i = 0U; i < s->parameter_count; ++i) {
        write_parameter(w, &s->parameters[i]);
    }
    cp_json_write_end(w);
    write_correlation(w, s);
    cp_json_write_uint(w, "seed", s->seed);
    cp_json_write_uint(w, "runs", s->runs);
    write_quantity(w, "replay_tolerance", &s->replay_tolerance, true);
    cp_json_write_end(w);
}

static void write_identity(CpJsonWriter *w, const CpVaryIdentity *identity)
{
    cp_json_write_object(w, "identity");
    cp_json_write_text(w, "study", identity->study);
    cp_json_write_text(w, "bench", identity->bench);
    cp_json_write_text(w, "requirements", identity->requirements);
    cp_json_write_text(w, "models", identity->models);
    cp_json_write_text(w, "design", identity->design);
    cp_json_write_text(w, "kicad", identity->kicad);
    cp_json_write_text(w, "solver", identity->solver);
    cp_json_write_text(w, "generator", identity->generator);
    cp_json_write_text(w, "engine", identity->engine);
    cp_json_write_end(w);
}

/* Results */

static void write_corners(CpJsonWriter *w, const CpVaryRun *run)
{
    cp_json_write_object(w, "corners");
    cp_json_write_text(w, "verdict", verdict_name(run->corners));
    cp_json_write_uint(w, "runs", run->corner_runs);
    cp_json_write_uint(w, "violated", run->corner_failures);
    cp_json_write_uint(w, "without_result", run->corner_open);
    cp_json_write_text(w, "report", "report.json");
    cp_json_write_end(w);
}

/* What each value and each margin of the study is about. */
static void write_test(CpJsonWriter *w, const CpVariation *v)
{
    const CpSimTest *test = &v->simulation.report.tests[v->test];
    cp_json_write_object(w, "test");
    cp_json_write_text(w, "id", test->id);
    cp_json_write_text(w, "requirement", test->requirement);
    cp_json_write_text(w, "method", test->method);
    cp_json_write_optional(w, "measured_as", test->measured_as);
    cp_json_write_object(w, "limits");
    write_quantity(w, "min", &test->limits.min, test->limits.has_min);
    write_quantity(w, "max", &test->limits.max, test->limits.has_max);
    cp_json_write_end(w);
    cp_json_write_end(w);
}

/* The members of a result, in an object that the caller opened. */
static void write_result(CpJsonWriter *w, const CpVaryResult *item)
{
    cp_json_write_text(w, "state", cp_evidence_state_name(item->state));
    cp_json_write_optional(w, "reason", item->reason == CP_SIM_REASON_NONE
        ? "" : cp_sim_reason_name(item->reason));
    cp_json_write_optional(w, "detail", item->detail);
    write_quantity(w, "measured", &item->measured, item->has_measured);
    write_quantity(w, "margin", &item->margin, item->has_margin);
}

static void write_named_result(CpJsonWriter *w, const char *key,
                               const CpVaryResult *item)
{
    cp_json_write_object(w, key);
    write_result(w, item);
    cp_json_write_end(w);
}

static void write_change(CpJsonWriter *w, const CpVaryRun *run, size_t index)
{
    const CpVarySensitivity *item = &run->sensitivity[index];
    cp_json_write_object(w, NULL);
    cp_json_write_text(w, "component", run->study.parameters[index].component);
    if (item->rank == 0U) {
        cp_json_write_null(w, "rank");
    } else {
        cp_json_write_uint(w, "rank", item->rank);
    }
    write_quantity(w, "change", &item->change, item->has_change);
    write_named_result(w, "at_min", &item->low);
    write_named_result(w, "at_max", &item->high);
    cp_json_write_end(w);
}

static void write_rank(CpJsonWriter *w, const CpVaryRun *run, size_t rank)
{
    for (size_t i = 0U; i < run->study.parameter_count; ++i) {
        if (run->sensitivity[i].rank == rank) {
            write_change(w, run, i);
        }
    }
}

/* The largest change is first, equal changes have the order of the study, and
 * the parameters without a rank are last. */
static void write_sensitivity(CpJsonWriter *w, const CpVaryRun *run)
{
    cp_json_write_array(w, "sensitivity");
    for (size_t rank = 1U; rank <= run->study.parameter_count; ++rank) {
        write_rank(w, run, rank);
    }
    write_rank(w, run, 0U);
    cp_json_write_end(w);
}

static void write_reasons(CpJsonWriter *w, const CpVaryRun *run)
{
    cp_json_write_object(w, "reasons");
    for (int reason = (int)CP_SIM_REASON_NONE + 1;
         reason < (int)CP_SIM_REASON_COUNT; ++reason) {
        size_t count = 0U;
        for (size_t i = 0U; i < run->study.runs; ++i) {
            count += (int)run->samples[i].reason == reason ? 1U : 0U;
        }
        if (count > 0U) {
            cp_json_write_uint(w, cp_sim_reason_name((CpSimReason)reason),
                               count);
        }
    }
    cp_json_write_end(w);
}

/* The first samples that ran and did not pass. */
static void write_listed(CpJsonWriter *w, const CpVaryRun *run)
{
    size_t listed = 0U;
    cp_json_write_array(w, "not_passed");
    for (size_t i = 0U; i < run->study.runs
                        && listed < (size_t)CP_VARY_MAX_LISTED; ++i) {
        const CpVaryResult *item = &run->samples[i];
        if (item->state == CP_EVIDENCE_PASS
            || item->reason == CP_SIM_REASON_NOT_RUN) {
            continue;
        }
        cp_json_write_object(w, NULL);
        cp_json_write_uint(w, "sample", i + 1U);
        write_result(w, item);
        cp_json_write_end(w);
        listed++;
    }
    cp_json_write_end(w);
}

static void write_samples(CpJsonWriter *w, const CpVaryRun *run)
{
    CpVaryCounts counts;
    cp_vary_count(run, &counts);
    cp_json_write_object(w, "samples");
    cp_json_write_uint(w, "requested", run->study.runs);
    cp_json_write_uint(w, "run", run->executed);
    cp_json_write_uint(w, "passed", counts.passed);
    cp_json_write_uint(w, "violated", counts.violated);
    cp_json_write_uint(w, "without_value", counts.without_value);
    cp_json_write_uint(w, "not_run", counts.not_run);
    write_reasons(w, run);
    write_listed(w, run);
    cp_json_write_text(w, "file", "samples.csv");
    cp_json_write_text(w, "hash", run->samples_hash);
    cp_json_write_end(w);
}

/* Distribution */

/* The numbers are in millionths, so a whole number is exact in the report. */
static void write_rounded(CpJsonWriter *w, const char *key, double value)
{
    static const double most = 9.0e18;
    if (!(value > -most && value < most)) {
        cp_json_write_null(w, key);
        return;
    }
    cp_json_write_micro(w, key, (int64_t)(value < 0.0 ? value - 0.5
                                                      : value + 0.5));
}

static void write_summary(CpJsonWriter *w, const char *key,
                          const CpVarySummary *s, CpUnit unit)
{
    static const char *const names[CP_VARY_PERCENTILES] = {"p1", "p5", "p50",
                                                           "p95", "p99"};
    cp_json_write_object(w, key);
    cp_json_write_text(w, "unit", cp_unit_name(unit));
    cp_json_write_uint(w, "count", s->count);
    write_rounded(w, "min", s->min);
    write_rounded(w, "max", s->max);
    write_rounded(w, "mean", s->mean);
    write_rounded(w, "standard_deviation", s->deviation);
    cp_json_write_object(w, "percentiles");
    for (size_t i = 0U; i < (size_t)CP_VARY_PERCENTILES; ++i) {
        write_rounded(w, names[i], s->percentiles[i]);
    }
    cp_json_write_end(w);
    cp_json_write_array(w, "histogram");
    for (size_t i = 0U; i < (size_t)CP_VARY_BINS; ++i) {
        cp_json_write_uint(w, NULL, s->bins[i]);
    }
    cp_json_write_end(w);
    cp_json_write_end(w);
}

/* margin selects the margins, and not the measured values. */
static bool write_distribution(CpJsonWriter *w, CpVariation *v, bool margin)
{
    CpVarySummary summary;
    size_t count = 0U;
    const char *key = margin ? "margin" : "measured";
    for (size_t i = 0U; i < v->run.study.runs; ++i) {
        const CpVaryResult *item = &v->run.samples[i];
        if (margin ? item->has_margin : item->has_measured) {
            v->values[count] = (double)(margin ? item->margin.value_micro
                                               : item->measured.value_micro);
            count++;
        }
    }
    if (count == 0U) {
        cp_json_write_null(w, key);
        return true;
    }
    if (!cp_vary_summarize(v->values, count, &summary)) {
        return false;
    }
    write_summary(w, key, &summary, v->unit);
    return true;
}

static bool write_yield(CpJsonWriter *w, const CpVaryRun *run)
{
    CpVaryYield yield;
    if (!cp_vary_yield(run, &yield)) {
        return false;
    }
    if (yield.reason != NULL) {
        cp_json_write_null(w, "yield");
        cp_json_write_text(w, "yield_reason", yield.reason);
        return true;
    }
    cp_json_write_object(w, "yield");
    cp_json_write_micro(w, "estimate", yield.estimate);
    cp_json_write_micro(w, "low", yield.low);
    cp_json_write_micro(w, "high", yield.high);
    cp_json_write_uint(w, "confidence_percent", 95U);
    cp_json_write_end(w);
    cp_json_write_null(w, "yield_reason");
    return true;
}

/* Other evidence */

static const char *kind_name(CpVerificationKind kind)
{
    static const char *const names[CP_VERIFICATION_KIND_COUNT] = {
        "calculation", "simulation", "bench", "inspection", "review"};
    return (int)kind >= 0 && kind < CP_VERIFICATION_KIND_COUNT ? names[kind]
                                                               : "unknown";
}

static void write_required(CpJsonWriter *w, const CpVariation *v)
{
    const CpRequirementSet *set = &v->simulation.document.requirements;
    cp_json_write_array(w, "required_methods");
    for (size_t i = 0U; i < v->run.required_count; ++i) {
        const CpVaryRequired *item = &v->run.required[i];
        const CpRequirement *r = &set->requirements[item->requirement];
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "requirement", r->id);
        cp_json_write_text(w, "method", r->verifications[item->method].name);
        cp_json_write_text(w, "kind",
                           kind_name(r->verifications[item->method].kind));
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

static void write_replay(CpJsonWriter *w, const CpVaryReplay *replay)
{
    static const char *const names[] = {"none", "equal", "different",
                                        "incomplete"};
    if (replay->state == CP_VARY_REPLAY_NONE) {
        cp_json_write_null(w, "replay");
        return;
    }
    cp_json_write_object(w, "replay");
    cp_json_write_text(w, "state", names[replay->state]);
    cp_json_write_uint(w, "compared", replay->compared);
    cp_json_write_uint(w, "different", replay->different);
    if (replay->first_different == 0U) {
        cp_json_write_null(w, "first_different");
    } else {
        cp_json_write_uint(w, "first_different", replay->first_different);
    }
    write_quantity(w, "largest_difference", &replay->largest,
                   replay->has_largest);
    cp_json_write_end(w);
}

static bool write_notes(CpJsonWriter *w, const CpVariation *v)
{
    CpSimNote notes[CP_VARY_MAX_NOTES];
    size_t count = 0U;
    if (!cp_vary_notes(v, notes, &count)) {
        return false;
    }
    cp_json_write_array(w, "not_checked");
    for (size_t i = 0U; i < count; ++i) {
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "code", notes[i].code);
        cp_json_write_text(w, "message", notes[i].text);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
    return true;
}

static void write_inputs(CpJsonWriter *w, const CpSimReport *r)
{
    cp_json_write_array(w, "inputs");
    for (size_t i = 0U; i < r->input_count; ++i) {
        const CpSimInput *item = &r->inputs[i];
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "role", item->role);
        cp_json_write_text(w, "name", item->name);
        cp_json_write_text(w, "hash", item->hash);
        cp_json_write_optional(w, "revision", item->revision);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
    cp_json_write_object(w, "solver");
    cp_json_write_text(w, "name", r->solver);
    cp_json_write_optional(w, "version", r->solver_version);
    cp_json_write_optional(w, "path", r->solver_path);
    cp_json_write_end(w);
}

static void write_error(CpJsonWriter *w, const CpError *error)
{
    if (error->status == CP_STATUS_OK) {
        cp_json_write_null(w, "error");
        return;
    }
    cp_json_write_object(w, "error");
    cp_json_write_text(w, "category", error->category);
    cp_json_write_uint(w, "code", (unsigned long long)error->status);
    cp_json_write_text(w, "reason", error->reason);
    cp_json_write_text(w, "message", error->message);
    cp_json_write_text(w, "recovery", error->recovery);
    cp_json_write_end(w);
}

/* Report */

static void write_words(CpJsonWriter *w, const CpVaryRun *run)
{
    char out[CP_SUMMARY_CAP];
    CpText text;
    CpVaryCounts counts;
    cp_vary_count(run, &counts);
    cp_text_init(&text, out, sizeof out);
    cp_text_uint(&text, counts.passed);
    cp_text_add(&text, " of ");
    cp_text_uint(&text, run->study.runs);
    cp_text_add(&text, " samples are inside the limits, ");
    cp_text_uint(&text, counts.violated);
    cp_text_add(&text, " violate a limit, ");
    cp_text_uint(&text, counts.without_value);
    cp_text_add(&text, " have no value, and ");
    cp_text_uint(&text, counts.not_run);
    cp_text_add(&text, " did not run. The verdict of the corners is ");
    cp_text_add(&text, verdict_name(run->corners));
    cp_text_add(&text, run->study.review == CP_VARY_REVIEW_CURRENT
        ? "." : ", and the study has no current review.");
    cp_text_add(&text, " This is evidence for the simulated models only, and not an approval.");
    cp_json_write_text(w, "summary", out);
}

/* After an error, the report has no result. */
static void write_nothing(CpJsonWriter *w)
{
    static const char *const names[] = {"identity", "test", "corners",
        "nominal", "sensitivity", "samples", "measured", "margin", "yield",
        "yield_reason", "required_methods", "replay", "not_checked"};
    for (size_t i = 0U; i < sizeof names / sizeof names[0]; ++i) {
        cp_json_write_null(w, names[i]);
    }
}

static bool write_results(CpJsonWriter *w, CpVariation *v)
{
    const CpVaryRun *run = &v->run;
    write_identity(w, &run->identity);
    write_test(w, v);
    write_corners(w, run);
    write_named_result(w, "nominal", &run->nominal);
    write_sensitivity(w, run);
    write_samples(w, run);
    if (!write_distribution(w, v, false) || !write_distribution(w, v, true)
        || !write_yield(w, run)) {
        return false;
    }
    write_required(w, v);
    write_replay(w, &run->replay);
    return write_notes(w, v);
}

/* A person decides. No result of a study is an approval. */
bool cp_vary_report_write(CpVariation *v, CpSink *sink)
{
    CpJsonWriter w;
    const CpSimReport *r = &v->simulation.report;
    const bool good = (bool)(r->error.status == CP_STATUS_OK);
    const CpEvidenceState verdict = good ? cp_vary_verdict(&v->run)
                                         : CP_EVIDENCE_NOT_CHECKED;
    bool written = true;
    cp_json_write_init_sink(&w, sink);
    cp_json_write_object(&w, NULL);
    cp_json_write_text(&w, "schema", "copperline.variation-report.v1");
    cp_json_write_text(&w, "operation", "simulate_variation");
    cp_json_write_bool(&w, "ok", (bool)(verdict == CP_EVIDENCE_PASS));
    cp_json_write_bool(&w, "complete",
                       (bool)(good && cp_vary_complete(&v->run)));
    cp_json_write_bool(&w, "changed", false);
    cp_json_write_text(&w, "verdict", verdict_name(verdict));
    cp_json_write_text(&w, "status",
                       status_name(good ? v->run.status : CP_VARY_NOT_RUN));
    cp_json_write_text(&w, "review", "not_verified");
    if (good) {
        write_words(&w, &v->run);
    } else {
        cp_json_write_text(&w, "summary", r->error.message);
    }
    cp_json_write_optional(&w, "output", r->output);
    write_study(&w, v);
    if (good) {
        written = write_results(&w, v);
    } else {
        write_nothing(&w);
    }
    write_inputs(&w, r);
    write_error(&w, &r->error);
    cp_json_write_end(&w);
    return (bool)(cp_json_write_finish(&w) && written);
}
