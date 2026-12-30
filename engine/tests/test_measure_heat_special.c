#include "test_measure_current.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/measure_work.h"

/* Special layouts for the copper that cools a part. The thermal pad U1.9 is 4 mm x 4 mm with
 * the center at (30, 30), on the top side. */

enum {
    AROUND = 9 /* The openings around four plated holes: see round_holes. */
};

static const CpBoardPoint middle = {30 * MM, 30 * MM};
/* A plane from (1, 1) to (99, 79) has an area of 98 x 78 = 7644 mm2. */
static const CpBoardBox full = {{1 * MM, 1 * MM}, {99 * MM, 79 * MM}};
static const int64_t full_area = (int64_t)7644 * MM;

static void part(const char *name, CpBoardPoint at, const char *pads)
{
    mt_add("(footprint \"T:U\" (layer \"F.Cu\") (uuid %s) (at %.6f %.6f)\n"
           "(property \"Reference\" \"%s\" (at 0 0) (layer \"F.SilkS\"))\n%s)\n",
           name, (double)at.x / 1e6, (double)at.y / 1e6, name, pads);
}

/* The thermal part, with more pads. */
static void thermal(const char *more)
{
    static char pads[1024];
    (void)snprintf(pads, sizeof pads, "(pad \"9\" smd rect (at 0 0) (size 4 4) (layers \"F.Cu\")"
                   " (net \"GND\") (uuid U1_9))\n%s", more);
    part("U1", middle, pads);
}

/* A via from the top to In1.Cu, or from In1.Cu to the bottom. */
static void short_via(const char *name, CpBoardPoint at, bool top)
{
    mt_add("(via %s (at %.6f %.6f) (size 0.6) (drill 0.3) (layers \"%s\" \"%s\") (net \"GND\")"
           " (uuid %s))\n", top ? "blind" : "buried", (double)at.x / 1e6, (double)at.y / 1e6,
           top ? "F.Cu" : "In1.Cu", top ? "In1.Cu" : "B.Cu", name);
}

static uint32_t contact_item(void)
{
    return mt_obligation(CP_OBL_HEAT_PLANE_CONTACT, "S:U1", (int64_t)1000 * MM, -1);
}

static uint32_t via_item(void)
{
    return mt_obligation(CP_OBL_HEAT_PAD_VIAS, "S:U1", 1 * MM, -1);
}

/* ---- Vias -------------------------------------------------------------------------------- */

/* The plane is on the bottom. V1 does not go to it, and V2 does not touch the thermal pad. */
static void test_short_vias(void)
{
    for (int i = 0; i < 2; ++i) {
        mt_board();
        thermal("");
        short_via("V1", ct_at(29.0, 29.0), true);
        short_via("V2", ct_at(31.0, 31.0), false);
        mt_plane("GND", "B.Cu", full, NULL, 0U);
        if (i == 1) {
            mt_via("V3", ct_at(31.0, 29.0), "GND");
        }
        CHECK(mt_open(), "open the board");
        mt_expect(via_item(), i == 1 ? CP_OBL_PASS : CP_OBL_FAIL, i * MM, 0);
        mt_expect(contact_item(), i == 1 ? CP_OBL_PASS : CP_OBL_FAIL, i * full_area, 0);
    }
}

/* Two planes of the same size with a small hole, so their areas have an error. The one with
 * more vias counts. */
static void test_equal_planes(void)
{
    const CpBoardBox hole = ct_box(60.0, 60.0, 60.5, 60.5);
    mt_board();
    thermal("");
    short_via("V1", ct_at(29.0, 29.0), true);
    short_via("V2", ct_at(31.0, 31.0), true);
    mt_via("V3", ct_at(31.0, 29.0), "GND");
    mt_plane("GND", "In1.Cu", full, &hole, 1U);
    mt_plane("GND", "B.Cu", full, &hole, 1U);
    CHECK(mt_open(), "open the board");
    const uint32_t item = contact_item();
    mt_expect(item, CP_OBL_PASS, full_area - 250 * 1000, 0);
    CHECK(mt_judge(item)->measured.error > 0, "a small hole can be a part of a curve");
    mt_expect(via_item(), CP_OBL_PASS, 3 * MM, 0);
}

