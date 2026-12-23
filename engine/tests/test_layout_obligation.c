/* Unit tests for the layout obligations and the layout profile. The first
 * argument is the starter profile. */
#include <stdio.h>
#include <string.h>
#include "../src/layout_obligation_file.h"
#include "../src/layout_obligation_json.h"
#include "../src/text.h"

enum { FILE_CAP = 4194304, SMALL_CAP = 65536 };

#define BOARD UINT64_C(77)
#define DESIGN UINT64_C(5)
#define MM(value) ((int64_t)(value) * CP_OBL_SCALE)

static const char uuid_a[] = "0a000000-0000-4000-8000-000000000001";
static const char uuid_b[] = "0b000000-0000-4000-8000-000000000002";
static const char sheet_path[] =
    "/0c000000-0000-4000-8000-000000000003/0a000000-0000-4000-8000-000000000001";
static const char other_path[] =
    "/0d000000-0000-4000-8000-000000000004/0a000000-0000-4000-8000-000000000001";

static CpOblSet set;
static CpOblSet copy;
static CpJsonTree tree;
static CpLayoutProfile starter;
static CpLayoutProfile confirmed;
static char starter_text[SMALL_CAP];
static char confirmed_text[SMALL_CAP * 2];
static char text_a[FILE_CAP];
static char text_b[FILE_CAP];
static CpError error;
static int failures = 0;

static void check(bool ok, const char *label)
{
    if (!ok) {
        failures++;
        printf("FAIL %s (%s: %s)\n", label, error.reason, error.message);
    }
    cp_error_clear(&error);
}

/* An engineer who signs all acts, only those of one kind, or none. */
static bool signs(void *context, const CpOblAct *act)
{
    const int *kind = (const int *)context;
    return (bool)(act->content_len > 0U
                  && (*kind < 0 || (int)act->decision->kind == *kind));
}

static int all_kinds = -1;
static bool complete = true;

static bool has_all(void *context, const CpOblSet *current)
{
    (void)context;
    (void)current;
    return complete;
}

static const CpOblAuthority engineer = {&all_kinds, signs, has_all};

/* An engineer with one signature, for the first content that they see. */
static uint64_t signed_content = 0U;

static bool signs_once(void *context, const CpOblAct *act)
{
    uint64_t *known = (uint64_t *)context;
    uint64_t hash = UINT64_C(14695981039346656037);
    cp_hash_fnv1a_update(&hash, (const unsigned char *)act->content,
                         act->content_len);
    *known = *known == 0U ? hash : *known;
    return (bool)(*known == hash);
}

static const CpOblAuthority records = {&signed_content, signs_once, has_all};

static CpOblObject net(const char *name, CpOblRole role)
{
    CpOblObject object;
    memset(&object, 0, sizeof object);
    object.kind = CP_OBL_OBJECT_NET;
    object.role = role;
    object.name = name;
    object.identity = 1U;
    return object;
}

/* The subject, and an object for each role that the rule needs. */
static size_t with_roles(CpOblRuleId rule, const char *name,
                         CpOblObject *objects)
{
    static const char *const names[CP_OBL_ROLE_COUNT] = {
        "", "Served", "GND", "Away"
    };
    const CpOblRule *info = cp_obl_rule(rule);
    size_t count = 1U;
    objects[0] = net(name, CP_OBL_ROLE_SUBJECT);
    for (unsigned role = 1U; role < (unsigned)CP_OBL_ROLE_COUNT; ++role) {
        if ((info->roles & (1U << role)) != 0U) {
            objects[count] = net(names[role], (CpOblRole)role);
            count++;
        }
    }
    if (info->family == CP_OBL_FAMILY_ISOLATION) {
        objects[count] = net("GND2", CP_OBL_ROLE_REFERENCE);
        count++;
    }
    return count;
}

/* With parts in series, the rank gives the line of each net of a pair. */
static void test_pair_lines(void)
{
    static const CpOblRuleId rules[3] = {CP_OBL_PAIR_GAP,
        CP_OBL_MATCHING_PAIR_SKEW, CP_OBL_IMPEDANCE_DIFFERENTIAL};
    for (size_t i = 0U; i < 3U; ++i) {
        CpOblObject list[4] = {net("D+", CP_OBL_ROLE_SUBJECT),
                               net("D-", CP_OBL_ROLE_SUBJECT),
                               net("GND", CP_OBL_ROLE_REFERENCE),
                               net("D+R", CP_OBL_ROLE_SUBJECT)};
        CpOblDraft draft;
        uint32_t number = 0U;
        memset(&draft, 0, sizeof draft);
        draft.rule = rules[i];
        draft.origin = CP_OBL_ORIGIN_AGENT;
        draft.statement = "Statement";
        draft.match = "Test circuit";
        draft.objects = list;
        draft.object_count = 3U;
        cp_obl_init(&set);
        check(cp_obl_add(&set, &draft, &number, &error), "two lines");
        list[0].rank = 1U;
        check(!cp_obl_add(&set, &draft, &number, &error), "no line is needed");
        draft.object_count = 4U;
        check(!cp_obl_add(&set, &draft, &number, &error), "one line only");
        list[1].rank = 2U;
        list[3].rank = 1U;
        check(cp_obl_add(&set, &draft, &number, &error), "all lines");
        list[1].rank = 1U;
        check(!cp_obl_add(&set, &draft, &number, &error), "all on line 1");
        list[0].rank = 2U;
        list[1].rank = 2U;
        list[3].rank = 2U;
        check(!cp_obl_add(&set, &draft, &number, &error), "all on line 2");
        list[0].rank = 1U;
        list[1].rank = 2U;
        list[3].rank = 3U;
        check(!cp_obl_add(&set, &draft, &number, &error), "a third line");
        list[3].rank = 1U;
        list[2].rank = 1U;
        check(!cp_obl_add(&set, &draft, &number, &error), "ground is no line");
        list[2].rank = 0U;
        draft.rule = CP_OBL_MATCHING_GROUP_SPREAD;
        check(!cp_obl_add(&set, &draft, &number, &error), "a group has none");
    }
}

/* Each rule refuses a draft without one of its roles. */
static void test_roles(void)
{
    for (int i = 0; i < (int)CP_OBL_RULE_COUNT; ++i) {
        CpOblObject objects[2U + CP_OBL_ROLE_COUNT];
        CpOblDraft draft;
        uint32_t number = 0U;
        memset(&draft, 0, sizeof draft);
        draft.rule = (CpOblRuleId)i;
        draft.origin = CP_OBL_ORIGIN_AGENT;
        draft.statement = "Statement";
        draft.match = "Test circuit";
        draft.objects = objects;
        size_t count = with_roles(draft.rule, "Subject", objects);
        objects[0].rank = i == (int)CP_OBL_DECOUPLING_VALUE_ORDER ? 1U : 0U;
        cp_obl_init(&set);
        for (draft.object_count = 1U; draft.object_count < count;
             ++draft.object_count) {
            check((bool)(!cp_obl_add(&set, &draft, &number, &error)
                         && cp_text_is(error.reason, "missing_role")),
                  "a role is not there");
        }
        check(cp_obl_add(&set, &draft, &number, &error), "all roles");
    }
}

static uint32_t add(CpOblRuleId rule, const char *name,
                    const CpOblStated *limits, size_t count)
{
    CpOblObject objects[2U + CP_OBL_ROLE_COUNT];
    CpOblDraft draft;
    uint32_t number = 0U;
    memset(&draft, 0, sizeof draft);
    draft.object_count = with_roles(rule, name, objects);
    draft.rule = rule;
    draft.origin = CP_OBL_ORIGIN_AGENT;
    draft.statement = "Statement";
    draft.match = "Test circuit";
    draft.objects = objects;
    draft.limits = limits;
    draft.limit_count = count;
    check(cp_obl_add(&set, &draft, &number, &error), "add an obligation");
    return number;
}

/* A round for a design that gives nothing, and does not change a part. */
static void derive(uint64_t design)
{
    uint64_t same[CP_OBL_OBJECTS_EACH];
    cp_obl_derive_begin(&set);
    for (size_t i = 0U; i < set.count; ++i) {
        const CpObligation *item = &set.items[i];
        for (size_t k = 0U; k < item->object_count; ++k) {
            same[k] = cp_obl_object(&set, item, k)->identity;
        }
        check(cp_obl_derive_identity(&set, item->number, same,
                                     item->object_count, &error), "identity");
    }
    cp_obl_derived(&set, design);
}

/* The test drafts are the full design. An engineer decides only for one. */
static CpOblSet *settled(CpOblSet *project)
{
    if (project->derived == 0U && !project->deriving) {
        project->derived = DESIGN;
    }
    return project;
}

static CpOblStated stated(CpOblSourceKind source, bool min, int64_t value,
                          const char *evidence)
{
    CpOblStated out;
    memset(&out, 0, sizeof out);
    out.source = source;
    out.limit.has_min = min;
    out.limit.has_max = (bool)!min;
    out.limit.min = min ? value : 0;
    out.limit.max = min ? 0 : value;
    (void)cp_copy(out.evidence, sizeof out.evidence, evidence);
    return out;
}

static CpOblMeasurement measured(int64_t value)
{
    CpOblMeasurement m;
    memset(&m, 0, sizeof m);
    m.ran = true;
    m.board_hash = BOARD;
    m.examined = 1U;
    m.has_value = true;
    m.low = value;
    m.high = value;
    return m;
}

static CpOblResult judge(uint32_t number, const CpLayoutProfile *profile,
                         const CpOblBoardFacts *facts,
                         const CpOblMeasurement *m)
{
    CpOblResult result;
    const CpObligation *item = &set.items[cp_obl_find(&set, number)];
    CpOblMeasurement now;
    memset(&now, 0, sizeof now);
    if (m != NULL) {
        now = *m;
        now.basis = cp_obl_basis(&set, item);
        cp_obl_choose(&set, item, profile, facts, &result.choice);
        now.kicad.basis = cp_obl_proof_basis(&set, item, &result.choice);
    }
    cp_obl_judge(&set, item, profile, facts, &now, BOARD, &result);
    return result;
}

static bool decide(CpOblDecisionKind kind, uint32_t number,
                   const CpLayoutProfile *profile,
                   const CpOblAuthority *authority)
{
    CpOblDecision decision;
    memset(&decision, 0, sizeof decision);
    decision.kind = kind;
    decision.board_hash = kind == CP_OBL_DECISION_WAIVE ? BOARD : 0U;
    decision.number = number;
    (void)cp_copy(decision.by, sizeof decision.by, "Test engineer");
    (void)cp_copy(decision.reason, sizeof decision.reason, "Test reason");
    (void)cp_copy(decision.record, sizeof decision.record, "record-1");
    (void)cp_copy(decision.risk, sizeof decision.risk, "Test risk");
    return cp_obl_decide(settled(&set), &decision, profile, authority, &error);
}

static const char *finding(const CpOblResult *result)
{
    CpSink sink;
    CpJsonWriter w;
    memset(text_a, 0, SMALL_CAP);
    cp_sink_buffer(&sink, text_a, SMALL_CAP - 1U);
    cp_json_write_init_sink(&w, &sink);
    cp_obl_result_write(&w, NULL, &set, result);
    check((bool)(cp_json_write_finish(&w) && !cp_sink_overflowed(&sink)),
          "write a finding");
    check((bool)(cp_json_tree_parse(&tree, text_a, sink.len)
                 == CP_JSON_TREE_OK), "a finding is valid JSON");
    return text_a;
}

static bool has(const char *text, const char *part)
{
    return (bool)(strstr(text, part) != NULL);
}

/* ---- Tests ------------------------------------------------------------- */

static void test_rules(void)
{
    for (int i = 0; i < (int)CP_OBL_RULE_COUNT; ++i) {
        const CpOblRule *rule = cp_obl_rule((CpOblRuleId)i);
        check((bool)(rule != NULL && (int)rule->id == i
                     && cp_obl_rule_find(rule->name) == rule
                     && strncmp(rule->name, cp_obl_family_name(rule->family),
                                strlen(cp_obl_family_name(rule->family))) == 0
                     && rule->measures[0] != '\0'), "rule table");
    }
    check((bool)(cp_obl_rule(CP_OBL_RULE_COUNT) == NULL
                 && cp_obl_rule_find("no.rule") == NULL), "unknown rule");
    for (int i = 1; i < (int)CP_OBL_REASON_COUNT; ++i) {
        check((bool)(cp_obl_reason_name((CpOblReason)i)[0] != '\0'),
              "reason name");
    }
    for (int i = 0; i < (int)CP_OBL_BLOCK_COUNT; ++i) {
        check((bool)(cp_obl_block_name((CpOblBlock)i)[0] != '\0'),
              "block name");
    }
    static const CpOblQuantity quantities[CP_OBL_INPUT_COUNT] = {
        CP_OBL_CURRENT, CP_OBL_POWER, CP_OBL_TEMPERATURE, CP_OBL_LENGTH,
        CP_OBL_LENGTH
    };
    for (int i = 0; i < (int)CP_OBL_INPUT_COUNT; ++i) {
        check((bool)(cp_obl_input_quantity((CpOblInputKind)i)
                     == quantities[i]), "input quantity");
    }
}

/* Criterion: the five states. */
static void test_states(void)
{
    cp_obl_init(&set);
    CpOblStated limit = stated(CP_OBL_SOURCE_DATASHEET, false, MM(2),
                               "Data sheet X, page 12");
    uint32_t number = add(CP_OBL_DECOUPLING_PIN_DISTANCE, "VDD", &limit, 1U);
    CpOblMeasurement m = measured(MM(2));
    CpOblResult r = judge(number, NULL, NULL, &m);
    check((bool)(r.state == CP_OBL_PASS && r.advisory), "PASS at the limit");
    m = measured(MM(2) + 1);
    r = judge(number, NULL, NULL, &m);
    check((bool)(r.state == CP_OBL_FAIL && r.reason == CP_OBL_REASON_ABOVE_MAX),
          "FAIL one nanometre above");
    r = judge(number, NULL, NULL, NULL);
    check((bool)(r.state == CP_OBL_NOT_CHECKED
                 && r.reason == CP_OBL_REASON_NO_MEASUREMENT), "NOT CHECKED");
    m = measured(0);
    m.not_applicable = true;
    m.note = "The part has no supply pin.";
    r = judge(number, NULL, NULL, &m);
    check((bool)(r.state == CP_OBL_NOT_APPLICABLE && !r.has_value),
          "NOT APPLICABLE");
    check(decide(CP_OBL_DECISION_WAIVE, number, NULL, &engineer), "waive");
    r = judge(number, NULL, NULL, NULL);
    check((bool)(r.state == CP_OBL_WAIVED
                 && r.original == CP_OBL_NOT_CHECKED), "WAIVED");
    check(has(finding(&r), "\"without_waiver\":\"not_checked\""),
          "the finding shows the state without the waiver");
    m = measured(MM(3));
    r = judge(number, NULL, NULL, &m);
    check((bool)(r.state == CP_OBL_FAIL),
          "a waiver without a range does not cover a failure");
}

