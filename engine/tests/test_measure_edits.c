#include "measure_all.h"
#include <stdio.h>
#include <string.h>

/* Each rule after each edit of the board. mt_judge measures all obligations with the answers and
 * the copper from before the edit, and again with none of them. Both must give the same value,
 * error, counts, places, note and correction. The loops go over cp_obl_rule, so a new rule is
 * here when it has a row in measure_all.c.
 *
 * The comparison starts the memory of the engine again, so it sees one edit. A second way through
 * the boards keeps this memory for all of them, in another order, and each result must be the same
 * as on the first way.
 *
 * The comparison is only worth something if an edit changes the result, and if the engine keeps
 * other answers. The test makes sure of both for each rule. */

/* The calculation of a voltage takes 0.2 s for each result, and the search for the corrections of
 * all rules takes 0.2 s for each board. So these tests have fewer edits. */
enum {
    ALL = 0,
    DROP = 1,
    FIX = 2,
    OLD_FILLS = 4, /* The zones are older than the last edit. */
    NO_HEIGHTS = 8, /* The project does not count the height of the vias. */
    /* A sanitizer needs much time, so some comparisons then use each third edit. */
#if defined(MT_SANITIZER)
    EACH = 3
#else
    EACH = 1
#endif
};

typedef struct {
    const char *name;
    MaBoard board;
    unsigned also; /* The slow tests that have this edit too, and the facts beside the board. */
} Edit;

#define MOVE(part, x, y, also) \
    {"move " part, {.layers = 4U, .moved = (part), .by = {(x) * UM, (y) * UM}}, (also)}

/* Each board is the normal one with one change. So each step takes back the change of the step
 * before it and makes its own. */
static const Edit edits[] = {
    {"no change", {.layers = 4U}, DROP | FIX},
    MOVE("C1", 200, 0, FIX),
    MOVE("U1", 0, 100, ALL),
    MOVE("Y1", -300, 0, ALL),
    MOVE("D1", -400, 300, ALL),
    MOVE("J1", 0, 200, ALL),
    MOVE("U2", 0, 200, FIX),
    MOVE("R3", 0, 300, ALL),
    MOVE("U3", 100, 0, ALL),
    MOVE("L2", 500, 0, ALL),
    {"track of a capacitor", {.layers = 4U, .gone_track = 6U}, FIX},
    {"track of the clock", {.layers = 4U, .gone_track = 23U}, DROP},
    {"track of the supply", {.layers = 4U, .gone_track = 28U}, DROP},
    {"track of the feedback", {.layers = 4U, .gone_track = 34U}, ALL},
    {"track of a pair", {.layers = 4U, .gone_track = 19U}, ALL},
    {"via of a capacitor", {.layers = 4U, .gone_via = 4U}, ALL},
    {"via beside the clock", {.layers = 4U, .gone_via = 5U}, ALL},
    {"via of the thermal pad", {.layers = 4U, .gone_via = 21U}, FIX},
    {"via of the guard ring", {.layers = 4U, .gone_via = 26U}, ALL},
    {"fill below the clock", {.layers = 4U, .opening = {22 * MM, 9365 * UM}}, FIX},
    {"fill below the crystal", {.layers = 4U, .opening = {2 * MM, 10 * MM}}, ALL},
    {"fill of the pair", {.layers = 4U, .opening = {16250 * UM, 18 * MM}}, ALL},
    {"small refill", {.layers = 4U, .ripple = 5}, ALL},
    {"no fills", {.layers = 4U, .no_fill = true}, ALL},
    {"no fill of one zone", {.layers = 4U, .empty_zone = 1U}, FIX},
    {"facts of the parts", {.layers = 4U, .other_facts = true}, ALL},
    {"more copper", {.layers = 4U, .features = MA_LARGE_ZONE | MA_COPPER_TEXT | MA_CUTOUTS},
     FIX},
    {"other parts", {.layers = 4U, .features = MA_BOTTOM_PARTS | MA_NO_YARDS | MA_RULE_AREAS},
     ALL},
    {"no edge", {.layers = 4U, .no_edge = true}, ALL},
    {"no stackup", {.layers = 4U, .no_stackup = true}, DROP},
    {"more layers", {.layers = 8U}, ALL},
    {"no copper", {.layers = 4U, .no_copper = true}, DROP},
    {"no parts", {.layers = 4U, .no_parts = true}, ALL},
    {"old fills", {.layers = 4U}, FIX | OLD_FILLS},
    {"other project setting", {.layers = 4U}, NO_HEIGHTS}};