/* The vias must go to filled copper on another layer. */
static void test_other_copper(void)
{
    static const char wide[] = "(pad \"1\" smd rect (at 0 0) (size 8 8) (layers \"B.Cu\")"
                               " (net \"GND\") (uuid J1_1))\n";
    mt_board();
    thermal("");
    mt_via("V1", middle, "GND");
    mt_plane("GND", "F.Cu", full, NULL, 0U);
    part("J1", middle, wide);
    CHECK(mt_open(), "open the board with a pad on the bottom");
    const uint32_t vias = via_item();
    const uint32_t contact = contact_item();
    mt_expect(vias, CP_OBL_FAIL, 0, 0);
    mt_expect(contact, CP_OBL_FAIL, 0, 0);
    mt_again();
    thermal("");
    mt_via("V1", middle, "GND");
    mt_add("(gr_line (start 30 30) (end 60 30) (stroke (width 8) (type solid))"
           " (layer \"B.Cu\") (net \"GND\") (uuid G1))\n");
    CHECK(mt_open(), "open the board with a drawn line");
    mt_expect(vias, CP_OBL_FAIL, 0, 0);
    mt_again();
    thermal("");
    mt_via("V1", middle, "GND");
    mt_add("(gr_rect (start 20 20) (end 40 40) (stroke (width 0) (type solid)) (fill yes)"
           " (layer \"B.Cu\") (net \"GND\") (uuid G1))\n");
    CHECK(mt_open(), "open the board with a drawn area");
    mt_expect(contact, CP_OBL_FAIL, 400 * MM, 0);
    mt_expect(vias, CP_OBL_PASS, 1 * MM, 0);
}

/* ---- Pads -------------------------------------------------------------------------------- */

/* A second pad of the pin. It belongs to the thermal pad if it has 1/4 of its area. */
static void test_second_pad(void)
{
    static const char *const more[2] = {
        "(pad \"9\" smd rect (at 6 0) (size 0.8 0.8) (layers \"F.Cu\") (net \"GND\")"
        " (uuid U1_9b))\n",
        "(pad \"9\" smd rect (at 6 0) (size 2 2) (layers \"F.Cu\") (net \"GND\")"
        " (uuid U1_9b))\n"};
    for (int i = 0; i < 2; ++i) {
        mt_board();
        thermal(more[i]);
        mt_via("V1", ct_at(36.0, 30.0), "GND");
        mt_plane("GND", "In1.Cu", full, NULL, 0U);
        CHECK(mt_open(), "open the board");
        mt_expect(via_item(), i == 1 ? CP_OBL_PASS : CP_OBL_FAIL, i * MM, 0);
    }
}

/* Three equal pads. The first and the last one belong to the same pin. */
static void test_three_pads(void)
{
    mt_board();
    part("U1", middle,
         "(pad \"1\" smd rect (at 0 0) (size 3 3) (layers \"F.Cu\") (net \"GND\") (uuid P1))\n"
         "(pad \"2\" smd rect (at 5 0) (size 3 3) (layers \"F.Cu\") (net \"VDD\") (uuid P2))\n"
         "(pad \"1\" smd rect (at 9 0) (size 3 3) (layers \"F.Cu\") (net \"GND\") (uuid P3))\n");
    mt_via("V1", middle, "GND");
    mt_plane("GND", "In1.Cu", full, NULL, 0U);
    CHECK(mt_open(), "open the board");
    mt_expect_reason(via_item(), CP_OBL_NOT_CHECKED, CP_OBL_REASON_NOTHING_EXAMINED);
    CHECK(mt_note_has(via_item(), "U1 has several largest pads. Name its thermal pin."),
          "the note");
    mt_expect(mt_obligation(CP_OBL_HEAT_PAD_VIAS, "S:U1.1", 1 * MM, -1), CP_OBL_PASS, 1 * MM, 0);
}

