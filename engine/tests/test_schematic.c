/* Schematic plan, design and generated symbol tests. The working directory is
 * the repository root. */
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "schem_harness.h"
#include "../src/library_convert.h"
#include "../src/library_guard.h"
#include "../src/schem_values.h"
#include "../src/schem_run.h"
#include "../src/text.h"
#include "../src/uuid.h"

typedef struct {
    int failures;
    int checks;
} TestState;

static CpSchemOld old_manifest;

static void check_cond(TestState *state, bool condition, const char *label)
{
    state->checks++;
    if (!condition) {
        state->failures++;
        (void)fprintf(stderr, "FAIL %s\n", label);
    }
}

static void check_text(TestState *state, const char *actual,
                       const char *expected, const char *label)
{
    state->checks++;
    if (strcmp(actual, expected) != 0) {
        state->failures++;
        (void)fprintf(stderr, "FAIL %s: %s, expected %s (%s %s)\n", label,
                      actual, expected, harness.error.subject,
                      harness.error.error.message);
    }
}

/* Python uuid.uuid5 gave the expected values. The lengths are at the block and
 * padding limits of SHA-1. */
static void test_uuid(TestState *state)
{
    static const struct {
        size_t length;
        const char *expected;
    } cases[] = {
        {0U, "808b40d8-ce42-5bbf-9200-6b81635ce7ab"},
        {1U, "d5109453-151a-5ccc-8e3a-6e252ed9e6aa"},
        {38U, "053b3b38-7429-50c2-b419-7b8ca6aad897"},
        {39U, "5e01f620-74cb-5ffa-a948-6f66bf2861f7"},
        {40U, "7cfe4117-a937-599c-9a18-9ca0cb47b408"},
        {47U, "c70d56f4-d1ff-5ba0-87c3-36207762a392"},
        {48U, "c9f473d8-6da6-56d7-a0a4-5bcca1941515"},
        {103U, "26aca137-5862-5a50-b6bf-591fadf3730b"},
        {104U, "b4cb1ae9-b68e-5a8b-8750-39580c8eb0e5"},
        {111U, "62aab794-db8d-5e8a-84ed-df914da30b19"},
        {112U, "1db65924-37b0-51f7-b0fa-23f4c2a72150"},
        {300U, "aacf018f-584d-54e6-9ff4-704bfc218dae"}};
    char out[CP_UUID_TEXT_CAP];
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        char name[301];
        (void)memset(name, 'a', sizeof name);
        name[cases[i].length] = '\0';
        const char *const parts[] = {name};
        check_cond(state, cp_uuid_v5(parts, 1U, out), "uuid result");
        check_text(state, out, cases[i].expected, "uuid value");
    }
    const char *const root[] = {"copperline.schematic.v1", "dual-switch",
                                "root", "/"};
    check_cond(state, cp_uuid_v5(root, 4U, out), "uuid parts");
    check_text(state, out, "2eb8e814-a30b-5dc6-a103-54438a9d2969",
               "uuid of a root sheet");
    const char *const broken[] = {"a\nb"};
    check_cond(state, (bool)!cp_uuid_v5(broken, 1U, out), "uuid line feed");
    check_cond(state, (bool)!cp_uuid_v5(NULL, 0U, out), "uuid null");
}

static void check_problem(TestState *state, const char *actual,
                          const char *expected, const char *label)
{
    check_text(state, actual == NULL ? "" : actual, expected, label);
}

static void test_text(TestState *state)
{
    check_problem(state, cp_schem_text_problem("4k7 \"1%\" \\ $5 {x}"), "",
                  "plain text");
    check_problem(state, cp_schem_text_problem("\xC3\x96 \xCE\xA9 \xE2\x84\xA6"),
                  "", "unicode text");
    check_problem(state, cp_schem_text_problem("\xC3"), "invalid_utf8", "utf8");
    check_problem(state, cp_schem_text_problem("a\tb"), "control_character",
                  "tab");
    check_problem(state, cp_schem_text_problem("a\xC2\x85"),
                  "control_character", "C1 control");
    check_problem(state, cp_schem_text_problem("${A}"), "text_variable", "$");
    check_problem(state, cp_schem_text_problem("@{1+1}"), "text_variable", "@");
    check_problem(state, cp_schem_text_problem("A{slash}B"), "escape_token",
                  "token");
    check_problem(state, cp_schem_text_problem("A{dollar}B"), "escape_token",
                  "dollar token");
    check_problem(state, cp_schem_net_problem("~{RESET}"), "", "overbar");
    check_problem(state, cp_schem_net_problem("V_{CC}"), "", "subscript");
    check_problem(state, cp_schem_net_problem("OUT/A"), "", "slash");
    check_problem(state, cp_schem_net_problem("D[1]"), "", "one index");
    check_problem(state, cp_schem_net_problem("D[0..7]"), "bus_name", "range");
    check_problem(state, cp_schem_net_problem("USB{DP DM}"), "bus_name",
                  "group");
    check_problem(state, cp_schem_net_problem("${A}"), "text_variable",
                  "net variable");
    static const char *const good[] = {"a", "A-1_b", "com", "com10", "console"};
    static const char *const bad[] = {"", "-a", "a b", "a.b", "a/b", "CON",
        "nul", "Com1", "LPT9", "\xC3\x96",
        "a1234567890123456789012345678901234567890123456789012345678901234"};
    for (size_t i = 0U; i < sizeof good / sizeof good[0]; ++i) {
        check_cond(state, cp_schem_stem_ok(good[i]), good[i]);
    }
    for (size_t i = 0U; i < sizeof bad / sizeof bad[0]; ++i) {
        check_cond(state, (bool)!cp_schem_stem_ok(bad[i]), bad[i]);
    }
    char stem[CP_STEM_CAP];
    check_cond(state, cp_schem_sheet_stem("/A B/con", stem), "sheet stem");
    check_text(state, stem, "sheet-A_B-con", "sheet stem value");
    check_cond(state, (bool)(cp_natural_compare("A2", "A10") < 0
                             && cp_natural_compare("10", "9") > 0
                             && cp_natural_compare("A1", "A1") == 0
                             && cp_natural_compare("01", "1") != 0
                             && cp_natural_compare("A", "A1") < 0
                             && cp_natural_compare("B1", "A2") > 0),
               "natural order");
    check_cond(state, (bool)(cp_schem_columns("\xCE\xA9" "1") == 2U),
               "columns");
}

typedef struct {
    const char *from;
    const char *to;
    const char *reason;
} Edit;

static bool load_switch(void)
{
    return harness_fixture("dual-switch.plan.json", "dual-switch.json");
}

/* Each edit is one change of a correct input. */
static void run_edits(TestState *state, const Edit *edits, size_t count,
                      bool circuit)
{
    for (size_t i = 0U; i < count; ++i) {
        char *text = circuit ? harness.circuit_text : harness.plan_text;
        bool ready = (bool)(load_switch()
            && harness_edit(text, HARNESS_TEXT_CAP, edits[i].from,
                            edits[i].to));
        check_cond(state, ready, edits[i].from);
        check_text(state, harness_run(), edits[i].reason, edits[i].to);
        check_cond(state, (bool)(edits[i].reason[0] == '\0'
                                 || harness.error.subject[0] != '\0'),
                   "a refusal names its subject");
    }
}

static void test_plan(TestState *state)
{
    static const Edit edits[] = {
        {"schematic-plan.v1", "schematic-plan.v2", "unsupported_schema"},
        {"\"schema\": \"copperline.schematic-plan.v1\",", "", "missing_field"},
        {"\"project\": \"dual-switch\"", "\"project\": \"con\"",
         "invalid_file_name"},
        {"\"project\": \"dual-switch\"", "\"project\": \"a/b\"",
         "invalid_file_name"},
        {"\"project\": \"dual-switch\"", "\"project\": 5", "malformed_field"},
        {"\"project\": \"dual-switch\"", "\"project\": \"\"", "invalid_value"},
        {"\"project\":", "\"grid\": 1, \"project\":", "unsupported_field"},
        {"\"project\":", "\"project\": \"x\", \"project\":", "duplicate_field"},
        {"\"parts\": [", "\"parts\": ", "invalid_json"},
        {"\"dual-switch.json\"", "\"../dual-switch.json\"", "invalid_path"},
        {"\"dual-switch.json\"", "\"/tmp/x.json\"", "invalid_path"},
        {"\"switch.json\"", "\"..\\\\switch.json\"", "invalid_path"},
        {"\"record\": \"switch.json\"",
         "\"record\": \"switch.json\", \"reviewed\": \"../b.json\"",
         "invalid_path"},
        {"\"id\": \"switch\"", "\"id\": \"resistor\"", "duplicate_part"},
        {"\"part\": \"switch\"", "\"part\": \"none\"", "unknown_part"},
        {"\"component\": \"c_r9\"", "\"component\": \"c_u1\"",
         "duplicate_component"},
        {"\"fitted\": false", "\"fitted\": 0", "malformed_field"},
        {",\n      \"fitted\": false", "", "missing_field"},
        {"\"value\": \"10k\"", "\"value\": \"${VALUE}\"", "unsupported_text"},
        {"\"component\": \"c_r9\"",
         "\"reference\": \"R\", \"component\": \"c_r9\"", "invalid_reference"},
        {"\"component\": \"c_r9\"",
         "\"reference\": \"R01\", \"component\": \"c_r9\"",
         "invalid_reference"},
        {"\"/CH_B\"", "\"/CH_A\"", "duplicate_instance"},
        {"\"/CH_B\"", "\"CH_B\"", "invalid_value"},
        {"\"/CH_B\"", "\"/\"", "invalid_value"},
        {"\"instances\": [\n        \"/CH_A/FILTER\"\n      ],", "",
         "missing_field"},
        {"\"file\": \"channel\"", "\"file\": \"../channel\"",
         "invalid_file_name"},
        {"\"name\": \"OUT\"", "\"name\": \"OUT[0..3]\"", "unsupported_text"},
        {"\"pin\": 1", "\"pin\": 0", "invalid_value"},
        {"\"pin\": 1", "\"pin\": 1.5", "invalid_value"},
        {"\"pin\": 1", "\"pin\": 12345", "invalid_value"},
        {"\"pin\": 1", "\"pin\": -1", "invalid_value"},
        {"\"pin\": 1", "\"pin\": true", "malformed_field"},
        {"\"pin\": 1", "\"pin\": \"1\"", ""},
        {"\"pin\": 1", "\"pin\": \"\"", "invalid_value"},
        {"\"pin\": 1", "\"pin\": \"A 1\"", "invalid_value"},
        {"\"pin\": 1", "\"pin\": \"1234567890123456\"", "limit_exceeded"},
        {"\"pin\": 1", "\"pin\": \"A1\"", "unknown_label"},
        {",\n          \"pin\": 1", "", "missing_field"},
        {"\"no_connects\": [\n    \"p_r9_2\"\n  ]", "\"no_connects\": 1",
         "malformed_field"},
        {"\"p_r9_2\"", "7", "malformed_field"},
        {"\"component\": \"c_r9\"",
         "\"overrides\": 1, \"component\": \"c_r9\"", "malformed_field"},
        {"\"component\": \"c_r9\"",
         "\"overrides\": [1], \"component\": \"c_r9\"", "malformed_field"},
        {"\"component\": \"c_r9\"",
         "\"overrides\": [{\"field\": \"resistance\", \"circuit\": \"1\"}], \"component\": \"c_r9\"", "missing_field"},
        {"\"component\": \"c_r9\"",
         "\"overrides\": [{\"field\": \"resistance\", \"reason\": \"r\"}], \"component\": \"c_r9\"", "missing_field"},
        {"\"component\": \"c_r9\"",
         "\"overrides\": [{\"field\": \"resistance\", \"circuit\": 1, \"reason\": \"r\"}], \"component\": \"c_r9\"", "malformed_field"},
        {"\"component\": \"c_r9\"",
         "\"overrides\": [{\"field\": \"resistance\", \"circuit\": \"\", \"reason\": \"r\"}], \"component\": \"c_r9\"", "invalid_value"},
        {"\"component\": \"c_r9\"",
         "\"overrides\": [{\"field\": \"resistance\", \"circuit\": \"1\", \"reason\": \"r\", \"x\": 1}], \"component\": \"c_r9\"", "unsupported_field"},
        {"\"component\": \"c_r9\"",
         "\"overrides\": [{\"field\": \"voltage_rating_volts\", \"circuit\": \"1\", \"reason\": \"r\"}], \"component\": \"c_r9\"", "unsupported_override"},
        {"\"component\": \"c_r9\"",
         "\"overrides\": [{\"field\": \"resistance\", \"circuit\": \"1\", \"reason\": \"r\"}, {\"field\": \"resistance\", \"circuit\": \"2\", \"reason\": \"r\"}], \"component\": \"c_r9\"", "duplicate_override"},
        {"\"VDD\",", "{},", "malformed_field"}};
    run_edits(state, edits, sizeof edits / sizeof edits[0], false);
}

