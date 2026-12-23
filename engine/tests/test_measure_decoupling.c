#include "measure_testing.h"
#include <string.h>

/* Decoupling capacitors. The limit of each case is written beside it. */

/* An IC with pins on its left side: pin 1 is VDD and pin 2 is GND. Its origin is the
 * middle of the body. The pads are 1.5 mm x 0.6 mm at x = -2.7 mm. */
static void chip(CpBoardPoint at)
{
    mt_add("(footprint \"T:IC\" (layer \"F.Cu\") (uuid U1) (at %.6f %.6f)\n"
           "(property \"Reference\" \"U1\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(fp_rect (start -3.7 -2.2) (end 3.7 2.2) (stroke (width 0.05) (type solid))\n"
           " (fill no) (layer \"F.CrtYd\") (uuid U1_yard))\n",
           (double)at.x / 1e6, (double)at.y / 1e6);
    mt_add("(pad \"1\" smd rect (at -2.7 -0.635) (size 1.5 0.6) (layers \"F.Cu\" \"F.Mask\")\n"
           " (net \"VDD\") (pintype \"power_in\") (uuid U1_1))\n"
           "(pad \"2\" smd rect (at -2.7 0.635) (size 1.5 0.6) (layers \"F.Cu\" \"F.Mask\")\n"
           " (net \"GND\") (pintype \"power_in\") (uuid U1_2))\n"
           "(pad \"3\" smd rect (at 2.7 0) (size 1.5 0.6) (layers \"F.Cu\" \"F.Mask\")\n"
           " (net \"OUT\") (pintype \"output\") (uuid U1_3)))\n");
}

/* The pad of C1 with VDD is 31 mm from the pin (acceptance O2). The fix moves it to a free
 * place, and the result is then as predicted. */
static void test_far_capacitor(void)
{
    const CpBoardPoint ic = {60 * MM, 40 * MM};
    mt_board();
    chip(ic);
    /* The pin starts at x = 60 - 2.7 - 0.75 = 56.55. Pad 1 ends at x - 0.8 + 0.4. */
    mt_two_pads("C1", "100n", (CpBoardPoint){25950 * UM, 39365 * UM}, 0, "VDD", "GND");
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_DECOUPLING_PIN_DISTANCE,
                                        "S:C1.1 S:C1.2 V:U1.1 R:=GND", -1, 3 * MM);
    mt_expect(item, CP_OBL_FAIL, 31 * MM, 0);
    CHECK(mt_judge(item)->measured.examined == 1U, "one capacitor");
    CHECK(mt_note_has(item, "C1.1 is 31 mm from U1.1."), "the note has the distance");
    CHECK(mt_place_near(item, (CpBoardPoint){25550 * UM, 39365 * UM}, 500 * UM),
          "the place is the pad");
    CpBoardPoint to = {0, 0};
    CHECK(mt_fix_move(item, "C1", &to), "a move of C1");
    const int64_t predicted = mt_predicted(item);
    CHECK(predicted > 0 && predicted <= 3 * MM, "the fix meets the limit");
    mt_again();
    chip(ic);
    mt_two_pads("C1", "100n", to, 0, "VDD", "GND");
    CHECK(mt_open(), "open the corrected board");
    mt_expect(item, CP_OBL_PASS, predicted, 0);
}

/* The board with the edits of the fix passes, and its value is the one that the fix gives. */
static void expect_fixed(uint32_t item, int64_t most)
{
    const int64_t predicted = mt_predicted(item);
    CHECK(mt_fix(item)[0] != '\0', "the check has a fix");
    if (mt_fix(item)[0] != '\0') {
        CHECK(predicted <= most, "the fix meets the limit");
        CHECK(mt_open_fixed(item), "open the board with the edits");
        mt_expect(item, CP_OBL_PASS, predicted, 0);
    }
}

/* A part with two pins of VDD at -half and +half, and GND below it. */
static void two_pins(double half)
{
    mt_add("(footprint \"T:U\" (layer \"F.Cu\") (uuid U1) (at 50 40)\n"
           "(property \"Reference\" \"U1\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"1\" smd rect (at %.3f 0) (size 1 1) (layers \"F.Cu\") (net \"VDD\")"
           " (uuid U1_1))\n"
           "(pad \"2\" smd rect (at %.3f 0) (size 1 1) (layers \"F.Cu\") (net \"VDD\")"
           " (uuid U1_2))\n"
           "(pad \"3\" smd rect (at 0 3) (size 1 1) (layers \"F.Cu\") (net \"GND\")"
           " (uuid U1_3)))\n", -half, half);
}

