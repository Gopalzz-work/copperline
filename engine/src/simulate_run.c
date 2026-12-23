#include "simulate.h"
#include "spice_syntax.h"
#include "text.h"

/* One start of ngspice for one run. The result file decides: ngspice can end
 * with 0 without a result. The log only names the cause. */

typedef struct {
    char deck[CP_NAME_CAP];
    char raw[CP_NAME_CAP];
    char log[CP_NAME_CAP];
} Names;

static bool internal(CpSimulation *s, const char *message)
{
    if (s->report.error.status == CP_STATUS_OK) {
        cp_error_set(&s->report.error, CP_STATUS_INTERNAL, "internal",
            "simulation_failed", message,
            "Report this defect with the command that you used.");
    }
    return false;
}

/* Text of ngspice */

static char lower(char c)
{
    return (char)(c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c);
}

/* needle is in lower case. */
static bool text_at(const char *text, size_t length, size_t at, // NOLINT(bugprone-easily-swappable-parameters)
                    const char *needle)
{
    size_t k = 0U;
    while (needle[k] != '\0' && at + k < length
           && lower(text[at + k]) == needle[k]) {
        k++;
    }
    return (bool)(needle[k] == '\0');
}

/* Return the position in text after from, or length. */
static size_t find_from(const char *text, size_t length, size_t from, // NOLINT(bugprone-easily-swappable-parameters)
                        const char *needle)
{
    size_t at = from;
    while (at < length && !text_at(text, length, at, needle)) {
        at++;
    }
    return at;
}

static size_t find_text(const char *text, size_t length, const char *needle)
{
    return find_from(text, length, 0U, needle);
}

static size_t line_start(const char *text, size_t at)
{
    while (at > 0U && text[at - 1U] != '\n') {
        at--;
    }
    return at;
}

static size_t line_end(const char *text, size_t length, size_t at) // NOLINT(bugprone-easily-swappable-parameters)
{
    while (at < length && text[at] != '\n') {
        at++;
    }
    return at;
}

/* The position after the next line that starts with a text, or length. */
static size_t after_line(const char *text, size_t length, size_t from, // NOLINT(bugprone-easily-swappable-parameters)
                         const char *start)
{
    size_t at = find_from(text, length, from, start);
    while (at < length && line_start(text, at) != at) {
        at = find_from(text, length, at + 1U, start);
    }
    at = line_end(text, length, at);
    return at < length ? at + 1U : length;
}

/* True for a line that has only a name without a space, spaces, and a
 * number. */
static bool is_row(const char *text, size_t length, size_t at) // NOLINT(bugprone-easily-swappable-parameters)
{
    static const char digits[] = "0123456789+-.einaf";
    const size_t end = line_end(text, length, at);
    const size_t start = at;
    while (at < end && text[at] != ' ' && text[at] != '\t') {
        at++;
    }
    const size_t name = at;
    while (at < end && text[at] == ' ') {
        at++;
    }
    const size_t number = at;
    while (at < end && cp_spice_in_list(digits, text[at])) {
        at++;
    }
    const size_t last = at;
    while (at < end && text[at] == '\r') {
        at++;
    }
    return (bool)(name > start && number > name && last > number && at == end);
}

/* The table of the node voltages at the start of a transient analysis. */
typedef struct {
    size_t start;
    size_t end;
} Table;

/* The table ends with an empty line. */
static Table find_table(const char *text, size_t length)
{
    const size_t title = after_line(text, length, 0U,
                                    "initial transient solution");
    Table table = {after_line(text, length, title, "---- "), 0U};
    table.end = table.start;
    while (table.end < length && text[table.end] != '\n'
           && text[table.end] != '\r') {
        table.end = line_end(text, length, table.end) + 1U;
    }
    return table;
}

/* Find a message of ngspice. A row of the table is not one, because a node can
 * have each name, for example removed. A message between the rows is not a row.
 * The line with the path of the result file is not a message, because a
 * directory can have each name. */
