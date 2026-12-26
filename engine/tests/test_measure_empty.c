#include "measure_all.h"
#include <stdio.h>
#include <string.h>

/* Each rule without something to compare: no objects, pads without a net, no copper, objects of
 * another kind, and an object that is not on the board. The loops go over cp_obl_rule, so a new
 * rule fails here until it has a row in measure_all.c.
 *
 * Each result must say what it compared: see ma_is_honest. A wide limit makes each value good, so
 * a rule that gives a value without a reason in the table is a silent PASS. */

enum {
    TEXT = 256,
    ITEMS_MAX = 1024
};

static uint32_t items[ITEMS_MAX];
static unsigned passes = 0U;
static unsigned results = 0U;

/* ---- The objects of an example with a change ------------------------------------------------ */

typedef enum {
    KEEP = 0,
    NO_OBJECT = 1,  /* The obligation names nothing. */
    PINS = 2,       /* A pin in place of each net. */
    ONE_MISSING = 3 /* The object with this number is not on the board. */
} Change;

/* The name of an object of the same kind that is not on the board. */
static void missing_name(const char *name, char *out, size_t cap)
{
    const char *pin = strchr(name, '.');
    if (name[0] == '=' || name[0] == '#') {
        (void)snprintf(out, cap, "%cNOWHERE", name[0]);
    } else {
        (void)snprintf(out, cap, "X99%s", pin != NULL ? pin : "");
    }
}

static unsigned change_objects(const char *objects, Change change, unsigned number, char *out)
{
    size_t len = 0U;
    unsigned count = 0U;
    out[0] = '\0';
    for (const char *at = objects; *at != '\0' && change != NO_OBJECT; at += strspn(at, " ")) {
        const size_t word = strcspn(at, " ");
        const size_t role = strcspn(at, ":") + 1U;
        char name[32];
        char other[32];
        (void)snprintf(name, sizeof name, "%.*s", (int)(word - role), at + role);
        (void)snprintf(other, sizeof other, "%s", name);
        if (change == PINS && name[0] == '=') {
            ma_pin_of(name + 1, other, sizeof other);
        } else if (change == ONE_MISSING && count == number) {
            missing_name(name, other, sizeof other);
        }
        len += (size_t)snprintf(out + len, (size_t)TEXT - len, "%s%.*s%s", count == 0U ? "" : " ",
                                (int)role, at, other);
        at += word;
        count++;
    }
    return count;
}

/* ---- One board, all rules ------------------------------------------------------------------- */

typedef struct {
    const char *name;
    MaBoard board;
    Change change;
    unsigned known; /* The bit of this case in MaExample.known, or 0: no rule has a value. */
} Case;

/* A board-wide rule needs no object. Each other obligation without its objects is refused. */
static bool can_run(const CpOblRule *rule, Change change)
{
    return (bool)(change != NO_OBJECT || (rule->board_wide && rule->roles == 0U));
}

static void check_result(const Case *now, const MaExample *example, uint32_t number, MaLimit kind)
{
    const CpOblResult *result = mt_judge(number);
    const bool passed = (bool)(result->state == CP_OBL_PASS);
    const bool known = (bool)((example->known & now->known) != 0U
                              && !result->measured.object_missing);
    /* No value above 0 meets the strict limit. */
    const bool good = kind == MA_LIMIT_WIDE ? passed == known : (!passed || known);
    results++;
    passes += passed ? 1U : 0U;
    (void)ma_is_honest(number, now->name);
    CHECK(good, passed ? "a PASS without a value in the definition" : "a value is not there");
    if (!good) {
        printf("     %s\n", cp_obl_rule(example->rule)->name);
        ma_print(number, now->name);
    }
}

