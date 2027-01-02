#include "test_measure_protection.h"
#include <stdlib.h>
#include <string.h>

/* Protection parts and filters.
 *
 * Most boards have the same line. J1.1 is at (10, 40) and U1.1 is at (50, 40), each with a pad
 * of 1 mm x 1 mm. The line goes straight between them. The protection part D1 has its pad 1 up
 * and its pad 2 down: they are 0.9 mm wide and 0.8 mm high. */

/* The part is on a branch of 6 mm (acceptance O6). */
static void far_board(void)
{
    tp_ends();
    tp_ground_plane();
    tp_protection(tp_at(15 * MM, 47200 * UM));
    mt_track("F.Cu", tp_at(10 * MM, 40 * MM), tp_at(50 * MM, 40 * MM), 300 * UM, "LINE");
    mt_track("F.Cu", tp_at(15 * MM, 40 * MM), tp_at(15 * MM, 46400 * UM), 300 * UM, "LINE");
}

/* The line goes across the pad. */
static void good_board(void)
{
    tp_ends();
    tp_ground_plane();
    tp_protection(tp_at(15 * MM, 40800 * UM));
    mt_track("F.Cu", tp_at(10 * MM, 40 * MM), tp_at(50 * MM, 40 * MM), 300 * UM, "LINE");
}

/* The place of the new via of a fix. */
static CpBoardPoint fix_via(uint32_t item)
{
    static const char x[] = "\"x_nm\":";
    static const char y[] = "\"y_nm\":";
    const char *via = strstr(mt_fix(item), "\"type\":\"via\"");
    const char *first = via != NULL ? strstr(via, x) : NULL;
    const char *second = via != NULL ? strstr(via, y) : NULL;
    CpBoardPoint found = {0, 0};
    CHECK(first != NULL && second != NULL, "the fix has a via");
    if (first != NULL && second != NULL) {
        found.x = (int32_t)strtol(first + sizeof x - 1U, NULL, 10);
        found.y = (int32_t)strtol(second + sizeof y - 1U, NULL, 10);
    }
    return found;
}

typedef struct {
    uint32_t distance;
    uint32_t order;
    uint32_t branch;
    uint32_t width;
    uint32_t ground;
} Set;

static Set all_rules(void)
{
    Set all;
    all.distance = mt_obligation(CP_OBL_PROTECTION_CONNECTOR_DISTANCE, "S:D1.1 V:J1.1", -1,
                                 15 * MM);
    all.order = mt_obligation(CP_OBL_PROTECTION_PATH_ORDER, "S:D1.1 V:J1.1", -1, 0);
    all.branch = mt_obligation(CP_OBL_PROTECTION_SIDE_BRANCH, "S:D1.1 V:J1.1", -1, 1 * MM);
    all.width = mt_obligation(CP_OBL_PROTECTION_TRACE_WIDTH, "S:D1.1 V:J1.1", 300 * UM, -1);
    all.ground = mt_obligation(CP_OBL_PROTECTION_GROUND_VIA_DISTANCE, "S:D1.2 R:=GND", -1,
                               2 * MM);
    return all;
}

static void test_side_branch(void)
{
    mt_board();
    far_board();
    CHECK(mt_open(), "open the board");
    const Set all = all_rules();
    /* The way goes from (10.5, 40.15) to the corner (14.85, 40.15) and to y = 46. */
    mt_expect(all.distance, CP_OBL_PASS, 10200 * UM, 5 * UM);
    const int64_t error = mt_judge(all.distance)->measured.error;
    CHECK(error >= 1 * UM && error < 50 * UM, "the error of the way");
    mt_expect(all.order, CP_OBL_PASS, 0, 0);
    /* From the middle of the line at y = 40 to the pad at y = 46. */
    mt_expect(all.branch, CP_OBL_FAIL, 6 * MM, 5 * UM);
    CHECK(mt_place_near(all.branch, tp_at(15 * MM, 40 * MM), 400 * UM), "the start of the branch");
    CHECK(mt_note_has(all.branch, "beside the path from J1.1 to U1.1."), "the path in the note");
    mt_expect(all.width, CP_OBL_PASS, 300 * UM, 0);
    /* 1.5 mm between the middles, without 0.4 mm of the pad and 0.3 mm of the via. */
    mt_expect(all.ground, CP_OBL_PASS, 800 * UM, 2 * UM);
    mt_again();
    good_board();
    CHECK(mt_open(), "open the corrected board");
    mt_expect(all.distance, CP_OBL_PASS, 4050 * UM, 5 * UM);
    mt_expect(all.order, CP_OBL_PASS, 0, 0);
    mt_expect(all.branch, CP_OBL_PASS, 0, 0);
    mt_expect(all.width, CP_OBL_PASS, 300 * UM, 0);
    /* 1.5 mm between the middles, without 0.4 mm of the pad and 0.3 mm of the via. */
    mt_expect(all.ground, CP_OBL_PASS, 800 * UM, 2 * UM);
}

/* The fix puts D1 on the line beside the connector, with a new ground via. All rules then
 * pass, and the old branch has no effect. */
