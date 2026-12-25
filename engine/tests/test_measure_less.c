#include <math.h>
#include <stdio.h>
#include <string.h>
#include "measure_all.h"

/* Less copper or a larger opening never makes a result better.
 *
 * The first test makes an opening of the planes larger in steps, and the second one removes each track
 * and each via of the nets of an obligation. Both compare all rules. The next tests are boards with a
 * known answer. */

enum {
    TEXT = 32
};

/* ---- All rules -------------------------------------------------------------------------- */

/* The definition of these rules counts copper as bad, also that of the ground net. */
static bool can_improve(CpOblRuleId rule)
{
    return (bool)(rule == CP_OBL_ISOLATION_CLEARANCE || rule == CP_OBL_ISOLATION_CREEPAGE
                  || rule == CP_OBL_ISOLATION_BRIDGES || rule == CP_OBL_STACKUP_ASYMMETRY);
}

/* The limit is a little better than the value of the first board, so this fails there for certain. */
static uint32_t add_strict(CpOblRuleId rule, const CpOblResult *before)
{
    const MaExample *example = ma_example(rule);
    const CpOblMeasurement *value = &before->measured;
    const bool max = (bool)(cp_obl_rule(rule)->bound != CP_OBL_BOUND_MIN);
    /* The limit of a count is a whole number. */
    const int64_t step = cp_obl_rule(rule)->quantity == CP_OBL_COUNT ? CP_OBL_SCALE : 1;
    const int64_t limit = max ? (value->high - value->error - 1) / step * step
                              : (value->low + value->error + step) / step * step;
    const CpOblLimit wanted = ma_limit_at(example, limit > 0 ? limit : 0);
    return ma_add_limit(example, example->objects, &wanted);
}

/* The result of the board with less copper, if it is better than that of the board before. */
static bool is_better(CpOblRuleId rule, const CpOblResult *before)
{
    const MaExample *example = ma_example(rule);
    const CpOblMeasurement *value = &before->measured;
    const CpOblResult *wide = mt_judge_only(ma_add(example, example->objects, MA_LIMIT_WIDE));
    if (before->state != CP_OBL_PASS && before->state != CP_OBL_FAIL
        && wide->state == CP_OBL_PASS) {
        return true;
    }
    if (!value->has_value
        || (cp_obl_rule(rule)->bound != CP_OBL_BOUND_MIN && value->high - value->error <= 0)) {
        return false;
    }
    return (bool)(mt_judge_only(add_strict(rule, before))->state == CP_OBL_PASS);
}

static void read_all(CpOblResult *results)
{
    for (int rule = 0; rule < (int)CP_OBL_RULE_COUNT; ++rule) {
        const MaExample *example = ma_example((CpOblRuleId)rule);
        results[rule] = *mt_judge_only(ma_add(example, example->objects, MA_LIMIT_WIDE));
    }
}

static void report(CpOblRuleId rule, const CpOblResult *before, const char *what)
{
    CHECK(false, cp_obl_rule(rule)->name);
    printf("     %s\n     before: %s, %.6f to %.6f, error %.6f\n", what,
           cp_obl_state_name(before->state), (double)before->measured.low / 1e6,
           (double)before->measured.high / 1e6, (double)before->measured.error / 1e6);
    ma_print(ma_add(ma_example(rule), ma_example(rule)->objects, MA_LIMIT_WIDE), "now");
}