/* A small pad of the same net is directly beside the thermal pad, but it does not touch it. */
static void test_near_pad(void)
{
    mt_board();
    thermal("(pad \"3\" smd rect (at 2.4 0) (size 0.4 0.4) (layers \"F.Cu\") (net \"GND\")"
            " (uuid U1_3))\n");
    CHECK(mt_open(), "open the board");
    mt_expect(mt_obligation(CP_OBL_HEAT_COPPER_AREA, "S:U1.9", 17 * MM, -1), CP_OBL_FAIL,
              16 * MM, 0);
}

/* ---- Openings beside a via --------------------------------------------------------------- */

/* The via has no spokes. The clearance hole of V2 touches it, or there are four such holes at
 * 0.7 mm from it. */
static void test_no_spokes(void)
{
    static const char *const names[4] = {"V2", "V3", "V4", "V5"};
    static const double x[4] = {31.5, 28.5, 30.0, 30.0};
    static const double y[4] = {30.0, 30.0, 31.5, 28.5};
    for (int i = 0; i < 2; ++i) {
        const double near = i == 0 ? 0.7 : 0.0;
        const int count = i == 0 ? 1 : 4;
        CpBoardBox holes[4];
        mt_board();
        thermal("");
        mt_via("V1", middle, "GND");
        for (int k = 0; k < count; ++k) {
            holes[k] = ct_box(x[k] - 0.5 - near, y[k] - 0.5, x[k] + 0.5 - near, y[k] + 0.5);
            mt_via(names[k], ct_at(x[k] - near, y[k]), "VDD");
        }
        mt_plane("GND", "In1.Cu", full, holes, (size_t)count);
        CHECK(mt_open(), "open the board");
        const uint32_t item = contact_item();
        mt_expect(item, CP_OBL_PASS, full_area - (int64_t)count * MM, 0);
        CHECK(!mt_note_has(item, "spokes"), "no spokes");
    }
}

/* The number of square millimetres behind the neck, from the note. */
static double area_behind(uint32_t item)
{
    static const char start[] = " mm are ";
    const char *at = strstr(mt_answer(item)->note, start);
    CHECK(at != NULL, "the note has the area behind the neck");
    return at != NULL ? strtod(at + sizeof start - 1U, NULL) : 0.0;
}

/* The area of 18 mm x 18 mm at the pad has a neck of 3 mm x 1 mm. V9 of another net has a
 * clearance hole behind the neck. */
static void test_hole_behind(void)
{
    const CpBoardBox slots[6] = {
        ct_box(20.0, 20.0, 40.0, 21.0), ct_box(20.0, 39.0, 40.0, 40.0),
        ct_box(20.0, 21.0, 21.0, 39.0), ct_box(39.0, 21.0, 40.0, 28.5),
        ct_box(39.0, 31.5, 40.0, 39.0), ct_box(59.0, 59.0, 61.0, 61.0)};
    mt_board();
    thermal("");
    mt_via("V1", middle, "GND");
    mt_via("V9", ct_at(60.0, 60.0), "VDD");
    mt_plane("GND", "In1.Cu", full, slots, 6U);
    CHECK(mt_open(), "open the board");
    const uint32_t item = contact_item();
    /* The slots have 400 - 324 - 3 mm2, and the hole has 4 mm2. */
    const double all = 7644.0 - 73.0 - 4.0;
    CHECK(fabs((double)mt_judge(item)->measured.low / 1e6 + area_behind(item) - all) < 0.002,
          "all copper of the plane is at the pad or behind the neck");
}

/* ---- Reliefs of round pads ----------------------------------------------------------------- */

/* Four plated holes of one pin with round pads of 1 mm and a pitch of 1.4 mm. The spokes are
 * 0.8 mm wide, so the openings do not touch the pads, but they are narrower than the pads. The
 * openings between two pads belong to both reliefs. They have 0.36 + 4 x 0.24 + 4 x 0.16 =
 * 1.96 mm2. */
