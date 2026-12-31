#include "vary_run.h"
#include "copperline/copperline.h"
#include "text.h"

/* The steps of a variation study. The corners run as in the circuit
 * simulation. Then each simulation of the study uses one run of its report and a
 * private directory, and both are put back. */

static const char samples_name[] = "samples.csv";

static bool refuse(CpVariation *v, const char *reason, const char *message) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpError *error = &v->simulation.report.error;
    if (error->status == CP_STATUS_OK) {
        cp_error_set(error, CP_STATUS_INPUT, "invalid_input", reason, message,
            "Correct the named file, and run the command again. See docs/variation-study.md.");
    }
    return false;
}

static bool internal(CpVariation *v, const char *message)
{
    CpError *error = &v->simulation.report.error;
    if (error->status == CP_STATUS_OK) {
        cp_error_set(error, CP_STATUS_INTERNAL, "internal", "study_failed",
            message, "Report this defect with the command that you used.");
    }
    return false;
}

/* Inputs */

static bool read_study(CpVariation *v, const char *path)
{
    char canonical[CP_PATH_CAP];
    size_t length = 0U;
    if (!cp_platform_canonical(canonical, path)
        || cp_path_basename(v->study_file, canonical) != CP_PATH_NAME_OK
        || cp_project_read_bounded(NULL, canonical, v->text,
                                   (size_t)CP_JSON_TREE_MAX_BYTES, &length)
            != CP_READ_OK) {
        return refuse(v, "unreadable_study",
                      "The study cannot be read, or it is too large.");
    }
    v->has_study = cp_vary_study_read(v->text, length, &v->simulation.tree,
                                      &v->run.study,
                                      &v->simulation.report.error);
    return (bool)(v->has_study
                  || refuse(v, "invalid_study", "The study is not valid."));
}

static bool read_earlier(CpVariation *v, const char *directory)
{
    char path[CP_PATH_CAP];
    char canonical[CP_PATH_CAP];
    size_t length = 0U;
    if (directory == NULL) {
        return true;
    }
    if (!cp_path_join(path, directory, samples_name)
        || !cp_platform_canonical(canonical, path)
        || cp_project_read_bounded(NULL, canonical, v->text,
                                   sizeof v->text - 1U, &length)
            != CP_READ_OK) {
        return refuse(v, "unreadable_replay",
            "The directory of --replay has no file samples.csv that can be read.");
    }
    /* Until the comparison, nothing is equal. */
    v->run.replay.state = CP_VARY_REPLAY_INCOMPLETE;
    return (bool)(cp_vary_samples_read(v->text, length, &v->earlier,
                                       &v->simulation.report.error)
                  || refuse(v, "invalid_replay",
                            "The file samples.csv of --replay is not valid."));
}

/* Identity */

static const CpSimInput *find_input(const CpSimReport *r, const char *role)
{
    for (size_t i = 0U; i < r->input_count; ++i) {
        if (cp_text_is(r->inputs[i].role, role)) {
            return &r->inputs[i];
        }
    }
    return NULL;
}

/* The null byte ends each text, so two lists never give the same bytes. */
static void hash_part(uint64_t *hash, const char *text)
{
    static const unsigned char end[1] = {0U};
    cp_hash_fnv1a_text(hash, text);
    cp_hash_fnv1a_update(hash, end, sizeof end);
}

static bool hash_models(const CpSimReport *r, char out[CP_SIM_HASH_CAP])
{
    uint64_t hash = 14695981039346656037ULL;
    for (size_t i = 0U; i < r->input_count; ++i) {
        if (cp_text_is(r->inputs[i].role, "model")) {
            hash_part(&hash, r->inputs[i].name);
            hash_part(&hash, r->inputs[i].hash);
        }
    }
    return cp_hash_format(out, hash);
}

