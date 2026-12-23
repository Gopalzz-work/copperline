#include "test_measure_current.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

/* The current density and the temperature of the copper in the path of a current. The expected
 * numbers are the current divided by the width and the thickness of the drawn copper. */

enum {
    AMPERE = CP_OBL_SCALE,
    DENSITY = CP_OBL_SCALE, /* A/mm2 */
    DEGREE = CP_OBL_SCALE
};

/* ampere / (width x thickness), in the scale of a value. The lengths are in millimetres. */
static int64_t density(double ampere, double section)
{
    return (int64_t)llround(ampere / section * 1e6);
}

static uint32_t density_item(const char *objects, int64_t ampere, int64_t most)
{
    const uint32_t item = mt_obligation(CP_OBL_CURRENT_DENSITY, objects, -1, most * DENSITY);
    mt_input(item, CP_OBL_INPUT_CURRENT, ampere * AMPERE);
    return item;
}

/* The two limits of the density are these numbers, within one percent. */
static bool is_between(uint32_t item, int64_t low, int64_t high)
{
    const CpOblMeasurement *found = &mt_judge(item)->measured;
    const int64_t limits[2] = {found->low - found->error, found->low + found->error};
    const bool ok = (bool)(found->has_value && llabs(limits[0] - low) < low / 100
                           && llabs(limits[1] - high) < high / 100);
    if (!ok) {
        printf("     from %.3f to %.3f: %s\n", (double)limits[0] / 1e6, (double)limits[1] / 1e6,
               mt_answer(item)->note);
    }
    return ok;
}

/* ---- One way ---------------------------------------------------------------------------- */

/* O4: see test_narrow_pour. */
static void pour(double neck)
{
    const CpBoardBox slits[2] = {ct_box(30.0, 10.0, 32.0, 20.0 - 0.5 * neck),
                                 ct_box(30.0, 20.0 + 0.5 * neck, 32.0, 30.0)};
    mt_plane("VIN", "F.Cu", ct_box(10.0, 10.0, 50.0, 30.0), slits, 2U);
    ct_part("J1", ct_at(14.0, 20.0), ct_at(3.0, 12.0), "VIN");
    ct_part("U1", ct_at(46.0, 20.0), ct_at(3.0, 12.0), "VIN");
}

static void test_pour(void)
{
    mt_board();
    pour(1.0);
    CHECK(mt_open(), "open the board");
    const uint32_t item = density_item("S:=VIN V:J1.1 V:U1.1", 10, 100);
    mt_expect(item, CP_OBL_FAIL, density(10.0, 1.0 * 0.035), 1);
    const int64_t error = mt_judge(item)->measured.error;
    CHECK(error > 0 && error < 3 * DENSITY, "the error is that of the width");
    CHECK(mt_place_near(item, ct_at(31.0, 20.0), 1 * MM + 1), "the place is the neck");
    CHECK(mt_note_has(item, "VIN carries 10 A between J1.1 and U1.1. The smallest cross-section "
                            "has a width of 1 mm in a zone of VIN on F.Cu with 0.035 mm of "
                            "copper. The density there is 285.71 A/mm2."), "the note");
    CHECK(mt_fix(item)[0] == '\0', "no edit makes a pour wider");
    mt_again();
    pour(6.0);
    CHECK(mt_open(), "open the corrected board");
    mt_expect(item, CP_OBL_PASS, density(10.0, 6.0 * 0.035), 1);
}

/* A straight track with this width on one layer, at an angle. */
static void one_track(const char *layer, double width)
{
    ct_clear();
    ct_plated("J1", ct_at(10.0, 10.0), 3.0, "VIN");
    ct_plated("J2", ct_at(40.0, 21.0), 3.0, "VIN");
    ct_track("T1", layer, ct_at(10.0, 10.0), ct_at(40.0, 21.0), width);
    ct_write();
}

