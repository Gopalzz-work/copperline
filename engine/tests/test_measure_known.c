#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "measure_all.h"

/* Boards with a known answer, for cases that need several objects together: ground areas beside an
 * oscillator, a net that goes on in a zone, a row of pins beneath a trace, a short side of the board
 * edge, a fuse in a supply, a drawing around a test point, and many pieces of copper. */

static CpBoardPoint at(double x, double y)
{
    const CpBoardPoint point = {(int32_t)lround(x * MM), (int32_t)lround(y * MM)};
    return point;
}

static void expect(uint32_t item, CpOblState state, const char *label)
{
    if (mt_judge(item)->state != state) {
        CHECK(false, label);
        ma_print(item, label);
    }
}

/* ---- Ground areas beside an oscillator ------------------------------------------------------- */

/* The layer below the oscillator has a supply plane, and ground areas at the left, at the right or on
 * both sides. The next layer has the ground plane. With such an area, the definition does not say which of
 * the two layers has the plane of the oscillator. */
static void test_ground_areas(void)
{
    const CpBoardBox full = {at(1, 1), at(99, 79)};
    mt_board();
    for (unsigned areas = 0U; areas < 4U; ++areas) {
        mt_again();
        mt_two_pads("Y1", "16MHz", at(30, 30), 0, "XI", "XO");
        mt_plane("VDD", "In1.Cu", (CpBoardBox){at(16, 1), at(84, 79)}, NULL, 0U);
        if ((areas & 1U) != 0U) {
            mt_plane("GND", "In1.Cu", (CpBoardBox){at(1, 1), at(15, 79)}, NULL, 0U);
        }
        if ((areas & 2U) != 0U) {
            mt_plane("GND", "In1.Cu", (CpBoardBox){at(85, 1), at(99, 79)}, NULL, 0U);
        }
        mt_plane("GND", "In2.Cu", full, NULL, 0U);
        CHECK(mt_open(), "ground areas beside an oscillator");
        expect(mt_obligation(CP_OBL_OSCILLATOR_GROUND_GAPS, "S:Y1 R:=GND", -1, 0),
               areas == 0U ? CP_OBL_PASS : CP_OBL_NOT_CHECKED, "the ground plane is on the next layer");
    }
}

/* ---- The way to the reference ------------------------------------------------------------------ */

/* SIG goes from the top through a via at (50, 20) to the bottom. The plane beneath it has an opening of
 * 6 mm around the via, and no ground via is on the board. */
static void layer_change(const char *more, const CpBoardBox *island)
{
    const CpBoardBox full = {at(1, 1), at(99, 79)};
    const CpBoardBox small = {at(49.5, 19.5), at(50.5, 20.5)};
    const CpBoardBox large = {at(47, 17), at(53, 23)};
    mt_again();
    mt_two_pads("R1", "0", at(9.2, 20), 0, "A", "SIG");
    mt_track("F.Cu", at(10, 20), at(50, 20), 200 * UM, "SIG");
    mt_via("V1", at(50, 20), "SIG");
    mt_add("(footprint \"T:T\" (layer \"B.Cu\") (uuid TP2) (at 90 20)\n"
           "(property \"Reference\" \"TP2\" (at 0 0) (layer \"B.SilkS\"))\n"
           "(pad \"1\" smd rect (at 0 0) (size 1 1) (layers \"B.Cu\") (net \"SIG\") (uuid TP2_1)))\n");
    mt_add("%s", more);
    mt_plane("GND", "In1.Cu", full, &small, 1U);
    mt_plane("GND", "In2.Cu", full, &large, 1U);
    if (island != NULL) {
        mt_plane("GND", "In2.Cu", *island, NULL, 0U);
    }
}

#define SEGMENT(from, to) "(segment (start " from " 20) (end " to " 20) (width 0.2)" \
    " (layer \"B.Cu\") (net \"SIG\") (uuid s" from "))\n"

static uint32_t missing_via(void)
{
    return mt_obligation(CP_OBL_RETURN_MISSING_GROUND_VIA, "S:=SIG R:=GND", -1, 0);
}

