/* The pure core of the system simulation: decimals, the scenario, its binding,
 * the model filter and the variable list. test_system_scenario.c has the loader
 * of the scenario, and test_system_series.c has the series and the measures.
 * The tests read no file and start no process. */
#include "test_system_sim.h"
#include <stdio.h>
#include <string.h>
#include "../src/text.h"
#include "system_sim_texts.h"

static char g_text[TEST_TEXT_CAP];
static char g_other[TEST_TEXT_CAP];
CpSystemScenario test_scenario;
static CpSystemBinding g_binding;
static CpCircuitWorkspace g_workspace;
static CpCircuitGraph g_graph;
static CpRequirementsDocument g_document;
CpError test_error;
static CpSimReport g_report;

void check_cond(TestState *state, bool condition, const char *label)
{
    state->checks++;
    if (!condition) {
        state->failures++;
        (void)fprintf(stderr, "FAIL %s\n", label);
    }
}

void check_refusal(TestState *state, bool accepted, const CpError *error,
                   const CpError *expected)
{
    const bool good = (bool)(!accepted && error->status == expected->status
        && strcmp(error->reason, expected->reason) == 0
        && strstr(error->message, expected->message) != NULL
        && error->recovery[0] != '\0');
    check_cond(state, good, expected->message);
    if (!good) {
        (void)fprintf(stderr, "  %s, not %s: %s\n", error->reason,
                      expected->reason, error->message);
    }
}

bool replace_text(char *out, const char *base, const Edit *edit)
{
    const char *at = strstr(base, edit->find);
    if (at == NULL) {
        return false;
    }
    const int written = snprintf(out, TEST_TEXT_CAP, "%.*s%s%s", (int)(at - base),
                                 base, edit->with, at + strlen(edit->find));
    return (bool)(written > 0 && written < (int)TEST_TEXT_CAP);
}

void check_edit(TestState *state, bool accepted, CpStatus status,
                const Edit *edit)
{
    CpError expected;
    memset(&expected, 0, sizeof expected);
    expected.status = status;
    (void)cp_copy(expected.reason, sizeof expected.reason, edit->reason);
    (void)cp_copy(expected.message, sizeof expected.message, edit->message);
    check_refusal(state, accepted, &test_error, &expected);
}

/* Decimals */

typedef struct {
    const char *text;
    int places;
    CpSimDecimalStatus status;
    int64_t value;
} DecimalCase;

static void test_decimal(TestState *state)
{
    static const DecimalCase cases[] = {
        {"0", 12, CP_SIM_DECIMAL_OK, 0},
        {"-0.0", 12, CP_SIM_DECIMAL_OK, 0},
        {"+1.5", 3, CP_SIM_DECIMAL_OK, 1500},
        {"1.2345", 3, CP_SIM_DECIMAL_OK, 1235},
        {"1.2344999999999999", 3, CP_SIM_DECIMAL_OK, 1234},
        {"-1.2345", 3, CP_SIM_DECIMAL_OK, -1235},
        {"-1.2344", 3, CP_SIM_DECIMAL_OK, -1234},
        {"0.5", 0, CP_SIM_DECIMAL_OK, 1},
        {"-0.5", 0, CP_SIM_DECIMAL_OK, -1},
        {"0.49999999999999999", 0, CP_SIM_DECIMAL_OK, 0},
        {"5e-1", 0, CP_SIM_DECIMAL_OK, 1},
        {"5e-2", 0, CP_SIM_DECIMAL_OK, 0},
        {"9.99e-1", 0, CP_SIM_DECIMAL_OK, 1},
        {"1e-05", 12, CP_SIM_DECIMAL_OK, 10000000},
        {"1.225998128908229E-3", 15, CP_SIM_DECIMAL_OK, 1225998128908},
        {"12.5e+2", 1, CP_SIM_DECIMAL_OK, 12500},
        {"000012", 0, CP_SIM_DECIMAL_OK, 12},
        {"0e999", 18, CP_SIM_DECIMAL_OK, 0},
        {"1e-999", 18, CP_SIM_DECIMAL_OK, 0},
        {"9223372036854775807", 0, CP_SIM_DECIMAL_OK, INT64_MAX},
        {"-9223372036854775807", 0, CP_SIM_DECIMAL_OK, -INT64_MAX},
        {"9223372036854775807.4", 0, CP_SIM_DECIMAL_OK, INT64_MAX},
        {"9223372036854775807.5", 0, CP_SIM_DECIMAL_RANGE, 0},
        {"9223372036854775808", 0, CP_SIM_DECIMAL_RANGE, 0},
        {"1e19", 0, CP_SIM_DECIMAL_RANGE, 0},
        {"1e999", 0, CP_SIM_DECIMAL_RANGE, 0},
        {"9223373", 12, CP_SIM_DECIMAL_RANGE, 0},
        {"", 0, CP_SIM_DECIMAL_MALFORMED, 0},
        {"-", 0, CP_SIM_DECIMAL_MALFORMED, 0},
        {".5", 0, CP_SIM_DECIMAL_MALFORMED, 0},
        {"5.", 0, CP_SIM_DECIMAL_MALFORMED, 0},
        {"5.e1", 0, CP_SIM_DECIMAL_MALFORMED, 0},
        {"1e", 0, CP_SIM_DECIMAL_MALFORMED, 0},
        {"1e+", 0, CP_SIM_DECIMAL_MALFORMED, 0},
        {"1e1000", 0, CP_SIM_DECIMAL_MALFORMED, 0},
        {"1e5x", 0, CP_SIM_DECIMAL_MALFORMED, 0},
        {"--1", 0, CP_SIM_DECIMAL_MALFORMED, 0},
        {"1 ", 0, CP_SIM_DECIMAL_MALFORMED, 0},
        {"1,5", 0, CP_SIM_DECIMAL_MALFORMED, 0},
        {"nan", 0, CP_SIM_DECIMAL_MALFORMED, 0},
        {"-inf", 0, CP_SIM_DECIMAL_MALFORMED, 0},
        {"1", 19, CP_SIM_DECIMAL_MALFORMED, 0},
        {"1", -1, CP_SIM_DECIMAL_MALFORMED, 0}};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        const DecimalCase *c = &cases[i];
        int64_t value = 7;
        const CpSimDecimalStatus status = cp_sim_decimal_parse(
            c->text, strlen(c->text), c->places, &value);
        check_cond(state, status == c->status && value == c->value, c->text);
    }
    char longest[CP_SIM_DECIMAL_MAX_CHARS + 2];
    int64_t value = 7;
    memset(longest, '0', sizeof longest);
    longest[CP_SIM_DECIMAL_MAX_CHARS - 1] = '3';
    check_cond(state, cp_sim_decimal_parse(longest, CP_SIM_DECIMAL_MAX_CHARS,
                                           0, &value) == CP_SIM_DECIMAL_OK
               && value == 3
               && cp_sim_decimal_parse(longest, CP_SIM_DECIMAL_MAX_CHARS + 1U,
                                       0, &value) == CP_SIM_DECIMAL_MALFORMED,
               "the longest decimal");
}

