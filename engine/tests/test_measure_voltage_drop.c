#include "test_measure_current.h"
#include <math.h>
#include <stdio.h>
#include "../src/measure_flow.h"

/* The lower limit of the voltage drop. The expected numbers are resistivity x length / (width x
 * thickness) of straight tracks between square pads. The pads have one voltage each, so this is
 * the exact answer for the drawn copper. */

enum {
    AMPERE = CP_OBL_SCALE,
    DEGREE = CP_OBL_SCALE
};

/* The resistance of a track in ohms. The lengths are in millimetres. */
static double resistance(double length, double section, double degree)
{
    return 1.7241e-8 * (1.0 + 0.00393 * (degree - 20.0)) * length / section * 1e3;
}

typedef struct {
    int64_t ampere;
    int64_t most; /* The limit in microvolts. */
} Load;

static uint32_t drop_item(const char *objects, Load load)
{
    static struct CpMeasureFlow flow;
    const uint32_t item = mt_obligation(CP_OBL_CURRENT_VOLTAGE_DROP, objects, -1, load.most);
    mt_input(item, CP_OBL_INPUT_CURRENT, load.ampere * AMPERE);
    mt_input(item, CP_OBL_INPUT_AMBIENT, (int64_t)40 * DEGREE);
    mt_work(item)->flow = &flow;
    return item;
}

/* The value is not above the real drop, and at most 12 % below the second number. */
static bool is_below(uint32_t item, double volts, double nearly)
{
    const CpOblMeasurement *found = &mt_judge(item)->measured;
    const double value = (double)found->low / 1e6;
    const bool ok = (bool)(found->has_value && found->incomplete && found->error == 0
                           && value <= volts && value > 0.88 * nearly);
    if (!ok) {
        printf("     %.6f V of %.6f V: %s\n", value, volts, mt_answer(item)->note);
    }
    return ok;
}

/* ---- Tracks ------------------------------------------------------------------------------ */

static void two_pads(double y)
{
    ct_clear();
    ct_part("J1", ct_at(10.0, 10.0), ct_at(3.0, 3.0), "VIN");
    ct_part("J2", ct_at(40.0, y), ct_at(3.0, 3.0), "VIN");
}

/* The pads are 27 mm from each other. */
static void test_track(void)
{
    mt_board();
    mt_measure_once();
    two_pads(10.0);
    ct_track("T1", "F.Cu", ct_at(10.0, 10.0), ct_at(40.0, 10.0), 1.0);
    ct_write();
    CHECK(mt_open(), "open the board");
    const double volts = 5.0 * resistance(27.0, 0.035, 40.0);
    const uint32_t item = drop_item("S:=VIN", (Load){5, 50000});
    CHECK(is_below(item, volts, volts), "the drop of the drawn track");
    CHECK(mt_judge(item)->state == CP_OBL_FAIL, "it is 72 mV and not 50 mV");
    CHECK(mt_note_has(item, "With 5 A and all copper at 40 degC, the voltage drop is at least "
                            "0.07") && mt_note_has(item, "The largest part is in VIN between "
                                                         "J1.1 and J2.1. The real drop is higher"),
          "the note has the inputs");
    CHECK(mt_judge(item)->measured.place_count == 1U, "the place is the narrowest copper");
    /* Three times the width needs a third of the voltage, but this gives no PASS. */
    mt_again();
    two_pads(10.0);
    ct_track("T1", "F.Cu", ct_at(10.0, 10.0), ct_at(40.0, 10.0), 3.0);
    ct_write();
    CHECK(mt_open(), "open the board with a wide track");
    CHECK(is_below(item, volts / 3.0, volts / 3.0), "the drop of the wide track");
    mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_INCOMPLETE);
    /* A higher ambient temperature. */
    mt_input(item, CP_OBL_INPUT_AMBIENT, (int64_t)100 * DEGREE);
    const double warm = 5.0 * resistance(27.0, 3.0 * 0.035, 100.0);
    CHECK(is_below(item, warm, warm), "the resistance follows the ambient temperature");
}