/* One item more than each limit of the plan. */
static void test_plan_limits(TestState *state)
{
    static const struct {
        const char *before;
        const char *item;
        const char *after;
        int count;
    } lists[] = {
        {"\"parts\":[", "{\"id\":\"p%d\",\"record\":\"r.json\"}", "]", 64},
        {"\"sheets\":[", "{\"file\":\"s%d\",\"instances\":[\"/a%d\"]}", "]",
         64},
        {"\"sheets\":[{\"file\":\"s\",\"instances\":[", "\"/i%d\"", "]}]", 128},
        {"\"sheets\":[{\"file\":\"s\",\"instances\":[\"/i\"],\"labels\":[",
         "{\"name\":\"n%d\",\"component\":\"R1\",\"pin\":1}", "]}]", 512},
        {"\"no_connects\":[", "\"p%d\"", "]", 2048},
        {"\"power_flags\":[", "\"n%d\"", "]", 512}};
    for (size_t i = 0U; i < sizeof lists / sizeof lists[0]; ++i) {
        for (int extra = 0; extra < 2; ++extra) {
            char *text = harness.plan_text;
            size_t used = (size_t)snprintf(text, HARNESS_TEXT_CAP,
                "{\"schema\":\"copperline.schematic-plan.v1\",\"project\":\"p\","
                "\"circuit\":\"c.json\",%s", lists[i].before);
            for (int k = 0; k < lists[i].count + extra; ++k) {
                used += (size_t)snprintf(&text[used], HARNESS_TEXT_CAP - used,
                                         "%s", k == 0 ? "" : ",");
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wformat-nonliteral"
#endif
                used += (size_t)snprintf(&text[used], HARNESS_TEXT_CAP - used,
                                         lists[i].item, k, k);
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
            }
            (void)snprintf(&text[used], HARNESS_TEXT_CAP - used, "%s}",
                           lists[i].after);
            bool good = cp_schem_plan_load(text, strlen(text),
                &harness.work.tree, &harness.plan, &harness.plan_error);
            check_cond(state, (bool)(good == (extra == 0)), lists[i].before);
            check_text(state, harness.plan_error.reason,
                       extra == 0 ? "" : "limit_exceeded", "plan limit");
        }
    }
}

static void test_refused_plans(TestState *state)
{
    static const Edit edits[] = {
        {"\"c_r9\"", "\"c_zz\"", "missing_component"},
        {"\"components\": [", "\"components\": [{\"component\": \"c_zz\", \"part\": \"resistor\", \"fitted\": true},",
         "unknown_component"},
        {"\"parts\": [", "\"parts\": [{\"id\": \"x\", \"record\": \"driver.json\"},",
         "unused_part"},
        {"\"part\": \"switch\"", "\"part\": \"resistor\"", "unknown_pin"},
        {"\"component\": \"c_r9\",\n      \"part\": \"resistor\"",
         "\"component\": \"c_r9\",\n      \"part\": \"switch\"", "missing_pin"},
        {"\"p_r9_2\"", "\"p_zz\"", "unknown_port"},
        {"\"p_r9_2\"", "\"p_r9_2\", \"p_r9_2\"", "duplicate_no_connect"},
        {"\"p_r9_2\"", "\"p_r9_1\"", "no_connect_conflict"},
        {"\"VDD\"", "\"VDX\"", "unknown_net"},
        {"\"VDD\"", "\"GND\"", "duplicate_power_flag"},
        {"\"VDD\"", "\"MID_A\"", "power_flag_conflict"},
        {"\"VDD\"", "\"MID_A\", \"MID_B\"", ""},
        {"\"/CH_B\"", "\"/CH_Z\"", "unknown_instance"},
        {"\"/CH_A\",\n        \"/CH_B\"", "\"/CH_B\", \"/CH_B/FILTER\"",
         "recursive_sheet"},
        {"\"component\": \"c_b_r1\",\n      \"part\": \"resistor\",\n      \"value\": \"10k\"",
         "\"component\": \"c_b_r1\",\n      \"part\": \"resistor\",\n      \"value\": \"10k 5%\"",
         "sheet_instances_differ"},
        {"\"component\": \"c_b_r3\",\n      \"part\": \"resistor\",\n      \"value\": \"10k\",\n      \"fitted\": true",
         "\"component\": \"c_b_r3\",\n      \"part\": \"resistor\",\n      \"value\": \"10k\",\n      \"fitted\": false",
         "sheet_instances_differ"},
        {"\"file\": \"filter\"", "\"file\": \"CHANNEL\"",
         "sheet_name_conflict"},
        {"\"file\": \"filter\"", "\"file\": \"Dual-Switch\"",
         "sheet_name_conflict"},
        {"\"sheets\": [", "\"sheets\": [{\"file\": \"again\", \"instances\": [\"/CH_B/FILTER\"]},",
         "duplicate_sheet"},
        {"\"component\": \"R2\"", "\"component\": \"R7\"", "unknown_label"},
        {"\"component\": \"R2\"", "\"component\": \"R1\"", "unknown_label"},
        {"\"name\": \"MID\"", "\"name\": \"OUT\"", "ambiguous_label"},
        {"\"labels\": [", "\"labels\": [{\"name\": \"XX\", \"component\": \"R2\", \"pin\": 2}, {\"name\": \"YY\", \"component\": \"R3\", \"pin\": 1},",
         "unknown_label"},
        {"\"name\": \"IN\",\n          \"component\": \"R2\",\n          \"pin\": 2\n        }",
         "\"name\": \"IN\", \"component\": \"R2\", \"pin\": 2}, {\"name\": \"IX\", \"component\": \"R3\", \"pin\": 1}",
         "duplicate_label"},
        {"\"component\": \"c_r9\"", "\"reference\": \"r201\", \"component\": \"c_r9\"",
         "duplicate_reference"},
        {"\"component\": \"c_r9\"", "\"reference\": \"R77\", \"component\": \"c_r9\"",
         ""}};
    run_edits(state, edits, sizeof edits / sizeof edits[0], false);
}

static void test_refused_circuits(TestState *state)
{
    static const Edit edits[] = {
        {"[1, 2, 6]}, {\"unit\": 2, \"pins\": [3, 5, 10]}",
         "[1, 2, 5]}, {\"unit\": 2, \"pins\": [3, 6, 10]}",
         "unit_mapping_conflict"},
        {"{\"unit\": 1, \"pins\": [1, 2, 6]}, {\"unit\": 2, \"pins\": [3, 5, 10]}",
         "{\"unit\": 2, \"pins\": [1, 2, 6]}, {\"unit\": 1, \"pins\": [3, 5, 10]}",
         ""},
        {"\"OUT/A\"", "\"OUT[0..3]\"", "unsupported_net_name"},
        {"\"OUT/A\"", "\"${OUT}\"", "unsupported_net_name"},
        {"\"OUT/A\"", "\"~{OUT}\"", ""},
        {"\"name\": \"FILTER\"", "\"name\": \"{slash}\"", "unsupported_text"},
        {"\"name\": \"U1\"", "\"name\": \"U\"", "invalid_reference"},
        {"\"name\": \"U1\"", "\"name\": \"U01\"", "invalid_reference"},
        {"\"name\": \"U1\"", "\"name\": \"1U\"", "invalid_reference"},
        {"[\"p_b_r2_2\"], \"connected_source_net_ids\": [\"n_in_b\"]",
         "[\"p_b_r2_2\"], \"connected_source_net_ids\": [\"n_out_b\"]",
         "sheet_instances_differ"},
        {"[\"p_b_r3_2\"], \"connected_source_net_ids\": [\"n_gnd\"]",
         "[\"p_b_r3_2\"], \"connected_source_net_ids\": [\"n_out_b\"]",
         "sheet_instances_differ"},
        {"\"source_component_id\": \"c_b_r3\", \"name\": \"R3\"",
         "\"source_component_id\": \"c_b_r3\", \"name\": \"R4\"",
         "sheet_instances_differ"},
        {"\"source_component_id\": \"c_b_r3\", \"name\": \"R3\", \"ftype\": \"simple_resistor\", \"manufacturer_part_number\": \"CPT-R0603-10K\", \"resistance\": 10000, \"source_group_id\": \"g_bf\"",
         "\"source_component_id\": \"c_b_r3\", \"name\": \"R3\", \"ftype\": \"simple_resistor\", \"manufacturer_part_number\": \"CPT-R0603-10K\", \"resistance\": 10000, \"source_group_id\": \"g_b\"",
         "sheet_instances_differ"}};
    run_edits(state, edits, sizeof edits / sizeof edits[0], true);
    check_cond(state, load_switch(), "empty design");
    harness.design.graph.component_count = 0U;
    CpSchemError error;
    (void)memset(&error, 0, sizeof error);
    check_cond(state, (bool)!cp_schem_model_build(&harness.design,
                                                  &harness.plan, &error),
               "empty design result");
    check_text(state, error.error.reason, "empty_design", "empty design");
}

static void test_fixtures(TestState *state)
{
    check_cond(state, load_switch(), "dual switch");
    check_text(state, harness_run(), "", "dual switch");
    const CpSchemProof *p = &harness.proof;
    check_cond(state, (bool)(p->instances == 5U && p->components == 8U
                             && p->units == 10U && p->pins == 24U
                             && p->nets == 8U && p->open_pins == 2U
                             && p->no_connects == 2U && p->power_flags == 2U),
               "dual switch proof");
    check_cond(state, harness_fixture("dual-follower.plan.json",
                                      "dual-follower.json"), "dual follower");
    check_text(state, harness_run(), "", "dual follower");
    check_cond(state, (bool)(p->instances == 3U && p->components == 5U
                             && p->units == 7U), "dual follower proof");
}

/* One part with a common unit, an exposed pad with two pads and one resistor. */
static bool load_driver(void)
{
    static const char circuit[] =
        "[{\"type\":\"source_board\",\"source_board_id\":\"b\",\"name\":\"b\"},"
        "{\"type\":\"source_group\",\"source_group_id\":\"g\",\"name\":\"b\"},"
        "{\"type\":\"source_component\",\"source_component_id\":\"u\",\"name\":\"U1\",\"ftype\":\"simple_chip\",\"source_group_id\":\"g\",\"unit_count\":2},"
        "{\"type\":\"copperline_unit_mapping\",\"source_component_id\":\"u\",\"units\":[{\"unit\":1,\"pins\":[1,2,5,6,7]},{\"unit\":2,\"pins\":[3,4]}]},"
        "{\"type\":\"source_net\",\"source_net_id\":\"n\",\"name\":\"GND\",\"member_source_group_ids\":[]},"
        "{\"type\":\"source_trace\",\"source_trace_id\":\"t\",\"connected_source_port_ids\":[\"p7\"],\"connected_source_net_ids\":[\"n\"]},"
        "{\"type\":\"source_trace\",\"source_trace_id\":\"t1\",\"connected_source_port_ids\":[\"p1\"],\"connected_source_net_ids\":[\"n\"]}";
    static const char plan[] =
        "{\"schema\":\"copperline.schematic-plan.v1\",\"project\":\"d\",\"circuit\":\"c\","
        "\"parts\":[{\"id\":\"driver\",\"record\":\"driver.json\"}],"
        "\"components\":[{\"component\":\"u\",\"part\":\"driver\",\"fitted\":true}]}";
    char *text = harness.circuit_text;
    size_t used = (size_t)snprintf(text, HARNESS_TEXT_CAP, "%s", circuit);
    for (int i = 1; i <= 7; ++i) {
        used += (size_t)snprintf(&text[used], HARNESS_TEXT_CAP - used,
            ",{\"type\":\"source_port\",\"source_port_id\":\"p%d\",\"source_component_id\":\"u\",\"name\":\"pin%d\",\"pin_number\":%d}",
            i, i, i);
    }
    (void)snprintf(&text[used], HARNESS_TEXT_CAP - used, "]");
    (void)snprintf(harness.plan_text, HARNESS_TEXT_CAP, "%s", plan);
    return true;
}