static void test_place(void)
{
    CpBoardPoint to = {0, 0};
    mt_board();
    far_board();
    CHECK(mt_open(), "open the board");
    Set all = all_rules();
    const uint32_t near = mt_obligation(CP_OBL_PROTECTION_CONNECTOR_DISTANCE, "S:D1.1 V:J1.1",
                                        -1, 3 * MM);
    mt_expect(near, CP_OBL_FAIL, 10200 * UM, 5 * UM);
    CHECK(mt_fix_move(all.branch, "D1", &to) && mt_predicted(all.branch) == 0, "a new place");
    CHECK(to.y == 40800 * UM && to.x < 13 * MM, "the pad is on the line");
    CHECK(mt_fix_move(near, "D1", &to), "a new place near the connector");
    const int64_t predicted = mt_predicted(near);
    const CpBoardPoint via = fix_via(near);
    mt_again();
    tp_ends();
    tp_ground_plane();
    mt_track("F.Cu", tp_at(10 * MM, 40 * MM), tp_at(50 * MM, 40 * MM), 300 * UM, "LINE");
    mt_track("F.Cu", tp_at(15 * MM, 40 * MM), tp_at(15 * MM, 46400 * UM), 300 * UM, "LINE");
    mt_two_pads("D1", "TVS", to, 270, "LINE", "GND");
    mt_via("G1", via, "GND");
    mt_track("F.Cu", tp_at(to.x, to.y + 800 * UM), via, 500 * UM, "GND");
    CHECK(mt_open(), "open the board with the edits");
    mt_expect(near, CP_OBL_PASS, predicted, 25 * UM);
    /* From the pad of J1 to the pad of D1 in a straight line. */
    mt_expect(near, CP_OBL_PASS, (int64_t)to.x - 450 * UM - 10500 * UM, 5 * UM);
    mt_expect(all.distance, CP_OBL_PASS, predicted, 25 * UM);
    mt_expect(all.order, CP_OBL_PASS, 0, 0);
    mt_expect(all.branch, CP_OBL_PASS, 0, 0);
    mt_expect(all.width, CP_OBL_PASS, 300 * UM, 0);
    mt_expect(all.ground, CP_OBL_PASS, 250 * UM, 2 * UM);
}

/* The new way has an error, so the fix needs a limit that is a little larger than its value. */
static void test_place_at_limit(void)
{
    static const int64_t more[] = {1 * MM, 60 * UM, 5 * UM};
    int64_t predicted = 0;
    for (size_t i = 0U; i < 3U; ++i) {
        mt_board();
        far_board();
        CHECK(mt_open(), "open the board");
        const uint32_t item = mt_obligation(CP_OBL_PROTECTION_CONNECTOR_DISTANCE, "S:D1.1 V:J1.1",
                                            -1, predicted + more[i]);
        CHECK(mt_judge(item)->state == CP_OBL_FAIL, "the part is too far");
        CHECK((mt_fix(item)[0] != '\0') == (i < 2U), "a fix that meets the limit");
        predicted = i == 0U ? mt_predicted(item) : predicted;
        if (i < 2U) {
            CHECK(mt_open_fixed(item), "open the board with the edits");
            mt_expect(item, CP_OBL_PASS, predicted, 25 * UM);
        }
    }
}

/* ---- Order and connector ------------------------------------------------------------ */

static void line_track(int64_t x1, int64_t x2)
{
    mt_track("F.Cu", tp_at(x1, 40 * MM), tp_at(x2, 40 * MM), 300 * UM, "LINE");
}

/* The line comes to U1 first and to D1 only then. U2 is behind D1. */
static void test_wrong_order(void)
{
    mt_board();
    tp_ends();
    tp_ground_plane();
    tp_protection(tp_at(60 * MM, 40800 * UM));
    tp_two_pins("U2", tp_at(70 * MM, 40 * MM), "LINE");
    line_track(10 * MM, 70 * MM);
    CHECK(mt_open(), "open the board");
    Set all = all_rules();
    mt_expect(all.order, CP_OBL_FAIL, 1 * MM, 0);
    CHECK(mt_judge(all.order)->measured.examined == 2U, "two pins of a circuit");
    CHECK(mt_place_near(all.order, tp_at(50 * MM, 40 * MM), 0), "the pin of U1");
    CHECK(mt_note_has(all.order, "The path from J1.1 comes to U1.1 before the protection part."),
          "the pins in the note");
    /* From J1 at 10.5 to D1 at 59.55. */
    mt_expect(all.distance, CP_OBL_FAIL, 49050 * UM, 25 * UM);
    /* The path to U1 ends at 49.5, and the pad of D1 starts at 59.55. */
    mt_expect(all.branch, CP_OBL_FAIL, 10050 * UM, 25 * UM);
    CHECK(mt_note_has(all.branch, "to U1.1."), "the longest branch is that of U1");
    CpBoardPoint to = {0, 0};
    CHECK(mt_fix_move(all.order, "D1", &to) && to.x < 13 * MM && to.y == 40800 * UM,
          "a place before U1");
    /* A new part on the line, which the obligation does not name. */
    mt_again();
    tp_ends();
    tp_ground_plane();
    tp_protection(tp_at(60 * MM, 40800 * UM));
    tp_two_pins("U2", tp_at(70 * MM, 40 * MM), "LINE");
    tp_two_pins("U3", tp_at(30 * MM, 40 * MM), "LINE");
    line_track(10 * MM, 70 * MM);
    CHECK(mt_open(), "open the board with U3");
    mt_expect(all.order, CP_OBL_FAIL, 2 * MM, 0);
}