/* Nothing that is not a complete good measurement gives PASS. */
static void test_no_false_pass(void)
{
    cp_obl_init(&set);
    CpOblStated limit = stated(CP_OBL_SOURCE_DATASHEET, false, MM(2),
                               "Data sheet X, page 12");
    uint32_t number = add(CP_OBL_DECOUPLING_PIN_DISTANCE, "VDD", &limit, 1U);
    CpOblMeasurement bad[8];
    static const CpOblReason reasons[8] = {
        CP_OBL_REASON_NOTHING_EXAMINED, CP_OBL_REASON_OTHER_BOARD,
        CP_OBL_REASON_INCOMPLETE, CP_OBL_REASON_INCOMPLETE,
        CP_OBL_REASON_ESTIMATE_ONLY, CP_OBL_REASON_OBJECT_MISSING,
        CP_OBL_REASON_NO_VALUE, CP_OBL_REASON_NO_MEASUREMENT
    };
    for (size_t i = 0U; i < 8U; ++i) {
        bad[i] = measured(MM(1));
    }
    bad[0].examined = 0U;
    bad[1].board_hash = BOARD + 1U;
    bad[2].skipped = 1U;
    bad[3].incomplete = true;
    bad[4].estimate = true;
    bad[5].object_missing = true;
    bad[6].has_value = false;
    bad[7].ran = false;
    for (size_t i = 0U; i < 8U; ++i) {
        CpOblResult r = judge(number, NULL, NULL, &bad[i]);
        check((bool)(r.state == CP_OBL_NOT_CHECKED && r.reason == reasons[i]),
              cp_obl_reason_name(reasons[i]));
    }
    CpOblMeasurement m = measured(MM(1));
    m.kicad.verdict = CP_OBL_KICAD_VIOLATED;
    m.kicad.board_hash = BOARD;
    CpOblResult r = judge(number, NULL, NULL, &m);
    check((bool)(r.state == CP_OBL_FAIL
                 && r.reason == CP_OBL_REASON_KICAD_VIOLATION),
          "a KiCad violation wins over a good value");
    m.has_value = false;
    m.ran = false;
    r = judge(number, NULL, NULL, &m);
    check((bool)(r.state == CP_OBL_FAIL), "a KiCad violation without a value");
    m.kicad.board_hash = BOARD + 1U;
    r = judge(number, NULL, NULL, &m);
    check((bool)(r.state == CP_OBL_NOT_CHECKED),
          "a KiCad violation of another board says nothing");
}

/* Criterion: never invent a limit. */
static void test_open(void)
{
    cp_obl_init(&set);
    uint32_t number = add(CP_OBL_SWITCHING_LOOP_LENGTH, "SW", NULL, 0U);
    CpOblMeasurement m = measured(1);
    CpOblResult r = judge(number, &starter, NULL, &m);
    check((bool)(r.state == CP_OBL_NOT_CHECKED
                 && r.reason == CP_OBL_REASON_NO_LIMIT), "no limit");
    const char *text = finding(&r);
    check((bool)(has(text, "\"limit\":null")
                 && has(text, "No source gives a limit. Give a maximum in mm")),
          "the reply asks for a limit");
    CpOblStated guess = stated(CP_OBL_SOURCE_DATASHEET, false, MM(5), "TBD");
    check(!cp_obl_state_limit(&set, number, &guess, &error),
          "a limit without evidence");
    guess = stated(CP_OBL_SOURCE_PROFILE, false, MM(5), "Some profile, page 1");
    check(!cp_obl_state_limit(&set, number, &guess, &error),
          "a limit in the name of the profile");
    guess = stated(CP_OBL_SOURCE_CALCULATION, false, MM(5),
                   "Calculation loop-1");
    check(cp_obl_state_limit(&set, number, &guess, &error), "answer");
    r = judge(number, &starter, NULL, &m);
    check((bool)(r.state == CP_OBL_PASS && r.advisory),
          "an answer of an agent is advisory");
}

static void test_inputs(void)
{
    cp_obl_init(&set);
    CpOblStated limit = stated(CP_OBL_SOURCE_HANDOFF, false,
                               CP_OBL_SCALE / 100, "Handoff 7, rail 3V3");
    uint32_t number = add(CP_OBL_CURRENT_VOLTAGE_DROP, "+3V3", &limit, 1U);
    CpOblMeasurement m = measured(1000);
    CpOblResult r = judge(number, NULL, NULL, &m);
    check((bool)(r.reason == CP_OBL_REASON_NO_INPUT
                 && has(finding(&r), "The check needs the current in A")),
          "the reply asks for the current");
    CpOblInput input;
    memset(&input, 0, sizeof input);
    input.kind = CP_OBL_INPUT_CURRENT;
    input.source = CP_OBL_SOURCE_HANDOFF;
    input.value = 1500000;
    (void)cp_copy(input.evidence, sizeof input.evidence, "Handoff 7, rail 3V3");
    check(!cp_obl_state_input(&set, number, &input, &error),
          "an input without an operating case");
    (void)cp_copy(input.op_case, sizeof input.op_case, "full load");
    check(cp_obl_state_input(&set, number, &input, &error), "input");
    r = judge(number, NULL, NULL, &m);
    check((bool)(r.reason == CP_OBL_REASON_NO_INPUT
                 && has(finding(&r), "ambient")),
          "the reply asks for the temperature of the air");
    CpOblInput air = input;
    air.kind = CP_OBL_INPUT_AMBIENT;
    air.value = 60 * CP_OBL_SCALE;
    check(cp_obl_state_input(&set, number, &air, &error), "ambient");
    r = judge(number, NULL, NULL, &m);
    check((bool)(r.state == CP_OBL_PASS), "PASS with the input");
    input.kind = CP_OBL_INPUT_POWER;
    check(!cp_obl_state_input(&set, number, &input, &error),
          "an input that the rule does not use");
}

/* Evidence that is older than what it depends on never counts. */
static void test_outdated(void)
{
    cp_obl_init(&set);
    CpOblStated limit = stated(CP_OBL_SOURCE_DATASHEET, true, MM(1),
                               "Data sheet X, page 12");
    uint32_t number = add(CP_OBL_CRITICAL_SPACING, "CLK", &limit, 1U);
    const CpObligation *item = &set.items[0];
    CpOblMeasurement m = measured(MM(5));
    CpOblResult r = judge(number, NULL, NULL, &m);
    check((bool)(r.state == CP_OBL_PASS && r.kicad_missing), "no proof yet");
    m.basis = cp_obl_basis(&set, item);
    m.kicad.verdict = CP_OBL_KICAD_CLEAN;
    m.kicad.board_hash = BOARD;
    m.kicad.basis = cp_obl_proof_basis(&set, item, &r.choice);
    cp_obl_judge(&set, item, NULL, NULL, &m, BOARD, &r);
    check((bool)(r.state == CP_OBL_PASS && !r.kicad_missing), "proof");
    m.board_hash = BOARD + 1U;
    cp_obl_judge(&set, item, NULL, NULL, &m, BOARD + 1U, &r);
    check((bool)(r.state == CP_OBL_PASS && r.kicad_missing),
          "a proof does not move to another board");
    m.board_hash = BOARD;
    limit.limit.min = MM(2);
    check(cp_obl_state_limit(&set, number, &limit, &error), "new limit");
    cp_obl_judge(&set, item, NULL, NULL, &m, BOARD, &r);
    check((bool)(r.state == CP_OBL_PASS && r.kicad_missing),
          "a proof for the old limit");
    m.basis++;
    cp_obl_judge(&set, item, NULL, NULL, &m, BOARD, &r);
    check((bool)(r.state == CP_OBL_NOT_CHECKED && !r.has_value
                 && r.reason == CP_OBL_REASON_OTHER_BASIS), "other basis");
}

static void test_input_change(void)
{
    cp_obl_init(&set);
    CpOblStated limit = stated(CP_OBL_SOURCE_HANDOFF, false, 50000,
                               "Handoff 7, rail 3V3");
    uint32_t number = add(CP_OBL_CURRENT_DENSITY, "+3V3", &limit, 1U);
    CpOblInput input;
    memset(&input, 0, sizeof input);
    input.kind = CP_OBL_INPUT_CURRENT;
    input.source = CP_OBL_SOURCE_HANDOFF;
    input.value = MM(1);
    (void)cp_copy(input.evidence, sizeof input.evidence, "Handoff 7, rail 3V3");
    (void)cp_copy(input.op_case, sizeof input.op_case, "full load");
    check(cp_obl_state_input(&set, number, &input, &error), "1 A");
    CpOblMeasurement m = measured(10000);
    m.basis = cp_obl_basis(&set, &set.items[0]);
    CpOblResult r;
    cp_obl_judge(&set, &set.items[0], NULL, NULL, &m, BOARD, &r);
    check((bool)(r.state == CP_OBL_PASS), "density at 1 A");
    input.value = MM(10);
    check(cp_obl_state_input(&set, number, &input, &error), "10 A");
    cp_obl_judge(&set, &set.items[0], NULL, NULL, &m, BOARD, &r);
    check((bool)(r.state == CP_OBL_NOT_CHECKED
                 && r.reason == CP_OBL_REASON_OTHER_BASIS),
          "a drop at 1 A says nothing about 10 A");
}

static void test_error(void)
{
    cp_obl_init(&set);
    CpOblStated limit = stated(CP_OBL_SOURCE_DATASHEET, false, MM(1),
                               "Data sheet X, page 12");
    uint32_t number = add(CP_OBL_DECOUPLING_LOOP_INDUCTANCE, "VDD", &limit, 1U);
    static const struct {
        int64_t value;
        CpOblState state;
    } cases[] = {
        {920000, CP_OBL_PASS}, {920001, CP_OBL_NOT_CHECKED},
        {1080000, CP_OBL_NOT_CHECKED}, {1080001, CP_OBL_FAIL},
        {INT64_MAX, CP_OBL_FAIL}, {INT64_MIN, CP_OBL_PASS}
    };
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        CpOblMeasurement m = measured(cases[i].value);
        m.error = 80000;
        CpOblResult r = judge(number, NULL, NULL, &m);
        check((bool)(r.state == cases[i].state
                     && (r.state != CP_OBL_NOT_CHECKED
                         || r.reason == CP_OBL_REASON_UNDECIDED)),
              "the error of a calculated value");
    }
    CpOblMeasurement m = measured(1);
    m.outside_model = true;
    check((bool)(judge(number, NULL, NULL, &m).reason
                 == CP_OBL_REASON_OUTSIDE_MODEL), "outside the model");
    m.outside_model = false;
    m.error = -1;
    check((bool)(judge(number, NULL, NULL, &m).state == CP_OBL_NOT_CHECKED),
          "a negative error");
}

static void test_calculated_limit(void)
{
    cp_obl_init(&set);
    CpOblStated limit = stated(CP_OBL_SOURCE_CALCULATION, false, MM(2),
                               "Calculation width-1");
    CpOblBoardFacts facts;
    memset(&facts, 0, sizeof facts);
    facts.board_hash = BOARD;
    facts.stackup_hash = 9U;
    limit.stackup = 9U;
    uint32_t number = add(CP_OBL_MECHANICS_HEIGHT, "N", &limit, 1U);
    CpOblMeasurement m = measured(MM(1));
    check((bool)(judge(number, NULL, &facts, &m).state == CP_OBL_PASS),
          "calculated for this stackup");
    facts.stackup_hash = 10U;
    CpOblResult r = judge(number, NULL, &facts, &m);
    check((bool)(r.state == CP_OBL_NOT_CHECKED
                 && r.reason == CP_OBL_REASON_LIMIT_OUTDATED
                 && has(finding(&r), "Calculate it again")),
          "calculated for another stackup");
    check((bool)(judge(number, NULL, NULL, &m).reason
                 == CP_OBL_REASON_LIMIT_OUTDATED), "unknown stackup");
    limit.source = CP_OBL_SOURCE_DATASHEET;
    check(!cp_obl_state_limit(&set, number, &limit, &error),
          "a data sheet has no stackup");
}

/* Criterion: only an engineer can remove a mandatory obligation. */
static void test_decisions(void)
{
    cp_obl_init(&set);
    uint32_t number = add(CP_OBL_DECOUPLING_PIN_DISTANCE, "VDD", NULL, 0U);
    uint32_t light = add(CP_OBL_CRITICAL_LAYERS, "CLK", NULL, 0U);
    check(cp_obl_dispute(&set, number, "agent", "The part has a bulk capacitor",
                         &error), "dispute");
    check(cp_obl_active(&set, &set.items[0]), "a dispute removes nothing");
    check((bool)(!decide(CP_OBL_DECISION_REMOVE, number, NULL, NULL)
                 && error.status == CP_STATUS_GATE
                 && cp_text_is(error.reason, "engineer_required")),
          "an agent cannot remove a mandatory obligation");
    int only_accept = (int)CP_OBL_DECISION_ACCEPT;
    CpOblAuthority other = {&only_accept, signs, has_all};
    check(!decide(CP_OBL_DECISION_REMOVE, number, NULL, &other),
          "a signature for another act does not remove");
    check(!decide(CP_OBL_DECISION_WAIVE, number, NULL, NULL),
          "an agent cannot waive");
    check(!decide(CP_OBL_DECISION_ACCEPT, number, NULL, NULL),
          "an agent cannot accept");
    check(cp_obl_active(&set, &set.items[0]), "still in force");
    check(decide(CP_OBL_DECISION_REMOVE, light, NULL, NULL),
          "an agent can remove an optional one");
    check(!cp_obl_active(&set, &set.items[1]), "the optional one is gone");
    check(decide(CP_OBL_DECISION_REMOVE, number, NULL, &engineer),
          "an engineer removes");
    check(!cp_obl_active(&set, &set.items[0]), "removed");
    uint32_t again = add(CP_OBL_DECOUPLING_PIN_DISTANCE, "VDD", NULL, 0U);
    check((bool)(again == number && !cp_obl_active(&set, &set.items[0])),
          "a second recognition does not bring it back");
    check((bool)(cp_obl_verify(settled(&set), NULL, NULL) == 1U
                 && cp_obl_active(&set, &set.items[0])),
          "a removal without its proof has no effect");
    check(decide(CP_OBL_DECISION_REMOVE, number, NULL, &engineer), "again");
    CpOblStated limit = stated(CP_OBL_SOURCE_DATASHEET, false, MM(2),
                               "Data sheet X, page 12");
    check(cp_obl_state_limit(&set, number, &limit, &error), "change");
    check(cp_obl_active(&set, &set.items[0]),
          "a change ends the proof of the removal");
    check(cp_obl_restore(&set, number, &error), "restore");
}