/* An opening around one place grows. Its sizes in micrometres are half of its sides. */
static void test_growing(void)
{
    static const int32_t places[][2] = {{3600, 10400}, {21000, 9300}, {45500, 17000},
                                        {60500, 27100}, {10000, 9000}, {40600, 23000}};
    static const int32_t sizes[] = {250, 600, 1200, 2500, 4500, 7000};
    static const char *const layers[] = {"In1.Cu", NULL};
    static CpOblResult before[CP_OBL_RULE_COUNT];
    size_t compared = 0U;
    mt_board();
    for (size_t i = 0U; i < 2U * sizeof places / sizeof places[0]; ++i) {
        MaBoard board = {.layers = 4U, .slot_layer = layers[i % 2U]};
        const int32_t *place = places[i / 2U];
        ma_board(&board);
        CHECK(mt_open(), "the board without an opening");
        mt_measure_once();
        read_all(before);
        for (size_t k = 0U; k < sizeof sizes / sizeof sizes[0]; ++k) {
            const int32_t slot[4] = {place[0] - sizes[k], place[1] - sizes[k],
                                     place[0] + sizes[k], place[1] + sizes[k]};
            memcpy(board.slot, slot, sizeof slot);
            if (slot[0] < 800 || slot[1] < 800 || !ma_slot_is_free(&board)) {
                continue;
            }
            ma_board(&board);
            CHECK(mt_open(), "the board with an opening");
            for (int rule = 0; rule < (int)CP_OBL_RULE_COUNT; ++rule) {
                char text[TEXT];
                (void)snprintf(text, sizeof text, "place %zu, size %zu", i, k);
                if (!can_improve((CpOblRuleId)rule)
                    && is_better((CpOblRuleId)rule, &before[rule])) {
                    report((CpOblRuleId)rule, &before[rule], text);
                }
                compared++;
            }
            read_all(before);
        }
    }
    printf("     compared %zu results with a larger opening\n", compared);
    CHECK(compared > 800U, "the number of openings");
}

/* The obligation names the net. */
static bool names(const MaExample *example, const char *net)
{
    const size_t len = strlen(net);
    for (const char *at = strstr(example->objects, net); at != NULL; at = strstr(at + 1, net)) {
        if (at > example->objects && at[-1] == '=' && (at[len] == ' ' || at[len] == '\0')) {
            return true;
        }
    }
    return false;
}

/* The net of a track or via of the text of the board, or an empty text without this object. */
static void net_of(const char *name, char net[TEXT])
{
    char mark[2 * TEXT];
    (void)snprintf(mark, sizeof mark, "(uuid %s)", name);
    const char *at = strstr(mt_text(), mark);
    net[0] = '\0';
    while (at != NULL && at > mt_text() && at[-1] != '\n') {
        at--;
    }
    const char *start = at != NULL ? strstr(at, "(net \"") : NULL;
    if (start != NULL) {
        (void)snprintf(net, (size_t)TEXT, "%.*s", (int)strcspn(start + 6, "\""), start + 6);
    }
}

/* Without a track or via of a net that the obligation names. Copper of these rules is bad, or the copper
 * that stays is a different trace with its own value. */
static bool is_free(CpOblRuleId rule)
{
    return (bool)(can_improve(rule) || rule == CP_OBL_RETURN_UNCONNECTED_COPPER);
}

static void test_without(void)
{
    static CpOblResult before[CP_OBL_RULE_COUNT];
    size_t compared = 0U;
    MaBoard board = {.layers = 4U};
    ma_board(&board);
    CHECK(mt_open(), "the board with all copper");
    mt_measure_once();
    read_all(before);
    for (unsigned i = 1U; i <= (unsigned)MA_TRACKS + (unsigned)MA_VIAS; ++i) {
        const bool via = (bool)(i > (unsigned)MA_TRACKS);
        const unsigned number = via ? i - (unsigned)MA_TRACKS : i;
        char name[TEXT];
        char net[TEXT];
        board.gone_track = 0U;
        board.gone_via = 0U;
        ma_board(&board);
        (void)snprintf(name, sizeof name, "%c%u", via ? 'v' : 't', number);
        net_of(name, net);
        if (net[0] == '\0') {
            continue;
        }
        board.gone_track = via ? 0U : number;
        board.gone_via = via ? number : 0U;
        ma_board(&board);
        CHECK(mt_open(), "the board without a track or via");
        for (int rule = 0; rule < (int)CP_OBL_RULE_COUNT; ++rule) {
            const MaExample *example = ma_example((CpOblRuleId)rule);
            if (names(example, net) && !is_free((CpOblRuleId)rule)) {
                if (is_better((CpOblRuleId)rule, &before[rule])) {
                    report((CpOblRuleId)rule, &before[rule], name);
                }
                compared++;
            }
        }
    }
    printf("     compared %zu results without a track or via\n", compared);
    CHECK(compared > 300U, "the number of tracks and vias");
}

/* ---- Slots in two planes ---------------------------------------------------------------- */

static CpBoardPoint at(double x, double y)
{
    const CpBoardPoint point = {(int32_t)lround(x * MM), (int32_t)lround(y * MM)};
    return point;
}

/* The capacitor and the chip have 20 mm between them, and the planes of the ground and of the supply
 * can have a slot across it. slots has a bit for each plane. */
