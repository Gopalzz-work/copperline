/* Rail model, rail arithmetic and rail evaluation tests. The expected values
 * come from the hand calculation in fixtures/rails/README.md. The working
 * directory is the repository root. The argument is an empty scratch
 * directory, because a test can change each input file. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../src/platform/platform.h"
#include "../src/rail.h"
#include "../src/rail_math.h"
#include "../src/text.h"

enum { FILE_CAP = 65536, REPORT_CAP = 2097152, FILE_COUNT = 11, MAX_EDITS = 8 };

typedef enum {
    MODEL = 0,
    PLAN,
    CIRCUIT,
    REQUIREMENTS,
    HEADER,
    REGULATOR,
    FERRITE,
    CONTROLLER,
    SENSOR,
    RESISTOR,
    CAPACITOR
} FileId;

static const char *const g_names[FILE_COUNT] = {
    "nominal.rails.json", "board.plan.json", "board.circuit.json",
    "requirements.json", "parts/header.json", "parts/regulator.json",
    "parts/ferrite.json", "parts/controller.json", "parts/sensor.json",
    "parts/resistor.json", "parts/capacitor.json"};

/* Replace the first find after the anchor. A NULL replacement removes the
 * object that has the anchor. */
typedef struct {
    FileId file;
    const char *anchor;
    const char *find;
    const char *with;
} Edit;

static char g_base[FILE_COUNT][FILE_CAP];
static char g_text[FILE_COUNT][FILE_CAP];
static char g_copy[FILE_CAP];
static char g_root[CP_PATH_CAP];
static CpRailRun g_run;
static CpRailCheck g_full;
static CpRailCheck g_old;
static CpRailCheck g_partial;
static CpRailFacts g_facts;
static char g_report[REPORT_CAP];
static char g_other[REPORT_CAP];

typedef struct {
    int failures;
    int checks;
} TestState;

static void check_cond(TestState *state, bool condition, const char *label,
                       const char *detail)
{
    state->checks++;
    if (!condition) {
        state->failures++;
        (void)fprintf(stderr, "FAIL %s: %s\n", label, detail);
    }
}

/* Files */

static bool read_file(const char *base, const char *name, char *out)
{
    char path[CP_PATH_CAP] = {0};
    if (!cp_path_join(path, base, name)) {
        return false;
    }
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        return false;
    }
    size_t len = fread(out, 1U, (size_t)FILE_CAP - 1U, file);
    out[len] = '\0';
    return (bool)(fclose(file) == 0 && len > 0U && len < (size_t)FILE_CAP - 1U);
}

static bool write_file(const char *name, const char *text)
{
    char path[CP_PATH_CAP] = {0};
    if (!cp_path_join(path, g_root, name)) {
        return false;
    }
    FILE *file = fopen(path, "wb");
    if (file == NULL) {
        return false;
    }
    size_t len = strlen(text);
    bool ok = (bool)(fwrite(text, 1U, len, file) == len);
    return (bool)(fclose(file) == 0 && ok);
}

/* Remove the innermost object around the position, and one comma. */
static bool remove_object(char *text, size_t at)
{
    size_t start = at;
    size_t end = at;
    int depth = 0;
    while (start > 0U && (text[start] != '{' || depth > 0)) {
        depth += text[start] == '}' ? 1 : 0;
        depth -= text[start] == '{' ? 1 : 0;
        start--;
    }
    depth = 0;
    while (text[end] != '\0' && (text[end] != '}' || depth > 0)) {
        depth += text[end] == '{' ? 1 : 0;
        depth -= text[end] == '}' ? 1 : 0;
        end++;
    }
    end++;
    size_t next = end + strspn(&text[end], " \r\n");
    if (text[next] == ',') {
        end = next + 1U;
    } else {
        while (start > 0U && text[start] != ',' && text[start] != '[') {
            start--;
        }
        start += text[start] == '[' ? 1U : 0U;
    }
    (void)memmove(&text[start], &text[end], strlen(&text[end]) + 1U);
    return true;
}

static bool apply_edit(const Edit *edit)
{
    char *text = g_text[edit->file];
    char *anchor = strstr(text, edit->anchor);
    if (anchor == NULL) {
        return false;
    }
    if (edit->with == NULL) {
        return remove_object(text, (size_t)(anchor - text));
    }
    char *at = strstr(anchor, edit->find);
    if (at == NULL) {
        return false;
    }
    (void)cp_copy(g_copy, sizeof g_copy, at + strlen(edit->find));
    int written = snprintf(at, (size_t)FILE_CAP - (size_t)(at - text), "%s%s",
                           edit->with, g_copy);
    return (bool)(written >= 0);
}

static bool load_text(void)
{
    return cp_rail_load(g_root, g_text[MODEL], strlen(g_text[MODEL]),
                        &g_run.work, &g_run.facts, &g_run.error);
}

/* Apply the edits, load the files, and put the originals back. */
static bool load_edited(TestState *state, const char *label, const Edit *edits)
{
    bool changed[FILE_COUNT] = {false};
    bool good = true;
    for (size_t i = 0U; i < (size_t)FILE_COUNT; ++i) {
        (void)memcpy(g_text[i], g_base[i], sizeof g_text[i]);
    }
    for (size_t i = 0U; i < (size_t)MAX_EDITS && edits != NULL
                        && edits[i].anchor != NULL; ++i) {
        good = (bool)(apply_edit(&edits[i]) && good);
        changed[edits[i].file] = true;
    }
    check_cond(state, good, label, "an edit does not apply");
    for (size_t i = 1U; i < (size_t)FILE_COUNT; ++i) {
        good = (bool)((!changed[i] || write_file(g_names[i], g_text[i])) && good);
    }
    bool loaded = load_text();
    for (size_t i = 1U; i < (size_t)FILE_COUNT; ++i) {
        good = (bool)((!changed[i] || write_file(g_names[i], g_base[i])) && good);
    }
    check_cond(state, good, label, "a scratch file cannot be written");
    return loaded;
}

/* The mutations test the rules, so each declaration counts as reviewed. */
static void accept_reviews(void)
{
    for (size_t i = 0U; i < g_run.facts.model.count; ++i) {
        g_run.facts.model.items[i].review = CP_RAIL_REVIEW_CURRENT;
    }
}

static const CpRailResult *find_result(const CpRailCheck *check, const char *id)
{
    for (size_t i = 0U; i < check->result_count; ++i) {
        if (strcmp(check->results[i].id, id) == 0) {
            return &check->results[i];
        }
    }
    return NULL;
}

/* Expected results */

/* value and margin are NULL when the case does not compare them. */
typedef struct {
    const char *id;
    CpEvidenceState state;
    const char *reason;
    const char *value;
    const char *margin;
    const char *limiting;
    const char *counterpart;
} Expected;

static bool value_is(const char *expected, int64_t value,
                     const CpRailResult *result)
{
    char text[CP_RAIL_VALUE_CAP] = {0};
    return (bool)(expected == NULL
                  || (result->measured
                      && cp_rail_format(value, result->dimension, text)
                      && strcmp(text, expected) == 0));
}

static bool has_blocker(const CpRailResult *result, const char *code)
{
    for (size_t i = 0U; i < result->trace.blocker_count
                        && i < (size_t)CP_RAIL_MAX_BLOCKERS; ++i) {
        if (strcmp(cp_rail_code_name(result->trace.blockers[i].code), code)
            == 0) {
            return true;
        }
    }
    return false;
}

static void expect_result(TestState *state, const char *label,
                          const CpRailCheck *check, const Expected *expected)
{
    const CpRailResult *r = find_result(check, expected->id);
    char detail[512] = {0};
    if (r == NULL) {
        check_cond(state, false, label, expected->id);
        return;
    }
    char value[CP_RAIL_VALUE_CAP] = {0};
    char margin[CP_RAIL_VALUE_CAP] = {0};
    (void)cp_rail_format(r->value, r->dimension, value);
    (void)cp_rail_format(r->margin, r->dimension, margin);
    (void)snprintf(detail, sizeof detail, "%s is %s %s, value %s, margin %s",
                   r->id, cp_evidence_state_name(r->state),
                   cp_rail_code_name(r->reason), value, margin);
    bool reason = expected->state == CP_EVIDENCE_NOT_CHECKED
        ? has_blocker(r, expected->reason)
        : (bool)(strcmp(cp_rail_code_name(r->reason), expected->reason) == 0);
    check_cond(state, (bool)(r->state == expected->state && reason), label,
               detail);
    check_cond(state, value_is(expected->value, r->value, r), label, detail);
    check_cond(state, value_is(expected->margin, r->margin, r), label, detail);
    check_cond(state, (bool)(expected->limiting == NULL
                             || strcmp(r->limiting.component,
                                       expected->limiting) == 0), label, detail);
    check_cond(state, (bool)(expected->counterpart == NULL
                             || strcmp(r->counterpart.component,
                                       expected->counterpart) == 0),
               label, detail);
}

#define PASS CP_EVIDENCE_PASS
#define FAIL CP_EVIDENCE_FAIL
#define OPEN CP_EVIDENCE_NOT_CHECKED
#define SKIP CP_EVIDENCE_NOT_APPLICABLE

/* fixtures/rails/README.md has the calculation of each value. */
static const Expected g_nominal[] = {
    {"rail:V5/nominal/continuous", PASS, "", "0.1 A", "0.4 A", "c_j1", "c_u1"},
    {"rail:V5/worst_case/continuous", PASS, "", "0.151 A", "0.349 A", "c_j1", "c_u1"},
    {"rail:V5/worst_case/startup", PASS, "", "0.197 A", "0.603 A", "c_j1", "c_u1"},
    {"rail:V5/worst_case/peak", PASS, "", "0.211 A", "0.689 A", "c_j1", "c_u1"},
    {"rail:V3V3/nominal/continuous", PASS, "", "0.098 A", "0.202 A", "c_u1", "c_u2"},
    {"rail:V3V3/worst_case/continuous", PASS, "", "0.146 A", "0.154 A", "c_u1", "c_u2"},
    {"rail:V3V3/worst_case/startup", PASS, "", "0.192 A", "0.158 A", "c_u1", "c_u2"},
    {"rail:V3V3/worst_case/peak", PASS, "", "0.206 A", "0.144 A", "c_u1", "c_u2"},
    {"rail:V3V3A/worst_case/continuous", PASS, "", "0.024 A", "0.176 A", "c_fb1", "c_u3"},
    {"rail:V3V3A/worst_case/startup", PASS, "", "0.04 A", "0.16 A", "c_fb1", "c_u3"},
    {"rail:V3V3A/worst_case/peak", PASS, "", "0.06 A", "0.14 A", "c_fb1", "c_u3"},
    {"return:GND/worst_case/continuous", PASS, "", "0.151 A", "1.849 A", "", "c_j1"},
    {"return:GND/worst_case/peak", PASS, "", "0.211 A", "1.789 A", "", "c_j1"},
    {"supply:ldo/c_u1/worst_case", PASS, "", "4.75 V", "0.25 V", "c_u1", NULL},
    {"dropout:ldo/worst_case", PASS, "", "1.384 V", "1.084 V", "c_u1", NULL},
    {"supply:controller/c_u2/worst_case", PASS, "", "3.234 V", "0.234 V", "c_u2", NULL},
    {"supply:sensors/c_u3/worst_case", PASS, "", "3.366 V", "0.234 V", "c_u3", NULL},
    {"supply:sensors/c_u4/worst_case", PASS, "", "3.366 V", "0.234 V", "c_u4", NULL},
    {"requirement:PWR-01/worst_case", PASS, "", "3.234 V", "0.099 V", "", NULL},
    {"requirement_load:PWR-01/load/worst_case", PASS, "", "0.3 A", "0.1 A", "c_u1", "c_u2"},
    {"requirement:PWR-02/worst_case", PASS, "", "0.151 A", "0.099 A", "", "c_u1"},
    {"requirement:SEQ-01/worst_case", PASS, "", "2 ms", "8 ms", "", NULL},
    {"requirement:THM-01", SKIP, "out_of_scope", NULL, NULL, NULL, NULL},
    {"drive:HOST_TX", PASS, "", NULL, NULL, "c_j1", NULL},
    {"logic_high:HOST_TX/worst_case", PASS, "", "2.4 V", "0.0438 V", "c_u2", "c_j1"},
    {"logic_low:HOST_TX/worst_case", PASS, "", "0.4 V", "0.5702 V", "c_u2", "c_j1"},
    {"input_limit:HOST_TX/worst_case", PASS, "", "3.3 V", "0.234 V", "c_u2", "c_j1"},
    {"back_power:HOST_TX/worst_case", PASS, "", "3.3 V", "0.3 V", "c_u2", "c_j1"},
    {"logic_high:SDA/worst_case", PASS, "", "3.134 V", "0.7778 V", "c_u3", "c_r1"},
    {"logic_low:SDA/worst_case", PASS, "", "0.4 V", "0.5642 V", "c_u3", "c_u2"},
    {"input_limit:SDA/worst_case", PASS, "", "3.366 V", "0.148 V", "c_u3", "c_r1"},
    {"back_power:SDA/worst_case", SKIP, "same_domain", NULL, NULL, NULL, NULL},
    {"logic_high:IRQ/worst_case", PASS, "", "3.184 V", "0.9202 V", "c_u2", "c_r2"},
    {"logic_low:IRQ/worst_case", PASS, "", "0.4 V", "0.5702 V", "c_u2", "c_u3"},
    {"connector:c_j1/1", PASS, "", NULL, NULL, "c_j1", NULL},
    {"sequence:input-first/worst_case", PASS, "", "0.5 ms", "0.4 ms", "", NULL},
    {"sequence:logic-before-sensors/worst_case", PASS, "", "0 ms", "0 ms", "", NULL}};

static void test_nominal(TestState *state)
{
    char path[CP_PATH_CAP] = {0};
    check_cond(state, cp_path_join(path, "fixtures/rails", g_names[MODEL]),
               "nominal", "path");
    CpStatus status = cp_rail_check_run(path, NULL, &g_run);
    check_cond(state, (bool)(status == CP_STATUS_OK), "nominal",
               g_run.error.error.reason);
    check_cond(state, (bool)(g_run.check.ok && g_run.check.complete),
               "nominal", "not complete");
    check_cond(state, (bool)(g_run.check.counts.pass == 77U
                             && g_run.check.counts.not_applicable == 5U
                             && g_run.check.result_count == 82U),
               "nominal", "counts");
    for (size_t i = 0U; i < sizeof g_nominal / sizeof g_nominal[0]; ++i) {
        expect_result(state, "nominal", &g_run.check, &g_nominal[i]);
    }
}

/* Rules */

typedef struct {
    const char *label;
    Edit edits[MAX_EDITS];
    Expected expected;
} Rule;

/* The exclusion of the fixture, and a place for one more. */
#define NO_EXCLUSION {MODEL, "\"requirement\": \"THM-01\"", "", NULL}
#define EXCLUDE(item) {MODEL, "\"out_of_scope\"", "[", "[{" item ", \"reason\": \"x\"}, "}
#define BOTH "\"cases\": [\"nominal\", \"worst_case\"]"
#define CONVERTER {MODEL, "\"id\": \"ldo\"", "\"linear\",", "\"switching\", \"efficiency\": {" BOTH ", \"min\": 0.9, \"evidence\": \"x\"},"}
#define FIT_R9 {PLAN, "\"c_r9\"", "false", "true"}
#define PARTS_R9(member) {MODEL, "\"loads\": [", "[", "[{\"id\": \"r9\", \"components\": [\"c_r9\"], \"pins\": [\"1\"], " member "}, "}
/* A pin type for a pin without an internal connection. */
#define GND_TYPE(type) {CONTROLLER, "\"GND\"", "power_in", type}, \
    {CONTROLLER, "\"GND\"", "\"no_connect\": false", "\"no_connect\": true"}