/* Parts beside the line are no circuit: a capacitor to ground, a test point with one pad and a
 * second connector. */
static void test_no_circuit(void)
{
    mt_board();
    tp_two_pins("J1", tp_at(10 * MM, 40 * MM), "LINE");
    tp_two_pins("J2", tp_at(20 * MM, 40 * MM), "LINE");
    mt_two_pads("C1", "1u", tp_at(15 * MM, 40800 * UM), 270, "LINE", "GND");
    tp_part("TP1", tp_at(25 * MM, 40 * MM));
    tp_pad("TP1", 1, 0.0, "LINE");
    mt_add(")\n");
    tp_ground_plane();
    tp_protection(tp_at(30 * MM, 40800 * UM));
    line_track(10 * MM, 30 * MM);
    CHECK(mt_open(), "open the board");
    const Set all = all_rules();
    mt_expect_reason(all.order, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NOTHING_EXAMINED);
    mt_expect_reason(all.branch, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NOTHING_EXAMINED);
    mt_expect(all.distance, CP_OBL_FAIL, 19050 * UM, 25 * UM);
    /* A microphone from the line to ground is a circuit. */
    mt_again();
    tp_two_pins("J1", tp_at(10 * MM, 40 * MM), "LINE");
    mt_two_pads("MK1", "mic", tp_at(15 * MM, 40800 * UM), 270, "LINE", "GND");
    tp_ground_plane();
    tp_protection(tp_at(30 * MM, 40800 * UM));
    line_track(10 * MM, 30 * MM);
    CHECK(mt_open(), "open the board with the microphone");
    mt_expect(all.order, CP_OBL_FAIL, 1 * MM, 0);
}

/* A fuse is between the connector and the line. */
static void test_series_part(void)
{
    mt_board();
    tp_ground_plane();
    tp_two_pins("J1", tp_at(10 * MM, 40 * MM), "VIN");
    mt_two_pads("F1", "1A", tp_at(20 * MM, 40 * MM), 0, "VIN", "LINE");
    tp_two_pins("U1", tp_at(50 * MM, 40 * MM), "LINE");
    tp_protection(tp_at(30 * MM, 40800 * UM));
    mt_track("F.Cu", tp_at(10 * MM, 40 * MM), tp_at(19200 * UM, 40 * MM), 200 * UM, "VIN");
    line_track(20800 * UM, 50 * MM);
    CHECK(mt_open(), "open the board");
    const Set all = all_rules();
    const uint32_t thin = mt_obligation(CP_OBL_PROTECTION_TRACE_WIDTH, "S:D1.1 V:J1.1",
                                        300 * UM, -1);
    /* J1 ends at 10.5 and F1 goes from 18.8 to 21.2. D1 starts at 29.55. */
    mt_expect(all.distance, CP_OBL_FAIL, 19050 * UM, 40 * UM);
    mt_expect(all.order, CP_OBL_PASS, 0, 0);
    mt_expect(all.branch, CP_OBL_PASS, 0, 0);
    mt_expect(thin, CP_OBL_FAIL, 200 * UM, 0);
    CHECK(mt_note_has(thin, "The copper from J1.1 to F1.1 is 0.2 mm wide"), "the thin part");
    /* A part with three nets is not in series. */
    mt_again();
    tp_ground_plane();
    tp_two_pins("J1", tp_at(10 * MM, 40 * MM), "VIN");
    tp_part("U2", tp_at(20 * MM, 40 * MM));
    tp_pad("U2", 1, -5.0, "VIN");
    tp_pad("U2", 2, 0.0, "OTHER");
    tp_pad("U2", 3, 5.0, "MORE");
    mt_add(")\n");
    tp_two_pins("U1", tp_at(50 * MM, 40 * MM), "LINE");
    tp_protection(tp_at(30 * MM, 40800 * UM));
    line_track(20 * MM, 50 * MM);
    CHECK(mt_open(), "open the board without a way");
    mt_expect(all.distance, CP_OBL_FAIL, 19050 * UM, 2);
    CHECK(mt_judge(all.distance)->measured.incomplete, "no route");
    CHECK(mt_note_has(all.distance, "D1.1 is 19.05 mm in a straight line from J1.1."),
          "the straight distance");
    mt_expect_reason(all.branch, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NOTHING_EXAMINED);
}

/* The same fuse with a via in the middle of one pad or of the two, and the trace on the other side of the board. The two
 * edges of the pad are equally near to the via. The way across the fuse starts at the via, so all is one straight line. */
