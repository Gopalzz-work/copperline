/* Unit tests for the design rules proof. They use written reports, so they do
 * not need KiCad.
 * Usage: copperline-board-proof-tests */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "../src/board_drc.h"
#include "../src/board_format.h"
#include "../src/board_proof.h"
#include "../src/board_proof_answer.h"
#include "../src/board_proof_copy.h"
#include "../src/board_proof_env.h"
#include "../src/board_rules.h"
#include "../src/platform/platform.h"
#include "../src/text.h"

enum { TEXT_CAP = 1048576, OUT_CAP = 4194304, MUTATIONS = 20000 };

typedef struct {
    char text[TEXT_CAP];
    size_t len;
    CpDrcReport report;
} Sample;

#define RULE(name, body) "(rule " name " " body ")\n"
#define V "(version 1)\n"

static int failures = 0;
static Sample saved;
static Sample limits;
static Sample strictest;
static Sample earlier;
static Sample earlier_limits;
static CpDrcWork work;
static CpRules rules;
static CpRulesFacts facts;
static CpRulesWork rules_work;
static CpProofCopyFacts copy;
static CpProofProject project;
static CpProofInput input;
static CpProofResult result;
static CpError error;
static char out[OUT_CAP];
static char scratch[TEXT_CAP];

static void check(bool ok, const char *label)
{
    if (!ok) {
        failures++;
        printf("FAIL %s (reason %s: %s)\n", label, error.reason, error.message);
    }
}

static void check_count(size_t got, size_t expected, const char *label)
{
    if (got != expected) {
        failures++;
        printf("FAIL %s: %zu, expected %zu\n", label, got, expected);
    }
}

/* Reports */

#if defined(__GNUC__)
__attribute__((format(printf, 2, 3)))
#endif
static void add(Sample *s, const char *format, ...)
{
    va_list args;
    va_start(args, format);
    const int written = vsnprintf(s->text + s->len, TEXT_CAP - s->len, format, args);
    va_end(args);
    check(written >= 0 && (size_t)written < TEXT_CAP - s->len, "sample size");
    s->len += written < 0 ? 0U : (size_t)written;
}

static const char *ignored_list = "";

static void begin(Sample *s)
{
    s->len = 0U;
    add(s, "{\"$schema\":\"https://schemas.kicad.org/drc.v1.json\","
        "\"coordinate_units\":\"mm\",\"date\":\"2026-01-01T00:00:00\","
        "\"ignored_checks\":[%s],"
        "\"included_severities\":[\"error\",\"warning\",\"exclusion\"],"
        "\"kicad_version\":\"10.0.9\",\"source\":\"a.kicad_pcb\",\"violations\":[",
        ignored_list);
}

/* The test footprint of Copperline. */
static void add_rule_canary(Sample *s)
{
    add(s, "{\"type\":\"assertion_failure\",\"severity\":\"error\",\"description\":"
        "\"Assertion failure (rule '" CP_DRC_CANARY_NAME "')\",\"items\":["
        "{\"description\":\"Footprint\",\"pos\":{\"x\":0,\"y\":0},\"uuid\":\""
        CP_DRC_CANARY_UUID "\"}]}");
}

/* Two objects with the last digits a and b. */
static void add_level(Sample *s, const char *type, const char *severity, // NOLINT(bugprone-easily-swappable-parameters)
                      const char *more, unsigned a, unsigned b)
{
    add(s, ",{\"type\":\"%s\",\"severity\":\"%s\",%s\"description\":"
        "\"%s\",\"items\":[{\"description\":\"A\",\"pos\":{\"x\":1.5,\"y\":-2},"
        "\"uuid\":\"11111111-0000-4000-8000-%012u\"},{\"description\":\"B\","
        "\"pos\":{\"x\":3,\"y\":4},\"uuid\":\"11111111-0000-4000-8000-%012u\"}]}",
        type, severity, more, type, a, b);
}

static void add_pair(Sample *s, const char *type, const char *more, unsigned a, // NOLINT(bugprone-easily-swappable-parameters)
                     unsigned b)
{
    add_level(s, type, "error", more, a, b);
}

static void finish(Sample *s, const char *nets, bool parity)
{
    add(s, "],\"unconnected_items\":[%s],\"schematic_parity\":[%s]}", nets,
        parity ? "{\"type\":\"extra_footprint\",\"severity\":\"warning\","
                 "\"description\":\"Extra footprint\",\"items\":[{\"description\":"
                 "\"Footprint\",\"pos\":{\"x\":0,\"y\":0},\"uuid\":\""
                 CP_DRC_CANARY_UUID "\"}]}" : "");
}

static bool read(Sample *s)
{
    static const CpDrcExpected expected = {"a.kicad_pcb", "10.0.9"};
    return cp_drc_read(s->text, s->len, &expected, &s->report, &work, &error);
}

static void clean(Sample *s)
{
    begin(s);
    add_rule_canary(s);
    finish(s, "", true);
    check(read(s), "clean report");
}

static void one_pair(Sample *s, const char *type, const char *more, unsigned a, // NOLINT(bugprone-easily-swappable-parameters)
                     unsigned b)
{
    begin(s);
    add_rule_canary(s);
    add_pair(s, type, more, a, b);
    finish(s, "", true);
    check(read(s), type);
}

static void one_level(Sample *s, const char *type, const char *severity, // NOLINT(bugprone-easily-swappable-parameters)
                      const char *more)
{
    begin(s);
    add_rule_canary(s);
    add_level(s, type, severity, more, 1U, 2U);
    finish(s, "", true);
    check(read(s), type);
}

/* One narrow connection near three objects. */
static void three_items(Sample *s, unsigned a, unsigned b, unsigned c) // NOLINT(bugprone-easily-swappable-parameters)
{
    const unsigned ids[] = {a, b, c};
    begin(s);
    add_rule_canary(s);
    add(s, ",{\"type\":\"connection_width\",\"severity\":\"error\",\"description\":\"\","
           "\"items\":[");
    for (size_t i = 0U; i < 3U; ++i) {
        add(s, "%s{\"description\":\"A\",\"pos\":{\"x\":0,\"y\":0},"
               "\"uuid\":\"11111111-0000-4000-8000-%012u\"}", i == 0U ? "" : ",", ids[i]);
    }
    add(s, "]}");
    finish(s, "", true);
    check(read(s), "three objects");
}

/* Two findings of one check for the same objects. */
static void two_pairs(Sample *s, const char *type)
{
    begin(s);
    add_rule_canary(s);
    add_pair(s, type, "", 1U, 2U);
    add_pair(s, type, "", 1U, 2U);
    finish(s, "", true);
    check(read(s), type);
}

/* Judge */

static void set_rules(const char *text)
{
    check(cp_rules_read(text, strlen(text), &rules, &error), "read rules");
    cp_rules_facts(&rules, &facts);
}

static void reset(void)
{
    ignored_list = "";
    (void)memset(&input, 0, sizeof input);
    (void)memset(&copy, 0, sizeof copy);
    (void)memset(&project, 0, sizeof project);
    set_rules("");
    input.board_name = "a.kicad_pcb";
    input.rules_name = "a.kicad_dru";
    input.version = "10.0.9";
    input.rules = &rules;
    input.facts = &facts;
    input.copy = &copy;
    input.objects.tracks = 5U;
    input.objects.pads = 2U;
    input.objects.copper_pads = 2U;
    input.objects.footprints = 1U;
    input.reports.saved = &saved.report;
    clean(&saved);
}

static const CpProofProblem *problem(CpProofCode code, const char *subject)
{
    for (size_t i = 0U; i < result.problem_count; ++i) {
        if (result.problems[i].code == code
            && (subject == NULL || cp_text_is(result.problems[i].subject, subject))) {
            return &result.problems[i];
        }
    }
    return NULL;
}

/* Judge the present rules, copy and project, as if the stricter checks found
 * nothing. */
static void judge_needs(void)
{
    input.reports.needs = cp_proof_needs(&rules, &facts, &copy, &project);
    input.project = project;
    clean(&limits);
    clean(&strictest);
    input.reports.limits = input.reports.needs.limits ? &limits.report : NULL;
    input.reports.strictest = input.reports.needs.strictest ? &strictest.report : NULL;
    cp_proof_judge(&input, &result);
}

static CpProofCheckState state(const char *key)
{
    return result.states[cp_drc_check_find(key)];
}

static CpProofExtent extent(const char *key)
{
    return cp_proof_extent(&result, key);
}

/* The check that shows the gap of each code, and the extents that it can have.
 * A NULL check is the subject of the problem, or a check with a limit of this
 * constraint type. */
static void check_extents(const char *label)
{
    enum {
        OFF = 1U << CP_PROOF_EXTENT_IGNORED,
        CUT = 1U << CP_PROOF_EXTENT_CUT,
        OPEN = 1U << CP_PROOF_EXTENT_NOT_PROVEN,
        LIBRARY = 1U << CP_PROOF_EXTENT_LIBRARY,
        ADDED = 1U << CP_PROOF_EXTENT_NEW_CHECK
    };
    static const struct {
        CpProofCode code;
        const char *check;
        unsigned extents;
    } gaps[] = {
        {CP_PROOF_RULES_NOT_LOADED, "clearance", OPEN | OFF | CUT},
        {CP_PROOF_MANDATORY_IGNORED, NULL, OFF},
        {CP_PROOF_LIST_CUT, NULL, CUT | OFF},
        {CP_PROOF_PARITY_NOT_RUN, "extra_footprint", OPEN | OFF},
        {CP_PROOF_RULES_NOT_UNDERSTOOD, "clearance", OPEN | OFF | CUT},
        {CP_PROOF_RULE_ORDER, NULL, OPEN | OFF | CUT},
        {CP_PROOF_STRICTER_NOT_RUN, "clearance", OPEN | OFF | CUT},
        {CP_PROOF_STRICTER_NOT_LOADED, "clearance", OPEN | OFF | CUT},
        {CP_PROOF_FILLS_NOT_COPIED, "clearance", OPEN | OFF | CUT},
        {CP_PROOF_ZONE_RULES, "clearance", OPEN | OFF | CUT},
        {CP_PROOF_ZERO_CLEARANCE, NULL, OPEN | OFF | CUT},
        {CP_PROOF_TUNING_PROFILE, NULL, OFF},
        {CP_PROOF_CLASS_PRIORITY, NULL, OPEN | OFF | CUT},
        {CP_PROOF_MICROVIA_SIZE, NULL, OPEN | OFF | CUT},
        {CP_PROOF_PAIR_CLEARANCE, NULL, OPEN | OFF | CUT},
        {CP_PROOF_NEGATIVE_CLEARANCE, NULL, OPEN | OFF | CUT},
        {CP_PROOF_NOT_EXAMINED, NULL, OPEN | OFF | CUT},
        {CP_PROOF_LIBRARY_MISSING, NULL, LIBRARY | OPEN | OFF},
        {CP_PROOF_UNKNOWN_CHECK, NULL, ADDED | OPEN | OFF | CUT}};
    for (size_t i = 0U; i < result.examined_count; ++i) {
        const CpProofExtent value = result.examined[i].extent;
        check(value != CP_PROOF_EXTENT_UNKNOWN, label);
        check(i >= result.check_count || result.states[i] != CP_PROOF_CHECK_PASSED
              || value == CP_PROOF_EXTENT_ALL, label);
    }
    for (size_t i = 0U; i < result.problem_count; ++i) {
        const CpProofProblem *item = &result.problems[i];
        for (size_t k = 0U; k < sizeof gaps / sizeof gaps[0]; ++k) {
            if (gaps[k].code != item->code) {
                continue;
            }
            const char *name = gaps[k].check == NULL ? item->subject : gaps[k].check;
            bool shown = false;
            for (size_t c = 0U; c < result.examined_count; ++c) {
                const CpProofExamined *entry = &result.examined[c];
                shown = shown || (((1U << (unsigned)entry->extent) & gaps[k].extents) != 0U
                                  && (cp_text_is(entry->key, name)
                                      || cp_proof_type_limits(name, entry->key)));
            }
            if (!shown) {
                printf("FAIL %s: no check shows %s of '%s'\n", label,
                       cp_proof_code_name(item->code), item->subject);
                failures++;
            }
            check(cp_proof_explained(&result, item) == shown, label);
        }
    }
}

static void expect(CpProofVerdict verdict, CpProofCode code, const char *subject,
                   const char *label)
{
    cp_proof_judge(&input, &result);
    check_extents(label);
    check(result.verdict == verdict, label);
    check(problem(code, subject) != NULL, label);
}

static void test_reader(void)
{
    static const char *const wrong[][2] = {
        {"a.kicad_pcb", "drc_other_source"}, {"10.0.9", "drc_other_release"},
        {"\"mm\"", "drc_schema"}, {"drc.v1", "drc_schema"},
        {"exclusion\"]", "drc_partial"}, {"\"date\"", "drc_schema"},
        {"\"severity\":\"error\"", "drc_invalid"}, {"\"items\"", "drc_invalid"},
        {"\"y\"", "drc_invalid"}, {"4000", "drc_invalid"},
        {"schematic_parity", "drc_schema"}, {"unconnected_items", "drc_schema"}};
    reset();
    one_pair(&saved, "clearance", "", 2U, 1U);
    check_count(saved.report.count, 3U, "findings");
    check(saved.report.rule_fired && saved.report.parity_fired, "canary found");
    /* Change one character of each part. */
    for (size_t i = 0U; i < sizeof wrong / sizeof wrong[0]; ++i) {
        one_pair(&saved, "clearance", "", 2U, 1U);
        char *at = strstr(saved.text, wrong[i][0]);
        check(at != NULL, wrong[i][0]);
        if (at != NULL) {
            at[1] = '~';
        }
        check(!read(&saved) && cp_text_is(error.reason, wrong[i][1]), wrong[i][0]);
    }
}

/* A new member can change the meaning of a finding. */
static void test_unknown_member(void)
{
    reset();
    begin(&saved);
    add_rule_canary(&saved);
    add_pair(&saved, "clearance", "\"waived\":true,", 1U, 2U);
    finish(&saved, "", true);
    check(!read(&saved), "unknown member of a finding");
    begin(&saved);
    add_rule_canary(&saved);
    add_pair(&saved, "clearance", "\"severity\":\"error\",", 1U, 2U);
    finish(&saved, "", true);
    check(!read(&saved), "repeated member of a finding");
    static const char *const ignored[] = {
        "{\"key\":\"clearance\",\"description\":\"x\",\"count\":1}",
        "{\"key\":\"clearance\",\"description\":\"x\",\"description\":\"x\"}",
        "{\"description\":\"x\"}", "{\"key\":\"clearance\",\"description\":1}"};
    for (size_t i = 0U; i < sizeof ignored / sizeof ignored[0]; ++i) {
        ignored_list = ignored[i];
        begin(&saved);
        add_rule_canary(&saved);
        finish(&saved, "", true);
        check(!read(&saved), ignored[i]);
    }
    ignored_list = "";
    clean(&saved);
    saved.text[saved.len] = ' ';
    saved.text[saved.len + 1U] = '1';
    saved.len += 2U;
    check(!read(&saved), "text after the report");
}

/* A teardrop has no UUID in the board file, so KiCad reports another one each
 * time. The same is true for an object with the zero UUID. */
static void test_unstable_uuid(void)
{
    static const char text[] = ",{\"type\":\"clearance\",\"severity\":\"error\","
        "\"description\":\"c\",\"items\":[{\"description\":\"%s\",\"pos\":"
        "{\"x\":%d,\"y\":4},\"uuid\":\"%s\"}]}";
    static const char *const names[] = {"Teardrop [A] on F.Cu", "Board", "Polygon"};
    static const char *const ids[][2] = {
        {"11111111-0000-4000-8000-000000000001", "11111111-0000-4000-8000-000000000002"},
        {"00000000-0000-0000-0000-000000000000", "00000000-0000-0000-0000-000000000000"},
        {CP_DRC_COPY_UUID "1111-111111111111", CP_DRC_COPY_UUID "1111-111111111111"}};
    reset();
    input.baseline.saved = &earlier.report;
    for (size_t i = 0U; i < 3U; ++i) {
        Sample *const samples[] = {&saved, &earlier};
        for (size_t side = 0U; side < 2U; ++side) {
            begin(samples[side]);
            add_rule_canary(samples[side]);
            add(samples[side], text, names[i], 3, ids[i][side]);
            finish(samples[side], "", true);
            check(read(samples[side]), names[i]);
            check(!samples[side]->report.items[1].has_uuid, names[i]);
        }
        cp_proof_judge(&input, &result);
        check_count(result.changes[CP_PROOF_SAME], 1U, names[i]);
    }
    begin(&saved);
    add_rule_canary(&saved);
    add(&saved, text, names[0], 5, ids[0][0]);
    finish(&saved, "", true);
    check(read(&saved), "another place");
    cp_proof_judge(&input, &result);
    check_count(result.changes[CP_PROOF_NEW], 1U, "a teardrop at another place");
}

static void test_damage(void)
{
    unsigned random = 1U;
    size_t accepted = 0U;
    reset();
    one_pair(&saved, "clearance", "\"excluded\":true,\"comment\":\"c\",", 2U, 1U);
    const size_t len = saved.len;
    (void)memcpy(scratch, saved.text, len);
    for (size_t cut = 0U; cut < len; ++cut) {
        saved.len = cut;
        accepted += read(&saved) ? 1U : 0U;
    }
    check_count(accepted, 0U, "a report that ends early");
    saved.len = len;
    for (size_t i = 0U; i < (size_t)MUTATIONS; ++i) {
        random = random * 1103515245U + 12345U;
        const size_t at = (random >> 8U) % len;
        saved.text[at] = (char)(random >> 24U);
        if (read(&saved)) {
            cp_proof_judge(&input, &result);
        }
        saved.text[at] = scratch[at];
    }
    check(read(&saved), "the report after the damage test");
}

static void test_pass(void)
{
    reset();
    cp_proof_judge(&input, &result);
    check(result.verdict == CP_PROOF_PASS && result.problem_count == 0U, "pass");
    check(state("track_width") == CP_PROOF_CHECK_PASSED, "track width passed");
    check(state("via_diameter") == CP_PROOF_CHECK_NO_OBJECTS, "no vias");
    check(state("creepage") == CP_PROOF_CHECK_NO_RULE, "no creepage rule");
    check(state("diff_pair_gap_out_of_range") == CP_PROOF_CHECK_UNPROVEN,
          "differential pairs");
    check(state("hole_to_hole") == CP_PROOF_CHECK_NO_OBJECTS, "only SMD pads");
    check(state("annular_width") == CP_PROOF_CHECK_NO_OBJECTS, "only SMD pads");
    check(state("text_height") == CP_PROOF_CHECK_UNPROVEN, "texts");
    input.objects.tracks = 0U;
    input.objects.pads = 0U;
    input.objects.copper_pads = 0U;
    expect(CP_PROOF_NOT_CHECKED, CP_PROOF_NOTHING_TO_CHECK, "a.kicad_pcb",
           "an empty board");
    check(state("track_width") == CP_PROOF_CHECK_NO_OBJECTS, "no tracks");
}

/* Objects without copper: a rule area, a zone that is not filled, and holes. */
static void test_no_copper(void)
{
    static const char *const checks[] = {"clearance", "shorting_items",
                                         "unconnected_items", "zones_intersect"};
    reset();
    input.objects.tracks = 0U;
    input.objects.pads = 3U;
    input.objects.zones = 2U;
    input.objects.copper_pads = 0U;
    input.objects.holes = 3U;
    expect(CP_PROOF_NOT_CHECKED, CP_PROOF_NOTHING_TO_CHECK, "a.kicad_pcb",
           "a board without copper");
    for (size_t i = 0U; i < sizeof checks / sizeof checks[0]; ++i) {
        check(state(checks[i]) == CP_PROOF_CHECK_NO_OBJECTS, checks[i]);
    }
    check(state("hole_to_hole") == CP_PROOF_CHECK_PASSED, "holes");
    check(state("annular_width") == CP_PROOF_CHECK_NO_OBJECTS, "holes without copper");
    input.objects.fills = 1U;
    cp_proof_judge(&input, &result);
    check(result.verdict == CP_PROOF_PASS, "a filled area is copper");
    input.objects.fills = 0U;
    input.objects.copper_pads = 1U;
    cp_proof_judge(&input, &result);
    check(result.verdict == CP_PROOF_PASS, "a pad is copper");
}

static void test_canary(void)
{
    reset();
    begin(&saved);
    finish(&saved, "", true);
    check(read(&saved), "report without the canary");
    expect(CP_PROOF_FAIL, CP_PROOF_RULES_NOT_LOADED, "a.kicad_dru",
           "B5: the canary did not fire");
    check(state("track_width") == CP_PROOF_CHECK_NOT_CHECKED,
          "nothing passed without the canary");
    /* A user assertion on the test footprint is not the canary. */
    begin(&saved);
    add_rule_canary(&saved);
    char *name = strstr(saved.text, "rule '");
    name[6] = 'x';
    finish(&saved, "", true);
    check(read(&saved), "report with another assertion");
    expect(CP_PROOF_FAIL, CP_PROOF_RULES_NOT_LOADED, "a.kicad_dru",
           "another rule is not the canary");
    begin(&saved);
    add_rule_canary(&saved);
    finish(&saved, "", false);
    check(read(&saved), "report without the schematic");
    expect(CP_PROOF_NOT_CHECKED, CP_PROOF_PARITY_NOT_RUN, NULL,
           "the schematic was not compared");
    check(state("net_conflict") == CP_PROOF_CHECK_NOT_CHECKED, "parity check");
    check(state("track_width") == CP_PROOF_CHECK_PASSED, "rules without parity");
}

static void many(Sample *s, const char *type, size_t count)
{
    begin(s);
    add_rule_canary(s);
    for (size_t i = 0U; i < count; ++i) {
        add_pair(s, type, "", (unsigned)i, (unsigned)i + 5000U);
    }
    finish(s, "", true);
    check(read(s), type);
}