static void test_waiver_range(void)
{
    cp_obl_init(&set);
    CpOblStated limit = stated(CP_OBL_SOURCE_DATASHEET, false, MM(2),
                               "Data sheet X, page 12");
    uint32_t number = add(CP_OBL_DECOUPLING_PIN_DISTANCE, "VDD", &limit, 1U);
    CpOblDecision waiver;
    memset(&waiver, 0, sizeof waiver);
    waiver.kind = CP_OBL_DECISION_WAIVE;
    waiver.number = number;
    waiver.has_accepted = true;
    waiver.accepted_high = MM(3);
    waiver.board_hash = BOARD;
    (void)cp_copy(waiver.by, sizeof waiver.by, "Test engineer");
    (void)cp_copy(waiver.reason, sizeof waiver.reason, "Tested on the bench");
    check(!cp_obl_decide(settled(&set), &waiver, NULL, &engineer, &error),
          "a waiver without a risk");
    (void)cp_copy(waiver.risk, sizeof waiver.risk, "More noise on the rail");
    check(!cp_obl_decide(settled(&set), &waiver, NULL, &engineer, &error),
          "a waiver without a signed record");
    (void)cp_copy(waiver.record, sizeof waiver.record, "record-2");
    check(cp_obl_decide(settled(&set), &waiver, NULL, &engineer, &error),
          "waiver");
    CpOblMeasurement m = measured(MM(3));
    check((bool)(judge(number, NULL, NULL, &m).state == CP_OBL_WAIVED),
          "the worst accepted value");
    m = measured(MM(3) + 1);
    check((bool)(judge(number, NULL, NULL, &m).state == CP_OBL_FAIL),
          "a worse value than the accepted one");
    m = measured(MM(3));
    CpOblResult r;
    m.board_hash = BOARD + 1U;
    m.basis = cp_obl_basis(&set, &set.items[0]);
    cp_obl_judge(&set, &set.items[0], NULL, NULL, &m, BOARD + 1U, &r);
    check((bool)(r.state == CP_OBL_FAIL), "a waiver ends with the board");
    check((bool)(cp_obl_verify(settled(&set), NULL, NULL) == 1U), "no proof");
    m = measured(MM(3));
    check((bool)(judge(number, NULL, NULL, &m).state == CP_OBL_FAIL),
          "a waiver without its proof has no effect");
    waiver.board_hash = 0U;
    check(!cp_obl_decide(settled(&set), &waiver, NULL, &engineer, &error),
          "a waiver without a board");
    waiver.board_hash = BOARD;
    (void)cp_copy(waiver.expires, sizeof waiver.expires, "soon");
    check(!cp_obl_decide(settled(&set), &waiver, NULL, &engineer, &error),
          "a waiver without a clear end");
}

/* O8: two sources disagree, with and without a data sheet. */
static void test_o8(void)
{
    cp_obl_init(&set);
    CpOblStated sheet = stated(CP_OBL_SOURCE_DATASHEET, false,
                               INT64_C(10) * CP_OBL_SCALE,
                               "Data sheet X, page 30");
    uint32_t with = add(CP_OBL_DECOUPLING_VALUE_RATIO, "VDDA", &sheet, 1U);
    uint32_t without = add(CP_OBL_DECOUPLING_VALUE_RATIO, "VDD", NULL, 0U);
    CpOblMeasurement m = measured(INT64_C(5) * CP_OBL_SCALE);
    CpOblResult r = judge(with, &starter, NULL, &m);
    check((bool)(r.state == CP_OBL_PASS
                 && r.choice.max_source == CP_OBL_SOURCE_DATASHEET
                 && r.choice.limit.max == INT64_C(10) * CP_OBL_SCALE
                 && r.choice.disagree && r.choice.view_count == 3U),
          "O8: the data sheet wins");
    r = judge(without, &starter, NULL, &m);
    check((bool)(r.state == CP_OBL_FAIL
                 && r.choice.max_source == CP_OBL_SOURCE_PROFILE
                 && r.choice.limit.max == INT64_C(2) * CP_OBL_SCALE
                 && r.choice.disagree && r.choice.view_count == 2U),
          "O8: the choice of the profile");
    const char *text = finding(&r);
    check((bool)(has(text, "Ott") && has(text, "Zheng")
                 && has(text, "\"used\":true") && has(text, "\"used\":false")
                 && has(text, "\"sources_disagree\":true")
                 && has(text, "\"choice_reason\":\"Values that are far")),
          "O8: the reply shows both sources and the choice");
    CpOblStated one = stated(CP_OBL_SOURCE_DATASHEET, false,
                             INT64_C(4) * CP_OBL_SCALE, "Data sheet Y, page 3");
    check(cp_obl_state_limit(&set, with, &one, &error), "second data sheet");
    r = judge(with, &starter, NULL, &m);
    check((bool)(r.state == CP_OBL_FAIL
                 && r.choice.limit.max == INT64_C(4) * CP_OBL_SCALE),
          "two data sheets must both be met");
}

/* The example of the specification: a 1.6 mm board with two layers. */
static void test_fit(void)
{
    cp_obl_init(&set);
    uint32_t number = add(CP_OBL_CRITICAL_CLOCK_EDGE_DISTANCE, "CLK", NULL, 0U);
    CpOblBoardFacts facts;
    memset(&facts, 0, sizeof facts);
    facts.board_hash = BOARD;
    CpOblMeasurement m = measured(MM(12));
    CpOblResult r = judge(number, &starter, &facts, &m);
    check((bool)(r.reason == CP_OBL_REASON_NO_PLANE_HEIGHT
                 && has(finding(&r), "Give the stackup")), "unknown height");
    facts.has_outline = true;
    facts.width = MM(50);
    facts.height = MM(40);
    facts.has_plane_height = true;
    facts.plane_height = 1530000;
    facts.copper_layers = 2U;
    r = judge(number, &starter, &facts, &m);
    check((bool)(r.state == CP_OBL_FAIL && r.choice.limit.min == 30600000
                 && r.fit.state == CP_OBL_FIT_IMPOSSIBLE
                 && r.fit.needed == 61200000 && r.fit.available == MM(40)
                 && r.fit.plane_height_max == MM(1)
                 && r.fit.profile_height == 250000
                 && r.fit.profile_needed == MM(5) && r.fit.more_layers),
          "20 heights do not fit");
    const char *text = finding(&r);
    check((bool)(has(text, "\"possible\":false")
                 && has(text, "at most 1 mm from the trace, for example with four copper layers")
                 && has(text, "0.25 mm, the rule needs 5 mm")
                 && has(text, "at least 61.2 mm")), "what would fit");
    facts.plane_height = 210000;
    facts.copper_layers = 4U;
    r = judge(number, &starter, &facts, &m);
    check((bool)(r.state == CP_OBL_PASS && r.fit.state == CP_OBL_FIT_POSSIBLE),
          "it fits on four layers");
    facts.plane_height = 3;
    m = measured(60);
    check((bool)(judge(number, &starter, &facts, &m).state == CP_OBL_PASS),
          "exactly 20 heights");
    CpOblStated part = stated(CP_OBL_SOURCE_DATASHEET, true, 1333333,
                              "Data sheet X, page 4");
    part.limit.scale = CP_OBL_PLANE_HEIGHTS;
    check(cp_obl_state_limit(&set, number, &part, &error), "a part of a height");
    m = measured(3);
    r = judge(number, &starter, &facts, &m);
    check((bool)(r.state == CP_OBL_FAIL && r.choice.limit.min == 4),
          "a minimum is rounded up");
    facts.board_hash = BOARD + 1U;
    check((bool)(judge(number, &starter, &facts, &m).reason
                 == CP_OBL_REASON_NO_PLANE_HEIGHT),
          "facts of another board are not used");
}

static CpOblBoardFacts facts_of(int64_t width, int64_t height, int64_t plane)
{
    CpOblBoardFacts facts;
    memset(&facts, 0, sizeof facts);
    facts.board_hash = BOARD;
    facts.has_outline = (bool)(width > 0);
    facts.width = width;
    facts.height = height;
    facts.has_plane_height = (bool)(plane > 0);
    facts.plane_height = plane;
    facts.copper_layers = 2U;
    return facts;
}

/* The largest number in a file, as a multiple of the plane height. */
#define HEIGHTS_MAX INT64_C(1000000000000000)

/* A distance between two objects needs the diagonal of the board, and a
 * distance to a plane needs its height. */
static void test_fit_kinds(void)
{
    static const struct {
        int64_t distance;
        int64_t width;
        int64_t height;
        CpOblFitState state;
    } cases[] = {
        {MM(50), MM(30), MM(40), CP_OBL_FIT_POSSIBLE},
        {MM(50) + 1, MM(30), MM(40), CP_OBL_FIT_IMPOSSIBLE},
        {MM(1), 1, 1, CP_OBL_FIT_IMPOSSIBLE},
        {MM(2500), MM(2000), MM(2000), CP_OBL_FIT_POSSIBLE},
        {MM(2829), MM(2000), MM(2000), CP_OBL_FIT_IMPOSSIBLE},
        {MM(50), MM(2000) + 1, MM(40), CP_OBL_FIT_UNKNOWN},
        {MM(50), MM(30), 0, CP_OBL_FIT_UNKNOWN}
    };
    CpOblMeasurement m = measured(MM(1));
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        cp_obl_init(&set);
        CpOblStated limit = stated(CP_OBL_SOURCE_DATASHEET, true,
                                   cases[i].distance, "Sheet, page 1");
        uint32_t number = add(CP_OBL_ISOLATION_CLEARANCE, "U1", &limit, 1U);
        CpOblBoardFacts facts = facts_of(cases[i].width, cases[i].height, 0);
        CpOblResult r = judge(number, NULL, &facts, &m);
        check((bool)(r.fit.state == cases[i].state
                     && r.fit.side_min == (r.fit.state == CP_OBL_FIT_IMPOSSIBLE
                                           ? cases[i].distance : 0)),
              "the diagonal");
    }
    cp_obl_init(&set);
    CpOblStated plane = stated(CP_OBL_SOURCE_HANDOFF, false, MM(1),
                               "Handoff 2");
    uint32_t number = add(CP_OBL_STACKUP_PLANE_DISTANCE, "F.Cu", &plane, 1U);
    CpOblBoardFacts facts = facts_of(MM(30), MM(40), 0);
    CpOblResult r = judge(number, NULL, &facts, &m);
    check((bool)(r.fit.state == CP_OBL_FIT_UNKNOWN), "no plane height");
    facts = facts_of(MM(30), MM(40), MM(1));
    r = judge(number, NULL, &facts, &m);
    check((bool)(r.fit.state == CP_OBL_FIT_POSSIBLE), "equal to the limit");
    facts = facts_of(MM(30), MM(40), MM(1) + 1);
    r = judge(number, NULL, &facts, &m);
    check((bool)(r.fit.state == CP_OBL_FIT_IMPOSSIBLE && r.fit.more_layers
                 && r.fit.plane_height_max == MM(1)
                 && has(finding(&r), "\"possible\":false")), "too far away");
    facts.copper_layers = 4U;
    r = judge(number, NULL, &facts, &m);
    check((bool)(!r.fit.more_layers), "four layers already");
    cp_obl_init(&set);
    CpOblStated many = stated(CP_OBL_SOURCE_DATASHEET, true, HEIGHTS_MAX,
                              "Sheet, page 3");
    facts.plane_height = MM(100);
    many.limit.scale = CP_OBL_PLANE_HEIGHTS;
    number = add(CP_OBL_CRITICAL_CLOCK_EDGE_DISTANCE, "CLK", &many, 1U);
    r = judge(number, NULL, &facts, &m);
    check((bool)(r.state == CP_OBL_NOT_CHECKED
                 && r.reason == CP_OBL_REASON_VALUE_OVERFLOW), "overflow");
}

static CpOblRelease release(const CpLayoutProfile *profile,
                            const CpOblAuthority *authority,
                            uint64_t design, int64_t value)
{
    CpOblRelease out;
    CpOblMeasurement m = measured(value);
    m.kicad.verdict = CP_OBL_KICAD_CLEAN;
    m.kicad.board_hash = BOARD;
    cp_obl_release_begin(&out, &set, profile, authority, design, BOARD);
    for (size_t i = 0U; i < set.count; ++i) {
        if (cp_obl_active(&set, &set.items[i])) {
            CpOblResult r = judge(set.items[i].number, profile, NULL, &m);
            cp_obl_release_add(&out, &set, &r);
        }
    }
    cp_obl_release_end(&out, &set, profile);
    return out;
}

static const char *summary(const CpOblRelease *out)
{
    CpSink sink;
    CpJsonWriter w;
    memset(text_a, 0, SMALL_CAP);
    cp_sink_buffer(&sink, text_a, SMALL_CAP - 1U);
    cp_json_write_init_sink(&w, &sink);
    cp_obl_release_write(&w, NULL, out);
    check(cp_json_write_finish(&w), "write a release");
    return text_a;
}

/* O5: release checks with a profile that no engineer adopted. */
static void test_o5(void)
{
    cp_obl_init(&set);
    (void)add(CP_OBL_OSCILLATOR_SIGNAL_DISTANCE, "XTAL", NULL, 0U);
    derive(DESIGN);
    CpOblRelease r = release(&confirmed, NULL, DESIGN, MM(8));
    check((bool)(r.passed == 1U && r.advisory && !r.approvable
                 && r.blocks[CP_OBL_BLOCK_PROFILE_NOT_ADOPTED] == 1U
                 && r.blocks[CP_OBL_BLOCK_PROFILE_UNCONFIRMED] == 0U),
          "O5: advisory and blocked");
    const char *text = summary(&r);
    check((bool)(has(text, "\"advisory\":true")
                 && has(text, "\"approvable\":false")
                 && has(text, "\"profile_not_adopted\"")), "O5: the reply");
    check((bool)(!decide(CP_OBL_DECISION_ADOPT, 0U, &confirmed, NULL)
                 && error.status == CP_STATUS_GATE),
          "O5: an agent cannot adopt");
    check(decide(CP_OBL_DECISION_ADOPT, 0U, &confirmed, &engineer), "adopt");
    r = release(&confirmed, &engineer, DESIGN, MM(8));
    check((bool)(!r.advisory && r.approvable), "O5: adopted");
    check((bool)(!release(&confirmed, NULL, DESIGN, MM(8)).approvable),
          "O5: adopted without a proof");
    check(!cp_profile_adopted(&confirmed, &set), "the proof ended");
    check((bool)(cp_obl_verify(settled(&set), &confirmed, &engineer) == 0U
                 && cp_profile_adopted(&confirmed, &set)), "the proof is back");
    derive(DESIGN + 1U);
    check(cp_profile_adopted(&confirmed, &set), "a profile has no design");
    derive(DESIGN);
    confirmed.hash++;
    check(!cp_profile_adopted(&confirmed, &set), "adopted other bytes");
    confirmed.hash--;
    set.decisions[0].proven = false;
    check(!cp_profile_adopted(&confirmed, &set), "a claim adopts nothing");
    confirmed.hash++;
    check((bool)(!release(&confirmed, NULL, DESIGN, MM(8)).approvable),
          "O5: other bytes");
    confirmed.hash--;
    r = release(&starter, &engineer, DESIGN, MM(8));
    check((bool)(!r.approvable
                 && r.blocks[CP_OBL_BLOCK_PROFILE_UNCONFIRMED] > 0U),
          "the starter profile has unconfirmed limits");
}