static void two_planes(unsigned slots, double end)
{
    const CpBoardBox full = {at(10, 20), at(50, 60)};
    const CpBoardBox slot = {at(29.5, 20.0), at(30.5, end)};
    mt_again();
    mt_two_pads("C1", "100n", at(20, 40), 0, "VDD", "GND");
    mt_two_pads("U1", "Chip", at(40, 40), 0, "VDD", "GND");
    mt_plane("GND", "In1.Cu", full, &slot, slots & 1U);
    mt_plane("VDD", "In2.Cu", full, &slot, (slots >> 1U) & 1U);
    mt_via("V1", at(19.2, 41), "VDD");
    mt_via("V2", at(20.8, 41), "GND");
    mt_via("V3", at(39.2, 41), "VDD");
    mt_via("V4", at(40.8, 41), "GND");
    for (int i = 0; i < 4; ++i) {
        static const double x[4] = {19.2, 20.8, 39.2, 40.8};
        mt_track("F.Cu", at(x[i], 40), at(x[i], 41), 300 * UM, i % 2 == 0 ? "VDD" : "GND");
    }
    CHECK(mt_open(), "two planes with slots");
}

/* A separate calculation of the two planes alone, with a sheet of elements of 1 mm, gives 4.92 nH for a
 * slot up to y = 57 in both planes. The vias, traces and parts add to this. */
static void test_slots(void)
{
    static const double ends[] = {41.0, 45.0, 50.0, 57.0};
    mt_board();
    for (size_t i = 0U; i < sizeof ends / sizeof ends[0]; ++i) {
        double most[4];
        for (unsigned slots = 0U; slots < 4U; ++slots) {
            two_planes(slots, ends[i]);
            const uint32_t item = mt_obligation(CP_OBL_DECOUPLING_LOOP_INDUCTANCE,
                                                "S:C1 V:U1.1 R:=GND", -1, 100 * MM);
            const CpOblMeasurement *value = &mt_judge_only(item)->measured;
            most[slots] = (double)(value->high + value->error) / 1e6;
        }
        printf("     slot to %.0f: %.2f, %.2f, %.2f, %.2f nH\n", ends[i], most[0], most[1],
               most[2], most[3]);
        CHECK(most[1] >= most[0] && most[2] >= most[0], "a slot does not make the loop better");
        /* With one slot, the bound is for a current below the slot, and with two slots for a current
         * around both of them. So the numbers for one slot can be larger. */
        CHECK(most[3] >= (ends[i] > 42.0 ? 1.5 : 1.1) * most[0], "slots in both planes add much");
        CHECK(ends[i] < 57.0 || most[3] > 4.92, "the separate calculation");
    }
}

/* ---- Pads in a plane ---------------------------------------------------------------------- */

/* A trace crosses a hole of the ground plane on the bottom. In the hole is a pad of another net with
 * 0.5 mm around it. Only a pin with a drilled hole can close the hole, and only up to 4 mm. */
static void pad_board(double size, bool drilled)
{
    const double half = size / 2.0 + 0.5;
    const CpBoardBox hole = {at(30 - half, 20 - half), at(30 + half, 20 + half)};
    mt_again();
    mt_two_pads("R1", "0", at(9.2, 20), 0, "A", "SIG");
    mt_two_pads("R2", "0", at(50.8, 20), 0, "SIG", "B");
    mt_track("F.Cu", at(10, 20), at(50, 20), 350 * UM, "SIG");
    mt_plane("GND", "B.Cu", (CpBoardBox){at(1, 1), at(99, 79)}, &hole, 1U);
    mt_add("(footprint \"T:Q\" (layer \"B.Cu\") (uuid Q1) (at 30 20)\n"
           "(property \"Reference\" \"Q1\" (at 0 0) (layer \"B.SilkS\"))\n"
           "(pad \"1\" %s rect (at 0 0) (size %.3f %.3f) %s (net \"VOUT\") (uuid Q1_1)))\n",
           drilled ? "thru_hole" : "smd", size, size,
           drilled ? "(drill 1) (layers \"*.Cu\")" : "(layers \"B.Cu\")");
    CHECK(mt_open(), "a pad in a plane");
}

