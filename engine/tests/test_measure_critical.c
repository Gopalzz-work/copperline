#include "measure_testing.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

/* Clocks, resets and other sensitive traces. The limit of each case is written beside it. */

static CpBoardPoint at(double x, double y)
{
    const CpBoardPoint result = {(int32_t)lround(x * (double)MM), (int32_t)lround(y * (double)MM)};
    return result;
}

static void track(const char *net, CpBoardPoint from, CpBoardPoint to)
{
    mt_track("F.Cu", from, to, 200 * UM, net);
}

/* The reset goes from R1 to R2 at this height. The edge of the board is at y = 0. */
static void reset_at(double y)
{
    mt_two_pads("R1", "10k", at(10.8, 8.0), 0, "NRST", "VDD");
    mt_two_pads("R2", "10k", at(40.8, 8.0), 0, "NRST", "GND");
    track("NRST", at(10.0, 8.0), at(10.0, y));
    track("NRST", at(10.0, y), at(40.0, y));
    track("NRST", at(40.0, y), at(40.0, 8.0));
}

/* ---- The distance to the board edge ---------------------------------------------- */

/* The ground plane has a split near the edge of the board. */
static void split_plane(void)
{
    const CpBoardBox whole = {{200 * UM, 200 * UM}, {99800 * UM, 79800 * UM}};
    const CpBoardBox split = {{24 * MM, 200 * UM}, {26 * MM, 4 * MM}};
    mt_plane("GND", "In1.Cu", whole, &split, 1U);
}

/* Acceptance O6: a reset near the edge, over a split. CP_OBL_RETURN_PLANE_CROSSINGS finds the
 * split. The trace has a width of 0.2 mm. */
static void test_reset_at_edge(void)
{
    mt_board();
    reset_at(1.0);
    split_plane();
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_CRITICAL_RESET_EDGE_DISTANCE, "S:=NRST", 3 * MM, -1);
    const uint32_t layers = mt_obligation(CP_OBL_CRITICAL_LAYERS, "S:=NRST", -1, 1 * CP_OBL_SCALE);
    mt_expect(layers, CP_OBL_PASS, 1 * CP_OBL_SCALE, 0);
    mt_expect(item, CP_OBL_FAIL, 900 * UM, 0);
    const CpMeasureAnswer *answer = mt_answer(item);
    CHECK(answer->value.examined == 3U && answer->value.skipped == 0U, "three tracks");
    CHECK(answer->value.place_count == 1U && answer->places[0].y == 900 * UM
          && strcmp(answer->places[0].layer, "F.Cu") == 0, "the place is on the trace");
    CHECK(mt_note_has(item, "a track of NRST is 0.9 mm from the edge of the board."), "the note");
    CHECK(mt_fix(item)[0] == '\0', "no fix");
    mt_again();
    reset_at(5.0);
    split_plane();
    CHECK(mt_open(), "open the corrected board");
    mt_expect(item, CP_OBL_PASS, 4900 * UM, 0);
    /* The edge is not in the obligation. */
    mt_again_without_edge();
    mt_add("(gr_rect (start 0 3) (end 100 80) (stroke (width 0.1) (type solid)) (fill no)\n"
           " (layer \"Edge.Cuts\") (uuid edge))\n");
    reset_at(5.0);
    CHECK(mt_open(), "open the smaller board");
    mt_expect(item, CP_OBL_FAIL, 1900 * UM, 0);
}

/* A cutout has an edge too. This one is a circle with a radius of 2 mm. */
static void test_cutout(void)
{
    mt_board();
    reset_at(5.0);
    mt_add("(gr_circle (center 25 8.1) (end 27 8.1) (stroke (width 0.1) (type solid)) (fill no)\n"
           " (layer \"Edge.Cuts\") (uuid cut))\n");
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_CRITICAL_CLOCK_EDGE_DISTANCE, "S:=NRST", 2 * MM, -1);
    mt_expect(item, CP_OBL_FAIL, 1000 * UM, UM);
    CHECK(mt_place_near(item, at(25.0, 5.1), 50 * UM), "the place is below the cutout");
}

/* An arc, a via, a zone and a copper line are parts of the trace. */
static void test_kinds_of_copper(void)
{
    mt_board();
    reset_at(5.0);
    mt_add("(arc (start 20 5) (mid 25 2) (end 30 5) (width 0.2) (layer \"F.Cu\")"
           " (net \"NRST\") (uuid arc))\n");
    CHECK(mt_open(), "open the board with an arc");
    const uint32_t item = mt_obligation(CP_OBL_CRITICAL_CLOCK_EDGE_DISTANCE, "S:R1.1", 1 * MM, -1);
    mt_expect(item, CP_OBL_PASS, 1900 * UM, UM);
    mt_again();
    reset_at(5.0);
    mt_via("V1", at(20.0, 2.0), "NRST");
    track("NRST", at(20.0, 2.0), at(20.0, 5.0));
    CHECK(mt_open(), "open the board with a via");
    mt_expect(item, CP_OBL_PASS, 1700 * UM, 0);
    CHECK(mt_note_has(item, "a via of NRST is 1.7 mm"), "the via is the nearest one");
    mt_again();
    reset_at(5.0);
    const CpBoardBox fill = {{20 * MM, 1500 * UM}, {30 * MM, 6 * MM}};
    mt_plane("NRST", "F.Cu", fill, NULL, 0U);
    CHECK(mt_open(), "open the board with a zone");
    mt_expect(item, CP_OBL_PASS, 1500 * UM, 0);
    mt_again();
    reset_at(5.0);
    mt_add("(gr_line (start 20 5) (end 20 1.6) (stroke (width 0.4) (type solid)) (layer \"F.Cu\")"
           " (net \"NRST\") (uuid line))\n");
    CHECK(mt_open(), "open the board with a copper line");
    mt_expect(item, CP_OBL_PASS, 1400 * UM, 2);
}

/* A pad is no trace, but the note names it. */
static void test_pad_at_edge(void)
{
    mt_board();
    mt_two_pads("J1", "Header", at(10.8, 1.0), 0, "NRST", "VDD");
    mt_two_pads("R2", "10k", at(10.8, 9.0), 0, "NRST", "GND");
    track("NRST", at(10.0, 1.0), at(10.0, 9.0));
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_CRITICAL_RESET_EDGE_DISTANCE, "S:=NRST",
                                        700 * UM, -1);
    mt_expect(item, CP_OBL_PASS, 900 * UM, 0);
    CHECK(mt_note_has(item, "Pads do not count, but J1.1 is 0.55 mm from the edge of the board."),
          "the note has the pad");
}

/* Copper outside the board is not away from its edge. */
static void test_outside(void)
{
    mt_board();
    reset_at(5.0);
    track("NRST", at(20.0, -9.0), at(30.0, -9.0));
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_CRITICAL_RESET_EDGE_DISTANCE, "S:=NRST", 1 * MM, -1);
    mt_expect(item, CP_OBL_FAIL, 0, 0);
}