static void test_limits(void)
{
    static const struct {
        const char *type;
        size_t limit;
    } cases[] = {{"track_width", 199U}, {"clearance", 499U},
                 {"unconnected_items", 499U}, {"silk_overlap", 199U},
                 {"future_check", 199U}};
    reset();
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        many(&saved, cases[i].type, cases[i].limit - 1U);
        cp_proof_judge(&input, &result);
        check(problem(CP_PROOF_LIST_CUT, NULL) == NULL, "a list below its limit");
        check(problem(CP_PROOF_VIOLATIONS, cases[i].type) != NULL, cases[i].type);
        many(&saved, cases[i].type, cases[i].limit);
        expect(CP_PROOF_NOT_CHECKED, CP_PROOF_LIST_CUT, cases[i].type,
               "L2: a list at its limit");
        const CpProofProblem *cut = problem(CP_PROOF_LIST_CUT, cases[i].type);
        check(cut != NULL && cut->limit == cases[i].limit, "L2: the limit");
        check_count(result.findings.count, cases[i].limit, "the findings stay visible");
    }
    /* The canary can be the finding that KiCad cuts. */
    begin(&saved);
    add_rule_canary(&saved);
    char *name = strstr(saved.text, "rule '");
    name[6] = 'x';
    for (unsigned i = 0U; i < 198U; ++i) {
        add_pair(&saved, "assertion_failure", "", i, i + 5000U);
    }
    finish(&saved, "", true);
    check(read(&saved), "assertions");
    expect(CP_PROOF_NOT_CHECKED, CP_PROOF_LIST_CUT, "assertion_failure",
           "a cut list without the canary");
}

static void test_ignored(void)
{
    reset();
    ignored_list = "{\"key\":\"clearance\",\"description\":\"x\"},"
                   "{\"key\":\"missing_courtyard\",\"description\":\"x\"},"
                   "{\"key\":\"future_check\",\"description\":\"x\"}";
    one_pair(&saved, "track_width", "\"excluded\":true,\"comment\":\"ok\",", 1U, 2U);
    expect(CP_PROOF_FAIL, CP_PROOF_MANDATORY_IGNORED, "clearance",
           "B6: a mandatory check is ignored");
    check(problem(CP_PROOF_MANDATORY_IGNORED, "missing_courtyard") == NULL,
          "an optional check is ignored");
    check(problem(CP_PROOF_MANDATORY_IGNORED, "future_check") != NULL,
          "a new check is mandatory");
    check(problem(CP_PROOF_UNKNOWN_CHECK, "future_check") != NULL, "a new check");
    check(state("clearance") == CP_PROOF_CHECK_IGNORED, "ignored is visible");
    check(problem(CP_PROOF_EXCLUDED, "track_width") != NULL, "B6: an exclusion");
    check(problem(CP_PROOF_VIOLATIONS, "track_width") == NULL, "B6: once");
    check(state("track_width") == CP_PROOF_CHECK_FAILED, "B6: excluded fails");
    ignored_list = "";
    /* A project can change a mandatory check to a warning. */
    one_level(&saved, "track_width", "warning", "");
    expect(CP_PROOF_FAIL, CP_PROOF_VIOLATIONS, "track_width",
           "a mandatory check as a warning");
    one_level(&saved, "hole_to_hole", "warning", "");
    cp_proof_judge(&input, &result);
    check(result.verdict == CP_PROOF_PASS
          && state("hole_to_hole") == CP_PROOF_CHECK_WARNED, "a warning");
    /* KiCad writes the severity of the project for an excluded finding, so an
     * excluded error of a rule can look like a warning. */
    one_level(&saved, "hole_to_hole", "warning", "\"excluded\":true,");
    expect(CP_PROOF_FAIL, CP_PROOF_EXCLUDED, "hole_to_hole",
           "B6: an excluded warning");
    /* The canary cannot fire when its check is ignored. */
    ignored_list = "{\"key\":\"assertion_failure\",\"description\":\"x\"}";
    begin(&saved);
    add(&saved, "{\"type\":\"track_dangling\",\"severity\":\"warning\","
        "\"description\":\"d\",\"items\":[]}");
    finish(&saved, "", true);
    check(read(&saved), "an ignored canary");
    expect(CP_PROOF_FAIL, CP_PROOF_MANDATORY_IGNORED, "assertion_failure",
           "the check of the canary is ignored");
    check(problem(CP_PROOF_RULES_NOT_LOADED, NULL) == NULL, "the correct cause");
    check(state("track_width") == CP_PROOF_CHECK_NOT_CHECKED, "no pass");
    /* KiCad does not do some checks if "clearance" is off. */
    ignored_list = "{\"key\":\"clearance\",\"description\":\"x\"}";
    clean(&saved);
    cp_proof_judge(&input, &result);
    check(state("tracks_crossing") == CP_PROOF_CHECK_NOT_CHECKED
          && state("shorting_items") == CP_PROOF_CHECK_NOT_CHECKED, "with clearance");
    check(state("track_width") == CP_PROOF_CHECK_PASSED, "without clearance");
    ignored_list = "";
}

/* A new check has an extent, also if only a stricter report has it, and also if
 * the report ignores it. A check that a rule can change is not proven if one
 * needed report ignores it. */
static void test_new_check_in_each_report(void)
{
    static const char *const lists[] = {
        "{\"key\":\"future_check\",\"description\":\"x\"}",
        "{\"key\":\"future_check\",\"description\":\"x\"},"
        "{\"key\":\"later_check\",\"description\":\"x\"}"};
    Sample *const samples[] = {&saved, &limits, &strictest};
    for (size_t report = 0U; report < 3U; ++report) {
        for (size_t kind = 0U; kind < 3U; ++kind) {
            reset();
            clean(&limits);
            clean(&strictest);
            input.reports.limits = &limits.report;
            input.reports.strictest = &strictest.report;
            if (kind < 2U) {
                ignored_list = lists[kind];
                clean(samples[report]);
                ignored_list = "";
            } else {
                one_level(samples[report], "future_check", "warning", "");
            }
            expect(report == 0U ? CP_PROOF_FAIL : CP_PROOF_NOT_CHECKED,
                   CP_PROOF_UNKNOWN_CHECK, "future_check", "a new check in one report");
            const CpProofExtent got = extent("future_check");
            check(got == (report == 0U && kind < 2U ? CP_PROOF_EXTENT_IGNORED
                                                   : CP_PROOF_EXTENT_NEW_CHECK),
                  "the extent of a new check");
            check((extent("later_check") != CP_PROOF_EXTENT_UNKNOWN) == (kind == 1U),
                  "each new check has an extent");
            check_count(result.examined_count,
                        cp_drc_check_count() + (kind == 1U ? 2U : 1U), "one time");
        }
    }
    /* All reports have the same new check. */
    reset();
    ignored_list = lists[0];
    clean(&saved);
    clean(&limits);
    clean(&strictest);
    ignored_list = "";
    input.reports.limits = &limits.report;
    input.reports.strictest = &strictest.report;
    cp_proof_judge(&input, &result);
    check_count(result.examined_count, cp_drc_check_count() + 1U, "the same new check");
}

/* Each check that one of the three reports ignores. */
static void test_ignored_in_each_report(void)
{
    Sample *const samples[] = {&saved, &limits, &strictest};
    for (size_t i = 0U; i < cp_drc_check_count(); ++i) {
        const CpDrcCheck *known = cp_drc_check_at(i);
        for (size_t report = 0U; report < 3U; ++report) {
            char list[128];
            const int len = snprintf(list, sizeof list,
                "{\"key\":\"%s\",\"description\":\"x\"}", known->key);
            check(len > 0 && (size_t)len < sizeof list, known->key);
            reset();
            clean(&limits);
            clean(&strictest);
            input.reports.limits = &limits.report;
            input.reports.strictest = &strictest.report;
            ignored_list = list;
            clean(samples[report]);
            ignored_list = "";
            cp_proof_judge(&input, &result);
            check_extents(known->key);
            const CpProofExtent got = extent(known->key);
            if (report == 0U) {
                check(got == CP_PROOF_EXTENT_IGNORED, known->key);
            } else if (known->rule != CP_DRC_RULE_NONE
                       || cp_text_is(known->key, "assertion_failure")) {
                check(got == CP_PROOF_EXTENT_NOT_PROVEN, known->key);
            } else {
                /* No rule changes this check, so the saved report has its result. */
                check(got != CP_PROOF_EXTENT_IGNORED, known->key);
            }
        }
    }
}

static void compare(size_t same, size_t changed, size_t new_count, size_t resolved, // NOLINT(bugprone-easily-swappable-parameters)
                    const char *label)
{
    cp_proof_judge(&input, &result);
    check(result.compared, label);
    check_count(result.changes[CP_PROOF_SAME], same, label);
    check_count(result.changes[CP_PROOF_CHANGED], changed, label);
    check_count(result.changes[CP_PROOF_NEW], new_count, label);
    check_count(result.changes[CP_PROOF_RESOLVED], resolved, label);
}

static void test_compare(void)
{
    reset();
    input.baseline.saved = &earlier.report;
    one_pair(&earlier, "clearance", "", 1U, 2U);
    one_pair(&saved, "clearance", "", 2U, 1U);
    compare(1U, 0U, 0U, 0U, "the order of the objects");
    check(result.verdict == CP_PROOF_FAIL, "a baseline does not authorize a release");
    one_pair(&saved, "clearance", "", 1U, 3U);
    compare(0U, 0U, 1U, 1U, "B2: another violation, the same number");
    one_pair(&saved, "clearance", "", 1U, 2U);
    strstr(strstr(saved.text, "\"clearance\""), "description\":\"")[14] = 'X';
    check(read(&saved), "another text");
    compare(0U, 1U, 0U, 0U, "another distance");
    /* The same objects two times. */
    begin(&saved);
    add_rule_canary(&saved);
    add_pair(&saved, "clearance", "", 1U, 2U);
    add_pair(&saved, "clearance", "", 1U, 2U);
    finish(&saved, "", true);
    check(read(&saved), "two findings");
    compare(1U, 0U, 1U, 0U, "a second violation of the same objects");
    many(&saved, "track_width", 199U);
    many(&earlier, "track_width", 10U);
    compare(10U, 0U, 0U, 0U, "a cut list");
    check_count(result.changes[CP_PROOF_UNKNOWN], 189U, "unknown in a cut list");
    check(!result.comparison_complete, "the comparison is not complete");
    clean(&saved);
    one_pair(&earlier, "clearance", "", 1U, 2U);
    input.baseline.needs.limits = true;
    compare(0U, 0U, 0U, 0U, "an earlier state without its stricter check");
    check_count(result.changes[CP_PROOF_UNKNOWN], 1U, "an unknown change");
    clean(&earlier_limits);
    input.baseline.limits = &earlier_limits.report;
    compare(0U, 0U, 0U, 1U, "a corrected violation");
    check(result.comparison_complete, "the comparison is complete");
    check(result.verdict == CP_PROOF_PASS, "a corrected board");
    /* The rules of one state are not known, so a stricter check did not run. */
    set_rules(V "(future)");
    const CpProofNeeds unknown = cp_proof_needs(&rules, &facts, &copy, &project);
    set_rules("");
    input.baseline.limits = NULL;
    input.baseline.needs = unknown;
    compare(0U, 0U, 0U, 0U, "an earlier state with unknown rules");
    check_count(result.changes[CP_PROOF_UNKNOWN], 1U, "an unknown change");
    input.baseline.needs = input.reports.needs;
    input.reports.needs = unknown;
    compare(0U, 0U, 0U, 0U, "unknown rules");
    check_count(result.changes[CP_PROOF_UNKNOWN], 1U, "an unknown change");
}

/* A finding without objects compares by its text. */
static void test_no_objects(void)
{
    reset();
    begin(&saved);
    add_rule_canary(&saved);
    add(&saved, ",{\"type\":\"missing_footprint\",\"severity\":\"warning\","
        "\"description\":\"Missing footprint R1 (10k)\",\"items\":[]}");
    finish(&saved, "", true);
    check(read(&saved), "missing footprint");
    begin(&earlier);
    add_rule_canary(&earlier);
    add(&earlier, ",{\"type\":\"missing_footprint\",\"severity\":\"warning\","
        "\"description\":\"Missing footprint R2 (10k)\",\"items\":[]}");
    finish(&earlier, "", true);
    check(read(&earlier), "missing footprint");
    input.baseline.saved = &earlier.report;
    compare(0U, 0U, 1U, 1U, "another missing footprint");
    check(problem(CP_PROOF_VIOLATIONS, "missing_footprint") != NULL,
          "a missing footprint blocks a release");
}

static void test_hidden(void)
{
    reset();
    input.reports.needs.limits = true;
    expect(CP_PROOF_NOT_CHECKED, CP_PROOF_STRICTER_NOT_RUN, NULL,
           "L1: the stricter check did not run");
    check(state("clearance") == CP_PROOF_CHECK_NOT_CHECKED, "clearance not checked");
    check(state("tracks_crossing") == CP_PROOF_CHECK_NOT_CHECKED,
          "a clearance rule can hide crossing tracks");
    check(state("track_dangling") == CP_PROOF_CHECK_PASSED, "no rule use");
    input.reports.limits = &limits.report;
    input.reports.strictest = &strictest.report;
    clean(&strictest);
    begin(&limits);
    add_rule_canary(&limits);
    add_pair(&limits, "clearance", "", 1U, 2U);
    add_pair(&limits, "clearance", "", 2U, 1U);
    /* A copied area and its own zone. */
    add_pair(&limits, "clearance", "", 7U, 7U);
    add_pair(&limits, "items_not_allowed", "", 1U, 2U);
    add_pair(&limits, "track_dangling", "", 1U, 2U);
    finish(&limits, "", true);
    check(read(&limits), "stricter report");
    expect(CP_PROOF_FAIL, CP_PROOF_HIDDEN, "clearance", "L1: a hidden violation");
    check_count(result.findings.count, 1U, "one hidden violation");
    check(result.findings.items[0].hidden, "the violation is hidden");
    one_pair(&saved, "clearance", "", 1U, 2U);
    expect(CP_PROOF_FAIL, CP_PROOF_VIOLATIONS, "clearance", "a visible violation");
    check(problem(CP_PROOF_HIDDEN, NULL) == NULL, "a violation is counted once");
    clean(&saved);
    /* A narrow neck of a zone. KiCad names the zone and its copy. */
    one_pair(&limits, "connection_width", "", 7U, 7U);
    expect(CP_PROOF_FAIL, CP_PROOF_HIDDEN, "connection_width", "a hidden narrow neck");
    three_items(&limits, 7U, 7U, 9U);
    one_pair(&saved, "connection_width", "", 9U, 7U);
    expect(CP_PROOF_FAIL, CP_PROOF_VIOLATIONS, "connection_width", "a visible narrow neck");
    check(problem(CP_PROOF_HIDDEN, NULL) == NULL && result.findings.count == 1U,
          "a zone and its copy are one object");
    three_items(&limits, 7U, 9U, 8U);
    expect(CP_PROOF_FAIL, CP_PROOF_HIDDEN, "connection_width", "a neck with another object");
    clean(&saved);
    /* A severity hides a finding of a rule that has no limit. */
    one_pair(&strictest, "items_not_allowed", "", 1U, 2U);
    clean(&limits);
    expect(CP_PROOF_FAIL, CP_PROOF_HIDDEN, "items_not_allowed", "a hidden rule");
    one_pair(&limits, "items_not_allowed", "", 1U, 2U);
    cp_proof_judge(&input, &result);
    check(result.verdict == CP_PROOF_PASS, "a finding of the copied areas");
    /* The copy breaks a rule, and the hidden violation is of its zone. */
    two_pairs(&strictest, "items_not_allowed");
    expect(CP_PROOF_FAIL, CP_PROOF_HIDDEN, "items_not_allowed",
           "a hidden rule and a finding of the copied area");
    check_count(result.findings.count, 1U, "one finding for each zone");
    one_pair(&limits, "assertion_failure", "", 1U, 2U);
    two_pairs(&strictest, "assertion_failure");
    expect(CP_PROOF_FAIL, CP_PROOF_HIDDEN, "assertion_failure", "a hidden assertion");
    /* The same object breaks a rule that Copperline adds. */
    begin(&limits);
    add_rule_canary(&limits);
    add(&limits, ",{\"type\":\"assertion_failure\",\"severity\":\"error\",\"description\":"
        "\"Assertion failure (rule '" CP_DRC_CLASSES_NAME "')\",\"items\":["
        "{\"description\":\"A\",\"pos\":{\"x\":0,\"y\":0},"
        "\"uuid\":\"11111111-0000-4000-8000-000000000001\"}]}");
    finish(&limits, "", true);
    check(read(&limits), "a finding of the class test");
    begin(&strictest);
    add_rule_canary(&strictest);
    add(&strictest, ",{\"type\":\"assertion_failure\",\"severity\":\"error\",\"description\":"
        "\"Assertion failure (rule 'a')\",\"items\":["
        "{\"description\":\"A\",\"pos\":{\"x\":0,\"y\":0},"
        "\"uuid\":\"11111111-0000-4000-8000-000000000001\"}]}");
    finish(&strictest, "", true);
    check(read(&strictest), "a finding of the assertion");
    expect(CP_PROOF_FAIL, CP_PROOF_HIDDEN, "assertion_failure",
           "a hidden assertion and the class test");
    clean(&strictest);
    begin(&limits);
    finish(&limits, "", true);
    check(read(&limits), "stricter report without the canary");
    expect(CP_PROOF_NOT_CHECKED, CP_PROOF_STRICTER_NOT_LOADED, NULL,
           "the stricter rules did not load");
    many(&limits, "clearance", 499U);
    cp_proof_judge(&input, &result);
    check(problem(CP_PROOF_LIST_CUT, "clearance") != NULL, "a cut stricter list");
    one_pair(&saved, "clearance", "", 1U, 2U);
    expect(CP_PROOF_FAIL, CP_PROOF_VIOLATIONS, "clearance",
           "a violation with a cut stricter list");
    check(problem(CP_PROOF_LIST_CUT, "clearance") != NULL, "the cut list is visible");
    check(state("clearance") == CP_PROOF_CHECK_FAILED, "a failed check");
    /* The stricter list can have another part of the same violations. */
    many(&saved, "clearance", 499U);
    one_pair(&limits, "clearance", "", 9000U, 9001U);
    expect(CP_PROOF_NOT_CHECKED, CP_PROOF_LIST_CUT, "clearance",
           "L2: a cut list hides nothing");
}

/* A weaker rule can hide each of these checks. */
static void test_hidden_shorts(void)
{
    static const char *const keys[] = {"tracks_crossing", "shorting_items",
        "pth_inside_courtyard", "npth_inside_courtyard"};
    reset();
    input.reports.needs.limits = true;
    input.reports.limits = &limits.report;
    for (size_t i = 0U; i < sizeof keys / sizeof keys[0]; ++i) {
        one_pair(&limits, keys[i], "", 1U, 2U);
        expect(CP_PROOF_FAIL, CP_PROOF_HIDDEN, keys[i], keys[i]);
    }
}

/* The rule with the strictest limit can have the lower severity. */
static void test_hidden_severity(void)
{
    reset();
    input.reports.needs.limits = true;
    input.reports.needs.strictest = true;
    input.reports.limits = &limits.report;
    input.reports.strictest = &strictest.report;
    one_level(&saved, "hole_to_hole", "warning", "");
    one_level(&limits, "hole_to_hole", "error", "");
    clean(&strictest);
    expect(CP_PROOF_FAIL, CP_PROOF_HIDDEN, "hole_to_hole",
           "an error behind a warning");
    clean(&saved);
    one_level(&limits, "hole_to_hole", "warning", "");
    one_level(&strictest, "hole_to_hole", "error", "");
    expect(CP_PROOF_FAIL, CP_PROOF_HIDDEN, "hole_to_hole",
           "an error behind a hidden warning");
    check_count(result.findings.count, 1U, "one finding for the two objects");
    check(result.findings.items[0].finding->severity == CP_DRC_ERROR,
          "the finding that blocks stays");
    one_level(&strictest, "hole_to_hole", "warning", "");
    cp_proof_judge(&input, &result);
    check(result.verdict == CP_PROOF_PASS, "only warnings");
}

/* Rules */

static size_t count_unordered(void)
{
    size_t count = 0U;
    for (size_t i = 0U; i < (size_t)CP_RULES_TYPES; ++i) {
        count += facts.unordered[i] ? 1U : 0U;
    }
    return count;
}

static void expect_facts(const char *text, bool has_limits, bool weaker, bool ordered, // NOLINT(bugprone-easily-swappable-parameters)
                         size_t suppressing)
{
    set_rules(text);
    if (!rules.understood || facts.limits != has_limits || facts.weaker != weaker
        || (count_unordered() == 0U) != ordered
        || facts.suppressing != suppressing) {
        failures++;
        printf("FAIL facts of %s: understood %d (line %zu) limits %d weaker %d"
               " unordered %zu suppressing %zu\n", text, (int)rules.understood,
               rules.problem_line, (int)facts.limits, (int)facts.weaker,
               count_unordered(), facts.suppressing);
    }
}