static bool make_identity(CpVariation *v)
{
    CpText solver;
    const CpSimReport *r = &v->simulation.report;
    CpVaryIdentity *out = &v->run.identity;
    const CpSimInput *bench = find_input(r, "bench");
    const CpSimInput *requirements = find_input(r, "requirements");
    const CpSimInput *design = find_input(r, "design");
    const CpSimInput *netlist = find_input(r, "netlist");
    cp_text_init(&solver, out->solver, sizeof out->solver);
    cp_text_add(&solver, r->solver);
    cp_text_add(&solver, " ");
    cp_text_add(&solver, r->solver_version);
    return (bool)((bench != NULL && requirements != NULL && design != NULL
                   && netlist != NULL && !solver.failed && hash_models(r, out->models)
                   && cp_copy(out->study, sizeof out->study,
                              v->run.study.digest)
                   && cp_copy(out->bench, sizeof out->bench, bench->hash)
                   && cp_copy(out->requirements, sizeof out->requirements,
                              requirements->hash)
                   && cp_copy(out->design, sizeof out->design, design->hash)
                   && cp_copy(out->kicad, sizeof out->kicad,
                              netlist->revision)
                   && cp_copy(out->generator, sizeof out->generator,
                              cp_vary_generator)
                   && cp_copy(out->engine, sizeof out->engine,
                              COPPERLINE_VERSION))
                  || internal(v, "The identity of the study cannot be made."));
}

/* The earlier study must have the same inputs, seed and versions. */
static bool check_earlier(CpVariation *v, const char *directory)
{
    char message[CP_ERROR_CAP];
    char columns[CP_SIM_HASH_CAP] = {0};
    CpText text;
    const char *name = NULL;
    if (directory == NULL) {
        return true;
    }
    name = cp_vary_identity_differs(&v->earlier.identity, &v->run.identity);
    if (name == NULL
        && (v->earlier.requested != v->run.study.runs
            || v->earlier.parameter_count != v->run.study.parameter_count)) {
        name = "samples";
    }
    if (name == NULL) {
        return (bool)((cp_vary_columns(&v->run.study, columns)
                       && cp_text_is(v->earlier.columns, columns))
                      || refuse(v, "invalid_replay",
            "The samples.csv of the earlier study is not valid. The names or the units of its parameters are not those of the study."));
    }
    cp_text_init(&text, message, sizeof message);
    cp_text_add(&text, "The earlier study is not of the same inputs and versions. Another member: ");
    cp_text_add(&text, name);
    return refuse(v, "replay_input_changed", message);
}

/* Preparation */

static bool find_slot(CpVariation *v)
{
    const CpSimReport *r = &v->simulation.report;
    for (size_t i = 0U; i < r->run_count; ++i) {
        if (r->runs[i].test == v->test
            && r->runs[i].point == v->run.study.point) {
            v->slot = i;
            return true;
        }
    }
    return false;
}

static const CpQuantity *stated_value(const CpVaryStudy *study,
                                      const char *name)
{
    for (size_t i = 0U; i < study->condition_count; ++i) {
        if (cp_text_is(study->conditions[i].name, name)) {
            return &study->conditions[i].value;
        }
    }
    return NULL;
}

static bool add_setting(CpSimRun *run, const CpSimSetting *setting)
{
    if (run->setting_count >= (size_t)CP_SIM_MAX_SETTINGS) {
        return false;
    }
    run->settings[run->setting_count] = *setting;
    run->setting_count++;
    return true;
}

/* The settings of a run of the same operating point, with the values of the
 * study. The last settings are the parameters, in the order of the study. */
static bool make_sample(CpVariation *v)
{
    const CpVaryStudy *study = &v->run.study;
    const CpSimRun *from = &v->simulation.report.runs[v->slot];
    bool good = true;
    v->sample = *from;
    v->sample.setting_count = 0U;
    for (size_t i = 0U; i < from->setting_count && good; ++i) {
        CpSimSetting setting = from->settings[i];
        const CpQuantity *value = &setting.value;
        if (setting.kind == CP_SIM_SETTING_TOLERANCE) {
            continue;
        }
        if (setting.kind == CP_SIM_SETTING_CONDITION) {
            value = stated_value(study, setting.name);
        }
        setting.value = value != NULL ? *value : setting.value;
        good = (bool)(value != NULL && add_setting(&v->sample, &setting));
    }
    for (size_t i = 0U; i < study->parameter_count && good; ++i) {
        const CpVaryParameter *p = &study->parameters[i];
        CpSimSetting setting = {CP_SIM_SETTING_TOLERANCE, {0}, p->nominal,
                                CP_LOAD_MODE_UNSPECIFIED};
        good = (bool)(cp_copy(setting.name, sizeof setting.name, p->component)
                      && add_setting(&v->sample, &setting));
    }
    return good;
}