/* The inner layer has half the thickness. The holes of the two connectors are no vias. */
static void test_layers(void)
{
    mt_board();
    one_track("F.Cu", 1.0);
    CHECK(mt_open(), "open the board");
    const uint32_t item = density_item("S:J1.1 V:J2.1", 7, 210);
    mt_expect(item, CP_OBL_PASS, density(7.0, 1.0 * 0.035), 1);
    mt_again();
    one_track("In1.Cu", 1.0);
    CHECK(mt_open(), "open the board with the inner track");
    mt_expect(item, CP_OBL_FAIL, density(7.0, 1.0 * 0.0175), 1);
    CHECK(mt_note_has(item, "on In1.Cu with 0.0175 mm of copper"), "the note has the thickness");
}

/* ---- Branches ------------------------------------------------------------------------------- */

/* Two tracks beside each other. */
static void two_tracks(const char *layer, double other)
{
    ct_clear();
    ct_plated("J1", ct_at(10.0, 10.0), 6.0, "VIN");
    ct_plated("J2", ct_at(40.0, 10.0), 6.0, "VIN");
    ct_track("T1", "F.Cu", ct_at(10.0, 8.5), ct_at(40.0, 8.5), 1.0);
    ct_track("T2", layer, ct_at(10.0, 11.5), ct_at(40.0, 11.5), other);
    ct_write();
}

/* 10 A in 1 mm and 0.3 mm. The real density is 219.78 A/mm2 in both tracks, because they have
 * the same length. The check knows only that no track has more than 10 A. */
static void test_two_tracks(void)
{
    mt_board();
    two_tracks("F.Cu", 0.3);
    CHECK(mt_open(), "open the board");
    const uint32_t item = density_item("S:=VIN", 10, 1000);
    const int64_t low = density(10.0, 1.3 * 0.035);
    const int64_t high = density(10.0, 0.3 * 0.035);
    CHECK(is_between(item, low, high), "both limits");
    CHECK(mt_judge(item)->state == CP_OBL_PASS && !mt_judge(item)->measured.incomplete,
          "also all of the current in the thin track is no problem");
    CHECK(mt_place_near(item, ct_at(25.0, 11.5), 16 * MM), "the first place is the thin track");
    CHECK(mt_judge(item)->measured.place_count == 2U, "both tracks are places");
    CHECK(mt_note_has(item, "The check does not calculate which part of the current goes through "
                            "this place. The highest density in the copper is at least 219"),
          "the note has the limits");
    mt_expect_reason(density_item("S:=VIN V:J1.1", 10, 500), CP_OBL_NOT_CHECKED,
                     CP_OBL_REASON_UNDECIDED);
    CHECK(mt_judge(density_item("S:=VIN V:J2.1", 10, 210))->state == CP_OBL_FAIL,
          "also an equal density is too high");
}

/* Two tracks of 1 mm leave J1, and one track of 1.5 mm goes to U1. The exact highest density is
 * that of the one track: 10 A in 1.5 mm. The check looks only at the narrowest copper, so its
 * lower limit is 10 A in 2 mm. */
static void test_one_track_at_end(void)
{
    for (int i = 0; i < 2; ++i) {
        mt_board();
        ct_clear();
        ct_part(i == 0 ? "J1" : "U1", ct_at(10.0, 10.0), ct_at(2.0, 6.0), "VIN");
        ct_part(i == 0 ? "U1" : "J1", ct_at(50.0, 10.0), ct_at(2.0, 6.0), "VIN");
        ct_track("T1", "F.Cu", ct_at(10.0, 8.5), ct_at(30.0, 8.5), 1.0);
        ct_track("T2", "F.Cu", ct_at(10.0, 11.5), ct_at(30.0, 11.5), 1.0);
        ct_track("T3", "F.Cu", ct_at(30.0, 8.0), ct_at(30.0, 12.0), 3.0);
        ct_track("T4", "F.Cu", ct_at(30.0, 10.0), ct_at(50.0, 10.0), 1.5);
        ct_write();
        CHECK(mt_open(), "open the board");
        const uint32_t item = density_item("S:=VIN", 10, 190);
        CHECK(is_between(item, density(10.0, 2.0 * 0.035), density(10.0, 0.035)),
              "the exact density is between the limits");
        mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_UNDECIDED);
    }
}

