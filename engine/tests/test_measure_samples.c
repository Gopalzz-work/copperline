#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "measure_all.h"

/* A search in steps never says that nothing is there.
 *
 * A narrow opening has the same effect at each place along a trace. So the tests move it in small
 * steps that have no relation to the steps of the engine. The first test does this for all rules on
 * the board of all rules, and the others have a known answer for each place. */

enum {
#if defined(MT_SANITIZER)
    PLACES = 12, /* A sanitizer needs much time. */
    STEP = 4,
#elif !defined(NDEBUG)
    PLACES = 32,
    STEP = 2, /* A Debug build is slower too. */
#else
    PLACES = 64,
    STEP = 1,
#endif
    GROUP = 3,
    SLOT = 400, /* The width of a slot in micrometres. */
    PITCH = 171 /* From one place to the next one. */
};

/* ---- All rules -------------------------------------------------------------------------- */

typedef struct {
    int32_t first_x;
    int32_t min_y;
    int32_t max_y;
} Sweep;

/* Each result of the last three places. */
static CpOblState states[CP_OBL_RULE_COUNT][PLACES];

/* The limit is the value without a slot. Each value that is a little worse fails. */
static uint32_t add_rule(CpOblRuleId rule, const CpOblResult *before)
{
    const MaExample *example = ma_example(rule);
    const CpOblMeasurement *value = &before->measured;
    const bool max = (bool)(cp_obl_rule(rule)->bound != CP_OBL_BOUND_MIN);
    const int64_t limit = max ? value->high + value->error : value->low - value->error;
    const CpOblLimit wanted = ma_limit_at(example, value->has_value && limit > 0 ? limit : 0);
    return ma_add_limit(example, example->objects, &wanted);
}

static bool open_slot(const Sweep *sweep, int32_t place, MaBoard *board)
{
    board->slot[0] = sweep->first_x + place * PITCH;
    board->slot[1] = sweep->min_y;
    board->slot[2] = board->slot[0] + SLOT;
    board->slot[3] = sweep->max_y;
    if (!ma_slot_is_free(board)) {
        return false;
    }
    ma_board(board);
    CHECK(mt_open(), "a board with a slot");
    return true;
}

/* A rule does not pass at up to GROUP places if it does not pass beside them on both sides. */
static void compare_places(CpOblRuleId rule, const bool *free)
{
    int last = -1; /* The last place that does not pass, with only free places since. */
    for (int i = 0; i < (int)PLACES; ++i) {
        if (!free[i]) {
            last = -1;
        } else if (states[rule][i] != CP_OBL_PASS) {
            if (last >= 0 && i - last > 1 && i - last <= (int)GROUP + 1) {
                CHECK(false, cp_obl_rule(rule)->name);
                printf("     the slots at the places %d to %d pass\n", last + 1, i - 1);
            }
            last = i;
        } else {
            /* A place that passes. */
        }
    }
}

static void test_all_rules(void)
{
    static const Sweep sweeps[] = {{17000, 8600, 10200}, {45600, 16200, 17900},
                                   {40100, 16200, 24400}};
    static CpOblResult before[CP_OBL_RULE_COUNT];
    static uint32_t items[CP_OBL_RULE_COUNT];
    size_t changed = 0U;
    MaBoard board = {.layers = 4U};
    mt_board();
    ma_board(&board);
    CHECK(mt_open(), "the board of all rules");
    mt_measure_once();
    for (int rule = 0; rule < (int)CP_OBL_RULE_COUNT; ++rule) {
        const MaExample *example = ma_example((CpOblRuleId)rule);
        before[rule] = *mt_judge_only(ma_add(example, example->objects, MA_LIMIT_WIDE));
    }
    for (size_t k = 0U; k < sizeof sweeps / sizeof sweeps[0]; ++k) {
        static bool free[PLACES];
        for (int32_t place = 0; place < (int32_t)PLACES; ++place) {
            free[place] = open_slot(&sweeps[k], place, &board);
            for (int rule = 0; free[place] && rule < (int)CP_OBL_RULE_COUNT; ++rule) {
                items[rule] = add_rule((CpOblRuleId)rule, &before[rule]);
                states[rule][place] = mt_judge_only(items[rule])->state;
                changed += states[rule][place] != CP_OBL_PASS ? 1U : 0U;
            }
        }
        for (int rule = 0; rule < (int)CP_OBL_RULE_COUNT; ++rule) {
            compare_places((CpOblRuleId)rule, free);
        }
    }
    printf("     %zu results do not pass\n", changed);
    CHECK(changed > 0U, "the slots have an effect");
}

