#include "measure_testing.h"
#include <stdio.h>

/* Lengths that must match. Each routed length here was also measured with KiCad 10.0.9: with
 * a custom rule "length" and kicad-cli pcb drc. The nets go from pad to pad in the grid. */

/* The height of a through via on the test board: all layers with their copper. */
enum {
    VIA_HEIGHT = 1570 * UM
};

/* A part with one round pad of 1 mm. An angle or a second pad is not necessary here. */
static void pin(const char *name, CpBoardPoint at, const char *net)
{
    mt_add("(footprint \"T:P1\" (layer \"F.Cu\") (uuid %s) (at %.6f %.6f)\n"
           "(property \"Reference\" \"%s\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"1\" smd circle (at 0 0) (size 1 1) (layers \"F.Cu\" \"F.Mask\")\n"
           " (net \"%s\") (uuid %s_1)))\n",
           name, (double)at.x / 1e6, (double)at.y / 1e6, name, net, name);
}

/* A net from one pad to another one on a straight line. The number gives the names. */
static void wire(unsigned number, CpBoardPoint from, int32_t length)
{
    char name[16];
    char net[16];
    const CpBoardPoint to = {from.x + length, from.y};
    (void)snprintf(net, sizeof net, "D%u", number);
    (void)snprintf(name, sizeof name, "J%u", number);
    pin(name, from, net);
    (void)snprintf(name, sizeof name, "K%u", number);
    pin(name, to, net);
    mt_track("F.Cu", from, to, 200 * UM, net);
}

static CpBoardPoint at_um(int32_t x, int32_t y)
{
    const CpBoardPoint at = {x * UM, y * UM};
    return at;
}

static CpBoardPoint row(unsigned number)
{
    const CpBoardPoint at = {10 * MM, (int32_t)(number + 1U) * 5 * MM};
    return at;
}

/* ---- The spread of a group ---------------------------------------------------------- */

static void test_spread(void)
{
    mt_board();
    wire(0U, row(0U), 20 * MM);
    wire(1U, row(1U), 17500 * UM);
    wire(2U, row(2U), 19 * MM);
    mt_two_pads("C1", "100n", (CpBoardPoint){60 * MM, 60 * MM}, 0, "GND", "VDD");
    mt_two_pads("C2", "100n", (CpBoardPoint){70 * MM, 60 * MM}, 0, "GND", "VDD");
    CHECK(mt_open(), "open the group");
    /* The ground net is no member: it is not routed at all. */
    const uint32_t item = mt_obligation(CP_OBL_MATCHING_GROUP_SPREAD,
                                        "S:=D0 S:=D1 S:=D2 R:=GND", -1, 1 * MM);
    mt_expect(item, CP_OBL_FAIL, 2500 * UM, 0);
    CHECK(mt_judge(item)->measured.examined == 3U, "three nets");
    CHECK(mt_judge(item)->measured.skipped == 0U, "no net is left out");
    CHECK(mt_note_has(item, "D1 is 2.5 mm shorter than D0: 17.5 mm and 20 mm."), "the note");
    CHECK(mt_note_has(item, "The lengths are: D0 20 mm, D1 17.5 mm, D2 19 mm."), "all lengths");
    CHECK(mt_place_near(item, row(1U), 0), "the place is the first pad of the short net");
    CHECK(mt_fix(item)[0] == '\0', "no edit");
    /* The same net with a detour of 1.25 mm to the side and back: 20 mm. */
    mt_again();
    wire(0U, row(0U), 20 * MM);
    pin("J1", row(1U), "D1");
    const CpBoardPoint corners[] = {
        row(1U), {14 * MM, 10 * MM}, {14 * MM, 11250 * UM}, {20 * MM, 11250 * UM},
        {20 * MM, 10 * MM}, {27500 * UM, 10 * MM}};
    for (size_t i = 0U; i + 1U < sizeof corners / sizeof corners[0]; ++i) {
        mt_track("F.Cu", corners[i], corners[i + 1U], 200 * UM, "D1");
    }
    pin("K1", corners[5], "D1");
    wire(2U, row(2U), 19500 * UM);
    mt_two_pads("C1", "100n", (CpBoardPoint){60 * MM, 60 * MM}, 0, "GND", "VDD");
    CHECK(mt_open(), "open the corrected group");
    mt_expect(item, CP_OBL_PASS, 500 * UM, 0);
    CHECK(mt_note_has(item, "D2 is 0.5 mm shorter than D0"), "the next net is the shortest");
}

