#include "system_omc.h"
#include <string.h>
#include "sim_decimal.h"
#include "text.h"

enum {
    MAX_LINES = 65536,
    /* The number of the signal for a file above the limit of the system. */
    SIGNAL_FILE_SIZE = 25,
    SIGNAL_BASE = 128,
    SIGNAL_LAST = 192,
    MAX_RUN_NUMBER = 9999
};

static const char source_name[] = "model.mo";
static const char script_name[] = "build.mos";
/* No name of a model can have a hyphen, so no file of omc has this name. */
static const char library_name[] = "no-library";

static bool refuse(CpError *error, const char *reason, const char *message) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (error->status == CP_STATUS_OK) {
        cp_error_set(error, CP_STATUS_INPUT, "invalid_input", reason, message,
                     "Correct the scenario and run the command again.");
    }
    return false;
}

static bool internal(CpError *error, const char *reason, const char *message) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (error->status == CP_STATUS_OK) {
        cp_error_set(error, CP_STATUS_INTERNAL, "internal", reason, message,
            "Check the space and the permissions of the directory for temporary files, and run the command again.");
    }
    return false;
}

/* Names and numbers. The scenario reader checks them too. This check is the
 * last one before a text becomes a part of a program. */

static bool is_digit(char c)
{
    return (bool)(c >= '0' && c <= '9');
}

