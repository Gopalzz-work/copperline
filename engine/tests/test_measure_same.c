#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "measure_all.h"
#include "measure_changes.h"

/* The same copper gives the same answer.
 *
 * The first test divides each track, changes the order of the objects in the file, and compares all
 * rules. The next ones have a known answer: layer changes with short tracks and pads, equal areas of a
 * plane, the ends of the lines of the board edge, a shield of some tracks, and an arc beside short
 * tracks. */

enum {
    TEXT = 64
};

static CpBoardPoint at(double x, double y)
{
    const CpBoardPoint point = {(int32_t)lround(x * MM), (int32_t)lround(y * MM)};
    return point;
}

/* ---- All rules -------------------------------------------------------------------------- */

static CpOblMeasurement before[CP_OBL_RULE_COUNT];
static CpOblState states[CP_OBL_RULE_COUNT];

static const CpOblResult *result_of(CpOblRuleId rule)
{
    const MaExample *example = ma_example(rule);
    return mt_judge_only(ma_add(example, example->objects, MA_LIMIT_NORMAL));
}

static bool is_same(CpOblRuleId rule, const CpOblResult *result)
{
    /* A new point of a track is a whole number of nanometres, so a line has a very small bend. */
    const int64_t small = 1000;
    const CpOblMeasurement *old = &before[rule];
    const CpOblMeasurement *now = &result->measured;
    const int64_t error = old->error + now->error + small;
    return (bool)(states[rule] == result->state && old->has_value == now->has_value
                  && old->none_found == now->none_found && old->absent == now->absent
                  && old->incomplete == now->incomplete
                  && (old->skipped > 0U) == (now->skipped > 0U)
                  && llabs(old->low - now->low) <= error && llabs(old->high - now->high) <= error);
}

static void compare_all(const char *where)
{
    for (int id = 0; id < (int)CP_OBL_RULE_COUNT; ++id) {
        const CpOblRuleId rule = (CpOblRuleId)id;
        const CpOblResult *result = result_of(rule);
        if (!is_same(rule, result)) {
            CHECK(false, cp_obl_rule(rule)->name);
            printf("     before: %s, %.6f to %.6f, error %.6f, skipped %zu\n",
                   cp_obl_state_name(states[rule]), (double)before[rule].low / 1e6,
                   (double)before[rule].high / 1e6, (double)before[rule].error / 1e6,
                   before[rule].skipped);
            ma_print(ma_add(ma_example(rule), ma_example(rule)->objects, MA_LIMIT_NORMAL), where);
        }
    }
}

static void test_all_rules(void)
{
    static const double lengths[] = {0.1, 0.5, 1.0, 3.0};
    const MaBoard boards[2] = {{.layers = 4U, .features = MA_ARCS}, {.layers = 2U}};
    mt_board();
    for (size_t i = 0U; i < 2U; ++i) {
        ma_board(&boards[i]);
        CHECK(mt_open(), "the board of all rules");
        mt_measure_once();
        for (int id = 0; id < (int)CP_OBL_RULE_COUNT; ++id) {
            const CpOblResult *result = result_of((CpOblRuleId)id);
            before[id] = result->measured;
            states[id] = result->state;
        }
        for (size_t k = 0U; k < sizeof lengths / sizeof lengths[0]; ++k) {
            char where[TEXT];
            ma_board(&boards[i]);
            CHECK(mc_divide_tracks(lengths[k]) > 20U, "the tracks are divided");
            mt_shuffle((uint32_t)k * 7U + 3U);
            CHECK(mt_open(), "the board with divided tracks");
            (void)snprintf(where, sizeof where, "board %zu, tracks divided at %.1f mm", i, lengths[k]);
            compare_all(where);
        }
    }
}

/* ---- Layer changes ---------------------------------------------------------------------------- */

/* SIG goes from the top through a via at (50, 20) to the bottom. In1.Cu has an opening of 6 mm around
 * the via, and no ground via is on the board. So the layer change has no ground via, however the trace
 * is divided. */