/* An input with each number. pin and supply are pins of one component. */
#define PORT_OF(components, pin, supply) "[{\"id\": \"tied\", \"components\": [" components "], \"pins\": [\"" pin "\"], \"role\": \"input\", \"supply_pin\": \"" supply "\", " \
    "\"vih\": {" BOTH ", \"of_supply\": 0.7, \"min\": 0, \"unit\": \"V\", \"evidence\": \"x\"}, " \
    "\"vil\": {" BOTH ", \"of_supply\": 0.3, \"max\": 0, \"unit\": \"V\", \"evidence\": \"x\"}, " \
    "\"input_max\": {" BOTH ", \"of_supply\": 1, \"max\": 0.3, \"unit\": \"V\", \"evidence\": \"x\"}, " \
    "\"unpowered_max\": {" BOTH ", \"max\": 3.6, \"unit\": \"V\", \"evidence\": \"x\"}, \"evidence\": \"x\"}, "
#define NEW_LOAD "{\"id\": \"cable\", \"components\": [\"c_j1\"], \"pins\": [\"3\"], \"no_load\": \"test\"}, "

static const Rule g_rules[] = {
    /* Limits */
    {"supply low", {{SENSOR, "supply voltage", "2.7", "3.25"}},
     {"supply:sensors/c_u3/worst_case", FAIL, "supply_below_minimum", "3.214 V", "-0.036 V", "c_u3", NULL}},
    {"supply high", {{CONTROLLER, "supply voltage", "3.6", "3.3"}},
     {"supply:controller/c_u2/worst_case", FAIL, "supply_above_maximum", "3.366 V", "-0.066 V", "c_u2", NULL}},
    {"dropout", {{MODEL, "\"dropout\"", "300", "1400"}},
     {"dropout:ldo/worst_case", FAIL, "below_dropout", "1.384 V", "-0.016 V", "c_u1", NULL}},
    {"requirement voltage", {{REQUIREMENTS, "PWR-01", "3.135", "3.25"}},
     {"requirement:PWR-01/worst_case", FAIL, "outside_requirement", "3.234 V", "-0.016 V", "", NULL}},
    {"requirement load", {{REQUIREMENTS, "\"worst_case\"", "\"max\": 200", "\"max\": 310"}},
     {"requirement_load:PWR-01/load/worst_case", FAIL, "capacity_below_requirement", "0.3 A", "-0.01 A", "c_u1", NULL}},
    {"capacity requirement", {{REQUIREMENTS, "PWR-02", "\"limits\": {\"max\": {\"value\": 250", "\"limits\": {\"min\": {\"value\": 600"}},
     {"requirement_capacity:PWR-02/worst_case", FAIL, "capacity_below_requirement", "0.5 A", "-0.1 A", "c_j1", NULL}},
    {"return overload", {{MODEL, "\"returns\"", "\"min\": 2", "\"min\": 0.15"}},
     {"return:GND/worst_case/continuous", FAIL, "over_capacity", "0.151 A", "-0.001 A", "", "c_j1"}},
    {"all peaks coincide", {{MODEL, "\"PWR-01\"", "one_at_a_time", "all_coincide"}},
     {"rail:V3V3/worst_case/peak", PASS, "", "0.242 A", "0.108 A", "c_u1", "c_u2"}},
    /* 0.146 A * 3.366 V / 4.75 V = 0.103460210526... A, rounded up. Divided by
     * 0.9 it is 0.114955789474... A, rounded up, plus 0.005 A. */
    {"converter", {{MODEL, "\"id\": \"ldo\"", "\"linear\",", "\"switching\", \"efficiency\": {\"cases\": [\"nominal\", \"worst_case\"], \"min\": 0.9, \"evidence\": \"x\"},"}},
     {"rail:V5/worst_case/continuous", PASS, "", "0.119955789475 A", "0.380044210525 A", "c_j1", "c_u1"}},
    {"switch", {{MODEL, "\"id\": \"filter\"", "\"pass\",", "\"switch\", \"supply\": {\"cases\": [\"nominal\", \"worst_case\"], \"min\": 3, \"max\": 3.6, \"unit\": \"V\", \"evidence\": \"x\"}, \"quiescent\": {\"cases\": [\"nominal\", \"worst_case\"], \"max\": 1, \"unit\": \"mA\", \"evidence\": \"x\"},"}},
     {"rail:V3V3/worst_case/continuous", PASS, "", "0.147 A", "0.153 A", "c_u1", NULL}},
    {"minimum drop", {{MODEL, "\"drop\"", "\"max\": 20", "\"min\": 10, \"max\": 20"}},
     {"supply:sensors/c_u3/worst_case", PASS, "", "3.356 V", "0.244 V", "c_u3", NULL}},
    /* A value at its limit passes, and one more step of the input fails. */
    {"return at its limit", {{MODEL, "\"returns\"", "\"min\": 2", "\"min\": 0.151"}},
     {"return:GND/worst_case/continuous", PASS, "", "0.151 A", "0 A", "", "c_j1"}},
    {"return above its limit", {{MODEL, "\"returns\"", "\"min\": 2", "\"min\": 0.150999"}},
     {"return:GND/worst_case/continuous", FAIL, "over_capacity", "0.151 A", "-0.000001 A", "", "c_j1"}},
    {"rail at its limit", {{MODEL, "\"id\": \"ldo\"", "\"min\": 300", "\"min\": 146"}},
     {"rail:V3V3/worst_case/continuous", PASS, "", "0.146 A", "0 A", "c_u1", "c_u2"}},
    {"rail above its limit", {{MODEL, "\"id\": \"ldo\"", "\"min\": 300", "\"min\": 145.999"}},
     {"rail:V3V3/worst_case/continuous", FAIL, "over_capacity", "0.146 A", "-0.000001 A", "c_u1", "c_u2"}},
    {"supply at its limit", {{CONTROLLER, "supply voltage", "3.6", "3.366"}},
     {"supply:controller/c_u2/worst_case", PASS, "", "3.366 V", "0 V", "c_u2", NULL}},
    {"dropout at its limit", {{MODEL, "\"dropout\"", "300", "1384"}},
     {"dropout:ldo/worst_case", PASS, "", "1.384 V", "0 V", "c_u1", NULL}},
    {"high level at its limit", {{MODEL, "\"host-tx\"", "\"min\": 2.4", "\"min\": 2.3562"}},
     {"logic_high:HOST_TX/worst_case", PASS, "", "2.3562 V", "0 V", "c_u2", "c_j1"}},
    {"high level below its limit", {{MODEL, "\"host-tx\"", "\"min\": 2.4", "\"min\": 2.356199"}},
     {"logic_high:HOST_TX/worst_case", FAIL, "high_below_threshold", "2.356199 V", "-0.000001 V", "c_u2", "c_j1"}},
    {"low level at its limit", {{MODEL, "\"host-tx\"", "\"max\": 0.4", "\"max\": 0.9702"}},
     {"logic_low:HOST_TX/worst_case", PASS, "", "0.9702 V", "0 V", "c_u2", "c_j1"}},
    {"low level above its limit", {{MODEL, "\"host-tx\"", "\"max\": 0.4", "\"max\": 0.970201"}},
     {"logic_low:HOST_TX/worst_case", FAIL, "low_above_threshold", "0.970201 V", "-0.000001 V", "c_u2", "c_j1"}},
    {"input at its limit", {{MODEL, "\"host-tx\"", "\"max\": 3.3", "\"max\": 3.534"}},
     {"input_limit:HOST_TX/worst_case", PASS, "", "3.534 V", "0 V", "c_u2", "c_j1"}},
    {"back power at its limit", {{MODEL, "\"controller-rx\"", "\"max\": 3.6", "\"max\": 3.3"}},
     {"back_power:HOST_TX/worst_case", PASS, "", "3.3 V", "0 V", "c_u2", "c_j1"}},
    {"back power above its limit", {{MODEL, "\"controller-rx\"", "\"max\": 3.6", "\"max\": 3.299999"}},
     {"back_power:HOST_TX/worst_case", FAIL, "back_power", "3.3 V", "-0.000001 V", "c_u2", "c_j1"}},
    {"early rail", {{MODEL, "\"input-first\"", "\"min\": 0.1", "\"min\": 0.500001"}},
     {"sequence:input-first/worst_case", FAIL, "sequence_order", "0.5 ms", "-0.000001 ms", "", NULL}},
    /* Drivers and levels */
    {"contention", {{MODEL, "\"sensor-int\"", "open_drain", "output"}, {SENSOR, "INT", "open_collector", "output"}},
     {"drive:IRQ", FAIL, "output_contention", NULL, NULL, "c_u3", "c_u4"}},
    {"no pull-up", {{PLAN, "\"c_r2\"", "true", "false"}},
     {"drive:IRQ", FAIL, "missing_pull_up", NULL, NULL, "c_u3", "c_u4"}},
    {"no high level", {{PLAN, "\"c_r2\"", "true", "false"}},
     {"logic_high:IRQ/nominal", OPEN, "no_driver", NULL, NULL, NULL, NULL}},
    {"low level", {{MODEL, "\"host-tx\"", "\"max\": 0.4", "\"max\": 1.1"}},
     {"logic_low:HOST_TX/worst_case", FAIL, "low_above_threshold", "1.1 V", "-0.1298 V", "c_u2", "c_j1"}},
    {"input limit", {{MODEL, "\"host-tx\"", "\"max\": 3.3", "\"max\": 3.6"}},
     {"input_limit:HOST_TX/worst_case", FAIL, "input_above_limit", "3.6 V", "-0.066 V", "c_u2", "c_j1"}},
    {"pull-up domain", {{CIRCUIT, "\"t_r1_1\"", "n_v3v3", "n_v5"}},
     {"input_limit:SDA/worst_case", FAIL, "pull_up_domain", "5.25 V", "-1.736 V", "c_u3", "c_r1"}},
    {"pull-up without power", {{CIRCUIT, "\"t_r1_1\"", "n_v3v3", "n_v5"}},
     {"back_power:SDA/worst_case", OPEN, "absolute_maximum_only", NULL, NULL, NULL, NULL}},
    {"driver reaches its supply", {{MODEL, "\"controller-sda\"", "\"open_drain_io\",", "\"bidirectional\", \"voh\": {\"cases\": [\"nominal\", \"worst_case\"], \"min\": 2.9, \"unit\": \"V\", \"evidence\": \"x\"},"},
                                   {MODEL, "\"net\": \"SDA\"", ",", ", \"exclusive\": \"One master\","}},
     {"logic_high:SDA/worst_case", PASS, "", "2.9 V", "0.5438 V", "c_u3", "c_u2"}},
    {"input that states no load", {{MODEL, "\"controller-rx\"", "", NULL}, {MODEL, "\"loads\": [", "[", "[{\"id\": \"rx\", \"components\": [\"c_u2\"], \"pins\": [\"4\"], \"no_load\": \"x\"}, "}},
     {"drive:HOST_TX", OPEN, "undeclared_port", NULL, NULL, NULL, NULL}},
    {"no driver", {{MODEL, "\"host-tx\"", "\"output\"", "\"input\""}},
     {"drive:HOST_TX", OPEN, "no_driver", NULL, NULL, NULL, NULL}},
    {"back-power without a driver", {{MODEL, "\"host-tx\"", "\"output\"", "\"input\""}},
     {"back_power:HOST_TX/worst_case", OPEN, "no_driver", NULL, NULL, NULL, NULL}},
    {"no receiver", {{PLAN, "\"c_u2\"", "true", "false"}},
     {"drive:HOST_TX", OPEN, "no_receiver", NULL, NULL, NULL, NULL}},
    {"shared drive", {{MODEL, "\"sensor-sda\"", "open_drain_io", "bidirectional"}},
     {"drive:SDA", OPEN, "exclusive_drive_not_stated", NULL, NULL, NULL, NULL}},
    {"exclusive drive", {{MODEL, "\"sensor-sda\"", "open_drain_io", "bidirectional"},
                         {MODEL, "\"net\": \"SDA\"", ",", ", \"exclusive\": \"One master\","}},
     {"drive:SDA", PASS, "", NULL, NULL, NULL, NULL}},
    {"no supply pin", {{MODEL, "\"sda-high\"", "\"supply_pin\": \"1\",", ""}},
     {"logic_high:SDA/nominal", OPEN, "missing_supply_pin", NULL, NULL, NULL, NULL}},
    /* Sequences and connectors */
    {"late rail", {{MODEL, "\"input-first\"", "\"max\": 5", "\"max\": 1.5"}},
     {"sequence:input-first/worst_case", FAIL, "sequence_late", "2 ms", "-0.5 ms", "", NULL}},
    {"no common start", {{MODEL, "\"PWR-01\"", "\"ready_after\": \"V5\",", ""}},
     {"sequence:input-first/nominal", OPEN, "no_common_start", NULL, NULL, NULL, NULL}},
    {"wrong net", {{CIRCUIT, "\"t_j1_3\"", "n_host_tx", "n_v5"}},
     {"connector:c_j1/3", FAIL, "wrong_net", NULL, NULL, "c_j1", NULL}},
    {"driver on a rail", {{CIRCUIT, "\"t_j1_3\"", "n_host_tx", "n_v5"}},
     {"drive:V5", FAIL, "output_on_rail", NULL, NULL, "c_j1", NULL}},
    {"contact role", {{MODEL, "\"mating_part\"", "\"signal_in\"", "\"signal_out\""}},
     {"connector:c_j1/3", FAIL, "wrong_contact_role", NULL, NULL, "c_j1", NULL}},
    {"two supplies", {{CIRCUIT, "\"t_j1_3\"", "n_host_tx", "n_v3v3"},
                      {MODEL, "\"loads\": [", "{", NEW_LOAD "{"},
                      {MODEL, "\"mating_part\"", "\"net\": \"HOST_TX\"", "\"net\": \"V3V3\""},
                      {MODEL, "\"mating_part\"", "\"signal_in\"", "\"power_out\""},
                      {MODEL, "\"mating_part\"", "\"signal_out\"", "\"power_out\""}},
     {"connector:c_j1/3", FAIL, "source_against_source", NULL, NULL, "c_j1", NULL}},
    {"mating role", {{MODEL, "\"mating_part\"", "\"signal_out\"", "\"signal_in\""}},
     {"connector:c_j1/3", FAIL, "mate_role_mismatch", NULL, NULL, "c_j1", NULL}},
    {"mating pin", {{MODEL, "\"mating_part\"", "\"mate_pin\": \"4\"", "\"mate_pin\": \"2\""}},
     {"connector:c_j1/4", FAIL, "duplicate_mate_pin", NULL, NULL, "c_j1", NULL}},
    {"no contact", {{MODEL, "\"mate_pin\": \"4\"", "", NULL}},
     {"connector:c_j1/4", OPEN, "undeclared_contact", NULL, NULL, NULL, NULL}},
    {"no connector", {{MODEL, "\"mating_part\"", "", NULL}},
     {"scope:connector/host", OPEN, "undeclared_connector", NULL, NULL, NULL, NULL}},
    /* Numbers and evidence */
    {"placeholder evidence", {{MODEL, "Firmware note", "Firmware note: the sensors measure while the controller waits", "TBD"}},
     {"rail:V3V3/nominal/continuous", OPEN, "missing_evidence", NULL, NULL, NULL, NULL}},
    {"no evidence for a number", {{MODEL, "Controller page 23", "Controller page 23", ""}},
     {"rail:V3V3/nominal/startup", OPEN, "missing_evidence", NULL, NULL, NULL, NULL}},
    {"no number for a case", {{MODEL, "\"id\": \"sensors\"", "\"startup\": {\"cases\": [\"nominal\", \"worst_case\"]", "\"startup\": {\"cases\": [\"nominal\"]"}},
     {"rail:V3V3A/worst_case/startup", OPEN, "missing_number", NULL, NULL, NULL, NULL}},
    {"wrong bound", {{MODEL, "\"id\": \"host\"", "\"min\": 500", "\"max\": 500"}},
     {"rail:V5/nominal/continuous", OPEN, "missing_bound", NULL, NULL, NULL, NULL}},
    {"no such rating", {{MODEL, "\"id\": \"controller\"", "supply voltage", "supply potential"}},
     {"supply:controller/c_u2/nominal", OPEN, "missing_rating", NULL, NULL, NULL, NULL}},
    {"other conditions", {{MODEL, "\"id\": \"controller\"", "-40 to 85 degC", "25 degC"}},
     {"supply:controller/c_u2/nominal", OPEN, "absolute_maximum_only", NULL, NULL, NULL, NULL}},
    {"copied absolute maximum", {{MODEL, "\"id\": \"controller\"", "\"rating\": {\"parameter\": \"supply voltage\", \"conditions\": \"-40 to 85 degC\"}", "\"min\": 3, \"max\": 4, \"unit\": \"V\", \"evidence\": \"x\""}},
     {"supply:controller/c_u2/nominal", OPEN, "absolute_maximum_only", NULL, NULL, NULL, NULL}},
    {"no operating limit", {{MODEL, "\"id\": \"controller\"", "[\"nominal\", \"worst_case\"]", "[\"nominal\"]"}},
     {"supply:controller/c_u2/worst_case", OPEN, "absolute_maximum_only", NULL, NULL, NULL, NULL}},
    {"rating against a number", {{MODEL, "\"id\": \"controller\"", "\"rating\"", "\"max\": 3.7, \"unit\": \"V\", \"rating\""}},
     {"supply:controller/c_u2/nominal", OPEN, "conflicting_sources", NULL, NULL, NULL, NULL}},
    {"two numbers for a case", {{MODEL, "\"id\": \"sensors\"", "\"cases\": [\"nominal\"], \"max\": 8", "\"cases\": [\"nominal\", \"worst_case\"], \"max\": 8"}},
     {"rail:V3V3A/worst_case/continuous", OPEN, "conflicting_sources", NULL, NULL, NULL, NULL}},
    {"incomplete record", {{HEADER, "pin_evidence", "Page 2, table 1", "TBD"}},
     {"scope:component/c_j1", OPEN, "incomplete_part_record", NULL, NULL, NULL, NULL}},
    {"incomplete record of a source", {{HEADER, "pin_evidence", "Page 2, table 1", "TBD"}},
     {"rail:V5/nominal/continuous", OPEN, "incomplete_part_record", NULL, NULL, NULL, NULL}},
    {"other part number", {{CIRCUIT, "CPT-FB-600", "CPT-FB-600", "CPT-FB-601"}},
     {"scope:component/c_fb1", OPEN, "part_number_conflict", NULL, NULL, NULL, NULL}},
    {"stated part number override", {{CIRCUIT, "CPT-FB-600", "CPT-FB-600", "CPT-FB-601"},
        {PLAN, "\"c_fb1\"", "\"fitted\"", "\"overrides\": [{\"field\": \"manufacturer_part_number\", \"circuit\": \"CPT-FB-601\", \"reason\": \"x\"}], \"fitted\""}},
     {"rail:V3V3A/nominal/continuous", PASS, "", NULL, NULL, NULL, NULL}},
    {"pin role", {{MODEL, "\"controller-rx\"", "\"input\"", "\"output\""}},
     {"drive:HOST_TX", OPEN, "pin_role_conflict", NULL, NULL, NULL, NULL}},
    {"source pin role", {{REGULATOR, "VOUT", "power_out", "power_in"}},
     {"rail:V3V3/nominal/continuous", OPEN, "pin_role_conflict", NULL, NULL, NULL, NULL}},
    {"peak below continuous", {{MODEL, "\"id\": \"sensors\"", "\"max\": 30", "\"max\": 10"}},
     {"rail:V3V3A/worst_case/peak", OPEN, "peak_below_continuous", NULL, NULL, NULL, NULL}},
    {"overflow", {{MODEL, "\"id\": \"sensors\"", "\"max\": 12, \"unit\": \"mA\"", "\"max\": 9000000, \"unit\": \"A\""}},
     {"rail:V3V3A/worst_case/continuous", OPEN, "value_overflow", NULL, NULL, NULL, NULL}},
    {"polarity", {{MODEL, "\"id\": \"ldo\"", "\"value\": 3.3", "\"value\": -3.3"}},
     {"supply:sensors/c_u3/nominal", OPEN, "unsupported_polarity", NULL, NULL, NULL, NULL}},
    /* Connections */
    {"open pin", {{CIRCUIT, "\"t_u2_2\"", "", NULL}},
     {"supply:controller/c_u2/nominal", OPEN, "open_pin", NULL, NULL, NULL, NULL}},
    {"split pins", {{CIRCUIT, "\"t_u2_2\"", "n_v3v3", "n_v3v3a"}},
     {"rail:V3V3A/nominal/continuous", OPEN, "split_pins", NULL, NULL, NULL, NULL}},
    {"load on a signal", {{MODEL, "\"id\": \"controller\"", "[\"1\", \"2\"]", "[\"4\"]"}},
     {"supply:controller/c_u2/nominal", OPEN, "not_on_rail", NULL, NULL, NULL, NULL}},
    {"undeclared load", {{MODEL, "\"id\": \"controller\"", "[\"1\", \"2\"]", "[\"1\"]"}},
     {"rail:V3V3/nominal/continuous", OPEN, "undeclared_load", NULL, NULL, NULL, NULL}},
    {"fitted resistor", {{PLAN, "\"c_r9\"", "false", "true"}},
     {"rail:V3V3/worst_case/continuous", OPEN, "undeclared_load", NULL, NULL, NULL, NULL}},
    {"no load", {{PLAN, "\"c_u3\"", "true", "false"}, {PLAN, "\"c_u4\"", "true", "false"}},
     {"rail:V3V3A/nominal/continuous", OPEN, "no_declared_load", NULL, NULL, NULL, NULL}},
    {"one sensor", {{PLAN, "\"c_u3\"", "true", "false"}},
     {"rail:V3V3/worst_case/continuous", PASS, "", "0.134 A", "0.166 A", "c_u1", "c_u2"}},
    {"no source", {{PLAN, "\"c_fb1\"", "true", "false"}},
     {"rail:V3V3A/nominal/continuous", OPEN, "no_source", NULL, NULL, NULL, NULL}},
    {"two sources", {{CIRCUIT, "\"t_fb1_2\"", "n_v3v3a", "n_v3v3"}},
     {"rail:V3V3/nominal/continuous", OPEN, "multiple_sources", NULL, NULL, NULL, NULL}},
    {"cycle", {{CIRCUIT, "\"t_u1_1\"", "n_v5", "n_v3v3a"}},
     {"rail:V3V3/nominal/continuous", OPEN, "source_cycle", NULL, NULL, NULL, NULL}},
    {"undeclared return", {{MODEL, "\"net\": \"V3V3A\"", "\"GND\"", "\"SDA\""}},
     {"rail:V3V3A/nominal/continuous", OPEN, "undeclared_return", NULL, NULL, NULL, NULL}},
    {"empty return", {{MODEL, "\"net\": \"V3V3A\"", "\"GND\"", "\"SDA\""}, {MODEL, "\"net\": \"V3V3\"", "\"GND\"", "\"SDA\""}, {MODEL, "\"net\": \"V5\"", "\"GND\"", "\"SDA\""}},
     {"return:GND/nominal/continuous", OPEN, "no_return_current", NULL, NULL, NULL, NULL}},
    /* An input that is tied to a rail or to a return */
    {"tied high", {{CIRCUIT, "\"t_u2_6\"", "n_irq", "n_v3v3"}},
     {"logic_high:V3V3/worst_case", PASS, "", "3.234 V", "0.9702 V", "c_u2", NULL}},
    {"tied low", {{CIRCUIT, "\"t_u2_6\"", "n_irq", "n_gnd"}},
     {"logic_low:GND/worst_case", PASS, "", "0 V", "0.9702 V", "c_u2", NULL}},
    {"tied to a higher rail", {{CIRCUIT, "\"t_u2_6\"", "n_irq", "n_v5"}},
     {"input_limit:V5/worst_case", FAIL, "input_above_limit", "5.25 V", "-1.716 V", "c_u2", NULL}},
    {"tied to a rail that is present first", {{CIRCUIT, "\"t_u2_6\"", "n_irq", "n_v5"}},
     {"back_power:V5/worst_case", OPEN, "absolute_maximum_only", NULL, NULL, NULL, NULL}},
    {"one tri-state driver", {{MODEL, "\"host-tx\"", "\"output\"", "\"tri_state\""}},
     {"drive:HOST_TX", PASS, "", NULL, NULL, NULL, NULL}},
    /* Returns, inputs and converters */
    {"return without a number", {{MODEL, "\"returns\"", "\"startup\": {\n        \"cases\": [\"nominal\", \"worst_case\"]", "\"startup\": {\"cases\": [\"nominal\"]"}},
     {"return:GND/worst_case/startup", OPEN, "missing_number", NULL, NULL, NULL, NULL}},
    {"second return", {{MODEL, "\"net\": \"SDA\"", "", NULL},
        {MODEL, "\"net\": \"V3V3A\"", "\"GND\"", "\"SDA\""},
        {MODEL, "\"returns\"", "[", "[{\"net\": \"SDA\", \"continuous\": {\"cases\": [\"nominal\", \"worst_case\"], \"min\": 0.02, \"unit\": \"A\", \"evidence\": \"x\"}},"}},
     {"return:SDA/worst_case/continuous", FAIL, "over_capacity", "0.024 A", "-0.004 A", "", "c_fb1"}},
    {"regulator input on a signal", {{CIRCUIT, "\"t_u1_1\"", "n_v5", "n_sda"}},
     {"supply:ldo/c_u1/nominal", OPEN, "not_on_rail", NULL, NULL, NULL, NULL}},
    {"filter input on a signal", {{CIRCUIT, "\"t_fb1_1\"", "n_v3v3", "n_sda"}},
     {"supply:sensors/c_u3/nominal", OPEN, "not_on_rail", NULL, NULL, NULL, NULL}},
    {"open source pin", {{CIRCUIT, "\"t_fb1_2\"", "", NULL}},
     {"rail:V3V3A/nominal/continuous", OPEN, "no_source", NULL, NULL, NULL, NULL}},
    {"converter with a negative input", {{MODEL, "\"id\": \"ldo\"", "\"linear\",", "\"switching\", \"efficiency\": {\"cases\": [\"nominal\", \"worst_case\"], \"min\": 0.9, \"evidence\": \"x\"},"},
        {MODEL, "\"id\": \"host\"", "\"value\": 5", "\"value\": -5"}},
     {"rail:V5/nominal/continuous", OPEN, "unsupported_polarity", NULL, NULL, NULL, NULL}},
    {"converter overflow", {{MODEL, "\"id\": \"ldo\"", "\"linear\",", "\"switching\", \"efficiency\": {\"cases\": [\"nominal\", \"worst_case\"], \"min\": 0.000001, \"evidence\": \"x\"},"},
        {MODEL, "\"id\": \"sensors\"", "\"max\": 12, \"unit\": \"mA\"", "\"max\": 100, \"unit\": \"A\""}},
     {"rail:V5/worst_case/continuous", OPEN, "value_overflow", NULL, NULL, NULL, NULL}},
    {"start events in a circle", {{MODEL, "\"net\": \"V5\"", "\"return\"", "\"ready_after\": \"V3V3\", \"ready\": {\"cases\": [\"nominal\", \"worst_case\"], \"min\": 0, \"max\": 1, \"unit\": \"ms\", \"evidence\": \"x\"}, \"return\""}},
     {"sequence:input-first/nominal", OPEN, "no_common_start", NULL, NULL, NULL, NULL}},
    {"contact without a connection", {{CIRCUIT, "\"t_j1_3\"", "", NULL},
        {MODEL, "\"id\": \"host-tx\"", "", NULL},
        {MODEL, "\"mating_part\"", "\"net\": \"HOST_TX\",\n          \"role\": \"signal_in\"", "\"role\": \"no_connect\""}},
     {"connector:c_j1/3", PASS, "", NULL, NULL, "c_j1", NULL}},
    {"no load mode for a load", {{REQUIREMENTS, "\"worst_case\"", ",\n            {\"name\": \"load_mode\", \"kind\": \"load_mode\", \"mode\": \"continuous\"}", ""}},
     {"requirement_load:PWR-01/load/worst_case", OPEN, "ambiguous_load_mode", NULL, NULL, NULL, NULL}},
    {"no load mode for a current", {{REQUIREMENTS, "\"PWR-02\"", ",\n            {\"name\": \"load_mode\", \"kind\": \"load_mode\", \"mode\": \"continuous\"}", ""}},
     {"requirement:PWR-02/nominal", OPEN, "ambiguous_load_mode", NULL, NULL, NULL, NULL}},
    {"largest rise of a rail behind a filter", {{MODEL, "\"id\": \"sensors\"", "\"max\": 30", "\"max\": 100"}},
     {"rail:V3V3/worst_case/peak", PASS, "", "0.322 A", "0.028 A", "c_u1", "c_fb1"}},
    {"load above the requirement", {{MODEL, "\"id\": \"controller\"", "\"max\": 120", "\"max\": 180"}},
     {"requirement_load:PWR-01/load/worst_case", OPEN, "load_above_requirement", NULL, NULL, NULL, NULL}},
    {"highest level of a driver", {{PLAN, "\"c_r1\"", "true", "false"},
        {MODEL, "\"controller-sda\"", "\"open_drain_io\",", "\"bidirectional\", \"voh\": {\"cases\": [\"nominal\", \"worst_case\"], \"min\": 2.9, \"unit\": \"V\", \"evidence\": \"x\"},"},
        {MODEL, "\"net\": \"SDA\"", ",", ", \"exclusive\": \"One master\","}},
     {"input_limit:SDA/worst_case", PASS, "", "3.366 V", "0.148 V", "c_u3", "c_u2"}},
    {"two rails after one event", {{MODEL, "\"net\": \"V3V3A\"", "\"ready_after\": \"V3V3\"", "\"ready_after\": \"V5\""}},
     {"sequence:logic-before-sensors/worst_case", FAIL, "sequence_order", "-2 ms", "-2 ms", "", NULL}},
    {"late rail after one event", {{MODEL, "\"net\": \"V3V3A\"", "\"ready_after\": \"V3V3\"", "\"ready_after\": \"V5\""},
        {MODEL, "\"net\": \"V3V3A\"", "\"min\": 0,", "\"min\": 3,"},
        {MODEL, "\"net\": \"V3V3A\"", "\"max\": 0.1", "\"max\": 5"},
        {MODEL, "\"logic-before-sensors\"", "\"min\": 0", "\"min\": 0, \"max\": 4"}},
     {"sequence:logic-before-sensors/worst_case", FAIL, "sequence_late", "4.5 ms", "-0.5 ms", "", NULL}},
    {"weak pull-up beside an output", {{CIRCUIT, "\"t_r2_2\"", "n_irq", "n_host_tx"},
        {MODEL, "\"irq-high\"", "\"max\": 50", "\"max\": 1500"}},
     {"logic_high:HOST_TX/worst_case", PASS, "", "2.4 V", "0.0438 V", "c_u2", "c_j1"}},
    /* Requirements and scope */
    {"case of a requirement", {{MODEL, "\"cases\"", "[\"nominal\", \"worst_case\"]", "[\"nominal\"]"}},
     {"requirement:PWR-01/worst_case", OPEN, "case_not_stated", NULL, NULL, NULL, NULL}},
    {"unused requirement", {{MODEL, "\"requirements\": [\"PWR-02\"],", "\"requirements\": [\"PWR-02\"],", ""}},
     {"requirement:PWR-02", OPEN, "no_rail_for_requirement", NULL, NULL, NULL, NULL}},
    {"other measurement", {NO_EXCLUSION, {MODEL, "\"net\": \"SDA\"", ",", ", \"requirements\": [\"THM-01\"],"}},
     {"requirement:THM-01/nominal", OPEN, "measurement_not_compared", NULL, NULL, NULL, NULL}},
    {"power pin on a signal", {{CIRCUIT, "\"t_u4_1\"", "n_v3v3a", "n_sda"}},
     {"scope:net/SDA", OPEN, "undeclared_rail", NULL, NULL, NULL, NULL}},
    {"undeclared port", {{MODEL, "\"sensor-int\"", "[\"c_u3\", \"c_u4\"]", "[\"c_u3\"]"}},
     {"drive:IRQ", OPEN, "undeclared_port", NULL, NULL, NULL, NULL}},
    {"ports without an interface", {{MODEL, "\"net\": \"HOST_TX\"", "", NULL}},
     {"drive:HOST_TX", OPEN, "undeclared_interface", NULL, NULL, NULL, NULL}},
    {"undeclared signal", {{MODEL, "\"net\": \"HOST_TX\"", "", NULL}, {MODEL, "\"id\": \"host-tx\"", "", NULL}, {MODEL, "\"id\": \"controller-rx\"", "", NULL}},
     {"scope:net/HOST_TX", OPEN, "undeclared_interface", NULL, NULL, NULL, NULL}},
    {"excluded signal", {{MODEL, "\"net\": \"HOST_TX\"", "", NULL}, {MODEL, "\"id\": \"host-tx\"", "", NULL}, {MODEL, "\"id\": \"controller-rx\"", "", NULL},
                         EXCLUDE("\"net\": \"HOST_TX\"")},
     {"scope:net/HOST_TX", SKIP, "out_of_scope", NULL, NULL, NULL, NULL}},
    {"requirement of another measurement", {NO_EXCLUSION},
     {"requirement:THM-01", OPEN, "measurement_not_compared", NULL, NULL, NULL, NULL}},
    {"time requirement without a sequence", {{MODEL, "\"requirements\": [\"SEQ-01\"],", "\"requirements\": [\"SEQ-01\"],", ""}},
     {"requirement:SEQ-01", OPEN, "no_rail_for_requirement", NULL, NULL, NULL, NULL}},
    {"no sequence", {{MODEL, "\"input-first\"", "", NULL}, {MODEL, "\"logic-before-sensors\"", "", NULL}},
     {"scope:sequence", OPEN, "sequence_not_stated", NULL, NULL, NULL, NULL}},
    {"excluded sequence", {{MODEL, "\"input-first\"", "", NULL}, {MODEL, "\"logic-before-sensors\"", "", NULL},
                           EXCLUDE("\"check\": \"sequence\"")},
     {"scope:sequence", SKIP, "out_of_scope", NULL, NULL, NULL, NULL}},
    {"one sequence for three rails", {{MODEL, "\"logic-before-sensors\"", "", NULL}},
     {"scope:sequence", OPEN, "sequence_not_stated", NULL, NULL, NULL, NULL}},
    {"one sequence and an exclusion", {{MODEL, "\"logic-before-sensors\"", "", NULL}, EXCLUDE("\"check\": \"sequence\"")},
     {"scope:sequence", SKIP, "out_of_scope", NULL, NULL, NULL, NULL}},
    /* Passive parts on a signal, and pins without a declaration */
    {"passive pin on a signal", {FIT_R9, {CIRCUIT, "\"t_r9_1\"", "n_v3v3", "n_sda"}},
     {"drive:SDA", OPEN, "undeclared_port", NULL, NULL, NULL, NULL}},
    {"stated part on a signal", {FIT_R9, {CIRCUIT, "\"t_r9_1\"", "n_v3v3", "n_sda"}, PARTS_R9("\"no_load\": \"x\"")},
     {"drive:SDA", PASS, "", NULL, NULL, NULL, NULL}},
    {"load on a signal of a passive part", {FIT_R9, {CIRCUIT, "\"t_r9_1\"", "n_v3v3", "n_sda"},
        PARTS_R9("\"continuous\": {" BOTH ", \"max\": 1, \"unit\": \"mA\", \"evidence\": \"x\"}")},
     {"drive:SDA", OPEN, "undeclared_port", NULL, NULL, NULL, NULL}},
    {"net with passive pins only", {{MODEL, "\"net\": \"HOST_TX\"", "", NULL}, {MODEL, "\"id\": \"host-tx\"", "", NULL},
        {MODEL, "\"id\": \"controller-rx\"", "", NULL}, {CIRCUIT, "\"t_u2_4\"", "n_host_tx", "n_sda"}},
     {"scope:net/HOST_TX", OPEN, "undeclared_interface", NULL, NULL, NULL, NULL}},
    {"source output on a signal", {{CIRCUIT, "\"t_fb1_2\"", "n_v3v3a", "n_sda"}},
     {"drive:SDA", OPEN, "undeclared_port", NULL, NULL, NULL, NULL}},
    {"open pin of a port", {{CIRCUIT, "\"t_u2_4\"", "", NULL}},
     {"scope:declaration/port:controller-rx", OPEN, "open_pin", NULL, NULL, NULL, NULL}},
    {"declaration without a result", {{MODEL, "\"loads\": [", "{", "{\"id\": \"cable\", \"components\": [\"c_j1\"], \"pins\": [\"4\"], \"no_load\": \"test\"}, {"}},
     {"scope:declaration/load:cable", OPEN, "unused_declaration", NULL, NULL, NULL, NULL}},
    /* Outputs on a rail or on a return */
    {"open collector on a return", {{CIRCUIT, "\"t_u3_4\"", "n_irq", "n_gnd"}, {MODEL, "\"sensor-int\"", "[\"c_u3\", \"c_u4\"]", "[\"c_u4\"]"}},
     {"scope:net/GND", OPEN, "undeclared_port", NULL, NULL, NULL, NULL}},
    {"output on a return", {{CIRCUIT, "\"t_u3_4\"", "n_irq", "n_gnd"}, {MODEL, "\"sensor-int\"", "[\"c_u3\", \"c_u4\"]", "[\"c_u4\"]"},
        {SENSOR, "INT", "open_collector", "output"}},
     {"drive:GND", FAIL, "output_on_rail", NULL, NULL, "c_u3", ""}},
    {"output on a rail", {{CIRCUIT, "\"t_u3_4\"", "n_irq", "n_v5"}, {MODEL, "\"sensor-int\"", "[\"c_u3\", \"c_u4\"]", "[\"c_u4\"]"},
        {SENSOR, "INT", "open_collector", "output"}},
     {"drive:V5", FAIL, "output_on_rail", NULL, NULL, "c_u3", ""}},
    {"power output on a return", {{CIRCUIT, "\"t_u1_3\"", "n_v3v3", "n_gnd"}},
     {"drive:GND", FAIL, "output_on_rail", NULL, NULL, "c_u1", ""}},
    {"undeclared power output on a return", {{CONTROLLER, "\"GND\"", "power_in", "power_out"}},
     {"scope:net/GND", OPEN, "undeclared_port", NULL, NULL, NULL, NULL}},
    {"unconnected pin on a return", {GND_TYPE("no_connect")},
     {"scope:net/GND", OPEN, "undeclared_port", NULL, NULL, NULL, NULL}},
    {"unconnected pin on a rail", {{CIRCUIT, "\"t_u2_3\"", "n_gnd", "n_v3v3"}, GND_TYPE("no_connect")},
     {"rail:V3V3/nominal/continuous", OPEN, "undeclared_load", NULL, NULL, NULL, NULL}},
    {"unconnected pin on a signal", {{CIRCUIT, "\"t_u2_3\"", "n_gnd", "n_sda"}, GND_TYPE("no_connect")},
     {"drive:SDA", OPEN, "undeclared_port", NULL, NULL, NULL, NULL}},
    {"unconnected pin with a port on a return", {GND_TYPE("no_connect"),
        {MODEL, "\"ports\": [", "[", PORT_OF("\"c_u2\"", "3", "1")}},
     {"logic_low:GND/nominal", OPEN, "pin_role_conflict", NULL, NULL, NULL, NULL}},
    {"free pin on a return", {GND_TYPE("free")},
     {"return:GND/worst_case/continuous", PASS, "", "0.151 A", "1.849 A", "", "c_j1"}},
    {"pull-up to a return", {{CIRCUIT, "\"t_r2_2\"", "n_irq", "n_gnd"}},
     {"drive:GND", FAIL, "output_on_rail", NULL, NULL, "c_r2", ""}},
    /* The type of a pin against its role */
    {"driver as a pull-up", {{RESISTOR, "\"number\": \"2\"", "passive", "output"}},
     {"drive:IRQ", OPEN, "pin_role_conflict", NULL, NULL, NULL, NULL}},
    {"driver as an input", {{CONTROLLER, "\"RX\"", "\"input\"", "\"tri_state\""}},
     {"drive:HOST_TX", OPEN, "pin_role_conflict", NULL, NULL, NULL, NULL}},
    {"push-pull driver as an open drain", {{SENSOR, "INT", "open_collector", "tri_state"}},
     {"drive:IRQ", OPEN, "pin_role_conflict", NULL, NULL, NULL, NULL}},
    {"permanent driver as a tri-state driver", {{SENSOR, "INT", "open_collector", "output"}, {MODEL, "\"sensor-int\"", "open_drain", "tri_state"}},
     {"drive:IRQ", OPEN, "pin_role_conflict", NULL, NULL, NULL, NULL}},
    {"driver as a load", {{CIRCUIT, "\"t_u2_5\"", "n_sda", "n_v3v3"}, {MODEL, "\"id\": \"controller-sda\"", "", NULL},
        {MODEL, "\"id\": \"controller\"", "[\"1\", \"2\"]", "[\"1\", \"2\", \"5\"]"}},
     {"rail:V3V3/nominal/continuous", OPEN, "pin_role_conflict", NULL, NULL, NULL, NULL}},
    /* Numbers that a declaration states */
    {"supply range of a series part", {{MODEL, "\"id\": \"filter\"", "\"pass\",", "\"pass\", \"supply\": {" BOTH ", \"min\": 0, \"max\": 3.3, \"unit\": \"V\", \"evidence\": \"x\"},"}},
     {"supply:filter/c_fb1/worst_case", FAIL, "supply_above_maximum", "3.366 V", "-0.066 V", "c_fb1", NULL}},
    {"number that a series part does not use", {{MODEL, "\"id\": \"filter\"", "\"pass\",", "\"pass\", \"quiescent\": {" BOTH ", \"max\": 90, \"unit\": \"mA\", \"evidence\": \"x\"},"}},
     {"rail:V3V3/nominal/continuous", OPEN, "unused_number", NULL, NULL, NULL, NULL}},
    {"number that a pull-up does not use", {{MODEL, "\"id\": \"irq-high\"", "\"pull_up\",", "\"pull_up\", \"voh\": {" BOTH ", \"min\": 1, \"unit\": \"V\", \"evidence\": \"x\"},"}},
     {"logic_high:IRQ/nominal", OPEN, "unused_number", NULL, NULL, NULL, NULL}},
    {"time of a rail without an event", {{MODEL, "\"net\": \"V3V3A\"", "\"ready_after\": \"V3V3\",", ""}},
     {"rail:V3V3A/nominal/continuous", OPEN, "unused_number", NULL, NULL, NULL, NULL}},
    {"supply range of a part without current for one case", {{MODEL, "\"id\": \"decoupling\"", "\"no_load\"", "\"supply\": {\"cases\": [\"nominal\"], \"max\": 10, \"min\": 0, \"unit\": \"V\", \"evidence\": \"x\"}, \"no_load\""}},
     {"supply:decoupling/c_c1/worst_case", OPEN, "missing_number", NULL, NULL, NULL, NULL}},
    {"supply range of a part without current", {{MODEL, "\"id\": \"decoupling\"", "\"no_load\"", "\"supply\": {" BOTH ", \"max\": 3.3, \"min\": 0, \"unit\": \"V\", \"evidence\": \"x\"}, \"no_load\""}},
     {"supply:decoupling/c_c1/worst_case", FAIL, "supply_above_maximum", "3.366 V", "-0.066 V", "c_c1", NULL}},
    {"dropout of a converter for one case", {CONVERTER, {MODEL, "\"dropout\"", "[\"nominal\", \"worst_case\"]", "[\"nominal\"]"}},
     {"dropout:ldo/worst_case", OPEN, "missing_number", NULL, NULL, NULL, NULL}},
    {"numbers for a case that is not checked", {{MODEL, "\"cases\"", "[\"nominal\", \"worst_case\"]", "[\"nominal\"]"}},
     {"scope:case/worst_case", OPEN, "case_not_stated", NULL, NULL, NULL, NULL}},
    {"case without numbers", {{MODEL, "\"cases\"", "\"worst_case\"]", "\"worst_case\", \"transient\"]"}},
     {"rail:V5/transient/continuous", OPEN, "missing_number", NULL, NULL, NULL, NULL}},
    {"limit above the absolute maximum", {{MODEL, "\"id\": \"controller\"", "\"rating\": {\"parameter\": \"supply voltage\", \"conditions\": \"-40 to 85 degC\"}", "\"min\": 3, \"max\": 4.5, \"unit\": \"V\", \"evidence\": \"x\""}},
     {"supply:controller/c_u2/nominal", OPEN, "absolute_maximum_only", NULL, NULL, NULL, NULL}},
    {"limit below the absolute maximum", {{MODEL, "\"id\": \"controller\"", "\"rating\": {\"parameter\": \"supply voltage\", \"conditions\": \"-40 to 85 degC\"}", "\"min\": 3, \"max\": 3.5, \"unit\": \"V\", \"evidence\": \"x\""}},
     {"supply:controller/c_u2/worst_case", PASS, "", "3.366 V", "0.134 V", "c_u2", NULL}},
    {"limit between an absolute maximum and a recommended rating", {{REGULATOR, "\"absolute_maximum\"", "[", "[{\"parameter\": \"input current\", \"conditions\": \"any\", \"max\": 200, \"unit\": \"mA\", \"evidence\": \"x\"},"}},
     {"rail:V3V3/nominal/continuous", PASS, "", "0.098 A", "0.202 A", "c_u1", NULL}},
    {"capacity of the absolute maximum", {{REGULATOR, "\"absolute_maximum\"", "[", "[{\"parameter\": \"output current\", \"conditions\": \"any\", \"max\": 350, \"unit\": \"mA\", \"evidence\": \"x\"},"}},
     {"rail:V3V3/nominal/peak", OPEN, "absolute_maximum_only", NULL, NULL, NULL, NULL}},
    {"capacity above the absolute maximum", {{REGULATOR, "\"absolute_maximum\"", "[", "[{\"parameter\": \"output current\", \"conditions\": \"any\", \"max\": 340, \"unit\": \"mA\", \"evidence\": \"x\"},"}},
     {"rail:V3V3/nominal/startup", OPEN, "absolute_maximum_only", NULL, NULL, NULL, NULL}},
    {"capacity of the recommended rating", {{REGULATOR, "\"absolute_maximum\"", "[", "[{\"parameter\": \"output current\", \"conditions\": \"any\", \"max\": 300, \"unit\": \"mA\", \"evidence\": \"x\"},"}},
     {"rail:V3V3/nominal/continuous", PASS, "", "0.098 A", "0.202 A", "c_u1", NULL}}};