/* The steps of the series must be the steps of the limits. The text of an
 * override must be the exact value. */
static void test_units(TestState *state)
{
    for (int i = 1; i < (int)CP_UNIT_COUNT; ++i) {
        const CpQuantity quantity = {INT64_C(-1234567), (CpUnit)i};
        CpDimension dimension = CP_DIM_NONE;
        int places = 0;
        int64_t limit = 0;
        int64_t read = 0;
        double si = 0.0;
        double direct = 0.0;
        char text[CP_SIM_VALUE_CAP];
        char decimal[CP_SIM_VALUE_CAP];
        const bool good = (bool)(
            cp_unit_dimension(quantity.unit, &dimension)
            && cp_sim_places(dimension, &places)
            && cp_quantity_canonical(&quantity, &limit)
            && cp_sim_override_text(&quantity, text, sizeof text)
            && cp_sim_decimal_parse(text, strlen(text), places, &read)
                == CP_SIM_DECIMAL_OK
            && read == limit
            && cp_sim_value_text(limit, dimension, decimal, sizeof decimal)
            && cp_sim_decimal_parse(decimal, strlen(decimal), places, &read)
                == CP_SIM_DECIMAL_OK
            && read == limit && cp_sim_steps_to_si(limit, dimension, &si)
            && cp_sim_to_si(&quantity, &direct)
            && (si - direct) / direct < 1e-15
            && (direct - si) / direct < 1e-15);
        check_cond(state, good, cp_unit_name(quantity.unit));
    }
    char text[CP_SIM_VALUE_CAP];
    const CpQuantity ms = {2000000, CP_UNIT_MS};
    const CpQuantity lowest = {INT64_MIN, CP_UNIT_V};
    const CpQuantity none = {1, CP_UNIT_NONE};
    check_cond(state, cp_sim_override_text(&ms, text, sizeof text)
               && strcmp(text, "2000000e-9") == 0, "2 ms");
    check_cond(state, cp_sim_override_text(&lowest, text, sizeof text)
               && strcmp(text, "-9223372036854775808e-6") == 0, "lowest");
    check_cond(state, !cp_sim_override_text(&none, text, sizeof text)
               && !cp_sim_override_text(&ms, text, 10U) && text[0] == '\0'
               && cp_sim_override_text(&ms, text, 11U), "override refusals");
    check_cond(state, cp_sim_value_text(INT64_C(-3300000000229),
                                        CP_DIM_VOLTAGE, text, sizeof text)
               && strcmp(text, "-3.300000000229") == 0, "text of a value");
    check_cond(state, cp_sim_value_text(INT64_C(5000000), CP_DIM_FREQUENCY,
                                        text, 2U)
               && strcmp(text, "5") == 0
               && !cp_sim_value_text(INT64_C(15000000), CP_DIM_FREQUENCY,
                                     text, 2U), "short text of a value");
}

/* Binding */

static CpSystemDigests g_current;

static bool bind_texts(const char *scenario, const char *requirements)
{
    const CpSystemBindInput input = {&test_scenario, &g_graph, &g_document,
                                     &g_current};
    if (!load_scenario(scenario)
        || cp_requirements_load(requirements, strlen(requirements), &g_document)
            != CP_REQ_LOAD_OK) {
        (void)fprintf(stderr, "  the inputs do not load\n");
        return false;
    }
    g_current = test_scenario.reviewed;
    return cp_system_bind(&input, &g_binding, &test_error);
}

static void test_valid_binding(TestState *state)
{
    const unsigned stable = (1U << (unsigned)CP_OPERATING_NOMINAL)
        | (1U << (unsigned)CP_OPERATING_WORST_CASE);
    check_cond(state, bind_texts(system_scenario_text,
                                 system_requirements_text), "valid binding");
    check_cond(state, g_binding.tests[0].requirement == 0U
               && g_binding.tests[0].verification == 0U
               && g_binding.tests[0].dimension == CP_DIM_TIME
               && g_binding.tests[0].parameters[0] == CP_DIM_CURRENT
               && g_binding.tests[0].parameters[1] == CP_DIM_TIME
               && g_binding.tests[1].requirement == 1U
               && g_binding.tests[1].dimension == CP_DIM_VOLTAGE
               && g_binding.gaps[0] == 2U, "indexes and dimensions");
    check_cond(state, g_binding.tests[0].covers
               && g_binding.tests[0].points == stable
               && g_binding.tests[1].points == 1U,
               "a case with another load mode is not covered");
    /* The shared report accepts the points of the binding. */
    const CpSimTestRequest request = {
        "t1", &g_document.requirements.requirements[0],
        test_scenario.tests[0].method, g_binding.tests[0].points, NULL, 0U};
    cp_error_clear(&test_error);
    cp_sim_report_reset(&g_report, "test", "test");
    check_cond(state, cp_sim_add_test(&g_report, &request, &test_error)
               && g_report.run_count == 3U
               && cp_sim_setting(&g_report.runs[2], CP_SIM_SETTING_CONDITION,
                                 test_scenario.tests[0].parameters[0].condition)
                   != NULL, "the runs of the shared report");
    check_cond(state, cp_sim_add_missing(&g_report, &g_document.requirements,
                                         cp_system_method_prefix, &test_error)
               && g_report.runs[3].reason == CP_SIM_REASON_MISSING_COVERAGE
               && g_report.runs[3].point == CP_OPERATING_TRANSIENT,
               "the shared report states what is not covered");
}