/* The error is that of both lengths, and that of the net with the largest one, in each order. */
static void test_errors(void)
{
    mt_board();
    wire(0U, row(0U), 20 * MM);
    wire(1U, row(1U), 18 * MM);
    /* A quarter of a circle is not exact. */
    pin("J2", row(2U), "D2");
    pin("K2", (CpBoardPoint){15 * MM, 20 * MM}, "D2");
    mt_add("(arc (start 10 15) (mid 13.535534 16.464466) (end 15 20) (width 0.2)"
           " (layer \"F.Cu\") (net \"D2\") (uuid curve))\n");
    CHECK(mt_open(), "open a net with an arc");
    static const char *const groups[] = {"S:=D0 S:=D1", "S:=D0 S:=D2", "S:=D2 S:=D0",
                                         "S:=D1 S:=D2 S:=D0"};
    int64_t errors[4] = {0, 0, 0, 0};
    for (size_t i = 0U; i < 4U; ++i) {
        const uint32_t item = mt_obligation(CP_OBL_MATCHING_GROUP_SPREAD, groups[i], -1, 1 * MM);
        errors[i] = mt_judge(item)->measured.error;
    }
    const uint32_t skew = mt_obligation(CP_OBL_MATCHING_PAIR_SKEW, groups[0], -1, 1 * MM);
    CHECK(errors[0] > 0 && errors[0] == mt_judge(skew)->measured.error, "two equal errors");
    CHECK(errors[1] > errors[0], "an arc has a larger error");
    CHECK(errors[1] == errors[2] && errors[1] == errors[3], "the order has no effect");
}

/* A net with two parts of 3 mm in its middle. The first ones of them are arcs. */
static void wire_with_arcs(int arcs)
{
    pin("J0", at_um(10000, 10000), "D0");
    pin("K0", at_um(40000, 10000), "D0");
    mt_track("F.Cu", at_um(10000, 10000), at_um(20000, 10000), 200 * UM, "D0");
    mt_track("F.Cu", at_um(26000, 10000), at_um(40000, 10000), 200 * UM, "D0");
    for (int i = 0; i < 2; ++i) {
        const int x = 20 + 3 * i;
        if (i < arcs) {
            mt_add("(arc (start %d 10) (mid %d.5 9) (end %d 10) (width 0.2) (layer \"F.Cu\")"
                   " (net \"D0\") (uuid curve%d))\n", x, x + 1, x + 3, i);
        } else {
            mt_track("F.Cu", at_um(x * 1000, 10000), at_um(x * 1000 + 3000, 10000), 200 * UM,
                     "D0");
        }
    }
}

/* The length of each arc adds 4 nm to the error: KiCad rounds its middle in its own way, and a
 * difference of 2 nm was found. */
static void test_error_of_arcs(void)
{
    int64_t errors[3] = {0, 0, 0};
    for (int arcs = 0; arcs < 3; ++arcs) {
        mt_board();
        wire_with_arcs(arcs);
        CHECK(mt_open(), "open a net with arcs");
        const uint32_t item = mt_obligation(CP_OBL_GENERAL_TRACE_LENGTH, "S:=D0", 0, 50 * MM);
        errors[arcs] = mt_judge(item)->measured.error;
    }
    CHECK(errors[1] == errors[0] + 4 && errors[2] == errors[0] + 8, "each arc has an error");
}