/* One capacitor serves two pins, and it is near to one of them. After the fix, it is near enough to
 * both. The pins are 2 * half - 1 mm apart, and a pad of the capacitor is 0.8 mm wide. So no place
 * is good if half of the rest is above the limit. */
static void test_two_pins(void)
{
    static const struct {
        double half;
        int64_t limit;
        bool fix;
    } cases[] = {{6.0, 8 * MM, true}, {6.0, 5500 * UM, true}, {6.0, 5000 * UM, false},
                 {3.0, 2400 * UM, true}, {3.0, 2000 * UM, false}, {12.0, 11 * MM, false}};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        mt_board();
        two_pins(cases[i].half);
        mt_two_pads("C1", "100n", (CpBoardPoint){62 * MM, 36 * MM}, 0, "VDD", "GND");
        CHECK(mt_open(), "open the board");
        const uint32_t item = mt_obligation(CP_OBL_DECOUPLING_PIN_DISTANCE,
                                            "S:C1.1 V:U1.1 V:U1.2 R:=GND", -1, cases[i].limit);
        CHECK(mt_judge(item)->state == CP_OBL_FAIL, "the pin on the left is too far");
        CHECK((mt_fix(item)[0] != '\0') == cases[i].fix, "a place between the pins");
        if (cases[i].fix) {
            expect_fixed(item, cases[i].limit);
        }
    }
}

/* Of three capacitors, the first ones are too far. All of them go to places that are free after
 * the others have moved, and one of the others can then be the worst one. A locked one that is too
 * far prevents the fix. */
static void test_more_capacitors(void)
{
    static const char *const names[] = {"C1", "C2", "C3"};
    for (int far = 1; far <= 3; ++far) {
        mt_board();
        two_pins(6.0);
        for (int i = 0; i < 3; ++i) {
            const CpBoardPoint at = {(i < far ? 20 : 40) * MM, (40 - 2 * i) * MM};
            mt_two_pads(names[i], "100n", at, i < far ? 0 : 180, "VDD", "GND");
        }
        CHECK(mt_open(), "open the board");
        const uint32_t item = mt_obligation(CP_OBL_DECOUPLING_PIN_DISTANCE,
                                            "S:C1.1 S:C2.1 S:C3.1 V:U1.1 R:=GND", -1, 4 * MM);
        CHECK(mt_judge(item)->state == CP_OBL_FAIL, "some capacitors are too far");
        for (int i = 0; i < 3; ++i) {
            CpBoardPoint to = {0, 0};
            CHECK(mt_fix_move(item, names[i], &to) == (i < far), names[i]);
        }
        expect_fixed(item, 4 * MM);
    }
    mt_board();
    two_pins(6.0);
    mt_two_pads("C1", "100n", (CpBoardPoint){20 * MM, 40 * MM}, 0, "VDD", "GND");
    mt_add("(footprint \"T:P\" (layer \"F.Cu\") (uuid C2) (at 30 40) (locked yes)\n"
           "(property \"Reference\" \"C2\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"1\" smd rect (at 0 0) (size 1 1) (layers \"F.Cu\") (net \"VDD\")"
           " (uuid C2_1)))\n");
    CHECK(mt_open(), "open the board with a locked part");
    const uint32_t item = mt_obligation(CP_OBL_DECOUPLING_PIN_DISTANCE,
                                        "S:C1.1 S:C2.1 V:U1.1 R:=GND", -1, 4 * MM);
    CHECK(mt_judge(item)->state == CP_OBL_FAIL && mt_fix(item)[0] == '\0', "no fix for C1 alone");
}

/* The distance from a point to a line that goes up at x, with this half width. */
static int64_t beside_line(int32_t x, int32_t line, int32_t half)
{
    return (x < line ? line - x : x - line) - (int64_t)half;
}

/* C1 has a hole without copper between its pads. After the move, the hole keeps 0.2 mm to a trace
 * of each layer, and so do the pads on their layer. */