static const CpSchemSymbolPin *symbol_pin(const char *number)
{
    const CpSchemPart *part = &harness.design.parts[0];
    for (size_t i = 0U; i < part->symbol_pin_count; ++i) {
        const CpSchemSymbolPin *pin =
            &harness.design.symbol_pins[part->symbol_pin_start + i];
        if (strcmp(pin->number, number) == 0) {
            return pin;
        }
    }
    return NULL;
}

/* angle is the direction from the end of the pin to the body. */
/* The same switch with the numbers of a grid. The order of the texts is not the
 * order of pin_number. */
static const char grid_record[] =
    "{\"type\": \"copperline_pin_numbers\", \"source_component_id\": \"c_u1\", \"numbers\": ["
    "{\"pin_number\": 1, \"number\": \"B1\"}, {\"pin_number\": 2, \"number\": \"A10\"},"
    "{\"pin_number\": 3, \"number\": \"A2\"}, {\"pin_number\": 4, \"number\": \"A1\"},"
    "{\"pin_number\": 5, \"number\": \"C3\"}, {\"pin_number\": 6, \"number\": \"C1\"},"
    "{\"pin_number\": 7, \"number\": \"C2\"}, {\"pin_number\": 8, \"number\": \"D1\"},"
    "{\"pin_number\": 9, \"number\": \"D2\"}, {\"pin_number\": 10, \"number\": \"D10\"}]},";

static void test_text_numbers(TestState *state)
{
    static const char *const names[10] = {"A1", "A2", "A10", "B1", "C1", "C2",
                                          "C3", "D1", "D2", "D10"};
    static const Edit edits[] = {
        {"\"A10\"", "\"A2\"", "ambiguous_port"},
        {"\"A10\"", "\"A9\"", "unknown_pin"},
        {"\"D10\"", "\"D\\u00e9\"", "malformed_field"},
        {grid_record, "", "unknown_pin"}};
    char text[sizeof grid_record + 8U];
    (void)snprintf(text, sizeof text, "[%s", grid_record);
    for (size_t i = 0U; i <= sizeof edits / sizeof edits[0]; ++i) {
        const Edit *edit = i == 0U ? NULL : &edits[i - 1U];
        char *circuit = harness.circuit_text;
        /* The first bracket of the fixture starts the document. */
        bool ready = load_switch();
        if (ready && circuit[0] == '[') {
            size_t length = strlen(circuit);
            size_t head = strlen(text);
            (void)memmove(&circuit[head], &circuit[1], length);
            (void)memcpy(circuit, text, head);
        }
        ready = (bool)(ready && (edit == NULL
            || harness_edit(circuit, HARNESS_TEXT_CAP, edit->from, edit->to)));
        check_cond(state, ready, "grid: input");
        harness_grid = true;
        const char *reason = harness_run();
        harness_grid = false;
        check_text(state, reason, edit == NULL ? "" : edit->reason,
                   edit == NULL ? "grid" : edit->from);
        if (edit != NULL) {
            continue;
        }
        const CpCircuitGraph *graph = &harness.design.graph;
        size_t next = 0U;
        for (size_t k = 0U; k < graph->pin_count; ++k) {
            if (graph->components[graph->pins[k].component_index]
                    .stated_numbers) {
                check_text(state, graph->pins[k].number,
                           next < 10U ? names[next] : "none", "grid: order");
                next++;
            }
        }
        check_cond(state, (bool)(next == 10U), "grid: pins");
        for (size_t k = 0U; k < 10U; ++k) {
            bool found = false;
            for (size_t m = 0U; m < harness.design.symbol_pin_count; ++m) {
                found = (bool)(found || strcmp(
                    harness.design.symbol_pins[m].number, names[k]) == 0);
            }
            check_cond(state, found, names[k]);
        }
    }
}

static void test_generated(TestState *state)
{
    static const struct {
        const char *number;
        const char *name;
        CpPinType type;
        unsigned unit;
        unsigned angle;
    } pins[] = {
        {"1", "IN1", CP_PIN_INPUT, 1U, 0U},
        {"2", "OUT1", CP_PIN_TRI_STATE, 1U, 180U},
        {"3", "IN2", CP_PIN_INPUT, 2U, 0U},
        {"4", "OUT2", CP_PIN_TRI_STATE, 2U, 180U},
        {"5", "VM", CP_PIN_POWER_IN, 0U, 270U},
        {"6", "SYNC", CP_PIN_BIDIRECTIONAL, 0U, 180U},
        {"7", "EP", CP_PIN_POWER_IN, 0U, 90U},
        {"8", "EP", CP_PIN_POWER_IN, 0U, 90U}};
    check_cond(state, load_driver(), "driver input");
    check_text(state, harness_run(), "", "driver");
    const CpSchemPart *part = &harness.design.parts[0];
    check_cond(state, (bool)(part->symbol_pin_count == 8U && part->common
                             && part->unit_count == 2U
                             && part->origin == CP_ORIGIN_GENERATED),
               "driver symbol");
    check_text(state, part->library_id, "Copperline_Local:CPD300",
               "driver identifier");
    for (size_t i = 0U; i < sizeof pins / sizeof pins[0]; ++i) {
        const CpSchemSymbolPin *pin = symbol_pin(pins[i].number);
        check_cond(state, (bool)(pin != NULL
            && strcmp(pin->name, pins[i].name) == 0
            && pin->type == pins[i].type && pin->unit == pins[i].unit
            && pin->angle == pins[i].angle && pin->x % 1270000 == 0
            && pin->y % 1270000 == 0), pins[i].number);
        for (size_t k = 0U; k < i && pin != NULL; ++k) {
            const CpSchemSymbolPin *other = symbol_pin(pins[k].number);
            check_cond(state, (bool)(other != NULL
                && (other->x != pin->x || other->y != pin->y)),
                "two pins have two places");
        }
    }
    /* A pin of all units is in each placed unit. */
    check_cond(state, (bool)(harness.proof.units == 2U
                             && harness.proof.pins == 7U), "driver proof");
}

/* Only a confirmed miss that permits generation makes a symbol. */
static void test_permission(TestState *state)
{
    check_cond(state, load_driver(), "permission input");
    check_text(state, harness_run(), "", "permission");
    CpSchemPart *part = &harness.design.parts[0];
    CpPartCheck *check = &harness.check;
    CpSchemError error;
    for (int i = 0; i < 4; ++i) {
        (void)memset(&error, 0, sizeof error);
        check->outcome = i == 0 ? CP_OUTCOME_UNRESOLVED
                                : CP_OUTCOME_CONFIRMED_MISS;
        check->generation_permitted = (bool)(i != 1);
        check->search.status = i == 2 ? CP_SEARCH_INCOMPLETE
                                      : CP_SEARCH_COMPLETE;
        check->has_binding = (bool)(i != 3);
        check_cond(state, (bool)!cp_symbol_take_part(&harness.design, 0U,
                                                     check, &error),
                   "refused part");
        check_text(state, error.error.reason, "part_not_resolved",
                   "refused part");
    }
    (void)memset(&error, 0, sizeof error);
    (void)snprintf(part->outcome, sizeof part->outcome, "verified_match");
    check_cond(state, (bool)!cp_symbol_generate(&harness.design, 0U, &error),
               "no generation for a match");
    check_text(state, error.error.reason, "generation_not_permitted",
               "no generation for a match");
}

static void test_old_manifest(TestState *state)
{
    static const char good[] =
        "{\"schema\":\"copperline.schematic-manifest.v1\",\"parts\":[{"
        "\"id\":\"i\",\"manufacturer\":\"M\",\"orderable_id\":\"P\",\"origin\":\"generated\","
        "\"library_id\":\"Copperline_Local:P\",\"content_hash\":\"a\","
        "\"definition_hash\":\"b\",\"generated_hash\":\"c\",\"miss_basis\":null}],"
        "\"kept_symbols\":[{\"id\":\"k\",\"manufacturer\":\"N\","
        "\"orderable_id\":\"Q\",\"origin\":\"kept\","
        "\"library_id\":\"Copperline_Local:Q\",\"content_hash\":\"d\","
        "\"definition_hash\":\"e\",\"generated_hash\":\"f\","
        "\"miss_basis\":null}]}";
    static const Edit edits[] = {
        {"manifest.v1", "manifest.v2", ""}, {"\"parts\"", "\"items\"", ""},
        {"\"kept_symbols\"", "\"items\"", ""}, {"\"k\"", "null", ""},
        {"\"M\"", "1", ""}, {"\"manufacturer\"", "\"maker\"", ""},
        {"\"a\"", "null", ""}, {"[{", "{\"x\":{", ""},
        {"\"P\"", "\"0123456789012345678901234567890123456789012345678901234567890123456789012345678901234567890123456789012345678901234567890123456789012345678901234567890123456789012345678901234567890123456789012345678901234567890123456789012345678901234567890123456789012345678901234567890123456789012345678901234567890123456789\"", ""}};
    char text[2048];
    CpJsonTree *tree = &harness.work.tree;
    check_cond(state, (bool)(cp_schem_old_load(good, sizeof good - 1U, tree,
                                               &old_manifest)
                             && old_manifest.count == 2U
                             && !old_manifest.parts[0].unused
                             && old_manifest.parts[1].unused
                             && strcmp(old_manifest.parts[0].generated_hash,
                                       "c") == 0), "manifest");
    for (size_t i = 0U; i < sizeof edits / sizeof edits[0]; ++i) {
        (void)snprintf(text, sizeof text, "%s", good);
        check_cond(state, (bool)(harness_edit(text, sizeof text, edits[i].from,
                                              edits[i].to)
                                 && !cp_schem_old_load(text, strlen(text), tree,
                                                       &old_manifest)),
                   edits[i].to);
    }
    check_cond(state, (bool)!cp_schem_old_load(NULL, 0U, tree, &old_manifest),
               "manifest null");
}

/* A manifest that is larger than one tree, with text of many nodes, is read.
 * Each list has its own limit, and the lists can have any order. */
static void test_large_manifest(TestState *state)
{
    static char text[1048576];
    static const char *const sections[] = {"kept_symbols", "parts"};
    static const struct {
        unsigned kept;
        unsigned parts;
        const char *end;
        bool good;
    } cases[] = {
        {64U, 64U, "}", true}, {65U, 1U, "}", false}, {1U, 65U, "}", false},
        {0U, 0U, "}", true}, {1U, 1U, ",\"parts\":[]}", false},
        {1U, 1U, ",\"kept_symbols\":[]}", false},
        {1U, 1U, ",\"schema\":\"copperline.schematic-manifest.v1\"}", false},
        {1U, 1U, ",\"later\":{\"parts\":[1],\"schema\":2}}", true},
        {1U, 1U, ",\"later\":\"a\\u0000\"}", false}, {1U, 1U, "", false},
        {1U, 1U, "} 1", false}};
    CpJsonTree *tree = &harness.work.tree;
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        const unsigned counts[] = {cases[i].kept, cases[i].parts};
        CpText out;
        cp_text_init(&out, text, sizeof text);
        cp_text_add(&out, "{\"components\":[0");
        for (unsigned k = 0U; k < 30000U; ++k) {
            cp_text_add(&out, ",{\"a\":\"b\"}");
        }
        cp_text_add(&out, "]");
        for (size_t s = 0U; s < 2U; ++s) {
            cp_text_add(&out, ",\"");
            cp_text_add(&out, sections[s]);
            cp_text_add(&out, "\":[");
            for (unsigned k = 0U; k < counts[s]; ++k) {
                cp_text_add(&out, k > 0U ? "," : "");
                cp_text_add(&out, "{\"id\":\"p");
                cp_text_uint(&out, k);
                cp_text_add(&out, "\",\"manufacturer\":\"m\","
                    "\"orderable_id\":\"o\",\"origin\":\"kept\","
                    "\"library_id\":\"L:o\",\"content_hash\":\"a\","
                    "\"definition_hash\":\"b\",\"generated_hash\":null,"
                    "\"miss_basis\":null,\"evidence\":{\"x\":[{}]}}");
            }
            cp_text_add(&out, "]");
        }
        cp_text_add(&out, ",\"schema\":\"copperline.schematic-manifest.v1\"");
        cp_text_add(&out, cases[i].end);
        bool read = (bool)(!out.failed
            && cp_schem_old_load(text, out.len, tree, &old_manifest));
        check_cond(state, read == cases[i].good
                   && (!read || (old_manifest.count
                                 == (size_t)counts[0] + counts[1]
                       && (counts[0] == 0U || old_manifest.parts[0].unused)
                       && (counts[1] == 0U
                           || !old_manifest.parts[counts[0]].unused))),
                   cases[i].end);
    }
}