static void run_case(const Case *now, MaLimit kind)
{
    char objects[TEXT];
    mt_board();
    ma_board(&now->board);
    CHECK(mt_open(), now->name);
    for (int id = 0; id < (int)CP_OBL_RULE_COUNT; ++id) {
        const CpOblRuleId rule = (CpOblRuleId)id;
        const MaExample *example = ma_example(rule);
        items[id] = 0U;
        if (example != NULL && can_run(cp_obl_rule(rule), now->change)) {
            (void)change_objects(example->objects, now->change, 0U, objects);
            items[id] = ma_add(example, objects, kind);
        }
    }
    ma_flow(items[CP_OBL_CURRENT_VOLTAGE_DROP]);
    for (int id = 0; id < (int)CP_OBL_RULE_COUNT; ++id) {
        if (items[id] != 0U) {
            check_result(now, ma_example((CpOblRuleId)id), items[id], kind);
        }
    }
}

static void test_boards(void)
{
    static const Case cases[] = {
        {"no object on the board", {.layers = 4U, .no_parts = true, .no_copper = true}, KEEP, 0U},
        {"no object in the obligation", {.layers = 4U, .no_parts = true, .no_copper = true},
         NO_OBJECT, MA_EMPTY},
        {"no edge and no stackup", {.layers = 2U, .no_parts = true, .no_copper = true,
         .no_edge = true, .no_stackup = true}, NO_OBJECT, 0U},
        {"pads without a net", {.layers = 4U, .no_nets = true, .no_copper = true}, PINS,
         MA_NO_NET},
        {"nets that are not there", {.layers = 4U, .no_nets = true, .no_copper = true}, KEEP,
         MA_NO_NET},
        {"no copper around the pads", {.layers = 4U, .no_copper = true}, KEEP, MA_NO_COPPER}};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        run_case(&cases[i], MA_LIMIT_WIDE);
        run_case(&cases[i], MA_LIMIT_STRICT);
    }
}

/* ---- One object is not there ---------------------------------------------------------------- */

/* The complete board. Each object of each obligation is missing in turn, and all others are
 * there. */
static void test_missing(void)
{
    const MaBoard board = {.layers = 4U};
    char objects[TEXT];
    size_t count = 0U;
    mt_board();
    mt_measure_once();
    ma_board(&board);
    CHECK(mt_open(), "open the complete board");
    for (int id = 0; id < (int)CP_OBL_RULE_COUNT; ++id) {
        const MaExample *example = ma_example((CpOblRuleId)id);
        const unsigned total = example == NULL ? 0U
            : change_objects(example->objects, KEEP, 0U, objects);
        for (unsigned i = 0U; i < total && count < (size_t)ITEMS_MAX; ++i) {
            (void)change_objects(example->objects, ONE_MISSING, i, objects);
            items[count] = ma_add(example, objects, MA_LIMIT_WIDE);
            count++;
        }
    }
    CHECK(count > 0U && count < (size_t)ITEMS_MAX, "the list is large enough");
    ma_flow(items[0]);
    for (size_t i = 0U; i < count; ++i) {
        const CpOblResult *result = mt_judge(items[i]);
        const bool good = (bool)(result->state == CP_OBL_NOT_CHECKED
                                 && result->reason == CP_OBL_REASON_OBJECT_MISSING
                                 && (mt_note_has(items[i], "X99")
                                     || mt_note_has(items[i], "NOWHERE")));
        results++;
        CHECK(good && ma_is_honest(items[i], "an object is missing"), "the missing object");
        if (!good) {
            ma_print(items[i], cp_obl_rule(mt_rule(items[i]))->name);
        }
    }
}

/* ---- Objects of another kind ---------------------------------------------------------------- */

/* Each rule with each kind of object as its subject. All of them are on the board, but most rules
 * cannot measure with most kinds. */