static const Edit normal = {"the normal board", {.layers = 4U}, ALL};

/* The obligation of each rule, and what the edits did with it. */
typedef struct {
    uint32_t number;
    uint64_t first; /* The result on the normal board. */
    unsigned changed;
    unsigned kept;
} Item;

static Item items[CP_OBL_RULE_COUNT];

static void open_edit(const Edit *edit)
{
    ma_board(&edit->board);
    mt_filled((edit->also & (unsigned)OLD_FILLS) != 0U ? MT_FILLED_NOT : MT_FILLED_ALL);
    mt_heights((edit->also & (unsigned)NO_HEIGHTS) != 0U ? CP_MEASURE_HEIGHTS_IGNORE
                                                        : CP_MEASURE_HEIGHTS_COUNT);
    CHECK(mt_open(), edit->name);
}

/* Without the memory for the calculation of a voltage, its rule only says that it has none. */
static void add_items(unsigned part)
{
    const bool drop = (bool)(part == (unsigned)DROP);
    const Item nothing = {0U, 0U, 0U, 0U};
    for (int id = 0; id < (int)CP_OBL_RULE_COUNT; ++id) {
        const MaExample *example = ma_example((CpOblRuleId)id);
        items[id] = nothing;
        if (example != NULL && (!drop || id == (int)CP_OBL_CURRENT_VOLTAGE_DROP)) {
            items[id].number = ma_add(example, example->objects, MA_LIMIT_NORMAL);
        }
    }
    if (drop) {
        ma_flow(items[CP_OBL_CURRENT_VOLTAGE_DROP].number);
    }
}

/* Give each rule a limit that is a tenth better than its value on the normal board. So the rule
 * fails there and searches a correction. */
static void set_tight_limits(void)
{
    static CpOblLimit limits[CP_OBL_RULE_COUNT];
    bool tight[CP_OBL_RULE_COUNT] = {false};
    for (int id = 0; id < (int)CP_OBL_RULE_COUNT; ++id) {
        const CpOblResult *result = mt_judge(items[id].number);
        const bool lower = (bool)(cp_obl_rule((CpOblRuleId)id)->bound == CP_OBL_BOUND_MIN);
        const bool count = (bool)(cp_obl_rule((CpOblRuleId)id)->quantity == CP_OBL_COUNT);
        const int64_t value = result->measured.low;
        const int64_t part = count ? CP_OBL_SCALE : value / 10;
        if (result->has_value && (lower || value >= part)) {
            limits[id] = ma_limit_at(ma_example((CpOblRuleId)id),
                                     lower ? value + part : value - part);
            tight[id] = true;
        }
    }
    /* A new obligation makes all results old, so this is after all of them. */
    for (int id = 0; id < (int)CP_OBL_RULE_COUNT; ++id) {
        const MaExample *example = ma_example((CpOblRuleId)id);
        if (tight[id]) {
            (void)ma_add_limit(example, example->objects, &limits[id]);
        }
    }
}

/* Return the number of the answers from before the edit that are still valid. */
static unsigned count_kept(void)
{
    unsigned kept = 0U;
    for (int id = 0; id < (int)CP_OBL_RULE_COUNT; ++id) {
        const bool same = (bool)(items[id].number != 0U && mt_is_kept(items[id].number));
        items[id].kept += same ? 1U : 0U;
        kept += same ? 1U : 0U;
    }
    return kept;
}