/* The tracks are on two layers with another thickness. */
static void test_two_layers(void)
{
    mt_board();
    two_tracks("In1.Cu", 1.0);
    CHECK(mt_open(), "open the board");
    const uint32_t item = density_item("S:J1.1 V:J2.1", 10, 600);
    CHECK(is_between(item, density(10.0, 0.035 + 0.0175), density(10.0, 0.0175)),
          "the limits with the thickness of each layer");
    CHECK(mt_judge(item)->state == CP_OBL_PASS, "the holes of the pads are no vias");
    /* The thinnest copper is not the narrowest one. */
    mt_again();
    two_tracks("In1.Cu", 1.2);
    CHECK(mt_open(), "open the board with a wider inner track");
    CHECK(is_between(item, density(10.0, 0.035 + 1.2 * 0.0175), density(10.0, 1.2 * 0.0175)),
          "the limits with a wider inner track");
    CHECK(mt_place_near(item, ct_at(25.0, 11.5), 16 * MM), "the place is the inner track");
}

/* One path without a branch. The inner track is wider than the track on the top, but it has half
 * the thickness, so its cross-section is smaller. In the second case, the top is smaller. */
static void test_thin_layer(void)
{
    static const double top[2] = {1.0, 0.5};
    static const char *const names[2] = {"on In1.Cu with 0.0175 mm", "on F.Cu with 0.035 mm"};
    const double places[2] = {30.0, 15.0};
    const int64_t values[2] = {density(7.0, 1.2 * 0.0175), density(7.0, 0.5 * 0.035)};
    for (int i = 0; i < 2; ++i) {
        mt_board();
        ct_clear();
        ct_part("J1", ct_at(10.0, 10.0), ct_at(2.0, 2.0), "VIN");
        ct_part("J2", ct_at(50.0, 10.0), ct_at(2.0, 2.0), "VIN");
        ct_track("T1", "F.Cu", ct_at(10.0, 10.0), ct_at(20.0, 10.0), top[i]);
        ct_track("T2", "In1.Cu", ct_at(20.0, 10.0), ct_at(40.0, 10.0), 1.2);
        ct_track("T3", "F.Cu", ct_at(40.0, 10.0), ct_at(50.0, 10.0), 2.0);
        ct_via("V1", ct_at(20.0, 10.0));
        ct_via("V2", ct_at(40.0, 10.0));
        ct_write();
        CHECK(mt_open(), "open the board");
        const uint32_t item = density_item("S:J1.1 V:J2.1", 7, values[i] / DENSITY - 3);
        mt_expect(item, CP_OBL_FAIL, values[i], 1);
        CHECK(mt_judge(item)->measured.error < values[i] / 100, "one path has no range");
        CHECK(mt_note_has(item, names[i]), "the layer with the smallest cross-section");
        CHECK(mt_place_near(item, ct_at(places[i], 10.0), 10 * MM), "the place");
        CHECK(ct_fix(item) == 1U, "only one track is too thin");
    }
}

/* A thin track beside a wide one that touches only a corner of the pad. The narrowest place of
 * the branch is at the pad. */
static void test_corner(void)
{
    mt_board();
    ct_clear();
    ct_part("J1", ct_at(10.0, 10.0), ct_at(2.0, 6.0), "VIN");
    ct_part("U1", ct_at(40.0, 10.0), ct_at(2.0, 6.0), "VIN");
    ct_track("T1", "F.Cu", ct_at(10.0, 8.5), ct_at(40.0, 8.5), 2.0);
    ct_track("T2", "F.Cu", ct_at(11.4, 13.0), ct_at(40.0, 12.0), 1.0);
    ct_write();
    CHECK(mt_open(), "open the board");
    const uint32_t item = density_item("S:=VIN", 10, 100);
    const CpOblMeasurement *found = &mt_judge(item)->measured;
    /* The end of T2 is a circle with a radius of 0.5 mm around (11.4, 13). The corner (11, 13)
     * of the pad is 0.4 mm from its middle. The circle crosses the side x = 11 at y = 12.7 and
     * the bottom y = 13 at x = 10.9. */
    const double contact = sqrt(0.1 * 0.1 + 0.3 * 0.3);
    CHECK(found->low + found->error >= density(10.0, contact * 0.035),
          "the contact of the branch counts");
}

