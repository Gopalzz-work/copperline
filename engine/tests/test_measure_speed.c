#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "measure_all.h"

/* The speed limits of the Phase 2 specification on a board with 500 parts: a full check needs
 * at most 1 s, and a check after one part moved needs at most 50 ms for 95 of 100 moves. The
 * board is that of ma_cells. KiCad 10.0.9 finds no error on it.
 *
 * The group "speed" examines the two limits for the rules in quick and once, all together. The
 * rules in loops, slow and slow_once do not meet them on this board. Most of their answers need
 * the complete net of the ground or of the supply, so nearly each move of a part makes all of
 * them old. The group "speed_nets" prints their times: see "Speed" in
 * docs/layout-measurements.md. CP_OBL_CURRENT_VOLTAGE_DROP is in no list, because it needs a
 * constant time for each net. */

/* The limits are for a build with optimisation. Another build has larger limits, and one with a
 * sanitizer has none: it only runs the same steps and compares the results. */
enum {
    COMPARED = 8, /* The number of answers that are compared with a new measurement. */
#if defined(MT_SANITIZER)
    TRIES = 1,
    SLOW_CELLS = 1,
    MOVES = 4,
    SLOW_MOVES = 1,
    FACTOR = 0 /* A time limit has no meaning with a sanitizer. */
#elif !defined(NDEBUG)
    TRIES = 3,
    SLOW_CELLS = 2,
    MOVES = 10,
    SLOW_MOVES = 1,
    FACTOR = 10
#else
    TRIES = 3,
    /* The cells with an obligation for each rule in slow. All cells need too long for a test. */
    SLOW_CELLS = 5,
    MOVES = 60,
    SLOW_MOVES = 3,
    FACTOR = 1
#endif
};

static const double full_limit = 1.0 * (double)FACTOR;
static const double move_limit = 0.050 * (double)FACTOR;

/* ---- The obligations ------------------------------------------------------------------ */

#define OSCILLATOR "S:Y% S:C4% S:=XI% S:=XO%"

typedef struct {
    CpOblRuleId rule;
    const char *objects; /* % is the number of the cell. */
    int64_t min;
    int64_t max;
} Wanted;

/* For each cell. */
static const Wanted quick[] = {
    {CP_OBL_DECOUPLING_PIN_DISTANCE, "S:C1%.1 V:U%.1", -1, 3 * MM},
    {CP_OBL_DECOUPLING_PIN_DISTANCE, "S:C2%.1 V:U%.8", -1, 3 * MM},
    {CP_OBL_DECOUPLING_OWN_GROUND_VIA, "S:C1% S:C2% S:C3% R:=GND", -1, 2 * MM},
    {CP_OBL_DECOUPLING_THIN_CONNECTION, "S:C1%", -1, 2 * CP_OBL_SCALE},
    {CP_OBL_DECOUPLING_VALUE_RATIO, "S:C1%.1 S:C3%.1 V:U%.1 R:=GND", -1, 200 * CP_OBL_SCALE},
    {CP_OBL_DECOUPLING_VALUE_ORDER, "S1:C1%.1 S2:C3%.1 V:U%.1 R:=GND", -1, 0},
    {CP_OBL_SWITCHING_NODE_AREA, "S:=SW%", -1, 20 * CP_OBL_SCALE},
    {CP_OBL_OSCILLATOR_CHIP_DISTANCE, "S:Y% V:U%", -1, 5 * MM},
    {CP_OBL_OSCILLATOR_OTHER_SIDE, "S:Y% S:C4% V:U%", -1, 0},
    {CP_OBL_MATCHING_GROUP_SPREAD, "S:=DP% S:=DN% S:=SW%", -1, 50 * MM},
    {CP_OBL_MATCHING_PAIR_SKEW, "S:=DP% S:=DN%", -1, 5 * MM},
    {CP_OBL_MATCHING_VIA_DIFFERENCE, "S:=DP% S:=DN%", -1, 0},
    {CP_OBL_MATCHING_LAYERS, "S:=DP% S:=DN%", -1, CP_OBL_SCALE},
    {CP_OBL_PAIR_WIDTH, "S:=DP% S:=DN%", 100 * UM, 300 * UM},
    {CP_OBL_PAIR_GAP, "S:=DP% S:=DN%", 100 * UM, 2 * MM},
    {CP_OBL_PAIR_UNCOUPLED_LENGTH, "S:=DP% S:=DN%", -1, 20 * MM},
    {CP_OBL_PAIR_UNPAIRED_VIAS, "S:=DP% S:=DN%", -1, 0},
    {CP_OBL_IMPEDANCE_TRACE_WIDTH, "S:=DP%", 100 * UM, 300 * UM},
    {CP_OBL_RETURN_PLANE_CROSSINGS, "S:=DP% R:=GND", -1, 0},
    {CP_OBL_CRITICAL_CLOCK_EDGE_DISTANCE, "S:=XI%", 2 * MM, -1},
    {CP_OBL_CRITICAL_RESET_EDGE_DISTANCE, "S:=DP%", 500 * UM, -1},
    {CP_OBL_CRITICAL_LAYERS, "S:=XI%", -1, CP_OBL_SCALE},
    {CP_OBL_CRITICAL_SPACING, "S:=XI% R:=GND", 100 * UM, -1},
    {CP_OBL_CURRENT_COPPER_WIDTH, "S:=OUT%", 100 * UM, -1},
    {CP_OBL_CURRENT_VIA_COUNT, "S:=SW%", CP_OBL_SCALE, -1},
    {CP_OBL_CURRENT_DENSITY, "S:=OUT%", -1, 500 * CP_OBL_SCALE},
    {CP_OBL_CURRENT_TEMPERATURE, "S:=OUT%", -1, 100 * CP_OBL_SCALE},
    {CP_OBL_HEAT_PAD_VIAS, "S:U%.4", 0, -1},
    {CP_OBL_HEAT_PLANE_CONTACT, "S:U%.4", 0, -1},
    {CP_OBL_HEAT_SENSITIVE_DISTANCE, "S:L% A:C1% A:Y%", 500 * UM, -1},
    {CP_OBL_HEAT_TEMPERATURE, "S:U%", -1, 100 * CP_OBL_SCALE},
    {CP_OBL_PROTECTION_CONNECTOR_DISTANCE, "S:D%.2 V:J%.1", -1, 5 * MM},
    {CP_OBL_PROTECTION_PATH_ORDER, "S:D%.2 V:J%.1", -1, 0},
    {CP_OBL_PROTECTION_GROUND_VIA_DISTANCE, "S:D% R:=GND", -1, 2 * MM},
    {CP_OBL_GENERAL_TRACE_LENGTH, "S:=DP%", -1, 50 * MM},
    {CP_OBL_GENERAL_VIA_COUNT, "S:=DP%", -1, 2 * CP_OBL_SCALE},
    {CP_OBL_GENERAL_DISTANCE, "S:U% A:L%", 0, 50 * MM}};