static void test_via_in_series_pad(void)
{
    static const char *const labels[4] = {"no via", "a via in the first pad", "a via in the second pad", "a via in each pad"};
    for (unsigned form = 0U; form < 8U; ++form) {
        const bool first = (bool)((form & 1U) != 0U);
        const bool second = (bool)((form & 2U) != 0U);
        const bool plane = (bool)((form & 4U) != 0U); /* Other copper of the net changes the mesh, and not the way. */
        mt_board();
        tp_two_pins("J1", tp_at(10 * MM, 40 * MM), "VIN");
        mt_two_pads("F1", "1A", tp_at(20 * MM, 40 * MM), 0, "VIN", "LINE");
        tp_two_pins("U1", tp_at(50 * MM, 40 * MM), "LINE");
        tp_protection(tp_at(30 * MM, 40800 * UM));
        mt_track("F.Cu", tp_at(10 * MM, 40 * MM), tp_at((first ? 14000 : 19200) * UM, 40 * MM), 200 * UM, "VIN");
        if (first) {
            mt_via("A1", tp_at(14 * MM, 40 * MM), "VIN");
            mt_track("B.Cu", tp_at(14 * MM, 40 * MM), tp_at(19200 * UM, 40 * MM), 200 * UM, "VIN");
            mt_via("A2", tp_at(19200 * UM, 40 * MM), "VIN");
        }
        line_track((second ? 25000 : 20800) * UM, 50 * MM);
        if (second) {
            mt_via("B1", tp_at(25 * MM, 40 * MM), "LINE");
            mt_track("B.Cu", tp_at(20800 * UM, 40 * MM), tp_at(25 * MM, 40 * MM), 200 * UM, "LINE");
            mt_via("B2", tp_at(20800 * UM, 40 * MM), "LINE");
        }
        if (plane) {
            mt_plane("VIN", "F.Cu", (CpBoardBox){tp_at(9 * MM, 36 * MM), tp_at(13 * MM, 44 * MM)}, NULL, 0U);
            mt_plane("LINE", "F.Cu", (CpBoardBox){tp_at(26 * MM, 36 * MM), tp_at(28 * MM, 44 * MM)}, NULL, 0U);
        }
        CHECK(mt_open(), labels[form % 4U]);
        const Set all = all_rules();
        /* J1 ends at 10.5 and D1 starts at 29.55. Two vias also have two times the height between the outer layers. */
        const int64_t height = (int64_t)3070 * UM * ((first ? 1 : 0) + (second ? 1 : 0));
        mt_expect(all.distance, CP_OBL_FAIL, 19050 * UM + height, 60 * UM);
        CHECK(mt_note_has(all.distance, "along the copper"), labels[form % 4U]);
    }
}

/* A fuse and then a ferrite are between the connector and the line. */
static void test_two_series_parts(void)
{
    mt_board();
    tp_ground_plane();
    tp_two_pins("J1", tp_at(10 * MM, 40 * MM), "VIN");
    mt_two_pads("F1", "1A", tp_at(16 * MM, 40 * MM), 0, "VIN", "MID");
    mt_two_pads("L1", "ferrite", tp_at(22 * MM, 40 * MM), 0, "MID", "LINE");
    tp_two_pins("U1", tp_at(50 * MM, 40 * MM), "LINE");
    tp_protection(tp_at(30 * MM, 40800 * UM));
    mt_track("F.Cu", tp_at(10 * MM, 40 * MM), tp_at(15200 * UM, 40 * MM), 200 * UM, "VIN");
    mt_track("F.Cu", tp_at(16800 * UM, 40 * MM), tp_at(21200 * UM, 40 * MM), 400 * UM, "MID");
    line_track(22800 * UM, 50 * MM);
    CHECK(mt_open(), "open the board");
    const Set all = all_rules();
    /* J1 ends at 10.5 and D1 starts at 29.55. */
    mt_expect(all.distance, CP_OBL_FAIL, 19050 * UM, 60 * UM);
    mt_expect(all.order, CP_OBL_PASS, 0, 0);
    mt_expect(all.branch, CP_OBL_PASS, 0, 0);
    mt_expect(all.width, CP_OBL_FAIL, 200 * UM, 0);
    CHECK(!mt_judge(all.width)->measured.incomplete, "all copper is known");
}

/* A fuse is between the connector and the line, and the line has filled copper and more pads than
 * ground. The obligation names the pin on the line and has no reference, so the other net of D1
 * is ground. */
static void test_filled_line(void)
{
    const CpBoardBox box = {{12500 * UM, 39 * MM}, {51 * MM, 41 * MM}};
    mt_board();
    tp_two_pins("J1", tp_at(8 * MM, 40 * MM), "VIN");
    mt_two_pads("F1", "1A", tp_at(12 * MM, 40 * MM), 0, "VIN", "LINE");
    tp_two_pins("U1", tp_at(50 * MM, 40 * MM), "LINE");
    tp_part("C1", tp_at(40 * MM, 40 * MM));
    tp_pad("C1", 1, 0.0, "LINE");
    tp_pad("C1", 2, 4.0, "OTHER");
    mt_add(")\n");
    mt_two_pads("D1", "TVS", tp_at(15 * MM, 40800 * UM), 270, "LINE", "GND");
    mt_plane("LINE", "F.Cu", box, NULL, 0U);
    mt_track("F.Cu", tp_at(8 * MM, 40 * MM), tp_at(11200 * UM, 40 * MM), 300 * UM, "VIN");
    CHECK(mt_open(), "open the board");
    const Set all = all_rules();
    /* J1 ends at x = 8.5 and D1 starts at x = 14.55. */
    mt_expect(all.distance, CP_OBL_PASS, 6050 * UM, 50 * UM);
    mt_expect(all.order, CP_OBL_PASS, 0, 0);
}