static size_t find_message(const char *text, size_t length, const char *needle)
{
    static const char path[] = "ascii raw file \"";
    const Table table = find_table(text, length);
    size_t at = find_text(text, length, needle);
    while (at < length) {
        const size_t line = line_start(text, at);
        const bool row = (bool)(line >= table.start && line < table.end
                                && is_row(text, length, line));
        if (!row && !text_at(text, length, line, path)) {
            return at;
        }
        at = find_from(text, length, line_end(text, length, at), needle);
    }
    return length;
}

/* True for a character that can be directly before a / of a division. */
static bool ends_operand(char c)
{
    const char folded = lower(c);
    return (bool)((folded >= 'a' && folded <= 'z') || (c >= '0' && c <= '9')
                  || (c != '\0' && cp_spice_in_list("_)}]", c)));
}

static bool is_slash(char c)
{
    return (bool)(c == '/' || c == '\\');
}

/* True at the start of an absolute path: /a, \\a or C:\a. before is the
 * character before the position. */
static bool starts_path(const char *text, size_t length, size_t at, char before) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (at + 1U >= length || ends_operand(before)) {
        return false;
    }
    if (is_slash(text[at])) {
        return (bool)(text[at + 1U] > ' ');
    }
    return (bool)(at + 2U < length && lower(text[at]) >= 'a'
                  && lower(text[at]) <= 'z' && text[at + 1U] == ':'
                  && is_slash(text[at + 2U]));
}

/* The end of a path. A directory can have a space in its name, so the path goes
 * on to the last / or \ of the line, and then to the end of that word. */
static size_t path_end(const char *text, size_t length, size_t at) // NOLINT(bugprone-easily-swappable-parameters)
{
    const size_t end = line_end(text, length, at);
    size_t last = at;
    for (size_t i = at; i < end; ++i) {
        last = is_slash(text[i]) ? i : last;
    }
    while (last < end && text[last] > ' '
           && !cp_spice_in_list("\"'),;", text[last])) {
        last++;
    }
    return last;
}

/* The line at a position, without the paths in it, because the report has no
 * private path. */
static void take_line(const char *text, size_t length, size_t at, // NOLINT(bugprone-easily-swappable-parameters)
                      char out[CP_SIM_DETAIL_CAP])
{
    const size_t end = line_end(text, length, at);
    size_t i = line_start(text, at);
    CpText detail;
    cp_text_init(&detail, out, CP_SIM_DETAIL_CAP);
    char before = ' ';
    while (i < end && detail.len + 1U < (size_t)CP_SIM_DETAIL_CAP) {
        if (starts_path(text, length, i, before)) {
            cp_text_add(&detail, "(path)");
            i = path_end(text, length, i);
            before = '_';
            continue;
        }
        before = text[i];
        if (text[i] >= ' ' && text[i] <= '~') {
            cp_text_char(&detail, text[i]);
        }
        i++;
    }
    if (out[0] == '\0') {
        (void)cp_copy(out, CP_SIM_DETAIL_CAP,
            "ngspice printed a message that has no readable text. Read its log.");
    }
}

/* final is true if the text always means that the analysis has no result.
 * Without it, a later method of ngspice can still find the result. */
typedef struct {
    const char *text;
    CpSimReason reason;
    bool final;
} Marker;

