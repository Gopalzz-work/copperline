/* Constraint model, width arithmetic and constraint evaluation tests. The
 * expected values come from the hand calculation in
 * fixtures/constraints/README.md. The working directory is the repository
 * root. The argument is an empty scratch directory, because a test can change
 * each input file. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../src/pcb.h"
#include "../src/pcb_eval.h"
#include "../src/pcb_math.h"
#include "../src/platform/platform.h"
#include "../src/text.h"

enum { FILE_CAP = 131072, FILE_COUNT = 7, MAX_EDITS = 12, RULES_CAP = 65536 };

typedef enum {
    MODEL = 0,
    PROFILE,
    RAILS,
    PLAN,
    CIRCUIT,
    REQUIREMENTS,
    RESISTOR
} FileId;

static const char *const g_names[FILE_COUNT] = {
    "nominal.constraints.json", "process.profile.json", "board.rails.json",
    "board.plan.json", "board.circuit.json", "requirements.json",
    "resistor.json"};

/* Replace the first find after the anchor. A NULL replacement removes the
 * object that has the anchor. If find is not NULL then, the object is a member
 * and find is its key. */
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
static char g_model[CP_PATH_CAP];
static CpPcbRun g_run;
static CpPcbCheck g_before;
static char g_rules[RULES_CAP];
static char g_other[RULES_CAP];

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

/* Remove the text from start to the end of the object, and one comma. */
static bool remove_from(char *text, size_t start, size_t inside)
{
    size_t end = inside;
    int depth = 0;
    while (text[end] != '\0' && (text[end] != '}' || depth > 0)) {
        depth += text[end] == '{' ? 1 : 0;
        depth -= text[end] == '}' ? 1 : 0;
        end++;
    }
    end++;
    size_t next = end + strspn(&text[end], " \r\n");
    if (text[next] == ',') {
        end = next + 1U;
    } else if (start > 0U) {
        start--;
        while (start > 0U && text[start] != ',' && text[start] != '['
               && text[start] != '{') {
            start--;
        }
        start += text[start] == ',' ? 0U : 1U;
    }
    (void)memmove(&text[start], &text[end], strlen(&text[end]) + 1U);
    return true;
}

static bool remove_object(char *text, size_t at)
{
    size_t start = at;
    int depth = 0;
    while (start > 0U && (text[start] != '{' || depth > 0)) {
        depth += text[start] == '}' ? 1 : 0;
        depth -= text[start] == '{' ? 1 : 0;
        start--;
    }
    /* The search back for the comma starts before the object. */
    return remove_from(text, start, at);
}

static bool remove_member(char *text, const char *anchor, const char *key)
{
    const char *at = strstr(anchor, key);
    const char *brace = at == NULL ? NULL : strchr(at, '{');
    if (at == NULL || brace == NULL) {
        return false;
    }
    return remove_from(text, (size_t)(at - text), (size_t)(brace - text) + 1U);
}

