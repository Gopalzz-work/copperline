#include <math.h>
#include <stdio.h>
#include <string.h>
#include "../src/sim_result.h"
#include "../src/sim_tool.h"

/* sim_tool.c is a part of this program, with a clock, a start of a program and
 * a close that the test controls. */
static uint64_t clock_now; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static bool clock_works = true; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static unsigned spawn_count; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static unsigned spawn_timeout; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static bool close_fails; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static bool test_clock(uint64_t *now)
{
    *now = clock_now;
    return clock_works;
}

static CpSpawnResult test_spawn(const char *const *argv, unsigned timeout_ms, // NOLINT(bugprone-easily-swappable-parameters)
                                const char *protected_root,
                                const char *directory, char *out, size_t cap,
                                size_t *length, int *exit_code)
{
    spawn_count++;
    spawn_timeout = timeout_ms;
    *length = 0U;
    *exit_code = 0;
    return argv != NULL && protected_root == NULL && directory == NULL
        && out != NULL && cap > 0U ? CP_SPAWN_OK : CP_SPAWN_FAILED;
}

static bool test_close(CpDirRef *directory)
{
    return (bool)(cp_platform_dir_close(directory) && !close_fails);
}

#define cp_platform_clock_ms test_clock
#define cp_platform_spawn_capture test_spawn
#define cp_platform_dir_close test_close
#include "../src/sim_tool.c" // NOLINT(bugprone-suspicious-include)
#undef cp_platform_clock_ms
#undef cp_platform_spawn_capture
#undef cp_platform_dir_close
#include "../src/text.h"

static int failures; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpSimReport report; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpRequirementSet set; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpError error; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpSimTool tool; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpSimEnv environment; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char output[1048576]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static void check(bool condition, const char *label, const char *detail)
{
    if (!condition) {
        failures++;
        if (fprintf(stderr, "FAIL %s: %s\n", label, detail) < 0) {
            failures++;
        }
    }
}

static CpQuantity volts(int64_t micro)
{
    const CpQuantity q = {micro, CP_UNIT_V};
    return q;
}

static void add_condition(CpOperatingCase *item, const char *name, int64_t min, // NOLINT(bugprone-easily-swappable-parameters)
                          int64_t max)
{
    CpCondition *c = &item->conditions[item->condition_count];
    item->condition_count++;
    (void)cp_copy(c->name, sizeof c->name, name);
    c->kind = CP_CONDITION_QUANTITY;
    c->min = volts(min);
    c->max = volts(max);
}

/* A limit of 3 V to 3.6 V. The nominal case has one value of the input, and
 * the worst case a range. */
static CpRequirement *start(void)
{
    cp_error_clear(&error);
    cp_sim_report_reset(&report, "simulate_circuit", "ngspice");
    cp_requirement_set_init(&set);
    CpRequirement *r = &set.requirements[0];
    set.requirement_count = 1U;
    cp_requirement_init(r);
    (void)cp_copy(r->id, sizeof r->id, "PWR-01");
    (void)cp_copy(r->subject, sizeof r->subject, "+3V3");
    r->measurement = CP_MEASUREMENT_VOLTAGE;
    r->limits.has_min = true;
    r->limits.min = volts(3000000);
    r->limits.has_max = true;
    r->limits.max = volts(3600000);
    r->case_count = 2U;
    r->cases[0].point = CP_OPERATING_NOMINAL;
    add_condition(&r->cases[0], "input", 5000000, 5000000);
    r->cases[1].point = CP_OPERATING_WORST_CASE;
    add_condition(&r->cases[1], "input", 4500000, 5500000);
    r->verification_count = 1U;
    (void)cp_copy(r->verifications[0].name, sizeof r->verifications[0].name,
                  "ngspice:dc");
    r->verifications[0].kind = CP_VERIFICATION_SIMULATION;
    return r;
}