static const Marker markers[] = {
    {"unknown subckt", CP_SIM_REASON_MISSING_MODEL, true},
    {"can't find model", CP_SIM_REASON_MISSING_MODEL, true},
    {"unable to find definition of model", CP_SIM_REASON_MISSING_MODEL, true},
    {"unable to find definition of given model", CP_SIM_REASON_MISSING_MODEL,
     true},
    {"could not find a valid modelname", CP_SIM_REASON_MISSING_MODEL, true},
    {"timestep too small", CP_SIM_REASON_NOT_CONVERGED, true},
    /* After this, ngspice can give the state of a short transient analysis
     * as the operating point, and it ends with 0. */
    {"source stepping failed", CP_SIM_REASON_NOT_CONVERGED, true},
    {"could not be simulated successfully", CP_SIM_REASON_NOT_CONVERGED, true},
    {"no convergence", CP_SIM_REASON_NOT_CONVERGED, true},
    {"iteration limit", CP_SIM_REASON_NOT_CONVERGED, true},
    /* ngspice 42 ends with 0 after these texts, but it did not use the model
     * as it is written: it dropped a line or a parameter, or it used another
     * value. The texts are those of the program for all permitted models. */
    {"ignor", CP_SIM_REASON_UNSUPPORTED, true},
    {" set to ", CP_SIM_REASON_UNSUPPORTED, true},
    {"reset to ", CP_SIM_REASON_UNSUPPORTED, true},
    {"changed to ", CP_SIM_REASON_UNSUPPORTED, true},
    {"increased to ", CP_SIM_REASON_UNSUPPORTED, true},
    {"limited to ", CP_SIM_REASON_UNSUPPORTED, true},
    {"clamped to ", CP_SIM_REASON_UNSUPPORTED, true},
    {"effect disabled", CP_SIM_REASON_UNSUPPORTED, true},
    {"skipped", CP_SIM_REASON_UNSUPPORTED, true},
    {"removed", CP_SIM_REASON_UNSUPPORTED, true},
    {"replaced", CP_SIM_REASON_UNSUPPORTED, true},
    {"overwrit", CP_SIM_REASON_UNSUPPORTED, true},
    {"will override", CP_SIM_REASON_UNSUPPORTED, true},
    {"already exists", CP_SIM_REASON_UNSUPPORTED, true},
    {"implicitly", CP_SIM_REASON_UNSUPPORTED, true},
    {"is used.", CP_SIM_REASON_UNSUPPORTED, true},
    {"not supported", CP_SIM_REASON_UNSUPPORTED, true},
    {"not yet implemented", CP_SIM_REASON_UNSUPPORTED, true},
    {"could not be set up", CP_SIM_REASON_UNSUPPORTED, true},
    {"unknown parameter", CP_SIM_REASON_UNSUPPORTED, true},
    {"unrecognized parameter", CP_SIM_REASON_UNSUPPORTED, true},
    {"undefined parameter", CP_SIM_REASON_UNSUPPORTED, true},
    {"no such function", CP_SIM_REASON_UNSUPPORTED, true},
    {"unknown device type", CP_SIM_REASON_UNSUPPORTED, true},
    {"singular matrix", CP_SIM_REASON_NOT_CONVERGED, false},
    {"gmin stepping failed", CP_SIM_REASON_NOT_CONVERGED, false}};

/* Find the first text of the table that the log has. */
static const Marker *find_marker(const char *log, size_t length, // NOLINT(bugprone-easily-swappable-parameters)
                                 bool final_only,
                                 char detail[CP_SIM_DETAIL_CAP])
{
    detail[0] = '\0';
    for (size_t i = 0U; i < sizeof markers / sizeof markers[0]; ++i) {
        const size_t at = find_message(log, length, markers[i].text);
        if (at < length && (markers[i].final || !final_only)) {
            take_line(log, length, at, detail);
            return &markers[i];
        }
    }
    return NULL;
}

/* The cause of a run without a result. */
static CpSimReason find_cause(const char *log, size_t length, // NOLINT(bugprone-easily-swappable-parameters)
                              CpSimReason otherwise,
                              char detail[CP_SIM_DETAIL_CAP])
{
    const Marker *marker = find_marker(log, length, false, detail);
    if (marker != NULL) {
        return marker->reason;
    }
    const size_t at = find_message(log, length, "error");
    if (at < length) {
        take_line(log, length, at, detail);
    }
    return otherwise;
}

/* Solver */

static bool tool_error(CpSimulation *s, CpStatus status, const char *reason, // NOLINT(bugprone-easily-swappable-parameters)
                       const char *message)
{
    if (s->report.error.status == CP_STATUS_OK) {
        cp_error_set(&s->report.error, status,
            status == CP_STATUS_TIMEOUT ? "timeout" : "environment", reason,
            message,
            "Install ngspice, or set COPPERLINE_NGSPICE to the absolute path of its console program.");
    }
    return false;
}