/* The check of the size is before the first file. */
static void test_manifest_budget(TestState *state)
{
    static CpSchemRun run;
    CpSink sink;
    static char text[65536];
    cp_sink_buffer(&sink, text, sizeof text);
    check_cond(state, cp_schem_manifest_write(&run, &sink), "budget: write");
    size_t need = sink.len + (size_t)CP_SCHEM_MANIFEST_RESERVE;
    check_cond(state, cp_schem_manifest_fits(&run, need), "budget: fits");
    check_cond(state, !cp_schem_manifest_fits(&run, need - 1U)
               && strcmp(run.error.error.reason, "limit_exceeded") == 0
               && strcmp(run.error.subject, "copperline-schematic.json") == 0,
               "budget: one byte too many");
    check_cond(state, !cp_schem_manifest_fits(&run, 0U), "budget: reserve");
}

/* Derived symbols. KiCad gives the values of the lowest link, an empty standard
 * field takes the value of the base, and a new field is before the first unit. */
static const char derived_library[] =
    "(kicad_symbol_lib (version 20251024) (generator \"t\")\r\n"
    "\t(symbol \"Base\" (in_bom yes)\n"
    "\t\t(property \"Reference\" \"U\" (at 0 0 0))\n"
    "\t\t(property \"Value\" \"Base\" (at 0 0 0))\n"
    "\t\t(property \"Datasheet\" \"base-sheet\" (at 0 0 0))\n"
    "\t\t(symbol \"Base_0_1\" (circle (center 0 0) (radius 5.08)))\n"
    "\t\t(symbol \"Base_1_1\" (pin input line (at -7.62 0 0) (length 2.54)"
    " (name \"A\") (number \"1\")))\n"
    "\t)\n"
    "\t(symbol \"Mid\" (extends \"Base\")\n"
    "\t\t(property \"Value\" \"Mid\" (at 0 0 0))\n"
    "\t\t(property \"Reference\" \"IC\" (at 0 0 0))\n"
    "\t\t(property \"Note\" \"say \\\"(hi)\\\"\" (at 0 0 0))\n"
    "\t)\n"
    "\t(symbol \"Leaf\" (extends \"Mid\")\n"
    "\t\t(property \"Value\" \"Leaf\" (at 0 0 0))\n"
    "\t\t(property \"Datasheet\" \"\" (at 0 0 0))\n"
    "\t\t(property \"Note\" \"low\" (at 0 0 0))\n"
    "\t)\n"
    "\t(symbol \"Lost\" (extends \"Absent\"))\n"
    ")\n";

static bool embed(const char *text, const char *name)
{
    CpPartWork *work = &harness.work;
    CpSchematic *design = &harness.design;
    cp_zero_bytes(&harness.error, sizeof harness.error);
    cp_zero_bytes(&design->parts[0], sizeof design->parts[0]);
    design->definition_used = 0U;
    design->symbol_pin_count = 0U;
    design->part_count = 1U;
    (void)cp_copy(design->parts[0].library_id,
                  sizeof design->parts[0].library_id, "Lib:Name");
    (void)cp_copy(design->parts[0].symbol_name,
                  sizeof design->parts[0].symbol_name, name);
    return (bool)(cp_copy(work->text, sizeof work->text, text)
                  && cp_symbol_embed(design, 0U, name, strlen(text), work,
                                     &harness.error));
}

static void test_derived(TestState *state)
{
    const char *out = harness.design.definitions;
    check_cond(state, embed(derived_library, "Mid"), "derived: middle");
    check_cond(state, strstr(out, "(symbol \"Lib:Name\"") == out
               && strstr(out, "\"Value\" \"Mid\"") != NULL
               && strstr(out, "\"base-sheet\"") != NULL
               && strstr(out, "(symbol \"Mid_1_1\"") != NULL
               && strstr(out, "extends") == NULL && strchr(out, '\r') == NULL,
               "derived: middle has the fields of both");
    const char *note = strstr(out, "\"Note\" \"say \\\"(hi)\\\"\"");
    check_cond(state, note != NULL && note < strstr(out, "(symbol \"Mid_0_1\""),
               "derived: new field before the units");
    const CpSchemBox box = harness.design.parts[0].box;
    check_cond(state, box.left < -7620000 && box.right > 5080000
               && box.top < -5080000 && box.bottom > 5080000,
               "derived: the circle and the pin are in the box");
    check_cond(state, strstr(out, "\"Reference\" \"IC\"") != NULL,
               "derived: a field of two characters is not empty");
    check_cond(state, embed(derived_library, "Leaf"), "derived: leaf");
    check_cond(state, strstr(out, "\"Value\" \"Leaf\"") != NULL
               && strstr(out, "\"base-sheet\"") != NULL
               && strstr(out, "\"Note\" \"low\"") != NULL
               && strstr(out, "say") == NULL
               && strstr(out, "(symbol \"Leaf_1_1\"") != NULL,
               "derived: leaf has the lowest fields");
    static const struct {
        const char *name;
        const char *from;
        const char *to;
    } refused[] = {
        {"Lost", NULL, NULL},
        {"Unknown", NULL, NULL},
        {"Mid", "(extends \"Base\")", "(extends \"Leaf\")"},
        {"Base", "(symbol \"Lost\"", "(symbol \"Base\""},
        {"Base", "(at -7.62 0 0)", "(at -7.62 0 45)"},
        {"Mid", "\"Base_1_1\"", "\"Case_1_1\""}};
    static char text[4096];
    for (size_t i = 0U; i < sizeof refused / sizeof refused[0]; ++i) {
        (void)cp_copy(text, sizeof text, derived_library);
        check_cond(state, refused[i].from == NULL
                   || harness_edit(text, sizeof text, refused[i].from,
                                   refused[i].to), "derived: edit");
        check_cond(state, !embed(text, refused[i].name), refused[i].name);
        check_text(state, harness.error.error.reason, "unsupported_symbol",
                   refused[i].name);
    }
}

/* An earlier part is found by its part number, and then by its place in the
 * project library. */
static void test_old_find(TestState *state)
{
    static CpSchemPart part;
    CpSchemOldPart *item = old_manifest.parts;
    (void)memset(&old_manifest, 0, sizeof old_manifest);
    old_manifest.count = 2U;
    for (size_t i = 0U; i < 2U; ++i) {
        (void)cp_copy(item[i].orderable_id, sizeof item[i].orderable_id, "P/1");
        (void)cp_copy(item[i].library_id, sizeof item[i].library_id,
                      "Copperline_Local:P_1");
    }
    (void)cp_copy(item[0].manufacturer, sizeof item[0].manufacturer, "M");
    (void)cp_copy(item[1].manufacturer, sizeof item[1].manufacturer, "N");
    (void)cp_copy(part.orderable_id, sizeof part.orderable_id, "P/1");
    (void)cp_copy(part.manufacturer, sizeof part.manufacturer, "N");
    check_cond(state, cp_schem_old_find(&old_manifest, &part) == &item[1]
               && item[1].matched && !item[0].matched, "old: exact first");
    (void)cp_copy(part.manufacturer, sizeof part.manufacturer, "O");
    check_cond(state, cp_schem_old_find(&old_manifest, &part) == &item[0]
               && item[0].matched, "old: library identifier");
    check_cond(state, cp_schem_old_find(&old_manifest, &part) == NULL,
               "old: each one once");
    (void)cp_copy(part.orderable_id, sizeof part.orderable_id, "P2");
    check_cond(state, cp_schem_old_find(&old_manifest, &part) == NULL,
               "old: another part");
}

static CpSymbolDifferences found_differences;

/* Each single change of a definition has a line with both values. */
static void test_differences(TestState *state)
{
    static const char symbol[] =
        "(symbol \"P\" (pin_names (offset 1)) (in_bom yes)"
        " (property \"Value\" \"P\" (at 0 0 0)) (property \"Note\" \"n\" (at 0 0 0))"
        " (symbol \"P_0_1\" (rectangle (start 0 0) (end 1 1)))"
        " (symbol \"P_1_1\" (pin input line (at 0 0 0) (length 1) (name \"A\") (number \"1\"))"
        " (pin output line (at 1 0 180) (length 1) (name \"B\") (number \"2\"))))";
    static const struct {
        const char *from;
        const char *to;
        const char *item;
        const char *before;
        const char *after;
    } edits[] = {
        {"(offset 1)", "(offset 2)", "statement pin_names",
         "(pin_names (offset 1))", "(pin_names (offset 2))"},
        {"(in_bom yes)", "", "statement in_bom", "(in_bom yes)", ""},
        {"\"Value\" \"P\"", "\"Value\" \"Q\"", "field value Value", "P", "Q"},
        {"\"n\" (at 0 0 0)", "\"n\" (at 0 1 0)", "field layout Note", "earlier", "changed"},
        {"\"Note\"", "\"Memo\"", "field Note", "present", ""},
        {"\"Note\"", "\"Memo\"", "field Memo", "", "present"},
        {"\"Note\"", "\"Memo\"", "field value Memo", "", "n"},
        {"(name \"A\")", "(name \"X\")", "pin 1 name", "A", "X"},
        {"input line", "passive line", "pin 1 type", "input", "passive"},
        {"(at 1 0 180)", "(at 2 0 90)", "pin 2 position", "1 0 180", "2 0 90"},
        {"(at 1 0 180)", "(at 1 0 180) (hide yes)", "pin 2 hidden", "no", "yes"},
        {"P_1_1", "P_2_1", "pin 2 unit", "1", "2"},
        {"(number \"2\")", "(number \"3\")", "pin 2", "present", ""},
        {"(number \"2\")", "(number \"3\")", "pin 3", "", "present"},
        {"(end 1 1)", "(end 1 2)", "graphics", NULL, NULL},
        {"(length 1)", "(length 2)", "all pin statements", NULL, NULL},
        {"(symbol \"P\"", "(symbol \"Z\"", "symbol name", "P", "Z"}};
    static CpDiffWork work;
    char text[2048];
    CpSymbolDifferences *found = &found_differences;
    const CpSymbolText before = {symbol, sizeof symbol - 1U};
    check_cond(state, cp_symbol_differences(&before, &before, &work, found)
               && found->count == 0U, "difference: none");
    for (size_t i = 0U; i < sizeof edits / sizeof edits[0]; ++i) {
        (void)snprintf(text, sizeof text, "%s", symbol);
        check_cond(state, harness_edit(text, sizeof text, edits[i].from,
                                       edits[i].to), edits[i].from);
        const CpSymbolText after = {text, strlen(text)};
        check_cond(state, cp_symbol_differences(&before, &after, &work, found),
                   edits[i].item);
        bool seen = false;
        for (size_t k = 0U; k < found->stored; ++k) {
            const CpSymbolDifference *d = &found->items[k];
            seen = (bool)(seen || (strcmp(d->item, edits[i].item) == 0
                && (edits[i].before == NULL
                    || (strcmp(d->before, edits[i].before) == 0
                        && strcmp(d->after, edits[i].after) == 0))));
        }
        check_cond(state, seen, edits[i].item);
    }
    const CpSymbolText broken = {symbol, sizeof symbol - 3U};
    check_cond(state, !cp_symbol_differences(&before, &broken, &work, found)
               && !cp_symbol_differences(NULL, &before, &work, found),
               "difference: broken");
}

/* One line of the list, or NULL. */
static const CpSymbolDifference *find_difference(const char *item)
{
    for (size_t i = 0U; i < found_differences.stored; ++i) {
        if (strcmp(found_differences.items[i].item, item) == 0) {
            return &found_differences.items[i];
        }
    }
    return NULL;
}