/* One bound of the handoff and one of the profile need both decisions. */
static void test_mixed_approval(void)
{
    CpProfileRule *rule = &confirmed.rules[CP_OBL_GENERAL_DISTANCE];
    CpProfileRule old = *rule;
    *rule = confirmed.rules[CP_OBL_OSCILLATOR_SIGNAL_DISTANCE];
    cp_obl_init(&set);
    CpOblStated limit = stated(CP_OBL_SOURCE_HANDOFF, false, MM(60),
                               "Handoff, note 4");
    uint32_t number = add(CP_OBL_GENERAL_DISTANCE, "T1", &limit, 1U);
    CpOblMeasurement m = measured(MM(8));
    CpOblResult r = judge(number, &confirmed, NULL, &m);
    check((bool)(r.state == CP_OBL_PASS && r.advisory
                 && r.choice.min_source == CP_OBL_SOURCE_PROFILE
                 && r.choice.max_source == CP_OBL_SOURCE_HANDOFF
                 && r.choice.reason == rule->reason), "mixed bounds");
    check(decide(CP_OBL_DECISION_ACCEPT, number, &confirmed, &engineer),
          "accept");
    check(judge(number, &confirmed, NULL, &m).advisory,
          "the profile also needs its decision");
    check(!judge(number, NULL, NULL, &m).advisory,
          "without a profile, only the handoff counts");
    check(decide(CP_OBL_DECISION_ADOPT, 0U, &confirmed, &engineer), "adopt");
    check(!judge(number, &confirmed, NULL, &m).advisory, "both decisions");
    *rule = old;
}

static void test_release_blocks(void)
{
    cp_obl_init(&set);
    CpOblRelease r = release(&confirmed, &engineer, DESIGN, MM(8));
    check((bool)(!r.approvable && r.blocks[CP_OBL_BLOCK_NOTHING_CHECKED] == 1U
                 && r.blocks[CP_OBL_BLOCK_NOT_DERIVED] == 1U),
          "an empty set never passes");
    (void)add(CP_OBL_OSCILLATOR_SIGNAL_DISTANCE, "XTAL", NULL, 0U);
    derive(DESIGN);
    check(decide(CP_OBL_DECISION_ADOPT, 0U, &confirmed, &engineer), "adopt");
    check((bool)(release(&confirmed, &engineer, DESIGN, MM(8)).approvable),
          "good release");
    check((bool)(!release(&confirmed, &engineer, DESIGN + 1U, MM(8)).approvable),
          "another design");
    r = release(&confirmed, &engineer, DESIGN, MM(7));
    check((bool)(!r.approvable && r.blocks[CP_OBL_BLOCK_FAILED] == 1U),
          "a failure blocks");
    CpOblMeasurement m = measured(MM(8));
    CpOblResult one = judge(1U, &confirmed, NULL, &m);
    cp_obl_release_begin(&r, &set, &confirmed, &engineer, DESIGN, BOARD + 1U);
    cp_obl_release_add(&r, &set, &one);
    cp_obl_release_end(&r, &set, &confirmed);
    check((bool)(!r.approvable && r.blocks[CP_OBL_BLOCK_RESULT_MISSING] == 1U),
          "a result of another board does not count");
    m.not_applicable = true;
    m.note = "No crystal on this board.";
    one = judge(1U, &confirmed, NULL, &m);
    cp_obl_release_begin(&r, &set, &confirmed, &engineer, DESIGN, BOARD);
    cp_obl_release_add(&r, &set, &one);
    cp_obl_release_add(&r, &set, &one);
    cp_obl_release_end(&r, &set, &confirmed);
    check((bool)(!r.approvable && r.not_applicable == 1U
                 && r.blocks[CP_OBL_BLOCK_NOT_APPLICABLE] == 1U),
          "a mandatory obligation does not drop out by itself");
    CpOblStated sheet = stated(CP_OBL_SOURCE_DATASHEET, true, MM(7),
                               "Data sheet X, page 9");
    check(cp_obl_state_limit(&set, 1U, &sheet, &error), "limit of an agent");
    r = release(&confirmed, &engineer, DESIGN, MM(8));
    check((bool)(!r.approvable
                 && r.blocks[CP_OBL_BLOCK_LIMIT_NOT_ACCEPTED] == 1U),
          "an agent cannot relax a limit by itself");
    check(decide(CP_OBL_DECISION_ACCEPT, 1U, &confirmed, &engineer), "accept");
    check((bool)(release(&confirmed, &engineer, DESIGN, MM(8)).approvable),
          "accepted limit");
    m.basis = cp_obl_basis(&set, &set.items[0]);
    cp_obl_judge(&set, &set.items[0], &confirmed, NULL, &m, BOARD, &one);
    cp_obl_release_begin(&r, &set, &confirmed, &engineer, DESIGN, BOARD);
    cp_obl_release_add(&r, &set, &one);
    cp_obl_release_end(&r, &set, &confirmed);
    check((bool)(one.state == CP_OBL_NOT_APPLICABLE && !r.approvable
                 && r.blocks[CP_OBL_BLOCK_NOT_APPLICABLE] == 1U),
          "an accepted limit does not accept that the rule does not apply");
    complete = false;
    r = release(&confirmed, &engineer, DESIGN, MM(8));
    complete = true;
    check((bool)(!r.approvable
                 && r.blocks[CP_OBL_BLOCK_DECISION_MISSING] == 1U),
          "a signed decision is not in the set");
}

static size_t store(const CpOblSet *from, char *text)
{
    CpSink sink;
    cp_sink_buffer(&sink, text, FILE_CAP - 1U);
    check(cp_obl_write(from, &sink), "write the file");
    text[sink.len] = '\0';
    return sink.len;
}

/* What an agent gives or takes back needs an engineer again. */
static void test_agent_changes(void)
{
    cp_obl_init(&set);
    CpOblStated limit = stated(CP_OBL_SOURCE_DATASHEET, true, MM(9),
                               "Data sheet X, page 9");
    uint32_t number = add(CP_OBL_CRITICAL_SPACING, "CLK", &limit, 1U);
    derive(DESIGN);
    check(decide(CP_OBL_DECISION_ADOPT, 0U, &confirmed, &engineer), "adopt");
    check(decide(CP_OBL_DECISION_ACCEPT, number, NULL, &engineer), "accept");
    check((bool)(release(&confirmed, &engineer, DESIGN, MM(9)).approvable),
          "accepted");
    CpOblMeasurement m = measured(MM(9));
    CpOblRelease r;
    cp_obl_release_begin(&r, &set, &confirmed, &engineer, DESIGN, BOARD);
    CpOblResult one = judge(number, &confirmed, NULL, &m);
    cp_obl_release_add(&r, &set, &one);
    cp_obl_release_end(&r, &set, &confirmed);
    check((bool)(!r.approvable
                 && r.blocks[CP_OBL_BLOCK_KICAD_PROOF_MISSING] == 1U),
          "a release needs the KiCad proof");
    check(cp_obl_withdraw_limit(&set, number, CP_OBL_SOURCE_DATASHEET,
                                "Data sheet X, page 9", &error), "take back");
    check((bool)(set.items[0].withdrawn && set.items[0].limit_count == 0U
                 && !set.decisions[1].proven), "the limit is gone");
    check(!cp_obl_withdraw_limit(&set, number, CP_OBL_SOURCE_DATASHEET,
                                 "Data sheet X, page 9", &error),
          "take back again");
}

static CpOblInput current(CpOblSourceKind source, int64_t value)
{
    CpOblInput input;
    memset(&input, 0, sizeof input);
    input.kind = CP_OBL_INPUT_CURRENT;
    input.source = source;
    input.value = value;
    (void)cp_copy(input.evidence, sizeof input.evidence, "Handoff 7");
    (void)cp_copy(input.op_case, sizeof input.op_case, "full load");
    return input;
}

/* One obligation of the design: a voltage drop with a limit and a current. */
typedef struct {
    CpOblObject object;
    CpOblStated limit;
    CpOblInput input;
    CpOblDraft draft;
} Design;

static void design(Design *d, CpOblOrigin origin)
{
    memset(d, 0, sizeof *d);
    d->object = net("+5V", CP_OBL_ROLE_SUBJECT);
    d->limit = stated(CP_OBL_SOURCE_DATASHEET, false, 50000,
                      "Data sheet U3, page 4");
    d->input = current(CP_OBL_SOURCE_HANDOFF, 1200000);
    d->draft.rule = CP_OBL_CURRENT_DENSITY;
    d->draft.origin = origin;
    d->draft.statement = "The path to U3 is wide.";
    d->draft.match = "Supply of U3, part A1";
    d->draft.objects = &d->object;
    d->draft.object_count = 1U;
    d->draft.limits = &d->limit;
    d->draft.limit_count = 1U;
    d->draft.inputs = &d->input;
    d->draft.input_count = 1U;
}

static bool readd(const Design *d)
{
    uint32_t number = 0U;
    return (bool)(cp_obl_add(&set, &d->draft, &number, &error)
                  && number == 1U && set.count == 1U);
}

/* Accept the obligation, and say if the signature is still for its content
 * after a round of the same design with this draft. */
static bool stays_accepted(const Design *d)
{
    signed_content = 0U;
    set.derived = DESIGN;
    check(decide(CP_OBL_DECISION_ACCEPT, 1U, NULL, &records), "accept");
    cp_obl_derive_begin(&set);
    check((bool)(!set.decisions[0].proven && readd(d)), "the same obligation");
    check(cp_obl_verify(&set, NULL, &records) == 1U, "no proof in a round");
    cp_obl_derived(&set, DESIGN);
    return (bool)(cp_obl_verify(&set, NULL, &records) == 0U);
}

/* A new recognition replaces what the old design gave. */
static void test_recognise_again(void)
{
    Design d;
    CpOblMeasurement m = measured(10000);
    cp_obl_init(&set);
    design(&d, CP_OBL_ORIGIN_ENGINE);
    check(readd(&d), "first recognition");
    uint32_t change = set.change;
    check((bool)(readd(&d) && set.change == change),
          "an equal draft changes nothing");
    check(stays_accepted(&d), "an equal draft in a round");
    d.input.value = 3000000;
    check((bool)(!stays_accepted(&d) && set.items[0].input_count == 1U
                 && cp_obl_input(&set, &set.items[0], CP_OBL_INPUT_CURRENT)
                         ->value == 3000000), "another current");
    d.draft.match = "Supply of U3, part B7";
    check((bool)(!stays_accepted(&d)
                 && cp_text_is(set.items[0].match, d.draft.match)),
          "another part");
    check(decide(CP_OBL_DECISION_REMOVE, 1U, NULL, &engineer), "remove");
    d.draft.match = "Supply of U3, part C9";
    check((bool)(readd(&d) && cp_obl_active(&set, &set.items[0])),
          "another part brings the obligation back");
    check(cp_obl_restore(&set, 1U, &error), "restore");
    d.draft.limit_count = 0U;
    check((bool)(!stays_accepted(&d) && set.items[0].limit_count == 0U
                 && set.items[0].withdrawn
                 && judge(1U, NULL, NULL, &m).advisory),
          "a limit of the old part ends");
    d.limit.source = CP_OBL_SOURCE_CALCULATION;
    check(cp_obl_state_limit(&set, 1U, &d.limit, &error), "of an agent");
    check((bool)(readd(&d) && set.items[0].limit_count == 1U),
          "the design does not drop a limit of an agent");
    check(cp_obl_withdraw_limit(&set, 1U, CP_OBL_SOURCE_CALCULATION,
                                d.limit.evidence, &error), "take back");
    d.draft.input_count = 0U;
    check((bool)(!stays_accepted(&d)
                 && judge(1U, &starter, NULL, &m).state == CP_OBL_NOT_CHECKED),
          "an input of the old design ends");
}

/* An agent and the design give the same obligation, in both orders. */
static void test_agent_and_design(void)
{
    Design agent;
    Design handoff;
    design(&agent, CP_OBL_ORIGIN_AGENT);
    agent.draft.statement = "Nothing important.";
    agent.draft.match = "Harmless";
    agent.limit = stated(CP_OBL_SOURCE_DATASHEET, false, 90000,
                         "Data sheet U9, page 1");
    agent.input.value = 1;
    design(&handoff, CP_OBL_ORIGIN_HANDOFF);
    for (int order = 0; order < 2; ++order) {
        cp_obl_init(&set);
        check(readd(order == 0 ? &agent : &handoff), "first");
        check(readd(order == 0 ? &handoff : &agent), "second");
        const CpObligation *item = &set.items[0];
        check((bool)(cp_text_is(item->statement, handoff.draft.statement)
                     && cp_text_is(item->match, handoff.draft.match)
                     && item->origin == CP_OBL_ORIGIN_HANDOFF
                     && item->limit_count == 2U && item->input_count == 2U
                     && cp_obl_input(&set, item, CP_OBL_INPUT_CURRENT)->value
                         == 1200000), "the design leads");
    }
    CpOblInput input = current(CP_OBL_SOURCE_DATASHEET, 7);
    check(cp_obl_state_input(&set, 1U, &input, &error), "better source");
    check((bool)(set.items[0].input_count == 2U
                 && cp_obl_input(&set, &set.items[0], CP_OBL_INPUT_CURRENT)
                         ->value == 7), "a better source of an agent");
    handoff.input.value = 3000000;
    check(!stays_accepted(&handoff),
          "a new current of the design needs the engineer again");
    handoff.draft.origin = CP_OBL_ORIGIN_ENGINE;
    handoff.draft.statement = "Of the engine";
    handoff.draft.match = "Of the engine";
    check((bool)(readd(&handoff) && set.items[0].input_count == 3U
                 && cp_text_is(set.items[0].statement,
                               "The path to U3 is wide.")
                 && cp_text_is(set.items[0].match, "Of the engine")),
          "the engine gives the match");
    handoff.draft.input_count = 2U;
    CpOblInput twice[2] = {handoff.input, handoff.input};
    handoff.draft.inputs = twice;
    check(!readd(&handoff), "one kind of input two times");
}