/* The program prints "ngspice-42", and later versions "ngspice-46+". */
static bool read_version(CpSimulation *s)
{
    static const char name[] = "ngspice-";
    const CpSimTool *tool = &s->tool;
    char *out = s->report.solver_version;
    const size_t start = find_text(tool->print, tool->print_length, name)
        + sizeof name - 1U;
    size_t used = 0U;
    unsigned number = 0U;
    for (size_t i = start; i < tool->print_length && used < 16U
         && ((tool->print[i] >= '0' && tool->print[i] <= '9')
             || tool->print[i] == '.' || tool->print[i] == '+'); ++i) {
        out[used] = tool->print[i];
        used++;
    }
    out[used] = '\0';
    for (size_t i = 0U; i < 4U && out[i] >= '0' && out[i] <= '9'; ++i) {
        number = number * 10U + (unsigned)(out[i] - '0');
    }
    if (number == 0U) {
        return tool_error(s, CP_STATUS_ENV, "invalid_simulator",
                          "The program does not state a version of ngspice.");
    }
    return (bool)(number == (unsigned)CP_SIMULATE_TESTED_NGSPICE
        || cp_sim_add_note(&s->report, "solver_version_not_tested",
            "Copperline is tested with ngspice 42. Another version can give other values and other messages."));
}

/* ngspice reads start files from the directory of its scripts and from the
 * home directory, and it runs each command in them. The variable names a
 * directory that does not exist, and the option -n skips the other file. */
bool cp_simulate_environment(CpSimulation *s)
{
    CpError *error = &s->report.error;
    char scripts[CP_PATH_CAP];
    return (bool)(cp_sim_stage_path(&s->stage, "no-scripts", scripts, error)
        && cp_sim_env_set(&s->environment, "SPICE_SCRIPTS", scripts, error)
        && cp_sim_env_set(&s->environment, "SPICE_LIB_DIR", NULL, error)
        && cp_sim_env_set(&s->environment, "SPICE_ASCIIRAWFILE", "1", error)
        && cp_sim_env_set(&s->environment, "LC_ALL", "C", error));
}

bool cp_simulate_solver(CpSimulation *s)
{
    /* The other program of Windows opens a window. */
    const char *program = cp_platform_is_absolute("C:\\") ? "ngspice_con"
                                                          : "ngspice";
    if (!cp_sim_tool_find(&s->tool, "COPPERLINE_NGSPICE", program,
                          &s->report.error)) {
        return false;
    }
    (void)cp_copy(s->report.solver_path, sizeof s->report.solver_path,
                  s->tool.path);
    const char *const argv[] = {s->tool.path, "--version", NULL};
    const CpSpawnResult result = cp_sim_tool_run(&s->tool, argv,
                                                 s->project_root);
    if (result == CP_SPAWN_TIMEOUT) {
        return tool_error(s, CP_STATUS_TIMEOUT, "simulator_timeout",
                          "ngspice did not state its version in time.");
    }
    return result == CP_SPAWN_OK ? read_version(s)
        : tool_error(s, CP_STATUS_ENV, "invalid_simulator",
                     "ngspice cannot be started, or it does not state its version.");
}

/* Files of a run */

static bool make_name(char out[CP_NAME_CAP], size_t run, const char *end)
{
    CpText text;
    cp_text_init(&text, out, CP_NAME_CAP);
    /* Three digits, so that the names are in the order of the runs. */
    cp_text_add(&text, run + 1U < 10U ? "run-00"
                                      : (run + 1U < 100U ? "run-0" : "run-"));
    cp_text_uint(&text, (unsigned long long)run + 1ULL);
    cp_text_add(&text, end);
    return (bool)!text.failed;
}

/* Keep a file of ngspice with its hash. A file that is too large to read is
 * removed, so that each file of the evidence has a hash. */
