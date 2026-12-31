#include "library_guard.h"
#include "simulate.h"
#include "text.h"

static const char prefix[] = "ngspice:";

static bool refuse(CpSimulation *s, const char *reason, const char *message) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (s->report.error.status == CP_STATUS_OK) {
        cp_error_set(&s->report.error, CP_STATUS_INPUT, "invalid_input",
            reason, message,
            "Correct the named file, and run the command again. See docs/circuit-simulation.md.");
    }
    return false;
}

static bool refuse_item(CpSimulation *s, const char *reason, // NOLINT(bugprone-easily-swappable-parameters)
                        const char *message, const char *item)
{
    char text[CP_ERROR_CAP];
    CpText out;
    cp_text_init(&out, text, sizeof text);
    cp_text_add(&out, message);
    cp_text_add(&out, " Item: ");
    cp_text_add(&out, item);
    return refuse(s, reason, out.failed ? message : text);
}

/* Inputs */

static bool add_input(CpSimulation *s, const CpSimInput *stated,
                      const char *text, size_t length)
{
    CpSimFile file;
    CpSimInput input = *stated;
    return (bool)((cp_sim_file_make(&file, input.role, input.name, text, length)
                   && cp_copy(input.hash, sizeof input.hash, file.hash)
                   && cp_sim_add_input(&s->report, &input))
                  || refuse(s, "limit_exceeded",
                            "There are too many input files."));
}

/* Read an input file and note its name and its hash. The report has only the
 * last name of the path. */
static bool read_input(CpSimulation *s, const char *path, const char *role, // NOLINT(bugprone-easily-swappable-parameters)
                       size_t limit, size_t *length)
{
    CpSimInput input;
    char canonical[CP_PATH_CAP];
    cp_zero_bytes(&input, sizeof input);
    if (!cp_platform_canonical(canonical, path)
        || cp_path_basename(input.name, canonical) != CP_PATH_NAME_OK
        || !cp_copy(input.role, sizeof input.role, role)
        || cp_project_read_bounded(NULL, canonical, s->text, limit, length)
            != CP_READ_OK) {
        return refuse_item(s, "unreadable_input",
            "An input file cannot be read, or it is too large.", role);
    }
    return add_input(s, &input, s->text, *length);
}

static bool read_bench(CpSimulation *s, const char *path)
{
    char canonical[CP_PATH_CAP];
    size_t length = 0U;
    if (!read_input(s, path, "bench", sizeof s->text - 1U, &length)
        || !cp_bench_read(s->text, length, &s->tree, &s->bench,
                          &s->report.error)) {
        return refuse(s, "invalid_bench", "The test bench cannot be read.");
    }
    return (bool)((cp_copy(s->report.inputs[0].revision,
                           sizeof s->report.inputs[0].revision,
                           s->bench.revision)
                   && cp_platform_canonical(canonical, path)
                   && cp_path_dirname(s->bench_root, canonical))
                  || refuse(s, "unreadable_input",
                            "The directory of the test bench cannot be read."));
}

static bool read_requirements(CpSimulation *s, const char *path)
{
    size_t length = 0U;
    if (!read_input(s, path, "requirements", (size_t)CP_REQ_JSON_MAX_BYTES,
                    &length)) {
        return false;
    }
    const CpRequirementsLoadStatus status = cp_requirements_load_report(
        s->text, length, &s->document, &s->diagnostics);
    if (status != CP_REQ_LOAD_OK) {
        return refuse_item(s, cp_requirements_load_status_name(status),
            "The requirements are not valid. Run 'copperline check requirements' for each problem.",
            s->diagnostics.count > 0U ? s->diagnostics.items[0].detail
                                      : "document");
    }
    return cp_bench_check(&s->bench, &s->document.requirements,
                          &s->report.error)
        ? true : refuse(s, "invalid_bench",
                        "The test bench does not agree with the requirements.");
}

/* A model file is in the directory of the bench or below it. Its hash proves
 * that it is the file that the bench was reviewed with. */
static bool read_model(CpSimulation *s, size_t index)
{
    const CpBenchModel *model = &s->bench.models[index];
    CpSimInput input;
    char path[CP_PATH_CAP];
    size_t length = 0U;
    cp_zero_bytes(&input, sizeof input);
    if (!cp_is_relative_name(model->file)
        || !cp_path_join(path, s->bench_root, model->file)) {
        return refuse_item(s, "invalid_model_path",
            "A model file must be in the directory of the test bench.",
            model->file);
    }
    if (cp_project_read_bounded(s->bench_root, path, s->text,
                                sizeof s->text - 1U, &length) != CP_READ_OK) {
        return refuse_item(s, "unreadable_model",
            "A model file cannot be read, is too large, or is outside the directory of the test bench.",
            model->file);
    }
    if (!cp_copy(input.role, sizeof input.role, "model")
        || !cp_copy(input.name, sizeof input.name, model->file)
        || !cp_copy(input.revision, sizeof input.revision, model->revision)
        || !add_input(s, &input, s->text, length)) {
        return refuse(s, "limit_exceeded", "There are too many model files.");
    }
    if (!cp_text_is(s->report.inputs[s->report.input_count - 1U].hash,
                    model->hash)) {
        return refuse_item(s, "model_changed",
            "The hash of a model file is not the hash that the test bench states. Review the model, and state its new hash.",
            model->file);
    }
    return (bool)(cp_spice_library_add(&s->library, index, s->text, length,
                                       &s->report.error)
                  || refuse_item(s, "malformed_model",
                                 "A model file cannot be used.", model->file));
}