static void test_rule_facts(void)
{
    expect_facts("", false, false, true, 0U);
    expect_facts("# only a comment\n", false, false, true, 0U);
    expect_facts(V RULE("a", "(constraint clearance (min 0.2mm))"),
                 true, false, true, 0U);
    expect_facts(V RULE("a", "(constraint clearance (min 0.2mm))")
                 RULE("b", "(constraint clearance (min 0.1mm))"),
                 true, true, true, 0U);
    /* 8 mil is 0.2032 mm, and a string can have the value. */
    expect_facts(V RULE("a", "(constraint clearance (min 0.2mm))")
                 RULE("b", "(constraint clearance (min \"8 mil\"))"),
                 true, false, true, 0U);
    expect_facts(V RULE("a", "(constraint clearance (min 8mil))")
                 RULE("b", "(constraint clearance (min 0.2 mm))"),
                 true, true, true, 0U);
    expect_facts(V RULE("a", "(constraint track_width (max 1mm))")
                 RULE("b", "(constraint track_width (min 2mm))"),
                 true, false, true, 0U);
    expect_facts(V RULE("a", "(constraint track_width (max 1mm))")
                 RULE("b", "(constraint track_width (max 0.05in))"),
                 true, true, true, 0U);
    expect_facts(V RULE("a", "(constraint clearance (min \"1mm + 1mm\"))"),
                 true, false, false, 0U);
    expect_facts(V RULE("a", "(constraint clearance (min \"1mm + 1mm\"))")
                 RULE("b", "(constraint clearance (min 1mm))"),
                 true, false, false, 0U);
    expect_facts(V RULE("a", "(constraint length (max 100ps))")
                 RULE("b", "(constraint length (max 20mm))"),
                 true, false, false, 0U);
    expect_facts(V RULE("a", "(constraint skew (max 1mm) (within_diff_pairs))")
                 RULE("b", "(constraint skew (max 1mm))"),
                 true, false, false, 0U);
    expect_facts(V RULE("a", "(constraint min_resolved_spokes 2)")
                 RULE("b", "(constraint min_resolved_spokes 1)"),
                 true, true, true, 0U);
    expect_facts(V RULE("a", "(severity ignore) (constraint disallow track)")
                 RULE("\"b c\"", "(severity exclusion) (constraint assertion \"1\")")
                 RULE("c", "(severity warning) (layer outer) (condition \"A\")"),
                 false, true, true, 2U);
    expect_facts(V RULE("a", "(constraint hole (min 1mm) (opt 2mm))")
                 RULE("b", "(constraint hole_size (min 0.5mm))"),
                 true, true, true, 0U);
    /* Only for an optional check does the severity decide if it blocks. */
    expect_facts(V RULE("a", "(severity error) (constraint hole_to_hole (min 0.4mm))")
                 RULE("b", "(severity warning) (constraint hole_to_hole (min 0.5mm))"),
                 true, false, false, 0U);
    expect_facts(V RULE("a", "(constraint via_dangling)")
                 RULE("b", "(severity warning) (constraint via_dangling)"),
                 true, false, false, 0U);
    /* KiCad examines each of these rules as a group. */
    expect_facts(V RULE("a", "(constraint length (min 20mm))")
                 RULE("b", "(constraint length (max 60mm))"),
                 true, false, false, 0U);
    expect_facts(V RULE("a", "(constraint skew (max 5mm))")
                 RULE("b", "(constraint skew (max 1mm)) (constraint via_count (max 2))"),
                 true, false, false, 0U);
    expect_facts(V RULE("a", "(constraint length (min 20mm) (max 60mm))"
                 " (constraint skew (max 1mm)) (constraint via_count (max 2))"),
                 true, false, true, 0U);
    expect_facts(V RULE("a", "(severity error) (constraint clearance (min 0.4mm))")
                 RULE("b", "(severity warning) (constraint clearance (min 0.5mm))"),
                 true, false, true, 0U);
}

/* KiCad uses one rule for all tracks of a pair, one path for a creepage, and one
 * or two objects for a connection width. */
static void test_rule_scope(void)
{
    static const struct {
        const char *type;
        const char *selection;
        bool ordered;
    } cases[] = {
        {"diff_pair_gap", "", true}, {"diff_pair_gap", "(layer \"B.Cu\")", false},
        {"diff_pair_gap", "(condition \"A.inDiffPair('USB') && A.NetClass=='X.1'\")", true},
        {"diff_pair_gap", "(condition \"A.NetName == 'D_P'\")", false},
        {"diff_pair_gap", "(condition \"A.intersectsArea('z')\")", false},
        {"diff_pair_gap", "(condition \"A.Type == 'Track'\")", false},
        {"diff_pair_gap", "(condition \"L == 'B.Cu'\")", false},
        {"diff_pair_gap", "(condition \"A .Width > 1mm\")", false},
        {"diff_pair_gap", "(condition \"A.hasNetclass('L')\") (layer outer)", false},
        {"diff_pair_gap", "(condition \"A.NetClass == B.NetClass\")", false},
        {"diff_pair_gap", "(condition \"AB.isCoupledDiffPair()\")", false},
        {"diff_pair_gap", "(condition\n# don't\n\"A.inDiffPair('b.L')\"\n# it's\n)", true},
        {"diff_pair_gap", "(condition\n# don't\n\"A.Width > 1mm\"\n# it's\n)", false},
        {"diff_pair_uncoupled", "(condition \"A.NetClass == 'x' && B.NetClass == 'x'\")", false},
        {"diff_pair_uncoupled", "(condition \"A.hasExactNetclass('L')\")", true},
        {"diff_pair_uncoupled", "(layer inner)", false},
        {"creepage", "", true}, {"creepage", "(layer \"F.Cu\")", true},
        {"creepage", "(condition \"A.NetName == 'L' && B.hasNetclass('HV')\")", true},
        {"creepage", "(condition \"A.enclosedByArea('z')\")", false},
        {"creepage", "(condition \"A.Type == 'Pad'\")", false},
        {"creepage", "(condition \"A\\x2eintersectsArea('z')\")", false},
        {"creepage", "(condition \"A.NetClass != 'x\\'' && A.Width > 1 && A.NetClass != '\\''\")", false},
        {"track_width", "(condition \"A.Width > 1mm && B.Width > 1mm\")", false},
        {"track_width", "(condition \"A.NetName == 'B' && L == 'F.Cu'\")", true},
        {"annular_width", "(condition \"A.Name == '\\\\B'\")", false},
        {"hole_size", "(condition \"L == 'F.Cu'\")", false}, {"hole_size", "(layer outer)", true},
        {"edge_clearance", "(condition \"A.Width > 1mm && L=='F.Cu'\")", false},
        {"edge_clearance", "(condition \"A.Width > B.Width\")", true},
        {"via_count", "(condition \"B.NetClass == 'x'\")", false},
        {"connection_width", "(layer \"F.Cu\")", true},
        {"connection_width", "(condition \"A.NetClass == 'HV'\")", false},
        {"clearance", "(condition \"A.intersectsArea('z')\") (layer outer)", true},
        /* KiCad examines a via and a courtyard on F.Cu only. */
        {"annular_width", "(layer inner)", false}, {"annular_width", "(layer \"B.Cu\")", false},
        {"annular_width", "(layer outer)", true}, {"annular_width", "(layer\n# x\nF.Cu)", true},
        {"annular_width", "(condition \"L == 'In1.Cu'\")", false},
        {"via_diameter", "(layer \"In1.Cu\")", false}, {"via_diameter", "(layer \"F.Cu\")", true},
        {"courtyard_clearance", "(layer \"F.CrtYd\")", false},
        {"courtyard_clearance", "(condition \"L == 'F.CrtYd'\")", false},
        {"courtyard_clearance", "(layer outer)", true},
        {"silk_clearance", "(layer \"F.SilkS\")", false}, {"silk_clearance", "(layer outer)", true},
        {"via_count", "(layer outer)", false}, {"via_count", "", true},
        {"track_width", "(layer inner)", true}, {"length", "(layer inner)", true},
        /* KiCad reads this rule and does not use it. */
        {"solder_mask_sliver", "", false}};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        const bool longest = cp_text_is(cases[i].type, "diff_pair_uncoupled");
        (void)snprintf(scratch, sizeof scratch,
                       V "(rule a %s (constraint %s (%s 1mm)))\n",
                       cases[i].selection, cases[i].type, longest ? "max" : "min");
        reset();
        expect_facts(scratch, true, false, cases[i].ordered, 0U);
        project.edge = 1000000;
        judge_needs();
        check((problem(CP_PROOF_RULE_ORDER, cases[i].type) == NULL) == cases[i].ordered
              && (result.verdict == CP_PROOF_PASS) == cases[i].ordered,
              cases[i].selection);
    }
    check(state("connection_width") == CP_PROOF_CHECK_UNPROVEN, "a rule for clearance");
    set_rules(V "(rule a (layer inner) (constraint diff_pair_gap (min 1mm)))\n");
    judge_needs();
    check(state("diff_pair_gap_out_of_range") == CP_PROOF_CHECK_NOT_CHECKED,
          "the gap of a pair");
    expect_facts(V "(rule a (condition \"A.NetClass == 'x'\")"
                 " (constraint diff_pair_gap (min 1mm)) (constraint creepage (min 1mm)))\n"
                 RULE("b", "(constraint diff_pair_gap (min 2mm))"
                      " (constraint creepage (min 2mm))"), true, false, true, 0U);
}

/* KiCad does not use a maximum clearance or a minimum length without coupling.
 * It compares a time with a delay that is usually 0. */
static void test_unused_ends(void)
{
    static const struct {
        const char *constraint;
        bool ordered;
    } cases[] = {
        {"clearance (max 1mm)", false}, {"clearance (min 1mm) (max 2mm)", false},
        {"clearance (opt 1mm)", false}, {"clearance (opt 2mm) (min 1mm)", true},
        {"creepage (max 1mm)", false}, {"hole_clearance (max 1mm)", false},
        {"edge_clearance (max 1mm)", false}, {"hole_to_hole (max 1mm)", false},
        {"courtyard_clearance (max 1mm)", false}, {"silk_clearance (max 1mm)", false},
        {"connection_width (max 1mm)", false}, {"physical_clearance (max 1mm)", false},
        {"physical_hole_clearance (max 1mm)", false},
        {"diff_pair_uncoupled (min 1mm)", false}, {"diff_pair_uncoupled (max 1mm)", true},
        {"track_width (opt 1mm)", true}, {"track_width (max 1mm)", true},
        {"annular_width (max 1mm)", true}, {"hole_size (min 1mm) (max 2mm)", true},
        {"length (max 1mm)", true}, {"length (max 1ps)", false}, {"length (min 5fs)", false},
        {"length (min 1mm) (max 9ps)", false}, {"skew (max 1mm)", true},
        {"length (max \"5ps + 5ps\")", false}, {"length (max (1PS))", false},
        {"length (max 1ps*2)", false}, {"length (max 66.6666667ps)", false},
        {"length (max 1ps\n# limit\n)", false}, {"length (max \"1\\x70s\")", false},
        {"length (max \"5mm + 5mm\")", false}, {"track_width (min \"1/2 mm\")", false},
        {"track_width (min 0.1234567mm)", false}, {"track_width (min 5000deg)", false},
        {"track_angle (min 90deg)", true}, {"track_width (min \"0.5 mm\")", true},
        {"track_width (min +0.5mm)", false}, {"track_width (min 0.50000000mm)", true}, {"skew (max \"1mm + 1fs\")", false},
        {"skew (max \"1 ps\")", false}, {"skew (max 1ps) (within_diff_pairs)", false}};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        (void)snprintf(scratch, sizeof scratch, V "(rule a (constraint %s))\n",
                       cases[i].constraint);
        reset();
        set_rules(scratch);
        judge_needs();
        check(rules.understood
              && (result.verdict == CP_PROOF_PASS) == cases[i].ordered,
              cases[i].constraint);
    }
    reset();
    set_rules(V "(rule a (severity warning) (layer \"B.Cu\") (constraint via_dangling))\n");
    judge_needs();
    check(problem(CP_PROOF_RULE_ORDER, "via_dangling") != NULL, "a via on another layer");
}

/* KiCad accepts these expressions, but some have another meaning than they have
 * for a reader. */
static void test_expressions(void)
{
    static const struct {
        const char *expression;
        bool plain;
    } cases[] = {
        {"A.x == '1' && A.c == '2' || A.z == '3'", false},
        {"A.x == '1' || A.c == '2' && A.z == '3'", false},
        {"(A.x == '1' && A.c == '2') || A.z == '3'", true},
        {"A.x == '1' && (A.c == '2' || A.z == '3') && !A.e('x')", true},
        {"(A.x == '1' && (A.c == '2') || A.z == '3')", false},
        {"A.x == '1 || 2' && A.c == '('", true}, {"A.x == '1' || A.c == '&&'", true},
        {"A.x == '1')", false}, {"(((((((((((((((((((((((((((((((((A.x", false},
        /* A calculation. "1/2 mm" is 0. */
        {"A.Width >= 1/2 mm", false}, {"A.Width >= 1/2", false}, {"A.Width >= 1.5 - 1mm", false},
        {"A.Width >= 2*0.25mm", false}, {"A.Width + 1mm > 2mm", false},
        {"A.f('x') - 1mm > 0mm", false}, {"A.x == '1/2 * 3 - 4 + 5'", true},
        {"A.Width >= -0.5mm", true}, {"A.Width > ( - 5mm)", true},
        /* A text in quotes is 0 in a comparison of sizes. */
        {"A.Width >= '0.5mm'", false}, {"A.Width > '0.5mm'", false},
        {"'0.5mm' <= A.Width", false}, {"'0.5mm' < A.Width", false},
        {"A.Width<'0.5mm'", false}, {"A.Width >= 0.5mm && A.x == '1'", true},
        {"A.x == '1' && A.Width > 0.5 mm", true}, {"A.f('x') > 1mm", true},
        {"A.Width > A.f('x')", true}, {"A.x == 'A < 1", false},
        /* "!" belongs to the property only. */
        {"!A.Width < 0.5mm", false}, {"! A.x == '1'", false}, {"!A.x != '1'", false},
        {"!(A.Width) < 0.5mm", false}, {"!A.f('x') == 1", false}, {"!A.Locked && A.x == '1'", true},
        {"A.x == '1' && !A.Locked", true}, {"(!A.f('x') && A.Width > 1mm)", true},
        {"A.Width >= ('0.5mm')", false}, {"(('0.5mm')) <= A.Width", false},
        {"(A.Width) >= (0.5mm)", true}, {"A.f('x', 'y') > 1mm", true},
        {"A.Width >= A.f('x')", true}, {"(A.x == '1') && (A.Width > 1mm)", true},
        {"!(A.Width < 0.5mm)", true}, {"! A.f ('x')", true}, {"A.x != '1'", true},
        {"A.x == '\xC3\xA9' && A.\xC3\xA9 > 1mm", true}, {"A.Width # 1mm", false}};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        for (size_t k = 0U; k < 2U; ++k) {
            (void)snprintf(scratch, sizeof scratch, k == 0U
                ? V "(rule a (condition \"%s\") (constraint clearance (min 1mm)))\n"
                : V "(rule a (constraint assertion \"%s\"))\n", cases[i].expression);
            reset();
            set_rules(scratch);
            judge_needs();
            check((problem(CP_PROOF_RULE_ORDER, k == 0U ? "clearance" : "assertion") == NULL)
                  == cases[i].plain
                  && (result.verdict == CP_PROOF_PASS) == cases[i].plain, cases[i].expression);
        }
    }
}

static void test_unused_rules(void)
{
    static const struct {
        const char *rule;
        const char *type;
        const char *key;
    } cases[] = {
        {"(condition \"A.NetClass == B.NetClass\") (constraint disallow via)", "disallow",
         "items_not_allowed"},
        {"(condition \"L == 'F.Cu'\") (constraint disallow via)", "disallow",
         "items_not_allowed"},
        {"(condition \"L == 'B.Cu'\") (constraint assertion \"A.Width > 1mm\")",
         "assertion", "assertion_failure"},
        {"(condition \"B.Type == 'Pad'\") (constraint assertion \"A.Width > 1mm\")",
         "assertion", "assertion_failure"}};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        (void)snprintf(scratch, sizeof scratch, V "(rule a %s)\n", cases[i].rule);
        reset();
        set_rules(scratch);
        judge_needs();
        check(result.verdict == CP_PROOF_NOT_CHECKED && result.problem_count == 1U
              && problem(CP_PROOF_RULE_ORDER, cases[i].type) != NULL
              && state(cases[i].key) == CP_PROOF_CHECK_NOT_CHECKED, cases[i].rule);
    }
}

#define BOARD(body) "(kicad_pcb (version 20260206)\n" body ")\n"

static const char *write_file(const char *text, CpRulesFile file)
{
    CpSink sink;
    set_rules(text);
    cp_sink_buffer(&sink, out, sizeof out - 1U);
    cp_rules_write(text, strlen(text), &rules, file, &project.classes, &rules_work,
                   &sink);
    out[sink.len] = '\0';
    return out;
}

/* True if all words are in the text in this order. */
static bool in_order(const char *text, const char *const *words, size_t count)
{
    const char *at = text;
    for (size_t i = 0U; i < count; ++i) {
        at = strstr(at, words[i]);
        if (at == NULL) {
            printf("missing: %s\n", words[i]);
            return false;
        }
        at += strlen(words[i]);
    }
    return true;
}

/* KiCad replaces a text variable before it reads the rules. */
static void test_variables(void)
{
    static const char *const texts[] = {
        V "(rule a\n(condition \"${SEL}\") (constraint track_width (min 1mm)))\n",
        V "(rule a (constraint track_width\n(min ${W})))\n",
        V "# a comment\n# ${SEL}\n", V "(rule a\n (constraint assertion \"@{1}\"))\n"};
    static const size_t lines[] = {3U, 3U, 3U, 3U};
    for (size_t i = 0U; i < sizeof texts / sizeof texts[0]; ++i) {
        reset();
        set_rules(texts[i]);
        judge_needs();
        const CpProofProblem *found = problem(CP_PROOF_RULES_NOT_UNDERSTOOD, NULL);
        check(!rules.understood && result.verdict == CP_PROOF_NOT_CHECKED
              && found != NULL && found->count == lines[i]
              && state("track_width") == CP_PROOF_CHECK_NOT_CHECKED, texts[i]);
    }
    set_rules(V "(rule \"$ { @\" (constraint track_width (min 1mm)))\n");
    check(rules.understood, "no variable");
}

static void read_classes(const char *classes)
{
    const int len = snprintf(scratch, sizeof scratch, "{\"net_settings\":"
        "{\"classes\":[{\"name\":\"Default\",\"clearance\":9,\"diff_pair_gap\":9,"
        "\"microvia_diameter\":9,\"priority\":2147483647},%s]}}", classes);
    check(len > 0 && cp_proof_project_read(scratch, (size_t)len, &work.pull,
                                           &project, &error), classes);
}

/* A finding of a rule that Copperline adds for the net classes. */
static void add_own_finding(Sample *s, const char *rule)
{
    begin(s);
    add_rule_canary(s);
    add(s, ",{\"type\":\"assertion_failure\",\"severity\":\"error\",\"description\":"
        "\"Assertion failure (rule '%s')\",\"items\":["
        "{\"description\":\"Track\",\"pos\":{\"x\":0,\"y\":0},"
        "\"uuid\":\"11111111-0000-4000-8000-000000000001\"}]}", rule);
    finish(s, "", true);
    check(read(s), rule);
}

/* KiCad does not stop at an error in an assertion, so a copy of it is a condition
 * too. */
static void test_assertion(void)
{
    static const char *const words[] = {"(rule a", "# end",
        "(condition \"A.Width > 1\")\n\t(constraint assertion \"A.Type == A.Type\")",
        "(condition \"A.Drill < 2mm\")", "(rule \"" CP_DRC_CANARY_NAME "\""};
    static const char text[] = V "(rule a (constraint assertion\n# one\n\"A.Width > 1\"\n)"
        " (constraint assertion \"A.Drill < 2mm\"))\n# end\n";
    static const struct {
        const char *assertion;
        const char *type;
    } cases[] = {{"\"L == 'F.Cu'\"", "assertion"}, {"\"A.Width == B.Width\"", "assertion"},
                 {"\"A.Name == '\\B'\"", "assertion"}, {"\"A.Width > 1mm\"", NULL}};
    static const char *const unknown[] = {"", "A.Width", "\"1 == 1\" \"1 == 1\"", "(min 1mm)"};
    check(in_order(write_file(text, CP_RULES_AS_SAVED), words, 5U), "the copies of assertions");
    check(strstr(write_file(text, CP_RULES_STRICTEST), "A.Type == A.Type") == NULL,
          "one file is sufficient");
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        (void)snprintf(scratch, sizeof scratch, V "(rule a (constraint assertion %s))\n",
                       cases[i].assertion);
        reset();
        set_rules(scratch);
        judge_needs();
        check((problem(CP_PROOF_RULE_ORDER, "assertion") != NULL) == (cases[i].type != NULL),
              cases[i].assertion);
    }
    for (size_t i = 0U; i < sizeof unknown / sizeof unknown[0]; ++i) {
        (void)snprintf(scratch, sizeof scratch, V "(rule a (constraint assertion %s))\n",
                       unknown[i]);
        set_rules(scratch);
        check(!rules.understood, unknown[i]);
    }
}