/* Refusals */

typedef struct {
    Edit edits[MAX_EDITS];
    const char *reason;
} Refusal;

#define VALUE "\"id\": \"host\""

static const Refusal g_refusals[] = {
    /* The document */
    {{{MODEL, "\"schema\"", "rail-model.v1", "rail-model.v2"}}, "unsupported_schema"},
    {{{MODEL, "\"schema\"", "\"copperline.rail-model.v1\"", "1"}}, "malformed_field"},
    {{{MODEL, "\"schema\"", "\"schema\": \"copperline.rail-model.v1\",", ""}}, "missing_field"},
    {{{MODEL, "\"plan\"", "\"plan\": \"board.plan.json\",", ""}}, "missing_field"},
    {{{MODEL, "\"plan\"", "\"plan\"", "\"schema\""}}, "duplicate_field"},
    {{{MODEL, "\"plan\"", "board.plan.json", "../board.plan.json"}}, "invalid_path"},
    {{{MODEL, "\"plan\"", "board.plan.json", "absent.json"}}, "unreadable_input"},
    {{{MODEL, "\"schema\"", "{", "["}, {MODEL, "\"schema\"", "", ""}}, ""},
    {{{MODEL, "\"cases\"", "\"rails\"", "\"tracks\""}}, "unsupported_field"},
    {{{MODEL, "\"cases\"", "[\"nominal\", \"worst_case\"]", "[]"}}, "missing_field"},
    {{{MODEL, "\"cases\"", "[\"nominal\", \"worst_case\"]", "\"nominal\""}}, "malformed_field"},
    {{{MODEL, "\"cases\"", "\"worst_case\"", "\"nominal\""}}, "duplicate_case"},
    {{{MODEL, "\"cases\"", "\"worst_case\"", "\"typical\""}}, "invalid_value"},
    /* Declarations */
    {{{MODEL, "\"rails\"", "\"PWR-02\"", "2"}}, "malformed_field"},
    {{{MODEL, "\"rails\"", "[\"PWR-02\"]", "[]"}}, "missing_field"},
    {{{MODEL, "\"rails\"", "[\"PWR-02\"]", "[\"PWR-02\", \"PWR-02\"]"}}, "duplicate_name"},
    {{{MODEL, "\"rails\"", "all_coincide", "average"}}, "invalid_value"},
    {{{MODEL, "\"rails\"", "\"peak_rule\": \"all_coincide\",", ""}}, "missing_field"},
    {{{MODEL, "\"rails\"", "\"V5\"", "\"V 5\""}}, "invalid_value"},
    {{{MODEL, VALUE, "\"id\": \"host\"", "\"id\": \"ldo\""}}, "duplicate_id"},
    {{{MODEL, VALUE, "\"pins\": [\"1\"]", "\"pins\": [\"1\"], \"input_pins\": [\"2\"]"}}, "conflicting_fields"},
    {{{MODEL, VALUE, "\"pins\"", "\"supply_pin\""}}, "unsupported_field"},
    {{{MODEL, "\"no_load\"", ",", ", \"continuous\": {\"cases\": [\"nominal\"], \"max\": 1, \"unit\": \"A\"},"}}, "conflicting_fields"},
    {{{MODEL, "\"mating_part\"", "\"pin\": \"2\"", "\"pin\": \"1\""}}, "duplicate_pin"},
    {{{MODEL, "\"mating_part\"", "\"net\": \"V5\", ", ""}}, "conflicting_fields"},
    {{{MODEL, "\"mating_part\"", "\"mate_role\": \"power_out\"", "\"mate\": \"power_out\""}}, "unsupported_field"},
    {{{MODEL, "\"mating_part\"", ", \"mate_role\": \"power_out\"", ""}}, "missing_field"},
    {{{MODEL, "\"out_of_scope\"", "[", "[{\"reason\": \"x\"}, "}}, "conflicting_fields"},
    {{{MODEL, "\"out_of_scope\"", "[", "[{\"check\": \"thermal\", \"reason\": \"x\"}, "}}, "conflicting_fields"},
    {{{MODEL, "\"out_of_scope\"", "[", "[{\"net\": \"V5\", \"reason\": \"x\"}, "}}, "duplicate_net"},
    /* Numbers */
    {{{MODEL, VALUE, "\"value\": 5", "\"value\": \"5\""}}, "malformed_field"},
    {{{MODEL, VALUE, "\"value\": 5", "\"value\": 5.0000001"}}, "invalid_number"},
    {{{MODEL, VALUE, "\"value\": 5", "\"value\": 99999999"}}, "invalid_number"},
    {{{MODEL, VALUE, "\"value\": 5", "\"value\": 5, \"min\": 4"}}, "conflicting_fields"},
    {{{MODEL, VALUE, "\"min\": 4.75", "\"min\": 6"}}, "contradictory_range"},
    {{{MODEL, VALUE, "\"unit\": \"V\"", "\"unit\": \"A\""}}, "invalid_unit"},
    {{{MODEL, VALUE, "\"unit\": \"V\"", "\"unit\": \"volt\""}}, "invalid_unit"},
    {{{MODEL, VALUE, "\"unit\": \"V\",", ""}}, "missing_field"},
    {{{MODEL, VALUE, "\"min\": 500", "\"min\": -500"}}, "invalid_value"},
    {{{MODEL, VALUE, "\"min\": 500", "\"of_supply\": 0.5, \"min\": 500"}}, "unsupported_field"},
    {{{MODEL, "\"id\": \"ldo\"", "\"linear\",", "\"switching\", \"efficiency\": {\"cases\": [\"nominal\"], \"min\": 1.1},"}}, "invalid_value"},
    {{{MODEL, "\"id\": \"ldo\"", "\"linear\",", "\"switching\", \"efficiency\": {\"cases\": [\"nominal\"], \"min\": 0.9, \"unit\": \"V\"},"}}, "unsupported_field"},
    {{{MODEL, "\"controller-rx\"", "\"of_supply\": 0.7", "\"of_supply\": 1.7"}}, "invalid_value"},
    {{{MODEL, "\"controller-rx\"", "\"of_supply\": 0.7,", "\"of_supply\": 0.7, \"rating\": {\"parameter\": \"a\", \"conditions\": \"b\"},"}}, "conflicting_fields"},
    {{{MODEL, "\"id\": \"ldo\"", ", \"conditions\": \"full load, -40 to 85 degC\"", ""}}, "missing_field"},
    /* Reviews */
    {{{MODEL, "\"rails\"", "2026-07-31", "2026-17-31"}}, "invalid_date"},
    {{{MODEL, "\"rails\"", "fnv1a64:", "sha256:"}}, "invalid_digest"},
    {{{MODEL, "\"rails\"", "\"reviewer\"", "\"approved_by\""}}, "unsupported_field"},
    /* Names of other sources */
    {{{MODEL, "\"rails\"", "\"V5\"", "\"V7\""}}, "unknown_net"},
    {{{MODEL, "\"rails\"", "\"GND\"", "\"AGND\""}}, "unknown_net"},
    {{{MODEL, "\"rails\"", "\"PWR-02\"", "\"PWR-09\""}}, "unknown_requirement"},
    {{{MODEL, "\"rails\"", "\"PWR-02\"", "\"PWR-01\""}}, "duplicate_requirement"},
    {{{MODEL, "\"rails\"", "\"ready_after\": \"V5\"", "\"ready_after\": \"SDA\""}}, "unknown_rail"},
    {{{MODEL, "\"input-first\"", "\"V5\"", "\"SDA\""}}, "unknown_rail"},
    {{{MODEL, "\"interfaces\"", "\"SDA\"", "\"GND\""}}, "duplicate_net"},
    {{{MODEL, "\"returns\"", "\"net\": \"GND\",", "\"net\": \"GND\", \"joined\": [\"V5\"],"}}, "duplicate_net"},
    {{{MODEL, VALUE, "\"c_j1\"", "\"c_j9\""}}, "unknown_component"},
    {{{MODEL, VALUE, "\"pins\": [\"1\"]", "\"pins\": [\"9\"]"}}, "unknown_pin"},
    {{{MODEL, "\"controller-rx\"", "\"supply_pin\": \"1\"", "\"supply_pin\": \"9\""}}, "unknown_pin"},
    {{{MODEL, "\"mating_part\"", "\"pin\": \"4\"", "\"pin\": \"9\""}}, "unknown_pin"},
    {{{MODEL, "\"id\": \"irq-pull-up\"", "\"c_r2\"", "\"c_r1\""}}, "duplicate_pin"},
    {{{PLAN, "\"schema\"", "schematic-plan.v1", "schematic-plan.v9"}}, "unsupported_schema"},
    {{{PLAN, "\"component\": \"c_c1\"", "", NULL}}, "component_not_in_plan"},
    {{{PLAN, "\"c_r9\"", "\"c_r9\"", "\"c_r8\""}}, "unknown_component"},
    {{{CIRCUIT, "\"source_port\"", "\"source_port\"", "\"source_door\""}}, "unsupported_construct"},
    {{{REQUIREMENTS, "\"schema\"", "requirements/1", "requirements/9"}}, "invalid_schema"},
    {{{SENSOR, "\"schema\"", "part.v1", "part.v9"}}, "unsupported_schema"},
    {{{SENSOR, "\"number\": \"4\"", "\"number\": \"4\"", "\"number\": \"5\""}}, "unknown_pin"},
    {{{CIRCUIT, "\"t_c1_2\"", "", NULL}, {CIRCUIT, "\"source_port_id\": \"p_c1_2\"", "", NULL}}, "missing_pin"}};