/* The net goes on in copper that has no middle line. So its next reference is not known. */
static void test_other_copper(void)
{
    static const char *const others[] = {
        SEGMENT("50", "90"),
        /* The box of this drawing is on the trace, but not its copper. */
        SEGMENT("50", "90")
        "(gr_poly (pts (xy 40 10) (xy 91.3 10) (xy 91.3 30) (xy 90.3 30) (xy 90.3 11) (xy 40 11))"
        " (stroke (width 0) (type solid)) (fill solid) (layer \"B.Cu\") (net \"SIG\") (uuid drawn))\n",
        /* The trace starts more than 4 mm from the via, in a large pad with the via. */
        "(footprint \"T:L\" (layer \"B.Cu\") (uuid L1) (at 55 20)\n"
        "(property \"Reference\" \"L1\" (at 0 0) (layer \"B.SilkS\"))\n"
        "(pad \"1\" smd rect (at 0 0) (size 12 2) (layers \"B.Cu\") (net \"SIG\") (uuid L1_1)))\n"
        SEGMENT("60", "90"),
        "(gr_line (start 50 20) (end 90 20) (stroke (width 0.3) (type solid)) (layer \"B.Cu\")"
        " (net \"SIG\") (uuid drawn))\n",
        "(gr_poly (pts (xy 49 19) (xy 91 19) (xy 91 21) (xy 49 21)) (stroke (width 0) (type solid))"
        " (fill solid) (layer \"B.Cu\") (net \"SIG\") (uuid drawn))\n",
        SEGMENT("50", "51")
        "(gr_line (start 51 20) (end 90 20) (stroke (width 0.3) (type solid)) (layer \"B.Cu\")"
        " (net \"SIG\") (uuid drawn))\n", "", SEGMENT("50", "51")};
    const size_t count = sizeof others / sizeof others[0];
    mt_board();
    for (size_t i = 0U; i < count; ++i) {
        layer_change(others[i], NULL);
        if (i + 2U >= count) {
            mt_plane("SIG", "B.Cu", (CpBoardBox){at(i + 2U == count ? 49 : 50.8, 18), at(91, 22)},
                     NULL, 0U);
        }
        CHECK(mt_open(), "a net that goes on in other copper");
        expect(missing_via(), i < 3U ? CP_OBL_FAIL : CP_OBL_NOT_CHECKED,
               i < 3U ? "a track" : "a zone or a drawing");
    }
}

/* An island of the ground is the first plane behind the via, at each place in the opening. It has no
 * ground via, so the layer change never passes. */
static void test_island(void)
{
    /* A straight trace, or an arc and a trace behind it. */
    static const char *const ways[2] = {SEGMENT("50", "90"),
        "(arc (start 50 20) (mid 57.071068 22.928932) (end 60 30) (width 0.2) (layer \"B.Cu\")"
        " (net \"SIG\") (uuid bent))\n"
        "(segment (start 60 30) (end 90 20) (width 0.2) (layer \"B.Cu\") (net \"SIG\") (uuid s60))\n"};
    mt_board();
    for (int i = 0; i < 48; ++i) {
        const double left = 50.35 + 0.07 * (i / 2);
        const CpBoardBox island = {at(left, 19), at(left + 0.8, 21)};
        layer_change(ways[i % 2], &island);
        CHECK(mt_open(), "an island in an opening");
        expect(missing_via(), CP_OBL_FAIL, "the island is the reference");
    }
}

/* ---- A row of pins --------------------------------------------------------------------------------- */

/* A trace goes above the clearance holes of some pins. Each hole is smaller than 4 mm, so it is no gap for
 * the return current. But together they are longer than 1 mm, so the impedance is not known there. */