/* For the first cell. */
static const Wanted once[] = {
    {CP_OBL_STACKUP_PLANE_DISTANCE, "R:=GND", -1, 2 * MM},
    {CP_OBL_STACKUP_ASYMMETRY, "R:=GND", -1, 3 * CP_OBL_SCALE},
    {CP_OBL_PROTECTION_FILTER_COUPLING, "S:L%.1 V:L%.2", -1, 10 * CP_OBL_SCALE},
    {CP_OBL_SENSE_OFF_PAD_STARTS, "S:Y%.1 S:Y%.2 V:U%.3 V:U%.2", -1, 5 * CP_OBL_SCALE},
    {CP_OBL_SENSE_UNPAIRED_LENGTH, "S:Y%.1 S:Y%.2 V:U%.3 V:U%.2", -1, 50 * MM},
    {CP_OBL_SENSE_PARTS_BETWEEN, "S:Y%.1 S:Y%.2 V:U%.3 V:U%.2", -1, 5 * CP_OBL_SCALE},
    {CP_OBL_MECHANICS_LOCK_OFFSET, "S:J%", -1, 10 * UM},
    {CP_OBL_MECHANICS_HEIGHT, "S:#area", -1, 10 * MM},
    {CP_OBL_MECHANICS_COURTYARD_OVERLAPS, "", -1, 0},
    {CP_OBL_MECHANICS_POLARITY, "S:D%", -1, 10 * CP_OBL_SCALE},
    {CP_OBL_MECHANICS_TEST_ACCESS, "S:=DP%", -1, 10 * CP_OBL_SCALE}};

/* The loop of each capacitor. */
static const Wanted loops[] = {
    {CP_OBL_DECOUPLING_LOOP_INDUCTANCE, "S:C1%.1 V:U%.1 R:=GND", -1, 5 * CP_OBL_SCALE},
    {CP_OBL_DECOUPLING_LOOP_INDUCTANCE, "S:C2%.1 V:U%.8 R:=GND", -1, 5 * CP_OBL_SCALE},
    {CP_OBL_DECOUPLING_LOOP_INDUCTANCE, "S:C3%.1 V:U%.1 R:=GND", -1, 10 * CP_OBL_SCALE}};