/* What the engine or the handoff does not give in a round has no effect. */
static void test_round(void)
{
    Design engine;
    Design handoff;
    CpOblMeasurement m = measured(40000);
    cp_obl_init(&set);
    design(&engine, CP_OBL_ORIGIN_ENGINE);
    engine.input = current(CP_OBL_SOURCE_CALCULATION, 3000000);
    design(&handoff, CP_OBL_ORIGIN_HANDOFF);
    handoff.limit = stated(CP_OBL_SOURCE_HANDOFF, false, 20000, "Handoff 7");
    handoff.input.value = 500000;
    cp_obl_derive_begin(&set);
    check((bool)(readd(&engine) && readd(&handoff)), "design A");
    cp_obl_derived(&set, DESIGN);
    check((bool)(judge(1U, NULL, NULL, &m).state == CP_OBL_PASS
                 && set.derived == DESIGN), "the data sheet of design A");
    size_t len = store(&set, text_a);
    check(cp_obl_load(&copy, text_a, len, &tree, &error), "load");
    check(copy.derived == 0U, "a file has no design");
    cp_obl_derive_begin(&copy);
    uint32_t number = 0U;
    check(cp_obl_add(&copy, &handoff.draft, &number, &error), "design B");
    cp_obl_derived(&copy, DESIGN + 1U);
    check((bool)(copy.items[0].limit_count == 1U
                 && copy.items[0].input_count == 1U), "after a load");
    check(decide(CP_OBL_DECISION_ACCEPT, 1U, NULL, &engineer), "accept");
    cp_obl_derive_begin(&set);
    check((bool)(set.derived == 0U && readd(&handoff)), "design B");
    cp_obl_derived(&set, DESIGN + 1U);
    CpOblResult r = judge(1U, NULL, NULL, &m);
    check((bool)(r.state == CP_OBL_FAIL && r.advisory
                 && r.choice.limit.max == 20000 && !set.decisions[0].proven),
          "the data sheet of design A has no effect");
    cp_obl_derive_begin(&set);
    check(readd(&engine), "design C");
    cp_obl_derived(&set, DESIGN + 2U);
    check((bool)(cp_obl_input(&set, &set.items[0], CP_OBL_INPUT_CURRENT)->value
                 == 3000000), "the current of the old handoff has no effect");
    check((bool)(readd(&engine) && set.derived == 0U), "outside a round");
    cp_obl_derived(&set, DESIGN);
    check(set.derived == 0U, "an end without a begin");
}

static bool accept_first(void)
{
    CpOblMeasurement m = measured(40000);
    signed_content = 0U;
    check(decide(CP_OBL_DECISION_ACCEPT, 1U, NULL, &records), "accept");
    return (bool)!judge(1U, NULL, NULL, &m).advisory;
}

/* The authority finds its signature for the content of today. */
static bool proven_again(void)
{
    CpOblMeasurement m = measured(40000);
    return (bool)(cp_obl_verify(settled(&set), NULL, &records) == 0U
                  && !judge(1U, NULL, NULL, &m).advisory);
}

/* The reasons of an engineer and the values of an agent can depend on a part in
 * another place, so each new design ends the decisions about an obligation. */
static void test_design_change(void)
{
    static const CpOblDecisionKind kinds[] = {
        CP_OBL_DECISION_ACCEPT, CP_OBL_DECISION_REMOVE
    };
    for (size_t i = 0U; i < sizeof kinds / sizeof kinds[0]; ++i) {
        Design d;
        cp_obl_init(&set);
        design(&d, CP_OBL_ORIGIN_HANDOFF);
        check(readd(&d), "outside a round");
        CpOblDecision early;
        memset(&early, 0, sizeof early);
        early.kind = kinds[i];
        early.number = 1U;
        (void)cp_copy(early.by, sizeof early.by, "Test engineer");
        (void)cp_copy(early.reason, sizeof early.reason, "Test reason");
        (void)cp_copy(early.record, sizeof early.record, "record-1");
        check((bool)(!cp_obl_decide(&set, &early, NULL, &engineer, &error)
                     && cp_text_is(error.reason, "not_derived")
                     && set.decision_count == 0U), "no design");
        check((bool)(!cp_obl_decide(&set, &early, NULL, NULL, &error)
                     && cp_text_is(error.reason, "engineer_required")),
              "no engineer");
        for (uint64_t round = 0U; round < 4U; ++round) {
            cp_obl_derive_begin(&set);
            check(readd(&d), "the same draft");
            cp_obl_derived(&set, DESIGN + (round / 2U));
            bool proven = (bool)(cp_obl_verify(&set, NULL, &records) == 0U);
            if (round == 0U) {
                signed_content = 0U;
                check(decide(kinds[i], 1U, NULL, &records), "decided");
            } else {
                check((bool)(proven == (round == 1U)),
                      round == 1U ? "the same design" : "a new design");
            }
            check((bool)(cp_obl_active(&set, &set.items[0])
                         == (kinds[i] == CP_OBL_DECISION_ACCEPT
                             || round > 1U)), "in force again");
        }
        cp_obl_derive_begin(&set);
        check(readd(&d), "the first design again");
        cp_obl_derived(&set, DESIGN);
        check((bool)(cp_obl_verify(&set, NULL, &records) == 0U && readd(&d)
                     && !set.decisions[0].proven
                     && cp_obl_verify(&set, NULL, &records) == 1U),
              "a draft outside a round");
    }
}

/* A signature is for one kind of decision here. */
static bool signs_kind(void *context, const CpOblAct *act)
{
    return (bool)(act->decision->kind == *(const CpOblDecisionKind *)context);
}

static void test_removed_acceptance(void)
{
    static CpOblDecisionKind kind = CP_OBL_DECISION_ACCEPT;
    static const CpOblAuthority one = {&kind, signs_kind, has_all};
    Design d;
    cp_obl_init(&set);
    design(&d, CP_OBL_ORIGIN_HANDOFF);
    check(readd(&d), "one obligation");
    check(decide(CP_OBL_DECISION_ACCEPT, 1U, NULL, &one), "accept");
    check(cp_obl_verify(&set, NULL, NULL) == 1U, "the acceptance is open");
    kind = CP_OBL_DECISION_REMOVE;
    check(decide(CP_OBL_DECISION_REMOVE, 1U, NULL, &one), "remove");
    check((bool)(cp_obl_verify(&set, NULL, &one) == 0U
                 && set.decision_count == 2U),
          "a removed obligation needs no acceptance");
    check(cp_obl_verify(&set, NULL, NULL) == 2U, "both are open");
    set.items[0].mandatory = false;
    check((bool)(!cp_obl_active(&set, &set.items[0])
                 && cp_obl_verify(&set, NULL, NULL) == 1U),
          "a changed file does not hide the acceptance");
}

/* The engine gives an obligation without a limit, and an agent gives the limit.
 * Then the part changes, and the engine does not know the new one. */
static void test_part_unknown(void)
{
    Design d;
    CpOblMeasurement m = measured(40000);
    uint64_t same = 1U;
    cp_obl_init(&set);
    design(&d, CP_OBL_ORIGIN_ENGINE);
    CpOblStated limit = d.limit;
    d.draft.limit_count = 0U;
    d.draft.input_count = 0U;
    cp_obl_derive_begin(&set);
    check(readd(&d), "the engine knows the part");
    cp_obl_derived(&set, DESIGN);
    check(cp_obl_state_limit(&set, 1U, &limit, &error), "of the agent");
    check(cp_obl_state_input(&set, 1U, &d.input, &error), "of the agent");
    check(accept_first(), "accepted");
    cp_obl_derive_begin(&set);
    check(readd(&d), "the same design");
    cp_obl_derived(&set, DESIGN);
    check((bool)(judge(1U, NULL, NULL, &m).advisory && proven_again()),
          "it stays accepted");
    cp_obl_derive_begin(&set);
    check(cp_obl_derive_identity(&set, 1U, &same, 1U, &error), "same part");
    cp_obl_derived(&set, DESIGN + 1U);
    check(cp_obl_verify(settled(&set), NULL, &records) == 1U, "other content");
    CpOblRelease r = release(NULL, &records, DESIGN + 1U, 40000);
    check((bool)(judge(1U, NULL, NULL, &m).advisory && !r.approvable
                 && set.items[0].withdrawn && !set.items[0].matched
                 && set.items[0].origin == CP_OBL_ORIGIN_AGENT),
          "the engine does not give it any more");
    check(accept_first(), "accepted as one of an agent");
    derive(DESIGN + 1U);
    check((bool)(judge(1U, NULL, NULL, &m).advisory && proven_again()),
          "it stays accepted");
    cp_obl_derive_begin(&set);
    check((bool)(readd(&d) && judge(1U, NULL, NULL, &m).advisory),
          "the engine gives it again");
}

/* The handoff leaves, and the engine still gives the obligation. */
static void test_handoff_leaves(void)
{
    Design engine;
    Design handoff;
    cp_obl_init(&set);
    design(&engine, CP_OBL_ORIGIN_ENGINE);
    engine.draft.limit_count = 0U;
    design(&handoff, CP_OBL_ORIGIN_HANDOFF);
    handoff.draft.limit_count = 0U;
    handoff.draft.input_count = 0U;
    cp_obl_derive_begin(&set);
    check((bool)(readd(&handoff) && readd(&engine)), "both");
    cp_obl_derived(&set, DESIGN);
    check(cp_obl_state_limit(&set, 1U, &engine.limit, &error), "limit");
    check(accept_first(), "accepted");
    cp_obl_derive_begin(&set);
    check(readd(&engine), "engine only");
    cp_obl_derived(&set, DESIGN + 1U);
    check((bool)(!set.decisions[0].proven && set.items[0].matched
                 && set.items[0].origin == CP_OBL_ORIGIN_ENGINE),
          "the handoff left");
}

/* An obligation that only an agent gave, for a part that changes. */
static void test_part_of_agent(void)
{
    Design d;
    CpOblMeasurement m = measured(40000);
    uint64_t other = 2U;
    cp_obl_init(&set);
    design(&d, CP_OBL_ORIGIN_AGENT);
    check(readd(&d), "of an agent");
    derive(DESIGN);
    check(accept_first(), "accepted");
    uint64_t basis = cp_obl_basis(&set, &set.items[0]);
    derive(DESIGN);
    check((bool)(judge(1U, NULL, NULL, &m).advisory && proven_again()),
          "the same part");
    check((bool)(!cp_obl_derive_identity(&set, 1U, &other, 2U, &error)
                 && !cp_obl_derive_identity(&set, 1U, NULL, 1U, &error)
                 && !cp_obl_derive_identity(&set, 9U, &other, 1U, &error)),
          "wrong requests");
    cp_obl_derive_begin(&set);
    check(cp_obl_derive_identity(&set, 1U, &other, 1U, &error), "other part");
    cp_obl_derived(&set, DESIGN + 1U);
    check((bool)(judge(1U, NULL, NULL, &m).advisory
                 && cp_obl_verify(settled(&set), NULL, &records) == 1U
                 && basis != cp_obl_basis(&set, &set.items[0])),
          "another part ends the acceptance and the old value");
    check((bool)(accept_first() && set.items[0].origin == CP_OBL_ORIGIN_AGENT
                 && !set.items[0].withdrawn), "accepted again");
    size_t len = store(&set, text_a);
    check((bool)(cp_obl_load(&copy, text_a, len, &tree, &error)
                 && copy.objects[0].identity == 2U), "the file keeps it");
    d.object.identity = 3U;
    check((bool)(readd(&d) && judge(1U, NULL, NULL, &m).advisory),
          "a draft with another part");
    cp_obl_derive_begin(&set);
    cp_obl_derived(&set, DESIGN + 2U);
    check((bool)(set.objects[0].identity == 0U && !accept_first()),
          "nobody can accept a part that is not known");
}

/* A board with the largest number of obligations and decisions. */
static void test_large(uint32_t start)
{
    char name[CP_OBL_ID_CAP];
    bool ok = true;
    cp_obl_init(&set);
    for (uint32_t i = 1U; ok && i <= (uint32_t)CP_OBL_MAX_OBLIGATIONS; ++i) {
        ok = (bool)(cp_obl_id(start + i, name, sizeof name)
                    && add(CP_OBL_HEAT_PAD_VIAS, name, NULL, 0U) == i
                    && decide(CP_OBL_DECISION_ACCEPT, i, NULL, &engineer));
    }
    check((bool)(ok && cp_obl_id(start + 9000U, name, sizeof name)
                 && add(CP_OBL_HEAT_PAD_VIAS, name, NULL, 0U) == 9000U),
          "find one of many");
    CpOblObject object = net("one more", CP_OBL_ROLE_SUBJECT);
    CpOblDraft draft;
    uint32_t number = 0U;
    memset(&draft, 0, sizeof draft);
    draft.rule = CP_OBL_HEAT_PAD_VIAS;
    draft.statement = "Statement";
    draft.match = "Match";
    draft.objects = &object;
    draft.object_count = 1U;
    check(!cp_obl_add(&set, &draft, &number, &error), "one too many");
    check((bool)(decide(CP_OBL_DECISION_REMOVE, 5U, NULL, &engineer)
                 && decide(CP_OBL_DECISION_WAIVE, 5U, NULL, &engineer)
                 && decide(CP_OBL_DECISION_REMOVE, 9U, NULL, &engineer)),
          "remove two");
    check((bool)(cp_obl_restore(&set, 5U, &error)
                 && cp_obl_active(&set, &set.items[4])
                 && !cp_obl_active(&set, &set.items[8])
                 && set.decision_count == set.count + 1U), "restore one");
    check((bool)(decide(CP_OBL_DECISION_WAIVE, 5U, NULL, &engineer)
                 && set.decision_count == set.count + 2U
                 && decide(CP_OBL_DECISION_REMOVE, 9U, NULL, &engineer)
                 && set.decision_count == set.count + 2U), "decide again");
    check((bool)(cp_obl_restore(&set, 5U, &error)
                 && cp_obl_restore(&set, 9U, &error)), "restore both");
    check((bool)(release(NULL, &engineer, DESIGN, MM(1)).not_checked
                 == (size_t)CP_OBL_MAX_OBLIGATIONS), "judge all");
}

static void test_board_hash(void)
{
    uint64_t hash = cp_obl_board_hash(BOARD, 1U);
    check((bool)(hash != 0U && hash == cp_obl_board_hash(BOARD, 1U)
                 && hash != cp_obl_board_hash(BOARD, 2U)
                 && hash != cp_obl_board_hash(1U, BOARD)),
          "the settings are a part of the board");
}

/* A wrong limit of the design does not come back with each recognition. */
static void test_withdrawn_design_limit(void)
{
    Design d;
    cp_obl_init(&set);
    design(&d, CP_OBL_ORIGIN_ENGINE);
    check(readd(&d), "first");
    check(cp_obl_withdraw_limit(&set, 1U, d.limit.source, d.limit.evidence,
                                &error), "take back");
    CpOblMeasurement m = measured(1);
    check((bool)(judge(1U, NULL, NULL, &m).reason == CP_OBL_REASON_NO_LIMIT),
          "it is not used");
    check((bool)(stays_accepted(&d)
                 && judge(1U, NULL, NULL, &m).reason
                     == CP_OBL_REASON_NO_LIMIT), "it does not come back");
    size_t len = store(&set, text_a);
    check((bool)(cp_obl_load(&copy, text_a, len, &tree, &error)
                 && copy.limits[0].withdrawn), "the file keeps the mark");
    CpOblStated other = stated(CP_OBL_SOURCE_DATASHEET, false, 70000,
                               "Data sheet U3, page 9");
    check(cp_obl_state_limit(&set, 1U, &other, &error), "the correct page");
    CpOblResult second = judge(1U, NULL, NULL, &m);
    check((bool)(second.choice.view_count == 1U
                 && second.choice.limit.max == 70000),
          "only the correct page counts");
    check(cp_obl_withdraw_limit(&set, 1U, other.source, other.evidence, &error),
          "take back");
    d.limit.limit.max = 60000;
    check((bool)(!stays_accepted(&d) && judge(1U, NULL, NULL, &m).state
                 == CP_OBL_PASS), "another limit counts");
    CpOblStated wide = d.limit;
    wide.limit.max = 90000;
    check(cp_obl_state_limit(&set, 1U, &wide, &error), "of an agent");
    CpOblResult r = judge(1U, NULL, NULL, &m);
    check((bool)(r.choice.limit.max == 60000 && r.choice.view_count == 2U),
          "an agent does not replace a limit of the design");
}