typedef struct {
    Edit edit;
    unsigned points;
} CoverCase;

/* Edits of the requirements that change only what the test covers. */
static void test_cover(TestState *state)
{
    static const CoverCase cases[] = {
        {{"\"mode\": \"continuous\"", "\"mode\": \"peak\"", "", ""}, 2U},
        {{", {\"name\": \"load_mode\", \"kind\": \"load_mode\", \"mode\": \"peak\"}",
          "", "", ""}, 7U},
        {{"{\"name\": \"load\", \"min\": 2, \"max\": 2, \"unit\": \"A\"}, ", "",
          "", ""}, 3U},
        {{"{\"name\": \"load\", \"min\": 0.1, \"max\": 1, \"unit\": \"A\"}, ",
          "", "", ""}, 1U},
        {{"\"mode\": \"peak\"", "\"mode\": \"unspecified\"", "", ""}, 7U},
        {{"\"min\": 0.5, \"max\": 0.5, \"unit\": \"A\"",
          "\"min\": 500, \"max\": 500, \"unit\": \"mA\"", "", ""}, 3U}};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        const bool good = (bool)(
            replace_text(g_other, system_requirements_text, &cases[i].edit)
            && bind_texts(system_scenario_text, g_other));
        check_cond(state, good && g_binding.tests[0].covers
                   && g_binding.tests[0].points == cases[i].points,
                   cases[i].edit.find);
    }
    /* No case has the mode of the test. It would have no run, so it is refused. */
    static const Edit nominal = {
        "\"max\": 0.5, \"unit\": \"A\"}, {\"name\": \"load_mode\", \"kind\": \"load_mode\", \"mode\": \"continuous\"",
        "\"max\": 0.5, \"unit\": \"A\"}, {\"name\": \"load_mode\", \"kind\": \"load_mode\", \"mode\": \"peak\"",
        "", ""};
    static const Edit worst = {"\"mode\": \"continuous\"",
                               "\"mode\": \"peak\"", "no_operating_point",
                               "no operating point of the requirement"};
    static char twice[TEST_TEXT_CAP];
    check_cond(state, replace_text(g_other, system_requirements_text, &nominal)
               && replace_text(twice, g_other, &worst), "no point");
    check_edit(state, bind_texts(system_scenario_text, twice), CP_STATUS_INPUT,
               &worst);
}

/* More tests of one requirement and method: each has its operating points. The
 * second test comes before the test of PWR-01. */
static const char second_place[] =
    "{\"requirement\": \"PWR-01\", \"method\"";
static const char second_peak[] =
    "{\"requirement\": \"SEQ-01\", \"method\": \"openmodelica:start-sequence\",\n"
    "\"parameters\": [{\"name\": \"iLoad\", \"condition\": \"load\"}],\n"
    "\"load_mode\": {\"condition\": \"load_mode\", \"mode\": \"peak\"},\n"
    "\"measure\": {\"kind\": \"delay\", \"to\": {\"port\": \"rail_3v3\", "
    "\"rises_to\": {\"value\": 3.0, \"unit\": \"V\"}}}},\n"
    "{\"requirement\": \"PWR-01\", \"method\"";
static const char second_step[] =
    "{\"requirement\": \"SEQ-01\", \"method\": \"openmodelica:start-sequence\",\n"
    "\"parameters\": [{\"name\": \"iLoad\", \"condition\": \"load\"}, "
    "{\"name\": \"iStep\", \"condition\": \"step\"}],\n"
    "\"measure\": {\"kind\": \"delay\", \"to\": {\"port\": \"rail_3v3\", "
    "\"rises_to\": {\"value\": 3.0, \"unit\": \"V\"}}}},\n"
    "{\"requirement\": \"PWR-01\", \"method\"";

static bool has_points(unsigned first, unsigned second) // NOLINT(bugprone-easily-swappable-parameters)
{
    return (bool)(g_binding.tests[0].points == first
                  && g_binding.tests[0].covers == (first != 0U)
                  && g_binding.tests[1].points == second
                  && g_binding.tests[1].covers == (second != 0U));
}

/* The shared report has a result for each point of the two tests together. */
static void check_two_tests(TestState *state)
{
    cp_error_clear(&test_error);
    cp_sim_report_reset(&g_report, "test", "test");
    for (size_t i = 0U; i < 2U; ++i) {
        const CpSimTestRequest request = {i == 0U ? "t1" : "t2",
            &g_document.requirements.requirements[0],
            test_scenario.tests[i].method, g_binding.tests[i].points, NULL,
            0U};
        check_cond(state, cp_sim_add_test(&g_report, &request, &test_error),
                   "the shared report accepts two tests");
    }
    const size_t runs = g_report.run_count;
    check_cond(state, runs == 4U
               && cp_sim_add_missing(&g_report, &g_document.requirements,
                                     cp_system_method_prefix, &test_error),
               "the runs of two tests");
    for (size_t i = runs; i < g_report.run_count; ++i) {
        check_cond(state, strcmp(g_report.tests[g_report.runs[i].test]
                                     .requirement, "SEQ-01") != 0,
                   "the points of two tests are the coverage");
    }
}

