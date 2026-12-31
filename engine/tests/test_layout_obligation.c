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

static size_t store(const CpOblSet *from, char *text)
{
    CpSink sink;
    cp_sink_buffer(&sink, text, FILE_CAP - 1U);
    check(cp_obl_write(from, &sink), "write the file");
    text[sink.len] = '\0';
    return sink.len;
}

static bool accept_first(void)
{
    CpOblMeasurement m = measured(40000);
    signed_content = 0U;
    check(decide(CP_OBL_DECISION_ACCEPT, 1U, NULL, &records), "accept");
    return (bool)!judge(1U, NULL, NULL, &m).advisory;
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
    CpOblMeasurement bad[10];
    static const CpOblReason reasons[10] = {
        CP_OBL_REASON_NOTHING_EXAMINED, CP_OBL_REASON_OTHER_BOARD,
        CP_OBL_REASON_INCOMPLETE, CP_OBL_REASON_INCOMPLETE,
        CP_OBL_REASON_ESTIMATE_ONLY, CP_OBL_REASON_OBJECT_MISSING,
        CP_OBL_REASON_NO_VALUE, CP_OBL_REASON_NO_MEASUREMENT,
        CP_OBL_REASON_OLD_FILLS, CP_OBL_REASON_OLD_FILLS
    };
    for (size_t i = 0U; i < 10U; ++i) {
        bad[i] = measured(i == 9U ? MM(3) : MM(1));
    }
    bad[0].examined = 0U;
    bad[1].board_hash = BOARD + 1U;
    bad[2].skipped = 1U;
    bad[3].incomplete = true;
    bad[4].estimate = true;
    bad[5].object_missing = true;
    bad[6].has_value = false;
    bad[7].ran = false;
    bad[8].needs_fill = true;
    bad[9].needs_fill = true;
    for (size_t i = 0U; i < 10U; ++i) {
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
    waiver.accepted_low = -1;
    check(!cp_obl_decide(settled(&set), &waiver, NULL, &engineer, &error),
          "a negative distance");
    waiver.accepted_low = 0;
    waiver.accepted_high = INT64_MAX;
    check(!cp_obl_decide(settled(&set), &waiver, NULL, &engineer, &error),
          "a distance that a file cannot have");
    waiver.number = add(CP_OBL_CRITICAL_LAYERS, "CLK", NULL, 0U);
    waiver.accepted_high = CP_OBL_SCALE / 2;
    check(!cp_obl_decide(settled(&set), &waiver, NULL, &engineer, &error),
          "half a layer");
    waiver.accepted_high = CP_OBL_SCALE;
    check(cp_obl_decide(settled(&set), &waiver, NULL, &engineer, &error),
          "one layer");
    size_t len = store(&set, text_a);
    check(cp_obl_load(&copy, text_a, len, &tree, &error),
          "what the set accepts, a file can have");
    waiver.number = number;
    waiver.accepted_high = MM(3);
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

/* One source has a number and the other only says something else. */
static void test_o8_statement(void)
{
    CpOblMeasurement m = measured(0);
    cp_obl_init(&set);
    uint32_t number = add(CP_OBL_RETURN_GROUND_SPLITS, "GND", NULL, 0U);
    CpOblResult r = judge(number, &starter, NULL, &m);
    const char *text = finding(&r);
    check((bool)(r.state == CP_OBL_PASS && r.choice.disagree
                 && r.choice.view_count == 2U
                 && r.choice.views[0].has_limit
                 && !r.choice.views[1].has_limit && !r.choice.views[1].used
                 && has(text, "\"sources_disagree\":true")
                 && has(text, "Ashby")), "O8: a source without a number");
    CpOblStated sheet = stated(CP_OBL_SOURCE_DATASHEET, false, 0,
                               "Data sheet X, page 30");
    check(cp_obl_state_limit(&set, number, &sheet, &error), "data sheet");
    r = judge(number, &starter, NULL, &m);
    check((bool)(r.state == CP_OBL_PASS && r.choice.view_count == 3U
                 && r.choice.max_source == CP_OBL_SOURCE_DATASHEET),
          "O8: the data sheet wins");
    number = add(CP_OBL_CRITICAL_LAYERS, "CLK", NULL, 0U);
    r = judge(number, &starter, NULL, &m);
    text = finding(&r);
    check((bool)(r.reason == CP_OBL_REASON_NO_LIMIT && !r.choice.disagree
                 && r.choice.view_count == 1U && has(text, "\"question\"")),
          "one source without a number asks");
    sheet = stated(CP_OBL_SOURCE_DATASHEET, false, CP_OBL_SCALE,
                   "Data sheet X, page 31");
    check(cp_obl_state_limit(&set, number, &sheet, &error), "data sheet");
    m = measured(CP_OBL_SCALE);
    r = judge(number, &starter, NULL, &m);
    check((bool)(r.state == CP_OBL_PASS && !r.choice.disagree
                 && r.choice.view_count == 2U),
          "the choice of the profile has no number to disagree with");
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
                 && has(text, "0.25 mm, the rule needs 5 mm from each edge.")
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

/* The plane distance of the profile is not small enough for a small board. */
static void test_fit_small(void)
{
    CpOblMeasurement m = measured(MM(1));
    for (int64_t side = 9; side < 11; ++side) {
        cp_obl_init(&set);
        uint32_t number = add(CP_OBL_CRITICAL_CLOCK_EDGE_DISTANCE, "CLK", NULL,
                              0U);
        CpOblBoardFacts facts = facts_of(MM(side), MM(40), 1530000);
        CpOblResult r = judge(number, &starter, &facts, &m);
        check((bool)(r.fit.state == CP_OBL_FIT_IMPOSSIBLE
                     && r.fit.plane_height_max == side * 25000
                     && r.fit.profile_height == (side == 10 ? 250000 : 0)),
              "the profile does not help");
    }
}

/* A data sheet also gives a minimum in mm, which no plane height changes. */
static void test_fit_two_limits(void)
{
    static const struct {
        int64_t fixed;
        int64_t height;
        int64_t needed;
    } cases[] = {
        {MM(4), MM(1), MM(5)},
        {MM(6), MM(1), MM(6)},
        {MM(20), MM(1), MM(20)},
        {MM(20) + 1, 0, 0}
    };
    CpOblMeasurement m = measured(MM(1));
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        cp_obl_init(&set);
        CpOblStated limit = stated(CP_OBL_SOURCE_DATASHEET, true,
                                   20 * CP_OBL_SCALE, "Data sheet X, page 4");
        limit.limit.scale = CP_OBL_PLANE_HEIGHTS;
        uint32_t number = add(CP_OBL_CRITICAL_CLOCK_EDGE_DISTANCE, "CLK",
                              &limit, 1U);
        limit = stated(CP_OBL_SOURCE_DATASHEET, true, cases[i].fixed,
                       "Data sheet X, page 5");
        check(cp_obl_state_limit(&set, number, &limit, &error), "in mm");
        CpOblBoardFacts facts = facts_of(MM(50), MM(40), 1530000);
        CpOblResult r = judge(number, &starter, &facts, &m);
        check((bool)(r.fit.state == CP_OBL_FIT_IMPOSSIBLE
                     && r.fit.plane_height_max == cases[i].height
                     && r.fit.profile_needed == cases[i].needed
                     && r.fit.side_min > 0), "the two limits");
    }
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
    r = release(&confirmed, &engineer, 0U, MM(8));
    check((bool)(r.blocks[CP_OBL_BLOCK_NOT_DERIVED] == 1U),
          "0 is no design");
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

/* True when this is the only reason. */
static bool only_block(const CpOblRelease *r, CpOblBlock block, size_t count)
{
    bool only = (bool)!r->approvable;
    for (size_t i = 0U; i < (size_t)CP_OBL_BLOCK_COUNT; ++i) {
        only = (bool)(only
                      && r->blocks[i] == (i == (size_t)block ? count : 0U));
    }
    return only;
}

/* Each of these reasons blocks a release alone. */
static void test_each_block(void)
{
    cp_obl_init(&set);
    (void)add(CP_OBL_OSCILLATOR_SIGNAL_DISTANCE, "XTAL", NULL, 0U);
    (void)add(CP_OBL_OSCILLATOR_SIGNAL_DISTANCE, "XTAL2", NULL, 0U);
    derive(DESIGN);
    check(decide(CP_OBL_DECISION_ADOPT, 0U, &confirmed, &engineer), "adopt");
    CpOblRelease r = release(&confirmed, &engineer, DESIGN, MM(8));
    check(r.approvable, "good release");
    CpOblMeasurement m = measured(MM(8));
    cp_obl_release_begin(&r, &set, &confirmed, &engineer, DESIGN, BOARD);
    CpOblResult one = judge(1U, &confirmed, NULL, &m);
    cp_obl_release_add(&r, &set, &one);
    one = judge(2U, &confirmed, NULL, NULL);
    cp_obl_release_add(&r, &set, &one);
    cp_obl_release_end(&r, &set, &confirmed);
    check((bool)(only_block(&r, CP_OBL_BLOCK_NOT_CHECKED, 1U)
                 && r.first[CP_OBL_BLOCK_NOT_CHECKED] == 2U),
          "one was not checked");
    set.missing = 3U;
    r = release(&confirmed, &engineer, DESIGN, MM(8));
    check(only_block(&r, CP_OBL_BLOCK_OBLIGATION_MISSING, 3U), "a gap");
    set.missing = 0U;
    r = release(NULL, &engineer, DESIGN, MM(8));
    check((bool)(r.blocks[CP_OBL_BLOCK_PROFILE_MISSING] == 1U && !r.approvable
                 && r.advisory), "no profile");
    r = release(&confirmed, &engineer, DESIGN, MM(8));
    check(r.approvable, "adopted again");
    static CpLayoutProfile other;
    other = confirmed;
    other.hash++;
    (void)cp_copy(other.revision, sizeof other.revision, "other");
    r = release(&other, NULL, DESIGN, MM(8));
    check((bool)(r.blocks[CP_OBL_BLOCK_PROFILE_OTHER] == 1U
                 && r.blocks[CP_OBL_BLOCK_PROFILE_NOT_ADOPTED] == 0U
                 && r.blocks[CP_OBL_BLOCK_DECISION_UNPROVEN] == 1U
                 && !r.approvable), "another revision");
    CpOblStated sheet = stated(CP_OBL_SOURCE_DATASHEET, true, MM(7),
                               "Data sheet X, page 9");
    check(cp_obl_state_limit(&set, 2U, &sheet, &error), "limit");
    check(decide(CP_OBL_DECISION_ACCEPT, 2U, &confirmed, &engineer), "accept");
    check(cp_obl_withdraw_limit(&set, 2U, sheet.source, sheet.evidence, &error),
          "take back");
    check(judge(2U, &confirmed, NULL, &m).advisory, "a limit is gone");
    r = release(&confirmed, &engineer, DESIGN, MM(6));
    check((bool)(r.blocks[CP_OBL_BLOCK_FAILED] == 2U
                 && r.first[CP_OBL_BLOCK_FAILED] == 1U), "the first of two");
    int only_adopt = (int)CP_OBL_DECISION_ADOPT;
    CpOblAuthority adopts = {&only_adopt, signs, has_all};
    r = release(&confirmed, &adopts, DESIGN, MM(8));
    check((bool)(r.blocks[CP_OBL_BLOCK_DECISION_UNPROVEN] == 1U
                 && r.blocks[CP_OBL_BLOCK_LIMIT_NOT_ACCEPTED] == 1U
                 && r.first[CP_OBL_BLOCK_LIMIT_NOT_ACCEPTED] == 2U
                 && !r.approvable), "nobody accepted that the limit is gone");
    r = release(&confirmed, &engineer, DESIGN, MM(8));
    check(r.approvable, "accepted without the limit");
}

/* An adopted profile does not approve a limit by itself if something else is
 * open. */
static void test_adopted_only(void)
{
    CpOblMeasurement m = measured(MM(8));
    cp_obl_init(&set);
    (void)add(CP_OBL_OSCILLATOR_SIGNAL_DISTANCE, "XTAL", NULL, 0U);
    derive(DESIGN);
    check(decide(CP_OBL_DECISION_ADOPT, 0U, &confirmed, &engineer), "adopt");
    check(!judge(1U, &confirmed, NULL, &m).advisory, "approved");
    cp_obl_derive_begin(&set);
    cp_obl_derived(&set, DESIGN);
    check(judge(1U, &confirmed, NULL, &m).advisory, "an unknown object");
    check(decide(CP_OBL_DECISION_ADOPT, 0U, &starter, &engineer), "adopt");
    derive(DESIGN);
    for (size_t i = 0U; i < set.object_count; ++i) {
        set.objects[i].identity = 1U;
    }
    size_t unconfirmed = starter.unconfirmed;
    check(judge(1U, &starter, NULL, &m).advisory, "limits without a check");
    starter.unconfirmed = 0U;
    check(!judge(1U, &starter, NULL, &m).advisory, "only the check is open");
    starter.unconfirmed = unconfirmed;
    Design d;
    cp_obl_init(&set);
    design(&d, CP_OBL_ORIGIN_AGENT);
    d.draft.limit_count = 0U;
    CpProfileRule *rule = &confirmed.rules[CP_OBL_CURRENT_DENSITY];
    CpProfileRule old = *rule;
    *rule = confirmed.rules[CP_OBL_DECOUPLING_VALUE_RATIO];
    check(readd(&d), "only a current");
    check(decide(CP_OBL_DECISION_ADOPT, 0U, &confirmed, &engineer), "adopt");
    m = measured(CP_OBL_SCALE);
    CpOblResult r = judge(1U, &confirmed, NULL, &m);
    check((bool)(r.choice.max_source == CP_OBL_SOURCE_PROFILE
                 && r.choice.state == CP_OBL_LIMIT_FOUND && r.advisory),
          "a current that no engineer accepted");
    *rule = old;
}

/* cp_obl_release_add refuses each result that is not for today. */
static void test_release_add(void)
{
    cp_obl_init(&set);
    (void)add(CP_OBL_OSCILLATOR_SIGNAL_DISTANCE, "XTAL", NULL, 0U);
    derive(DESIGN);
    CpOblRelease r;
    CpOblMeasurement m = measured(MM(8));
    cp_obl_release_begin(&r, &set, &confirmed, &engineer, DESIGN, BOARD);
    CpOblResult good = judge(1U, &confirmed, NULL, &m);
    CpOblResult bad = good;
    bad.change++;
    cp_obl_release_add(&r, &set, &bad);
    bad = good;
    bad.number = 2U;
    cp_obl_release_add(&r, &set, &bad);
    bad = good;
    bad.board_hash++;
    cp_obl_release_add(&r, &set, &bad);
    check(r.passed == 0U, "not of today");
    cp_obl_release_add(&r, &set, &good);
    check(r.passed == 1U, "of today");
    cp_obl_release_begin(&r, &set, &confirmed, &engineer, DESIGN, BOARD);
    check(cp_obl_dispute(&set, 1U, "agent", "Wrong", &error), "a change");
    good = judge(1U, &confirmed, NULL, &m);
    cp_obl_release_add(&r, &set, &good);
    check(r.passed == 0U, "a result after a change in the release");
    check(decide(CP_OBL_DECISION_REMOVE, 1U, NULL, &engineer), "remove");
    cp_obl_release_begin(&r, &set, &confirmed, &engineer, DESIGN, BOARD);
    good = judge(1U, &confirmed, NULL, &m);
    cp_obl_release_add(&r, &set, &good);
    cp_obl_release_end(&r, &set, &confirmed);
    check((bool)(r.passed == 0U && r.removed == 1U
                 && r.blocks[CP_OBL_BLOCK_NOTHING_CHECKED] == 1U),
          "a removed obligation gives no pass");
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

/* An agent changes a value that the engineer accepted. */
static void test_changed_value(void)
{
    Design d;
    CpOblMeasurement m = measured(10000);
    cp_obl_init(&set);
    design(&d, CP_OBL_ORIGIN_AGENT);
    check(readd(&d), "of an agent");
    derive(DESIGN);
    check((bool)(accept_first() && !judge(1U, NULL, NULL, &m).advisory),
          "accepted");
    check((bool)(cp_obl_state_limit(&set, 1U, &d.limit, &error)
                 && cp_obl_state_input(&set, 1U, &d.input, &error)
                 && !judge(1U, NULL, NULL, &m).advisory), "equal values");
    d.limit.limit.max = 60000;
    check((bool)(cp_obl_state_limit(&set, 1U, &d.limit, &error)
                 && set.items[0].limit_count == 1U
                 && judge(1U, NULL, NULL, &m).advisory), "another limit");
    check(accept_first(), "accepted again");
    d.input.value = 5;
    check((bool)(cp_obl_state_input(&set, 1U, &d.input, &error)
                 && set.items[0].input_count == 1U
                 && judge(1U, NULL, NULL, &m).advisory), "another current");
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
    cp_obl_init(&set);
    design(&agent, CP_OBL_ORIGIN_HANDOFF);
    agent.draft.limit_count = 0U;
    agent.draft.input_count = 0U;
    agent.draft.origin = CP_OBL_ORIGIN_AGENT;
    check(readd(&agent), "of an agent");
    uint32_t change = set.change;
    agent.draft.origin = CP_OBL_ORIGIN_HANDOFF;
    check((bool)(readd(&agent) && set.change != change),
          "also of the handoff is a change");
    change = set.change;
    agent.draft.origin = CP_OBL_ORIGIN_ENGINE;
    check((bool)(readd(&agent) && set.items[0].matched
                 && set.change != change), "also of the engine is a change");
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
    check(accept_first(), "accept");
    cp_obl_derived(&set, DESIGN);
    check((bool)(set.derived == 0U && !set.decisions[0].proven),
          "it ends the design and the proofs");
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
                 && set.items[0].withdrawn
                 && set.items[0].origin == CP_OBL_ORIGIN_ENGINE),
          "the handoff left");
}

/* One round with the engine, the handoff or both, in one of the two orders. */
static void round_of(const Design *first, const Design *second,
                     uint64_t design_hash)
{
    cp_obl_derive_begin(&set);
    check((bool)(first == NULL || readd(first)), "first of the round");
    check((bool)(second == NULL || readd(second)), "second of the round");
    cp_obl_derived(&set, design_hash);
}

static bool has_texts(const char *statement, const char *match,
                      bool unconfirmed)
{
    return (bool)(cp_text_is(set.items[0].statement, statement)
                  && cp_text_is(set.items[0].match, match)
                  && set.items[0].unconfirmed == unconfirmed);
}

/* The texts are those of the origins that give the obligation now. They do not
 * depend on the order of the drafts, or on an earlier round. */
static void test_round_texts(void)
{
    Design engine;
    Design handoff;
    design(&engine, CP_OBL_ORIGIN_ENGINE);
    engine.draft.statement = "Of the engine";
    engine.draft.match = "Match of the engine";
    engine.draft.unconfirmed = true;
    design(&handoff, CP_OBL_ORIGIN_HANDOFF);
    handoff.draft.statement = "Of the handoff";
    handoff.draft.match = "Match of the handoff";
    for (int order = 0; order < 2; ++order) {
        const Design *one = order == 0 ? &engine : &handoff;
        const Design *two = order == 0 ? &handoff : &engine;
        cp_obl_init(&set);
        round_of(one, two, DESIGN);
        check(has_texts("Of the handoff", "Match of the engine", false),
              "both");
        signed_content = 0U;
        check(decide(CP_OBL_DECISION_ACCEPT, 1U, NULL, &records), "accept");
        round_of(two, one, DESIGN);
        check((bool)(cp_obl_verify(&set, NULL, &records) == 0U),
              "the other order gives the same content");
        round_of(&engine, NULL, DESIGN + 1U);
        check((bool)(has_texts("Of the engine", "Match of the engine", true)
                     && set.items[0].origin == CP_OBL_ORIGIN_ENGINE),
              "the engine only");
        CpOblRelease r = release(NULL, &engineer, DESIGN + 1U, 10000);
        check((bool)(r.blocks[CP_OBL_BLOCK_OBLIGATION_UNCONFIRMED] == 0U
                     && accept_first()), "accepted by an engineer");
        round_of(&engine, NULL, DESIGN + 1U);
        check(proven_again(), "a second equal round");
        r = release(NULL, NULL, DESIGN + 1U, 10000);
        check((bool)(r.blocks[CP_OBL_BLOCK_OBLIGATION_UNCONFIRMED] == 1U),
              "an unconfirmed obligation blocks");
        round_of(two, one, DESIGN);
        check(has_texts("Of the handoff", "Match of the engine", false),
              "both again");
        round_of(&handoff, NULL, DESIGN + 2U);
        check((bool)(has_texts("Of the handoff", "Match of the handoff", false)
                     && set.items[0].origin == CP_OBL_ORIGIN_HANDOFF
                     && !set.items[0].matched), "the handoff only");
    }
}

/* A part gets another reference, and its UUID stays. */
static void test_labels(void)
{
    static const char *const names[] = {"C12", "C15", "C1", "C10234", "C10234"};
    CpOblObject object;
    CpOblDraft draft;
    uint32_t number = 0U;
    memset(&object, 0, sizeof object);
    memset(&draft, 0, sizeof draft);
    object.kind = CP_OBL_OBJECT_PART;
    object.identity = 1U;
    (void)cp_copy(object.uuid, sizeof object.uuid, uuid_a);
    draft.rule = CP_OBL_HEAT_PAD_VIAS;
    draft.origin = CP_OBL_ORIGIN_ENGINE;
    draft.statement = "s";
    draft.match = "m";
    draft.objects = &object;
    draft.object_count = 1U;
    cp_obl_init(&set);
    for (size_t i = 0U; i < sizeof names / sizeof names[0]; ++i) {
        uint32_t change = set.change;
        object.name = names[i];
        check(cp_obl_add(&set, &draft, &number, &error), "the same part");
        check((bool)(set.count == 1U
                     && cp_text_is(set.objects[0].name, names[i])
                     && (set.change != change) == (i < 4U)),
              "the label of today");
    }
    object.name = "Wrong";
    draft.origin = CP_OBL_ORIGIN_AGENT;
    check((bool)(cp_obl_add(&set, &draft, &number, &error)
                 && cp_text_is(set.objects[0].name, "C10234")),
          "an agent does not change a label");
    object.name = "A very long name";
    draft.origin = CP_OBL_ORIGIN_ENGINE;
    size_t used = set.names_used;
    set.names_used = sizeof set.names - 16U;
    check((bool)(!cp_obl_add(&set, &draft, &number, &error)
                 && cp_text_is(error.reason, "limit_exceeded")
                 && cp_text_is(set.objects[0].name, "C10234")),
          "no place for the label");
    set.names_used = sizeof set.names - 17U;
    check(cp_obl_add(&set, &draft, &number, &error), "exactly enough");
    set.names_used = used;
}

/* Two net names with the same 64-bit hash, made for this test. */
#define EQUAL_START "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA" \
    "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA"

static void test_key_collision(void)
{
    static const char *const names[2] = {
        EQUAL_START "6g0H-ACEVe3", EQUAL_START "konh78SXz92"
    };
    CpOblObject object = net(names[0], CP_OBL_ROLE_SUBJECT);
    CpOblDraft draft;
    uint32_t number = 0U;
    memset(&draft, 0, sizeof draft);
    draft.rule = CP_OBL_CRITICAL_SPACING;
    draft.origin = CP_OBL_ORIGIN_AGENT;
    draft.statement = "s";
    draft.match = "m";
    draft.objects = &object;
    draft.object_count = 1U;
    cp_obl_init(&set);
    check(cp_obl_add(&set, &draft, &number, &error), "the first name");
    object.name = names[1];
    check((bool)(!cp_obl_add(&set, &draft, &number, &error)
                 && cp_text_is(error.reason, "key_collision")
                 && set.count == 1U), "another net with the same key");
    check((bool)(!cp_obl_add_stored(&set, &draft, &error)
                 && cp_text_is(error.reason, "key_collision")), "in a file");
    object.name = names[0];
    check((bool)(cp_obl_add(&set, &draft, &number, &error) && number == 1U),
          "the first name again");
}

static CpOblObject pin_of(char last, unsigned pin, const char *path)
{
    CpOblObject object;
    memset(&object, 0, sizeof object);
    object.kind = path == NULL ? CP_OBL_OBJECT_PIN : CP_OBL_OBJECT_SYMBOL_PIN;
    object.path = path;
    if (path == NULL) {
        (void)snprintf(object.uuid, sizeof object.uuid,
                       "0000000%c-1111-4111-8111-111111111111", last);
    }
    (void)snprintf(object.pin, sizeof object.pin, "%u", pin);
    return object;
}

/* A chip with many equal channels: the obligations differ only in the numbers
 * of near pins, the net and the part. Each is an obligation of its own. */
static void test_equal_channels(void)
{
    enum { PINS = 40, NETS = 9, PARTS = 4 };
    static const CpOblRuleId rules[] = {
        CP_OBL_SWITCHING_LOOP_LENGTH, CP_OBL_SWITCHING_LOOP_LAYERS
    };
    static const char *const nets[] = {"L", "SW", "/power/PHASE_"};
    for (size_t form = 0U; form < 3U; ++form) {
        size_t added = 0U;
        cp_obl_init(&set);
        for (unsigned i = 0U; i < 2U * PINS * NETS * PARTS; ++i) {
            char name[CP_OBL_ID_CAP * 2U];
            unsigned rest = i / 2U;
            unsigned pin = 1U + (rest % PINS);
            char part = (char)('1' + (int)((rest / (PINS * NETS)) % PARTS));
            const char *path = form == 2U ? sheet_path : NULL;
            CpOblObject objects[5] = {
                pin_of(part, 1U, NULL), pin_of('0', pin, path),
                pin_of('0', 50U, path), pin_of(part, 2U, NULL)
            };
            (void)snprintf(name, sizeof name, "%s%u", nets[form],
                           1U + ((rest / PINS) % NETS));
            objects[4] = net(name, CP_OBL_ROLE_SERVES);
            CpOblDraft draft;
            uint32_t number = 0U;
            memset(&draft, 0, sizeof draft);
            draft.rule = rules[i % 2U];
            draft.statement = "s";
            draft.match = "m";
            draft.objects = objects;
            draft.object_count = 5U;
            added += cp_obl_add(&set, &draft, &number, &error)
                    && number == i + 1U ? 1U : 0U;
        }
        check((bool)(added == (size_t)(2 * PINS * NETS * PARTS)
                     && set.count == added), "each channel is separate");
    }
}

/* Statements that differ only at the start, such as "H bridge" and "hbridge",
 * are separate checks by a person. */
static void test_near_statements(void)
{
    enum { FIRST = 32, LETTERS = 95 };
    CpOblObject object = net("VDD", CP_OBL_ROLE_SUBJECT);
    size_t added = 0U;
    cp_obl_init(&set);
    for (unsigned i = 0U; i < (LETTERS + 1U) * LETTERS; ++i) {
        char statement[CP_OBL_TEXT_CAP];
        char start[3] = {(char)(FIRST + (int)(i % LETTERS)), '\0', '\0'};
        if (i >= (unsigned)LETTERS) {
            start[1] = (char)(FIRST + (int)(i / LETTERS) - 1);
        }
        (void)snprintf(statement, sizeof statement, "%sbridge dead time",
                       start);
        CpOblDraft draft;
        uint32_t number = 0U;
        memset(&draft, 0, sizeof draft);
        draft.rule = CP_OBL_GENERAL_PERSON_CHECK;
        draft.statement = statement;
        draft.match = "m";
        draft.objects = &object;
        draft.object_count = 1U;
        added += cp_obl_add(&set, &draft, &number, &error)
                && number == i + 1U ? 1U : 0U;
    }
    check((bool)(added == (size_t)(LETTERS + 1) * LETTERS),
          "each statement is separate");
}

/* A result from before a change of the set does not count. */
static void test_change_in_release(void)
{
    for (int kind = 0; kind < 5; ++kind) {
        CpOblRelease r;
        CpOblMeasurement m = measured(MM(8));
        cp_obl_init(&set);
        (void)add(CP_OBL_OSCILLATOR_SIGNAL_DISTANCE, "XTAL", NULL, 0U);
        derive(DESIGN);
        check(decide(CP_OBL_DECISION_ADOPT, 0U, &confirmed, &engineer),
              "adopt");
        cp_obl_release_begin(&r, &set, &confirmed, &engineer, DESIGN, BOARD);
        CpOblResult one = judge(1U, &confirmed, NULL, &m);
        if (kind == 1) {
            check(cp_obl_dispute(&set, 1U, "agent", "Wrong", &error), "change");
        }
        cp_obl_release_add(&r, &set, &one);
        if (kind == 2) {
            cp_obl_derive_begin(&set);
        } else if (kind == 3) {
            derive(DESIGN);
        } else if (kind == 4) {
            (void)add(CP_OBL_CRITICAL_LAYERS, "CLK", NULL, 0U);
        }
        cp_obl_release_end(&r, &set, &confirmed);
        size_t missing = kind == 0 ? 0U : kind == 4 ? 2U : 1U;
        check((bool)(r.approvable == (kind == 0)
                     && r.blocks[CP_OBL_BLOCK_RESULT_MISSING] == missing
                     && r.blocks[CP_OBL_BLOCK_NOT_DERIVED]
                         == (kind == 0 ? 0U : 1U)), "a change in a release");
    }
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
    check((bool)(set.objects[0].identity == 0U
                 && !decide(CP_OBL_DECISION_ACCEPT, 1U, NULL, &engineer)
                 && cp_text_is(error.reason, "object_unknown")),
          "nobody can accept a part that is not known");
    check((bool)(!decide(CP_OBL_DECISION_ACCEPT, 1U, NULL, NULL)
                 && cp_text_is(error.reason, "engineer_required")),
          "an agent needs the engineer first");
    CpOblRelease r = release(NULL, &engineer, DESIGN + 2U, 40000);
    check((bool)(r.blocks[CP_OBL_BLOCK_OBJECT_UNKNOWN] == 1U
                 && r.first[CP_OBL_BLOCK_OBJECT_UNKNOWN] == 1U
                 && has(summary(&r), "\"first\":\"OB-001\"")),
          "it blocks a release");
    CpOblResult one = judge(1U, NULL, NULL, &m);
    check(has(finding(&one), "\"object_unknown\":true"), "the reply says it");
    check(decide(CP_OBL_DECISION_REMOVE, 1U, NULL, &engineer), "remove");
    r = release(NULL, &engineer, DESIGN + 2U, 40000);
    check((bool)(r.blocks[CP_OBL_BLOCK_OBJECT_UNKNOWN] == 0U),
          "an engineer can remove it");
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
                 && hash != cp_obl_board_hash(BOARD + 1U, 1U)
                 && hash != cp_obl_board_hash(1U, BOARD)),
          "the board and its settings");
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
    CpOblResult first = judge(1U, NULL, NULL, &m);
    const char *text = finding(&first);
    check((bool)(has(text, "\"withdrawn\":true,\"withdrawn_limits\":[{")
                 && has(text, "\"max\":0.05")
                 && !has(text, "\"unconfirmed\"")
                 && !has(text, "\"object_unknown\"")),
          "the reply shows the limit that was taken back");
    size_t len = store(&set, text_a);
    check((bool)(cp_obl_load(&copy, text_a, len, &tree, &error)
                 && copy.limits[0].withdrawn), "the file keeps the mark");
    CpOblStated other = stated(CP_OBL_SOURCE_DATASHEET, false, 70000,
                               "Data sheet U3, page 9");
    check(cp_obl_state_limit(&set, 1U, &other, &error), "the correct page");
    CpSink sink;
    CpJsonWriter w;
    memset(text_b, 0, SMALL_CAP);
    cp_sink_buffer(&sink, text_b, SMALL_CAP - 1U);
    cp_json_write_init_sink(&w, &sink);
    cp_obl_item_write(&w, &set, &set.items[0], false);
    check((bool)(cp_json_write_finish(&w)
                 && has(text_b, "page 4\",\"withdrawn\":true}")
                 && has(text_b, "page 9\"}")),
          "the engineer signs which limit was taken back");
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
    r = judge(number, NULL, NULL, &m);
    const char *text = finding(&r);
    check((bool)(has(text, "\"waiver\":{\"by\":\"Test engineer\"")
                 && has(text, "\"risk\":\"Noise\"")), "who accepted the risk");
    m.kicad.verdict = CP_OBL_KICAD_VIOLATED;
    m.kicad.board_hash = BOARD;
    check((bool)(judge(number, NULL, NULL, &m).state == CP_OBL_FAIL),
          "a waiver does not cover a KiCad violation");
    m.kicad.verdict = CP_OBL_KICAD_NOT_RUN;
    m.error = 1;
    check((bool)(judge(number, NULL, NULL, &m).state == CP_OBL_WAIVED),
          "the error is in the range");
    m = measured(MM(5));
    m.error = 1;
    check((bool)(judge(number, NULL, NULL, &m).state == CP_OBL_FAIL),
          "the error is outside the range");
}