/* The first mt_verdict compares all answers with a new measurement. */
static unsigned compare_items(const Edit *edit)
{
    const char *name = edit->name;
    const int before = mt_failures();
    unsigned changed = 0U;
    for (int id = 0; id < (int)CP_OBL_RULE_COUNT; ++id) {
        const uint32_t number = items[id].number;
        const uint64_t verdict = number != 0U ? mt_verdict(number) : 0U;
        const bool other = (bool)(number != 0U && verdict != items[id].first);
        items[id].changed += other ? 1U : 0U;
        changed += other ? 1U : 0U;
        if (number != 0U) {
            (void)ma_is_honest(number, name);
        }
    }
    if (mt_failures() > before) {
        printf("     after the edit: %s\n", name);
    }
    return changed;
}

static unsigned count_fixes(void)
{
    unsigned count = 0U;
    for (int id = 0; id < (int)CP_OBL_RULE_COUNT; ++id) {
        count += items[id].number != 0U && mt_fix(items[id].number)[0] != '\0' ? 1U : 0U;
    }
    return count;
}

/* Compare the results after each second edit with a new measurement, or after each sixth one with a
 * sanitizer. A half of 2 is for all edits. */
static void run_edits(unsigned part, size_t half)
{
    unsigned kept = 0U;
    unsigned answers = 0U;
    unsigned fixes = 0U;
    mt_board();
    if (part == (unsigned)FIX) {
        mt_used_memory();
    }
    open_edit(&normal);
    add_items(part);
    if (part == (unsigned)FIX) {
        set_tight_limits();
    }
    for (int id = 0; id < (int)CP_OBL_RULE_COUNT; ++id) {
        items[id].first = items[id].number != 0U ? mt_verdict(items[id].number) : 0U;
    }
    const size_t step = part == (unsigned)ALL ? (size_t)EACH : 1U;
    for (size_t i = 0U; i < sizeof edits / sizeof edits[0]; i += step) {
        if ((edits[i].also & part) != part) {
            continue;
        }
        open_edit(&edits[i]);
        if (half < 2U && i % (2U * (size_t)EACH) != half * step) {
            mt_measure_once();
        } else {
            mt_compare_with_new();
        }
        const unsigned now = count_kept();
        const unsigned changed = compare_items(&edits[i]);
        kept += now;
        answers += part == (unsigned)DROP ? 1U : (unsigned)CP_OBL_RULE_COUNT;
        fixes += count_fixes();
        CHECK(part == (unsigned)DROP || (changed == 0U) == (i == 0U), edits[i].name);
        CHECK(i > 0U || now == (part == (unsigned)DROP ? 1U : (unsigned)CP_OBL_RULE_COUNT),
              "without a change, all answers stay");
    }
    /* All edits are undone. */
    mt_compare_with_new();
    open_edit(&normal);
    for (int id = 0; id < (int)CP_OBL_RULE_COUNT; ++id) {
        CHECK(items[id].number == 0U || mt_verdict(items[id].number) == items[id].first,
              cp_obl_rule((CpOblRuleId)id)->name);
    }
    CHECK(4U * kept > answers, "a quarter of the answers stay valid");
    CHECK(part != (unsigned)FIX || fixes > 50U, "there are corrections to compare");
    printf("%u of %u answers stay valid after an edit, %u corrections\n", kept, answers, fixes);
}

/* The boards in another order, with one memory. Another command used this memory before. A step
 * of 8 goes to all of them. */