typedef struct {
    double first; /* The length of the track at the via, or 0 for one track. */
    double pad;   /* The size of a pad around the via, or 0. The trace starts at its far side. */
    double open;  /* Half of the opening. */
    double through; /* The way through a second pad between the two tracks, or 0. */
} Hop;

static void hop_pad(const char *name, double x, double wide)
{
    mt_add("(footprint \"T:T\" (layer \"F.Cu\") (uuid %s) (at %.3f 20)\n"
           "(property \"Reference\" \"%s\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"1\" smd rect (at 0 0) (size %.3f %.3f) (layers \"F.Cu\") (net \"SIG\")"
           " (uuid %s_1)))\n", name, x, name, wide, wide, name);
}

static void hop_board(const Hop *hop)
{
    const CpBoardBox opening = {at(50 - hop->open, 20 - hop->open),
                                at(50 + hop->open, 20 + hop->open)};
    const CpBoardBox hole = {at(49.5, 19.5), at(50.5, 20.5)};
    const CpBoardBox most = {at(1, 1), at(99, 79)};
    const double start = 50.0 - hop->pad / 2.0;
    mt_again();
    mt_two_pads("R1", "0", at(9.2, 20), 0, "A", "SIG");
    mt_add("(footprint \"T:T\" (layer \"B.Cu\") (uuid TP2) (at 90 20)\n"
           "(property \"Reference\" \"TP2\" (at 0 0) (layer \"B.SilkS\"))\n"
           "(pad \"1\" smd rect (at 0 0) (size 1 1) (layers \"B.Cu\") (net \"SIG\") (uuid TP2_1)))\n");
    if (hop->pad > 0.0) {
        hop_pad("TP1", 50.0, hop->pad);
    }
    if (hop->through > 0.0) {
        hop_pad("TP3", start - hop->first - hop->through / 2.0, hop->through + 0.2);
    }
    mt_track("F.Cu", at(10, 20), at(start - hop->first - hop->through, 20), 200 * UM, "SIG");
    if (hop->first > 0.0) {
        mt_add("(segment (start %.6f 20) (end %.6f 20) (width 0.2) (layer \"F.Cu\") (net \"SIG\")"
               " (uuid first))\n", start - hop->first, start);
    }
    mt_via("V1", at(50, 20), "SIG");
    mt_track("B.Cu", at(50, 20), at(90, 20), 200 * UM, "SIG");
    mt_plane("GND", "In1.Cu", most, &opening, 1U);
    mt_plane("GND", "In2.Cu", most, &hole, 1U);
}

static void test_hops(void)
{
    static const Hop hops[] = {
        {0.0, 0.0, 3.0, 0.0}, {0.05, 0.0, 3.0, 0.0}, {0.1, 0.0, 3.0, 0.0}, {0.5, 0.0, 3.0, 0.0},
        {1.0, 0.0, 3.0, 0.0}, {3.0, 0.0, 3.0, 0.0}, {0.0, 1.0, 3.0, 0.0}, {0.2, 1.6, 3.0, 0.0},
        {0.5, 0.0, 3.0, 1.0}, {1.0, 0.0, 3.0, 1.5}, {0.5, 0.0, 6.0, 0.0}, {0.0, 0.0, 6.0, 0.0},
        {0.0, 1.0, 6.0, 0.0}, {0.5, 0.0, 6.0, 1.0}};
    mt_board();
    for (size_t i = 0U; i < sizeof hops / sizeof hops[0]; ++i) {
        hop_board(&hops[i]);
        CHECK(mt_open(), "a layer change in an opening");
        const uint32_t missing = mt_obligation(CP_OBL_RETURN_MISSING_GROUND_VIA, "S:=SIG R:=GND", -1,
                                               1 * (int64_t)CP_OBL_SCALE);
        const uint32_t strict = mt_obligation(CP_OBL_RETURN_MISSING_GROUND_VIA, "S:=SIG R:=GND", -1,
                                              0);
        const uint32_t distance = mt_obligation(CP_OBL_RETURN_GROUND_VIA_DISTANCE, "S:=SIG R:=GND",
                                                -1, 2 * MM);
        /* With an opening of 12 mm, the reference is farther away than 4 mm, so it is not known. */
        const CpOblState wanted = hops[i].open < 4.0 ? CP_OBL_FAIL : CP_OBL_NOT_CHECKED;
        const bool good = (bool)(mt_judge_only(strict)->state == wanted
                                 && mt_judge_only(distance)->state == wanted
                                 && (hops[i].open < 4.0 || mt_judge_only(missing)->state == wanted));
        if (!good) {
            CHECK(false, "a layer change in an opening");
            printf("     hop %zu\n", i);
            ma_print(strict, "missing");
            ma_print(distance, "distance");
        }
    }
}