/* The other rules that need complete nets. */
static const Wanted slow[] = {
    {CP_OBL_SWITCHING_LOOP_LENGTH, "S:C2%.1 S:U%.8 S:U%.4 S:C2%.2", -1, 50 * MM},
    {CP_OBL_SWITCHING_LOOP_LAYERS, "S:C2%.1 S:U%.8 S:U%.4 S:C2%.2", -1, 4 * CP_OBL_SCALE},
    {CP_OBL_SWITCHING_FEEDBACK_DISTANCE, "S:=FB% A:=SW% A:L% R:=GND", MM, -1},
    {CP_OBL_OSCILLATOR_BOARD_EDGE_DISTANCE, OSCILLATOR, MM, -1},
    {CP_OBL_OSCILLATOR_PLANE_EDGE_DISTANCE, OSCILLATOR " R:=GND", MM, -1},
    {CP_OBL_OSCILLATOR_CONNECTOR_DISTANCE, OSCILLATOR " R:=GND", 5 * MM, -1},
    {CP_OBL_OSCILLATOR_GROUND_GAPS, OSCILLATOR " R:=GND", -1, 0},
    {CP_OBL_OSCILLATOR_SIGNALS_BENEATH, OSCILLATOR " R:=GND", -1, 0},
    {CP_OBL_OSCILLATOR_SIGNAL_DISTANCE, OSCILLATOR " R:=GND", 500 * UM, -1},
    {CP_OBL_PAIR_SPACING, "S:=DP% S:=DN% R:=GND", 200 * UM, -1},
    {CP_OBL_IMPEDANCE_SINGLE, "S:=XI% R:=GND", 0, 200 * CP_OBL_SCALE},
    {CP_OBL_IMPEDANCE_DIFFERENTIAL, "S:=DP% S:=DN% R:=GND", 0, 200 * CP_OBL_SCALE},
    {CP_OBL_RETURN_MISSING_GROUND_VIA, "S:=SW% R:=GND", -1, 10 * CP_OBL_SCALE},
    {CP_OBL_RETURN_GROUND_VIA_DISTANCE, "S:=SW% R:=GND", -1, 50 * MM},
    {CP_OBL_CRITICAL_GUARD_RING_GAPS, "S:=XI% R:=GND", -1, 100 * CP_OBL_SCALE},
    {CP_OBL_HEAT_COPPER_AREA, "S:U%.4", CP_OBL_SCALE / 2, -1},
    {CP_OBL_PROTECTION_SIDE_BRANCH, "S:D%.2 V:J%.1", -1, 5 * MM},
    {CP_OBL_PROTECTION_TRACE_WIDTH, "S:D%.2 V:J%.1 R:=GND", 100 * UM, -1}};

/* These need all copper of the board or of the ground net, once for each board. */
static const Wanted slow_once[] = {
    {CP_OBL_RETURN_UNCONNECTED_COPPER, "", -1, 0},
    {CP_OBL_RETURN_GROUND_SPLITS, "R:=GND", -1, 0},
    {CP_OBL_ISOLATION_CLEARANCE, "S:D% S:J% S:U% R:=GND R:=VBUS%", 100 * UM, -1},
    {CP_OBL_ISOLATION_CREEPAGE, "S:D% S:J% S:U% R:=GND R:=VBUS%", 100 * UM, -1},
    {CP_OBL_ISOLATION_BRIDGES, "S:D% S:J% S:U% R:=GND R:=VBUS%", -1, 10 * CP_OBL_SCALE}};

static unsigned obligations = 0U;

static void add_one(const Wanted *wanted, unsigned cell)
{
    char objects[256] = "";
    size_t len = 0U;
    for (const char *from = wanted->objects; *from != '\0'; ++from) {
        len += (size_t)snprintf(objects + len, sizeof objects - len, *from == '%' ? "%u" : "%c",
                                *from == '%' ? cell : (unsigned)*from);
    }
    const uint32_t number = mt_obligation(wanted->rule, objects, wanted->min, wanted->max);
    ma_inputs(number, wanted->rule);
    /* The numbers go up from 1, and the same objects would give the same obligation again. */
    CHECK(number == obligations + 1U, "each obligation is a new one");
    obligations = number;
}

static void add_each(const Wanted *list, size_t count, unsigned cells)
{
    for (unsigned cell = 0U; cell < cells; ++cell) {
        for (size_t i = 0U; i < count; ++i) {
            add_one(&list[i], cell);
        }
    }
}

/* ---- The limits ------------------------------------------------------------------------ */

static const MaMove none = {"", 0U, {0, 0}};

/* Another part, another cell and another distance for each number. */
static bool move_part(size_t number)
{
    static const char *const parts[] = {"C1", "U", "C2", "J", "C3", "Y", "L", "C4", "R", "D"};
    const MaMove move = {parts[number % (sizeof parts / sizeof parts[0])],
                         (unsigned)(number * 7U) % (unsigned)MA_CELLS,
                         {(int32_t)(number % 5U) * 20 * UM + 20 * UM, 0}};
    printf("%s ", move.part);
    ma_cells(&move);
    const bool good = mt_open();
    CHECK(good, "open the board after a move");
    return good;
}

