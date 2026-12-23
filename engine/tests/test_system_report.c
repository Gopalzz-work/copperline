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
    cp_sim_report_reset(&report, cp_system_operation, cp_system_solver);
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
    check(work.test_of[0] == 0U && work.test_of[4] == (size_t)CP_SYSTEM_NO_TEST,
          "test of a gap", "");
    check(strcmp(note("not_modelled_1"),
                 "This check does not cover PROT-01. Its other methods: bench:short-circuit. Not modelled: Current limit and short circuit of U1") == 0,
          "gap", note("not_modelled_1"));
    check(strstr(note("solver_settings"), "stop time 20 ms, 200 output intervals, tolerance 1e-8")
          != NULL, "solver", note("solver_settings"));
    check(strstr(note("between_samples"), "is about 100 us. ") != NULL,
          "output step", note("between_samples"));
    check(strstr(note("between_samples"), "a delay can miss a crossing")
          != NULL, "delay between samples", note("between_samples"));
    check(strstr(note("review_not_verified"), "Copperline test fixture")
          != NULL, "reviewer", note("review_not_verified"));
    check(note("delay_without_minimum")[0] == '\0', "minimum is stated", "");
    check(strstr(note("scenario_name"), work.scenario.name) != NULL
          && work.scenario.name[0] != '\0', "name", note("scenario_name"));
    check(cp_sim_conclude(&report) == CP_STATUS_GATE && !report.passed,
          "no run", report.summary);
}

/* A small step in the unit of a large stop time is never 0. */
static void test_output_step(void)
{
    static const struct {
        CpQuantity stop;
        unsigned intervals;
        const char *wanted;
    } cases[] = {
        {{50000, CP_UNIT_MS}, 100000U, "is about 0.5 ns. "},
        {{20000000, CP_UNIT_MS}, 100000U, "is about 200 ns. "},
        {{20000000, CP_UNIT_MS}, 200U, "is about 100 us. "},
        {{100000000, CP_UNIT_MS}, 100U, "is about 1 ms. "},
        {{999000000, CP_UNIT_US}, 1U, "is about 999 us. "},
        {{3600000000, CP_UNIT_S}, 60U, "is about 60 s. "},
        {{1000000, CP_UNIT_S}, 3U, "is about 333.333333 ms. "},
        {{1000000, CP_UNIT_NS}, 100000U, "is about 0.00001 ns. "},
        {{1, CP_UNIT_NS}, 2U, "is less than 0.000001 ns. "}};
    if (!load("fixtures/system-simulation/scenario-pass.json")) {
        return;
    }
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        work.scenario.solver.stop = cases[i].stop;
        work.scenario.solver.intervals = cases[i].intervals;
        check(fill() && strstr(note("between_samples"), cases[i].wanted)
              != NULL, cases[i].wanted, note("between_samples"));
    }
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
    check(open > 0U && strstr(note("not_modelled_2"),
                              "PROT-01. Its other methods: bench:short-circuit. Not modelled: Second")
              != NULL,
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
          && strstr(note("not_modelled_1"),
                    "This check does not cover PROT-01. Its other methods: bench:short, bench:short.")
              != NULL, "gap without a method", note("not_modelled_1"));
    /* A long behaviour does not hide the statement. */
    (void)memset(work.scenario.gaps[0].behaviour, 'b', CP_SYSTEM_TEXT_CAP - 1U);
    r->verification_count = (size_t)CP_REQ_MAX_VERIFICATIONS;
    for (size_t i = 0U; i < r->verification_count; ++i) {
        r->verifications[i].kind = CP_VERIFICATION_BENCH;
        (void)memset(r->verifications[i].name, 'm', CP_REQ_METHOD_CAP - 1U);
    }
    check(fill() && strstr(note("not_modelled_1"),
                           " and 6 in the requirements file. Not modelled: see the scenario.")
              != NULL, "long behaviour", note("not_modelled_1"));
    r->verification_count = 1U;
    (void)cp_copy(r->verifications[0].name, sizeof r->verifications[0].name,
                  "openmodelica:short");
    r->verifications[0].kind = CP_VERIFICATION_SIMULATION;
    check(fill() && strstr(note("not_modelled_1"), "It has no other method.")
              != NULL, "no other method", note("not_modelled_1"));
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

/* What each kind of measure states. */
static void check_measured_as(const CpSystemMeasure *measure,
                              const char *wanted)
{
    work.scenario.tests[0].measure = *measure;
    check(fill() && strcmp(report.tests[0].measured_as, wanted) == 0, wanted,
          report.tests[0].measured_as);
}