void test_measure_edits_again(void)
{
    enum { STEP = 8, NEXT = EACH * EACH };
    static uint64_t verdicts[sizeof edits / sizeof edits[0]][CP_OBL_RULE_COUNT];
    const size_t count = sizeof edits / sizeof edits[0];
    mt_board();
    mt_measure_once();
    open_edit(&normal);
    add_items(ALL);
    for (size_t i = 0U; i < count; i += (size_t)NEXT) {
        mt_new_memory();
        open_edit(&edits[i]);
        for (int id = 0; id < (int)CP_OBL_RULE_COUNT; ++id) {
            verdicts[i][id] = items[id].number != 0U ? mt_verdict(items[id].number) : 0U;
        }
    }
    mt_used_memory();
    for (size_t i = 0U; i < count; ++i) {
        const size_t at = i * (size_t)STEP % count;
        if (at % (size_t)NEXT != 0U) {
            continue;
        }
        open_edit(&edits[at]);
        for (int id = 0; id < (int)CP_OBL_RULE_COUNT; ++id) {
            const bool same = (bool)(items[id].number == 0U
                                     || mt_verdict(items[id].number) == verdicts[at][id]);
            CHECK(same, "the result after many edits is that of a new measurement");
            if (!same) {
                printf("     %s, edit %zu: %s\n", cp_obl_rule((CpOblRuleId)id)->name, i,
                       edits[at].name);
            }
        }
    }
}

/* Each rule has a result that depends on the board. */
static void check_changes(void)
{
    for (int id = 0; id < (int)CP_OBL_RULE_COUNT; ++id) {
        const CpOblRuleId rule = (CpOblRuleId)id;
        CHECK((int)EACH > 1 || items[id].changed > 0U || !cp_measure_has_checker(rule),
              cp_obl_rule(rule)->name);
    }
}

void test_measure_edits(void)
{
    run_edits(ALL, 0U);
    check_changes();
}

void test_measure_edits_more(void)
{
    run_edits(ALL, 1U);
    check_changes();
}

void test_measure_edits_drop(void)
{
    run_edits(DROP, 2U);
}

/* The result of each obligation with a large memory. */
static uint64_t wanted[CP_OBL_RULE_COUNT];
static char wanted_fixes[CP_OBL_RULE_COUNT][CP_MEASURE_FIX_CAP];

static bool is_wanted(int id)
{
    const uint32_t number = items[id].number;
    return (bool)(mt_verdict(number) == wanted[id]
                  && strcmp(mt_fix(number), wanted_fixes[id]) == 0);
}

/* The result with this memory, without the copper that the other obligations need. */
static bool is_same_alone(int id, uint32_t vertices)
{
    char fix[CP_MEASURE_FIX_CAP];
    const uint64_t verdict = mt_verdict(items[id].number);
    (void)snprintf(fix, sizeof fix, "%s", mt_fix(items[id].number));
    mt_small_memory(vertices);
    open_edit(&normal);
    return (bool)(mt_verdict(items[id].number) == verdict
                  && strcmp(mt_fix(items[id].number), fix) == 0);
}

/* The memory for the copper is small, so the engine starts it again and again. Each result and
 * each correction is that of a large memory. If the memory is too small for one obligation, its
 * result does not depend on the obligations before it. */
void test_measure_edits_memory(void)
{
    enum { FIRST = 2000, LAST = 7000, PART = 4 };
    unsigned small = 0U;
    mt_board();
    open_edit(&normal);
    add_items(FIX);
    set_tight_limits();
    for (int id = 0; id < (int)CP_OBL_RULE_COUNT; ++id) {
        wanted[id] = items[id].number != 0U ? mt_verdict(items[id].number) : 0U;
        (void)snprintf(wanted_fixes[id], sizeof wanted_fixes[id], "%s",
                       items[id].number != 0U ? mt_fix(items[id].number) : "");
    }
    mt_measure_once();
    for (uint32_t size = FIRST; size < (uint32_t)LAST; size += size / (uint32_t)PART) {
        mt_small_memory(size);
        open_edit(&normal);
        for (int id = 0; id < (int)CP_OBL_RULE_COUNT; ++id) {
            if (items[id].number == 0U || is_wanted(id)) {
                continue;
            }
            small++;
            CHECK(is_same_alone(id, size), "the obligations before have no effect");
            CHECK(size + size / (uint32_t)PART < (uint32_t)LAST,
                  "the last memory is large enough");
        }
    }
    CHECK(small > 0U, "the first memory is too small");
}

void test_measure_edits_fix(void)
{
    run_edits(FIX, 2U);
}