static void test_pairs(TestState *state)
{
    const Edit peak = {second_place, second_peak, "", ""};
    const Edit step = {second_place, second_step, "", ""};
    static const Edit open_mode = {"\"mode\": \"peak\"",
        "\"mode\": \"unspecified\"", "", ""};
    static const Edit stepped = {
        "{\"name\": \"load_mode\", \"kind\": \"load_mode\", \"mode\": \"peak\"}",
        "{\"name\": \"step\", \"min\": 1, \"max\": 1, \"unit\": \"A\"}", "", ""};
    static const Edit same = {"\"mode\": \"peak\"",
        "\"mode\": \"continuous\"", "duplicate_test",
        "evaluates the operating point nominal"};
    static const Edit missing = {"", "", "unbound_condition", "condition step"};
    static char two[TEST_TEXT_CAP];
    check_cond(state, replace_text(two, system_scenario_text, &peak)
               && bind_texts(two, system_requirements_text)
               && has_points(3U, 4U), "two load modes");
    check_two_tests(state);
    check_cond(state, replace_text(g_other, system_requirements_text,
                                   &open_mode)
               && bind_texts(two, g_other) && has_points(7U, 0U),
               "an open load mode stays with the first test");
    check_cond(state, replace_text(g_text, two, &same), same.find);
    check_edit(state, bind_texts(g_text, system_requirements_text),
               CP_STATUS_INPUT, &same);
    check_cond(state, replace_text(two, system_scenario_text, &step)
               && replace_text(g_other, system_requirements_text, &stepped)
               && bind_texts(two, g_other) && has_points(3U, 4U),
               "two sets of conditions");
    check_edit(state, bind_texts(system_scenario_text, g_other),
               CP_STATUS_INPUT, &missing);
}

/* PWR-01 with one point that states the input, the load and its mode. */
static const Edit one_point = {
    "\"max\": 12, \"unit\": \"V\"}",
    "\"max\": 12, \"unit\": \"V\"}, {\"name\": \"load\", \"min\": 1, "
    "\"max\": 1, \"unit\": \"A\"}, {\"name\": \"load_mode\", \"kind\": "
    "\"load_mode\", \"mode\": \"continuous\"}", "", ""};
static const Edit volts = {"steady_state_voltage", "voltage", "", ""};

/* The entries of tests for PWR-01. */
#define FULL "\"parameters\": [{\"name\": \"vIn\", \"condition\": \"input\"}, " \
    "{\"name\": \"iLoad\", \"condition\": \"load\"}],\n" \
    "\"load_mode\": {\"condition\": \"load_mode\", \"mode\": \"continuous\"},\n"
#define HALF "\"parameters\": [{\"name\": \"iLoad\", \"condition\": " \
    "\"load\"}],\n"
#define PEAK "\"parameters\": [{\"name\": \"vIn\", \"condition\": \"input\"}],\n" \
    "\"load_mode\": {\"condition\": \"load_mode\", \"mode\": \"peak\"},\n"
#define RANGE "\"measure\": {\"kind\": \"range\", \"port\": \"rail_5v\"}}"
#define FINAL "\"measure\": {\"kind\": \"final\", \"port\": \"rail_5v\"}}"
#define NEXT ",\n{\"requirement\": \"PWR-01\", \"method\": \"openmodelica:steady\",\n"
static const char present[] = "\"parameters\": [{\"name\": \"vIn\", "
    "\"condition\": \"input\"}],\n\"measure\": {\"kind\": \"range\", "
    "\"port\": \"rail_5v\", \"after\": {\"value\": 10, \"unit\": \"ms\"}}}";
static const Edit dropped[] = {
    {present, FULL FINAL, "", ""},
    {present, HALF RANGE, "unbound_condition", "the condition input"},
    {present, HALF RANGE NEXT FULL FINAL, "unbound_condition",
     "the condition input"},
    {present, FULL FINAL NEXT HALF RANGE, "unbound_condition",
     "the condition input"},
    {present, PEAK RANGE, "no_operating_point", "no operating point"},
    {present, PEAK RANGE NEXT FULL FINAL, "no_operating_point",
     "no operating point"},
    {present, FULL FINAL NEXT PEAK RANGE, "no_operating_point",
     "no operating point"}};
/* For a nominal point with only the input, and a transient with each condition
 * and the mode continuous. */
#define INPUT "\"parameters\": [{\"name\": \"vIn\", \"condition\": \"input\"}],\n"
#define STEADY "\"load_mode\": {\"condition\": \"load_mode\", \"mode\": " \
    "\"continuous\"},\n"
static const Edit ignored[] = {
    {present, INPUT RANGE NEXT FULL RANGE, "", ""},
    {present, FULL RANGE NEXT INPUT RANGE, "", ""},
    {present, FULL RANGE, "", ""},
    {present, PEAK RANGE, "no_operating_point", "condition load_mode"},
    {present, PEAK RANGE NEXT FULL RANGE, "no_operating_point",
     "condition load_mode"},
    {present, FULL RANGE NEXT PEAK RANGE, "no_operating_point",
     "condition load_mode"},
    {present, INPUT STEADY RANGE, "no_operating_point", "condition load_mode"},
    {present, FULL RANGE NEXT INPUT STEADY RANGE, "no_operating_point",
     "condition load_mode"}};
#undef INPUT
#undef STEADY
#undef FULL
#undef HALF
#undef PEAK
#undef RANGE
#undef FINAL
#undef NEXT

/* A test that has no operating point is refused, also when another test covers
 * the point. Without that, the measure of the first test is not in the report,
 * and a dip passes with the measure of the second test. */
static void test_dropped(TestState *state)
{
    static char voltage[TEST_TEXT_CAP];
    check_cond(state, replace_text(voltage, system_requirements_text, &volts)
               && replace_text(g_other, voltage, &one_point), "one point");
    for (size_t i = 0U; i < sizeof dropped / sizeof dropped[0]; ++i) {
        const bool edited = replace_text(g_text, system_scenario_text,
                                         &dropped[i]);
        const bool bound = (bool)(edited && bind_texts(g_text, g_other));
        check_cond(state, edited, dropped[i].find);
        if (dropped[i].reason[0] == '\0') {
            check_cond(state, bound, "a test with the point");
        } else {
            check_edit(state, bound, CP_STATUS_INPUT, &dropped[i]);
        }
    }
    /* The conditions of SEQ-01 have the mode of the first test. */
    const Edit peak = {second_place, second_peak, "no_operating_point",
                       "Test of requirement SEQ-01"};
    static const Edit all = {"\"mode\": \"peak\"", "\"mode\": \"continuous\"",
                             "", ""};
    check_cond(state, replace_text(g_text, system_scenario_text, &peak)
               && replace_text(g_other, system_requirements_text, &all),
               "each point has the first mode");
    check_edit(state, bind_texts(g_text, g_other), CP_STATUS_INPUT, &peak);
}