/* The nets of a part object are members too. Two nets of equal length have no difference. */
static void test_spread_of_a_part(void)
{
    mt_board();
    mt_two_pads("R1", "33", (CpBoardPoint){40 * MM, 20 * MM}, 90, "A", "B");
    pin("J1", (CpBoardPoint){30 * MM, 19200 * UM}, "B");
    pin("J2", (CpBoardPoint){30 * MM, 20800 * UM}, "A");
    mt_track("F.Cu", (CpBoardPoint){30 * MM, 19200 * UM}, (CpBoardPoint){40 * MM, 19200 * UM},
             200 * UM, "B");
    mt_track("F.Cu", (CpBoardPoint){30 * MM, 20800 * UM}, (CpBoardPoint){40 * MM, 20800 * UM},
             200 * UM, "A");
    CHECK(mt_open(), "open a part");
    const uint32_t item = mt_obligation(CP_OBL_MATCHING_GROUP_SPREAD, "S:R1", -1, 1 * MM);
    mt_expect(item, CP_OBL_PASS, 0, 0);
    CHECK(mt_judge(item)->measured.examined == 2U, "the two nets of the part");
    CHECK(mt_note_has(item, "All nets have the same length."), "the note of equal nets");
}

/* The result stays open without two nets that are completely routed. */
static void test_spread_open(void)
{
    mt_board();
    wire(0U, row(0U), 20 * MM);
    wire(1U, row(1U), 18 * MM);
    pin("J2", row(2U), "D2");
    pin("K2", (CpBoardPoint){30 * MM, 15 * MM}, "D2");
    CHECK(mt_open(), "open a net without a trace");
    const uint32_t three = mt_obligation(CP_OBL_MATCHING_GROUP_SPREAD, "S:=D0 S:=D1 S:=D2", -1,
                                         5 * MM);
    CHECK(mt_judge(three)->state == CP_OBL_NOT_CHECKED, "the third length is not known");
    CHECK(mt_judge(three)->measured.incomplete, "the check is incomplete");
    CHECK(mt_judge(three)->measured.examined == 2U && mt_judge(three)->measured.skipped == 1U,
          "one net is left out");
    CHECK(mt_judge(three)->measured.low == 2 * MM, "the two others have a difference");
    CHECK(mt_note_has(three, "D2 is not completely routed."), "the note names the net");
    const uint32_t one = mt_obligation(CP_OBL_MATCHING_GROUP_SPREAD, "S:=D0", -1, 5 * MM);
    CHECK(mt_judge(one)->state == CP_OBL_NOT_CHECKED, "one net has no difference");
    CHECK(!mt_judge(one)->measured.has_value, "no value");
    CHECK(mt_note_has(one, "The check needs two nets that it can compare."), "the reason");
    const uint32_t missing = mt_obligation(CP_OBL_MATCHING_GROUP_SPREAD, "S:=D0 S:=D1 S:=D9", -1,
                                           5 * MM);
    CHECK(mt_judge(missing)->measured.object_missing, "a net that is not on the board");
    CHECK(mt_judge(missing)->state == CP_OBL_NOT_CHECKED, "no result without the net");
    /* A net can be in the file without an object. */
    mt_again();
    mt_add("(net 1 \"EMPTY\")\n");
    wire(0U, row(0U), 20 * MM);
    wire(1U, row(1U), 18 * MM);
    CHECK(mt_open(), "open a net without copper");
    const uint32_t empty = mt_obligation(CP_OBL_MATCHING_GROUP_SPREAD, "S:=D0 S:=D1 S:=EMPTY", -1,
                                         5 * MM);
    CHECK(mt_judge(empty)->state == CP_OBL_NOT_CHECKED && mt_judge(empty)->measured.object_missing,
          "no object to measure");
    /* A pad without a net has no length. */
    mt_again();
    mt_two_pads("R1", "33", (CpBoardPoint){40 * MM, 20 * MM}, 0, "", "");
    CHECK(mt_open(), "open pads without a net");
    const uint32_t none = mt_obligation(CP_OBL_MATCHING_GROUP_SPREAD, "S:R1.1 S:R1.2", -1, 5 * MM);
    CHECK(mt_judge(none)->state == CP_OBL_NOT_CHECKED, "no net");
}