/* More tracks start at the via than the check can follow, so it has no answer. */
static void test_many_branches(void)
{
    const Hop hop = {0.0, 0.0, 3.0, 0.0};
    mt_board();
    hop_board(&hop);
    for (int i = 0; i < 70; ++i) {
        const double turn = 6.283185307179586 * i / 70.0;
        mt_track("F.Cu", at(50, 20), at(50.0 + 5.0 * cos(turn), 20.0 + 5.0 * sin(turn)), 100 * UM,
                 "SIG");
    }
    CHECK(mt_open(), "a star of tracks");
    const uint32_t item = mt_obligation(CP_OBL_RETURN_MISSING_GROUND_VIA, "S:=SIG R:=GND", -1,
                                        9 * (int64_t)CP_OBL_SCALE);
    if (mt_judge(item)->state != CP_OBL_NOT_CHECKED
        || !mt_note_has(item, "The traces have too many branches beside their layer changes.")) {
        CHECK(false, "too many branches");
        ma_print(item, "star");
    }
}

/* ---- Equal areas ------------------------------------------------------------------------------ */

/* Two areas of the ground plane are equally large. C1 has its ground via in one of them. The areas are
 * beside each other or one above the other, with other places and sizes, and C1 is in each of them. */
static void test_equal_areas(void)
{
    static const double places[][4] = {{5, 5, 44, 70}, {51, 5, 44, 70}, {5, 5, 90, 33},
                                       {5, 41, 90, 33}, {5, 30, 36, 36}, {60, 7, 36, 36},
                                       {10, 10, 26, 40}, {40, 25, 40, 26}};
    mt_board();
    for (int i = 0; i < 32; ++i) {
        const double *first = places[i / 4 % 4 * 2];
        const double *second = places[i / 4 % 4 * 2 + 1];
        const CpBoardBox boxes[2] = {{at(first[0], first[1]),
                                      at(first[0] + first[2], first[1] + first[3])},
                                     {at(second[0], second[1]),
                                      at(second[0] + second[2], second[1] + second[3])}};
        const double *own = i % 4 < 2 ? first : second;
        const double x = own[0] + own[2] * (i < 16 ? 0.5 : 0.2);
        const double y = own[1] + own[3] * (i < 16 ? 0.5 : 0.8);
        mt_again();
        mt_plane("GND", "In1.Cu", boxes[i % 2], NULL, 0U);
        mt_plane("GND", "In1.Cu", boxes[1 - i % 2], NULL, 0U);
        mt_two_pads("C1", "100n", at(x - 2, y), 0, "VDD", "GND");
        mt_via("V1", at(x, y), "GND");
        mt_track("F.Cu", at(x - 1.2, y), at(x, y), 200 * UM, "GND");
        CHECK(mt_open(), "two equal areas");
        const uint32_t items[2] = {
            mt_obligation(CP_OBL_DECOUPLING_OWN_GROUND_VIA, "S:C1 R:=GND", -1, 2 * MM),
            mt_obligation(CP_OBL_PROTECTION_GROUND_VIA_DISTANCE, "S:C1.2 R:=GND", -1, 2 * MM)};
        for (int k = 0; k < 2; ++k) {
            if (mt_judge_only(items[k])->state != CP_OBL_PASS
                || llabs(mt_judge_only(items[k])->measured.low - 500 * UM) > 2 * UM) {
                CHECK(false, "the via is on a ground plane");
                printf("     areas %d\n", i);
                ma_print(items[k], k == 0 ? "own via" : "distance");
            }
        }
    }
}