static bool compare_symbols(const char *left, const char *right)
{
    static CpDiffWork work;
    const CpSymbolText before = {left, strlen(left)};
    const CpSymbolText after = {right, strlen(right)};
    return cp_symbol_differences(&before, &after, &work, &found_differences);
}

static void put_long(char *out, size_t cap, bool field, const char *value)
{
    CpText text;
    cp_text_init(&text, out, cap);
    cp_text_add(&text, field ? "(symbol \"P\" (property \"Note\" \""
                             : "(symbol \"P\" (note \"");
    cp_text_add(&text, value);
    cp_text_add(&text, field ? "\" (at 0 0 0)))" : "\"))");
}

/* A difference at each place of a long value is in the list with the text
 * around it. A list with a value that was cut is not complete. */
static void test_long_differences(TestState *state)
{
    static char left[8192];
    static char right[8192];
    static char value[2001];
    static const size_t places[] = {0U, 1U, 39U, 100U, 160U, 253U, 254U, 255U,
        256U, 257U, 900U, 1990U, 1998U};
    for (size_t form = 0U; form < 2U; ++form) {
        const char *item = form == 0U ? "field value Note" : "statement note";
        for (size_t i = 0U; i < 2U * (sizeof places / sizeof places[0]); ++i) {
            /* The difference is also in the second byte of its pair, and then
             * the cuts are inside the characters around it. */
            size_t shift = i % 2U;
            (void)memset(value, 'x', 2000U);
            for (size_t k = shift; k + 1U < 2000U; k += 2U) {
                (void)memcpy(&value[k], "\xC3\x96", 2U);
            }
            size_t at = places[i / 2U];
            at = at >= 1998U ? 1998U - shift : at - at % 2U + shift;
            (void)memcpy(&value[at], "AB", 2U);
            put_long(left, sizeof left, form == 0U, value);
            const char *other = shift > 0U ? "AZ" : "YZ";
            (void)memcpy(&value[at], other, 2U);
            put_long(right, sizeof right, form == 0U, value);
            const CpSymbolDifference *d = compare_symbols(left, right)
                ? find_difference(item) : NULL;
            check_cond(state, d != NULL && d->excerpt
                       && found_differences.count == 1U
                       && !found_differences.complete
                       && strstr(d->before, "AB") != NULL
                       && strstr(d->after, other) != NULL
                       && (at < 100U
                           || strncmp(d->before, "...", 3U) == 0)
                       && (at >= 1700U
                           || strcmp(&d->before[strlen(d->before) - 3U],
                                     "...") == 0)
                       && cp_utf8_valid(d->before, strlen(d->before))
                       && cp_utf8_valid(d->after, strlen(d->after)), item);
        }
    }
    /* The longest value that stays complete, and one more byte. */
    for (size_t length = 255U; length < 257U; ++length) {
        (void)memset(value, 'x', length);
        value[length] = '\0';
        put_long(left, sizeof left, true, "");
        put_long(right, sizeof right, true, value);
        const CpSymbolDifference *d = compare_symbols(left, right)
            ? find_difference("field value Note") : NULL;
        bool whole = (bool)(length == 255U);
        check_cond(state, d != NULL && d->excerpt != whole
                   && found_differences.complete == whole
                   && (strcmp(d->after, value) == 0) == whole,
                   "difference: longest value");
    }
    /* White space before the difference does not hide the difference. */
    (void)snprintf(value, sizeof value, "%1500s", "");
    (void)snprintf(left, sizeof left, "(symbol \"P\" (note 1 %s2))", value);
    (void)snprintf(right, sizeof right, "(symbol \"P\" (note 1 3))");
    const CpSymbolDifference *d = compare_symbols(left, right)
        ? find_difference("statement note") : NULL;
    check_cond(state, d != NULL && strstr(d->before, "2))") == NULL
               && strstr(d->before, "2)") != NULL
               && strcmp(d->after, "(note 1 3)") == 0,
               "difference: after white space");
}

/* A repeated statement or field is compared with the one at its place. */
static void test_repeated_differences(TestState *state)
{
    static const char base[] = "(symbol \"P\" (note 1) (note 2)"
        " (property \"F\" \"a\") (property \"F\" \"b\"))";
    static const struct {
        const char *after;
        const char *item; /* NULL for no difference. */
        const char *left;
        const char *right;
    } cases[] = {
        {"(symbol \"P\" (note  1) (note 2) (property \"F\" \"a\") (property \"F\" \"b\"))",
         NULL, "", ""},
        {"(symbol \"P\" (note 1) (note 3) (property \"F\" \"a\") (property \"F\" \"b\"))",
         "statement note", "(note 2)", "(note 3)"},
        {"(symbol \"P\" (note 1) (property \"F\" \"a\") (property \"F\" \"b\"))",
         "statement note", "(note 2)", ""},
        {"(symbol \"P\" (note 1) (note 2) (note 2) (property \"F\" \"a\") (property \"F\" \"b\"))",
         "statement note", "", "(note 2)"},
        {"(symbol \"P\" (note 1) (note 2) (property \"F\" \"a\") (property \"F\" \"c\"))",
         "field value F", "b", "c"},
        {"(symbol \"P\" (note 1) (note 2) (property \"F\" \"a\"))",
         "field value F", "b", ""}};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        bool read = compare_symbols(base, cases[i].after);
        const CpSymbolDifference *d = cases[i].item == NULL ? NULL
            : find_difference(cases[i].item);
        check_cond(state, read && found_differences.complete
                   && (cases[i].item == NULL
                       ? found_differences.count == 0U
                       : d != NULL && strcmp(d->before, cases[i].left) == 0
                           && strcmp(d->after, cases[i].right) == 0),
                   cases[i].after);
    }
}

/* The count goes on after the last stored item. */
static void test_difference_limits(TestState *state)
{
    static char left[65536];
    static char right[65536];
    CpText a;
    CpText b;
    for (unsigned fields = 128U; fields < 131U; ++fields) {
        cp_text_init(&a, left, sizeof left);
        cp_text_init(&b, right, sizeof right);
        cp_text_add(&a, "(symbol \"P\"");
        cp_text_add(&b, "(symbol \"P\"");
        for (unsigned i = 0U; i < fields; ++i) {
            cp_text_add(&a, "(property \"F");
            cp_text_uint(&a, i);
            cp_text_add(&a, "\" \"a\")");
            cp_text_add(&b, "(property \"F");
            cp_text_uint(&b, i);
            cp_text_add(&b, "\" \"b\")");
        }
        cp_text_add(&a, ")");
        cp_text_add(&b, ")");
        check_cond(state, !a.failed && !b.failed && compare_symbols(left, right)
                   && found_differences.count == fields
                   && found_differences.stored == (size_t)CP_DIFF_LIST_CAP
                   && found_differences.complete == (fields == 128U),
                   "difference: list limit");
    }
}

/* The definition of the sheets is compared with the text of the library. Each
 * change of the library, and each change of the definition, is a difference. */
static void test_library_match(TestState *state)
{
    static const char *const names[] = {"Base", "Mid", "Leaf"};
    static const struct {
        const char *name;
        const char *from;
        const char *to;
    } edits[] = {
        {"Base", "(in_bom yes)", "(in_bom no)"},
        {"Base", "(in_bom yes)", ""},
        {"Base", "input line", "output line"},
        {"Base", "(radius 5.08)", "(radius 5.09)"},
        {"Base", "\"Base_0_1\"", "\"Base_0_2\""},
        {"Base", "\"base-sheet\"", "\"base-sheet2\""},
        {"Base", "(number \"1\")))\n", "(number \"1\")) (text \"x\"))\n"},
        {"Base", "(symbol \"Base\"", "(symbol \"Case\""},
        {"Mid", "(property \"Note\" \"say", "(property \"Memo\" \"say"},
        {"Mid", "(symbol \"Mid\" (extends \"Base\")",
         "(symbol \"Mid\" (extends \"Base\") (property \"New\" \"n\" (at 0 0 0))"},
        {"Mid", "\"Reference\" \"IC\"", "\"Reference\" \"\""},
        {"Mid", "(extends \"Base\")", "(extends \"Absent\")"},
        {"Mid", "(extends \"Base\")", "(extends \"Mid\")"},
        {"Leaf", "\"base-sheet\"", "\"other\""},
        {"Leaf", "\"Note\" \"low\"", "\"Note\" \"\""},
        {"Leaf", "\"Datasheet\" \"\"", "\"Datasheet\" \"leaf-sheet\""}};
    CpPartWork *work = &harness.work;
    size_t length = strlen(derived_library);
    for (size_t i = 0U; i < sizeof names / sizeof names[0]; ++i) {
        check_cond(state, embed(derived_library, names[i])
                   && cp_symbol_match_library(&harness.design, 0U, length,
                                              work), names[i]);
    }
    for (size_t i = 0U; i < sizeof edits / sizeof edits[0]; ++i) {
        check_cond(state, embed(derived_library, edits[i].name)
                   && harness_edit(work->text, sizeof work->text,
                                   edits[i].from, edits[i].to)
                   && !cp_symbol_match_library(&harness.design, 0U,
                          strlen(work->text), work), edits[i].to);
    }
    CpSchemPart *part = &harness.design.parts[0];
    check_cond(state, embed(derived_library, "Mid")
               && harness_edit(harness.design.definitions,
                      sizeof harness.design.definitions, "\"Note\"",
                      "\"Nota\"")
               && !cp_symbol_match_library(&harness.design, 0U, length, work),
               "match: changed definition");
    part->embedded.length = 0U;
    check_cond(state, !cp_symbol_match_library(&harness.design, 0U, length,
                                               work)
               && !cp_symbol_match_library(NULL, 0U, length, work)
               && !cp_symbol_match_library(&harness.design, 0U, length, NULL),
               "match: no definition");
}

/* The same library in the format of KiCad 9 and in that of KiCad 10. The second
 * text has the changes that kicad-cli 10.0.8 sym upgrade makes. */
static const char library_nine[] =
    "(kicad_symbol_lib (version 20241209) (generator \"kicad_symbol_editor\")\n"
    "(symbol \"A\" (pin_numbers (hide yes)) (exclude_from_sim no) (in_bom yes)\n"
    "(property \"Reference\" \"U\" (at 0 1 0) (effects (font (size 1 1))))\n"
    "(property \"Value\" \"A \\\"b\\\" Ω\" (at 0 2 0) (effects (font (size 1 1))))\n"
    "(property \"Note\" \"~\" (at 0 3 0))\n"
    "(property \"Datasheet\" \"~\" (at 0 3 0) (effects (font (size 1 1)) (hide yes)))\n"
    "(symbol \"A_0_1\" (rectangle (start 0 0) (end 1 1)) (circle (radius 2)))\n"
    "(symbol \"A_1_1\" (pin input line (at 0 4 90) (length 2) hide\n"
    "(name \"~\" (effects (font (size 1 1)))) (number \"1\" (effects (font (size 1 1)))))\n"
    "(pin output line (at 0 5 90) (length 2) (name \"Q\" (effects (font (size 1 1))))\n"
    "(number \"2\" (effects (font (size 1 1)) (hide yes))))))\n"
    "(symbol \"B\" (extends \"A\") (property \"Value\" \"B\" (at 0 2 0) (hide yes))))\n";
static const char library_ten[] =
    "(kicad_symbol_lib (version 20251024) (generator \"kicad_symbol_editor\")\n"
    "(symbol \"B\" (extends \"A\") (property \"Value\" \"B\" (at 0 2 0) (hide yes))\n"
    "(property \"Description\" \"\" (at 0 0 0)))\n"
    "(symbol \"A\" (pin_numbers (hide yes)) (exclude_from_sim no) (in_bom yes)\n"
    "(in_pos_files yes) (duplicate_pin_numbers_are_jumpers no)\n"
    "(property \"Reference\" \"U\" (at 0 1 0) (show_name no) (effects (font (size 1 1))))\n"
    "(property \"Value\" \"A \\\"b\\\" Ω\" (at 0 2 0) (do_not_autoplace no) (effects (font (size 1 1))))\n"
    "(property \"Note\" \"~\" (at 0 3 0))\n"
    "(property \"Datasheet\" \"\" (at 0 3 0) (show_name no) (hide yes) (effects (font (size 1 1))))\n"
    "(symbol \"A_0_1\" (circle (radius 2)) (rectangle (start 0 0) (end 1 1)))\n"
    "(symbol \"A_1_1\" (pin input line (at 0 4 90) (length 2) (hide yes)\n"
    "(name \"\" (effects (font (size 1 1)))) (number \"1\" (effects (font (size 1 1)))))\n"
    "(pin output line (at 0 5 90) (length 2) (name \"Q\" (effects (font (size 1 1))))\n"
    "(number \"2\" (effects (font (size 1 1)) (hide yes))))) (embedded_fonts no)))\n";