/* Without copper to the protection part, the straight distance decides only above the limit. */
static void test_no_route(void)
{
    mt_board();
    tp_ends();
    tp_ground_plane();
    tp_protection(tp_at(20 * MM, 47200 * UM));
    line_track(10 * MM, 50 * MM);
    CHECK(mt_open(), "open the board");
    const Set all = all_rules();
    /* x from 10.5 to 19.55 and y from 40.5 to 46: sqrt(9.05^2 + 5.5^2). */
    mt_expect(all.distance, CP_OBL_NOT_CHECKED, 10590207, 3);
    const uint32_t near = mt_obligation(CP_OBL_PROTECTION_CONNECTOR_DISTANCE, "S:D1.1 V:J1.1",
                                        -1, 10 * MM);
    mt_expect(near, CP_OBL_FAIL, 10590207, 3);
    /* The path comes to U1 and never to D1. */
    mt_expect(all.order, CP_OBL_FAIL, 1 * MM, 0);
    mt_expect_reason(all.width, CP_OBL_NOT_CHECKED, CP_OBL_REASON_INCOMPLETE);
    CHECK(mt_judge(all.width)->measured.low == 500 * UM, "the width to ground");
}

/* The obligation can name the connector as a part, or no connector. */
static void test_connector_names(void)
{
    mt_board();
    tp_ends();
    tp_ground_plane();
    tp_two_pins("J3", tp_at(5 * MM, 40 * MM), "LINE");
    tp_protection(tp_at(15 * MM, 40800 * UM));
    line_track(5 * MM, 50 * MM);
    CHECK(mt_open(), "open the board");
    const uint32_t both = mt_obligation(CP_OBL_PROTECTION_CONNECTOR_DISTANCE,
                                        "S:D1.1 V:J1 V:J3", -1, 20 * MM);
    const uint32_t none = mt_obligation(CP_OBL_PROTECTION_TRACE_WIDTH, "S:D1", 200 * UM, -1);
    const uint32_t wrong = mt_obligation(CP_OBL_PROTECTION_CONNECTOR_DISTANCE, "S:D1 V:J1.2",
                                         -1, 20 * MM);
    /* J3 is the farther one: from 5.5 to 14.55. */
    mt_expect(both, CP_OBL_PASS, 9050 * UM, 25 * UM);
    CHECK(mt_judge(both)->measured.examined == 2U, "one pin of each connector");
    mt_expect(none, CP_OBL_PASS, 300 * UM, 0);
    CHECK(mt_judge(none)->measured.examined == 2U, "both connectors of the line");
    CHECK(mt_judge(wrong)->state == CP_OBL_NOT_CHECKED, "a pin on ground only");
    /* X1 is no connector by its letters. */
    mt_again();
    tp_two_pins("X1", tp_at(10 * MM, 40 * MM), "LINE");
    tp_ground_plane();
    tp_protection(tp_at(15 * MM, 40800 * UM));
    line_track(10 * MM, 50 * MM);
    CHECK(mt_open(), "open the board without a connector");
    CHECK(mt_judge(none)->state == CP_OBL_NOT_CHECKED, "no connector");
    CHECK(mt_note_has(none, "have no connector"), "the reason");
    mt_expect_reason(both, CP_OBL_NOT_CHECKED, CP_OBL_REASON_OBJECT_MISSING);
}

/* Each part with the letters of a connector is one, if the obligation names none. */
static void test_connector_letters(void)
{
    static const char *const names[] = {"J9", "P9", "CN9", "CON9", "CONN9", "USB9", "JST9",
                                        "X9", "PS9", "U9"};
    uint32_t item = 0U;
    mt_board();
    for (size_t i = 0U; i < sizeof names / sizeof names[0]; ++i) {
        mt_again();
        tp_two_pins(names[i], tp_at(10 * MM, 40 * MM), "LINE");
        tp_two_pins("U1", tp_at(50 * MM, 40 * MM), "LINE");
        tp_ground_plane();
        tp_protection(tp_at(15 * MM, 40800 * UM));
        line_track(10 * MM, 50 * MM);
        CHECK(mt_open(), "open the board with a connector");
        if (i == 0U) {
            item = mt_obligation(CP_OBL_PROTECTION_TRACE_WIDTH, "S:D1", 200 * UM, -1);
        }
        if (i < 7U) {
            mt_expect(item, CP_OBL_PASS, 300 * UM, 0);
        } else {
            CHECK(mt_judge(item)->state == CP_OBL_NOT_CHECKED, "no connector");
        }
    }
}