/* ---- The board edge ----------------------------------------------------------------------------- */

static unsigned edge_lines = 0U; /* Of the current board. */

static void edge_line(double x1, double y1, double x2, double y2)
{
    edge_lines++;
    mt_add("(gr_line (start %.6f %.6f) (end %.6f %.6f) (stroke (width 0.05) (type solid))"
           " (layer \"Edge.Cuts\") (uuid e%u))\n", x1, y1, x2, y2, edge_lines);
}

/* The right side of the board has two lines that meet at y = joint, and the second one starts more
 * millimetres later or earlier. A cutout has the same on its right side. */
static void edge_board(double joint, double more)
{
    mt_again_without_edge();
    edge_lines = 0U;
    edge_line(0, 0, 100, 0);
    edge_line(100, 0, 100, joint);
    edge_line(100, joint + more, 100, 80);
    edge_line(100, 80, 0, 80);
    edge_line(0, 80, 0, 0);
    edge_line(40, 30, 70, 30);
    edge_line(70, 30, 70, joint + 20);
    edge_line(70, joint + 20 + more, 70, 60);
    edge_line(70, 60, 40, 60);
    edge_line(40, 60, 40, 30);
    mt_track("F.Cu", at(30, 20), at(60, 20), 200 * UM, "CLK");
    mt_track("F.Cu", at(50, 40), at(60, 40), 200 * UM, "OUT");
}

/* CLK at y = 20 is 10 mm above the cutout, less half of its width. OUT is in the cutout. A line to the
 * right of the traces goes exactly through the joints. */
static void test_edges(void)
{
    static const double gaps[] = {0.0, -0.01, -0.005, -0.000001, 0.000001, 0.005, 0.01};
    static const double joints[] = {20.0, 20.000001, 20.002, 19.995};
    mt_board();
    for (size_t i = 0U; i < sizeof gaps / sizeof gaps[0] * 4U; ++i) {
        const double gap = gaps[i / 4U];
        edge_board(joints[i % 4U], gap);
        CHECK(mt_open(), "an edge of some lines");
        const uint32_t outside = mt_obligation(CP_OBL_CRITICAL_CLOCK_EDGE_DISTANCE, "S:=CLK",
                                               5 * MM, -1);
        const uint32_t inside = mt_obligation(CP_OBL_CRITICAL_CLOCK_EDGE_DISTANCE, "S:=OUT",
                                              5 * MM, -1);
        const CpOblMeasurement *value = &mt_judge_only(outside)->measured;
        if (value->incomplete || !value->has_value || llabs(value->low - 9900 * UM) > 2
            || mt_judge_only(inside)->state != CP_OBL_FAIL
            || mt_judge_only(inside)->measured.low != 0) {
            CHECK(false, "the ends of the lines have no effect");
            printf("     joint %.6f, gap %.6f\n", joints[i % 4U], gap);
            ma_print(outside, "on the board");
            ma_print(inside, "in the cutout");
        }
        /* The lines of the edge get other numbers in the file, and the places stay the same. */
        const CpOblMeasurement first = mt_judge_only(outside)->measured;
        edge_board(joints[i % 4U], gap);
        mt_add("(gr_line (start 5 5) (end 6 6) (stroke (width 0.1) (type solid)) (layer"
               " \"F.SilkS\") (uuid mark))\n");
        CHECK(mt_open(), "one more line on another layer");
        const CpOblMeasurement after = mt_judge(outside)->measured;
        CHECK(after.low == first.low && after.place_count == first.place_count
              && mt_judge(inside)->state == CP_OBL_FAIL, "an edit beside the edge");
    }
}

/* ---- A shield between two sides ------------------------------------------------------------- */