static void add_required(CpVariation *v, size_t requirement)
{
    CpVaryRun *run = &v->run;
    const CpRequirement *r = &v->simulation.document.requirements
        .requirements[requirement];
    for (size_t i = 0U; i < r->verification_count; ++i) {
        const CpVaryRequired item = {requirement, i};
        if (r->verifications[i].kind != CP_VERIFICATION_SIMULATION
            && run->required_count < (size_t)CP_VARY_MAX_REQUIRED) {
            run->required[run->required_count] = item;
            run->required_count++;
        }
    }
}

static void list_required(CpVariation *v)
{
    for (size_t i = 0U;
         i < v->simulation.document.requirements.requirement_count; ++i) {
        add_required(v, i);
    }
}

static bool prepare(CpVariation *v, const char *replay)
{
    CpSimulation *s = &v->simulation;
    const CpVaryStudy *study = &v->run.study;
    const CpVaryBasis basis = {&s->bench, s->report.inputs[0].hash,
                               &s->document.requirements, &s->circuit};
    if (!cp_vary_study_check(study, &basis, &v->test, &s->report.error)) {
        return refuse(v, "invalid_study",
                      "The study does not agree with its bench.");
    }
    if (!make_identity(v) || !check_earlier(v, replay)) {
        return false;
    }
    if (!cp_vary_limits(&s->report.tests[v->test].limits, &v->limits)) {
        return internal(v, "The limits of the study cannot be converted.");
    }
    v->unit = v->limits.has_min ? v->limits.min.unit : v->limits.max.unit;
    list_required(v);
    return (bool)((find_slot(v) && make_sample(v)
                   && cp_vary_factor(study->pairs, study->pair_count,
                                     study->parameter_count, &v->factor))
                  || internal(v, "The samples cannot be prepared."));
}

/* Stop */

static bool asked_to_stop(const CpVariation *v, bool corners, size_t done)
{
    return (bool)(v->stop != NULL && v->stop(corners, done));
}

/* The loop of the circuit simulation runs only what has not run. So one more
 * run at a time gives the same corners, and the user can stop them. */
static bool run_corners(CpVariation *v)
{
    CpSimReport *r = &v->simulation.report;
    const size_t count = r->run_count;
    bool good = true;
    for (size_t i = 0U; i < count && good
                        && v->run.status != CP_VARY_CANCELLED; ++i) {
        if (asked_to_stop(v, true, i)) {
            v->run.status = CP_VARY_CANCELLED;
            break;
        }
        r->run_count = i + 1U;
        good = cp_simulate_corners(&v->simulation);
        r->run_count = count;
    }
    return good;
}

/* One simulation of the study */

static void take_result(const CpVariation *v, const CpSimRun *run,
                        CpVaryResult *out)
{
    out->state = run->state;
    out->reason = run->reason;
    out->has_measured = (bool)(run->has_measured
                               && run->measured.unit == v->unit);
    out->has_margin = (bool)(out->has_measured && run->has_margin
                             && run->margin.unit == v->unit);
    out->measured = run->measured;
    out->margin = run->margin;
    (void)cp_copy(out->detail, sizeof out->detail, run->detail);
    if (out->state == CP_EVIDENCE_PASS
        && (!out->has_measured || !out->has_margin)) {
        out->state = CP_EVIDENCE_NOT_CHECKED;
        out->reason = CP_SIM_REASON_INVALID_VALUE;
        out->has_measured = false;
        out->has_margin = false;
    }
}

static void set_not_run(CpVaryResult *out, const char *detail)
{
    out->state = CP_EVIDENCE_NOT_CHECKED;
    out->reason = CP_SIM_REASON_NOT_RUN;
    out->has_measured = false;
    out->has_margin = false;
    (void)cp_copy(out->detail, sizeof out->detail, detail);
}

/* The files of this simulation are in a private directory that is removed.
 * cp_simulate_open examined the directory for temporary files. The
 * limits have one unit, because the simulation rounds each value in the unit of
 * a limit. The limits, the run and the directory of the corner are put back,
 * also after an error. */
static bool simulate_one(CpVariation *v, CpVaryResult *out)
{
    CpSimulation *s = &v->simulation;
    CpError *error = &s->report.error;
    CpSimRun *run = &s->report.runs[v->slot];
    CpLimit *limits = &s->report.tests[v->test].limits;
    const CpLimit kept_limits = *limits;
    const size_t first = v->sample.setting_count
        - v->run.study.parameter_count;
    v->kept_run = *run;
    v->kept_stage = s->stage;
    *run = v->sample;
    *limits = v->limits;
    for (size_t i = 0U; i < v->run.study.parameter_count; ++i) {
        run->settings[first + i].value = out->values[i];
    }
    const bool good = (bool)(cp_sim_stage_private(&s->stage, NULL, error)
                             && cp_simulate_run(s, v->slot));
    const bool closed = cp_sim_stage_close(&s->stage, error);
    if (good) {
        take_result(v, run, out);
    }
    s->stage = v->kept_stage;
    *run = v->kept_run;
    *limits = kept_limits;
    return (bool)((good && closed)
                  || internal(v, "A simulation of the study failed."));
}