static bool read_inputs(CpSimulation *s, const CpSimulateRequest *request)
{
    if (!read_bench(s, request->bench)
        || !read_requirements(s, request->requirements)) {
        return false;
    }
    cp_spice_library_reset(&s->library);
    for (size_t i = 0U; i < s->bench.model_count; ++i) {
        if (!read_model(s, i)) {
            return false;
        }
    }
    return true;
}

/* Design */

/* The project is a directory, or a file in it. */
static bool find_project(CpSimulation *s, const char *project)
{
    char path[CP_PATH_CAP];
    if (!cp_platform_canonical(path, project)) {
        return refuse(s, "missing_project", "The project does not exist.");
    }
    return (bool)((cp_platform_path_kind(path) == CP_FS_DIR
                       ? cp_copy(s->project_root, sizeof s->project_root, path)
                       : cp_path_dirname(s->project_root, path))
                  || refuse(s, "missing_project",
                            "The project cannot be read."));
}

static size_t text_length(const char *text, size_t cap)
{
    size_t length = 0U;
    while (length < cap && text[length] != '\0') {
        length++;
    }
    return length;
}

static bool add_design(CpSimulation *s)
{
    static const char name[] = "netlist.xml";
    const CpCheckSide *side = &s->check->sides[0];
    const size_t length = text_length(s->check->text, sizeof s->check->text);
    CpSimInput design;
    CpSimInput netlist;
    CpText text;
    cp_zero_bytes(&design, sizeof design);
    cp_zero_bytes(&netlist, sizeof netlist);
    cp_text_init(&text, netlist.revision, sizeof netlist.revision);
    cp_text_add(&text, "KiCad ");
    cp_text_add(&text, s->check->kicad.tool.version);
    return (bool)((cp_copy(design.role, sizeof design.role, "design")
                   && cp_copy(design.name, sizeof design.name, side->project)
                   && cp_copy(design.hash, sizeof design.hash, side->digest)
                   && cp_sim_add_input(&s->report, &design)
                   && cp_copy(netlist.role, sizeof netlist.role, "netlist")
                   && cp_copy(netlist.name, sizeof netlist.name, name)
                   && add_input(s, &netlist, s->check->text, length)
                   && cp_sim_stage_store(&s->stage, name, s->check->text,
                                         length, &s->report.error))
                  || refuse(s, "limit_exceeded",
                            "The design cannot be recorded."));
}

static bool read_design(CpSimulation *s, const CpSimulateRequest *request,
                        CpContext *context)
{
    const CpCheckRequest check = {CP_CHECK_BASELINE, request->project, NULL,
                                  NULL, NULL, false};
    if (cp_check_netlist(&check, context, s->check) != CP_STATUS_OK) {
        s->report.error = s->check->error;
        if (s->report.error.status == CP_STATUS_OK) {
            cp_error_set(&s->report.error, CP_STATUS_INTERNAL, "internal",
                "netlist_failed", "The netlist cannot be read.",
                "Report this defect with the command that you used.");
        }
        return false;
    }
    return (bool)(add_design(s)
        && (cp_deck_bind(&s->bench, &s->check->sides[0].snapshot, &s->library,
                         &s->circuit, &s->report, &s->report.error)
            || refuse(s, "invalid_binding",
                      "The test bench does not agree with the design.")));
}

/* Tests */

/* The tests of the report have the indexes of the tests of the bench. If a part
 * has no usable model, no run starts, and the tolerances have no effect. */
static bool add_test(CpSimulation *s, size_t index)
{
    const CpBenchTest *test = &s->bench.tests[index];
    CpSimTolerance tolerances[CP_SIM_MAX_TOLERANCES];
    const CpSimTestRequest request = {test->id,
        cp_bench_requirement(&s->document.requirements, test->requirement),
        test->method, test->points, tolerances,
        s->circuit.problem[0] == '\0' ? test->tolerance_count : 0U};
    for (size_t i = 0U; i < request.tolerance_count; ++i) {
        if (!cp_deck_tolerance(&s->bench, &s->circuit, test->tolerances[i],
                               &tolerances[i])) {
            return refuse_item(s, "invalid_tolerance",
                "A part of a test has no value that can vary.", test->id);
        }
    }
    if (!cp_sim_add_test(&s->report, &request, &s->report.error)) {
        return refuse_item(s, "invalid_test", "A test cannot be used.",
                           test->id);
    }
    return (bool)(cp_deck_measured(&s->bench, &s->check->sides[0].snapshot,
                      &s->circuit, index, s->report.tests[index].measured_as)
                  || refuse_item(s, "invalid_test",
                                 "The measurement of a test cannot be named.",
                                 test->id));
}