/* A load mode that no evaluated point states would be ignored. */
static void test_ignored_mode(TestState *state)
{
    static const Edit two_points = {
        "\"max\": 12, \"unit\": \"V\"}",
        "\"max\": 12, \"unit\": \"V\"}]},\n{\"point\": \"transient\", "
        "\"conditions\": [{\"name\": \"input\", \"min\": 12, \"max\": 12, "
        "\"unit\": \"V\"}, {\"name\": \"load\", \"min\": 1, \"max\": 1, "
        "\"unit\": \"A\"}, {\"name\": \"load_mode\", \"kind\": \"load_mode\", "
        "\"mode\": \"continuous\"}", "", ""};
    static const Edit no_load = {
        "{\"name\": \"load\", \"min\": 1, \"max\": 1, \"unit\": \"A\"}, ", "",
        "", ""};
    static const Edit open_mode = {
        "\"mode\": \"continuous\"}]}],\n\"verification\": "
        "[{\"name\": \"openmodelica:steady\"",
        "\"mode\": \"unspecified\"}]}],\n\"verification\": "
        "[{\"name\": \"openmodelica:steady\"", "", ""};
    static char voltage[TEST_TEXT_CAP];
    static char points[TEST_TEXT_CAP];
    check_cond(state, replace_text(voltage, system_requirements_text, &volts)
               && replace_text(points, voltage, &two_points), "two points");
    for (size_t i = 0U; i < sizeof ignored / sizeof ignored[0]; ++i) {
        const bool edited = replace_text(g_text, system_scenario_text,
                                         &ignored[i]);
        const bool bound = (bool)(edited && bind_texts(g_text, points));
        check_cond(state, edited, ignored[i].with);
        if (ignored[i].reason[0] == '\0') {
            check_cond(state, bound, ignored[i].with);
        } else {
            check_edit(state, bound, CP_STATUS_INPUT, &ignored[i]);
        }
    }
    /* One test evaluates a point without a mode and a point with its mode. The
     * mode can also be open. With another mode, it has only the first point. */
    check_cond(state, replace_text(voltage, points, &no_load)
               && replace_text(g_text, system_scenario_text, &ignored[6])
               && bind_texts(g_text, voltage)
               && g_binding.tests[1].points == 5U, "one point has the mode");
    check_cond(state, replace_text(g_text, system_scenario_text, &ignored[3]),
               "the mode peak");
    check_edit(state, bind_texts(g_text, voltage), CP_STATUS_INPUT,
               &ignored[3]);
    check_cond(state, replace_text(points, voltage, &open_mode)
               && bind_texts(g_text, points)
               && g_binding.tests[1].points == 5U, "an open mode");
}

/* A point with an open load mode has no result, so it does not refuse final.
 * The order of the tests decides only which test has the point. */
static void test_order(TestState *state)
{
    static const char steady[] = "{\"requirement\": \"PWR-01\", ";
    static const char *const kinds[2] = {"range", "final"};
    static const Edit place = {
        "\"nominal\", \"conditions\": [{\"name\": \"input\"",
        "\"transient\", \"conditions\": [{\"name\": \"input\"", "", ""};
    static const Edit open_mode = {
        "\"load_mode\", \"mode\": \"continuous\"}]}],\n\"verification\": "
        "[{\"name\": \"openmodelica:steady\"",
        "\"load_mode\", \"mode\": \"unspecified\"}]}],\n\"verification\": "
        "[{\"name\": \"openmodelica:steady\"", "", ""};
    static char first[TEST_TEXT_CAP];
    static char second[TEST_TEXT_CAP];
    check_cond(state, replace_text(first, system_requirements_text, &volts)
               && replace_text(second, first, &one_point)
               && replace_text(first, second, &place)
               && replace_text(g_other, first, &open_mode), "open transient");
    for (size_t i = 0U; i < 2U; ++i) {
        char tests[1024];
        const int written = snprintf(tests, sizeof tests,
            "%s\"method\": \"openmodelica:steady\",\n\"parameters\": "
            "[{\"name\": \"vIn\", \"condition\": \"input\"}, {\"name\": "
            "\"iLoad\", \"condition\": \"load\"}],\n\"measure\": {\"kind\": "
            "\"%s\", \"port\": \"rail_5v\"}},\n%s", steady, kinds[i], steady);
        const Edit more = {steady, tests, "", ""};
        const Edit load = {"\"input\"}],\n\"measure\"",
            "\"input\"}, {\"name\": \"iLoad\", \"condition\": \"load\"}],\n"
            "\"measure\"", "", ""};
        const Edit kind = {"\"range\", \"port\": \"rail_5v\", \"after\"",
            i == 0U ? "\"final\", \"port\": \"rail_5v\", \"after\""
                    : "\"range\", \"port\": \"rail_5v\", \"after\"", "", ""};
        check_cond(state, written > 0 && written < (int)sizeof tests
                   && replace_text(second, system_scenario_text, &load)
                   && replace_text(first, second, &kind)
                   && replace_text(g_text, first, &more)
                   && bind_texts(g_text, g_other)
                   && g_binding.tests[1].points == 4U
                   && !g_binding.tests[2].covers
                   && g_binding.tests[2].points == 0U, kinds[i]);
    }
}

/* One sample does not show a dip that recovers. */
static void test_final(TestState *state)
{
    static const Edit point = {
        "\"nominal\", \"conditions\": [{\"name\": \"input\"",
        "\"transient\", \"conditions\": [{\"name\": \"input\"", "", ""};
    static const Edit kind = {"\"range\"", "\"final\"", "measure_mismatch",
                              "a transient that recovers"};
    static char voltage[TEST_TEXT_CAP];
    check_cond(state, replace_text(voltage, system_requirements_text, &volts)
               && replace_text(g_other, voltage, &point)
               && replace_text(g_text, system_scenario_text, &kind), "final");
    check_cond(state, bind_texts(g_text, voltage), "final of a nominal point");
    static const Edit worst = {
        "\"nominal\", \"conditions\": [{\"name\": \"input\"",
        "\"worst_case\", \"conditions\": [{\"name\": \"input\"", "", ""};
    static char corner[TEST_TEXT_CAP];
    check_cond(state, replace_text(corner, voltage, &worst)
               && bind_texts(g_text, corner), "final of a worst case");
    check_edit(state, bind_texts(g_text, g_other), CP_STATUS_INPUT, &kind);
    check_cond(state, bind_texts(system_scenario_text, g_other)
               && !g_binding.tests[1].steady, "range of a transient");
    check_cond(state, bind_texts(system_scenario_text, system_requirements_text)
               && !g_binding.tests[0].steady && g_binding.tests[1].steady,
               "a steady state");
}