static void test_absent(void)
{
    cp_obl_init(&set);
    CpOblStated limit = stated(CP_OBL_SOURCE_DATASHEET, false, MM(2),
                               "Data sheet X, page 12");
    uint32_t number = add(CP_OBL_DECOUPLING_OWN_GROUND_VIA, "VDD", &limit, 1U);
    CpOblMeasurement m = measured(0);
    m.absent = true;
    m.note = "The capacitor has no ground via.";
    CpOblResult r = judge(number, NULL, NULL, &m);
    check((bool)(r.state == CP_OBL_FAIL && !r.has_value
                 && r.reason == CP_OBL_REASON_ABSENT
                 && has(finding(&r), "no ground via")), "no via");
    CpOblDecision waiver;
    memset(&waiver, 0, sizeof waiver);
    waiver.kind = CP_OBL_DECISION_WAIVE;
    waiver.number = number;
    waiver.board_hash = BOARD;
    waiver.has_accepted = true;
    waiver.accepted_high = MM(5);
    (void)cp_copy(waiver.by, sizeof waiver.by, "Test engineer");
    (void)cp_copy(waiver.reason, sizeof waiver.reason, "Tested");
    (void)cp_copy(waiver.risk, sizeof waiver.risk, "Noise");
    (void)cp_copy(waiver.record, sizeof waiver.record, "record-3");
    check(cp_obl_decide(settled(&set), &waiver, NULL, &engineer, &error),
          "waive");
    check((bool)(judge(number, NULL, NULL, &m).state == CP_OBL_FAIL),
          "a range does not cover an absent via");
    waiver.accepts_absent = true;
    check(!cp_obl_decide(settled(&set), &waiver, NULL, &engineer, &error),
          "a range and something absent");
    waiver.has_accepted = false;
    check(cp_obl_decide(settled(&set), &waiver, NULL, &engineer, &error),
          "absent");
    check((bool)(judge(number, NULL, NULL, &m).state == CP_OBL_WAIVED),
          "the engineer accepts the absent via");
    size_t len = store(&set, text_a);
    check((bool)(cp_obl_load(&copy, text_a, len, &tree, &error)
                 && copy.decisions[0].accepts_absent), "the file keeps it");
    CpOblMeasurement value = measured(MM(3));
    check((bool)(judge(number, NULL, NULL, &value).state == CP_OBL_FAIL
                 && judge(number, NULL, NULL, NULL).state
                     == CP_OBL_NOT_CHECKED), "it covers nothing else");
    waiver.accepts_absent = false;
    check(cp_obl_decide(settled(&set), &waiver, NULL, &engineer, &error),
          "no check");
    check((bool)(judge(number, NULL, NULL, &m).state == CP_OBL_FAIL),
          "a missing check is not an absent via");
    waiver.has_accepted = true;
    check(cp_obl_decide(settled(&set), &waiver, NULL, &engineer, &error),
          "a range");
    m = measured(MM(3));
    check((bool)(judge(number, NULL, NULL, &m).state == CP_OBL_WAIVED),
          "in the range");
    for (int i = 0; i < 5; ++i) {
        CpOblMeasurement part = m;
        part.skipped = i == 0 ? 1U : 0U;
        part.object_missing = (bool)(i == 1);
        part.incomplete = (bool)(i == 2);
        part.estimate = (bool)(i == 3);
        part.outside_model = (bool)(i == 4);
        check((bool)(judge(number, NULL, NULL, &part).state != CP_OBL_WAIVED),
              "a worse value is possible");
    }
    m.kicad.verdict = CP_OBL_KICAD_VIOLATED;
    m.kicad.board_hash = BOARD;
    check((bool)(judge(number, NULL, NULL, &m).state == CP_OBL_FAIL),
          "a waiver does not cover a KiCad violation");
}

/* A board on which nothing can violate the rule passes, but only that board. */
static void test_none_found(void)
{
    CpOblStated limit = stated(CP_OBL_SOURCE_DATASHEET, false, MM(2),
                               "Data sheet X, page 12");
    cp_obl_init(&set);
    uint32_t number = add(CP_OBL_RETURN_GROUND_VIA_DISTANCE, "CLK", &limit, 1U);
    uint32_t width = add(CP_OBL_DECOUPLING_PIN_DISTANCE, "VDD", &limit, 1U);
    uint32_t open = add(CP_OBL_RETURN_GROUND_VIA_DISTANCE, "RST", NULL, 0U);
    CpOblMeasurement m = measured(0);
    m.has_value = false;
    m.none_found = true;
    check((bool)(judge(number, NULL, NULL, &m).reason
                 == CP_OBL_REASON_NO_VALUE), "it needs a note");
    m.note = "The trace stays on one layer.";
    CpOblResult r = judge(number, NULL, NULL, &m);
    check((bool)(r.state == CP_OBL_PASS && !r.has_value
                 && has(finding(&r), "\"none_found\":true")), "one layer");
    check((bool)(judge(width, NULL, NULL, &m).reason == CP_OBL_REASON_NO_VALUE),
          "a rule that always needs a value");
    check((bool)(judge(open, NULL, NULL, &m).reason == CP_OBL_REASON_NO_LIMIT),
          "a limit is necessary");
    limit = stated(CP_OBL_SOURCE_DATASHEET, true, MM(3), "Data sheet X");
    uint32_t space = add(CP_OBL_CRITICAL_SPACING, "CLK", &limit, 1U);
    check((bool)(judge(space, NULL, NULL, &m).state == CP_OBL_PASS),
          "no other signal");
    CpOblMeasurement other = m;
    other.examined = 0U;
    check((bool)(judge(number, NULL, NULL, &other).state
                 == CP_OBL_NOT_CHECKED), "it searched nothing");
    other = m;
    other.skipped = 1U;
    check((bool)(judge(number, NULL, NULL, &other).state
                 == CP_OBL_NOT_CHECKED), "it skipped something");
    other = m;
    other.absent = true;
    check((bool)(judge(number, NULL, NULL, &other).state
                 == CP_OBL_NOT_CHECKED), "none and absent");
    other = m;
    other.has_value = true;
    check((bool)(judge(number, NULL, NULL, &other).state
                 == CP_OBL_NOT_CHECKED), "none and a value");
    other = m;
    other.board_hash = BOARD + 1U;
    check((bool)(judge(number, NULL, NULL, &other).reason
                 == CP_OBL_REASON_OTHER_BOARD), "another board");
    other = m;
    other.kicad.verdict = CP_OBL_KICAD_VIOLATED;
    other.kicad.board_hash = BOARD;
    check((bool)(judge(number, NULL, NULL, &other).state == CP_OBL_FAIL),
          "KiCad found a violation");
}

/* A release does not count a result for another profile. */
static void test_other_profile(void)
{
    CpOblRelease r;
    CpOblMeasurement m = measured(MM(8));
    cp_obl_init(&set);
    uint32_t number = add(CP_OBL_OSCILLATOR_SIGNAL_DISTANCE, "XTAL", NULL, 0U);
    cp_obl_release_begin(&r, &set, &confirmed, NULL, DESIGN, BOARD);
    CpOblResult one = judge(number, &starter, NULL, &m);
    cp_obl_release_add(&r, &set, &one);
    check((bool)(one.state == CP_OBL_PASS && r.passed == 0U), "other profile");
    one = judge(number, &confirmed, NULL, &m);
    cp_obl_release_add(&r, &set, &one);
    check(r.passed == 1U, "this profile");
}

/* A waiver ends when another profile gives another limit. */
static void test_waiver_profile(void)
{
    CpOblDecision waiver;
    CpOblMeasurement m = measured(MM(3));
    cp_obl_init(&set);
    uint32_t number = add(CP_OBL_OSCILLATOR_SIGNAL_DISTANCE, "XTAL", NULL, 0U);
    memset(&waiver, 0, sizeof waiver);
    waiver.kind = CP_OBL_DECISION_WAIVE;
    waiver.number = number;
    waiver.board_hash = BOARD;
    waiver.profile_hash = confirmed.hash;
    waiver.has_accepted = true;
    waiver.accepted_low = MM(3);
    waiver.accepted_high = MM(3);
    (void)cp_copy(waiver.by, sizeof waiver.by, "Test engineer");
    (void)cp_copy(waiver.reason, sizeof waiver.reason, "Tested");
    (void)cp_copy(waiver.risk, sizeof waiver.risk, "Noise");
    (void)cp_copy(waiver.record, sizeof waiver.record, "record-4");
    check(cp_obl_decide(settled(&set), &waiver, &confirmed, &engineer, &error), "waive");
    check((bool)(judge(number, &confirmed, NULL, &m).state == CP_OBL_WAIVED),
          "the profile of the waiver");
    check((bool)(judge(number, &starter, NULL, &m).state == CP_OBL_FAIL),
          "another profile");
    size_t len = store(&set, text_a);
    check((bool)(cp_obl_load(&copy, text_a, len, &tree, &error)
                 && copy.decisions[0].profile_hash == confirmed.hash),
          "the file keeps the profile");
    waiver.kind = CP_OBL_DECISION_ACCEPT;
    waiver.has_accepted = false;
    waiver.board_hash = 0U;
    check(!cp_obl_decide(settled(&set), &waiver, &confirmed, &engineer, &error),
          "only a waiver has a profile");
}

static void test_person_check(void)
{
    Design d;
    uint32_t first = 0U;
    uint32_t second = 0U;
    uint32_t again = 0U;
    cp_obl_init(&set);
    design(&d, CP_OBL_ORIGIN_HANDOFF);
    d.draft.rule = CP_OBL_GENERAL_PERSON_CHECK;
    d.draft.input_count = 0U;
    d.limit = stated(CP_OBL_SOURCE_HANDOFF, false, 0, "Handoff 7, item 3");
    d.draft.statement = "Measure the ripple at full load.";
    check(cp_obl_add(&set, &d.draft, &first, &error), "ripple");
    d.draft.statement = "Measure the overshoot at the start.";
    check(cp_obl_add(&set, &d.draft, &second, &error), "overshoot");
    check((bool)(first != second && cp_obl_add(&set, &d.draft, &again, &error)
                 && again == second && set.count == 2U),
          "each statement is a check of its own");
    check((bool)(judge(second, NULL, NULL, NULL).state == CP_OBL_NOT_CHECKED),
          "nobody checked it");
}

static void test_file(void)
{
    cp_obl_init(&set);
    CpOblStated limits[2];
    limits[0] = stated(CP_OBL_SOURCE_DATASHEET, false, 1234567,
                       "Data sheet \"X\", page 12");
    limits[1] = stated(CP_OBL_SOURCE_CALCULATION, false, MM(3), "Calc 1");
    limits[1].stackup = UINT64_C(0xfedcba9876543210);
    CpOblObject objects[3];
    memset(objects, 0, sizeof objects);
    objects[0].kind = CP_OBL_OBJECT_PIN;
    (void)cp_copy(objects[0].uuid, sizeof objects[0].uuid, uuid_a);
    (void)cp_copy(objects[0].pin, sizeof objects[0].pin, "1");
    objects[0].name = "C12.1";
    objects[1].kind = CP_OBL_OBJECT_SYMBOL_PIN;
    objects[1].role = CP_OBL_ROLE_SERVES;
    objects[1].path = sheet_path;
    (void)cp_copy(objects[1].pin, sizeof objects[1].pin, "7");
    objects[2] = net("/power/GND", CP_OBL_ROLE_REFERENCE);
    CpOblDraft draft;
    memset(&draft, 0, sizeof draft);
    draft.rule = CP_OBL_DECOUPLING_PIN_DISTANCE;
    draft.statement = "C12 is near U3.7.";
    draft.match = "Capacitor on a supply pin";
    draft.objects = objects;
    draft.object_count = 3U;
    draft.limits = limits;
    draft.limit_count = 2U;
    uint32_t first = 0U;
    uint32_t second = 0U;
    check(cp_obl_add(&set, &draft, &first, &error), "pin on a sheet");
    objects[1].path = other_path;
    check((bool)(cp_obl_add(&set, &draft, &second, &error)
                 && second != first), "the same symbol on the second sheet");
    CpOblInput input = current(CP_OBL_SOURCE_HANDOFF, 1200000);
    draft.rule = CP_OBL_CURRENT_DENSITY;
    draft.origin = CP_OBL_ORIGIN_HANDOFF;
    draft.objects = &objects[2];
    objects[2].role = CP_OBL_ROLE_SUBJECT;
    draft.object_count = 1U;
    draft.limit_count = 0U;
    draft.inputs = &input;
    draft.input_count = 1U;
    uint32_t third = 0U;
    check(cp_obl_add(&set, &draft, &third, &error), "current density");
    check(cp_obl_state_input(&set, third, &input, &error), "of an agent");
    check(cp_obl_dispute(&set, 1U, "agent", "Wrong part", &error), "dispute");
    check(decide(CP_OBL_DECISION_REMOVE, 1U, NULL, &engineer), "remove");
    check(decide(CP_OBL_DECISION_WAIVE, 2U, NULL, &engineer), "waive");
    check(decide(CP_OBL_DECISION_ADOPT, 0U, &confirmed, &engineer), "adopt");
    size_t len = store(&set, text_a);
    check((bool)(has(text_a, uuid_a) && has(text_a, other_path)
                 && !has(text_a, "\"state\"")), "the file has the UUIDs");
    check(cp_obl_load(&copy, text_a, len, &tree, &error), "load");
    check((bool)(copy.count == 3U && copy.items[2].input_count == 2U && cp_obl_active(&copy, &copy.items[0])
                 && !cp_profile_adopted(&confirmed, &copy)),
          "a decision of a file is only a claim");
    check((bool)(cp_obl_verify(settled(&copy), &confirmed, &engineer) == 0U
                 && !cp_obl_active(&copy, &copy.items[0])
                 && cp_profile_adopted(&confirmed, &copy)), "proven again");
    size_t again = store(&copy, text_b);
    check((bool)(again == len && memcmp(text_a, text_b, len) == 0),
          "write, read and write gives the same bytes");
}

