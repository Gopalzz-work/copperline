/* Stress model, derating, tolerance and fault tests. The expected values come
 * from the hand calculation in fixtures/stress/README.md. The working directory
 * is the repository root. The argument is an empty scratch directory with the
 * directory parts, because a test can change each input file. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../src/platform/platform.h"
#include "../src/stress.h"
#include "../src/stress_eval.h"
#include "../src/text.h"

enum { FILE_CAP = 65536, REPORT_CAP = 4194304, FILE_COUNT = 16, MAX_EDITS = 7,
       MAX_EXPECTED = 4 };

typedef enum { MODEL = 0, RAILS, PLAN, CIRCUIT, REQUIREMENTS, PARTS } FileId;

static const char *const g_names[FILE_COUNT] = {
    "nominal.stress.json", "board.rails.json", "board.plan.json",
    "board.circuit.json", "requirements.json", "parts/connector.json",
    "parts/surge-clamp.json", "parts/esd-clamp.json", "parts/transistor.json",
    "parts/regulator.json", "parts/ferrite.json", "parts/controller.json",
    "parts/sensor.json", "parts/driver.json", "parts/resistor.json",
    "parts/capacitor.json"};

/* Replace the first find after the anchor. A NULL replacement removes the
 * object that has the anchor. */
typedef struct {
    FileId file;
    const char *anchor;
    const char *find;
    const char *with;
} Edit;

/* A reason of NULL means that the result must be absent. value and margin are
 * NULL when the case does not compare them. */
typedef struct {
    const char *id;
    CpEvidenceState state;
    const char *reason;
    const char *value;
    const char *margin;
} Expected;

typedef struct {
    const char *label;
    Edit edits[MAX_EDITS];
    Expected expected[MAX_EXPECTED];
} Rule;

typedef struct {
    int failures;
    int checks;
} TestState;

static char g_base[FILE_COUNT][FILE_CAP];
static char g_text[FILE_COUNT][FILE_CAP];
static char g_copy[FILE_CAP];
static char g_root[CP_PATH_CAP];
static CpStressRun g_run;
static char g_report[REPORT_CAP];
static char g_other[REPORT_CAP];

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