static bool add_tests(CpSimulation *s)
{
    for (size_t i = 0U; i < s->bench.test_count; ++i) {
        if (!add_test(s, i)) {
            return false;
        }
    }
    if (!cp_deck_note_requirements(&s->bench, &s->circuit,
                                   &s->document.requirements, &s->report)) {
        return refuse(s, "invalid_test", "The report has too many notes.");
    }
    return (bool)(cp_sim_add_missing(&s->report, &s->document.requirements,
                                     prefix, &s->report.error)
                  || refuse(s, "invalid_test",
                            "The methods of the requirements cannot be used."));
}

bool cp_simulate_corners(CpSimulation *s)
{
    for (size_t i = 0U; i < s->report.run_count; ++i) {
        if (s->report.runs[i].reason != CP_SIM_REASON_NOT_RUN) {
            continue;
        }
        if (s->circuit.problem[0] != '\0') {
            cp_sim_stop(&s->report, i, s->circuit.reason, s->circuit.problem);
        } else if (!cp_simulate_run(s, i)) {
            return false;
        }
    }
    return true;
}

/* Evidence */

static bool write_failed(CpSimulation *s)
{
    if (s->report.error.status == CP_STATUS_OK) {
        cp_error_set(&s->report.error, CP_STATUS_INTERNAL, "internal",
            "write_failed", "The evidence cannot be written.",
            "Make sure that the disk has space, and run the command again.");
    }
    return false;
}

/* The report is a file of the evidence, and it is also the output of the
 * command. The directory gets its name only when it is complete. */
static bool publish(CpSimulation *s, const char *output)
{
    CpSink sink;
    (void)cp_copy(s->report.output, sizeof s->report.output, output);
    s->status = cp_sim_conclude(&s->report);
    cp_sink_buffer(&sink, s->check->text, sizeof s->check->text);
    if (!cp_sim_report_write(&s->report, &sink) || !cp_sink_flush(&sink)
        || cp_sink_overflowed(&sink)) {
        return write_failed(s);
    }
    return (bool)((cp_sim_stage_store(&s->stage, "report.json", s->check->text,
                                      sink.len, &s->report.error)
                   && cp_sim_stage_publish(&s->stage, &s->report.error))
                  || write_failed(s));
}

static bool is_complete(const CpSimulateRequest *request)
{
    return (bool)(request != NULL && request->project != NULL
                  && request->bench != NULL && request->requirements != NULL
                  && request->output != NULL);
}

/* The simulator and KiCad refuse such a directory too, but without its name. The
 * simulator starts before the check of the design does the complete search. */
static bool check_temporary(CpSimulation *s, CpToolchain *tools)
{
    char temporary[CP_PATH_CAP];
    if (!cp_platform_temp_directory(temporary)
        || !cp_guard_is_inside(s->project_root, temporary)) {
        cp_toolchain_search(tools);
        return cp_sim_temporary_ok(tools, &s->report.error);
    }
    cp_error_set(&s->report.error, CP_STATUS_INPUT, "invalid_input",
        "temporary_in_project",
        "The directory for temporary files is in the project directory.",
        "Set TMPDIR, or TEMP and TMP on Windows, to a directory outside the project.");
    return false;
}

bool cp_simulate_open(const CpSimulateRequest *request, CpContext *context,
                      CpSimulation *s)
{
    cp_sim_report_reset(&s->report, "simulate_circuit", "ngspice");
    cp_sim_env_init(&s->environment);
    s->stage.open = false;
    s->status = CP_STATUS_INTERNAL;
    return (bool)(is_complete(request) && context != NULL && s->check != NULL
        && read_inputs(s, request)
        && find_project(s, request->project)
        && check_temporary(s, &context->toolchain) && cp_simulate_solver(s)
        && cp_sim_stage_output(&s->stage, request->output, s->project_root,
                               &context->toolchain, &s->report.error)
        && read_design(s, request, context) && add_tests(s)
        && cp_simulate_environment(s));
}

CpStatus cp_simulate_close(const CpSimulateRequest *request, CpSimulation *s,
                           bool good)
{
    const bool stored = (bool)(good && publish(s, request->output));
    const bool restored = cp_sim_env_restore(&s->environment,
                                             &s->report.error);
    const bool closed = cp_sim_stage_close(&s->stage, &s->report.error);
    if (!stored || !restored || !closed) {
        (void)write_failed(s);
        (void)cp_copy(s->report.output, sizeof s->report.output, "");
        s->status = cp_sim_conclude(&s->report);
    }
    return s->status;
}

CpStatus cp_simulate_circuit(const CpSimulateRequest *request,
                             CpContext *context, CpSimulation *s)
{
    if (s == NULL || !is_complete(request)) {
        return CP_STATUS_INTERNAL;
    }
    const bool good = (bool)(cp_simulate_open(request, context, s)
                             && cp_simulate_corners(s));
    return cp_simulate_close(request, s, good);
}