/* The way goes to the bottom and up again. A hole of 0.3 mm that is full of copper has a small
 * resistance. The vias of 0.6 mm hide a part of the tracks. */
static void test_vias(void)
{
    const double hole = 0.25 * 3.14159265 * 0.3 * 0.3;
    mt_board();
    mt_measure_once();
    two_pads(10.0);
    ct_track("T1", "F.Cu", ct_at(10.0, 10.0), ct_at(20.0, 10.0), 1.0);
    ct_track("T2", "B.Cu", ct_at(20.0, 10.0), ct_at(30.0, 10.0), 1.0);
    ct_track("T3", "F.Cu", ct_at(30.0, 10.0), ct_at(40.0, 10.0), 1.0);
    ct_via("V1", ct_at(20.0, 10.0));
    ct_via("V2", ct_at(30.0, 10.0));
    ct_write();
    CHECK(mt_open(), "open the board");
    /* Near a hole, the current goes to one point. This adds less than 1 mm of track. */
    const double most = resistance(31.0, 0.035, 40.0) + 2.0 * resistance(1.6, hole, 40.0);
    CHECK(is_below(drop_item("S:=VIN", (Load){5, 50000}), 5.0 * most,
                   5.0 * resistance(27.0, 0.035, 40.0)), "tracks on two layers");
}

/* A quarter of a circle with a radius of 20 mm, on an inner layer. The pads are plated. The
 * exact resistance of a part of a ring is resistivity x angle / (thickness x ln(b / a)). */
static void test_arc(void)
{
    mt_board();
    mt_measure_once();
    ct_plated("J1", ct_at(10.0, 40.0), 3.0, "VIN");
    ct_plated("J2", ct_at(30.0, 20.0), 3.0, "VIN");
    mt_add("(arc (start 10 40) (mid %.6f %.6f) (end 30 20) (width 1.5) (layer \"In2.Cu\")"
           " (net \"VIN\") (uuid arc))\n", 30.0 - 20.0 * sqrt(0.5), 40.0 - 20.0 * sqrt(0.5));
    CHECK(mt_open(), "open the board");
    const double angle = 2.0 * atan(1.0);
    const double ring = 0.0175 * log(20.75 / 19.25);
    /* Each pad hides 1.5 mm of the arc. */
    CHECK(is_below(drop_item("S:J1.1 V:J2.1", (Load){2, 1}), 2.0 * resistance(angle, ring, 40.0),
                   2.0 * resistance(angle - 2.0 * 1.5 / 20.0, ring, 40.0)), "an arc");
}

/* The pads of H1 and H2 only help to change the layer. Their drills are long holes. */
static void test_long_holes(void)
{
    mt_board();
    mt_measure_once();
    two_pads(10.0);
    ct_track("T1", "F.Cu", ct_at(10.0, 10.0), ct_at(20.0, 10.0), 1.0);
    ct_track("T2", "B.Cu", ct_at(20.0, 10.0), ct_at(30.0, 10.0), 1.0);
    ct_track("T3", "F.Cu", ct_at(30.0, 10.0), ct_at(40.0, 10.0), 1.0);
    ct_write();
    for (int i = 1; i <= 2; ++i) {
        mt_add("(footprint \"T:H\" (layer \"F.Cu\") (uuid H%d) (at %d 10)\n"
               "(property \"Reference\" \"H%d\" (at 0 0) (layer \"F.SilkS\"))\n"
               "(pad \"1\" thru_hole oval (at 0 0) (size 1.5 2) (drill oval 0.6 1) (layers"
               " \"*.Cu\") (net \"VIN\") (uuid H%d_1)))\n", i, 10 + 10 * i, i, i);
    }
    CHECK(mt_open(), "open the board");
    /* The oval pads hide 0.75 mm of the track on each side. */
    CHECK(is_below(drop_item("S:J1.1 V:J2.1", (Load){5, 50000}),
                   5.0 * resistance(28.0, 0.035, 40.0), 5.0 * resistance(24.0, 0.035, 40.0)),
          "tracks on two layers with plated pads");
}