/* The sides have 7 mm between their copper. A track of SHIELD goes from 0.2 mm beside one side to 0.2 mm
 * beside the other one. Its copper is one track, three tracks, or two tracks on two layers with a via. */
static void test_shield(void)
{
    mt_board();
    for (int i = 0; i < 4; ++i) {
        mt_again();
        mt_add("(footprint \"T:O\" (layer \"F.Cu\") (uuid U3) (at 50 50)\n"
               "(property \"Reference\" \"U3\" (at 0 0) (layer \"F.SilkS\"))\n"
               "(pad \"1\" smd rect (at -5 0) (size 3 3) (layers \"F.Cu\") (net \"GND\") (uuid U3_1))\n"
               "(pad \"2\" smd rect (at 5 0) (size 3 3) (layers \"F.Cu\") (net \"GND_ISO\")"
               " (uuid U3_2)))\n");
        /* The left copper ends at x = 46.5, and the right one starts at x = 53.5. */
        if (i == 0) {
            mt_track("F.Cu", at(46.8, 50), at(53.2, 50), 200 * UM, "SHIELD");
        } else if (i == 1) {
            /* Each track alone is nearer to one side only: it is 8.4 mm from the other one. */
            mt_track("F.Cu", at(45, 48.2), at(45, 40), 200 * UM, "SHIELD");
            mt_track("F.Cu", at(45, 40), at(55, 40), 200 * UM, "SHIELD");
            mt_track("F.Cu", at(55, 40), at(55, 48.2), 200 * UM, "SHIELD");
        } else if (i == 2) {
            mt_track("F.Cu", at(46.8, 50), at(49, 50), 200 * UM, "SHIELD");
            mt_via("V1", at(49, 50), "SHIELD");
            mt_track("B.Cu", at(49, 50), at(51, 50), 200 * UM, "SHIELD");
            mt_via("V2", at(51, 50), "SHIELD");
            mt_track("F.Cu", at(51, 50), at(53.2, 50), 200 * UM, "SHIELD");
        } else {
            /* The two pieces do not connect, so none of them is between the two sides. */
            mt_track("F.Cu", at(45, 48.2), at(45, 40), 200 * UM, "SHIELD");
            mt_track("F.Cu", at(55, 40), at(55, 48.2), 200 * UM, "SHIELD");
        }
        CHECK(mt_open(), "a shield between two sides");
        const uint32_t item = mt_obligation(CP_OBL_ISOLATION_BRIDGES, "S:U3 R:=GND R:=GND_ISO", -1, 0);
        const CpOblResult *result = mt_judge_only(item);
        const int64_t wanted = i < 3 ? 1 : 0;
        if (result->state != (i < 3 ? CP_OBL_FAIL : CP_OBL_PASS)
            || result->measured.low != wanted * (int64_t)CP_OBL_SCALE) {
            CHECK(false, "the pieces of a shield");
            printf("     shield %d\n", i);
            ma_print(item, "bridges");
        }
    }
}

/* ---- An arc beside short tracks --------------------------------------------------------------- */

/* The two traces of a pair have a quarter of a circle around (50, 40). DP has an arc with a radius of
 * 5.2 mm, and DN one with 4.95 mm, or 18 tracks. The copper is 0.2 mm wide, so the gap in the bend is
 * 0.05 mm. The straight parts have 0.2 mm. */