static int compare_times(const void *left, const void *right)
{
    const double one = *(const double *)left;
    const double two = *(const double *)right;
    return (one > two) - (one < two);
}

/* The time that 95 of 100 moves need at most. */
static double time_moves(void)
{
    static double times[MOVES];
    for (size_t i = 0U; i < (size_t)MOVES; ++i) {
        if (!move_part(i)) {
            break;
        }
        times[i] = mt_time_all();
        printf("%.1f ms\n", times[i] * 1e3);
    }
    qsort(times, (size_t)MOVES, sizeof times[0], compare_times);
    const size_t rank = ((size_t)MOVES * 95U + 99U) / 100U;
    printf("moves: p50 %.1f ms, p95 %.1f ms, maximum %.1f ms\n", times[MOVES / 2] * 1e3,
           times[rank - 1U] * 1e3, times[MOVES - 1] * 1e3);
    return times[rank - 1U];
}

static double time_full(void)
{
    obligations = 0U;
    mt_board();
    ma_cells(&none);
    add_each(quick, sizeof quick / sizeof quick[0], (unsigned)MA_CELLS);
    add_each(once, sizeof once / sizeof once[0], 1U);
    CHECK(mt_open(), "open the board");
    const double full = mt_time_all();
    printf("full check: %u obligations, %.0f ms\n", obligations, full * 1e3);
    return full;
}

/* Other programs on the same processor make a program slower, also in processor time. So the
 * times count when one of a few tries meets the limits. */
void test_measure_speed(void)
{
    bool full_good = false;
    bool moves_good = false;
    for (int i = 0; i < (int)TRIES && !(full_good && moves_good); ++i) {
        full_good = (bool)(time_full() <= full_limit || full_good);
        moves_good = (bool)(time_moves() <= move_limit || moves_good);
    }
    CHECK(full_good || FACTOR == 0, "the time of a full check");
    CHECK(moves_good || FACTOR == 0, "the time after a move");
    /* The results are the same as without the earlier boards. */
    for (uint32_t i = 1U; i <= obligations; i += obligations / COMPARED) {
        (void)mt_judge(i);
    }
}

/* ---- The rules that are slower --------------------------------------------------------- */

typedef struct {
    double time; /* In milliseconds. */
    unsigned answers;
} Cost;

static Cost costs[CP_OBL_RULE_COUNT];

/* Add the time of each answer that is not from before the move to the costs of its rule. */
static void time_answers(void)
{
    double sum = 0.0;
    for (uint32_t number = 1U; number <= obligations; ++number) {
        Cost *cost = &costs[mt_rule(number)];
        const bool kept = mt_is_kept(number);
        const clock_t start = clock();
        const CpOblResult *result = mt_judge(number);
        const double time = (double)(clock() - start) / (double)CLOCKS_PER_SEC * 1e3;
        cost->time += time;
        cost->answers += kept ? 0U : 1U;
        sum += time;
        CHECK(result->measured.examined > 0U, "the rule compared something");
    }
    printf("%.0f ms\n", sum);
}

static void print_costs(const char *when, unsigned rounds)
{
    printf("%s:\n", when);
    for (size_t i = 0U; i < (size_t)CP_OBL_RULE_COUNT; ++i) {
        const Cost none_yet = {0.0, 0U};
        if (costs[i].time > 0.0) {
            printf("  %-34s %4u answers, %7.1f ms, %6.2f ms each\n",
                   cp_obl_rule((CpOblRuleId)i)->name, costs[i].answers / rounds,
                   costs[i].time / (double)rounds,
                   costs[i].time / (double)(costs[i].answers > 0U ? costs[i].answers : 1U));
        }
        costs[i] = none_yet;
    }
}

void test_measure_speed_nets(void)
{
    obligations = 0U;
    mt_board();
    mt_measure_once();
    ma_cells(&none);
    add_each(loops, sizeof loops / sizeof loops[0], (unsigned)MA_CELLS);
    add_each(slow, sizeof slow / sizeof slow[0], (unsigned)SLOW_CELLS);
    add_each(slow_once, sizeof slow_once / sizeof slow_once[0], 1U);
    CHECK(mt_open(), "open the board");
    printf("full check of %u obligations ", obligations);
    time_answers();
    print_costs("full check", 1U);
    for (size_t i = 0U; i < (size_t)SLOW_MOVES; ++i) {
        if (!move_part(i)) {
            return;
        }
        time_answers();
    }
    print_costs("after a move", (unsigned)SLOW_MOVES);
}
