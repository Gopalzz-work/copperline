/* The loader of copperline.scenario/1. */
#include "test_system_sim.h"
#include <stdio.h>
#include <string.h>
#include "system_sim_texts.h"

static char g_text[TEST_TEXT_CAP];
static char g_other[TEST_TEXT_CAP];
static CpJsonTree g_tree;

bool load_scenario(const char *text)
{
    return cp_system_scenario_load(text, strlen(text), &g_tree, &test_scenario,
                                   &test_error);
}

static void check_scenario(TestState *state, const Edit *edits, size_t count)
{
    for (size_t i = 0U; i < count; ++i) {
        const bool edited = replace_text(g_text, system_scenario_text,
                                         &edits[i]);
        check_cond(state, edited, edits[i].with);
        check_edit(state, (bool)(edited && load_scenario(g_text)),
                   CP_STATUS_INPUT, &edits[i]);
    }
}

static void test_valid_scenario(TestState *state)
{
    const CpSystemScenario *s = &test_scenario;
    check_cond(state, load_scenario(system_scenario_text)
               && test_error.reason[0] == '\0',
               "valid scenario");
    check_cond(state, s->port_count == 3U && s->ports[0].pin_count == 2U
               && s->ports[2].dimension == CP_DIM_CURRENT
               && strcmp(s->ports[1].variable, "b.v[2]") == 0, "ports");
    check_cond(state, s->assumption_count == 1U && s->gap_count == 1U
               && s->solver.stop_steps == INT64_C(20000000000000)
               && s->solver.intervals == 2000U
               && strcmp(s->solver.tolerance, "1e-8") == 0, "solver");
    const CpSystemTest *t = &s->tests[0];
    check_cond(state, s->test_count == 2U && t->parameter_count == 2U
               && strcmp(t->parameters[0].condition, "load") == 0
               && t->parameters[1].value.value_micro == 2000000
               && t->has_mode && t->mode == CP_LOAD_MODE_CONTINUOUS
               && t->measure.kind == CP_SYSTEM_DELAY && t->measure.has_from
               && t->measure.from.port == 0U && t->measure.to.port == 1U
               && !t->measure.to.falls
               && t->measure.to.level.value_micro == 3000000, "delay test");
    check_cond(state, !s->tests[1].has_mode
               && s->tests[1].measure.kind == CP_SYSTEM_RANGE
               && s->tests[1].measure.has_after
               && !s->tests[1].measure.has_before, "range test");
}

/* Optional members can be absent or empty. */
static void test_optional_members(TestState *state)
{
    static const Edit edits[] = {
        {"[{\"behaviour\": \"Current limit of U1\", \"requirement\": \"PROT-01\"}]",
         "[]", "", ""},
        {"\"not_modelled\": [{\"behaviour\": \"Current limit of U1\", \"requirement\": \"PROT-01\"}],",
         "", "", ""},
        {"\"parameters\": [{\"name\": \"vIn\", \"condition\": \"input\"}],", "",
         "", ""},
        {"[{\"name\": \"vIn\", \"condition\": \"input\"}]", "[]", "", ""},
        {"\"from\": {\"port\": \"rail_5v\", \"rises_to\": {\"value\": 4.5, \"unit\": \"V\"}},",
         "", "", ""},
        {", \"after\": {\"value\": 10, \"unit\": \"ms\"}", "", "", ""},
        {", \"after\"", ", \"before\"", "", ""},
        {"\"1e-8\"", "\"1e-12\"", "", ""},
        {"\"1e-8\"", "\"0.001\"", "", ""},
        {"2000,", "1,", "", ""},
        {"2000,", "100000,", "", ""},
        {"\"mode\": \"continuous\"", "\"mode\": \"peak\"", "", ""},
        {"\"rail-start\"", "\"\xC3\x9C" "ber\"", "", ""}};
    for (size_t i = 0U; i < sizeof edits / sizeof edits[0]; ++i) {
        check_cond(state, replace_text(g_text, system_scenario_text, &edits[i])
                   && load_scenario(g_text), edits[i].find);
    }
}