static void test_class_order(void)
{
    static const struct {
        const char *classes;
        CpRulesClassUse use;
    } cases[] = {
        {"{\"name\":\"A\",\"clearance\":0.2,\"priority\":0}", CP_RULES_CLASSES_SAFE},
        {"{\"name\":\"A\",\"clearance\":1.0,\"priority\":0},"
         "{\"name\":\"B\",\"clearance\":0.2,\"priority\":1}", CP_RULES_CLASSES_SAFE},
        {"{\"name\":\"A\",\"clearance\":1.0,\"priority\":10},"
         "{\"name\":\"B\",\"clearance\":0.2,\"priority\":9}", CP_RULES_CLASSES_TEST},
        /* The name decides between equal priorities. */
        {"{\"name\":\"A\",\"clearance\":0.2,\"priority\":1},"
         "{\"name\":\"B\",\"clearance\":0.3,\"priority\":1}", CP_RULES_CLASSES_TEST},
        {"{\"name\":\"A\",\"clearance\":0.3,\"priority\":1},"
         "{\"name\":\"B\",\"clearance\":0.2,\"priority\":1}", CP_RULES_CLASSES_SAFE},
        {"{\"name\":\"A\",\"clearance\":0.3},"
         "{\"name\":\"B\",\"clearance\":0.2,\"priority\":1}", CP_RULES_CLASSES_TEST},
        {"{\"name\":\"A\",\"clearance\":0.3,\"priority\":-1},"
         "{\"name\":\"B\",\"clearance\":0.2,\"priority\":\"x\"}", CP_RULES_CLASSES_TEST},
        /* A class without a value takes that of the other one. */
        {"{\"name\":\"A\",\"clearance\":null,\"priority\":0},"
         "{\"name\":\"B\",\"clearance\":0.2,\"priority\":1}", CP_RULES_CLASSES_SAFE},
        {"{\"name\":\"A\",\"microvia_diameter\":0.1,\"priority\":0},"
         "{\"name\":\"B\",\"microvia_diameter\":0.3,\"priority\":1}", CP_RULES_CLASSES_TEST},
        /* A net has one tuning profile. */
        {"{\"name\":\"A\",\"tuning_profile\":\"Z50\",\"priority\":0},"
         "{\"name\":\"B\",\"tuning_profile\":\"Z90\",\"priority\":1}", CP_RULES_CLASSES_TEST},
        {"{\"name\":\"A\",\"tuning_profile\":\"Z50\",\"priority\":0},"
         "{\"name\":\"B\",\"tuning_profile\":\"Z50\",\"priority\":1}", CP_RULES_CLASSES_SAFE},
        {"{\"name\":\"A\",\"tuning_profile\":\"\",\"priority\":0},"
         "{\"name\":\"B\",\"tuning_profile\":\"Z90\",\"priority\":1}", CP_RULES_CLASSES_SAFE},
        /* An exponent is part of the number. */
        {"{\"name\":\"A\",\"clearance\":2e-1,\"priority\":0},"
         "{\"name\":\"B\",\"clearance\":1E0,\"priority\":1}", CP_RULES_CLASSES_TEST},
        {"{\"name\":\"A\",\"clearance\":0.02e+1,\"priority\":0},"
         "{\"name\":\"B\",\"clearance\":200e-3,\"priority\":1}", CP_RULES_CLASSES_SAFE},
        {"{\"name\":\"A's\",\"clearance\":0.1,\"priority\":0},"
         "{\"name\":\"B\",\"clearance\":0.2,\"priority\":1}", CP_RULES_CLASSES_UNKNOWN},
        {"{\"clearance\":0.1,\"priority\":0},"
         "{\"name\":\"B\",\"clearance\":0.2,\"priority\":1}", CP_RULES_CLASSES_UNKNOWN}};
    static const char *const defaults[] = {"0", "2147483646", "\"x\"", "1.5", "1e0", "-1"};
    static const char *const words[] = {
        "(rule \"" CP_DRC_CLASSES_NAME "\"",
        "(condition \"A.hasNetclass('B') && A.hasNetclass('A')\")",
        "(constraint assertion \"!A.hasNetclass('A')\")",
        "(rule \"" CP_DRC_CANARY_NAME "\""};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        reset();
        read_classes(cases[i].classes);
        judge_needs();
        check(cp_rules_classes_use(&project.classes) == cases[i].use, cases[i].classes);
        check((input.reports.limits != NULL) == (cases[i].use == CP_RULES_CLASSES_TEST)
              && (result.verdict == CP_PROOF_PASS)
                     == (cases[i].use != CP_RULES_CLASSES_UNKNOWN), "the test rules");
        if (cases[i].use == CP_RULES_CLASSES_UNKNOWN) {
            check(problem(CP_PROOF_CLASS_PRIORITY, "clearance") != NULL
                  && state("clearance") == CP_PROOF_CHECK_NOT_CHECKED
                  && state("shorting_items") == CP_PROOF_CHECK_NOT_CHECKED
                  && state("track_width") == CP_PROOF_CHECK_NOT_CHECKED
                  && state("diff_pair_gap_out_of_range") == CP_PROOF_CHECK_NOT_CHECKED,
                  "classes without a test");
        }
        if (cases[i].use != CP_RULES_CLASSES_TEST) {
            check(strstr(write_file("", CP_RULES_BOARD_LIMITS), CP_DRC_CLASSES_NAME)
                  == NULL, "no rule for the classes");
        }
    }
    /* A pattern can give a net the class Default and another one. */
    for (size_t i = 0U; i < sizeof defaults / sizeof defaults[0]; ++i) {
        static char text[256];
        (void)snprintf(text, sizeof text, "{\"name\":\"Default\",\"clearance\":0.2,"
            "\"diff_pair_gap\":9,\"priority\":%s},{\"name\":\"HV\",\"clearance\":1.0,"
            "\"priority\":2147483646}", defaults[i]);
        reset();
        read_classes(text);
        check(cp_rules_classes_use(&project.classes) == CP_RULES_CLASSES_TEST, text);
    }
    reset();
    read_classes(cases[2].classes);
    check(in_order(write_file("", CP_RULES_BOARD_LIMITS), words, 4U), "class rules");
    check(strstr(write_file("", CP_RULES_AS_SAVED), CP_DRC_CLASSES_NAME) == NULL
          && strstr(write_file("", CP_RULES_STRICTEST), CP_DRC_CLASSES_NAME) == NULL,
          "the class rules are in one file only");
    judge_needs();
    add_own_finding(&limits, CP_DRC_CLASSES_NAME);
    cp_proof_judge(&input, &result);
    check(result.verdict == CP_PROOF_NOT_CHECKED && result.problem_count == 1U
          && problem(CP_PROOF_CLASS_PRIORITY, "clearance") != NULL
          && result.findings.count == 0U
          && state("clearance") == CP_PROOF_CHECK_NOT_CHECKED
          && state("tracks_crossing") == CP_PROOF_CHECK_NOT_CHECKED
          && state("track_width") == CP_PROOF_CHECK_NOT_CHECKED
          && state("diff_pair_gap_out_of_range") == CP_PROOF_CHECK_NOT_CHECKED
          && state("track_dangling") == CP_PROOF_CHECK_PASSED, "a net with two classes");
    static char many_classes[TEXT_CAP / 2U];
    size_t len = 0U;
    for (unsigned i = 0U; i <= (unsigned)CP_RULES_MAX_CLASSES; ++i) {
        len += (size_t)snprintf(many_classes + len, sizeof many_classes - len,
                                "%s{\"name\":\"C%u\"}", i == 0U ? "" : ",", i);
    }
    reset();
    read_classes(many_classes);
    check(cp_rules_classes_use(&project.classes) == CP_RULES_CLASSES_UNKNOWN,
          "too many classes");
    (void)snprintf(many_classes, sizeof many_classes, "{\"name\":\"%0*d\"}",
                   (int)CP_RULES_CLASS_NAME, 1);
    read_classes(many_classes);
    check(cp_rules_classes_use(&project.classes) == CP_RULES_CLASSES_UNKNOWN,
          "a long name");
}

/* KiCad takes V+ and V- as a pair, and the gap replaces a larger clearance. */
static void test_pair_clearance(void)
{
    static const struct {
        const char *classes;
        bool test;
    } cases[] = {
        {"{\"name\":\"HV\",\"priority\":0,\"clearance\":9.1}", true},
        {"{\"name\":\"HV\",\"priority\":0,\"clearance\":9.0}", false},
        {"{\"name\":\"HV\",\"diff_pair_gap\":10}", false},
        /* The other net of the pair can have the class Default. */
        {"{\"name\":\"HV\",\"diff_pair_gap\":1}", true},
        /* A copy of the value of the class Default is not a decision. */
        {"{\"name\":\"HV\",\"priority\":0,\"clearance\":9.1,\"diff_pair_gap\":9}", true},
        {"{\"name\":\"HV\",\"priority\":0,\"clearance\":9.1,\"diff_pair_gap\":9.2}", true},
        {"{\"name\":\"HV\",\"priority\":0,\"clearance\":8,\"diff_pair_gap\":9.2}", false},
        {"{\"name\":\"HV\",\"clearance\":2,\"priority\":0},"
         "{\"name\":\"X\",\"diff_pair_gap\":1,\"priority\":1}", true},
        {"{\"name\":\"Default\",\"clearance\":0.2}", true},
        /* KiCad has this gap in each new project, so it is not a decision. */
        {"{\"name\":\"Default\",\"clearance\":0.5,\"diff_pair_gap\":0.25}", true},
        {"{\"name\":\"Default\",\"clearance\":9,\"diff_pair_gap\":9}", false},
        /* The gap of the class Default also hides the clearance that a class
         * takes from it. */
        {"{\"name\":\"Default\",\"clearance\":0.5,\"diff_pair_gap\":0.25},"
         "{\"name\":\"X\"}", true},
        /* The class Default comes before the other class. */
        {"{\"name\":\"Default\",\"clearance\":0.2,\"diff_pair_gap\":0.25,\"priority\":0},"
         "{\"name\":\"X\",\"clearance\":0.3,\"diff_pair_gap\":0.3,\"priority\":1}", true}};
    static const char *const standard_words[] = {
        "(condition \"A.inDiffPair('*') && A.hasNetclass('Default') && !A.hasNetclass('X')\")",
        "(constraint assertion \"!A.hasNetclass('Default')\")",
        "(condition \"A.inDiffPair('*') && A.hasNetclass('X') && A.hasNetclass('X')\")"};
    static const char *const words[] = {
        "(rule \"" CP_DRC_PAIRS_NAME "\"",
        "(condition \"A.inDiffPair('*') && A.hasNetclass('HV') && A.hasNetclass('HV')\")",
        "(constraint assertion \"!A.hasNetclass('HV')\")",
        "(rule \"" CP_DRC_CANARY_NAME "\""};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        reset();
        read_classes(cases[i].classes);
        check((cp_rules_classes_use(&project.classes) == CP_RULES_CLASSES_TEST)
              == cases[i].test, cases[i].classes);
    }
    reset();
    read_classes(cases[11].classes);
    check(in_order(write_file("", CP_RULES_BOARD_LIMITS), standard_words, 3U),
          "the rules for the class Default");
    /* The rule for the class Default has the name of each class. */
    reset();
    read_classes("{\"name\":\"Default\",\"clearance\":0.5,\"diff_pair_gap\":0.25},"
                 "{\"name\":\"X's\",\"clearance\":0.1}");
    check(cp_rules_classes_use(&project.classes) == CP_RULES_CLASSES_UNKNOWN,
          "the class Default and a name that is not plain");
    reset();
    read_classes(cases[0].classes);
    const char *file = write_file("", CP_RULES_BOARD_LIMITS);
    check(in_order(file, words, 4U) && strstr(file, CP_DRC_CLASSES_NAME) == NULL,
          "the rule for pairs");
    judge_needs();
    check(result.verdict == CP_PROOF_PASS, "no pair");
    add_own_finding(&limits, CP_DRC_PAIRS_NAME);
    cp_proof_judge(&input, &result);
    check(result.verdict == CP_PROOF_NOT_CHECKED && result.problem_count == 1U
          && problem(CP_PROOF_PAIR_CLEARANCE, "clearance") != NULL
          && result.findings.count == 0U
          && state("clearance") == CP_PROOF_CHECK_NOT_CHECKED
          && state("shorting_items") == CP_PROOF_CHECK_NOT_CHECKED
          && state("via_diameter") != CP_PROOF_CHECK_NOT_CHECKED, "a pair");
    /* The project without the class Default. KiCad has the gap 0.25 mm. */
    static const char *const standards[] = {"0.26", "0.25"};
    for (size_t i = 0U; i < 2U; ++i) {
        const int len = snprintf(scratch, sizeof scratch, "{\"net_settings\":"
            "{\"classes\":[{\"name\":\"A\",\"clearance\":%s}]}}", standards[i]);
        check(len > 0 && cp_proof_project_read(scratch, (size_t)len, &work.pull,
                                               &project, &error)
              && (cp_rules_classes_use(&project.classes) == CP_RULES_CLASSES_TEST)
                     == (i == 0U), standards[i]);
    }
}

/* The two nets of a pair can have different classes. The gap of one class must
 * not hide the clearance of the other one. */
static void test_mixed_pair(void)
{
    static const char *const words[] = {
        "!A.hasNetclass('LV') && B.hasNetclass('LV')\")\n\t(constraint clearance (min 0.500000mm))",
        "!A.hasNetclass('HV') && B.hasNetclass('HV')\")\n\t(constraint clearance (min 1.000000mm))",
        "\"AB.isCoupledDiffPair() && A.hasNetclass('HV') && !B.hasNetclass('HV')"
        " && B.hasNetclass('Default') && !B.hasNetclass('LV')\")\n\t(constraint clearance (min 9.000000mm))",
        "\"AB.isCoupledDiffPair() && A.hasNetclass('NC') && !B.hasNetclass('NC')"
        " && B.hasNetclass('Default') && !B.hasNetclass('HV') && !B.hasNetclass('LV')\")"
        "\n\t(constraint clearance (min 9.000000mm))",
        "(rule \"" CP_DRC_CANARY_NAME "\""};
    static const struct {
        const char *minimum;
        const char *clearance;
        const char *text;
    } cases[] = {{"0.1", "0.4", "(min 0.400000mm)"}, {"0.6", "0.4", "(min 0.600000mm)"},
                 {"0", "12.34567891", "(min 12.345679mm)"}, {"0", "900", "(min 500.000000mm)"},
                 {"0", "1e30", "(min 500.000000mm)"}};
    reset();
    read_classes("{\"name\":\"HV\",\"clearance\":1,\"diff_pair_gap\":1},"
                 "{\"name\":\"LV\",\"clearance\":0.5,\"diff_pair_gap\":0.3},"
                 "{\"name\":\"NC\"}");
    check(in_order(write_file("", CP_RULES_BOARD_LIMITS), words, 5U), "mixed classes");
    check(strstr(write_file("", CP_RULES_STRICTEST), "isCoupledDiffPair") == NULL,
          "only for the limits of the board");
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        const int len = snprintf(scratch, sizeof scratch, "{\"board\":{\"design_settings\":"
            "{\"rules\":{\"min_clearance\":%s}}},\"net_settings\":{\"classes\":["
            "{\"name\":\"A\",\"clearance\":%s,\"diff_pair_gap\":0.3}]}}",
            cases[i].minimum, cases[i].clearance);
        check(len > 0 && cp_proof_project_read(scratch, (size_t)len, &work.pull,
                                               &project, &error)
              && strstr(write_file("", CP_RULES_BOARD_LIMITS), cases[i].text) != NULL,
              cases[i].text);
    }
    /* A rule needs the name of each class. */
    read_classes("{\"name\":\"H'V\",\"clearance\":1,\"diff_pair_gap\":0.3}");
    check(cp_rules_classes_use(&project.classes) == CP_RULES_CLASSES_UNKNOWN, "a quote");
    read_classes("{\"name\":\"HV\",\"diff_pair_gap\":0.3},{\"name\":\"H'V\"}");
    check(cp_rules_classes_use(&project.classes) == CP_RULES_CLASSES_UNKNOWN,
          "a quote in another class");
    read_classes("{\"name\":\"HV\",\"diff_pair_gap\":9},{\"name\":\"H'V\"}");
    check(cp_rules_classes_use(&project.classes) == CP_RULES_CLASSES_SAFE,
          "no gap below a clearance");
}

/* KiCad does not do a check with a clearance below 0. */
static void test_negative_clearance(void)
{
    static const struct {
        const char *member;
        const char *value;
        const char *subject;
        const char *key;
        bool off;
    } cases[] = {
        {"min_copper_edge_clearance", "-0.01", "copper_edge_clearance",
         "copper_edge_clearance", true},
        {"min_copper_edge_clearance", "-1e-2", "copper_edge_clearance",
         "copper_edge_clearance", true},
        {"min_copper_edge_clearance", "-0.0e5", "copper_edge_clearance",
         "copper_edge_clearance", false},
        {"min_copper_edge_clearance", "0.01", "copper_edge_clearance",
         "copper_edge_clearance", false},
        {"min_copper_edge_clearance", "null", "copper_edge_clearance",
         "copper_edge_clearance", false},
        {"min_silk_clearance", "-0.1", "silk_clearance", "silk_overlap", true},
        {"min_silk_clearance", "0.0", "silk_clearance", "silk_overlap", false},
        {"min_silk_clearance", "[-1]", "silk_clearance", "silk_overlap", false}};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        reset();
        const int len = snprintf(scratch, sizeof scratch, "{\"board\":{\"design_settings\":"
            "{\"rules\":{\"min_clearance\":0.1,\"%s\":%s}}}}", cases[i].member, cases[i].value);
        check(len > 0 && cp_proof_project_read(scratch, (size_t)len, &work.pull,
                                               &project, &error), cases[i].value);
        judge_needs();
        check((problem(CP_PROOF_NEGATIVE_CLEARANCE, cases[i].subject) != NULL) == cases[i].off
              && (state(cases[i].key) == CP_PROOF_CHECK_NOT_CHECKED) == cases[i].off
              && (result.verdict == CP_PROOF_PASS) != cases[i].off, cases[i].value);
    }
}

/* The microvia diameter of a class replaces a larger minimum of the board. */
/* KiCad looks for the board edge only in the largest edge clearance. */
static void test_silk_range(void)
{
    static const struct {
        const char *rules;
        const char *edge;
        bool passed;
    } cases[] = {
        {"(constraint silk_clearance (min 0.5mm))", "", true},
        {"(constraint silk_clearance (min 0.51mm))", "", false},
        {"(constraint silk_clearance (min 0.2mm))",
         ",\"min_copper_edge_clearance\":0.1", false},
        {"(constraint silk_clearance (min 0.1mm))",
         ",\"min_copper_edge_clearance\":0.1", true},
        {"(constraint silk_clearance (min 0.1mm))",
         ",\"min_copper_edge_clearance\":0.0", false},
        {"(constraint silk_clearance (min 0.2mm))",
         ",\"min_copper_edge_clearance\":null", true},
        {"(constraint silk_clearance (min 2mm)) (constraint edge_clearance (min 2mm))", "", true},
        {"(constraint silk_clearance (min 2mm)) (constraint edge_clearance (min 1mm))", "", false},
        {"(constraint silk_clearance (min 1mm+1mm)) (constraint edge_clearance (min 9mm))", "",
         false},
        {"(constraint edge_clearance (min 0.1mm))", "", true},
        /* The limit of the board. A rule for the silkscreen hides it. */
        {"", ",\"min_silk_clearance\":0.5", true}, {"", ",\"min_silk_clearance\":0.51", false},
        {"", ",\"min_silk_clearance\":0.2,\"min_copper_edge_clearance\":0.01", false},
        {"", ",\"min_silk_clearance\":0.2,\"min_copper_edge_clearance\":0.2", true},
        {"(constraint edge_clearance (min 3mm))", ",\"min_silk_clearance\":2", true},
        {"(constraint edge_clearance (min 1mm))", ",\"min_silk_clearance\":2", false},
        {"(constraint silk_clearance (min 0.1mm)) (constraint edge_clearance (min 3mm))",
         ",\"min_silk_clearance\":2", false},
        {"(constraint silk_clearance (min -0.1mm)) (constraint edge_clearance (min 3mm))",
         ",\"min_silk_clearance\":2", false}};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        reset();
        const int len = snprintf(scratch, sizeof scratch, "{\"board\":{\"design_settings\":"
            "{\"rules\":{\"min_clearance\":0.1%s}}}}", cases[i].edge);
        check(len > 0 && cp_proof_project_read(scratch, (size_t)len, &work.pull,
                                               &project, &error), cases[i].rules);
        (void)snprintf(scratch, sizeof scratch, V "(rule a %s)\n",
                       cases[i].rules[0] == '\0' ? "(constraint disallow via)" : cases[i].rules);
        set_rules(scratch);
        judge_needs();
        check((problem(CP_PROOF_RULE_ORDER, "silk_clearance") == NULL) == cases[i].passed
              && (state("silk_edge_clearance") == CP_PROOF_CHECK_NOT_CHECKED)
                 != cases[i].passed, cases[i].rules);
    }
}

/* KiCad does not look for copper at the full distance from an opening of the
 * solder mask. */
static void test_mask_range(void)
{
    static const struct {
        const char *board;
        const char *clearance;
        const char *rule;
        bool passed;
    } cases[] = {
        {"(setup (pad_to_mask_clearance 0.1))", "0.1", "", true},
        {"(setup (pad_to_mask_clearance 0.1))", "0.11", "", false},
        {"(setup (pad_to_mask_clearance 0.1) (solder_mask_min_width 0.1))", "0.2", "", true},
        {"(setup (solder_mask_min_width 0.1) (pad_to_mask_clearance 0.1))", "0.21", "", false},
        {"(setup (pad_to_mask_clearance 0))", "0.3", "", true},
        {"(setup (pad_to_mask_clearance -0.1))", "0.3", "", true},
        {"(setup (pad_to_mask_clearance 0.2)) (footprint \"f\" (solder_mask_margin 0.05))",
         "0.1", "", false},
        {"(footprint \"f\" (pad \"1\" smd rect (solder_mask_margin 0.05)))", "0.1", "", false},
        {"(footprint \"f\" (fp_poly (solder_mask_margin 0.05)))", "0.05", "", true},
        {"(gr_poly (solder_mask_margin 0.05))", "0.1", "", false},
        {"(gr_poly (solder_mask_margin 0.05))", "null", "", true},
        {"(gr_poly (solder_mask_margin))", "0.1", "", true},
        {"", "0.1", "(rule a (constraint solder_mask_expansion (opt 0.1mm)))", false},
        {"", "0", "(rule a (constraint solder_mask_expansion (opt 0.1mm)))", true}};
    char text[256];
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        reset();
        (void)snprintf(text, sizeof text, BOARD("%s"), cases[i].board);
        check(cp_proof_scan(text, strlen(text), &copy, &error), cases[i].board);
        const int len = snprintf(scratch, sizeof scratch, "{\"board\":{\"design_settings\":"
            "{\"rules\":{\"min_clearance\":0.1,\"solder_mask_to_copper_clearance\":%s}}}}",
            cases[i].clearance);
        check(len > 0 && cp_proof_project_read(scratch, (size_t)len, &work.pull,
                                               &project, &error), cases[i].clearance);
        (void)snprintf(scratch, sizeof scratch, V "%s", cases[i].rule);
        set_rules(scratch);
        copy.no_courtyard = 0U;
        judge_needs();
        check((problem(CP_PROOF_NOT_EXAMINED, "solder_mask_bridge") == NULL) == cases[i].passed
              && (state("solder_mask_bridge") == CP_PROOF_CHECK_PASSED) == cases[i].passed
              && (result.verdict == CP_PROOF_PASS) == cases[i].passed, cases[i].board);
    }
}