static void test_wrontest_scenario_binding(TestState *state)
{
    static const Edit edits[] = {
        {"\"reference\": \"GND\"", "\"reference\": \"0V\"", "unknown_net",
         "Reference 0V"},
        {"\"reference\": \"GND\"", "\"reference\": \"+5V\"",
         "contradictory_binding", "Port rail_5v"},
        {"\"net\": \"+3V3\"", "\"net\": \"3V3\"", "unknown_net",
         "Port rail_3v3"},
        {"\"net\": \"+3V3\"", "\"net\": \"VIN\"", "pin_not_in_net",
         "component c_u2, pin 3"},
        {"\"pin\": \"3\"", "\"pin\": \"9\"", "unknown_pin",
         "component c_u1, pin 9"},
        {"\"c_u1\"", "\"c_u7\"", "unknown_pin", "component c_u7"},
        {"\"requirement\": \"SEQ-01\"", "\"requirement\": \"SEQ-02\"",
         "unknown_requirement", "SEQ-02"},
        {"\"requirement\": \"PROT-01\"", "\"requirement\": \"PROT-02\"",
         "unknown_requirement", "PROT-02"},
        {"\"requirement\": \"PROT-01\"", "\"requirement\": \"SEQ-01\"",
         "contradictory_binding", "SEQ-01"},
        {"openmodelica:start-sequence", "openmodelica:other",
         "unknown_method", "openmodelica:other"},
        {"openmodelica:start-sequence", "openmodelica:bench",
         "unknown_method", "openmodelica:bench"},
        {"openmodelica:start-sequence", "ngspice:start", "unknown_method",
         "ngspice:start"},
        {"\"to\": {\"port\": \"rail_3v3\"", "\"to\": {\"port\": \"rail_5v\"",
         "subject_mismatch", "rail_5v"},
        {"\"range\", \"port\": \"rail_5v\"",
         "\"range\", \"port\": \"in_5v\"", "incompatible_unit", "in_5v"},
        {", \"after\": {\"value\": 10, \"unit\": \"ms\"}", "",
         "missing_information", "the member after"},
        {"\"condition\": \"load\"", "\"condition\": \"lod\"",
         "unknown_condition", "lod"},
        {"\"condition\": \"load\"", "\"condition\": \"load_mode\"",
         "unknown_condition", "load_mode"},
        {"{\"name\": \"iLoad\", \"condition\": \"load\"}, ", "",
         "unbound_condition", "load"},
        {"\"load_mode\": {\"condition\": \"load_mode\", \"mode\": \"continuous\"},",
         "", "unbound_condition", "load_mode"},
        {"\"condition\": \"load_mode\"", "\"condition\": \"mode\"",
         "unknown_condition", "mode"},
        {"\"parameters\": [{\"name\": \"vIn\", \"condition\": \"input\"}],", "",
         "unbound_condition", "input"}};
    for (size_t i = 0U; i < sizeof edits / sizeof edits[0]; ++i) {
        const bool edited = replace_text(g_text, system_scenario_text,
                                         &edits[i]);
        check_cond(state, edited, edits[i].find);
        check_edit(state, (bool)(edited
                   && bind_texts(g_text, system_requirements_text)),
                   CP_STATUS_INPUT, &edits[i]);
    }
}

/* A measure must check each limit of the requirement. Without that, a rail at
 * 0 V passes a requirement from 4.75 V to 5.25 V with the measure maximum. */
static void test_kinds(TestState *state)
{
    static const char low[] = "\"min\": {\"value\": 4.75, \"unit\": \"V\"}";
    static const char high[] = "\"max\": {\"value\": 5.25, \"unit\": \"V\"}";
    static const char both[] = "\"min\": {\"value\": 4.75, \"unit\": \"V\"}, \"max\": {\"value\": 5.25, \"unit\": \"V\"}";
    static const char *const kinds[] = {"range", "minimum", "maximum",
                                        "final"};
    static const struct {
        const char *limits;
        const char *measurement;
        bool good[4];
    } cases[] = {
        {low, "steady_state_voltage", {true, true, false, false}},
        {high, "steady_state_voltage", {true, false, true, false}},
        {both, "steady_state_voltage", {true, false, false, false}},
        {low, "voltage", {true, true, false, true}},
        {high, "voltage", {true, false, true, true}},
        {both, "voltage", {true, false, false, true}}};
    static char half[TEST_TEXT_CAP];
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        const Edit limit = {low, cases[i].limits, "", ""};
        const Edit name = {"steady_state_voltage", cases[i].measurement, "",
                           ""};
        check_cond(state, replace_text(half, system_requirements_text, &limit)
                   && replace_text(g_other, half, &name), "limits");
        for (size_t k = 0U; k < sizeof kinds / sizeof kinds[0]; ++k) {
            static const char *const wanted[] = {"",
                "the measure minimum does not check it. Use the measure range",
                "the measure maximum does not check it. Use the measure range",
                "one sample, and it does not show a steady state. Use the measure range"};
            const Edit kind = {"range", kinds[k], "measure_mismatch",
                               wanted[k]};
            check_cond(state, replace_text(g_text, system_scenario_text,
                                           &kind), "kind");
            const bool good = bind_texts(g_text, g_other);
            if (cases[i].good[k]) {
                check_cond(state, good, kinds[k]);
            } else {
                check_edit(state, good, CP_STATUS_INPUT, &kind);
            }
        }
    }
}