static void test_refusals(TestState *state)
{
    for (size_t i = 0U; i < sizeof g_refusals / sizeof g_refusals[0]; ++i) {
        const Refusal *item = &g_refusals[i];
        bool loaded = load_edited(state, item->reason, item->edits);
        const char *found = g_run.error.error.reason;
        check_cond(state, (bool)(!loaded && found[0] != '\0'
                                 && (item->reason[0] == '\0'
                                     || strcmp(found, item->reason) == 0)),
                   item->reason, loaded ? "it was accepted" : found);
        check_cond(state, (bool)(g_run.error.error.status == CP_STATUS_INPUT),
                   item->reason, "status");
    }
}

/* Reviews */

static CpEvidenceState state_of(const char *id)
{
    const CpRailResult *r = find_result(&g_run.check, id);
    return r == NULL ? CP_EVIDENCE_WAIVED : r->state;
}

static void check_review(TestState *state, const char *label, const Edit *edits,
                         const Expected *expected)
{
    check_cond(state, load_edited(state, label, edits), label,
               g_run.error.error.reason);
    cp_rail_evaluate(&g_run.facts, NULL, &g_run.check);
    expect_result(state, label, &g_run.check, expected);
}

static void test_reviews(TestState *state)
{
    static const char id[] = "supply:sensors/c_u3/worst_case";
    static const Edit number[2] = {
        {MODEL, "\"id\": \"sensors\"", "\"max\": 12", "\"max\": 13"}};
    static const Edit name[2] = {
        {MODEL, "\"id\": \"sensors\"", "\"Fixture reviewer\"", "\"TBD\""}};
    static const Edit digest[2] = {
        {MODEL, "\"id\": \"sensors\"", ", \"digest\": \"fnv1a64:", ", \"digest\": \"fnv1a64:0"}};
    static const Edit rating[2] = {{SENSOR, "supply voltage", "2.7", "2.8"}};
    static const Edit other[2] = {{SENSOR, "\"title\"", "synthetic", "test"}};
    static const Edit revision[2] = {{SENSOR, "\"revision\"", "\"A\"", "\"B\""}};
    static const Expected stale = {id, OPEN, "stale_review", NULL, NULL, NULL, NULL};
    static const Expected missing = {id, OPEN, "unreviewed", NULL, NULL, NULL, NULL};
    static const Expected current = {id, PASS, "", NULL, NULL, NULL, NULL};
    check_review(state, "changed number", number, &stale);
    check_cond(state, (bool)(state_of("supply:controller/c_u2/worst_case")
                             == PASS), "changed number", "another result");
    check_review(state, "changed rating", rating, &stale);
    check_review(state, "changed document revision", revision, &stale);
    check_review(state, "no reviewer", name, &missing);
    check_review(state, "document title", other, &current);
    check_cond(state, !load_edited(state, "long digest", digest),
               "long digest", "it was accepted");
}