static void test_pin_row(void)
{
    mt_board();
    for (size_t pins = 0U; pins <= 8U; pins += 2U) {
        CpBoardBox holes[8];
        mt_again();
        mt_two_pads("R1", "0", at(9.2, 20), 0, "A", "SIG");
        mt_two_pads("R2", "0", at(90.8, 20), 0, "SIG", "B");
        mt_track("F.Cu", at(10, 20), at(90, 20), 350 * UM, "SIG");
        for (size_t i = 0U; i < pins; ++i) {
            const double x = 20.0 + 5.08 * (double)i;
            holes[i].min = at(x - 1.4, 20.4 - 1.4);
            holes[i].max = at(x + 1.4, 20.4 + 1.4);
            mt_add("(footprint \"T:J\" (layer \"B.Cu\") (uuid J%zu) (at %.3f 20.4)\n"
                   "(property \"Reference\" \"J%zu\" (at 0 0) (layer \"B.SilkS\"))\n"
                   "(pad \"1\" thru_hole rect (at 0 0) (size 1.8 1.8) (drill 1.2)"
                   " (layers \"In1.Cu\" \"In2.Cu\" \"B.Cu\") (net \"P%zu\") (uuid J%zu_1)))\n", i, x, i, i, i);
        }
        mt_plane("GND", "In1.Cu", (CpBoardBox){at(1, 1), at(99, 79)}, holes, pins);
        CHECK(mt_open(), "a trace above a row of pins");
        expect(mt_obligation(CP_OBL_RETURN_PLANE_CROSSINGS, "S:=SIG R:=GND", -1, 0), CP_OBL_PASS,
               "each hole is small");
        const uint32_t ohm = mt_obligation(CP_OBL_IMPEDANCE_SINGLE, "S:=SIG R:=GND",
                                           20 * (int64_t)CP_OBL_SCALE, 200 * (int64_t)CP_OBL_SCALE);
        expect(ohm, pins == 0U ? CP_OBL_PASS : CP_OBL_NOT_CHECKED, "all holes together");
    }
}

/* ---- The board edge --------------------------------------------------------------------------------- */

/* The edge has a side of 5 um. Each line is the first one in the file for one time. */
static void test_short_side(void)
{
    static const double corners[][2] = {{0, 0}, {100, 0}, {100, 80}, {0.005, 80}, {0, 80}};
    const size_t count = sizeof corners / sizeof corners[0];
    mt_board();
    for (size_t first = 0U; first < 2U * count; ++first) {
        mt_again_without_edge();
        for (size_t i = 0U; i < count; ++i) {
            const size_t line = first < count ? (first + i) % count : (first + count - i) % count;
            const double *from = corners[line];
            const double *to = corners[(line + 1U) % count];
            mt_add("(gr_line (start %.6f %.6f) (end %.6f %.6f) (stroke (width 0.05) (type solid))"
                   " (layer \"Edge.Cuts\") (uuid e%zu))\n", from[0], from[1], to[0], to[1], i);
        }
        mt_two_pads("R1", "0", at(29.2, 20), 0, "A", "CLK");
        mt_two_pads("R2", "0", at(60.8, 20), 0, "CLK", "B");
        mt_track("F.Cu", at(30, 20), at(60, 20), 200 * UM, "CLK");
        CHECK(mt_open(), "an edge with a very short side");
        const uint32_t item = mt_obligation(CP_OBL_CRITICAL_CLOCK_EDGE_DISTANCE, "S:=CLK", 5 * MM,
                                            -1);
        expect(item, CP_OBL_PASS, "each line can be the first one");
        CHECK(llabs(mt_judge(item)->measured.low - 19900 * UM) < 10, "the distance to the edge");
    }
}

/* ---- A supply with a fuse ----------------------------------------------------------------------------- */

/* VIN_RAW is 0.7 mm wide, and VIN behind the fuse 0.15 mm. The ground is on both named parts, but it is not
 * the path of the current. */
static void test_fuse(void)
{
    static const CpOblRuleId rules[2] = {CP_OBL_CURRENT_COPPER_WIDTH, CP_OBL_CURRENT_DENSITY};
    mt_board();
    mt_two_pads("J1", "In", at(10, 20), 0, "GND", "VIN_RAW");
    mt_two_pads("F1", "2A", at(30, 20), 0, "VIN_RAW", "VIN");
    mt_two_pads("U1", "Load", at(50, 20), 0, "VIN", "GND");
    mt_track("F.Cu", at(10.8, 20), at(29.2, 20), 700 * UM, "VIN_RAW");
    mt_track("F.Cu", at(30.8, 20), at(49.2, 20), 150 * UM, "VIN");
    mt_track("F.Cu", at(9.2, 20), at(9.2, 30), 700 * UM, "GND");
    mt_track("F.Cu", at(9.2, 30), at(50.8, 30), 700 * UM, "GND");
    mt_track("F.Cu", at(50.8, 30), at(50.8, 20), 700 * UM, "GND");
    CHECK(mt_open(), "a supply with a fuse");
    for (size_t i = 0U; i < 2U; ++i) {
        const int64_t least = i == 0U ? MM / 2 : -1;
        const int64_t most = i == 0U ? -1 : 900 * (int64_t)CP_OBL_SCALE;
        const uint32_t raw = mt_obligation(rules[i], "S:=VIN_RAW V:J1 V:U1", least, most);
        ma_inputs(raw, rules[i]);
        expect(raw, CP_OBL_NOT_CHECKED, "the path to U1 also has VIN");
        const uint32_t fuse = mt_obligation(rules[i], "S:=VIN_RAW V:J1 V:F1", least, most);
        ma_inputs(fuse, rules[i]);
        expect(fuse, CP_OBL_PASS, "the path to the fuse");
    }
}

