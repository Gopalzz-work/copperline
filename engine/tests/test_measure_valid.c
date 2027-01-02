#include "measure_all.h"
#include <stdio.h>
#include <string.h>

/* Each rule on boards that KiCad accepts. Such a board can have less than a check expects, or
 * more: no edge, no stackup, no fill, a net tie, a hole without a plating, a pad with any shape.
 * No rule may refuse the board or stop, and no rule may say FAIL without a limit and a reason.
 *
 * On the boards of measure_all_board.c, each rule has two obligations: one for the circuit that
 * is there for it, and one for other objects of the board. On the files of fixtures/boards, each
 * rule has two obligations for objects of the board. See measure_all_any.c.
 *
 * The test leaves each board as a file beside the work file. This is how a person makes sure
 * that KiCad accepts them:
 *
 *     mkdir /tmp/valid
 *     copperline-measure-tests valid /tmp/valid/board.kicad_pcb fixtures/boards
 *     copperline-measure-tests valid_more /tmp/valid/board.kicad_pcb
 *     copperline-measure-tests valid_rest /tmp/valid/board.kicad_pcb
 *     for board in /tmp/valid/valid-*.kicad_pcb; do
 *         kicad-cli pcb drc --severity-error --exit-code-violations "$board"
 *     done
 *
 * KiCad 10.0.9 opens all of them, and the exit code is 0 for all but three. valid-no-edge has one
 * violation, invalid_outline. valid-no-fill and valid-no-zones have 16 unconnected_items, because
 * the pads of the ground have no plane. After --refill-zones --save-board, valid-no-fill has no
 * violation. With all severities, KiCad also gives the warnings lib_footprint_issues, because the
 * footprints are in no library, and via_dangling. */

typedef struct {
    const char *name;
    MaBoard board;
} Board;

static const Board boards[] = {
    {"four-layers", {.layers = 4U}},
    {"two-layers", {.layers = 2U}},
    {"eight-layers", {.layers = 8U}},
    {"no-stackup", {.layers = 4U, .no_stackup = true}},
    {"no-edge", {.layers = 4U, .no_edge = true}},
    {"no-zones", {.layers = 4U, .no_zones = true}},
    {"no-fill", {.layers = 4U, .no_fill = true}},
    {"net-tie", {.layers = 4U, .features = MA_NET_TIE}},
    {"unplated-holes", {.layers = 4U, .features = MA_UNPLATED}},
    {"teardrops", {.layers = 4U, .features = MA_TEARDROPS}},
    {"custom-pads", {.layers = 4U, .features = MA_CUSTOM_PADS}},
    {"arcs", {.layers = 4U, .features = MA_ARCS}},
    {"blind-vias", {.layers = 4U, .features = MA_BLIND_VIAS}},
    {"pads-without-net", {.layers = 4U, .features = MA_NO_NET_PADS}},
    {"no-courtyards", {.layers = 4U, .features = MA_NO_YARDS}},
    {"rule-areas", {.layers = 4U, .features = MA_RULE_AREAS}},
    {"text-on-copper", {.layers = 4U, .features = MA_COPPER_TEXT}},
    {"bottom-parts", {.layers = 4U, .features = MA_BOTTOM_PARTS}},
    {"cutouts", {.layers = 4U, .features = MA_CUTOUTS}},
    {"large-zone", {.layers = 4U, .features = MA_LARGE_ZONE}},
    {"everything", {.layers = 4U, .features = MA_ALL_FEATURES}}};

/* From fixtures/boards/README.md: KiCad saved the first two and accepts the third. */
static const char *const files[] = {"kicad-10/current/all-objects.kicad_pcb",
                                    "kicad-10/current/zone-defaults.kicad_pcb",
                                    "kicad-10/legacy/legacy-items.kicad_pcb"};

/* The obligations of one board. */
enum {
    SETS = 2,
    ITEMS = SETS * CP_OBL_RULE_COUNT,
    /* The voltage drop reads each net, or some of them if the program is slow. */
#if defined(MT_SANITIZER)
    NET_STEP = 4
#else
    NET_STEP = 1
#endif
};

typedef struct {
    CpOblRuleId rule;
    uint32_t number;
    CpOblMeasurement value;
} Item;

static Item items[ITEMS];
static size_t count = 0U;

/* For each rule, the boards on which it compared something. */
static unsigned examined[CP_OBL_RULE_COUNT];
static unsigned results = 0U;

