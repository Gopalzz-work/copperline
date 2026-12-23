#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../src/system_operation.h"
#include "../src/system_report.h"
#include "../src/text.h"

/* The report of a system simulation without a simulator: the items of a bound
 * scenario and the result of one measured value. The working directory is the
 * root of the repository. */
static int failures; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static unsigned checks; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpSystemWork work; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpSimReport report; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpError error; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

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

static bool load(const char *path)
{
    cp_error_clear(&error);
    cp_zero_bytes(&work, sizeof work);
    const bool good = cp_system_inputs(path, &work, &error);
    check(good, path, error.message);
    return good;
}

static bool fill(void)
{
    const CpSystemReportInput input = {&work.scenario, &work.binding,
        &work.requirements.requirements, &work.current, work.file,
        work.digest};
    cp_error_clear(&error);
    cp_sim_report_reset(&report, CP_SYSTEM_OPERATION, CP_SYSTEM_SOLVER);
    return cp_system_report_fill(&report, &input, work.test_of, &error);
}

static const char *note(const char *code)
{
    for (size_t i = 0U; i < report.note_count; ++i) {
        if (strcmp(report.notes[i].code, code) == 0) {
            return report.notes[i].text;
        }
    }
    return "";
}

static size_t count_reason(CpSimReason reason)
{
    size_t count = 0U;
    for (size_t i = 0U; i < report.run_count; ++i) {
        count += report.runs[i].reason == reason ? 1U : 0U;
    }
    return count;
}

/* Items */

static void test_items(void)
{
    if (!load("fixtures/system-simulation/scenario-partial.json")) {
        return;
    }
    check(fill(), "partial", error.message);
    check(report.input_count == 4U
          && strcmp(report.inputs[0].name, "scenario-partial.json") == 0
          && strcmp(report.inputs[3].revision, "1") == 0, "inputs", "");
    check(report.port_count == 2U
          && strcmp(report.ports[0].pins, "c_u1.3, c_j2.1") == 0,
          "pins", report.ports[0].pins);
    check(count_reason(CP_SIM_REASON_UNSUPPORTED) > 0U
          && count_reason(CP_SIM_REASON_NOT_RUN) > 0U
          && count_reason(CP_SIM_REASON_MISSING_COVERAGE) == 0U,
          "reasons", "");
    check(work.test_of[0] == 0U && work.test_of[4] == CP_SYSTEM_NO_TEST,
          "test of a gap", "");
    check(strcmp(note("not_modelled_1"),
                 "Current limit and short circuit of U1") == 0,
          "gap", note("not_modelled_1"));
    check(strstr(note("solver_settings"), "stop time 20 ms, 200 output intervals, tolerance 1e-8")
          != NULL, "solver", note("solver_settings"));
    check(strstr(note("between_samples"), "about 0.1 ms") != NULL,
          "output step", note("between_samples"));
    check(strstr(note("review_not_verified"), "Copperline test fixture")
          != NULL, "reviewer", note("review_not_verified"));
    check(note("delay_without_minimum")[0] == '\0', "minimum is stated", "");
    check(cp_sim_conclude(&report) == CP_STATUS_GATE && !report.passed,
          "no run", report.summary);
}

/* A test without an operating point is never a test with all points. */
static void test_uncovered(void)
{
    if (!load("fixtures/system-simulation/scenario-pass.json")) {
        return;
    }
    work.binding.tests[0].covers = false;
    work.binding.tests[0].points = 0U;
    work.requirements.requirements.requirements[3].limits.has_min = false;
    check(fill(), "uncovered", error.message);
    check(work.test_of[0] == 1U
          && count_reason(CP_SIM_REASON_MISSING_COVERAGE) > 0U,
          "missing coverage", "");
    check(note("delay_without_minimum")[0] != '\0', "no minimum", "");
}