/* Objects that KiCad does not examine in a check. */
static void test_not_examined(void)
{
    static const char pads[] = BOARD("(footprint \"f\""
        " (pad \"1\" thru_hole circle (drill 1) (padstack (mode front_inner_back)"
        " (layer \"B.Cu\" (shape circle) (size 1.1 1.1))))"
        " (pad \"2\" thru_hole oval (drill oval 1 2)) (pad \"3\" np_thru_hole oval"
        " (drill oval 1 2) (padstack (mode custom))) (pad \"4\" thru_hole circle (drill 1))"
        " (pad \"5\" smd rect (padstack (mode custom)) (drill (offset 1 0)))"
        " (fp_line (layer \"F.CrtYd\"))) (footprint \"" CP_DRC_CANARY_NAME "\" (at 0 0))"
        " (footprint \"g\" (fp_line (layer \"F.Fab\")) (fp_text user \"a\" (layer \"F.CrtYd\"))"
        " (property \"b\" \"c\" (layer \"F.CrtYd\")) (fp_text_box \"d\" (layer \"F.CrtYd\"))"
        " (fp_text_box \"a\" (layer \"B.Cu\")))"
        " (footprint \"h\" (fp_poly (layer \"B.CrtYd\"))) (gr_line (layer \"F.CrtYd\"))"
        " (gr_text_box \"F.Cu\" (layer \"F.SilkS\")) (gr_text_box \"a\" (layer \"F.Cu\" knockout))"
        " (zone (keepout (pads allowed) (footprints not_allowed)))"
        " (zone (keepout (footprints allowed)))");
    static const char *const courtyards[] = {"courtyards_overlap", "pth_inside_courtyard",
                                             "npth_inside_courtyard"};
    CpProofCopyFacts found = {0};
    check(cp_proof_scan(pads, sizeof pads - 1U, &found, &error), "scan");
    check_count(found.pad_stacks, 1U, "plated pads with a pad stack");
    check_count(found.slots, 2U, "slots");
    check_count(found.text_boxes, 2U, "text boxes on copper");
    check_count(found.no_courtyard, 1U, "footprints without a courtyard");
    check_count(found.part_areas, 1U, "rule areas for footprints");
    reset();
    copy.pad_stacks = 3U;
    judge_needs();
    check(result.verdict == CP_PROOF_NOT_CHECKED
          && state("annular_width") == CP_PROOF_CHECK_NOT_CHECKED
          && problem(CP_PROOF_NOT_EXAMINED, "annular_width") != NULL
          && problem(CP_PROOF_NOT_EXAMINED, "annular_width")->count == 3U, "a pad stack");
    reset();
    copy.text_boxes = 1U;
    judge_needs();
    check(result.verdict == CP_PROOF_NOT_CHECKED
          && state("clearance") == CP_PROOF_CHECK_NOT_CHECKED
          && problem(CP_PROOF_NOT_EXAMINED, "clearance") != NULL, "a text box");
    reset();
    input.objects.holes = 2U;
    input.objects.zones = 1U;
    judge_needs();
    check(state("hole_to_hole") == CP_PROOF_CHECK_PASSED
          && state("items_not_allowed") == CP_PROOF_CHECK_PASSED, "usual objects");
    copy.slots = 1U;
    copy.no_courtyard = 1U;
    judge_needs();
    check(result.verdict == CP_PROOF_PASS
          && state("hole_to_hole") == CP_PROOF_CHECK_UNPROVEN
          && state("items_not_allowed") == CP_PROOF_CHECK_PASSED, "a slot");
    for (size_t i = 0U; i < 3U; ++i) {
        check(state(courtyards[i]) == CP_PROOF_CHECK_UNPROVEN, courtyards[i]);
    }
    copy.part_areas = 1U;
    judge_needs();
    check(state("items_not_allowed") == CP_PROOF_CHECK_UNPROVEN, "an area for footprints");
    copy.part_areas = 0U;
    set_rules(V "(rule a (constraint disallow footprint))\n");
    judge_needs();
    check(state("items_not_allowed") == CP_PROOF_CHECK_UNPROVEN, "a rule for footprints");
    /* A finding does not hide that KiCad left out an object. */
    one_level(&saved, "hole_to_hole", "warning", "");
    judge_needs();
    check(state("hole_to_hole") == CP_PROOF_CHECK_WARNED
          && extent("hole_to_hole") == CP_PROOF_EXTENT_LEFT_OUT, "a finding and a slot");
    copy.slots = 0U;
    judge_needs();
    check(state("hole_to_hole") == CP_PROOF_CHECK_WARNED
          && extent("hole_to_hole") == CP_PROOF_EXTENT_ALL, "a finding without a slot");
}

/* A missing library is a gap for each severity, and only the severity "error"
 * changes the verdict. */
static void test_library_extent(void)
{
    static const char *const levels[] = {"", "\"lib_footprint_mismatch\":\"warning\"",
                                         "\"lib_footprint_mismatch\":\"error\""};
    for (size_t i = 0U; i < 3U; ++i) {
        reset();
        const int len = snprintf(scratch, sizeof scratch, "{\"board\":{\"design_settings\":"
            "{\"rules\":{\"min_clearance\":0.1},\"rule_severities\":{%s}}}}", levels[i]);
        check(len > 0 && cp_proof_project_read(scratch, (size_t)len, &work.pull,
                                               &input.project, &error), levels[i]);
        cp_proof_judge(&input, &result);
        check(extent("lib_footprint_mismatch") == CP_PROOF_EXTENT_SILENT, "a library");
        one_level(&saved, "lib_footprint_issues", "warning", "");
        cp_proof_judge(&input, &result);
        check(extent("lib_footprint_mismatch") == CP_PROOF_EXTENT_LIBRARY
              && state("lib_footprint_mismatch") == CP_PROOF_CHECK_UNPROVEN
              && extent("lib_footprint_issues") == CP_PROOF_EXTENT_ALL, "no library");
        check((result.verdict == CP_PROOF_PASS) == (i < 2U)
              && (problem(CP_PROOF_LIBRARY_MISSING, NULL) != NULL) == (i == 2U),
              "the severity of a missing library");
        ignored_list = "{\"key\":\"lib_footprint_issues\",\"description\":\"\"}";
        clean(&saved);
        cp_proof_judge(&input, &result);
        check(extent("lib_footprint_issues") == CP_PROOF_EXTENT_IGNORED
              && extent("lib_footprint_mismatch") == CP_PROOF_EXTENT_LIBRARY,
              "KiCad does not look for the library");
    }
    reset();
    static const char text[] = "{\"board\":{\"design_settings\":{\"rule_severities\":"
        "{\"clearance\":\"error\",\"silk_overlap\":\"ignore\",\"unknown\":\"ignore\"}}}}";
    check(cp_proof_project_read(text, sizeof text - 1U, &work.pull, &project, &error),
          "severities");
    for (size_t i = 0U; i < (size_t)CP_DRC_MAX_CHECKS; ++i) {
        check(project.ignored[i] == (i == cp_drc_check_find("silk_overlap")),
              "a check that the project ignores");
    }
}

/* KiCad takes the width of a ring without its sign, so a hole that is not in the
 * copper of its pad seems to have a ring. */
static void test_open_holes(void)
{
    static const struct {
        const char *object;
        bool open;
    } cases[] = {
        {"(footprint \"f\" (pad \"1\" thru_hole circle (size 1.6 1.6) (drill oval 1 2.4)))", true},
        {"(footprint \"f\" (pad \"1\" thru_hole circle (size 1.6 1.6) (drill oval 2.4 1)))", true},
        {"(footprint \"f\" (pad \"1\" thru_hole circle (size 1.6 1.6) (drill oval 1 1.6)))", false},
        {"(footprint \"f\" (pad \"1\" thru_hole circle (size 1 1) (drill 2.4)))", true},
        {"(footprint \"f\" (pad \"1\" thru_hole circle (drill 2.4) (size 1 1)))", true},
        {"(footprint \"f\" (pad \"1\" thru_hole rect (size 3 2) (drill 1 (offset 0.5 0.5))))", false},
        {"(footprint \"f\" (pad \"1\" thru_hole rect (size 3 2) (drill 1 (offset 0 -0.6))))", true},
        {"(footprint \"f\" (pad \"\" np_thru_hole circle (size 1 1) (drill 2.4)))", false},
        {"(footprint \"f\" (pad \"1\" smd rect (size 1 1) (drill (offset 2 0))))", false},
        {"(footprint \"f\" (pad \"\" np_thru_hole circle (size 1 1) (drill 2.4))"
         " (pad \"1\" thru_hole circle (size 2 2) (drill 1)))", false},
        {"(via (at 1 1) (size 0.6) (drill 1.4))", true},
        {"(via (at 1 1) (size 0.6) (drill 0.6))", false},
        {"(via (at 1 1) (size 1.8) (drill 1.2) (padstack (mode front_inner_back)"
         " (layer \"Inner\" (size 0.6)) (layer \"B.Cu\" (size 1.8))))", true},
        {"(via (at 1 1) (size 1.8) (drill 1.2) (padstack (mode front_inner_back)"
         " (layer \"Inner\" (size 1.8)) (layer \"B.Cu\" (size 0.6))))", true},
        {"(via (at 1 1) (size 0.6) (drill 1.2) (padstack (mode custom)"
         " (layer \"B.Cu\" (size 1.8))))", true},
        {"(via (at 1 1) (size 1.8) (drill 1.2) (padstack (mode front_inner_back)"
         " (layer \"Inner\" (size 1.4)) (layer \"B.Cu\" (size 1.8))))", false},
        {"(via (at 1 1) (size 0.6) (drill 0.3)) (gr_text \"a\" (size 9 9))", false}};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        CpProofCopyFacts found = {0};
        const int len = snprintf(scratch, sizeof scratch, "(kicad_pcb %s)", cases[i].object);
        check(len > 0 && cp_proof_scan(scratch, (size_t)len, &found, &error), "scan");
        check(found.open_holes == (cases[i].open ? 1U : 0U), cases[i].object);
    }
    reset();
    copy.open_holes = 2U;
    judge_needs();
    check(result.verdict == CP_PROOF_NOT_CHECKED
          && state("annular_width") == CP_PROOF_CHECK_NOT_CHECKED
          && problem(CP_PROOF_NOT_EXAMINED, "annular_width") != NULL
          && problem(CP_PROOF_NOT_EXAMINED, "annular_width")->count == 2U, "an open hole");
}

/* Vias and holes that KiCad leaves out of a check, or measures at another
 * place. The numbers are those of the facts in the order below. */
static void test_left_out(void)
{
#define PAD(type, rest) "(footprint \"f\" (pad \"1\" thru_hole " type " (size 2 2) (drill 1) " rest "))"
#define PLAIN(layers) "(footprint \"f\" (pad \"\" np_thru_hole circle (size 1 1) (drill 1) (layers " layers ")))"
#define VIA(type, layers) "(via " type " (size 0.6) (drill 0.3) (layers " layers "))"
    static const struct {
        const char *objects;
        size_t open;
        size_t rings;
        size_t loose;
        size_t partial;
        bool apart;
    } cases[] = {
        {PAD("trapezoid", "(layers \"*.Cu\")"), 1U, 0U, 0U, 0U, false},
        {PAD("roundrect", "(chamfer_ratio 0.5) (chamfer top_left)"), 1U, 0U, 0U, 0U, false},
        {PAD("roundrect", "(roundrect_rratio 0.25)"), 0U, 0U, 0U, 0U, false},
        {PAD("circle", "(remove_unused_layers yes) (keep_end_layers no)"), 0U, 1U, 0U, 0U, false},
        {PAD("circle", "(remove_unused_layers yes) (keep_end_layers yes)"), 0U, 0U, 0U, 0U, false},
        {PAD("circle", "(remove_unused_layers no)"), 0U, 0U, 0U, 0U, false},
        {PAD("circle", "(remove_unused_layers yes)") PAD("circle", ""), 0U, 1U, 0U, 0U, false},
        {PAD("circle", "(remove_unused_layers yes) (keep_end_layers yes)")
         PAD("circle", "(remove_unused_layers yes)"), 0U, 1U, 0U, 0U, false},
        {PAD("roundrect", "(chamfer top_left)") PAD("circle", ""), 1U, 0U, 0U, 0U, false},
        {VIA("blind", "\"In2.Cu\" \"B.Cu\"") PAD("circle", ""), 0U, 1U, 0U, 1U, false},
        {PLAIN("\"*.Mask\""), 0U, 0U, 1U, 0U, false},
        {PLAIN("\"*.Cu\" \"*.Mask\""), 0U, 0U, 0U, 0U, false},
        {VIA("", "\"F.Cu\" \"B.Cu\""), 0U, 0U, 0U, 0U, false},
        {VIA("blind", "\"F.Cu\" \"In1.Cu\""), 0U, 0U, 0U, 1U, false},
        {VIA("blind", "\"In2.Cu\" \"B.Cu\""), 0U, 1U, 0U, 1U, false},
        {VIA("micro", "\"F.Cu\" \"In1.Cu\"") VIA("buried", "\"In1.Cu\" \"In10.Cu\""),
         0U, 1U, 0U, 2U, false},
        {VIA("micro", "\"F.Cu\" \"In1.Cu\"") VIA("buried", "\"In2.Cu\" \"In10.Cu\""),
         0U, 1U, 0U, 2U, true},
        {VIA("buried", "\"In10.Cu\" \"B.Cu\"") VIA("", "\"F.Cu\" \"B.Cu\"")
         VIA("buried", "\"In2.Cu\" \"In9.Cu\""), 0U, 2U, 0U, 2U, true}};
#undef PAD
#undef PLAIN
#undef VIA
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        CpProofCopyFacts found = {0};
        const int len = snprintf(scratch, sizeof scratch, "(kicad_pcb %s)", cases[i].objects);
        check(len > 0 && cp_proof_scan(scratch, (size_t)len, &found, &error), "scan");
        check(found.open_holes == cases[i].open && found.hidden_rings == cases[i].rings
              && found.loose_holes == cases[i].loose && found.partial_vias == cases[i].partial
              && found.apart_vias == cases[i].apart, cases[i].objects);
    }
}

/* The rule areas of the board and of a footprint. */
static void test_areas(void)
{
    static const char text[] = "(kicad_pcb (zone (keepout (tracks not_allowed)"
        " (vias not_allowed) (pads allowed) (footprints allowed)))"
        " (footprint \"f\" (zone (keepout (vias allowed) (pads not_allowed)))"
        " (zone (keepout (vias allowed) (pads not_allowed)))))";
    CpProofCopyFacts found = {0};
    check(cp_proof_scan(text, sizeof text - 1U, &found, &error), "scan");
    check_count(found.via_areas, 1U, "areas for vias");
    check_count(found.pad_areas, 2U, "areas for pads");
    check_count(found.part_areas, 0U, "areas for footprints");
}

static bool is_gap(const char *key)
{
    return (bool)(result.verdict == CP_PROOF_NOT_CHECKED
                  && state(key) == CP_PROOF_CHECK_NOT_CHECKED
                  && problem(CP_PROOF_NOT_EXAMINED, key) != NULL);
}

static void test_left_out_result(void)
{
    reset();
    copy.hidden_rings = 1U;
    copy.loose_holes = 1U;
    judge_needs();
    check(is_gap("copper_edge_clearance") && is_gap("hole_clearance")
          && problem(CP_PROOF_NOT_EXAMINED, "items_not_allowed") == NULL, "rings and holes");
    copy.pad_areas = 1U;
    judge_needs();
    check(is_gap("items_not_allowed"), "an area for pads");
    reset();
    copy.partial_vias = 2U;
    judge_needs();
    check(result.verdict == CP_PROOF_PASS, "blind vias");
    copy.via_areas = 1U;
    judge_needs();
    check(is_gap("items_not_allowed")
          && problem(CP_PROOF_NOT_EXAMINED, "items_not_allowed")->count == 2U,
          "an area for vias");
    reset();
    copy.loose_holes = 1U;
    set_rules("(version 1)\n(rule \"a\" (constraint disallow hole))");
    judge_needs();
    check(is_gap("items_not_allowed"), "a rule for holes");
    reset();
    copy.apart_vias = true;
    set_rules("(version 1)\n(rule \"a\" (constraint track_angle (min 45)))");
    judge_needs();
    check(state("hole_to_hole") == CP_PROOF_CHECK_UNPROVEN
          && state("holes_co_located") == CP_PROOF_CHECK_UNPROVEN
          && state("track_angle") == CP_PROOF_CHECK_UNPROVEN, "vias apart and an angle");
}

/* A zone can be on a layer without copper. It has no copy. */
static void test_other_layers(void)
{
    static const char text[] = "(kicad_pcb (zone (net \"\") (uuid \"1\")"
        " (filled_polygon (layer \"F.SilkS\") (pts (xy 1 1)))"
        " (filled_polygon (layer \"B.Cu\") (pts (xy 2 2)))))";
    CpProofCopyFacts found = {0};
    CpSink sink;
    check(cp_proof_scan(text, sizeof text - 1U, &found, &error), "scan");
    check_count(found.fills, 1U, "filled areas on copper");
    (void)memset(scratch, 0, sizeof scratch);
    cp_sink_buffer(&sink, scratch, sizeof scratch - 1U);
    check(cp_proof_copy_limits(text, sizeof text - 1U, &sink, &error), "copy");
    check(strstr(scratch, "(gr_poly (pts (xy 2 2))") != NULL
          && strstr(scratch, "(gr_poly (pts (xy 1 1))") == NULL, "one copy on copper");
}

/* KiCad uses the thermal values to fill a zone and does not check the result. */
static void test_fill_values(void)
{
    static const struct {
        const char *constraint;
        CpProofCheckState state;
    } cases[] = {{"thermal_relief_gap (min 1mm)", CP_PROOF_CHECK_UNPROVEN},
                 {"thermal_spoke_width (min 1mm)", CP_PROOF_CHECK_UNPROVEN},
                 {"min_resolved_spokes 2", CP_PROOF_CHECK_PASSED},
                 {"zone_connection solid", CP_PROOF_CHECK_PASSED}};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        reset();
        input.objects.fills = 1U;
        const int len = snprintf(scratch, sizeof scratch, V "(rule a (constraint %s))\n",
                                 cases[i].constraint);
        check(len > 0 && (size_t)len < sizeof scratch, "rules");
        set_rules(scratch);
        judge_needs();
        check(result.verdict == CP_PROOF_PASS
              && state("starved_thermal") == cases[i].state, cases[i].constraint);
        input.objects.fills = 0U;
        judge_needs();
        check(state("starved_thermal") == CP_PROOF_CHECK_NO_OBJECTS, "no filled area");
    }
}

static void test_microvia(void)
{
    static const struct {
        const char *minimum;
        const char *value;
        bool small;
    } cases[] = {{"0.3", "0.1", true}, {"0.3", "0.3", false},
                 {"0.3", "null},{\"name\":\"Default\"", true},
                 {"null", "null},{\"name\":\"Default\",\"microvia_diameter\":null", true},
                 {"0.3", "0.29999999999999999", false}, {"0.3", "0.299999", true},
                 {"0.3", "null", false}, {"0.31", "null", true}, {"null", "0.1", true},
                 {"null", "0.2", false}, {"999999999999999999999", "0.2", true}, {"1e-9", "0.2", false},
                 {"2e-1", "1e-1", true}, {"2E-1", "0.02e1", false}, {"2.0e+2", "0.2", true},
                 {"1e999", "0.2", true}, {"-1", "0.2", false}, {"0.2", "-0.3", true},
                 {"0.2", "1e-99999999999", true}, {"0.0", "0.2", false}};
    static const char board[] = BOARD("(via micro (at 0 0)) (via (at 1 1)) (via blind"
        " (at 1 1)) (footprint \"via\" (pad \"1\" micro) (via micro))");
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        reset();
        const int len = snprintf(scratch, sizeof scratch, "{\"board\":{\"design_settings\":"
            "{\"rules\":{\"min_microvia_diameter\":%s}}},\"net_settings\":{\"classes\":["
            "{\"name\":\"A\",\"clearance\":0.2,\"microvia_diameter\":%s}]}}",
            cases[i].minimum, cases[i].value);
        check(len > 0 && cp_proof_project_read(scratch, (size_t)len, &work.pull,
                                               &project, &error)
              && project.small_microvia == cases[i].small, cases[i].value);
        judge_needs();
        check(problem(CP_PROOF_MICROVIA_SIZE, NULL) == NULL
              && state("via_diameter") != CP_PROOF_CHECK_NOT_CHECKED,
              "a board without a microvia");
        copy.microvias = 1U;
        judge_needs();
        check((problem(CP_PROOF_MICROVIA_SIZE, "via_diameter") != NULL) == cases[i].small
              && (state("via_diameter") == CP_PROOF_CHECK_NOT_CHECKED) == cases[i].small,
              "a microvia");
    }
    check(cp_proof_scan(board, sizeof board - 1U, &copy, &error), "scan vias");
    check_count(copy.microvias, 1U, "microvias");
}

static void test_zone_rules(void)
{
    static const char *const zones[] = {"A.Type == 'ZONE'", "A.Name == 'x'",
        "A.Priority > 1", "A.Type != 'Graphic' && B.Type != 'Graphic'",
        "A.Type == 'T*'", "A.Type == 'Track", "A.Type == B.Type", "A.Type",
        "A.Fill_Mode == 'x'", "A.NetName == 'x' && B.Locked", "A.NetNames == 'x'",
        "A.Type != 'Track'", "A .Name == 'x'", "A. NetName == 'x'",
        "A.NetName == 'x\\''", "A.NetName == '\\x41'", "!A.intersectsArea('z.one')",
        "A.enclosedByArea('x') && B.enclosedByArea('x')"};
    static const char *const others[] = {"A.NetName == 'x'", "A.Type == 'Pad'",
        "a.type=='track' || B.hasNetclass('A.B')", "L == 'F.Cu' && 0.5 > .2",
        "A.NetClass != B.NetClass && !A.inDiffPair('z.one')"};
    static const char *const types[] = {"clearance", "physical_clearance"};
    const size_t zone_count = sizeof zones / sizeof zones[0];
    const size_t count = zone_count + sizeof others / sizeof others[0];
    for (size_t i = 0U; i < 2U * count; ++i) {
        const size_t at = i % count;
        const bool zone = at < zone_count;
        const char *condition = zone ? zones[at] : others[at - zone_count];
        (void)snprintf(scratch, sizeof scratch, V "(rule a (condition \"%s\")"
            " (constraint %s (min 1mm)))\n(rule z (constraint %s (min 0.1mm)))\n",
            condition, types[i / count], types[i / count]);
        reset();
        set_rules(scratch);
        check(rules.understood && facts.weaker, condition);
        copy.fills = 2U;
        judge_needs();
        check((problem(CP_PROOF_ZONE_RULES, "a.kicad_dru") != NULL) == zone, condition);
        check(state("shorting_items") == (zone ? CP_PROOF_CHECK_NOT_CHECKED
                                               : CP_PROOF_CHECK_PASSED), condition);
        check(result.verdict == (zone ? CP_PROOF_NOT_CHECKED : CP_PROOF_PASS), condition);
        copy.fills = 1U;
        judge_needs();
        check(problem(CP_PROOF_ZONE_RULES, NULL) == NULL, "one filled area");
    }
}