/* A part from the line to ground is before D1. A capacitor and a protection part do not belong to
 * the circuit, but a resistor, such as a pull-down, does. */
static void test_circuit_letters(void)
{
    static const char *const names[] = {"C9", "D9", "RV9", "VR9", "TVS9", "Z9", "ZD9", "GDT9",
                                        "R9", "MK9", "L9"};
    uint32_t item = 0U;
    mt_board();
    for (size_t i = 0U; i < sizeof names / sizeof names[0]; ++i) {
        const int64_t before = i < 8U ? 0 : 1;
        mt_again();
        tp_ends();
        tp_ground_plane();
        tp_two_pins(names[i], tp_at(12 * MM, 40 * MM), "LINE");
        tp_protection(tp_at(15 * MM, 40800 * UM));
        line_track(10 * MM, 50 * MM);
        CHECK(mt_open(), "open the board with a part to ground");
        if (i == 0U) {
            item = mt_obligation(CP_OBL_PROTECTION_PATH_ORDER, "S:D1.1 V:J1.1", -1, 0);
        }
        mt_expect(item, before == 0 ? CP_OBL_PASS : CP_OBL_FAIL, before * (int64_t)MM, 0);
        CHECK(mt_judge(item)->measured.examined == 1U + (uint32_t)before, "the circuit");
    }
}

/* Objects that are no protection part. */
static void test_wrong_objects(void)
{
    mt_board();
    tp_ends();
    tp_ground_plane();
    tp_protection(tp_at(15 * MM, 40800 * UM));
    line_track(10 * MM, 50 * MM);
    CHECK(mt_open(), "open the board");
    const uint32_t two = mt_obligation(CP_OBL_PROTECTION_SIDE_BRANCH, "S:D1.1 S:U1.1 V:J1.1",
                                       -1, 1 * MM);
    const uint32_t net = mt_obligation(CP_OBL_PROTECTION_SIDE_BRANCH, "S:=LINE V:J1.1", -1,
                                       1 * MM);
    const uint32_t line = mt_obligation(CP_OBL_PROTECTION_CONNECTOR_DISTANCE,
                                        "S:D1.1 V:=LINE", -1, 20 * MM);
    CHECK(mt_judge(two)->state == CP_OBL_NOT_CHECKED, "two parts");
    CHECK(mt_note_has(two, "pins of one protection part"), "the reason");
    CHECK(mt_judge(net)->state == CP_OBL_NOT_CHECKED, "a net");
    CHECK(mt_judge(line)->state == CP_OBL_NOT_CHECKED, "a net in place of the connector");
    CHECK(mt_note_has(line, "needs the pins of the connector"), "the reason");
}

/* ---- The branch --------------------------------------------------------------------- */

/* The path to U2 leaves the line at x = 12, before the branch at x = 15. The straight line from J1
 * to U2 is nearer to D1 than the line to U1, but the branch is longer. */
static void test_two_paths(void)
{
    mt_board();
    far_board();
    tp_two_pins("U2", tp_at(50 * MM, 60 * MM), "LINE");
    mt_track("F.Cu", tp_at(12 * MM, 40 * MM), tp_at(12 * MM, 60 * MM), 300 * UM, "LINE");
    mt_track("F.Cu", tp_at(12 * MM, 60 * MM), tp_at(50 * MM, 60 * MM), 300 * UM, "LINE");
    CHECK(mt_open(), "open the board with two paths");
    const Set all = all_rules();
    /* From (12, 40.15) to the corner (14.85, 40.15) and to y = 46. */
    mt_expect(all.branch, CP_OBL_FAIL, 8700 * UM, 10 * UM);
    CHECK(mt_judge(all.branch)->measured.examined == 2U, "two paths");
    CHECK(mt_note_has(all.branch, "beside the path from J1.1 to U2.1."), "the path to U2");
    CHECK(mt_place_near(all.branch, tp_at(12 * MM, 40 * MM), 400 * UM), "where the path leaves");
}

/* All parts are on one filled area, and D1 is on the other side of J1. The pad of J1 is a part of
 * the path, so the branch is the way from its edge at x = 29.5 to D1 at x = 20.45. No copper
 * connects U3. */