static void test_measured_as(void)
{
    static const char *const wanted[] = {
        "range of rail_5v from 5 ms to 14 ms",
        "maximum of rail_5v from 5 ms to 14 ms",
        "minimum of rail_5v from 5 ms to 14 ms",
        "last sample of rail_5v from 5 ms to 14 ms"};
    if (!load("fixtures/system-simulation/scenario-partial.json") || !fill()) {
        return;
    }
    check(strcmp(report.tests[3].measured_as,
                 "delay from rail_5v rises_to 4.5 V to rail_3v3 rises_to 3 V")
              == 0 && report.tests[4].measured_as[0] == '\0', "delay",
          report.tests[3].measured_as);
    CpSystemMeasure m = work.scenario.tests[0].measure;
    CpSystemMeasure delay = work.scenario.tests[3].measure;
    for (int kind = 0; kind < (int)CP_SYSTEM_DELAY; ++kind) {
        m.kind = (CpSystemMeasureKind)kind;
        check_measured_as(&m, wanted[kind]);
    }
    m.kind = CP_SYSTEM_RANGE;
    m.has_after = false;
    m.has_before = false;
    check_measured_as(&m, "range of rail_5v from 0 s to 20 ms");
    delay.has_from = false;
    delay.to.falls = true;
    check_measured_as(&delay, "delay from the start to rail_3v3 falls_to 3 V");
    /* The longest names fit. */
    for (size_t i = 0U; i < work.scenario.port_count; ++i) {
        (void)memset(work.scenario.ports[i].name, 'p', CP_SYSTEM_PORT_CAP - 1U);
    }
    delay.has_from = true;
    delay.from.level.value_micro = INT64_C(-1234567123456);
    delay.to.level = delay.from.level;
    work.scenario.tests[0].measure = delay;
    check(fill() && strstr(report.tests[0].measured_as,
                           " falls_to -1234567.123456 V") != NULL,
          "long names", report.tests[0].measured_as);
}

static void test_final_detail(void)
{
    CpSystemValue value;
    if (!load("fixtures/system-simulation/scenario-pass.json") || !fill()) {
        return;
    }
    CpSystemMeasure m = work.scenario.tests[0].measure;
    m.kind = CP_SYSTEM_FINAL;
    cp_zero_bytes(&value, sizeof value);
    value.outcome = CP_SYSTEM_MEASURED;
    value.dimension = CP_DIM_VOLTAGE;
    value.low = INT64_C(5000000000000);
    value.high = value.low;
    value.samples = 3U;
    cp_system_report_value(&report, 0U, &m, &value);
    check(strcmp(report.runs[0].detail,
                 "Samples in the window: 3. Only the last sample was judged.")
              == 0, "final", report.runs[0].detail);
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
         CP_EVIDENCE_FAIL, CP_SIM_REASON_BELOW_MIN,
         "The range is from 1 V to 5 V. Samples in the window: 91."},
        {"high end outside", 0U, {CP_SYSTEM_MEASURED, CP_DIM_VOLTAGE, 5 * volt,
            9 * volt, true, 0, 91U, moment_none, moment_none,
            CP_SIM_REASON_NONE, ""},
         CP_EVIDENCE_FAIL, CP_SIM_REASON_ABOVE_MAX,
         "The range is from 5 V to 9 V. Samples"},
        {"both ends outside", 0U, {CP_SYSTEM_MEASURED, CP_DIM_VOLTAGE,
            1 * volt, 9 * volt, true, 0, 91U, moment_none, moment_none,
            CP_SIM_REASON_NONE, ""},
         CP_EVIDENCE_FAIL, CP_SIM_REASON_BELOW_MIN,
         "The range is from 1 V to 9 V. Samples"},
        {"limit in a delay", 3U, {CP_SYSTEM_MEASURED, CP_DIM_TIME, -ms, ms,
            false, 0, 201U, moment_start, moment_start, CP_SIM_REASON_NONE,
            ""},
         CP_EVIDENCE_NOT_CHECKED, CP_SIM_REASON_INSUFFICIENT_RESOLUTION,
         "smaller output step. Samples in the window: 201. The event from was at the first sample. The event to was at the first sample."},
        {"late event", 3U, {CP_SYSTEM_EVENT_MISSING, CP_DIM_TIME, 0, 0, false,
            20 * ms, 201U, moment_none, moment_none,
            CP_SIM_REASON_EVENT_MISSING, ""},
         CP_EVIDENCE_FAIL, CP_SIM_REASON_EVENT_MISSING, "longer than the limit. Samples in the window: 201."},
        {"short time", 3U, {CP_SYSTEM_EVENT_MISSING, CP_DIM_TIME, 0, 0, false,
            1, 201U, moment_none, moment_none, CP_SIM_REASON_EVENT_MISSING,
            ""},
         CP_EVIDENCE_NOT_CHECKED, CP_SIM_REASON_EVENT_MISSING, "too short to prove a violation. Samples"},
        {"no result", 0U, {CP_SYSTEM_NO_RESULT, CP_DIM_VOLTAGE, 0, 0, false, 0,
            0U, moment_none, moment_none, CP_SIM_REASON_INVALID_VALUE,
            "A cut line."},
         CP_EVIDENCE_NOT_CHECKED, CP_SIM_REASON_INVALID_VALUE,
         "A cut line. Samples in the window: 0."},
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
    test_output_step();
    test_uncovered();
    test_shortened();
    test_gaps();
    test_measured_as();
    test_final_detail();
    test_values();
    test_arguments();
    if (printf("%u checks, %d failures\n", checks, failures) < 0) {
        return 1;
    }
    return failures == 0 ? 0 : 1;
}