static const CpSimTolerance tolerance = {
    "R1", {INT64_C(1000000), CP_UNIT_KOHM}, {INT64_C(990000), CP_UNIT_KOHM},
    {INT64_C(1010000), CP_UNIT_KOHM}};

static bool add_test(const CpRequirement *r, const char *method, unsigned points)
{
    const CpSimTestRequest request = {"dc", r, method, points, &tolerance, 1U};
    return cp_sim_add_test(&report, &request, &error);
}

/* Each combination of the input and the resistor occurs exactly one time. */
static void test_corners(void)
{
    unsigned seen = 0U;
    check(add_test(start(), "ngspice:dc", 0U), "corners", "add");
    check((bool)(report.run_count == 5U && report.tests[0].run_count == 5U),
          "corners", "count");
    const CpQuantity *r = cp_sim_setting(&report.runs[0],
                                         CP_SIM_SETTING_TOLERANCE, "R1");
    check((bool)(r != NULL && r->value_micro == INT64_C(1000000)), "corners",
          "nominal");
    for (size_t i = 1U; i < 5U; ++i) {
        const CpSimRun *run = &report.runs[i];
        const CpQuantity *v = cp_sim_setting(run, CP_SIM_SETTING_CONDITION,
                                             "input");
        r = cp_sim_setting(run, CP_SIM_SETTING_TOLERANCE, "R1");
        if (v == NULL || r == NULL) {
            check(false, "corners", "setting");
            return;
        }
        const unsigned bit = (v->value_micro == INT64_C(5500000) ? 1U : 0U)
            + (r->value_micro == INT64_C(1010000) ? 2U : 0U);
        seen |= 1U << bit;
        check((bool)(run->state == CP_EVIDENCE_NOT_CHECKED
                     && run->reason == CP_SIM_REASON_NOT_RUN), "corners",
              "state");
    }
    check((bool)(seen == 15U), "corners", "combinations");
    check((bool)(cp_sim_conclude(&report) == CP_STATUS_GATE
                 && !report.complete && !report.passed), "corners",
          "a test that did not run is not complete");
}

static void test_corner_limit(void)
{
    static const char *const names[8] = {"a", "b", "c", "d", "e", "f", "g",
                                         "h"};
    CpRequirement *r = start();
    r->cases[1].condition_count = 0U;
    for (size_t i = 0U; i < 5U; ++i) {
        add_condition(&r->cases[1], names[i], 1, 2);
    }
    check((bool)(add_test(r, "ngspice:dc", 0U) && report.run_count == 65U),
          "corner limit", "six values");
    cp_sim_report_reset(&report, "simulate_circuit", "ngspice");
    add_condition(&r->cases[1], names[5], 1, 2);
    check((bool)(!add_test(r, "ngspice:dc", 0U)
                 && cp_text_is(error.reason, "limit_exceeded")),
          "corner limit", "seven values");
}

static void test_refused(void)
{
    CpRequirement *r = start();
    check((bool)(!add_test(r, "ngspice:other", 0U)
                 && cp_text_is(error.reason, "unknown_method")), "refused",
          "method");
    r = start();
    r->verifications[0].kind = CP_VERIFICATION_BENCH;
    check((bool)!add_test(r, "ngspice:dc", 0U), "refused", "kind");
    r = start();
    check((bool)(!add_test(r, "ngspice:dc", 1U << CP_OPERATING_TRANSIENT)
                 && cp_text_is(error.reason, "unknown_operating_point")),
          "refused", "point");
}

static void judge_one(double value, CpEvidenceState state, CpSimReason reason, // NOLINT(bugprone-easily-swappable-parameters)
                      const char *label)
{
    check(add_test(start(), "ngspice:dc", 1U), label, "add");
    cp_sim_judge(&report, 0U, value);
    check((bool)(report.runs[0].state == state
                 && report.runs[0].reason == reason), label, "judge");
}