/* ---- A drawing around a test point ------------------------------------------------------------------------ */

static void test_frame(void)
{
    static const char *const layers[] = {"F.SilkS", "F.CrtYd", "F.Fab"};
    mt_board();
    for (size_t i = 0U; i < sizeof layers / sizeof layers[0]; ++i) {
        mt_again();
        mt_add("(footprint \"T:TP\" (layer \"F.Cu\") (uuid TP1) (at 30 30)\n"
               "(property \"Reference\" \"TP1\" (at 0 0) (layer \"F.SilkS\"))\n"
               "(attr exclude_from_pos_files exclude_from_bom)\n"
               "(pad \"1\" smd circle (at 0 0) (size 1.5 1.5) (layers \"F.Cu\" \"F.Mask\")"
               " (net \"NODE\") (uuid TP1_1)))\n"
               "(footprint \"T:Frame\" (layer \"F.Cu\") (uuid FR1) (at 30 30)\n"
               "(property \"Reference\" \"FR1\" (at 0 0) (layer \"F.SilkS\"))\n"
               "(fp_rect (start -3 -3) (end 3 3) (stroke (width 0.1) (type solid)) (fill no)"
               " (layer \"%s\") (uuid frame)))\n", layers[i]);
        CHECK(mt_open(), "a drawing around a test point");
        expect(mt_obligation(CP_OBL_MECHANICS_TEST_ACCESS, "S:=NODE", -1, 0),
               i == 0U ? CP_OBL_PASS : CP_OBL_FAIL,
               i == 0U ? "silk screen has no body" : "a body above the test point");
    }
}

/* ---- Many pieces of copper ----------------------------------------------------------------------------------- */

static void isolated_part(void)
{
    mt_add("(footprint \"T:O\" (layer \"F.Cu\") (uuid U3) (at 50 50)\n"
           "(property \"Reference\" \"U3\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"1\" smd rect (at -5 0) (size 3 3) (layers \"F.Cu\") (net \"GND\") (uuid U3_1))\n"
           "(pad \"2\" smd rect (at 5 0) (size 3 3) (layers \"F.Cu\") (net \"GND_ISO\")"
           " (uuid U3_2)))\n");
}

/* Two areas of the housing at the edges of the board do not connect, with any number of vias. Only a
 * bridge between them, or too many vias for the check, changes the result. */
static void test_many_vias(void)
{
    static const char *const layers[] = {"F.Cu", "In1.Cu", "In2.Cu", "B.Cu"};
    static const int counts[] = {20, 80, 400, 1200};
    mt_board();
    for (size_t i = 0U; i < 2U * sizeof counts / sizeof counts[0]; ++i) {
        const int count = counts[i / 2U];
        const bool bridge = (bool)(i % 2U == 1U);
        mt_again();
        isolated_part();
        for (int side = 0; side < 2; ++side) {
            const double left = side == 0 ? 2.0 : 92.0;
            for (size_t k = 0U; k < 4U; ++k) {
                mt_plane("CHASSIS", layers[k], (CpBoardBox){at(left, 5), at(left + 6, 75)}, NULL, 0U);
            }
            for (int k = 0; k < count; ++k) {
                char name[32];
                (void)snprintf(name, sizeof name, "C%d_%d", side, k);
                mt_via(name, at(left + 0.5 + k % 6, 6.0 + 68.0 * (double)(k / 6) / (double)(count / 6 + 1)),
                       "CHASSIS");
            }
        }
        if (bridge) {
            mt_track("B.Cu", at(5, 50), at(95, 50), 500 * UM, "CHASSIS");
        }
        CHECK(mt_open(), "two areas of the housing");
        const uint32_t item = mt_obligation(CP_OBL_ISOLATION_BRIDGES, "S:U3 R:=GND R:=GND_ISO", -1, 0);
        const CpOblResult *result = mt_judge_only(item);
        const CpOblState wanted = bridge ? CP_OBL_FAIL : CP_OBL_PASS;
        const bool full = (bool)(count > 1000 && result->state == CP_OBL_NOT_CHECKED
                                 && !result->measured.has_value);
        if (result->state != wanted && !full) {
            CHECK(false, bridge ? "one bridge" : "no bridge");
            printf("     %d vias in each area\n", count);
            ma_print(item, "bridges");
        }
    }
}