static void test_edge_not_checked(void)
{
    mt_board();
    mt_again_without_edge();
    reset_at(5.0);
    CHECK(mt_open(), "open a board without an edge");
    const uint32_t item = mt_obligation(CP_OBL_CRITICAL_RESET_EDGE_DISTANCE, "S:=NRST", 1 * MM, -1);
    mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NOTHING_EXAMINED);
    CHECK(mt_note_has(item, "The board has no edge."), "the note says why");
    mt_again_without_edge();
    reset_at(5.0);
    mt_add("(gr_line (start 0 0) (end 100 0) (stroke (width 0.1) (type solid))"
           " (layer \"Edge.Cuts\") (uuid edge))\n");
    CHECK(mt_open(), "open a board with one edge");
    mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_INCOMPLETE);
    mt_again();
    mt_two_pads("R1", "10k", at(10.8, 8.0), 0, "NRST", "VDD");
    mt_two_pads("R2", "10k", at(40.8, 8.0), 0, "NRST", "GND");
    CHECK(mt_open(), "open a board without the trace");
    mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NOTHING_EXAMINED);
    CHECK(mt_note_has(item, "NRST is not completely routed. NRST has no trace."), "no trace");
    mt_again();
    mt_two_pads("R1", "10k", at(10.8, 8.0), 0, "NRST", "VDD");
    mt_two_pads("R2", "10k", at(40.8, 8.0), 0, "NRST", "GND");
    track("NRST", at(10.0, 8.0), at(39.4, 8.0));
    CHECK(mt_open(), "open a board with a part of the trace");
    /* The pad starts at x = 40.8 - 0.8 - 0.4 = 39.6, and the track ends at 39.5. */
    mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_INCOMPLETE);
    CHECK(mt_answer(item)->value.low == 7900 * UM, "the value is there");
}

/* Objects that are no trace, and a net that is not there. */
static void test_subjects(void)
{
    mt_board();
    reset_at(5.0);
    mt_add("(footprint \"T:P1\" (layer \"F.Cu\") (uuid TP1) (at 60 30)\n"
           "(property \"Reference\" \"TP1\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"1\" smd circle (at 0 0) (size 1 1) (layers \"F.Cu\") (uuid TP1_1)))\n");
    CHECK(mt_open(), "open the board");
    const uint32_t part = mt_obligation(CP_OBL_CRITICAL_LAYERS, "S:R1", -1, 1 * MM);
    mt_expect_reason(part, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NOTHING_EXAMINED);
    CHECK(mt_note_has(part, "R1 is no trace. Name its net."), "a part is no trace");
    const uint32_t both = mt_obligation(CP_OBL_CRITICAL_LAYERS, "S:=NRST S:TP1.1", -1, 1 * MM);
    mt_expect_reason(both, CP_OBL_NOT_CHECKED, CP_OBL_REASON_INCOMPLETE);
    CHECK(mt_note_has(both, "TP1.1 has no net."), "a pad without a net");
    CHECK(mt_judge(both)->measured.skipped == 1U, "one object is skipped");
    const uint32_t gone = mt_obligation(CP_OBL_CRITICAL_LAYERS, "S:=CLK", -1, 1 * MM);
    mt_expect_reason(gone, CP_OBL_NOT_CHECKED, CP_OBL_REASON_OBJECT_MISSING);
    /* The net and its pin are one trace. */
    const uint32_t twice = mt_obligation(CP_OBL_CRITICAL_LAYERS, "S:=NRST S:R1.1", -1, 1 * MM);
    mt_expect(twice, CP_OBL_PASS, 1 * MM, 0);
    CHECK(mt_judge(twice)->measured.examined == 3U, "three tracks");
}

/* ---- The distance to other signals ------------------------------------------------ */

/* CLK from R1 to R2 at y = 10, and D0 from R3 to R4 at this height. No part has both. */
static void two_lines(double y)
{
    mt_two_pads("R1", "33", at(10.8, 8.0), 0, "CLK", "A1");
    mt_two_pads("R2", "33", at(40.8, 8.0), 0, "CLK", "A2");
    mt_two_pads("R3", "33", at(15.8, 14.0), 0, "D0", "A3");
    mt_two_pads("R4", "33", at(35.8, 14.0), 0, "D0", "A4");
    track("CLK", at(10.0, 8.0), at(10.0, 10.0));
    track("CLK", at(10.0, 10.0), at(40.0, 10.0));
    track("CLK", at(40.0, 10.0), at(40.0, 8.0));
    track("D0", at(15.0, 14.0), at(15.0, y));
    track("D0", at(15.0, y), at(35.0, y));
    track("D0", at(35.0, y), at(35.0, 14.0));
}

static void test_spacing(void)
{
    mt_board();
    two_lines(10.5);
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_CRITICAL_SPACING, "S:=CLK R:=GND", 1 * MM, -1);
    mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_OBJECT_MISSING);
    mt_again();
    two_lines(10.5);
    mt_two_pads("C1", "1u", at(70.0, 40.0), 0, "VDD", "GND");
    CHECK(mt_open(), "open the board with a ground net");
    mt_expect(item, CP_OBL_FAIL, 300 * UM, 0);
    CHECK(mt_place_near(item, at(25.0, 10.1), 11 * MM)
          && mt_answer(item)->places[0].y == 10100 * UM, "the place is on the clock");
    CHECK(mt_note_has(item, "a track of CLK is 0.3 mm from a track of D0 on F.Cu."), "the note");
    CHECK(mt_judge(item)->measured.examined == 5U, "three tracks and two pads");
    mt_again();
    two_lines(12.0);
    mt_two_pads("C1", "1u", at(70.0, 40.0), 0, "VDD", "GND");
    CHECK(mt_open(), "open the corrected board");
    /* R1 has CLK and A1, so its pads do not count. Those of R2 are the same. */
    mt_expect(item, CP_OBL_PASS, 1800 * UM, 0);
    /* The nearest object is now a part that the obligation does not name. */
    mt_again();
    two_lines(12.0);
    mt_two_pads("C1", "1u", at(70.0, 40.0), 0, "VDD", "GND");
    mt_via("V1", at(25.0, 9.2), "D1");
    CHECK(mt_open(), "open the board with a via");
    mt_expect(item, CP_OBL_FAIL, 400 * UM, 0);
}

/* Only copper on the same layer counts, and supply nets do not count. */
static void test_spacing_none(void)
{
    static const char supply[] =
        "(footprint \"T:IC\" (layer \"F.Cu\") (uuid U1) (at 25 10.6)\n"
        "(property \"Reference\" \"U1\" (at 0 0) (layer \"F.SilkS\"))\n"
        "(pad \"1\" smd rect (at 0 0) (size 0.5 0.4) (layers \"F.Cu\") (net \"VDD\")\n"
        " (pintype \"power_in\") (uuid U1_1)))\n";
    mt_board();
    track("CLK", at(10.0, 10.0), at(40.0, 10.0));
    mt_track("B.Cu", at(10.0, 10.0), at(40.0, 10.0), 200 * UM, "D0");
    mt_two_pads("C1", "1u", at(70.0, 40.0), 0, "VDD", "GND");
    mt_add("%s", supply);
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_CRITICAL_SPACING, "S:=CLK R:=GND", 1 * MM, -1);
    mt_expect_reason(item, CP_OBL_PASS, CP_OBL_REASON_NONE);
    CHECK(mt_answer(item)->value.none_found && !mt_answer(item)->value.has_value, "none found");
    CHECK(mt_note_has(item, "No other signal is on the same layer."), "the note says so");
    /* Without a ground net, no net is a supply net. */
    const uint32_t open = mt_obligation(CP_OBL_CRITICAL_SPACING, "S:=CLK", 1 * MM, -1);
    mt_expect(open, CP_OBL_FAIL, 300 * UM, 0);
    CHECK(mt_note_has(open, "The obligation has no ground net, so supply nets also count."),
          "the note says so");
    /* A second capacitor to another net makes VDD a signal. */
    mt_again();
    track("CLK", at(10.0, 10.0), at(40.0, 10.0));
    mt_two_pads("C1", "1u", at(70.0, 40.0), 0, "VDD", "GND");
    mt_two_pads("C2", "1u", at(70.0, 45.0), 0, "VDD", "FB");
    mt_add("%s", supply);
    CHECK(mt_open(), "open the board with a second capacitor");
    mt_expect(item, CP_OBL_FAIL, 300 * UM, 0);
}