static void test_wrong_requirement_binding(TestState *state)
{
    static const Edit edits[] = {
        {"\"measurement\": \"time\", \"limits\": {\"max\": {\"value\": 10, \"unit\": \"ms\"}}",
         "\"measurement\": \"voltage\", \"limits\": {\"max\": {\"value\": 10, \"unit\": \"V\"}}",
         "incompatible_unit", "rail_3v3"},
        {"\"min\": 0.5, \"max\": 0.5, \"unit\": \"A\"",
         "\"min\": 0.5, \"max\": 0.5, \"unit\": \"W\"", "incompatible_unit",
         "load"}};
    for (size_t i = 0U; i < 2U; ++i) {
        const bool edited = replace_text(g_other, system_requirements_text,
                                    &edits[i]);
        check_cond(state, edited, edits[i].find);
        check_edit(state, (bool)(edited
                   && bind_texts(system_scenario_text, g_other)),
                   CP_STATUS_INPUT, &edits[i]);
    }
    const CpSystemBindInput input = {&test_scenario, &g_graph, &g_document,
                                     &g_current};
    static const Edit stale[] = {
        {"", "", "review_stale",
         "rails.circuit.json is not the file that was reviewed. Its digest is now fnv1a64:00000000000000ff"},
        {"", "", "review_stale", "requirements.json"},
        {"", "", "review_stale", "RailSequence.mo"}};
    for (size_t i = 0U; i < 3U; ++i) {
        char *digest[] = {g_current.circuit, g_current.requirements,
                          g_current.model};
        check_cond(state, bind_texts(system_scenario_text,
                                     system_requirements_text), "fresh");
        (void)cp_copy(digest[i], CP_SYSTEM_DIGEST_CAP,
                      "fnv1a64:00000000000000ff");
        check_edit(state, cp_system_bind(&input, &g_binding, &test_error),
                   CP_STATUS_INPUT, &stale[i]);
    }
}

static void test_binding(TestState *state)
{
    CpError error;
    check_cond(state, cp_circuit_import_json(system_circuit_text,
                                             strlen(system_circuit_text),
                                             &g_workspace, &g_graph, &error),
               "circuit");
    test_valid_binding(state);
    test_cover(state);
    test_wrontest_scenario_binding(state);
    test_wrong_requirement_binding(state);
    test_kinds(state);
    test_pairs(state);
    test_dropped(state);
    test_ignored_mode(state);
    test_order(state);
    test_final(state);
}

/* Model source */

static void test_permitted_source(TestState *state)
{
    static const char *const good[] = {
        "model A \"import annotation 'x'\" Real x; end A;",
        "// external within\r\nmodel A /* print \xC3\xBC \n terminate */ end A;",
        "model A \"\\\"print\\\\\" \"\xE2\x84\xA6\" end A;",
        "model A Real printer=1.5e-3; Real x_import = 2.; Real e1 = 3e+2; end A;",
        "model A Real x[2,3]; equation x .+ 1 <> {0}; a.b^2 >= -1; end A;",
        "model A equation assert(time < 1, \"x\"); when sample(0, 1) then end when; end A;",
        "/**/ model A end A; //",
        "model A Real cdRail; Real getError; Real my_Modelica; stream Real h; Real annotations; end A;",
        "\t\n"};
    for (size_t i = 0U; i < sizeof good / sizeof good[0]; ++i) {
        check_cond(state, cp_system_source_check(good[i], strlen(good[i]),
                                                 &test_error), good[i]);
    }
}

static void test_forbidden_names(TestState *state)
{
    static const char *const names[] = {
        "external", "annotation", "import", "within", "pure", "impure",
        "Modelica", "ModelicaServices", "Complex", "ExternalObject",
        "loadResource", "terminate", "print", "classDirectory",
        "getInstanceName", "getErrorString", "buildModel", "cd", "loadFile",
        "getEnvironmentVar", "setCommandLineOptions", "OpenModelica", "OpenModelica_x",
        "ModelicaInternal_print", "OMC", "OMC_x", "__OpenModelica_x", "__x"};
    for (size_t i = 0U; i < sizeof names / sizeof names[0]; ++i) {
        char text[128];
        char message[96];
        const Edit edit = {"", "", "unsupported_model", message};
        (void)snprintf(message, sizeof message, "the name %s in line 3.",
                       names[i]);
        (void)snprintf(text, sizeof text, "model A\n/*\n*/ y=2e3%s(1);",
                       names[i]);
        check_edit(state, cp_system_source_check(text, strlen(text),
                                                 &test_error),
                   CP_STATUS_SCOPE, &edit);
        (void)snprintf(text, sizeof text, "\n\nmodel A x = .%s.y;", names[i]);
        check_edit(state, cp_system_source_check(text, strlen(text),
                                                 &test_error),
                   CP_STATUS_SCOPE, &edit);
    }
}