/* Dependencies */

static void render(const CpRailCheck *check, char out[REPORT_CAP])
{
    CpSink sink;
    /* The report reads the check of the run. */
    if (check != &g_run.check) {
        (void)memcpy(&g_run.check, check, sizeof g_run.check);
    }
    cp_sink_buffer(&sink, out, (size_t)REPORT_CAP - 1U);
    if (!cp_rail_report_write_sink(&g_run, &sink) || cp_sink_overflowed(&sink)) {
        out[0] = '\0';
        return;
    }
    out[sink.len] = '\0';
}

/* The digests of the facts that a result does not use can differ. */
static bool same_result(const CpRailResult *a, const CpRailResult *b)
{
    return (bool)(a->state == b->state && a->reason == b->reason
                  && a->measured == b->measured && a->value == b->value
                  && a->limit == b->limit && a->margin == b->margin
                  && a->trace.assumptions == b->trace.assumptions
                  && a->trace.blocker_count == b->trace.blocker_count
                  && memcmp(&a->limiting, &b->limiting, sizeof a->limiting) == 0
                  && memcmp(&a->counterpart, &b->counterpart,
                            sizeof a->counterpart) == 0);
}

/* All members that the report shows. */
static bool same_check(const CpRailCheck *a, const CpRailCheck *b)
{
    bool same = (bool)(a->result_count == b->result_count && a->ok == b->ok
                       && a->complete == b->complete
                       && memcmp(&a->counts, &b->counts, sizeof a->counts)
                           == 0);
    for (size_t i = 0U; same && i < a->result_count; ++i) {
        const CpRailResult *x = &a->results[i];
        const CpRailResult *y = &b->results[i];
        same = (bool)(same_result(x, y) && strcmp(x->id, y->id) == 0
            && x->point == y->point && x->dimension == y->dimension
            && x->limit_is_minimum == y->limit_is_minimum
            && x->requirements == y->requirements
            && strcmp(x->requirement, y->requirement) == 0
            && memcmp(x->trace.used, y->trace.used, sizeof x->trace.used) == 0
            && memcmp(x->trace.blockers, y->trace.blockers,
                      sizeof x->trace.blockers) == 0);
    }
    return same;
}

/* Evaluate g_old for the originals. */
static void evaluate_originals(TestState *state)
{
    check_cond(state, load_edited(state, "originals", NULL), "originals",
               g_run.error.error.reason);
    accept_reviews();
    cp_rail_evaluate(&g_run.facts, NULL, &g_old);
}

/* Evaluate the edited files two times: all of them, and from g_old. */
static bool evaluate_change(TestState *state, const char *label,
                            const Edit *edits)
{
    bool loaded = load_edited(state, label, edits);
    if (!loaded) {
        return false;
    }
    accept_reviews();
    cp_rail_evaluate(&g_run.facts, NULL, &g_full);
    cp_rail_evaluate(&g_run.facts, &g_old, &g_partial);
    check_cond(state, same_check(&g_full, &g_partial), label,
               "the partial evaluation differs from the full one");
    check_cond(state, (bool)(g_full.evaluated == g_full.result_count
                             && g_partial.evaluated <= g_full.evaluated),
               label, "count of evaluations");
    return true;
}

static bool listed(const char *const *ids, const char *id)
{
    for (size_t i = 0U; ids[i] != NULL; ++i) {
        if (strcmp(ids[i], id) == 0) {
            return true;
        }
    }
    return false;
}

/* The listed results change, and no other result is evaluated again. */
static void expect_changes(TestState *state, const char *label,
                           const Edit *edits, const char *const *ids)
{
    size_t count = 0U;
    if (!evaluate_change(state, label, edits)) {
        check_cond(state, false, label, g_run.error.error.reason);
        return;
    }
    while (ids[count] != NULL) {
        check_cond(state, (bool)(find_result(&g_full, ids[count]) != NULL),
                   label, ids[count]);
        count++;
    }
    for (size_t i = 0U; i < g_full.result_count; ++i) {
        const CpRailResult *now = &g_full.results[i];
        const CpRailResult *before = find_result(&g_old, now->id);
        bool same = (bool)(before != NULL && same_result(before, now));
        check_cond(state, (bool)(same != listed(ids, now->id)), label, now->id);
    }
    check_cond(state, (bool)(g_partial.evaluated == count), label,
               "another result was evaluated again");
}