static uint32_t add_one(CpOblRuleId rule, int shift, MaLimit kind)
{
    const MaExample *example = ma_example(rule);
    if (example == NULL) {
        return 0U;
    }
    const CpOblLimit limit = ma_limit(example, kind);
    return shift < 0 ? ma_add(example, example->objects, kind)
                     : ma_add_any(example, (unsigned)shift, &limit);
}

/* The same objects again give the same obligation, and only its limit changes. Two sets can have
 * the same obligation. */
static void add_items(const int shifts[SETS], MaLimit kind)
{
    count = 0U;
    for (int set = 0; set < (int)SETS; ++set) {
        for (int id = 0; id < (int)CP_OBL_RULE_COUNT; ++id) {
            const uint32_t number = add_one((CpOblRuleId)id, shifts[set], kind);
            if (number != 0U) {
                items[count].rule = (CpOblRuleId)id;
                items[count].number = number;
                count++;
            }
        }
    }
}

static bool same_value(const CpOblMeasurement *one, const CpOblMeasurement *two)
{
    return (bool)(one->has_value == two->has_value && one->low == two->low
                  && one->high == two->high && one->error == two->error
                  && one->examined == two->examined && one->skipped == two->skipped
                  && one->absent == two->absent && one->incomplete == two->incomplete
                  && one->none_found == two->none_found);
}

/* A wide limit makes each value good, and the first run has no limit. */
static void check_state(const Item *item, MaLimit kind, const char *name)
{
    const CpOblResult *result = mt_judge(item->number);
    const bool absent = (bool)(result->reason == CP_OBL_REASON_ABSENT);
    const bool good = kind == MA_LIMIT_NONE
        ? result->state == CP_OBL_NOT_CHECKED || result->state == CP_OBL_NOT_APPLICABLE
        : (kind != MA_LIMIT_WIDE || result->state != CP_OBL_FAIL || absent);
    const char *note = result->measured.note != NULL ? result->measured.note : "";
    CHECK(good, cp_obl_rule(item->rule)->name);
    CHECK(strstr(note, "too large") == NULL, "the board is small");
    if (!good || strstr(note, "too large") != NULL) {
        ma_print(item->number, name);
    }
}

static void measure_board(const char *name, const int shifts[SETS])
{
    /* A sanitizer needs much time, and a wide limit is the least important one for it. */
#if defined(MT_SANITIZER)
    static const MaLimit kinds[] = {MA_LIMIT_NONE, MA_LIMIT_STRICT};
#else
    static const MaLimit kinds[] = {MA_LIMIT_NONE, MA_LIMIT_WIDE, MA_LIMIT_STRICT};
#endif
    const int before = mt_failures();
    for (size_t run = 0U; run < sizeof kinds / sizeof kinds[0]; ++run) {
        add_items(shifts, kinds[run]);
        for (size_t i = 0U; i < count; ++i) {
            const CpOblMeasurement value = mt_judge(items[i].number)->measured;
            CHECK(value.ran == cp_measure_has_checker(items[i].rule), "the check ran");
            CHECK(run == 0U || same_value(&value, &items[i].value), "the limit has no effect");
            items[i].value = value;
            examined[items[i].rule] += run == 0U && value.examined > 0U ? 1U : 0U;
            check_state(&items[i], kinds[run], name);
            (void)ma_is_honest(items[i].number, name);
            results++;
        }
    }
    if (mt_failures() > before) {
        printf("     on the board %s\n", name);
    }
}

static void open_made(const Board *made)
{
    char file[64];
    (void)snprintf(file, sizeof file, "valid-%s.kicad_pcb", made->name);
    mt_board();
    mt_measure_once();
    mt_work_file(file);
    ma_board(&made->board);
    CHECK(mt_open(), made->name);
}

static void open_file(const char *fixtures, const char *name)
{
    char path[1024];
    (void)snprintf(path, sizeof path, "%s/%s", fixtures, name);
    mt_board();
    mt_measure_once();
    CHECK(mt_open_file(path), path);
}

/* A third of the boards, from the first, second or third one, or some of them with a sanitizer. */
static void test_made_boards(size_t first)
{
    for (size_t i = first; i < sizeof boards / sizeof boards[0]; i += 3U * (size_t)MT_EACH) {
        const int shifts[SETS] = {-1, (int)i};
        open_made(&boards[i]);
        measure_board(boards[i].name, shifts);
    }
}

static void test_files(const char *fixtures)
{
    for (size_t i = 0U; i < sizeof files / sizeof files[0]; ++i) {
        const int shifts[SETS] = {0, 9};
        open_file(fixtures, files[i]);
        measure_board(files[i], shifts);
    }
}

