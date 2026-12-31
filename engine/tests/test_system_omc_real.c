#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/text.h"
#include "system_omc_cases.h"

/* The adapter with the installed OpenModelica. The test compiles the fixture,
 * compares each run with values by hand and with the recorded values, and
 * proves for each known silent failure of OpenModelica that it is no result.
 *
 *   test <fixture directory>            check
 *   test <fixture directory> --record   write new recorded files */
static int failures; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static unsigned checks; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpOmc omc; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpOmcResult result; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpError error; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char source[OMC_CASE_FILE_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char series[OMC_CASE_FILE_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char other[OMC_CASE_FILE_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static void check(bool condition, const char *label, const char *detail)
{
    checks++;
    if (!condition) {
        failures++;
        if (fprintf(stderr, "FAIL %s: %s\n%s\n%s\n", label, detail,
                    result.detail, result.messages) < 0) {
            failures++;
        }
    }
}

static bool path_of(char out[CP_PATH_CAP], const char *fixture,
                    const char *name)
{
    char folder[CP_PATH_CAP];
    return (bool)(cp_path_join(folder, fixture, "recorded")
                  && cp_path_join(out, folder, name));
}

static void start(void)
{
    cp_error_clear(&error);
    cp_zero_bytes(&result, sizeof result);
    check(cp_omc_open(&omc, NULL, &error), "open", error.message);
}

static void stop(void)
{
    char path[CP_PATH_CAP];
    check(cp_copy(path, sizeof path, omc.stage.path), "path", "too long");
    check(cp_omc_close(&omc, &error), "close", error.message);
    check((bool)(cp_platform_path_kind(path) == CP_FS_NONE), "close",
          "the private directory is still there");
}

/* Fixture */

static void write_index_item(CpText *index, const char *name,
                             const OmcCase *item)
{
    size_t length = 0U;
    char values[CP_NAME_CAP];
    cp_text_add(index, name);
    check(cp_omc_overrides(item->parameters, item->parameter_count, values,
                           sizeof values, &length, &error),
          "record", item->name);
    for (size_t i = 0U; i < length; ++i) {
        if (values[i] == '\n') {
            values[i] = ' ';
        }
    }
    if (length > 0U) {
        values[length - 1U] = '\0';
        cp_text_char(index, ' ');
        cp_text_add(index, values);
    }
    cp_text_char(index, '\n');
}

/* The list has the path of a private directory and the time of the compile. */
static bool settle_list(const char *text, char *out, size_t cap)
{
    static const char stamp[] = "generationDateAndTime               = \"";
    CpText copy;
    const char *time = strstr(text, stamp);
    const size_t size = strlen(omc.stage.path);
    const char *at = text;
    cp_text_init(&copy, out, cap);
    while (*at != '\0') {
        if (strncmp(at, omc.stage.path, size) == 0) {
            at += size + 1U;
        } else if (time != NULL && at == time + sizeof stamp - 1U) {
            cp_text_add(&copy, "2026-01-01T00:00:00Z");
            at += 20;
        } else {
            cp_text_char(&copy, *at);
            at++;
        }
    }
    return (bool)!copy.failed;
}

static void record_list(const char *fixture)
{
    char name[CP_NAME_CAP];
    char path[CP_PATH_CAP];
    size_t length = 0U;
    check((bool)(cp_omc_list_name(&omc, name)
                 && cp_sim_stage_read(&omc.stage, name, series, sizeof series,
                                      &length) == CP_SIM_READ_OK
                 && settle_list(series, other, sizeof other)
                 && path_of(path, fixture, name)
                 && omc_case_write(path, other, strlen(other))),
          "record", name);
}

static void compare_record(const char *fixture, const char *name,
                           const char *label)
{
    char path[CP_PATH_CAP];
    size_t length = 0U;
    check((bool)(path_of(path, fixture, name)
                 && omc_case_read(path, other, sizeof other, &length)
                 && omc_case_same_series(series, other)),
          label, "the recorded values are different");
}

/* Write the files only after each value is correct, so that a wrong model never
 * changes the recorded files. */
static void record_all(const char *fixture, const CpText *index)
{
    char name[CP_NAME_CAP];
    char path[CP_PATH_CAP];
    if (failures > 0) {
        (void)puts("The recorded files are not changed.");
        return;
    }
    for (size_t i = 0U; i < omc_case_count; ++i) {
        size_t length = 0U;
        check((bool)(cp_omc_series_name(i, name)
                     && cp_sim_stage_read(&omc.stage, name, series,
                                          sizeof series, &length)
                         == CP_SIM_READ_OK
                     && path_of(path, fixture, name)
                     && omc_case_write(path, series, length)), "record", name);
    }
    record_list(fixture);
    check((bool)(path_of(path, fixture, "index.txt") && !index->failed
                 && omc_case_write(path, index->data, index->len)),
          "record", "index");
}

static void run_case(const char *fixture, size_t i, bool record)
{
    const OmcCase *item = &omc_cases[i];
    char name[CP_NAME_CAP];
    size_t length = 0U;
    check(cp_omc_run(&omc, i, item->parameters, item->parameter_count,
                     &result, &error), item->name, error.message);
    check((bool)(result.reason == CP_SIM_REASON_NONE), item->name,
          cp_sim_reason_name(result.reason));
    check((bool)(cp_omc_series_name(i, name)
                 && cp_sim_stage_read(&omc.stage, name, series, sizeof series,
                                      &length) == CP_SIM_READ_OK),
          item->name, "no series");
    const char *wrong = omc_case_compare(item, series);
    check((bool)(wrong == NULL), item->name, wrong == NULL ? "" : wrong);
    if (!record) {
        compare_record(fixture, name, item->name);
    }
}

static void test_fixture(const char *fixture, bool record)
{
    static char lines[8192]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    char path[CP_PATH_CAP];
    char name[CP_NAME_CAP];
    size_t length = 0U;
    CpText index;
    cp_text_init(&index, lines, sizeof lines);
    cp_text_add(&index, "vIn=24 iLoad5=1 iStep=0 iLoad33=0.5 vGood=4.5 tDelay=2e-3\n");
    check((bool)(cp_path_join(path, fixture, "RailSequence.mo")
                 && omc_case_read(path, source, sizeof source, &length)),
          "fixture", "the model cannot be read");
    start();
    check(cp_omc_compile(&omc, &omc_case_build, source, length, &result,
                         &error), "compile", error.message);
    check((bool)(result.reason == CP_SIM_REASON_NONE), "compile",
          cp_sim_reason_name(result.reason));
    check((bool)(strstr(result.messages, "arning") == NULL
                 && strstr(result.messages, "otification") == NULL),
          "compile", "the fixture has a warning");
    check((bool)(strstr(result.messages, omc.stage.path) == NULL), "compile",
          "the messages have the private path");
    for (size_t i = 0U; i < omc_case_count; ++i) {
        run_case(fixture, i, record);
        check(cp_omc_series_name(i, name), "name", "");
        write_index_item(&index, name, &omc_cases[i]);
    }
    /* A run without a parameter has the values of the model. */
    check((bool)(cp_omc_run(&omc, omc_case_count, NULL, 0U, &result, &error)
                 && result.reason == CP_SIM_REASON_NONE),
          "no parameters", error.message);
    if (record) {
        record_all(fixture, &index);
    } else {
        check((bool)(path_of(path, fixture, "index.txt")
                     && omc_case_read(path, other, sizeof other, &length)
                     && cp_text_is(other, lines)),
              "record", "the index is different");
    }
    stop();
}

/* Failures. p is a parameter of each model. */

typedef struct {
    const char *label;
    const char *text;
    int64_t value_micro;
    CpSimReason compile;
    CpSimReason run;
} Failure;

static const Failure failing[] = {
    {"syntax", "model M parameter Real p=1; Real x; equation x==p; end M;",
     1000000, CP_SIM_REASON_COMPILE_ERROR, CP_SIM_REASON_NONE},
    {"unknown name", "model M parameter Real p=1; Real x; equation x=y; end M;",
     1000000, CP_SIM_REASON_COMPILE_ERROR, CP_SIM_REASON_NONE},
    {"another name", "model N parameter Real p=1; Real x; equation x=p; end N;",
     1000000, CP_SIM_REASON_COMPILE_ERROR, CP_SIM_REASON_NONE},
    {"too few equations",
     "model M parameter Real p=1; Real x; Real y; equation x=p; end M;",
     1000000, CP_SIM_REASON_COMPILE_ERROR, CP_SIM_REASON_NONE},
    {"a state without a fixed start",
     "model M parameter Real p=1; Real x(start=1); equation der(x)=-p*x; end M;",
     1000000, CP_SIM_REASON_COMPILE_ERROR, CP_SIM_REASON_NONE},
    {"a state without a start",
     "model M parameter Real p=1; Real x; equation der(x)=-p*x; end M;",
     1000000, CP_SIM_REASON_COMPILE_ERROR, CP_SIM_REASON_NONE},
    {"a discrete state without a start",
     "model M parameter Real p=1; discrete Real x; equation when time>0.01 then x=pre(x)+p; end when; end M;",
     1000000, CP_SIM_REASON_COMPILE_ERROR, CP_SIM_REASON_NONE},
    {"a state with a fixed start",
     "model M parameter Real p=1; Real x(start=1,fixed=true); equation der(x)=-p*x; end M;",
     1000000, CP_SIM_REASON_NONE, CP_SIM_REASON_NONE},
    {"a state with an initial equation",
     "model M parameter Real p=1; Real x; initial equation x=1; equation der(x)=-p*x; end M;",
     1000000, CP_SIM_REASON_NONE, CP_SIM_REASON_NONE},
    {"good", "model M parameter Real p=1; Real x; equation x=p*time; end M;",
     1000000, CP_SIM_REASON_NONE, CP_SIM_REASON_NONE},
    {"zero", "model M parameter Real p=1; Real x; equation x=p*time; end M;",
     0, CP_SIM_REASON_NONE, CP_SIM_REASON_NONE},
    {"division by zero",
     "model M parameter Real p=1; Real x; equation x=1/p; end M;",
     0, CP_SIM_REASON_NONE, CP_SIM_REASON_NOT_CONVERGED},
    {"assertion",
     "model M parameter Real p=1; Real x; equation x=p*time; assert(x<0.01,\"high\"); end M;",
     1000000, CP_SIM_REASON_NONE, CP_SIM_REASON_NOT_CONVERGED},
    {"assertion as a warning",
     "model M parameter Real p=1; Real x; equation x=p*time; assert(x<0.01,\"high\\nLOG_SUCCESS       | info    | The simulation finished successfully.\",AssertionLevel.warning); end M;",
     1000000, CP_SIM_REASON_NONE, CP_SIM_REASON_NOT_CONVERGED},
    {"limit of a parameter",
     "model M parameter Real p(max=2)=1; Real x; equation x=p*time; end M;",
     5000000, CP_SIM_REASON_NONE, CP_SIM_REASON_NOT_CONVERGED},
    {"no finite solution",
     "model M parameter Real p=1; Real x(start=1,fixed=true); equation der(x)=200*p*x*x; end M;",
     1000000, CP_SIM_REASON_NONE, CP_SIM_REASON_NOT_CONVERGED},
    {"early end",
     "model M parameter Real p=1; Real x; equation x=p*time; when time>0.01 then terminate(\"end\"); end when; end M;",
     1000000, CP_SIM_REASON_NONE, CP_SIM_REASON_TOOL_FAILURE},
    {"no such parameter",
     "model M parameter Real q=1; Real x; equation x=q*time; end M;",
     1000000, CP_SIM_REASON_NONE, CP_SIM_REASON_TOOL_FAILURE},
    {"structural parameter",
     "model M parameter Real p=1; Real x; equation if p>2 then x=1; else x=2*time; end if; end M;",
     3000000, CP_SIM_REASON_NONE, CP_SIM_REASON_TOOL_FAILURE},
    {"final parameter",
     "model M final parameter Real p=1; Real x; equation x=p*time; end M;",
     3000000, CP_SIM_REASON_NONE, CP_SIM_REASON_TOOL_FAILURE},
    {"parameter with an initial equation",
     "model M parameter Real p(fixed=false,start=1); Real x; initial equation p=1; equation x=p*time; end M;",
     3000000, CP_SIM_REASON_NONE, CP_SIM_REASON_TOOL_FAILURE}
};

static void test_failure(const Failure *item)
{
    static const CpOmcBuild build = {"M", {INT64_C(20000000), CP_UNIT_MS}, 20U,
                                     "1e-6", {"x"}, 1U};
    const CpOmcOverride value = {"p", {item->value_micro, CP_UNIT_V}};
    start();
    check(cp_omc_compile(&omc, &build, item->text, strlen(item->text), &result,
                         &error), item->label, error.message);
    check((bool)(result.reason == item->compile), item->label,
          cp_sim_reason_name(result.reason));
    check((bool)(strstr(item->label, "without a") == NULL
                 || strstr(result.messages, "x:") != NULL), item->label,
          "the text does not name the variable");
    if (item->compile == CP_SIM_REASON_NONE) {
        check(cp_omc_run(&omc, 1U, &value, 1U, &result, &error), item->label,
              error.message);
        check((bool)(result.reason == item->run), item->label,
              cp_sim_reason_name(result.reason));
    }
    stop();
}

/* Without make and a C compiler, the model is not wrong. */
static void test_no_compiler(void)
{
    static char path[CP_ENV_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    static const CpOmcBuild build = {"M", {INT64_C(20000000), CP_UNIT_MS}, 20U,
                                     "1e-6", {"x"}, 1U};
    static const char text[] = "model M Real x; equation x=time; end M;";
    start();
    check((bool)(cp_platform_env_get("PATH", path, sizeof path) == CP_ENV_OK
                 && cp_platform_env_set("PATH", omc.stage.path)),
          "no compiler", "PATH");
    check((bool)(cp_omc_compile(&omc, &build, text, sizeof text - 1U, &result,
                                &error)
                 && result.reason == CP_SIM_REASON_TOOL_FAILURE),
          "no compiler", cp_sim_reason_name(result.reason));
    check(cp_platform_env_set("PATH", path), "no compiler", "PATH");
    stop();
}

/* A loop without an end, and events without an end. */
static void test_time_limit(const char *label, const char *text)
{
    static const CpOmcBuild build = {"M", {INT64_C(20000000), CP_UNIT_MS}, 20U,
                                     "1e-6", {"x"}, 1U};
    start();
    check((bool)(cp_omc_compile(&omc, &build, text, strlen(text), &result,
                                &error)
                 && result.reason == CP_SIM_REASON_NONE), label,
          error.message);
    omc.tool.timeout_ms = 500U;
    check((bool)(cp_omc_run(&omc, 1U, NULL, 0U, &result, &error)
                 && result.reason == CP_SIM_REASON_TIMEOUT), label,
          cp_sim_reason_name(result.reason));
    stop();
}

/* A dot of a name is not each character: the series has only these columns. */
static void test_names(void)
{
    static const char text[] =
        "model M model A parameter Real k=1; Real v[2]; Real b; equation v[1]=k*time; v[2]=2*time; b=time; end A;"
        " A a; Real axb=time; end M;";
    static const CpOmcBuild build = {"M", {INT64_C(1000000), CP_UNIT_S}, 2U,
                                     "1e-6", {"a.b", "a.v[1]"}, 2U};
    const CpOmcOverride value = {"a.k", {INT64_C(-250000), CP_UNIT_KV}};
    char name[CP_NAME_CAP];
    size_t length = 0U;
    start();
    check((bool)(cp_omc_compile(&omc, &build, text, sizeof text - 1U, &result,
                                &error)
                 && result.reason == CP_SIM_REASON_NONE
                 && cp_omc_run(&omc, 3U, &value, 1U, &result, &error)
                 && result.reason == CP_SIM_REASON_NONE
                 && cp_omc_series_name(3U, name)
                 && cp_sim_stage_read(&omc.stage, name, series, sizeof series,
                                      &length) == CP_SIM_READ_OK),
          "names", cp_sim_reason_name(result.reason));
    check((bool)(strstr(series, "\"time\",\"a.b\",\"a.v[1]\"\n") == series
                 && strstr(series, "\n1,1,-250\n") != NULL), "names", series);
    stop();
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        return 2;
    }
    const bool record = (bool)(argc == 3 && strcmp(argv[2], "--record") == 0);
    test_fixture(argv[1], record);
    if (!record && failures == 0) {
        for (size_t i = 0U; i < sizeof failing / sizeof failing[0]; ++i) {
            test_failure(&failing[i]);
        }
        test_time_limit("endless loop",
            "model M function f input Real a; output Real b; algorithm b:=a; while b<1e9 loop b:=b*1.0; end while; end f;"
            " Real x; equation x=f(time); end M;");
        test_time_limit("endless events",
            "model M Real x(start=0,fixed=true); equation der(x)=if x>0.001 then -1 else 1; end M;");
        test_names();
        test_no_compiler();
    }
    if (printf("OpenModelica %s at %s: %u checks, %d failures\n", omc.version,
               omc.tool.path, checks, failures) < 0) {
        return 1;
    }
    return failures == 0 ? 0 : 1;
}