/* U1 is a round pad in an opening of 2.2 mm. Its edge is 0.12 mm in front of the opening. The
 * line across the opening is in the pad, so the current does not go through it. The smallest
 * cross-section goes from each corner of the opening to the pad and around the edge of the pad. */
static void test_pad_in_opening(void)
{
    const double radius = 2.0;
    const double depth = radius - 0.12; /* from the middle of the pad to the corners */
    const double corner = sqrt(depth * depth + 1.1 * 1.1);
    const double angle = atan2(1.1, depth) - acos(radius / corner);
    const double exact = 2.0 * (sqrt(corner * corner - radius * radius) + radius * angle);
    const CpBoardBox walls[2] = {ct_box(39.9, 30.0, 40.1, 38.9), ct_box(39.9, 41.1, 40.1, 50.0)};
    for (int i = 0; i < 2; ++i) {
        const double side = i == 0 ? 1.0 : -1.0;
        mt_board();
        ct_clear();
        mt_plane("VIN", "F.Cu", ct_box(30.0, 30.0, 50.0, 50.0), walls, 2U);
        mt_add("(footprint \"T:U\" (layer \"F.Cu\") (uuid U1) (at %.6f 40)\n"
               "(property \"Reference\" \"U1\" (at 0 0) (layer \"F.SilkS\"))\n"
               "(pad \"1\" smd circle (at 0 0) (size 4 4) (layers \"F.Cu\") (net \"VIN\")"
               " (uuid U1_1)))\n", 40.0 + side * (0.1 - depth));
        ct_part("J1", ct_at(40.0 + side * 8.0, 40.0), ct_at(2.0, 16.0), "VIN");
        CHECK(mt_open(), "open the board");
        const CpOblMeasurement *found = &mt_judge(density_item("S:=VIN", 10, 200))->measured;
        const int64_t density_there = density(10.0, exact * 0.035);
        CHECK(found->has_value && found->low - found->error <= density_there
              && found->low + found->error >= density_there,
              "the exact density is between the limits");
    }
}

/* The track ends in the pad of U1, which is less high than the track is wide. The copper between
 * the edge of the track and the edge of the pad is no branch of the path. */
static void test_track_wider_than_pad(void)
{
    mt_board();
    ct_clear();
    ct_part("J1", ct_at(10.0, 10.0), ct_at(3.0, 3.0), "VIN");
    ct_part("U1", ct_at(26.0, 10.0), ct_at(4.0, 1.6), "VIN");
    ct_track("T1", "F.Cu", ct_at(10.0, 10.0), ct_at(24.5, 9.8), 1.7);
    ct_write();
    CHECK(mt_open(), "open the board");
    const uint32_t item = density_item("S:=VIN", 10, 175);
    mt_expect(item, CP_OBL_PASS, density(10.0, 1.7 * 0.035), 1);
    CHECK(mt_judge(item)->measured.error < 2 * DENSITY, "one path has no range");
}

/* Three pads: the path is each way between two of them. The thin track goes only to J3. */
static void test_three_pads(void)
{
    mt_board();
    ct_clear();
    ct_part("J1", ct_at(10.0, 10.0), ct_at(3.0, 3.0), "VIN");
    ct_part("J2", ct_at(40.0, 10.0), ct_at(3.0, 3.0), "VIN");
    ct_part("J3", ct_at(40.0, 30.0), ct_at(3.0, 3.0), "VIN");
    ct_track("T1", "F.Cu", ct_at(10.0, 10.0), ct_at(40.0, 10.0), 2.0);
    ct_track("T2", "F.Cu", ct_at(40.0, 10.0), ct_at(40.0, 30.0), 0.5);
    ct_write();
    CHECK(mt_open(), "open the board");
    mt_expect(density_item("S:=VIN", 10, 100), CP_OBL_FAIL, density(10.0, 0.5 * 0.035), 1);
    mt_expect(density_item("S:J1.1 V:J2.1", 10, 150), CP_OBL_PASS, density(10.0, 2.0 * 0.035), 1);
}