/* A net that changes to the bottom and back: two vias. */
static void wire_with_vias(unsigned number, CpBoardPoint from)
{
    char name[16];
    char net[16];
    const CpBoardPoint in = {from.x + 5 * MM, from.y};
    const CpBoardPoint out = {from.x + 15 * MM, from.y};
    const CpBoardPoint to = {from.x + 20 * MM, from.y};
    (void)snprintf(net, sizeof net, "D%u", number);
    (void)snprintf(name, sizeof name, "J%u", number);
    pin(name, from, net);
    (void)snprintf(name, sizeof name, "K%u", number);
    pin(name, to, net);
    mt_track("F.Cu", from, in, 200 * UM, net);
    mt_via("in", in, net);
    mt_track("B.Cu", in, out, 200 * UM, net);
    mt_via("out", out, net);
    mt_track("F.Cu", out, to, 200 * UM, net);
}

/* The project setting for the height of the vias changes the result, or leaves it open. */
static void test_heights(void)
{
    mt_board();
    wire(0U, row(0U), 20 * MM);
    wire_with_vias(1U, row(1U));
    wire(2U, row(2U), 20 * MM);
    CHECK(mt_open(), "open the board with vias");
    const uint32_t spread = mt_obligation(CP_OBL_MATCHING_GROUP_SPREAD, "S:=D0 S:=D1", -1, 1 * MM);
    const uint32_t skew = mt_obligation(CP_OBL_MATCHING_PAIR_SKEW, "S:=D0 S:=D1", -1, 1 * MM);
    const uint32_t flat = mt_obligation(CP_OBL_MATCHING_GROUP_SPREAD, "S:=D0 S:=D2", -1, 1 * MM);
    mt_expect(spread, CP_OBL_FAIL, 2 * VIA_HEIGHT, 0);
    mt_expect(skew, CP_OBL_FAIL, 2 * VIA_HEIGHT, 0);
    mt_expect(flat, CP_OBL_PASS, 0, 0);
    mt_heights(CP_MEASURE_HEIGHTS_IGNORE);
    mt_again();
    wire(0U, row(0U), 20 * MM);
    wire_with_vias(1U, row(1U));
    wire(2U, row(2U), 20 * MM);
    CHECK(mt_open(), "the same board without the height");
    mt_expect(spread, CP_OBL_PASS, 0, 0);
    mt_expect(skew, CP_OBL_PASS, 0, 0);
    mt_expect(flat, CP_OBL_PASS, 0, 0);
    mt_heights(CP_MEASURE_HEIGHTS_UNKNOWN);
    mt_again();
    wire(0U, row(0U), 20 * MM);
    wire_with_vias(1U, row(1U));
    wire(2U, row(2U), 20 * MM);
    CHECK(mt_open(), "the same board without a known setting");
    CHECK(mt_judge(spread)->state == CP_OBL_NOT_CHECKED, "the setting changes the result");
    CHECK(!mt_judge(spread)->measured.has_value, "no value that can be a wrong violation");
    CHECK(mt_note_has(spread, "must say if the height of the vias counts"), "the reason");
    CHECK(mt_judge(skew)->state == CP_OBL_NOT_CHECKED, "the setting changes the skew");
    mt_expect(flat, CP_OBL_PASS, 0, 0);
}

/* ---- The skew of a pair ---------------------------------------------------------------- */

static void test_skew(void)
{
    mt_board();
    wire(0U, row(0U), 20 * MM);
    wire(1U, row(1U), 19900 * UM);
    CHECK(mt_open(), "open the pair");
    const uint32_t item = mt_obligation(CP_OBL_MATCHING_PAIR_SKEW, "S:=D0 S:=D1", -1, 50 * UM);
    mt_expect(item, CP_OBL_FAIL, 100 * UM, 0);
    CHECK(mt_note_has(item, "D1 is 0.1 mm shorter than D0: 19.9 mm and 20 mm."), "the note");
    CHECK(mt_place_near(item, row(1U), 0), "the place is the short line");
    mt_again();
    wire(0U, row(0U), 19900 * UM);
    wire(1U, row(1U), 19940 * UM);
    CHECK(mt_open(), "open the corrected pair");
    mt_expect(item, CP_OBL_PASS, 40 * UM, 0);
    CHECK(mt_note_has(item, "D0 is 0.04 mm shorter than D1"), "the other line is shorter");
}