/* SH_A and SH_B each have 0.2 mm to one side. A net tie makes one piece of them. A resistor does not, but
 * its two pads are between the sides. */
static void test_tie(void)
{
    mt_board();
    for (int i = 0; i < 2; ++i) {
        mt_again();
        isolated_part();
        mt_track("F.Cu", at(46.8, 50), at(49.2, 50), 200 * UM, "SH_A");
        mt_track("F.Cu", at(50.8, 50), at(53.2, 50), 200 * UM, "SH_B");
        if (i == 0) {
            mt_add("(footprint \"T:Tie\" (layer \"F.Cu\") (uuid NT1) (at 50 50)\n"
                   "(property \"Reference\" \"NT1\" (at 0 0) (layer \"F.SilkS\"))\n"
                   "(net_tie_pad_groups \"1, 2\")\n"
                   "(pad \"1\" smd rect (at -0.5 0) (size 1.1 0.8) (layers \"F.Cu\") (net \"SH_A\")"
                   " (uuid NT1_1))\n"
                   "(pad \"2\" smd rect (at 0.5 0) (size 1.1 0.8) (layers \"F.Cu\") (net \"SH_B\")"
                   " (uuid NT1_2)))\n");
        } else {
            mt_two_pads("R1", "0", at(50, 50), 0, "SH_A", "SH_B");
        }
        CHECK(mt_open(), "two pieces of a shield");
        const uint32_t item = mt_obligation(CP_OBL_ISOLATION_BRIDGES, "S:U3 R:=GND R:=GND_ISO", -1, 0);
        expect(item, CP_OBL_FAIL, i == 0 ? "a net tie" : "a resistor");
        CHECK(mt_judge(item)->measured.low == (i + 1) * (int64_t)CP_OBL_SCALE, "one piece or two");
    }
}

/* The area of a choke has a plane and some vias. A number that is too large has no value. */
static void test_filter(void)
{
    static const int counts[] = {0, 10, 900, 2600};
    mt_board();
    for (size_t i = 0U; i < sizeof counts / sizeof counts[0]; ++i) {
        mt_again();
        mt_add("(footprint \"T:L\" (layer \"F.Cu\") (uuid L1) (at 50 40)\n"
               "(property \"Reference\" \"L1\" (at 0 0) (layer \"F.SilkS\"))\n"
               "(fp_rect (start -10 -10) (end 10 10) (stroke (width 0.05) (type solid)) (fill no)"
               " (layer \"F.CrtYd\") (uuid yard))\n"
               "(pad \"1\" smd rect (at -9 0) (size 1 1) (layers \"F.Cu\") (net \"IN\") (uuid L1_1))\n"
               "(pad \"2\" smd rect (at 9 0) (size 1 1) (layers \"F.Cu\") (net \"OUT\") (uuid L1_2)))\n");
        for (int k = 0; k < counts[i]; ++k) {
            char name[32];
            (void)snprintf(name, sizeof name, "C%d", k);
            mt_via(name, at(43.0 + 0.25 * (k % 56), 32.0 + 0.3 * (double)(k / 56)), "CHASSIS");
        }
        CHECK(mt_open(), "a choke with vias beneath it");
        const uint32_t item = mt_obligation(CP_OBL_PROTECTION_FILTER_COUPLING, "S:L1.1 V:L1.2", -1, 0);
        const CpOblResult *result = mt_judge_only(item);
        const bool full = (bool)(counts[i] > 2000 && result->state == CP_OBL_NOT_CHECKED
                                 && !result->measured.has_value);
        if (result->state != (counts[i] == 0 ? CP_OBL_PASS : CP_OBL_FAIL) && !full) {
            CHECK(false, "the copper in the area of the choke");
            ma_print(item, "filter");
        }
    }
}

void test_measure_known(void)
{
    test_ground_areas();
    test_other_copper();
    test_island();
    test_pin_row();
    test_short_side();
    test_fuse();
    test_frame();
    test_many_vias();
    test_tie();
    test_filter();
}