/* The narrowest path goes to J3 through 0.5 mm. But there are two ways from J1 to J2, and one of
 * them has only 0.1 mm. The check does not know the part of the current in it. */
static void test_branch_of_three(void)
{
    mt_board();
    ct_clear();
    ct_part("J1", ct_at(10.0, 10.0), ct_at(3.0, 6.0), "VIN");
    ct_part("J2", ct_at(40.0, 10.0), ct_at(3.0, 6.0), "VIN");
    ct_part("J3", ct_at(40.0, 30.0), ct_at(3.0, 3.0), "VIN");
    ct_track("T1", "F.Cu", ct_at(10.0, 9.0), ct_at(40.0, 9.0), 2.0);
    ct_track("T2", "F.Cu", ct_at(10.0, 12.0), ct_at(40.0, 12.0), 0.1);
    ct_track("T3", "F.Cu", ct_at(40.0, 10.0), ct_at(40.0, 30.0), 0.5);
    ct_write();
    CHECK(mt_open(), "open the board");
    const uint32_t item = density_item("S:=VIN", 10, 5000);
    const CpOblMeasurement *found = &mt_judge(item)->measured;
    /* The error of the width is 2 % of 0.1 mm. */
    const int64_t high = density(10.0, 0.1 * 0.035);
    CHECK(found->low + found->error >= high && found->low + found->error < high / 40 * 41,
          "the upper limit has the thin branch");
    CHECK(mt_note_has(item, "VIN carries 10 A on each path between two pads. The smallest "
                            "cross-section has a width of 0.1 mm"),
          "the branch is not on the way to J3");
}

/* ---- Holes ----------------------------------------------------------------------------- */

/* The track goes to the bottom and up again through one via at each end. */
static void with_vias(double width)
{
    ct_clear();
    ct_part("J1", ct_at(10.0, 10.0), ct_at(3.0, 3.0), "VIN");
    ct_part("J2", ct_at(40.0, 10.0), ct_at(3.0, 3.0), "VIN");
    ct_track("T1", "F.Cu", ct_at(10.0, 10.0), ct_at(18.0, 10.0), 2.0);
    ct_track("T2", "B.Cu", ct_at(18.0, 10.0), ct_at(32.0, 10.0), width);
    ct_track("T3", "F.Cu", ct_at(32.0, 10.0), ct_at(40.0, 10.0), 2.0);
    ct_via("V1", ct_at(18.0, 10.0));
    ct_via("V2", ct_at(32.0, 10.0));
    ct_write();
}

static void test_vias(void)
{
    mt_board();
    with_vias(1.0);
    CHECK(mt_open(), "open the board");
    const uint32_t item = density_item("S:=VIN", 10, 1000);
    mt_expect(item, CP_OBL_NOT_CHECKED, density(10.0, 1.0 * 0.035), 1);
    mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_INCOMPLETE);
    CHECK(mt_note_has(item, "The board file does not give the thickness of their plating"),
          "the note names the input");
    const uint32_t bad = density_item("S:=VIN V:J1.1", 10, 100);
    mt_expect(bad, CP_OBL_FAIL, density(10.0, 1.0 * 0.035), 1);
    mt_again();
    with_vias(2.0);
    CHECK(mt_open(), "open the board with a wide track");
    mt_expect(item, CP_OBL_NOT_CHECKED, density(10.0, 2.0 * 0.035), 1);
    /* A via that no current goes through has no effect. */
    mt_again();
    one_track("F.Cu", 1.0);
    ct_clear();
    ct_track("T9", "B.Cu", ct_at(25.0, 15.5), ct_at(25.0, 30.0), 1.0);
    ct_via("V9", ct_at(25.0, 15.5));
    ct_write();
    CHECK(mt_open(), "open the board with a stub");
    mt_expect(item, CP_OBL_PASS, density(10.0, 1.0 * 0.035), 1);
}