static void round_holes(const char *name, CpBoardPoint at, CpBoardBox *openings)
{
    static const double from[3] = {-1.5, -0.3, 1.1};
    static const double to[3] = {-1.1, 0.3, 1.5};
    static char pads[1024];
    size_t length = 0U;
    for (int i = 0; i < 4; ++i) {
        const int used = snprintf(pads + length, sizeof pads - length,
                                  "(pad \"1\" thru_hole circle (at %.1f %.1f) (size 1 1)"
                                  " (drill 0.5) (layers \"*.Cu\") (net \"GND\") (uuid %s_%d))\n",
                                  (i & 1) != 0 ? 0.7 : -0.7, (i & 2) != 0 ? 0.7 : -0.7, name, i);
        length += used > 0 ? (size_t)used : 0U;
    }
    part(name, at, pads);
    const double x = (double)at.x / 1e6;
    const double y = (double)at.y / 1e6;
    for (int i = 0; i < (int)AROUND; ++i) {
        openings[i] = ct_box(x + from[i % 3], y + from[i / 3], x + to[i % 3], y + to[i / 3]);
    }
}

static void test_round_reliefs(void)
{
    CpBoardBox openings[2 * AROUND];
    mt_board();
    round_holes("J1", middle, openings);
    mt_plane("GND", "In1.Cu", full, openings, (size_t)AROUND);
    CHECK(mt_open(), "open the board");
    const uint32_t first = mt_obligation(CP_OBL_HEAT_COPPER_AREA, "S:J1", (int64_t)1000 * MM, -1);
    mt_expect(first, CP_OBL_PASS, full_area - 1960 * 1000, 0);
    /* J2 has the same holes. The plane between its openings is narrower than a pad, so the
     * square of 2.2 mm to 3 mm at the other part does not count. */
    mt_again();
    round_holes("J1", middle, openings);
    round_holes("J2", ct_at(70.0, 50.0), &openings[AROUND]);
    mt_plane("GND", "In1.Cu", full, openings, (size_t)2 * (size_t)AROUND);
    CHECK(mt_open(), "open the board with two parts");
    const uint32_t second = mt_obligation(CP_OBL_HEAT_COPPER_AREA, "S:J2", (int64_t)1000 * MM,
                                          -1);
    const int64_t wanted = full_area - 1960 * 1000 - (4840 * 1000 + 9 * MM) / 2;
    mt_expect(first, CP_OBL_PASS, wanted, 2080 * 1000);
    mt_expect(second, CP_OBL_PASS, wanted, 2080 * 1000);
}

/* The relief of J1.1 has a pad of 1 mm, a gap of 0.3 mm and spokes of 0.4 mm. A channel goes
 * from it to a frame, which has only one space of 0.6 mm. The frame is no relief, so it stays
 * open: the pad connects only to the square of 7 mm in the frame. */
static void test_open_relief(void)
{
    /* The channel goes up, down, left or right. The result must not follow the
     * direction. */
    const CpBoardBox channels[4] = {
        ct_box(30.5, 26.5, 30.7, 29.2), ct_box(29.3, 30.8, 29.5, 33.5),
        ct_box(26.5, 29.3, 29.2, 29.5), ct_box(30.8, 30.5, 33.5, 30.7)};
    CpBoardBox openings[14] = {
        ct_box(29.2, 29.2, 29.8, 29.5), ct_box(29.2, 29.5, 29.5, 29.8),
        ct_box(30.2, 29.2, 30.8, 29.5), ct_box(30.5, 29.5, 30.8, 29.8),
        ct_box(29.2, 30.5, 29.8, 30.8), ct_box(29.2, 30.2, 29.5, 30.5),
        ct_box(30.2, 30.5, 30.8, 30.8), ct_box(30.5, 30.2, 30.8, 30.5),
        ct_box(26.0, 26.0, 34.0, 26.5), ct_box(26.0, 33.5, 34.0, 34.0),
        ct_box(26.0, 26.5, 26.5, 33.5), ct_box(33.5, 26.5, 34.0, 30.2),
        ct_box(33.5, 30.8, 34.0, 33.5), {{0, 0}, {0, 0}}};
    for (int i = 0; i < 4; ++i) {
        openings[13] = channels[i];
        mt_board();
        part("J1", middle, "(pad \"1\" thru_hole rect (at 0 0) (size 1 1) (drill 0.5)"
             " (layers \"*.Cu\") (net \"GND\") (uuid J1_1))\n");
        mt_plane("GND", "In1.Cu", full, openings, 14U);
        CHECK(mt_open(), "open the board");
        const uint32_t item = mt_obligation(CP_OBL_HEAT_COPPER_AREA, "S:J1", 100 * MM, -1);
        /* The channel has 0.54 mm2, the gaps have 1.56 - 0.48 mm2, and the space 0.3 mm2. */
        mt_expect(item, CP_OBL_FAIL, 49 * MM - 1620 * 1000 + 150 * 1000, 150 * 1000);
    }
}