static void test_wrong_source(TestState *state)
{
    static const Edit scope[] = {
        {"model 'external' end;", "", "unsupported_model",
         "single quotation marks in line 1"},
        {"\nmodel \xC3\xBC end;", "", "unsupported_model",
         "not ASCII outside a comment and a string in line 2"},
        {"\xEF\xBB\xBFmodel A end A;", "", "unsupported_model", "not ASCII"},
        {"model A x = $Code(1);", "", "unsupported_model", "character $"},
        {"model A\n#include\n", "", "unsupported_model",
         "character # in line 2"},
        {"model A x = a \\ b;", "", "unsupported_model", "character \\"},
        {"/* \" */ print(\"*/\");", "", "unsupported_model", "name print"},
        {"\"\\\\\" print(\"x\");", "", "unsupported_model", "name print"},
        {"/* /* */ print */", "", "unsupported_model", "name print"},
        {"model A x = 2external;", "", "unsupported_model", "name external"},
        {"/*/ x */ print", "", "unsupported_model", "name print"}};
    static const Edit malformed[] = {
        {"", "", "malformed_model", "no text"},
        {"model A\n/* open", "", "malformed_model",
         "a comment without an end in line 2"},
        {"model A /*/", "", "malformed_model", "a comment without an end"},
        {"\n\nx = \"open\\\"\n;", "", "malformed_model",
         "a string without an end in line 3"},
        {"x = \"\\", "", "malformed_model", "a string without an end"},
        {"// a\rexternal", "", "malformed_model", "control character"},
        {"model A \x01 end A;", "", "malformed_model", "control character"},
        {"model A \xFF end A;", "", "malformed_model", "UTF-8"}};
    for (size_t i = 0U; i < sizeof scope / sizeof scope[0]; ++i) {
        check_edit(state, cp_system_source_check(scope[i].find,
                                                 strlen(scope[i].find),
                                                 &test_error),
                   CP_STATUS_SCOPE, &scope[i]);
    }
    for (size_t i = 0U; i < sizeof malformed / sizeof malformed[0]; ++i) {
        check_edit(state, cp_system_source_check(malformed[i].find,
                                                 strlen(malformed[i].find),
                                                 &test_error),
                   CP_STATUS_INPUT, &malformed[i]);
    }
    static const Edit nul = {"", "", "malformed_model", "control character"};
    static const Edit large = {"", "", "limit_exceeded", "256 KiB"};
    check_edit(state, cp_system_source_check("a\0b", 3U, &test_error),
               CP_STATUS_INPUT, &nul);
    memset(g_text, ' ', sizeof g_text);
    check_cond(state, cp_system_source_check(g_text, CP_SYSTEM_MODEL_MAX_BYTES,
                                             &test_error), "256 KiB of source");
    check_edit(state, cp_system_source_check(g_text,
                                             CP_SYSTEM_MODEL_MAX_BYTES + 1U,
                                             &test_error),
               CP_STATUS_INPUT, &large);
}

/* Variable list */

static bool check_list(const char *text)
{
    const CpSystemVariablesInput input = {&test_scenario, &g_binding, text,
                                          strlen(text)};
    return cp_system_variables_check(&input, &test_error);
}

static void check_lists(TestState *state, CpStatus status, const Edit *edits,
                        size_t count)
{
    for (size_t i = 0U; i < count; ++i) {
        const bool edited = replace_text(g_text, system_variables_text,
                                         &edits[i]);
        check_cond(state, edited, edits[i].find);
        check_edit(state, (bool)(edited && check_list(g_text)), status,
                   &edits[i]);
    }
}

static void test_variables(TestState *state)
{
    static const Edit edits[] = {
        {"name = \"v5\"", "name = \"v6\"", "unknown_variable", "v5"},
        {"name = \"tDelay\"", "name = \"tDelay2\"", "unknown_variable",
         "tDelay"},
        {"unit=\"V\"", "unit=\"mV\"", "incompatible_unit", "v5"},
        {" unit=\"V\"", "", "incompatible_unit", "v5"},
        {"unit=\"V\"", "displayUnit=\"V\"", "incompatible_unit", "v5"},
        {"unit=\"s\"", "unit=\"ms\"", "incompatible_unit", "tDelay"},
        {"unit=\"V\"", "unit=\"VVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVV\"",
         "incompatible_unit", "v5"},
        {"Real start=\"0.0\" fixed=\"true\" unit=\"V\"",
         "Integer start=\"0\" unit=\"V\"", "unsupported_variable", "v5"},
        {"variability = \"continuous\"", "variability = \"parameter\"",
         "unsupported_variable", "v5"},
        {"variability = \"continuous\"", "variability = \"constant\"",
         "unsupported_variable", "v5"},
        {"variability = \"parameter\"", "variability = \"continuous\"",
         "unsupported_variable", "iLoad"},
        {"variability = \"parameter\" isDiscrete = \"false\"\n    causality = \"local\" isValueChangeable = \"true\"",
         "variability = \"parameter\" isValueChangeable = \"false\"",
         "unsupported_variable", "iLoad"}};
    static const Edit damaged[] = {
        {"name = \"good\"", "name = \"v5\"", "variable_list_malformed",
         "two times"},
        {"name = \"good\"", "name = \"iLoad\"", "variable_list_malformed",
         "two times"},
        {"</fmiModelDescription>", "", "variable_list_malformed",
         "not complete"},
        {"</fmiModelDescription>", "</fmiModelDescription></fmiModelDescription>",
         "variable_list_malformed", "unknown form"},
        {"<!-- <ScalarVariable name=\"no\"> -->", "<!-- ",
         "variable_list_malformed", "not complete"},
        {"</ScalarVariable>", "", "variable_list_malformed", "not complete"},
        {"unit=\"V\" />", "unit=\"V\" >", "variable_list_malformed",
         "not complete"},
        {"unit=\"V\" />", "unit=V />", "variable_list_malformed",
         "not complete"},
        {"unit=\"V\" />", "unit />", "variable_list_malformed",
         "not complete"},
        {"<ModelVariables>", "<ModelVariables>x", "variable_list_malformed",
         "not complete"},
        {"<ModelVariables>", "<![CDATA[x]]>", "variable_list_malformed",
         "not complete"},
        {"b > c\"", "b > c", "variable_list_malformed", "not complete"}};
    check_cond(state, bind_texts(system_scenario_text,
                                 system_requirements_text)
               && check_list(system_variables_text), "valid variable list");
    check_lists(state, CP_STATUS_INPUT, edits, sizeof edits / sizeof edits[0]);
    check_lists(state, CP_STATUS_TOOL, damaged,
                sizeof damaged / sizeof damaged[0]);
    static const Edit empty = {"", "", "variable_list_malformed", "empty"};
    check_edit(state, check_list(""), CP_STATUS_TOOL, &empty);
}

int main(void)
{
    TestState state = {0, 0};
    test_decimal(&state);
    test_units(&state);
    test_system_scenario(&state);
    test_binding(&state);
    test_permitted_source(&state);
    test_forbidden_names(&state);
    test_wrong_source(&state);
    test_variables(&state);
    test_system_series(&state);
    if (state.failures != 0) {
        (void)fprintf(stderr, "%d of %d checks failed\n", state.failures,
                      state.checks);
        return 1;
    }
    (void)printf("PASS system simulation core (%d checks)\n", state.checks);
    return 0;
}