static void test_pads(void)
{
    static const double sizes[] = {1.5, 2.0, 2.9, 3.1, 6.0, 10.0};
    mt_board();
    for (size_t i = 0U; i < 2U * sizeof sizes / sizeof sizes[0]; ++i) {
        const bool drilled = (bool)(i % 2U == 0U);
        const double size = sizes[i / 2U];
        pad_board(size, drilled);
        const uint32_t item = mt_obligation(CP_OBL_RETURN_PLANE_CROSSINGS, "S:=SIG R:=GND", -1, 0);
        const uint32_t ohm = mt_obligation(CP_OBL_IMPEDANCE_SINGLE, "S:=SIG R:=GND", 0,
                                           1000 * (int64_t)CP_OBL_SCALE);
        const bool closed = (bool)(drilled && size < 3.0);
        const CpOblState crossing = mt_judge_only(item)->state;
        const CpOblState impedance = mt_judge_only(ohm)->state;
        if (crossing != (closed ? CP_OBL_PASS : CP_OBL_FAIL)
            || (impedance == CP_OBL_PASS && !closed)) {
            CHECK(false, "the hole of a pad");
            printf("     pad %.1f mm, drilled %d\n", size, (int)drilled);
            ma_print(item, "crossings");
            ma_print(ohm, "impedance");
        }
    }
}

/* ---- The plane of an oscillator, and a guard ring ------------------------------------------- */

/* The hole of the nearest plane beneath the crystal grows, and B.Cu has a complete plane. */
static void test_oscillator(void)
{
    mt_board();
    for (int i = 0; i < 12; ++i) {
        const double half = 0.5 + 0.75 * i;
        const CpBoardBox hole = {at(30 - half, 30 - half), at(30 + half, 30 + half)};
        const CpBoardBox full = {at(1, 1), at(99, 79)};
        mt_again();
        mt_two_pads("Y1", "25MHz", at(30, 30), 0, "XI", "XO");
        mt_plane("GND", "In1.Cu", full, &hole, 1U);
        mt_plane("GND", "B.Cu", full, NULL, 0U);
        CHECK(mt_open(), "a hole beneath a crystal");
        const uint32_t gaps = mt_obligation(CP_OBL_OSCILLATOR_GROUND_GAPS,
                                            "S:Y1 S:=XI S:=XO R:=GND", -1, 0);
        const uint32_t edge = mt_obligation(CP_OBL_OSCILLATOR_PLANE_EDGE_DISTANCE,
                                            "S:Y1 S:=XI S:=XO R:=GND", MM / 2, -1);
        CHECK(mt_judge_only(gaps)->state == CP_OBL_FAIL, "the hole is a gap");
        CHECK(mt_judge_only(edge)->state != CP_OBL_PASS, "the edge of the hole is near");
    }
}

/* No ring is one gap for the definition, but it is not better than a ring with one gap. */
static void test_ring(void)
{
    static const CpOblState with[3] = {CP_OBL_FAIL, CP_OBL_PASS, CP_OBL_PASS};
    static const CpOblState without[3] = {CP_OBL_FAIL, CP_OBL_NOT_CHECKED, CP_OBL_NOT_CHECKED};
    mt_board();
    for (int i = 0; i < 6; ++i) {
        const CpOblRuleId rule = CP_OBL_CRITICAL_GUARD_RING_GAPS;
        mt_again();
        mt_two_pads("R1", "0", at(20, 20), 0, "SENS", "");
        mt_two_pads("R2", "0", at(70, 60), 0, "GND", "");
        for (int side = 0; side < 4 && i < 3; ++side) {
            static const double x[5] = {15, 25, 25, 15, 15};
            static const double y[5] = {15, 15, 25, 25, 15};
            const double end = side == 3 ? 16.0 : y[side + 1];
            mt_track("F.Cu", at(x[side], y[side]), at(x[side + 1], end), 300 * UM, "GND");
        }
        CHECK(mt_open(), "a guard ring");
        const uint32_t item = mt_obligation(rule, "S:=SENS R:=GND", -1,
                                            i % 3 * (int64_t)CP_OBL_SCALE);
        if (mt_judge_only(item)->state != (i < 3 ? with[i % 3] : without[i % 3])) {
            CHECK(false, i < 3 ? "a ring with one gap" : "no ring");
            ma_print(item, "ring");
        }
    }
}

void test_measure_less(void)
{
    test_growing();
    test_without();
    test_slots();
    test_pads();
    test_oscillator();
    test_ring();
}
