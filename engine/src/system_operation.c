#include "system_operation.h"
#include <string.h>
#include "system_report.h"
#include "text.h"

const char cp_system_operation[] = "simulate_system";
const char cp_system_solver[] = "openmodelica";
static const char report_file[] = "report.json";

/* Messages */

static bool internal(CpError *error, const char *reason, const char *message) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (error->status == CP_STATUS_OK) {
        cp_error_set(error, CP_STATUS_INTERNAL, "internal", reason, message,
                     "Run the command again. If this error occurs again, report it.");
    }
    return false;
}

/* Keep what a program said about a failed step. run is 0 for the compile. A
 * text that does not fit is not added, and a note tells that. */
static void keep_messages(CpSimReport *report, size_t run,
                          const CpOmcResult *step)
{
    size_t at = 0U;
    CpText text;
    if (step->messages[0] == '\0') {
        return;
    }
    while (at + 1U < sizeof report->messages && report->messages[at] != '\0') {
        at++;
    }
    char *place = &report->messages[at];
    cp_text_init(&text, place, sizeof report->messages - at);
    cp_text_add(&text, at == 0U ? "" : "\n");
    cp_text_add(&text, run == 0U ? "Compile" : "Run ");
    if (run > 0U) {
        cp_text_uint(&text, (unsigned long long)run);
    }
    cp_text_add(&text, ":\n");
    cp_text_add(&text, step->messages);
    if (text.failed) {
        place[0] = '\0';
    }
    if (text.failed && at == 0U) {
        (void)cp_copy(place, sizeof report->messages, step->messages);
    }
    if (text.failed || step->messages_cut) {
        (void)cp_sim_add_note(report, "messages_not_complete",
            "The report does not have each message of OpenModelica, because the text is too long.");
    }
}

/* Compile */

static bool is_open(const CpSimRun *run)
{
    return (bool)(run->state == CP_EVIDENCE_NOT_CHECKED
                  && run->reason == CP_SIM_REASON_NOT_RUN);
}

static bool has_open_run(const CpSimReport *report)
{
    for (size_t i = 0U; i < report->run_count; ++i) {
        if (is_open(&report->runs[i])) {
            return true;
        }
    }
    return false;
}

static void stop_open_runs(CpSimReport *report, CpSimReason reason, // NOLINT(bugprone-easily-swappable-parameters)
                           const char *detail)
{
    for (size_t i = 0U; i < report->run_count; ++i) {
        if (is_open(&report->runs[i])) {
            cp_sim_stop(report, i, reason, detail);
        }
    }
}

static bool compile(CpSystemWork *work, CpSimReport *report)
{
    const CpSystemScenario *s = &work->scenario;
    CpOmcBuild build;
    cp_zero_bytes(&build, sizeof build);
    build.model = s->model_name;
    build.stop = s->solver.stop;
    build.intervals = s->solver.intervals;
    build.tolerance = s->solver.tolerance;
    for (size_t i = 0U; i < s->port_count; ++i) {
        build.variables[i] = s->ports[i].variable;
    }
    build.variable_count = s->port_count;
    return (bool)(cp_omc_compile(&work->omc, &build, work->model,
                                 work->model_length, &work->step,
                                 &report->error)
                  || internal(&report->error, "compile_failed",
                              "The compile cannot be started."));
}

static bool check_variables(CpSystemWork *work, CpError *error)
{
    char name[CP_NAME_CAP];
    size_t length = 0U;
    if (!cp_omc_list_name(&work->omc, name)
        || cp_sim_stage_read(&work->omc.stage, name, work->text,
                             (size_t)CP_SYSTEM_LIST_MAX_BYTES + 1U, &length)
            != CP_SIM_READ_OK) {
        cp_error_set(error, CP_STATUS_TOOL, "external_tool_failure",
            "variable_list_unreadable",
            "The list of the variables of the compiled model cannot be read.",
            "Use a smaller model, or do a check of the OpenModelica installation.");
        return false;
    }
    const CpSystemVariablesInput input = {&work->scenario, &work->binding,
                                          work->text, length};
    return cp_system_variables_check(&input, error);
}

/* Runs */

/* The values of one corner. Each condition of the test has a value in this
 * corner, because the binding covers the operating point. */
static bool set_overrides(const CpSystemTest *test, const CpSimRun *run,
                          CpOmcOverride out[CP_SYSTEM_MAX_PARAMETERS])
{
    for (size_t i = 0U; i < test->parameter_count; ++i) {
        const CpSystemParameter *p = &test->parameters[i];
        const CpQuantity *value = p->condition[0] == '\0' ? &p->value
            : cp_sim_setting(run, CP_SIM_SETTING_CONDITION, p->condition);
        if (value == NULL) {
            return false;
        }
        out[i].name = p->name;
        out[i].value = *value;
    }
    return true;
}

/* Copy the exact bytes of a series to the evidence. The name has the number of
 * the run in the report. */