/* ---- The fan-out of a part with both nets ----------------------------------------- */

/* A chip with CLK at (50, 20) and D0 at (50, 20.5). The pads are 0.3 mm x 0.2 mm. */
static void small_chip(void)
{
    mt_add("(footprint \"T:IC\" (layer \"F.Cu\") (uuid U2) (at 50 20)\n"
           "(property \"Reference\" \"U2\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"1\" smd rect (at 0 0) (size 0.3 0.2) (layers \"F.Cu\") (net \"CLK\")"
           " (uuid U2_1))\n"
           "(pad \"2\" smd rect (at 0 0.5) (size 0.3 0.2) (layers \"F.Cu\") (net \"D0\")"
           " (uuid U2_2)))\n");
}

/* A trace along the points. back draws each track from its end to its start. */
static void line(const char *net, const CpBoardPoint *points, size_t count, bool back)
{
    for (size_t i = 0U; i + 1U < count; ++i) {
        track(net, points[back ? i + 1U : i], points[back ? i : i + 1U]);
    }
}

/* The two traces go apart. D0 then goes down at x = 52, and CLK at x = 48. The fan-out of
 * CLK ends at the corner, and that of D0 at y = 20 + sqrt(4 * 4 - 2 * 2). */
static void test_fan_out(void)
{
    const CpBoardPoint clock[3] = {at(50.0, 20.0), at(48.0, 20.0), at(48.0, 30.0)};
    const CpBoardPoint data[3] = {at(50.0, 20.5), at(52.0, 20.5), at(52.0, 25.0)};
    uint32_t item = 0U;
    for (unsigned i = 0U; i < 4U; ++i) {
        mt_board();
        small_chip();
        line("CLK", clock, 3U, (bool)(i % 2U != 0U));
        line("D0", data, 3U, (bool)(i / 2U != 0U));
        CHECK(mt_open(), "open the board");
        item = mt_obligation(CP_OBL_CRITICAL_SPACING, "S:=CLK", 1 * MM, -1);
        mt_expect(item, CP_OBL_PASS, 3800 * UM, 0);
        /* D0 has only its fan-out, so nothing counts. */
        mt_again();
        small_chip();
        line("CLK", clock, 3U, (bool)(i % 2U != 0U));
        line("D0", data, 2U, (bool)(i / 2U != 0U));
        CHECK(mt_open(), "open the board with a short trace");
        mt_expect_reason(item, CP_OBL_PASS, CP_OBL_REASON_NONE);
        CHECK(mt_answer(item)->value.none_found, "only a fan-out");
    }
}

/* CLK leaves the chip in a half circle with a radius of 5 mm around (45, 20). It goes away
 * from the end of D0 at the chip, and then near the upper part of D0 at y = 9. This starts
 * before the top of the circle at (45, 15), so the top counts: 6 mm less two half widths. */
static void test_arc_fan_out(void)
{
    const CpBoardPoint data[4] = {at(50.0, 20.5), at(60.0, 20.5), at(60.0, 9.0), at(45.0, 9.0)};
    for (unsigned i = 0U; i < 2U; ++i) {
        mt_board();
        small_chip();
        mt_add("(arc (start %d 20) (mid 45 15) (end %d 20) (width 0.2) (layer \"F.Cu\")"
               " (net \"CLK\") (uuid arc))\n", i == 0U ? 50 : 40, i == 0U ? 40 : 50);
        line("D0", data, 4U, (bool)(i != 0U));
        CHECK(mt_open(), "open the board");
        const uint32_t item = mt_obligation(CP_OBL_CRITICAL_SPACING, "S:=CLK", 7 * MM, -1);
        mt_expect(item, CP_OBL_FAIL, 5800 * UM, UM);
        CHECK(mt_place_near(item, at(45.0, 14.9), 200 * UM), "the place is the top of the arc");
    }
}

/* D0 comes back to 3.8 mm from the start of the arc. This part of the arc is fan-out, so only
 * the top of the arc counts. */
static void test_arc_part(void)
{
    const CpBoardPoint data[8] = {at(50.0, 20.5), at(52.0, 20.5), at(52.0, 24.0), at(50.0, 24.0),
                                  at(50.0, 26.0), at(60.0, 26.0), at(60.0, 9.0), at(45.0, 9.0)};
    mt_board();
    small_chip();
    mt_add("(arc (start 50 20) (mid 45 15) (end 40 20) (width 0.2) (layer \"F.Cu\")"
           " (net \"CLK\") (uuid arc))\n");
    line("D0", data, 8U, false);
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_CRITICAL_SPACING, "S:=CLK", 7 * MM, -1);
    mt_expect(item, CP_OBL_FAIL, 5800 * UM, UM);
}

/* The fan-out ends where the trace divides. Each branch counts: the wide one is nearer. */
static void test_branch(void)
{
    const CpBoardPoint clock[3] = {at(50.0, 20.0), at(48.0, 20.0), at(48.0, 30.0)};
    const CpBoardPoint data[3] = {at(50.0, 20.5), at(52.0, 20.5), at(52.0, 17.5)};
    mt_board();
    small_chip();
    line("CLK", clock, 3U, false);
    mt_track("F.Cu", at(48.0, 20.0), at(48.0, 10.0), 1 * MM, "CLK");
    line("D0", data, 3U, false);
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_CRITICAL_SPACING, "S:=CLK", 1 * MM, -1);
    mt_expect(item, CP_OBL_PASS, 3400 * UM, 0);
}

/* The traces leave the pads side by side, so their distance does not grow. */
static void test_parallel_fan_out(void)
{
    const CpBoardPoint clock[2] = {at(50.0, 20.0), at(45.0, 20.0)};
    const CpBoardPoint data[2] = {at(50.0, 20.5), at(45.0, 20.5)};
    mt_board();
    small_chip();
    line("CLK", clock, 2U, false);
    line("D0", data, 2U, true);
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_CRITICAL_SPACING, "S:=CLK", 1 * MM, -1);
    mt_expect(item, CP_OBL_FAIL, 300 * UM, 0);
    /* D0 goes away by only 0.1 um in each step, and that is still a fan-out. */
    const CpBoardPoint apart[2] = {at(50.0, 20.5), at(45.0, 20.52)};
    mt_again();
    small_chip();
    line("CLK", clock, 2U, false);
    line("D0", apart, 2U, true);
    CHECK(mt_open(), "open the board with traces that go apart");
    mt_expect_reason(item, CP_OBL_PASS, CP_OBL_REASON_NONE);
    CHECK(mt_answer(item)->value.none_found, "only a fan-out");
}

/* A teardrop at a pad of the chip is a part of the fan-out. One at another pad counts. */
static void test_teardrop(void)
{
    const CpBoardPoint clock[3] = {at(50.0, 20.0), at(48.0, 20.0), at(48.0, 30.0)};
    const CpBoardPoint data[3] = {at(50.0, 20.5), at(52.0, 20.5), at(52.0, 25.0)};
    uint32_t item = 0U;
    for (int i = 0; i < 2; ++i) {
        const double x = i == 0 ? 50.0 : 54.0;
        mt_board();
        small_chip();
        line("CLK", clock, 3U, false);
        line("D0", data, 3U, false);
        mt_add("(zone (net \"D0\") (layer \"F.Cu\") (uuid drop) (hatch edge 0.5)\n"
               "(attr (teardrop (type padvia))) (connect_pads yes (clearance 0))"
               " (min_thickness 0.1) (fill yes)\n(polygon (pts (xy %.6f 20.4)"
               " (xy 50.6 20.45) (xy 50.6 20.55) (xy %.6f 20.6)))\n", x, x);
        mt_add("(filled_polygon (layer \"F.Cu\") (pts (xy %.6f 20.4) (xy 50.6 20.45)"
               " (xy 50.6 20.55) (xy %.6f 20.6))))\n", x, x);
        CHECK(mt_open(), "open the board");
        item = mt_obligation(CP_OBL_CRITICAL_SPACING, "S:=CLK", 1 * MM, -1);
        /* The other one is 2.6 mm from the line at x = 48, less a half track. */
        mt_expect(item, CP_OBL_PASS, i == 0 ? 3800 * UM : 2500 * UM, 0);
    }
}