static void test_other_side(void)
{
    const CpBoardBox box = {{12 * MM, 30 * MM}, {60 * MM, 50 * MM}};
    mt_board();
    tp_two_pins("J1", tp_at(30 * MM, 40 * MM), "LINE");
    tp_two_pins("U1", tp_at(50 * MM, 40 * MM), "LINE");
    tp_two_pins("U2", tp_at(50 * MM, 45 * MM), "LINE");
    mt_two_pads("D1", "TVS", tp_at(20 * MM, 40800 * UM), 270, "LINE", "GND");
    mt_plane("LINE", "F.Cu", box, NULL, 0U);
    CHECK(mt_open(), "open the board with a filled line");
    const Set all = all_rules();
    mt_expect(all.branch, CP_OBL_FAIL, 9050 * UM, 5 * UM);
    CHECK(mt_judge(all.branch)->measured.examined == 2U, "two paths");
    mt_again();
    tp_two_pins("J1", tp_at(30 * MM, 40 * MM), "LINE");
    tp_two_pins("U1", tp_at(50 * MM, 40 * MM), "LINE");
    tp_two_pins("U3", tp_at(70 * MM, 40 * MM), "LINE");
    mt_two_pads("D1", "TVS", tp_at(20 * MM, 40800 * UM), 270, "LINE", "GND");
    mt_plane("LINE", "F.Cu", box, NULL, 0U);
    CHECK(mt_open(), "open the board with a pin that has no copper");
    mt_expect(all.branch, CP_OBL_FAIL, 9050 * UM, 5 * UM);
    CHECK(mt_judge(all.branch)->measured.examined == 1U
              && mt_judge(all.branch)->measured.skipped == 1U, "one path was not compared");
}

/* D1 has two pins on the line, one behind the other, and one pin on another net. */
static void test_more_pins(void)
{
    mt_board();
    tp_ends();
    tp_ground_plane();
    tp_part("D1", tp_at(15 * MM, 44 * MM));
    tp_pad("D1", 1, 0.0, "LINE");
    tp_pad("D1", 2, 6.0, "GND");
    tp_pad("D1", 3, 3.0, "LINE");
    tp_pad("D1", 4, 9.0, "OTHER");
    mt_add(")\n");
    line_track(10 * MM, 50 * MM);
    mt_track("F.Cu", tp_at(15 * MM, 40 * MM), tp_at(15 * MM, 47 * MM), 300 * UM, "LINE");
    CHECK(mt_open(), "open the board with a part with four pins");
    static const char *const objects[] = {"S:D1.1 S:D1.3 V:J1.1", "S:D1.3 S:D1.1 V:J1.1"};
    for (size_t i = 0U; i < 2U; ++i) {
        const uint32_t item = mt_obligation(CP_OBL_PROTECTION_SIDE_BRANCH, objects[i], -1, 1 * MM);
        /* From the middle of the line to pad 1 at y = 43.5. */
        mt_expect(item, CP_OBL_FAIL, 3500 * UM, 5 * UM);
    }
    const uint32_t other = mt_obligation(CP_OBL_PROTECTION_CONNECTOR_DISTANCE,
                                         "S:D1.1 S:D1.4 V:J1.1", -1, 15 * MM);
    CHECK(mt_judge(other)->state == CP_OBL_NOT_CHECKED, "a pin that was not compared");
    CHECK(mt_note_has(other, "D1.4 has no pin of the connector on its net."), "the pin");
}

/* Two pads of the connector with the same net and other numbers are two pins, and the farther one decides. Two pads with
 * one number are one pin. */
static void test_two_pins_of_line(void)
{
    mt_board();
    for (int number = 1; number <= 2; ++number) {
        mt_again();
        tp_part("J1", tp_at(10 * MM, 10 * MM));
        tp_pad("J1", 1, 0.0, "LINE");
        mt_add("(pad \"%d\" smd rect (at 0 30) (size 1 1) (layers \"F.Cu\" \"F.Mask\") (net \"LINE\") (uuid J1_far))\n)\n",
               number);
        tp_two_pins("U1", tp_at(50 * MM, 10 * MM), "LINE");
        tp_two_pins("D1", tp_at(20 * MM, 10 * MM), "LINE");
        mt_track("F.Cu", tp_at(10 * MM, 10 * MM), tp_at(50 * MM, 10 * MM), 300 * UM, "LINE");
        mt_track("F.Cu", tp_at(10 * MM, 10 * MM), tp_at(10 * MM, 40 * MM), 300 * UM, "LINE");
        CHECK(mt_open(), "open the board with two pads of the line");
        const uint32_t item = mt_obligation(CP_OBL_PROTECTION_CONNECTOR_DISTANCE, "S:D1.1 V:J1", -1, 15 * MM);
        CHECK(mt_judge(item)->state == (number == 1 ? CP_OBL_PASS : CP_OBL_FAIL), "the farthest pin of the connector");
    }
}

/* The line is on the bottom, and a via goes up to the branch. */
static void test_branch_with_via(void)
{
    mt_board();
    tp_ends();
    tp_ground_plane();
    tp_protection(tp_at(15 * MM, 47200 * UM));
    line_track(10 * MM, 12 * MM);
    line_track(48 * MM, 50 * MM);
    mt_via("V1", tp_at(12 * MM, 40 * MM), "LINE");
    mt_via("V2", tp_at(48 * MM, 40 * MM), "LINE");
    mt_via("V3", tp_at(15 * MM, 40 * MM), "LINE");
    mt_track("B.Cu", tp_at(12 * MM, 40 * MM), tp_at(48 * MM, 40 * MM), 300 * UM, "LINE");
    mt_track("F.Cu", tp_at(15 * MM, 40 * MM), tp_at(15 * MM, 46400 * UM), 300 * UM, "LINE");
    CHECK(mt_open(), "open the board");
    const Set all = all_rules();
    /* 6 mm on the top, and the depth from the middle of B.Cu to the middle of F.Cu:
     * 0.0175 + 0.2 + 0.0175 + 1.065 + 0.0175 + 0.2 + 0.0175. */
    mt_expect(all.branch, CP_OBL_FAIL, 7535 * UM, 5 * UM);
}