/* Pads with round corners, and a third pad that takes no current. */
static void test_third_pad(void)
{
    mt_board();
    mt_measure_once();
    for (int i = 0; i < 3; ++i) {
        mt_add("(footprint \"T:R\" (layer \"F.Cu\") (uuid J%d) (at %d %d)\n"
               "(property \"Reference\" \"J%d\" (at 0 0) (layer \"F.SilkS\"))\n"
               "(pad \"1\" smd roundrect (at 0 0) (size 3 3) (roundrect_rratio 0.25)"
               " (layers \"F.Cu\") (net \"VIN\") (uuid J%d_1)))\n", i + 1, i == 1 ? 40 : 10,
               i == 2 ? 50 : 10, i + 1, i + 1);
    }
    mt_track("F.Cu", ct_at(10.0, 10.0), ct_at(40.0, 10.0), 1 * MM, "VIN");
    mt_track("F.Cu", ct_at(10.0, 10.0), ct_at(10.0, 50.0), 500 * UM, "VIN");
    CHECK(mt_open(), "open the board");
    const double volts = resistance(27.0, 0.035, 40.0);
    CHECK(is_below(drop_item("S:J1.1 V:J2.1", (Load){1, 1}), volts, volts), "the two named pads");
    /* Without names, the check uses the path with the narrowest copper. */
    const double longer = resistance(37.0, 0.5 * 0.035, 40.0);
    const uint32_t all = drop_item("S:=VIN", (Load){1, 1});
    CHECK(is_below(all, longer, longer) && mt_note_has(all, "J3.1"), "the narrow path");
}

/* ---- Pours -------------------------------------------------------------------------------- */

/* O4: a pour of 40 mm x 20 mm. The pads have its full height, and the slits leave a neck of
 * 1 mm x 2 mm in the middle. */
static void pour(bool narrow)
{
    const CpBoardBox slits[2] = {ct_box(29.0, 10.0, 31.0, 19.5), ct_box(29.0, 20.5, 31.0, 30.0)};
    mt_plane("VIN", "F.Cu", ct_box(10.0, 10.0, 50.0, 30.0), slits, narrow ? 2U : 0U);
    ct_part("J1", ct_at(12.0, 20.0), ct_at(4.0, 20.0), "VIN");
    ct_part("U1", ct_at(48.0, 20.0), ct_at(4.0, 20.0), "VIN");
}

static void test_pour(void)
{
    mt_board();
    mt_measure_once();
    pour(false);
    CHECK(mt_open(), "open the board");
    const double wide = 20.0 * resistance(32.0, 20.0 * 0.035, 40.0);
    const uint32_t item = drop_item("S:=VIN", (Load){20, 20000});
    CHECK(is_below(item, wide, wide), "the drop of a rectangle");
    CHECK(mt_judge(item)->state == CP_OBL_NOT_CHECKED, "17 mV can be good");
    mt_again();
    pour(true);
    CHECK(mt_open(), "open the board with a neck");
    const CpOblMeasurement *found = &mt_judge(item)->measured;
    CHECK(found->low > (int64_t)(1e6 * 0.88 * (wide + 20.0 * resistance(2.0, 0.035, 40.0)))
          && mt_judge(item)->state == CP_OBL_FAIL, "the neck adds at least its own drop");
    CHECK(mt_place_near(item, ct_at(30.0, 20.0), 1 * MM + 1), "the place is the neck");
}