/* The same with random traces, against a slow calculation that uses no engine code. */
enum {
    CORNERS = 4,
    RANDOM_BOARDS = 300
};

typedef struct {
    double x[CORNERS];
    double y[CORNERS];
} Way;

static uint32_t random_state = 7U;

static double random_mm(double low, double high)
{
    random_state = random_state * 1664525U + 1013904223U;
    return low + (high - low) * (double)(random_state >> 8U) / 16777216.0;
}

static Way random_way(double y)
{
    Way way = {{50.0}, {y}};
    for (size_t i = 1U; i < (size_t)CORNERS; ++i) {
        way.x[i] = round(random_mm(44.0, 56.0) * 1000.0) / 1000.0;
        way.y[i] = round(random_mm(14.0, 26.0) * 1000.0) / 1000.0;
    }
    return way;
}

static double way_length(const Way *way)
{
    double sum = 0.0;
    for (size_t i = 0U; i + 1U < (size_t)CORNERS; ++i) {
        sum += hypot(way->x[i + 1U] - way->x[i], way->y[i + 1U] - way->y[i]);
    }
    return sum;
}

static void way_point(const Way *way, double along, double *x, double *y)
{
    double rest = along;
    size_t i = 0U;
    double length = hypot(way->x[1] - way->x[0], way->y[1] - way->y[0]);
    while (i + 2U < (size_t)CORNERS && rest > length) {
        rest -= length;
        i++;
        length = hypot(way->x[i + 1U] - way->x[i], way->y[i + 1U] - way->y[i]);
    }
    const double part = length > 0.0 ? fmin(rest / length, 1.0) : 0.0;
    *x = way->x[i] + part * (way->x[i + 1U] - way->x[i]);
    *y = way->y[i] + part * (way->y[i + 1U] - way->y[i]);
}

/* The distance from a point to the part of the way behind from, or a large number. */
static double way_distance(const Way *way, double from, double x, double y)
{
    double best = 1000.0;
    double start = 0.0;
    for (size_t i = 0U; i + 1U < (size_t)CORNERS; ++i) {
        const double dx = way->x[i + 1U] - way->x[i];
        const double dy = way->y[i + 1U] - way->y[i];
        const double length = hypot(dx, dy);
        const double low = fmax(0.0, (from - start) / length);
        const double part = ((x - way->x[i]) * dx + (y - way->y[i]) * dy) / (length * length);
        const double place = fmin(1.0, fmax(low, part));
        if (low <= 1.0) {
            best = fmin(best, hypot(way->x[i] + place * dx - x, way->y[i] + place * dy - y));
        }
        start += length;
    }
    return best;
}

/* The end of the fan-out: the pad is 0.3 mm x 0.2 mm around the start. */
static double way_fan_out(const Way *way, const Way *other)
{
    const double step = 0.002;
    const double end = way_length(way);
    double last = -1.0;
    for (double along = 0.0; along < end; along += step) {
        double x = 0.0;
        double y = 0.0;
        way_point(way, along, &x, &y);
        const double distance = fmax(0.0, way_distance(other, 0.0, x, y) - 0.2);
        if (last < 0.0 && fabs(x - way->x[0]) <= 0.15 && fabs(y - way->y[0]) <= 0.1) {
            continue;
        }
        if (last >= 0.0 && distance <= last + 1e-7) {
            return along - step;
        }
        last = distance;
    }
    return end + 1.0;
}

/* The distance between the two traces of 0.2 mm, or a large number without a rest. */
static double slow_spacing(const Way *one, const Way *two)
{
    const double from = way_fan_out(one, two);
    const double other = way_fan_out(two, one);
    double best = 1000.0;
    for (double along = from; along <= way_length(one); along += 0.001) {
        double x = 0.0;
        double y = 0.0;
        way_point(one, along, &x, &y);
        best = fmin(best, way_distance(two, other, x, y));
    }
    return best < 999.0 ? fmax(0.0, best - 0.2) : 1000.0;
}

static void random_board(unsigned number)
{
    const Way ways[2] = {random_way(20.0), random_way(20.5)};
    if (way_distance(&ways[0], 0.0, 50.0, 20.5) < 0.35
        || way_distance(&ways[1], 0.0, 50.0, 20.0) < 0.35) {
        return; /* A trace goes across the pad of the other net. */
    }
    mt_board();
    small_chip();
    for (size_t i = 0U; i < 2U; ++i) {
        CpBoardPoint points[CORNERS];
        for (size_t k = 0U; k < (size_t)CORNERS; ++k) {
            points[k] = at(ways[i].x[k], ways[i].y[k]);
        }
        line(i == 0U ? "CLK" : "D0", points, (size_t)CORNERS, (bool)((number >> i) % 2U != 0U));
    }
    CHECK(mt_open(), "open a random board");
    const uint32_t item = mt_obligation(CP_OBL_CRITICAL_SPACING, "S:=CLK", 1, -1);
    const CpOblMeasurement value = mt_judge(item)->measured;
    const double expected = slow_spacing(&ways[0], &ways[1]);
    const double found = value.has_value ? (double)value.low / (double)MM : 1000.0;
    /* The step of the engine is 0.025 mm. */
    const bool good = (bool)(fabs(found - expected) <= 0.026);
    CHECK(good && value.none_found == !value.has_value, "the slow calculation agrees");
    if (!good) {
        printf("     board %u: %.6f, expected %.6f\n", number, found, expected);
    }
}

static void test_random_fan_out(void)
{
    for (unsigned i = 0U; i < (unsigned)RANDOM_BOARDS; ++i) {
        random_board(i);
    }
}

/* ---- Layers ------------------------------------------------------------------------- */

static void test_layers(void)
{
    mt_board();
    reset_at(5.0);
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_CRITICAL_LAYERS, "S:=NRST", -1, 1 * CP_OBL_SCALE);
    mt_expect(item, CP_OBL_PASS, 1 * CP_OBL_SCALE, 0);
    CHECK(mt_note_has(item, "NRST uses F.Cu."), "the note names the layer");
    mt_again();
    mt_two_pads("R1", "10k", at(10.8, 8.0), 0, "NRST", "VDD");
    mt_two_pads("R2", "10k", at(40.8, 8.0), 0, "NRST", "GND");
    track("NRST", at(10.0, 8.0), at(10.0, 5.0));
    mt_via("V1", at(10.0, 5.0), "NRST");
    mt_track("B.Cu", at(10.0, 5.0), at(40.0, 5.0), 200 * UM, "NRST");
    mt_via("V2", at(40.0, 5.0), "NRST");
    track("NRST", at(40.0, 5.0), at(40.0, 8.0));
    CHECK(mt_open(), "open the board with two layers");
    mt_expect(item, CP_OBL_FAIL, 2 * CP_OBL_SCALE, 0);
    CHECK(mt_note_has(item, "NRST uses F.Cu, B.Cu."), "the vias use no other layer");
    CHECK(mt_judge(item)->measured.examined == 5U, "three tracks and two vias");
    const CpMeasureAnswer *answer = mt_answer(item);
    CHECK(answer->value.place_count == 2U && strcmp(answer->places[1].layer, "B.Cu") == 0,
          "a place on each layer");
}