static void test_missing_members(TestState *state)
{
    static const Edit edits[] = {
        {"\"schema\": \"copperline.scenario/1\", ", "", "missing_information",
         "document: the member schema"},
        {"\"name\": \"rail-start\",", "", "missing_information",
         "document: the member name"},
        {"\"circuit\": \"rails.circuit.json\",", "", "missing_information",
         "the member circuit"},
        {"\"requirements\": \"requirements.json\",", "", "missing_information",
         "the member requirements"},
        {", \"revision\": \"1\"", "", "missing_information",
         "model: the member revision"},
        {"\"by\": \"A. Reviewer\", ", "", "missing_information",
         "reviewed: the member by"},
        {"\"circuit\": \"fnv1a64:0000000000000001\",", "",
         "missing_information", "reviewed: the member circuit"},
        {"\"reference\": \"GND\",", "", "missing_information",
         "the member reference"},
        {"\"variable\": \"v5\", ", "", "missing_information",
         "ports[0]: the member variable"},
        {", \"pins\": [{\"component\": \"c_u2\", \"pin\": \"3\"}]", "",
         "missing_information", "ports[1]: the member pins"},
        {"[{\"component\": \"c_u2\", \"pin\": \"3\"}]", "[]",
         "missing_information", "ports[1]: the member pins"},
        {"\"component\": \"c_u1\", ", "", "missing_information",
         "ports[0].pins[0]: the member component"},
        {"\"assumptions\": [\"The source has no current limit.\"],", "",
         "missing_information", "the member assumptions"},
        {"[\"The source has no current limit.\"]", "[]",
         "missing_information", "the member assumptions"},
        {"\"behaviour\": \"Current limit of U1\", ", "",
         "missing_information", "not_modelled[0]: the member behaviour"},
        {"\"stop\": {\"value\": 20, \"unit\": \"ms\"}, ", "",
         "missing_information", "solver: the member stop"},
        {"\"intervals\": 2000, ", "", "missing_information",
         "solver: the member intervals"},
        {", \"tolerance\": \"1e-8\"", "", "missing_information",
         "solver: the member tolerance"},
        {"\"value\": 20, ", "", "missing_information",
         "solver.stop: the member value"},
        {"\"value\": 20, \"unit\": \"ms\"", "\"value\": 20",
         "missing_information", "solver.stop: the member unit"},
        {"\"method\": \"openmodelica:steady\",", "", "missing_information",
         "tests[1]: the member method"},
        {", \"source\": \"U2 data sheet, table 5\"", "",
         "missing_information", "tests[0].parameters[1]: the member source"},
        {", \"condition\": \"load\"", "", "missing_information",
         "tests[0].parameters[0]: the member condition or value"},
        {"\"condition\": \"load_mode\", ", "", "missing_information",
         "tests[0].load_mode: the member condition"},
        {"\"kind\": \"delay\",", "", "missing_information",
         "tests[0].measure: the member kind"},
        {",\n\"to\": {\"port\": \"rail_3v3\", \"rises_to\": {\"value\": 3.0, \"unit\": \"V\"}}",
         "", "missing_information", "tests[0].measure: the member to"},
        {", \"rises_to\": {\"value\": 3.0, \"unit\": \"V\"}", "",
         "missing_information",
         "tests[0].measure.to: the member rises_to or falls_to"},
        {"\"port\": \"rail_5v\", \"after\"", "\"after\"",
         "missing_information", "tests[1].measure: the member port"}};
    check_scenario(state, edits, sizeof edits / sizeof edits[0]);
}