static bool keep_file(CpSimulation *s, size_t run, const char *role, // NOLINT(bugprone-easily-swappable-parameters)
                      const char *name, char *text, size_t cap, size_t *length,
                      CpSimRead *status)
{
    CpSimFile file;
    *status = cp_sim_stage_read(&s->stage, name, text, cap, length);
    if (*status == CP_SIM_READ_OK) {
        return (bool)((cp_sim_file_make(&file, role, name, text, *length)
                       && cp_sim_add_file(&s->report.runs[run], &file))
                      || internal(s, "A file of a run cannot be recorded."));
    }
    text[0] = '\0';
    *length = 0U;
    return (bool)(*status == CP_SIM_READ_MISSING
                  || cp_platform_unlink_at(&s->stage.root, name)
                  || internal(s, "A file of ngspice cannot be read or removed."));
}

/* Result */

static void stop(CpSimulation *s, size_t run, CpSimReason reason,
                 const char *detail)
{
    cp_sim_stop(&s->report, run, reason, detail);
}

/* True if ngspice ended by itself with 0. */
static bool ended(CpSimulation *s, size_t run, CpSpawnResult result, // NOLINT(bugprone-easily-swappable-parameters)
                  size_t log_length)
{
    char detail[CP_SIM_DETAIL_CAP];
    switch (result) {
    case CP_SPAWN_OK:
        return true;
    case CP_SPAWN_EXIT: {
        const CpSimReason reason = find_cause(s->log, log_length,
            CP_SIM_REASON_TOOL_FAILURE, detail);
        stop(s, run, reason, detail[0] != '\0' ? detail
            : "ngspice ended with an error. Read its log.");
        return false;
    }
    case CP_SPAWN_TIMEOUT:
        stop(s, run, CP_SIM_REASON_TIMEOUT,
             "ngspice did not end before the time limit.");
        return false;
    case CP_SPAWN_TOO_LARGE:
        stop(s, run, CP_SIM_REASON_OUTPUT_LIMIT,
             "ngspice printed more text than the documented limit.");
        return false;
    case CP_SPAWN_FAILED:
    default:
        stop(s, run, CP_SIM_REASON_TOOL_FAILURE,
             "ngspice cannot be started or controlled.");
        return false;
    }
}

/* The log can refuse a result, so Copperline must read all of it. The other
 * ends of the program already have a reason. */
static bool log_present(CpSimulation *s, size_t run, CpSpawnResult result, // NOLINT(bugprone-easily-swappable-parameters)
                        CpSimRead status)
{
    if (status == CP_SIM_READ_OK
        || (result != CP_SPAWN_OK && result != CP_SPAWN_EXIT)) {
        return true;
    }
    if (status == CP_SIM_READ_LIMIT) {
        stop(s, run, CP_SIM_REASON_OUTPUT_LIMIT,
             "The log of ngspice is larger than the documented limit.");
    } else {
        stop(s, run, CP_SIM_REASON_TOOL_FAILURE,
             "ngspice wrote no log, or the log cannot be read.");
    }
    return false;
}

static bool raw_present(CpSimulation *s, size_t run, CpSimRead status, // NOLINT(bugprone-easily-swappable-parameters)
                        size_t log_length)
{
    char detail[CP_SIM_DETAIL_CAP];
    if (status == CP_SIM_READ_OK) {
        return true;
    }
    if (status == CP_SIM_READ_LIMIT) {
        stop(s, run, CP_SIM_REASON_OUTPUT_LIMIT,
             "The result file is larger than the documented limit.");
        return false;
    }
    const CpSimReason reason = find_cause(s->log, log_length,
        CP_SIM_REASON_TOOL_FAILURE, detail);
    stop(s, run, reason, detail[0] != '\0' ? detail
        : "ngspice ended without an error, but it wrote no result file.");
    return false;
}