static bool is_letter(char c)
{
    return (bool)((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
                  || c == '_');
}

static size_t skip_digits(const char *text, size_t at)
{
    size_t i = at;
    while (is_digit(text[i])) {
        i++;
    }
    return i;
}

/* Return the position after an identifier, or at if there is none. */
static size_t skip_identifier(const char *text, size_t at)
{
    size_t i = at;
    if (!is_letter(text[i])) {
        return at;
    }
    while (is_letter(text[i]) || is_digit(text[i])) {
        i++;
    }
    return i;
}

static bool valid_model(const char *name)
{
    if (name == NULL) {
        return false;
    }
    const size_t end = skip_identifier(name, 0U);
    return (bool)(end > 0U && end < (size_t)CP_OMC_NAME_CAP
                  && name[end] == '\0');
}

/* Return the position after one part a or a[1], or at for another text. */
static size_t skip_part(const char *text, size_t at)
{
    const size_t end = skip_identifier(text, at);
    if (end == at || text[end] != '[') {
        return end;
    }
    const size_t close = skip_digits(text, end + 1U);
    return close > end + 1U && text[close] == ']' ? close + 1U : at;
}

static bool valid_variable(const char *name)
{
    size_t at = 0U;
    if (name == NULL) {
        return false;
    }
    while (at < (size_t)CP_NAME_CAP) {
        const size_t end = skip_part(name, at);
        if (end == at || end >= (size_t)CP_NAME_CAP) {
            return false;
        }
        if (name[end] != '.') {
            return (bool)(name[end] == '\0');
        }
        at = end + 1U;
    }
    return false;
}

static size_t skip_exponent(const char *text, size_t at)
{
    if (text[at] != 'e' && text[at] != 'E') {
        return at;
    }
    const size_t sign = text[at + 1U] == '-' || text[at + 1U] == '+' ? 1U : 0U;
    const size_t end = skip_digits(text, at + 1U + sign);
    return end > at + 1U + sign ? end : at;
}

/* A decimal number without a sign. One digit before the exponent is not 0. */
static bool valid_tolerance(const char *text)
{
    bool positive = false;
    if (text == NULL) {
        return false;
    }
    size_t end = skip_digits(text, 0U);
    const bool whole = (bool)(end > 0U);
    if (whole && text[end] == '.') {
        const size_t after = skip_digits(text, end + 1U);
        end = after > end + 1U ? after : end;
    }
    for (size_t i = 0U; i < end; ++i) {
        positive = (bool)(positive || (text[i] >= '1' && text[i] <= '9'));
    }
    end = skip_exponent(text, end);
    return (bool)(whole && positive && end < (size_t)CP_OMC_TOLERANCE_CAP
                  && text[end] == '\0');
}

/* Write the exact value in the SI unit. */
static bool add_quantity(CpText *text, const CpQuantity *value)
{
    char number[CP_SIM_VALUE_CAP];
    if (!cp_sim_override_text(value, number, sizeof number)) {
        return false;
    }
    cp_text_add(text, number);
    return true;
}

/* Script */

static bool is_time(CpUnit unit)
{
    return (bool)(unit == CP_UNIT_NS || unit == CP_UNIT_US
                  || unit == CP_UNIT_MS || unit == CP_UNIT_S);
}

static bool check_build(const CpOmcBuild *build, CpError *error)
{
    if (!valid_model(build->model)) {
        return refuse(error, "invalid_model_name",
                      "The name of the model is not a plain identifier.");
    }
    if (!is_time(build->stop.unit) || build->stop.value_micro <= 0) {
        return refuse(error, "invalid_stop_time",
                      "The stop time must be a time above zero.");
    }
    if (build->intervals == 0U
        || build->intervals > (unsigned)CP_OMC_MAX_INTERVALS
        || !valid_tolerance(build->tolerance)) {
        return refuse(error, "invalid_solver_setting",
            "The number of intervals or the tolerance is not valid.");
    }
    if (build->variable_count == 0U
        || build->variable_count > (size_t)CP_OMC_MAX_VARIABLES) {
        return refuse(error, "invalid_variable",
                      "The number of the variables is not valid.");
    }
    for (size_t i = 0U; i < build->variable_count; ++i) {
        if (!valid_variable(build->variables[i])) {
            return refuse(error, "invalid_variable",
                "A variable is not a path of plain identifiers.");
        }
    }
    return true;
}

/* The filter is a regular expression. A dot in it is each character, so put
 * each character that has a meaning in square brackets. */
static void add_filter(CpText *text, const CpOmcBuild *build)
{
    for (size_t i = 0U; i < build->variable_count; ++i) {
        const char *name = build->variables[i];
        if (i > 0U) {
            cp_text_char(text, '|');
        }
        for (size_t k = 0U; name[k] != '\0'; ++k) {
            const bool special = (bool)(name[k] == '.' || name[k] == '['
                                        || name[k] == ']');
            cp_text_add(text, special ? "[" : "");
            cp_text_char(text, name[k]);
            cp_text_add(text, special ? "]" : "");
        }
    }
}

/* The script gets its directory from the environment, so no path is a part of
 * the program. With the option, omc names each variable whose start value it
 * assumed. The solver ida has no message about a coming removal. */
bool cp_omc_script(const CpOmcBuild *build, char *out, size_t cap,
                   size_t *length, CpError *error)
{
    CpText text;
    if (build == NULL || out == NULL || length == NULL || error == NULL
        || !check_build(build, error)) {
        return false;
    }
    cp_text_init(&text, out, cap);
    cp_text_add(&text, "cd(getEnvironmentVar(\"COPPERLINE_OMC_WORK\"));\n"
                       "setCommandLineOptions(\"-d=initialization\");\n"
                       "loadFile(\"");
    cp_text_add(&text, source_name);
    cp_text_add(&text, "\");\ngetErrorString();\nr := buildModel(");
    cp_text_add(&text, build->model);
    cp_text_add(&text, ", startTime=0, stopTime=");
    const bool known = add_quantity(&text, &build->stop);
    cp_text_add(&text, ", numberOfIntervals=");
    cp_text_uint(&text, build->intervals);
    cp_text_add(&text, ", tolerance=");
    cp_text_add(&text, build->tolerance);
    cp_text_add(&text, ", method=\"ida\", outputFormat=\"csv\","
                       " variableFilter=\"");
    add_filter(&text, build);
    cp_text_add(&text, "\");\ngetErrorString();\n");
    *length = text.len;
    return (bool)((known && !text.failed)
                  || refuse(error, "limit_exceeded",
                            "The names of the variables are too long."));
}

static bool repeated(const CpOmcOverride *overrides, size_t at)
{
    for (size_t i = 0U; i < at; ++i) {
        if (cp_text_is(overrides[i].name, overrides[at].name)) {
            return true;
        }
    }
    return false;
}

/* The line feed after the last line is necessary: OpenModelica ignores a line
 * without it and gives no message. */
bool cp_omc_overrides(const CpOmcOverride *overrides, size_t count, char *out,
                      size_t cap, size_t *length, CpError *error)
{
    CpText text;
    if ((overrides == NULL && count > 0U) || out == NULL || length == NULL
        || error == NULL) {
        return false;
    }
    if (count > (size_t)CP_OMC_MAX_OVERRIDES) {
        return refuse(error, "limit_exceeded",
                      "A run has too many parameters.");
    }
    cp_text_init(&text, out, cap);
    for (size_t i = 0U; i < count; ++i) {
        if (!valid_variable(overrides[i].name) || repeated(overrides, i)) {
            return refuse(error, "invalid_parameter",
                "A parameter is repeated, or it is not a path of plain identifiers.");
        }
        cp_text_add(&text, overrides[i].name);
        cp_text_char(&text, '=');
        if (!add_quantity(&text, &overrides[i].value)) {
            return refuse(error, "invalid_parameter",
                          "A parameter has no known unit.");
        }
        cp_text_char(&text, '\n');
    }
    *length = text.len;
    return (bool)(!text.failed
                  || refuse(error, "limit_exceeded",
                            "The names of the parameters are too long."));
}

/* Texts of the programs */

static bool has_text(const char *text, size_t length, const char *wanted) // NOLINT(bugprone-easily-swappable-parameters)
{
    const size_t size = strlen(wanted);
    for (size_t i = 0U; size <= length && i <= length - size; ++i) {
        if (strncmp(&text[i], wanted, size) == 0) {
            return true;
        }
    }
    return false;
}

static bool starts(const char *text, size_t length, const char *wanted) // NOLINT(bugprone-easily-swappable-parameters)
{
    const size_t size = strlen(wanted);
    return (bool)(size <= length && strncmp(text, wanted, size) == 0);
}

/* One line without a digit that is only the version. */
bool cp_omc_version_text(const char *text, size_t length,
                         char out[CP_NAME_CAP])
{
    size_t end = 0U;
    bool digit = false;
    if (out == NULL) {
        return false;
    }
    out[0] = '\0';
    if (text == NULL) {
        return false;
    }
    while (end < length && text[end] != '\n' && text[end] != '\r') {
        digit = (bool)(digit || is_digit(text[end]));
        end++;
    }
    for (size_t i = end; i < length; ++i) {
        if (text[i] != '\n' && text[i] != '\r') {
            return false;
        }
    }
    if (!digit || end >= (size_t)CP_NAME_CAP) {
        return false;
    }
    for (size_t i = 0U; i < end; ++i) {
        out[i] = text[i];
    }
    out[end] = '\0';
    if (!cp_printable(out)) {
        out[0] = '\0';
        return false;
    }
    return true;
}

static bool usable(const CpOmcOutcome *outcome, const char **detail)
{
    if (detail == NULL) {
        return false;
    }
    *detail = "The result of the program is not known.";
    return (bool)(outcome != NULL && outcome->text != NULL);
}

/* A result that has no text with a meaning. NONE means: look at the text. */
static CpSimReason process_reason(const CpOmcOutcome *outcome,
                                  const char **detail)
{
    const int code = outcome->exit_code;
    if (outcome->spawn == CP_SPAWN_TIMEOUT) {
        *detail = "The program did not end before the time limit.";
        return CP_SIM_REASON_TIMEOUT;
    }
    if (outcome->spawn == CP_SPAWN_TOO_LARGE) {
        *detail = "The program printed more text than the limit.";
        return CP_SIM_REASON_OUTPUT_LIMIT;
    }
    if (outcome->spawn == CP_SPAWN_EXIT
        && code == SIGNAL_BASE + SIGNAL_FILE_SIZE) {
        *detail = "The program wrote a file above the limit.";
        return CP_SIM_REASON_OUTPUT_LIMIT;
    }
    /* Windows gives a large negative number for a crash. */
    if (outcome->spawn == CP_SPAWN_EXIT
        && ((code > SIGNAL_BASE && code <= SIGNAL_LAST)
            || code < -SIGNAL_LAST)) {
        *detail = "The program stopped with a crash or a signal.";
        return CP_SIM_REASON_TOOL_FAILURE;
    }
    if (outcome->spawn != CP_SPAWN_OK && outcome->spawn != CP_SPAWN_EXIT) {
        *detail = "The program cannot be started or controlled.";
        return CP_SIM_REASON_TOOL_FAILURE;
    }
    return CP_SIM_REASON_NONE;
}

/* The last line that a good compile prints has the name of this file. */
static bool names_list(const CpOmcOutcome *outcome, const char *model)
{
    char wanted[CP_OMC_NAME_CAP + 32];
    CpText text;
    cp_text_init(&text, wanted, sizeof wanted);
    cp_text_add(&text, "\"");
    cp_text_add(&text, model);
    cp_text_add(&text, "_init.xml\"}");
    return (bool)(!text.failed
                  && has_text(outcome->text, outcome->length, wanted));
}

CpSimReason cp_omc_compile_reason(const CpOmcOutcome *outcome, // NOLINT(bugprone-easily-swappable-parameters)
                                  const char *model, const char **detail)
{
    if (!usable(outcome, detail) || model == NULL) {
        return CP_SIM_REASON_TOOL_FAILURE;
    }
    const CpSimReason process = process_reason(outcome, detail);
    if (process != CP_SIM_REASON_NONE) {
        return process;
    }
    if (outcome->spawn != CP_SPAWN_OK) {
        *detail = "OpenModelica ended with an error status.";
        return CP_SIM_REASON_TOOL_FAILURE;
    }
    if (has_text(outcome->text, outcome->length, "Error building simulator")) {
        *detail = "OpenModelica cannot use the C compiler or make.";
        return CP_SIM_REASON_TOOL_FAILURE;
    }
    if (has_text(outcome->text, outcome->length, "Error: ")) {
        *detail = "OpenModelica did not accept the model.";
        return CP_SIM_REASON_COMPILE_ERROR;
    }
    /* A model with a warning compiles, but it is possibly not the model that a
     * person reviewed: omc assumes the start value of a state without one. */
    if (has_text(outcome->text, outcome->length, "Warning: ")) {
        *detail = "OpenModelica gave a warning about the model. Correct the model until there is none.";
        return CP_SIM_REASON_COMPILE_ERROR;
    }
    if (!outcome->has_files || !names_list(outcome, model)) {
        *detail = "OpenModelica ended without an error and without a program.";
        return CP_SIM_REASON_TOOL_FAILURE;
    }
    *detail = "";
    return CP_SIM_REASON_NONE;
}

/* A message of a compiled model: stream | level | text. */
typedef struct {
    const char *text;
    size_t length;
    bool assertion;
    bool information;
    bool warning;
} LogLine;

/* Return the position of the bar, or length. */
static size_t find_bar(const char *line, size_t length)
{
    size_t i = 0U;
    while (i < length && line[i] != '|') {
        i++;
    }
    return i;
}

/* Go to the first character that is not a space. Return the bytes left. */
static size_t skip_spaces(const char **field, size_t left)
{
    size_t i = 0U;
    while (i < left && (*field)[i] == ' ') {
        i++;
    }
    *field = &(*field)[i];
    return left - i;
}

static bool split_line(const char *line, size_t length, LogLine *out)
{
    const size_t stream = find_bar(line, length);
    if (!starts(line, length, "LOG_") || stream >= length) {
        return false;
    }
    const char *level = &line[stream + 1U];
    size_t left = skip_spaces(&level, length - stream - 1U);
    const size_t size = find_bar(level, left);
    if (size >= left) {
        return false;
    }
    out->assertion = starts(line, stream, "LOG_ASSERT ");
    out->information = starts(level, size, "info ");
    out->warning = starts(level, size, "warning ");
    out->text = &level[size + 1U];
    left = skip_spaces(&out->text, left - size - 1U);
    out->length = left;
    return true;
}

/* A warning can mean that the run used another value. Only the message about a
 * parameter near zero has no effect on the value: 0 A is a usual load. */
static CpSimReason warning_reason(const LogLine *line, const char **detail)
{
    if (starts(line->text, line->length, "You are overriding ")
        && has_text(line->text, line->length,
                    " with a small value or zero.")) {
        return CP_SIM_REASON_NONE;
    }
    if (has_text(line->text, line->length, "overrid")) {
        *detail = "The model did not use the value of a parameter.";
        return CP_SIM_REASON_TOOL_FAILURE;
    }
    if (has_text(line->text, line->length, "Writing the result file")) {
        *detail = "The model did not write all its values.";
        return CP_SIM_REASON_TOOL_FAILURE;
    }
    *detail = "The solver gave a warning.";
    return CP_SIM_REASON_NOT_CONVERGED;
}

static CpSimReason line_reason(const char *text, size_t length, bool *finished,
                               const char **detail)
{
    LogLine line = {NULL, 0U, false, false, false};
    if (length == 0U || text[0] == '|') {
        return CP_SIM_REASON_NONE;
    }
    if (!split_line(text, length, &line)) {
        *detail = "The model printed an unknown text.";
        return CP_SIM_REASON_TOOL_FAILURE;
    }
    if (has_text(line.text, line.length, "Error opening result file")) {
        *detail = "The model cannot write its values.";
        return CP_SIM_REASON_TOOL_FAILURE;
    }
    if (line.assertion) {
        *detail = "An assertion of the model or of the solver failed.";
        return CP_SIM_REASON_NOT_CONVERGED;
    }
    if (line.warning) {
        return warning_reason(&line, detail);
    }
    if (!line.information || has_text(line.text, line.length, "terminate")) {
        *detail = "The solver stopped before the stop time.";
        return CP_SIM_REASON_NOT_CONVERGED;
    }
    if (starts(text, length, "LOG_SUCCESS ")
        && starts(line.text, line.length,
                  "The simulation finished successfully.")) {
        *finished = true;
    }
    return CP_SIM_REASON_NONE;
}

/* The first line with a problem gives the reason. */
static CpSimReason text_reason(const CpOmcOutcome *outcome, bool *finished,
                               const char **detail)
{
    size_t at = 0U;
    for (size_t i = 0U; i < (size_t)MAX_LINES && at < outcome->length; ++i) {
        size_t end = at;
        while (end < outcome->length && outcome->text[end] != '\n') {
            end++;
        }
        const size_t carriage = end > at && outcome->text[end - 1U] == '\r'
            ? 1U : 0U;
        const CpSimReason reason = line_reason(&outcome->text[at],
            end - at - carriage, finished, detail);
        if (reason != CP_SIM_REASON_NONE) {
            return reason;
        }
        at = end + 1U;
    }
    return CP_SIM_REASON_NONE;
}

/* 254 and 255 are the codes -2 and -1 of a model that stopped its solver. */
static bool solver_code(int code)
{
    return (bool)(code == 254 || code == 255 || code == -1 || code == -2);
}

CpSimReason cp_omc_run_reason(const CpOmcOutcome *outcome, const char **detail)
{
    bool finished = false;
    if (!usable(outcome, detail)) {
        return CP_SIM_REASON_TOOL_FAILURE;
    }
    CpSimReason reason = process_reason(outcome, detail);
    if (reason != CP_SIM_REASON_NONE) {
        return reason;
    }
    const bool failed = (bool)(outcome->spawn != CP_SPAWN_OK);
    if (failed && !solver_code(outcome->exit_code)) {
        *detail = "The model ended with an error status before it started.";
        return CP_SIM_REASON_TOOL_FAILURE;
    }
    reason = text_reason(outcome, &finished, detail);
    if (reason != CP_SIM_REASON_NONE) {
        return reason;
    }
    if (failed) {
        *detail = "The solver ended with an error status.";
        return CP_SIM_REASON_NOT_CONVERGED;
    }
    if (!finished || !outcome->has_files) {
        *detail = finished ? "The model wrote no values."
            : "The model did not say that the simulation finished.";
        return CP_SIM_REASON_TOOL_FAILURE;
    }
    *detail = "";
    return CP_SIM_REASON_NONE;
}

/* Clean text */

static bool is_separator(char c)
{
    return (bool)(c == '/' || c == '\\');
}

/* omc writes a path with / on each system. */
static bool same_path_char(char left, char right)
{
    return (bool)(left == right
                  || (is_separator(left) && is_separator(right)));
}

static bool ends_path(char c)
{
    return (bool)(!is_letter(c) && !is_digit(c) && c != '-' && c != '.');
}

/* Return the size of the directory at the start of the text, with the
 * separator after it, or 0. */
static size_t match_directory(const char *text, size_t left,
                              const char *directory)
{
    size_t i = 0U;
    while (i < left && directory[i] != '\0'
           && same_path_char(text[i], directory[i])) {
        i++;
    }
    if (i == 0U || directory[i] != '\0') {
        return 0U;
    }
    if (i < left && is_separator(text[i])) {
        return i + 1U;
    }
    return i == left || ends_path(text[i]) ? i : 0U;
}

/* Add the next character and return the number of bytes that it used. */
static size_t clean_next(const char *text, size_t left, const char *directory, // NOLINT(bugprone-easily-swappable-parameters)
                         char out[8])
{
    uint32_t code = 0U;
    cp_zero_bytes(out, 8U);
    const size_t path = match_directory(text, left, directory);
    if (path > 0U) {
        out[0] = is_separator(text[path - 1U]) ? '\0' : '.';
        return path;
    }
    const size_t size = cp_utf8_next(text, left, &code);
    if (size == 0U) {
        out[0] = '\xef';
        out[1] = '\xbf';
        out[2] = '\xbd';
        return 1U;
    }
    if ((code < 0x20U && code != 0x0aU && code != 0x09U)
        || (code >= 0x7fU && code < 0xa0U)) {
        return size;
    }
    for (size_t i = 0U; i < size && i < 7U; ++i) {
        out[i] = text[i];
    }
    return size;
}

bool cp_omc_clean(const char *text, size_t length, const char *directory, // NOLINT(bugprone-easily-swappable-parameters)
                  char out[CP_SIM_MESSAGES_CAP])
{
    char piece[8];
    size_t used = 0U;
    size_t at = 0U;
    if (out == NULL) {
        return false;
    }
    out[0] = '\0';
    if (text == NULL || directory == NULL) {
        return false;
    }
    while (at < length) {
        at += clean_next(&text[at], length - at, directory, piece);
        const size_t size = strlen(piece);
        if (used + size >= (size_t)CP_SIM_MESSAGES_CAP) {
            return false;
        }
        for (size_t i = 0U; i < size; ++i) {
            out[used] = piece[i];
            used++;
        }
        out[used] = '\0';
    }
    return true;
}

/* Directory and environment */

static bool make_library(CpOmc *omc, CpError *error)
{
    return (bool)(cp_platform_dir_make_at(&omc->stage.root, library_name)
                      == CP_DIR_OK
                  || internal(error, "write_failed",
                              "A private directory cannot be made."));
}

/* omc, make, the C compiler and the model write only in the private directory.
 * The settings of the user that change the program are removed. */
static bool set_environment(CpOmc *omc, CpError *error)
{
    static const char *const places[] = {"COPPERLINE_OMC_WORK", "HOME",
                                         "TMPDIR", "TMP", "TEMP"};
    static const char *const removed[] = {"MAKEFLAGS", "GNUMAKEFLAGS",
        "MAKEFILES", "OMC_CFLAGS_OPTIMIZATION", "OMC_LDFLAGS_LINK_TYPE"};
    char library[CP_PATH_CAP];
    if (!cp_sim_stage_path(&omc->stage, library_name, library, error)) {
        return false;
    }
    for (size_t i = 0U; i < sizeof places / sizeof places[0]; ++i) {
        if (!cp_sim_env_set(&omc->env, places[i], omc->stage.path, error)) {
            return false;
        }
    }
    for (size_t i = 0U; i < sizeof removed / sizeof removed[0]; ++i) {
        if (!cp_sim_env_set(&omc->env, removed[i], NULL, error)) {
            return false;
        }
    }
    return (bool)(cp_sim_env_set(&omc->env, "OPENMODELICALIBRARY", library,
                                 error)
                  && cp_sim_env_set(&omc->env, "LC_ALL", "C", error)
                  && cp_sim_env_set(&omc->env, "LANGUAGE", "", error));
}

static bool read_version(CpOmc *omc, CpError *error)
{
    const char *const argv[] = {omc->tool.path, "--version", NULL};
    const CpSpawnResult spawn = cp_sim_tool_run(&omc->tool, argv, NULL);
    if (spawn == CP_SPAWN_TIMEOUT) {
        cp_error_set(error, CP_STATUS_TIMEOUT, "timeout", "omc_timeout",
            "OpenModelica did not give its version before the time limit.",
            "Set COPPERLINE_SIM_TIMEOUT_MS to a larger value.");
        return false;
    }
    if (spawn != CP_SPAWN_OK
        || !cp_omc_version_text(omc->tool.print, omc->tool.print_length,
                                omc->version)) {
        cp_error_set(error, CP_STATUS_TOOL, "external_tool_failure",
            "omc_version", "The program omc did not give a version.",
            "Check the installation of OpenModelica with omc --version.");
        return false;
    }
    return true;
}

/* The default of the shared runner is too short for a C compiler on a slow
 * computer. A time that the user states stays. */
static void set_time(CpOmc *omc)
{
    char text[CP_NAME_CAP];
    if (cp_platform_env_get("COPPERLINE_SIM_TIMEOUT_MS", text, sizeof text)
        == CP_ENV_ABSENT) {
        omc->tool.timeout_ms = (unsigned)CP_OMC_DEFAULT_TIMEOUT_MS;
    }
}

bool cp_omc_open(CpOmc *omc, CpError *error)
{
    if (omc == NULL || error == NULL) {
        return false;
    }
    cp_zero_bytes(omc, sizeof *omc);
    cp_sim_env_init(&omc->env);
    if (!cp_sim_tool_find(&omc->tool, "COPPERLINE_OMC", "omc", error)) {
        return false;
    }
    set_time(omc);
    return (bool)(cp_sim_stage_private(&omc->stage, error)
                  && make_library(omc, error) && set_environment(omc, error)
                  && read_version(omc, error));
}

bool cp_omc_close(CpOmc *omc, CpError *error)
{
    if (omc == NULL || error == NULL) {
        return false;
    }
    const bool restored = cp_sim_env_restore(&omc->env, error);
    omc->compiled = false;
    return (bool)(cp_sim_stage_close(&omc->stage, error) && restored);
}

/* Steps */

bool cp_omc_list_name(const CpOmc *omc, char out[CP_NAME_CAP])
{
    return (bool)(omc != NULL && out != NULL
                  && cp_copy(out, (size_t)CP_NAME_CAP, omc->model)
                  && cp_append(out, (size_t)CP_NAME_CAP, "_init.xml"));
}

static bool run_file(size_t number, const char *suffix, char out[CP_NAME_CAP])
{
    CpText text;
    cp_text_init(&text, out, (size_t)CP_NAME_CAP);
    cp_text_add(&text, "run-");
    cp_text_uint(&text, (unsigned long long)number);
    cp_text_add(&text, suffix);
    return (bool)(number <= (size_t)MAX_RUN_NUMBER && !text.failed);
}

bool cp_omc_series_name(size_t number, char out[CP_NAME_CAP])
{
    return (bool)(out != NULL && run_file(number, ".csv", out));
}

static CpEntryKind entry(const CpOmc *omc, const char *name)
{
    return cp_platform_entry_kind_at(&omc->stage.root, name);
}

static bool finish(const CpOmc *omc, CpSimReason reason, const char *detail,
                   CpOmcResult *result)
{
    result->reason = reason;
    result->messages_cut = (bool)!cp_omc_clean(omc->tool.print,
        omc->tool.print_length, omc->stage.path, result->messages);
    return cp_copy(result->detail, sizeof result->detail, detail);
}

/* On Windows, the program has a suffix. */
static bool find_program(CpOmc *omc)
{
    char name[CP_NAME_CAP];
    if (entry(omc, omc->model) != CP_ENTRY_FILE) {
        return (bool)(cp_copy(name, sizeof name, omc->model)
                      && cp_append(name, sizeof name, ".exe")
                      && entry(omc, name) == CP_ENTRY_FILE
                      && cp_path_join(omc->program, omc->stage.path, name));
    }
    return cp_path_join(omc->program, omc->stage.path, omc->model);
}

bool cp_omc_compile(CpOmc *omc, const CpOmcBuild *build, const char *source,
                    size_t length, CpOmcResult *result, CpError *error)
{
    char script[CP_PATH_CAP];
    char list[CP_NAME_CAP];
    const char *detail = "";
    size_t size = 0U;
    if (omc == NULL || build == NULL || source == NULL || result == NULL
        || error == NULL) {
        return false;
    }
    if (!cp_omc_script(build, omc->text, sizeof omc->text, &size, error)
        || !cp_sim_stage_store(&omc->stage, source_name, source, length, error)
        || !cp_sim_stage_store(&omc->stage, script_name, omc->text, size,
                               error)
        || !cp_sim_stage_path(&omc->stage, script_name, script, error)) {
        return false;
    }
    if (!cp_copy(omc->model, sizeof omc->model, build->model)
        || !cp_omc_list_name(omc, list)) {
        return false;
    }
    const char *const argv[] = {omc->tool.path, script, NULL};
    CpOmcOutcome outcome = {CP_SPAWN_FAILED, 0, omc->tool.print, 0U, false};
    outcome.spawn = cp_sim_tool_run(&omc->tool, argv, NULL);
    outcome.exit_code = omc->tool.exit_code;
    outcome.length = omc->tool.print_length;
    outcome.has_files = (bool)(find_program(omc)
                               && entry(omc, list) == CP_ENTRY_FILE);
    const CpSimReason reason = cp_omc_compile_reason(&outcome, build->model,
                                                     &detail);
    omc->compiled = (bool)(reason == CP_SIM_REASON_NONE);
    return finish(omc, reason, detail, result);
}

/* The arguments of one run. */
typedef struct {
    size_t size;
    char series[CP_NAME_CAP];
    char input[CP_PATH_CAP];
    char output[CP_PATH_CAP];
    char values[CP_PATH_CAP];
} RunFiles;

static bool option(char out[CP_PATH_CAP], const char *flag, const char *path) // NOLINT(bugprone-easily-swappable-parameters)
{
    return (bool)(cp_copy(out, (size_t)CP_PATH_CAP, flag)
                  && cp_append(out, (size_t)CP_PATH_CAP, path));
}

static bool prepare(CpOmc *omc, size_t number, RunFiles *files,
                    CpError *error)
{
    char values[CP_NAME_CAP];
    char path[CP_PATH_CAP];
    if (!cp_omc_series_name(number, files->series)
        || !run_file(number, ".txt", values)
        || entry(omc, files->series) != CP_ENTRY_NONE) {
        return internal(error, "write_failed",
                        "The file of a run exists, or its number is too large.");
    }
    if (!cp_sim_stage_store(&omc->stage, values, omc->text, files->size,
                            error)
        || !cp_sim_stage_path(&omc->stage, values, path, error)) {
        return false;
    }
    const bool good = option(files->values, "-overrideFile=", path);
    if (!cp_sim_stage_path(&omc->stage, files->series, path, error)) {
        return false;
    }
    return (bool)((good && option(files->output, "-r=", path)
                   && option(files->input, "-inputPath=", omc->stage.path))
                  || internal(error, "write_failed",
                              "The path of a file is too long."));
}

/* A file above the limit is not a result, also if the run is good. */
static bool within_limit(const CpOmc *omc, const char *name)
{
    char path[CP_PATH_CAP];
    unsigned long long size = 0ULL;
    return (bool)(entry(omc, name) != CP_ENTRY_FILE
                  || (cp_path_join(path, omc->stage.path, name)
                      && cp_platform_file_size(path, &size)
                      && size <= (unsigned long long)CP_OMC_MAX_SERIES_BYTES));
}

bool cp_omc_run(CpOmc *omc, size_t number, const CpOmcOverride *overrides,
                size_t count, CpOmcResult *result, CpError *error)
{
    RunFiles files;
    const char *detail = "";
    cp_zero_bytes(&files, sizeof files);
    if (omc == NULL || result == NULL || error == NULL) {
        return false;
    }
    if (!omc->compiled) {
        return internal(error, "not_compiled",
                        "A run needs a compiled model.");
    }
    if (!cp_omc_overrides(overrides, count, omc->text, sizeof omc->text,
                          &files.size, error)
        || !prepare(omc, number, &files, error)) {
        return false;
    }
    /* The model refuses an empty file, so a run without values has none. */
    const char *const argv[] = {omc->program, files.input, files.output,
        "-s=ida", count > 0U ? files.values : NULL, NULL};
    CpOmcOutcome outcome = {CP_SPAWN_FAILED, 0, omc->tool.print, 0U, false};
    outcome.spawn = cp_sim_tool_run(&omc->tool, argv, NULL);
    outcome.exit_code = omc->tool.exit_code;
    outcome.length = omc->tool.print_length;
    outcome.has_files = (bool)(entry(omc, files.series) == CP_ENTRY_FILE);
    CpSimReason reason = cp_omc_run_reason(&outcome, &detail);
    if (reason == CP_SIM_REASON_NONE && !within_limit(omc, files.series)) {
        reason = CP_SIM_REASON_OUTPUT_LIMIT;
        detail = "The model wrote more values than the limit.";
    }
    return finish(omc, reason, detail, result);
}