static void test_wrong_members(TestState *state)
{
    static const Edit edits[] = {
        {"{\"schema\"", "{\"schema\": \"x\", \"schema\"", "duplicate_field",
         "schema"},
        {"{\"schema\"", "[\"schema\"", "malformed_json", "JSON"},
        {"{\"schema\"", "{\"date\": 1, \"schema\"", "unsupported_field",
         "date"},
        {"scenario/1", "scenario/2", "unsupported_schema", "schema"},
        {"\"file\":", "\"x\": 1, \"file\":", "unsupported_field", "model.x"},
        {"\"by\":", "\"at\": \"x\", \"by\":", "unsupported_field",
         "reviewed.at"},
        {"\"variable\": \"v5\"", "\"variable\": \"v5\", \"x\": 1",
         "unsupported_field", "ports[0].x"},
        {"\"pin\": \"3\"", "\"pin\": \"3\", \"x\": 1", "unsupported_field",
         "ports[0].pins[0].x"},
        {"\"behaviour\"", "\"x\": 1, \"behaviour\"", "unsupported_field",
         "not_modelled[0].x"},
        {"\"stop\"", "\"start\": 1, \"stop\"", "unsupported_field",
         "solver.start"},
        {"\"value\": 20,", "\"value\": 20, \"x\": 1,", "unsupported_field",
         "solver.stop.x"},
        {"\"load_mode\": {", "\"load_mode\": {\"x\": 1, ",
         "unsupported_field", "tests[0].load_mode.x"},
        {"\"condition\": \"load\"", "\"condition\": \"load\", \"value\": 1",
         "unsupported_field", "tests[0].parameters[0].value"},
        {"\"kind\": \"delay\"", "\"kind\": \"delay\", \"after\": 1",
         "unsupported_field", "tests[0].measure.after"},
        {"\"kind\": \"range\"", "\"kind\": \"range\", \"to\": 1",
         "unsupported_field", "tests[1].measure.to"},
        {"\"name\": \"rail-start\"", "\"name\": 5", "malformed_field",
         "name: A text"},
        {"\"name\": \"rail-start\"", "\"name\": null", "malformed_field",
         "name: A text"},
        {"\"name\": \"rail-start\"", "\"name\": \"\"", "invalid_value",
         "name: The text is empty"},
        {"\"name\": \"rail-start\"", "\"name\": \"  \"", "invalid_value",
         "name: The text is empty"},
        {"\"name\": \"rail-start\"", "\"name\": \"a\\nb\"", "invalid_value",
         "control character"},
        {"\"name\": \"rail-start\"", "\"name\": \"a\\u0000b\"",
         "malformed_json", "name"},
        {"\"rail-start\"",
         "\"0123456789012345678901234567890123456789012345678901234567890123\"",
         "limit_exceeded", "name: The text is too long"},
        {"[\"The source has no current limit.\"]", "[\"\"]", "invalid_value",
         "assumptions[0]"},
        {"[\"The source has no current limit.\"]", "\"x\"", "malformed_field",
         "assumptions: An array"},
        {"\"solver\": {", "\"solver\": 5, \"tests\": {", "duplicate_field",
         "tests"},
        {"{\"file\": \"RailSequence.mo\", \"name\": \"RailSequence\", \"revision\": \"1\"}",
         "\"x\"", "malformed_field", "model: An object"},
        {"\"rails.circuit.json\"", "\"/etc/rails.json\"", "invalid_value",
         "circuit: A relative file name"},
        {"\"rails.circuit.json\"", "\"../rails.json\"", "invalid_value",
         "circuit: A relative file name"},
        {"\"requirements.json\"", "\"a/../../r.json\"", "invalid_value",
         "requirements: A relative file name"},
        {"\"RailSequence.mo\"", "\"C:/x.mo\"", "invalid_value",
         "model.file: A relative file name"},
        {"\"name\": \"RailSequence\"", "\"name\": \"A.B\"", "invalid_value",
         "model.name: A Modelica name"},
        {"\"name\": \"RailSequence\"", "\"name\": \"A, x=system(1)\"",
         "invalid_value", "model.name: A Modelica name"},
        {"fnv1a64:0000000000000001", "fnv1a64:000000000000000A",
         "invalid_value", "reviewed.circuit: A digest"},
        {"fnv1a64:0000000000000003", "sha256:0000000000000003",
         "invalid_value", "reviewed.model: A digest"}};
    check_scenario(state, edits, sizeof edits / sizeof edits[0]);
}