/* ---- A narrow slot between two nets ------------------------------------------------------- */

static CpBoardPoint at(double x, double y)
{
    const CpBoardPoint point = {(int32_t)lround(x * MM), (int32_t)lround(y * MM)};
    return point;
}

/* FB is on the top, and SW is exactly beneath it on the bottom, with a ground plane between. The slot
 * in the plane is 0.4 mm wide, and the plane must go 0.1 mm past the line between the two nets. So the
 * two nets see each other through a slot at each place, and their distance is 0. */
static void test_feedback(void)
{
    const CpBoardBox full = {at(1, 1), at(99, 79)};
    mt_board();
    uint32_t item = 0U;
    for (int i = 0; i < 48; i += (int)STEP) {
        const double x = 12.0 + 0.7731 * i;
        const CpBoardBox slot = {at(x, 25), at(x + 0.4, 35)};
        mt_again();
        mt_two_pads("R1", "0", at(9.2, 30), 0, "A", "FB");
        mt_two_pads("R2", "0", at(50.8, 30), 0, "FB", "B");
        mt_track("F.Cu", at(10, 30), at(50, 30), 200 * UM, "FB");
        mt_track("B.Cu", at(10, 30), at(50, 30), 200 * UM, "SW");
        mt_plane("GND", "In1.Cu", full, i > 0 ? &slot : NULL, i > 0 ? 1U : 0U);
        CHECK(mt_open(), "a slot between FB and SW");
        if (item == 0U) {
            item = mt_obligation(CP_OBL_SWITCHING_FEEDBACK_DISTANCE, "S:=FB A:=SW R:=GND", 5 * MM,
                                 -1);
        }
        const CpOblResult *result = mt_judge(item);
        const bool good = (bool)(i == 0 ? result->state == CP_OBL_PASS
                                 : result->state == CP_OBL_FAIL
                                   && result->measured.low <= result->measured.error);
        if (!good) {
            CHECK(false, "the distance through a slot is 0");
            printf("     the slot is at x = %.4f\n", x);
        }
    }
}

/* FB and SW have two parts each, and a slot is between the inner parts. The nearest pairs are hidden,
 * but FB at x = 30 sees SW at x = 31.5 through the slot. Only a slot that is too short or too far
 * away hides this pair too. */
static void test_far_pair(void)
{
    static const CpBoardBox slots[] = {{{30600 * UM, 22 * MM}, {30900 * UM, 28 * MM}},
                                       {{30600 * UM, 24 * MM}, {30900 * UM, 24500 * UM}},
                                       {{36600 * UM, 22 * MM}, {36900 * UM, 28 * MM}}};
    mt_board();
    uint32_t item = 0U;
    for (size_t i = 0U; i < sizeof slots / sizeof slots[0]; ++i) {
        mt_again();
        mt_two_pads("R1", "0", at(30, 18.65), 270, "A", "FB");
        mt_two_pads("R2", "0", at(32.5, 18.65), 270, "B", "FB");
        mt_two_pads("R3", "0", at(40, 18.65), 270, "SW", "C");
        mt_track("F.Cu", at(30, 19.5), at(30, 30), 200 * UM, "FB");
        mt_track("F.Cu", at(32.5, 19.5), at(32.5, 30), 200 * UM, "FB");
        mt_track("F.Cu", at(30, 30), at(32.5, 30), 200 * UM, "FB");
        mt_track("B.Cu", at(29, 21), at(29, 29), 200 * UM, "SW");
        mt_track("B.Cu", at(31.5, 21), at(31.5, 29), 200 * UM, "SW");
        mt_track("B.Cu", at(29, 21), at(31.5, 21), 200 * UM, "SW");
        mt_plane("GND", "In1.Cu", (CpBoardBox){at(1, 1), at(99, 79)}, &slots[i], 1U);
        CHECK(mt_open(), "two parts of FB and of SW");
        if (item == 0U) {
            item = mt_obligation(CP_OBL_SWITCHING_FEEDBACK_DISTANCE, "S:=FB A:=SW R:=GND",
                                 1400 * UM, -1);
        }
        const CpOblResult *result = mt_judge(item);
        const bool good = (bool)(i == 2U ? result->state == CP_OBL_PASS
                                 : result->state == CP_OBL_FAIL
                                   && llabs(result->measured.low - 1300 * UM) <= 40 * UM);
        if (!good) {
            CHECK(false, "the pair that is not the nearest one");
            ma_print(item, "far pair");
        }
    }
}