static void test_hole_of_part(void)
{
    static const char *const layers[] = {"F.Cu", "In1.Cu", "In2.Cu", "B.Cu"};
    for (int i = 0; i < 4; ++i) {
        CpBoardPoint to = {0, 0};
        mt_board();
        two_pins(6.0);
        mt_add("(footprint \"T:C\" (layer \"F.Cu\") (uuid C1) (at 20 40)\n"
               "(property \"Reference\" \"C1\" (at 0 0) (layer \"F.SilkS\"))\n"
               "(pad \"1\" smd rect (at 0 0) (size 1 1) (layers \"F.Cu\") (net \"VDD\")"
               " (uuid C1_1))\n"
               "(pad \"\" np_thru_hole circle (at -4 0) (size 2 2) (drill 2) (layers \"*.Cu\")"
               " (uuid C1_2))\n"
               "(pad \"2\" smd rect (at -8 0) (size 1 1) (layers \"F.Cu\") (net \"GND\")"
               " (uuid C1_3)))\n");
        mt_track(layers[i], (CpBoardPoint){39 * MM, 20 * MM}, (CpBoardPoint){39 * MM, 60 * MM},
                 800 * UM, "SIG");
        CHECK(mt_open(), "open the board");
        const uint32_t item = mt_obligation(CP_OBL_DECOUPLING_PIN_DISTANCE, "S:C1.1 V:U1.1 R:=GND",
                                            -1, 1 * MM);
        CHECK(mt_fix_move(item, "C1", &to), "a move of C1");
        CHECK(beside_line(to.x - 4 * MM, 39 * MM, 400 * UM) >= 1200 * UM, "the hole and the trace");
        CHECK(i > 0 || (beside_line(to.x, 39 * MM, 400 * UM) >= 700 * UM
                        && beside_line(to.x - 8 * MM, 39 * MM, 400 * UM) >= 700 * UM),
              "the pads and the trace");
        expect_fixed(item, 1 * MM);
    }
}

/* A capacitor with one pad of 0.8 mm x 0.9 mm, or with a custom pad. This one has a square of
 * 0.4 mm and a polygon, together 1.2 mm x 0.7 mm. The pad has the angle of the part. */
static void thin_part(bool custom, int angle)
{
    mt_add("(footprint \"T:C\" (layer \"F.Cu\") (uuid C1) (at 20 20 %d)\n"
           "(property \"Reference\" \"C1\" (at 0 0) (layer \"F.SilkS\"))\n", angle);
    if (custom) {
        mt_add("(pad \"1\" smd custom (at 0 0 %d) (size 0.4 0.4) (layers \"F.Cu\")\n"
               " (net \"VDD\") (uuid C1_1) (options (clearance outline) (anchor rect))\n"
               " (primitives (gr_poly (pts (xy -0.6 -0.35) (xy 0.6 -0.35) (xy 0.6 0.35)"
               " (xy -0.6 0.35)) (width 0) (fill yes))))", angle);
    } else {
        mt_add("(pad \"1\" smd rect (at 0 0 %d) (size 0.8 0.9) (layers \"F.Cu\")"
               " (net \"VDD\") (uuid C1_1))", angle);
    }
    mt_add("(pad \"2\" smd rect (at 0 5 %d) (size 0.8 0.9) (layers \"F.Cu\")"
           " (net \"GND\") (uuid C1_2)))\n", angle);
}

/* The trace from pad 1 to the via is thin if it is narrower than the smaller side of the pad. Pad 2
 * has no via, so it is no thin connection. The fix makes the trace as wide as the pad. */