static void test_wrong_ports(TestState *state)
{
    static const Edit edits[] = {
        {"\"variable\": \"v5\"", "\"variable\": \"der(v5)\"", "invalid_value",
         "ports[0].variable: A component path"},
        {"\"variable\": \"v5\"", "\"variable\": \"a..b\"", "invalid_value",
         "ports[0].variable"},
        {"\"variable\": \"v5\"", "\"variable\": \"a|b\"", "invalid_value",
         "ports[0].variable"},
        {"\"variable\": \"v5\"", "\"variable\": \"a[1,2]\"", "invalid_value",
         "ports[0].variable"},
        {"\"variable\": \"v5\"", "\"variable\": \"b.v[2]\"",
         "duplicate_variable", "ports[1]"},
        {"\"rail_3v3\"", "\"rail_5v\"", "duplicate_port", "ports[1]"},
        {"\"unit\": \"V\"", "\"unit\": \"volt\"", "invalid_value",
         "ports[0].unit"},
        {"\"unit\": \"V\"", "\"unit\": \"mV\"", "incompatible_unit",
         "ports[0].unit"},
        {"\"unit\": \"V\"", "\"unit\": \"s\"", "incompatible_unit",
         "ports[0].unit"},
        {"\"unit\": \"V\"", "\"unit\": \"A\"", "invalid_value",
         "exactly one pin"},
        {"{\"component\": \"c_u2\", \"pin\": \"1\"}]}",
         "{\"component\": \"c_u1\", \"pin\": \"3\"}]}", "duplicate_pin",
         "ports[0].pins[1]"}};
    check_scenario(state, edits, sizeof edits / sizeof edits[0]);
}