/* The trace with the most layers counts, not the sum. */
static void test_layers_of_two(void)
{
    mt_board();
    reset_at(5.0);
    mt_track("F.Cu", at(10.0, 40.0), at(20.0, 40.0), 200 * UM, "CLK");
    mt_via("V1", at(20.0, 40.0), "CLK");
    mt_track("In1.Cu", at(20.0, 40.0), at(30.0, 40.0), 200 * UM, "CLK");
    CHECK(mt_open(), "open the board");
    const uint32_t first = mt_obligation(CP_OBL_CRITICAL_LAYERS, "S:=CLK S:=NRST", -1,
                                         1 * CP_OBL_SCALE);
    mt_expect(first, CP_OBL_FAIL, 2 * CP_OBL_SCALE, 0);
    const uint32_t last = mt_obligation(CP_OBL_CRITICAL_LAYERS, "S:=NRST S:=CLK", -1,
                                        2 * CP_OBL_SCALE);
    mt_expect(last, CP_OBL_PASS, 2 * CP_OBL_SCALE, 0);
}

/* A zone without a fill is not measured. */
static void test_layers_of_zones(void)
{
    static const CpBoardBox fill = {{20 * MM, 4 * MM}, {30 * MM, 6 * MM}};
    mt_board();
    reset_at(5.0);
    mt_plane("NRST", "In1.Cu", fill, NULL, 0U);
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_CRITICAL_LAYERS, "S:=NRST", -1, 2 * CP_OBL_SCALE);
    mt_expect(item, CP_OBL_PASS, 2 * CP_OBL_SCALE, 0);
    mt_again();
    reset_at(5.0);
    mt_plane("NRST", "In1.Cu", fill, NULL, 0U);
    mt_fills_old(true);
    CHECK(mt_open(), "the fills are old");
    mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NO_VALUE);
    mt_fills_old(false);
    mt_again();
    reset_at(5.0);
    mt_add("(zone (net \"NRST\") (layer \"In1.Cu\") (uuid empty) (hatch edge 0.5)\n"
           "(connect_pads (clearance 0.2)) (min_thickness 0.2) (fill (thermal_gap 0.3)\n"
           " (thermal_bridge_width 0.3))\n(polygon (pts (xy 1 1) (xy 9 1) (xy 9 9) (xy 1 9))))\n");
    CHECK(mt_open(), "open the board with a zone without a fill");
    mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_INCOMPLETE);
    CHECK(mt_note_has(item, "a hatched shape or a counterbore. NRST uses F.Cu. "), "two sentences");
}

/* ---- The guard ring ---------------------------------------------------------------- */

/* The input goes from R1 to R2. Their other pads are outside the ring. */
static void input_trace(void)
{
    mt_two_pads("R1", "10M", at(9.2, 20.0), 180, "IN", "VDD");
    mt_two_pads("R2", "1k", at(20.8, 20.0), 0, "IN", "OUT");
    track("IN", at(10.0, 20.0), at(20.0, 20.0));
}

/* One side of the ring, with a gap between the tracks if from is less than to. The ends of the
 * tracks are round, with a radius of 0.1 mm. */
typedef struct {
    double from;
    double to;
} Break;

static void ring_side(const char *layer, CpBoardPoint start, CpBoardPoint end, Break gap)
{
    const double length = hypot((double)end.x - (double)start.x, (double)end.y - (double)start.y);
    const double x = ((double)end.x - (double)start.x) / length;
    const double y = ((double)end.y - (double)start.y) / length;
    const CpBoardPoint first = {start.x + (int32_t)lround(x * gap.from * (double)MM),
                                start.y + (int32_t)lround(y * gap.from * (double)MM)};
    const CpBoardPoint second = {start.x + (int32_t)lround(x * gap.to * (double)MM),
                                 start.y + (int32_t)lround(y * gap.to * (double)MM)};
    mt_track(layer, start, first, 200 * UM, "GUARD");
    mt_track(layer, second, end, 200 * UM, "GUARD");
}

/* The sides are the top, the right, the bottom and the left, each in the clockwise direction. */
static void ring(const char *layer, const Break gaps[4])
{
    const CpBoardPoint corners[4] = {at(9.2, 18.5), at(20.8, 18.5), at(20.8, 21.5),
                                     at(9.2, 21.5)};
    for (size_t i = 0U; i < 4U; ++i) {
        ring_side(layer, corners[i], corners[(i + 1U) % 4U], gaps[i]);
    }
}

static const Break closed[4] = {{1.0, 1.0}, {1.0, 1.0}, {1.0, 1.0}, {1.0, 1.0}};

static void test_ring(void)
{
    const Break one[4] = {{5.0, 6.0}, {1.0, 1.0}, {1.0, 1.0}, {1.0, 1.0}};
    const Break two[4] = {{5.0, 6.0}, {1.0, 1.0}, {3.0, 4.0}, {1.0, 1.0}};
    const Break four[4] = {{5.0, 6.0}, {1.0, 2.0}, {3.0, 4.0}, {1.0, 2.0}};
    mt_board();
    input_trace();
    ring("F.Cu", one);
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_CRITICAL_GUARD_RING_GAPS, "S:=IN R:=GUARD", -1, 0);
    mt_expect(item, CP_OBL_FAIL, 1 * CP_OBL_SCALE, 0);
    CHECK(mt_place_near(item, at(14.7, 18.5), 600 * UM)
          && strcmp(mt_answer(item)->places[0].layer, "F.Cu") == 0, "the place is in the gap");
    CHECK(mt_note_has(item, "The guard ring of GUARD has 1 gap on F.Cu."), "the note");
    CHECK(mt_answer(item)->value.examined == 1U && mt_answer(item)->value.skipped == 0U,
          "one layer");
    mt_again();
    input_trace();
    ring("F.Cu", closed);
    CHECK(mt_open(), "open the corrected board");
    mt_expect(item, CP_OBL_PASS, 0, 0);
    mt_again();
    input_trace();
    ring("F.Cu", two);
    CHECK(mt_open(), "open the board with two gaps");
    mt_expect(item, CP_OBL_FAIL, 2 * CP_OBL_SCALE, 0);
    CHECK(mt_answer(item)->value.place_count == 2U, "two places");
    mt_again();
    input_trace();
    ring("F.Cu", four);
    CHECK(mt_open(), "open the board with four gaps");
    mt_expect(item, CP_OBL_FAIL, 4 * CP_OBL_SCALE, 0);
}

static void one_pad(const char *name, CpBoardPoint place, const char *net)
{
    mt_add("(footprint \"T:P1\" (layer \"F.Cu\") (uuid %s) (at %.6f %.6f)\n"
           "(property \"Reference\" \"%s\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"1\" smd rect (at 0 0) (size 0.4 0.4) (layers \"F.Cu\") (net \"%s\")"
           " (uuid %s_1)))\n", name, (double)place.x / (double)MM, (double)place.y / (double)MM,
           name, net, name);
}