/* The order of the data sheet is part of the obligation. */
static void test_rank(void)
{
    CpOblObject list[3] = {net("C_SMALL", CP_OBL_ROLE_SUBJECT),
                           net("C_LARGE", CP_OBL_ROLE_SUBJECT),
                           net("Pin", CP_OBL_ROLE_SERVES)};
    CpOblDraft draft;
    uint32_t first = 0U;
    uint32_t second = 0U;
    cp_obl_init(&set);
    memset(&draft, 0, sizeof draft);
    draft.rule = CP_OBL_DECOUPLING_VALUE_ORDER;
    draft.origin = CP_OBL_ORIGIN_AGENT;
    draft.statement = "Small capacitors are nearest to the pin.";
    draft.match = "Test circuit";
    draft.objects = list;
    draft.object_count = 3U;
    check(!cp_obl_add(&set, &draft, &first, &error), "an order without ranks");
    list[0].rank = 1U;
    check(!cp_obl_add(&set, &draft, &first, &error), "half an order");
    list[1].rank = 300U;
    check(cp_obl_add(&set, &draft, &first, &error), "an order");
    CpOblObject other = list[0];
    list[0] = list[1];
    list[1] = other;
    check((bool)(cp_obl_add(&set, &draft, &second, &error) && second == first),
          "the same order");
    list[0].rank = 1U;
    list[1].rank = 300U;
    check((bool)(cp_obl_add(&set, &draft, &second, &error) && second != first),
          "the other order");
    check((bool)(cp_obl_basis(&set, &set.items[0])
                 != cp_obl_basis(&set, &set.items[1])), "another basis");
    list[1] = list[0];
    list[1].rank = 2U;
    check(!cp_obl_add(&set, &draft, &second, &error), "one part, two ranks");
    draft.rule = CP_OBL_DECOUPLING_VALUE_RATIO;
    draft.object_count = 1U;
    check(!cp_obl_add(&set, &draft, &second, &error), "a rank without a use");
    size_t len = store(&set, text_a);
    check((bool)(cp_obl_load(&copy, text_a, len, &tree, &error)
                 && copy.objects[0].rank == 1U
                 && copy.objects[1].rank == 300U), "the file keeps the order");
}

static bool load_text(const char *text, const char *reason)
{
    bool ok = cp_obl_load(&copy, text, strlen(text), &tree, &error);
    return (bool)(!ok && copy.count == 0U && cp_text_is(error.reason, reason));
}

#define HEADER "{\"schema\":\"copperline.layout-obligations.v1\"," \
    "\"next\":3,\"profile\":null}\n"
#define ITEM(id, rule, unit) "{\"obligation\":\"" id "\",\"rule\":\"" rule \
    "\",\"origin\":\"engine\",\"mandatory\":true,\"unconfirmed\":false," \
    "\"withdrawn\":false,\"statement\":\"s\",\"match\":\"m\",\"objects\":" \
    "[{\"role\":\"subject\",\"kind\":\"net\",\"name\":\"N\"}," \
    "{\"role\":\"serves\",\"kind\":\"net\",\"name\":\"P\"}],\"limits\":" \
    "[{\"origin\":\"engine\",\"source\":\"datasheet\",\"max\":2,\"unit\":\"" unit \
    "\",\"evidence\":\"Sheet, page 2\"}],\"inputs\":[]," \
    "\"matched\":true}\n"

static void test_bad_files(void)
{
    static const char good[] = HEADER ITEM("OB-001", "decoupling.pin_distance",
                                           "mm");
    check(cp_obl_load(&copy, good, sizeof good - 1U, &tree, &error),
          "the good example");
    check((bool)(copy.missing == 1U), "a gap in the numbers is noticed");
    check(load_text("", "empty_file"), "empty file");
    check(load_text("{}\n", "missing_member"), "no schema");
    check(load_text("{\"schema\":\"x\",\"next\":1,\"profile\":null}\n",
                    "wrong_schema"), "other schema");
    check(load_text(HEADER "{\"a\":1,\"a\":2}\n", "duplicate_member"),
          "duplicate member");
    check(load_text(HEADER "{\"obligation\":\"OB-001\",\"state\":\"pass\"}\n",
                    "unknown_member"), "a state in the file");
    check(load_text(HEADER "not json\n", "invalid_json"), "no JSON");
    check(load_text(HEADER ITEM("OB-1", "decoupling.pin_distance", "mm"),
                    "invalid_id"), "ID");
    check(load_text(HEADER ITEM("OB-003", "decoupling.pin_distance", "mm"),
                    "invalid_id"), "an ID that is not below next");
    check(load_text(HEADER ITEM("OB-001", "no.rule", "mm"), "unknown_rule"),
          "rule");
    check(load_text(HEADER ITEM("OB-001", "decoupling.pin_distance", "nH"),
                    "invalid_unit"), "unit");
    check(load_text(HEADER ITEM("OB-001", "decoupling.pin_distance",
                                "plane_height"), "invalid_limit"),
          "a maximum in plane heights");
    check(load_text(HEADER ITEM("OB-001", "decoupling.pin_distance", "mm")
                    ITEM("OB-002", "decoupling.pin_distance", "mm"),
                    "duplicate_obligation"), "the same obligation again");
}

typedef struct {
    const char *from;
    const char *to;
    const char *reason;
} Change;

/* Put the changed text in text_b: the first from becomes to. */
static bool change_text(const char *good, const Change *change)
{
    const char *at = strstr(good, change->from);
    if (at == NULL) {
        return false;
    }
    int len = snprintf(text_b, sizeof text_b, "%.*s%s%s", (int)(at - good),
                       good, change->to, at + strlen(change->from));
    return (bool)(len > 0 && (size_t)len < sizeof text_b);
}

#define SIX_ZEROS "0,0,0,0,0,0,"

/* Each change of a correct file gives its reason and an empty set. */
static void test_file_changes(void)
{
    static const char good[] =
        "{\"schema\":\"copperline.layout-obligations.v1\",\"next\":2,"
        "\"profile\":{\"id\":\"p\",\"revision\":\"1\"}}\n"
        "{\"obligation\":\"OB-001\",\"rule\":\"current.density\","
        "\"origin\":\"handoff\",\"mandatory\":true,\"unconfirmed\":false,"
        "\"withdrawn\":false,\"statement\":\"s\",\"match\":\"m\","
        "\"objects\":[{\"role\":\"subject\",\"kind\":\"net\","
        "\"identity\":\"fnv1a64:0000000000000001\",\"name\":\"N\"}],"
        "\"limits\":[{\"origin\":\"handoff\",\"source\":\"datasheet\","
        "\"max\":2.5,\"unit\":\"A/mm2\",\"evidence\":\"Page 2\"}],"
        "\"inputs\":[{\"origin\":\"handoff\",\"input\":\"current\","
        "\"value\":1.2,\"unit\":\"A\",\"case\":\"full load\","
        "\"source\":\"handoff\",\"evidence\":\"Handoff 7\"}],"
        "\"matched\":true,\"dispute\":{\"by\":\"agent\","
        "\"reason\":\"Wrong\"}}\n"
        "{\"decision\":\"waive\",\"obligation\":\"OB-001\","
        "\"accepted\":{\"min\":1,\"max\":3,\"unit\":\"A/mm2\"},"
        "\"board\":\"fnv1a64:000000000000004d\","
        "\"by\":\"E\",\"reason\":\"r\",\"record\":\"1\","
        "\"risk\":\"k\",\"expires\":\"2027-01-31\"}\n";
    static const Change changes[] = {
        {"\"next\":2", "\"next\":0", "invalid_header"},
        {"\"next\":2", "\"next\":\"2\"", "invalid_value"},
        {"\"next\":2", "\"next\":99999999999", "invalid_value"},
        {"\"next\":2,", "", "missing_member"},
        {"\"revision\":\"1\"", "\"revision\":1", "invalid_value"},
        {"{\"id\":\"p\",\"revision\":\"1\"}", "7", "invalid_value"},
        {"\"origin\":\"handoff\"", "\"origin\":\"nobody\"", "invalid_value"},
        {"\"mandatory\":true", "\"mandatory\":1", "invalid_value"},
        {"\"mandatory\":true,", "", "missing_member"},
        {"\"withdrawn\":false", "\"withdrawn\":null", "invalid_value"},
        {"\"statement\":\"s\"", "\"statement\":\"\"", "invalid_value"},
        {"\"statement\":\"s\"", "\"statement\":\"a\\nb\"", "invalid_value"},
        {"\"match\":\"m\",", "", "missing_member"},
        {"\"objects\":[", "\"objects\":[7,", "invalid_value"},
        {"\"objects\":[{", "\"objects\":7,\"x\":[{", "unknown_member"},
        {"\"kind\":\"net\"", "\"kind\":\"wire\"", "invalid_value"},
        {"\"name\":\"N\"", "\"name\":7", "invalid_value"},
        {"\"name\":\"N\"", "\"name\":\"N\",\"rank\":70000", "invalid_value"},
        {"\"name\":\"N\"", "\"name\":\"N\",\"rank\":1", "invalid_rank"},
        {"fnv1a64:0000000000000001", "fnv1a64:000000000000000G", "invalid_value"},
        {"fnv1a64:0000000000000001", "fnv1a64:01", "invalid_value"},
        {"\"limits\":[", "\"limits\":[" SIX_ZEROS SIX_ZEROS, "limit_exceeded"},
        {"\"limits\":[", "\"limits\":[7,", "invalid_value"},
        {"\"limits\":[{", "\"limits\":{},\"limits\":[{", "duplicate_member"},
        {"\"max\":2.5", "\"max\":2.5000001", "invalid_value"},
        {"\"max\":2.5", "\"max\":25e-1", "invalid_value"},
        {"\"max\":2.5", "\"max\":99999999999999999999", "invalid_value"},
        {"\"max\":2.5", "\"max\":9223372036854.775808", "invalid_value"},
        {"\"max\":2.5", "\"max\":\"2.5\"", "invalid_value"},
        {"\"max\":2.5,", "", "invalid_limit"},
        {"\"max\":2.5,\"unit\":\"A/mm2\"", "\"max\":2.5", "missing_member"},
        {"\"evidence\":\"Page 2\"", "\"evidence\":\"\"", "invalid_value"},
        {"\"inputs\":[", "\"inputs\":[" SIX_ZEROS, "limit_exceeded"},
        {"\"inputs\":[", "\"inputs\":[7,", "invalid_value"},
        {"\"value\":1.2,", "", "missing_member"},
        {"\"value\":1.2", "\"value\":-1.2", "invalid_value"},
        {"\"unit\":\"A\"", "\"unit\":\"W\"", "invalid_unit"},
        {"\"input\":\"current\"", "\"input\":\"speed\"", "invalid_value"},
        {"\"dispute\":{\"by\":\"agent\",", "\"dispute\":{", "missing_member"},
        {"\"decision\":\"waive\"", "\"decision\":\"forget\"", "invalid_value"},
        {"\"decision\":\"waive\"", "\"decision\":\"remove\"",
         "invalid_decision"},
        {"\"obligation\":\"OB-001\",\"accepted\"", "\"accepted\"",
         "missing_member"},
        {"\"obligation\":\"OB-001\",\"accepted\"",
         "\"obligation\":\"OB-009\",\"accepted\"", "invalid_decision"},
        {"\"accepted\":{\"min\":1,", "\"accepted\":{", "invalid_decision"},
        {"\"accepted\":{\"min\":1,", "\"accepted\":{\"min\":4,",
         "invalid_limit"},
        {"\"board\":", "\"accepts_absent\":\"yes\",\"board\":",
         "invalid_value"},
        {"\"board\":", "\"accepts_absent\":true,\"board\":",
         "invalid_decision"},
        {"\"expires\":\"2027-01-31\"", "\"expires\":\"soon\"",
         "invalid_decision"},
        {"\"by\":\"E\",", "", "missing_member"}
    };
    check(cp_obl_load(&copy, good, sizeof good - 1U, &tree, &error),
          "the unchanged file");
    for (size_t i = 0U; i < sizeof changes / sizeof changes[0]; ++i) {
        check((bool)(change_text(good, &changes[i])
                     && load_text(text_b, changes[i].reason)), changes[i].to);
    }
    const char *decision = strstr(good, "{\"decision\"");
    const char *item = strstr(good, "{\"obligation\"");
    (void)snprintf(text_b, sizeof text_b, "%.*s%s%.*s", (int)(item - good),
                   good, decision, (int)(decision - item), item);
    check(load_text(text_b, "invalid_decision"), "a decision before its obligation");
}

static void test_objects(void)
{
    cp_obl_init(&set);
    CpOblObject object;
    CpOblDraft draft;
    uint32_t number = 0U;
    memset(&object, 0, sizeof object);
    memset(&draft, 0, sizeof draft);
    draft.rule = CP_OBL_HEAT_PAD_VIAS;
    draft.statement = "s";
    draft.match = "m";
    draft.objects = &object;
    draft.object_count = 1U;
    object.kind = CP_OBL_OBJECT_PART;
    check(!cp_obl_add(&set, &draft, &number, &error), "a part without a UUID");
    (void)cp_copy(object.uuid, sizeof object.uuid, uuid_b);
    check(cp_obl_add(&set, &draft, &number, &error), "a part");
    object.kind = CP_OBL_OBJECT_SYMBOL;
    check(!cp_obl_add(&set, &draft, &number, &error),
          "a symbol with a UUID and no path");
    object.uuid[0] = '\0';
    object.path = "/0a000000-0000-4000-8000-000000000001/";
    check(!cp_obl_add(&set, &draft, &number, &error), "an incomplete path");
    object.path = sheet_path;
    check(cp_obl_add(&set, &draft, &number, &error), "a symbol");
    draft.object_count = 0U;
    check(!cp_obl_add(&set, &draft, &number, &error), "no object");
    draft.rule = CP_OBL_RETURN_UNCONNECTED_COPPER;
    check(cp_obl_add(&set, &draft, &number, &error), "a rule for the board");
}