/* A condition with another result on the board of the stricter checks. It counts
 * only if something can hide the limit of its rule. */
static void test_moved_rules(void)
{
    static const struct {
        const char *type;
        const char *condition;
        const char *later;
        size_t overrides;
        size_t fills;
        bool moved;
    } cases[] = {
        {"clearance", "A.Clearance_Override > 0mm", "", 1U, 0U, true},
        {"clearance", "A.Clearance_Override > 0mm", "", 0U, 1U, false},
        {"hole_clearance", "B.clearance_override > 0mm", "", 1U, 0U, true},
        {"edge_clearance", "A.Clearance_Override > 0mm", "", 1U, 0U, false},
        {"edge_clearance", "A.Clearance_Override > 0mm", "edge_clearance", 1U, 0U, true},
        {"edge_clearance", "A.Clearance_Override > 0mm", "track_width", 1U, 0U, false},
        {"edge_clearance", "A.NetName == 'IN'", "edge_clearance", 1U, 1U, false},
        {"hole_clearance", "A.memberOfGroup('G')", "hole_clearance", 0U, 1U, true},
        {"hole_clearance", "A.memberOf('G')", "hole_clearance", 0U, 1U, true},
        {"hole_clearance", "A.memberOf('G')", "hole_clearance", 0U, 0U, false},
        {"hole_clearance", "A.memberOf('G')", "", 0U, 1U, false},
        {"hole_clearance", "A.memberOf('G')", "", 1U, 1U, true},
        {"hole_clearance", "A.memberOfFootprint('J1')", "hole_clearance", 0U, 1U, false},
        {"track_width", "A.fromTo('a', 'b')", "track_width", 0U, 1U, true},
        {"track_width", "A.intersectsArea('66666666-0000-4000-8000-00000000000A')",
         "track_width", 0U, 1U, true},
        {"track_width", "A.intersectsArea('66666666-0000-4000-8000-00000000000')",
         "track_width", 0U, 1U, false}};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        int len = snprintf(scratch, sizeof scratch, V "(rule a (condition \"%s\")"
            " (constraint %s (min 1mm)))\n", cases[i].condition, cases[i].type);
        if (cases[i].later[0] != '\0') {
            /* The same limit first, so that each type has a weaker one. */
            len = snprintf(scratch, sizeof scratch, V "(rule a (condition \"%s\")"
                " (constraint %s (min 1mm)))\n(rule b (constraint %s (min 2mm)))\n"
                "(rule c (constraint %s (min 0.5mm)))\n", cases[i].condition,
                cases[i].type, cases[i].later, cases[i].later);
        }
        check(len > 0 && (size_t)len < sizeof scratch, "rules");
        reset();
        set_rules(scratch);
        copy.overrides = cases[i].overrides;
        copy.fills = cases[i].fills;
        judge_needs();
        check(rules.understood
              && (problem(CP_PROOF_RULE_ORDER, cases[i].type) != NULL) == cases[i].moved,
              cases[i].condition);
        check((result.verdict == CP_PROOF_NOT_CHECKED) == cases[i].moved, cases[i].type);
    }
    reset();
    set_rules(V "(rule a (severity ignore) (condition \"A.memberOf('G')\")"
              " (constraint disallow via))\n");
    copy.fills = 1U;
    judge_needs();
    check(problem(CP_PROOF_RULE_ORDER, "disallow") != NULL
          && state("items_not_allowed") == CP_PROOF_CHECK_NOT_CHECKED, "a hidden group rule");
    set_rules(V "(rule a (severity ignore) (constraint assertion"
              " \"A.Clearance_Override > 0mm\"))\n");
    copy.overrides = 1U;
    judge_needs();
    check(problem(CP_PROOF_RULE_ORDER, "assertion") != NULL, "a hidden assertion");
    /* KiCad does not keep the distance between two zones of one net. */
    set_rules(V "(rule a (condition \"A.Type == 'Zone'\")"
              " (constraint physical_clearance (min 1mm)))\n");
    copy.overrides = 0U;
    copy.fills = 2U;
    judge_needs();
    check(problem(CP_PROOF_ZONE_RULES, NULL) != NULL, "physical_clearance without a weaker rule");
    set_rules(V "(rule a (condition \"A.Type == 'Zone'\")"
              " (constraint clearance (min 1mm)))\n(rule b (constraint track_width (min 1mm)))"
              "\n(rule c (constraint track_width (min 0.5mm)))\n");
    judge_needs();
    check(problem(CP_PROOF_ZONE_RULES, NULL) == NULL && result.verdict == CP_PROOF_PASS,
          "a weaker rule of another type");
}

static void test_rule_forms(void)
{
    static const char *const unknown[] = {
        RULE("a", ""), V V, V "(net a)", V "rule", V ")", V "(rule)", V "(rule a",
        V RULE("a", "(constraint clearence (min 1mm))"),
        V RULE("a", "(constraint clearance (mim 1mm))"),
        V RULE("a", "(constraint clearance (min))"),
        V RULE("a", "(constraint clearance (min 1mm) (min 2mm))"),
        V RULE("a", "(constraint clearance 1mm)"),
        V RULE("a", "(constraint min_resolved_spokes (min 2))"),
        V RULE("a", "(severity none)"), V RULE("a", "(severity error) (severity error)"),
        V RULE("a", "(condition)"), V RULE("a", "(layer outer) (layer inner)"),
        V RULE("a", "b"), V RULE("a", "(future 1)"), V "(rule a \"open\n)",
        "(version one)"};
    for (size_t i = 0U; i < sizeof unknown / sizeof unknown[0]; ++i) {
        set_rules(unknown[i]);
        check(!rules.understood, unknown[i]);
        check(rules.problem_line >= 1U, "problem line");
    }
    set_rules(V "\n(rule a\n(constraint clearence))");
    check_count(rules.problem_line, 4U, "the line of an unknown form");
    size_t len = strlen(strcpy(scratch, V));
    for (size_t i = 0U; i <= (size_t)CP_RULES_MAX_RULES; ++i) {
        len += strlen(strcpy(scratch + len, "(rule a)\n"));
    }
    check(!cp_rules_read(scratch, len, &rules, &error)
          && cp_text_is(error.reason, "limit_exceeded"), "too many rules");
    check(!cp_rules_read(scratch, (size_t)CP_RULES_MAX_BYTES + 1U, &rules, &error),
          "a large rules file");
}

static void test_rule_files(void)
{
    static const char text[] = V
        RULE("a", "(condition \"A\") (severity ignore) (constraint clearance (min 3mm) (max 9mm))")
        RULE("b", "(constraint clearance (min 1mm) (max 5mm)) (constraint disallow via)")
        RULE("c", "(constraint via_dangling) (constraint skew (max 1mm) (within_diff_pairs))")
        "# end";
    static const char *const as_saved[] = {
        "(version 1)", "(rule a", "# end\n", ("(rule \"" CP_DRC_CANARY_NAME "\"")};
    static const char *const board_limits[] = {
        "(version 1)", "(rule b", "disallow via", CP_DRC_CANARY_NAME};
    static const char *const strict[] = {
        "disallow via", "via_dangling", "(constraint skew (max 1mm) (within_diff_pairs))",
        "(rule b", "(min 1mm", "(rule a", "\"A\"",
        "(min 3mm", "(max 9mm", "(max 5mm", CP_DRC_CANARY_NAME};
    const char *got = write_file(text, CP_RULES_AS_SAVED);
    check(in_order(got, as_saved, 4U), "the saved rules file");
    check(strncmp(got, text, strlen(text)) == 0, "the user rules do not change");
    got = write_file(text, CP_RULES_BOARD_LIMITS);
    check(in_order(got, board_limits, 4U), "the file with the board limits");
    check(strstr(got, "clearance") == NULL && strstr(got, "via_dangling") == NULL
          && strstr(got, "skew") == NULL, "no custom limits");
    got = write_file(text, CP_RULES_STRICTEST);
    check(in_order(got, strict, sizeof strict / sizeof strict[0]),
          "the strictest limit is last");
    check(strstr(got, "ignore") == NULL, "no severity hides a violation");
    check(strstr(strstr(got, "constraint skew") + 1, "constraint skew") == NULL,
          "a group limit stays in one piece");
    /* KiCad can read its own form again. */
    (void)strcpy(scratch, got);
    set_rules(scratch);
    check(rules.understood && !facts.weaker, "the strictest file has no weaker rule");
    got = write_file("# nothing\n", CP_RULES_AS_SAVED);
    check(strncmp(got, V, strlen(V)) == 0, "a file without rules gets a version");
}

static void test_rule_damage(void)
{
    static const char text[] = V
        RULE("\"a\"", "(condition \"A.b == 'c'\") (layer \"F.Cu\") (severity error)"
             " (constraint clearance (min 3mm) (opt 4mm) (max 9mm))")
        RULE("b", "(constraint min_resolved_spokes 2) (constraint disallow via track)");
    const size_t len = sizeof text - 1U;
    unsigned random = 7U;
    for (size_t i = 0U; i < (size_t)MUTATIONS; ++i) {
        CpSink sink;
        (void)memcpy(scratch, text, len);
        random = random * 1103515245U + 12345U;
        scratch[(random >> 8U) % len] = (char)(random >> 24U);
        const size_t cut = i % 2U == 0U ? len : (random >> 4U) % len;
        if (cp_rules_read(scratch, cut, &rules, &error)) {
            cp_rules_facts(&rules, &facts);
            cp_sink_buffer(&sink, out, sizeof out);
            cp_rules_write(scratch, cut, &rules, CP_RULES_STRICTEST, NULL, &rules_work,
                           &sink);
        }
    }
    check(true, "damaged rules");
}

/* Board copies */

#define ZONE \
    "(zone (net \"A\") (layer \"F.Cu\") (uuid \"22222222-0000-4000-8000-000000000001\")" \
    " (connect_pads (clearance 0.5)) (polygon (pts (xy 0 0)))" \
    " (filled_polygon (layer \"F.Cu\") (pts (xy 1 1) (xy 2 2)))" \
    " (filled_polygon (layer \"B.Cu\") (island) (pts (xy 3 3))))\n"

static const char *copy_board(const char *text, bool canary)
{
    CpSink sink;
    cp_sink_buffer(&sink, out, sizeof out - 1U);
    const bool good = canary
        ? cp_proof_copy_canary(text, strlen(text), &sink, &error)
        : cp_proof_copy_limits(text, strlen(text), &sink, &error);
    out[good ? sink.len : 0U] = '\0';
    return out;
}

static void test_copies(void)
{
    static const char text[] = BOARD(
        "(footprint \"f\" (clearance 0.1) (pad \"1\" (clearance 0.2) (size 1 1))"
        " (zone (filled_polygon (pts (xy 9 9)))))\n" ZONE
        "(zone (net \"B\") (attr (teardrop (type padvia))) (filled_polygon"
        " (layer \"F.Cu\") (pts (xy 5 5))))\n");
    static const char *const canary[] = {"(xy 5 5)", ("(footprint \"" CP_DRC_CANARY_NAME),
        CP_DRC_CANARY_UUID, "fca7a1a", "fca7a1b", ")\n)\n"};
    static const char *const fills[] = {
        "(footprint \"f\"  (pad \"1\"  (size 1 1))", "(gr_poly (pts (xy 1 1) (xy 2 2))",
        "(layer \"F.Cu\") (net \"A\") (uuid \"22222222-0000-4000-8000-000000000001\"))",
        "(gr_poly (pts (xy 3 3))", "(layer \"B.Cu\")", "(gr_poly (pts (xy 5 5))",
        ("(uuid \"" CP_DRC_COPY_UUID), ")\n"};
    check(cp_proof_scan(text, strlen(text), &copy, &error), "scan");
    check_count(copy.overrides, 2U, "local clearances");
    check_count(copy.fills, 3U, "filled areas");
    check_count(copy.other_fills, 1U, "filled areas of a footprint");
    check_count(copy.plain_holes + copy.plated_holes, 0U, "a pad without a type");
    CpProofCopyFacts holes = {0};
    static const char hole[] = BOARD("(footprint \"f\" (pad \"\" np_thru_hole circle"
        " (at 0 0)) (pad \"np_thru_hole\" thru_hole circle) (pad))");
    check(cp_proof_scan(hole, sizeof hole - 1U, &holes, &error), "scan holes");
    check_count(holes.plain_holes, 1U, "holes without copper");
    check_count(holes.plated_holes, 1U, "holes with copper");
    static const char pads[] = BOARD("(footprint \"f\" (pad \"1\" smd rect"
        " (layers \"F.Paste\")) (pad \"2\" smd rect (layers \"F.Mask\" \"B.Cu\"))"
        " (pad \"3\" smd rect (layers \"F.Mask\")) (pad \"\" np_thru_hole circle"
        " (layers \"*.Cu\")) (pad \"4\" thru_hole circle (layers \"F&B.Cu\")))"
        " (via (layers \"F.Cu\" \"B.Cu\"))");
    check(cp_proof_scan(pads, sizeof pads - 1U, &holes, &error), "scan pads");
    check_count(holes.copper_pads, 2U, "pads with copper");
    check(in_order(copy_board(text, true), canary, 6U), "the test footprint");
    const char *start = strstr(out, "\n\t(footprint \"" CP_DRC_CANARY_NAME);
    check(start != NULL && strncmp(out, text, (size_t)(start - out)) == 0,
          "the canary copy does not change the board");
    check(in_order(copy_board(text, false), fills, 8U), "the copied areas");
    check(strstr(out, "(connect_pads (clearance 0.5))") != NULL, "a zone clearance");
    check(strstr(copy_board(text, false), "(clearance 0.1)") == NULL,
          "no local clearance");
    static const char *const bad[] = {"", "(kicad_pcb", BOARD("") ")", "(module)",
        BOARD(ZONE) "(", "(kicad_pcb \"open", "x"};
    for (size_t i = 0U; i < sizeof bad / sizeof bad[0]; ++i) {
        check(copy_board(bad[i], true)[0] == '\0', "a wrong board");
        check(copy_board(bad[i], false)[0] == '\0', "a wrong board");
        check(!cp_proof_scan(bad[i], strlen(bad[i]), &copy, &error), "a wrong board");
    }
    check(copy_board(BOARD("(zone (filled_polygon (pts (xy 1 1))))"), false)[0] == '\0'
          && cp_text_is(error.reason, "zone_form"), "a filled area without a layer");
    check(cp_proof_names_free(text, strlen(text), &error), "free names");
    (void)strcpy(scratch, "(property \"COPPERLINE_canary\")");
    check(!cp_proof_names_free(scratch, strlen(scratch), &error)
          && cp_text_is(error.reason, "canary_name_used"), "a used name");
    (void)strcpy(scratch, "5C0BBE41-14e5-4a7e-9c1d-5a5e0fca7a00");
    check(!cp_proof_names_free(scratch, strlen(scratch), &error), "a used UUID");
}

static void test_objects(void)
{
    static const char text[] = "(kicad_pcb (version 20260206) (generator \"pcbnew\")"
        " (generator_version \"10.0\")"
        " (segment (start 1 2) (end 3 4) (width 0.2) (layer \"F.Cu\"))"
        " (arc (start 1 2) (mid 2 3) (end 3 4) (width 0.2) (layer \"F.Cu\"))"
        " (via (at 1 2) (size 0.6) (drill 0.3) (layers \"F.Cu\" \"B.Cu\"))"
        " (footprint \"a:b\" (layer \"F.Cu\") (at 0 0) (pad \"1\" smd rect (at 0 0)"
        " (size 1 1) (layers \"F.Cu\"))"
        " (pad \"\" np_thru_hole circle (at 0 0) (size 1 1) (drill 1) (layers \"*.Cu\"))"
        " (pad \"2\" thru_hole circle (at 0 0) (size 2 2) (drill 1) (layers \"*.Cu\")))"
        " (gr_line (start 1 2) (end 3 4) (layer \"Edge.Cuts\"))"
        " (zone (layer \"F.Cu\") (polygon (pts (xy 0 0) (xy 1 0) (xy 1 1)))))\n";
    static CpBoardInfo info;
    check(cp_board_read(text, sizeof text - 1U, NULL, &info, &error), "small board");
    check(cp_proof_scan(text, sizeof text - 1U, &copy, &error), "scan the board");
    const CpProofObjects objects = cp_proof_objects(&info, &copy);
    check(objects.holes == 3U && objects.plated == 2U && objects.copper_pads == 2U
          && objects.fills == 0U, "the holes of a board");
    check_count(copy.copper_pads, 2U, "the copper pads of a board");
    check(objects.tracks == 2U && objects.vias == 1U && objects.pads == 3U
          && objects.zones == 1U && objects.footprints == 1U && objects.others == 1U,
          "the objects of a board");
    cp_board_info_init(&info);
    check_count(cp_proof_objects(&info, &copy).tracks, 0U, "no format");
}

static void test_needs(void)
{
    static const char weak[] = V RULE("a", "(constraint clearance (min 2mm))")
        RULE("b", "(constraint clearance (min 1mm))");
    CpProofNeeds needs;
    reset();
    needs = cp_proof_needs(&rules, &facts, &copy, &project);
    check(!needs.limits && !needs.strictest, "no rules");
    copy.fills = 2U;
    needs = cp_proof_needs(&rules, &facts, &copy, &project);
    check(needs.limits && !needs.strictest, "two filled areas");
    set_rules(V RULE("a", "(constraint clearance (min 2mm))"));
    needs = cp_proof_needs(&rules, &facts, &copy, &project);
    check(needs.limits && needs.strictest, "two filled areas and a rule");
    copy.fills = 0U;
    needs = cp_proof_needs(&rules, &facts, &copy, &project);
    check(needs.limits && !needs.strictest, "one rule");
    copy.overrides = 1U;
    needs = cp_proof_needs(&rules, &facts, &copy, &project);
    check(needs.limits && needs.strictest, "one rule and a local clearance");
    copy.overrides = 0U;
    set_rules(weak);
    needs = cp_proof_needs(&rules, &facts, &copy, &project);
    check(needs.limits && needs.strictest
          && !needs.open[cp_drc_check_find("clearance")], "a weaker rule");
    set_rules(V "(future)");
    needs = cp_proof_needs(&rules, &facts, &copy, &project);
    check(!needs.limits && !needs.strictest
          && needs.open[cp_drc_check_find("clearance")]
          && !needs.open[cp_drc_check_find("unconnected_items")], "unknown rules");
}

/* Each limit that has no order must open at least one check. */
static void test_open_types(void)
{
    reset();
    for (size_t i = 0U; i < (size_t)CP_RULES_TYPES; ++i) {
        const char *name = cp_rules_type_name(i);
        const bool spokes = cp_text_is(name, "min_resolved_spokes");
        size_t open = 0U;
        (void)snprintf(scratch, sizeof scratch, V "(rule a (constraint %s %s))\n",
                       name, spokes ? "2" : "(min 1mm)");
        set_rules(scratch);
        if (rules.constraint_count == 0U || rules.constraints[0].kind == CP_RULE_OTHER) {
            (void)snprintf(scratch, sizeof scratch, V "(rule a (constraint %s (min 1)))\n",
                           name);
            set_rules(scratch);
        }
        if (rules.constraint_count == 0U || rules.constraints[0].kind == CP_RULE_OTHER) {
            continue;
        }
        facts.unordered[i] = true;
        const CpProofNeeds needs = cp_proof_needs(&rules, &facts, &copy, &project);
        for (size_t at = 0U; at < cp_drc_check_count(); ++at) {
            open += needs.open[at] ? 1U : 0U;
        }
        check(open > 0U, name);
        facts.unordered[i] = false;
    }
}

/* A project that permits the clearance 0 for two objects. */
static void test_project(void)
{
    static const struct {
        const char *minimum;
        const char *clearance;
        bool zero;
    } cases[] = {
        {"\"min_clearance\":0.0", "0.0", true}, {"\"x\":1", "0", true},
        {"\"min_clearance\":0.1", "0.0", false}, {"\"min_clearance\":0", "0.2", false},
        {"\"min_clearance\":0", "null", false}, {"\"min_clearance\":0", "0.000001", false},
        {"\"min_clearance\":0", "0.0000001", true}, {"\"min_clearance\":0", "1e-9", true},
        {"\"min_clearance\":-1.0", "-0.2", true},
        {"\"min_clearance\":0.1,\"min_clearance\":0", "0", true},
        {"\"min_clearance\":0", "0.2,\"diff_pair_gap\":0.0", true},
        {"\"min_clearance\":0.1", "0.2,\"diff_pair_gap\":0.0", false},
        {"\"min_clearance\":0", "0.2,\"diff_pair_gap\":0.1", false},
        /* The class Default must have the two values. */
        {"\"min_clearance\":0", "1},{\"name\":\"Default\"", true},
        {"\"min_clearance\":0", "1},{\"name\":\"Default\",\"clearance\":0.2", true},
        {"\"min_clearance\":0", "1},{\"name\":\"Default\",\"diff_pair_gap\":0.2", true},
        {"\"min_clearance\":0.1", "1},{\"name\":\"Default\"", false}};
    static const char form[] = "{\"boards\":[],\"board\":{\"a\":[{}],"
        "\"design_settings\":{\"b\":{\"min_clearance\":0},\"rules\":{%s}}},"
        "\"net_settings\":{\"m\":{},\"classes\":[{\"name\":\"Default\","
        "\"clearance\":0.2,\"diff_pair_gap\":0.2,\"c\":[1]},{\"clearance\":%s}]},"
        "\"z\":null}";
    CpProofProject got = {0};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        const int len = snprintf(scratch, sizeof scratch, form, cases[i].minimum,
                                 cases[i].clearance);
        check(len > 0 && cp_proof_project_read(scratch, (size_t)len, &work.pull,
                                               &got, &error), cases[i].minimum);
        check(got.zero_clearance == cases[i].zero && !got.tuning_profile,
              cases[i].clearance);
        for (size_t cut = 0U; len > 0 && cut < (size_t)len; ++cut) {
            check(!cp_proof_project_read(scratch, cut, &work.pull, &got, &error)
                  && got.zero_clearance, "a project that ends early");
        }
    }
    check(!cp_proof_project_read("[]", 2U, &work.pull, &got, &error), "a list");
    check(cp_proof_project_read("{}", 2U, &work.pull, &got, &error)
          && !got.zero_clearance,
          "KiCad uses the clearance 0.2 mm without a value");
    reset();
    project.zero_clearance = true;
    judge_needs();
    check(result.verdict == CP_PROOF_NOT_CHECKED
          && problem(CP_PROOF_ZERO_CLEARANCE, "clearance") != NULL,
          "a project with the clearance 0");
    check(state("shorting_items") == CP_PROOF_CHECK_NOT_CHECKED
          && state("clearance") == CP_PROOF_CHECK_NOT_CHECKED, "no short was searched");
    check(state("track_width") == CP_PROOF_CHECK_PASSED, "another check");
}