/* "No ring is one gap", also if the guard net has other copper. */
static void test_no_ring(void)
{
    mt_board();
    input_trace();
    CHECK(mt_open(), "open the board without the guard net");
    const uint32_t item = mt_obligation(CP_OBL_CRITICAL_GUARD_RING_GAPS, "S:R1.1 R:=GUARD", -1, 0);
    mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_OBJECT_MISSING);
    mt_again();
    input_trace();
    mt_track("B.Cu", at(5.0, 5.0), at(6.0, 5.0), 200 * UM, "GUARD");
    CHECK(mt_open(), "open the board with the guard net on another layer");
    mt_expect(item, CP_OBL_FAIL, 1 * CP_OBL_SCALE, 0);
    CHECK(mt_note_has(item, "IN has no guard ring of GUARD on F.Cu."), "the note");
    CHECK(mt_place_near(item, at(15.0, 20.0), 6 * MM), "the place is on the input");
    mt_again();
    input_trace();
    track("GUARD", at(9.2, 18.5), at(20.8, 18.5));
    CHECK(mt_open(), "open the board with a trace on one side");
    mt_expect(item, CP_OBL_FAIL, 1 * CP_OBL_SCALE, 0);
    mt_again();
    input_trace();
    one_pad("TP1", at(15.0, 5.0), "GUARD");
    one_pad("TP2", at(2.0, 40.0), "GUARD");
    one_pad("TP3", at(30.0, 40.0), "GUARD");
    one_pad("TP4", at(40.0, 10.0), "GUARD");
    CHECK(mt_open(), "open the board with pads far away on all sides");
    mt_expect(item, CP_OBL_FAIL, 1 * CP_OBL_SCALE, 0);
    CHECK(mt_note_has(item, "IN has no guard ring of GUARD on F.Cu."), "the note");
}

/* The input leaves the ring through a gap: the ring has three sides. */
static void test_ring_with_exit(void)
{
    mt_board();
    mt_two_pads("R1", "10M", at(9.2, 20.0), 180, "IN", "VDD");
    mt_two_pads("R2", "1k", at(40.8, 20.0), 0, "IN", "OUT");
    track("IN", at(10.0, 20.0), at(40.0, 20.0));
    track("GUARD", at(20.8, 18.5), at(9.2, 18.5));
    track("GUARD", at(9.2, 18.5), at(9.2, 21.5));
    track("GUARD", at(9.2, 21.5), at(20.8, 21.5));
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_CRITICAL_GUARD_RING_GAPS, "S:=IN R:=GUARD", -1, 0);
    mt_expect(item, CP_OBL_FAIL, 1 * CP_OBL_SCALE, 0);
}

/* Each layer with copper of the input needs its ring. The ring can be a zone. */
static void test_ring_layers(void)
{
    const CpBoardBox area = {{5 * MM, 15 * MM}, {25 * MM, 25 * MM}};
    const CpBoardBox hole = {{14 * MM, 19 * MM}, {16 * MM, 21 * MM}};
    static const char *const inner[] = {"In1.Cu", "In2.Cu", "B.Cu"};
    mt_board();
    input_trace();
    ring("F.Cu", closed);
    mt_via("V1", at(15.0, 20.0), "IN");
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_CRITICAL_GUARD_RING_GAPS, "S:=IN R:=GUARD", -1, 0);
    mt_expect(item, CP_OBL_FAIL, 3 * CP_OBL_SCALE, 0);
    CHECK(mt_note_has(item, "on In1.Cu.") && mt_note_has(item, "on In2.Cu.")
          && mt_note_has(item, "on B.Cu.") && !mt_note_has(item, "on F.Cu."), "the note");
    mt_again();
    input_trace();
    ring("F.Cu", closed);
    mt_via("V1", at(15.0, 20.0), "IN");
    for (size_t i = 0U; i < 3U; ++i) {
        mt_plane("GUARD", inner[i], area, &hole, 1U);
    }
    CHECK(mt_open(), "open the board with a zone on each other layer");
    mt_expect(item, CP_OBL_PASS, 0, 0);
    CHECK(mt_answer(item)->value.examined == 4U, "four layers");
}

static void test_ring_not_checked(void)
{
    mt_board();
    input_trace();
    ring("F.Cu", closed);
    track("GUARD", at(15.0, 18.5), at(15.0, 20.0));
    CHECK(mt_open(), "open the board with a short");
    const uint32_t item = mt_obligation(CP_OBL_CRITICAL_GUARD_RING_GAPS, "S:=IN R:=GUARD", -1, 0);
    CHECK(mt_judge(item)->state == CP_OBL_NOT_CHECKED, "the state");
    CHECK(mt_note_has(item, "Copper of the guard net touches the input."), "the note");
    mt_again();
    input_trace();
    ring("F.Cu", closed);
    mt_add("(zone (net \"GUARD\") (layer \"F.Cu\") (uuid empty) (hatch edge 0.5)\n"
           "(connect_pads (clearance 0.2)) (min_thickness 0.2) (fill (thermal_gap 0.3)\n"
           " (thermal_bridge_width 0.3))\n(polygon (pts (xy 1 1) (xy 9 1) (xy 9 9) (xy 1 9))))\n");
    CHECK(mt_open(), "open the board with a zone without a fill");
    CHECK(mt_judge(item)->state == CP_OBL_NOT_CHECKED && !mt_answer(item)->value.has_value,
          "the ring is not known");
    /* The trace is not complete, so the rest of it can be outside the ring. */
    mt_again();
    input_trace();
    mt_two_pads("R3", "1k", at(40.8, 20.0), 0, "IN", "OUT");
    ring("F.Cu", closed);
    CHECK(mt_open(), "open the board with an open pad");
    mt_expect(item, CP_OBL_FAIL, 1 * CP_OBL_SCALE, 0);
    const uint32_t part = mt_obligation(CP_OBL_CRITICAL_GUARD_RING_GAPS, "S:R1 R:=GUARD", -1, 0);
    mt_expect_reason(part, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NOTHING_EXAMINED);
    mt_again();
    mt_two_pads("R1", "10M", at(9.2, 20.0), 180, "IN", "VDD");
    mt_two_pads("R2", "1k", at(20.8, 20.0), 0, "IN", "OUT");
    ring("F.Cu", closed);
    CHECK(mt_open(), "open the board without the trace");
    mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_INCOMPLETE);
    CHECK(mt_note_has(item, "IN is not completely routed."), "the note");
}

/* Two inputs, each with a ring that has one gap. */
static void test_two_rings(void)
{
    const Break one[4] = {{5.0, 6.0}, {1.0, 1.0}, {1.0, 1.0}, {1.0, 1.0}};
    mt_board();
    input_trace();
    ring("F.Cu", one);
    one_pad("TP1", at(40.0, 20.0), "IP");
    track("GUARD", at(39.0, 19.0), at(41.0, 19.0));
    track("GUARD", at(41.0, 19.0), at(41.0, 21.0));
    track("GUARD", at(41.0, 21.0), at(39.0, 21.0));
    track("GUARD", at(39.0, 21.0), at(39.0, 19.6));
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_CRITICAL_GUARD_RING_GAPS, "S:=IN S:=IP R:=GUARD",
                                        -1, 0);
    mt_expect(item, CP_OBL_FAIL, 2 * CP_OBL_SCALE, 0);
    CHECK(mt_place_near(item, at(14.7, 18.5), 600 * UM), "the first gap");
}

static uint32_t random_number(void)
{
    random_state = random_state * 1664525U + 1013904223U;
    return random_state >> 8U;
}

/* Rings with a random number of gaps at random places. Each piece has at least 1 mm on both
 * sides of a corner. */