/* A pair with a resistor in series in each line: the lengths of a line are added. */
static void ranked(int32_t last)
{
    wire(0U, row(0U), 10 * MM);
    wire(1U, row(1U), 10 * MM);
    wire(2U, row(2U), 5 * MM);
    wire(3U, row(3U), last);
}

static void test_skew_of_ranks(void)
{
    mt_board();
    ranked(5300 * UM);
    CHECK(mt_open(), "open the pair with four nets");
    const uint32_t item = mt_obligation(CP_OBL_MATCHING_PAIR_SKEW, "S1:=D0 S2:=D1 S1:=D2 S2:=D3",
                                        -1, 100 * UM);
    mt_expect(item, CP_OBL_FAIL, 300 * UM, 0);
    CHECK(mt_note_has(item, "The line of D0 is 0.3 mm shorter than D1: 15 mm and 15.3 mm."),
          "the sum of each line");
    CHECK(mt_judge(item)->measured.examined == 4U, "four nets");
    /* A net with another role is no line. */
    const uint32_t other = mt_obligation(CP_OBL_MATCHING_PAIR_SKEW, "S:=D0 S:=D3 V:=D1", -1,
                                         MM);
    mt_expect(other, CP_OBL_FAIL, 4700 * UM, 0);
    const uint32_t one = mt_obligation(CP_OBL_MATCHING_PAIR_SKEW, "S:=D0", -1, 100 * UM);
    CHECK(mt_judge(one)->state == CP_OBL_NOT_CHECKED, "one line is no pair");
    CHECK(mt_note_has(one, "The check needs the nets of two lines."), "the reason");
    mt_again();
    ranked(5 * MM);
    CHECK(mt_open(), "open equal lines");
    mt_expect(item, CP_OBL_PASS, 0, 0);
    CHECK(mt_note_has(item, "Both lines have the same length."), "the note of equal lines");
}

/* Without the height of the vias, all nets of a line are added in the same way. */
static void test_ranks_without_height(void)
{
    mt_board();
    mt_heights(CP_MEASURE_HEIGHTS_IGNORE);
    ranked(5300 * UM);
    CHECK(mt_open(), "open the pair without the height");
    const uint32_t item = mt_obligation(CP_OBL_MATCHING_PAIR_SKEW, "S1:=D0 S2:=D1 S1:=D2 S2:=D3",
                                        -1, 100 * UM);
    mt_expect(item, CP_OBL_FAIL, 300 * UM, 0);
    CHECK(mt_note_has(item, "15 mm and 15.3 mm."), "the sums");
}

/* A part of a line that is not routed leaves the skew open. */
static void test_skew_open(void)
{
    mt_board();
    wire(0U, row(0U), 10 * MM);
    pin("J1", row(1U), "D1");
    pin("K1", (CpBoardPoint){20 * MM, 10 * MM}, "D1");
    mt_track("F.Cu", row(1U), (CpBoardPoint){18 * MM, 10 * MM}, 200 * UM, "D1");
    CHECK(mt_open(), "open a pair with a gap in a line");
    const uint32_t item = mt_obligation(CP_OBL_MATCHING_PAIR_SKEW, "S:=D0 S:=D1", -1, 5 * MM);
    CHECK(mt_judge(item)->state == CP_OBL_NOT_CHECKED, "no result");
    CHECK(!mt_judge(item)->measured.has_value, "no value");
    CHECK(mt_judge(item)->measured.skipped == 1U, "one line is left out");
    mt_again();
    pin("J0", row(0U), "D0");
    pin("K0", (CpBoardPoint){20 * MM, 5 * MM}, "D0");
    mt_track("F.Cu", row(0U), (CpBoardPoint){18 * MM, 5 * MM}, 200 * UM, "D0");
    wire(1U, row(1U), 10 * MM);
    CHECK(mt_open(), "open a gap in the first line");
    const uint32_t other = mt_obligation(CP_OBL_MATCHING_PAIR_SKEW, "S:=D0 S:=D1", -1, 5 * MM);
    CHECK(mt_judge(other)->state == CP_OBL_NOT_CHECKED && !mt_judge(other)->measured.has_value,
          "the open line is the first one");
}