static void test_wrong_tests(TestState *state)
{
    static const Edit edits[] = {
        {"\"value\": 20,", "\"value\": 0,", "invalid_value", "above 0"},
        {"\"value\": 20,", "\"value\": -20,", "invalid_value", "negative"},
        {"\"value\": 20,", "\"value\": 2e1,", "invalid_number", "solver.stop"},
        {"\"value\": 20,", "\"value\": 0.0000001,", "invalid_number",
         "solver.stop"},
        {"\"value\": 20, \"unit\": \"ms\"",
         "\"value\": 9224, \"unit\": \"s\"", "invalid_number", "solver.stop"},
        {"\"value\": 20,", "\"value\": \"20\",", "malformed_field",
         "solver.stop.value"},
        {"\"value\": 20, \"unit\": \"ms\"", "\"value\": 20, \"unit\": \"V\"",
         "incompatible_unit", "solver.stop"},
        {"2000,", "0,", "invalid_value", "solver.intervals"},
        {"2000,", "100001,", "invalid_value", "solver.intervals"},
        {"2000,", "2.5,", "invalid_value", "solver.intervals"},
        {"2000,", "\"2000\",", "malformed_field", "solver.intervals"},
        {"\"1e-8\"", "\"9e-13\"", "invalid_value", "solver.tolerance"},
        {"\"1e-8\"", "\"0.0010001\"", "invalid_value", "solver.tolerance"},
        {"\"1e-8\"", "\"1e-8, x=1\"", "invalid_value", "solver.tolerance"},
        {"\"1e-8\"", "1e-8", "malformed_field", "solver.tolerance"},
        {"\"1e-8\"", "\"+1e-6\"", "invalid_value", "solver.tolerance"},
        {"\"iLoad\"", "\"startTime\"", "reserved_parameter",
         "tests[0].parameters[0]"},
        {"\"iLoad\"", "\"stopTime\"", "reserved_parameter",
         "tests[0].parameters[0]"},
        {"\"iLoad\"", "\"stepSize\"", "reserved_parameter",
         "tests[0].parameters[0]"},
        {"\"iLoad\"", "\"tolerance\"", "reserved_parameter",
         "tests[0].parameters[0]"},
        {"\"iLoad\"", "\"solver\"", "reserved_parameter",
         "tests[0].parameters[0]"},
        {"\"iLoad\"", "\"outputFormat\"", "reserved_parameter",
         "tests[0].parameters[0]"},
        {"\"tDelay\"", "\"variableFilter\"", "reserved_parameter",
         "tests[0].parameters[1]"},
        {"\"name\": \"tDelay\"", "\"name\": \"iLoad\"", "duplicate_parameter",
         "tests[0].parameters[1]"},
        {"\"name\": \"tDelay\", \"value\": 2, \"unit\": \"ms\", \"source\": \"U2 data sheet, table 5\"",
         "\"name\": \"tDelay\", \"condition\": \"load\"",
         "duplicate_condition", "tests[0].parameters[1]"},
        {"\"mode\": \"continuous\"", "\"mode\": \"unspecified\"",
         "invalid_value", "tests[0].load_mode.mode"},
        {"\"kind\": \"range\"", "\"kind\": \"mean\"", "invalid_value",
         "tests[1].measure.kind"},
        {"\"from\": {\"port\": \"rail_5v\"", "\"from\": {\"port\": \"x\"",
         "unknown_port", "tests[0].measure.from"},
        {"\"rises_to\"", "\"falls_to\": 1, \"rises_to\"", "invalid_value",
         "one of the members"},
        {"4.5, \"unit\": \"V\"", "4.5, \"unit\": \"A\"", "incompatible_unit",
         "tests[0].measure.from.rises_to"},
        {"\"value\": 10,", "\"value\": 20,", "invalid_window",
         "tests[1].measure"},
        {"\"value\": 10,", "\"value\": 21,", "invalid_window",
         "beyond the stop time"},
        {"{\"value\": 10, \"unit\": \"ms\"}",
         "{\"value\": 10, \"unit\": \"ms\"}, \"before\": {\"value\": 10000, \"unit\": \"us\"}",
         "invalid_window", "tests[1].measure"},
        {"\"after\": {\"value\": 10,", "\"before\": {\"value\": 0,",
         "invalid_window", "tests[1].measure"},
        {"\"after\": {\"value\": 10,", "\"before\": {\"value\": 21,",
         "invalid_window", "tests[1].measure.before"}};
    check_scenario(state, edits, sizeof edits / sizeof edits[0]);
}

/* Repeat one array item until its array has count items. */
typedef struct {
    const char *before; /* The text before the first item. */
    const char *format; /* The item, with one number. */
    int limit;
} Repeat;

static bool repeat_item(const Repeat *r, int count)
{
    const char *at = strstr(system_scenario_text, r->before);
    if (at == NULL) {
        return false;
    }
    size_t used = (size_t)(at - system_scenario_text) + strlen(r->before);
    memcpy(g_text, system_scenario_text, used);
    for (int i = 0; i < count; ++i) {
        /* The formats are constants of this file. */
        const char *number = strchr(r->format, '#');
        used += (size_t)snprintf(&g_text[used], TEST_TEXT_CAP - used,
                                 "%.*s%d%s, ", (int)(number - r->format),
                                 r->format, i, number + 1);
    }
    (void)snprintf(&g_text[used], TEST_TEXT_CAP - used, "%s",
                   at + strlen(r->before));
    return true;
}