static void test_dependencies(TestState *state)
{
    static const Edit load[2] = {
        {MODEL, "\"id\": \"controller\"", "\"max\": 120", "\"max\": 130"}};
    static const char *const load_ids[] = {"rail:V5/worst_case/continuous",
        "rail:V5/worst_case/peak", "rail:V3V3/worst_case/continuous",
        "rail:V3V3/worst_case/peak", "return:GND/worst_case/continuous",
        "return:GND/worst_case/peak", "requirement:PWR-02/worst_case",
        "requirement_load:PWR-01/load/worst_case", NULL};
    static const Edit startup[2] = {{MODEL, "\"id\": \"sensors\"",
        "\"max\": 20", "\"max\": 21"}};
    static const char *const startup_ids[] = {"rail:V5/nominal/startup",
        "rail:V5/worst_case/startup", "rail:V3V3/nominal/startup",
        "rail:V3V3/worst_case/startup", "rail:V3V3A/nominal/startup",
        "rail:V3V3A/worst_case/startup", "return:GND/nominal/startup",
        "return:GND/worst_case/startup", NULL};
    static const Edit rating[2] = {{CONTROLLER, "supply voltage", "3.0", "3.1"}};
    static const char *const rating_ids[] = {"supply:controller/c_u2/nominal",
        "supply:controller/c_u2/worst_case", NULL};
    static const Edit level[2] = {
        {MODEL, "\"host-tx\"", "\"max\": 0.4", "\"max\": 0.5"}};
    static const char *const level_ids[] = {"logic_low:HOST_TX/nominal",
        "logic_low:HOST_TX/worst_case", NULL};
    static const char *const none[] = {NULL};
    evaluate_originals(state);
    check_cond(state, (bool)(g_old.evaluated == 82U
                             && g_old.evaluated_figures == 24U),
               "originals", "count of evaluations");
    expect_changes(state, "no change", NULL, none);
    check_cond(state, (bool)(g_partial.evaluated_figures == 0U), "no change",
               "a figure was calculated again");
    /* The load of the requirement does not change with the demand, but its
     * check against the demand does. */
    if (evaluate_change(state, "changed load", load)) {
        size_t count = 0U;
        for (size_t i = 0U; load_ids[i] != NULL; ++i) {
            count++;
        }
        for (size_t i = 0U; i < g_full.result_count; ++i) {
            const char *id = g_full.results[i].id;
            const CpRailResult *before = find_result(&g_old, id);
            bool same = (bool)(before != NULL
                               && same_result(before, &g_full.results[i]));
            check_cond(state, (bool)(same || listed(load_ids, id)),
                       "changed load", id);
        }
        check_cond(state, (bool)(g_partial.evaluated == count),
                   "changed load", "another result was evaluated again");
        check_cond(state, (bool)(g_partial.evaluated_figures == 4U),
                   "changed load", "figures");
    }
    expect_changes(state, "changed startup", startup, startup_ids);
    expect_changes(state, "changed rating", rating, rating_ids);
    expect_changes(state, "changed level", level, level_ids);
    render(&g_full, g_report);
    render(&g_partial, g_other);
    check_cond(state, (bool)(g_report[0] != '\0'
                             && strcmp(g_report, g_other) == 0),
               "changed level", "the reports differ");
}

/* Each rule is a change of the originals, so a partial evaluation must give the
 * results of a full one in both directions: a fact that comes back can be new
 * to the check. One full evaluation of each rule serves the expected result
 * and both comparisons. */
static void test_rules(TestState *state)
{
    evaluate_originals(state);
    (void)memcpy(&g_facts, &g_run.facts, sizeof g_facts);
    for (size_t i = 0U; i < sizeof g_rules / sizeof g_rules[0]; ++i) {
        const Rule *rule = &g_rules[i];
        bool loaded = evaluate_change(state, rule->label, rule->edits);
        check_cond(state, loaded, rule->label, g_run.error.error.reason);
        if (!loaded) {
            continue;
        }
        expect_result(state, rule->label, &g_full, &rule->expected);
        check_cond(state, (bool)(rule->expected.state == PASS
                                 || rule->expected.state == SKIP
                                 || !g_full.ok),
                   rule->label, "the check passes");
        check_cond(state, (bool)(rule->expected.state != OPEN
                                 || !g_full.complete),
                   rule->label, "the check is complete");
        cp_rail_evaluate(&g_facts, &g_full, &g_partial);
        check_cond(state, same_check(&g_old, &g_partial), rule->label,
                   "the partial evaluation of the originals differs");
    }
}

/* Pins and contacts that have a load and no port */

static bool blocks_pin(const char *id, const char *pin)
{
    const CpRailResult *r = find_result(&g_full, id);
    for (size_t i = 0U; r != NULL && i < r->trace.blocker_count
                        && i < (size_t)CP_RAIL_MAX_BLOCKERS; ++i) {
        if (strcmp(cp_rail_code_name(r->trace.blockers[i].code),
                   "undeclared_port") == 0
            && strcmp(r->trace.blockers[i].subject, pin) == 0) {
            return true;
        }
    }
    return false;
}

typedef struct {
    const char *label;
    FileId part;
    const char *number;
    Edit load[2]; /* The load that has the pin. */
    const char *port;
    const char *id;
    const char *component;
    const char *pin;
} TiedPin;

/* The result of a pin without a port. A record with an unspecified type is not
 * complete, so its component is named in place of its pins. */
static bool names_pin(const char *id, const char *component, const char *pin,
                      bool unspecified)
{
    const CpRailResult *r = find_result(&g_full, component);
    return unspecified
        ? (bool)(r != NULL && has_blocker(r, "incomplete_part_record"))
        : blocks_pin(id, pin);
}

/* The type of the pin is the only difference between a check that passes and
 * one that is not complete. */
static void check_tied_pin(TestState *state, const TiedPin *item,
                           const char *type, bool port)
{
    Edit edits[MAX_EDITS] = {{MODEL, NULL, NULL, NULL}};
    size_t count = 0U;
    for (size_t i = 0U; i < 2U && item->load[i].anchor != NULL; ++i) {
        edits[count] = item->load[i];
        count++;
    }
    if (type != NULL) {
        edits[count] = (Edit){item->part, item->number, "\"power_in\"", type};
        count++;
    }
    if (port) {
        edits[count] = (Edit){MODEL, "\"ports\": [", "[", item->port};
    }
    bool loaded = evaluate_change(state, item->label, edits);
    check_cond(state, loaded, item->label, g_run.error.error.reason);
    if (type == NULL) {
        check_cond(state, g_full.ok, item->label, "the control does not pass");
    }
    if (port) {
        check_cond(state, (bool)(find_result(&g_full, item->id) == NULL),
                   item->label, "a pin with a port is not declared");
    }
    bool unspecified = (bool)(type != NULL
                              && strstr(type, "unspecified") != NULL);
    if (type != NULL && port && !unspecified) {
        check_cond(state, (bool)(g_full.ok && g_full.complete), item->label,
                   "a complete port does not pass");
    } else if (type != NULL) {
        check_cond(state, (bool)(!g_full.ok && !g_full.complete), item->label,
                   "the check is complete");
        check_cond(state, names_pin(item->id, item->component, item->pin,
                                    unspecified),
                   item->label, "the pin is not named");
    }
}

#define LOAD_OF(components, pin) {MODEL, "\"loads\": [", "[", "[{\"id\": \"tied\", \"components\": [" components "], \"pins\": [\"" pin "\"], \"no_load\": \"x\"}, "}
#define ONE_SUPPLY_PIN {MODEL, "\"id\": \"controller\"", "[\"1\", \"2\"]", "[\"1\"]"}

static void test_tied_pins(TestState *state)
{
    static const char *const types[] = {"\"input\"", "\"unspecified\"",
                                        "\"no_connect\""};
    static const TiedPin pins[] = {
        {"input in the load of a part", CONTROLLER, "\"number\": \"2\"",
         {{MODEL, NULL, NULL, NULL}}, PORT_OF("\"c_u2\"", "2", "1"),
         "scope:net/V3V3", "scope:component/c_u2", "component:c_u2/2"},
        {"input with no load on a rail", CONTROLLER, "\"number\": \"2\"",
         {ONE_SUPPLY_PIN, LOAD_OF("\"c_u2\"", "2")},
         PORT_OF("\"c_u2\"", "2", "1"),
         "scope:net/V3V3", "scope:component/c_u2", "component:c_u2/2"},
        /* The pins 2 of the sensors are on the return. */
        {"input in a load on a rail and on a return", SENSOR,
         "\"number\": \"2\"",
         {ONE_SUPPLY_PIN, LOAD_OF("\"c_u2\", \"c_u3\", \"c_u4\"", "2")},
         PORT_OF("\"c_u3\", \"c_u4\"", "2", "1"), "scope:net/GND",
         "scope:component/c_u4", "component:c_u4/2"},
        {"input of a source", REGULATOR, "\"number\": \"1\"",
         {{MODEL, NULL, NULL, NULL}}, PORT_OF("\"c_u1\"", "1", "1"),
         "scope:net/V5", "scope:component/c_u1", "component:c_u1/1"}};
    static const Edit marked = {CONTROLLER, "\"number\": \"3\"",
        "\"no_connect\": false", "\"no_connect\": true"};
    static const Edit alone[] = {LOAD_OF("\"c_u2\"", "3"),
        {CONTROLLER, "\"number\": \"3\"", "\"power_in\"", "\"input\""},
        {MODEL, NULL, NULL, NULL}};
    static const Edit unconnected[] = {
        {SENSOR, "\"number\": \"2\"", "\"power_in\"", "\"no_connect\""},
        {SENSOR, "\"number\": \"2\"", "\"no_connect\": false",
         "\"no_connect\": true"},
        {MODEL, NULL, NULL, NULL}};
    evaluate_originals(state);
    for (size_t i = 0U; i < sizeof pins / sizeof pins[0]; ++i) {
        check_tied_pin(state, &pins[i], NULL, false);
        for (size_t k = 0U; k < 2U; ++k) {
            check_tied_pin(state, &pins[i], types[k], false);
            check_tied_pin(state, &pins[i], types[k], true);
        }
    }
    check_cond(state, evaluate_change(state, "unconnected pins", unconnected),
               "unconnected pins", g_run.error.error.reason);
    check_cond(state, (bool)(!g_full.ok && !g_full.complete
                             && blocks_pin("scope:net/GND", "component:c_u3/2")
                             && blocks_pin("scope:net/GND", "component:c_u4/2")),
               "unconnected pins", "a pin is not named");
    /* A load that is only on a return has no result of its own. */
    for (size_t k = 0U; k < sizeof types / sizeof types[0]; ++k) {
        Edit edits[4] = {alone[0], alone[1], alone[2], alone[2]};
        edits[1].with = types[k];
        edits[2] = k == 2U ? marked : alone[2];
        check_cond(state, evaluate_change(state, "input on a return", edits),
                   "input on a return", g_run.error.error.reason);
        check_cond(state, (bool)(!g_full.complete
            && names_pin("scope:net/GND", "scope:component/c_u2",
                         "component:c_u2/3", (bool)(k == 1U))),
                   "input on a return", "the pin is not named");
    }
}

/* Numbers without a comparison */

typedef struct {
    const char *label;
    Edit setup[6];
    size_t count;
    Edit silent;   /* It changes a number that no rule compares. */
    Edit compared; /* The control: a number of the same declaration or net. */
} SilentNumber;

/* The document lists each number that a complete check does not compare. */
static void test_silent_numbers(TestState *state)
{
#define TIED_INPUT(part, components, pin, supply) \
    {part, "\"number\": \"" pin "\"", "\"power_in\"", "\"input\""}, \
    {MODEL, "\"ports\": [", "[", PORT_OF(components, pin, supply)}
#define LINE "\n        "
#define SENSOR_INPUTS {MODEL, "\"sensor-sda\"", "\"open_drain_io\"", "\"input\""}, \
    {MODEL, "\"sensor-sda\"", "\"vol\": {" BOTH ", \"max\": 0.4, \"unit\": \"V\", \"evidence\": \"Sensor page 8\"},", ""}
#define ONE_DRIVER SENSOR_INPUTS, {PLAN, "\"c_r1\"", "true", "false"}, \
    {MODEL, "\"controller-sda\"", "\"open_drain_io\",", "\"bidirectional\", \"voh\": {" BOTH ", \"min\": 2.9, \"unit\": \"V\", \"evidence\": \"x\"},"}
#define IN_PORT(id, slot, find, with) {MODEL, "\"id\": \"" id "\"", "\"" slot "\": {" BOTH ", " find, "\"" slot "\": {" BOTH ", " with}
#define OF_FILE(id, slot, find, with) {MODEL, "\"id\": \"" id "\"", "\"" slot "\": {" LINE BOTH "," LINE find, "\"" slot "\": {" BOTH ", " with}
#define FILE_HIGH "\"of_supply\": 0.7," LINE "\"min\": 0"
#define FILE_LOW "\"of_supply\": 0.3," LINE "\"max\": 0"
#define FILE_TOP "\"of_supply\": 1," LINE "\"max\": 0.3"
#define HIGH "\"of_supply\": 0.7, \"min\": 0"
#define LOW "\"of_supply\": 0.3, \"max\": 0"
#define TOP "\"of_supply\": 1, \"max\": 0.3"
#define VOLTS(slot, bound) "\"" slot "\": {" BOTH ", " bound ", \"unit\": \"V\", \"evidence\": \"x\"}, "
#define R9_ON_HOST FIT_R9, {CIRCUIT, "\"t_r9_2\"", "n_gnd", "n_host_tx"}
#define R9_PULL_UP R9_ON_HOST, PARTS_R9("\"supply\": {" BOTH ", \"min\": 0, \"max\": 50, \"unit\": \"V\", \"evidence\": \"x\"}, " R9_CURRENT("continuous") ", " R9_CURRENT("startup") ", " R9_CURRENT("peak")), \
    {MODEL, "\"ports\": [", "[", "[{\"id\": \"tied\", \"components\": [\"c_r9\"], \"pins\": [\"2\"], \"role\": \"pull_up\", \"supply_pin\": \"1\"," \
     " \"drop\": {" BOTH ", \"max\": 0.1, \"unit\": \"V\", \"evidence\": \"x\"}, \"evidence\": \"x\"}, "}
#define R9_CURRENT(mode) "\"" mode "\": {" BOTH ", \"max\": 1, \"unit\": \"mA\", \"evidence\": \"x\"}"
    static const SilentNumber numbers[] = {
        {"vil of an input on a rail", {TIED_INPUT(CONTROLLER, "\"c_u2\"", "2", "1")}, 2U,
         IN_PORT("tied", "vil", LOW, "\"max\": -9"),
         IN_PORT("tied", "vih", HIGH, "\"min\": 9")},
        {"vih of an input on a return", {TIED_INPUT(SENSOR, "\"c_u3\", \"c_u4\"", "2", "1")}, 2U,
         IN_PORT("tied", "vih", HIGH, "\"min\": 9"),
         IN_PORT("tied", "vil", LOW, "\"max\": -9")},
        {"input_max of an input on a return", {TIED_INPUT(SENSOR, "\"c_u3\", \"c_u4\"", "2", "1")}, 2U,
         IN_PORT("tied", "input_max", TOP, "\"max\": -9"),
         IN_PORT("tied", "vil", LOW, "\"max\": -9")},
        {"unpowered_max of an input on a return", {TIED_INPUT(SENSOR, "\"c_u3\", \"c_u4\"", "2", "1")}, 2U,
         IN_PORT("tied", "unpowered_max", "\"max\": 3.6", "\"max\": -9"),
         IN_PORT("tied", "vil", LOW, "\"max\": -9")},
        {"vih of the only driver", {ONE_DRIVER}, 4U,
         OF_FILE("controller-sda", "vih", FILE_HIGH, "\"min\": 9"),
         OF_FILE("sensor-sda", "vih", FILE_HIGH, "\"min\": 9")},
        {"vil of the only driver", {ONE_DRIVER}, 4U,
         OF_FILE("controller-sda", "vil", FILE_LOW, "\"max\": -9"),
         OF_FILE("sensor-sda", "vil", FILE_LOW, "\"max\": -9")},
        {"input_max of the only driver", {ONE_DRIVER}, 4U,
         OF_FILE("controller-sda", "input_max", FILE_TOP, "\"max\": -9"),
         OF_FILE("sensor-sda", "input_max", FILE_TOP, "\"max\": -9")},
        {"vil of the only low driver", {SENSOR_INPUTS}, 2U,
         OF_FILE("controller-sda", "vil", FILE_LOW, "\"max\": -9"),
         OF_FILE("controller-sda", "vih", FILE_HIGH, "\"min\": 9")},
        {"drop of a pull-up beside an output", {R9_PULL_UP,
          {MODEL, "\"host-tx\"", "\"voh\"", VOLTS("input_max", "\"max\": 5") VOLTS("unpowered_max", "\"max\": 5") "\"voh\""}}, 5U,
         IN_PORT("tied", "drop", "\"max\": 0.1", "\"max\": 3"),
         OF_FILE("sda-high", "drop", "\"max\": 100", "\"max\": 3000")},
        {"unpowered_max with the supply of the driver",
         {R9_ON_HOST, {CIRCUIT, "\"t_r9_1\"", "n_v3v3", "n_v5"}, PARTS_R9("\"no_load\": \"x\""),
          {MODEL, "\"host-tx\"", "\"voh\"", "\"supply_pin\": \"1\", \"voh\""},
          {MODEL, "\"ports\": [", "[", "[{\"id\": \"tied\", \"components\": [\"c_r9\"], \"pins\": [\"2\"], \"role\": \"input\", \"supply_pin\": \"1\", "
           VOLTS("vih", "\"min\": 2") VOLTS("vil", "\"max\": 1") VOLTS("input_max", "\"max\": 5") VOLTS("unpowered_max", "\"max\": 3.6") "\"evidence\": \"x\"}, "}}, 6U,
         IN_PORT("tied", "unpowered_max", "\"max\": 3.6", "\"max\": 0"),
         OF_FILE("controller-rx", "unpowered_max", "\"max\": 3.6", "\"max\": 0")}};
    evaluate_originals(state);
    for (size_t i = 0U; i < sizeof numbers / sizeof numbers[0]; ++i) {
        const SilentNumber *n = &numbers[i];
        Edit edits[MAX_EDITS] = {{MODEL, NULL, NULL, NULL}};
        for (size_t k = 0U; k < n->count; ++k) {
            edits[k] = n->setup[k];
        }
        check_cond(state, (bool)(evaluate_change(state, n->label, edits)
                                 && g_full.ok), n->label, "the setup does not pass");
        edits[n->count] = n->silent;
        check_cond(state, (bool)(evaluate_change(state, n->label, edits)
                                 && g_full.ok), n->label, "the number is compared");
        edits[n->count] = n->compared;
        check_cond(state, (bool)(evaluate_change(state, n->label, edits)
                                 && g_full.counts.fail > 0U), n->label,
                   "the control is not compared");
    }
}