/* KiCad can find a violation that the native check does not see. A waiver of a
 * value does not cover this, and a waiver of a missing check does. */
static void test_waiver_kicad(void)
{
    static const CpOblKicad verdicts[] = {
        CP_OBL_KICAD_CLEAN, CP_OBL_KICAD_NOT_RUN, CP_OBL_KICAD_INCOMPLETE
    };
    CpOblStated limit = stated(CP_OBL_SOURCE_DATASHEET, true, MM(3),
                               "Data sheet X, page 9");
    for (size_t i = 0U; i < sizeof verdicts / sizeof verdicts[0]; ++i) {
        cp_obl_init(&set);
        uint32_t number = add(CP_OBL_CRITICAL_SPACING, "CLK", &limit, 1U);
        CpOblDecision waiver;
        memset(&waiver, 0, sizeof waiver);
        waiver.kind = CP_OBL_DECISION_WAIVE;
        waiver.number = number;
        waiver.board_hash = BOARD;
        waiver.has_accepted = true;
        waiver.accepted_low = MM(2);
        waiver.accepted_high = MM(9);
        (void)cp_copy(waiver.by, sizeof waiver.by, "Test engineer");
        (void)cp_copy(waiver.reason, sizeof waiver.reason, "Tested");
        (void)cp_copy(waiver.risk, sizeof waiver.risk, "Noise");
        (void)cp_copy(waiver.record, sizeof waiver.record, "record-5");
        check(cp_obl_decide(settled(&set), &waiver, NULL, &engineer, &error),
              "waive the value");
        CpOblMeasurement m = measured(MM(2));
        m.kicad.verdict = verdicts[i];
        m.kicad.board_hash = BOARD;
        CpOblResult r = judge(number, NULL, NULL, &m);
        check((bool)(r.state == CP_OBL_WAIVED && r.original == CP_OBL_FAIL
                     && r.kicad_missing == (i > 0U)), "KiCad did not say it");
        CpOblRelease out;
        cp_obl_release_begin(&out, &set, NULL, &engineer, DESIGN, BOARD);
        r = judge(number, NULL, NULL, &m);
        cp_obl_release_add(&out, &set, &r);
        cp_obl_release_end(&out, &set, NULL);
        check((bool)(out.blocks[CP_OBL_BLOCK_KICAD_PROOF_MISSING]
                     == (i > 0U ? 1U : 0U)), "it blocks a release");
        m.error = 1;
        check((bool)(judge(number, NULL, NULL, &m).state == CP_OBL_FAIL),
              "the error goes below the range");
        m.error = 0;
        waiver.has_accepted = false;
        waiver.accepted_low = 0;
        waiver.accepted_high = 0;
        check(cp_obl_decide(settled(&set), &waiver, NULL, &engineer, &error),
              "waive the check");
        r = judge(number, NULL, NULL, NULL);
        check((bool)(r.state == CP_OBL_WAIVED && !r.kicad_missing),
              "a waiver of the check covers KiCad too");
        m.has_value = false;
        m.none_found = true;
        m.note = "No other signal.";
        r = judge(number, NULL, NULL, &m);
        check((bool)(r.state == CP_OBL_PASS && r.kicad_missing == (i > 0U)),
              "a pass still needs KiCad");
    }
}