/* A circuit without a model has no result, and neither has a load mode with
 * more than one meaning. The corner has the reason. */
static bool is_blocked(CpVariation *v, CpVaryResult *out)
{
    const CpSimulation *s = &v->simulation;
    if (s->circuit.problem[0] == '\0'
        && v->sample.reason == CP_SIM_REASON_NOT_RUN) {
        return false;
    }
    v->run.blocked = true;
    set_not_run(out, s->circuit.problem);
    out->reason = s->circuit.problem[0] != '\0' ? s->circuit.reason
                                                : v->sample.reason;
    return true;
}

static void stop_study(CpVariation *v, CpVaryResult *out, CpVaryStatus status)
{
    v->run.status = status;
    set_not_run(out, status == CP_VARY_CANCELLED
        ? "The study was cancelled."
        : "The time of all simulations was used.");
}

/* A simulation that ran keeps its result, also if the user stopped the study
 * at the same time. Only the end of the total time is not a result: the
 * simulation did not have its own time. */
static void after_run(CpVariation *v, CpVaryResult *out)
{
    if (out->state == CP_EVIDENCE_NOT_CHECKED
        && out->reason == CP_SIM_REASON_TIMEOUT
        && cp_sim_tool_expired(&v->simulation.tool)) {
        stop_study(v, out, CP_VARY_TIME_LIMIT);
    }
}

/* The values are in out already. After a stop, nothing runs. */
static bool run_item(CpVariation *v, CpVaryResult *out)
{
    if (v->run.status != CP_VARY_COMPLETE) {
        stop_study(v, out, v->run.status);
        return true;
    }
    if (asked_to_stop(v, false, v->done)) {
        stop_study(v, out, CP_VARY_CANCELLED);
        return true;
    }
    if (is_blocked(v, out)) {
        return true;
    }
    if (cp_sim_tool_expired(&v->simulation.tool)) {
        stop_study(v, out, CP_VARY_TIME_LIMIT);
        return true;
    }
    if (!simulate_one(v, out)) {
        return false;
    }
    v->done++;
    after_run(v, out);
    return true;
}

/* The parts of the study */

static void set_nominal(const CpVaryStudy *study, CpVaryResult *out)
{
    for (size_t i = 0U; i < study->parameter_count; ++i) {
        out->values[i] = study->parameters[i].nominal;
    }
}

static bool run_sensitivity(CpVariation *v)
{
    const CpVaryStudy *study = &v->run.study;
    for (size_t i = 0U; i < study->parameter_count; ++i) {
        CpVarySensitivity *item = &v->run.sensitivity[i];
        set_nominal(study, &item->low);
        set_nominal(study, &item->high);
        item->low.values[i] = study->parameters[i].min;
        item->high.values[i] = study->parameters[i].max;
        if (!run_item(v, &item->low) || !run_item(v, &item->high)) {
            return false;
        }
    }
    return true;
}

static bool run_samples(CpVariation *v)
{
    CpVaryRun *run = &v->run;
    for (size_t i = 0U; i < run->study.runs; ++i) {
        CpVaryResult *item = &run->samples[i];
        if (!cp_vary_sample(&run->study, &v->factor, i, item->values)) {
            return internal(v, "The values of a sample cannot be calculated.");
        }
        if (!run_item(v, item)) {
            return false;
        }
        run->executed += item->reason != CP_SIM_REASON_NOT_RUN ? 1U : 0U;
    }
    return true;
}

static bool run_study(CpVariation *v)
{
    v->run.status = CP_VARY_COMPLETE;
    if (v->watch != NULL) {
        v->watching = true;
        v->watch(true);
    }
    if (!run_corners(v)) {
        return false;
    }
    set_nominal(&v->run.study, &v->run.nominal);
    if (!run_item(v, &v->run.nominal) || !run_sensitivity(v)
        || !run_samples(v)) {
        return false;
    }
    cp_vary_rank(&v->run);
    return true;
}

/* Evidence */