/* Everything that an agent can get wrong in a request. */
static void test_refusals(void)
{
    cp_obl_init(&set);
    CpOblObject objects[2];
    CpOblDraft draft;
    uint32_t number = 0U;
    memset(&draft, 0, sizeof draft);
    objects[0] = net("A", CP_OBL_ROLE_SUBJECT);
    objects[1] = objects[0];
    draft.rule = CP_OBL_CRITICAL_SPACING;
    draft.statement = "s";
    draft.match = "m";
    draft.objects = objects;
    draft.object_count = 2U;
    check(!cp_obl_add(&set, &draft, &number, &error), "an object two times");
    draft.object_count = 1U;
    draft.rule = CP_OBL_RULE_COUNT;
    check(!cp_obl_add(&set, &draft, &number, &error), "no such rule");
    draft.rule = CP_OBL_CRITICAL_SPACING;
    draft.statement = "";
    check(!cp_obl_add(&set, &draft, &number, &error), "no statement");
    draft.statement = "s";
    objects[0].role = CP_OBL_ROLE_SERVES;
    check(!cp_obl_add(&set, &draft, &number, &error), "no subject");
    objects[0].role = CP_OBL_ROLE_SUBJECT;
    objects[0].name = "";
    check(!cp_obl_add(&set, &draft, &number, &error), "a net without a name");
    objects[0].name = "A";
    check((bool)(set.count == 0U && cp_obl_add(&set, &draft, &number, &error)),
          "a refused request adds nothing");
    CpOblStated limit = stated(CP_OBL_SOURCE_DATASHEET, false, 1,
                               "Data sheet X, page 1");
    check(!cp_obl_state_limit(&set, number, &limit, &error),
          "a maximum for a rule with a minimum");
    limit = stated(CP_OBL_SOURCE_DATASHEET, true, -1, "Data sheet X, page 1");
    check(!cp_obl_state_limit(&set, number, &limit, &error),
          "a negative distance");
    limit.limit.min = MM(1);
    check(!cp_obl_state_limit(&set, 99U, &limit, &error), "no obligation");
    check(!cp_obl_state_limit(&set, number, NULL, &error), "no limit");
    check(!cp_obl_state_input(&set, number, NULL, &error), "no input");
    check(!cp_obl_dispute(&set, number, "agent", "", &error),
          "a dispute without a reason");
    check(!cp_obl_restore(&set, 99U, &error), "restore nothing");
    check(!decide(CP_OBL_DECISION_REMOVE, 99U, NULL, &engineer),
          "a decision about nothing");
    for (int i = 0; i < CP_OBL_LIMITS_EACH; ++i) {
        limit.evidence[17] = (char)('a' + i);
        check(cp_obl_state_limit(&set, number, &limit, &error), "limit");
    }
    limit.evidence[17] = 'z';
    check(!cp_obl_state_limit(&set, number, &limit, &error), "too many limits");
    limit.source = CP_OBL_SOURCE_PROFILE;
    check(set.items[0].limit_count == (size_t)CP_OBL_LIMITS_EACH, "limits");
}

/* Two limits of one kind that exclude each other. */
static void test_conflict(void)
{
    cp_obl_init(&set);
    CpOblStated limit = stated(CP_OBL_SOURCE_DATASHEET, true, MM(90),
                               "Data sheet X, page 1");
    uint32_t number = add(CP_OBL_IMPEDANCE_SINGLE, "RF", &limit, 1U);
    limit = stated(CP_OBL_SOURCE_DATASHEET, false, MM(55),
                   "Data sheet Y, page 1");
    check(cp_obl_state_limit(&set, number, &limit, &error), "other data sheet");
    CpOblMeasurement m = measured(MM(50));
    m.high = MM(52);
    CpOblResult r = judge(number, NULL, NULL, &m);
    const char *text = finding(&r);
    check((bool)(r.state == CP_OBL_NOT_CHECKED
                 && r.reason == CP_OBL_REASON_LIMIT_CONFLICT
                 && has(text, "Which one is correct")
                 && has(text, "\"measured\":{\"min\":50,\"max\":52")),
          "a conflict is a question");
}

/* Two sources that give different bounds do not disagree, so both count. */
static void test_bounds(void)
{
    static const CpOblSourceKind kinds[2][2] = {
        {CP_OBL_SOURCE_DATASHEET, CP_OBL_SOURCE_HANDOFF},
        {CP_OBL_SOURCE_HANDOFF, CP_OBL_SOURCE_DATASHEET}
    };
    for (size_t i = 0U; i < 2U; ++i) {
        cp_obl_init(&set);
        CpOblStated limit = stated(kinds[i][0], true, MM(25), "Minimum, page 1");
        uint32_t number = add(CP_OBL_GENERAL_DISTANCE, "T1", &limit, 1U);
        limit = stated(kinds[i][1], false, MM(60), "Maximum, page 2");
        check(cp_obl_state_limit(&set, number, &limit, &error), "maximum");
        CpOblMeasurement m = measured(MM(100));
        CpOblResult r = judge(number, NULL, NULL, &m);
        check((bool)(r.state == CP_OBL_FAIL
                     && r.choice.min_source == kinds[i][0]
                     && r.choice.max_source == kinds[i][1]
                     && r.choice.views[0].used && r.choice.views[1].used),
              "above the maximum of the other source");
        m = measured(MM(20));
        check((bool)(judge(number, NULL, NULL, &m).state == CP_OBL_FAIL),
              "below the minimum");
        m = measured(MM(40));
        check((bool)(judge(number, NULL, NULL, &m).state == CP_OBL_PASS),
              "between the two");
        limit.source = CP_OBL_SOURCE_CALCULATION;
        limit.limit.max = MM(30);
        check(cp_obl_state_limit(&set, number, &limit, &error), "weaker");
        r = judge(number, NULL, NULL, &m);
        check((bool)(r.state == CP_OBL_PASS && !r.choice.views[2].used),
              "a weaker source of the same bound does not count");
    }
    CpOblStated width = stated(CP_OBL_SOURCE_CALCULATION, false, MM(1),
                               "Calculation width-1");
    uint32_t number = add(CP_OBL_IMPEDANCE_TRACE_WIDTH, "RF", NULL, 0U);
    check(!cp_obl_state_limit(&set, number, &width, &error),
          "a width without the stackup of its calculation");
    width.stackup = 9U;
    check(cp_obl_state_limit(&set, number, &width, &error), "with it");
}

static void test_finding(void)
{
    static const CpOblPlace places[2] = {
        {true, -1500000, 250000, "F.Cu", uuid_a, uuid_b},
        {false, 0, 0, NULL, NULL, NULL}
    };
    cp_obl_init(&set);
    CpOblStated limit = stated(CP_OBL_SOURCE_DATASHEET, false, MM(2),
                               "Data sheet X, page 12");
    uint32_t number = add(CP_OBL_DECOUPLING_PIN_DISTANCE, "VDD", &limit, 1U);
    check(cp_obl_dispute(&set, number, "agent", "Wrong \"part\"", &error),
          "dispute");
    CpOblMeasurement m = measured(2345678);
    m.places = places;
    m.place_count = 2U;
    m.places_cut = true;
    m.error = 1000;
    m.note = "Measured on F.Cu.";
    m.fix = "{\"move\":[1,2]}";
    m.has_predicted = true;
    m.predicted = MM(1);
    m.kicad.verdict = CP_OBL_KICAD_INCOMPLETE;
    m.kicad.board_hash = BOARD;
    CpOblResult r = judge(number, &starter, NULL, &m);
    const char *text = finding(&r);
    check((bool)(has(text, "\"obligation\":\"OB-001\"")
                 && has(text, "\"value\":2.345678,\"unit\":\"mm\"")
                 && has(text, "\"x\":{\"value\":-1.5,")
                 && has(text, "\"fix\":{\"move\":[1,2]}")
                 && has(text, "\"predicted\":{\"value\":1,")
                 && has(text, "\"places_cut\":true")
                 && has(text, "\"error\":{\"value\":0.001,")
                 && has(text, "\"kicad\":\"incomplete\"")
                 && has(text, "\"dispute\":{")), "all parts of a finding");
}

/* ---- Profile ----------------------------------------------------------- */

static bool bad_profile(const char *text, const char *reason)
{
    static CpLayoutProfile profile;
    bool ok = cp_profile_load(&profile, text, strlen(text), &tree, &error);
    return (bool)(!ok && profile.id[0] == '\0'
                  && cp_text_is(error.reason, reason));
}

#define PROFILE(rules) "{\"schema\":\"copperline.layout-profile.v1\"," \
    "\"id\":\"p\",\"revision\":\"1\",\"sources\":[{\"id\":\"s\"," \
    "\"title\":\"Source\"}],\"rules\":[" rules "]}"
#define VIEW(chosen, source, extra) "{\"chosen\":" chosen ",\"source\":\"" \
    source "\",\"locator\":\"page 1\",\"statement\":\"t\"" extra "}"
#define RULE(views) "{\"rule\":\"stackup.asymmetry\",\"views\":[" views "]}"
#define ZERO ",\"max\":0,\"unit\":\"count\""

static void test_profile(void)
{
    size_t limits = 0U;
    for (int i = 0; i < (int)CP_OBL_RULE_COUNT; ++i) {
        const CpProfileRule *rule = &starter.rules[i];
        limits += cp_profile_limit(&starter, (CpOblRuleId)i) == NULL ? 0U : 1U;
        check((bool)(rule->view_count < 2U || rule->reason[0] != '\0'),
              "a choice has a reason");
    }
    check((bool)(limits > 0U && starter.unconfirmed == limits),
          "no starter limit claims a confirmation");
    check((bool)(cp_profile_limit(&starter, CP_OBL_HEAT_SENSITIVE_DISTANCE)
                 == NULL
                 && cp_profile_limit(&starter, CP_OBL_CRITICAL_LAYERS) == NULL),
          "a source without a number gives no limit");
    check(bad_profile("", "invalid_json"), "empty profile");
    check(bad_profile(PROFILE(RULE(VIEW("true", "x", ZERO))),
                      "unknown_source"), "source");
    check(bad_profile(PROFILE(RULE(VIEW("false", "s", ZERO))),
                      "invalid_choice"), "no choice");
    check(bad_profile(PROFILE(RULE(VIEW("true", "s", ZERO) ","
                                   VIEW("false", "s", ZERO))),
                      "missing_member"), "a choice without a reason");
    check(bad_profile(PROFILE(RULE(VIEW("true", "s", ZERO)) ","
                              RULE(VIEW("true", "s", ZERO))),
                      "duplicate_rule"), "the same rule again");
    check(bad_profile(PROFILE(RULE(VIEW("true", "s",
                                        ",\"max\":0.5,\"unit\":\"count\""))),
                      "invalid_limit"), "half an item");
    check(bad_profile(PROFILE(RULE(VIEW("true", "s", ZERO
                      ",\"confirmed\":{\"by\":\"A\",\"on\":\"today\"}"))),
                      "invalid_value"), "date");
}

/* Each change of a correct profile gives its reason and an empty profile. */
static void test_profile_changes(void)
{
    static const char good[] = PROFILE(RULE(VIEW("true", "s", ZERO
        ",\"confirmed\":{\"by\":\"A\",\"on\":\"2026-12-31\"}")));
    static const Change changes[] = {
        {"profile.v1", "profile.v2", "wrong_schema"},
        {"\"id\":\"p\"", "\"id\":\"p\",\"id\":\"q\"", "duplicate_member"},
        {"\"id\":\"p\"", "\"id\":7", "invalid_value"},
        {"\"id\":\"p\"", "\"x\":\"p\"", "unknown_member"},
        {"\"sources\":[", "\"sources\":[" SIX_ZEROS SIX_ZEROS SIX_ZEROS
         SIX_ZEROS SIX_ZEROS SIX_ZEROS, "limit_exceeded"},
        {"\"sources\":[", "\"sources\":[{\"id\":\"s\",\"title\":\"T\"},",
         "duplicate_source"},
        {"\"sources\":[", "\"sources\":[7,", "invalid_value"},
        {"\"title\":\"Source\"", "\"title\":\"\"", "invalid_value"},
        {"\"rule\":\"stackup.asymmetry\"", "\"rule\":\"no.rule\"",
         "unknown_rule"},
        {"\"rule\":\"stackup.asymmetry\"", "\"rule\":7", "invalid_value"},
        {"\"views\":[", "\"views\":[" SIX_ZEROS, "limit_exceeded"},
        {"\"views\":[", "\"views\":[7,", "invalid_value"},
        {"\"chosen\":true", "\"chosen\":\"yes\"", "invalid_value"},
        {"\"locator\":\"page 1\",", "", "missing_member"},
        {"\"on\":\"2026-12-31\"", "\"on\":\"2026-13-31\"", "invalid_value"},
        {"\"by\":\"A\"", "\"by\":\"\"", "invalid_value"},
        {"\"rules\":[", "\"rules\":7,\"y\":[", "unknown_member"}
    };
    static CpLayoutProfile profile;
    check((bool)(cp_profile_load(&profile, good, sizeof good - 1U, &tree,
                                 &error) && profile.unconfirmed == 0U),
          "the unchanged profile");
    for (size_t i = 0U; i < sizeof changes / sizeof changes[0]; ++i) {
        check((bool)(change_text(good, &changes[i])
                     && bad_profile(text_b, changes[i].reason)), changes[i].to);
    }
    check(!cp_profile_load(&profile, NULL, 0U, &tree, &error), "no text");
    check(!cp_obl_load(&copy, NULL, 0U, &tree, &error), "no file");
}

/* Copy the starter profile and add a confirmation to each view. */
static bool confirm_all(size_t len)
{
    static const char mark[] = "\"chosen\":";
    static const char added[] =
        "\"confirmed\": {\"by\": \"Test\", \"on\": \"2026-12-23\"}, ";
    CpText text;
    cp_text_init(&text, confirmed_text, sizeof confirmed_text);
    for (size_t i = 0U; i < len; ++i) {
        if (strncmp(&starter_text[i], mark, sizeof mark - 1U) == 0) {
            cp_text_add(&text, added);
        }
        cp_text_char(&text, starter_text[i]);
    }
    return (bool)(!text.failed
                  && cp_profile_load(&confirmed, confirmed_text, text.len,
                                     &tree, &error)
                  && confirmed.unconfirmed == 0U);
}

static bool load_starter(const char *path)
{
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        return false;
    }
    size_t len = fread(starter_text, 1U, sizeof starter_text - 1U, file);
    bool ok = (bool)(ferror(file) == 0 && len < sizeof starter_text - 1U);
    ok = (bool)(fclose(file) == 0 && ok);
    return (bool)(ok && cp_profile_load(&starter, starter_text, len, &tree,
                                        &error)
                  && confirm_all(len));
}

int main(int argc, char **argv)
{
    if (argc != 2 || !load_starter(argv[1])) {
        printf("cannot read the starter profile: %s\n", error.message);
        return 1;
    }
    test_rules();
    test_states();
    test_no_false_pass();
    test_open();
    test_inputs();
    test_outdated();
    test_input_change();
    test_error();
    test_calculated_limit();
    test_decisions();
    test_waiver_range();
    test_o8();
    test_fit();
    test_fit_kinds();
    test_o5();
    test_mixed_approval();
    test_rank();
    test_release_blocks();
    test_agent_changes();
    test_recognise_again();
    test_agent_and_design();
    test_part_unknown();
    test_design_change();
    test_removed_acceptance();
    test_handoff_leaves();
    test_part_of_agent();
    test_board_hash();
    test_large(0U);
    test_large(100000U);
    test_large(200000U);
    test_round();
    test_withdrawn_design_limit();
    test_absent();
    test_roles();
    test_pair_lines();
    test_waiver_profile();
    test_none_found();
    test_other_profile();
    test_person_check();
    test_file();
    test_bad_files();
    test_file_changes();
    test_objects();
    test_refusals();
    test_conflict();
    test_bounds();
    test_finding();
    test_profile();
    test_profile_changes();
    if (failures != 0) {
        printf("%d obligation checks failed\n", failures);
        return 1;
    }
    printf("obligation checks passed\n");
    return 0;
}