static void test_judge(void)
{
    judge_one(3.3, CP_EVIDENCE_PASS, CP_SIM_REASON_NONE, "inside");
    check((bool)(report.runs[0].margin.value_micro == INT64_C(300000)),
          "inside", "margin");
    check((bool)(cp_sim_conclude(&report) == CP_STATUS_OK && report.passed),
          "inside", "status");
    judge_one(3.0, CP_EVIDENCE_PASS, CP_SIM_REASON_NONE, "at min");
    judge_one(3.6, CP_EVIDENCE_PASS, CP_SIM_REASON_NONE, "at max");
    judge_one(2.5, CP_EVIDENCE_FAIL, CP_SIM_REASON_BELOW_MIN, "below");
    check((bool)(report.runs[0].margin.value_micro == INT64_C(-500000)),
          "below", "margin");
    check((bool)(cp_sim_conclude(&report) == CP_STATUS_GATE
                 && report.complete && !report.passed), "below", "status");
    /* The value rounds to the limit, but it violates it. */
    judge_one(3.6000000001, CP_EVIDENCE_FAIL, CP_SIM_REASON_ABOVE_MAX,
              "just above");
    check((bool)(report.runs[0].measured.value_micro == INT64_C(3600001)),
          "just above", "visible");
    check((bool)(report.runs[0].margin.value_micro == INT64_C(-1)),
          "just above", "margin");
    judge_one(2.9999999999, CP_EVIDENCE_FAIL, CP_SIM_REASON_BELOW_MIN,
              "just below");
    check((bool)(report.runs[0].measured.value_micro == INT64_C(2999999)),
          "just below", "visible");
    check((bool)(report.runs[0].margin.value_micro == INT64_C(-1)),
          "just below", "margin");
    judge_one((double)NAN, CP_EVIDENCE_NOT_CHECKED, CP_SIM_REASON_INVALID_VALUE,
              "not a number");
    judge_one(-HUGE_VAL, CP_EVIDENCE_NOT_CHECKED, CP_SIM_REASON_INVALID_VALUE,
              "infinite");
    judge_one(1e300, CP_EVIDENCE_NOT_CHECKED, CP_SIM_REASON_INVALID_VALUE,
              "too large");
}

static void test_range(void)
{
    static const struct {
        double low;
        double high;
        CpEvidenceState state;
        CpSimReason reason;
    } cases[] = {
        {3.1, 3.2, CP_EVIDENCE_PASS, CP_SIM_REASON_NONE},
        {3.5, 3.7, CP_EVIDENCE_NOT_CHECKED,
         CP_SIM_REASON_INSUFFICIENT_RESOLUTION},
        {2.9, 3.1, CP_EVIDENCE_NOT_CHECKED,
         CP_SIM_REASON_INSUFFICIENT_RESOLUTION},
        {2.0, 4.0, CP_EVIDENCE_NOT_CHECKED,
         CP_SIM_REASON_INSUFFICIENT_RESOLUTION},
        {3.7, 3.8, CP_EVIDENCE_FAIL, CP_SIM_REASON_ABOVE_MAX},
        {1.0, 2.0, CP_EVIDENCE_FAIL, CP_SIM_REASON_BELOW_MIN},
        {3.60000000005, 3.6000000001, CP_EVIDENCE_FAIL, CP_SIM_REASON_ABOVE_MAX},
        {2.9999999999, 2.99999999995, CP_EVIDENCE_FAIL, CP_SIM_REASON_BELOW_MIN},
        {3.3, 3.2, CP_EVIDENCE_NOT_CHECKED, CP_SIM_REASON_INVALID_VALUE}};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        check(add_test(start(), "ngspice:dc", 1U), "range", "add");
        cp_sim_judge_range(&report, 0U, cases[i].low, cases[i].high);
        check((bool)(report.runs[0].state == cases[i].state
                     && report.runs[0].reason == cases[i].reason), "range",
              cp_sim_reason_name(report.runs[0].reason));
        check((bool)(cases[i].state != CP_EVIDENCE_FAIL
                     || (report.runs[0].has_margin
                         && report.runs[0].margin.value_micro < 0)), "range",
              "a violation has a negative margin");
    }
}

