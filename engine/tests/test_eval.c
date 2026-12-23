#include <stdio.h>
#include <string.h>
#include "../src/eval.h"
#include "../src/text.h"

/* The connections that two changes together give, and the next command. */
static int failures; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpSnapshot snapshot; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpEvalPins pins[CP_REV_COUNT]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpEvalPinWork work; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpEval eval; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static void check(bool condition, const char *label, const char *detail)
{
    if (!condition) {
        failures++;
        if (fprintf(stderr, "FAIL %s: %s\n", label, detail) < 0) {
            failures++;
        }
    }
}

static void add_pin(char name, size_t net) // NOLINT(bugprone-easily-swappable-parameters)
{
    const char text[2] = {name, '\0'};
    CpSnapComponent *item = cp_snap_add_component(&snapshot);
    CpSnapUnit *unit = cp_snap_add_unit(&snapshot);
    CpSnapPin *pin = cp_snap_add_pin(&snapshot);
    if (item == NULL || unit == NULL || pin == NULL) {
        check(false, "fixture", text);
        return;
    }
    unit->path = cp_snap_store(&snapshot, text);
    pin->component = snapshot.component_count - 1U;
    pin->net = net;
    pin->number = cp_snap_store(&snapshot, "1");
}

/* One letter is one pin. A space starts the next net. A mark after the letter
 * is a no-connect mark, and < or > is a decision for the part: the current
 * project or the proposal. */
static void read_nets(CpEvalRevisionId id, const char *nets)
{
    cp_snap_reset(&snapshot);
    cp_zero_bytes(work.picks, sizeof work.picks);
    (void)cp_snap_add_net(&snapshot);
    for (size_t i = 0U; nets[i] != '\0'; ++i) {
        if (nets[i] == '<' || nets[i] == '>') {
            work.picks[snapshot.component_count - 1U] =
                nets[i] == '<' ? CP_PICK_CURRENT : CP_PICK_PROPOSED;
        } else if (nets[i] == ' ') {
            (void)cp_snap_add_net(&snapshot);
        } else if (nets[i] == '!') {
            snapshot.pins[snapshot.pin_count - 1U].no_connect = true;
        } else {
            add_pin(nets[i], snapshot.net_count - 1U);
        }
    }
    cp_eval_pins(&snapshot, &work, &pins[id]);
}

typedef struct {
    const char *label;
    const char *nets[CP_REV_COUNT];
    size_t wrong;
    size_t lost;
    size_t decided;
} Case;