static void test_thin_connection(void)
{
    static const struct {
        bool custom;
        int angle;
        int32_t width;
        int64_t value;
    } cases[] = {{false, 0, 500 * UM, CP_OBL_SCALE}, {false, 0, 900 * UM, 0},
                 {false, 30, 780 * UM, CP_OBL_SCALE}, {true, 0, 660 * UM, CP_OBL_SCALE},
                 {true, 0, 740 * UM, 0}, {true, 30, 660 * UM, CP_OBL_SCALE},
                 {true, 30, 740 * UM, 0}, {true, 270, 660 * UM, CP_OBL_SCALE},
                 {true, 270, 740 * UM, 0}};
    const CpBoardPoint pad = {20 * MM, 20 * MM};
    const CpBoardPoint via = {25 * MM, 20 * MM};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        mt_board();
        thin_part(cases[i].custom, cases[i].angle);
        mt_track("F.Cu", pad, via, cases[i].width, "VDD");
        mt_via("V1", via, "VDD");
        CHECK(mt_open(), "open the board");
        const uint32_t item = mt_obligation(CP_OBL_DECOUPLING_THIN_CONNECTION, "S:C1", -1, 0);
        mt_expect(item, cases[i].value > 0 ? CP_OBL_FAIL : CP_OBL_PASS, cases[i].value, 0);
        CHECK(mt_judge(item)->measured.examined == 2U, "two pads");
        if (cases[i].value > 0) {
            CHECK(mt_note_has(item, cases[i].custom ? "the pad 0.7 mm" : "the pad 0.8 mm"),
                  "the smaller side");
            expect_fixed(item, 0);
        }
    }
}

/* The edit for one pad can change the way of another one. Two capacitors have a thin track to
 * their own via. With a width of 0.8 mm, the track of C1 touches pad 2 of C2, so the nearest via of
 * C2 is the one of C1, and the copper to it is only 0.31 mm wide. Such edits are no correction. */
static void test_thin_connections_that_touch(void)
{
    static const CpBoardPoint at[2] = {{23570120, 19613200}, {25556020, 20271500}};
    static const CpBoardPoint vias[2] = {{25352605, 19343315}, {26484105, 17000415}};
    for (int far = 0; far < 2; ++far) {
        mt_board();
        for (int i = 0; i < 2; ++i) {
            /* With far, C2 is 10 mm away from C1. */
            const int32_t more = far * i * 10 * MM;
            const CpBoardPoint part = {at[i].x + more, at[i].y};
            const CpBoardPoint pad = {part.x + 565685, part.y - 565685};
            const CpBoardPoint via = {vias[i].x + more, vias[i].y};
            mt_two_pads(i == 0 ? "C1" : "C2", "100n", part, 45, "VDD", "GND");
            mt_track("F.Cu", pad, via, 300 * UM, "GND");
            mt_via(i == 0 ? "V1" : "V2", via, "GND");
        }
        CHECK(mt_open(), "open the board");
        const uint32_t item = mt_obligation(CP_OBL_DECOUPLING_THIN_CONNECTION, "S:C1 S:C2", -1, 0);
        mt_expect(item, CP_OBL_FAIL, 2 * CP_OBL_SCALE, 0);
        CHECK(far == 1 || mt_fix(item)[0] == '\0', "the edits are no correction");
        if (far == 1) {
            expect_fixed(item, 0);
        }
    }
}

/* A new via with a track as wide as the pad: the old track beside it gives the width an error, so
 * the new track must be wider. */
static void test_thin_connection_with_new_via(void)
{
    const CpBoardPoint pad = {20800 * UM, 20470 * UM};
    const CpBoardPoint via = {23729 * UM, 18555 * UM};
    mt_board();
    mt_two_pads("C1", "100n", (CpBoardPoint){20 * MM, 20470 * UM}, 0, "VDD", "GND");
    mt_track("F.Cu", pad, via, 300 * UM, "GND");
    mt_via("V1", via, "GND");
    /* Not enough space for a wider track. */
    mt_track("F.Cu", (CpBoardPoint){23131 * UM, 19941 * UM}, (CpBoardPoint){22004 * UM, 19752 * UM},
             200 * UM, "D0");
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_DECOUPLING_THIN_CONNECTION, "S:C1", -1, 0);
    mt_expect(item, CP_OBL_FAIL, CP_OBL_SCALE, 0);
    CHECK(strstr(mt_fix(item), "\"type\":\"via\"") != NULL, "a new via");
    CHECK(strstr(mt_fix(item), "\"width_nm\":900000") != NULL, "a track of 0.9 mm");
    expect_fixed(item, 0);
}

void test_measure_decoupling(void)
{
    test_thin_connections_that_touch();
    test_thin_connection_with_new_via();
    test_thin_connection();
    test_far_capacitor();
    test_two_pins();
    test_more_capacitors();
    test_hole_of_part();
}