static void test_shortened(void)
{
    if (!load("fixtures/system-simulation/scenario-pass.json")) {
        return;
    }
    CpSystemPort *port = &work.scenario.ports[0];
    port->pin_count = CP_SYSTEM_MAX_PINS;
    for (size_t i = 0U; i < port->pin_count; ++i) {
        (void)memset(port->pins[i].component, 'c', CP_CIRCUIT_ID_CAP - 1U);
        port->pins[i].component[CP_CIRCUIT_ID_CAP - 1U] = '\0';
        (void)cp_copy(port->pins[i].pin, sizeof port->pins[i].pin,
                      "123456789012345");
    }
    (void)memset(work.scenario.reviewer, 'r', CP_SYSTEM_TEXT_CAP - 1U);
    work.scenario.reviewer[CP_SYSTEM_TEXT_CAP - 1U] = '\0';
    CpSystemParameter *p = &work.scenario.tests[3].parameters[1];
    (void)memset(p->source, 's', CP_SYSTEM_TEXT_CAP - 1U);
    p->source[CP_SYSTEM_TEXT_CAP - 1U] = '\0';
    check(fill(), "long texts", error.message);
    check(strstr(report.ports[0].pins, " and 6 more pins") != NULL,
          "shortened pins", report.ports[0].pins);
    check(strstr(note("review_not_verified"), "states a reviewer") != NULL,
          "long reviewer", note("review_not_verified"));
    check(note("parameters_in_scenario")[0] != '\0', "long source", "");
}

/* Two behaviours of one requirement, and one without a method. */
static void test_gaps(void)
{
    if (!load("fixtures/system-simulation/scenario-partial.json")) {
        return;
    }
    const size_t requirement = work.binding.gaps[0];
    work.scenario.gaps[1] = work.scenario.gaps[0];
    (void)cp_copy(work.scenario.gaps[1].behaviour,
                  sizeof work.scenario.gaps[1].behaviour, "Second");
    work.binding.gaps[1] = requirement;
    work.scenario.gap_count = 2U;
    check(fill(), "two gaps", error.message);
    const size_t open = count_reason(CP_SIM_REASON_UNSUPPORTED);
    check(open > 0U && strcmp(note("not_modelled_2"), "Second") == 0,
          "second gap", note("not_modelled_2"));
    work.scenario.gap_count = 1U;
    check(fill() && count_reason(CP_SIM_REASON_UNSUPPORTED) == open,
          "one entry for a requirement", "");
    CpRequirement *r =
        &work.requirements.requirements.requirements[requirement];
    for (size_t i = 0U; i < r->verification_count; ++i) {
        (void)cp_copy(r->verifications[i].name,
                      sizeof r->verifications[i].name, "bench:short");
    }
    check(fill() && count_reason(CP_SIM_REASON_UNSUPPORTED) == 0U
          && note("not_modelled_1")[0] != '\0', "gap without a method", "");
}

static void test_arguments(void)
{
    const CpSystemRequest empty = {NULL, NULL};
    check(!cp_system_report_fill(NULL, NULL, NULL, NULL), "no report", "");
    check(!cp_system_inputs(NULL, NULL, NULL), "no inputs", "");
    check(cp_system_simulate(&empty, &work, NULL) == CP_STATUS_INTERNAL,
          "no result", "");
    check(cp_system_simulate(&empty, &work, &report) == CP_STATUS_INTERNAL
          && !report.passed && report.error.status == CP_STATUS_INTERNAL,
          "no request", "");
}

/* Values. PWR-01 has a minimum and a maximum, and SEQ-01 is a delay. */

typedef struct {
    const char *name;
    size_t test;
    CpSystemValue value;
    CpEvidenceState state;
    CpSimReason reason;
    const char *detail;
} ValueCase;

static const CpSystemMoment moment_none = {false, false, 0, 0};
static const CpSystemMoment moment_start = {true, true, 0, 0};

static void judge_case(const ValueCase *item)
{
    const size_t run = report.tests[item->test].first_run;
    cp_system_report_value(&report, run, &work.scenario.tests[item->test].measure,
                           &item->value);
    const CpSimRun *r = &report.runs[run];
    check(r->state == item->state && r->reason == item->reason, item->name,
          cp_sim_reason_name(r->reason));
    check(strstr(r->detail, item->detail) != NULL, item->name, r->detail);
}