static void test_event(void)
{
    CpRequirement *r = start();
    r->measurement = CP_MEASUREMENT_TIME;
    r->limits.has_min = false;
    r->limits.max = (CpQuantity){INT64_C(5000000), CP_UNIT_MS};
    check(add_test(r, "ngspice:dc", 1U), "event", "add");
    cp_sim_event_missing(&report, 0U, 0.004);
    check((bool)(report.runs[0].state == CP_EVIDENCE_NOT_CHECKED), "event",
          "too short");
    cp_sim_event_missing(&report, 0U, 0.006);
    check((bool)(report.runs[0].state == CP_EVIDENCE_FAIL
                 && report.runs[0].reason == CP_SIM_REASON_EVENT_MISSING),
          "event", "long enough");
    cp_sim_judge(&report, 0U, 0.0049);
    check((bool)(report.runs[0].state == CP_EVIDENCE_PASS), "event",
          "milliseconds");
}

/* One open run stops a pass. Its reason gives the exit status. */
static void test_open_runs(void)
{
    static const struct {
        CpSimReason reason;
        CpStatus status;
    } cases[] = {
        {CP_SIM_REASON_TIMEOUT, CP_STATUS_TIMEOUT},
        {CP_SIM_REASON_TOOL_FAILURE, CP_STATUS_TOOL},
        {CP_SIM_REASON_OUTPUT_LIMIT, CP_STATUS_TOOL},
        {CP_SIM_REASON_NOT_CONVERGED, CP_STATUS_GATE},
        {CP_SIM_REASON_MISSING_MODEL, CP_STATUS_GATE},
        {CP_SIM_REASON_UNSUPPORTED, CP_STATUS_GATE}};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        check(add_test(start(), "ngspice:dc", 0U), "open", "add");
        for (size_t k = 0U; k < report.run_count; ++k) {
            cp_sim_judge(&report, k, 3.3);
        }
        cp_sim_stop(&report, 2U, cases[i].reason, "why");
        check((bool)(cp_sim_conclude(&report) == cases[i].status
                     && !report.complete
                     && report.tests[0].state == CP_EVIDENCE_NOT_CHECKED),
              "open", cp_sim_reason_name(cases[i].reason));
        /* A violation is a failure also if another run has no result. */
        cp_sim_judge(&report, 3U, 9.0);
        check((bool)(cp_sim_conclude(&report) == CP_STATUS_GATE
                     && report.tests[0].state == CP_EVIDENCE_FAIL), "open",
              "violation");
    }
}

static void test_coverage(void)
{
    CpRequirement *r = start();
    check(cp_sim_add_missing(&report, &set, "openmodelica:", &error),
          "coverage", "prefix");
    check((bool)(report.test_count == 0U
                 && cp_sim_conclude(&report) == CP_STATUS_GATE
                 && !report.complete), "coverage", "nothing is not a pass");
    check(add_test(r, "ngspice:dc", 1U), "coverage", "nominal");
    cp_sim_judge(&report, 0U, 3.3);
    check((bool)(cp_sim_add_missing(&report, &set, "ngspice:", &error)
                 && report.test_count == 2U && report.run_count == 2U
                 && report.runs[1].point == CP_OPERATING_WORST_CASE
                 && report.runs[1].reason == CP_SIM_REASON_MISSING_COVERAGE),
          "coverage", "missing point");
    check((bool)(cp_sim_conclude(&report) == CP_STATUS_GATE
                 && !report.complete), "coverage", "incomplete");
    check(add_test(start(), "ngspice:dc", 0U), "coverage", "all");
    check((bool)(cp_sim_add_missing(&report, &set, "ngspice:", &error)
                 && report.test_count == 1U), "coverage", "covered");
}