static void test_random_gaps(void)
{
    for (int round = 0; round < 30; ++round) {
        Break gaps[4];
        int64_t expected = 0;
        for (size_t i = 0U; i < 4U; ++i) {
            const double length = i % 2U == 0U ? 11.6 : 3.0;
            gaps[i].from = 1.0 + (length - 3.0) * (double)(random_number() % 100U) / 100.0;
            gaps[i].to = gaps[i].from;
            if (random_number() % 2U == 0U) {
                gaps[i].to += 0.3 + 0.1 * (double)(random_number() % 8U);
                expected++;
            }
        }
        mt_board();
        input_trace();
        ring("F.Cu", gaps);
        CHECK(mt_open(), "open a random board");
        const uint32_t item = mt_obligation(CP_OBL_CRITICAL_GUARD_RING_GAPS, "S:=IN R:=GUARD",
                                            -1, 0);
        mt_expect(item, expected == 0 ? CP_OBL_PASS : CP_OBL_FAIL, expected * CP_OBL_SCALE, 0);
    }
}

/* A small pad at (30, 30), or at another place, in a square ring of tracks. Some sides have a gap
 * of 0.3 mm in the middle, so most lines across the ring are much longer than the gaps. */
typedef struct {
    double half;
    CpBoardPoint pad;
} WideRing;

static void wide_ring(const WideRing *form, unsigned open)
{
    static const double turn[4][2] = {{1.0, 0.0}, {0.0, 1.0}, {-1.0, 0.0}, {0.0, -1.0}};
    const double half = form->half;
    one_pad("TP1", form->pad, "IN");
    for (size_t side = 0U; side < 4U; ++side) {
        const double x = turn[side][0];
        const double y = turn[side][1];
        const double gap = (open & (1U << side)) != 0U ? 0.25 : 0.0;
        const CpBoardPoint corner = at(30.0 + half * (y - x), 30.0 - half * (x + y));
        const CpBoardPoint next = at(30.0 + half * (y + x), 30.0 + half * (y - x));
        track("GUARD", corner, at(30.0 + half * y - gap * x, 30.0 - half * x - gap * y));
        track("GUARD", at(30.0 + half * y + gap * x, 30.0 - half * x + gap * y), next);
    }
}

static void test_wide_ring(void)
{
    static const double turn[4][2] = {{0.0, -1.0}, {1.0, 0.0}, {0.0, 1.0}, {-1.0, 0.0}};
    const WideRing forms[4] = {
        {5.0, at(30.0, 30.0)}, {5.0, at(33.0, 28.0)}, {1.0, at(30.0, 30.0)}, {2.0, at(29.0, 31.0)}};
    mt_board();
    for (unsigned i = 0U; i < 64U; ++i) {
        const WideRing *form = &forms[i / 16U];
        const unsigned open = i % 16U;
        const uint32_t count = open % 2U + (open / 2U) % 2U + (open / 4U) % 2U + open / 8U;
        mt_again();
        wide_ring(form, open);
        CHECK(mt_open(), "open the board");
        const uint32_t item = mt_obligation(CP_OBL_CRITICAL_GUARD_RING_GAPS, "S:=IN R:=GUARD",
                                            -1, 0);
        mt_expect(item, open == 0U ? CP_OBL_PASS : CP_OBL_FAIL, (int64_t)count * CP_OBL_SCALE, 0);
        CHECK(mt_answer(item)->value.place_count == count, "a place for each gap");
        for (uint32_t side = 0U; open == (1U << side) && side < 4U; ++side) {
            const CpBoardPoint gap = at(30.0 + form->half * turn[side][0],
                                        30.0 + form->half * turn[side][1]);
            CHECK(mt_place_near(item, gap, 150 * UM), "the place is in the gap");
        }
    }
}

/* The trace of the input has a corner, so the box around it is another one after a turn. The guard has eight
 * tracks around it, and some of them are missing. The point turns around the middle of the board. */
enum {
    TURNED_TRACKS = 8
};

static CpBoardPoint turned(double x, double y, double angle)
{
    const double turn = angle * 3.14159265358979 / 180.0;
    return at(50.0 + x * cos(turn) - y * sin(turn), 40.0 + x * sin(turn) + y * cos(turn));
}

/* Bit i of missing is for track i. */
static void open_ring(unsigned missing, double angle)
{
    const CpBoardPoint corner = turned(2.6, -1.2, angle);
    const CpBoardPoint ends[2] = {turned(-1.6, -1.2, angle), turned(2.6, 1.4, angle)};
    for (int i = 0; i < 2; ++i) {
        mt_add("(footprint \"T:P\" (layer \"F.Cu\") (uuid R%d) (at %.6f %.6f)\n"
               "(property \"Reference\" \"R%d\" (at 0 0) (layer \"F.SilkS\"))\n"
               "(pad \"1\" smd circle (at 0 0) (size 0.4 0.4) (layers \"F.Cu\") (net \"IN\") (uuid R%d_1)))\n",
               i + 1, ends[i].x / 1e6, ends[i].y / 1e6, i + 1, i + 1);
    }
    track("IN", ends[0], corner);
    track("IN", corner, ends[1]);
    for (unsigned i = 0U; i < (unsigned)TURNED_TRACKS; ++i) {
        const double from = 6.283185307179586 * i / (double)TURNED_TRACKS;
        const double to = 6.283185307179586 * (i + 1U) / (double)TURNED_TRACKS;
        if (((missing >> i) & 1U) == 0U) {
            track("GUARD", turned(4.0 * cos(from), 4.0 * sin(from), angle),
                  turned(4.0 * cos(to), 4.0 * sin(to), angle));
        }
    }
}

/* The number of gaps is the same at each angle of the board. */
static void test_turned_rings(void)
{
    static const double angles[] = {0.0, 45.0, 73.0};
    mt_board();
    for (unsigned missing = 1U; missing < (1U << (unsigned)TURNED_TRACKS); missing += 2U) {
        int64_t first = 0;
        for (size_t i = 0U; i < sizeof angles / sizeof angles[0]; ++i) {
            mt_again();
            open_ring(missing, angles[i]);
            CHECK(mt_open(), "open a turned ring");
            const uint32_t item = mt_obligation(CP_OBL_CRITICAL_GUARD_RING_GAPS, "S:=IN R:=GUARD", -1, 0);
            const CpOblMeasurement *value = &mt_judge(item)->measured;
            first = i == 0U ? value->high : first;
            CHECK(value->high == first, "the gaps of a turned ring");
        }
    }
}

/* The end of the ring goes along its start. The gap of 0.3 mm is between the end and the middle
 * of a long side, where the copper has no corner. */
static void test_ring_beside_itself(void)
{
    mt_board();
    for (int i = 0; i < 6; ++i) {
        const double end = 26.0 + 1.5 * (double)i;
        mt_again();
        one_pad("TP1", at(30.0, 30.0), "IN");
        track("GUARD", at(20.0, 25.0), at(40.0, 25.0));
        track("GUARD", at(40.0, 25.0), at(40.0, 35.0));
        track("GUARD", at(40.0, 35.0), at(25.0, 35.0));
        track("GUARD", at(25.0, 35.0), at(end, 25.5));
        CHECK(mt_open(), "open the board");
        const uint32_t item = mt_obligation(CP_OBL_CRITICAL_GUARD_RING_GAPS, "S:=IN R:=GUARD",
                                            -1, 0);
        mt_expect(item, CP_OBL_FAIL, CP_OBL_SCALE, 0);
        CHECK(mt_place_near(item, at(end, 25.25), 200 * UM), "the place is in the gap");
    }
}

/* Two rings of tracks around a large pad, one in the other. Each side of the inner ring has
 * three places for a gap, and each side of the outer ring has two. In the order of their
 * angles the places are of the inner ring, the outer ring, the inner ring and so on. */
enum {
    PLACES = 20, /* Around the ring. */
    PLACES_OF_SIDE = 5,
    ROUNDS = 40
};