/* The same relief in a closed frame with one space of 1.2 mm. The channel goes through the middle
 * of this space, so the copper beside it is narrower than the pad. If the channel counted as a
 * part of the relief, the pad would connect to the complete plane. Some parts of the edge of
 * this opening are at the pad, and others are far from it. */
static void test_long_relief(void)
{
    for (int i = 0; i < 8; ++i) {
        const double at = i < 4 ? 29.35 : 30.65; /* The channel is beside the middle. */
        CpBoardBox openings[14] = {
            ct_box(29.2, 29.2, 29.8, 29.5), ct_box(29.2, 29.5, 29.5, 29.8),
            ct_box(30.2, 29.2, 30.8, 29.5), ct_box(30.5, 29.5, 30.8, 29.8),
            ct_box(29.2, 30.5, 29.8, 30.8), ct_box(29.2, 30.2, 29.5, 30.5),
            ct_box(30.2, 30.5, 30.8, 30.8), ct_box(30.5, 30.2, 30.8, 30.5)};
        /* The channel and the frame, with the space on the top. The directions of the axes
         * change below. */
        const double sides[6][4] = {
            {at - 0.1, 27.0, at + 0.1, 29.2}, {27.5, 27.5, at - 0.6, 27.7},
            {at + 0.6, 27.5, 32.5, 27.7},     {27.5, 32.3, 32.5, 32.5},
            {27.5, 27.7, 27.7, 32.3},         {32.3, 27.7, 32.5, 32.3}};
        for (int k = 0; k < 6; ++k) {
            const double *box = sides[k];
            const bool down = (bool)((i & 1) != 0);
            const double low = down ? 60.0 - box[3] : box[1];
            const double high = down ? 60.0 - box[1] : box[3];
            openings[8 + k] = (i & 2) != 0 ? ct_box(low, box[0], high, box[2])
                                           : ct_box(box[0], low, box[2], high);
        }
        mt_board();
        part("J1", middle, "(pad \"1\" thru_hole rect (at 0 0) (size 1 1) (drill 0.5)"
             " (layers \"*.Cu\") (net \"GND\") (uuid J1_1))\n");
        mt_plane("GND", "In1.Cu", full, openings, 14U);
        CHECK(mt_open(), "open the board");
        const uint32_t item = mt_obligation(CP_OBL_HEAT_COPPER_AREA, "S:J1", 100 * MM, -1);
        /* 4.6 mm x 4.6 mm without the four gaps of 0.27 mm2 and 1.5 mm of the channel. */
        mt_expect(item, CP_OBL_FAIL, 21160 * 1000 - 1080 * 1000 - 300 * 1000, 0);
    }
}

/* ---- A relief that is only partly at the area ---------------------------------------------- */

/* The zone ends beside the pad, so two of the four gaps of the relief are open. The closed one is between the spokes on
 * the right and at the bottom. The copper behind them has a neck that is narrower than the pad, so the area is that of the
 * pad and of a part of the gap. The gap is no copper, and its other part is not in the area. So the area is never smaller
 * than the pad. */