/* A measurement that contradicts itself, and an object that is not there. */
static void test_bad_measurement(void)
{
    CpOblStated limit = stated(CP_OBL_SOURCE_DATASHEET, false, MM(5),
                               "Data sheet X, page 12");
    cp_obl_init(&set);
    uint32_t number = add(CP_OBL_DECOUPLING_PIN_DISTANCE, "VDD", &limit, 1U);
    CpOblMeasurement m = measured(MM(1));
    m.low = MM(2);
    CpOblResult r = judge(number, NULL, NULL, &m);
    check((bool)(r.reason == CP_OBL_REASON_INCOMPLETE && !r.has_value),
          "the low end is above the high end");
    m = measured(MM(1));
    m.error = -1;
    r = judge(number, NULL, NULL, &m);
    check((bool)(r.reason == CP_OBL_REASON_INCOMPLETE && !r.has_value),
          "a negative error");
    m = measured(MM(1));
    m.object_missing = true;
    m.kicad.verdict = CP_OBL_KICAD_VIOLATED;
    m.kicad.board_hash = BOARD;
    r = judge(number, NULL, NULL, &m);
    check((bool)(r.state == CP_OBL_NOT_CHECKED
                 && r.reason == CP_OBL_REASON_OBJECT_MISSING),
          "an object that is not there explains the violation");
}

/* What a KiCad verdict depends on. */
static void test_proof_basis(void)
{
    cp_obl_init(&set);
    (void)add(CP_OBL_CRITICAL_SPACING, "CLK", NULL, 0U);
    CpOblChoice choices[6];
    memset(choices, 0, sizeof choices);
    choices[1].state = CP_OBL_LIMIT_CONFLICT;
    choices[2].limit.has_min = true;
    choices[3].limit.has_max = true;
    choices[4].limit.min = 1;
    choices[5].limit.max = 1;
    for (size_t i = 0U; i < 6U; ++i) {
        for (size_t k = 0U; k < i; ++k) {
            check((bool)(cp_obl_proof_basis(&set, &set.items[0], &choices[i])
                         != cp_obl_proof_basis(&set, &set.items[0],
                                               &choices[k])), "another limit");
        }
    }
}