static bool store_series(CpSystemWork *work, CpSimReport *report, size_t run,
                         const char *role, size_t length)
{
    char name[CP_NAME_CAP];
    CpSimFile file;
    cp_zero_bytes(&file, sizeof file);
    work->stored += (unsigned long long)length;
    return (bool)((cp_omc_series_name(run + 1U, name)
                   && cp_sim_file_make(&file, role, name, work->text, length)
                   && cp_sim_stage_store(&work->output, name, work->text,
                                         length, &report->error)
                   && cp_sim_add_file(&report->runs[run], &file))
                  || internal(&report->error, "write_failed",
                              "A series cannot be written."));
}

static CpSimRead read_series(CpSystemWork *work, size_t run, size_t *length)
{
    char name[CP_NAME_CAP];
    return cp_omc_series_name(run + 1U, name)
        ? cp_sim_stage_read(&work->omc.stage, name, work->text,
                            sizeof work->text, length)
        : CP_SIM_READ_FAILED;
}

/* A run without a result can leave a part of its series. It helps to find the
 * cause, but it is not a result. A program that was stopped leaves a part that
 * depends on the load of the computer, so that part is not kept. */
static bool finish_failed_run(CpSystemWork *work, CpSimReport *report,
                              size_t run)
{
    const CpSimReason reason = work->step.reason;
    size_t length = 0U;
    cp_sim_stop(report, run, reason, work->step.detail);
    keep_messages(report, run + 1U, &work->step);
    return (bool)((reason != CP_SIM_REASON_NOT_CONVERGED
                   && reason != CP_SIM_REASON_INVALID_VALUE)
        || read_series(work, run, &length) != CP_SIM_READ_OK || length == 0U
        || store_series(work, report, run, "partial_series", length));
}

static bool finish_run(CpSystemWork *work, CpSimReport *report, size_t run)
{
    size_t length = 0U;
    const size_t index = work->test_of[report->runs[run].test];
    const CpSystemMeasure *measure = &work->scenario.tests[index].measure;
    const CpSimRead read = read_series(work, run, &length);
    if (read != CP_SIM_READ_OK) {
        cp_sim_stop(report, run, read == CP_SIM_READ_LIMIT
            ? CP_SIM_REASON_OUTPUT_LIMIT : CP_SIM_REASON_TOOL_FAILURE,
            "The series of the run cannot be read.");
        return true;
    }
    const CpSystemSeriesInput input = {work->scenario.ports,
        work->scenario.port_count, work->scenario.solver.stop_steps,
        work->text, length};
    cp_system_measure(measure, work->binding.tests[index].steady, &input,
                      &work->series, &work->value);
    cp_system_report_value(report, run, measure, &work->value);
    return store_series(work, report, run, "series", length);
}

/* The series of all runs have one limit. A build for tests can have a smaller
 * limit, because 256 MiB are too much for a test. */
static bool evidence_is_full(const CpSystemWork *work)
{
    unsigned long long limit = (unsigned long long)CP_SYSTEM_MAX_EVIDENCE_BYTES;
#ifdef COPPERLINE_TEST_FAULTS
    char text[CP_NAME_CAP];
    int64_t value = 0;
    if (cp_platform_env_get("COPPERLINE_TEST_EVIDENCE_BYTES", text, sizeof text)
            == CP_ENV_OK
        && cp_sim_decimal_parse(text, strlen(text), 0, &value)
            == CP_SIM_DECIMAL_OK
        && value >= 0) {
        limit = (unsigned long long)value;
    }
#endif
    return (bool)(work->stored > limit);
}

/* False only if the evidence cannot be complete. A run without a result has a
 * reason, and the next run starts. */
static bool do_run(CpSystemWork *work, CpSimReport *report, size_t run)
{
    CpOmcOverride overrides[CP_SYSTEM_MAX_PARAMETERS];
    const size_t index = work->test_of[report->runs[run].test];
    CpError error;
    cp_error_clear(&error);
    cp_zero_bytes(overrides, sizeof overrides);
    if (index >= work->scenario.test_count) {
        return true;
    }
    const CpSystemTest *test = &work->scenario.tests[index];
    if (evidence_is_full(work)) {
        cp_sim_stop(report, run, CP_SIM_REASON_OUTPUT_LIMIT,
                    "The series of the runs before this run are larger than the limit for one report.");
        return true;
    }
    if (!set_overrides(test, &report->runs[run], overrides)) {
        cp_sim_stop(report, run, CP_SIM_REASON_INVALID_VALUE,
                    "A parameter of the test has no value in this corner.");
        return true;
    }
    if (!cp_omc_run(&work->omc, run + 1U, overrides, test->parameter_count,
                    &work->step, &error)) {
        cp_sim_stop(report, run, CP_SIM_REASON_TOOL_FAILURE, error.message);
        return true;
    }
    return work->step.reason == CP_SIM_REASON_NONE
        ? finish_run(work, report, run)
        : finish_failed_run(work, report, run);
}

static bool do_runs(CpSystemWork *work, CpSimReport *report)
{
    for (size_t i = 0U; i < report->run_count; ++i) {
        if (is_open(&report->runs[i]) && !do_run(work, report, i)) {
            return false;
        }
    }
    return true;
}