/* ---- Vias and layers ------------------------------------------------------------------------ */

/* A pin through the board: the net changes its layer in the plated hole. */
static void hole(const char *name, CpBoardPoint at, const char *type, const char *net)
{
    mt_add("(footprint \"T:H1\" (layer \"F.Cu\") (uuid %s) (at %.6f %.6f)\n"
           "(property \"Reference\" \"%s\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"1\" %s circle (at 0 0) (size 1.6 1.6) (drill 0.8)\n"
           " (layers \"*.Cu\" \"*.Mask\") (net \"%s\") (uuid %s_1)))\n",
           name, (double)at.x / 1e6, (double)at.y / 1e6, name, type, net, name);
}

static void vias_board(bool corrected)
{
    const CpBoardPoint middle = {40 * MM, 15 * MM};
    const CpBoardPoint end = {50 * MM, 15 * MM};
    wire(0U, row(0U), 20 * MM);
    wire_with_vias(1U, row(1U));
    /* D2 goes through a pin with a trace on the top and one on an inner layer or the top. */
    pin("J2", row(2U), "D2");
    hole("K2", middle, "thru_hole", "D2");
    hole("L2", end, "thru_hole", "D2");
    mt_track("F.Cu", row(2U), middle, 200 * UM, "D2");
    mt_track(corrected ? "F.Cu" : "In1.Cu", middle, end, 200 * UM, "D2");
    CHECK(mt_open(), "open the board with vias");
}

/* Two traces on two layers end in a pad with a plated hole. */
static void two_layers(void)
{
    const CpBoardPoint middle = {20 * MM, 20 * MM};
    wire(0U, row(0U), 20 * MM);
    pin("J3", (CpBoardPoint){10 * MM, 20 * MM}, "D3");
    pin("K3", (CpBoardPoint){30 * MM, 20 * MM}, "D3");
    mt_add("(footprint \"T:H1\" (layer \"F.Cu\") (uuid H3) (at 20 20)\n"
           "(property \"Reference\" \"H3\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"1\" thru_hole circle (at 0 0) (size 1.6 1.6) (drill 0.8)\n"
           " (layers \"*.Cu\" \"*.Mask\") (net \"D3\") (uuid H3_1)))\n");
    mt_track("F.Cu", (CpBoardPoint){10 * MM, 20 * MM}, middle, 200 * UM, "D3");
    mt_track("B.Cu", middle, (CpBoardPoint){28 * MM, 20 * MM}, 200 * UM, "D3");
    mt_via("up", (CpBoardPoint){28 * MM, 20 * MM}, "D3");
    mt_track("F.Cu", (CpBoardPoint){28 * MM, 20 * MM}, (CpBoardPoint){30 * MM, 20 * MM},
             200 * UM, "D3");
}

/* KiCad 10.0.9 does not count a pin with a plated hole as a via, also if the net changes its layer
 * there. */
static void test_vias_of_pads(void)
{
    mt_board();
    two_layers();
    CHECK(mt_open(), "open a pin with a hole");
    const uint32_t item = mt_obligation(CP_OBL_MATCHING_VIA_DIFFERENCE, "S:=D0 S:=D3", -1, 0);
    mt_expect(item, CP_OBL_FAIL, 1 * CP_OBL_SCALE, 0);
    CHECK(mt_note_has(item, "D3 has 1 via, and D0 has 0 vias."), "the note");
    const uint32_t count = mt_obligation(CP_OBL_GENERAL_VIA_COUNT, "S:=D3", -1, 1 * CP_OBL_SCALE);
    mt_expect(count, CP_OBL_PASS, 1 * CP_OBL_SCALE, 0);
}