/* The verdict of the corners is that of the circuit simulation. */
static void take_corners(CpVariation *v)
{
    const CpSimReport *r = &v->simulation.report;
    CpVaryRun *run = &v->run;
    run->corner_runs = r->run_count;
    for (size_t i = 0U; i < r->run_count; ++i) {
        run->corner_failures += r->runs[i].state == CP_EVIDENCE_FAIL ? 1U : 0U;
        run->corner_open += r->runs[i].state != CP_EVIDENCE_FAIL
            && r->runs[i].state != CP_EVIDENCE_PASS ? 1U : 0U;
    }
    run->corners = r->passed ? CP_EVIDENCE_PASS : CP_EVIDENCE_NOT_CHECKED;
    if (run->corner_failures > 0U) {
        run->corners = CP_EVIDENCE_FAIL;
    }
}

static bool store_samples(CpVariation *v)
{
    CpSink sink;
    CpSimFile file;
    CpSimulation *s = &v->simulation;
    cp_sink_buffer(&sink, v->text, sizeof v->text);
    return (bool)((cp_vary_samples_write(&v->run, &sink)
                   && cp_sink_flush(&sink) && !cp_sink_overflowed(&sink)
                   && cp_sim_file_make(&file, "samples", samples_name, v->text,
                                       sink.len)
                   && cp_copy(v->run.samples_hash, sizeof v->run.samples_hash,
                              file.hash)
                   && cp_sim_stage_store(&s->stage, samples_name, v->text,
                                         sink.len, &s->report.error))
                  || internal(v, "The table of the samples cannot be written."));
}

static bool write_json(CpVariation *v)
{
    CpSink sink;
    cp_sink_buffer(&sink, v->json, sizeof v->json);
    const bool good = (bool)(cp_vary_report_write(v, &sink)
                             && cp_sink_flush(&sink)
                             && !cp_sink_overflowed(&sink));
    v->json_length = good ? sink.len : 0U;
    return (bool)(good || internal(v, "The report cannot be written."));
}

/* The report of the corners is complete before its verdict is used. */
static bool store_evidence(CpVariation *v, const CpVaryRequest *request)
{
    CpSimulation *s = &v->simulation;
    (void)cp_sim_conclude(&s->report);
    take_corners(v);
    if (request->replay != NULL) {
        cp_vary_compare(&v->earlier, &v->run);
    }
    (void)cp_copy(s->report.output, sizeof s->report.output,
                  request->simulation.output);
    return (bool)(store_samples(v) && write_json(v)
                  && cp_sim_stage_store(&s->stage, "variation.json", v->json,
                                        v->json_length, &s->report.error));
}

static CpStatus conclude(CpVariation *v)
{
    const CpError *error = &v->simulation.report.error;
    if (error->status != CP_STATUS_OK) {
        (void)cp_copy(v->simulation.report.output,
                      sizeof v->simulation.report.output, "");
        return write_json(v) ? error->status : CP_STATUS_INTERNAL;
    }
    return cp_vary_verdict(&v->run) == CP_EVIDENCE_PASS ? CP_STATUS_OK
                                                        : CP_STATUS_GATE;
}

static void reset(CpVariation *v)
{
    CpCheck *check = v->simulation.check;
    cp_zero_bytes(v, sizeof *v);
    v->simulation.check = check;
    v->run.status = CP_VARY_NOT_RUN;
    cp_sim_report_reset(&v->simulation.report, "simulate_circuit", "ngspice");
}

CpStatus cp_vary_simulate(const CpVaryRequest *request, CpContext *context,
                          CpVariation *v)
{
    if (request == NULL || v == NULL || request->study == NULL
        || request->simulation.output == NULL) {
        return CP_STATUS_INTERNAL;
    }
    const CpSimulateRequest *simulation = &request->simulation;
    reset(v);
    v->stop = request->stop;
    v->watch = request->watch;
    if (!read_study(v, request->study) || !read_earlier(v, request->replay)) {
        return conclude(v);
    }
    const bool good = (bool)(cp_simulate_open(simulation, context,
                                              &v->simulation)
                             && prepare(v, request->replay) && run_study(v)
                             && store_evidence(v, request));
    /* Its status is that of the corners only. */
    (void)cp_simulate_close(simulation, &v->simulation, good);
    if (v->watching) {
        v->watch(false);
    }
    if (!good) {
        (void)internal(v, "The study cannot be completed.");
    }
    return conclude(v);
}