static bool wave_ok(CpSimulation *s, size_t run, CpRawStatus status, // NOLINT(bugprone-easily-swappable-parameters)
                    size_t log_length)
{
    char detail[CP_SIM_DETAIL_CAP];
    CpSimReason reason = CP_SIM_REASON_TOOL_FAILURE;
    const char *text = "The result file of ngspice is damaged.";
    switch (status) {
    case CP_RAW_OK:
        return true;
    case CP_RAW_EMPTY:
        reason = find_cause(s->log, log_length, CP_SIM_REASON_NOT_CONVERGED,
                            detail);
        text = detail[0] != '\0' ? detail : "The analysis gave no point.";
        break;
    case CP_RAW_MISSING_VARIABLE:
        text = "The result file does not have the measured variable.";
        break;
    case CP_RAW_LIMIT:
        reason = CP_SIM_REASON_OUTPUT_LIMIT;
        text = "The result has more points than the documented limit.";
        break;
    case CP_RAW_NOT_FINITE:
        reason = CP_SIM_REASON_INVALID_VALUE;
        text = "The result has a value that is not a finite number.";
        break;
    case CP_RAW_MALFORMED:
    default:
        break;
    }
    stop(s, run, reason, text);
    return false;
}

/* ngspice can end with 0 and write a plausible value after its solver failed.
 * So the log can refuse a complete result, and never accept one. */
static bool log_ok(CpSimulation *s, size_t run, size_t log_length) // NOLINT(bugprone-easily-swappable-parameters)
{
    char detail[CP_SIM_DETAIL_CAP];
    const Marker *marker = find_marker(s->log, log_length, true, detail);
    if (marker != NULL) {
        stop(s, run, marker->reason, detail);
    }
    return (bool)(marker == NULL);
}

/* The result reaches the end of the analysis, also if the measurement needs
 * only its start. The last time is not exact. */
static bool wave_complete(CpSimulation *s, size_t run, // NOLINT(bugprone-easily-swappable-parameters)
                          double end)
{
    const CpSpiceWave *w = &s->wave;
    if (w->count > 0U && w->x[w->count - 1U] >= end * (1.0 - 1e-6)) {
        return true;
    }
    stop(s, run, CP_SIM_REASON_NOT_CONVERGED,
         "The result ends before the end of the analysis.");
    return false;
}

/* The end of the analysis: a time, a frequency, or 0. */
static double last_x(const CpBenchTest *test, const CpSimRun *run)
{
    double value = 0.0;
    return cp_bench_value(&test->stop, run, &value) ? value : 0.0;
}

static CpSpiceMeasure measure_of(const CpBenchTest *test, const CpSimRun *run)
{
    const CpBenchMeasure *m = &test->measure;
    CpSpiceMeasure out = {m->function, m->rising, 0.0, 0.0, 0.0, 0.0, 0.0};
    (void)cp_bench_value(&m->level, run, &out.level);
    (void)cp_bench_value(&m->to_level, run, &out.to_level);
    (void)cp_bench_value(&m->at, run, &out.at);
    if (test->analysis == CP_BENCH_AC) {
        (void)cp_bench_value(&test->start, run, &out.start);
    } else {
        (void)cp_bench_value(&m->start, run, &out.start);
    }
    if (test->analysis == CP_BENCH_AC
        || !cp_bench_value(&m->stop, run, &out.stop)) {
        out.stop = last_x(test, run);
    }
    return out;
}

/* An event that is before a step of the test does not show the effect of this
 * step, but the report has its conditions. value is the measured time. */
static bool event_after_steps(const CpSimulation *s, const CpBenchTest *test,
                              const CpSpiceMeasure *measure, double value)
{
    double first = 0.0;
    CpSpiceMeasure start = *measure;
    if (measure->function != CP_BENCH_TIME_TO
        && measure->function != CP_BENCH_TIME_BETWEEN) {
        return true;
    }
    start.function = CP_BENCH_TIME_TO;
    if (measure->function == CP_BENCH_TIME_BETWEEN
        && cp_spice_measure(&s->wave, &start, &first) != CP_MEASURE_OK) {
        return false;
    }
    return cp_bench_steps_begin(test, measure->start + first + value);
}