/* The path goes through the fuse F1. Each side of it adds its drop. */
static void test_two_nets(void)
{
    mt_board();
    mt_measure_once();
    ct_clear();
    ct_part("J1", ct_at(10.0, 10.0), ct_at(2.0, 2.0), "VIN");
    mt_two_pads("F1", "3A", ct_at(30.0, 10.0), 0, "VIN", "VF");
    ct_part("U1", ct_at(50.0, 10.0), ct_at(2.0, 2.0), "VF");
    ct_track("T1", "F.Cu", ct_at(10.0, 10.0), ct_at(29.2, 10.0), 0.8);
    ct_net("VF");
    ct_track("T2", "F.Cu", ct_at(30.8, 10.0), ct_at(50.0, 10.0), 0.4);
    ct_write();
    CHECK(mt_open(), "open the board");
    /* The pads end at 11, 28.8, 31.2 and 49 mm. */
    const double volts = 3.0 * (resistance(17.8, 0.8 * 0.035, 40.0)
                                + resistance(17.8, 0.4 * 0.035, 40.0));
    const uint32_t item = drop_item("S:F1 V:J1.1 V:U1.1", (Load){3, 1});
    CHECK(is_below(item, volts, volts), "the sum of both nets");
    CHECK(mt_note_has(item, "The largest part is in VF between"), "the narrow net");
}

/* J2 also uses VIN before the fuse. The way from J1 to J2 has the narrowest copper of VIN, but
 * its current does not go through the fuse. So the drops of the two nets do not add up. */
static void test_other_branch(void)
{
    mt_board();
    mt_measure_once();
    ct_clear();
    ct_part("J1", ct_at(10.0, 10.0), ct_at(2.0, 2.0), "VIN");
    ct_part("J2", ct_at(30.0, 30.0), ct_at(2.0, 2.0), "VIN");
    mt_two_pads("F1", "3A", ct_at(32.0, 10.0), 0, "VIN", "VF");
    ct_part("U1", ct_at(54.0, 10.0), ct_at(2.0, 2.0), "VF");
    ct_track("T1", "F.Cu", ct_at(10.0, 10.0), ct_at(31.2, 10.0), 1.0);
    ct_track("T2", "F.Cu", ct_at(31.2, 10.0), ct_at(30.0, 30.0), 0.99);
    ct_net("VF");
    ct_track("T3", "F.Cu", ct_at(32.8, 10.0), ct_at(54.0, 10.0), 1.0);
    ct_write();
    CHECK(mt_open(), "open the board");
    /* The pads end at 11, 30.8, 33.2 and 53 mm, and at y = 29 mm. */
    const double first = 3.0 * resistance(19.8, 0.035, 40.0);
    const double branch = 3.0 * resistance(19.0, 0.99 * 0.035, 40.0);
    const uint32_t item = drop_item("S:=VIN S:=VF", (Load){3, 100000});
    CHECK(is_below(item, first + branch, first + branch), "the narrow way in VIN");
    CHECK(mt_note_has(item, "are not one chain of parts"), "no sum");
    /* With names, the path is known: it goes through the fuse. */
    CHECK(is_below(drop_item("S:J1.1 V:F1 V:U1.1", (Load){3, 100000}), 2.0 * first, 2.0 * first),
          "the sum of both nets");
}

/* A part with a pad on each net. The pads are 5 mm below each other. */
static void wide_part(const char *name, double x, const char *third)
{
    const char *const nets[3] = {"VIN", "GND", third};
    mt_add("(footprint \"T:P\" (layer \"F.Cu\") (uuid %s) (at %.1f 10)\n"
           "(property \"Reference\" \"%s\" (at 0 0) (layer \"F.SilkS\"))\n", name, x, name);
    for (int i = 0; i < 3; ++i) {
        mt_add("(pad \"%d\" smd rect (at 0 %d) (size 2 2) (layers \"F.Cu\") (net \"%s\"))\n",
               i + 1, 5 * i, nets[i]);
    }
    mt_add(")\n");
}

/* The current goes to P2 and back. Both nets are between the same two parts, so it is not clear
 * if one current goes through both. A third net at P1 gives no order too. The largest drop is
 * that of the narrow track in GND. */