/* The comparison after a conversion accepts the changes of the format only. */
static void test_library_convert(TestState *state)
{
    static CpConvertWork work;
    static char after[8192];
    static const struct {
        const char *from;
        const char *to;
    } edits[] = {
        {"(version 20251024)", "(version 20991231)"},
        {"(symbol \"B\"", "(symbol \"C\""},
        {"(extends \"A\")", "(extends \"D\")"},
        {"(in_bom yes)", "(in_bom no)"},
        {"(in_bom yes)", ""},
        {"(in_pos_files yes)", "(in_pos_files no)"},
        {"(in_pos_files yes)", "(in_pos_files yes) (power)"},
        {"are_jumpers no", "are_jumpers yes"},
        {"(property \"Reference\" \"U\"",
         "(property \"Reference\" \"X\" (at 0 1 0)) (property \"Reference\" \"U\""},
        {"(embedded_fonts no)", "(property \"Reference\" \"X\" (at 0 1 0))"},
        {"(embedded_fonts no)", "(symbol \"A_1_1\")"},
        {"\"Description\" \"\"", "\"Description\" \"new\""},
        {"\"Reference\" \"U\"", "\"Reference\" \"\""},
        {"\"Reference\" \"U\" (at 0 1 0)", "\"Reference\" \"U\" (at 0 1 90)"},
        {"\"b\\\" Ω", "\"b\\\" O"},
        {"\"Note\" \"~\"", "\"Note\" \"\""},
        {"\"Datasheet\" \"\" (at 0 3 0) (show_name no) (hide yes)",
         "\"Datasheet\" \"\" (at 0 3 0) (show_name no)"},
        {"\"Datasheet\" \"\" (at 0 3 0)", "\"Datasheet\" \"\" (at 0 3 1)"},
        {"\"Datasheet\" \"\"", "\"Datasheet\" \"x\""},
        {"(circle (radius 2))", "(circle (radius 3))"},
        {"(circle (radius 2))", ""},
        {"(circle (radius 2))", "(circle (radius 2)) (circle (radius 2))"},
        {"\"A_0_1\"", "\"A_2_1\""},
        {"pin input", "pin output"},
        {"(number \"1\"", "(number \"3\""},
        {"(length 2) (hide yes)", "(length 2)"},
        {"(length 2) (hide yes)", "(length 2) (hide no)"},
        {"(length 2) (hide yes)\n(name \"\" (effects (font (size 1 1))))",
         "(length 2)\n(name \"\" (effects (font (size 1 1)) (hide yes)))"},
        {"(name \"\"", "(name \"x\""},
        {"(name \"Q\"", "(name \"\""},
        {"(at 0 5 90)", "(at 0 5.1 90)"},
        {"(symbol \"B\" (extends \"A\")",
         "(symbol \"N\" (in_bom yes)) (symbol \"B\" (extends \"A\")"}};
    size_t before = sizeof library_nine - 1U;
    size_t length = sizeof library_ten - 1U;
    check_cond(state, cp_library_same(library_nine, before, library_ten, length,
                                      &work) && work.symbol_name[0] == '\0',
               "convert: format changes only");
    check_cond(state, cp_library_same(library_nine, before, library_nine, before,
                                      &work), "convert: same text");
    for (size_t i = 0U; i < sizeof edits / sizeof edits[0]; ++i) {
        (void)memcpy(after, library_ten, sizeof library_ten);
        check_cond(state, harness_edit(after, sizeof after, edits[i].from,
                                       edits[i].to)
                   && !cp_library_same(library_nine, before, after,
                                       strlen(after), &work), edits[i].to);
    }
    check_cond(state, !cp_library_same(NULL, 0U, library_ten, length, &work)
               && !cp_library_same(library_nine, before, NULL, 0U, &work)
               && !cp_library_same(library_nine, before, library_ten, length,
                                   NULL)
               && !cp_library_same("(", 1U, library_ten, length, &work)
               && !cp_library_same(library_nine, before, library_ten,
                                   length - 4U, &work), "convert: bad input");
}

/* The exact conversion of a JSON number to the notation of KiCad. */
static void test_amounts(TestState *state)
{
    static const struct {
        const char *number;
        CpAmountUnit unit;
        const char *text;
    } good[] = {
        {"10000", CP_AMOUNT_OHM, "10k"}, {"4700", CP_AMOUNT_OHM, "4.7k"},
        {"0", CP_AMOUNT_OHM, "0"}, {"0.0", CP_AMOUNT_OHM, "0"},
        {"1", CP_AMOUNT_OHM, "1"}, {"999", CP_AMOUNT_OHM, "999"},
        {"1000", CP_AMOUNT_OHM, "1k"}, {"0.01", CP_AMOUNT_OHM, "10m"},
        {"1e6", CP_AMOUNT_OHM, "1M"}, {"2.2E+6", CP_AMOUNT_OHM, "2.2M"},
        {"12345", CP_AMOUNT_OHM, "12.345k"},
        {"1e-7", CP_AMOUNT_FARAD, "100n"},
        {"0.0000047", CP_AMOUNT_FARAD, "4.7u"},
        /* One unit in the last place of a double is noise, and two are not. */
        {"9.999999999999999e-06", CP_AMOUNT_FARAD, "10u"},
        {"0.000009999999999999999", CP_AMOUNT_FARAD, "10u"},
        {"1.0000000000000001e-07", CP_AMOUNT_FARAD, "100n"},
        {"0.30000000000000004", CP_AMOUNT_OHM, "300m"},
        {"4.699999999999999e-6", CP_AMOUNT_FARAD, "4.7u"},
        {"0.1000000000000000055511151231257827", CP_AMOUNT_OHM, "100m"},
        {"4.699999999999998e-6", CP_AMOUNT_FARAD, "4.699999999999998u"},
        {"0.30000000000000010", CP_AMOUNT_OHM, "300.0000000000001m"},
        {"1.234567890123457", CP_AMOUNT_OHM, "1.234567890123457"},
        {"0.3000000000000001", CP_AMOUNT_OHM, "300.0000000000001m"},
        {"0.300000000000001", CP_AMOUNT_OHM, "300.000000000001m"},
        {"5e-13", CP_AMOUNT_FARAD, "0.5p"},
        {"2.5e-14", CP_AMOUNT_FARAD, "0.025p"},
        {"1e12", CP_AMOUNT_OHM, "1000G"},
        {"16000000", CP_AMOUNT_HERTZ, "16MHz"},
        {"32768", CP_AMOUNT_HERTZ, "32.768kHz"},
        {"1e-3", CP_AMOUNT_HENRY, "1m"}};
    static const char *const bad[] = {"-1", "1e100", "1e-100", "", "1e99999",
        "1x", "1234567890123456789012345678901234567890123456789012345678901234"};
    CpAmount amount;
    CpAmount other;
    char text[CP_NAME_CAP];
    size_t rest = 0U;
    for (size_t i = 0U; i < sizeof good / sizeof good[0]; ++i) {
        check_cond(state, cp_amount_from_number(good[i].number, good[i].unit,
                                                &amount)
                   && cp_amount_write(&amount, text), good[i].number);
        check_text(state, text, good[i].text, good[i].number);
        check_cond(state, cp_amount_from_text(text, &other, &rest)
                   && cp_amount_same(&amount, &other), good[i].text);
    }
    for (size_t i = 0U; i < sizeof bad / sizeof bad[0]; ++i) {
        check_cond(state, !cp_amount_from_number(bad[i], CP_AMOUNT_OHM,
                                                 &amount), bad[i]);
    }
}

/* Two texts of a value. EQUAL needs the same amount and the same rest. A rest
 * that only one text has is not compared, and it is never EQUAL. */
static void test_amount_texts(TestState *state)
{
    static const struct {
        const char *left;
        const char *right;
        CpStatementResult result;
    } pairs[] = {
        {"4k7", "4.7k", CP_STATEMENT_EQUAL}, {"4R7", "4.7", CP_STATEMENT_EQUAL},
        {"0R1", "100m", CP_STATEMENT_EQUAL}, {"10K", "10000 ohm", CP_STATEMENT_EQUAL},
        {"10kOhm", "10k\xE2\x84\xA6", CP_STATEMENT_EQUAL},
        {"10k ohm", "10 k\xCE\xA9", CP_STATEMENT_EQUAL},
        {"1\xC2\xB5" "F", "1\xCE\xBC", CP_STATEMENT_EQUAL},
        {"10kohms", "10k", CP_STATEMENT_EQUAL}, {"1000p", "1n", CP_STATEMENT_EQUAL},
        {"1mH", "1m", CP_STATEMENT_EQUAL}, {"10k ", "10k/", CP_STATEMENT_EQUAL},
        {"10k", "10", CP_STATEMENT_NOT_COMPARED}, {"10m", "10M", CP_STATEMENT_NOT_COMPARED},
        {"10nF", "10nH", CP_STATEMENT_NOT_COMPARED}, {"4k7", "4k75", CP_STATEMENT_NOT_COMPARED},
        {"1.5k", "1.5M", CP_STATEMENT_NOT_COMPARED}, {"0", "1", CP_STATEMENT_NOT_COMPARED},
        {"16MHz", "16M\xCE\xA9", CP_STATEMENT_NOT_COMPARED},
        /* Tolerance, voltage, power and current, in each notation. */
        {"100nF 16V", "100n/50V", CP_STATEMENT_NOT_COMPARED},
        {"100nF 50V", "0.1 uF/50 V", CP_STATEMENT_EQUAL},
        {"1u 6V3", "1uF, 6.3V", CP_STATEMENT_EQUAL}, {"1u 1kV", "1u 1000V", CP_STATEMENT_EQUAL},
        {"1u 6V3", "1u 6V4", CP_STATEMENT_NOT_COMPARED},
        {"10k 1%", "10k 5%", CP_STATEMENT_NOT_COMPARED},
        {"10k 1%", "10k\xC2\xB1" "1.0 %", CP_STATEMENT_EQUAL},
        {"10k +/-1%", "10k +-1%", CP_STATEMENT_EQUAL},
        {"10k 1% 1/4W", "10k 250mW 1%", CP_STATEMENT_EQUAL},
        {"10k 1/4W", "10k/1/2W", CP_STATEMENT_NOT_COMPARED},
        {"10k 1/4 W", "10k 0.25W", CP_STATEMENT_EQUAL},
        {"10k 1/16W", "10k 62.5mW", CP_STATEMENT_EQUAL},
        {"1m 2A", "1m 2000mA", CP_STATEMENT_EQUAL}, {"1m 2A", "1m 2V", CP_STATEMENT_NOT_COMPARED},
        {"10/50V", "10 50V", CP_STATEMENT_EQUAL}, {"1/50V", "1 50V", CP_STATEMENT_EQUAL},
        {"1/5%", "1 5%", CP_STATEMENT_EQUAL}, {"1/50V", "1/16V", CP_STATEMENT_NOT_COMPARED},
        {"10k 16V 25V", "10k 25V 16V", CP_STATEMENT_NOT_COMPARED},
        /* Other words count by their bytes and in their order. */
        {"100n X7R 0603", "100nF/X7R/0603", CP_STATEMENT_EQUAL},
        {"100n X7R 50V", "100n 50V X7R", CP_STATEMENT_EQUAL},
        {"100n X7R", "100n X5R", CP_STATEMENT_NOT_COMPARED},
        {"100n X7R", "100n X7R 50V", CP_STATEMENT_NOT_COMPARED},
        {"100n A B", "100n B A", CP_STATEMENT_NOT_COMPARED},
        {"100n 0603", "100n 603", CP_STATEMENT_NOT_COMPARED},
        {"10p \xC2\xB1" "0.5pF", "10p 0.5pF", CP_STATEMENT_NOT_COMPARED},
        {"10k 16VDC", "10k 16V", CP_STATEMENT_NOT_COMPARED},
        {"10k 1", "10k 1%", CP_STATEMENT_NOT_COMPARED},
        {"1k a b c d e f g h i j k l m n o p q", "1k a b c d e f g h i j k l m n o p r", CP_STATEMENT_NOT_COMPARED},
        {"1k a b c d e f g h i j k l m n o p q", "1k a b c d e f g h i j k l m n o p q", CP_STATEMENT_EQUAL},
        /* Only one text has more than the amount. */
        {"10k 1%", "10 k\xCE\xA9", CP_STATEMENT_AMOUNT_ONLY}, {"10 1%", "10", CP_STATEMENT_AMOUNT_ONLY},
        {"100nF", "0.1 uF/50V", CP_STATEMENT_AMOUNT_ONLY}, {"100n X7R", "100n", CP_STATEMENT_AMOUNT_ONLY},
        {"10k 1%", "11k", CP_STATEMENT_NOT_COMPARED},
        /* A fraction is one number, and a rating needs its unit. */
        {"1/4W", "1/2W", CP_STATEMENT_NOT_COMPARED}, {"1/4W", "0.25W", CP_STATEMENT_EQUAL},
        {"1/8W", "125mW", CP_STATEMENT_EQUAL}, {"1/4", "0.25", CP_STATEMENT_EQUAL},
        {"1/4W", "1/4", CP_STATEMENT_NOT_COMPARED}, {"5V", "5", CP_STATEMENT_NOT_COMPARED},
        {"5V", "5000mV", CP_STATEMENT_EQUAL}, {"5V", "5A", CP_STATEMENT_NOT_COMPARED}};
    static const char *const bad[] = {"", "k", "10 MEG", "10kk", "4.k7",
        "4.7k7", "1.", "CPT-R0603-10K", "10-1", "10 volts", "10RF", "1m%",
        "10/1W", "10/25", "1/3W", "1/0W", "1/2A", "1/4-1", "1/123456W",
        "1/4WW", "4,7k", "5V1k"};
    CpAmount left;
    CpAmount right;
    size_t a = 0U;
    size_t b = 0U;
    for (size_t i = 0U; i < sizeof pairs / sizeof pairs[0]; ++i) {
        const char *x = pairs[i].left;
        const char *y = pairs[i].right;
        check_cond(state, cp_amount_from_text(x, &left, &a)
                   && cp_amount_from_text(y, &right, &b)
                   && cp_value_match(&left, &x[a], &right, &y[b])
                       == pairs[i].result
                   && cp_value_match(&right, &y[b], &left, &x[a])
                       == pairs[i].result, x);
    }
    for (size_t i = 0U; i < sizeof bad / sizeof bad[0]; ++i) {
        check_cond(state, !cp_amount_from_text(bad[i], &left, &a), bad[i]);
    }
    check_cond(state, !cp_amount_from_text(NULL, &left, &a)
               && !cp_amount_from_text("1", &left, NULL)
               && cp_value_match(&left, NULL, &left, "")
                   == CP_STATEMENT_NOT_COMPARED, "amount: no text");
}