static void test_part_of_relief(void)
{
    const double left = 16.4;
    const double top = 17.6;
    for (int i = 0; i < 6; ++i) {
        const double gap = i < 3 ? 1.0 : 0.5;
        const double wide = 6.0 - 0.5 * (double)(i % 3); /* The size of the pad is wide x high. */
        const double high = 5.0 - 0.3 * (double)(i % 3);
        const double right = 20.0 + wide / 2.0;
        const double down = 20.0 + high / 2.0;
        static char pads[256];
        mt_board();
        (void)snprintf(pads, sizeof pads, "(pad \"1\" smd rect (at 0 0) (size %.3f %.3f) (layers \"F.Cu\")"
                       " (net \"GND\") (uuid U1_1))\n", wide, high);
        part("U1", ct_at(20.0, 20.0), pads);
        mt_plane("GND", "F.Cu", ct_box(left, down + gap, right + gap + 1.0, down + gap + 2.0), NULL, 0U);
        mt_plane("GND", "F.Cu", ct_box(right + gap, top, right + gap + 1.0, down + gap + 2.0), NULL, 0U);
        mt_plane("GND", "F.Cu", ct_box(19.6, down - 0.1, 20.4, down + gap + 0.1), NULL, 0U);
        mt_plane("GND", "F.Cu", ct_box(right - 0.1, 19.6, right + gap + 0.1, 20.4), NULL, 0U);
        CHECK(mt_open(), "open the board");
        const int64_t pad = llround(wide * high * 1e6);
        const uint32_t item = mt_obligation(CP_OBL_HEAT_COPPER_AREA, "S:U1.1", pad - 2 * MM, -1);
        const CpOblResult *judged = mt_judge(item);
        const CpOblMeasurement *value = &judged->measured;
        const bool good = (bool)(judged->state == CP_OBL_PASS && value->low + value->error >= pad
                                 && value->low - value->error <= pad + 2 * MM);
        CHECK(good, "the area is not smaller than the pad");
        if (!good) {
            printf("     board %d: %.4f mm2, error %.4f, pad %.4f: %s\n", i, (double)value->low / 1e6,
                   (double)value->error / 1e6, (double)pad / 1e6, value->note);
        }
    }
}

/* Two squares with a connection of 3 mm, which is narrower than the pad of 4 mm. The clearance hole of a via is in the middle
 * of the neck, so only one half of it is in the area. */
static void test_hole_on_neck(void)
{
    static const char outline[] = "(xy 20 20) (xy 34 20) (xy 34 28.5) (xy 34.2 28.5) (xy 34.2 29.5) (xy 33.5 29.5) (xy 33.5 30.5)"
                                  " (xy 34.5 30.5) (xy 34.5 29.5) (xy 34.2 29.5) (xy 34.2 28.5) (xy 38 28.5) (xy 38 20) (xy 52 20)"
                                  " (xy 52 40) (xy 38 40) (xy 38 31.5) (xy 34 31.5) (xy 34 40) (xy 20 40)";
    mt_board();
    thermal("");
    mt_add("(via (at 34 30) (size 0.6) (drill 0.3) (layers \"F.Cu\" \"B.Cu\") (net \"SIG\") (uuid V1))\n"
           "(zone (net \"GND\") (layer \"F.Cu\") (uuid neck) (hatch edge 0.5) (connect_pads yes (clearance 0.2))\n"
           "(min_thickness 0.2) (fill yes (thermal_gap 0.3) (thermal_bridge_width 0.3)) (polygon (pts %s))\n"
           "(filled_polygon (layer \"F.Cu\") (pts %s)))\n", outline, outline);
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_HEAT_COPPER_AREA, "S:U1.9", 100 * MM, -1);
    mt_expect(item, CP_OBL_PASS, 280 * MM - MM / 2, 100);
}

/* ---- One mesh for several answers -------------------------------------------------------- */

/* Eight vias of another net are around U1. The plane has a space of 3 mm between their
 * clearance holes, and the thermal pad has 4 mm. */