/* 64 characters. A profile name can be longer than the space for it. */
#define X64 "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx"

/* KiCad turns the limits of a tuning profile off by default, and they replace
 * those of the net class and the board. */
static void test_tuning_profile(void)
{
    static const struct {
        const char *value;
        bool profile;
        const char *type;
        bool pair;
    } cases[] = {{"\"\"", false, "1", false}, {"null", false, "1", false},
                 {"\"50 Ohm\"", true, "0", false}, {"\"90 Ohm\"", true, "1", true},
                 {"\"" X64 X64 X64 "\"", true, "1", true},
                 {"\"90 Ohm\"", true, "10", true}, {"\"90 Ohm\"", true, "[1]", false}};
    CpProofProject got = {0};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        const int len = snprintf(scratch, sizeof scratch, "{\"net_settings\":"
            "{\"classes\":[{\"tuning_profile\":%s},{\"tuning_profile\":\"\"}]},"
            "\"tuning_profiles\":{\"meta\":{\"version\":0},"
            "\"tuning_profiles_impedance_geometric\":[{\"type\":0,\"x\":[{\"type\":1}]},"
            "{\"type\":%s}]}}", cases[i].value, cases[i].type);
        check(len > 0 && cp_proof_project_read(scratch, (size_t)len, &work.pull, &got,
                                               &error)
              && got.tuning_profile == cases[i].profile
              && got.pair_profile == cases[i].pair, cases[i].type);
    }
    reset();
    project.tuning_profile = true;
    judge_needs();
    check(result.verdict == CP_PROOF_PASS, "a profile with its limits on");
    project.pair_profile = true;
    judge_needs();
    check(result.verdict == CP_PROOF_NOT_CHECKED && result.problem_count == 1U
          && problem(CP_PROOF_RULE_ORDER, "diff_pair_gap") != NULL
          && state("diff_pair_gap_out_of_range") == CP_PROOF_CHECK_NOT_CHECKED,
          "a profile for pairs");
    project.pair_profile = false;
    ignored_list = "{\"key\":\"" CP_PROOF_TUNING_CHECK "\",\"description\":\"x\"}";
    clean(&saved);
    judge_needs();
    check(result.verdict == CP_PROOF_NOT_CHECKED
          && problem(CP_PROOF_TUNING_PROFILE, CP_PROOF_TUNING_CHECK) != NULL,
          "a profile with its limits off");
    check(state("track_width") == CP_PROOF_CHECK_NOT_CHECKED
          && state("tracks_crossing") == CP_PROOF_CHECK_NOT_CHECKED, "no pass");
    project.tuning_profile = false;
    judge_needs();
    check(result.verdict == CP_PROOF_PASS, "no profile");
}

static void test_rule_problems(void)
{
    reset();
    set_rules(V "(future)");
    expect(CP_PROOF_NOT_CHECKED, CP_PROOF_RULES_NOT_UNDERSTOOD, "a.kicad_dru",
           "rules that Copperline does not know");
    check(state("track_width") == CP_PROOF_CHECK_NOT_CHECKED, "no pass");
    set_rules(V RULE("a", "(constraint clearance (min \"1mm*2\"))"
              " (constraint length (min 1mm) (max 2mm))")
              RULE("b", "(constraint clearance (min 1mm)) (constraint length (max 9mm))"));
    judge_needs();
    check(problem(CP_PROOF_RULE_ORDER, "clearance") != NULL
          && problem(CP_PROOF_RULE_ORDER, "length") != NULL
          && result.verdict == CP_PROOF_NOT_CHECKED, "values without a known order");
    check(state("clearance") == CP_PROOF_CHECK_NOT_CHECKED
          && state("shorting_items") == CP_PROOF_CHECK_NOT_CHECKED
          && state("length_out_of_range") == CP_PROOF_CHECK_NOT_CHECKED, "no pass");
    check(state("track_width") == CP_PROOF_CHECK_PASSED, "another limit");
    set_rules("");
    copy.other_fills = 2U;
    judge_needs();
    check(problem(CP_PROOF_FILLS_NOT_COPIED, NULL) != NULL
          && result.verdict == CP_PROOF_NOT_CHECKED
          && state("clearance") == CP_PROOF_CHECK_NOT_CHECKED,
          "a filled zone of a footprint");
}

static void test_json(void)
{
    static const char *const words[] = {
        "{\"schema\":\"copperline.board-proof.v1\",\"proof\":\"kicad\"",
        "\"board\":\"a\\u0022\\ufffd.kicad_pcb\"", "\"verdict\":\"fail\"",
        "\"as_saved\":true", "\"code\":\"excluded\"", "\"subject\":\"clearance\"",
        "\"failed\":[\"clearance\"]", "\"excluded\":true,\"exclusion_comment\":\"ok\"",
        "\"change\":\"new\",\"description\":\"clearance\",\"x_mm\":1.5",
        "\"y_mm\":-2,\"objects\":[\"11111111-0000-4000-8000-000000000001\",",
        "\"comparison\":{\"authorizes_release\":false,\"complete\":true",
        "\"new\":1", "\"change\":\"resolved\""};
    CpSink sink;
    reset();
    one_pair(&saved, "clearance", "\"excluded\":true,\"comment\":\"ok\",", 1U, 2U);
    one_pair(&earlier, "track_width", "", 3U, 4U);
    input.baseline.saved = &earlier.report;
    input.board_name = "a\"\xff.kicad_pcb";
    cp_proof_judge(&input, &result);
    cp_sink_buffer(&sink, out, sizeof out - 1U);
    check(cp_proof_write(&input, &result, &sink), "write the result");
    out[sink.len] = '\0';
    check(in_order(out, words, sizeof words / sizeof words[0]), "the JSON result");
    cp_sink_buffer(&sink, out, 100U);
    check(!cp_proof_write(&input, &result, &sink), "a full buffer is a failure");
}

/* A value without a name never looks like a pass. */
static void test_names(void)
{
    enum { NO_VALUE = 99 };
    check(strcmp(cp_proof_verdict_name(CP_PROOF_PASS), "pass") == 0, "name of pass");
    check(strcmp(cp_proof_verdict_name((CpProofVerdict)NO_VALUE), "not_checked") == 0, // NOLINT(clang-analyzer-optin.core.EnumCastOutOfRange)
          "a verdict without a name");
    check(cp_proof_state_name((CpProofCheckState)NO_VALUE)[0] == '\0', // NOLINT(clang-analyzer-optin.core.EnumCastOutOfRange)
          "a state without a name");
    check(cp_proof_change_name((CpProofChange)NO_VALUE)[0] == '\0', // NOLINT(clang-analyzer-optin.core.EnumCastOutOfRange)
          "a change without a name");
    check(cp_proof_code_name((CpProofCode)NO_VALUE)[0] == '\0', // NOLINT(clang-analyzer-optin.core.EnumCastOutOfRange)
          "a code without a name");
    check(cp_proof_code_message((CpProofCode)NO_VALUE)[0] == '\0', // NOLINT(clang-analyzer-optin.core.EnumCastOutOfRange)
          "a code without a message");
}

static CpBoardResult heading;

static size_t answer(uint32_t from, uint32_t limit) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpProofPage page = {from, limit};
    CpSink sink;
    cp_sink_buffer(&sink, out, sizeof out - 1U);
    check(cp_proof_answer(&heading, &input, &result, &page, &sink), "write the short report");
    out[sink.len] = '\0';
    return sink.len;
}

/* Judge the sample again, so that the findings point into its new text. */
/* The longest usual start of a report: a board that Copperline can only read, with a
 * custom rules file, an earlier state and a path of 1,000 bytes. */
static void fill_heading(void)
{
    static char path[1001];
    static char rules_name[128];
    memset(path, 'p', sizeof path - 1U);
    memset(rules_name, 'r', sizeof rules_name - 1U);
    heading.path = path;
    heading.opened = true;
    heading.bytes = 268435456U;
    heading.hash = UINT64_MAX;
    heading.info.has_number = true;
    heading.info.number = 20260206U;
    heading.info.format = cp_board_format_newest();
    heading.info.read_only = true;
    (void)snprintf(heading.info.generator, sizeof heading.info.generator, "pcbnew");
    (void)snprintf(heading.info.generator_version, sizeof heading.info.generator_version, "10.0");
    input.rules_name = rules_name;
}

static void judge_sample(void)
{
    check(read(&saved), "sample");
    cp_proof_judge(&input, &result);
    memset(&heading, 0, sizeof heading);
    cp_board_info_init(&heading.info);
    heading.path = "a.kicad_pcb";
    heading.rejected = result.verdict != CP_PROOF_PASS;
}

static void test_answer(void)
{
    static const char *const words[] = {
        "{\"schema\":\"copperline.board-proof-report.v1\",\"ok\":false",
        "\"proof\":\"kicad\",\"verdict\":\"fail\"", "\"failed\":2",
        "\"comparison\":{\"authorizes_release\":false,\"complete\":true",
        "\"findings\":{\"total\":6,\"from\":0",
        "\"kind\":\"problem\",\"verdict\":\"fail\",\"code\":\"excluded\",\"subject\":\"clearance\"",
        "\"code\":\"violations\",\"subject\":\"track_width\"",
        "\"kind\":\"violation\",\"check\":\"clearance\",\"severity\":\"error\",\"blocking\":true,\"excluded\":true,"
        "\"exclusion_comment\":\"ok \\u202e\",\"change\":\"new\",\"description\":\"clearance\",\"x_mm\":1.5,\"y_mm\":-2,"
        "\"objects\":[\"11111111-0000-4000-8000-000000000001\",\"11111111-0000-4000-8000-000000000002\"]}",
        "\"check\":\"track_width\"", "\"check\":\"silk_overlap\",\"severity\":\"warning\",\"blocking\":false",
        "\"kind\":\"earlier_violation\",\"check\":\"via_diameter\",\"severity\":\"error\",\"change\":\"resolved\"",
        "\"next\":null}}\n"};
    reset();
    begin(&saved);
    add_rule_canary(&saved);
    add_level(&saved, "silk_overlap", "warning", "", 5U, 6U);
    add_pair(&saved, "track_width", "", 3U, 4U);
    add_pair(&saved, "clearance", "\"excluded\":true,\"comment\":\"ok \\u202e\",", 1U, 2U);
    finish(&saved, "", true);
    one_pair(&earlier, "via_diameter", "", 7U, 8U);
    input.baseline.saved = &earlier.report;
    judge_sample();
    (void)answer(0U, 0U);
    check(in_order(out, words, sizeof words / sizeof words[0]), "the short report");
    /* Each page starts after the one before. */
    for (uint32_t from = 0U; from < 6U; ++from) {
        char next[32];
        (void)answer(from, 1U);
        (void)snprintf(next, sizeof next, from < 5U ? "\"next\":%u}}" : "\"next\":null}}",
                       (unsigned)from + 1U);
        check(strstr(out, next) != NULL, "the next page");
        check((strstr(out, "\"kind\":\"problem\"") != NULL) == (from < 2U), "problems first");
        check((strstr(out, "\"kind\":\"earlier_violation\"") != NULL) == (from == 5U),
              "the earlier state last");
    }
    (void)answer(6U, 0U);
    check(strstr(out, "\"items\":[],\"next\":null") != NULL, "a page after the end");
    CpSink sink;
    const CpProofPage page = {0U, 0U};
    cp_sink_buffer(&sink, out, 50U);
    (void)cp_proof_answer(&heading, &input, &result, &page, &sink);
    check(cp_sink_overflowed(&sink), "a full buffer");
}

/* One entry is never too long, and a page of short entries is not either. */
static void test_answer_characters(void)
{
    static const char *const characters[] = {"\\u0001", "\\u202e", "\\\"", "\\u540d", "\\ud83d\\ude00", "a"};
    size_t longest = 0U;
    for (size_t i = 0U; i < sizeof characters / sizeof characters[0]; ++i) {
        /* The cut is at each place of a character. */
        for (size_t before = 0U; before < 6U; ++before) {
            reset();
            begin(&saved);
            add_rule_canary(&saved);
            add(&saved, ",{\"type\":\"diff_pair_uncoupled_length_too_long\",\"severity\":\"error\",\"excluded\":true,\"comment\":\"%.*s",
                (int)before, "bbbbbb");
            for (size_t j = 0U; j < 3000U; ++j) {
                add(&saved, "%s", characters[i]);
            }
            add(&saved, "\",\"description\":\"%.*s", (int)before, "bbbbbb");
            for (size_t j = 0U; j < 3000U; ++j) {
                add(&saved, "%s", characters[i]);
            }
            add(&saved, "\",\"items\":[");
            for (unsigned j = 0U; j < 20U; ++j) {
                add(&saved, "%s{\"description\":\"A\",\"pos\":{\"x\":1.5,\"y\":-2},"
                    "\"uuid\":\"11111111-0000-4000-8000-%012u\"}", j == 0U ? "" : ",", j);
            }
            add(&saved, "]}");
            finish(&saved, "", true);
            one_pair(&earlier, "via_diameter", "", 7U, 8U);
            input.baseline.saved = &earlier.report;
            judge_sample();
            fill_heading();
            const size_t size = answer(1U, 0U);
            longest = size > longest ? size : longest;
            check(strstr(out, "\"cut\":true") != NULL, "both texts are cut");
            check(strstr(out, "\\ufffd") == NULL, "no part of a character");
        }
    }
    if (longest > 3000U) {
        printf("%u bytes: ", (unsigned)longest);
        check(false, "a page with one long entry");
    }
}

static void test_answer_sizes(void)
{
    reset();
    begin(&saved);
    add_rule_canary(&saved);
    add(&saved, ",{\"type\":\"clearance\",\"severity\":\"error\",\"excluded\":true,\"comment\":\"");
    for (size_t i = 0U; i < 300U; ++i) {
        add(&saved, "\\u540d\\n");
    }
    add(&saved, "\",\"description\":\"");
    for (size_t i = 0U; i < 3000U; ++i) {
        add(&saved, "\\u540d");
    }
    add(&saved, "\",\"items\":[{\"description\":\"T\",\"pos\":{\"x\":1,\"y\":2},"
        "\"uuid\":\"00000000-0000-0000-0000-000000000000\"}");
    for (unsigned i = 1U; i < 300U; ++i) {
        add(&saved, ",{\"description\":\"A\",\"pos\":{\"x\":1.5,\"y\":-2},"
            "\"uuid\":\"11111111-0000-4000-8000-%012u\"}", i);
    }
    add(&saved, "]}");
    for (unsigned i = 1U; i < 150U; ++i) {
        add_pair(&saved, "track_width", "", i, i + 200U);
    }
    finish(&saved, "", true);
    judge_sample();
    check(answer(0U, 0U) <= 3000U, "a short page");
    check(answer(0U, 300U) <= 16000U, "a long page");
    check(strstr(out, "\"object_count\":300") != NULL, "the number of objects");
    check(strstr(out, "\"cut\":true") != NULL, "a text that is cut");
    check(strstr(out, "\"next\":null") == NULL, "more pages");
    /* Each entry is in one page. */
    size_t pages = 0U;
    size_t found = 0U;
    uint32_t from = 0U;
    for (bool more = true; more && pages < 200U; ++pages) {
        check(answer(from, 0U) <= 3000U, "each page is short");
        for (const char *at = strstr(out, "\"kind\":"); at != NULL;
             at = strstr(at + 1, "\"kind\":")) {
            found++;
        }
        const char *next = strstr(out, "\"next\":");
        unsigned value = 0U;
        more = next != NULL && sscanf(next, "\"next\":%u", &value) == 1; // NOLINT(cert-err34-c)
        from = (uint32_t)value;
    }
    check_count(found, result.problem_count + result.findings.count, "each entry one time");
}

/* Each error of the command has its own rule. A general message cannot hide the
 * rules of the board reader. */
static void test_refusals(void)
{
    static const struct {
        const char *reason;
        const char *message;
        const char *check;
    } cases[] = {
        {"limit_exceeded", "The board file is larger than the documented limit of 256 MiB.", "board_size"},
        {"limit_exceeded", "The report of the design rules check exceeds a documented budget.", "report_size"},
        {"limit_exceeded", "The custom rules file exceeds a documented budget.", "project_size"},
        {"limit_exceeded", "KICAD_CLI exceeds the 8192-byte environment value budget.", "machine_settings"},
        {"limit_exceeded", "Recorded toolchain profile cannot be read within the documented budget.", "toolchain_file"},
        {"limit_exceeded", "The search for KiCad reached a limit: the entries or the length of PATH.", "kicad_search"},
        {"invalid_destination", "", "temporary_directory"},
        {"missing_board", "", "board_file"}, {"malformed_board", "", "board_text"},
        {"unknown_board_items", "", "board_items"}, {"out_of_memory", "", "memory"},
        {"stopped", "", "stop_request"}, {"cleanup_failed", "", "write"}};
    static const char *const reasons[] = {
        "usage", "path_escape", "invalid_board_path", "linked_board", "linked_project",
        "missing_project", "invalid_project_path", "unreadable_project", "malformed_project",
        "invalid_project", "unsupported_top_level_sheet", "unsupported_drawing_sheet",
        "unsupported_library_table", "missing_file", "unreadable_file", "project_changed",
        "missing_sheet", "unreadable_sheet", "malformed_sheet", "unsupported_format",
        "invalid_profile", "canary_name_used", "temporary_in_project",
        "invalid_destination", "invalid_setting",
        "missing_cli", "unsupported_version", "ambiguous_toolchain", "recorded_missing",
        "library_mismatch", "toolchain_changed", "unreadable_directory", "unreadable_libraries",
        "probe_failed", "timeout", "kicad_timeout", "kicad_start_failed", "kicad_exit",
        "kicad_signal", "kicad_no_output", "kicad_output_limit", "drc_invalid", "drc_schema",
        "drc_partial", "drc_other_release", "drc_other_source", "zone_form", "invalid_board",
        "path_too_long", "write_failed", "unreadable_board", "read_close_failed",
        "not_a_board", "board_format_newer", "board_format_older"};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        cp_error_set(&error, CP_STATUS_INPUT, "invalid_input", cases[i].reason,
                     cases[i].message, "x");
        const CpRefusalRule *rule = cp_refusal_find(&cp_proof_refusals, &error);
        check(rule != NULL && strcmp(rule->check, cases[i].check) == 0, cases[i].check);
    }
    for (size_t i = 0U; i < sizeof reasons / sizeof reasons[0]; ++i) {
        cp_error_set(&error, CP_STATUS_INPUT, "invalid_input", reasons[i], "m", "x");
        check(cp_refusal_find(&cp_proof_refusals, &error) != NULL, reasons[i]);
    }
    cp_error_clear(&error);
}

static void test_catalog(void)
{
    check_count(cp_drc_check_count(), 67U, "the number of checks");
    for (size_t i = 0U; i < cp_drc_check_count(); ++i) {
        check_count(cp_drc_check_find(cp_drc_check_at(i)->key), i, "a repeated check");
    }
    check(cp_drc_mandatory(cp_drc_check_count()), "a new check is mandatory");
    check(cp_drc_check_at(cp_drc_check_count()) == NULL, "no such check");
}

/* A text with the git revision or the path of the board file. */
static void test_place_text(void)
{
    static const struct {
        const char *text;
        bool place;
    } cases[] = {
        {"${VCSHASH}", true}, {"R ${VCSSHORTHASH}", true}, {"@{vcsbranch()}", true},
        {"@{ upper ( vcsidentifier ( 8 ) ) }", true}, {"${FILEPATH}", true},
        {"${CURRENT_TIME_HH_MM_SS}", true}, {"${VARIANT}", true},
        {"${VARIANT_DESC}", true}, {"${R2:VARIANT}", true},
        {"${R2:VARIANT_DESC}", true}, {"@{upper(\\\"${VARIANT}\\\")}", true},
        {"@{now()}", true}, {"@{random()}", true}, {"${PCB_VARIANT}", false},
        {"${VARIANT_CODE}", false}, {"VARIANT now() random()", false}, {"${snow}", false},
        {"${VCS${X}}", true}, {"${${X}}", true}, {"${A@{1}}", true},
        {"@{\\\"${A\\\" + \\\"B}\\\"}", true},
        {"", false}, {"VCSHASH vcs FILEPATH", false}, {"${REFERENCE}", false},
        {"${R1:VALUE} VCS", false}, {"${R1:VCSHASH}", true},
        {"${A}${B}", false}, {"@{1 + 2} ${A}", false}, {"$", false}, {"${", false},
        {"$5 {VCS}", false}, {"${CURRENT_DATE", false}, {"@", false}};
    char text[256];
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        reset();
        (void)snprintf(text, sizeof text, BOARD("(gr_text \"a \\\" b\") (gr_text \"%s\")"),
                       cases[i].text);
        check(cp_proof_scan(text, strlen(text), &copy, &error)
              && copy.place_texts == (cases[i].place ? 1U : 0U), cases[i].text);
        judge_needs();
        check((problem(CP_PROOF_PLACE_TEXT, NULL) != NULL) == cases[i].place,
              cases[i].text);
        const int len = snprintf(scratch, sizeof scratch,
            "{\"text_variables\":{\"N\":1,\"V\":\"%s\",\"W\":\"\"}}", cases[i].text);
        check(len > 0 && cp_proof_project_read(scratch, (size_t)len, &work.pull,
                                               &project, &error)
              && project.place_text == cases[i].place, cases[i].text);
    }
    static const char number[] = "{\"text_variables\":{\"V\":\"\\u0024{VCSHASH}\"}}";
    check(cp_proof_project_read(number, sizeof number - 1U, &work.pull, &project,
                                &error) && project.place_text, "a character as a number");
    static const char list[] = "{\"text_variables\":[\"${VCSHASH}\"]}";
    check(cp_proof_project_read(list, sizeof list - 1U, &work.pull, &project,
                                &error) && !project.place_text, "no variables");
}