/* What a waiver of a missing check covers, and what it does not. */
static void test_waiver_check(void)
{
    CpOblStated limit = stated(CP_OBL_SOURCE_DATASHEET, false, MM(2),
                               "Data sheet X, page 12");
    cp_obl_init(&set);
    uint32_t number = add(CP_OBL_DECOUPLING_PIN_DISTANCE, "VDD", &limit, 1U);
    CpOblMeasurement m = measured(MM(1));
    check(decide(CP_OBL_DECISION_WAIVE, number, NULL, &engineer), "waive");
    m.estimate = true;
    check((bool)(judge(number, NULL, NULL, &m).state == CP_OBL_WAIVED),
          "an estimate only");
    m.object_missing = true;
    check((bool)(judge(number, NULL, NULL, &m).state == CP_OBL_NOT_CHECKED),
          "an object is not there");
    m.object_missing = false;
    m.board_hash = BOARD + 1U;
    check((bool)(judge(number, NULL, NULL, &m).state == CP_OBL_NOT_CHECKED),
          "a check of another board");
    m.board_hash = BOARD;
    m.basis = 1U;
    CpOblResult r;
    cp_obl_judge(&set, &set.items[0], NULL, NULL, &m, BOARD, &r);
    check((bool)(r.state == CP_OBL_NOT_CHECKED
                 && r.reason == CP_OBL_REASON_OTHER_BASIS),
          "a check of another object");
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

/* A value from fills that are not current is only an estimate, also when it is inside or outside of the limit. */
static void test_old_fills(void)
{
    CpOblStated limit = stated(CP_OBL_SOURCE_DATASHEET, false, MM(2), "Data sheet X, page 12");
    cp_obl_init(&set);
    uint32_t number = add(CP_OBL_RETURN_GROUND_VIA_DISTANCE, "CLK", &limit, 1U);
    CpOblMeasurement m = measured(0);
    m.has_value = false;
    m.incomplete = true;
    m.note = "Fill all zones.";
    for (int64_t value = MM(1); value <= MM(3); value += MM(2)) {
        m.old_fills = (CpOblEstimate){true, value, value};
        CpOblResult r = judge(number, NULL, NULL, &m);
        const char *text = finding(&r);
        check((bool)(r.state == CP_OBL_NOT_CHECKED && !r.has_value), "an estimate has no result");
        check((bool)(has(text, "\"measured\":null")
                     && has(text, value == MM(1) ? "\"estimate\":{\"value\":1," : "\"estimate\":{\"value\":3,")),
              "the estimate has its own field");
    }
    m.has_value = true;
    CpOblResult r = judge(number, NULL, NULL, &m);
    check((bool)!has(finding(&r), "\"estimate\""), "no estimate beside a measured value");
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
    check(cp_obl_decide(settled(&set), &waiver, &confirmed, &engineer, &error),
          "waive");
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
    CpOblResult ask = judge(second, NULL, NULL, NULL);
    check(has(finding(&ask), "An engineer must check it"), "the question");
    CpOblMeasurement m = measured(0);
    m.kicad.verdict = CP_OBL_KICAD_CLEAN;
    m.kicad.board_hash = BOARD;
    m.note = "Nothing found.";
    CpOblResult r = judge(second, NULL, NULL, &m);
    check((bool)(r.state == CP_OBL_NOT_CHECKED && !r.has_value
                 && r.reason == CP_OBL_REASON_NO_MEASUREMENT),
          "no checker can check it");
    m.not_applicable = true;
    check((bool)(judge(second, NULL, NULL, &m).state == CP_OBL_NOT_CHECKED),
          "only an engineer can end it");
    check(decide(CP_OBL_DECISION_WAIVE, second, NULL, &engineer), "waive");
    r = judge(second, NULL, NULL, &m);
    check((bool)(r.state == CP_OBL_WAIVED && !has(finding(&r), "\"question\"")),
          "an engineer accepts the open risk");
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
    check((bool)(copy.count == 3U && copy.items[2].input_count == 2U
                 && cp_obl_active(&copy, &copy.items[0])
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
    check((bool)(copy.missing == 1U && copy.items[0].matched
                 && !copy.items[0].withdrawn), "a gap in the numbers is noticed");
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
    check(load_text(HEADER ITEM("OB-002", "decoupling.pin_distance", "mm")
                    ITEM("OB-001", "mechanics.height", "mm"),
                    "invalid_id"), "IDs that do not rise");
    check(load_text(HEADER ITEM("OB-002", "decoupling.pin_distance", "mm")
                    ITEM("OB-002", "mechanics.height", "mm"),
                    "invalid_id"), "an ID two times");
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

/* An edit of the file cannot hide that somebody took back a limit, or that the
 * design does not give the obligation any more. */
static void test_marks(const char *good)
{
    static const Change marks[] = {
        {"\"matched\":true", "\"matched\":false", NULL},
        {"\"withdrawn\":false", "\"withdrawn\":true", NULL}
    };
    for (size_t i = 0U; i < 2U; ++i) {
        check((bool)(change_text(good, &marks[i])
                     && cp_obl_load(&copy, text_b, strlen(text_b), &tree,
                                    &error)
                     && copy.items[0].matched == (i == 1U)
                     && copy.items[0].withdrawn == (i == 1U)),
              "the marks of the file");
    }
    static const char engine[] = HEADER ITEM("OB-001",
                                             "decoupling.pin_distance", "mm");
    static const Change left = {
        "\"matched\":true", "\"matched\":false", "invalid_marks"
    };
    check((bool)(change_text(engine, &left) && load_text(text_b, left.reason)),
          "an engine that does not give its obligation");
    static const Change agent = {
        "\"origin\":\"engine\"", "\"origin\":\"agent\"", "invalid_marks"
    };
    check((bool)(change_text(engine, &agent) && load_text(text_b, agent.reason)),
          "the engine gives an obligation of an agent");
    static const Change limit = {
        "\"limits\":[{\"origin\":\"engine\"",
        "\"limits\":[{\"origin\":\"handoff\"", "invalid_marks"
    };
    check((bool)(change_text(engine, &limit) && load_text(text_b, limit.reason)),
          "a limit of a handoff that does not give the obligation");
    static const Change steps[] = {
        {"\"origin\":\"handoff\"", "\"origin\":\"engine\"", "invalid_marks"},
        {"\"limits\":[{\"origin\":\"handoff\"",
         "\"limits\":[{\"origin\":\"agent\"", "invalid_marks"},
        {"\"inputs\":[{\"origin\":\"handoff\"",
         "\"inputs\":[{\"origin\":\"engine\"", NULL}
    };
    (void)snprintf(text_a, sizeof text_a, "%s", good);
    for (size_t i = 0U; i < 3U; ++i) {
        check(change_text(text_a, &steps[i]), "one more change");
        (void)snprintf(text_a, sizeof text_a, "%s", text_b);
        check(steps[i].reason != NULL
                  ? load_text(text_a, steps[i].reason)
                  : cp_obl_load(&copy, text_a, strlen(text_a), &tree, &error),
              "an input of a handoff that does not give the obligation");
    }
    static const Change units[] = {
        {"\"max\":2,\"unit\":\"mm\"", "\"max\":0.0001,\"unit\":\"um\"",
         "invalid_value"},
        {"\"max\":2,\"unit\":\"mm\"", "\"max\":0.001,\"unit\":\"um\"", NULL}
    };
    check((bool)(change_text(engine, &units[0])
                 && load_text(text_b, units[0].reason)),
          "a length that needs rounding");
    check((bool)(change_text(engine, &units[1])
                 && cp_obl_load(&copy, text_b, strlen(text_b), &tree, &error)
                 && copy.limits[0].limit.max == 1), "the smallest length");
}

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
        {"\"origin\":\"handoff\"", "\"origin\":\"agent\"", "invalid_marks"},
        {"\"origin\":\"handoff\"", "\"origin\":\"engine\"", "invalid_marks"},
        {"\"evidence\":\"Page 2\"",
         "\"evidence\":\"Page 2\",\"withdrawn\":true", "invalid_marks"},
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
        {"\"evidence\":\"Page 2\"", "\"evidence\":\"??\"", "missing_evidence"},
        {"\"evidence\":\"Page 2\"", "\"evidence\":\"- a2 -\"",
         "missing_evidence"},
        {"\"evidence\":\"Page 2\"", "\"evidence\":\"TBD\"", "missing_evidence"},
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
        {"\"expires\":\"2027-01-31\"", "\"expires\":\"2027-01-00\"",
         "invalid_decision"},
        {"\"statement\":\"s\"", "\"statement\":\"a\x7F" "b\"", "invalid_value"},
        {"fnv1a64:0000000000000001", "abc", "invalid_value"},
        {"\"by\":\"E\",", "", "missing_member"}
    };
    check(cp_obl_load(&copy, good, sizeof good - 1U, &tree, &error),
          "the unchanged file");
    for (size_t i = 0U; i < sizeof changes / sizeof changes[0]; ++i) {
        check((bool)(change_text(good, &changes[i])
                     && load_text(text_b, changes[i].reason)), changes[i].to);
    }
    test_marks(good);
    const char *decision = strstr(good, "{\"decision\"");
    const char *item = strstr(good, "{\"obligation\"");
    static const Change two = {"\"next\":2", "\"next\":3", NULL};
    check(change_text(good, &two), "one more ID");
    (void)snprintf(text_a, sizeof text_a, "%.9000s%s", text_b,
                   strstr(HEADER ITEM("OB-002", "decoupling.pin_distance",
                                      "mm"), "{\"obligation\""));
    check(load_text(text_a, "wrong_order"), "an obligation after a decision");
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
    limit.limit.scale = CP_OBL_PLANE_HEIGHTS;
    limit.limit.min = (CP_OBL_SCALE / 10) - 1;
    check(!cp_obl_state_limit(&set, number, &limit, &error),
          "less than a tenth of a plane height");
    limit.limit.min = CP_OBL_SCALE / 10;
    check((bool)(cp_obl_state_limit(&set, number, &limit, &error)
                 && cp_obl_withdraw_limit(&set, number, limit.source,
                                          limit.evidence, &error)),
          "a tenth of a plane height");
    limit.limit.scale = CP_OBL_ABSOLUTE;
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

/* A full project refuses a new obligation and stays as it is. */
static void test_capacity(void)
{
    for (int kind = 0; kind < 5; ++kind) {
        Design d;
        uint32_t number = 0U;
        cp_obl_init(&set);
        design(&d, CP_OBL_ORIGIN_AGENT);
        CpOblStated limits[2] = {d.limit, d.limit};
        limits[1].source = CP_OBL_SOURCE_CALCULATION;
        d.draft.limits = limits;
        d.draft.limit_count = 2U;
        size_t *const used[4] = {&set.object_count, &set.limit_count,
                                 &set.input_count, &set.names_used};
        const size_t most[4] = {(size_t)CP_OBL_MAX_OBJECTS,
            (size_t)CP_OBL_MAX_LIMITS, (size_t)CP_OBL_MAX_INPUTS,
            sizeof set.names};
        const size_t needed[4] = {1U, 2U, 1U, 5U}; /* "+5V" and an empty path. */
        if (kind == 4) {
            set.next = (uint32_t)CP_OBL_NUMBER_MAX;
        } else {
            *used[kind] = most[kind] - needed[kind] + 1U;
        }
        size_t limits_used = set.limit_count;
        check((bool)(!cp_obl_add(&set, &d.draft, &number, &error)
                     && cp_text_is(error.reason, "limit_exceeded")
                     && set.count == 0U && set.limit_count == limits_used),
              "a full project");
        if (kind == 4) {
            set.next--;
        } else {
            *used[kind] = most[kind] - needed[kind];
        }
        check(cp_obl_add(&set, &d.draft, &number, &error), "the last place");
        check((bool)(!cp_obl_state_limit(&set, 9U, &d.limit, &error)),
              "no such obligation");
    }
}

static bool drop(void *context, const char *data, size_t len)
{
    (void)context;
    return (bool)(data != NULL && len > 0U);
}

/* A project that is too large for one file. */
static void test_file_size(void)
{
    static char wide[CP_OBL_REASON_CAP];
    char name[CP_OBL_ID_CAP];
    bool ok = true;
    memset(wide, '"', sizeof wide - 1U);
    cp_obl_init(&set);
    settled(&set);
    for (uint32_t i = 1U; ok && i <= (uint32_t)CP_OBL_MAX_OBLIGATIONS; ++i) {
        CpOblDecision decision;
        memset(&decision, 0, sizeof decision);
        decision.kind = CP_OBL_DECISION_WAIVE;
        decision.number = i;
        decision.board_hash = BOARD;
        (void)cp_copy(decision.by, sizeof decision.by, "Test engineer");
        (void)cp_copy(decision.record, sizeof decision.record, "record-1");
        (void)cp_copy(decision.reason, sizeof decision.reason, wide);
        (void)cp_copy(decision.risk, sizeof decision.risk, wide);
        ok = (bool)(cp_obl_id(i, name, sizeof name)
                    && add(CP_OBL_HEAT_PAD_VIAS, name, NULL, 0U) == i
                    && cp_obl_dispute(&set, i, "agent", wide, &error)
                    && cp_obl_claim(&set, &decision, &error));
    }
    check(ok, "a large project");
    CpSink sink;
    cp_sink_blocks(&sink, text_a, SMALL_CAP, drop, NULL);
    check((bool)(!cp_obl_write(&set, &sink)
                 && sink.len > (size_t)CP_OBL_FILE_MAX_BYTES),
          "a file that nobody can load");
    check((bool)(!cp_obl_load(&copy, text_a,
                              (size_t)CP_OBL_FILE_MAX_BYTES + 1U, &tree, &error)
                 && cp_text_is(error.reason, "limit_exceeded")),
          "a file that is too large");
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
    check((bool)(bad_profile(PROFILE(RULE(VIEW("true", "s", ZERO) ","
                                          VIEW("true", "s", ZERO))),
                             "invalid_choice")), "two choices");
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

/* A file with the smallest distance that is given, and equal numbers of
 * changes for each distance. */
static size_t distance_file(int64_t distance, char *text)
{
    CpOblStated limit = stated(CP_OBL_SOURCE_DATASHEET, true, distance,
                               "Data sheet X, page 9");
    cp_obl_init(&set);
    (void)add(CP_OBL_OSCILLATOR_SIGNAL_DISTANCE, "XTAL", &limit, 1U);
    return store(&set, text);
}

static void load_and_accept(const char *text, size_t len)
{
    check(cp_obl_load(&set, text, len, &tree, &error), "load");
    derive(DESIGN);
    check((bool)(decide(CP_OBL_DECISION_ADOPT, 0U, &confirmed, &engineer)
                 && decide(CP_OBL_DECISION_ACCEPT, 1U, &confirmed, &engineer)),
          "adopt and accept");
}

/* A process that lives long can keep a result while the file changes. */
static void test_load_in_release(void)
{
    CpOblMeasurement m = measured(MM(2));
    CpOblRelease r;
    size_t easy = distance_file(MM(1), text_a);
    size_t hard = distance_file(MM(9), text_b);
    for (int place = 0; place < 3; ++place) {
        load_and_accept(text_a, easy);
        cp_obl_release_begin(&r, &set, &confirmed, &engineer, DESIGN, BOARD);
        CpOblResult old = judge(1U, &confirmed, NULL, &m);
        check((bool)(old.state == CP_OBL_PASS && !old.advisory), "it passes");
        if (place == 1) {
            load_and_accept(text_b, hard);
            cp_obl_release_begin(&r, &set, &confirmed, &engineer, DESIGN,
                                 BOARD);
        }
        cp_obl_release_add(&r, &set, &old);
        if (place == 2) {
            load_and_accept(text_b, hard);
        }
        cp_obl_release_end(&r, &set, &confirmed);
        check((bool)(r.approvable == (place == 0)
                     && r.blocks[CP_OBL_BLOCK_RESULT_MISSING]
                         == (place == 0 ? 0U : 1U)),
              "a result from before a load does not count");
    }
    uint32_t change = set.change;
    check((bool)(!cp_obl_load(&set, "x", 1U, &tree, &error)
                 && set.change > change), "a load that fails");
    change = set.change;
    cp_obl_init(&set);
    check(set.change > change, "an empty set");
    cp_obl_derive_begin(&set);
    check(cp_obl_load(&set, text_a, easy, &tree, &error), "in a round");
    cp_obl_derived(&set, DESIGN);
    check(set.derived == 0U, "a load ends the round");
}

/* An obligation with the longest texts that the set accepts. U+E0041 has no
 * visible mark, so the writer needs three bytes for each of its bytes. */
static void test_long_line(void)
{
    static const char mark[] = "\xF3\xA0\x81\x81";
    static char names[CP_OBL_OBJECTS_EACH][CP_OBL_NET_CAP];
    static char texts[CP_OBL_REASON_CAP];
    CpOblObject objects[CP_OBL_OBJECTS_EACH];
    CpOblDraft draft;
    uint32_t number = 0U;
    memset(objects, 0, sizeof objects);
    memset(&draft, 0, sizeof draft);
    memset(names, 0, sizeof names);
    memset(texts, 0, sizeof texts);
    for (size_t i = 0U; i < 127U * 4U; ++i) {
        texts[i] = mark[i % 4U];
    }
    for (size_t k = 0U; k < (size_t)CP_OBL_OBJECTS_EACH; ++k) {
        for (size_t i = 0U; i < 245U * 4U; ++i) {
            names[k][i] = mark[i % 4U];
        }
        objects[k].kind = CP_OBL_OBJECT_SYMBOL_PIN;
        objects[k].path = other_path;
        objects[k].name = names[k];
        objects[k].identity = 1U;
        (void)snprintf(objects[k].pin, sizeof objects[k].pin, "%.20s%02u",
                       texts, (unsigned)k);
    }
    CpOblInput inputs[2] = {current(CP_OBL_SOURCE_HANDOFF, MM(9) + 1),
                            current(CP_OBL_SOURCE_HANDOFF, MM(9) + 1)};
    inputs[0].kind = CP_OBL_INPUT_POWER;
    inputs[1].kind = CP_OBL_INPUT_AMBIENT;
    CpOblStated limits[CP_OBL_LIMITS_EACH];
    for (size_t i = 0U; i < (size_t)CP_OBL_LIMITS_EACH; ++i) {
        limits[i] = stated(CP_OBL_SOURCE_CALCULATION, false, MM(9) + 1, "");
        limits[i].stackup = 9U;
        (void)snprintf(limits[i].evidence, sizeof limits[i].evidence,
                       "%.248s%u", texts, (unsigned)i);
    }
    for (size_t i = 0U; i < 2U; ++i) {
        (void)snprintf(inputs[i].evidence, sizeof inputs[i].evidence, "%.252s",
                       texts);
        (void)snprintf(inputs[i].op_case, sizeof inputs[i].op_case, "%.44s",
                       texts);
    }
    char statement[CP_OBL_TEXT_CAP];
    (void)snprintf(statement, sizeof statement, "%.252s", texts);
    draft.rule = CP_OBL_HEAT_TEMPERATURE;
    draft.origin = CP_OBL_ORIGIN_HANDOFF;
    draft.statement = statement;
    draft.match = statement;
    draft.objects = objects;
    draft.object_count = (size_t)CP_OBL_OBJECTS_EACH;
    draft.limits = limits;
    draft.limit_count = (size_t)CP_OBL_LIMITS_EACH;
    draft.inputs = inputs;
    draft.input_count = 2U;
    size_t used = 0U;
    for (size_t k = 0U; k < (size_t)CP_OBL_OBJECTS_EACH; ++k) {
        used += strlen(names[k]) + strlen(other_path) + 2U;
    }
    /* Use exactly the largest number of bytes. */
    for (size_t k = 0U; used > (size_t)CP_OBL_NAMES_EACH; ++k) {
        char *name = names[k % (size_t)CP_OBL_OBJECTS_EACH];
        memset(&name[strlen(name) - 4U], 0, 4U);
        used -= 4U;
    }
    for (size_t k = 0U; used < (size_t)CP_OBL_NAMES_EACH; ++k) {
        names[k][strlen(names[k])] = 'x';
        used++;
    }
    cp_obl_init(&set);
    check((bool)(used == (size_t)CP_OBL_NAMES_EACH
                 && cp_obl_add(&set, &draft, &number, &error)), "the longest");
    draft.origin = CP_OBL_ORIGIN_ENGINE;
    draft.limit_count = 0U;
    check(cp_obl_add(&set, &draft, &number, &error), "of the engine");
    check((bool)(cp_obl_state_input(&set, 1U, &inputs[0], &error)
                 && cp_obl_state_input(&set, 1U, &inputs[1], &error)
                 && set.items[0].input_count == (size_t)CP_OBL_INPUTS_EACH),
          "of an agent");
    char person[CP_OBL_PERSON_CAP];
    (void)snprintf(person, sizeof person, "%.124s", texts);
    check(cp_obl_dispute(&set, 1U, person, texts, &error), "dispute");
    size_t len = store(&set, text_a);
    check((bool)(len > 200000U && cp_obl_load(&copy, text_a, len, &tree, &error)
                 && copy.count == 1U), "a load accepts what the set accepts");
    check(decide(CP_OBL_DECISION_ACCEPT, 1U, NULL, &engineer),
          "the engineer sees all of it");
    names[0][strlen(names[0])] = 'x';
    check((bool)(!cp_obl_add(&set, &draft, &number, &error)
                 && cp_text_is(error.reason, "limit_exceeded")
                 && set.count == 1U), "one byte more");
    /* No call can make this line, so make it here. */
    for (size_t k = 0U; k < set.object_count; ++k) {
        set.objects[k].name = names[1];
        set.objects[k].path = names[1];
    }
    CpSink sink;
    cp_sink_buffer(&sink, text_a, sizeof text_a);
    check(!cp_obl_write(&set, &sink), "a line that no load accepts");
}

/* A part left the design. Only a round can say that it is there again. */
static void test_identity_outside(void)
{
    CpOblMeasurement m = measured(MM(8));
    uint64_t known[CP_OBL_OBJECTS_EACH];
    CpOblObject objects[2U + CP_OBL_ROLE_COUNT];
    CpOblDraft draft;
    uint32_t number = 0U;
    memset(&draft, 0, sizeof draft);
    draft.rule = CP_OBL_OSCILLATOR_SIGNAL_DISTANCE;
    draft.origin = CP_OBL_ORIGIN_AGENT;
    draft.statement = "Statement";
    draft.match = "Test circuit";
    draft.objects = objects;
    draft.object_count = with_roles(draft.rule, "XTAL", objects);
    for (size_t i = 0U; i < draft.object_count; ++i) {
        known[i] = 1U;
    }
    for (int kind = 0; kind < 3; ++kind) {
        cp_obl_init(&set);
        check(cp_obl_add(&set, &draft, &number, &error), "of an agent");
        derive(DESIGN);
        check(decide(CP_OBL_DECISION_ADOPT, 0U, &confirmed, &engineer),
              "adopt");
        check(release(&confirmed, &engineer, DESIGN, MM(8)).approvable,
              "the part is there");
        cp_obl_derive_begin(&set);
        if (kind == 2) {
            check(cp_obl_derive_identity(&set, 1U, known, draft.object_count,
                                         &error), "in the round");
        }
        cp_obl_derived(&set, DESIGN);
        if (kind == 0) {
            check(cp_obl_add(&set, &draft, &number, &error), "the old draft");
        } else {
            check(cp_obl_derive_identity(&set, 1U, known, draft.object_count,
                                         &error), "after the round");
        }
        CpOblRelease r = release(&confirmed, &engineer, DESIGN, MM(8));
        check((bool)(r.approvable == (kind == 2)
                     && r.blocks[CP_OBL_BLOCK_NOT_DERIVED]
                         == (kind == 2 ? 0U : 1U)),
              "an identity outside a round is not of the design");
        check(!judge(1U, &confirmed, NULL, &m).advisory || kind != 2, "known");
    }
}

/* Each part of a value counts as a change, and an equal value does not. */
static void test_each_change(void)
{
    Design d;
    cp_obl_init(&set);
    design(&d, CP_OBL_ORIGIN_HANDOFF);
    d.limit.source = CP_OBL_SOURCE_CALCULATION;
    d.limit.stackup = 3U;
    for (int step = 0; step < 7; ++step) {
        uint32_t change = set.change;
        if (step == 1) {
            d.limit.stackup = 4U;
        } else if (step == 2) {
            d.input.source = CP_OBL_SOURCE_DATASHEET;
        } else if (step == 3) {
            (void)cp_copy(d.input.op_case, sizeof d.input.op_case, "start");
        } else if (step == 4) {
            (void)cp_copy(d.input.evidence, sizeof d.input.evidence, "Sheet 8");
        } else if (step == 5) {
            d.draft.unconfirmed = true;
        }
        check((bool)(readd(&d) && (set.change != change) == (step != 6)),
              "a change of one part");
        const CpOblStated *limit = &set.limits[set.items[0].limits[0]];
        const CpOblInput *input = &set.inputs[set.items[0].inputs[0]];
        check((bool)(limit->stackup == d.limit.stackup
                     && input->source == d.input.source
                     && cp_text_is(input->op_case, d.input.op_case)
                     && cp_text_is(input->evidence, d.input.evidence)
                     && set.items[0].unconfirmed == d.draft.unconfirmed),
              "the new value counts");
    }
    CpOblInput cold = current(CP_OBL_SOURCE_HANDOFF, -40 * CP_OBL_SCALE);
    check((bool)!cp_obl_state_input(&set, 1U, &cold, &error),
          "a negative current");
    cold.kind = CP_OBL_INPUT_AMBIENT;
    size_t len = 0U;
    uint32_t heat = add(CP_OBL_HEAT_TEMPERATURE, "HOT", NULL, 0U);
    check((bool)(cp_obl_state_input(&set, heat, &cold, &error)
                 && (len = store(&set, text_a)) > 0U
                 && cp_obl_load(&copy, text_a, len, &tree, &error)),
          "a cold ambient");
    CpOblMeasurement m = measured(10000);
    CpOblResult r = judge(1U, NULL, NULL, &m);
    check(has(finding(&r), "\"unconfirmed\":true"), "the reply says it");
}

static bool signs_act(const char *part)
{
    CpSink sink;
    CpJsonWriter w;
    memset(text_b, 0, SMALL_CAP);
    cp_sink_buffer(&sink, text_b, SMALL_CAP - 1U);
    cp_json_write_init_sink(&w, &sink);
    cp_obl_item_write(&w, &set, &set.items[0], false);
    return (bool)(cp_json_write_finish(&w) && has(text_b, part));
}

/* The engineer signs all that the decision depends on. */
static void test_signed_content(void)
{
    Design d;
    cp_obl_init(&set);
    design(&d, CP_OBL_ORIGIN_HANDOFF);
    d.draft.rule = CP_OBL_CRITICAL_LAYERS;
    d.draft.limit_count = 0U;
    d.draft.input_count = 0U;
    check(readd(&d), "optional");
    check((bool)(!set.items[0].mandatory && signs_act("\"mandatory\":false")
                 && signs_act("\"unconfirmed\":false")
                 && signs_act("\"withdrawn\":false")
                 && signs_act("fnv1a64:0000000000000001")), "the first content");
    uint32_t change = set.change;
    d.draft.mandatory = true;
    check((bool)(readd(&d) && set.items[0].mandatory && set.change != change
                 && signs_act("\"mandatory\":true")), "now mandatory");
    check((bool)(!decide(CP_OBL_DECISION_REMOVE, 1U, NULL, NULL)
                 && cp_obl_active(&set, &set.items[0])), "no agent removes it");
    d.draft.mandatory = false;
    d.draft.unconfirmed = true;
    check((bool)(readd(&d) && set.items[0].mandatory
                 && signs_act("\"mandatory\":true")
                 && signs_act("\"unconfirmed\":true")), "it stays mandatory");
    set.items[0].withdrawn = true;
    check(signs_act("\"withdrawn\":true"), "something was taken back");
    cp_obl_init(&set);
    d.draft.mandatory = true;
    check((bool)(readd(&d) && set.items[0].mandatory
                 && !decide(CP_OBL_DECISION_REMOVE, 1U, NULL, NULL)
                 && cp_text_is(error.reason, "engineer_required")),
          "the handoff makes an optional rule mandatory");
}

/* Two pins of one part are two objects, and each kind has its own members. */
static void test_wrong_objects(void)
{
    static const CpOblObjectKind kinds[] = {
        CP_OBL_OBJECT_PIN, CP_OBL_OBJECT_SYMBOL_PIN, CP_OBL_OBJECT_PART,
        CP_OBL_OBJECT_SYMBOL, CP_OBL_OBJECT_NET
    };
    for (size_t i = 0U; i < sizeof kinds / sizeof kinds[0]; ++i) {
        for (unsigned members = 0U; members < 8U; ++members) {
            CpOblObject object;
            CpOblDraft draft;
            uint32_t number = 0U;
            memset(&object, 0, sizeof object);
            memset(&draft, 0, sizeof draft);
            object.kind = kinds[i];
            object.name = "N";
            if ((members & 1U) != 0U) {
                (void)cp_copy(object.uuid, sizeof object.uuid, uuid_a);
            }
            if ((members & 2U) != 0U) {
                (void)cp_copy(object.pin, sizeof object.pin, "1");
            }
            object.path = (members & 4U) != 0U ? sheet_path : NULL;
            draft.rule = CP_OBL_HEAT_PAD_VIAS;
            draft.statement = "s";
            draft.match = "m";
            draft.objects = &object;
            draft.object_count = 1U;
            static const unsigned right[] = {3U, 6U, 1U, 4U, 0U};
            cp_obl_init(&set);
            check((bool)(cp_obl_add(&set, &draft, &number, &error)
                         == (members == right[i])), "the members of the kind");
        }
    }
    CpOblObject pins[3];
    CpOblDraft draft;
    uint32_t first = 0U;
    uint32_t second = 0U;
    memset(pins, 0, sizeof pins);
    memset(&draft, 0, sizeof draft);
    for (size_t i = 0U; i < 3U; ++i) {
        pins[i].kind = CP_OBL_OBJECT_PIN;
        (void)cp_copy(pins[i].uuid, sizeof pins[i].uuid, uuid_a);
        (void)cp_copy(pins[i].pin, sizeof pins[i].pin, i == 0U ? "1" : "2");
    }
    draft.rule = CP_OBL_HEAT_PAD_VIAS;
    draft.statement = "s";
    draft.match = "m";
    draft.objects = pins;
    draft.object_count = 2U;
    cp_obl_init(&set);
    check(cp_obl_add(&set, &draft, &first, &error), "two pins of one part");
    draft.object_count = 1U;
    check((bool)(cp_obl_add(&set, &draft, &second, &error) && second != first),
          "one pin only");
    draft.object_count = 3U;
    check((bool)(!cp_obl_add(&set, &draft, &second, &error)
                 && cp_text_is(error.reason, "duplicate_object")),
          "one pin two times");
    CpOblObject sides[5] = {net("U1", CP_OBL_ROLE_SUBJECT),
        net("GND1", CP_OBL_ROLE_REFERENCE), net("GND2", CP_OBL_ROLE_REFERENCE),
        net("GND3", CP_OBL_ROLE_REFERENCE)};
    draft.rule = CP_OBL_ISOLATION_CLEARANCE;
    draft.objects = sides;
    draft.object_count = 4U;
    check((bool)(!cp_obl_add(&set, &draft, &second, &error)
                 && cp_text_is(error.reason, "missing_role")), "three sides");
}

/* A refused draft of the design changes nothing. */
static void test_full_limits(void)
{
    Design d;
    CpOblStated many[CP_OBL_LIMITS_EACH];
    cp_obl_init(&set);
    design(&d, CP_OBL_ORIGIN_HANDOFF);
    for (size_t i = 0U; i < (size_t)CP_OBL_LIMITS_EACH; ++i) {
        many[i] = d.limit;
        (void)snprintf(many[i].evidence, sizeof many[i].evidence,
                       "Data sheet U3, page %u", (unsigned)i + 10U);
    }
    d.draft.limits = many;
    d.draft.limit_count = (size_t)CP_OBL_LIMITS_EACH - 1U;
    check(readd(&d), "seven of the handoff");
    check(cp_obl_state_limit(&set, 1U, &many[7], &error), "one of an agent");
    uint32_t change = set.change;
    d.draft.limit_count = (size_t)CP_OBL_LIMITS_EACH;
    d.draft.statement = "Another statement";
    check((bool)(!readd(&d) && set.change == change
                 && set.items[0].limit_count == (size_t)CP_OBL_LIMITS_EACH
                 && !cp_text_is(set.items[0].statement, d.draft.statement)),
          "no place for the eighth");
    many[0].limit.max = 1;
    (void)cp_copy(many[0].evidence, sizeof many[0].evidence, "Other sheet");
    d.draft.limit_count = (size_t)CP_OBL_LIMITS_EACH - 1U;
    check((bool)(readd(&d)
                 && set.items[0].limit_count == (size_t)CP_OBL_LIMITS_EACH),
          "a new limit takes the place of the old one");
}

/* What cp_obl_decide and cp_obl_claim refuse. */
static void test_bad_decisions(void)
{
    cp_obl_init(&set);
    (void)add(CP_OBL_DECOUPLING_PIN_DISTANCE, "VDD", NULL, 0U);
    CpOblDecision good;
    memset(&good, 0, sizeof good);
    good.kind = CP_OBL_DECISION_WAIVE;
    good.number = 1U;
    good.board_hash = BOARD;
    good.has_accepted = true;
    good.accepted_low = 1;
    good.accepted_high = 2;
    (void)cp_copy(good.by, sizeof good.by, "Test engineer");
    (void)cp_copy(good.reason, sizeof good.reason, "Tested");
    (void)cp_copy(good.record, sizeof good.record, "record-6");
    CpOblDecision bad = good;
    check((bool)(!cp_obl_decide(settled(&set), &bad, NULL, &engineer, &error)
                 && cp_text_is(error.reason, "missing_reason")), "no risk");
    (void)cp_copy(good.risk, sizeof good.risk, "Noise");
    bad = good;
    bad.accepted_low = 3;
    check((bool)(!cp_obl_claim(&set, &bad, &error)
                 && cp_text_is(error.reason, "invalid_decision")),
          "the low end is above the high end");
    check((bool)(cp_obl_claim(&set, &good, &error)
                 && !cp_obl_claim(&set, &good, &error)
                 && cp_text_is(error.reason, "duplicate_decision")),
          "two claims");
    bad = good;
    bad.kind = CP_OBL_DECISION_ADOPT;
    bad.board_hash = 0U;
    bad.has_accepted = false;
    check((bool)(!cp_obl_decide(&set, &bad, &confirmed, &engineer, &error)
                 && cp_text_is(error.reason, "invalid_decision")),
          "a profile has no number");
    bad.number = 0U;
    check(cp_obl_decide(&set, &bad, &confirmed, &engineer, &error), "adopt");
    CpLayoutProfile *profile = &confirmed;
    check(cp_profile_adopted(profile, &set), "adopted");
    set.profile_revision[0] = 'x';
    check(!cp_profile_adopted(profile, &set), "another revision");
}

/* Each change of the decisions makes the earlier results old. */
static void test_change_of_decision(void)
{
    cp_obl_init(&set);
    (void)add(CP_OBL_DECOUPLING_PIN_DISTANCE, "VDD", NULL, 0U);
    uint32_t change = set.change;
    check((bool)(decide(CP_OBL_DECISION_WAIVE, 1U, NULL, &engineer)
                 && set.change != change), "waive");
    change = set.change;
    check((bool)(cp_obl_verify(&set, NULL, &engineer) == 0U
                 && set.change == change), "nothing changed");
    check((bool)(cp_obl_verify(&set, NULL, NULL) == 1U
                 && set.change != change), "the proof is gone");
    change = set.change;
    check((bool)(cp_obl_restore(&set, 1U, &error) && set.change != change),
          "restore");
    Design d;
    CpOblRelease r;
    cp_obl_init(&set);
    design(&d, CP_OBL_ORIGIN_HANDOFF);
    check(readd(&d), "of the handoff");
    cp_obl_derive_begin(&set);
    cp_obl_derived(&set, DESIGN);
    change = set.change;
    check(set.items[0].withdrawn, "the handoff left");
    cp_obl_derive_begin(&set);
    check((bool)(readd(&d) && set.items[0].origin == CP_OBL_ORIGIN_HANDOFF),
          "it is back");
    cp_obl_derived(&set, DESIGN);
    r = release(NULL, &engineer, DESIGN, 10000);
    check((bool)(r.blocks[CP_OBL_BLOCK_LIMIT_NOT_ACCEPTED] == 1U
                 && r.advisory), "not accepted");
}

/* A violation of KiCad on this board, beside a native check of an old board. */
static void test_old_check(void)
{
    CpOblStated limit = stated(CP_OBL_SOURCE_DATASHEET, true, MM(3),
                               "Data sheet X, page 9");
    for (int kind = 0; kind < 3; ++kind) {
        cp_obl_init(&set);
        (void)add(CP_OBL_CRITICAL_SPACING, "CLK", &limit, 1U);
        CpOblMeasurement m = measured(MM(4));
        CpOblResult r;
        m.note = "Old note";
        m.fix = "{\"move\":1}";
        m.has_predicted = true;
        m.board_hash = kind == 1 ? BOARD + 1U : BOARD;
        m.basis = cp_obl_basis(&set, &set.items[0]) + (kind == 2 ? 1U : 0U);
        m.kicad.verdict = CP_OBL_KICAD_VIOLATED;
        m.kicad.board_hash = BOARD;
        cp_obl_choose(&set, &set.items[0], NULL, NULL, &r.choice);
        m.kicad.basis = cp_obl_proof_basis(&set, &set.items[0], &r.choice);
        cp_obl_judge(&set, &set.items[0], NULL, NULL, &m, BOARD, &r);
        const char *text = finding(&r);
        check((bool)(r.state == CP_OBL_FAIL
                     && has(text, "\"kicad\":\"violated\"")
                     && has(text, "Old note") == (kind == 0)
                     && has(text, "\"fix\"") == (kind == 0)
                     && has(text, "\"examined\"") == (kind == 0)
                     && has(text, "\"predicted\"") == (kind == 0)),
              "no note and no edit of an old check");
    }
}

/* A minimum and a maximum of two sources agree if there is a value between. */
static void test_o8_bounds(void)
{
    static const struct {
        bool first_min;
        bool min;
        int64_t first;
        int64_t second;
        bool disagree;
    } cases[] = {
        {true, false, MM(1), MM(5), false}, {true, false, MM(5), MM(5), false},
        {true, false, MM(6), MM(5), true}, {true, true, MM(5), MM(5), false},
        {true, true, MM(5), MM(6), true}, {false, false, MM(5), MM(5), false},
        {false, false, MM(5), MM(6), true}
    };
    CpOblMeasurement m = measured(MM(3));
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        for (int order = 0; order < 2; ++order) {
            cp_obl_init(&set);
            CpOblStated one = stated(CP_OBL_SOURCE_DATASHEET,
                                     cases[i].first_min, cases[i].first, "Data sheet X, page 1");
            CpOblStated two = stated(CP_OBL_SOURCE_HANDOFF, cases[i].min,
                                     cases[i].second, "Handoff 2");
            uint32_t number = add(CP_OBL_GENERAL_DISTANCE, "T1",
                                  order == 0 ? &one : &two, 1U);
            check(cp_obl_state_limit(&set, number, order == 0 ? &two : &one,
                                     &error), "the other source");
            CpOblResult r = judge(number, NULL, NULL, &m);
            check((bool)(r.choice.disagree == cases[i].disagree),
                  "the two sources");
        }
    }
    cp_obl_init(&set);
    CpProfileRule *rule = &confirmed.rules[CP_OBL_GENERAL_DISTANCE];
    CpProfileRule old = *rule;
    *rule = confirmed.rules[CP_OBL_RETURN_GROUND_SPLITS];
    uint32_t number = add(CP_OBL_GENERAL_DISTANCE, "T1", NULL, 0U);
    check(judge(number, &confirmed, NULL, &m).choice.disagree, "no number");
    rule->chosen = 1U - rule->chosen;
    CpOblResult r = judge(number, &confirmed, NULL, &m);
    check((bool)(r.choice.disagree && r.reason == CP_OBL_REASON_NO_LIMIT),
          "the chosen one has no number");
    char plain[SMALL_CAP / 64U];
    size_t bare = 0U;
    for (size_t i = 0U; i < r.choice.view_count; ++i) {
        const CpOblView *view = &r.choice.views[i];
        if (!view->has_limit) {
            (void)snprintf(plain, sizeof plain,
                           "{\"source\":\"%s\",\"evidence\"",
                           cp_obl_source_name(view->source));
            check(has(finding(&r), plain), "no unit without a number");
            bare++;
        }
    }
    check(bare > 0U, "a source without a number");
    *rule = old;
}

/* The reply names the first obligation of a reason. */
static void test_first_of_block(void)
{
    static const char *const names[] = {"A", "B", "C", "D"};
    cp_obl_init(&set);
    for (size_t i = 0U; i < 4U; ++i) {
        (void)add(CP_OBL_CRITICAL_LAYERS, names[i], NULL, 0U);
    }
    derive(DESIGN);
    check(decide(CP_OBL_DECISION_REMOVE, 1U, NULL, NULL), "remove one");
    CpOblMeasurement m = measured(0);
    for (uint32_t skipped = 0U; skipped < 5U; ++skipped) {
        CpOblRelease r;
        cp_obl_release_begin(&r, &set, NULL, &engineer, DESIGN, BOARD);
        for (uint32_t i = 2U; i < 5U; ++i) {
            CpOblResult one = judge(i, NULL, NULL, &m);
            if (i != skipped) {
                cp_obl_release_add(&r, &set, &one);
            }
        }
        if (skipped == 1U) {
            check(cp_obl_restore(&set, 1U, &error), "a change");
        }
        cp_obl_release_end(&r, &set, NULL);
        size_t missing = skipped == 0U ? 0U : skipped == 1U ? 4U : 1U;
        /* After the first change, the obligation 1 is in force too. */
        missing = skipped > 1U ? 2U : missing;
        check((bool)(r.blocks[CP_OBL_BLOCK_RESULT_MISSING] == missing
                     && r.first[CP_OBL_BLOCK_RESULT_MISSING]
                         == (skipped == 0U ? 0U : 1U)), "the first one");
    }
    check(decide(CP_OBL_DECISION_REMOVE, 1U, NULL, NULL), "remove it again");
    CpOblRelease r;
    cp_obl_release_begin(&r, &set, NULL, &engineer, DESIGN, BOARD);
    CpOblResult two = judge(2U, NULL, NULL, &m);
    CpOblResult four = judge(4U, NULL, NULL, &m);
    cp_obl_release_add(&r, &set, &two);
    cp_obl_release_add(&r, &set, &four);
    cp_obl_release_end(&r, &set, NULL);
    check((bool)(r.first[CP_OBL_BLOCK_RESULT_MISSING] == 3U), "in the middle");
    cp_obl_release_begin(&r, &set, NULL, &engineer, DESIGN, BOARD);
    two = judge(2U, NULL, NULL, &m);
    cp_obl_release_add(&r, &set, &two);
    cp_obl_release_end(&r, &set, NULL);
    check((bool)(r.first[CP_OBL_BLOCK_RESULT_MISSING] == 3U), "at the end");
    check((bool)(decide(CP_OBL_DECISION_ADOPT, 0U, &confirmed, &engineer)
                 && decide(CP_OBL_DECISION_ACCEPT, 4U, NULL, &engineer)
                 && decide(CP_OBL_DECISION_ACCEPT, 3U, NULL, &engineer)),
          "decide");
    cp_obl_release_begin(&r, &set, NULL, NULL, DESIGN, BOARD);
    check((bool)(r.blocks[CP_OBL_BLOCK_DECISION_UNPROVEN] == 3U
                 && r.first[CP_OBL_BLOCK_DECISION_UNPROVEN] == 3U),
          "no proof");
    cp_obl_init(&set);
    for (size_t i = 0U; i < 4U; ++i) {
        (void)add(CP_OBL_CRITICAL_LAYERS, names[i], NULL, 0U);
    }
    set.items[2].number = 4U;
    set.items[3].number = 6U;
    set.next = 7U;
    size_t len = store(&set, text_a);
    check((bool)(cp_obl_load(&copy, text_a, len, &tree, &error)
                 && copy.missing == 2U), "two gaps");
    cp_obl_release_begin(&r, &copy, NULL, &engineer, DESIGN, BOARD);
    cp_obl_release_end(&r, &copy, NULL);
    check((bool)(r.blocks[CP_OBL_BLOCK_OBLIGATION_MISSING] == 2U
                 && r.first[CP_OBL_BLOCK_OBLIGATION_MISSING] == 3U),
          "the first gap");
    cp_obl_init(&copy);
    check((bool)(copy.missing == 0U && copy.adopted_hash == 0U),
          "an empty set has no gap");
}

/* An optional obligation without a confirmation, and a current of an agent. */
static void test_more_blocks(void)
{
    Design d;
    cp_obl_init(&set);
    design(&d, CP_OBL_ORIGIN_HANDOFF);
    d.draft.rule = CP_OBL_CRITICAL_LAYERS;
    d.draft.unconfirmed = true;
    d.draft.limit_count = 0U;
    d.draft.input_count = 0U;
    cp_obl_derive_begin(&set);
    check(readd(&d), "optional");
    cp_obl_derived(&set, DESIGN);
    CpOblRelease r = release(&confirmed, &engineer, DESIGN, 0);
    check((bool)(r.blocks[CP_OBL_BLOCK_OBLIGATION_UNCONFIRMED] == 1U
                 && !set.items[0].mandatory), "not confirmed");
    CpOblMeasurement m = measured(0);
    check(judge(1U, NULL, NULL, &m).advisory, "no limit is advisory");
    CpProfileRule *rule = &confirmed.rules[CP_OBL_CURRENT_DENSITY];
    CpProfileRule old = *rule;
    *rule = confirmed.rules[CP_OBL_DECOUPLING_VALUE_RATIO];
    cp_obl_init(&set);
    design(&d, CP_OBL_ORIGIN_AGENT);
    d.draft.limit_count = 0U;
    check(readd(&d), "a current of an agent");
    derive(DESIGN);
    check(decide(CP_OBL_DECISION_ADOPT, 0U, &confirmed, &engineer), "adopt");
    r = release(&confirmed, &engineer, DESIGN, CP_OBL_SCALE);
    check(only_block(&r, CP_OBL_BLOCK_LIMIT_NOT_ACCEPTED, 1U),
          "nobody accepted the current");
    check(decide(CP_OBL_DECISION_ACCEPT, 1U, &confirmed, &engineer), "accept");
    r = release(&confirmed, &engineer, DESIGN, CP_OBL_SCALE);
    check(r.approvable, "accepted");
    *rule = old;
    cp_obl_init(&set);
    (void)add(CP_OBL_OSCILLATOR_SIGNAL_DISTANCE, "XTAL", NULL, 0U);
    cp_obl_derive_begin(&set);
    cp_obl_derived(&set, DESIGN);
    check(decide(CP_OBL_DECISION_ADOPT, 0U, &confirmed, &engineer), "adopt");
    r = release(&confirmed, &engineer, DESIGN, MM(8));
    check((bool)(only_block(&r, CP_OBL_BLOCK_OBJECT_UNKNOWN, 1U)
                 && r.advisory), "only the object is not known");
}

/* A new input is a change, and the correct one of two leaves. */
static void test_input_changes(void)
{
    Design d;
    CpOblInput both[2] = {current(CP_OBL_SOURCE_HANDOFF, MM(1)),
                          current(CP_OBL_SOURCE_HANDOFF, 25 * CP_OBL_SCALE)};
    both[1].kind = CP_OBL_INPUT_AMBIENT;
    cp_obl_init(&set);
    design(&d, CP_OBL_ORIGIN_HANDOFF);
    d.draft.rule = CP_OBL_HEAT_TEMPERATURE;
    d.draft.limit_count = 0U;
    d.draft.inputs = &both[1];
    check(readd(&d), "the ambient only");
    uint32_t change = set.change;
    d.draft.inputs = both;
    d.draft.input_count = 2U;
    check((bool)(!readd(&d) && set.change == change), "a current");
    both[0].kind = CP_OBL_INPUT_POWER;
    check((bool)(readd(&d) && set.change != change
                 && set.items[0].input_count == 2U), "a new input");
    d.draft.inputs = &both[0];
    d.draft.input_count = 1U;
    check((bool)(readd(&d) && set.items[0].input_count == 1U
                 && set.inputs[set.items[0].inputs[0]].kind
                     == CP_OBL_INPUT_POWER), "the ambient leaves");
    both[0].evidence[0] = '\0';
    check((bool)!readd(&d), "an input needs evidence");
    (void)cp_copy(both[0].evidence, sizeof both[0].evidence, "Handoff 7");
    set.input_count = (size_t)CP_OBL_MAX_INPUTS;
    check(readd(&d), "an equal draft needs no new place");
    d.draft.inputs = both;
    d.draft.input_count = 2U;
    d.draft.statement = "Another statement";
    check((bool)(!readd(&d) && cp_text_is(error.reason, "limit_exceeded")
                 && !cp_text_is(set.items[0].statement, "Another statement")),
          "a full project changes nothing");
    cp_obl_init(&set);
    CpOblStated limit = stated(CP_OBL_SOURCE_DATASHEET, false, MM(2), "Page 9");
    limit.withdrawn = true;
    uint32_t number = add(CP_OBL_DECOUPLING_PIN_DISTANCE, "VDD", NULL, 0U);
    check((bool)(cp_obl_state_limit(&set, number, &limit, &error)
                 && !set.limits[set.items[0].limits[0]].withdrawn),
          "a caller cannot give a withdrawn limit");
}

/* Two equal parts are two obligations, also without another difference. */
static void test_two_parts(void)
{
    CpOblObject part;
    CpOblDraft draft;
    uint32_t first = 0U;
    uint32_t second = 0U;
    memset(&part, 0, sizeof part);
    memset(&draft, 0, sizeof draft);
    part.kind = CP_OBL_OBJECT_PART;
    part.name = "U1";
    (void)cp_copy(part.uuid, sizeof part.uuid, uuid_a);
    draft.rule = CP_OBL_HEAT_PAD_VIAS;
    draft.statement = "s";
    draft.match = "m";
    draft.objects = &part;
    draft.object_count = 1U;
    cp_obl_init(&set);
    check(cp_obl_add(&set, &draft, &first, &error), "one part");
    uint64_t key = set.items[0].key;
    part.uuid[0] = part.uuid[0] == 'a' ? 'b' : 'a';
    check((bool)(cp_obl_add(&set, &draft, &second, &error) && second != first
                 && set.items[1].key != key), "another part");
}

/* The flags again, so that a change of the table alone fails. For example, an
 * agent can remove an obligation of a rule that is not mandatory. An M is
 * mandatory, K needs KiCad, B is for the board, N permits none found. */
static void test_rule_flags(void)
{
    static const char *const flags[CP_OBL_RULE_COUNT] = {
        "decoupling.pin_distance M--- 2 0 0",
        "decoupling.loop_inductance M--- 6 0 0",
        "decoupling.own_ground_via M--- 4 0 0",
        "decoupling.thin_connection M--- 0 0 0",
        "decoupling.value_ratio ---- 2 0 0",
        "decoupling.value_order ---- 2 0 0",
        "switching.loop_length M--- 0 0 0",
        "switching.loop_layers M--- 0 0 0",
        "switching.node_area M--- 0 0 0",
        "switching.feedback_distance M--N 8 0 2",
        "oscillator.chip_distance M--- 2 0 0",
        "oscillator.other_side M--- 2 0 0",
        "oscillator.board_edge_distance M--- 0 0 1",
        "oscillator.plane_edge_distance M--- 4 0 1",
        "oscillator.connector_distance M--N 0 0 2",
        "oscillator.ground_gaps M--- 4 0 0",
        "oscillator.signals_beneath M--- 4 0 0",
        "oscillator.signal_distance M--N 4 0 2",
        "matching.group_spread MK-- 0 0 0",
        "matching.pair_skew MK-- 0 0 0",
        "matching.via_difference MK-- 0 0 0",
        "matching.layers M--- 0 0 0",
        "pair.width M--- 0 0 0",
        "pair.gap MK-- 0 0 0",
        "pair.uncoupled_length MK-- 0 0 0",
        "pair.unpaired_vias M--- 0 0 0",
        "pair.spacing M--N 0 0 2",
        "impedance.single M--- 0 0 0",
        "impedance.differential M--- 0 0 0",
        "impedance.trace_width MK-- 0 0 0",
        "return.plane_crossings M--- 0 0 0",
        "return.missing_ground_via M--- 4 0 0",
        "return.ground_via_distance M--N 4 0 0",
        "return.unconnected_copper M-B- 0 0 0",
        "return.ground_splits M-B- 4 0 0",
        "stackup.plane_distance M-B- 0 0 3",
        "stackup.asymmetry M-B- 0 0 0",
        "critical.clock_edge_distance M--- 0 0 1",
        "critical.reset_edge_distance M--- 0 0 1",
        "critical.layers ---- 0 0 0",
        "critical.spacing MK-N 0 0 2",
        "critical.guard_ring_gaps M--- 4 0 0",
        "current.copper_width MK-- 0 0 0",
        "current.via_count M--N 0 0 0",
        "current.voltage_drop M--- 0 5 0",
        "current.density M--- 0 1 0",
        "current.temperature M--- 0 5 0",
        "heat.pad_vias M--- 0 0 0",
        "heat.plane_contact M--- 0 0 0",
        "heat.copper_area ---- 0 0 0",
        "heat.sensitive_distance M--- 8 0 2",
        "heat.temperature M--- 0 6 0",
        "protection.connector_distance M--- 2 0 0",
        "protection.path_order M--- 2 0 0",
        "protection.side_branch M--- 0 0 0",
        "protection.trace_width M--- 0 0 0",
        "protection.ground_via_distance M--- 4 0 0",
        "protection.filter_coupling M--- 2 0 0",
        "isolation.clearance MK-- 4 0 2",
        "isolation.creepage MK-- 4 0 0",
        "isolation.bridges M--- 4 0 0",
        "sense.off_pad_starts M--- 2 0 0",
        "sense.unpaired_length M--- 2 0 0",
        "sense.parts_between M--- 2 0 0",
        "mechanics.lock_offset M--- 0 24 0",
        "mechanics.height M--- 0 0 0",
        "mechanics.courtyard_overlaps MKB- 0 0 0",
        "mechanics.polarity M--- 0 0 0",
        "mechanics.test_access M-B- 0 0 0",
        "general.trace_length -K-- 0 0 0",
        "general.via_count -K-- 0 0 0",
        "general.distance ---- 8 0 2",
        "general.person_check --B- 0 0 0"
    };
    for (int i = 0; i < (int)CP_OBL_RULE_COUNT; ++i) {
        const CpOblRule *rule = cp_obl_rule((CpOblRuleId)i);
        char text[128];
        (void)snprintf(text, sizeof text, "%s %s%s%s%s %u %u %d", rule->name,
                       rule->mandatory ? "M" : "-", rule->kicad ? "K" : "-",
                       rule->board_wide ? "B" : "-",
                       rule->none_passes ? "N" : "-", rule->roles, rule->inputs,
                       (int)rule->fit_by);
        check(cp_text_is(text, flags[i]), text);
    }
}

static const char exact_finding[] =
    "{\"obligation\":\"OB-001\",\"rule\":\"current.density\",\"state\":\"fa"
    "il\",\"reason\":\"above_max\",\"mandatory\":true,\"advisory\":true,\"s"
    "tatement\":\"The path to U3 is wide.\",\"match\":\"Supply of U3, part "
    "A1\",\"measured\":{\"value\":0.06,\"unit\":\"A/mm2\"},\"examined\":1,"
    "\"skipped\":0,\"places\":[{\"x\":{\"value\":1,\"unit\":\"mm\"},\"y\":{"
    "\"value\":-2.5,\"unit\":\"mm\"},\"layer\":\"F.Cu\",\"uuid\":\"11111111"
    "-2222-4333-8444-555555555555\",\"other\":\"GND\"}],\"places_cut\":fals"
    "e,\"note\":\"Too thin.\",\"limit\":{\"max\":0.05,\"unit\":\"A/mm2\",\""
    "max_source\":\"datasheet\"},\"sources\":[{\"source\":\"datasheet\",\"m"
    "ax\":0.05,\"unit\":\"A/mm2\",\"evidence\":\"Data sheet U3, page 4\",\""
    "used\":true}],\"sources_disagree\":false,\"objects\":[{\"role\":\"subj"
    "ect\",\"kind\":\"net\",\"name\":\"+5V\"}],\"inputs\":[{\"origin\":\"ha"
    "ndoff\",\"input\":\"current\",\"value\":1.2,\"unit\":\"A\",\"case\":\""
    "full load\",\"source\":\"handoff\",\"evidence\":\"Handoff 7\"}]}\n";
static const char exact_release[] =
    "{\"advisory\":true,\"approvable\":false,\"passed\":0,\"failed\":1,\"no"
    "t_checked\":0,\"not_applicable\":0,\"waived\":0,\"removed\":0,\"disput"
    "ed\":0,\"blocked_by\":[{\"reason\":\"failed\",\"count\":1,\"first\":\""
    "OB-001\"},{\"reason\":\"profile_missing\",\"count\":1},{\"reason\":\"l"
    "imit_not_accepted\",\"count\":1,\"first\":\"OB-001\"}]}\n";

/* The complete reply, so that no member can go away without a test. */
static void test_exact_reply(void)
{
    static const CpOblPlace place = {
        .has_point = true, .x = 1000000, .y = -2500000, .layer = "F.Cu",
        .uuid = "11111111-2222-4333-8444-555555555555", .other = "GND"
    };
    Design d;
    cp_obl_init(&set);
    design(&d, CP_OBL_ORIGIN_HANDOFF);
    cp_obl_derive_begin(&set);
    check(readd(&d), "one obligation");
    cp_obl_derived(&set, DESIGN);
    CpOblMeasurement m = measured(60000);
    m.places = &place;
    m.place_count = 1U;
    m.note = "Too thin.";
    CpOblResult r = judge(1U, NULL, NULL, &m);
    if (!cp_text_is(finding(&r), exact_finding)) {
        (void)fprintf(stderr, "%s\n", text_a);
        check(false, "the exact finding");
    }
    CpOblRelease out = release(NULL, &engineer, DESIGN, 60000);
    if (!cp_text_is(summary(&out), exact_release)) {
        (void)fprintf(stderr, "%s\n", text_a);
        check(false, "the exact release");
    }
}

/* The file keeps each value that a result depends on. */
static void test_stored_members(void)
{
    CpOblStated limit = stated(CP_OBL_SOURCE_CALCULATION, false, MM(2),
                               "Calculation 4");
    limit.stackup = 77U;
    cp_obl_init(&set);
    (void)add(CP_OBL_DECOUPLING_PIN_DISTANCE, "VDD", &limit, 1U);
    CpOblDecision waiver;
    memset(&waiver, 0, sizeof waiver);
    waiver.kind = CP_OBL_DECISION_WAIVE;
    waiver.number = 1U;
    waiver.board_hash = BOARD;
    waiver.profile_hash = 78U;
    waiver.has_accepted = true;
    waiver.accepted_low = 3;
    waiver.accepted_high = 4;
    (void)cp_copy(waiver.by, sizeof waiver.by, "Test engineer");
    (void)cp_copy(waiver.reason, sizeof waiver.reason, "Tested");
    (void)cp_copy(waiver.risk, sizeof waiver.risk, "Noise");
    (void)cp_copy(waiver.record, sizeof waiver.record, "record-8");
    (void)cp_copy(waiver.expires, sizeof waiver.expires, "2027-01-31");
    check(cp_obl_claim(&set, &waiver, &error), "a claim");
    size_t len = store(&set, text_a);
    check((bool)(cp_obl_load(&copy, text_a, len, &tree, &error)
                 && copy.decision_count == 1U && copy.limit_count == 1U),
          "load it");
    const CpOblDecision *now = &copy.decisions[0];
    check((bool)(copy.limits[0].stackup == 77U && now->board_hash == BOARD
                 && now->profile_hash == 78U && now->has_accepted
                 && now->accepted_low == 3 && now->accepted_high == 4
                 && !now->accepts_absent && !now->proven
                 && cp_text_is(now->by, waiver.by)
                 && cp_text_is(now->reason, waiver.reason)
                 && cp_text_is(now->risk, waiver.risk)
                 && cp_text_is(now->record, waiver.record)
                 && cp_text_is(now->expires, waiver.expires)),
          "each member is the same");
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
    test_waiver_kicad();
    test_waiver_check();
    test_bad_measurement();
    test_proof_basis();
    test_o8();
    test_o8_statement();
    test_o8_bounds();
    test_fit();
    test_fit_two_limits();
    test_fit_small();
    test_fit_kinds();
    test_o5();
    test_mixed_approval();
    test_rank();
    test_release_blocks();
    test_each_block();
    test_first_of_block();
    test_more_blocks();
    test_release_add();
    test_adopted_only();
    test_agent_changes();
    test_recognise_again();
    test_changed_value();
    test_each_change();
    test_signed_content();
    test_input_changes();
    test_two_parts();
    test_rule_flags();
    test_agent_and_design();
    test_part_unknown();
    test_design_change();
    test_removed_acceptance();
    test_handoff_leaves();
    test_round_texts();
    test_labels();
    test_key_collision();
    test_equal_channels();
    test_near_statements();
    test_change_in_release();
    test_load_in_release();
    test_part_of_agent();
    test_identity_outside();
    test_board_hash();
    test_large(100000U);
    test_round();
    test_withdrawn_design_limit();
    test_absent();
    test_roles();
    test_pair_lines();
    test_waiver_profile();
    test_none_found();
    test_old_fills();
    test_other_profile();
    test_person_check();
    test_file();
    test_bad_files();
    test_file_changes();
    test_objects();
    test_wrong_objects();
    test_refusals();
    test_full_limits();
    test_bad_decisions();
    test_change_of_decision();
    test_stored_members();
    test_capacity();
    test_file_size();
    test_long_line();
    test_conflict();
    test_bounds();
    test_finding();
    test_old_check();
    test_exact_reply();
    test_profile();
    test_profile_changes();
    if (failures != 0) {
        printf("%d obligation checks failed\n", failures);
        return 1;
    }
    printf("obligation checks passed\n");
    return 0;
}