/* The hole of J3 is the only connection of the two tracks. */
static void test_plated_way(void)
{
    mt_board();
    ct_clear();
    ct_part("J1", ct_at(10.0, 10.0), ct_at(3.0, 3.0), "VIN");
    ct_plated("J3", ct_at(25.0, 10.0), 3.0, "VIN");
    ct_plated("J2", ct_at(40.0, 10.0), 3.0, "VIN");
    ct_track("T1", "F.Cu", ct_at(10.0, 10.0), ct_at(25.0, 10.0), 1.0);
    ct_track("T2", "B.Cu", ct_at(25.0, 10.0), ct_at(40.0, 10.0), 1.0);
    ct_write();
    CHECK(mt_open(), "open the board");
    mt_expect_reason(density_item("S:J1.1 V:J2.1", 1, 100), CP_OBL_NOT_CHECKED,
                     CP_OBL_REASON_INCOMPLETE);
    mt_expect_reason(density_item("S:=VIN", 1, 100), CP_OBL_NOT_CHECKED,
                     CP_OBL_REASON_INCOMPLETE);
    CHECK(mt_judge(density_item("S:J1.1 V:J3.1", 1, 100))->state == CP_OBL_PASS,
          "the hole of an end is not in the path");
}

/* ---- Missing inputs -------------------------------------------------------------------- */

static void test_no_input(void)
{
    mt_board();
    one_track("F.Cu", 1.0);
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_CURRENT_DENSITY, "S:=VIN", -1, 100 * DENSITY);
    CHECK(mt_judge(item)->state == CP_OBL_NOT_CHECKED && !mt_judge(item)->measured.has_value,
          "no current");
    CHECK(mt_note_has(item, "The obligation gives no current."), "the note names the current");
    /* The current is not a part of the copper, but the answer must follow it. */
    mt_input(item, CP_OBL_INPUT_CURRENT, 1 * AMPERE);
    mt_expect(item, CP_OBL_PASS, density(1.0, 0.035), 1);
    mt_input(item, CP_OBL_INPUT_CURRENT, 5 * AMPERE);
    mt_expect(item, CP_OBL_FAIL, density(5.0, 0.035), 1);
}

/* The same board without a stackup, or with a layer without a thickness. */
static void other_stack(const char *setup)
{
    mt_again_empty();
    mt_add("(kicad_pcb (version 20260206) (generator \"pcbnew\") (generator_version \"10.0\")\n"
           "(general (thickness 1.6))\n(layers (0 \"F.Cu\" signal) (2 \"B.Cu\" signal)"
           " (25 \"Edge.Cuts\" user))\n(setup %s)\n", setup);
    one_track("F.Cu", 1.0);
}

static void test_no_stackup(void)
{
    mt_board();
    other_stack("(stackup (layer \"F.Cu\" (type \"copper\") (thickness 0.07))\n"
                "(layer \"dielectric 1\" (type \"core\") (thickness 1.5) (epsilon_r 4.4))\n"
                "(layer \"B.Cu\" (type \"copper\") (thickness 0.07)))");
    CHECK(mt_open(), "open the board");
    const uint32_t item = density_item("S:=VIN", 10, 200);
    mt_expect(item, CP_OBL_PASS, density(10.0, 0.07), 1);
    other_stack("");
    CHECK(mt_open(), "open the board without a stackup");
    mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NOTHING_EXAMINED);
    CHECK(!mt_judge(item)->measured.has_value && mt_judge(item)->measured.incomplete
          && mt_note_has(item, "does not give the thickness of each copper layer"),
          "no thickness, no value");
}