static void test_load_mode(void)
{
    CpRequirement *r = start();
    CpCondition *c = &r->cases[0].conditions[1];
    r->cases[0].condition_count = 2U;
    (void)cp_copy(c->name, sizeof c->name, "load_mode");
    c->kind = CP_CONDITION_LOAD_MODE;
    c->load_mode = CP_LOAD_MODE_PEAK;
    check((bool)(add_test(r, "ngspice:dc", 1U)
                 && report.runs[0].setting_count == 3U
                 && report.runs[0].settings[1].load_mode == CP_LOAD_MODE_PEAK),
          "load mode", "stated");
    check((bool)(cp_sim_setting(&report.runs[0], CP_SIM_SETTING_CONDITION,
                                "load_mode") == NULL), "load mode",
          "is not a quantity");
}

/* Each unit goes to SI and back without a loss. */
static void test_units(void)
{
    for (unsigned unit = (unsigned)CP_UNIT_UV; unit < (unsigned)CP_UNIT_COUNT;
         ++unit) {
        const CpQuantity in = {INT64_C(12345678), (CpUnit)unit};
        CpQuantity out = {0, CP_UNIT_NONE};
        double value = 0.0;
        check((bool)(cp_sim_to_si(&in, &value)
                     && cp_sim_from_si(value, in.unit, &out)
                     && out.value_micro == in.value_micro), "units",
              cp_unit_name(in.unit));
    }
    double value = 0.0;
    const CpQuantity ms = {INT64_C(2000000), CP_UNIT_MS};
    const CpQuantity pf = {INT64_C(100000000), CP_UNIT_PF};
    const CpQuantity none = {INT64_C(1), CP_UNIT_NONE};
    check((bool)(cp_sim_to_si(&ms, &value) && fabs(value - 0.002) < 1e-15),
          "units", "ms");
    check((bool)(cp_sim_to_si(&pf, &value) && fabs(value - 1e-10) < 1e-22),
          "units", "pF");
    check((bool)!cp_sim_to_si(&none, &value), "units", "none");
}

static bool write_report(void)
{
    CpSink sink;
    cp_sink_buffer(&sink, output, sizeof output - 1U);
    if (!cp_sim_report_write(&report, &sink) || !cp_sink_flush(&sink)
        || cp_sink_overflowed(&sink)) {
        return false;
    }
    output[sink.len] = '\0';
    return true;
}

static void test_report(void)
{
    const CpSimPort port = {"U1", "opamp", "INP", "", "/IN", "U1.3"};
    const CpSimInput input = {"model", "opamp.lib", "fnv1a64:0", "B"};
    check(add_test(start(), "ngspice:dc", 1U), "report", "add");
    check((bool)(cp_sim_add_port(&report, &port)
                 && cp_sim_add_input(&report, &input)
                 && cp_sim_add_assumption(&report, "The supply is ideal.")
                 && cp_sim_add_note(&report, "ideal", "No current limit.")
                 && cp_sim_add_note(&report, "ideal", "No current limit.")
                 && report.note_count == 1U), "report", "lists");
    cp_sim_judge(&report, 0U, 3.3);
    (void)cp_sim_conclude(&report);
    check((bool)(write_report()
                 && strstr(output, "\"verdict\":\"pass\"") != NULL
                 && strstr(output, "\"measured\":{\"value\":3.3") != NULL
                 && strstr(output, "The supply is ideal.") != NULL
                 && strstr(output, "\"measured_as\":null") != NULL), "report",
          output);
    check((bool)(cp_copy(report.tests[0].measured_as,
                         sizeof report.tests[0].measured_as,
                         "value of the voltage from /OUT to GND")
                 && write_report()
                 && strstr(output, "\"measured_as\":\"value of the voltage from /OUT to GND\"")
                     != NULL), "report", output);
    cp_error_set(&report.error, CP_STATUS_ENV, "environment",
                 "missing_simulator", "No simulator.", "Install it.");
    check((bool)(cp_sim_conclude(&report) == CP_STATUS_ENV && write_report()
                 && strstr(output, "\"verdict\":\"incomplete\"") != NULL),
          "report", "an error is never a pass");
}