/* Part numbers and values of the circuit. The edits apply to U1 of the
 * follower, because it is not in a repeated sheet. */
static const struct {
    const char *plan;     /* More members of the component in the plan. */
    const char *circuit;  /* The statements of the circuit. */
    const char *reason;
    const char *value;
    const char *result; /* A result in the report, or NULL. */
} value_cases[] = {
    {"", "\"manufacturer_part_number\": \"CPA201DR\"", "", "CPA201DR", NULL},
    {"", "\"manufacturer_part_number\": null", "", "CPA201DR", NULL},
    {"", "\"manufacturer_part_number\": \"LM2904P\"", "part_number_conflict", "", NULL},
    {"", "\"manufacturer_part_number\": \"cpa201dr\"", "part_number_conflict", "", NULL},
    {"\"overrides\": [{\"field\": \"manufacturer_part_number\", \"circuit\": \"LM2904P\", \"reason\": \"r\"}], ",
     "\"manufacturer_part_number\": \"LM2904P\"", "", "CPA201DR", NULL},
    {"\"overrides\": [{\"field\": \"manufacturer_part_number\", \"circuit\": \"LM2904P\", \"reason\": \"r\"}], ",
     "\"manufacturer_part_number\": \"LM2904\"", "stale_override", "", NULL},
    {"\"overrides\": [{\"field\": \"manufacturer_part_number\", \"circuit\": \"CPA201DR\", \"reason\": \"r\"}], ",
     "\"manufacturer_part_number\": \"CPA201DR\"", "unused_override", "", NULL},
    {"\"overrides\": [{\"field\": \"resistance\", \"circuit\": \"1\", \"reason\": \"r\"}], ",
     "\"manufacturer_part_number\": \"CPA201DR\"", "unused_override", "", NULL},
    {"", "\"resistance\": 10000", "", "10k", NULL},
    {"", "\"resistance\": 10000, \"display_resistance\": \"10k\xCE\xA9\", \"display_value\": \"10 k\"", "", "10k", NULL},
    {"", "\"resistance\": 10000, \"display_resistance\": \"11k\"", "value_conflict", "", NULL},
    {"", "\"resistance\": 10000, \"display_value\": \"10kF\"", "value_conflict", "", NULL},
    {"", "\"display_resistance\": \"10k\xCE\xA9\"", "", "10k\xCE\xA9", NULL},
    {"", "\"display_value\": \"any words\"", "", "any words", NULL},
    {"", "\"display_value\": \"a${b}\"", "unsupported_text", "", NULL},
    {"", "\"display_value\": \"10k\", \"display_frequency\": \"1MHz\"", "value_conflict", "", NULL},
    {"", "\"capacitance\": 1e-7", "", "100n", NULL},
    {"", "\"inductance\": 0.001", "", "1m", NULL},
    {"", "\"frequency\": 16000000, \"load_capacitance\": 1.8e-11", "", "16MHz", NULL},
    {"", "\"resistance\": -1", "unsupported_value", "", NULL},
    {"", "\"resistance\": 1, \"capacitance\": 1", "ambiguous_value", "", NULL},
    {"", "\"display_resistance\": \"1\", \"display_capacitance\": \"1\"", "ambiguous_value", "", NULL},
    {"\"value\": \"4k7 1%\", ", "\"resistance\": 4700", "", "4k7 1%",
     "\"circuit\":\"4700\",\"project\":\"4k7 1%\",\"only_in\":\"project\",\"text\":\"1%\""},
    {"\"value\": \"4k7\", ", "\"display_value\": \"4.7k / 1%\"", "", "4k7",
     "\"circuit\":\"4.7k / 1%\",\"project\":\"4k7\",\"only_in\":\"circuit\",\"text\":\"1%\""},
    {"\"value\": \"10k 5%\", ", "\"display_value\": \"10k 1%\"", "value_conflict", "", NULL},
    {"\"value\": \"100n/50V\", ", "\"display_value\": \"100nF 16V\"", "value_conflict", "", NULL},
    {"\"value\": \"100n/50V\", ", "\"capacitance\": 1e-7, \"display_value\": \"100nF 50 V\"", "", "100n/50V",
     "\"value\":\"100nF 50 V\",\"result\":\"equal\""},
    {"\"value\": \"1/2W\", ", "\"display_value\": \"1/4W\"", "value_conflict", "", NULL},
    {"\"value\": \"10uF\", ", "\"capacitance\": 9.999999999999999e-06", "", "10uF",
     "\"value\":\"9.999999999999999e-06\",\"result\":\"equal\""},
    /* Without a value in the plan, the text of the circuit stays complete. */
    {"", "\"resistance\": 10000, \"display_resistance\": \"10k 1%\"", "", "10k 1%",
     "\"field\":\"resistance\",\"value\":\"10000\",\"result\":\"amount_only\""},
    {"", "\"resistance\": 10000, \"display_resistance\": \"10k\", \"display_value\": \"10k 1%\"", "", "10k 1%",
     "\"value\":\"10k 1%\",\"result\":\"used\""},
    {"", "\"display_resistance\": \"10k\", \"display_value\": \"10k 1%\"", "", "10k 1%", NULL},
    {"", "\"resistance\": 10000, \"display_resistance\": \"10k 1%\", \"display_value\": \"10k 5%\"", "value_conflict", "", NULL},
    {"", "\"resistance\": 11000, \"display_resistance\": \"10k 1%\"", "value_conflict", "", NULL},
    {"", "\"resistance\": 10000, \"display_value\": \"10k ${x}\"", "unsupported_text", "", NULL},
    {"\"overrides\": [{\"field\": \"display_value\", \"circuit\": \"10k 1%\", \"reason\": \"r\"}], ",
     "\"resistance\": 10000, \"display_value\": \"10k 1%\"", "", "10k",
     "\"value\":\"10k 1%\",\"result\":\"overridden\""},
    {"\"value\": \"4k7\", ", "\"resistance\": 4700, \"display_value\": \"4k7F\"", "value_conflict", "", NULL},
    {"\"value\": \"4k7\", \"overrides\": [{\"field\": \"display_value\", \"circuit\": \"a${b}\", \"reason\": \"r\"}], ",
     "\"display_value\": \"a${b}\"", "", "4k7", NULL},
    {"\"value\": \"4k7\", ", "\"resistance\": 4700.5", "value_conflict", "", NULL},
    {"\"value\": \"4k7\", ", "\"resistance\": 10000", "value_conflict", "", NULL},
    {"\"value\": \"4k7\", ", "\"display_value\": \"10k\"", "value_conflict", "", NULL},
    {"\"value\": \"4k7\", ", "\"capacitance\": 4700, \"resistance\": 4700", "", "4k7", NULL},
    {"\"value\": \"4k7F\", ", "\"capacitance\": 4700, \"resistance\": 4700", "value_conflict", "", NULL},
    {"\"value\": \"4k7\", \"overrides\": [{\"field\": \"resistance\", \"circuit\": \"10000\", \"reason\": \"r\"}], ",
     "\"resistance\": 10000", "", "4k7", NULL},
    {"", "\"supplier_part_numbers\": {\"a\": [\"C1\"]}, \"voltage_rating_volts\": 50", "", "CPA201DR",
     "\"value\":\"50\",\"result\":\"not_compared\""}};

/* The part of the manifest with the components and the lists after them. */
static bool in_manifest(const char *text)
{
    static CpSchemRun run;
    static char manifest[262144];
    CpSink sink;
    run.design = harness.design;
    cp_sink_buffer(&sink, manifest, sizeof manifest);
    return (bool)(cp_schem_manifest_write(&run, &sink)
                  && !cp_sink_overflowed(&sink)
                  && strstr(manifest, text) != NULL);
}

static void test_values(TestState *state)
{
    static char edit[1024];
    for (size_t i = 0U; i < sizeof value_cases / sizeof value_cases[0]; ++i) {
        check_cond(state, harness_fixture("dual-follower.plan.json",
                                          "dual-follower.json"), "values");
        (void)snprintf(edit, sizeof edit,
                       "\"part\": \"amplifier\", %s\"fitted\"",
                       value_cases[i].plan);
        check_cond(state, harness_edit(harness.plan_text, HARNESS_TEXT_CAP,
                       "\"part\": \"amplifier\", \"fitted\"", edit)
                   && harness_edit(harness.circuit_text, HARNESS_TEXT_CAP,
                       "\"manufacturer_part_number\": \"CPA201DR\"",
                       value_cases[i].circuit), "values: edit");
        const char *reason = harness_run();
        check_text(state, reason, value_cases[i].reason,
                   value_cases[i].circuit);
        int at = cp_circuit_find_component_id(&harness.design.graph, "c_u1");
        if (reason[0] == '\0' && at >= 0) {
            check_text(state, harness.design.components[at].value,
                       value_cases[i].value, value_cases[i].circuit);
            check_cond(state, value_cases[i].result == NULL
                       || in_manifest(value_cases[i].result),
                       value_cases[i].circuit);
        }
    }
}