static void test_kinds(void)
{
    static const char *const subjects[] = {"=CLK", "U1", "U1.7", "-t22", "@v12", "#zone1", "#area"};
    enum { KINDS = sizeof subjects / sizeof subjects[0] };
    /* A sanitizer needs much time. There are 7 kinds, so each kind is still there. */
#if defined(MT_SANITIZER)
    enum { EACH = 3 };
#else
    enum { EACH = 1 };
#endif
    const MaBoard board = {.layers = 4U};
    char objects[TEXT];
    size_t count = 0U;
    mt_board();
    mt_measure_once();
    ma_board(&board);
    CHECK(mt_open(), "open the complete board");
    for (int id = 0; id < (int)CP_OBL_RULE_COUNT * (int)KINDS; ++id) {
        const MaExample *example = ma_example((CpOblRuleId)(id / (int)KINDS));
        const char *subject = subjects[id % (int)KINDS];
        const bool ranked = (bool)(id / (int)KINDS == (int)CP_OBL_DECOUPLING_VALUE_ORDER);
        if (example == NULL) {
            continue;
        }
        (void)snprintf(objects, sizeof objects, "S%s:%s V:%s A:%s R:=GND R:=GND_ISO",
                       ranked ? "1" : "", subject, subjects[(id + 1) % (int)KINDS],
                       subjects[(id + 2) % (int)KINDS]);
        items[count] = ma_add(example, objects, MA_LIMIT_WIDE);
        count++;
    }
    ma_flow(items[0]);
    for (size_t i = 0U; i < count; i += (size_t)EACH) {
        const CpOblResult *result = mt_judge(items[i]);
        results++;
        CHECK(!result->measured.object_missing, "each object is on the board");
        (void)ma_is_honest(items[i], subjects[i % (size_t)KINDS]);
    }
}

/* ---- Without a limit or an input ------------------------------------------------------------ */

/* An obligation with another object and without its input, or 0 if the rule needs no input. */
static uint32_t add_without_input(const MaExample *example)
{
    const CpOblLimit wide = ma_limit(example, MA_LIMIT_WIDE);
    CpOblObject list[2] = {{.kind = CP_OBL_OBJECT_PART}};
    (void)mt_read_objects("S:U1", list);
    return cp_obl_rule(example->rule)->inputs == 0U ? 0U
        : mt_obligation_of(example->rule, list, 1U, &wide);
}

static void check_open(uint32_t number, CpOblReason reason, const char *where)
{
    const CpOblResult *result = mt_judge(number);
    const bool open = (bool)(result->state == CP_OBL_NOT_CHECKED && result->reason == reason);
    results++;
    CHECK(open && ma_is_honest(number, where), where);
    if (!open) {
        ma_print(number, cp_obl_rule(mt_rule(number))->name);
    }
}

/* The value is there, but nothing says if it is good. */
static void test_open_questions(void)
{
    const MaBoard board = {.layers = 4U};
    uint32_t inputs[CP_OBL_RULE_COUNT] = {0U};
    mt_board();
    mt_measure_once();
    ma_board(&board);
    CHECK(mt_open(), "open the complete board");
    for (int id = 0; id < (int)CP_OBL_RULE_COUNT; ++id) {
        const MaExample *example = ma_example((CpOblRuleId)id);
        items[id] = example == NULL ? 0U : ma_add(example, example->objects, MA_LIMIT_NONE);
        inputs[id] = example == NULL ? 0U : add_without_input(example);
    }
    for (int id = 0; id < (int)CP_OBL_RULE_COUNT; ++id) {
        if (items[id] != 0U) {
            check_open(items[id], CP_OBL_REASON_NO_LIMIT, "no limit");
        }
        if (inputs[id] != 0U) {
            check_open(inputs[id], CP_OBL_REASON_NO_INPUT, "no input");
        }
    }
}

void test_measure_empty(void)
{
    test_boards();
    test_missing();
    printf("%u results without something to compare, %u of them with a value of the definition\n",
           results, passes);
}

void test_measure_empty_kinds(void)
{
    test_kinds();
    test_open_questions();
    printf("%u results without something to compare\n", results);
}