static void test_stage(void)
{
    CpSimStage stage;
    char text[16];
    char path[CP_PATH_CAP];
    size_t length = 0U;
    cp_error_clear(&error);
    if (!cp_sim_stage_private(&stage, NULL, &error)) {
        check(false, "stage", error.message);
        return;
    }
    (void)cp_copy(path, sizeof path, stage.path);
    check(cp_sim_stage_store(&stage, "a.txt", "0123456789", 10U, &error),
          "stage", "store");
    check((bool)(cp_sim_stage_read(&stage, "a.txt", text, sizeof text, &length)
                     == CP_SIM_READ_OK && length == 10U), "stage", "read");
    check((bool)(cp_sim_stage_read(&stage, "a.txt", text, 10U, &length)
                 == CP_SIM_READ_LIMIT), "stage", "limit");
    check((bool)(cp_sim_stage_read(&stage, "b.txt", text, sizeof text, &length)
                 == CP_SIM_READ_MISSING), "stage", "missing");
    check((bool)(!cp_sim_stage_store(&stage, "../b.txt", "0", 1U, &error)),
          "stage", "outside");
    cp_error_clear(&error);
    check((bool)(!cp_sim_stage_publish(&stage, &error)), "stage",
          "a private stage is never published");
    check((bool)(cp_sim_stage_close(&stage, &error)
                 && cp_platform_entry_kind(path) == CP_ENTRY_NONE), "stage",
          "removed");
}

/* The libraries of an installed KiCad get no directory. An installation that is
 * not in the list, and an empty list, refuse nothing. */
static void test_stage_libraries(void)
{
    static CpToolchain tools;
    CpSimStage outer;
    CpSimStage stage;
    char path[CP_PATH_CAP];
    char *share = tools.candidates[0].library_root;
    cp_error_clear(&error);
    tools.has_explicit_share = true;
    if (!cp_sim_stage_private(&outer, &tools, &error)
        || !cp_sim_stage_path(&outer, "result", path, &error)
        || !cp_copy(share, CP_PATH_CAP, outer.path)) {
        check(false, "libraries", error.message);
        return;
    }
    check((bool)(cp_sim_stage_output(&stage, path, NULL, &tools, &error)
                 && cp_sim_stage_close(&stage, &error)), "libraries",
          "an empty list");
    tools.candidate_count = 1U;
    check((bool)(!cp_sim_stage_output(&stage, path, NULL, &tools, &error)
                 && cp_text_is(error.reason, "invalid_destination")
                 && !stage.open), "libraries", "output");
    cp_error_clear(&error);
    check((bool)(cp_sim_temporary_ok(&tools, &error)
                 && cp_sim_temporary_ok(NULL, &error)), "libraries",
          "another directory");
    check((bool)(cp_copy(share, CP_PATH_CAP, outer.parent_path)
                 && !cp_sim_stage_private(&stage, &tools, &error)
                 && cp_text_is(error.reason, "invalid_destination")
                 && !stage.open), "libraries", "private directory");
    cp_error_clear(&error);
    /* The search is not complete, but this installation is known. */
    tools.limit_exceeded = true;
    check(!cp_sim_temporary_ok(&tools, &error), "libraries", "known");
    cp_error_clear(&error);
    check(cp_sim_stage_close(&outer, &error), "libraries", "removed");
}