/* A directory without an identity is protected only if there is an entry. */
static void test_guard(TestState *state)
{
    char here[CP_PATH_CAP];
    CpDirRef other;
    cp_platform_dir_init(&other);
    check_cond(state, cp_platform_canonical(here, "engine/src")
               && cp_guard_is_inside("engine", here)
               && !cp_guard_is_inside("fixtures", here)
               && !cp_guard_is_inside("engine/none", here),
               "guard: known answers");
    check_cond(state, cp_guard_is_inside("engine\x01", here),
               "guard: root without an answer");
    check_cond(state, cp_guard_is_inside("fixtures", "engine/none"),
               "guard: directory without an identity");
    check_cond(state, !cp_guard_is_inside("fixtures", here)
               && cp_platform_dir_open(&other, "engine/src")
               && cp_guard_opened(&other) && cp_platform_dir_close(&other),
               "guard: the same directory");
    check_cond(state, cp_platform_dir_open(&other, "engine/tests")
               && !cp_guard_opened(&other) && cp_platform_dir_close(&other)
               && !cp_guard_opened(&other), "guard: another directory");
}

/* A list of installations without all of them protects nothing for sure. */
static void test_guard_search(TestState *state)
{
    static CpToolchain tools;
    char here[CP_PATH_CAP];
    CpError error;
    cp_error_clear(&error);
    tools.candidate_count = 1U;
    check_cond(state, cp_platform_canonical(here, "engine/src")
               && cp_platform_canonical(tools.candidates[0].library_root,
                                        "fixtures")
               && cp_toolchain_is_complete(&tools, &error)
               && error.status == CP_STATUS_OK
               && !cp_guard_in_libraries(&tools, here),
               "guard: complete search");
    tools.limit_exceeded = true;
    check_cond(state, cp_guard_in_libraries(&tools, here)
               && !cp_toolchain_is_complete(&tools, &error)
               && error.status == CP_STATUS_INPUT
               && strcmp(error.reason, "limit_exceeded") == 0
               && strstr(error.message, "ProgramFiles") != NULL
               && strstr(error.recovery, "also with KICAD_CLI") != NULL,
               "guard: limit of the search");
    tools.limit_exceeded = false;
    tools.search_failed = true;
    check_cond(state, cp_guard_in_libraries(&tools, here)
               && !cp_toolchain_is_complete(&tools, &error)
               && error.status == CP_STATUS_ENV
               && strcmp(error.reason, "unreadable_directory") == 0
               && strstr(error.recovery, "also with KICAD_CLI") != NULL,
               "guard: unreadable standard directory");
    tools.search_failed = false;
    tools.candidate_count = 0U;
    check_cond(state, cp_guard_in_libraries(&tools, here)
               && cp_guard_in_libraries(NULL, here)
               && !cp_toolchain_is_complete(NULL, &error)
               && !cp_toolchain_is_complete(&tools, NULL),
               "guard: no search");
}

/* The list of a command that does not use KiCad: only a sure answer refuses. */
static void test_guard_known(TestState *state)
{
    static CpToolchain tools;
    char here[CP_PATH_CAP];
    CpCandidate *item = &tools.candidates[0];
    tools.has_explicit_share = true;
    tools.candidate_count = 1U;
    tools.limit_exceeded = true;
    tools.search_failed = true;
    check_cond(state, cp_platform_canonical(here, "engine/src")
               && cp_copy(item->library_root, CP_PATH_CAP, "engine")
               && cp_guard_in_known_libraries(&tools, here)
               && cp_guard_in_libraries(&tools, here), "known: inside");
    check_cond(state, cp_copy(item->library_root, CP_PATH_CAP, "engine\x01")
               && !cp_guard_in_known_libraries(&tools, here),
               "known: libraries without an answer");
    tools.limit_exceeded = false;
    tools.search_failed = false;
    check_cond(state, cp_guard_in_libraries(&tools, here)
               && !cp_guard_in_known_libraries(&tools, here)
               && !cp_guard_in_known_libraries(&tools, "engine/none")
               && cp_guard_in_libraries(&tools, "engine/none"),
               "known: the other answer");
    /* No room for the names below this directory. */
    for (size_t i = 0U; i + 1U < (size_t)CP_PATH_CAP; ++i) {
        item->library_root[i] = 'a';
    }
    item->library_root[CP_PATH_CAP - 1] = '\0';
    check_cond(state, cp_guard_in_libraries(&tools, here)
               && !cp_guard_in_known_libraries(&tools, here),
               "known: a long path");
    item->library_root[0] = '\0';
    for (size_t i = 0U; i + 1U < (size_t)CP_PATH_CAP; ++i) {
        item->path[i] = i == 0U ? '/' : 'a';
    }
    check_cond(state, cp_copy(&item->path[CP_PATH_CAP - 5], 5U, "/b/k")
               && cp_guard_in_libraries(&tools, here)
               && !cp_guard_in_known_libraries(&tools, here),
               "known: a long path of a program");
    tools.candidate_count = 0U;
    check_cond(state, !cp_guard_in_known_libraries(&tools, here)
               && !cp_guard_in_known_libraries(NULL, here)
               && !cp_guard_in_known_libraries(&tools, NULL), "known: no list");
}

/* KiCad reads three variables on each system. */
static void test_guard_temporary(TestState *state)
{
    static const char *const names[] = {"TMPDIR", "TMP", "TEMP"};
    static char before[3][CP_PATH_CAP];
    bool had[3];
    static CpToolchain tools;
    char here[CP_PATH_CAP];
    char other[CP_PATH_CAP];
    CpError error;
    cp_error_clear(&error);
    for (size_t i = 0U; i < 3U; ++i) {
        had[i] = cp_platform_env_get(names[i], before[i], sizeof before[i])
            == CP_ENV_OK;
    }
    tools.has_explicit_share = true;
    tools.candidate_count = 1U;
    check_cond(state, cp_platform_canonical(here, "engine/src")
               && cp_platform_canonical(other, "fixtures")
               && cp_platform_canonical(tools.candidates[0].library_root,
                                        "engine"), "temporary: directories");
    for (size_t i = 0U; i < 3U; ++i) {
        for (size_t k = 0U; k < 3U; ++k) {
            check_cond(state, cp_platform_env_set(names[k],
                                                  k == i ? here : other),
                       names[k]);
        }
        cp_error_clear(&error);
        check_cond(state, !cp_guard_temporary(&tools, &error)
                   && strcmp(error.reason, "invalid_destination") == 0
                   && strstr(error.recovery, "TMPDIR") != NULL, names[i]);
        check_cond(state, cp_platform_env_set(names[i], other), names[i]);
    }
    cp_error_clear(&error);
    check_cond(state, cp_guard_temporary(&tools, &error)
               && cp_guard_private(&tools, other, &error)
               && error.status == CP_STATUS_OK, "temporary: free");
    check_cond(state, !cp_guard_private(&tools, here, &error)
               && strcmp(error.reason, "invalid_destination") == 0,
               "temporary: private directory");
    tools.limit_exceeded = true;
    cp_error_clear(&error);
    check_cond(state, !cp_guard_temporary(&tools, &error)
               && strcmp(error.reason, "limit_exceeded") == 0
               && !cp_guard_private(&tools, other, &error),
               "temporary: incomplete search");
    for (size_t i = 0U; i < 3U; ++i) {
        check_cond(state, cp_platform_env_set(names[i], had[i] ? before[i] : NULL),
                   names[i]);
    }
}

/* KICAD_SHARE adds a protected directory and removes none. The name of the
 * directory of the program makes no difference. */
static void test_guard_share(TestState *state)
{
    static const char *const programs[] = {
        "fixtures/synthetic-kicad/bin/kicad-cli",
        "fixtures/synthetic-kicad/tools/kicad-cli"
    };
    static CpToolchain tools;
    char here[CP_PATH_CAP];
    CpCandidate *item = &tools.candidates[0];
    tools.candidate_count = 1U;
    tools.has_explicit_share = true;
    check_cond(state, cp_platform_canonical(here, "engine/src")
               && cp_copy(item->library_root, CP_PATH_CAP, "engine/src")
               && cp_copy(item->path, CP_PATH_CAP, "engine/none/kicad-cli")
               && cp_guard_in_libraries(&tools, here)
               && cp_copy(item->library_root, CP_PATH_CAP, "engine/tests")
               && !cp_guard_in_libraries(&tools, here), "share: setting");
    check_cond(state, cp_platform_canonical(here,
                   "fixtures/synthetic-kicad/share/kicad/symbols")
               && !cp_guard_in_libraries(&tools, here), "share: no directory");
    for (size_t i = 0U; i < sizeof programs / sizeof programs[0]; ++i) {
        CpError error;
        cp_error_clear(&error);
        check_cond(state, cp_copy(item->path, CP_PATH_CAP, programs[i])
                   && cp_guard_in_libraries(&tools, here)
                   && cp_toolchain_is_complete(&tools, &error), programs[i]);
        /* A link has its own directory. */
        check_cond(state, cp_copy(item->path, CP_PATH_CAP, "engine/none/kicad-cli")
                   && !cp_guard_in_libraries(&tools, here)
                   && cp_copy(item->launch_path, CP_PATH_CAP, programs[i])
                   && cp_guard_in_libraries(&tools, here), "share: link");
        item->launch_path[0] = '\0';
    }
    /* An entry of PATH can have another form. */
    check_cond(state, cp_copy(item->launch_path, CP_PATH_CAP,
                              "fixtures/synthetic-kicad//bin/.//kicad-cli")
               && cp_guard_in_libraries(&tools, here), "share: form of a path");
    /* A program in the top directory has no libraries here. */
    check_cond(state, cp_copy(item->launch_path, CP_PATH_CAP, "/kicad-cli")
               && !cp_guard_in_libraries(&tools, here)
               && cp_copy(item->launch_path, CP_PATH_CAP, "kicad-cli")
               && !cp_guard_in_libraries(&tools, here), "share: top directory");
    /* A directory without libraries beside a program is not an installation. A
     * path without an answer can be one. */
    tools.has_explicit_share = false;
    check_cond(state, cp_platform_canonical(here, "engine/src")
               && cp_copy(item->library_root, CP_PATH_CAP, "engine/src")
               && !cp_guard_in_libraries(&tools, here)
               && cp_copy(item->library_root, CP_PATH_CAP, "engine/src\x01")
               && cp_guard_in_libraries(&tools, here), "share: no libraries");
}

/* The report never states that a reviewer is a known person. */
static void test_reviewer(TestState *state)
{
    static CpSchemRun run;
    static char text[65536];
    CpSchemPart *part = &run.design.parts[0];
    CpSink sink;
    run.design.part_count = 1U;
    (void)cp_copy(part->miss_basis, sizeof part->miss_basis,
                  "reviewed_rejection");
    (void)cp_copy(part->reviewer, sizeof part->reviewer, "R. Example");
    cp_sink_buffer(&sink, text, sizeof text);
    check_cond(state, cp_schem_manifest_write(&run, &sink)
               && !cp_sink_overflowed(&sink), "reviewer: manifest");
    check_cond(state, strstr(text, "\"reviewer\":\"R. Example\"") != NULL
               && strstr(text, "\"identity\":\"not_verified\"") != NULL,
               "reviewer: the claim is not verified");
    (void)cp_copy(part->miss_basis, sizeof part->miss_basis,
                  "proved_differences");
    cp_sink_buffer(&sink, text, sizeof text);
    check_cond(state, cp_schem_manifest_write(&run, &sink)
               && strstr(text, "\"reviewed_statement\":null") != NULL,
               "reviewer: no statement");
}

int main(void)
{
    TestState state = {0, 0};
    test_uuid(&state);
    test_text(&state);
    test_plan(&state);
    test_plan_limits(&state);
    test_refused_plans(&state);
    test_refused_circuits(&state);
    test_text_numbers(&state);
    test_fixtures(&state);
    test_generated(&state);
    test_permission(&state);
    test_old_manifest(&state);
    test_large_manifest(&state);
    test_manifest_budget(&state);
    test_derived(&state);
    test_library_match(&state);
    test_library_convert(&state);
    test_old_find(&state);
    test_differences(&state);
    test_long_differences(&state);
    test_repeated_differences(&state);
    test_difference_limits(&state);
    test_amounts(&state);
    test_amount_texts(&state);
    test_values(&state);
    test_guard(&state);
    test_guard_search(&state);
    test_guard_share(&state);
    test_guard_known(&state);
    test_guard_temporary(&state);
    test_reviewer(&state);
    if (state.failures == 0) {
        (void)printf("PASS %d checks\n", state.checks);
        return 0;
    }
    (void)fprintf(stderr, "FAIL %d of %d checks\n", state.failures,
                  state.checks);
    return 1;
}