/* A contact that something outside the board drives or receives. The pin of
 * the header is passive, and it has a reason for no load. */
static void test_signal_contacts(TestState *state)
{
    static const char *const roles[][2] = {
        {"\"signal_in\"", "\"signal_out\""},
        {"\"signal_out\"", "\"signal_in\""},
        {"\"bidirectional\"", "\"bidirectional\""}};
    static const char id[] = "connector:c_j1/3";
    static const char label[] = "contact without a port";
#define PIN_OF_SDA {CIRCUIT, "\"t_j1_3\"", "n_host_tx", "n_sda"}, \
        {CIRCUIT, "\"t_u2_4\"", "n_host_tx", "n_sda"}
#define NO_HOST {MODEL, "\"net\": \"HOST_TX\"", "", NULL}, \
        {MODEL, "\"id\": \"host-tx\"", "", NULL}
#define OLD_CONTACT "\"net\": \"HOST_TX\",\n          \"role\": \"signal_in\""
    evaluate_originals(state);
    for (size_t i = 0U; i < sizeof roles / sizeof roles[0]; ++i) {
        const Expected pass = {id, PASS, "", NULL, NULL, "c_j1", NULL};
        char contact[64] = {0};
        (void)snprintf(contact, sizeof contact, "\"net\": \"SDA\", \"role\": %s",
                       roles[i][0]);
        /* All pins of HOST_TX go to SDA, so nothing else is open. */
        Edit edits[MAX_EDITS] = {PIN_OF_SDA, NO_HOST,
            {MODEL, "\"mating_part\"", "\"signal_out\"", roles[i][1]},
            {MODEL, "\"mating_part\"", OLD_CONTACT, contact},
            {MODEL, "\"loads\": [", "{", NEW_LOAD "{"}};
        check_cond(state, evaluate_change(state, label, edits), label,
                   g_run.error.error.reason);
        check_cond(state, (bool)(!g_full.ok && !g_full.complete
                                 && g_full.counts.not_checked > 0U), label,
                   roles[i][0]);
        check_cond(state, blocks_pin(id, "component:c_j1/3"), label,
                   "the contact is not named");
        check_cond(state, blocks_pin("drive:SDA", "component:c_j1/3"), label,
                   "the levels do not name the contact");
        /* The controls are a port, and a net that is out of the scope. */
        edits[6] = (Edit){MODEL, "\"ports\": [", "[",
            "[{\"id\": \"cable\", \"components\": [\"c_j1\"], \"pins\": [\"3\"],"
            " \"role\": \"bidirectional\", \"evidence\": \"x\"}, "};
        check_cond(state, evaluate_change(state, label, edits), label,
                   g_run.error.error.reason);
        expect_result(state, "contact with a port", &g_full, &pass);
        (void)snprintf(contact, sizeof contact,
                       "\"net\": \"HOST_TX\", \"role\": %s", roles[i][0]);
        const Edit excluded[MAX_EDITS] = {NO_HOST,
            {MODEL, "\"id\": \"controller-rx\"", "", NULL},
            {MODEL, "\"mating_part\"", "\"signal_out\"", roles[i][1]},
            {MODEL, "\"mating_part\"", OLD_CONTACT, contact},
            EXCLUDE("\"net\": \"HOST_TX\"")};
        check_cond(state, evaluate_change(state, label, excluded), label,
                   g_run.error.error.reason);
        expect_result(state, "contact out of scope", &g_full, &pass);
        check_cond(state, g_full.ok, "contact out of scope",
                   "it does not pass");
    }
}

/* From one set of sequences to another one. No remaining declaration changes,
 * so only the set can tell the difference. */
static void test_partial_sets(TestState *state)
{
#define NO_FIRST {MODEL, "\"input-first\"", "", NULL}
#define NO_SECOND {MODEL, "\"logic-before-sensors\"", "", NULL}
    static const Edit sets[][3] = {
        {NO_FIRST, NO_SECOND, {MODEL, NULL, NULL, NULL}},
        {NO_FIRST, {MODEL, NULL, NULL, NULL}},
        {NO_SECOND, {MODEL, NULL, NULL, NULL}},
        {NO_FIRST, NO_SECOND, EXCLUDE("\"check\": \"sequence\"")},
        {NO_FIRST, EXCLUDE("\"check\": \"sequence\""), {MODEL, NULL, NULL, NULL}},
        /* The same names of the sequences, but another pair. */
        {{MODEL, "\"input-first\"", "\"then\": \"V3V3\"", "\"then\": \"V3V3A\""}, NO_SECOND,
         {MODEL, NULL, NULL, NULL}}};
    size_t count = sizeof sets / sizeof sets[0];
    for (size_t i = 0U; i < count * count; ++i) {
        Edit edits[MAX_EDITS] = {{MODEL, NULL, NULL, NULL}};
        (void)memcpy(edits, sets[i / count], sizeof sets[0]);
        check_cond(state, load_edited(state, "sets", edits), "sets",
                   g_run.error.error.reason);
        accept_reviews();
        cp_rail_evaluate(&g_run.facts, NULL, &g_old);
        (void)memcpy(edits, sets[i % count], sizeof sets[0]);
        check_cond(state, evaluate_change(state, "sets", edits), "sets",
                   "the second set");
    }
}

/* A source and a load of one component can have one identifier. Then two
 * results would have one identifier too, and a later check could copy the
 * wrong one. */
static void test_repeated_results(TestState *state)
{
    static const Edit repeated[2] = {{MODEL, "\"loads\": [", "[",
        "[{\"id\": \"ldo\", \"components\": [\"c_u1\"], \"pins\": [\"2\"], \"supply\": {"
        BOTH ", \"min\": 0, \"max\": 1, \"unit\": \"V\", \"evidence\": \"x\"},"
        " \"no_load\": \"x\"}, "}};
    char path[CP_PATH_CAP] = {0};
    evaluate_originals(state);
    check_cond(state, evaluate_change(state, "repeated result", repeated),
               "repeated result", g_run.error.error.reason);
    check_cond(state, (bool)(!g_full.complete && !g_full.ok
                             && !g_partial.complete && !g_partial.ok),
               "repeated result", "it is complete");
    /* Nothing else keeps a check with two equal identifiers incomplete. */
    evaluate_originals(state);
    CpRailModel *m = &g_run.facts.model;
    for (size_t i = 0U; i < m->count; ++i) {
        if (m->items[i].kind == CP_RAIL_DECL_SEQUENCE) {
            (void)snprintf(m->items[i].id, sizeof m->items[i].id, "same");
        }
    }
    cp_rail_evaluate(&g_run.facts, NULL, &g_full);
    check_cond(state, (bool)(g_full.counts.not_checked == 0U
                             && g_full.repeated[0] != '\0'
                             && !g_full.complete && !g_full.ok),
               "repeated sequence", "it is complete");
    /* The next check does not copy from it. */
    (void)memcpy(&g_old, &g_full, sizeof g_old);
    check_cond(state, evaluate_change(state, "after a repeated result", NULL),
               "after a repeated result", g_run.error.error.reason);
    check_cond(state, g_partial.ok, "after a repeated result", "it fails");
    check_cond(state, load_edited(state, "repeated result", repeated),
               "repeated result", "load");
    bool good = (bool)(write_file("repeated.rails.json", g_text[MODEL])
                       && cp_path_join(path, g_root, "repeated.rails.json"));
    CpStatus status = cp_rail_check_run(path, NULL, &g_run);
    check_cond(state, (bool)(good && status == CP_STATUS_INPUT
                             && strcmp(g_run.error.error.reason,
                                       "duplicate_result") == 0),
               "repeated result", "the command accepts it");
    check_cond(state, (bool)(remove(path) == 0), "repeated result", "cleanup");
}

/* Replace each find in the text. */
static void replace_all(char *text, const char *find, const char *with)
{
    size_t skip = 0U;
    for (char *at = strstr(text, find); at != NULL;
         at = strstr(text + skip, find)) {
        size_t start = (size_t)(at - text);
        (void)cp_copy(g_copy, sizeof g_copy, at + strlen(find));
        (void)snprintf(at, (size_t)FILE_CAP - start, "%s%s", with, g_copy);
        skip = start + strlen(with);
    }
}

/* The case transient has the rules of the other cases. */
static void test_transient(TestState *state)
{
    size_t compared = 0U;
    evaluate_originals(state);
    (void)memcpy(g_text[MODEL], g_base[MODEL], sizeof g_text[MODEL]);
    (void)memcpy(g_text[REQUIREMENTS], g_base[REQUIREMENTS],
                 sizeof g_text[REQUIREMENTS]);
    replace_all(g_text[MODEL], "worst_case", "transient");
    replace_all(g_text[REQUIREMENTS], "worst_case", "transient");
    bool good = write_file(g_names[REQUIREMENTS], g_text[REQUIREMENTS]);
    good = (bool)(load_text() && good);
    good = (bool)(write_file(g_names[REQUIREMENTS], g_base[REQUIREMENTS])
                  && good);
    check_cond(state, good, "transient", g_run.error.error.reason);
    accept_reviews();
    cp_rail_evaluate(&g_run.facts, NULL, &g_full);
    check_cond(state, (bool)(g_full.ok && g_full.complete
                             && g_full.result_count == g_old.result_count),
               "transient", "it does not pass");
    for (size_t i = 0U; i < g_full.result_count
                        && i < g_old.result_count; ++i) {
        char id[CP_RAIL_ID_CAP + 16U] = {0};
        (void)cp_copy(id, sizeof id, g_old.results[i].id);
        char *at = strstr(id, "worst_case");
        if (at != NULL) {
            (void)cp_copy(g_copy, sizeof g_copy, at + strlen("worst_case"));
            (void)snprintf(at, sizeof id - (size_t)(at - id), "transient%s",
                           g_copy);
            compared++;
        }
        check_cond(state, (bool)(strcmp(id, g_full.results[i].id) == 0
                                 && g_full.results[i].value
                                     == g_old.results[i].value
                                 && g_full.results[i].margin
                                     == g_old.results[i].margin),
                   "transient", g_full.results[i].id);
    }
    check_cond(state, (bool)(compared > 30U), "transient", "too few results");
}

static bool has_assumption(const CpRailResult *result, const char *name)
{
    for (unsigned i = 0U; i < (unsigned)CP_RAIL_ASSUME_COUNT; ++i) {
        if ((result->trace.assumptions & (1U << i)) != 0U
            && strcmp(cp_rail_assumption_name(i), name) == 0) {
            return true;
        }
    }
    return false;
}

/* A case of a requirement keeps the check open until the model lists it, or a
 * reviewed statement takes the requirement out of the scope. */
static void test_requirement_cases(TestState *state)
{
    static const Edit cases[2] = {
        {REQUIREMENTS, "\"THM-01\"", "\"worst_case\"", "\"transient\""}};
    static const Edit open[3] = {
        {REQUIREMENTS, "\"THM-01\"", "\"worst_case\"", "\"transient\""},
        NO_EXCLUSION};
    static const Edit spare[2] = {PARTS_R9("\"no_load\": \"x\"")};
    evaluate_originals(state);
    /* A declaration of a part that is not fitted has nothing to compare. */
    check_cond(state, (bool)(evaluate_change(state, "spare part", spare)
                             && g_full.ok), "spare part", "it does not pass");
    uint64_t digest = g_old.inputs[g_old.input_start[CP_RAIL_INPUT_MODEL]
                                   + (size_t)CP_RAIL_MODEL_CASES].digest;
    check_cond(state, evaluate_change(state, "case out of scope", cases),
               "case out of scope", g_run.error.error.reason);
    check_cond(state, (bool)(g_full.ok
        && find_result(&g_full, "scope:case/transient") == NULL),
        "case out of scope", "it does not pass");
    check_cond(state, evaluate_change(state, "case in scope", open),
               "case in scope", g_run.error.error.reason);
    check_cond(state, (bool)(!g_full.complete
        && find_result(&g_full, "scope:case/transient") != NULL),
        "case in scope", "it is complete");
    check_cond(state, (bool)(digest
        != g_full.inputs[g_full.input_start[CP_RAIL_INPUT_MODEL]
                         + (size_t)CP_RAIL_MODEL_CASES].digest),
        "case in scope", "the digest of the cases is the same");
}

/* What a result leaves out is in that result. */
static void test_assumptions(TestState *state)
{
    static const Edit part[4] = {FIT_R9,
        {CIRCUIT, "\"t_r9_1\"", "n_v3v3", "n_sda"},
        PARTS_R9("\"no_load\": \"x\"")};
    static const char *const signals[] = {"drive:SDA", "logic_low:SDA/nominal",
        "input_limit:SDA/worst_case"};
    static const char *const ambient[] = {"requirement:PWR-01/worst_case",
        "requirement:PWR-02/worst_case",
        "requirement_load:PWR-01/load/worst_case"};
    size_t startups = 0U;
    evaluate_originals(state);
    for (size_t i = 0U; i < g_old.result_count; ++i) {
        const CpRailResult *r = &g_old.results[i];
        bool startup = (bool)(strstr(r->id, "/startup") != NULL);
        startups += startup ? 1U : 0U;
        check_cond(state, (bool)(has_assumption(r, "inrush_not_compared")
                                 == startup), "inrush", r->id);
    }
    check_cond(state, (bool)(startups == 8U), "inrush", "count");
    /* No result compares the ambient temperature of these requirements. */
    for (size_t i = 0U; i < sizeof ambient / sizeof ambient[0]; ++i) {
        const CpRailResult *r = find_result(&g_old, ambient[i]);
        check_cond(state, (bool)(r != NULL
            && has_assumption(r, "conditions_not_compared")), "conditions",
            ambient[i]);
    }
    /* The type bidirectional or passive does not verify the role. */
    check_cond(state, (bool)(has_assumption(find_result(&g_old, "drive:SDA"),
                                            "pin_role_stated")
        && !has_assumption(find_result(&g_old, "rail:V5/nominal/continuous"),
                           "pin_role_stated")), "pin role", "assumption");
    check_cond(state, evaluate_change(state, "part on a signal", part),
               "part on a signal", g_run.error.error.reason);
    check_cond(state, g_full.ok, "part on a signal", "it does not pass");
    for (size_t i = 0U; i < sizeof signals / sizeof signals[0]; ++i) {
        const CpRailResult *now = find_result(&g_full, signals[i]);
        const CpRailResult *before = find_result(&g_old, signals[i]);
        check_cond(state, (bool)(now != NULL && before != NULL
            && has_assumption(now, "no_load_on_signal")
            && !has_assumption(before, "no_load_on_signal")),
            "part on a signal", signals[i]);
    }
}