/* ---- Many short openings beneath a trace ---------------------------------------------------- */

/* Each opening is too short for an effect on the impedance. But together they are 0.7 mm or 0.45 mm of
 * each millimetre, so the trace has no plane for more than 1 mm. A real grid has much more inductance
 * than a plane, so the value of a complete plane is wrong. */
static void test_many_openings(void)
{
    static const double lengths[] = {0.7, 0.45, 0.2};
    CpBoardBox slots[33];
    mt_board();
    uint32_t item = 0U;
    for (int i = 0; i < 24; i += (int)STEP) {
        const double length = lengths[i / 8];
        const double pitch = i % 8 < 4 ? 1.0 : 1.13;
        for (int k = 0; k < 31; ++k) {
            const double x = 13.0 + 0.137 * (i % 8) + pitch * k;
            slots[k].min = at(x, 17);
            slots[k].max = at(x + length, 23);
        }
        mt_again();
        mt_two_pads("R1", "0", at(9.2, 20), 0, "A", "SIG");
        mt_two_pads("R2", "0", at(50.8, 20), 0, "SIG", "B");
        mt_track("F.Cu", at(10, 20), at(50, 20), 350 * UM, "SIG");
        mt_plane("GND", "In1.Cu", (CpBoardBox){at(1, 1), at(99, 79)}, slots, i == 0 ? 1U : 31U);
        CHECK(mt_open(), "a plane with many openings");
        if (item == 0U) {
            item = mt_obligation(CP_OBL_IMPEDANCE_SINGLE, "S:=SIG R:=GND",
                                 45 * (int64_t)CP_OBL_SCALE, 55 * (int64_t)CP_OBL_SCALE);
        }
        const bool pass = (bool)(mt_judge(item)->state == CP_OBL_PASS);
        if (pass != (bool)(i == 0)) {
            CHECK(false, i == 0 ? "one short opening has no effect" : "many openings do not pass");
            ma_print(item, "openings");
        }
    }
}

/* The same for copper of another net between the trace and its plane, and beside it. */
static void test_much_copper(void)
{
    mt_board();
    for (int i = 0; i < 12; ++i) {
        const bool between = (bool)(i % 2 == 0);
        mt_again();
        mt_two_pads("R1", "0", at(9.2, 20), 0, "A", "SIG");
        mt_two_pads("R2", "0", at(50.8, 20), 0, "SIG", "B");
        mt_track("F.Cu", at(10, 20), at(50, 20), 350 * UM, "SIG");
        for (int k = 0; k < 30; ++k) {
            const double x = 14.0 + 0.11 * i + k;
            mt_track(between ? "In1.Cu" : "F.Cu", at(x, between ? 17 : 20.4), at(x, 25),
                     300 * UM, "OTHER");
        }
        mt_plane("GND", between ? "In2.Cu" : "In1.Cu", (CpBoardBox){at(1, 1), at(99, 79)}, NULL, 0U);
        CHECK(mt_open(), "a trace with much other copper");
        const uint32_t item = mt_obligation(CP_OBL_IMPEDANCE_SINGLE, "S:=SIG R:=GND", 0,
                                            1000 * (int64_t)CP_OBL_SCALE);
        const CpOblMeasurement *value = &mt_judge_only(item)->measured;
        /* 9 mm of the trace have no value, or the error has the effect of the copper beside it. */
        if (between ? value->skipped == 0U && !value->outside_model
                    : value->error < 2 * (int64_t)CP_OBL_SCALE) {
            CHECK(false, between ? "copper between the trace and its plane" : "copper beside it");
            ma_print(item, "copper");
        }
    }
}

void test_measure_samples(void)
{
    test_all_rules();
}

void test_measure_samples_more(void)
{
    test_feedback();
    test_far_pair();
    test_many_openings();
    test_much_copper();
}