/* The pad is beside the line. It has no branch if it touches the trace, also far from the middle
 * of the trace. */
static void test_short_branch(void)
{
    static const int64_t ups[] = {41340, 41360, 41700};
    static const int64_t branches[] = {0, 160, 500};
    mt_board();
    Set all = {0U, 0U, 0U, 0U, 0U};
    for (size_t i = 0U; i < 3U; ++i) {
        mt_again();
        tp_ends();
        tp_ground_plane();
        /* The upper side of the pad is 1.2 mm above the middle of D1. */
        tp_protection(tp_at(15 * MM, ups[i] * UM));
        line_track(10 * MM, 50 * MM);
        mt_track("F.Cu", tp_at(15 * MM, 40 * MM), tp_at(15 * MM, 40700 * UM), 300 * UM, "LINE");
        CHECK(mt_open(), "open the board");
        if (i == 0U) {
            all = all_rules();
        }
        mt_expect(all.branch, CP_OBL_PASS, branches[i] * UM, 5 * UM);
    }
}

/* The path turns to U1, and the same trace goes on to D1. */
static void test_trace_goes_on(void)
{
    mt_board();
    tp_two_pins("J1", tp_at(10 * MM, 40 * MM), "LINE");
    tp_two_pins("U1", tp_at(20 * MM, 60 * MM), "LINE");
    tp_ground_plane();
    tp_protection(tp_at(30 * MM, 40800 * UM));
    line_track(10 * MM, 30 * MM);
    mt_track("F.Cu", tp_at(20 * MM, 40 * MM), tp_at(20 * MM, 60 * MM), 1 * MM, "LINE");
    CHECK(mt_open(), "open the board");
    const Set all = all_rules();
    /* From the crossing of the middle lines at x = 20 to the pad at x = 29.55. */
    mt_expect(all.branch, CP_OBL_FAIL, 9550 * UM, 10 * UM);
    CHECK(mt_place_near(all.branch, tp_at(20 * MM, 40 * MM), 150 * UM), "the crossing");
}

/* An arc in the line. The branch starts anywhere in its width. */
static void test_arc(void)
{
    mt_board();
    tp_two_pins("J1", tp_at(10 * MM, 40 * MM), "LINE");
    tp_two_pins("U1", tp_at(30 * MM, 60 * MM), "LINE");
    tp_ground_plane();
    tp_protection(tp_at(10 * MM, 60800 * UM));
    /* A quarter of a circle with the middle (10, 60) and the radius 20. */
    mt_add("(arc (start 10 40) (mid 24.142136 45.857864) (end 30 60) (width 0.4) (layer"
           " \"F.Cu\") (net \"LINE\") (uuid arc))\n");
    CHECK(mt_open(), "open the board");
    const Set all = all_rules();
    CHECK(mt_judge(all.distance)->measured.incomplete, "D1 has no copper to the line");
    mt_again();
    tp_two_pins("J1", tp_at(10 * MM, 40 * MM), "LINE");
    tp_two_pins("U1", tp_at(30 * MM, 60 * MM), "LINE");
    tp_ground_plane();
    tp_protection(tp_at(10 * MM, 60800 * UM));
    mt_add("(arc (start 10 40) (mid 24.142136 45.857864) (end 30 60) (width 0.4) (layer"
           " \"F.Cu\") (net \"LINE\") (uuid arc))\n");
    mt_track("F.Cu", tp_at(10 * MM, 60 * MM), tp_at(24142136, 45857864), 400 * UM, "LINE");
    CHECK(mt_open(), "open the board with the branch");
    /* The corner of the pad (10.45, 59.6) is 19.399 mm from the crossing (24.142, 45.858), and
     * the path is anywhere in the width of the arc. */
    mt_expect(all.branch, CP_OBL_FAIL, 19399 * UM, 200 * UM);
    const CpOblResult *result = mt_judge(all.branch);
    CHECK(result->measured.error >= 200 * UM && result->measured.error < 300 * UM,
          "half the width of the arc");
    mt_expect(all.width, CP_OBL_PASS, 400 * UM, 0);
}

void test_measure_protection(void)
{
    test_side_branch();
    test_place();
    test_place_at_limit();
    test_wrong_order();
    test_no_circuit();
    test_series_part();
    test_via_in_series_pad();
    test_two_series_parts();
    test_filled_line();
    test_no_route();
    test_connector_names();
    test_connector_letters();
    test_circuit_letters();
    test_wrong_objects();
    test_two_paths();
    test_other_side();
    test_more_pins();
    test_two_pins_of_line();
    test_branch_with_via();
    test_short_branch();
    test_trace_goes_on();
    test_arc();
    test_measure_protection_ground();
    test_measure_protection_filter();
    test_measure_protection_path();
    test_measure_protection_area();
    test_measure_protection_fix();
}