static void test_counts(TestState *state)
{
    static const Repeat repeats[] = {
        {"\"ports\": [", "{\"name\": \"p#\", \"variable\": \"p\", \"unit\": \"W\", \"net\": \"+5V\", \"pins\": [{\"component\": \"c_u2\", \"pin\": \"1\"}]}",
         CP_SYSTEM_MAX_PORTS - 3},
        {"\"assumptions\": [", "\"a#\"", CP_SYSTEM_MAX_ASSUMPTIONS - 1},
        {"\"not_modelled\": [", "{\"behaviour\": \"b#\", \"requirement\": \"PROT-01\"}",
         CP_SYSTEM_MAX_GAPS - 1},
        {"\"tests\": [", "{\"requirement\": \"R#\", \"method\": \"m\", \"measure\": {\"kind\": \"final\", \"port\": \"in_5v\"}}",
         CP_SYSTEM_MAX_TESTS - 2},
        {"\"parameters\": [", "{\"name\": \"p#\", \"value\": 1, \"unit\": \"V\", \"source\": \"s\"}",
         CP_SYSTEM_MAX_PARAMETERS - 2},
        {"\"pins\": [", "{\"component\": \"c_u1\", \"pin\": \"1#\"}",
         CP_SYSTEM_MAX_PINS - 2}};
    static const Edit over = {"", "", "limit_exceeded", "too many items"};
    for (size_t i = 0U; i < sizeof repeats / sizeof repeats[0]; ++i) {
        const Repeat *r = &repeats[i];
        const Edit unique = {"\"variable\": \"p\"", "\"variable\": \"p", "", ""};
        bool good = repeat_item(r, r->limit);
        /* Each port needs its own variable. */
        for (int k = 0; good && i == 0U && k < r->limit; ++k) {
            char with[32];
            const Edit edit = {unique.find, with, "", ""};
            (void)snprintf(with, sizeof with, "\"variable\": \"p%d\"", k);
            good = replace_text(g_other, g_text, &edit);
            memcpy(g_text, g_other, strlen(g_other) + 1U);
        }
        check_cond(state, good && load_scenario(g_text), r->before);
        good = repeat_item(r, r->limit + 1);
        check_edit(state, (bool)(good && load_scenario(g_text)),
                   CP_STATUS_INPUT, &over);
    }
}

static void test_scenario_size(TestState *state)
{
    static const Edit over = {"", "", "limit_exceeded", "limits of the engine"};
    static const Edit empty = {"", "", "malformed_json", "JSON"};
    const size_t used = strlen(system_scenario_text);
    memcpy(g_text, system_scenario_text, used);
    memset(&g_text[used], ' ', sizeof g_text - used);
    check_cond(state, cp_system_scenario_load(g_text, CP_SYSTEM_MAX_BYTES,
                                              &g_tree, &test_scenario,
                                              &test_error),
               "256 KiB");
    check_edit(state, cp_system_scenario_load(g_text, CP_SYSTEM_MAX_BYTES + 1U,
                                              &g_tree, &test_scenario,
                                              &test_error),
               CP_STATUS_INPUT, &over);
    check_edit(state, load_scenario(""), CP_STATUS_INPUT, &empty);
    check_cond(state, !cp_system_scenario_load(NULL, 0U, &g_tree,
                                               &test_scenario, &test_error), "no text");
}

/* The loader and the build script use one rule. */
static void test_tolerance(TestState *state)
{
    static const char *const good[] = {"1e-12", "0.001", "1E-3", "2.5e-6",
                                       "0.1e-3"};
    static const char *const bad[] = {"", "+1e-6", "-1e-6", "1e-13", "0.0011",
        ".5e-6", "1.", "1e-6 ", "nan", "0.0000000000001e8", "1e-6;x"};
    for (size_t i = 0U; i < sizeof good / sizeof good[0]; ++i) {
        check_cond(state, cp_system_is_tolerance(good[i]), good[i]);
    }
    for (size_t i = 0U; i < sizeof bad / sizeof bad[0]; ++i) {
        check_cond(state, !cp_system_is_tolerance(bad[i]), bad[i]);
    }
    check_cond(state, !cp_system_is_tolerance(NULL), "no tolerance");
}

void test_system_scenario(TestState *state)
{
    test_tolerance(state);
    test_valid_scenario(state);
    test_optional_members(state);
    test_missing_members(state);
    test_wrong_members(state);
    test_wrong_ports(state);
    test_wrong_tests(state);
    test_counts(state);
    test_scenario_size(state);
}
