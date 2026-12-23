#include "measure_testing.h"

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

void test_measure_decoupling(void)
{
    test_far_capacitor();
}