static void test_vias(void)
{
    mt_board();
    vias_board(false);
    const uint32_t item = mt_obligation(CP_OBL_MATCHING_VIA_DIFFERENCE, "S:=D0 S:=D1 S:=D2", -1, 0);
    mt_expect(item, CP_OBL_FAIL, 2 * CP_OBL_SCALE, 0);
    CHECK(mt_note_has(item, "D1 has 2 vias, and D0 has 0 vias."), "the note");
    CHECK(mt_place_near(item, row(1U), 0), "the net with the most vias");
    /* The plated holes of K2 and L2 are no vias. */
    const uint32_t pins = mt_obligation(CP_OBL_MATCHING_VIA_DIFFERENCE, "S:=D0 S:=D2", -1, 0);
    mt_expect(pins, CP_OBL_PASS, 0, 0);
    const uint32_t layers = mt_obligation(CP_OBL_MATCHING_LAYERS, "S:=D0 S:=D1 S:=D2", -1,
                                          2 * CP_OBL_SCALE);
    CHECK(mt_judge(layers)->state == CP_OBL_FAIL, "three layers");
    mt_expect(layers, CP_OBL_FAIL, 3 * CP_OBL_SCALE, 0);
    CHECK(mt_note_has(layers, "The traces use 3 copper layers: F.Cu, In1.Cu, B.Cu."), "the note");
    mt_again();
    vias_board(true);
    mt_expect(pins, CP_OBL_PASS, 0, 0);
    mt_expect(layers, CP_OBL_PASS, 2 * CP_OBL_SCALE, 0);
    const uint32_t one = mt_obligation(CP_OBL_MATCHING_VIA_DIFFERENCE, "S:=D0", -1, 0);
    CHECK(mt_judge(one)->state == CP_OBL_NOT_CHECKED, "one net has no difference");
}

/* Filled copper of a net is a wide trace, so its layer counts. */
static void test_layers_of_copper(void)
{
    mt_board();
    wire(0U, row(0U), 20 * MM);
    mt_plane("D0", "B.Cu", (CpBoardBox){{9 * MM, 4 * MM}, {15 * MM, 6 * MM}}, NULL, 0U);
    pin("J1", row(1U), "D1");
    pin("K1", row(2U), "D1");
    CHECK(mt_open(), "open a net with a zone");
    const uint32_t item = mt_obligation(CP_OBL_MATCHING_LAYERS, "S:=D0", -1, CP_OBL_SCALE);
    /* The zone does not touch the trace: it is copper of the net that nothing connects. */
    mt_expect(item, CP_OBL_FAIL, 2 * CP_OBL_SCALE, 0);
    const uint32_t length = mt_obligation(CP_OBL_MATCHING_GROUP_SPREAD, "S:=D0 S:=D1", -1, MM);
    CHECK(mt_judge(length)->state == CP_OBL_NOT_CHECKED, "D1 has no trace");
    CHECK(mt_note_has(length, "The length of D0 does not include its zones and shapes."),
          "the zone is not in the length");
    const uint32_t open = mt_obligation(CP_OBL_MATCHING_LAYERS, "S:=D1", -1, CP_OBL_SCALE);
    CHECK(mt_judge(open)->state == CP_OBL_NOT_CHECKED, "no net with a trace");
    CHECK(!mt_judge(open)->measured.has_value, "no number of layers");
    /* The number of layers of a net is final only when it is completely routed. */
    mt_again();
    wire(0U, row(0U), 20 * MM);
    pin("J1", row(1U), "D1");
    pin("K1", row(2U), "D1");
    mt_track("B.Cu", row(1U), (CpBoardPoint){12 * MM, 10 * MM}, 200 * UM, "D1");
    CHECK(mt_open(), "open a net with a trace on the bottom that is not complete");
    const uint32_t both = mt_obligation(CP_OBL_MATCHING_LAYERS, "S:=D0 S:=D1", -1, CP_OBL_SCALE);
    CHECK(mt_judge(both)->state == CP_OBL_NOT_CHECKED && mt_judge(both)->measured.low
              == CP_OBL_SCALE, "only the layer of the complete net");
}

void test_measure_matching(void)
{
    test_spread();
    test_errors();
    test_error_of_arcs();
    test_spread_of_a_part();
    test_spread_open();
    test_heights();
    test_skew();
    test_skew_of_ranks();
    test_ranks_without_height();
    test_skew_open();
    test_vias();
    test_vias_of_pads();
    test_layers_of_copper();
}