static void test_output(void)
{
    CpSimStage outer;
    CpSimStage stage;
    char path[CP_PATH_CAP];
    cp_error_clear(&error);
    if (!cp_sim_stage_private(&outer, NULL, &error)
        || !cp_sim_stage_path(&outer, "result", path, &error)) {
        check(false, "output", error.message);
        return;
    }
    check((bool)(!cp_sim_stage_output(&stage, path, outer.path, NULL,
                                      &error)
                 && cp_text_is(error.reason, "invalid_destination")), "output",
          "inside the project");
    cp_error_clear(&error);
    check((bool)(cp_sim_stage_output(&stage, path, NULL, NULL, &error)
                 && cp_platform_entry_kind(path) == CP_ENTRY_NONE
                 && cp_sim_stage_publish(&stage, &error)
                 && cp_sim_stage_close(&stage, &error)
                 && cp_platform_entry_kind(path) == CP_ENTRY_DIR), "output",
          "publish");
    check((bool)(!cp_sim_stage_output(&stage, path, NULL, NULL, &error)
                 && cp_text_is(error.reason, "destination_exists")), "output",
          "exists");
    cp_error_clear(&error);
    check(cp_sim_stage_close(&outer, &error), "output", "removed");
}

static void test_tool(void)
{
    static const char name[] = "COPPERLINE_TEST_SIMULATOR";
    char value[CP_NAME_CAP];
    cp_sim_env_init(&environment);
    cp_error_clear(&error);
    check((bool)(cp_sim_env_set(&environment, name, "relative/tool", &error)
                 && !cp_sim_tool_find(&tool, name, "none", &error)
                 && cp_text_is(error.reason, "invalid_simulator")), "tool",
          "relative path");
    cp_error_clear(&error);
    check((bool)(cp_sim_env_set(&environment, name, NULL, &error)
                 && !cp_sim_tool_find(&tool, name, "copperline-no-such-tool",
                                      &error)
                 && cp_text_is(error.reason, "missing_simulator")), "tool",
          "missing");
    cp_error_clear(&error);
    check((bool)(cp_sim_env_set(&environment, "COPPERLINE_SIM_TIMEOUT_MS",
                                "99", &error)
                 && !cp_sim_tool_find(&tool, name, "none", &error)
                 && cp_text_is(error.reason, "invalid_timeout")), "tool",
          "time limit");
    cp_error_clear(&error);
    check((bool)(cp_sim_env_restore(&environment, &error)
                 && cp_platform_env_get(name, value, sizeof value)
                     == CP_ENV_ABSENT), "tool", "restore");
}

/* 900 uA and 0.0011 A: the value keeps the digits of the smaller unit. */
static void test_mixed_units(void)
{
    const CpQuantity small = {INT64_C(900000000), CP_UNIT_UA};
    const CpQuantity large = {INT64_C(1100), CP_UNIT_A};
    judge_one(3.3, CP_EVIDENCE_PASS, CP_SIM_REASON_NONE, "mixed units");
    report.tests[0].limits.min = small;
    report.tests[0].limits.max = large;
    cp_sim_judge(&report, 0U, 999.894855e-6);
    check((bool)(report.runs[0].state == CP_EVIDENCE_PASS
                 && report.runs[0].measured.unit == CP_UNIT_UA
                 && report.runs[0].measured.value_micro == INT64_C(999894855)
                 && report.runs[0].margin.value_micro == INT64_C(99894855)),
          "mixed units", "inside");
    cp_sim_judge(&report, 0U, 1.2e-3);
    check((bool)(report.runs[0].state == CP_EVIDENCE_FAIL
                 && report.runs[0].measured.unit == CP_UNIT_UA
                 && report.runs[0].measured.value_micro == INT64_C(1200000000)),
          "mixed units", "above");
    /* The value rounds to the limit in the larger unit. */
    cp_sim_judge(&report, 0U, 1.1e-3 + 2e-13);
    check((bool)(report.runs[0].reason == CP_SIM_REASON_ABOVE_MAX
                 && report.runs[0].measured.unit == CP_UNIT_UA
                 && report.runs[0].measured.value_micro == INT64_C(1100000001)
                 && report.runs[0].margin.value_micro == INT64_C(-1)),
          "mixed units", "just above");
}