static void test_arc(void)
{
    const double half = sqrt(0.5);
    mt_board();
    for (int i = 0; i < 2; ++i) {
        const int count = 18;
        mt_again();
        mt_track("F.Cu", at(20, 34.65), at(50, 34.65), 200 * UM, "DP");
        mt_track("F.Cu", at(20, 35.05), at(50, 35.05), 200 * UM, "DN");
        mt_add("(arc (start 50 34.8) (mid %.6f %.6f) (end 55.2 40) (width 0.2) (layer \"F.Cu\")"
               " (net \"DP\") (uuid arc1))\n", 50.0 + 5.2 * half, 40.0 - 5.2 * half);
        if (i == 0) {
            mt_add("(arc (start 50 35.05) (mid %.6f %.6f) (end 54.95 40) (width 0.2) (layer \"F.Cu\")"
                   " (net \"DN\") (uuid arc2))\n", 50.0 + 4.95 * half, 40.0 - 4.95 * half);
        }
        for (int k = 0; i == 1 && k < count; ++k) {
            const double one = acos(0.0) * k / count;
            const double two = acos(0.0) * (k + 1) / count;
            mt_track("F.Cu", at(50.0 + 4.95 * sin(one), 40.0 - 4.95 * cos(one)),
                     at(50.0 + 4.95 * sin(two), 40.0 - 4.95 * cos(two)), 200 * UM, "DN");
        }
        CHECK(mt_open(), "a pair with a bend");
        const uint32_t item = mt_obligation(CP_OBL_PAIR_GAP, "S:=DP S:=DN", 180 * UM, 220 * UM);
        const CpOblResult *result = mt_judge_only(item);
        /* The parts have no pads, so the pair is not complete. But its gap is a certain failure. */
        if (i == 0 ? result->state != CP_OBL_FAIL
                   : result->state == CP_OBL_PASS || result->measured.skipped == 0U) {
            CHECK(false, "an arc beside short tracks");
            ma_print(item, i == 0 ? "two arcs" : "an arc and short tracks");
        }
    }
}

/* ---- Very short tracks ---------------------------------------------------------------------------- */

/* A part of 1.8 mm of the trace has 120 tracks, and copper is beside a part of it. So more than 96
 * sections with equal values are near each other. The order of the tracks has no effect, and the value is
 * that of one track. */
static void test_short_tracks(void)
{
    CpOblMeasurement values[4];
    mt_board();
    for (int i = 0; i < 4; ++i) {
        mt_again();
        mt_two_pads("R1", "0", at(9.2, 20), 0, "A", "SIG");
        mt_two_pads("R2", "0", at(50.8, 20), 0, "SIG", "B");
        mt_track("F.Cu", at(10, 20), at(30, 20), 350 * UM, "SIG");
        for (int k = 0; i > 0 && k < 120; ++k) {
            mt_track("F.Cu", at(30.0 + 0.015 * k, 20), at(30.0 + 0.015 * (k + 1), 20), 350 * UM, "SIG");
        }
        mt_track("F.Cu", at(i > 0 ? 31.8 : 30.0, 20), at(50, 20), 350 * UM, "SIG");
        mt_add("(gr_poly (pts (xy 30.4 20.375) (xy 31.2 20.375) (xy 31.2 21) (xy 30.4 21))"
               " (stroke (width 0) (type solid)) (fill yes) (layer \"F.Cu\") (net \"OTHER\")"
               " (uuid short))\n");
        mt_plane("GND", "In1.Cu", (CpBoardBox){at(1, 1), at(99, 79)}, NULL, 0U);
        if (i > 1) {
            mt_shuffle((uint32_t)i);
        }
        CHECK(mt_open(), "a trace with very short tracks");
        const uint32_t item = mt_obligation(CP_OBL_IMPEDANCE_SINGLE, "S:=SIG R:=GND", 0,
                                            1000 * (int64_t)CP_OBL_SCALE);
        values[i] = mt_judge_only(item)->measured;
        CHECK(values[i].has_value && values[i].low == values[i > 0 ? 1 : 0].low
              && values[i].high == values[i > 0 ? 1 : 0].high
              && values[i].error == values[i > 0 ? 1 : 0].error, "the order of the short tracks");
    }
    /* The copper is beside the trace for 0.8 mm, so it has no effect on one track. The window of a
     * very short track is not always complete, and then the copper counts. */
    CHECK(values[1].low - values[1].error <= values[0].low
          && values[1].high + values[1].error >= values[0].high, "the value of one track");
}

void test_measure_same(void)
{
    test_short_tracks();
    test_all_rules();
    test_hops();
    test_many_branches();
    test_equal_areas();
    test_edges();
    test_shield();
    test_arc();
}