/* ---- A refill ------------------------------------------------------------------------------ */

/* Two versions of KiCad fill a zone nearly the same: the last digits of the corners can be
 * different. This must not change a state, and a value only by a part of a micrometre. */
static void test_refill(void)
{
    static const Board normal = {"four-layers", {.layers = 4U}};
    static const Board refilled = {"small-refill", {.layers = 4U, .ripple = 5}};
    static CpOblResult before[CP_OBL_RULE_COUNT];
    unsigned other = 0U;
    for (int run = 0; run < 2; ++run) {
        open_made(run == 0 ? &normal : &refilled);
        for (int id = 0; id < (int)CP_OBL_RULE_COUNT; ++id) {
            const MaExample *example = ma_example((CpOblRuleId)id);
            const uint32_t number = ma_add(example, example->objects, MA_LIMIT_NORMAL);
            const CpOblResult now = *mt_judge(number);
            const int64_t change = now.measured.low - before[id].measured.low;
            const int64_t small = 100 + now.measured.low / 100000; /* An area has a large edge. */
            const bool same = (bool)(run == 0 || (now.state == before[id].state
                && now.reason == before[id].reason && change <= small && change >= -small));
            CHECK(same, cp_obl_rule((CpOblRuleId)id)->name);
            other += run == 1 && change != 0 ? 1U : 0U;
            before[id] = now;
        }
    }
    CHECK(other > 0U, "the fills are different");
}

/* ---- The voltage in each net --------------------------------------------------------------- */

/* The calculation of the voltage reads the copper of a net in its own way, and needs 0.2 s for
 * each net. So this is another test: all nets of one board that has everything, and of the
 * files. */
static unsigned measure_nets(const char *name)
{
    const MaExample *example = ma_example(CP_OBL_CURRENT_VOLTAGE_DROP);
    const CpBoardIndex *index = mt_index();
    unsigned values = 0U;
    for (uint32_t i = 0U; i < index->net_count; i += (uint32_t)NET_STEP) {
        const CpOblLimit limit = ma_limit(example, MA_LIMIT_STRICT);
        CpOblObject net;
        char text[256];
        if (index->nets[i].pad_count < 2U
            || index->nets[i].item_count == index->nets[i].pad_count) {
            continue;
        }
        memset(&net, 0, sizeof net);
        net.kind = CP_OBL_OBJECT_NET;
        net.identity = 1U;
        net.name = text;
        CHECK(cp_board_text_copy(index, index->nets[i].name, text, sizeof text), "the name");
        const uint32_t number = mt_obligation_of(example->rule, &net, 1U, &limit);
        CHECK(number != 0U, text);
        ma_inputs(number, example->rule);
        ma_flow(number);
        if (!ma_is_honest(number, name)) {
            printf("     the net is %s\n", text);
        }
        values += mt_judge(number)->has_value ? 1U : 0U;
    }
    return values;
}

void test_measure_valid_drop(const char *fixtures)
{
    static const Board everything = {"everything", {.layers = 4U, .features = MA_ALL_FEATURES}};
    open_made(&everything);
    unsigned values = measure_nets(everything.name);
    CHECK(values > 10U / (unsigned)NET_STEP, "most nets have a value");
    for (size_t i = 0U; i < sizeof files / sizeof files[0]; ++i) {
        open_file(fixtures, files[i]);
        values += measure_nets(files[i]);
    }
    printf("%u nets with a voltage\n", values);
}

/* ---- All boards ---------------------------------------------------------------------------- */

/* Each rule compared something on one of the boards. */
static void check_examined(void)
{
    for (int id = 0; id < (int)CP_OBL_RULE_COUNT; ++id) {
        /* See test_measure_valid_drop for the voltage. */
        CHECK((int)MT_EACH > 1 || examined[id] > 0U || id == (int)CP_OBL_CURRENT_VOLTAGE_DROP
              || !cp_measure_has_checker((CpOblRuleId)id), cp_obl_rule((CpOblRuleId)id)->name);
    }
    printf("%u results\n", results);
}

void test_measure_valid(const char *fixtures)
{
    test_made_boards(0U);
    test_files(fixtures);
    check_examined();
}

void test_measure_valid_more(void)
{
    test_made_boards(1U);
    check_examined();
}

void test_measure_valid_rest(void)
{
    test_made_boards(2U);
    check_examined();
    test_refill();
}