static void test_no_chain(void)
{
    static const char *const objects[2] = {"S:=VIN S:=GND", "S:=VIN S:=GND S:=VF"};
    const double most = resistance(28.0, 0.7 * 0.035, 40.0);
    mt_board();
    mt_measure_once();
    wide_part("P1", 10.0, "VF");
    wide_part("P2", 40.0, "OUT");
    ct_part("J3", ct_at(40.0, 40.0), ct_at(2.0, 2.0), "VF");
    mt_track("F.Cu", ct_at(10.0, 10.0), ct_at(40.0, 10.0), 1 * MM, "VIN");
    mt_track("F.Cu", ct_at(10.0, 15.0), ct_at(40.0, 15.0), 700 * UM, "GND");
    mt_track("F.Cu", ct_at(10.0, 20.0), ct_at(40.0, 40.0), 1 * MM, "VF");
    CHECK(mt_open(), "open the board");
    for (int i = 0; i < 2; ++i) {
        const uint32_t item = drop_item(objects[i], (Load){1, 100000});
        CHECK(is_below(item, most, most) && mt_note_has(item, "The largest part is in GND"),
              "the largest drop of one net");
    }
}

/* ---- No result ------------------------------------------------------------------------------- */

static bool has_no_value(uint32_t item, const char *reason)
{
    const CpOblResult *result = mt_judge(item);
    return (bool)(result->state == CP_OBL_NOT_CHECKED && !result->measured.has_value
                  && result->measured.incomplete && mt_note_has(item, reason));
}

static void test_no_result(void)
{
    mt_board();
    two_pads(10.0);
    ct_track("T1", "F.Cu", ct_at(10.0, 10.0), ct_at(40.0, 10.0), 1.0);
    ct_write();
    CHECK(mt_open(), "open the board");
    const uint32_t empty = mt_obligation(CP_OBL_CURRENT_VOLTAGE_DROP, "S:=VIN V:J1.1", -1, 1);
    CHECK(has_no_value(empty, "The obligation gives no current."), "no input");
    CHECK(mt_note_has(empty, "The obligation gives no ambient temperature."), "no input");
    const uint32_t item = drop_item("S:=VIN", (Load){5, 1});
    mt_input(item, CP_OBL_INPUT_AMBIENT, (int64_t)250 * DEGREE);
    CHECK(has_no_value(item, "The calculation of the voltage in VIN has no result: "
                             "outside_model_range, copper temperature."), "outside of the model");
    mt_input(item, CP_OBL_INPUT_AMBIENT, (int64_t)25 * DEGREE);
    CHECK(mt_judge(item)->measured.has_value, "in the model");
    mt_work(item)->flow = NULL;
    mt_input(item, CP_OBL_INPUT_AMBIENT, (int64_t)26 * DEGREE);
    CHECK(has_no_value(item, "This program gives no memory for the calculation of a voltage."),
          "no memory");
}

/* The board file has no stackup, so nobody knows the thickness of the copper. */
static void test_no_thickness(void)
{
    mt_board();
    mt_again_empty();
    mt_add("(kicad_pcb (version 20260206) (generator \"pcbnew\") (generator_version \"10.0\")\n"
           "(general (thickness 1.6))\n(layers (0 \"F.Cu\" signal) (2 \"B.Cu\" signal)"
           " (25 \"Edge.Cuts\" user))\n(setup )\n");
    two_pads(10.0);
    ct_track("T1", "F.Cu", ct_at(10.0, 10.0), ct_at(40.0, 10.0), 1.0);
    ct_write();
    CHECK(mt_open(), "open the board without a stackup");
    CHECK(has_no_value(drop_item("S:=VIN", (Load){5, 1}),
                       "does not give the thickness of each copper layer"), "no thickness");
}

void test_measure_voltage_drop(void)
{
    test_track();
    test_vias();
    test_long_holes();
    test_arc();
}

void test_measure_voltage_branch(void)
{
    test_other_branch();
}

void test_measure_voltage_pour(void)
{
    test_third_pad();
    test_pour();
}

void test_measure_voltage_nets(void)
{
    test_two_nets();
    test_no_chain();
}

void test_measure_voltage_none(void)
{
    test_no_result();
    test_no_thickness();
}