/* One of the tracks between two places of a ring: a corner makes two tracks of it. */
static void double_ring(const bool open[PLACES])
{
    static const double offsets[PLACES_OF_SIDE] = {-2.0, -1.5, 0.0, 1.5, 2.0};
    static const double turn_x[4] = {1.0, 0.0, -1.0, 0.0};
    static const double turn_y[4] = {0.0, 1.0, 0.0, -1.0};
    for (size_t outer = 0U; outer < 2U; ++outer) {
        const double half = outer == 1U ? 5.0 : 3.0;
        for (size_t side = 0U; side < 4U; ++side) {
            const double x = turn_x[side];
            const double y = turn_y[side];
            double start = -half;
            for (size_t i = outer; i < (size_t)PLACES_OF_SIDE; i += 2U) {
                const double gap = open[side * (size_t)PLACES_OF_SIDE + i] ? 0.25 : 0.0;
                const double end = offsets[i] - gap;
                track("GUARD", at(30.0 + x * start + y * half, 30.0 + y * start - x * half),
                      at(30.0 + x * end + y * half, 30.0 + y * end - x * half));
                start = offsets[i] + gap;
            }
            track("GUARD", at(30.0 + x * start + y * half, 30.0 + y * start - x * half),
                  at(30.0 + x * half + y * half, 30.0 + y * half - x * half));
        }
    }
}

/* The number of gaps on the shortest line around the pad. The line goes along one of the rings,
 * and it goes to the other ring through a gap of 1.8 mm between them. A gap in a ring is 0.3 mm
 * wide. With the same width, the smaller number counts. */
static int64_t gaps_of_line(const bool open[PLACES])
{
    enum { ONE = 1000, GAP = 300 * ONE + 1, BETWEEN = 1800 * ONE + 1 };
    int64_t best = INT64_MAX;
    for (int first = 0; first < 2; ++first) {
        int64_t cost[2] = {first == 0 ? 0 : BETWEEN, first == 0 ? BETWEEN : 0};
        for (int i = 0; i < PLACES; ++i) {
            const int ring = (i % PLACES_OF_SIDE) % 2;
            cost[ring] += open[i] ? GAP : 0;
            cost[0] = cost[0] > cost[1] + BETWEEN ? cost[1] + BETWEEN : cost[0];
            cost[1] = cost[1] > cost[0] + BETWEEN ? cost[0] + BETWEEN : cost[1];
        }
        best = cost[first] < best ? cost[first] : best;
    }
    return best % ONE;
}

static void test_random_double_rings(void)
{
    int64_t most = 0;
    for (int round = 0; round < ROUNDS; ++round) {
        bool open[PLACES];
        for (int i = 0; i < PLACES; ++i) {
            open[i] = (bool)(random_number() % 8U < 5U);
        }
        const int64_t expected = gaps_of_line(open);
        most = expected > most ? expected : most;
        mt_board();
        mt_add("(footprint \"T:P1\" (layer \"F.Cu\") (uuid TP1) (at 30 30)\n"
               "(property \"Reference\" \"TP1\" (at 0 0) (layer \"F.SilkS\"))\n"
               "(pad \"1\" smd rect (at 0 0) (size 5.4 5.4) (layers \"F.Cu\") (net \"IN\")"
               " (uuid TP1_1)))\n");
        double_ring(open);
        CHECK(mt_open(), "open a random board");
        const uint32_t item = mt_obligation(CP_OBL_CRITICAL_GUARD_RING_GAPS, "S:=IN R:=GUARD",
                                            -1, 0);
        mt_expect(item, expected == 0 ? CP_OBL_PASS : CP_OBL_FAIL, expected * CP_OBL_SCALE, 0);
    }
    CHECK(most > 3, "some boards have many gaps");
}

/* Fill the area from the input on a grid of 0.1 mm. The tracks are on lines of a whole
 * millimetre. Return true if the fill does not come to the outside. */
enum {
    CELLS = 160,
    LINES = 65
};

static bool is_enclosed(const CpBoardBox *lines, size_t count, int start)
{
    static unsigned char state[CELLS * CELLS];
    static int queue[CELLS * CELLS];
    int filled = 1;
    (void)memset(state, 0, sizeof state);
    for (int i = 0; i < CELLS * CELLS; ++i) {
        const int32_t x = (i % CELLS) * 100 * UM + 50 * UM;
        const int32_t y = (i / CELLS) * 100 * UM + 50 * UM;
        for (size_t k = 0U; k < count; ++k) {
            const bool on = (bool)(x > lines[k].min.x - 100 * UM && x < lines[k].max.x + 100 * UM
                                   && y > lines[k].min.y - 100 * UM
                                   && y < lines[k].max.y + 100 * UM);
            state[i] = on ? 1U : state[i];
        }
    }
    queue[0] = start;
    state[start] = 2U;
    for (int i = 0; i < filled; ++i) {
        const int cell = queue[i];
        const int beside[4] = {cell - 1, cell + 1, cell - CELLS, cell + CELLS};
        if (cell % CELLS == 0 || cell % CELLS == CELLS - 1 || cell / CELLS == 0
            || cell / CELLS == CELLS - 1) {
            return false;
        }
        for (size_t k = 0U; k < 4U; ++k) {
            if (state[beside[k]] == 0U) {
                state[beside[k]] = 2U;
                queue[filled] = beside[k];
                filled++;
            }
        }
    }
    return true;
}

/* Random tracks around a pad at (7.5, 7.5). */
static void test_random_rings(void)
{
    int rings = 0;
    for (int round = 0; round < 40; ++round) {
        CpBoardBox lines[LINES];
        mt_board();
        one_pad("TP1", at(7.5, 7.5), "IN");
        for (size_t i = 0U; i < (size_t)LINES; ++i) {
            const int32_t x = (int32_t)(1U + random_number() % 11U) * MM;
            const int32_t y = (int32_t)(1U + random_number() % 11U) * MM;
            const int32_t length = (int32_t)(1U + random_number() % 3U) * MM;
            const bool across = (bool)(random_number() % 2U == 0U);
            const CpBoardBox line = {{x, y}, {across ? x + length : x, across ? y : y + length}};
            lines[i] = line;
            mt_track("F.Cu", line.min, line.max, 200 * UM, "GUARD");
        }
        CHECK(mt_open(), "open a random board");
        const uint32_t item = mt_obligation(CP_OBL_CRITICAL_GUARD_RING_GAPS, "S:=IN R:=GUARD",
                                            -1, 0);
        const bool enclosed = is_enclosed(lines, (size_t)LINES, 75 * CELLS + 75);
        CHECK(mt_judge(item)->state == (enclosed ? CP_OBL_PASS : CP_OBL_FAIL),
              "the ring is closed on the grid too");
        rings += enclosed ? 1 : 0;
    }
    CHECK(rings > 2 && rings < 38, "the boards have rings and gaps");
}

void test_measure_critical(void)
{
    test_reset_at_edge();
    test_cutout();
    test_kinds_of_copper();
    test_pad_at_edge();
    test_outside();
    test_edge_not_checked();
    test_subjects();
    test_spacing();
    test_spacing_none();
    test_fan_out();
    test_arc_fan_out();
    test_arc_part();
    test_branch();
    test_parallel_fan_out();
    test_teardrop();
    test_random_fan_out();
    test_layers();
    test_layers_of_two();
    test_layers_of_zones();
    test_ring();
    test_no_ring();
    test_ring_with_exit();
    test_ring_layers();
    test_ring_not_checked();
    test_two_rings();
    test_random_gaps();
    test_wide_ring();
    test_turned_rings();
    test_ring_beside_itself();
    test_random_double_rings();
    test_random_rings();
}