static uint32_t next_random(uint32_t *seed)
{
    *seed ^= *seed << 13U;
    *seed ^= *seed >> 17U;
    *seed ^= *seed << 5U;
    return *seed;
}

/* Change random members of the facts, and use each check as the previous check
 * of the next one. */
static void test_partial_random(TestState *state)
{
    uint32_t seed = 20260731U;
    evaluate_originals(state);
    CpRailModel *m = &g_run.facts.model;
    for (size_t i = 0U; i < 150U; ++i) {
        CpRailStatement *s =
            &m->statements[next_random(&seed) % m->statement_count];
        CpRailDeclaration *d = &m->items[next_random(&seed) % m->count];
        uint32_t action = next_random(&seed) % 8U;
        int64_t step = (int64_t)(next_random(&seed) % 1000U) * 1000000000;
        if (action < 5U) {
            s->low += s->has_low ? step : 0;
            s->high += s->has_high ? step : 0;
        } else if (action == 5U) {
            d->review = d->review == CP_RAIL_REVIEW_CURRENT
                ? CP_RAIL_REVIEW_STALE : CP_RAIL_REVIEW_CURRENT;
        } else if (action == 6U) {
            s->has_high = !s->has_high;
        } else {
            size_t at = next_random(&seed) % g_run.facts.graph.component_count;
            g_run.facts.components[at].fitted =
                !g_run.facts.components[at].fitted;
        }
        cp_rail_evaluate(&g_run.facts, NULL, &g_full);
        cp_rail_evaluate(&g_run.facts, &g_old, &g_partial);
        check_cond(state, same_check(&g_full, &g_partial), "random change",
                   "the partial evaluation differs");
        (void)memcpy(&g_old, &g_partial, sizeof g_old);
    }
}

/* Arithmetic */

static void test_math(TestState *state)
{
    static const struct {
        int64_t value;
        int64_t factor;
        int64_t divisor;
        int64_t down;
        int64_t up;
    } good[] = {
        {0, 5, 3, 0, 0}, {7, 1, 2, 3, 4}, {8, 1, 2, 4, 4},
        {146000000000, 3366000000000, 4750000000000, 103460210526, 103460210527},
        {INT64_MAX - 1, 1000000, 1000000, INT64_MAX - 1, INT64_MAX - 1},
        {4611686018427387904, 3, 2, 6917529027641081856, 6917529027641081856},
        {INT64_MAX, INT64_MAX - 1, INT64_MAX, INT64_MAX - 1, INT64_MAX - 1}};
    static const int64_t bad[][3] = {{-1, 1, 1}, {1, -1, 1}, {1, 1, 0},
        {1, 1, -1}, {INT64_MAX, 2, 1}, {INT64_MAX, INT64_MAX, 1}};
    static const struct {
        int64_t value;
        CpDimension dimension;
        const char *text;
    } texts[] = {
        {0, CP_DIM_VOLTAGE, "0 V"}, {-1, CP_DIM_CURRENT, "-0.000000000001 A"},
        {3300000000000, CP_DIM_VOLTAGE, "3.3 V"},
        {-2500000000000, CP_DIM_TIME, "-2.5 ms"}, {900000, CP_DIM_NONE, "0.9"},
        {INT64_MIN, CP_DIM_VOLTAGE, "-9223372.036854775808 V"}};
    int64_t out = 0;
    for (size_t i = 0U; i < sizeof good / sizeof good[0]; ++i) {
        check_cond(state, (bool)(cp_rail_scale(good[i].value, good[i].factor,
            good[i].divisor, CP_ROUND_DOWN, &out) && out == good[i].down),
            "scale", "round down");
        check_cond(state, (bool)(cp_rail_scale(good[i].value, good[i].factor,
            good[i].divisor, CP_ROUND_UP, &out) && out == good[i].up),
            "scale", "round up");
    }
    for (size_t i = 0U; i < sizeof bad / sizeof bad[0]; ++i) {
        out = 42;
        check_cond(state, (bool)(!cp_rail_scale(bad[i][0], bad[i][1], bad[i][2],
                                                CP_ROUND_UP, &out) && out == 42),
                   "scale", "refusal");
    }
    check_cond(state, (bool)(!cp_rail_add(INT64_MAX, 1, &out)
                             && !cp_rail_add(INT64_MIN, -1, &out)
                             && !cp_rail_subtract(INT64_MIN, 1, &out)
                             && !cp_rail_subtract(0, INT64_MIN, &out)
                             && !cp_rail_add(1, 1, NULL)), "add", "overflow");
    check_cond(state, (bool)(cp_rail_add(INT64_MAX, INT64_MIN, &out) && out == -1
                             && cp_rail_subtract(-1, INT64_MIN, &out)
                             && out == INT64_MAX), "add", "limits");
    for (size_t i = 0U; i < sizeof texts / sizeof texts[0]; ++i) {
        char text[CP_RAIL_VALUE_CAP] = {0};
        check_cond(state, (bool)(cp_rail_format(texts[i].value,
            texts[i].dimension, text) && strcmp(text, texts[i].text) == 0),
            texts[i].text, text);
    }
}

/* Words */

static void test_words(TestState *state)
{
    for (int i = 1; i < CP_RAIL_CODE_COUNT; ++i) {
        const char *name = cp_rail_code_name((CpRailCode)i);
        check_cond(state, (bool)(name != NULL && name[0] != '\0'
                                 && cp_rail_code_message((CpRailCode)i)[0]
                                     != '\0'), "code", "a row is missing");
        for (int k = 1; name != NULL && k < i; ++k) {
            check_cond(state, (bool)(strcmp(name,
                cp_rail_code_name((CpRailCode)k)) != 0), "code", name);
        }
    }
    for (unsigned i = 0U; i < (unsigned)CP_RAIL_ASSUME_COUNT; ++i) {
        check_cond(state, (bool)(cp_rail_assumption_name(i)[0] != '\0'
                                 && cp_rail_assumption_message(i)[0] != '\0'),
                   "assumption", "a row is missing");
    }
    check_cond(state, (bool)(cp_rail_code_name(CP_RAIL_CODE_COUNT)[0] == '\0'
        && cp_rail_code_message(CP_RAIL_CODE_COUNT)[0] == '\0'
        && cp_rail_assumption_name(99U)[0] == '\0'
        && cp_rail_assumption_message(99U)[0] == '\0'
        && cp_rail_slot_name(CP_RAIL_SLOT_COUNT)[0] == '\0'
        && cp_rail_slot_dimension(CP_RAIL_SLOT_COUNT) == CP_DIM_NONE
        && cp_rail_kind_name(CP_RAIL_DECL_COUNT)[0] == '\0'
        && cp_rail_choice_name(CP_RAIL_DECL_LOAD, 1U)[0] == '\0'
        && strcmp(cp_rail_contact_name(CP_RAIL_CONTACT_POWER_IN), "power_in")
            == 0), "names", "out of range");
}

/* A model with nothing to check is not complete. */
static void test_empty(TestState *state)
{
    static const char text[] =
        "{\"schema\": \"copperline.rail-model.v1\", \"plan\": \"board.plan.json\","
        " \"requirements\": \"requirements.json\", \"cases\": [\"nominal\"]}";
    check_cond(state, cp_rail_load(g_root, text, sizeof text - 1U, &g_run.work,
                                   &g_run.facts, &g_run.error),
               "empty model", g_run.error.error.reason);
    cp_rail_evaluate(&g_run.facts, NULL, &g_run.check);
    check_cond(state, (bool)(!g_run.check.complete && !g_run.check.ok
                             && g_run.check.counts.pass == 0U),
               "empty model", "it passes");
    /* The circuit has power pins, so each of its rails is named. */
    check_cond(state, (bool)(state_of("scope:net/V3V3") == OPEN
                             && state_of("scope:net/V5") == OPEN
                             && state_of("scope:net/GND") == OPEN
                             && state_of("scope:net/SDA") == OPEN),
               "empty model", "scope");
    cp_zero_bytes(&g_full, sizeof g_full);
    check_cond(state, (bool)(strcmp(cp_rail_summary(&g_full),
        "The model has nothing to check.") == 0), "empty check", "summary");
}

/* Write a model with one list of generated items: head, count times item with
 * the number for each #, and tail. */
static size_t write_list(const char *head, const char *item, const char *tail,
                         unsigned count)
{
    static const char start[] =
        "{\"schema\": \"copperline.rail-model.v1\", \"plan\": \"p\","
        " \"requirements\": \"r\", \"cases\": [\"nominal\"], ";
    CpText text;
    cp_text_init(&text, g_report, sizeof g_report);
    cp_text_add(&text, start);
    cp_text_add(&text, head);
    for (unsigned i = 0U; i < count; ++i) {
        cp_text_add(&text, i == 0U ? "" : ",");
        for (const char *at = item; *at != '\0'; ++at) {
            if (*at == '#') {
                cp_text_uint(&text, (unsigned long long)i);
            } else {
                cp_text_char(&text, *at);
            }
        }
    }
    cp_text_add(&text, tail);
    return strlen(g_report);
}

typedef struct {
    const char *label;
    const char *head;
    const char *item;
    const char *tail;
    unsigned limit;
} ListLimit;

/* Each list accepts its documented limit and refuses one more item. */
static void test_limits(TestState *state)
{
    static const ListLimit limits[] = {
        {"declarations", "\"interfaces\": [", "{\"net\": \"N#\"}", "]}",
         (unsigned)CP_RAIL_MAX_DECLARATIONS},
        {"names", "\"loads\": [{\"id\": \"l\", \"components\": [\"c\"], \"no_load\": \"x\", \"pins\": [",
         "\"#\"", "]}]}", (unsigned)CP_RAIL_MAX_NAMES - 1U},
        {"contacts", "\"connectors\": [{\"component\": \"c\", \"mating_part\": \"m\", \"contacts\": [",
         "{\"pin\": \"#\", \"role\": \"no_connect\", \"mate_pin\": \"#\", \"mate_role\": \"no_connect\"}",
         "]}]}", (unsigned)CP_RAIL_MAX_CONTACTS},
        {"numbers", "\"returns\": [{\"net\": \"G\", \"peak\": [",
         "{\"cases\": [\"nominal\"], \"min\": #, \"unit\": \"A\"}", "]}]}",
         (unsigned)CP_RAIL_MAX_STATEMENTS},
        {"rails", "\"rails\": [", "{\"net\": \"N#\", \"return\": \"G\", \"peak_rule\": \"all_coincide\"}",
         "]}", (unsigned)CP_RAIL_MAX_RAILS},
        {"returns", "\"returns\": [", "{\"net\": \"N#\"}", "]}",
         (unsigned)CP_RAIL_MAX_RETURNS}};
    for (size_t i = 0U; i < sizeof limits / sizeof limits[0]; ++i) {
        const ListLimit *l = &limits[i];
        CpPlanError error;
        size_t length = write_list(l->head, l->item, l->tail, l->limit);
        check_cond(state, cp_rail_model_load(g_report, length, &g_run.work.tree,
                                             &g_run.facts.model, &error),
                   l->label, error.reason);
        length = write_list(l->head, l->item, l->tail, l->limit + 1U);
        check_cond(state, (bool)(!cp_rail_model_load(g_report, length,
            &g_run.work.tree, &g_run.facts.model, &error)
            && strcmp(error.reason, "limit_exceeded") == 0), l->label,
            error.reason);
    }
}

/* More results than the table can hold are an error, not a pass. */
static void test_result_limit(TestState *state)
{
    CpRailModel *m = &g_run.facts.model;
    evaluate_originals(state);
    int load = cp_rail_find(m, CP_RAIL_DECL_LOAD, "sensors");
    size_t count = (size_t)CP_RAIL_MAX_RESULTS / 2U;
    if (load < 0 || m->name_count + count > (size_t)CP_RAIL_MAX_NAMES) {
        check_cond(state, false, "result limit", "the fixture changed");
        return;
    }
    /* One result for each name and case. */
    m->items[load].components = (CpRailSpan){m->name_count, count};
    for (size_t i = 0U; i < count; ++i) {
        (void)cp_copy(m->names[m->name_count + i], sizeof m->names[0], "c_u3");
    }
    cp_rail_evaluate(&g_run.facts, NULL, &g_full);
    check_cond(state, (bool)(g_full.overflow && !g_full.complete && !g_full.ok
                             && g_full.result_count
                                 == (size_t)CP_RAIL_MAX_RESULTS),
               "result limit", "it is complete");
}

static void test_arguments(TestState *state)
{
    CpRailError error;
    cp_zero_bytes(&error, sizeof error);
    check_cond(state, (bool)(!cp_rail_load(NULL, "", 0U, &g_run.work,
                                           &g_run.facts, &error)
        && !cp_rail_load(g_root, NULL, 0U, &g_run.work, &g_run.facts, &error)
        && !cp_rail_model_load(NULL, 0U, &g_run.work.tree, &g_run.facts.model,
                               NULL)
        && cp_rail_check_run(NULL, NULL, &g_run) == CP_STATUS_INTERNAL
        && cp_rail_check_run("x", NULL, NULL) == CP_STATUS_INTERNAL
        && !cp_rail_report_write_sink(NULL, NULL)
        && !cp_rail_report_write(NULL, NULL)
        && cp_rail_cli_run(0, NULL, NULL) == (int)CP_STATUS_INTERNAL),
        "arguments", "a null pointer is accepted");
    cp_zero_bytes(&g_full, sizeof g_full);
    cp_rail_evaluate(NULL, NULL, &g_full);
    cp_rail_evaluate(&g_run.facts, &g_full, &g_full);
    check_cond(state, (bool)(g_full.result_count == 0U), "arguments",
               "the check is its own previous check");
    check_cond(state, (bool)(cp_rail_check_run("fixtures/rails/absent.json",
                                               NULL, &g_run)
                             == CP_STATUS_INPUT), "arguments", "absent file");
}

static bool prepare(TestState *state, const char *scratch)
{
    char path[CP_PATH_CAP] = {0};
    bool good = (bool)(cp_platform_canonical(g_root, scratch)
                       && cp_path_join(path, g_root, "parts"));
    for (size_t i = 0U; good && i < (size_t)FILE_COUNT; ++i) {
        good = (bool)(read_file("fixtures/rails", g_names[i], g_base[i])
                      && write_file(g_names[i], g_base[i]));
    }
    check_cond(state, good, "scratch", "the fixtures cannot be copied");
    return good;
}

int main(int argc, char **argv)
{
    TestState state = {0, 0};
    if (argc != 2) {
        (void)fprintf(stderr, "The argument is a scratch directory with the directory parts.\n");
        return 2;
    }
    test_math(&state);
    test_words(&state);
    if (prepare(&state, argv[1])) {
        test_nominal(&state);
        test_rules(&state);
        test_refusals(&state);
        test_reviews(&state);
        test_dependencies(&state);
        test_tied_pins(&state);
        test_silent_numbers(&state);
    test_signal_contacts(&state);
        test_partial_sets(&state);
        test_partial_random(&state);
        test_repeated_results(&state);
        test_requirement_cases(&state);
        test_transient(&state);
        test_assumptions(&state);
        test_empty(&state);
        test_limits(&state);
        test_result_limit(&state);
        test_arguments(&state);
    }
    (void)printf("%d checks, %d failures\n", state.checks, state.failures);
    return state.failures == 0 ? 0 : 1;
}