static void hole_ring(bool tracks)
{
    static const char *const names[8] = {"S1", "S2", "S3", "S4", "S5", "S6", "S7", "S8"};
    static const double x[8] = {26.0, 30.0, 34.0, 26.0, 34.0, 26.0, 30.0, 34.0};
    static const double y[8] = {26.0, 26.0, 26.0, 30.0, 30.0, 34.0, 34.0, 34.0};
    CpBoardBox holes[8];
    thermal("");
    mt_via("V1", middle, "GND");
    for (int i = 0; i < 8; ++i) {
        holes[i] = ct_box(x[i] - 0.5, y[i] - 0.5, x[i] + 0.5, y[i] + 0.5);
        mt_via(names[i], ct_at(x[i], y[i]), "VDD");
        if (tracks) {
            mt_track("In1.Cu", ct_at(x[i], y[i]), ct_at(x[i] + 0.05, y[i]), 200 * UM, "VDD");
        }
    }
    mt_plane("GND", "In1.Cu", full, holes, 8U);
}

/* Two rules use the same plane. Then a short track of the other net comes into each clearance
 * hole. The plane does not change. But these holes are now more than the clearance of a via, so
 * they divide the plane: only the square between them is left. Both answers must change. */
static void test_change_in_hole(void)
{
    mt_board();
    hole_ring(false);
    CHECK(mt_open(), "open the board");
    const uint32_t items[2] = {
        contact_item(), mt_obligation(CP_OBL_HEAT_PLANE_CONTACT, "S:U1.9", 1000 * MM, -1)};
    mt_expect(items[0], CP_OBL_PASS, full_area - 8 * MM, 0);
    mt_expect(items[1], CP_OBL_PASS, full_area - 8 * MM, 0);
    mt_again();
    hole_ring(true);
    CHECK(mt_open(), "open the board with the tracks");
    mt_expect(items[0], CP_OBL_FAIL, 49 * MM, 0);
    mt_expect(items[1], CP_OBL_FAIL, 49 * MM, 0);
}

/* Three parts have a thermal pad on the top, and each one has a via to the same plane. All of
 * them can use one mesh of the plane without its closed holes. */
static void test_one_mesh(void)
{
    static const char *const parts[3] = {"U1", "U2", "U3"};
    static const char *const vias[3] = {"V1", "V2", "V3"};
    static const char *const objects[3] = {"S:U1", "S:U2", "S:U3"};
    const CpBoardBox hole = ct_box(59.5, 59.5, 60.5, 60.5);
    uint32_t count = 0U;
    mt_board();
    for (int i = 0; i < 3; ++i) {
        const CpBoardPoint at = ct_at(20.0 + 20.0 * i, 30.0);
        part(parts[i], at, "(pad \"9\" smd rect (at 0 0) (size 4 4) (layers \"F.Cu\")"
                           " (net \"GND\"))\n");
        mt_via(vias[i], at, "GND");
    }
    mt_via("S1", ct_at(60.0, 60.0), "VDD");
    mt_plane("GND", "In1.Cu", full, &hole, 1U);
    CHECK(mt_open(), "open the board");
    for (int i = 0; i < 3; ++i) {
        const uint32_t item = mt_obligation(CP_OBL_HEAT_PLANE_CONTACT, objects[i], 1000 * MM, -1);
        mt_expect(item, CP_OBL_PASS, full_area - 1 * MM, 0);
        count = i == 0 ? mt_work(item)->solid_count : count;
        CHECK(mt_work(item)->solid_count == count, "the parts share the mesh");
    }
}

void test_heat_special(void)
{
    test_short_vias();
    test_equal_planes();
    test_other_copper();
    test_second_pad();
    test_three_pads();
    test_near_pad();
    test_no_spokes();
    test_hole_behind();
    test_round_reliefs();
    test_open_relief();
    test_long_relief();
    test_part_of_relief();
    test_hole_on_neck();
    test_change_in_hole();
    test_one_mesh();
}