/* Each change of the environment has a place, and one more is refused. */
static void test_environment_limit(void)
{
    char name[CP_SIM_ID_CAP];
    CpText text;
    bool good = true;
    cp_error_clear(&error);
    cp_sim_env_init(&environment);
    for (unsigned i = 0U; i < 17U; ++i) {
        cp_text_init(&text, name, sizeof name);
        cp_text_add(&text, "COPPERLINE_TEST_VARIABLE_");
        cp_text_uint(&text, i);
        good = cp_sim_env_set(&environment, name, "1", &error);
        check((bool)(good == (i < 16U)), "environment limit", name);
    }
    check(cp_text_is(error.reason, "environment_failed"), "environment limit",
          error.reason);
    cp_error_clear(&error);
    check(cp_sim_env_restore(&environment, &error), "environment limit",
          "restore");
}

/* Run a program after a part of the total time. */
static CpSpawnResult run_after(uint64_t used)
{
    static const char *const argv[] = {"program", NULL};
    cp_zero_bytes(&tool, sizeof tool);
    tool.timeout_ms = 10000U;
    tool.started = 5U;
    clock_now = 5U + used;
    spawn_count = 0U;
    spawn_timeout = 0U;
    return cp_sim_tool_run(&tool, argv, NULL);
}

/* One run never gets more time than the rest of the total time. */
static void test_time_left(void)
{
    static const struct {
        uint64_t used;
        unsigned timeout;
    } cases[] = {{0U, 10000U}, {590000U, 10000U}, {590001U, 9999U},
                 {599000U, 1000U}, {599900U, 100U}};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        check((bool)(run_after(cases[i].used) == CP_SPAWN_OK
                     && spawn_count == 1U
                     && spawn_timeout == cases[i].timeout), "time left",
              "the smaller limit");
    }
    (void)run_after(599900U);
    check(!cp_sim_tool_expired(&tool), "time left", "a rest of one run");
    (void)run_after(599901U);
    check(cp_sim_tool_expired(&tool), "time left", "no rest");
    check((bool)(run_after(599901U) == CP_SPAWN_TIMEOUT && spawn_count == 0U
                 && run_after(700000U) == CP_SPAWN_TIMEOUT
                 && spawn_count == 0U), "time left", "no start");
    clock_works = false;
    check((bool)(run_after(0U) == CP_SPAWN_TIMEOUT && spawn_count == 0U),
          "time left", "no clock");
    check(cp_sim_tool_expired(&tool), "time left", "no clock, no rest");
    clock_works = true;
}

/* The evidence has its final name, so a failed close is not a failure. */
static void test_publish_close(void)
{
    CpSimStage outer;
    CpSimStage stage;
    char path[CP_PATH_CAP];
    cp_error_clear(&error);
    if (!cp_sim_stage_private(&outer, NULL, &error)
        || !cp_sim_stage_path(&outer, "result", path, &error)
        || !cp_sim_stage_output(&stage, path, NULL, NULL, &error)) {
        check(false, "publish close", error.message);
        return;
    }
    close_fails = true;
    check((bool)(cp_sim_stage_publish(&stage, &error)
                 && error.status == CP_STATUS_OK), "publish close",
          error.reason);
    close_fails = false;
    check((bool)(!stage.open && cp_sim_stage_close(&stage, &error)
                 && cp_platform_entry_kind(path) == CP_ENTRY_DIR),
          "publish close", "the directory stays");
    check(cp_sim_stage_close(&outer, &error), "publish close", "removed");
}

int main(void)
{
    test_corners();
    test_corner_limit();
    test_refused();
    test_judge();
    test_mixed_units();
    test_range();
    test_event();
    test_open_runs();
    test_coverage();
    test_load_mode();
    test_units();
    test_report();
    test_stage();
    test_stage_libraries();
    test_output();
    test_tool();
    test_environment_limit();
    test_time_left();
    test_publish_close();
    if (failures > 0) {
        return 1;
    }
    return puts("Simulation result tests passed") < 0 ? 1 : 0;
}