/* A font of the computer can give a text another shape on another computer. */
static void test_font(void)
{
#define FONT "(effects (font (face \"Arial\") (size 1 1)))"
    static const struct {
        const char *text;
        size_t count;
    } cases[] = {
        {"(gr_text \"a\" (at 1 1) (layer \"F.Cu\") " FONT ")", 1U},
        {"(gr_text \"a\" (layer \"B.SilkS\" knockout) " FONT ")", 1U},
        {"(gr_text \"a\" (layer \"Edge.Cuts\") " FONT ") (gr_text_box \"b\" (layer \"F.Mask\") "
         FONT ")", 2U},
        {"(footprint \"a:b\" (layer \"F.Cu\") (property \"R\" \"R1\" (layer \"F.SilkS\") "
         FONT "))", 1U},
        {"(footprint \"a:b\" (layer \"F.Cu\") (property \"R\" \"R1\" (layer \"F.SilkS\") "
         "(hide yes) " FONT ") (fp_text user \"b\" (layer \"F.CrtYd\") " FONT "))", 1U},
        {"(gr_text \"a\" (layer \"F.Fab\") " FONT ") (gr_text \"a\" (layer \"User.1\") "
         FONT ")", 0U},
        {"(gr_text \"a\" (layer \"Dwgs.User\") " FONT ") (gr_text \"a\" (layer \"Eco1.User\") "
         FONT ")", 0U},
        {"(gr_text \"(face \\\"\" (layer \"F.Cu\") (effects (font (size 1 1))))", 0U}};
#undef FONT
    char text[512];
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        reset();
        (void)snprintf(text, sizeof text, BOARD("%s"), cases[i].text);
        check(cp_proof_scan(text, strlen(text), &copy, &error)
              && copy.font_texts == cases[i].count, cases[i].text);
        judge_needs();
        const CpProofProblem *found = problem(CP_PROOF_FONT_TEXT, "a.kicad_pcb");
        check((found != NULL) == (cases[i].count > 0U)
              && (found == NULL || (found->count == cases[i].count
                                    && found->verdict == CP_PROOF_NOT_CHECKED)),
              cases[i].text);
    }
}

/* KiCad examines the default design variant only. */
static void test_variant(void)
{
#define FONT "(effects (font (size 1 1)))"
#define PART(name, layer, variant) "(footprint \"a:b\" (layer \"F.Cu\") (property \"" name \
    "\" \"10k\" (layer \"" layer "\") " FONT ") " variant ")"
#define DNP "(variant (name \"B\") (dnp yes))"
#define VALUE "(variant (name \"B\") (field (name \"Value\") (value \"100k\")))"
#define NAME "(variant (name \"B\") (field (name \"Reference\") (value \"R102\")))"
#define PLAIN PART("Reference", "F.SilkS", VALUE)
    static const struct {
        const char *text;
        size_t count;
    } cases[] = {
        {PART("Value", "F.SilkS", VALUE), 1U},
        {PART("Value", "F.SilkS", VALUE VALUE) PART("MPN", "F.Cu", VALUE), 2U},
        {PART("Value", "F.SilkS", DNP), 0U}, {PART("Value", "F.Fab", VALUE), 0U},
        {PART("Value", "F.SilkS\") (hide yes) (id \"1", VALUE), 0U}, {PLAIN, 0U},
        {PART("Value", "F.SilkS", "") PLAIN, 0U},
        /* The dialog of KiCad can also change the reference in a variant. */
        {PART("Reference", "F.SilkS", NAME), 1U}, {PART("Reference", "F.Fab", NAME), 0U},
        {PART("Value", "F.SilkS", NAME), 0U}, {PART("Value", "F.SilkS", NAME VALUE), 1U},
        {PART("Value", "F.Fab", NAME) "(fp_text user \"${REFERENCE}\" (layer \"F.Cu\") " FONT
         ") (gr_text \"${T}\" (layer \"F.Cu\") " FONT ")", 2U},
        {PLAIN "(gr_text \"${REFERENCE} ${VALUE}\" (layer \"F.Cu\") " FONT ")", 1U},
        /* A text can show the field of each footprint. */
        {PLAIN "(gr_text \"${R2:VALUE}\" (layer \"F.Cu\") " FONT ")", 1U},
        {"(gr_text \"@{upper(\\\"a\\\")}\" (layer \"F.Cu\") " FONT ")" PLAIN, 1U},
        {PLAIN "(gr_text_box \"${T}\" (layer \"F.Cu\") " FONT ") (table (cells (table_cell "
         "\"${T}\" (layer \"F.Cu\") " FONT ")))", 2U},
        {PLAIN "(barcode (at 0 0) (layer \"F.Cu\") (text \"${T}\") (text_height 1))", 1U},
        {PLAIN "(gr_text \"${T}\" (layer \"F.Fab\") " FONT ")", 0U},
        {PLAIN "(group \"${T}\") (gr_text \"${REFERENCE}\" (layer \"F.Cu\") " FONT ")"
         "(gr_text \"$5 {T}\" (layer \"F.Cu\") " FONT ")", 0U},
        {PART("Value", "F.Cu", DNP) "(gr_text \"${R2:VALUE}\" (layer \"F.Cu\") " FONT ")", 0U}};
#undef PLAIN
#undef NAME
#undef VALUE
#undef DNP
#undef PART
#undef FONT
    char text[1024];
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        reset();
        (void)snprintf(text, sizeof text, BOARD("%s"), cases[i].text);
        check(cp_proof_scan(text, strlen(text), &copy, &error)
              && copy.variant_texts == cases[i].count, cases[i].text);
        judge_needs();
        const CpProofProblem *found = problem(CP_PROOF_VARIANT_TEXT, "a.kicad_pcb");
        check((found != NULL) == (cases[i].count > 0U)
              && (found == NULL || (found->count == cases[i].count
                                    && found->verdict == CP_PROOF_NOT_CHECKED)),
              cases[i].text);
    }
}

/* The settings of the user select the decimal separator and the unit of a
 * dimension. */
static void test_dimension(void)
{
#define DIMENSION(layer, units, value) "(dimension (type aligned) (layer \"" layer \
    "\") (pts (xy 1.5 2)) (format (prefix \"\") (suffix \"\") " units " (precision 2) " \
    value ") (gr_text \"15.00\" (at 1.5 1.5) (layer \"" layer "\")))"
#define WRITTEN "(override_value \"15.0\")"
    static const struct {
        const char *text;
        size_t count;
    } cases[] = {
        {DIMENSION("F.Cu", "(units 2) (units_format 1)", ""), 1U},
        {DIMENSION("F.Cu", "(units 3) (units_format 0)", "")
         DIMENSION("Edge.Cuts", "(units 3) (units_format 1)", ""), 2U},
        {DIMENSION("Dwgs.User", "(units 3) (units_format 1)", ""), 0U},
        /* A written value still has the unit of the user. */
        {DIMENSION("F.Cu", "(units 3) (units_format 1)", WRITTEN), 1U},
        {DIMENSION("F.Cu", "(units 3) (units_format 0)", WRITTEN), 0U},
        {DIMENSION("F.Cu", "(units 2) (units_format 1)", WRITTEN), 0U},
        {DIMENSION("F.Cu", "(units 3) (units_format 1)", WRITTEN)
         DIMENSION("F.Cu", "(units 2) (units_format 1)", WRITTEN), 1U},
        {DIMENSION("F.Cu", "(units 2) (units_format 1)", WRITTEN)
         "(gr_text \"1.5\" (layer \"F.Cu\"))", 0U},
        /* A center mark has no text. */
        {"(dimension (type center) (layer \"F.Cu\") (pts (xy 1 2)))"
         "(gr_text \"1.5\" (layer \"F.Cu\"))", 0U}};
#undef WRITTEN
#undef DIMENSION
    char text[1024];
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        reset();
        (void)snprintf(text, sizeof text, BOARD("%s"), cases[i].text);
        check(cp_proof_scan(text, strlen(text), &copy, &error)
              && copy.place_texts == cases[i].count, cases[i].text);
    }
}

/* The texts of the board and the text variables of the project, and the variable
 * in the problem or NULL. count is the number of such variables. */
static void check_environment(const char *text, const char *variables,
                              const char *name, size_t count)
{
    static CpProofVariables names;
    reset();
    clean(&saved);
    int len = snprintf(scratch, sizeof scratch, BOARD("%s"), text);
    if (len <= 0 || (size_t)len >= sizeof scratch) {
        check(false, text);
        return;
    }
    cp_proof_variables_board(&names, scratch, (size_t)len);
    len = snprintf(scratch, sizeof scratch,
                   "{\"a\":[\"${CP_A}\"],\"text_variables\":{%s}}", variables);
    check(len > 0 && cp_proof_variables_project(&names, scratch, (size_t)len,
                                                &work.pull, &error), text);
    judge_needs();
    input.variables = &names;
    cp_proof_judge(&input, &result);
    const CpProofProblem *found = problem(CP_PROOF_ENVIRONMENT_VARIABLE, name);
    check((found != NULL) == (name != NULL)
          && (found == NULL || (found->count == count
                                && found->verdict == CP_PROOF_NOT_CHECKED))
          && (problem(CP_PROOF_ENVIRONMENT_VARIABLE, NULL) != NULL) == (name != NULL),
          text);
    for (int cut = 0; cut < len; ++cut) {
        check(!cp_proof_variables_project(&names, scratch, (size_t)cut, &work.pull,
                                          &error), "a cut project");
    }
}

/* KiCad gives no finding for a text variable that only the environment has. */
static void test_environment(void)
{
    static const struct {
        const char *text;
        const char *variables;
        const char *name;
        size_t count;
    } cases[] = {
        {"(gr_text \"T ${CP_A}\")", "", "CP_A", 1U},
        {"(gr_text \"${CP_A}${CP_EMPTY}${CP_A}\")", "\"CP_NONE\":\"1\"", "CP_A", 2U},
        {"(gr_text \"${CP_A} ${CP_EMPTY}\")", "\"CP_A\":\"1\"", "CP_EMPTY", 1U},
        {"(gr_text \"a \\\" ${CP_A}\")", "\"b\":{\"CP_A\":\"1\"}", "CP_A", 1U},
        {"(gr_text \"${B}\")", "\"B\":\"${CP_A}\"", "CP_A", 1U},
        {"(gr_text \"${B}\")", "\"B\":\"${CP_A}\",\"CP_A\":\"\"", NULL, 0U},
        {"(gr_text \"${CP_A}\")", "\"CP_A\":\"${CP_A}\"", "CP_A", 1U},
        {"(gr_text \"${CP_A}\")", "\"CP_A\":\"T ${CP_A} C\",\"CP_A\":\"1\"", "CP_A", 1U},
        {"(gr_text \"${CP_A}\")", "\"CP_A\":\"${B}\",\"B\":\"${CP_A}\"", "CP_A", 1U},
        {"(gr_text \"${CP_A}\")", "\"CP_A\":\"@{1}\"", "CP_A", 1U},
        /* The text stays as it is after a backslash. */
        {"(gr_text \"\\\\${CP_A}\")", "\"CP_A\":\"1\"", "CP_A", 1U},
        {"(gr_text \"${B}\")", "\"B\":\"\\\\${CP_A}\",\"CP_A\":\"1\"", "CP_A", 1U},
        {"(gr_text \"${CP_A {x}}\")", "\"CP_A {x\":\"1\"", "CP_A", 1U},
        {"(gr_text \"${CP_A}\")", "\"CP_A\":1", "CP_A", 1U},
        {"(gr_text \"${CP_NONE} ${} $CP_A {CP_A} ${ CP_A} ${CP_AB} ${\")", "", NULL, 0U},
        /* The first word is sufficient for KiCad. */
        {"(gr_text \"${CP_A C}\")", "", "CP_A C", 1U},
        {"(gr_text \"${CP_A }\")", "\"CP_A\":\"1\"", "CP_A ", 1U},
        {"(gr_text \"${CP_A.x} ${CP_A-1}\")", "", "CP_A.x", 2U},
        {"(gr_text \"${CP_A \xC2\xB5}\")", "", "CP_A \xC2\xB5", 1U},
        {"(gr_text \"${B}\")", "\"B\":\"${CP_A C}\",\"CP_A\":\"1\"", "CP_A C", 1U},
        {"(gr_text \"${CP_A C}\")", "\"CP_A C\":\"1\"", NULL, 0U},
        {"(gr_text \"${TITLE C}\")", "", "TITLE C", 1U},
        {"(gr_text \"x ${CP_A\")", "\"CP_A\":\"1\"", "CP_A", 1U},
        {"(gr_text \"${CP_A} ${CP_A\")", "\"CP_A\":\"1\"", "CP_A", 1U},
        {"(gr_text \"${cp_z9 C}\")", "", "cp_z9 C", 1U},
        {"(gr_text \"${CP_A:VALUE}\")", "", NULL, 0U},
        /* KiCad does not draw these. */
        {"(footprint \"a:b\" (model \"${CP_A}/a.step\"))", "", NULL, 0U},
        {"(setup (pcbplotparams (outputdirectory \"${CP_A}/a\")))", "", NULL, 0U},
        {"(group \"${CP_A}\")", "", NULL, 0U},
        {"(gr_text \"${REVISION} ${LAYER}\")", "", NULL, 0U},
        /* KiCad finds its own directories without the environment. */
        {"(property \"L\" \"${KICAD7_SYMBOL_DIR}/a.sp\")", "", NULL, 0U},
        {"(gr_text \"${KICAD7_SYMBOL_DIR C}\")", "", "KICAD7_SYMBOL_DIR C", 1U},
        {"(gr_text \"${KICAD7_X}\")", "", "KICAD7_X", 1U},
        {"(gr_text \"${KICAD_X}\")", "", "KICAD_X", 1U}};
    check(cp_platform_env_set("CP_A", "value") && cp_platform_env_set("CP_NONE", NULL)
          && cp_platform_env_set("REVISION", "2") && cp_platform_env_set("LAYER", "3")
          && cp_platform_env_set("TITLE", "4") && cp_platform_env_set("cp_z9", "5")
          && cp_platform_env_set("KICAD7_SYMBOL_DIR", "6")
          && cp_platform_env_set("KICAD7_X", "7") && cp_platform_env_set("KICAD_X", "8"),
          "set the environment");
    /* Windows has no variable with an empty value. */
    check(cp_platform_env_set("CP_EMPTY", "")
          && (cp_platform_env_exists("CP_EMPTY")
              || cp_platform_env_set("CP_EMPTY", "x")), "set an empty variable");
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        check_environment(cases[i].text, cases[i].variables, cases[i].name,
                          cases[i].count);
    }
    /* A name that is too long for the comparison. */
    char text[1024] = "(gr_text \"${CP_A ";
    size_t at = strlen(text);
    while (at < 600U) {
        text[at] = 'x';
        at++;
    }
    (void)snprintf(&text[at], sizeof text - at, "}\")");
    check_environment(text, "", "CP_A", 1U);
    /* More variables than the list has room for are never a pass. */
    (void)snprintf(text, sizeof text, "(gr_text \"");
    char values[1024] = "\"x\":\"\"";
    at = strlen(text);
    size_t end = strlen(values);
    for (unsigned i = 0U; i <= (unsigned)CP_PROOF_MAX_VARIABLES; ++i) {
        char name[16];
        (void)snprintf(name, sizeof name, "CP_V%u", i);
        check(cp_platform_env_set(name, "1"), name);
        at += (size_t)snprintf(&text[at], sizeof text - at, "${%s}", name);
        end += (size_t)snprintf(&values[end], sizeof values - end, ",\"%s\":\"\"", name);
    }
    (void)snprintf(&text[at], sizeof text - at, "\")");
    check_environment(text, "", "CP_V0", (size_t)CP_PROOF_MAX_VARIABLES + 1U);
    check_environment(text, values, "", 1U);
}

/* KiCad compares a footprint with its library only if it finds the library. */
static void test_library(void)
{
    static const struct {
        const char *severities;
        bool found;
        bool ignored;
        bool passed;
    } cases[] = {
        {"\"lib_footprint_mismatch\":\"error\"", true, false, true},
        {"\"lib_footprint_mismatch\":\"error\"", false, false, false},
        {"\"a\":1,\"lib_footprint_mismatch\":\"error\"", true, true, false},
        {"\"lib_footprint_mismatch\":\"warning\"", false, false, true},
        {"\"lib_footprint_mismatch\":\"ignore\",\"b\":\"error\"", false, false, true},
        {"\"lib_footprint_mismatch\":\"error\",\"lib_footprint_mismatch\":\"warning\"",
         false, false, true},
        {"\"lib_footprint_mismatch\":null", false, false, true},
        {"", true, true, true}};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        reset();
        if (cases[i].ignored) {
            ignored_list = "{\"key\":\"lib_footprint_issues\",\"description\":\"x\"}";
        }
        if (cases[i].found) {
            clean(&saved);
        } else {
            one_level(&saved, "lib_footprint_issues", "warning", "");
        }
        ignored_list = "";
        const int len = snprintf(scratch, sizeof scratch, "{\"board\":{\"design_settings\":"
            "{\"rule_severities\":{%s},\"rules\":{\"min_clearance\":0.1}}}}",
            cases[i].severities);
        check(len > 0 && cp_proof_project_read(scratch, (size_t)len, &work.pull,
                                               &project, &error), cases[i].severities);
        judge_needs();
        check((problem(CP_PROOF_LIBRARY_MISSING, "lib_footprint_mismatch") == NULL)
              == cases[i].passed
              && (result.verdict == CP_PROOF_PASS) == cases[i].passed, cases[i].severities);
    }
}

/* The settings that name another file of the project. */
static void test_project_files(void)
{
    static const struct {
        const char *text;
        const char *file;
        bool root;
    } cases[] = {
        {"{}", "", true}, {"{\"a\":[{}],\"pcbnew\":{\"b\":{}}}", "", true},
        {"{\"pcbnew\":{\"page_layout_descr_file\":\"\"},\"schematic\":{}}", "", true},
        {"{\"pcbnew\":{\"a\":1,\"page_layout_descr_file\":\"f/a.kicad_wks\"}}",
         "f/a.kicad_wks", true},
        {"{\"pcbnew\":{\"page_layout_descr_file\":\"${KIPRJMOD}/a\",\"b\":2},"
         "\"schematic\":{\"top_level_sheets\":[]}}", "a", true},
        {"{\"pcbnew\":{\"page_layout_descr_file\":\"kicad-embed://a\"},"
         "\"schematic\":{\"c\":[1],\"top_level_sheets\":[{\"filename\":\"r\","
         "\"name\":\"R\"},{\"uuid\":{},\"filename\":\"r\"}]}}", "", true},
        {"{\"pcbnew\":[]}", NULL, true},
        {"{\"pcbnew\":{\"page_layout_descr_file\":null}}", NULL, true},
        {"{\"pcbnew\":{\"page_layout_descr_file\":\"${KIPRJMOD}/../a\"}}", NULL, true},
        {"{\"pcbnew\":{\"page_layout_descr_file\":\"${KIPRJMOD}\"}}", NULL, true},
        {"{\"pcbnew\":{\"page_layout_descr_file\":\"a\\\\b\"}}", NULL, true},
        {"{\"schematic\":1}", "", false},
        {"{\"schematic\":{\"top_level_sheets\":{}}}", "", false},
        {"{\"schematic\":{\"top_level_sheets\":[1]}}", "", false},
        {"{\"schematic\":{\"top_level_sheets\":[{}]}}", "", false},
        {"{\"schematic\":{\"top_level_sheets\":[{\"filename\":\"r\"},"
         "{\"filename\":\"s\"}]}}", "", false}};
    char file[CP_SHEET_FILE_CAP];
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        const char *text = cases[i].text;
        const size_t len = strlen(text);
        const bool good = cp_proof_project_drawing_sheet(text, len, &work.pull,
                                                         file, &error);
        check(good == (cases[i].file != NULL)
              && (!good || strcmp(file, cases[i].file) == 0), text);
        check(cp_proof_project_root_only(text, len, &work.pull, "r", &error)
              == cases[i].root, text);
        for (size_t cut = 0U; cut < len; ++cut) {
            check(!cp_proof_project_drawing_sheet(text, cut, &work.pull, file, &error)
                  && !cp_proof_project_root_only(text, cut, &work.pull, "r", &error),
                  "project files in a project that ends early");
        }
    }
}

int main(void)
{
    test_catalog();
    test_reader();
    test_unknown_member();
    test_unstable_uuid();
    test_damage();
    test_pass();
    test_no_copper();
    test_canary();
    test_limits();
    test_ignored();
    test_compare();
    test_no_objects();
    test_hidden();
    test_hidden_shorts();
    test_hidden_severity();
    test_rule_facts();
    test_zone_rules();
    test_moved_rules();
    test_rule_forms();
    test_rule_files();
    test_rule_damage();
    test_copies();
    test_objects();
    test_needs();
    test_open_types();
    test_project();
    test_project_files();
    test_place_text();
    test_environment();
    test_font();
    test_variant();
    test_dimension();
    test_library();
    test_tuning_profile();
    test_rule_scope();
    test_unused_rules();
    test_unused_ends();
    test_expressions();
    test_assertion();
    test_variables();
    test_class_order();
    test_silk_range();
    test_not_examined();
    test_library_extent();
    test_new_check_in_each_report();
    test_ignored_in_each_report();
    test_fill_values();
    test_open_holes();
    test_other_layers();
    test_left_out();
    test_areas();
    test_left_out_result();
    test_mask_range();
    test_microvia();
    test_pair_clearance();
    test_mixed_pair();
    test_negative_clearance();
    test_rule_problems();
    test_json();
    test_names();
    test_answer();
    test_answer_sizes();
    test_answer_characters();
    test_refusals();
    if (failures == 0) {
        printf("PASS board proof\n");
    }
    return failures == 0 ? 0 : 1;
}
