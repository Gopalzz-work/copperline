#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/circuit_inspect.h"
#include "../src/text.h"
#include "system_omc_cases.h"

/* The adapter for OpenModelica without OpenModelica: the texts for the
 * program, the rules for its result, and each step with a replacement for omc.
 *
 *   test <stub> <fixture directory> */
static int failures; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static unsigned checks; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpOmc omc; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpOmcResult result; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpError error; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpCircuitInspect circuit; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpRequirementsDocument requirements; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char file[OMC_CASE_FILE_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char source[OMC_CASE_FILE_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char text[CP_OMC_TEXT_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static void check(bool condition, const char *label, const char *detail)
{
    checks++;
    if (!condition) {
        failures++;
        if (fprintf(stderr, "FAIL %s: %s\n", label, detail) < 0) {
            failures++;
        }
    }
}

/* Texts for the program */

static void test_script(void)
{
    static const char expected[] =
        "cd(getEnvironmentVar(\"COPPERLINE_OMC_WORK\"));\n"
        "setCommandLineOptions(\"-d=initialization\");\n"
        "loadFile(\"model.mo\");\ngetErrorString();\n"
        "r := buildModel(RailSequence, startTime=0, stopTime=20000000e-9,"
        " numberOfIntervals=200, tolerance=1e-8, method=\"ida\","
        " outputFormat=\"csv\", variableFilter=\"v5|v33\");\n"
        "getErrorString();\n";
    size_t length = 0U;
    cp_error_clear(&error);
    check(cp_omc_script(&omc_case_build, text, sizeof text, &length, &error),
          "script", error.message);
    check((bool)(cp_text_is(text, expected) && length == sizeof expected - 1U),
          "script", text);
    CpOmcBuild build = omc_case_build;
    build.variables[1] = "a.b[12].v";
    check((bool)(cp_omc_script(&build, text, sizeof text, &length, &error)
                 && strstr(text, "\"v5|a[.]b[[]12[]][.]v\"") != NULL),
          "script filter", text);
    check((bool)(!cp_omc_script(&build, text, 100U, &length, &error)
                 && error.status == CP_STATUS_INPUT), "script limit", text);
}

static void refuse_build(const CpOmcBuild *build, const char *reason,
                         const char *label)
{
    size_t length = 0U;
    cp_error_clear(&error);
    check((bool)(!cp_omc_script(build, text, sizeof text, &length, &error)
                 && error.status == CP_STATUS_INPUT
                 && cp_text_is(error.reason, reason)), label, error.reason);
}

/* No text of a caller can become a statement of the script. */
static void test_script_refusals(void)
{
    static const char *const models[] = {"", "1a", "a b", "a.b", "a\"b", "a;b",
        "a-b", "caf\xc3\xa9",
        "aaaaaaaaaabbbbbbbbbbccccccccccddddddddddeeeeeeeeeeffffffffffgggg"};
    static const char *const variables[] = {"", ".", "a.", ".a", "a..b", "a[",
        "a[]", "a[1", "a[x]", "a[1]b", "a[1][2]", "a|b", "a\"", "a b", "1a",
        "a[-1]", "a\n"};
    static const char *const tolerances[] = {"", "0", "0.0", "0e-8", "-1e-8",
        "1e", "1e-", ".5", "1.", "1e-8;", "1 ", "nan", "1e-8, x=1",
        "0.0000000000000000000000000000000000001"};
    CpOmcBuild build = omc_case_build;
    for (size_t i = 0U; i < sizeof models / sizeof models[0]; ++i) {
        build.model = models[i];
        refuse_build(&build, "invalid_model_name", models[i]);
    }
    build = omc_case_build;
    for (size_t i = 0U; i < sizeof variables / sizeof variables[0]; ++i) {
        build.variables[1] = variables[i];
        refuse_build(&build, "invalid_variable", variables[i]);
    }
    build = omc_case_build;
    for (size_t i = 0U; i < sizeof tolerances / sizeof tolerances[0]; ++i) {
        build.tolerance = tolerances[i];
        refuse_build(&build, "invalid_solver_setting", tolerances[i]);
    }
    build = omc_case_build;
    build.intervals = 0U;
    refuse_build(&build, "invalid_solver_setting", "no interval");
    build.intervals = (unsigned)CP_OMC_MAX_INTERVALS + 1U;
    refuse_build(&build, "invalid_solver_setting", "too many intervals");
    build = omc_case_build;
    build.stop.unit = CP_UNIT_V;
    refuse_build(&build, "invalid_stop_time", "a stop time in volt");
    build = omc_case_build;
    build.stop.value_micro = 0;
    refuse_build(&build, "invalid_stop_time", "no stop time");
    build = omc_case_build;
    build.variable_count = 0U;
    refuse_build(&build, "invalid_variable", "no variable");
    build.variable_count = (size_t)CP_OMC_MAX_VARIABLES + 1U;
    refuse_build(&build, "invalid_variable", "too many variables");
}

/* The text of each unit has the value of the shared conversion to SI. */
static void test_units(void)
{
    for (int unit = 1; unit < (int)CP_UNIT_COUNT; ++unit) {
        const CpOmcOverride item = {"p", {INT64_C(-1234567), (CpUnit)unit}};
        double wanted = 0.0;
        char *end = NULL;
        size_t length = 0U;
        cp_error_clear(&error);
        check((bool)(cp_omc_overrides(&item, 1U, text, sizeof text, &length,
                                      &error)
                     && cp_sim_to_si(&item.value, &wanted)), "unit", text);
        const double got = strtod(&text[2], &end);
        check((bool)(*end == '\n' && fabs(got - wanted)
                     <= fabs(wanted) * 1e-15), "unit", text);
    }
}

static void test_overrides(void)
{
    const CpOmcOverride items[] = {
        {"iLoad", {INT64_C(2500000), CP_UNIT_A}},
        {"a.b[2].t", {INT64_C(-1), CP_UNIT_NS}},
        {"zero", {INT64_C(0), CP_UNIT_OHM}},
        {"low", {INT64_MIN, CP_UNIT_V}},
        {"iLoad", {INT64_C(1), CP_UNIT_A}}
    };
    const CpOmcOverride unknown = {"x", {INT64_C(1), CP_UNIT_NONE}};
    const CpOmcOverride bad = {"x=1\ny", {INT64_C(1), CP_UNIT_V}};
    size_t length = 0U;
    cp_error_clear(&error);
    check((bool)(cp_omc_overrides(items, 4U, text, sizeof text, &length,
                                  &error)
                 && cp_text_is(text, "iLoad=2500000e-6\na.b[2].t=-1e-15\n"
                     "zero=0e-6\nlow=-9223372036854775808e-6\n")
                 && length == strlen(text)), "overrides", text);
    check((bool)(cp_omc_overrides(NULL, 0U, text, sizeof text, &length, &error)
                 && length == 0U), "no overrides", text);
    check((bool)!cp_omc_overrides(items, 5U, text, sizeof text, &length,
                                  &error), "a repeated parameter", text);
    check((bool)!cp_omc_overrides(&unknown, 1U, text, sizeof text, &length,
                                  &error), "a parameter without a unit", text);
    check((bool)!cp_omc_overrides(&bad, 1U, text, sizeof text, &length,
                                  &error), "a parameter with a line", text);
    check((bool)!cp_omc_overrides(items, 4U, text, 20U, &length, &error),
          "overrides limit", text);
    check((bool)!cp_omc_overrides(items, (size_t)CP_OMC_MAX_OVERRIDES + 1U,
                                  text, sizeof text, &length, &error),
          "too many overrides", text);
}

static void test_version(void)
{
    char out[CP_NAME_CAP];
    static const char *const bad[] = {"", "\n", "omc\n", "1.2\nmore\n",
                                      "1.2\t3\n", "1.2 \xc3\xa9\n"};
    check((bool)(cp_omc_version_text("v1.28.0\r\n", 9U, out)
                 && cp_text_is(out, "v1.28.0")), "version", out);
    for (size_t i = 0U; i < sizeof bad / sizeof bad[0]; ++i) {
        check((bool)(!cp_omc_version_text(bad[i], strlen(bad[i]), out)
                     && out[0] == '\0'), "no version", bad[i]);
    }
}

/* No result and no text of a caller is a good result. */
static void test_pointers(void)
{
    static const char words[] = "1.2";
    const CpOmcOutcome empty = {CP_SPAWN_OK, 0, NULL, 0U, true};
    const CpOmcOutcome full = {CP_SPAWN_OK, 0, words, 3U, true};
    char name[CP_NAME_CAP] = "x";
    static char out[CP_SIM_MESSAGES_CAP] = "x"; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    const char *detail = NULL;
    check((bool)(!cp_omc_version_text(words, 3U, NULL)
                 && !cp_omc_version_text(NULL, 3U, name) && name[0] == '\0'),
          "pointers", "version");
    check((bool)(cp_omc_compile_reason(NULL, "M", &detail)
                     == CP_SIM_REASON_TOOL_FAILURE && detail != NULL
                 && cp_omc_compile_reason(&empty, "M", &detail)
                     == CP_SIM_REASON_TOOL_FAILURE
                 && cp_omc_compile_reason(&full, NULL, &detail)
                     == CP_SIM_REASON_TOOL_FAILURE
                 && cp_omc_compile_reason(&full, "M", NULL)
                     == CP_SIM_REASON_TOOL_FAILURE), "pointers", "compile");
    detail = NULL;
    check((bool)(cp_omc_run_reason(NULL, &detail)
                     == CP_SIM_REASON_TOOL_FAILURE && detail != NULL
                 && cp_omc_run_reason(&empty, &detail)
                     == CP_SIM_REASON_TOOL_FAILURE
                 && cp_omc_run_reason(&full, NULL)
                     == CP_SIM_REASON_TOOL_FAILURE), "pointers", "run");
    check((bool)(!cp_omc_clean(words, 3U, "/w", NULL)
                 && !cp_omc_clean(NULL, 3U, "/w", out) && out[0] == '\0'
                 && !cp_omc_clean(words, 3U, NULL, out)), "pointers",
          "clean");
    check((bool)(!cp_omc_list_name(NULL, name)
                 && !cp_omc_list_name(&omc, NULL)
                 && !cp_omc_series_name(1U, NULL)), "pointers", "names");
}

static void test_clean(void)
{
    static char out[CP_SIM_MESSAGES_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    static char longer[CP_SIM_MESSAGES_CAP + 100]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    static const char dirty[] =
        "\"/tmp/w\"\r\n[/tmp/w/model.mo:1] \\tmp\\w\\M /tmp/w2/x /tmp/w-b\n"
        "a\x01\xff\x1b[31m\xc3\xa9\xc2\x9b /tmp/w";
    static const char clean[] =
        "\".\"\n[model.mo:1] M /tmp/w2/x /tmp/w-b\n"
        "a\xef\xbf\xbd[31m\xc3\xa9 .";
    check((bool)(cp_omc_clean(dirty, sizeof dirty - 1U, "/tmp/w", out)
                 && cp_text_is(out, clean)), "clean", out);
    for (size_t i = 0U; i + 1U < sizeof longer; i += 2U) {
        longer[i] = '\xc3';
        longer[i + 1U] = '\xa9';
    }
    check((bool)(!cp_omc_clean(longer, sizeof longer, "/tmp/w", out)
                 && cp_utf8_valid(out, strlen(out))
                 && strlen(out) == (size_t)CP_SIM_MESSAGES_CAP - 2U),
          "clean limit", "the cut is not at a character");
}

/* Rules */

#define START "LOG_SUCCESS       | info    | The initialization finished successfully without homotopy method.\n"
#define END "LOG_SUCCESS       | info    | The simulation finished successfully.\n"

typedef struct {
    const char *label;
    CpSpawnResult spawn;
    int code;
    bool has_files;
    const char *text;
    CpSimReason reason;
} Rule;

static const Rule compile_rules[] = {
    {"good", CP_SPAWN_OK, 0, true, "true\n\"\"\n{\"/w/M\", \"M_init.xml\"}\n\"\"\n", CP_SIM_REASON_NONE},
    {"warning", CP_SPAWN_OK, 0, true, "true\n\"\"\n{\"/w/M\", \"M_init.xml\"}\n\"Warning: Assuming fixed start value for the following 1 variables:\n         x:VARIABLE(fixed = true )  type: Real\n\"\n", CP_SIM_REASON_COMPILE_ERROR},
    {"warning with a place", CP_SPAWN_OK, 0, true, "{\"/w/M\", \"M_init.xml\"}\n\"[/w/model.mo:1:1-1:2:writable] Warning: x\n\"\n", CP_SIM_REASON_COMPILE_ERROR},
    {"error", CP_SPAWN_OK, 0, false, "{\"\", \"\"}\n\"Error: Class M not found in scope <top>.\n\"\n", CP_SIM_REASON_COMPILE_ERROR},
    {"error with files", CP_SPAWN_OK, 0, true, "{\"/w/M\", \"M_init.xml\"}\n\"[a] Error: x\n\"\n", CP_SIM_REASON_COMPILE_ERROR},
    {"no make", CP_SPAWN_OK, 0, false, "{\"\", \"\"}\n\"Error: Error building simulator. Build log: make: not found\n\"\n", CP_SIM_REASON_TOOL_FAILURE},
    {"no files", CP_SPAWN_OK, 0, false, "{\"/w/M\", \"M_init.xml\"}\n\"\"\n", CP_SIM_REASON_TOOL_FAILURE},
    {"files of another model", CP_SPAWN_OK, 0, true, "{\"/w/N\", \"N_init.xml\"}\n\"\"\n", CP_SIM_REASON_TOOL_FAILURE},
    {"no text", CP_SPAWN_OK, 0, true, "", CP_SIM_REASON_TOOL_FAILURE},
    {"exit", CP_SPAWN_EXIT, 1, true, "{\"/w/M\", \"M_init.xml\"}\n", CP_SIM_REASON_TOOL_FAILURE},
    {"time", CP_SPAWN_TIMEOUT, 0, true, "", CP_SIM_REASON_TIMEOUT},
    {"text limit", CP_SPAWN_TOO_LARGE, 0, true, "", CP_SIM_REASON_OUTPUT_LIMIT},
    {"start", CP_SPAWN_FAILED, 0, true, "", CP_SIM_REASON_TOOL_FAILURE}
};

static const Rule run_rules[] = {
    {"good", CP_SPAWN_OK, 0, true, START END, CP_SIM_REASON_NONE},
    {"good on Windows", CP_SPAWN_OK, 0, true, "LOG_SUCCESS       | info    | The simulation finished successfully.\r\n", CP_SIM_REASON_NONE},
    {"zero", CP_SPAWN_OK, 0, true, "LOG_STDOUT        | warning | You are overriding p with a small value or zero.\n|                 | |       | More.\n" START END, CP_SIM_REASON_NONE},
    {"information", CP_SPAWN_OK, 0, true, START "LOG_STDOUT        | info    | Chattering detected around time 0.002\n" END, CP_SIM_REASON_NONE},
    {"no file", CP_SPAWN_OK, 0, false, START END, CP_SIM_REASON_TOOL_FAILURE},
    {"no end", CP_SPAWN_OK, 0, true, START, CP_SIM_REASON_TOOL_FAILURE},
    {"no text", CP_SPAWN_OK, 0, true, "", CP_SIM_REASON_TOOL_FAILURE},
    {"end in a message", CP_SPAWN_OK, 0, true, START "|                 | |       | " END, CP_SIM_REASON_TOOL_FAILURE},
    {"unknown parameter", CP_SPAWN_OK, 0, true, "LOG_STDOUT        | warning | simulation_input_xml.c: override variable name not found in model: q\n" START END, CP_SIM_REASON_TOOL_FAILURE},
    {"ignored parameter", CP_SPAWN_OK, 0, true, "LOG_STDOUT        | warning | It is not possible to override the following quantity: p\n" START END, CP_SIM_REASON_TOOL_FAILURE},
    {"repeated parameter", CP_SPAWN_OK, 0, true, "LOG_STDOUT        | warning | You are overriding variable: p=1 again with p=4.\n" START END, CP_SIM_REASON_TOOL_FAILURE},
    {"full disk", CP_SPAWN_OK, 0, true, START END "LOG_STDOUT        | warning | Writing the result file /dev/full failed.\n", CP_SIM_REASON_TOOL_FAILURE},
    {"warning", CP_SPAWN_OK, 0, true, START "LOG_NLS           | warning | Residual is high.\n" END, CP_SIM_REASON_NOT_CONVERGED},
    {"assertion", CP_SPAWN_OK, 0, true, START "LOG_ASSERT        | info    | [model.mo:2:27-2:143:writable]\n" END, CP_SIM_REASON_NOT_CONVERGED},
    {"error level", CP_SPAWN_OK, 0, true, START "LOG_STDOUT        | error   | x\n" END, CP_SIM_REASON_NOT_CONVERGED},
    {"unknown text", CP_SPAWN_OK, 0, true, START "Execution failed!\n" END, CP_SIM_REASON_TOOL_FAILURE},
    {"terminate", CP_SPAWN_OK, 0, true, START "LOG_STDOUT        | info    | Simulation call terminate() at time 0.01\n" END, CP_SIM_REASON_NOT_CONVERGED},
    {"solver", CP_SPAWN_EXIT, 254, true, START "LOG_STDOUT        | info    | model terminate | Integrator failed. | Simulation terminated at time 0.01\n", CP_SIM_REASON_NOT_CONVERGED},
    {"solver on Windows", CP_SPAWN_EXIT, -1, true, START "LOG_ASSERT        | debug   | division by zero\n", CP_SIM_REASON_NOT_CONVERGED},
    {"solver without a text", CP_SPAWN_EXIT, 255, true, START END, CP_SIM_REASON_NOT_CONVERGED},
    {"no result file", CP_SPAWN_EXIT, 255, false, START "LOG_ASSERT        | debug   | Error opening result file /x/q.csv\n", CP_SIM_REASON_TOOL_FAILURE},
    {"start error", CP_SPAWN_EXIT, 1, false, "LOG_ASSERT        | debug   | x\nExecution failed!\n", CP_SIM_REASON_TOOL_FAILURE},
    {"good text with an error status", CP_SPAWN_EXIT, 1, true, START END, CP_SIM_REASON_TOOL_FAILURE},
    {"signal", CP_SPAWN_EXIT, 139, true, START END, CP_SIM_REASON_TOOL_FAILURE},
    {"crash on Windows", CP_SPAWN_EXIT, -1073741819, true, START END, CP_SIM_REASON_TOOL_FAILURE},
    {"file limit", CP_SPAWN_EXIT, 153, true, START END, CP_SIM_REASON_OUTPUT_LIMIT},
    {"time", CP_SPAWN_TIMEOUT, 0, true, START END, CP_SIM_REASON_TIMEOUT},
    {"text limit", CP_SPAWN_TOO_LARGE, 0, true, "", CP_SIM_REASON_OUTPUT_LIMIT},
    {"start", CP_SPAWN_FAILED, 0, true, START END, CP_SIM_REASON_TOOL_FAILURE}
};

static void test_rule(const Rule *rule, bool compile)
{
    const CpOmcOutcome outcome = {rule->spawn, rule->code, rule->text,
                                  strlen(rule->text), rule->has_files};
    const char *detail = NULL;
    const CpSimReason reason = compile
        ? cp_omc_compile_reason(&outcome, "M", &detail)
        : cp_omc_run_reason(&outcome, &detail);
    check((bool)(reason == rule->reason), rule->label,
          cp_sim_reason_name(reason));
    check((bool)(detail != NULL
                 && (detail[0] == '\0') == (reason == CP_SIM_REASON_NONE)),
          rule->label, "the detail is not correct");
}

/* Each part of the text of a good run without its end is not good. */
static void test_cut_text(void)
{
    static const char good[] = START END;
    const char *detail = NULL;
    for (size_t i = 0U; i < sizeof good - 2U; ++i) {
        const CpOmcOutcome outcome = {CP_SPAWN_OK, 0, good, i, true};
        check((bool)(cp_omc_run_reason(&outcome, &detail)
                     != CP_SIM_REASON_NONE), "cut text", good);
    }
}

/* Steps with the stub */

static void set_mode(const char *mode)
{
    check(cp_platform_env_set("COPPERLINE_OMC_STUB", mode), "environment",
          "COPPERLINE_OMC_STUB");
}

static void open_stub(const char *label)
{
    cp_error_clear(&error);
    cp_zero_bytes(&result, sizeof result);
    check(cp_omc_open(&omc, &error), label, error.message);
}

static void close_stub(const char *label)
{
    char path[CP_PATH_CAP];
    check(cp_copy(path, sizeof path, omc.stage.path), label, "path");
    check(cp_omc_close(&omc, &error), label, error.message);
    check((bool)(cp_platform_path_kind(path) == CP_FS_NONE), label,
          "the private directory is still there");
}

static bool compile_fixture(void)
{
    return cp_omc_compile(&omc, &omc_case_build, source, strlen(source),
                          &result, &error);
}

static bool read_series(size_t number, size_t *length)
{
    char name[CP_NAME_CAP];
    return (bool)(cp_omc_series_name(number, name)
                  && cp_sim_stage_read(&omc.stage, name, file, sizeof file,
                                       length) == CP_SIM_READ_OK);
}

static void test_runs(void)
{
    size_t length = 0U;
    char name[CP_NAME_CAP];
    set_mode(NULL);
    open_stub("runs");
    check((bool)(cp_text_is(omc.version, "v1.28.0-dev.beta.2+cmake")
                 && omc.tool.timeout_ms == 60000U), "version", omc.version);
    check((bool)(!cp_omc_run(&omc, 0U, NULL, 0U, &result, &error)
                 && cp_text_is(error.reason, "not_compiled")),
          "a run before the compile", error.reason);
    cp_error_clear(&error);
    check((bool)(compile_fixture() && result.reason == CP_SIM_REASON_NONE),
          "compile", result.detail);
    check((bool)(strstr(result.messages, "RailSequence_init.xml") != NULL
                 && strstr(result.messages, "copperline-simulation") == NULL),
          "messages", result.messages);
    check((bool)(cp_omc_list_name(&omc, name)
                 && cp_sim_stage_read(&omc.stage, name, file, sizeof file,
                                      &length) == CP_SIM_READ_OK
                 && strstr(file, "name = \"v33\"") != NULL), "list", name);
    for (size_t i = 0U; i < omc_case_count; ++i) {
        const OmcCase *item = &omc_cases[i];
        check((bool)(cp_omc_run(&omc, i, item->parameters,
                                item->parameter_count, &result, &error)
                     && result.reason == CP_SIM_REASON_NONE), item->name,
              result.detail);
        check(read_series(i, &length), item->name, "no series");
        const char *wrong = omc_case_compare(item, file);
        check((bool)(wrong == NULL), item->name, wrong == NULL ? "" : wrong);
    }
    check((bool)!cp_omc_run(&omc, 0U, NULL, 0U, &result, &error),
          "a repeated run", "accepted");
    cp_error_clear(&error);
    check((bool)!compile_fixture(), "a second model", "accepted");
    cp_error_clear(&error);
    close_stub("runs");
}

typedef struct {
    const char *mode;
    unsigned timeout_ms;
    CpSimReason reason;
} StubCase;

static void test_compile_failures(void)
{
    static const StubCase cases[] = {
        {"compile-error", 0U, CP_SIM_REASON_COMPILE_ERROR},
        {"compile-warning", 0U, CP_SIM_REASON_COMPILE_ERROR},
        {"no-compiler", 0U, CP_SIM_REASON_TOOL_FAILURE},
        {"no-output", 0U, CP_SIM_REASON_TOOL_FAILURE},
        {"compile-crash", 0U, CP_SIM_REASON_TOOL_FAILURE},
        {"compile-flood", 0U, CP_SIM_REASON_OUTPUT_LIMIT},
        {"compile-hang", 300U, CP_SIM_REASON_TIMEOUT}
    };
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        set_mode(cases[i].mode);
        open_stub(cases[i].mode);
        omc.tool.timeout_ms = cases[i].timeout_ms > 0U ? cases[i].timeout_ms
                                                       : omc.tool.timeout_ms;
        check((bool)(compile_fixture() && result.reason == cases[i].reason),
              cases[i].mode, cp_sim_reason_name(result.reason));
        check((bool)!cp_omc_run(&omc, 0U, NULL, 0U, &result, &error),
              cases[i].mode, "a run without a program");
        cp_error_clear(&error);
        close_stub(cases[i].mode);
    }
}

/* A failed run gives its reason, and the next run is not different. */
static void test_run_failures(void)
{
    static const StubCase cases[] = {
        {"assertion@1", 0U, CP_SIM_REASON_NOT_CONVERGED},
        {"not-converged@1", 0U, CP_SIM_REASON_NOT_CONVERGED},
        {"terminate@1", 0U, CP_SIM_REASON_TOOL_FAILURE},
        {"ignored-parameter@1", 0U, CP_SIM_REASON_TOOL_FAILURE},
        {"no-end@1", 0U, CP_SIM_REASON_TOOL_FAILURE},
        {"no-series@1", 0U, CP_SIM_REASON_TOOL_FAILURE},
        {"run-crash@1", 0U, CP_SIM_REASON_TOOL_FAILURE},
        {"run-flood@1", 0U, CP_SIM_REASON_OUTPUT_LIMIT},
        {"big-series@1", 0U, CP_SIM_REASON_OUTPUT_LIMIT},
        {"run-hang@1", 500U, CP_SIM_REASON_TIMEOUT}
    };
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        const unsigned time = cases[i].timeout_ms;
        set_mode(cases[i].mode);
        open_stub(cases[i].mode);
        check((bool)(compile_fixture()
                     && result.reason == CP_SIM_REASON_NONE), cases[i].mode,
              result.detail);
        const unsigned usual = omc.tool.timeout_ms;
        omc.tool.timeout_ms = time > 0U ? time : usual;
        check((bool)(cp_omc_run(&omc, 1U, NULL, 0U, &result, &error)
                     && result.reason == cases[i].reason), cases[i].mode,
              cp_sim_reason_name(result.reason));
        omc.tool.timeout_ms = usual;
        check((bool)(cp_omc_run(&omc, 2U, NULL, 0U, &result, &error)
                     && result.reason == CP_SIM_REASON_NONE), cases[i].mode,
              "the next run failed");
        close_stub(cases[i].mode);
    }
    set_mode(NULL);
}

/* Do run number 1 or more with this much of the time of all programs left. */
static uint64_t run_with_rest(size_t number, uint64_t left, CpSimReason reason) // NOLINT(bugprone-easily-swappable-parameters)
{
    uint64_t start = 0U;
    uint64_t end = 0U;
    check(cp_platform_clock_ms(&start), "total time", "clock");
    omc.tool.started = start - ((uint64_t)CP_SIM_TOTAL_MS - left);
    check((bool)(cp_omc_run(&omc, number, NULL, 0U, &result, &error)
                 && result.reason == reason), "total time",
          cp_sim_reason_name(result.reason));
    check(cp_platform_clock_ms(&end), "total time", "clock");
    return end - start;
}

/* All programs of one adapter together have a time limit. A program gets only
 * the rest of it, and without a rest no program starts. */
static void test_total_time(void)
{
    static const uint64_t total = (uint64_t)CP_SIM_TOTAL_MS;
    uint64_t now = 0U;
    set_mode("run-hang@2");
    open_stub("total time");
    check((bool)(compile_fixture() && omc.tool.started > 0U
                 && cp_platform_clock_ms(&now)), "total time",
          "the time of the first start is not kept");
    if (now <= total) {
        (void)puts("SKIP total time: the clock of this host is too young");
        close_stub("total time");
        set_mode(NULL);
        return;
    }
    (void)run_with_rest(1U, UINT64_C(50000), CP_SIM_REASON_NONE);
    /* The time limit of one program is 60 s, and the rest is 1 s. */
    const uint64_t used = run_with_rest(2U, UINT64_C(1000),
                                        CP_SIM_REASON_TIMEOUT);
    check((bool)(used >= UINT64_C(900) && used < UINT64_C(30000)),
          "total time", "the program did not get the rest of the time");
    (void)run_with_rest(3U, UINT64_C(0), CP_SIM_REASON_TIMEOUT);
    check((bool)(cp_platform_entry_kind_at(&omc.stage.root, "run-1.csv")
                     == CP_ENTRY_FILE
                 && cp_platform_entry_kind_at(&omc.stage.root, "run-3.csv")
                     == CP_ENTRY_NONE), "total time",
          "a program started after the limit");
    close_stub("total time");
    set_mode(NULL);
}

/* A value that no record has, and a name that the model does not have. */
static void test_values(void)
{
    const CpOmcOverride other = {"iLoad5", {INT64_C(1500000), CP_UNIT_A}};
    const CpOmcOverride unknown = {"iLoad6", {INT64_C(1), CP_UNIT_A}};
    open_stub("values");
    check(compile_fixture(), "values", error.message);
    check((bool)(cp_omc_run(&omc, 1U, &other, 1U, &result, &error)
                 && result.reason == CP_SIM_REASON_TOOL_FAILURE), "values",
          "the stub accepted a value without a record");
    check((bool)(cp_omc_run(&omc, 2U, &unknown, 1U, &result, &error)
                 && result.reason == CP_SIM_REASON_TOOL_FAILURE), "values",
          "an unknown parameter is accepted");
    close_stub("values");
}

/* Changes that the reader of the series must find: each run is good here. */
static void test_changed_series(void)
{
    static const char *const modes[] = {"nan", "truncated", "early-stop",
                                        "missing-column"};
    for (size_t i = 0U; i < sizeof modes / sizeof modes[0]; ++i) {
        size_t length = 0U;
        set_mode(modes[i]);
        open_stub(modes[i]);
        check((bool)(compile_fixture()
                     && cp_omc_run(&omc, 1U, NULL, 0U, &result, &error)
                     && result.reason == CP_SIM_REASON_NONE
                     && read_series(1U, &length)
                     && omc_case_compare(&omc_cases[6], file) != NULL),
              modes[i], "the stub did not change the series");
        close_stub(modes[i]);
    }
    set_mode("wrong-unit");
    open_stub("wrong-unit");
    char name[CP_NAME_CAP];
    size_t size = 0U;
    check((bool)(compile_fixture() && cp_omc_list_name(&omc, name)
                 && cp_sim_stage_read(&omc.stage, name, file, sizeof file,
                                      &size) == CP_SIM_READ_OK
                 && strstr(file, "unit=\"V\"") == NULL), "wrong-unit", name);
    close_stub("wrong-unit");
    set_mode(NULL);
}

/* The programs get no setting of the user, and the user gets each setting back.
 * The stub fails if it finds one of them. */
static void test_settings(void)
{
    static const char *const names[] = {"HOME", "TMPDIR", "TMP", "TEMP",
        "OPENMODELICALIBRARY", "MAKEFLAGS", "GNUMAKEFLAGS", "MAKEFILES",
        "OMC_CFLAGS_OPTIMIZATION", "OMC_LDFLAGS_LINK_TYPE"};
    enum { SETTINGS = sizeof names / sizeof names[0], TEMPORARY = 4 };
    static char before[SETTINGS][CP_ENV_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    static char value[CP_ENV_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    bool had[SETTINGS];
    for (size_t i = 0U; i < (size_t)SETTINGS; ++i) {
        had[i] = (bool)(cp_platform_env_get(names[i], before[i],
                                            sizeof before[i]) == CP_ENV_OK);
        /* The private directory needs a good directory for temporary files. */
        check((bool)((i > 0U && i < (size_t)TEMPORARY)
                     || cp_platform_env_set(names[i], "copperline-user")),
              "settings", names[i]);
    }
    open_stub("settings");
    check((bool)(compile_fixture() && result.reason == CP_SIM_REASON_NONE),
          "settings", result.messages);
    close_stub("settings");
    for (size_t i = 0U; i < (size_t)SETTINGS; ++i) {
        const bool same = (bool)(cp_platform_env_get(names[i], value,
                                                     sizeof value)
                                 == CP_ENV_OK
            && cp_text_is(value, "copperline-user"));
        const bool kept = (bool)(cp_platform_env_get(names[i], value,
                                                     sizeof value)
                                 == (had[i] ? CP_ENV_OK : CP_ENV_ABSENT)
            && (!had[i] || cp_text_is(value, before[i])));
        check((i > 0U && i < (size_t)TEMPORARY) ? kept : same, "settings",
              names[i]);
        check(cp_platform_env_set(names[i], had[i] ? before[i] : NULL),
              "settings", names[i]);
    }
}

static void refuse_open(const char *label, CpStatus status, const char *reason) // NOLINT(bugprone-easily-swappable-parameters)
{
    cp_error_clear(&error);
    check((bool)(!cp_omc_open(&omc, &error) && error.status == status
                 && cp_text_is(error.reason, reason)), label, error.reason);
    check(cp_omc_close(&omc, &error), label, "close");
}

static void test_open(const char *stub)
{
    char before[CP_PATH_CAP];
    char after[CP_PATH_CAP];
    const CpEnvResult had = cp_platform_env_get("HOME", before, sizeof before);
    set_mode("no-version");
    refuse_open("no version", CP_STATUS_TOOL, "omc_version");
    set_mode("version-hang");
    check(cp_platform_env_set("COPPERLINE_SIM_TIMEOUT_MS", "300"), "open", "");
    refuse_open("version time", CP_STATUS_TIMEOUT, "omc_timeout");
    set_mode(NULL);
    check(cp_platform_env_set("COPPERLINE_SIM_TIMEOUT_MS", "20000"), "open",
          "");
    open_stub("stated time");
    check((bool)(omc.tool.timeout_ms == 20000U), "stated time", "not used");
    close_stub("stated time");
    check(cp_platform_env_set("COPPERLINE_SIM_TIMEOUT_MS", "5"), "open", "");
    refuse_open("wrong time", CP_STATUS_ENV, "invalid_timeout");
    check((bool)(cp_platform_env_set("COPPERLINE_SIM_TIMEOUT_MS", NULL)
                 && cp_platform_env_set("COPPERLINE_OMC", "omc")), "open", "");
    refuse_open("relative program", CP_STATUS_ENV, "invalid_simulator");
    check(cp_platform_env_set("COPPERLINE_OMC", stub), "open", "");
    check((bool)(cp_platform_env_get("HOME", after, sizeof after) == had
                 && (had != CP_ENV_OK || cp_text_is(after, before))),
          "environment", "HOME is not restored");
    check((bool)(cp_platform_env_get("COPPERLINE_OMC_WORK", after,
                                     sizeof after) == CP_ENV_ABSENT),
          "environment", "a variable stays");
}

/* Fixture: the scenarios name the digests of the exact files. The message of a
 * failure gives the correct digest. */

static bool read_fixture(const char *fixture, const char *name, size_t *length)
{
    char path[CP_PATH_CAP];
    return (bool)(cp_path_join(path, fixture, name)
                  && omc_case_read(path, file, sizeof file, length));
}

static void test_digest(const char *fixture, const char *role, // NOLINT(bugprone-easily-swappable-parameters)
                        const char *name, const char *scenario)
{
    CpSimFile digest;
    char wanted[CP_PATH_CAP];
    CpText line;
    size_t length = 0U;
    check((bool)(read_fixture(fixture, name, &length)
                 && cp_sim_file_make(&digest, role, name, file, length)),
          "digest", name);
    cp_text_init(&line, wanted, sizeof wanted);
    cp_text_char(&line, '"');
    cp_text_add(&line, role);
    cp_text_add(&line, "\": \"");
    cp_text_add(&line, digest.hash);
    cp_text_char(&line, '"');
    check((bool)(!line.failed && read_fixture(fixture, scenario, &length)
                 && strstr(file, wanted) != NULL), scenario, wanted);
}

static void test_fixture(const char *fixture)
{
    static const char *const scenarios[][2] = {
        {"scenario-pass.json", "requirements-modelled.json"},
        {"scenario-fail.json", "requirements-modelled.json"},
        {"scenario-partial.json", "requirements.json"}
    };
    size_t length = 0U;
    for (size_t i = 0U; i < sizeof scenarios / sizeof scenarios[0]; ++i) {
        test_digest(fixture, "circuit", "rails.circuit.json", scenarios[i][0]);
        test_digest(fixture, "requirements", scenarios[i][1], scenarios[i][0]);
        test_digest(fixture, "model", "RailSequence.mo", scenarios[i][0]);
        check((bool)(read_fixture(fixture, scenarios[i][1], &length)
                     && cp_requirements_load(file, length, &requirements)
                         == CP_REQ_LOAD_OK), "requirements", scenarios[i][1]);
    }
    check((bool)(read_fixture(fixture, "rails.circuit.json", &length)
                 && cp_circuit_inspect_text(file, length, &circuit)),
          "circuit", "refused");
}

int main(int argc, char **argv)
{
    char path[CP_PATH_CAP];
    char stub[CP_PATH_CAP];
    size_t length = 0U;
    if (argc != 3 || !cp_platform_canonical(stub, argv[1])
        || !cp_path_join(path, argv[2], "RailSequence.mo")
        || !omc_case_read(path, source, sizeof source, &length)
        || !cp_path_join(path, argv[2], "recorded")
        || !cp_platform_env_set("COPPERLINE_OMC_RECORDED", path)
        || !cp_platform_env_set("COPPERLINE_OMC", stub)
        || !cp_platform_env_set("COPPERLINE_SIM_TIMEOUT_MS", NULL)) {
        return 2;
    }
    test_script();
    test_script_refusals();
    test_units();
    test_overrides();
    test_version();
    test_clean();
    test_pointers();
    for (size_t i = 0U; i < sizeof compile_rules / sizeof compile_rules[0];
         ++i) {
        test_rule(&compile_rules[i], true);
    }
    for (size_t i = 0U; i < sizeof run_rules / sizeof run_rules[0]; ++i) {
        test_rule(&run_rules[i], false);
    }
    test_cut_text();
    test_runs();
    test_compile_failures();
    test_run_failures();
    test_total_time();
    test_settings();
    test_values();
    test_changed_series();
    test_open(stub);
    test_fixture(argv[2]);
    if (printf("System adapter: %u checks, %d failures\n", checks, failures)
        < 0) {
        return 1;
    }
    return failures == 0 ? 0 : 1;
}