static bool apply_edit(const Edit *edit)
{
    char *text = g_text[edit->file];
    char *anchor = strstr(text, edit->anchor);
    if (anchor == NULL) {
        return false;
    }
    if (edit->with == NULL) {
        return edit->find == NULL
            ? remove_object(text, (size_t)(anchor - text))
            : remove_member(text, anchor, edit->find);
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

/* Apply the edits, load the files, and put the originals back. */
static bool load_edited(TestState *state, const char *label, const Edit *edits)
{
    bool good = true;
    for (size_t i = 0U; i < (size_t)FILE_COUNT; ++i) {
        (void)memcpy(g_text[i], g_base[i], sizeof g_text[i]);
    }
    for (size_t i = 0U; i < (size_t)MAX_EDITS && edits != NULL
                        && edits[i].anchor != NULL; ++i) {
        good = (bool)(apply_edit(&edits[i]) && good);
    }
    check_cond(state, good, label, "an edit does not apply");
    for (size_t i = 0U; i < (size_t)FILE_COUNT; ++i) {
        good = (bool)(write_file(g_names[i], g_text[i]) && good);
    }
    cp_zero_bytes(&g_run.error, sizeof g_run.error);
    cp_zero_bytes(&g_run.check, sizeof g_run.check);
    g_run.path[0] = '\0';
    g_run.file[0] = '\0';
    bool loaded = cp_pcb_load(g_model, &g_run);
    for (size_t i = 0U; i < (size_t)FILE_COUNT; ++i) {
        good = (bool)(write_file(g_names[i], g_base[i]) && good);
    }
    check_cond(state, good, label, "a scratch file cannot be written");
    return loaded;
}

/* The mutations test the rules, so each declaration counts as reviewed. */
static void accept_reviews(void)
{
    CpRailRun *rail = &g_run.rail;
    for (size_t i = 0U; i < rail->facts.model.count; ++i) {
        rail->facts.model.items[i].review = CP_RAIL_REVIEW_CURRENT;
    }
    for (size_t i = 0U; i < g_run.model.item_count; ++i) {
        g_run.model.items[i].review = CP_RAIL_REVIEW_CURRENT;
    }
    cp_rail_evaluate(&rail->facts, NULL, &rail->check);
}

static const CpPcbResult *find_in(const CpPcbCheck *check, const char *id)
{
    for (size_t i = 0U; i < check->result_count; ++i) {
        if (strcmp(check->results[i].id, id) == 0) {
            return &check->results[i];
        }
    }
    return NULL;
}

/* Expected results. Lengths are in nanometres. */

#define PASS CP_EVIDENCE_PASS
#define FAIL CP_EVIDENCE_FAIL
#define OPEN CP_EVIDENCE_NOT_CHECKED
#define NONE CP_PCB_NONE
#define END {MODEL, NULL, NULL, NULL}

typedef struct {
    const char *id;
    int64_t minimum;
    int64_t maximum;
    int64_t heating;
    int64_t drop;
    int64_t voltage;
    CpPcbBasis basis;
    const char *net;
    const char *source;
} Nominal;

static const Nominal g_nominal[] = {
    {"width:POWER/outer", 609730, 5000000, 387834, 609730, NONE,
     CP_PCB_BASIS_DROP, "V24", "rail:V24/nominal/startup"},
    {"width:LOGIC/outer", 235314, 20000000, 18710, 235314, NONE,
     CP_PCB_BASIS_DROP, "V5", "rail:V5/nominal/continuous"},
    {"width:LOGIC/inner", 484470, 20000000, 77040, 484470, NONE,
     CP_PCB_BASIS_DROP, "V5", "rail:V5/nominal/continuous"},
    {"width:RETURN/inner", 1596961, 20000000, 1596961, 1255326, NONE,
     CP_PCB_BASIS_HEATING, "GND", "return:GND/nominal/startup"},
    {"width:SIGNAL/inner", 100000, 20000000, 380, NONE, NONE,
     CP_PCB_BASIS_PROCESS, "FB", ""},
    {"width:PAIR/outer", 100000, 300000, 1844, NONE, NONE,
     CP_PCB_BASIS_PROCESS, "DATA+", ""},
    {"clearance:POWER/POWER", 200000, NONE, NONE, NONE, 200000,
     CP_PCB_BASIS_VOLTAGE, "V24", ""},
    {"clearance:POWER/PAIR", 200000, 250000, NONE, NONE, 200000,
     CP_PCB_BASIS_VOLTAGE, "V24", ""},
    {"clearance:LOGIC/LOGIC", 100000, NONE, NONE, NONE, NONE,
     CP_PCB_BASIS_PROCESS, "", ""},
    {"clearance:PAIR/PAIR", 100000, 250000, NONE, NONE, 80000,
     CP_PCB_BASIS_PROCESS, "DATA+", ""},
    {"creepage:POWER/RETURN", 600000, NONE, NONE, NONE, 600000,
     CP_PCB_BASIS_VOLTAGE, "V24", ""},
    {"creepage:SIGNAL/PAIR", 120000, NONE, NONE, NONE, 120000,
     CP_PCB_BASIS_VOLTAGE, "FB", ""},
    {"process:hole_size", 200000, 6300000, NONE, NONE, NONE,
     CP_PCB_BASIS_PROCESS, "", ""},
    {"via:default", 500000, NONE, NONE, NONE, NONE, CP_PCB_BASIS_PROCESS, "",
     ""}};

static void check_nominal_result(TestState *state, const Nominal *want)
{
    const CpPcbResult *r = find_in(&g_run.check, want->id);
    char detail[512] = {0};
    if (r == NULL) {
        check_cond(state, false, want->id, "no result");
        return;
    }
    const char *net = r->net < 0 ? ""
                                 : g_run.rail.facts.graph.nets[r->net].name;
    (void)snprintf(detail, sizeof detail,
                   "minimum %lld, maximum %lld, heating %lld, drop %lld, "
                   "voltage %lld, net %s, source %s", (long long)r->minimum,
                   (long long)r->maximum, (long long)r->by_heating,
                   (long long)r->by_drop, (long long)r->by_voltage, net,
                   r->source);
    check_cond(state, (bool)(r->state == PASS && r->minimum == want->minimum
                             && r->maximum == want->maximum
                             && r->by_heating == want->heating
                             && r->by_drop == want->drop
                             && r->by_voltage == want->voltage
                             && r->basis == want->basis), want->id, detail);
    check_cond(state, (bool)(strcmp(net, want->net) == 0
                             && strcmp(r->source, want->source) == 0),
               want->id, detail);
}

static void test_nominal(TestState *state)
{
    char path[CP_PATH_CAP] = {0};
    const CpPcbRequest request = {"fixtures/constraints/nominal.constraints.json",
                                  NULL, NULL};
    check_cond(state, cp_path_join(path, "fixtures/constraints",
                                   g_names[MODEL]), "nominal", "path");
    check_cond(state, (bool)(cp_pcb_run(&request, &g_run) == CP_STATUS_OK),
               "nominal", g_run.error.reason);
    const CpPcbCounts *counts = &g_run.check.counts;
    check_cond(state, (bool)(g_run.check.ok && g_run.check.complete
                             && counts->pass == 60U && counts->fail == 0U
                             && counts->not_checked == 0U
                             && counts->obligations == 6U),
               "nominal", "counts");
    for (size_t i = 0U; i < sizeof g_nominal / sizeof g_nominal[0]; ++i) {
        check_nominal_result(state, &g_nominal[i]);
    }
    /* A class with one net has no pair, and a class off a layer no width. */
    check_cond(state, (bool)(find_in(&g_run.check, "creepage:LOGIC/LOGIC") == NULL
                             && find_in(&g_run.check, "width:POWER/inner") == NULL
                             && find_in(&g_run.check, "no_routing:POWER/inner") != NULL),
               "nominal", "results that do not apply");
    /* POWER has a preferred width. LOGIC uses its inner minimum, and SIGNAL
     * uses the price preference. */
    check_cond(state, (bool)(cp_pcb_default_width(&g_run, 0U) == 2000000
                             && cp_pcb_default_width(&g_run, 1U) == 484470
                             && cp_pcb_default_width(&g_run, 3U) == 150000
                             && cp_pcb_default_clearance(&g_run, 0U) == 200000
                             && cp_pcb_default_clearance(&g_run, 1U) == 150000
                             && cp_pcb_default_clearance(&g_run, 4U) == 200000
                             && cp_pcb_via_hole(&g_run.model) == 300000
                             && cp_pcb_via_diameter(&g_run) == 600000),
               "nominal", "defaults of the router");
}

/* Rules: one change, and the state and the reason of one result. A result that
 * is not checked has the reason among its blockers. */

typedef struct {
    const char *label;
    Edit edits[MAX_EDITS];
    const char *id;
    CpEvidenceState state;
    const char *reason;
    const char *subject;
    int64_t minimum;
} Rule;

/* V5 gets its own return DATA-, as behind an isolated converter. The voltage
 * between the returns is 40 V at most. */
#define ISOLATED_RAILS \
    {RAILS, "\"net\": \"DATA-\"", NULL, NULL}, \
    {RAILS, "\"net\": \"V5\"", "\"return\": \"GND\"", "\"return\": \"DATA-\""}, \
    {RAILS, "\"kind\": \"linear\"", "\"kind\": \"linear\"", SWITCHING}, \
    {RAILS, "\"returns\": [", "\"returns\": [", \
     "\"returns\": [{\"net\": \"DATA-\", \"continuous\": " CAPACITY \
     ", \"startup\": " CAPACITY ", \"peak\": " CAPACITY "},"}
#define CAPACITY \
    "{\"cases\": [\"nominal\", \"worst_case\"], \"min\": 8, \"unit\": \"A\", \"evidence\": \"x\"}"
#define SWITCHING \
    "\"kind\": \"switching\", \"efficiency\": {\"cases\": [\"nominal\", \"worst_case\"], " \
    "\"min\": 0.9, \"max\": 0.95, \"evidence\": \"x\"}"
#define ISOLATED_CLASS(voltage) \
    {MODEL, "\"id\": \"PAIR\"", ",\n        \"DATA-\"", ""}, \
    {MODEL, "\"classes\": [", "\"classes\": [", \
     "\"classes\": [{\"id\": \"ISO\", \"role\": \"return\", \"nets\": [\"DATA-\"], " \
     "\"layers\": [\"outer\"], \"evidence\": \"x\", " voltage \
     "\"temperature_rise\": {\"max\": 16, \"unit\": \"K\", \"evidence\": \"x\"}, " \
     "\"voltage_drop\": {\"not_applicable\": \"x\"}},"}
#define BARRIER \
    "\"voltage\": {\"min\": -40, \"max\": 40, \"unit\": \"V\", \"evidence\": \"x\"}, "
#define NO_BARRIER \
    "\"voltage\": {\"min\": 0, \"max\": 0, \"unit\": \"V\", \"evidence\": \"x\"}, "
#define COMMON \
    {MODEL, "\"id\": \"RETURN\"", "\"role\"", \
     "\"voltage\": {\"min\": 0, \"max\": 0, \"unit\": \"V\", \"evidence\": \"x\"}, \"role\""}
#define SIGNAL_TO(name) \
    {MODEL, "\"id\": \"SIGNAL\"", "\"role\"", \
     "\"voltage_reference\": \"" name "\", \"role\""}

static const Rule g_rules_table[] = {
    {"isolated return",
     {ISOLATED_RAILS, ISOLATED_CLASS(BARRIER), COMMON, SIGNAL_TO("GND")},
     "clearance:ISO/RETURN", PASS, "", "", 500000},
    {"isolated rail to the other return",
     {ISOLATED_RAILS, ISOLATED_CLASS(BARRIER), COMMON, SIGNAL_TO("GND")},
     "clearance:LOGIC/RETURN", PASS, "", "", 500000},
    {"isolated rail to its own return",
     {ISOLATED_RAILS, ISOLATED_CLASS(BARRIER), COMMON, SIGNAL_TO("GND")},
     "clearance:ISO/LOGIC", PASS, "", "", 100000},
    {"isolated return to the largest rail",
     {ISOLATED_RAILS, ISOLATED_CLASS(BARRIER), COMMON, SIGNAL_TO("GND")},
     "creepage:ISO/POWER", OPEN, "outside_table", "spacing_table:creepage",
     NONE},
    {"signal of the other return",
     {ISOLATED_RAILS, ISOLATED_CLASS(BARRIER), COMMON, SIGNAL_TO("GND")},
     "clearance:ISO/SIGNAL", PASS, "", "", 500000},
    {"signal of the isolated return",
     {ISOLATED_RAILS, ISOLATED_CLASS(BARRIER), COMMON, SIGNAL_TO("DATA-")},
     "clearance:ISO/SIGNAL", PASS, "", "", 100000},
    {"isolated return without a voltage",
     {ISOLATED_RAILS, ISOLATED_CLASS(""), COMMON, SIGNAL_TO("GND")},
     "creepage:ISO/RETURN", OPEN, "missing_voltage", "class:ISO/voltage",
     NONE},
    {"main return without a voltage",
     {ISOLATED_RAILS, ISOLATED_CLASS(BARRIER), SIGNAL_TO("GND")},
     "clearance:ISO/RETURN", OPEN, "missing_voltage", "class:RETURN/voltage",
     NONE},
    {"width of a return without a voltage",
     {ISOLATED_RAILS, ISOLATED_CLASS(BARRIER), SIGNAL_TO("GND")},
     "width:RETURN/outer", OPEN, "missing_voltage", "class:RETURN/voltage",
     NONE},
    {"connected returns, main side",
     {ISOLATED_RAILS, ISOLATED_CLASS(NO_BARRIER), COMMON, SIGNAL_TO("GND")},
     "width:RETURN/outer", OPEN, "connected_returns", "DATA-", NONE},
    {"connected returns, other side",
     {ISOLATED_RAILS, ISOLATED_CLASS(NO_BARRIER), COMMON, SIGNAL_TO("GND")},
     "clearance:ISO/RETURN", OPEN, "connected_returns", "GND", NONE},
    {"signal without a reference",
     {ISOLATED_RAILS, ISOLATED_CLASS(BARRIER), COMMON},
     "clearance:ISO/SIGNAL", OPEN, "missing_reference",
     "class:SIGNAL/voltage_reference", NONE},
    {"return without a class",
     {ISOLATED_RAILS, {MODEL, "\"id\": \"PAIR\"", ",\n        \"DATA-\"", ""},
      COMMON, SIGNAL_TO("GND")},
     "clearance:LOGIC/RETURN", OPEN, "missing_voltage", "DATA-", NONE},
    {"class maximum below the need",
     {{MODEL, "\"id\": \"POWER\"", "\"max\": 5,", "\"max\": 0.6,"}},
     "width:POWER/outer", FAIL, "conflicting_bounds", "", 609730},
    {"process maximum below the need",
     {{PROFILE, "\"id\": \"track_width\"", "\"max\": 20", "\"max\": 0.4"},
      {MODEL, "\"id\": \"POWER\"", "\"width\"", NULL}},
     "width:LOGIC/inner", FAIL, "conflicting_bounds", "", 484470},
    {"preferred width below the minimum",
     {{MODEL, "\"id\": \"POWER\"", "\"preferred\": 2,", "\"preferred\": 0.6,"}},
     "width:POWER/outer", FAIL, "preferred_below_minimum", "", 609730},
    {"preferred width at the minimum",
     {{MODEL, "\"id\": \"POWER\"", "\"preferred\": 2,",
       "\"preferred\": 0.60973,"}},
     "width:POWER/outer", PASS, "", "", 609730},
    {"preferred width above the maximum",
     {{MODEL, "\"id\": \"POWER\"", "\"preferred\": 2,", "\"preferred\": 5.1,"}},
     "width:POWER/outer", FAIL, "preferred_above_maximum", "", 609730},
    {"clearance maximum of either class",
     {{MODEL, "\"clearance\": {", "\"max\": 0.25", "\"max\": 0.2"},
      {MODEL, "\"up_to\": {\n            \"value\": 30", "\"value\": 0.2",
       "\"value\": 0.21"}},
     "clearance:POWER/PAIR", FAIL, "conflicting_bounds", "", 210000},
    {"preferred clearance below the minimum",
     {{MODEL, "\"clearance\": {", "\"preferred\": 0.2", "\"preferred\": 0.09"}},
     "clearance:PAIR/PAIR", FAIL, "preferred_below_minimum", "", 100000},
    {"price preference below the process",
     {{PROFILE, "\"value\": 0.15", "\"value\": 0.15", "\"value\": 0.05"}},
     "preference:track_width", FAIL, "preference_outside_process", "", NONE},
    {"price preference above the process",
     {{PROFILE, "\"value\": 0.3", "\"value\": 0.3", "\"value\": 7"}},
     "preference:hole_size", FAIL, "preference_outside_process", "", NONE},
    {"via without a full ring",
     {{PROFILE, "\"value\": 0.6", "\"value\": 0.6", "\"value\": 0.49"}},
     "via:default", FAIL, "via_conflict", "", 500000},
    {"via above the process",
     {{PROFILE, "\"id\": \"via_diameter\"", "\"unit\": \"mm\",",
       "\"unit\": \"mm\", \"max\": 0.55,"}},
     "via:default", FAIL, "preferred_above_maximum", "", 500000},
    {"via without preferences",
     {{PROFILE, "\"value\": 0.6", NULL, NULL},
      {PROFILE, "\"value\": 0.3", NULL, NULL}},
     "via:default", PASS, "", "", 450000},
    {"net without a class",
     {{MODEL, "\"id\": \"SIGNAL\"", "\"FB\",", ""}},
     "net:FB", OPEN, "unclassified_net", "FB", NONE},
    {"no evidence of an item",
     {{PROFILE, "Process page 7", "Process page 7", ""}},
     "process:edge_clearance", OPEN, "missing_evidence",
     "limit:edge_clearance", NONE},
    {"placeholder as evidence",
     {{PROFILE, "Process page 7", "Process page 7", "TBD"}},
     "process:edge_clearance", OPEN, "missing_evidence",
     "limit:edge_clearance", NONE},
    {"no evidence of a number",
     {{MODEL, "Divider calculation", "Divider calculation", ""}},
     "width:SIGNAL/outer", OPEN, "missing_evidence", "class:SIGNAL/current",
     NONE},
    {"rail above its capacity",
     {{RAILS, "Motor page 3", "\"max\": 4", "\"max\": 6"}},
     "width:POWER/outer", OPEN, "rail_not_verified",
     "rail:V24F/nominal/startup", NONE},
    {"rail without a voltage",
     {{RAILS, "\"id\": \"regulator\"", "\"evidence\": \"Regulator page 5\"",
       "\"evidence\": \"\""}},
     "clearance:LOGIC/SIGNAL", OPEN, "rail_not_verified",
     "rail:V5/nominal/voltage", NONE},
    {"signal without a current",
     {{MODEL, "\"id\": \"SIGNAL\"", "\"current\"", NULL}},
     "width:SIGNAL/outer", OPEN, "missing_current", "class:SIGNAL/current",
     NONE},
    {"signal without a voltage",
     {{MODEL, "\"id\": \"SIGNAL\"", "\"voltage\"", NULL}},
     "clearance:POWER/SIGNAL", OPEN, "missing_voltage",
     "class:SIGNAL/voltage", NONE},
    {"signal without the lower voltage",
     {{MODEL, "\"id\": \"SIGNAL\"", "\"min\": 0,", ""}},
     "creepage:POWER/SIGNAL", OPEN, "missing_voltage",
     "class:SIGNAL/voltage", NONE},
    {"signal without the upper voltage",
     {{MODEL, "\"id\": \"SIGNAL\"", "\"max\": 5.1,", ""}},
     "creepage:POWER/SIGNAL", OPEN, "missing_voltage",
     "class:SIGNAL/voltage", NONE},
    {"no temperature rise",
     {{MODEL, "\"id\": \"LOGIC\"", "\"temperature_rise\"", NULL}},
     "width:LOGIC/outer", OPEN, "missing_temperature_rise",
     "class:LOGIC/temperature_rise", NONE},
    {"no length",
     {{MODEL, "\"id\": \"LOGIC\"", "\"length\"", NULL}},
     "width:LOGIC/outer", OPEN, "missing_length", "class:LOGIC/length", NONE},
    {"no voltage drop",
     {{MODEL, "\"id\": \"LOGIC\"", "\"voltage_drop\"", NULL}},
     "width:LOGIC/outer", OPEN, "missing_voltage_drop",
     "class:LOGIC/voltage_drop", NONE},
    {"no ambient temperature",
     {{MODEL, "\"environment\"", "\"ambient\"", NULL}},
     "width:LOGIC/outer", OPEN, "missing_ambient", "environment:board/ambient",
     NONE},
    {"no ambient, no drop budget",
     {{MODEL, "\"environment\"", "\"ambient\"", NULL}},
     "width:SIGNAL/outer", PASS, "", "", 100000},
    {"no method for the layer",
     {{MODEL, "\"id\": \"inner-tracks\"", NULL, NULL}},
     "width:LOGIC/inner", OPEN, "missing_method", "inner", NONE},
    {"current above the method",
     {{MODEL, "\"id\": \"outer-tracks\"", "\"value\": 20", "\"value\": 4.2"}},
     "width:POWER/outer", OPEN, "outside_method_range",
     "width_method:outer-tracks/POWER", NONE},
    {"rise below the method",
     {{MODEL, "\"id\": \"outer-tracks\"", "\"value\": 5", "\"value\": 17"}},
     "width:PAIR/outer", OPEN, "outside_method_range",
     "width_method:outer-tracks/PAIR", NONE},
    {"rise above the method",
     {{MODEL, "\"id\": \"outer-tracks\"", "\"value\": 40", "\"value\": 15"}},
     "width:PAIR/outer", OPEN, "outside_method_range",
     "width_method:outer-tracks/PAIR", NONE},
    {"width above the method",
     {{MODEL, "\"id\": \"outer-tracks\"", "\"value\": 10,", "\"value\": 0.3,"}},
     "width:POWER/outer", OPEN, "outside_method_range",
     "width_method:outer-tracks/POWER", NONE},
    {"no copper thickness",
     {{PROFILE, "\"id\": \"inner\"", NULL, NULL}},
     "width:RETURN/inner", OPEN, "missing_thickness", "inner", NONE},
    {"no clearance table",
     {{MODEL, "\"clearance_table\"", "\"clearance_table\": \"clearance\",", ""}},
     "clearance:POWER/LOGIC", OPEN, "missing_table",
     "environment:board/clearance_table", NONE},
    {"one net needs no table",
     {{MODEL, "\"clearance_table\"", "\"clearance_table\": \"clearance\",", ""}},
     "clearance:LOGIC/LOGIC", PASS, "", "", 100000},
    {"table for another condition",
     {{MODEL, "\"kind\": \"creepage\"", "no coating", "conformal coating"}},
     "creepage:POWER/LOGIC", OPEN, "other_condition", "spacing_table:creepage",
     NONE},
    {"voltage above the table",
     {{MODEL, "\"kind\": \"clearance\"", "\"value\": 30", "\"value\": 20"},
      {MODEL, "\"kind\": \"clearance\"", "\"value\": 60",
       "\"value\": 25.9"}},
     "clearance:POWER/LOGIC", OPEN, "outside_table",
     "spacing_table:clearance", NONE},
    {"voltage at the end of the table",
     {{MODEL, "\"kind\": \"clearance\"", "\"value\": 30", "\"value\": 20"},
      {MODEL, "\"kind\": \"clearance\"", "\"value\": 60",
       "\"value\": 26"}},
     "clearance:POWER/LOGIC", PASS, "", "", 500000},
    {"process without a width limit",
     {{PROFILE, "\"id\": \"track_width\"", NULL, NULL}},
     "width:SIGNAL/outer", OPEN, "missing_process_limit", "track_width", NONE},
    {"process without a clearance limit",
     {{PROFILE, "\"id\": \"clearance\"", NULL, NULL}},
     "clearance:SIGNAL/SIGNAL", OPEN, "missing_process_limit", "clearance",
     NONE},
    {"process without a ring",
     {{PROFILE, "\"id\": \"annular_width\"", NULL, NULL}},
     "via:default", OPEN, "missing_process_limit", "annular_width", NONE},
    {"width out of the number range",
     {{MODEL, "\"id\": \"POWER\"", "\"max\": 50,", "\"max\": 1000,"},
      {MODEL, "\"id\": \"POWER\"", "\"mV\"", "\"uV\""}},
     "width:POWER/outer", OPEN, "value_overflow", "class:POWER/voltage_drop",
     NONE},
    {"no creepage applies",
     {{MODEL, "\"creepage\": {", "\"table\": \"creepage\"",
       "\"not_applicable\": \"No surface path\""}},
     "clearance:POWER/LOGIC", PASS, "", "", 200000},
    {"negative voltage",
     {{MODEL, "\"id\": \"SIGNAL\"", "\"min\": 0,", "\"min\": -5,"}},
     "clearance:POWER/SIGNAL", PASS, "", "", 500000},
    {"no current",
     {{MODEL, "\"id\": \"SIGNAL\"", "\"max\": 1,", "\"max\": 0,"}},
     "width:SIGNAL/outer", PASS, "", "", 100000},
    {"limit of an obligation without evidence",
     {{MODEL, "\"skew\"", "Driver page 5", ""}},
     "obligation:data-pair", OPEN, "missing_evidence",
     "obligation:data-pair/skew", NONE}};

static bool has_blocker(const CpPcbResult *r, const char *code, // NOLINT(bugprone-easily-swappable-parameters)
                        const char *subject)
{
    for (size_t i = 0U; i < r->trace.blocker_count
                        && i < (size_t)CP_PCB_MAX_BLOCKERS; ++i) {
        if (strcmp(cp_pcb_code_name(r->trace.blockers[i].code), code) == 0
            && strcmp(r->trace.blockers[i].subject, subject) == 0) {
            return true;
        }
    }
    return false;
}

static void check_rule(TestState *state, const Rule *rule)
{
    char detail[512] = {0};
    if (!load_edited(state, rule->label, rule->edits)) {
        (void)snprintf(detail, sizeof detail, "%s at %s", g_run.error.reason,
                       g_run.path);
        check_cond(state, false, rule->label, detail);
        return;
    }
    accept_reviews();
    cp_pcb_evaluate(&g_run);
    const CpPcbResult *r = find_in(&g_run.check, rule->id);
    if (r == NULL) {
        check_cond(state, false, rule->label, "no result");
        return;
    }
    (void)snprintf(detail, sizeof detail, "%s is %s %s at %s, minimum %lld",
                   r->id, cp_evidence_state_name(r->state),
                   cp_pcb_code_name(r->reason), r->trace.blockers[0].subject,
                   (long long)r->minimum);
    const bool reason = rule->state == OPEN
        ? has_blocker(r, rule->reason, rule->subject)
        : (bool)(strcmp(cp_pcb_code_name(r->reason), rule->reason) == 0);
    check_cond(state, (bool)(r->state == rule->state && reason
                             && r->minimum == rule->minimum),
               rule->label, detail);
    const bool obligation = (bool)(r->kind == CP_PCB_RESULT_OBLIGATION);
    check_cond(state, (bool)(rule->state == PASS || !g_run.check.ok),
               rule->label, "the check is ok");
    check_cond(state, (bool)(rule->state != OPEN || !g_run.check.complete
                             || obligation), rule->label,
               "the check is complete");
}

static void test_rules(TestState *state)
{
    for (size_t i = 0U; i < sizeof g_rules_table / sizeof g_rules_table[0];
         ++i) {
        check_rule(state, &g_rules_table[i]);
    }
}

/* Refusals */

typedef struct {
    Edit edits[MAX_EDITS];
    const char *reason;
    const char *path;
} Refusal;

static const Refusal g_refusals[] = {
    {{{MODEL, "constraint-model.v1", "v1", "v2"}}, "unsupported_schema", "schema"},
    {{{PROFILE, "process-profile.v1", "v1", "v2"}}, "unsupported_schema", "schema"},
    {{{MODEL, "\"rails\"", "\"board.rails.json\"", "\"../board.rails.json\""}},
     "invalid_path", "rails"},
    {{{MODEL, "\"rails\"", "\"board.rails.json\"", "\"absent.json\""}},
     "unreadable_input", NULL},
    {{{MODEL, "\"profile\"", "\"process.profile.json\"", "\"absent.json\""}},
     "unreadable_input", ""},
    {{{MODEL, "\"rails\"", "\"rails\"", "\"railz\""}}, "unsupported_field", "railz"},
    {{{MODEL, "\"rails\"", "\"rails\": \"board.rails.json\",", ""}},
     "missing_field", "document"},
    {{{MODEL, "\"rails\"", "\"board.rails.json\"", "7"}}, "malformed_field", "rails"},
    {{{MODEL, "\"schema\"", "{", "["}}, "invalid_json", NULL},
    {{{MODEL, "\"schema\"", "\"schema\"", "\"profile\": \"x\", \"schema\""}},
     "duplicate_field", NULL},
    {{{MODEL, "\"environment\"", "\"condition\": \"Synthetic", "\"condition\": \"TBD\", \"evidence\": \"Synthetic"}},
     "duplicate_field", NULL},
    {{{MODEL, "Synthetic: no", "Synthetic: no coating, clean air, below 2000 m", "TBD"}},
     "missing_field", "environment"},
    {{{MODEL, "\"creepage\": {", "\"table\": \"creepage\"",
       "\"table\": \"creepage\", \"not_applicable\": \"No surface path\""}},
     "conflicting_fields", "environment.creepage"},
    {{{MODEL, "\"creepage\": {", "\"table\": \"creepage\"", ""}},
     "conflicting_fields", "environment.creepage"},
    {{{MODEL, "\"clearance_table\"", ": \"clearance\"", ": \"absent\""}},
     "unknown_table", "environment:board/absent"},
    {{{MODEL, "\"clearance_table\"", ": \"clearance\"", ": \"creepage\""}},
     "wrong_table_kind", "environment:board/creepage"},
    /* Classes */
    {{{MODEL, "\"id\": \"POWER\"", "POWER", "default"}}, "reserved_name", "class:default"},
    {{{MODEL, "\"id\": \"POWER\"", "POWER", "logic"}}, "duplicate_id", "classes[1]"},
    {{{MODEL, "\"id\": \"POWER\"", "POWER", "PO*ER"}}, "invalid_name", "classes[0].id"},
    {{{MODEL, "\"id\": \"POWER\"", "POWER", "a_name_that_is_too_long_for_a_class"}},
     "limit_exceeded", "classes[0].id"},
    {{{MODEL, "\"id\": \"POWER\"", "\"V24F\"", "\"V24\""}}, "duplicate_name", "classes[0].nets[1]"},
    {{{MODEL, "\"id\": \"POWER\"", "\"V24F\"", "\"V5\""}}, "duplicate_net", "class:LOGIC/V5"},
    {{{MODEL, "\"id\": \"POWER\"", "\"V24F\"", "\"V25\""}}, "unknown_net", "class:POWER/V25"},
    {{{MODEL, "\"id\": \"LOGIC\"", "\"V5\"", ""}}, "missing_field", "classes[1].nets"},
    {{{MODEL, "\"id\": \"LOGIC\"", "\"inner\"", "\"outer\""}}, "invalid_value", "classes[1].layers[1]"},
    {{{MODEL, "\"id\": \"POWER\"", "\"outer\"", ""}}, "missing_field", "classes[0]"},
    {{{MODEL, "\"id\": \"POWER\"", "\"role\"",
       "\"current\": {\"max\": 1, \"unit\": \"A\", \"evidence\": \"x\"}, \"role\""}},
     "conflicting_fields", "class:POWER"},
    {{{MODEL, "\"id\": \"POWER\"", "\"role\": \"power\",", ""}}, "missing_field", "classes[0]"},
    {{COMMON}, "conflicting_fields", "class:RETURN"},
    {{{MODEL, "\"id\": \"POWER\"", "\"role\"", "\"voltage_reference\": \"GND\", \"role\""}},
     "conflicting_fields", "class:POWER"},
    {{SIGNAL_TO("V5")}, "unknown_return", "class:SIGNAL/V5"},
    {{ISOLATED_RAILS, COMMON, SIGNAL_TO("GND")}, "conflicting_fields", "class:PAIR"},
    {{{MODEL, "\"id\": \"SIGNAL\"", "\"max\": 1,", "\"max\": -1,"}}, "invalid_value", "classes[3].current"},
    {{{MODEL, "\"id\": \"SIGNAL\"", "\"mA\"", "\"V\""}}, "invalid_unit", "classes[3].current.unit"},
    {{{MODEL, "\"id\": \"SIGNAL\"", "\"unit\": \"mA\",", ""}}, "missing_field", "classes[3].current"},
    {{{MODEL, "\"id\": \"SIGNAL\"", "\"max\": 1,", "\"max\": \"1\","}}, "malformed_field", "classes[3].current.max"},
    {{{MODEL, "\"id\": \"SIGNAL\"", "\"max\": 1,", "\"max\": 1e-9,"}}, "invalid_number", "classes[3].current.max"},
    {{{MODEL, "\"id\": \"SIGNAL\"", "\"max\": 1,", ""}}, "missing_field", "classes[3].current"},
    {{{MODEL, "\"id\": \"SIGNAL\"", "\"min\": 0,", "\"min\": 6,"}}, "contradictory_range", "classes[3].voltage"},
    {{{MODEL, "\"id\": \"SIGNAL\"", "\"not_applicable\": \"The inputs", "\"not_applicable\": \"TBD\", \"evidence\": \"The inputs"}},
     "unsupported_field", NULL},
    {{{MODEL, "The inputs", "The inputs take less than 1 uA", "TBD"}}, "missing_field", "classes[3].voltage_drop"},
    {{{MODEL, "\"id\": \"POWER\"", "\"temperature_rise\": {",
       "\"temperature_rise\": {\"not_applicable\": \"cold\"}, \"x\": {"}},
     "unsupported_field", NULL},
    {{{MODEL, "\"id\": \"POWER\"", "\"length\": {\n        \"max\": 50,\n        \"unit\": \"mm\",\n        \"evidence\": \"Placement sketch, revision A\"",
       "\"length\": {\"not_applicable\": \"short\""}},
     "invalid_value", "classes[0]"},
    {{{MODEL, "\"id\": \"POWER\"", "\"max\": 200,", "\"max\": 0,"}}, "invalid_value", "classes[0]"},
    {{{MODEL, "\"id\": \"POWER\"", "\"max\": 50,", "\"max\": 1001,"}}, "invalid_number", "classes[0].length.max"},
    {{{MODEL, "\"id\": \"POWER\"", "\"mm\"", "\"mil\""}}, "invalid_unit", "classes[0].length.unit"},
    {{{MODEL, "\"id\": \"POWER\"", "\"width\": {\n        \"preferred\": 2,\n        \"max\": 5,",
       "\"width\": {"}}, "missing_field", "classes[0].width"},
    {{{MODEL, "\"id\": \"POWER\"", "\"date\": \"2026-07-31\"", "\"date\": \"2026-02-30\""}},
     "invalid_date", "classes[0].review"},
    {{{MODEL, "\"id\": \"POWER\"", "\"digest\": \"fnv1a64:", "\"digest\": \"sha1:"}},
     "invalid_digest", "classes[0].review"},
    /* Methods */
    {{{MODEL, "\"id\": \"inner-tracks\"", "\"layer\": \"inner\"", "\"layer\": \"outer\""}},
     "duplicate_layer", "width_methods[1]"},
    {{{MODEL, "\"id\": \"inner-tracks\"", "\"layer\": \"inner\"", "\"layer\": \"core\""}},
     "invalid_value", "width_methods[1].layer"},
    {{{MODEL, "\"id\": \"outer-tracks\"", "\"factor\": 0.05", "\"factor\": 0"}},
     "invalid_value", "width_methods[0]"},
    {{{MODEL, "\"id\": \"outer-tracks\"", "\"factor\": 0.05", "\"factor\": 1001"}},
     "invalid_value", "width_methods[0]"},
    {{{MODEL, "\"id\": \"outer-tracks\"", "\"rise_exponent\": 0.5", "\"rise_exponent\": 0"}},
     "invalid_value", "width_methods[0]"},
    {{{MODEL, "\"id\": \"outer-tracks\"", "\"area_exponent\": 1", "\"area_exponent\": 0.09"}},
     "invalid_value", "width_methods[0]"},
    {{{MODEL, "\"id\": \"outer-tracks\"", "\"area_exponent\": 1", "\"area_exponent\": 4.1"}},
     "invalid_value", "width_methods[0]"},
    {{{MODEL, "\"id\": \"outer-tracks\"", "\"area_unit\": \"mil2\"", "\"area_unit\": \"in2\""}},
     "invalid_value", "width_methods[0].area_unit"},
    {{{MODEL, "\"id\": \"outer-tracks\"", "\"value\": 5", "\"value\": 41"}},
     "contradictory_range", "width_methods[0].valid"},
    {{{MODEL, "\"id\": \"outer-tracks\"", "\"value\": 20", "\"value\": 0"}},
     "invalid_value", "width_methods[0].valid.current_max"},
    /* Tables */
    {{{MODEL, "\"kind\": \"clearance\"", "\"value\": 30", "\"value\": 15"}},
     "rows_not_in_order", "spacing_tables[0].rows[1]"},
    {{{MODEL, "\"kind\": \"clearance\"", "\"value\": 0.2", "\"value\": 0.07"}},
     "rows_not_in_order", "spacing_tables[0].rows[1]"},
    {{{MODEL, "\"kind\": \"clearance\"", "\"value\": 15", "\"value\": 0"}},
     "rows_not_in_order", "spacing_tables[0].rows[0]"},
    {{{MODEL, "\"kind\": \"clearance\"", "\"kind\": \"clearance\"", "\"kind\": \"distance\""}},
     "invalid_value", "spacing_tables[0].kind"},
    {{{MODEL, "\"kind\": \"clearance\"", "\"condition\": \"Synthetic: no coating, clean air, below 2000 m\"", "\"condition\": \"?\""}},
     "missing_field", "spacing_tables[0]"},
    /* Obligations */
    {{{MODEL, "\"id\": \"decoupling\"", "\"component\": \"c_c1\"", "\"component\": \"c_zz\""}},
     "unknown_component", "obligation:decoupling/c_zz"},
    {{{MODEL, "\"id\": \"decoupling\"", "\"pin\": \"2\"", "\"pin\": \"9\""}},
     "unknown_pin", "obligation:decoupling/9"},
    {{{MODEL, "\"id\": \"decoupling\"", "\"component\": \"c_c1\"", "\"component\": \"c_u1\""},
      {MODEL, "\"id\": \"decoupling\"", "\"pin\": \"2\"", "\"pin\": \"1\""}},
     "duplicate_pin", "obligations[0].pins[1]"},
    {{{MODEL, "\"component\": \"c_c1\"", NULL, NULL}},
     "missing_field", "obligations[0]"},
    {{{MODEL, "\"id\": \"feedback\"", "\"V24F\"", "\"V99\""}},
     "unknown_net", "obligation:feedback/V99"},
    {{{MODEL, "\"id\": \"feedback\"", "\"away_from\"", "\"requirement\": \"NO-01\", \"away_from\""}},
     "unknown_requirement", "obligation:feedback/NO-01"},
    {{{MODEL, "\"id\": \"data-return\"", "\"GND\"", "\"V5\""}},
     "unknown_return", "obligation:data-return/V5"},
    {{{MODEL, "\"id\": \"data-return\"", "\"reference\": \"GND\",", ""}},
     "missing_field", "obligations[2]"},
    {{{MODEL, "\"id\": \"data-pair\"", "\"DATA-\"", "\"DATA-\", \"FB\""}},
     "missing_field", "obligations[3]"},
    {{{MODEL, "\"id\": \"data-pair\"", "\"max\": 2,", "\"min\": 1, \"max\": 2,"}},
     "invalid_value", "obligations[3].limits"},
    {{{MODEL, "\"id\": \"data-vias\"", "\"max\": 0,", "\"max\": 1001,"}},
     "invalid_value", "obligations[4].limits"},
    {{{MODEL, "\"id\": \"data-vias\"", "\"max\": 0,", "\"max\": 0.5,"}},
     "invalid_number", "obligations[4].limits.via_count.max"},
    {{{MODEL, "\"id\": \"data-vias\"", "\"max\": 0,", "\"max\": 0, \"unit\": \"mm\","}},
     "invalid_unit", "obligations[4].limits.via_count.unit"},
    {{{MODEL, "\"id\": \"data-vias\"", "\"via_count\"", "\"skew\": {\"max\": 1, \"unit\": \"mm\", \"evidence\": \"x\"}, \"via_count\""}},
     "overlapping_group", "obligation:data-vias/data-pair"},
    {{{MODEL, "\"id\": \"sense-probe\"", "\"kind\": \"test_access\"", "\"kind\": \"probe\""}},
     "invalid_value", "obligations[5].kind"},
    {{{MODEL, "\"id\": \"sense-probe\"", "\"verifier\": \"Production test\"", "\"verifier\": \"TBD\""}},
     "missing_field", "obligations[5]"},
    {{{MODEL, "\"id\": \"sense-probe\"", "\"SENSE_L\"", "\"SENSE L\""}},
     "invalid_value", "obligations[5].nets[0]"},
    {{{MODEL, "\"id\": \"sense-probe\"", "\"evidence\"", "\"limits\": {\"distance\": {\"max\": 1, \"unit\": \"mm\", \"evidence\": \"x\"}}, \"evidence\""}},
     "missing_field", "obligations[5]"},
    {{{MODEL, "\"id\": \"feedback\"", "\"away_from\"", "\"cases\": [\"hot\"], \"away_from\""}},
     "invalid_value", "obligations[1].cases[0]"},
    {{{MODEL, "\"id\": \"feedback\"", "\"away_from\"", "\"cases\": [\"nominal\", \"nominal\"], \"away_from\""}},
     "invalid_value", "obligations[1].cases[1]"},
    {{{MODEL, "\"id\": \"feedback\"", "\"away_from\"", "\"cases\": [], \"away_from\""}},
     "missing_field", "obligations[1].cases"},
    {{{RAILS, "\"cases\": [", ",\n    \"worst_case\"", ""},
      {MODEL, "\"id\": \"feedback\"", "\"away_from\"", "\"cases\": [\"worst_case\"], \"away_from\""}},
     "unknown_case", "obligation:feedback/cases"},
    /* Profile */
    {{{PROFILE, "\"revision\"", "\"revision\": \"A\"", "\"revision\": \"TBD\""}}, "missing_field", "document"},
    {{{PROFILE, "\"copper\"", "17.2", "0"}}, "invalid_value", "copper"},
    {{{PROFILE, "\"copper\"", "0.0039", "0.2"}}, "invalid_value", "copper"},
    {{{PROFILE, "\"id\": \"outer\"", "\"thickness_min\": 35", "\"thickness_min\": 0"}}, "invalid_value", "layers[0]"},
    {{{PROFILE, "\"id\": \"outer\"", "\"thickness_min\": 35", "\"thickness_min\": 1001"}}, "invalid_value", "layers[0]"},
    {{{PROFILE, "\"id\": \"outer\"", "\"thickness_min\": 35", "\"thickness_min\": 0.0001"}}, "invalid_number", "layers[0].thickness_min"},
    {{{PROFILE, "\"id\": \"outer\"", "\"id\": \"outer\"", "\"id\": \"inner\""}}, "duplicate_id", "layers[1]"},
    {{{PROFILE, "\"id\": \"track_width\"", "\"min\": 0.1", "\"min\": 0"}}, "invalid_value", "limits[0]"},
    {{{PROFILE, "\"id\": \"track_width\"", "\"max\": 20", "\"max\": 0.05"}}, "contradictory_range", "limits[0]"},
    {{{PROFILE, "\"id\": \"clearance\"", "\"unit\"", "\"max\": 1, \"unit\""}}, "unsupported_field", "limits[1]"},
    {{{PROFILE, "\"id\": \"edge_clearance\"", "edge_clearance", "mask_width"}}, "invalid_value", "limits[7].id"},
    {{{PROFILE, "\"value\": 0.6", "\"value\": 0.6", "\"value\": -1"}}, "invalid_number", "price_preferences[3].value"}};

static void test_refusals(TestState *state)
{
    char label[160] = {0};
    char detail[320] = {0};
    for (size_t i = 0U; i < sizeof g_refusals / sizeof g_refusals[0]; ++i) {
        const Refusal *item = &g_refusals[i];
        (void)snprintf(label, sizeof label, "refusal %u %s %s", (unsigned)i,
                       item->reason, item->path == NULL ? "" : item->path);
        bool loaded = load_edited(state, label, item->edits);
        (void)snprintf(detail, sizeof detail, "%s at %s", g_run.error.reason,
                       g_run.path);
        check_cond(state, (bool)(!loaded
                                 && g_run.error.status == CP_STATUS_INPUT
                                 && strcmp(g_run.error.reason, item->reason) == 0
                                 && (item->path == NULL
                                     || strcmp(g_run.path, item->path) == 0)),
                   label, detail);
    }
}

/* Reviews and dependencies */

static bool state_is(const char *id, CpEvidenceState want)
{
    const CpPcbResult *r = find_in(&g_run.check, id);
    return (bool)(r != NULL && r->state == want);
}

/* Count the results whose inputs changed, and require the named kinds. */
static size_t changed_results(TestState *state, const char *label,
                              const CpPcbResultKind *kinds, size_t kind_count)
{
    size_t count = 0U;
    for (size_t i = 0U; i < g_run.check.result_count; ++i) {
        const CpPcbResult *now = &g_run.check.results[i];
        const CpPcbResult *old = find_in(&g_before, now->id);
        bool expected = false;
        for (size_t k = 0U; k < kind_count; ++k) {
            expected = (bool)(expected || kinds[k] == now->kind);
        }
        if (old == NULL || old->trace.digest != now->trace.digest) {
            count++;
            check_cond(state, expected, label, now->id);
        } else {
            check_cond(state, (bool)(old->minimum == now->minimum
                                     && old->state == now->state),
                       label, "a result changed without its digest");
        }
    }
    return count;
}

static void test_reviews(TestState *state)
{
    static const Edit thickness[MAX_EDITS] = {
        {PROFILE, "\"id\": \"outer\"", "\"thickness_min\": 35",
         "\"thickness_min\": 30"}, END};
    static const Edit missing[MAX_EDITS] = {
        {PROFILE, "\"id\": \"outer\"", "\"review\"", NULL}, END};
    static const Edit revision[MAX_EDITS] = {
        {PROFILE, "\"revision\"", "\"revision\": \"A\"", "\"revision\": \"B\""},
        END};
    static const CpPcbResultKind widths[] = {CP_PCB_RESULT_WIDTH};
    check_cond(state, load_edited(state, "reviews", NULL), "reviews", "load");
    cp_pcb_evaluate(&g_run);
    check_cond(state, g_run.check.ok, "reviews", "the fixture is not ok");
    (void)memcpy(&g_before, &g_run.check, sizeof g_before);

    /* The thickness of the outer layer has an effect on its widths only. */
    check_cond(state, load_edited(state, "thickness", thickness), "thickness",
               g_run.error.reason);
    cp_pcb_evaluate(&g_run);
    check_cond(state, (bool)(state_is("width:POWER/outer", OPEN)
                             && state_is("width:LOGIC/inner", PASS)
                             && state_is("clearance:POWER/LOGIC", PASS)
                             && !g_run.check.complete), "thickness", "states");
    const CpPcbResult *r = find_in(&g_run.check, "width:POWER/outer");
    check_cond(state, (bool)(r != NULL
                             && has_blocker(r, "stale_review", "layer:outer")),
               "thickness", "the old review still applies");
    check_cond(state, (bool)(changed_results(state, "thickness", widths, 1U)
                             == 5U), "thickness", "number of changed results");
    accept_reviews();
    cp_pcb_evaluate(&g_run);
    r = find_in(&g_run.check, "width:POWER/outer");
    check_cond(state, (bool)(r != NULL && r->state == PASS
                             && r->minimum == 711352), "thickness",
               "the new width");

    check_cond(state, load_edited(state, "no review", missing), "no review",
               g_run.error.reason);
    cp_pcb_evaluate(&g_run);
    r = find_in(&g_run.check, "width:PAIR/outer");
    check_cond(state, (bool)(r != NULL
                             && has_blocker(r, "unreviewed", "layer:outer")),
               "no review", "it passes");

    /* Another revision of the process makes each of its reviews old. */
    check_cond(state, load_edited(state, "revision", revision), "revision",
               g_run.error.reason);
    cp_pcb_evaluate(&g_run);
    check_cond(state, (bool)(state_is("process:track_width", OPEN)
                             && state_is("width:LOGIC/inner", OPEN)
                             && state_is("via:default", OPEN)
                             && state_is("creepage:POWER/LOGIC", PASS)),
               "revision", "states");
}

static void test_profile_changes(TestState *state)
{
    static const Edit limit[MAX_EDITS] = {
        {PROFILE, "\"id\": \"clearance\"", "\"min\": 0.1", "\"min\": 0.12"},
        END};
    static const Edit load[MAX_EDITS] = {
        {RAILS, "Motor page 3", "\"max\": 4", "\"max\": 4.5"}, END};
    static const CpPcbResultKind clearances[] = {CP_PCB_RESULT_CLEARANCE,
        CP_PCB_RESULT_LIMIT, CP_PCB_RESULT_PREFERENCE};
    static const CpPcbResultKind widths[] = {CP_PCB_RESULT_WIDTH};
    check_cond(state, load_edited(state, "clearance", limit), "clearance",
               g_run.error.reason);
    accept_reviews();
    cp_pcb_evaluate(&g_run);
    const CpPcbResult *r = find_in(&g_run.check, "clearance:PAIR/PAIR");
    check_cond(state, (bool)(r != NULL && r->minimum == 120000), "clearance",
               "the new minimum");
    check_cond(state, (bool)(changed_results(state, "clearance", clearances, 3U)
                             == 17U), "clearance", "number of changed results");

    /* A new current has an effect on the widths of its rails and return. */
    check_cond(state, load_edited(state, "load", load), "load",
               g_run.error.reason);
    accept_reviews();
    cp_pcb_evaluate(&g_run);
    check_cond(state, (bool)(changed_results(state, "load", widths, 1U) == 3U),
               "load", "number of changed results");
}

/* The current of the return behind a converter that lowers the voltage. The
 * output current flows between the load and the converter, so a return that is
 * sufficient for the supply current only is too narrow. */
static const CpRailResult *rail_value(const char *id)
{
    for (size_t i = 0U; i < g_run.rail.check.result_count; ++i) {
        if (strcmp(g_run.rail.check.results[i].id, id) == 0) {
            return &g_run.rail.check.results[i];
        }
    }
    return NULL;
}

#define LOAD_EDITS(value) \
    {RAILS, "\"id\": \"logic\"", "\"max\": 200,", "\"max\": " value ","}, \
    {RAILS, "\"id\": \"logic\"", "\"max\": 200,", "\"max\": " value ","}, \
    {RAILS, "\"id\": \"logic\"", "\"max\": 200,", "\"max\": " value ","}
#define SOURCE_EDITS \
    {RAILS, "\"id\": \"regulator\"", "\"min\": 500,", "\"min\": 10000,"}, \
    {RAILS, "\"id\": \"regulator\"", "\"min\": 500,", "\"min\": 10000,"}, \
    {RAILS, "\"id\": \"regulator\"", "\"min\": 500,", "\"min\": 10000,"}

static void test_converter(TestState *state)
{
    static const struct {
        const char *label;
        Edit edits[MAX_EDITS];
        bool converter;
    } items[] = {
        {"linear", {SOURCE_EDITS, LOAD_EDITS("3000")}, false},
        {"small load",
         {SOURCE_EDITS, LOAD_EDITS("10"),
          {RAILS, "\"kind\": \"linear\"", "\"kind\": \"linear\"", SWITCHING}},
         true},
        {"converter that is not fitted",
         {SOURCE_EDITS, LOAD_EDITS("3000"),
          {RAILS, "\"kind\": \"linear\"", "\"kind\": \"linear\"", SWITCHING}},
         false},
        {"large load",
         {SOURCE_EDITS, LOAD_EDITS("8000"),
          {RAILS, "\"kind\": \"linear\"", "\"kind\": \"linear\"", SWITCHING}},
         true}};
    for (size_t i = 0U; i < sizeof items / sizeof items[0]; ++i) {
        check_cond(state, load_edited(state, items[i].label, items[i].edits),
                   items[i].label, g_run.error.reason);
        accept_reviews();
        /* Without its converter the rail check fails, so change it after. */
        int part = cp_rail_component(&g_run.rail.facts, "c_u1");
        if (!items[i].converter && part >= 0) {
            g_run.rail.facts.components[part].fitted = false;
        }
        cp_pcb_evaluate(&g_run);
        const CpPcbResult *r = find_in(&g_run.check, "width:RETURN/outer");
        const CpRailResult *in = rail_value("return:GND/worst_case/startup");
        const CpRailResult *out = rail_value("rail:V5/worst_case/startup");
        if (r == NULL || in == NULL || out == NULL) {
            check_cond(state, false, items[i].label, "no result");
            continue;
        }
        int64_t want = in->value + (items[i].converter ? out->value : 0);
        bool noted = (bool)((r->trace.assumptions
                             & (unsigned)CP_PCB_ASSUME_CONVERTER) != 0U);
        check_cond(state, (bool)(r->state == PASS && r->current == want
                                 && r->current >= out->value
                                 && noted == items[i].converter),
                   items[i].label, r->id);
    }
    /* An isolated output has its own return, so no current is added. */
    static const Edit isolated[MAX_EDITS] = {ISOLATED_RAILS,
        ISOLATED_CLASS(BARRIER), COMMON, SIGNAL_TO("GND"), END};
    check_cond(state, load_edited(state, "isolated", isolated), "isolated",
               g_run.error.reason);
    accept_reviews();
    cp_pcb_evaluate(&g_run);
    const CpPcbResult *near = find_in(&g_run.check, "width:RETURN/outer");
    const CpPcbResult *far = find_in(&g_run.check, "width:ISO/outer");
    const CpRailResult *in = rail_value("return:GND/worst_case/startup");
    const CpRailResult *out = rail_value("rail:V5/worst_case/startup");
    check_cond(state, (bool)(near != NULL && far != NULL && in != NULL
                             && out != NULL && near->current == in->value
                             && far->current == out->value), "isolated",
               "the current of a return");
}

/* Arithmetic */

/* The published curve of IPC-2221 for an outer layer. One ampere with a rise
 * of 10 K needs an area of 16.3 mil^2, so 0.30 mm of 35 um copper. */
static void test_known_width(TestState *state)
{
    CpPcbMethod m;
    int64_t width = 0;
    int64_t last = 0;
    cp_zero_bytes(&m, sizeof m);
    m.factor = 48000;
    m.rise_exponent = 440000;
    m.area_exponent = 725000;
    m.area_unit = 645160000;
    check_cond(state, (bool)(cp_pcb_width_for_current(&m, 1000000000000,
                                                      10000000, 35000, &width)
                             && width >= 300200 && width <= 300400),
               "width", "one ampere");
    bool rises = true;
    for (int64_t current = 1; current <= 100000000000000; current *= 10) {
        rises = (bool)(rises && cp_pcb_width_for_current(&m, current, 10000000,
                                                         35000, &width)
                       && width >= last);
        last = width;
    }
    check_cond(state, rises, "width", "a larger current with less width");
    check_cond(state, (bool)(cp_pcb_width_for_current(&m, 0, 10000000, 35000,
                                                      &width) && width == 0),
               "width", "no current");
    check_cond(state, (bool)(!cp_pcb_width_for_current(&m, INT64_MAX, 1, 1,
                                                       &width)
        && !cp_pcb_width_for_current(&m, -1, 10000000, 35000, &width)
        && !cp_pcb_width_for_current(&m, 1, 0, 35000, &width)
        && !cp_pcb_width_for_current(&m, 1, 10000000, 0, &width)
        && !cp_pcb_width_for_current(&m, 1, 10000000, 1000001, &width)
        && !cp_pcb_width_for_current(NULL, 1, 1, 1, &width)
        && !cp_pcb_width_for_current(&m, 1, 1, 1, NULL)), "width",
        "an invalid argument is accepted");
}

/* With exponents of one the area is exact: current / (factor * rise). The
 * result is never below it, and at most one nanometre and one part in 10^6
 * above it. */
static void test_exact_width(TestState *state)
{
    CpPcbMethod m;
    cp_zero_bytes(&m, sizeof m);
    m.factor = 1000000;
    m.rise_exponent = 1000000;
    m.area_exponent = 1000000;
    m.area_unit = 1000000000000;
    for (int64_t milliamps = 1; milliamps < 20000; milliamps += 617) {
        int64_t width = 0;
        /* width = I / (1 A/(K mm^2) * 10 K * 0.05 mm) = 2 mm for each ampere */
        const int64_t exact = milliamps * 2000;
        bool good = cp_pcb_width_for_current(&m, milliamps * 1000000000,
                                             10000000, 50000, &width);
        check_cond(state, (bool)(good && width >= exact
                                 && width <= exact + 1 + exact / 1000000 * 2),
                   "exact width", "out of the error bound");
    }
}

static void test_log(TestState *state)
{
    const int64_t one = (int64_t)1 << CP_PCB_LOG_BITS;
    int64_t last = 0;
    bool good = true;
    for (unsigned i = 0U; i < 64U; ++i) {
        good = (bool)(good && cp_pcb_log2((uint64_t)1U << i)
                      == (int64_t)i * one);
    }
    check_cond(state, good, "log2", "a power of two is not exact");
    for (uint64_t value = 1U; value < 100000U; ++value) {
        int64_t now = cp_pcb_log2(value);
        good = (bool)(good && now >= last);
        last = now;
    }
    check_cond(state, good, "log2", "it decreases");
    /* log2(3) = 1.584962500721156 and log2(10) = 3.321928094887362 */
    const int64_t three = cp_pcb_log2(3U);
    const int64_t ten = cp_pcb_log2(10U);
    check_cond(state, (bool)(three <= 425460131
                             && three + CP_PCB_LOG_ERROR > 425460131
                             && ten <= 891723282
                             && ten + CP_PCB_LOG_ERROR > 891723282),
               "log2", "3 and 10");
    check_cond(state, (bool)(cp_pcb_log2(0U) == INT64_MIN), "log2", "zero");
    /* The sum of two logarithms agrees with that of the product. */
    for (uint64_t a = 3U; a < 4000000000U; a = a * 7U + 1U) {
        int64_t sum = cp_pcb_log2(a) + cp_pcb_log2(1000003U);
        int64_t product = cp_pcb_log2(a * 1000003U);
        good = (bool)(good && product - sum < 2 * CP_PCB_LOG_ERROR
                      && sum - product < 2 * CP_PCB_LOG_ERROR);
    }
    check_cond(state, good, "log2", "a product");
}

static void test_drop(TestState *state)
{
    const CpPcbCopper copper = {0U, 17200000, 3900, 20000000};
    /* 17.2 nohm m * (1 + 0.0039 * 46) = 20.28568 nohm m */
    CpPcbDrop drop = {4208000000000, 50000000, 35000, 200000000000, 66000000};
    int64_t width = 0;
    check_cond(state, (bool)(cp_pcb_width_for_drop(&copper, &drop, &width)
                             && width == 609730), "drop", "4.208 A");
    drop.temperature = -40000000;
    check_cond(state, (bool)(cp_pcb_width_for_drop(&copper, &drop, &width)
                             && width == 516983), "drop",
               "a cold conductor uses the reference");
    drop.budget = 0;
    check_cond(state, (bool)(!cp_pcb_width_for_drop(&copper, &drop, &width)
        && !cp_pcb_width_for_drop(NULL, &drop, &width)
        && !cp_pcb_width_for_drop(&copper, NULL, &width)
        && !cp_pcb_width_for_drop(&copper, &drop, NULL)), "drop",
        "an invalid argument is accepted");
    drop.budget = 1;
    check_cond(state, (bool)!cp_pcb_width_for_drop(&copper, &drop, &width),
               "drop", "a width above one metre");
}

static void test_format(TestState *state)
{
    static const struct {
        int64_t value;
        const char *text;
    } items[] = {{0, "0"}, {1, "0.000001"}, {609730, "0.60973"},
                 {2000000, "2"}, {1250000, "1.25"}, {-1500000, "-1.5"},
                 {INT64_MIN, "-9223372036854.775808"}};
    for (size_t i = 0U; i < sizeof items / sizeof items[0]; ++i) {
        char text[CP_PCB_MM_CAP] = {0};
        check_cond(state, (bool)(cp_pcb_format_micro(items[i].value, text)
                                 && strcmp(text, items[i].text) == 0),
                   "format", items[i].text);
    }
}

/* KiCad files */

static void test_patterns(TestState *state)
{
    static const struct {
        const char *name;
        const char *pattern;
    } items[] = {
        {"/V24", "/V24"},
        {"/A.B", "/A\\.B"},
        {"/D[0]", "/D\\[0\\]"},
        {"/~{RST}", "/~[{]RST[}]"},
        {"/a^b$c*d+e?f(g)h|i", "/a\\^b\\$c\\*d\\+e\\?f\\(g\\)h\\|i"}};
    char text[256];
    CpText out;
    for (size_t i = 0U; i < sizeof items / sizeof items[0]; ++i) {
        cp_text_init(&out, text, sizeof text);
        check_cond(state, (bool)(cp_pcb_net_pattern(items[i].name, &out)
                                 && strcmp(text, items[i].pattern) == 0),
                   "pattern", text);
    }
    cp_text_init(&out, text, 4U);
    check_cond(state, (bool)(!cp_pcb_net_pattern("/LONG", &out)
                             && !cp_pcb_net_pattern(NULL, &out)
                             && !cp_pcb_net_pattern("/A", NULL)),
               "pattern", "an invalid argument is accepted");
}

/* Give each net the name of a root label. */
static void name_nets(void)
{
    const CpCircuitGraph *graph = &g_run.rail.facts.graph;
    for (size_t i = 0U; i < graph->net_count; ++i) {
        (void)snprintf(g_run.nets[i].name, sizeof g_run.nets[i].name, "/%s",
                       graph->nets[i].name);
    }
    (void)cp_copy(g_run.project.project, sizeof g_run.project.project, "x");
}

static bool in_order(const char *first, const char *second) // NOLINT(bugprone-easily-swappable-parameters)
{
    const char *a = strstr(g_rules, first);
    const char *b = strstr(g_rules, second);
    return (bool)(a != NULL && b != NULL && a < b);
}

static void test_rule_file(TestState *state)
{
    /* data-return gets a shorter length than data-pair, so its rule is last. */
    static const Edit edits[MAX_EDITS] = {
        {MODEL, "\"id\": \"data-return\"", "\"evidence\"",
         "\"limits\": {\"track_length\": {\"max\": 40, \"unit\": \"mm\", \"evidence\": \"x\"}}, \"evidence\""},
        {MODEL, "\"id\": \"sense-probe\"", "\"evidence\"",
         "\"limits\": {\"track_length\": {\"max\": 80, \"unit\": \"mm\", \"evidence\": \"x\"}}, \"evidence\""},
        END};
    CpText out;
    check_cond(state, load_edited(state, "rules", edits), "rules",
               g_run.error.reason);
    accept_reviews();
    cp_pcb_evaluate(&g_run);
    name_nets();
    cp_text_init(&out, g_rules, sizeof g_rules);
    check_cond(state, (bool)(cp_pcb_write_rules(&g_run, &out)
                             && out.len == strlen(g_rules)), "rules", "write");
    check_cond(state, (bool)(strstr(g_rules,
        "(rule \"copperline width POWER outer\"\n  (severity error)\n"
        "  (layer outer)\n  (condition \"A.NetClass == 'POWER'\")\n"
        "  (constraint track_width (min 0.60973mm) (opt 2mm) (max 5mm)))\n")
        != NULL), "rules", "width");
    check_cond(state, (bool)(strstr(g_rules,
        "(rule \"copperline creepage POWER LOGIC\"\n  (severity error)\n"
        "  (condition \"A.NetClass == 'POWER' && B.NetClass == 'LOGIC'\")\n"
        "  (constraint creepage (min 0.6mm)))\n") != NULL), "rules", "creepage");
    check_cond(state, (bool)(strstr(g_rules,
        "  (condition \"A.NetName == '/DATA+' || A.NetName == '/DATA-'\")\n"
        "  (constraint via_count (max 0)))\n") != NULL), "rules", "vias");
    /* The limit of the process is enough here, so a rule would be the same. */
    check_cond(state, (bool)(strstr(g_rules, "clearance PAIR PAIR") == NULL),
               "rules", "a rule that is not necessary");
    check_cond(state, (bool)(
        in_order("process track_width", "width POWER outer")
        && in_order("process clearance", "clearance POWER POWER")
        && in_order("track_length data-pair", "track_length sense-probe")
        && in_order("track_length sense-probe", "track_length data-return")),
        "rules", "order");

    cp_text_init(&out, g_other, 64U);
    check_cond(state, (bool)(!cp_pcb_write_rules(&g_run, &out)
                             && !cp_pcb_write_rules(NULL, &out)
                             && !cp_pcb_write_rules(&g_run, NULL)),
               "rules", "a full buffer is accepted");
}

static void test_project_file(TestState *state)
{
    CpText out;
    cp_text_init(&out, g_other, sizeof g_other);
    check_cond(state, (bool)(cp_pcb_write_project(&g_run, &out)
                             && out.len == strlen(g_other)), "project", "write");
    check_cond(state, (bool)(strstr(g_other,
        "\"min_track_width\":0.1") != NULL
        && strstr(g_other, "{\"netclass\":\"PAIR\",\"pattern\":\"/DATA\\\\+\"}")
            != NULL
        && strstr(g_other, "\"filename\":\"x.kicad_pro\"") != NULL),
        "project", g_other);
    cp_text_init(&out, g_other, 64U);
    check_cond(state, (bool)(!cp_pcb_write_project(&g_run, &out)
                             && !cp_pcb_write_project(NULL, &out)
                             && !cp_pcb_write_project(&g_run, NULL)),
               "project", "a full buffer is accepted");
}

/* Other functions */

static void test_words(TestState *state)
{
    for (int i = 1; i < CP_PCB_CODE_COUNT; ++i) {
        check_cond(state, (bool)(cp_pcb_code_name((CpPcbCode)i)[0] != '\0'
            && cp_pcb_code_message((CpPcbCode)i)[0] != '\0'), "words",
            "a code has no text");
    }
    for (unsigned i = 0U; i < (unsigned)CP_PCB_ASSUME_COUNT; ++i) {
        check_cond(state, (bool)(cp_pcb_assumption_name(i)[0] != '\0'
            && cp_pcb_assumption_message(i)[0] != '\0'), "words",
            "an assumption has no text");
    }
    check_cond(state, (bool)(cp_pcb_code_name(CP_PCB_CODE_COUNT)[0] == '\0'
        && cp_pcb_code_message(CP_PCB_CODE_COUNT)[0] == '\0'
        && cp_pcb_assumption_name(99U)[0] == '\0'
        && cp_pcb_assumption_message(99U)[0] == '\0'
        && cp_pcb_basis_name((CpPcbBasis)99)[0] == '\0'
        && cp_pcb_item_name((CpPcbItemKind)99)[0] == '\0'
        && cp_pcb_layer_name(99U)[0] == '\0'
        && cp_pcb_limit_name((CpPcbLimitKind)99)[0] == '\0'
        && cp_pcb_obligation_name((CpPcbObligationKind)99)[0] == '\0'
        && cp_pcb_means_name((CpPcbMeans)99)[0] == '\0'
        && cp_pcb_quantity_name((CpPcbObligationLimit)99)[0] == '\0'),
        "words", "an unknown value has a text");
}

static void test_arguments(TestState *state)
{
    CpPlanError error;
    char name[CP_PCB_RULE_CAP] = {0};
    const CpPcbRequest request = {"fixtures/constraints/absent.json", NULL,
                                  NULL};
    cp_pcb_evaluate(NULL);
    check_cond(state, (bool)(!cp_pcb_model_load(NULL, 0U, &g_run.rail.work.tree,
                                                &g_run.model, &error)
        && !cp_pcb_profile_load("{}", 2U, NULL, &g_run.model, &error)
        && !cp_pcb_load(NULL, &g_run) && !cp_pcb_load("x", NULL)
        && !cp_pcb_bind(NULL) && !cp_pcb_nets_find(NULL, &g_run)
        && !cp_pcb_publish(NULL, "x", &g_run)
        && !cp_pcb_rule_name(NULL, NULL, name)
        && !cp_pcb_limit_rule_name(NULL, 0U, 0U, name)
        && cp_pcb_find(NULL, CP_PCB_RESULT_VIA, 0, 0) == NULL
        && cp_pcb_run(NULL, &g_run) == CP_STATUS_INTERNAL
        && cp_pcb_run(&request, NULL) == CP_STATUS_INTERNAL
        && !cp_pcb_report_write_sink(NULL, NULL)
        && !cp_pcb_report_write(NULL, NULL)
        && cp_pcb_cli_run(0, NULL, NULL) == (int)CP_STATUS_INTERNAL),
        "arguments", "a null pointer is accepted");
    check_cond(state, (bool)(cp_pcb_run(&request, &g_run) == CP_STATUS_INPUT
                             && strcmp(g_run.error.reason, "unreadable_input")
                                 == 0), "arguments", "absent file");
    /* An empty check has no width, so there is no default. */
    cp_zero_bytes(&g_run.check, sizeof g_run.check);
    check_cond(state, (bool)(cp_pcb_default_width(&g_run, 0U) == NONE
                             && cp_pcb_default_clearance(&g_run, 0U) == NONE
                             && cp_pcb_via_diameter(&g_run) == NONE),
               "arguments", "defaults without results");
}

/* Limits of the storage */

static void test_limits(TestState *state)
{
    /* More blockers than the record can keep. */
    static const Edit edits[MAX_EDITS] = {
        {MODEL, "\"id\": \"SIGNAL\"", "\"FB\",",
         "\"FB\", \"V24\", \"V24F\", \"V5\","},
        {MODEL, "\"id\": \"POWER\"", NULL, NULL},
        {MODEL, "\"id\": \"LOGIC\"", NULL, NULL},
        {RAILS, "\"id\": \"supply\"", "\"min\": 8", "\"min\": 1"},
        {RAILS, "\"id\": \"supply\"", "\"value\": 24", "\"value\": 90"},
        END};
    check_cond(state, load_edited(state, "blockers", edits), "blockers",
               g_run.error.reason);
    for (size_t i = 0U; i < g_run.rail.facts.model.count; ++i) {
        g_run.rail.facts.model.items[i].review = CP_RAIL_REVIEW_MISSING;
    }
    cp_rail_evaluate(&g_run.rail.facts, NULL, &g_run.rail.check);
    cp_pcb_evaluate(&g_run);
    const CpPcbResult *r = find_in(&g_run.check, "width:SIGNAL/outer");
    check_cond(state, (bool)(r != NULL && r->state == OPEN
                             && r->trace.blocker_count
                                 > (size_t)CP_PCB_MAX_BLOCKERS), "blockers",
               "the count is not complete");

    /* A table without room refuses each result after the last one. */
    CpPcbEval eval = {&g_run.model, &g_run.rail, &g_run.check};
    g_run.check.result_count = (size_t)CP_PCB_MAX_RESULTS - 1U;
    g_run.check.overflow = false;
    check_cond(state, (bool)(cp_pcb_begin(&eval, CP_PCB_RESULT_VIA, "a", "b", "")
                                 != NULL && !g_run.check.overflow
                             && cp_pcb_begin(&eval, CP_PCB_RESULT_VIA, "a", "b", "")
                                 == NULL && g_run.check.overflow),
               "results", "no refusal at the limit");
}

static bool prepare(TestState *state, const char *scratch)
{
    bool good = (bool)(cp_platform_canonical(g_root, scratch)
                       && cp_path_join(g_model, g_root, g_names[MODEL]));
    for (size_t i = 0U; good && i < (size_t)FILE_COUNT; ++i) {
        good = (bool)(read_file("fixtures/constraints", g_names[i], g_base[i])
                      && write_file(g_names[i], g_base[i]));
    }
    check_cond(state, good, "scratch", "the fixtures cannot be copied");
    return good;
}

int main(int argc, char **argv)
{
    TestState state = {0, 0};
    if (argc != 2) {
        (void)fprintf(stderr, "The argument is a scratch directory.\n");
        return 2;
    }
    test_log(&state);
    test_known_width(&state);
    test_exact_width(&state);
    test_drop(&state);
    test_format(&state);
    test_patterns(&state);
    test_words(&state);
    if (prepare(&state, argv[1])) {
        test_nominal(&state);
        test_rules(&state);
        test_refusals(&state);
        test_reviews(&state);
        test_profile_changes(&state);
        test_converter(&state);
        test_rule_file(&state);
        test_project_file(&state);
        test_limits(&state);
        test_arguments(&state);
    }
    (void)printf("%d checks, %d failures\n", state.checks, state.failures);
    return state.failures == 0 ? 0 : 1;
}