/* A pad without copper to the others, and an unfilled zone. */
static void test_open_path(void)
{
    mt_board();
    one_track("F.Cu", 1.0);
    ct_part("J3", ct_at(60.0, 60.0), ct_at(1.0, 1.0), "VIN");
    CHECK(mt_open(), "open the board");
    const uint32_t item = density_item("S:=VIN", 1, 100);
    mt_expect(item, CP_OBL_NOT_CHECKED, density(1.0, 0.035), 1);
    CHECK(mt_note_has(item, "VIN is not completely routed"), "the note says so");
    mt_again();
    one_track("F.Cu", 1.0);
    mt_add("(zone (net \"VIN\") (layer \"B.Cu\") (uuid zone) (hatch edge 0.5)\n"
           "(connect_pads (clearance 0.2)) (min_thickness 0.2) (fill yes (thermal_gap 0.3)\n"
           " (thermal_bridge_width 0.3)) (polygon (pts (xy 5 5) (xy 45 5) (xy 45 40))))\n");
    CHECK(mt_open(), "open the board with an unfilled zone");
    CHECK(mt_judge(item)->state == CP_OBL_NOT_CHECKED && !mt_judge(item)->measured.has_value,
          "copper is missing");
}

/* ---- Two nets -------------------------------------------------------------------------- */

/* The path goes through the fuse F1. The net behind it is narrower. */
static void test_two_nets(void)
{
    mt_board();
    ct_clear();
    ct_part("J1", ct_at(10.0, 10.0), ct_at(2.0, 2.0), "VIN");
    mt_two_pads("F1", "3A", ct_at(30.0, 10.0), 0, "VIN", "VF");
    ct_part("U1", ct_at(50.0, 10.0), ct_at(2.0, 2.0), "VF");
    ct_track("T1", "F.Cu", ct_at(10.0, 10.0), ct_at(29.2, 10.0), 0.8);
    ct_net("VF");
    ct_track("T2", "F.Cu", ct_at(30.8, 10.0), ct_at(50.0, 10.0), 0.4);
    ct_write();
    CHECK(mt_open(), "open the board");
    const uint32_t item = density_item("S:F1 V:J1.1 V:U1.1", 3, 200);
    mt_expect(item, CP_OBL_FAIL, density(3.0, 0.4 * 0.035), 1);
    CHECK(mt_note_has(item, "VF carries 3 A"), "the note has the worst net");
    CHECK(mt_judge(item)->measured.examined == 2U, "one way on each net");
}

/* ---- The temperature ------------------------------------------------------------------- */

/* Only a limit below the ambient temperature gives a result. */
static void test_temperature(void)
{
    mt_board();
    one_track("F.Cu", 1.0);
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_CURRENT_TEMPERATURE, "S:=VIN", -1, 100 * DEGREE);
    mt_input(item, CP_OBL_INPUT_CURRENT, 5 * AMPERE);
    CHECK(mt_judge(item)->state == CP_OBL_NOT_CHECKED && !mt_judge(item)->measured.has_value
          && mt_note_has(item, "The obligation gives no ambient temperature."), "no input");
    mt_input(item, CP_OBL_INPUT_AMBIENT, 85 * DEGREE);
    mt_expect(item, CP_OBL_NOT_CHECKED, 85 * DEGREE, 0);
    mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_INCOMPLETE);
    CHECK(mt_note_has(item, "not colder than the ambient temperature of 85 degC. The check does "
                            "not calculate how much hotter it is: this needs the cooling"),
          "the note names the missing inputs");
    mt_input(item, CP_OBL_INPUT_AMBIENT, 101 * DEGREE);
    mt_expect(item, CP_OBL_FAIL, 101 * DEGREE, 0);
}

void test_current_density(void)
{
    test_pour();
    test_layers();
    test_two_tracks();
    test_one_track_at_end();
    test_two_layers();
    test_thin_layer();
    test_corner();
    test_pad_in_opening();
    test_track_wider_than_pad();
    test_three_pads();
    test_branch_of_three();
    test_vias();
    test_plated_way();
    test_no_input();
    test_no_stackup();
    test_open_path();
    test_two_nets();
    test_temperature();
}