/* A model that cannot be compiled is a result of the report: each run gets the
 * reason, and the messages of the compiler are evidence. */
static bool use_model(CpSystemWork *work, CpSimReport *report)
{
    if (!cp_omc_open(&work->omc, &report->error)) {
        return internal(&report->error, "simulator_failed",
                        "OpenModelica cannot be started.");
    }
    if (!cp_copy(report->solver_version, sizeof report->solver_version,
                 work->omc.version)
        || !cp_copy(report->solver_path, sizeof report->solver_path,
                    work->omc.tool.path)) {
        return internal(&report->error, "limit_exceeded",
                        "The path of the simulator is too long.");
    }
    if (!has_open_run(report)) {
        return (bool)(cp_sim_add_note(report, "not_compiled",
                "No run can start, so OpenModelica did not compile the model, and the ports were not compared with its variables.")
            || internal(&report->error, "limit_exceeded",
                        "The report has too many notes."));
    }
    if (!compile(work, report)) {
        return false;
    }
    if (work->step.reason != CP_SIM_REASON_NONE) {
        stop_open_runs(report, work->step.reason, work->step.detail);
        keep_messages(report, 0U, &work->step);
        return true;
    }
    return (bool)(check_variables(work, &report->error)
                  && do_runs(work, report));
}

static bool simulate(CpSystemWork *work, CpSimReport *report)
{
    CpError error;
    cp_error_clear(&error);
    const bool good = use_model(work, report);
    const bool closed = cp_omc_close(&work->omc, &error);
    if (!closed && report->error.status == CP_STATUS_OK) {
        report->error = error;
    }
    return (bool)(good && (closed
        || internal(&report->error, "cleanup_failed",
                    "The private directory of OpenModelica cannot be closed.")));
}

/* Report */

/* A model that cannot be compiled is a problem of a tool, and not a limit that
 * is not met. */
static CpStatus conclude(CpSimReport *report)
{
    const CpStatus status = cp_sim_conclude(report);
    if (status != CP_STATUS_GATE) {
        return status;
    }
    bool compile_error = false;
    for (size_t i = 0U; i < report->run_count; ++i) {
        if (report->runs[i].state == CP_EVIDENCE_FAIL) {
            return status;
        }
        compile_error = (bool)(compile_error
            || report->runs[i].reason == CP_SIM_REASON_COMPILE_ERROR);
    }
    return compile_error ? CP_STATUS_TOOL : status;
}

/* No file exists after an error, so the report names none. */
static CpStatus fail(CpSimReport *report)
{
    (void)internal(&report->error, "internal",
                   "The simulation did not finish.");
    report->output[0] = '\0';
    for (size_t i = 0U; i < report->run_count; ++i) {
        report->runs[i].file_count = 0U;
    }
    return cp_sim_conclude(report);
}

static bool publish(CpSystemWork *work, CpSimReport *report)
{
    CpSink sink;
    cp_sink_buffer(&sink, work->text, sizeof work->text);
    if (!cp_sim_report_write(report, &sink) || cp_sink_overflowed(&sink)) {
        return internal(&report->error, "report_failed",
                        "The report cannot be written.");
    }
    return (bool)((cp_sim_stage_store(&work->output, report_file,
                                      work->text, sink.len, &report->error)
                   && cp_sim_stage_publish(&work->output, &report->error))
                  || internal(&report->error, "publish_failed",
                              "The output directory cannot be published."));
}

static CpStatus produce(const CpSystemRequest *request, CpSystemWork *work,
                        CpSimReport *report)
{
    CpError error;
    CpStatus status = CP_STATUS_INTERNAL;
    cp_error_clear(&error);
    if (!cp_sim_stage_output(&work->output, request->output, NULL,
                             &report->error)) {
        return fail(report);
    }
    bool good = (bool)(simulate(work, report)
        && (cp_copy(report->output, sizeof report->output, request->output)
            || internal(&report->error, "limit_exceeded",
                        "The path of the output is too long.")));
    if (good) {
        status = conclude(report);
        good = publish(work, report);
    }
    if (!cp_sim_stage_close(&work->output, &error)) {
        if (report->error.status == CP_STATUS_OK) {
            report->error = error;
        }
        good = false;
    }
    return good ? status : fail(report);
}

CpStatus cp_system_simulate(const CpSystemRequest *request, CpSystemWork *work,
                            CpSimReport *report)
{
    if (report == NULL) {
        return CP_STATUS_INTERNAL;
    }
    cp_sim_report_reset(report, cp_system_operation, cp_system_solver);
    if (request == NULL || work == NULL || request->scenario == NULL
        || request->output == NULL) {
        return fail(report);
    }
    cp_zero_bytes(work, sizeof *work);
    if (!cp_system_inputs(request->scenario, work, &report->error)) {
        return fail(report);
    }
    const CpSystemReportInput input = {&work->scenario, &work->binding,
        &work->requirements.requirements, &work->current, work->file,
        work->digest};
    if (!cp_system_report_fill(report, &input, work->test_of,
                               &report->error)) {
        return fail(report);
    }
    return produce(request, work, report);
}
