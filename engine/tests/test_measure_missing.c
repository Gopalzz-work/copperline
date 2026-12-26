#include "measure_all.h"
#include <stdio.h>

/* A board where a fact is not there: the zones have no fill, or the board has no stackup or no
 * edge. A person can add the fact, and the result must not change from PASS to FAIL or from FAIL
 * to PASS then. So the test measures the complete board first and gives each rule two limits: one
 * that the complete board just meets, and one that it just misses. Without the fact, the first
 * one never gives FAIL, and the second one never gives PASS. */

typedef struct {
    const char *name;
    MaBoard board;
} Missing;

static const Missing boards[] = {
    {"no fills", {.layers = 4U, .no_fill = true}},
    {"no fill of the ground below the parts", {.layers = 4U, .empty_zone = 1U}},
    {"no fill of the isolated ground", {.layers = 4U, .empty_zone = 2U}},
    {"no fill of the supply", {.layers = 4U, .empty_zone = 3U}},
    {"no fill of the second ground", {.layers = 4U, .empty_zone = 4U}},
    {"no edge", {.layers = 4U, .no_edge = true}},
    {"no stackup", {.layers = 4U, .no_stackup = true}},
    {"no fills and no edge", {.layers = 4U, .no_fill = true, .no_edge = true}},
    {"two layers without fills", {.layers = 2U, .no_fill = true}},
    {"two layers without an edge", {.layers = 2U, .no_edge = true}},
    {"two layers without a stackup", {.layers = 2U, .no_stackup = true}}};

/* The two limits of a rule. */
typedef struct {
    uint32_t number;
    bool met;     /* There is a limit that the complete board meets. */
    bool missed;  /* There is a limit that it does not meet. */
    CpOblLimit good;
    CpOblLimit bad;
} Item;

static Item items[CP_OBL_RULE_COUNT];

/* The smallest step is one nanometre, a millionth, or a complete object. */
static void set_limits(const MaExample *example, Item *item)
{
    const CpOblResult *result = mt_judge(item->number);
    const CpOblMeasurement *value = &result->measured;
    const bool lower = (bool)(cp_obl_rule(example->rule)->bound == CP_OBL_BOUND_MIN);
    const int64_t step = cp_obl_rule(example->rule)->quantity == CP_OBL_COUNT
        ? CP_OBL_SCALE : 1;
    const int64_t good = lower ? value->low - value->error : value->high + value->error;
    const int64_t bad = lower ? value->low + value->error + step
                              : value->high - value->error - step;
    item->met = (bool)(result->has_value && good >= 0);
    item->missed = (bool)(value->absent || (result->has_value && bad >= 0));
    item->good = ma_limit_at(example, item->met ? good : 0);
    item->bad = ma_limit_at(example, item->missed && result->has_value ? bad : 0);
}

static void open_board(const char *name, const MaBoard *board)
{
    ma_board(board);
    CHECK(mt_open(), name);
}

static void add_items(bool good)
{
    for (int id = 0; id < (int)CP_OBL_RULE_COUNT; ++id) {
        const MaExample *example = ma_example((CpOblRuleId)id);
        if (example != NULL) {
            items[id].number = ma_add_limit(example, example->objects,
                                            good ? &items[id].good : &items[id].bad);
        }
    }
}

static void measure_complete(const MaBoard *board)
{
    const CpOblLimit none = {.has_min = false};
    mt_board();
    mt_measure_once();
    open_board("the complete board", board);
    for (int id = 0; id < (int)CP_OBL_RULE_COUNT; ++id) {
        items[id].good = none;
    }
    add_items(true);
    ma_flow(items[CP_OBL_CURRENT_VOLTAGE_DROP].number);
    for (int id = 0; id < (int)CP_OBL_RULE_COUNT; ++id) {
        set_limits(ma_example((CpOblRuleId)id), &items[id]);
    }
}

static void compare(const char *name, bool good)
{
    const CpOblState wrong = good ? CP_OBL_FAIL : CP_OBL_PASS;
    for (int id = 0; id < (int)CP_OBL_RULE_COUNT; ++id) {
        const Item *item = &items[id];
        const CpOblResult *result = mt_judge(item->number);
        if ((good ? item->met : item->missed) && result->state == wrong) {
            CHECK(false, cp_obl_rule((CpOblRuleId)id)->name);
            ma_print(item->number, name);
        }
    }
}

/* All boards with this number of layers. */
static void compare_boards(unsigned layers)
{
    const MaBoard complete = {.layers = layers};
    measure_complete(&complete);
    for (int good = 0; good < 2; ++good) {
        open_board("the complete board", &complete);
        add_items((bool)(good == 1));
        compare("the complete board", (bool)(good == 1));
        for (size_t i = 0U; i < sizeof boards / sizeof boards[0]; ++i) {
            if (boards[i].board.layers == layers && (i + (size_t)good) % (size_t)MT_EACH == 0U) {
                open_board(boards[i].name, &boards[i].board);
                compare(boards[i].name, (bool)(good == 1));
            }
        }
    }
}

/* The filled zone of VDD makes In1.Cu a plane layer. The zone of GND on the same layer has no
 * fill, so nobody knows if the via of the part reaches a ground plane. */
static void test_half_plane(void)
{
    static const CpOblRuleId rules[2] = {CP_OBL_DECOUPLING_OWN_GROUND_VIA,
                                         CP_OBL_PROTECTION_GROUND_VIA_DISTANCE};
    const CpBoardBox right = {{51 * MM, MM}, {99 * MM, 79 * MM}};
    const CpBoardPoint pad = {10800 * UM, 10 * MM};
    const CpBoardPoint via = {12 * MM, 10 * MM};
    mt_board();
    mt_two_pads("C1", "100n", (CpBoardPoint){10 * MM, 10 * MM}, 0, "VDD", "GND");
    mt_track("F.Cu", pad, via, 200 * UM, "GND");
    mt_via("V1", via, "GND");
    mt_plane("VDD", "In1.Cu", right, NULL, 0U);
    mt_add("(zone (net \"GND\") (layer \"In1.Cu\") (uuid left) (hatch edge 0.5)\n"
           "(connect_pads yes (clearance 0.2)) (min_thickness 0.2)\n"
           "(polygon (pts (xy 1 1) (xy 50 1) (xy 50 79) (xy 1 79))))\n");
    CHECK(mt_open(), "open a layer with one filled zone");
    for (int i = 0; i < 2; ++i) {
        const uint32_t item = mt_obligation(rules[i], "S:C1.2 R:=GND", -1, 5 * MM);
        mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NO_VALUE);
        CHECK(mt_judge(item)->measured.incomplete, "the answer is incomplete");
        CHECK(mt_note_has(item, "GND has a zone without a fill"), "the note has the net");
    }
}

void test_measure_missing(void)
{
    test_half_plane();
    compare_boards(4U);
}

void test_measure_missing_two_layers(void)
{
    compare_boards(2U);
}