static void test_nets(void)
{
    static const Case cases[] = {
        {"no change", {"ab cd", "ab cd", "cd ab", "dc ba"}, 0U, 0U, 0U},
        {"proposal only", {"ab cd", "ab cd", "abc d", "abc d"}, 0U, 0U, 0U},
        {"proposal lost", {"ab cd", "ab cd", "abc d", "ab cd"}, 3U, 3U, 0U},
        {"person only", {"ab cd", "abc d", "ab cd", "abc d"}, 0U, 0U, 0U},
        {"person lost", {"ab cd", "abc d", "ab cd", "ab cd"}, 3U, 0U, 0U},
        {"both on one net", {"ab c d", "abc d", "abd c", "abcd"}, 0U, 0U, 0U},
        {"one of both", {"ab c d", "abc d", "abd c", "abc d"}, 2U, 2U, 0U},
        {"different nets", {"ab c de f", "abc de f", "ab c def", "abc def"},
         0U, 0U, 0U},
        {"same change", {"ab c", "abc", "abc", "abc"}, 0U, 0U, 0U},
        {"new parts", {"ab", "abx", "aby", "abxy"}, 0U, 0U, 0U},
        {"new parts alone", {"ab", "ab xz", "ab yw", "ab xz yw"}, 0U, 0U, 0U},
        {"removed part", {"abc", "abcx", "ab", "abx"}, 0U, 0U, 0U},
        {"part comes back", {"abc", "abcx", "ab", "abcx"}, 1U, 1U, 0U},
        {"both separate", {"abcd", "ab cd", "ac bd", "a b c d"}, 0U, 0U, 0U},
        {"separate and join", {"ab d", "a b d", "abd", "a bd"}, 3U, 3U, 0U},
        {"join again", {"ab d", "a b d", "abd", "abd"}, 2U, 0U, 0U},
        {"no connect", {"a b", "a! b", "a b!", "a! b!"}, 0U, 0U, 0U},
        {"no connect lost", {"a b", "a! b", "a b!", "a b!"}, 1U, 0U, 0U},
        {"rejected part", {"ab", "ab", "abx<", "ab"}, 0U, 0U, 1U},
        {"rejected part without a decision", {"ab", "ab", "abx", "ab"},
         2U, 2U, 0U},
        {"part back", {"abx>", "ab", "abx>", "abx>"}, 0U, 0U, 1U},
        {"part of the person", {"ab", "abx>", "ab", "ab"}, 0U, 0U, 1U},
        {"kept connection", {"ab c z<", "abz< c", "ab cz<", "abz< c"},
         0U, 0U, 1U},
        {"kept connection lost", {"ab c z<", "abz< c", "ab cz<", "ab cz<"},
         3U, 0U, 0U},
        {"person cannot lose", {"ab c z>", "abz> c", "ab cz>", "ab cz>"},
         2U, 0U, 0U},
        {"person loses beside a decision",
         {"ab c d", "abc d", "ab c d x<", "ab c d"}, 2U, 0U, 1U},
        {"proposal loses beside a decision",
         {"ab c d y>", "ab c d", "abc d y>", "ab c d y>"}, 2U, 2U, 1U},
        {"one of both beside a decision",
         {"ab c d", "abc d x>", "abd c", "abc d"}, 2U, 2U, 1U},
        {"no-connect mark kept", {"a< b", "a<! b", "a< b", "a<! b"},
         0U, 0U, 0U}};
    CpEvalPinResult result;
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        for (size_t k = 0U; k < (size_t)CP_REV_COUNT; ++k) {
            read_nets((CpEvalRevisionId)k, cases[i].nets[k]);
        }
        cp_eval_check_pins(pins, &work, &result);
        check((bool)(result.wrong == cases[i].wrong
                     && result.lost == cases[i].lost
                     && result.decided == cases[i].decided), "nets",
              cases[i].label);
    }
}

static void add_finding(CpDiffKind kind, const char *rule, const char *text) // NOLINT(bugprone-easily-swappable-parameters)
{
    const bool found = (bool)(kind == CP_DIFF_FINDING_NEW);
    CpDifference *item = cp_compare_add(&eval.effect, kind, rule,
                                        found ? "" : text, found ? text : "");
    (void)cp_copy(item->path, sizeof item->path, "/sheet");
    eval.effect.classes[found ? CP_FINDING_NEW : CP_FINDING_FIXED]++;
}

/* One finding of a net with two names can be at another label. A finding of
 * another rule with the same text is a new error at another place. */
static void test_findings(void)
{
    static const char names[] = "multiple_net_names";
    CpComparison *c = &eval.effect;
    cp_compare_reset(c, CP_COMPARE_DESIGN);
    add_finding(CP_DIFF_FINDING_NEW, "pin_not_connected",
                "warning: open: Pin 1");
    add_finding(CP_DIFF_FINDING_NEW, names,
                "warning: A and B: Label 'A'; Hierarchical Label 'B'");
    add_finding(CP_DIFF_FINDING_NEW, names, "warning: A and C: Label 'A'");
    add_finding(CP_DIFF_FINDING_FIXED, names, "warning: A and D: Label 'A'");
    add_finding(CP_DIFF_FINDING_NEW, names, "warning: a cut text");
    add_finding(CP_DIFF_FINDING_FIXED, names, "warning: another cut text");
    add_finding(CP_DIFF_FINDING_FIXED, names,
                "warning: A and B: Label 'B'; Label 'A'");
    add_finding(CP_DIFF_FINDING_FIXED, "pin_not_connected",
                "warning: open: Pin 1");
    cp_eval_pair_findings(c);
    check((bool)(c->classes[CP_FINDING_NEW] == 3U
                 && c->classes[CP_FINDING_FIXED] == 3U
                 && c->classes[CP_FINDING_MOVED] == 1U && c->count == 6U
                 && c->stored == 6U
                 && c->part_differences[CP_PART_FINDINGS] == 6U),
          "findings", "counts");
    check((bool)(cp_text_is(c->items[0].actual, "warning: open: Pin 1")
                 && cp_text_is(c->items[1].actual,
                               "warning: A and C: Label 'A'")
                 && cp_text_is(c->items[2].expected,
                               "warning: A and D: Label 'A'")
                 && cp_text_is(c->items[5].expected,
                               "warning: open: Pin 1")),
          "findings", "items");
}