static void test_values(void)
{
    const int64_t volt = INT64_C(1000000000000);
    const int64_t ms = INT64_C(1000000000000);
    const ValueCase cases[] = {
        {"inside", 0U, {CP_SYSTEM_MEASURED, CP_DIM_VOLTAGE, 5 * volt, 5 * volt,
            true, 0, 91U, moment_none, moment_none, CP_SIM_REASON_NONE, ""},
         CP_EVIDENCE_PASS, CP_SIM_REASON_NONE, "Samples in the window: 91."},
        {"low end outside", 0U, {CP_SYSTEM_MEASURED, CP_DIM_VOLTAGE, 1 * volt,
            5 * volt, true, 0, 91U, moment_none, moment_none,
            CP_SIM_REASON_NONE, ""},
         CP_EVIDENCE_FAIL, CP_SIM_REASON_BELOW_MIN, "Samples"},
        {"high end outside", 0U, {CP_SYSTEM_MEASURED, CP_DIM_VOLTAGE, 5 * volt,
            9 * volt, true, 0, 91U, moment_none, moment_none,
            CP_SIM_REASON_NONE, ""},
         CP_EVIDENCE_FAIL, CP_SIM_REASON_ABOVE_MAX, "Samples"},
        {"both ends outside", 0U, {CP_SYSTEM_MEASURED, CP_DIM_VOLTAGE,
            1 * volt, 9 * volt, true, 0, 91U, moment_none, moment_none,
            CP_SIM_REASON_NONE, ""},
         CP_EVIDENCE_FAIL, CP_SIM_REASON_BELOW_MIN, "Samples"},
        {"limit in a delay", 3U, {CP_SYSTEM_MEASURED, CP_DIM_TIME, -ms, ms,
            false, 0, 201U, moment_start, moment_start, CP_SIM_REASON_NONE,
            ""},
         CP_EVIDENCE_NOT_CHECKED, CP_SIM_REASON_INSUFFICIENT_RESOLUTION,
         "smaller output step. The event from was already true at the first sample. The event to was"},
        {"late event", 3U, {CP_SYSTEM_EVENT_MISSING, CP_DIM_TIME, 0, 0, false,
            20 * ms, 201U, moment_none, moment_none,
            CP_SIM_REASON_EVENT_MISSING, ""},
         CP_EVIDENCE_FAIL, CP_SIM_REASON_EVENT_MISSING, "longer"},
        {"short time", 3U, {CP_SYSTEM_EVENT_MISSING, CP_DIM_TIME, 0, 0, false,
            1, 201U, moment_none, moment_none, CP_SIM_REASON_EVENT_MISSING,
            ""},
         CP_EVIDENCE_NOT_CHECKED, CP_SIM_REASON_EVENT_MISSING, "too short"},
        {"no result", 0U, {CP_SYSTEM_NO_RESULT, CP_DIM_VOLTAGE, 0, 0, false, 0,
            0U, moment_none, moment_none, CP_SIM_REASON_INVALID_VALUE,
            "A cut line."},
         CP_EVIDENCE_NOT_CHECKED, CP_SIM_REASON_INVALID_VALUE, "A cut line."},
        {"no dimension", 0U, {CP_SYSTEM_MEASURED, CP_DIM_NONE, 0, 0, false, 0,
            1U, moment_none, moment_none, CP_SIM_REASON_NONE, ""},
         CP_EVIDENCE_NOT_CHECKED, CP_SIM_REASON_INVALID_VALUE, "converted"}};
    if (!load("fixtures/system-simulation/scenario-pass.json") || !fill()) {
        return;
    }
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        judge_case(&cases[i]);
    }
}

int main(void)
{
    test_items();
    test_uncovered();
    test_shortened();
    test_gaps();
    test_values();
    test_arguments();
    if (printf("%u checks, %d failures\n", checks, failures) < 0) {
        return 1;
    }
    return failures == 0 ? 0 : 1;
}