static void judge(CpSimulation *s, size_t run, const CpBenchTest *test)
{
    double value = 0.0;
    const CpSpiceMeasure measure = measure_of(test, &s->report.runs[run]);
    switch (cp_spice_measure(&s->wave, &measure, &value)) {
    case CP_MEASURE_OK:
        if (event_after_steps(s, test, &measure, value)) {
            cp_sim_judge(&s->report, run, value);
        } else {
            stop(s, run, CP_SIM_REASON_INVALID_VALUE,
                 "The event is before a step of the test, so the step has no effect on the value.");
        }
        break;
    case CP_MEASURE_NO_EVENT:
        cp_sim_event_missing(&s->report, run, value);
        break;
    case CP_MEASURE_SHORT:
        stop(s, run, CP_SIM_REASON_NOT_CONVERGED,
             "The result ends before the end of the analysis.");
        break;
    case CP_MEASURE_INVALID:
    default:
        stop(s, run, CP_SIM_REASON_INVALID_VALUE,
             "The measurement has no value for this result.");
        break;
    }
}

static bool examine(CpSimulation *s, size_t run, const Names *names,
                    CpSpawnResult result)
{
    const CpBenchTest *test = &s->bench.tests[s->report.runs[run].test];
    size_t log_length = 0U;
    size_t raw_length = 0U;
    CpSimRead log_status = CP_SIM_READ_FAILED;
    CpSimRead status = CP_SIM_READ_FAILED;
    CpDeckNames variables;
    if (!keep_file(s, run, "log", names->log, s->log, sizeof s->log,
                   &log_length, &log_status)
        || !keep_file(s, run, "raw", names->raw, s->check->text,
                      sizeof s->check->text, &raw_length, &status)) {
        return false;
    }
    if (!log_present(s, run, result, log_status)
        || !ended(s, run, result, log_length)
        || !raw_present(s, run, status, log_length)) {
        return true;
    }
    if (!cp_deck_names(&s->bench, &s->circuit, test, &variables,
                       &s->report.error)) {
        return internal(s, "The measured variable cannot be named.");
    }
    const CpRawRequest request = {test->analysis, variables.plus,
        variables.has_minus ? variables.minus : NULL};
    if (wave_ok(s, run, cp_spice_raw_read(s->check->text, raw_length, &request,
                                          &s->wave), log_length)
        && log_ok(s, run, log_length)
        && wave_complete(s, run, last_x(test, &s->report.runs[run]))) {
        judge(s, run, test);
    }
    return true;
}

static bool store_deck(CpSimulation *s, size_t run, const char *name)
{
    CpSimFile file;
    CpError *error = &s->report.error;
    size_t length = 0U;
    const CpBenchTest *test = &s->bench.tests[s->report.runs[run].test];
    return (bool)((cp_deck_write(&s->bench, &s->circuit, &s->library, test,
                                 &s->report.runs[run], s->deck, sizeof s->deck,
                                 &length, error)
                   && cp_sim_stage_store(&s->stage, name, s->deck, length,
                                         error)
                   && cp_sim_file_make(&file, "input", name, s->deck, length)
                   && cp_sim_add_file(&s->report.runs[run], &file))
                  || internal(s, "The input of ngspice cannot be written."));
}

bool cp_simulate_run(CpSimulation *s, size_t run)
{
    Names names;
    char deck[CP_PATH_CAP];
    char raw[CP_PATH_CAP];
    char log[CP_PATH_CAP];
    CpError *error = &s->report.error;
    if (cp_sim_tool_expired(&s->tool)) {
        stop(s, run, CP_SIM_REASON_TIMEOUT,
             "The time for all runs is used, so this run did not start.");
        return true;
    }
    if (!make_name(names.deck, run, ".cir") || !make_name(names.raw, run, ".raw")
        || !make_name(names.log, run, ".log")
        || !store_deck(s, run, names.deck)
        || !cp_sim_stage_path(&s->stage, names.deck, deck, error)
        || !cp_sim_stage_path(&s->stage, names.raw, raw, error)
        || !cp_sim_stage_path(&s->stage, names.log, log, error)) {
        return false;
    }
    /* -n: no start file of the user. -b: no terminal. */
    const char *const argv[] = {s->tool.path, "-n", "-b", "-r", raw, "-o", log,
                                deck, NULL};
    return examine(s, run, &names,
                   cp_sim_tool_run(&s->tool, argv, s->project_root));
}