/* Put each member after the one before it, so that an edit can name both. */
static void flatten(char *text)
{
    size_t out = 0U;
    for (size_t i = 0U; text[i] != '\0'; ++i) {
        if (text[i] != '\n' && text[i] != '\r') {
            text[out] = text[i];
            out++;
            continue;
        }
        while (text[i + 1U] == ' ' || text[i + 1U] == '\r'
               || text[i + 1U] == '\n') {
            i++;
        }
        if (out > 0U && text[out - 1U] == ',') {
            text[out] = ' ';
            out++;
        }
    }
    text[out] = '\0';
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

/* Apply the edits, run the check, and put the originals back. */
static CpStatus run_edited(TestState *state, const char *label,
                           const Edit *edits)
{
    bool changed[FILE_COUNT] = {false};
    char path[CP_PATH_CAP] = {0};
    bool good = cp_path_join(path, g_root, g_names[MODEL]);
    for (size_t i = 0U; i < (size_t)FILE_COUNT; ++i) {
        (void)memcpy(g_text[i], g_base[i], sizeof g_text[i]);
    }
    for (size_t i = 0U; i < (size_t)MAX_EDITS && edits != NULL
                        && edits[i].anchor != NULL; ++i) {
        good = (bool)(apply_edit(&edits[i]) && good);
        changed[edits[i].file] = true;
    }
    check_cond(state, good, label, "an edit does not apply");
    for (size_t i = 0U; i < (size_t)FILE_COUNT; ++i) {
        good = (bool)((!changed[i] || write_file(g_names[i], g_text[i])) && good);
    }
    CpStatus status = cp_stress_check_run(path, NULL, &g_run);
    for (size_t i = 0U; i < (size_t)FILE_COUNT; ++i) {
        good = (bool)((!changed[i] || write_file(g_names[i], g_base[i])) && good);
    }
    check_cond(state, good, label, "a scratch file cannot be written");
    return status;
}

/* The mutations test the rules, so each declaration counts as reviewed. */
static void accept_reviews(void)
{
    CpRailFacts *rails = &g_run.rails.facts;
    for (size_t i = 0U; i < rails->model.count; ++i) {
        rails->model.items[i].review = CP_RAIL_REVIEW_CURRENT;
    }
    for (size_t i = 0U; i < g_run.facts.model.count; ++i) {
        g_run.facts.model.items[i].review = CP_RAIL_REVIEW_CURRENT;
    }
    cp_rail_evaluate(rails, NULL, &g_run.rails.check);
    cp_stress_evaluate(&g_run);
}

/* Expected results */

static const CpStressResult *find_result(const char *id)
{
    for (size_t i = 0U; i < g_run.check.result_count; ++i) {
        if (strcmp(g_run.check.results[i].id, id) == 0) {
            return &g_run.check.results[i];
        }
    }
    return NULL;
}

static bool value_is(const char *expected, int64_t value,
                     const CpStressResult *result)
{
    char text[CP_RAIL_VALUE_CAP] = {0};
    return (bool)(expected == NULL
                  || (result->measured
                      && cp_stress_format(value, result->dimension, text)
                      && strcmp(text, expected) == 0));
}

static bool has_blocker(const CpStressResult *result, const char *code)
{
    for (size_t i = 0U; i < result->trace.blocker_count
                        && i < (size_t)CP_STRESS_MAX_BLOCKERS; ++i) {
        if (strcmp(cp_stress_code_name(result->trace.blockers[i].code), code)
            == 0) {
            return true;
        }
    }
    return false;
}

static void expect_result(TestState *state, const char *label,
                          const Expected *expected)
{
    const CpStressResult *r = find_result(expected->id);
    char detail[640] = {0};
    char value[CP_RAIL_VALUE_CAP] = {0};
    char margin[CP_RAIL_VALUE_CAP] = {0};
    if (r == NULL || expected->reason == NULL) {
        (void)snprintf(detail, sizeof detail, "%s is %s", expected->id,
                       r == NULL ? "absent" : "present");
        check_cond(state, (bool)(r == NULL && expected->reason == NULL), label,
                   detail);
        return;
    }
    (void)cp_stress_format(r->value, r->dimension, value);
    (void)cp_stress_format(r->margin, r->dimension, margin);
    (void)snprintf(detail, sizeof detail, "%s is %s %s, value %s, margin %s",
                   r->id, cp_evidence_state_name(r->state),
                   cp_stress_code_name(r->reason), value, margin);
    bool reason = expected->state == CP_EVIDENCE_NOT_CHECKED
        ? has_blocker(r, expected->reason)
        : (bool)(strcmp(cp_stress_code_name(r->reason), expected->reason) == 0);
    check_cond(state, (bool)(r->state == expected->state && reason), label,
               detail);
    check_cond(state, value_is(expected->value, r->value, r), label, detail);
    check_cond(state, value_is(expected->margin, r->margin, r), label, detail);
}

#define PASS CP_EVIDENCE_PASS
#define FAIL CP_EVIDENCE_FAIL
#define OPEN CP_EVIDENCE_NOT_CHECKED
#define SKIP CP_EVIDENCE_NOT_APPLICABLE

/* fixtures/stress/README.md has the calculation of each value. */
static const Expected g_nominal[] = {
    {"ambient:PWR-01/worst_case", PASS, "", "60 degC", "0 degC"},
    {"current:connector/c_j1/worst_case", PASS, "", "0.2635 A", "0.5365 A"},
    {"current:polarity/c_q1/worst_case", PASS, "", "0.2635 A", "0.8885 A"},
    {"current:polarity/c_q1/nominal", PASS, "", "0.2635 A", "1.3365 A"},
    {"current:regulator/c_u1/worst_case", PASS, "", "0.1405 A", "0.0995 A"},
    {"current:filter/c_fb1/worst_case", PASS, "", "0.02 A", "0.14 A"},
    {"voltage:polarity/c_q1/worst_case", PASS, "", "5.25 V", "3.15 V"},
    {"voltage:input-clamp/c_d1/worst_case", PASS, "", "5.25 V", "0.15 V"},
    {"voltage:host-clamp/c_d2/worst_case", PASS, "", "3.4 V", "1.1 V"},
    {"voltage:r3/c_r3/worst_case", PASS, "", "3.45 V", "41.55 V"},
    {"voltage:capacitors/c_c1/worst_case", PASS, "", "5.25 V", "2.75 V"},
    {"voltage:filter/c_fb1/worst_case", SKIP, "not_relevant", NULL, NULL},
    {"power:regulator/c_u1/worst_case", SKIP, "covered_by_temperature", NULL, NULL},
    {"power:r4/c_r4/worst_case", PASS, "", "0.093690986629 W", "0.006309013371 W"},
    {"power:r4/c_r4/nominal", PASS, "", "0.084598074548 W", "0.015401925452 W"},
    {"temperature:polarity/c_q1/worst_case", PASS, "", "62.135 degC", "77.865 degC"},
    {"temperature:regulator/c_u1/worst_case", PASS, "", "77.304 degC", "37.696 degC"},
    {"temperature:controller/c_u2/worst_case", PASS, "", "76.56 degC", "38.44 degC"},
    {"temperature:r4/c_r4/worst_case", PASS, "", "60 degC", "85 degC"},
    {"tolerance:logic-rail/worst_case", PASS, "", "3.380254364358 V", "0.069745635642 V"},
    {"tolerance:logic-rail/nominal", PASS, "", "3.368557038701 V", "0.031442961299 V"},
    {"protection:input-reversed/reverse-input/worst_case", PASS, "", "-5.25 V", "14.75 V"},
    {"fault:input-reversed/c_u1.1/worst_case", PASS, "", "-0.1 V", "0.2 V"},
    {"fault:input-reversed/c_d1.1/worst_case", PASS, "", "-5.25 V", "0.75 V"},
    {"fault:input-reversed/c_u2.1/worst_case", SKIP, "supply_lost", NULL, NULL},
    {"back_power:input-reversed/c_u2.3/worst_case", PASS, "", "3.4 V", "0.2 V"},
    {"protection:input-surge/input-surge/worst_case", PASS, "", "24 A", "6 A"},
    {"fault:input-surge/c_u1.1/worst_case", PASS, "", "9.2 V", "2.8 V"},
    {"fault:input-surge/c_u4.1/worst_case", PASS, "", "9.2 V", "0.8 V"},
    {"fault:input-surge/c_q1.1/worst_case", PASS, "", "9.2 V", "10.8 V"},
    {"protection:input-esd/input-esd/worst_case", PASS, "", "8000 V", "7000 V"},
    {"protection:input-esd/reverse-input/worst_case", PASS, "", "-9.2 V", "10.8 V"},
    {"fault:input-esd/c_u1.1/worst_case", PASS, "", "-0.1 V", "0.2 V"},
    {"protection:host-esd/host-esd/worst_case", PASS, "", "8000 V", "4000 V"},
    {"fault:host-esd/c_u2.3/worst_case", PASS, "", "-0.4 V", "0.1 V"},
    {"fault:regulator-return-open/c_u2.1/worst_case", PASS, "", "5.25 V", "0.75 V"},
    {"fault:regulator-return-open/c_u3.1/worst_case", PASS, "", "5.25 V", "0.75 V"},
    {"fault:regulator-return-open/c_u2.4/worst_case", PASS, "", "5.25 V", "0.75 V"},
    {"fault:regulator-return-open/c_r1.2/worst_case", PASS, "", "5.25 V", "44.75 V"},
    {"fault:feedback-open/c_u2.1/worst_case", PASS, "", "5.25 V", "0.75 V"},
    {"fault:regulator-short/c_u2.1/worst_case", PASS, "", "5.25 V", "0.75 V"},
    {"fault:regulator-short/c_u4.1/worst_case", PASS, "", "5.25 V", "4.75 V"},
    {"fault:regulator-return-open/c_fb1.1/worst_case", SKIP, "not_exposed", NULL, NULL},
    {"fault:pull-up-open/c_u2.4/worst_case", SKIP, "signal_lost", NULL, NULL},
    {"back_power:filter-open/c_u3.3/worst_case", PASS, "", "3.45 V", "0.15 V"},
    {"back_power:controller-supply-open/c_u2.3/worst_case", PASS, "", "3.4 V", "0.2 V"},
    {"short_circuit:logic-rail-short/c_c2/worst_case", PASS, "", "0.45 A", "0.15 A"},
    {"fault:regulator-return-open/c_u1.3/worst_case", PASS, "", "5.25 V", "0.75 V"},
    {"fault:input-surge/c_j1.1/worst_case", SKIP, "not_exposed", NULL, NULL},
    {"scope:short/c_fb1.2", SKIP, "excluded", NULL, NULL}};

/* A path has the nets and the components by turns. */
static void expect_path(TestState *state, const char *id, const char *expected)
{
    const CpStressResult *r = find_result(id);
    const CpCircuitGraph *g = &g_run.rails.facts.graph;
    char text[256] = {0};
    CpText path;
    cp_text_init(&path, text, sizeof text);
    for (size_t i = 0U; r != NULL && i < r->hop_count; ++i) {
        size_t at = (size_t)r->hops[i];
        cp_text_add(&path, i == 0U ? "" : " ");
        cp_text_add(&path, i % 2U == 0U ? g->nets[at].name
                                        : g->components[at].source_component_id);
    }
    check_cond(state, (bool)(strcmp(text, expected) == 0), id, text);
}

static CpStatus run_fixture(const char *name)
{
    char path[CP_PATH_CAP] = {0};
    return cp_path_join(path, "fixtures/stress", name)
        ? cp_stress_check_run(path, NULL, &g_run) : CP_STATUS_INTERNAL;
}

static void test_nominal(TestState *state)
{
    CpStatus status = run_fixture(g_names[MODEL]);
    check_cond(state, (bool)(status == CP_STATUS_OK && g_run.check.ok
                             && g_run.check.complete), "nominal",
               g_run.error.error.reason);
    for (size_t i = 0U; i < sizeof g_nominal / sizeof g_nominal[0]; ++i) {
        expect_result(state, "nominal", &g_nominal[i]);
    }
    expect_path(state, "fault:input-reversed/c_u3.1/worst_case",
                "VIN c_q1 V5 c_u1 V3V3 c_fb1 V3V3A");
    expect_path(state, "fault:regulator-return-open/c_u2.4/worst_case",
                "V5 c_u1 V3V3 c_r3 IRQ");
    expect_path(state, "fault:host-esd/c_u2.3/worst_case", "HOST_TX");
}

/* A result names each statement that it uses and does not verify. */
static void test_assumptions(TestState *state)
{
    static const struct {
        const char *id;
        unsigned assumption;
    } needed[] = {
        {"fault:regulator-short/c_u2.1/worst_case", CP_STRESS_ASSUME_STATIC},
        {"temperature:regulator/c_u1/worst_case", CP_STRESS_ASSUME_THERMAL_BOARD},
        {"tolerance:logic-rail/worst_case", CP_STRESS_ASSUME_BIAS},
        {"fault:input-surge/c_u4.1/worst_case", CP_STRESS_ASSUME_STATIC},
        {"protection:input-surge/input-surge/worst_case", CP_STRESS_ASSUME_SURGE_CURRENT},
        {"fault:regulator-return-open/c_u2.1/worst_case", CP_STRESS_ASSUME_UNREGULATED}};
    (void)run_fixture(g_names[MODEL]);
    for (size_t i = 0U; i < sizeof needed / sizeof needed[0]; ++i) {
        const CpStressResult *r = find_result(needed[i].id);
        check_cond(state, (bool)(r != NULL
                                 && (r->trace.assumptions
                                     & needed[i].assumption)
                                    == needed[i].assumption),
                   "assumption", needed[i].id);
    }
}

static void test_variants(TestState *state)
{
    static const Expected derated = {"power:r4/c_r4/worst_case", FAIL,
        "above_derated_limit", "0.093926865246 W", "-0.023338629953 W"};
    static const Expected exposed = {"fault:input-surge/c_u4.1/worst_case",
        FAIL, "exposed", "9.2 V", "-3.2 V"};
    static const Expected guarded = {"fault:input-surge/c_u1.1/worst_case",
        PASS, "", "9.2 V", "2.8 V"};
    static const Expected thermal[] = {
        {"power:r4/c_r4/worst_case", OPEN, "insufficient_thermal_data", NULL, NULL},
        {"temperature:regulator/c_u1/worst_case", OPEN,
         "insufficient_thermal_data", NULL, NULL},
        {"power:regulator/c_u1/worst_case", OPEN, "insufficient_thermal_data",
         NULL, NULL}};
    check_cond(state, (bool)(run_fixture("derating.stress.json")
                             == CP_STATUS_GATE), "derating", "status");
    expect_result(state, "derating", &derated);
    const CpStressResult *r = find_result(derated.id);
    check_cond(state, (bool)(r != NULL && r->has_nominal
                             && r->value < r->nominal && r->curve >= 0
                             && r->number >= 0 && r->policy >= 0),
               "derating", "the loss must be below the nominal rating, with citations");
    check_cond(state, (bool)(g_run.check.counts.fail == 1U
                             && g_run.check.complete), "derating", "counts");
    check_cond(state, (bool)(run_fixture("exposed-load.stress.json")
                             == CP_STATUS_GATE && g_run.check.complete
                             && !g_run.check.ok), "exposed load", "status");
    expect_result(state, "exposed load", &guarded);
    expect_result(state, "exposed load", &exposed);
    check_cond(state, (bool)(run_fixture("no-thermal-data.stress.json")
                             == CP_STATUS_GATE && !g_run.check.complete
                             && g_run.check.counts.fail == 0U),
               "no thermal data", "status");
    for (size_t i = 0U; i < sizeof thermal / sizeof thermal[0]; ++i) {
        expect_result(state, "no thermal data", &thermal[i]);
    }
}

/* Rules */

static const Rule g_part_rules[] = {
    {"above the rating",
     {{MODEL, "\"id\": \"connector\"", "{\"cases\": [\"nominal\", \"worst_case\"], \"rating\": {\"list\": \"recommended\", \"parameter\": \"contact current\", \"conditions\": \"85 degC\"}}",
       "{\"cases\": [\"nominal\", \"worst_case\"], \"max\": 0.2, \"unit\": \"A\", \"evidence\": \"x\"}"}},
     {{"current:connector/c_j1/worst_case", FAIL, "above_rating", "0.2635 A", "-0.1035 A"}}},
    {"above the policy only",
     {{MODEL, "\"id\": \"connector\"", "{\"cases\": [\"nominal\", \"worst_case\"], \"rating\": {\"list\": \"recommended\", \"parameter\": \"contact current\", \"conditions\": \"85 degC\"}}",
       "{\"cases\": [\"nominal\", \"worst_case\"], \"max\": 0.3, \"unit\": \"A\", \"evidence\": \"x\"}"}},
     {{"current:connector/c_j1/worst_case", FAIL, "above_derated_limit", "0.2635 A", "-0.0235 A"}}},
    {"an absolute maximum is not an operating limit",
     {{MODEL, "\"id\": \"absolute-voltage\"", "\"factor\": 0.7", "\"factor\": 1"}},
     {{"voltage:polarity/c_q1/worst_case", OPEN, "absolute_maximum_only", NULL, NULL}}},
    {"an absolute maximum without its name",
     {{MODEL, "\"id\": \"absolute-voltage\"", "\"factor\": 0.7", "\"factor\": 1"},
      {MODEL, "\"id\": \"polarity\"", "{\"cases\": [\"nominal\", \"worst_case\"], \"rating\": {\"list\": \"absolute_maximum\", \"parameter\": \"gate-source voltage\", \"conditions\": \"any\"}}",
       "{\"cases\": [\"nominal\", \"worst_case\"], \"max\": 12, \"unit\": \"V\", \"evidence\": \"x\"}"}},
     {{"voltage:polarity/c_q1/worst_case", OPEN, "absolute_maximum_only", NULL, NULL}}},
    {"the curve is too short",
     {{MODEL, "\"id\": \"r4\"", "{\"temperature\": -55, \"limit\": 125}", "{\"temperature\": 0, \"limit\": 125}"}},
     {{"power:r4/c_r4/worst_case", OPEN, "outside_curve", NULL, NULL},
      {"power:r4/c_r4/nominal", PASS, "", "0.084598074548 W", "0.015401925452 W"}}},
    {"too hot",
     {{MODEL, "\"id\": \"regulator\"", "\"max\": 80, \"unit\": \"K/W\"", "\"max\": 300, \"unit\": \"K/W\""}},
     {{"temperature:regulator/c_u1/worst_case", FAIL, "above_temperature_limit", "124.89 degC", "-9.89 degC"}}},
    {"too cold",
     {{MODEL, "\"environment\"", "\"min\": -20", "\"min\": -45"}},
     {{"temperature:sensor/c_u3/worst_case", FAIL, "below_temperature_limit", "-45 degC", "-5 degC"}}},
    {"the ambient range is too small",
     {{MODEL, "\"environment\"", "\"max\": 60", "\"max\": 50"}},
     {{"ambient:PWR-01/worst_case", FAIL, "ambient_range_too_small", "50 degC", "-10 degC"}}},
    {"no policy",
     {{MODEL, "\"id\": \"filter\"", ", \"policy\": \"current\"", ""}},
     {{"current:filter/c_fb1/worst_case", OPEN, "missing_policy", NULL, NULL}}},
    {"no limit",
     {{MODEL, "\"id\": \"driver\"", "\"limit\": {\"cases\": [\"nominal\", \"worst_case\"], \"rating\": {\"list\": \"recommended\", \"parameter\": \"supply voltage\", \"conditions\": \"-40 to 105 degC\"}},", ""}},
     {{"voltage:driver/c_u4/worst_case", OPEN, "missing_limit", NULL, NULL}}},
    {"no evidence",
     {{MODEL, "\"id\": \"controller\"", "\"Controller page 25, four-layer board\"", "\"\""}},
     {{"temperature:controller/c_u2/worst_case", OPEN, "missing_evidence", NULL, NULL}}},
    {"no number for the case",
     {{MODEL, "\"id\": \"controller\"", "\"power\": {\"applied\": {\"cases\": [\"nominal\", \"worst_case\"]", "\"power\": {\"applied\": {\"cases\": [\"nominal\"]"}},
     {{"temperature:controller/c_u2/worst_case", OPEN, "missing_number", NULL, NULL},
      {"temperature:controller/c_u2/nominal", PASS, "", "41.56 degC", "73.44 degC"}}},
    {"an unknown rating",
     {{MODEL, "\"id\": \"driver\"", "\"parameter\": \"supply voltage\"", "\"parameter\": \"supply\""}},
     {{"voltage:driver/c_u4/worst_case", OPEN, "missing_rating", NULL, NULL}}},
    {"two different numbers",
     {{MODEL, "\"environment\"", "{\"cases\": [\"nominal\"], \"value\": 25", "{\"cases\": [\"nominal\", \"worst_case\"], \"value\": 25"}},
     {{"temperature:driver/c_u4/worst_case", OPEN, "conflicting_sources", NULL, NULL}}},
    {"the circuit has another resistance",
     {{CIRCUIT, "\"R4\"", "\"resistance\": 300", "\"resistance\": 330"}},
     {{"power:r4/c_r4/worst_case", OPEN, "resistance_conflict", NULL, NULL}}},
    {"the voltage of a net is not known",
     {{MODEL, "\"id\": \"r1\"", "\"applied\": {\"cases\": [\"nominal\", \"worst_case\"], \"max\": 3.45, \"unit\": \"V\", \"evidence\": \"Highest voltage of V3V3\"}", "\"between\": [\"1\", \"2\"]"}},
     {{"voltage:r1/c_r1/worst_case", OPEN, "unknown_net_voltage", NULL, NULL},
      {"power:r1/c_r1/worst_case", OPEN, "unknown_net_voltage", NULL, NULL}}},
    {"a quantity without a statement",
     {{MODEL, "\"id\": \"driver\"", "\"current\": {\"not_relevant\": \"The rail check has the supply current\"},", ""}},
     {{"current:driver/c_u4/worst_case", OPEN, "not_stated", NULL, NULL}}},
    {"a switching regulator",
     {{RAILS, "\"id\": \"ldo\"", "\"linear\"", "\"switching\""},
      {RAILS, "\"id\": \"ldo\"", "\"dropout\": {\"cases\": [\"nominal\", \"worst_case\"], \"max\": 300, \"unit\": \"mV\"", "\"efficiency\": {\"cases\": [\"nominal\", \"worst_case\"], \"min\": 0.9"}},
     {{"temperature:regulator/c_u1/worst_case", PASS, "", "64.875334 degC", "50.124666 degC"}}},
    {"a value of the rail check is missing",
     {{RAILS, "\"id\": \"controller\"", "\"continuous\": {\"cases\": [\"nominal\", \"worst_case\"]", "\"continuous\": {\"cases\": [\"nominal\"]"}},
     {{"temperature:regulator/c_u1/worst_case", OPEN, "rail_check", NULL, NULL}}},
    {"a part without a declaration",
     {{MODEL, "\"id\": \"driver\", \"components\"", NULL, NULL}},
     {{"scope:component/c_u4", OPEN, "undeclared_part", NULL, NULL}}},
    {"the pin has no net",
     {{CIRCUIT, "\"p_d2_1\"], \"connected", NULL, NULL}},
     {{"voltage:host-clamp/c_d2/worst_case", OPEN, "open_pin", NULL, NULL}}},
    {"a calculation outside the integer range",
     {{MODEL, "\"id\": \"controller\"", "\"max\": 60, \"unit\": \"K/W\"", "\"max\": 9000000, \"unit\": \"K/W\""},
      {MODEL, "\"id\": \"controller\"", "\"max\": 276, \"unit\": \"mW\"", "\"max\": 9000000, \"unit\": \"W\""}},
     {{"temperature:controller/c_u2/worst_case", OPEN, "value_overflow", NULL, NULL}}},
    {"another part number",
     {{CIRCUIT, "\"U4\"", "\"CPS-DRV-2\"", "\"CPS-DRV-3\""}},
     {{"voltage:driver/c_u4/worst_case", OPEN, "part_number_conflict", NULL, NULL}}}};

static const Rule g_network_rules[] = {
    {"a wide top resistor",
     {{MODEL, "\"id\": \"r1\"", "\"tolerance\": 0.005", "\"tolerance\": 0.02"}},
     {{"tolerance:logic-rail/worst_case", PASS, "", "3.419138757856 V", "0.030861242144 V"}}},
    {"a high reference",
     {{MODEL, "\"id\": \"logic-rail\"", "\"max\": 0.775", "\"max\": 0.8"}},
     {{"tolerance:logic-rail/worst_case", FAIL, "output_above_range", NULL, NULL}}},
    {"a low reference",
     {{MODEL, "\"id\": \"logic-rail\"", "\"min\": 0.765", "\"min\": 0.7"}},
     {{"tolerance:logic-rail/worst_case", FAIL, "output_below_range", "2.967657654018 V", "-0.182342345982 V"}}},
    {"a stated output is narrower than the source",
     {{MODEL, "\"id\": \"logic-rail\"", "\"evidence\": \"Regulator page 6", "\"output\": {\"cases\": [\"nominal\", \"worst_case\"], \"min\": 3.2, \"max\": 3.38, \"unit\": \"V\", \"evidence\": \"x\"}, \"evidence\": \"Regulator page 6"}},
     {{"tolerance:logic-rail/worst_case", FAIL, "output_above_range", "3.380254364358 V", "-0.000254364358 V"}}},
    {"resistors that are not connected",
     {{MODEL, "\"id\": \"logic-rail\"", "\"bottom\": \"c_r2\"", "\"bottom\": \"c_r3\""}},
     {{"tolerance:logic-rail/worst_case", FAIL, "network_not_connected", NULL, NULL}}},
    {"the resistors in the wrong order",
     {{MODEL, "\"id\": \"logic-rail\"", "\"top\": \"c_r1\", \"bottom\": \"c_r2\"", "\"top\": \"c_r2\", \"bottom\": \"c_r1\""}},
     {{"tolerance:logic-rail/worst_case", FAIL, "network_not_connected", NULL, NULL}}},
    {"a divider",
     {{MODEL, "\"id\": \"logic-rail\"", "\"feedback\"", "\"divider\""},
      {MODEL, "\"id\": \"logic-rail\"", "\"reference\"", "\"no_current\": [\"c_u1\"], \"output\""}},
     {{"tolerance:logic-rail/worst_case", FAIL, "output_below_range", "0.722208963248 V", "-0.042791036752 V"}}}};

static const Rule g_fault_rules[] = {
    {"a surge above the clamp",
     {{MODEL, "\"id\": \"input-surge\", \"kind\"", "\"min\": 2", "\"min\": 1"}},
     {{"protection:input-surge/input-surge/worst_case", FAIL, "protection_overloaded", "48 A", "-18 A"},
      {"fault:input-surge/c_u1.1/worst_case", FAIL, "exposed", "48 V", "-36 V"},
      {"fault:input-surge/c_u2.1/worst_case", FAIL, "exposed", "48 V", "-42 V"},
      {"fault:input-surge/c_u2.4/worst_case", FAIL, "exposed", "48 V", "-42 V"}}},
    {"no surge clamp",
     {{MODEL, "\"id\": \"input-surge\", \"component\"", NULL, NULL}},
     {{"fault:input-surge/c_u4.1/worst_case", FAIL, "exposed", "48 V", "-38 V"},
      {"fault:input-surge/c_d1.1/worst_case", FAIL, "exposed", "48 V", "-42 V"},
      {"fault:input-surge/c_u3.1/worst_case", FAIL, "exposed", "48 V", "-42 V"}}},
    {"a clamp for another test",
     {{MODEL, "\"id\": \"input-surge\", \"component\"", "SYN-SURGE-1, level 2", "SYN-SURGE-1, level 1"}},
     {{"protection:input-surge/input-surge/worst_case", OPEN, "different_test_standard", NULL, NULL},
      {"fault:input-surge/c_u4.1/worst_case", OPEN, "different_test_standard", NULL, NULL}}},
    {"no source impedance",
     {{MODEL, "\"id\": \"input-surge\", \"kind\"", "\"impedance\": {\"cases\": [\"nominal\", \"worst_case\"], \"min\"", "\"impedance\": {\"cases\": [\"nominal\"], \"min\""}},
     {{"protection:input-surge/input-surge/worst_case", OPEN, "missing_number", NULL, NULL},
      {"protection:input-surge/input-surge/nominal", PASS, "", "24 A", "6 A"}}},
    {"a negative surge",
     {{MODEL, "\"id\": \"input-surge\", \"kind\"", "\"max\": 48", "\"min\": -48, \"max\": 48"}},
     {{"fault:input-surge/c_u1.1/worst_case", FAIL, "exposed", "-9.2 V", "-8.9 V"}}},
    {"a weak barrier",
     {{MODEL, "\"id\": \"reverse-input\"", "\"min\": -20", "\"min\": -5"}},
     {{"protection:input-reversed/reverse-input/worst_case", FAIL, "not_blocked", "-5.25 V", "-0.25 V"},
      {"fault:input-reversed/c_u4.1/worst_case", FAIL, "exposed", "-5.25 V", "-4.95 V"},
      {"fault:input-reversed/c_u2.1/worst_case", FAIL, "exposed", "-5.25 V", "-4.95 V"}}},
    {"no barrier",
     {{MODEL, "\"id\": \"reverse-input\"", NULL, NULL}},
     {{"fault:input-reversed/c_u1.1/worst_case", FAIL, "exposed", "-5.25 V", "-4.95 V"},
      {"fault:input-esd/c_u4.1/worst_case", FAIL, "exposed", "-9.2 V", "-8.9 V"}}},
    {"no signal clamp",
     {{MODEL, "\"id\": \"host-esd\", \"component\"", NULL, NULL}},
     {{"fault:host-esd/c_u2.3/worst_case", FAIL, "exposed", "-8000 V", "-7999.5 V"}}}};

static const Rule g_effect_rules[] = {
    {"a rating of the pin for the same test",
     {{MODEL, "\"id\": \"host-esd\", \"component\"", NULL, NULL},
      {MODEL, "\"id\": \"controller-inputs\"", "\"survives\"", "\"esd\": {\"cases\": [\"nominal\", \"worst_case\"], \"max\": 10, \"unit\": \"kV\", \"evidence\": \"x\"}, \"standard\": \"SYN-ESD-1, contact\", \"survives\""}},
     {{"fault:host-esd/c_u2.3/worst_case", PASS, "", "8000 V", "2000 V"}}},
    {"a rating of the pin for another test",
     {{MODEL, "\"id\": \"host-esd\", \"component\"", NULL, NULL},
      {MODEL, "\"id\": \"controller-inputs\"", "\"survives\": {\"cases\": [\"nominal\", \"worst_case\"], \"rating\": {\"list\": \"absolute_maximum\", \"parameter\": \"input voltage\", \"conditions\": \"any\"}}", "\"esd\": {\"cases\": [\"nominal\", \"worst_case\"], \"max\": 10, \"unit\": \"kV\", \"evidence\": \"x\"}, \"standard\": \"component model\""}},
     {{"fault:host-esd/c_u2.3/worst_case", OPEN, "different_test_standard", NULL, NULL}}},
    {"a pin without a statement",
     {{MODEL, "\"id\": \"driver-supply\"", NULL, NULL}},
     {{"fault:input-surge/c_u4.1/worst_case", OPEN, "no_withstand", NULL, NULL}}},
    {"a converter without a statement",
     {{MODEL, "\"id\": \"regulator-input\"", NULL, NULL}},
     {{"fault:input-surge/c_u2.1/worst_case", OPEN, "no_withstand", NULL, NULL}}},
    {"one bound",
     {{MODEL, "\"id\": \"regulator-output\"", "\"min\": -0.3, ", ""}},
     {{"fault:feedback-open/c_u1.3/worst_case", OPEN, "missing_bound", NULL, NULL}}},
    {"a driver without a supply",
     {{RAILS, "\"id\": \"host-tx\"", "\"max\": 3.4", "\"max\": 3.7"}},
     {{"back_power:controller-supply-open/c_u2.3/worst_case", FAIL, "back_power", "3.7 V", "-0.1 V"}}},
    {"too much current in the path",
     {{MODEL, "\"id\": \"regulator-limit\"", "\"max\": 600", "\"max\": 400"}},
     {{"short_circuit:logic-rail-short/c_c2/worst_case", FAIL, "short_circuit_current", "0.45 A", "-0.05 A"}}},
    {"no current limit",
     {{MODEL, "\"id\": \"regulator-limit\"", NULL, NULL}},
     {{"short_circuit:logic-rail-short/c_c2/worst_case", OPEN, "no_current_limit", NULL, NULL}}},
    {"a short of a signal",
     {{MODEL, "\"id\": \"logic-rail-short\"", "\"c_c2\"", "\"c_d2\""}},
     {{"short_circuit:logic-rail-short/c_j1.3/worst_case", OPEN, "no_current_limit", NULL, NULL},
      {"fault:logic-rail-short/c_u2.3/worst_case", SKIP, "signal_lost", NULL, NULL}}},
    {"a fault without a model",
     {{MODEL, "\"id\": \"polarity-open\"", "\"c_q1\", \"pins\": [\"3\"]", "\"c_d1\", \"pins\": [\"1\"]"}},
     {{"fault:polarity-open/worst_case", OPEN, "no_effect_model", NULL, NULL},
      {"scope:open/c_q1.3", OPEN, "undeclared_fault", NULL, NULL}}},
    {"a discharge on a return",
     {{MODEL, "\"id\": \"host-esd\", \"kind\"", "[\"3\"]", "[\"2\"]"}},
     {{"fault:host-esd/worst_case", SKIP, "return_net", NULL, NULL},
      {"scope:esd/c_j1.3", OPEN, "undeclared_fault", NULL, NULL}}},
    {"the bottom resistor of the feedback",
     {{MODEL, "\"id\": \"logic-rail-short\"", "\"c_c2\"", "\"c_r2\""}},
     {{"fault:logic-rail-short/c_u2.1/worst_case", PASS, "", "5.25 V", "0.75 V"}}}};

/* A resistor on another net for the power of a current. */
static const Rule g_more_part_rules[] = {
    {"the loss of a resistor from its current",
     {{MODEL, "\"id\": \"r4\"", "\"from\": \"voltage\"", "\"from\": \"current\""},
      {MODEL, "\"id\": \"r4\"", "\"current\": {\"not_relevant\": \"The power rating limits the current of a resistor\"}", "\"current\": {\"applied\": {\"cases\": [\"nominal\", \"worst_case\"], \"max\": 0.02, \"unit\": \"A\", \"evidence\": \"x\"}, \"limit\": {\"cases\": [\"nominal\", \"worst_case\"], \"max\": 0.03, \"unit\": \"A\", \"evidence\": \"x\"}, \"policy\": \"current\"}"}},
     {{"power:r4/c_r4/worst_case", FAIL, "above_derated_limit", "0.122354127 W", "-0.022354127 W"},
      {"current:r4/c_r4/worst_case", PASS, "", "0.02 A", "0.004 A"}}},
    {"the loss from the voltage and the current",
     {{MODEL, "\"id\": \"r4\"", "\"from\": \"voltage\"", "\"from\": \"voltage_and_current\""},
      {MODEL, "\"id\": \"r4\"", "\"current\": {\"not_relevant\": \"The power rating limits the current of a resistor\"}", "\"current\": {\"applied\": {\"cases\": [\"nominal\", \"worst_case\"], \"max\": 0.01, \"unit\": \"A\", \"evidence\": \"x\"}, \"limit\": {\"cases\": [\"nominal\", \"worst_case\"], \"max\": 0.03, \"unit\": \"A\", \"evidence\": \"x\"}, \"policy\": \"current\"}"}},
     {{"power:r4/c_r4/worst_case", PASS, "", "0.0525 W", "0.0475 W"}}},
    {"no ambient temperature for the case",
     {{MODEL, "\"environment\"", "\"cases\": [\"worst_case\"]", "\"cases\": [\"nominal\"]"},
      {MODEL, "\"environment\"", "{\"cases\": [\"nominal\"], \"value\": 25, \"unit\": \"degC\", \"evidence\": \"Enclosure note, revision A\"},", ""}},
     {{"temperature:driver/c_u4/worst_case", OPEN, "missing_number", NULL, NULL}}},
    {"no reason",
     {{MODEL, "\"id\": \"driver\"", "\"The rail check has the supply current\"", "\"\""}},
     {{"current:driver/c_u4/worst_case", OPEN, "missing_reason", NULL, NULL}}},
    {"no resistance",
     {{MODEL, "\"id\": \"r2\", \"components\"", NULL, NULL}},
     {{"tolerance:logic-rail/worst_case", OPEN, "missing_resistance", NULL, NULL}}},
    {"a display resistance that is different",
     {{CIRCUIT, "\"R4\"", "\"resistance\": 300", "\"resistance\": 300, \"display_resistance\": \"3k3\""}},
     {{"power:r4/c_r4/worst_case", OPEN, "resistance_conflict", NULL, NULL}}},
    {"a display resistance in another notation",
     {{CIRCUIT, "\"R4\"", "\"resistance\": 300", "\"resistance\": 300, \"display_resistance\": \"0.3k\""}},
     {{"power:r4/c_r4/worst_case", PASS, "", "0.093690986629 W", NULL}}},
    {"a value of the plan that is different",
     {{PLAN, "\"component\": \"c_r4\"", "\"component\": \"c_r4\"", "\"component\": \"c_r4\", \"value\": \"330\", \"overrides\": [{\"field\": \"resistance\", \"circuit\": \"300\", \"reason\": \"x\"}]"}},
     {{"power:r4/c_r4/worst_case", OPEN, "resistance_conflict", NULL, NULL}}},
    {"a value of the plan in place of the circuit",
     {{PLAN, "\"component\": \"c_r4\"", "\"component\": \"c_r4\"", "\"component\": \"c_r4\", \"value\": \"300\", \"overrides\": [{\"field\": \"resistance\", \"circuit\": \"330\", \"reason\": \"x\"}]"},
      {CIRCUIT, "\"R4\"", "\"resistance\": 300", "\"resistance\": 330"}},
     {{"power:r4/c_r4/worst_case", PASS, "", "0.093690986629 W", NULL}}}};

static const Rule g_more_network_rules[] = {
    {"a stated output that starts above the source",
     {{MODEL, "\"id\": \"logic-rail\"", "\"evidence\": \"Regulator page 6", "\"output\": {\"cases\": [\"nominal\", \"worst_case\"], \"min\": 3.3, \"max\": 3.6, \"unit\": \"V\", \"evidence\": \"x\"}, \"evidence\": \"Regulator page 6"}},
     {{"tolerance:logic-rail/worst_case", FAIL, "output_below_range", "3.243225864748 V", "-0.056774135252 V"}}},
    {"another part on the tap",
     {{CIRCUIT, "\"p_c1_1\"]", "n_v5", "n_fb"}},
     {{"tolerance:logic-rail/worst_case", OPEN, "network_load", NULL, NULL}}},
    {"another part on the tap without a current",
     {{CIRCUIT, "\"p_c1_1\"]", "n_v5", "n_fb"},
      {MODEL, "\"id\": \"logic-rail\"", "\"reference\"", "\"no_current\": [\"c_c1\"], \"reference\""}},
     {{"tolerance:logic-rail/worst_case", PASS, "", "3.380254364358 V", NULL}}},
    {"a divider with a part on its tap",
     {{MODEL, "\"id\": \"logic-rail\"", "\"feedback\"", "\"divider\""},
      {MODEL, "\"id\": \"logic-rail\"", "\"reference\"", "\"output\""}},
     {{"tolerance:logic-rail/worst_case", OPEN, "network_load", NULL, NULL}}},
    {"feedback resistors without a network",
     {{MODEL, "\"id\": \"logic-rail\", \"kind\"", NULL, NULL}},
     {{"scope:network/c_u1.4", OPEN, "undeclared_network", NULL, NULL}}}};

static const Rule g_level_rules[] = {
    {"a negative discharge",
     {{MODEL, "\"id\": \"host-esd\", \"kind\"", "\"max\": 8", "\"min\": -8, \"max\": -8"}},
     {{"protection:host-esd/host-esd/worst_case", PASS, "", "8000 V", "4000 V"},
      {"fault:host-esd/c_u2.3/worst_case", PASS, "", "-0.4 V", "0.1 V"}}},
    {"a negative discharge without a clamp",
     {{MODEL, "\"id\": \"host-esd\", \"kind\"", "\"max\": 8", "\"min\": -8, \"max\": -8"},
      {MODEL, "\"id\": \"host-esd\", \"component\"", NULL, NULL}},
     {{"fault:host-esd/c_u2.3/worst_case", FAIL, "exposed", "-8000 V", "-7999.5 V"}}},
    {"the larger side of a discharge",
     {{MODEL, "\"id\": \"host-esd\", \"kind\"", "\"max\": 8", "\"min\": -15, \"max\": 8"}},
     {{"protection:host-esd/host-esd/worst_case", FAIL, "protection_overloaded", "15000 V", "-3000 V"},
      {"fault:host-esd/c_u2.3/worst_case", FAIL, "exposed", "-15000 V", "-14999.5 V"}}},
    {"only a negative surge",
     {{MODEL, "\"id\": \"input-surge\", \"kind\"", "\"max\": 48", "\"min\": -48, \"max\": -48"}},
     {{"protection:input-surge/input-surge/worst_case", PASS, "", "24 A", "6 A"},
      {"fault:input-surge/c_u1.1/worst_case", FAIL, "exposed", "-9.2 V", "-8.9 V"}}},
    {"a clamp inside the normal voltage",
     {{MODEL, "\"id\": \"input-surge\", \"component\"", "\"max\": 9.2", "\"max\": 5"}},
     {{"fault:input-surge/c_u1.1/worst_case", OPEN, "clamp_below_supply", NULL, NULL}}},
    {"a barrier that starts below zero",
     {{MODEL, "\"id\": \"reverse-input\"", "\"min\": -20, \"max\": 0", "\"min\": -20, \"max\": -3"}},
     {{"protection:input-reversed/reverse-input/worst_case", PASS, "", "-5.25 V", "14.75 V"},
      {"fault:input-reversed/c_u4.1/worst_case", FAIL, "exposed", "-3 V", "-2.7 V"}}},
    {"a barrier for a positive surge",
     {{MODEL, "\"id\": \"input-surge\", \"component\"", NULL, NULL},
      {MODEL, "\"id\": \"reverse-input\"", "[\"reverse_input\", \"esd\"]", "[\"surge\"]"},
      {MODEL, "\"id\": \"reverse-input\"", "\"min\": -20, \"max\": 0", "\"min\": 11, \"max\": 60"},
      {MODEL, "\"id\": \"reverse-input\"", "\"min\": -0.1, \"max\": 0", "\"min\": 0, \"max\": 0.1"}},
     {{"protection:input-surge/reverse-input/worst_case", PASS, "", "48 V", "12 V"},
      {"fault:input-surge/c_u1.1/worst_case", PASS, "", "11 V", "1 V"},
      {"fault:input-surge/c_u4.1/worst_case", FAIL, "exposed", "11 V", "-1 V"}}},
    {"a barrier for both signs",
     {{MODEL, "\"id\": \"input-surge\", \"component\"", NULL, NULL},
      {MODEL, "\"id\": \"reverse-input\"", "[\"reverse_input\", \"esd\"]", "[\"surge\"]"},
      {MODEL, "\"id\": \"reverse-input\"", "\"min\": -20, \"max\": 0", "\"min\": -60, \"max\": 50"},
      {MODEL, "\"id\": \"reverse-input\"", "\"min\": -0.1, \"max\": 0", "\"min\": -0.1, \"max\": 6"}},
     {{"protection:input-surge/reverse-input/worst_case", PASS, "", "48 V", "2 V"},
      {"fault:input-surge/c_u4.1/worst_case", PASS, "", "-0.1 V", "0.2 V"}}}};

static const Rule g_path_rules[] = {
    {"the struck part itself",
     {{MODEL, "\"id\": \"regulator-output\"", "\"max\": 6", "\"max\": 5"}},
     {{"fault:regulator-return-open/c_u1.3/worst_case", FAIL, "exposed", "5.25 V", "-0.25 V"}}},
    {"a negative supply on a pulled-up signal",
     {{MODEL, "\"id\": \"reverse-input\"", NULL, NULL}},
     {{"fault:input-reversed/c_u2.4/worst_case", FAIL, "exposed", "-5.25 V", "-4.75 V"},
      {"fault:input-reversed/c_u3.3/worst_case", FAIL, "exposed", "-5.25 V", NULL}}},
    {"a discharge behind the converter",
     {{MODEL, "\"id\": \"host-esd\", \"kind\"", "\"c_j1\", \"pins\": [\"3\"]", "\"c_u3\", \"pins\": [\"1\"]"}},
     {{"fault:host-esd/c_u3.1/worst_case", FAIL, "exposed", "-8000 V", NULL},
      {"fault:host-esd/c_u2.1/worst_case", FAIL, "exposed", "-8000 V", NULL},
      {"fault:host-esd/c_u1.3/worst_case", FAIL, "exposed", "-8000 V", NULL},
      {"fault:host-esd/c_u4.1/worst_case", FAIL, "exposed", "-8000 V", NULL}}},
    {"the feedback pin is open",
     {{MODEL, "\"id\": \"feedback-open\"", "\"c_r1\", \"pins\": [\"1\"]", "\"c_u1\", \"pins\": [\"4\"]"}},
     {{"fault:feedback-open/c_u2.1/worst_case", PASS, "", "5.25 V", "0.75 V"}}},
    {"a short from a signal to the tap",
     {{MODEL, "\"id\": \"feedback-open\"", "\"kind\": \"open\", \"component\": \"c_r1\", \"pins\": [\"1\"]", "\"kind\": \"short\", \"component\": \"c_c1\", \"pins\": [\"1\", \"2\"]"},
      {CIRCUIT, "\"p_c1_1\"]", "n_v5", "n_host_tx"},
      {CIRCUIT, "\"p_c1_2\"]", "n_gnd", "n_fb"},
      {RAILS, "\"id\": \"host-tx\"", "\"max\": 3.4", "\"max\": 5.8"}},
     {{"fault:feedback-open/c_u1.4/worst_case", PASS, "", "5.8 V", "0.2 V"},
      {"fault:feedback-open/c_u2.3/worst_case", PASS, "", "5.8 V", "0.2 V"},
      {"short_circuit:feedback-open/c_j1.3/worst_case", OPEN, "no_current_limit", NULL, NULL},
      {"fault:feedback-open/c_u2.1/worst_case", PASS, "", "5.8 V", "0.2 V"}}},
    {"a pull-up without its supply",
     {{RAILS, "\"id\": \"irq-pull-up\"", "\"supply_pin\": \"1\", ", ""}},
     {{"fault:regulator-return-open/c_u2.4/worst_case", OPEN, "missing_supply_pin", NULL, NULL}}},
    {"an input without its supply",
     {{RAILS, "\"id\": \"controller-rx\"", "\"supply_pin\": \"1\", ", ""}},
     {{"back_power:controller-supply-open/c_u2.3/worst_case", OPEN, "missing_supply_pin", NULL, NULL}}},
    {"two outputs on one short",
     {{MODEL, "\"id\": \"logic-rail-short\"", "\"c_c2\", \"pins\": [\"1\", \"2\"]", "\"c_u2\", \"pins\": [\"3\", \"4\"]"}},
     {{"short_circuit:logic-rail-short/c_j1.3/worst_case", OPEN, "no_current_limit", NULL, NULL},
      {"short_circuit:logic-rail-short/c_u3.3/worst_case", OPEN, "no_current_limit", NULL, NULL}}},
    {"two supplies on one short",
     {{MODEL, "\"id\": \"logic-rail-short\"", "\"c_c2\"", "\"c_c2\""},
      {CIRCUIT, "\"p_c2_2\"]", "n_gnd", "n_vin"}},
     {{"short_circuit:logic-rail-short/c_c2/worst_case", OPEN, "no_effect_model", NULL, NULL}}},
    {"a clamp for two nets",
     {{MODEL, "\"id\": \"input-surge\", \"component\"", "\"c_d1\"", "\"c_u3\""},
      {MODEL, "\"id\": \"input-surge\", \"component\"", "{\"cases\": [\"nominal\", \"worst_case\"], \"rating\": {\"list\": \"absolute_maximum\", \"parameter\": \"peak pulse current\", \"conditions\": \"SYN-SURGE-1 pulse\"}}", "{\"cases\": [\"nominal\", \"worst_case\"], \"max\": 30, \"unit\": \"A\", \"evidence\": \"x\"}"}},
     {{"protection:input-surge/input-surge/worst_case", PASS, "", "24 A", "6 A"},
      {"protection:input-surge/input-surge.V3V3A/worst_case", PASS, "", "24 A", "6 A"},
      {"fault:input-surge/c_u4.1/worst_case", FAIL, "exposed", "48 V", "-38 V"}}}};

/* The roles of the pins that give a signal. */
static const Rule g_driver_rules[] = {
    {"a three-state output on one short",
     {{RAILS, "\"id\": \"host-tx\"", "\"output\"", "\"tri_state\""},
      {MODEL, "\"id\": \"logic-rail-short\"", "\"c_c2\"", "\"c_d2\""}},
     {{"short_circuit:logic-rail-short/c_j1.3/worst_case", OPEN, "no_current_limit", NULL, NULL}}},
    {"a three-state output without the supply of the input",
     {{RAILS, "\"id\": \"host-tx\"", "\"output\"", "\"tri_state\""},
      {RAILS, "\"id\": \"host-tx\"", "\"max\": 3.4", "\"max\": 3.7"}},
     {{"back_power:controller-supply-open/c_u2.3/worst_case", FAIL, "back_power", "3.7 V", "-0.1 V"}}},
    {"an open drain that is shorted to a return",
     {{MODEL, "\"id\": \"logic-rail-short\"", "\"c_c2\", \"pins\": [\"1\", \"2\"]", "\"c_u2\", \"pins\": [\"2\", \"4\"]"}},
     {{"fault:logic-rail-short/c_u3.3/worst_case", SKIP, "signal_lost", NULL, NULL}}},
    {"the pins of a voltage in the other order",
     {{MODEL, "\"id\": \"polarity\"", "[\"1\", \"2\"]", "[\"2\", \"1\"]"}},
     {{"voltage:polarity/c_q1/worst_case", PASS, "", "-5.25 V", "3.15 V"}}},
    {"the lowest voltage of the other pin",
     {{MODEL, "\"id\": \"polarity\"", "[\"1\", \"2\"]", "[\"1\", \"3\"]"}},
     {{"voltage:polarity/c_q1/worst_case", PASS, "", NULL, NULL}}},
    {"the ambient range starts too high",
     {{MODEL, "\"environment\"", "\"min\": -20", "\"min\": -10"}},
     {{"ambient:PWR-01/worst_case", FAIL, "ambient_range_too_small", "-10 degC", "-10 degC"}}},
    {"a negative supply on one of two pull-ups",
     {{MODEL, "\"id\": \"reverse-input\"", NULL, NULL},
      {RAILS, "\"id\": \"irq-pull-up\"", "\"c_r3\"", "\"c_r3\""},
      {CIRCUIT, "\"p_r3_1\"]", "n_v3v3", "n_v5"}},
     {{"fault:input-reversed/c_u2.4/worst_case", FAIL, "exposed", "-5.25 V", "-4.75 V"}}}};

/* Points of the second review. */
static const Rule g_gap_rules[] = {
    {"a rating with only a negative voltage",
     {{(FileId)(PARTS + 3), "\"gate-source voltage\"", "\"min\": -12, \"max\": 12", "\"max\": -4"}},
     {{"voltage:polarity/c_q1/worst_case", OPEN, "negative_limit", NULL, NULL}}},
    {"the wrong side of a rating",
     {{(FileId)(PARTS + 3), "\"gate-source voltage\"", "\"min\": -12, \"max\": 12", "\"min\": -4, \"max\": 12"},
      {MODEL, "\"id\": \"polarity\"", "[\"1\", \"2\"]", "[\"2\", \"1\"]"}},
     {{"voltage:polarity/c_q1/worst_case", FAIL, "above_rating", "-5.25 V", "-2.45 V"}}},
    {"the right side of a rating",
     {{(FileId)(PARTS + 3), "\"gate-source voltage\"", "\"min\": -12, \"max\": 12", "\"min\": -4, \"max\": 12"}},
     {{"voltage:polarity/c_q1/worst_case", PASS, "", "5.25 V", "3.15 V"}}},
    {"a requirement without the ambient temperature",
     {{REQUIREMENTS, "\"worst_case\"", "\"ambient\"", "\"ambient_air\""}},
     {{"ambient:requirements/worst_case", OPEN, "no_ambient_requirement", NULL, NULL},
      {"ambient:requirements/nominal", OPEN, NULL, NULL, NULL},
      {"ambient:PWR-01/worst_case", OPEN, NULL, NULL, NULL}}},
    {"a regulator output without its supply",
     {{RAILS, "\"id\": \"host-tx\"", "\"id\": \"host-tx\"", "\"id\": \"pg\", \"components\": [\"c_u1\"], \"pins\": [\"4\"], \"role\": \"output\", \"voh\": {\"cases\": [\"nominal\", \"worst_case\"], \"min\": 2, \"max\": 3, \"unit\": \"V\", \"evidence\": \"x\"}, \"evidence\": \"x\"}, {\"id\": \"host-tx\""}},
     {{"fault:input-surge/c_u1.4/worst_case", OPEN, "missing_supply_pin", NULL, NULL}}},
    {"a regulator input without its supply",
     {{CIRCUIT, "\"p_u1_4\"]", "n_fb", "n_host_tx"},
      {RAILS, "\"id\": \"host-tx\"", "\"id\": \"host-tx\"", "\"id\": \"enable\", \"components\": [\"c_u1\"], \"pins\": [\"4\"], \"role\": \"input\", \"evidence\": \"x\"}, {\"id\": \"host-tx\""}},
     {{"back_power:polarity-open/c_u1.4/worst_case", OPEN, "missing_supply_pin", NULL, NULL}}},
    {"an excluded net without a reason",
     {{RAILS, "\"id\": \"controller-irq\"", NULL, NULL},
      {RAILS, "\"id\": \"sensor-int\"", NULL, NULL},
      {RAILS, "\"id\": \"irq-pull-up\"", NULL, NULL},
      {RAILS, "\"net\": \"IRQ\"", NULL, NULL},
      {RAILS, "\"net\": \"FB\"", "\"net\": \"FB\"", "\"net\": \"IRQ\", \"reason\": \"x\"}, {\"net\": \"FB\""}},
     {{"scope:net/IRQ", OPEN, "excluded_net", NULL, NULL}}},
    {"an excluded net with a connector and a reason",
     {{RAILS, "\"id\": \"host-tx\"", NULL, NULL},
      {RAILS, "\"id\": \"controller-rx\"", NULL, NULL},
      {RAILS, "\"net\": \"HOST_TX\"", NULL, NULL},
      {RAILS, "\"net\": \"FB\"", "\"net\": \"FB\"", "\"net\": \"HOST_TX\", \"reason\": \"x\"}, {\"net\": \"FB\""},
      {MODEL, "\"exclusions\"", "\"component\": \"c_fb1\"", "\"net\": \"HOST_TX\", \"reason\": \"x\"}, {\"component\": \"c_fb1\""}},
     {{"scope:net/HOST_TX", SKIP, "excluded", NULL, NULL}}},
    {"an excluded net without a stated reason",
     {{MODEL, "\"exclusions\"", "\"component\": \"c_fb1\"", "\"net\": \"FB\", \"reason\": \"TBD\"}, {\"component\": \"c_fb1\""}},
     {{"scope:net/FB", OPEN, "missing_reason", NULL, NULL}}},
    {"another part on the tap of the feedback",
     {{CIRCUIT, "\"p_u2_4\"]", "n_irq", "n_fb"},
      {RAILS, "\"id\": \"controller-irq\"", NULL, NULL}},
     {{"scope:net/FB", OPEN, "excluded_net", NULL, NULL}}},
    {"an input on a rail without its supply",
     {{CIRCUIT, "\"p_u2_4\"]", "n_irq", "n_v5"},
      {MODEL, "\"id\": \"controller-supply-open\"", NULL, NULL}},
     {{"back_power:logic-rail-short/c_u2.4/worst_case", FAIL, "back_power", "5.25 V", NULL}}},
    {"a passive pin without its supply",
     {{(FileId)(PARTS + 6), "\"number\": \"3\"", "\"type\": \"input\"", "\"type\": \"passive\""},
      {RAILS, "\"id\": \"controller-rx\"", NULL, NULL}},
     {{"back_power:controller-supply-open/c_u2.3/worst_case", OPEN, "missing_supply_pin", NULL, NULL},
      {"back_power:regulator-short/c_u2.3/worst_case", OPEN, "missing_supply_pin", NULL, NULL}}},
    {"a passive pin with a reason",
     {{(FileId)(PARTS + 6), "\"number\": \"3\"", "\"type\": \"input\"", "\"type\": \"passive\""},
      {RAILS, "\"id\": \"controller-rx\"", NULL, NULL},
      {MODEL, "\"exclusions\"", "\"component\": \"c_fb1\"", "\"component\": \"c_u2\", \"pin\": \"3\", \"reason\": \"x\"}, {\"component\": \"c_fb1\""}},
     {{"back_power:controller-supply-open/c_u2.3/worst_case", SKIP, "excluded", NULL, NULL},
      {"back_power:regulator-short/c_u2.3/worst_case", SKIP, "excluded", NULL, NULL}}},
    {"a passive supply pin without a current",
     {{(FileId)(PARTS + 6), "\"number\": \"1\"", "\"type\": \"power_in\"", "\"type\": \"passive\""},
      {RAILS, "\"id\": \"controller\"", NULL, NULL},
      {RAILS, "\"id\": \"host-clamp\"", "\"id\": \"host-clamp\"", "\"id\": \"controller-idle\", \"components\": [\"c_u2\"], \"pins\": [\"1\"], \"no_load\": \"x\"}, {\"id\": \"host-clamp\""},
      {RAILS, "\"id\": \"controller-rx\"", "\"supply_pin\": \"1\", ", ""}},
     {{"back_power:logic-rail-short/c_u2.3/worst_case", OPEN, "missing_supply_pin", NULL, NULL}}},
    {"an excluded net on two pins of one part",
     {{CIRCUIT, "\"t_14\"", "{\"type\": \"source_trace\"", "{\"type\": \"source_net\", \"source_net_id\": \"n_loop\", \"name\": \"LOOP\"}, {\"type\": \"source_trace\""},
      {CIRCUIT, "\"p_u2_3\"]", "n_host_tx", "n_loop"},
      {CIRCUIT, "\"p_u2_4\"]", "n_irq", "n_loop"},
      {RAILS, "\"id\": \"controller-rx\"", NULL, NULL},
      {RAILS, "\"id\": \"controller-irq\"", NULL, NULL},
      {RAILS, "\"net\": \"FB\"", "\"net\": \"FB\"", "\"net\": \"LOOP\", \"reason\": \"x\"}, {\"net\": \"FB\""}},
     {{"scope:net/LOOP", OPEN, "excluded_net", NULL, NULL}}},
    {"an excluded net on one pin",
     {{CIRCUIT, "\"t_14\"", "{\"type\": \"source_trace\"", "{\"type\": \"source_net\", \"source_net_id\": \"n_loop\", \"name\": \"LOOP\"}, {\"type\": \"source_trace\""},
      {CIRCUIT, "\"p_u2_3\"]", "n_host_tx", "n_loop"},
      {RAILS, "\"id\": \"controller-rx\"", NULL, NULL},
      {RAILS, "\"net\": \"FB\"", "\"net\": \"FB\"", "\"net\": \"LOOP\", \"reason\": \"x\"}, {\"net\": \"FB\""}},
     {{"scope:net/LOOP", OPEN, NULL, NULL, NULL}}},
    {"an unknown part with two pins on the tap of the feedback",
     {{CIRCUIT, "\"p_d2_1\"]", "n_host_tx", "n_fb"}},
     {{"scope:net/FB", OPEN, "excluded_net", NULL, NULL}}},
    {"a capacitor on the tap of the feedback",
     {{CIRCUIT, "\"p_d2_1\"]", "n_host_tx", "n_fb"},
      {CIRCUIT, "\"name\": \"D2\"", "\"name\": \"D2\"", "\"name\": \"D2\", \"capacitance\": 1e-10"}},
     {{"scope:net/FB", OPEN, NULL, NULL, NULL}}},
    {"a passive strap on a rail",
     {{(FileId)(PARTS + 6), "\"number\": \"4\"", "\"type\": \"input\"", "\"type\": \"passive\""},
      {CIRCUIT, "\"p_u2_4\"]", "n_irq", "n_v5"},
      {RAILS, "\"id\": \"controller-irq\"", NULL, NULL},
      {RAILS, "\"id\": \"host-clamp\"", "\"id\": \"host-clamp\"", "\"id\": \"strap\", \"components\": [\"c_u2\"], \"pins\": [\"4\"], \"no_load\": \"x\"}, {\"id\": \"host-clamp\""}},
     {{"back_power:logic-rail-short/c_u2.4/worst_case", OPEN, "missing_supply_pin", NULL, NULL}}},
    {"a passive strap on a rail with a reason",
     {{(FileId)(PARTS + 6), "\"number\": \"4\"", "\"type\": \"input\"", "\"type\": \"passive\""},
      {CIRCUIT, "\"p_u2_4\"]", "n_irq", "n_v5"},
      {RAILS, "\"id\": \"controller-irq\"", NULL, NULL},
      {RAILS, "\"id\": \"host-clamp\"", "\"id\": \"host-clamp\"", "\"id\": \"strap\", \"components\": [\"c_u2\"], \"pins\": [\"4\"], \"no_load\": \"x\"}, {\"id\": \"host-clamp\""},
      {MODEL, "\"exclusions\"", "\"component\": \"c_fb1\"", "\"component\": \"c_u2\", \"pin\": \"4\", \"reason\": \"x\"}, {\"component\": \"c_fb1\""}},
     {{"back_power:logic-rail-short/c_u2.4/worst_case", SKIP, "excluded", NULL, NULL}}},
    {"a passive strap with a current on a rail",
     {{(FileId)(PARTS + 6), "\"number\": \"4\"", "\"type\": \"input\"", "\"type\": \"passive\""},
      {CIRCUIT, "\"p_u2_4\"]", "n_irq", "n_v5"},
      {RAILS, "\"id\": \"controller-irq\"", NULL, NULL},
      {RAILS, "\"id\": \"host-clamp\"", "\"id\": \"host-clamp\"", "\"id\": \"strap\", \"components\": [\"c_u2\"], \"pins\": [\"4\"], \"supply\": {\"cases\": [\"nominal\", \"worst_case\"], \"min\": 0, \"max\": 6, \"unit\": \"V\", \"evidence\": \"x\"}, \"continuous\": {\"cases\": [\"nominal\", \"worst_case\"], \"max\": 0.01, \"unit\": \"mA\", \"evidence\": \"x\"}}, {\"id\": \"host-clamp\""}},
     {{"back_power:logic-rail-short/c_u2.4/worst_case", OPEN, "missing_supply_pin", NULL, NULL}}},
    {"a passive strap with a current on a rail with a reason",
     {{(FileId)(PARTS + 6), "\"number\": \"4\"", "\"type\": \"input\"", "\"type\": \"passive\""},
      {CIRCUIT, "\"p_u2_4\"]", "n_irq", "n_v5"},
      {RAILS, "\"id\": \"controller-irq\"", NULL, NULL},
      {RAILS, "\"id\": \"host-clamp\"", "\"id\": \"host-clamp\"", "\"id\": \"strap\", \"components\": [\"c_u2\"], \"pins\": [\"4\"], \"supply\": {\"cases\": [\"nominal\", \"worst_case\"], \"min\": 0, \"max\": 6, \"unit\": \"V\", \"evidence\": \"x\"}, \"continuous\": {\"cases\": [\"nominal\", \"worst_case\"], \"max\": 0.01, \"unit\": \"mA\", \"evidence\": \"x\"}}, {\"id\": \"host-clamp\""},
      {MODEL, "\"exclusions\"", "\"component\": \"c_fb1\"", "\"component\": \"c_u2\", \"pin\": \"4\", \"reason\": \"x\"}, {\"component\": \"c_fb1\""}},
     {{"back_power:logic-rail-short/c_u2.4/worst_case", SKIP, "excluded", NULL, NULL}}},
    {"a switch without the supply of its control",
     {{CIRCUIT, "\"p_q1_2\"]", "n_gnd", "n_v3v3"},
      {RAILS, "\"id\": \"host-clamp\"", "\"id\": \"host-clamp\"", "\"id\": \"gate\", \"components\": [\"c_q1\"], \"pins\": [\"2\"], \"no_load\": \"x\"}, {\"id\": \"host-clamp\""}},
     {{"back_power:logic-rail-short/c_q1.1/worst_case", OPEN, "missing_supply_pin", NULL, NULL},
      {"back_power:logic-rail-short/c_q1.3/worst_case", OPEN, NULL, NULL, NULL}}},
    {"a pin without a net",
     {{(FileId)(PARTS + 6), "\"number\": \"4\"", "\"type\": \"input\"", "\"type\": \"passive\""},
      {CIRCUIT, "\"t_20\"", NULL, NULL},
      {RAILS, "\"id\": \"controller-irq\"", NULL, NULL},
      {RAILS, "\"id\": \"host-clamp\"", "\"id\": \"host-clamp\"", "\"id\": \"strap\", \"components\": [\"c_u2\"], \"pins\": [\"4\"], \"no_load\": \"x\"}, {\"id\": \"host-clamp\""},
      {RAILS, "\"id\": \"controller-rx\"", "\"supply_pin\": \"1\", ", ""}},
     {{"back_power:logic-rail-short/c_u2.3/worst_case", OPEN, "missing_supply_pin", NULL, NULL}}},
    {"a display value that the check cannot read",
     {{CIRCUIT, "\"name\": \"R1\"", "\"name\": \"R1\"", "\"name\": \"R1\", \"display_value\": \"22 kilohm\""}},
     {{"tolerance:logic-rail/worst_case", OPEN, "resistance_conflict", NULL, NULL}}},
    {"a display value without a number",
     {{CIRCUIT, "\"name\": \"R1\"", "\"name\": \"R1\"", "\"name\": \"R1\", \"display_value\": \"top\""}},
     {{"tolerance:logic-rail/worst_case", PASS, "", NULL, NULL}}},
    {"two converters above one feedback pin",
     {{(FileId)(PARTS + 4), "\"terminal_count\"", "4", "5"},
      {(FileId)(PARTS + 4), "\"pins\": [", "{", "{\"number\": \"5\", \"function\": \"OUT2\", \"type\": \"power_out\", \"unit\": 1, \"polarity\": \"none\", \"exposed_pad\": false, \"no_connect\": false, \"pads\": [\"5\"]}, {"},
      {CIRCUIT, "\"t_14\"", "{\"type\": \"source_trace\"", "{\"type\": \"source_port\", \"source_port_id\": \"p_u1_5\", \"source_component_id\": \"c_u1\", \"name\": \"pin5\", \"pin_number\": 5}, {\"type\": \"source_trace\", \"source_trace_id\": \"t_u1_5\", \"connected_source_port_ids\": [\"p_u1_5\"], \"connected_source_net_ids\": [\"n_host_tx\"]}, {\"type\": \"source_trace\""},
      {CIRCUIT, "\"p_r4_1\"]", "n_v5", "n_fb"},
      {CIRCUIT, "\"p_r4_2\"]", "n_gnd", "n_host_tx"},
      {RAILS, "\"id\": \"ldo\"", "\"id\": \"ldo\"", "\"id\": \"second\", \"component\": \"c_u1\", \"kind\": \"linear\", \"pins\": [\"5\"], \"input_pins\": [\"4\"], \"evidence\": \"x\"}, {\"id\": \"ldo\""},
      {MODEL, "\"id\": \"logic-rail\", \"kind\"", NULL, NULL}},
     {{"scope:network/c_u1.4", OPEN, "undeclared_network", NULL, NULL}}},
    {"a clamp on a signal pin is not a supply",
     {{RAILS, "\"id\": \"controller-rx\"", "\"supply_pin\": \"1\", ", ""},
      {RAILS, "\"id\": \"host-clamp\"", "\"id\": \"host-clamp\"", "\"id\": \"irq-clamp\", \"components\": [\"c_u2\"], \"pins\": [\"4\"], \"no_load\": \"x\"}, {\"id\": \"host-clamp\""}},
     {{"back_power:pull-up-open/c_u2.3/worst_case", OPEN, NULL, NULL, NULL},
      {"back_power:controller-supply-open/c_u2.3/worst_case", OPEN, "missing_supply_pin", NULL, NULL}}},
    {"a voltage behind a lost supply",
     {{CIRCUIT, "\"p_r4_1\"]", "n_v5", "n_vin"},
      {CIRCUIT, "\"p_r4_2\"]", "n_gnd", "n_v3v3a"}},
     {{"fault:input-reversed/c_u3.1/worst_case", FAIL, "exposed", "-5.25 V", "-4.95 V"},
      {"fault:input-reversed/c_u2.1/worst_case", FAIL, "exposed", "-5.25 V", "-4.95 V"}}},
    {"a short behind a series part",
     {{MODEL, "\"id\": \"logic-rail-short\"", "\"c_c2\"", "\"c_u3\""}},
     {{"short_circuit:logic-rail-short/c_u3/worst_case", PASS, "", "0.45 A", "0.15 A"},
      {"short_circuit:logic-rail-short/c_fb1.2/worst_case", FAIL, "short_circuit_current", "0.45 A", "-0.25 A"}}},
    {"a series part without a current limit",
     {{MODEL, "\"id\": \"logic-rail-short\"", "\"c_c2\"", "\"c_u3\""},
      {MODEL, "\"id\": \"filter\", \"components\": [\"c_fb1\"], \"voltage\"", "\"limit\": {\"cases\": [\"nominal\", \"worst_case\"], \"rating\": {\"list\": \"recommended\", \"parameter\": \"rated current\", \"conditions\": \"85 degC\"}}, ", ""}},
     {{"short_circuit:logic-rail-short/c_fb1.2/worst_case", OPEN, "missing_limit", NULL, NULL}}},
    {"a discharge on a series resistor",
     {{MODEL, "\"id\": \"host-esd\", \"kind\"", "\"c_j1\", \"pins\": [\"3\"]", "\"c_r1\", \"pins\": [\"2\"]"}},
     {{"fault:host-esd/c_u2.1/worst_case", FAIL, "exposed", "-8000 V", NULL}}},
    {"a clamp on a net without a known voltage",
     {{MODEL, "\"id\": \"host-esd\", \"kind\"", "\"c_j1\", \"pins\": [\"3\"]", "\"c_r1\", \"pins\": [\"2\"]"},
      {CIRCUIT, "\"p_d2_1\"]", "n_host_tx", "n_fb"}},
     {{"fault:host-esd/c_r2.1/worst_case", OPEN, "unknown_net_voltage", NULL, NULL}}},
    {"a discharge behind a barrier",
     {{MODEL, "\"id\": \"host-esd\", \"kind\"", "\"c_j1\", \"pins\": [\"3\"]", "\"c_u4\", \"pins\": [\"1\"]"}},
     {{"protection:host-esd/reverse-input/worst_case", OPEN, NULL, NULL, NULL},
      {"protection:host-esd/input-esd/worst_case", PASS, "", "8000 V", "7000 V"},
      {"fault:host-esd/c_u4.1/worst_case", FAIL, "exposed", "-8000 V", NULL}}}};

/* Points of the third review. */
static const Rule g_rare_rules[] = {
    {"a value of one of two sources",
     {{RAILS, "\"id\": \"ldo\"", "\"id\": \"ldo\"", "\"id\": \"second\", \"component\": \"c_u1\", \"kind\": \"external\", \"pins\": [\"4\"], \"evidence\": \"x\"}, {\"id\": \"ldo\""}},
     {{"current:regulator/c_u1/worst_case", OPEN, "other_source", NULL, NULL},
      {"temperature:regulator/c_u1/worst_case", OPEN, "other_source", NULL, NULL}}},
    {"a value of the source of another part",
     {{MODEL, "\"id\": \"polarity\", \"components\"", "\"source\": \"polarity\"", "\"source\": \"filter\""}},
     {{"current:polarity/c_q1/worst_case", OPEN, "other_source", NULL, NULL}}},
    {"a barrier without a stated input",
     {{MODEL, "\"id\": \"reverse-input\"", "\"c_q1\"", "\"c_r1\""},
      {MODEL, "\"id\": \"host-esd\", \"kind\"", "\"c_j1\", \"pins\": [\"3\"]", "\"c_r2\", \"pins\": [\"1\"]"}},
     {{"fault:host-esd/c_u2.1/worst_case", OPEN, "barrier_without_input", NULL, NULL},
      {"protection:host-esd/reverse-input/worst_case", OPEN, "barrier_without_input", NULL, NULL}}},
    {"a barrier for both signs without a stated input",
     {{MODEL, "\"id\": \"reverse-input\"", "\"c_q1\"", "\"c_r1\""},
      {MODEL, "\"id\": \"host-esd\", \"kind\"", "\"c_j1\", \"pins\": [\"3\"]", "\"c_r2\", \"pins\": [\"1\"]"},
      {MODEL, "\"id\": \"reverse-input\"", "\"min\": -20, \"max\": 0", "\"min\": -9000, \"max\": 9000"}},
     {{"fault:host-esd/c_u2.1/worst_case", PASS, "", "-0.1 V", "0.2 V"}}},
    {"a lost supply after a voltage",
     {{CIRCUIT, "\"p_r4_1\"]", "n_v5", "n_vin"},
      {CIRCUIT, "\"p_r4_2\"]", "n_gnd", "n_v3v3a"},
      {CIRCUIT, "\"p_u3_3\"]", "n_irq", "n_host_tx"},
      {RAILS, "\"id\": \"polarity\"", "\"c_q1\", \"kind\": \"pass\", \"pins\": [\"3\"]", "\"c_fb1\", \"kind\": \"pass\", \"pins\": [\"2\"]"},
      {RAILS, "\"id\": \"filter\"", "\"c_fb1\", \"kind\": \"pass\", \"pins\": [\"2\"]", "\"c_q1\", \"kind\": \"pass\", \"pins\": [\"3\"]"}},
     {{"fault:input-reversed/c_u3.1/worst_case", FAIL, "exposed", "-5.25 V", NULL},
      {"back_power:input-reversed/c_u3.3/worst_case", PASS, "", "3.4 V", "0.2 V"}}},
    {"a shorted resistor of the feedback",
     {{MODEL, "\"id\": \"feedback-open\"", "\"kind\": \"open\", \"component\": \"c_r1\", \"pins\": [\"1\"]", "\"kind\": \"short\", \"component\": \"c_r1\", \"pins\": [\"1\", \"2\"]"}},
     {{"fault:feedback-open/c_u1.4/worst_case", PASS, "", "5.25 V", "0.75 V"}}},
    {"a supply below the rated range",
     {{(FileId)(PARTS + 8), "\"supply voltage\"", "\"min\": 4.5", "\"min\": 5"}},
     {{"voltage:driver/c_u4/worst_case", FAIL, "below_rating", "4.7 V", "-0.3 V"}}},
    {"a stated range with two signs",
     {{MODEL, "\"id\": \"polarity\"", "{\"cases\": [\"nominal\", \"worst_case\"], \"rating\": {\"list\": \"absolute_maximum\", \"parameter\": \"gate-source voltage\", \"conditions\": \"any\"}}", "{\"cases\": [\"nominal\", \"worst_case\"], \"min\": -9, \"max\": 9, \"unit\": \"V\", \"evidence\": \"x\"}"}},
     {{"voltage:polarity/c_q1/worst_case", PASS, "", "5.25 V", "1.05 V"}}},
    {"a limit with one number",
     {{MODEL, "\"id\": \"driver\", \"components\"", "{\"cases\": [\"nominal\", \"worst_case\"], \"rating\": {\"list\": \"recommended\", \"parameter\": \"supply voltage\", \"conditions\": \"-40 to 105 degC\"}}", "{\"cases\": [\"nominal\", \"worst_case\"], \"value\": 50, \"unit\": \"V\", \"evidence\": \"x\"}"}},
     {{"voltage:driver/c_u4/worst_case", PASS, "", "5.25 V", "44.75 V"}}},
    {"a negative current rating",
     {{MODEL, "\"id\": \"logic-rail-short\"", "\"c_c2\"", "\"c_u3\""},
      {(FileId)(PARTS + 5), "\"rated current\"", "\"max\": 200", "\"max\": -200"}},
     {{"short_circuit:logic-rail-short/c_fb1.2/worst_case", OPEN, "negative_limit", NULL, NULL}}}};

static const Rule g_scope_rules[] = {
    {"a short that is not through the regulator",
     {{MODEL, "\"id\": \"regulator-short\"", "[\"1\", \"3\"]", "[\"3\", \"4\"]"}},
     {{"scope:short/c_u1.3", OPEN, "undeclared_fault", NULL, NULL}}},
    {"a second source in one part",
     {{RAILS, "\"id\": \"ldo\"", "\"id\": \"ldo\"", "\"id\": \"second\", \"component\": \"c_u1\", \"kind\": \"external\", \"pins\": [\"4\"], \"evidence\": \"x\"}, {\"id\": \"ldo\""}},
     {{"scope:surge/c_u1.4", OPEN, "undeclared_fault", NULL, NULL},
      {"scope:reverse_input/c_u1.4", OPEN, "undeclared_fault", NULL, NULL}}},
    {"an open pin that is not the return",
     {{MODEL, "\"id\": \"regulator-return-open\"", "[\"2\"]", "[\"3\"]"}},
     {{"scope:open/c_u1.3", OPEN, "undeclared_fault", NULL, NULL}}},
    {"no surge on the supply contact",
     {{MODEL, "\"id\": \"input-surge\", \"kind\"", "[\"1\"]", "[\"3\"]"}},
     {{"scope:surge/c_j1.1", OPEN, "undeclared_fault", NULL, NULL}}}};

/* An identifier names one result. */
static void expect_unique(TestState *state, const char *label)
{
    const CpStressCheck *check = &g_run.check;
    for (size_t i = 0U; i < check->result_count; ++i) {
        const char *id = check->results[i].id;
        if (find_result(id) != &check->results[i]) {
            check_cond(state, false, label, id);
        }
    }
}

static void test_rules(TestState *state, const Rule *rules, size_t count)
{
    for (size_t i = 0U; i < count; ++i) {
        CpStatus status = run_edited(state, rules[i].label, rules[i].edits);
        if (status == CP_STATUS_INPUT || status == CP_STATUS_INTERNAL) {
            check_cond(state, false, rules[i].label, g_run.error.path);
            continue;
        }
        accept_reviews();
        expect_unique(state, rules[i].label);
        for (size_t k = 0U; k < (size_t)MAX_EXPECTED
                            && rules[i].expected[k].id != NULL; ++k) {
            expect_result(state, rules[i].label, &rules[i].expected[k]);
        }
    }
}

/* Refusals */

typedef struct {
    Edit edit;
    const char *reason;
} Refusal;

static const Refusal g_refusals[] = {
    {{MODEL, "stress-model.v1", "model.v1", "model.v2"}, "unsupported_schema"},
    {{MODEL, "\"rails\"", "board.rails.json", "../board.rails.json"}, "invalid_path"},
    {{MODEL, "\"rails\"", "board.rails.json", "absent.rails.json"}, "unreadable_input"},
    {{MODEL, "\"rails\"", "\"rails\"", "\"extra\": 1, \"rails\""}, "unsupported_field"},
    {{MODEL, "\"id\": \"current\"", "\"factor\": 0.8", "\"factor\": 0"}, "invalid_value"},
    {{MODEL, "\"id\": \"current\"", "\"factor\": 0.8", "\"factor\": 1.1"}, "invalid_value"},
    {{MODEL, "\"id\": \"current\"", "\"factor\": 0.8", "\"margin_k\": 1"}, "conflicting_fields"},
    {{MODEL, "\"id\": \"temperature\"", "\"margin_k\": 10", "\"margin_k\": -1"}, "invalid_value"},
    {{MODEL, "\"id\": \"power\"", "\"id\": \"power\"", "\"id\": \"current\""}, "duplicate_id"},
    {{MODEL, "\"id\": \"sensor\"", "\"c_u3\"", "\"c_u9\""}, "unknown_component"},
    {{MODEL, "\"id\": \"sensor\"", "\"c_u3\"", "\"c_u4\""}, "duplicate_component"},
    {{MODEL, "\"id\": \"sensor-interrupt\"", "[\"3\"]", "[\"9\"]"}, "unknown_pin"},
    {{MODEL, "\"id\": \"sensor-interrupt\"", "[\"3\"]", "[\"1\"]"}, "duplicate_pin"},
    {{MODEL, "\"id\": \"sensor\"", "\"policy\": \"operating-voltage\"", "\"policy\": \"none\""}, "unknown_policy"},
    {{MODEL, "\"id\": \"sensor\"", "\"policy\": \"operating-voltage\"", "\"policy\": \"power\""}, "wrong_policy"},
    {{MODEL, "\"id\": \"filter\"", "\"source\": \"filter\"", "\"source\": \"none\""}, "unknown_source"},
    {{MODEL, "\"id\": \"filter\"", ", \"mode\": \"peak\"", ""}, "missing_field"},
    {{MODEL, "\"id\": \"filter\"", "\"mode\": \"peak\"", "\"mode\": \"always\""}, "invalid_value"},
    {{MODEL, "\"id\": \"input-reversed\"", "[\"1\"]", "[\"3\"]"}, "wrong_pin"},
    {{MODEL, "\"id\": \"input-surge\", \"component\"", "[\"surge\"]", "[\"short\"]"}, "conflicting_fields"},
    {{MODEL, "\"id\": \"input-surge\", \"component\"", "[\"surge\"]", "[\"flood\"]"}, "invalid_value"},
    {{MODEL, "\"id\": \"logic-rail-short\"", "[\"1\", \"2\"]", "[\"1\"]"}, "conflicting_fields"},
    {{MODEL, "\"id\": \"polarity-open\"", "\"pins\"", "\"impedance\": {\"cases\": [\"nominal\"], \"min\": 2, \"unit\": \"ohm\"}, \"pins\""}, "conflicting_fields"},
    {{MODEL, "\"id\": \"r4\"", "\"from\": \"voltage\"", "\"from\": \"voltage\", \"source\": \"ldo\", \"mode\": \"peak\""}, "conflicting_fields"},
    {{MODEL, "\"id\": \"r4\"", "\"unit\": \"ohm\"", "\"unit\": \"V\""}, NULL},
    {{MODEL, "\"id\": \"r4\"", "\"tolerance\": 0.01, ", ""}, "missing_field"},
    {{MODEL, "\"id\": \"r4\"", "\"temperature\": 70, \"limit\": 125", "\"temperature\": -60, \"limit\": 125"}, NULL},
    {{MODEL, "\"id\": \"regulator\"", "\"K/W\"", "\"W\""}, NULL},
    {{MODEL, "\"id\": \"connector\", \"components\"", "\"not_relevant\"", "\"limit\": 1, \"not_relevant\""}, "unsupported_field"},
    {{MODEL, "\"schema\"", "{", "["}, "invalid_json"},
    {{MODEL, "\"id\": \"input-esd\", \"component\"", "[\"esd\"], \"standard\": \"SYN-ESD-1, contact\"", "[\"esd\", \"surge\"], \"standard\": \"SYN-SURGE-1, level 2\""}, "duplicate_component"},
    {{MODEL, "\"id\": \"logic-rail\"", "\"reference\"", "\"no_current\": [\"c_none\"], \"reference\""}, "unknown_component"},
    {{RAILS, "\"id\": \"ldo\"", "\"c_u1\"", "\"c_u9\""}, "unknown_component"},
    {{MODEL, "\"id\": \"filter\", \"components\": [\"c_fb1\"], \"pins\"", "\"not_exposed\": \"A ferrite has no voltage limit to a return\", ", ""}, "conflicting_fields"},
    {{MODEL, "\"exclusions\"", "\"component\": \"c_fb1\", \"fault\": \"short\"", "\"net\": \"IRQ\""}, "unknown_net"},
    {{MODEL, "\"exclusions\"", "\"component\": \"c_fb1\", \"fault\": \"short\"", "\"component\": \"c_u2\", \"pin\": \"3\""}, "wrong_pin"},
    {{MODEL, "\"exclusions\"", "\"component\": \"c_fb1\", \"fault\": \"short\"", "\"component\": \"c_u2\", \"pin\": \"9\""}, "unknown_pin"},
    {{MODEL, "\"exclusions\"", "\"component\": \"c_fb1\", \"fault\": \"short\"", "\"component\": \"c_u2\", \"pin\": \"3\", \"fault\": \"short\""}, "unsupported_field"},
    {{MODEL, "\"exclusions\"", "\"component\": \"c_fb1\", \"fault\": \"short\"", "\"net\": \"NONE\""}, "unknown_net"},
    {{MODEL, "\"exclusions\"", "\"component\": \"c_fb1\", ", "\"component\": \"c_fb1\", \"net\": \"FB\", "}, "unsupported_field"},
    {{MODEL, "\"exclusions\"", "\"component\": \"c_fb1\"", "\"net\": \"FB\", \"reason\": \"x\"}, {\"net\": \"FB\", \"reason\": \"y\"}, {\"component\": \"c_fb1\""}, "duplicate_id"},
    {{MODEL, "\"id\": \"input-surge\", \"kind\"", "\"id\": \"input-surge\"", "\"id\": \"input-surge/c_u1.1\", \"kind\": \"open\", \"component\": \"c_c2\", \"pins\": [\"1\"]}, {\"id\": \"input-surge\""}, "duplicate_result"}};

static void test_refusals(TestState *state)
{
    for (size_t i = 0U; i < sizeof g_refusals / sizeof g_refusals[0]; ++i) {
        const Edit edits[MAX_EDITS] = {g_refusals[i].edit};
        const char *label = g_refusals[i].reason == NULL
            ? "refusal" : g_refusals[i].reason;
        CpStatus status = run_edited(state, label, edits);
        const char *reason = g_run.error.error.reason;
        bool same = (bool)(g_refusals[i].reason == NULL
                           || strcmp(reason, g_refusals[i].reason) == 0);
        char detail[512] = {0};
        (void)snprintf(detail, sizeof detail, "edit %zu gives %d %s at %s", i,
                       (int)status, reason, g_run.error.path);
        check_cond(state, (bool)(status == CP_STATUS_INPUT && same), label,
                   detail);
    }
}

/* Reviews */

static void test_reviews(TestState *state)
{
    static const Edit stale[MAX_EDITS] = {
        {MODEL, "\"id\": \"power\"", "\"factor\": 0.8", "\"factor\": 0.9"}};
    static const Edit record[MAX_EDITS] = {
        {PARTS + 9, "\"power\"", "\"max\": 125", "\"max\": 250"}};
    static const Edit missing[MAX_EDITS] = {
        {MODEL, "\"id\": \"input-reversed\"", "\"reviewer\": \"Fixture reviewer\"", "\"reviewer\": \"\""}};
    static const Expected stale_policy = {"power:r4/c_r4/worst_case", OPEN,
        "stale_review", NULL, NULL};
    static const Expected unreviewed = {
        "fault:input-reversed/c_u1.1/worst_case", OPEN, "unreviewed", NULL,
        NULL};
    check_cond(state, (bool)(run_edited(state, "stale policy", stale)
                             == CP_STATUS_GATE), "stale policy", "status");
    expect_result(state, "stale policy", &stale_policy);
    check_cond(state, (bool)(run_edited(state, "changed record", record)
                             == CP_STATUS_GATE), "changed record", "status");
    expect_result(state, "changed record", &stale_policy);
    CpStatus status = run_edited(state, "no review", missing);
    check_cond(state, (bool)(status == CP_STATUS_GATE), "no review", "status");
    expect_result(state, "no review", &unreviewed);
    check_cond(state, (bool)!g_run.check.ok, "no review", "the check passes");
}

typedef struct {
    const char *id;
    bool same; /* The digest is that of the row before it. */
    Edit edits[MAX_EDITS];
} DigestRow;

/* The digest of an exclusion covers the fitted pins on its net. */
static const DigestRow g_digests[] = {
    {"FB", false, {{MODEL, "\"exclusions\"", "\"component\": \"c_fb1\"", "\"net\": \"FB\", \"reason\": \"x\"}, {\"component\": \"c_fb1\""}}},
    {"FB", true,
     {{MODEL, "\"exclusions\"", "\"component\": \"c_fb1\"", "\"net\": \"FB\", \"reason\": \"x\"}, {\"component\": \"c_fb1\""},
      {CIRCUIT, "\"p_d2_1\"]", "n_host_tx", "n_irq"}}},
    {"FB", true,
     {{MODEL, "\"exclusions\"", "\"component\": \"c_fb1\"", "\"net\": \"FB\", \"reason\": \"x\"}, {\"component\": \"c_fb1\""},
      {CIRCUIT, "\"p_d2_1\"]", "n_host_tx", "n_fb"},
      {PLAN, "\"component\": \"c_d2\"", "true", "false"}}},
    {"FB", false,
     {{MODEL, "\"exclusions\"", "\"component\": \"c_fb1\"", "\"net\": \"FB\", \"reason\": \"x\"}, {\"component\": \"c_fb1\""},
      {CIRCUIT, "\"p_d2_1\"]", "n_host_tx", "n_fb"}}},
    {"c_u2.3", false,
     {{MODEL, "\"exclusions\"", "\"component\": \"c_fb1\"", "\"component\": \"c_u2\", \"pin\": \"3\", \"reason\": \"x\"}, {\"component\": \"c_fb1\""},
      {(FileId)(PARTS + 6), "\"number\": \"3\"", "\"type\": \"input\"", "\"type\": \"passive\""},
      {RAILS, "\"id\": \"controller-rx\"", NULL, NULL}}},
    {"c_u2.3", false,
     {{MODEL, "\"exclusions\"", "\"component\": \"c_fb1\"", "\"component\": \"c_u2\", \"pin\": \"3\", \"reason\": \"x\"}, {\"component\": \"c_fb1\""},
      {(FileId)(PARTS + 6), "\"number\": \"3\"", "\"type\": \"input\"", "\"type\": \"passive\""},
      {RAILS, "\"id\": \"controller-rx\"", NULL, NULL},
      {CIRCUIT, "\"p_d2_1\"]", "n_host_tx", "n_irq"}}}};

static void test_net_digest(TestState *state)
{
    char last[32] = {0};
    for (size_t i = 0U; i < sizeof g_digests / sizeof g_digests[0]; ++i) {
        const DigestRow *row = &g_digests[i];
        char detail[64] = {0};
        (void)snprintf(detail, sizeof detail, "row %zu", i);
        (void)run_edited(state, "net digest", row->edits);
        int at = cp_stress_find(&g_run.facts.model, CP_STRESS_DECL_EXCLUSION,
                                row->id);
        check_cond(state, (bool)(at >= 0), "net digest", detail);
        if (at < 0) {
            continue;
        }
        const char *digest = g_run.facts.model.items[at].digest;
        check_cond(state, (bool)((strcmp(last, digest) == 0) == row->same),
                   "net digest", detail);
        (void)snprintf(last, sizeof last, "%s", digest);
    }
}

/* Without a fault and without a part the check does not pass. */
static void test_empty(TestState *state)
{
    static const char *const text =
        "{\"schema\": \"copperline.stress-model.v1\", \"rails\": \"board.rails.json\"}";
    bool good = write_file("empty.stress.json", text);
    char path[CP_PATH_CAP] = {0};
    good = (bool)(good && cp_path_join(path, g_root, "empty.stress.json"));
    check_cond(state, (bool)(good && cp_stress_check_run(path, NULL, &g_run)
                             == CP_STATUS_GATE), "empty", "status");
    check_cond(state, (bool)(!g_run.check.ok && !g_run.check.complete
                             && g_run.check.counts.pass == 0U
                             && g_run.check.counts.not_checked > 15U),
               "empty", "counts");
}

/* A failed rail check stops a pass. */
static void test_rails_fail(TestState *state)
{
    static const Edit edits[MAX_EDITS] = {
        {RAILS, "\"id\": \"adapter\"", "\"min\": 1000", "\"min\": 200"}};
    (void)run_edited(state, "rails fail", edits);
    accept_reviews();
    check_cond(state, (bool)(g_run.rails.check.counts.fail > 0U
                             && g_run.check.counts.fail == 0U
                             && !g_run.check.ok), "rails fail",
               "the stress check passes");
}

/* Arithmetic */

static uint64_t g_random = 88172645463325252ULL;

static int64_t next_random(int64_t limit)
{
    g_random ^= g_random << 13U;
    g_random ^= g_random >> 7U;
    g_random ^= g_random << 17U;
    return (int64_t)(g_random % (uint64_t)limit);
}

/* The limit is not above the curve at any temperature of the range. */
static void test_curves(TestState *state)
{
    for (int round = 0; round < 2000; ++round) {
        CpStressPoint points[5];
        int64_t at = next_random(50) - 60;
        for (size_t i = 0U; i < 5U; ++i) {
            points[i] = (CpStressPoint){at * 1000000, next_random(1000000)};
            at += 1 + next_random(40);
        }
        int64_t low = points[0].temperature / 1000000
            + next_random((points[4].temperature - points[0].temperature)
                          / 1000000);
        int64_t high = low + next_random(points[4].temperature / 1000000 - low
                                         + 1);
        const CpStressRange range = {low * 1000000, high * 1000000};
        int64_t limit = 0;
        int64_t least = INT64_MAX;
        bool good = cp_stress_curve_limit(points, 5U, &range, &limit);
        for (int64_t t = low; t <= high; ++t) {
            size_t k = 0U;
            while (k < 3U && points[k + 1U].temperature < t * 1000000) {
                k++;
            }
            int64_t span = points[k + 1U].temperature - points[k].temperature;
            int64_t part = t * 1000000 - points[k].temperature;
            int64_t height = points[k + 1U].limit - points[k].limit;
            int64_t value = points[k].limit
                + (int64_t)(((double)height * (double)part) / (double)span);
            least = value < least ? value : least;
        }
        check_cond(state, (bool)(good && limit <= least + 1
                                 && limit >= least - 2), "curve", "limit");
    }
}

static void test_math(TestState *state)
{
    static const CpStressPoint zero_end[2] = {{0, 100}, {1000000, 0}};
    static const CpStressPoint open_end[2] = {{0, 100}, {1000000, 50}};
    const CpStressRange above = {0, 2000000};
    const CpStressRange below = {-1, 0};
    const CpStressRange backward = {5, 4};
    int64_t out = -1;
    char text[CP_RAIL_VALUE_CAP] = {0};
    check_cond(state, (bool)(cp_stress_curve_limit(zero_end, 2U, &above, &out)
                             && out == 0), "curve end", "zero");
    check_cond(state, (bool)(!cp_stress_curve_limit(open_end, 2U, &above, &out)
        && !cp_stress_curve_limit(zero_end, 2U, &below, &out)
        && !cp_stress_curve_limit(zero_end, 2U, &backward, &out)
        && !cp_stress_curve_limit(zero_end, 1U, &above, &out)), "curve end",
        "outside");
    /* 3 V across 7 ohm, 3 A through 7 ohm, 3 V times 7 A. */
    check_cond(state, (bool)(cp_stress_power_v2r(3000000000000, 7000000000000,
                                                 &out)
                             && out == 1285714285715), "power", "v2r");
    check_cond(state, (bool)(cp_stress_power_i2r(3000000000000, 7000000000000,
                                                 &out)
                             && out == 63000000000000), "power", "i2r");
    check_cond(state, (bool)(cp_stress_power_vi(3000000000000, 7000000000000,
                                                &out)
                             && out == 21000000000000), "power", "vi");
    static const CpStressPoint wide[2] = {{INT64_MIN, 100}, {INT64_MAX, 0}};
    const CpStressRange middle = {0, 0};
    check_cond(state, (bool)!cp_stress_curve_limit(wide, 2U, &middle, &out),
               "curve", "a temperature span outside the integer range");
    /* An inexact loss rounds up, and an inexact limit rounds down. */
    static const CpStressPoint rise[2] = {{0, 0}, {3, 1}};
    static const CpStressPoint fall[2] = {{0, 1}, {3, 0}};
    const CpStressRange third = {1, 1};
    int64_t small[4] = {0, 0, -1, -1};
    check_cond(state, (bool)(cp_stress_power_i2r(1, 1, &small[0])
        && cp_stress_power_v2r(1, 3000000000000, &small[1])
        && cp_stress_curve_limit(rise, 2U, &third, &small[2])
        && cp_stress_curve_limit(fall, 2U, &third, &small[3])
        && small[0] == 1 && small[1] == 1 && small[2] == 0 && small[3] == 0),
        "rounding", "a value rounds in favor of the part");
    check_cond(state, (bool)(!cp_stress_power_vi(INT64_MAX, INT64_MAX, &out)
        && !cp_stress_power_v2r(1, 0, &out)), "power", "overflow");
    check_cond(state, (bool)(cp_stress_format(-1500000, CP_DIM_TEMPERATURE,
                                              text)
                             && strcmp(text, "-1.5 degC") == 0), "format",
               text);
    check_cond(state, (bool)(cp_stress_format(1, CP_DIM_POWER, text)
                             && strcmp(text, "0.000000000001 W") == 0),
               "format", text);
}

/* Words and the report */

static void test_words(TestState *state)
{
    for (int i = 1; i < CP_STRESS_CODE_COUNT; ++i) {
        const char *name = cp_stress_code_name((CpStressCode)i);
        check_cond(state, (bool)(name != NULL && name[0] != '\0'
                                 && cp_stress_code_message((CpStressCode)i)[0]
                                    != '\0'), "words", "a code has no text");
        for (int k = 1; k < i; ++k) {
            check_cond(state, (bool)(strcmp(name, cp_stress_code_name(
                                                      (CpStressCode)k)) != 0),
                       "words", name);
        }
    }
    for (unsigned i = 0U; i < (unsigned)CP_STRESS_ASSUME_COUNT; ++i) {
        check_cond(state, (bool)(cp_stress_assumption_name(i)[0] != '\0'
                                 && cp_stress_assumption_message(i)[0] != '\0'),
                   "words", "an assumption has no text");
    }
    check_cond(state, (bool)(cp_stress_assumption_name(99U)[0] == '\0'
        && cp_stress_assumption_message(99U)[0] == '\0'
        && cp_stress_code_name(CP_STRESS_CODE_COUNT)[0] == '\0'
        && cp_stress_code_message(CP_STRESS_CODE_COUNT)[0] == '\0'), "words",
        "a word outside the table");
}

static bool write_report(char *out)
{
    CpSink sink;
    cp_sink_buffer(&sink, out, (size_t)REPORT_CAP);
    return cp_stress_report_write_sink(&g_run, &sink);
}

static void test_report(TestState *state)
{
    static const char *const needed[] = {
        "\"emc\":\"not_assessed\"", "\"safety\":\"not_assessed\"",
        "\"design_verified\":false", "\"demonstrated_by_calculation\"",
        "\"missing_model\"", "\"required_physical_tests\"",
        "Resistor page 2, figure 1", "Derating policy, line 6",
        "\"electrostatic_discharge\""};
    (void)run_fixture(g_names[MODEL]);
    check_cond(state, write_report(g_report), "report", "not written");
    for (size_t i = 0U; i < sizeof needed / sizeof needed[0]; ++i) {
        check_cond(state, (bool)(strstr(g_report, needed[i]) != NULL),
                   "report", needed[i]);
    }
    (void)run_fixture(g_names[MODEL]);
    check_cond(state, (bool)(write_report(g_other)
                             && strcmp(g_report, g_other) == 0), "report",
               "the same input gives another report");
    CpSink small;
    cp_sink_buffer(&small, g_other, 64U);
    (void)cp_stress_report_write_sink(&g_run, &small);
    check_cond(state, cp_sink_overflowed(&small), "report",
               "the sink does not know that the buffer is full");
}

static void test_arguments(TestState *state)
{
    CpRailError error;
    cp_zero_bytes(&error, sizeof error);
    check_cond(state, (bool)(!cp_stress_load(NULL, "", 0U, &g_run)
        && !cp_stress_load(g_root, NULL, 0U, &g_run)
        && !cp_stress_load(g_root, "", 0U, NULL)
        && !cp_stress_model_load(NULL, 0U, NULL, NULL, NULL)
        && cp_stress_check_run(NULL, NULL, &g_run) == CP_STATUS_INTERNAL
        && cp_stress_check_run("x", NULL, NULL) == CP_STATUS_INTERNAL
        && !cp_stress_report_write_sink(NULL, NULL)
        && !cp_stress_report_write(NULL, NULL)
        && cp_stress_cli_run(0, NULL, NULL) == (int)CP_STATUS_INTERNAL),
        "arguments", "a null pointer is accepted");
    cp_stress_evaluate(NULL);
    check_cond(state, (bool)(run_fixture("absent.json") == CP_STATUS_INPUT),
               "arguments", "absent file");
    /* The command and another caller can have two spellings of one path. */
    check_cond(state, (bool)(g_run.error.path[0] == '\0'),
               "arguments", "the error repeats the path of the caller");
}

static bool prepare(TestState *state, const char *scratch)
{
    bool good = cp_platform_canonical(g_root, scratch);
    for (size_t i = 0U; good && i < (size_t)FILE_COUNT; ++i) {
        good = read_file("fixtures/stress", g_names[i], g_base[i]);
        flatten(g_base[i]);
        good = (bool)(good && write_file(g_names[i], g_base[i]));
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
    test_curves(&state);
    test_words(&state);
    if (prepare(&state, argv[1])) {
        test_nominal(&state);
        test_variants(&state);
        test_assumptions(&state);
        test_rules(&state, g_part_rules,
                   sizeof g_part_rules / sizeof g_part_rules[0]);
        test_rules(&state, g_network_rules,
                   sizeof g_network_rules / sizeof g_network_rules[0]);
        test_rules(&state, g_fault_rules,
                   sizeof g_fault_rules / sizeof g_fault_rules[0]);
        test_rules(&state, g_effect_rules,
                   sizeof g_effect_rules / sizeof g_effect_rules[0]);
        test_rules(&state, g_more_part_rules,
                   sizeof g_more_part_rules / sizeof g_more_part_rules[0]);
        test_rules(&state, g_more_network_rules,
                   sizeof g_more_network_rules / sizeof g_more_network_rules[0]);
        test_rules(&state, g_level_rules,
                   sizeof g_level_rules / sizeof g_level_rules[0]);
        test_rules(&state, g_path_rules,
                   sizeof g_path_rules / sizeof g_path_rules[0]);
        test_rules(&state, g_driver_rules,
                   sizeof g_driver_rules / sizeof g_driver_rules[0]);
        test_rules(&state, g_gap_rules,
                   sizeof g_gap_rules / sizeof g_gap_rules[0]);
        test_rules(&state, g_rare_rules,
                   sizeof g_rare_rules / sizeof g_rare_rules[0]);
        test_rules(&state, g_scope_rules,
                   sizeof g_scope_rules / sizeof g_scope_rules[0]);
        test_refusals(&state);
        test_reviews(&state);
        test_net_digest(&state);
        test_empty(&state);
        test_rails_fail(&state);
        test_report(&state);
        test_arguments(&state);
    }
    (void)printf("%d checks, %d failures\n", state.checks, state.failures);
    return state.failures == 0 ? 0 : 1;
}