/* The next command must keep each argument of the request. */
static void test_next(void)
{
    static CpEvalRequest request; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    char next[1024];
    request.project = "/a b/$c";
    request.baseline = "/base";
    request.proposed = "/new";
    request.scope_count = 1U;
    (void)cp_copy(request.scopes[0].file, sizeof request.scopes[0].file,
                  "bias.kicad_sch");
    (void)cp_copy(request.scopes[0].reference,
                  sizeof request.scopes[0].reference, "R1");
    eval.request = &request;
    eval.mode = CP_EVAL_REGENERATE;
    eval.state = CP_EVAL_RECONCILE;
    eval.items.count = 1U;
    eval.items.items[0].source = CP_MERGE_CONFLICT;
    (void)cp_copy(eval.items.items[0].id, sizeof eval.items.items[0].id,
                  "0123456789abcdef");
    check(cp_eval_next(&eval, next, sizeof next), "next", "fits");
    check(cp_text_is(next, "copperline eval '/a b/$c' --baseline /base"
              " --proposed /new --scope bias.kicad_sch:R1"
              " --keep 0123456789abcdef"), "next", next);
    eval.state = CP_EVAL_READY;
    (void)cp_copy(eval.digest, sizeof eval.digest, "00ff");
    check((bool)(cp_eval_next(&eval, next, sizeof next)
                 && cp_text_is(next,
                        "copperline eval '/a b/$c' --apply 00ff")),
          "next", next);
    eval.state = CP_EVAL_BLOCKED;
    check((bool)(cp_eval_next(&eval, next, sizeof next) && next[0] == '\0'),
          "next", "blocked");
    eval.state = CP_EVAL_READY;
    check((bool)!cp_eval_next(&eval, next, 16U), "next", "too small");
}

/* A change that the plan cannot state has no member. */
static void test_members(void)
{
    CpMergeItem item;
    cp_zero_bytes(&item, sizeof item);
    item.class_of = CP_MERGE_VALUE;
    check(cp_text_is(cp_eval_plan_member(&item), "components.value"),
          "member", "value");
    item.class_of = CP_MERGE_WIRING;
    check(cp_text_is(cp_eval_plan_member(&item), "circuit"), "member",
          "wire");
    (void)cp_copy(item.object, sizeof item.object, "no_connect");
    check(cp_text_is(cp_eval_plan_member(&item), "no_connects"), "member",
          "mark");
    item.class_of = CP_MERGE_GEOMETRY;
    check((bool)(cp_eval_plan_member(&item) == NULL), "member", "position");
}

/* A list that was not calculated is null, and not empty. */
static void test_reviews(void)
{
    static char text[262144];
    CpSink sink;
    cp_error_clear(&eval.error);
    (void)cp_copy(eval.project, sizeof eval.project, "amp");
    for (unsigned round = 0U; round < 2U; ++round) {
        cp_sink_buffer(&sink, text, sizeof text - 1U);
        check(cp_eval_report(&eval, true, &sink), "reviews", "write");
        text[sink.len] = '\0';
        check((bool)(strstr(text, "\"approvals_carried_over\":false") != NULL
                     && strstr(text, round == 0U
                               ? "\"affected_approvals\":null"
                               : "\"affected_approvals\":[]") != NULL),
              "reviews", text);
        (void)cp_copy(eval.affected.digest, sizeof eval.affected.digest, "0");
    }
    eval.affected.digest[0] = '\0';
}

int main(void)
{
    test_nets();
    test_findings();
    test_next();
    test_members();
    test_reviews();
    if (failures > 0) {
        return 1;
    }
    return puts("Preview of a change: tests passed") < 0 ? 1 : 0;
}
