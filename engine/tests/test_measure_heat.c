#include "test_measure_current.h"
#include <math.h>
#include <stdio.h>

/* Copper that cools a part. The rules that need only the geometry.
 *
 * U1 has a thermal pad of 4 mm x 4 mm with the number 9 and the center at (30, 30). It is on
 * the top side with the net GND. Areas are in square millimetres. */

enum {
    VIAS = 4
};

static const CpBoardPoint middle = {30 * MM, 30 * MM};
/* A plane from (1, 1) to (99, 79) has an area of 98 x 78 = 7644 mm2. */
static const CpBoardBox full = {{1 * MM, 1 * MM}, {99 * MM, 79 * MM}};
static const int64_t full_area = (int64_t)7644 * MM;

static void part_start(const char *name, CpBoardPoint at)
{
    mt_add("(footprint \"T:U\" (layer \"F.Cu\") (uuid %s) (at %.6f %.6f)\n"
           "(property \"Reference\" \"%s\" (at 0 0) (layer \"F.SilkS\"))\n",
           name, (double)at.x / 1e6, (double)at.y / 1e6, name);
}

static void small_pads(const char *name)
{
    mt_add("(pad \"1\" smd rect (at -4 0) (size 0.8 0.4) (layers \"F.Cu\") (net \"VDD\")"
           " (uuid %s_1))\n", name);
    mt_add("(pad \"2\" smd rect (at 4 0) (size 0.8 0.4) (layers \"F.Cu\") (net \"OUT\")"
           " (uuid %s_2))\n", name);
}

/* U1 with its thermal pad. */
static void thermal_part(void)
{
    part_start("U1", middle);
    small_pads("U1");
    mt_add("(pad \"9\" smd rect (at 0 0) (size 4 4) (layers \"F.Cu\" \"F.Mask\")"
           " (net \"GND\") (uuid U1_9)))\n");
}

/* Four vias in the corners of a square with this distance from its center to each side. */
static void four_vias(double side)
{
    static const char *const names[VIAS] = {"V1", "V2", "V3", "V4"};
    ct_clear();
    ct_net("GND");
    for (int i = 0; i < (int)VIAS; ++i) {
        const double x = (i & 1) != 0 ? side : -side;
        const double y = (i & 2) != 0 ? side : -side;
        ct_via(names[i], ct_at(30.0 + x, 30.0 + y));
    }
    ct_write();
}

static bool open_with(double side)
{
    thermal_part();
    four_vias(side);
    return mt_open();
}

/* ---- O4: the vias and the plane --------------------------------------------------------- */

static void test_vias_outside(void)
{
    mt_board();
    mt_plane("GND", "In1.Cu", full, NULL, 0U);
    CHECK(open_with(2.4), "open the board");
    const uint32_t vias = mt_obligation(CP_OBL_HEAT_PAD_VIAS, "S:U1", 4 * MM, -1);
    const uint32_t contact = mt_obligation(CP_OBL_HEAT_PLANE_CONTACT, "S:U1.9",
                                           (int64_t)1000 * MM, -1);
    mt_expect(vias, CP_OBL_FAIL, 0, 0);
    CHECK(mt_judge(vias)->measured.examined == 1U, "one thermal pad");
    CHECK(mt_judge(vias)->measured.place_count == 5U, "the pad and the four vias");
    CHECK(mt_place_near(vias, middle, 0), "the place is the pad");
    CHECK(mt_note_has(vias, "No via has its center in the thermal pad U1.9. 4 vias of its net"
                            " are beside the pad."), "the note");
    mt_expect(contact, CP_OBL_FAIL, 0, 0);
    CHECK(mt_place_near(contact, middle, 0), "the place is the pad");
    CHECK(mt_predicted(contact) == full_area && mt_predicted(vias) == 4 * MM, "the new values");
    CHECK(ct_fix(vias) == 4U, "the fix moves the four vias");
    mt_again();
    mt_plane("GND", "In1.Cu", full, NULL, 0U);
    thermal_part();
    ct_write();
    CHECK(mt_open(), "open the board with the edits");
    mt_expect(vias, CP_OBL_PASS, 4 * MM, 0);
    mt_expect(contact, CP_OBL_PASS, full_area, 0);
    mt_again();
    mt_plane("GND", "In1.Cu", full, NULL, 0U);
    CHECK(open_with(1.2), "open the corrected board");
    mt_expect(vias, CP_OBL_PASS, 4 * MM, 0);
    CHECK(mt_judge(vias)->measured.place_count == 1U, "only the pad");
    mt_expect(contact, CP_OBL_PASS, full_area, 0);
    CHECK(mt_note_has(contact, "4 vias in the thermal pad U1.9 connect to 7644 mm2 of GND on"
                               " In1.Cu."), "the note");
}

/* The center of a via on the edge of the pad is in it, and 1 nm more is outside. */
static void test_edge_of_pad(void)
{
    static const double sides[2] = {2.0, 2.000001};
    for (int i = 0; i < 2; ++i) {
        mt_board();
        mt_plane("GND", "In1.Cu", full, NULL, 0U);
        CHECK(open_with(sides[i]), "open the board");
        const uint32_t vias = mt_obligation(CP_OBL_HEAT_PAD_VIAS, "S:U1", 4 * MM, -1);
        mt_expect(vias, i == 0 ? CP_OBL_PASS : CP_OBL_FAIL, i == 0 ? 4 * MM : 0, 0);
    }
}

/* Vias of another net do not count, and the plane of another net neither. */
static void test_other_net(void)
{
    mt_board();
    mt_plane("VDD", "In1.Cu", full, NULL, 0U);
    thermal_part();
    mt_via("V1", ct_at(29.0, 30.0), "GND");
    mt_via("V2", ct_at(31.0, 30.0), "VDD");
    CHECK(mt_open(), "open the board");
    const uint32_t vias = mt_obligation(CP_OBL_HEAT_PAD_VIAS, "S:U1", 1 * MM, -1);
    const uint32_t contact = mt_obligation(CP_OBL_HEAT_PLANE_CONTACT, "S:U1", 1 * MM, -1);
    mt_expect(vias, CP_OBL_FAIL, 0, 0);
    mt_expect(contact, CP_OBL_FAIL, 0, 0);
    CHECK(mt_note_has(contact, "No via reaches filled copper"), "the note");
}

/* ---- Necks and holes -------------------------------------------------------------------- */

/* A square around a point. */
static CpBoardBox around(CpBoardPoint at, int32_t half)
{
    const CpBoardBox box = {{at.x - half, at.y - half}, {at.x + half, at.y + half}};
    return box;
}

/* A fence of 8 vias around the pad, with 4 mm from via to via. Each hole is 1 mm wide, so 3 mm
 * of copper stay between two holes. The pad is 4 mm wide. Another hole is far from U1. */
static bool open_fence(bool more)
{
    CpBoardBox holes[9] = {{{0, 0}, {0, 0}}};
    size_t count = 0U;
    for (int i = 0; i < 9; ++i) {
        const char name[4] = {'S', (char)('A' + i), 'X', '\0'};
        const CpBoardPoint at = ct_at(26.0 + 4.0 * (double)(i % 3), 26.0 + 4.0 * (double)(i / 3));
        if (i != 4) {
            mt_via(name, at, "SIG");
            holes[count] = around(at, 500 * UM);
            count++;
        }
    }
    holes[count] = ct_box(60.0, 40.0, 70.0, 50.0);
    mt_plane("GND", "In1.Cu", full, holes, more ? count + 1U : count);
    return open_with(1.0);
}

static void test_single_holes(void)
{
    mt_board();
    CHECK(open_fence(false), "open the board");
    const uint32_t contact = mt_obligation(CP_OBL_HEAT_PLANE_CONTACT, "S:U1",
                                           (int64_t)7000 * MM, -1);
    mt_expect(contact, CP_OBL_PASS, full_area - (int64_t)8 * MM, 0);
    mt_again();
    CHECK(open_fence(true), "open the board with one more hole");
    mt_expect(contact, CP_OBL_PASS, full_area - (int64_t)108 * MM, 0);
}

/* The plane has a frame of slots around the pad, from 20 to 40 mm. Only on the right side is
 * a space, with this height. The inner side of the frame is 18 mm x 18 mm. */
static void frame(double space)
{
    const CpBoardBox slots[5] = {
        ct_box(20.0, 20.0, 40.0, 21.0), ct_box(20.0, 39.0, 40.0, 40.0),
        ct_box(20.0, 21.0, 21.0, 39.0), ct_box(39.0, 21.0, 40.0, 30.0 - 0.5 * space),
        ct_box(39.0, 30.0 + 0.5 * space, 40.0, 39.0)};
    mt_plane("GND", "In1.Cu", full, slots, 5U);
}

static void test_neck(void)
{
    mt_board();
    frame(3.9);
    CHECK(open_with(1.0), "open the board");
    const uint32_t contact = mt_obligation(CP_OBL_HEAT_PLANE_CONTACT, "S:U1",
                                           (int64_t)1000 * MM, -1);
    /* The neck is a line somewhere in the space of 1 mm x 3.9 mm. */
    mt_expect(contact, CP_OBL_FAIL, (int64_t)324 * MM + 1950 * 1000, 1950 * 1000);
    CHECK(mt_note_has(contact, "Behind a neck of 3.9 mm are "), "the note");
    CHECK(mt_judge(contact)->measured.place_count == 2U, "the pad and the neck");
    mt_again();
    frame(4.0);
    CHECK(open_with(1.0), "open the corrected board");
    /* The frame has 400 - 324 mm2, without the space of 4 mm2. */
    mt_expect(contact, CP_OBL_PASS, full_area - (int64_t)72 * MM, 0);
}

/* A room with a door in each of its corners. So each corner of the room belongs to a neck. */
static void test_doors(void)
{
    const CpBoardBox walls[4] = {
        ct_box(23.0, 20.0, 37.0, 21.0), ct_box(23.0, 39.0, 37.0, 40.0),
        ct_box(20.0, 23.0, 21.0, 37.0), ct_box(39.0, 23.0, 40.0, 37.0)};
    mt_board();
    mt_plane("GND", "In1.Cu", full, walls, 4U);
    CHECK(open_with(1.0), "open the board");
    const uint32_t contact = mt_obligation(CP_OBL_HEAT_PLANE_CONTACT, "S:U1",
                                           (int64_t)1000 * MM, -1);
    /* A square of 18 mm without four triangles of 2 mm x 2 mm. */
    mt_expect(contact, CP_OBL_FAIL, (int64_t)316 * MM, 0);
    CHECK(mt_note_has(contact, "Behind a neck of 2.828427 mm"), "the diagonal of 2 mm");
}

/* One layer has an octagon that is a little wider than the pad. The other one has a strip that is a little narrower. It is
 * not sure if the strip is an area, so the value goes up to the largest square in it. */
static void test_narrow_and_small(void)
{
    const CpBoardBox piece = ct_box(27.99, 27.99, 32.01, 32.01);
    const CpBoardBox corners[4] = {
        ct_box(27.99, 27.99, 28.5, 28.5), ct_box(31.5, 27.99, 32.01, 28.5),
        ct_box(27.99, 31.5, 28.5, 32.01), ct_box(31.5, 31.5, 32.01, 32.01)};
    mt_board();
    for (int strip = 0; strip < 2; ++strip) {
        mt_again();
        mt_plane("GND", "In1.Cu", piece, corners, 4U);
        if (strip == 1) {
            mt_plane("GND", "In2.Cu", ct_box(10.0, 28.01, 50.0, 31.99), NULL, 0U);
        }
        CHECK(open_with(1.0), "open the board");
        /* The octagon has 15.12 mm2, and the square in the strip has 15.84 mm2. */
        const uint32_t contact = mt_obligation(CP_OBL_HEAT_PLANE_CONTACT, "S:U1", 15500 * UM, -1);
        CHECK(mt_judge(contact)->state == (strip == 1 ? CP_OBL_NOT_CHECKED : CP_OBL_FAIL), "the largest area");
    }
}

/* ---- Spokes ------------------------------------------------------------------------------ */

/* Four plated holes of U1.9 with square pads, and a thermal relief of 0.3 mm with four spokes
 * of 0.4 mm around each one. pitch is the distance of the holes. */
static void plated_part(double size, double pitch)
{
    CpBoardBox holes[4 * 8];
    size_t count = 0U;
    part_start("U1", middle);
    small_pads("U1");
    for (int i = 0; i < 4; ++i) {
        const double x = (i & 1) != 0 ? 0.5 * pitch : -0.5 * pitch;
        const double y = (i & 2) != 0 ? 0.5 * pitch : -0.5 * pitch;
        mt_add("(pad \"9\" thru_hole rect (at %.6f %.6f) (size %.6f %.6f) (drill 0.4)"
               " (layers \"*.Cu\") (net \"GND\") (uuid U1_9%d))\n", x, y, size, size, i);
        for (int side = 0; side < 4; ++side) {
            const double right = (side & 1) != 0 ? 1.0 : -1.0;
            const double down = (side & 2) != 0 ? 1.0 : -1.0;
            const CpBoardPoint far = ct_at(30.0 + x + (0.5 * size + 0.3) * right,
                                           30.0 + y + (0.5 * size + 0.3) * down);
            const CpBoardPoint near = ct_at(30.0 + x + 0.2 * right, 30.0 + y + 0.2 * down);
            const CpBoardPoint edge = ct_at(30.0 + x + 0.5 * size * right,
                                            30.0 + y + 0.5 * size * down);
            const CpBoardBox flat = {{near.x < far.x ? near.x : far.x,
                                      edge.y < far.y ? edge.y : far.y},
                                     {near.x < far.x ? far.x : near.x,
                                      edge.y < far.y ? far.y : edge.y}};
            const CpBoardBox tall = {{edge.x < far.x ? edge.x : far.x,
                                      near.y < far.y ? near.y : far.y},
                                     {edge.x < far.x ? far.x : edge.x,
                                      near.y < far.y ? far.y : near.y}};
            holes[count] = flat;
            holes[count + 1U] = tall;
            count += 2U;
        }
    }
    mt_add("(pad \"9\" smd rect (at 0 0) (size 4 4) (layers \"F.Cu\" \"F.Mask\")"
           " (net \"GND\") (uuid U1_9)))\n");
    mt_plane("GND", "In1.Cu", full, holes, count);
}

static void test_spokes(void)
{
    mt_board();
    plated_part(1.0, 2.0);
    CHECK(mt_open(), "open the board");
    const uint32_t contact = mt_obligation(CP_OBL_HEAT_PLANE_CONTACT, "S:U1.9",
                                           (int64_t)1000 * MM, -1);
    const uint32_t vias = mt_obligation(CP_OBL_HEAT_PAD_VIAS, "S:U1.9", 4 * MM, -1);
    mt_expect(vias, CP_OBL_PASS, 4 * MM, 0);
    /* Each relief is 1.6 x 1.6 - 1 x 1 - 4 x 0.4 x 0.3 = 1.08 mm2. */
    mt_expect(contact, CP_OBL_PASS, full_area - 4320 * 1000, 0);
    CHECK(mt_note_has(contact, "4 vias connect only through spokes. Then also use"
                               " heat.temperature."), "the note");
    /* The reliefs overlap: a square of 3 mm without the pads, 8 spokes of 0.3 mm x 0.4 mm and
     * 4 of 0.4 mm x 0.4 mm. */
    mt_again();
    plated_part(1.0, 1.4);
    CHECK(mt_open(), "open the board with overlapping reliefs");
    mt_expect(contact, CP_OBL_PASS, full_area - 3400 * 1000, 0);
    mt_expect(vias, CP_OBL_PASS, 4 * MM, 0);
    CHECK(mt_note_has(contact, "4 vias connect only through spokes."), "the note");
    /* The usual vias of a thermal pad. The space between them is farther from each pad than the
     * gap: a square of 2.4 mm without the pads, 8 spokes of 0.3 mm and 4 of 0.6 mm. */
    mt_again();
    plated_part(0.6, 1.2);
    CHECK(mt_open(), "open the board with small pads");
    mt_expect(contact, CP_OBL_PASS, full_area - 2400 * 1000, 0);
    mt_expect(vias, CP_OBL_PASS, 4 * MM, 0);
    CHECK(mt_note_has(contact, "4 vias connect only through spokes."), "the note");
}

/* The plane has a complete clearance hole around V1, which has the net of the plane. */
static void test_not_connected(void)
{
    const CpBoardBox ring = around(middle, 1 * MM);
    mt_board();
    mt_plane("GND", "In1.Cu", full, &ring, 1U);
    thermal_part();
    mt_via("V1", middle, "GND");
    CHECK(mt_open(), "open the board");
    const uint32_t contact = mt_obligation(CP_OBL_HEAT_PLANE_CONTACT, "S:U1.9",
                                           (int64_t)1000 * MM, -1);
    const uint32_t vias = mt_obligation(CP_OBL_HEAT_PAD_VIAS, "S:U1.9", 1 * MM, -1);
    mt_expect(contact, CP_OBL_FAIL, 0, 0);
    mt_expect(vias, CP_OBL_FAIL, 0, 0);
    /* The same around the pad on the top side: only the copper of the pad stays. */
    const CpBoardBox top = around(middle, 3 * MM);
    mt_again();
    mt_plane("GND", "F.Cu", full, &top, 1U);
    thermal_part();
    CHECK(mt_open(), "open the board");
    const uint32_t area = mt_obligation(CP_OBL_HEAT_COPPER_AREA, "S:U1.9", 100 * MM, -1);
    mt_expect(area, CP_OBL_FAIL, 16 * MM, 0);
}

/* ---- More than one area ------------------------------------------------------------------ */

/* The bottom has two pours, on the left and on the right of x = 30 mm. */
static void two_pours(double right)
{
    mt_plane("GND", "B.Cu", ct_box(10.0, 20.0, 29.8, 40.0), NULL, 0U);
    mt_plane("GND", "B.Cu", ct_box(30.2, 20.0, right, 40.0), NULL, 0U);
    thermal_part();
    mt_via("V1", ct_at(31.0, 31.0), "GND");
    mt_via("V2", ct_at(29.0, 29.0), "GND");
    mt_via("V3", ct_at(29.0, 31.0), "GND");
}

static void test_two_areas(void)
{
    mt_board();
    two_pours(50.0);
    CHECK(mt_open(), "open the board");
    const uint32_t vias = mt_obligation(CP_OBL_HEAT_PAD_VIAS, "S:U1", 4 * MM, -1);
    const uint32_t contact = mt_obligation(CP_OBL_HEAT_PLANE_CONTACT, "S:U1", 100 * MM, -1);
    /* Both are 19.8 mm x 20 mm, so it is not clear which one is larger. The left one has two vias,
     * and the right one has one. */
    mt_expect(vias, CP_OBL_FAIL, 2 * MM, 0);
    CHECK(mt_judge(vias)->measured.error == 1 * MM, "one or two vias");
    CHECK(mt_note_has(vias, "2 vias in the thermal pad U1.9 connect to 396 mm2 of GND on B.Cu."
                            " 1 via in it reaches only other copper."), "the note");
    mt_expect(contact, CP_OBL_PASS, 396 * MM, 0);
    /* A larger area wins, also with fewer vias. */
    mt_again();
    two_pours(51.0);
    CHECK(mt_open(), "open the board");
    mt_expect(vias, CP_OBL_FAIL, 1 * MM, 0);
    CHECK(mt_note_has(vias, "2 vias in it reach only other copper."), "the note");
    mt_expect(contact, CP_OBL_PASS, 416 * MM, 0);
}

/* A pad of 12 mm x 2 mm with four vias. Each via has its own area of 56 mm2 on each inner layer, so that
 * the pad reaches four areas on a layer. */
static void many_areas(int inner)
{
    mt_again_empty();
    mt_add("(kicad_pcb (version 20260206) (generator \"pcbnew\") (generator_version \"10.0\")\n"
           "(general (thickness 1.6))\n(layers (0 \"F.Cu\" signal)");
    for (int layer = 1; layer <= inner; ++layer) {
        mt_add(" (%d \"In%d.Cu\" signal)", 2 * layer + 2, layer);
    }
    mt_add("\n(2 \"B.Cu\" signal) (1 \"F.Mask\" user) (5 \"F.SilkS\" user) (25 \"Edge.Cuts\" user))\n"
           "(gr_rect (start 0 0) (end 100 80) (stroke (width 0.1) (type solid)) (fill no)\n"
           " (layer \"Edge.Cuts\") (uuid edge))\n");
    part_start("U1", middle);
    mt_add("(pad \"9\" smd rect (at 0 0) (size 12 2) (layers \"F.Cu\" \"F.Mask\")"
           " (net \"GND\") (uuid U1_9)))\n");
    for (int i = 0; i < (int)VIAS; ++i) {
        const double x = 25.5 + 3.0 * i;
        char name[8] = "V1";
        name[1] = (char)('1' + i);
        mt_via(name, ct_at(x, 30.0), "GND");
        for (int layer = 1; layer <= inner; ++layer) {
            const CpBoardBox area = {ct_at(x - 1.4, 20.0), ct_at(x + 1.4, 40.0)};
            char place[24];
            (void)snprintf(place, sizeof place, "In%d.Cu", layer);
            mt_plane("GND", place, area, NULL, 0U);
        }
    }
}

/* The list has room for 64 areas. With one more there is no result, also if each area is good. */
static void test_many_areas(void)
{
    mt_board();
    many_areas(16);
    CHECK(mt_open(), "open the board");
    const uint32_t contact = mt_obligation(CP_OBL_HEAT_PLANE_CONTACT, "S:U1.9", 50 * MM, -1);
    mt_expect(contact, CP_OBL_PASS, 56 * MM, 0);
    mt_again();
    many_areas(17);
    CHECK(mt_open(), "open the board");
    mt_expect_reason(contact, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NOTHING_EXAMINED);
    CHECK(mt_note_has(contact, "The thermal pad reaches too many areas for this check."), "the note");
}

/* A trace is no area. A small pour of 3 mm x 3 mm is narrower than the pad: it is not sure
 * whether it counts. */
static void test_no_area(void)
{
    mt_board();
    thermal_part();
    mt_via("V1", middle, "GND");
    mt_track("B.Cu", middle, ct_at(50.0, 30.0), 5 * MM, "GND");
    CHECK(mt_open(), "open the board");
    const uint32_t vias = mt_obligation(CP_OBL_HEAT_PAD_VIAS, "S:U1", 1 * MM, -1);
    const uint32_t contact = mt_obligation(CP_OBL_HEAT_PLANE_CONTACT, "S:U1", 5 * MM, -1);
    mt_expect(vias, CP_OBL_FAIL, 0, 0);
    mt_expect(contact, CP_OBL_FAIL, 0, 0);
    CHECK(mt_judge(contact)->measured.error == 0, "a trace never counts");
    mt_again();
    thermal_part();
    mt_via("V1", middle, "GND");
    mt_plane("GND", "B.Cu", around(middle, 1500 * UM), NULL, 0U);
    CHECK(mt_open(), "open the board");
    const uint32_t more = mt_obligation(CP_OBL_HEAT_PLANE_CONTACT, "S:U1.9", 10 * MM, -1);
    mt_expect_reason(contact, CP_OBL_NOT_CHECKED, CP_OBL_REASON_UNDECIDED);
    mt_expect(more, CP_OBL_FAIL, 0, 0);
}

/* ---- The copper of the pad ---------------------------------------------------------------- */

/* The holes around the two small pads of U1, and the relief of its thermal pad: a gap of
 * 0.5 mm with a spoke of 1 mm on each side. */
static void top_pour(bool relief, CpBoardBox box)
{
    const CpBoardBox holes[10] = {
        ct_box(25.4, 29.6, 26.6, 30.4), ct_box(33.4, 29.6, 34.6, 30.4),
        ct_box(27.5, 27.5, 29.5, 28.0), ct_box(30.5, 27.5, 32.5, 28.0),
        ct_box(27.5, 32.0, 29.5, 32.5), ct_box(30.5, 32.0, 32.5, 32.5),
        ct_box(27.5, 28.0, 28.0, 29.5), ct_box(27.5, 30.5, 28.0, 32.0),
        ct_box(32.0, 28.0, 32.5, 29.5), ct_box(32.0, 30.5, 32.5, 32.0)};
    mt_plane("GND", "F.Cu", box, holes, relief ? 10U : 2U);
}

static void test_copper_area(void)
{
    mt_board();
    thermal_part();
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_HEAT_COPPER_AREA, "S:U1", 300 * MM, -1);
    mt_expect(item, CP_OBL_FAIL, 16 * MM, 0);
    CHECK(mt_place_near(item, middle, 0), "the place is the pad");
    CHECK(mt_note_has(item, "U1.9 has 16 mm2 of copper on F.Cu. The pad itself has 16 mm2."),
          "the note");
    /* Two holes of 1.2 mm x 0.8 mm. */
    mt_again();
    thermal_part();
    top_pour(false, ct_box(20.0, 20.0, 40.0, 40.0));
    CHECK(mt_open(), "open the board with a pour");
    mt_expect(item, CP_OBL_PASS, 400 * MM - 1920 * 1000, 0);
    /* The relief is 25 - 16 - 4 x 0.5 mm2. */
    mt_again();
    thermal_part();
    top_pour(true, ct_box(20.0, 20.0, 40.0, 40.0));
    CHECK(mt_open(), "open the board with spokes");
    mt_expect(item, CP_OBL_PASS, 400 * MM - 8920 * 1000, 0);
}

/* A trace of 1 mm goes from the pad to a pour. */
static void test_trace(void)
{
    mt_board();
    thermal_part();
    mt_track("F.Cu", middle, ct_at(30.0, 50.0), 1 * MM, "GND");
    mt_plane("GND", "F.Cu", ct_box(20.0, 45.0, 40.0, 60.0), NULL, 0U);
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_HEAT_COPPER_AREA, "S:U1.9", 17 * MM, -1);
    mt_expect(item, CP_OBL_FAIL, 16 * MM, 0);
}

/* Two pads of 3 mm x 3 mm. The first one is in a pour. */
static void test_equal_pads(void)
{
    mt_board();
    part_start("Q1", middle);
    mt_add("(pad \"1\" smd rect (at 0 0) (size 3 3) (layers \"F.Cu\") (net \"VIN\")"
           " (uuid Q1_1))\n");
    mt_add("(pad \"2\" smd rect (at 20 0) (size 3 3) (layers \"F.Cu\") (net \"OUT\")"
           " (uuid Q1_2)))\n");
    mt_plane("VIN", "F.Cu", ct_box(25.0, 25.0, 35.0, 35.0), NULL, 0U);
    CHECK(mt_open(), "open the board");
    const uint32_t part = mt_obligation(CP_OBL_HEAT_COPPER_AREA, "S:Q1", 50 * MM, -1);
    const uint32_t pin = mt_obligation(CP_OBL_HEAT_COPPER_AREA, "S:Q1.1", 50 * MM, -1);
    const uint32_t vias = mt_obligation(CP_OBL_HEAT_PAD_VIAS, "S:Q1", 1 * MM, -1);
    mt_expect(part, CP_OBL_FAIL, 9 * MM, 0);
    CHECK(mt_place_near(part, ct_at(50.0, 30.0), 0), "the pad without a pour");
    mt_expect(pin, CP_OBL_PASS, 100 * MM, 0);
    mt_expect_reason(vias, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NOTHING_EXAMINED);
    CHECK(mt_judge(vias)->measured.skipped == 1U, "no thermal pad");
    CHECK(mt_note_has(vias, "Q1 has several largest pads. Name its thermal pin."), "the note");
}

/* A plated pin uses the layer with the largest area. */
static void test_plated_pin(void)
{
    mt_board();
    ct_plated("J1", middle, 3.0, "GND");
    mt_plane("GND", "F.Cu", ct_box(25.0, 25.0, 35.0, 35.0), NULL, 0U);
    mt_plane("GND", "In1.Cu", ct_box(20.0, 20.0, 40.0, 40.0), NULL, 0U);
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_HEAT_COPPER_AREA, "S:J1.1", 300 * MM, -1);
    mt_expect(item, CP_OBL_PASS, 400 * MM, 0);
    CHECK(mt_note_has(item, " on In1.Cu."), "the note");
}

/* Without a net, only the pad itself counts. Its corners are round. */
static void test_no_net(void)
{
    static const double pi = 3.141592653589793;
    mt_board();
    part_start("U1", middle);
    mt_add("(pad \"9\" smd roundrect (at 0 0 30) (size 4 3) (layers \"F.Cu\")"
           " (roundrect_rratio 0.25) (uuid U1_9)))\n");
    mt_plane("GND", "In1.Cu", full, NULL, 0U);
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_HEAT_COPPER_AREA, "S:U1", 11 * MM, -1);
    const uint32_t vias = mt_obligation(CP_OBL_HEAT_PAD_VIAS, "S:U1", 1 * MM, -1);
    const double corners = 0.75 * 0.75 * (4.0 - pi);
    mt_expect(item, CP_OBL_PASS, (int64_t)llround((12.0 - corners) * 1e6), 20);
    mt_expect(vias, CP_OBL_FAIL, 0, 0);
}

/* ---- Answers without a value -------------------------------------------------------------- */

static void test_not_measured(void)
{
    mt_board();
    thermal_part();
    mt_via("V1", middle, "GND");
    mt_add("(zone (net \"GND\") (layers \"In1.Cu\" \"F.Cu\") (uuid empty) (hatch edge 0.5)\n"
           "(connect_pads (clearance 0.2)) (min_thickness 0.2) (fill yes (thermal_gap 0.3)\n"
           " (thermal_bridge_width 0.3))\n(polygon (pts (xy 1 1) (xy 99 1) (xy 99 79)"
           " (xy 1 79))))\n");
    CHECK(mt_open(), "open the board with a zone that has no fill");
    static const CpOblRuleId rules[3] = {CP_OBL_HEAT_PAD_VIAS, CP_OBL_HEAT_PLANE_CONTACT,
                                         CP_OBL_HEAT_COPPER_AREA};
    for (int i = 0; i < 3; ++i) {
        const uint32_t item = mt_obligation(rules[i], "S:U1", 1 * MM, -1);
        mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NOTHING_EXAMINED);
        CHECK(mt_judge(item)->measured.incomplete, "a zone without a fill");
        const uint32_t missing = mt_obligation(rules[i], "S:U7", 1 * MM, -1);
        mt_expect_reason(missing, CP_OBL_NOT_CHECKED, CP_OBL_REASON_OBJECT_MISSING);
    }
}

/* A hole without copper beside the thermal pad is no pad that can be the largest one. */
static void test_hole_beside(void)
{
    mt_board();
    mt_plane("GND", "In1.Cu", full, NULL, 0U);
    part_start("U1", middle);
    small_pads("U1");
    mt_add("(pad \"\" np_thru_hole circle (at 0 6) (size 5 5) (drill 5) (layers \"*.Cu\" \"*.Mask\")"
           " (uuid U1_h))\n(pad \"9\" smd rect (at 0 0) (size 4 4) (layers \"F.Cu\" \"F.Mask\")"
           " (net \"GND\") (uuid U1_9)))\n");
    four_vias(1.2);
    CHECK(mt_open(), "open the board with a hole in the part");
    mt_expect(mt_obligation(CP_OBL_HEAT_PAD_VIAS, "S:U1", 4 * MM, -1), CP_OBL_PASS, 4 * MM, 0);
}

/* ---- Sensitive parts ---------------------------------------------------------------------- */

/* The courtyards are 3 mm x 1.5 mm. */
static void test_sensitive(void)
{
    mt_board();
    mt_two_pads("Q1", "Q", ct_at(30.0, 30.0), 0, "VIN", "OUT");
    mt_two_pads("C1", "10u", ct_at(37.0, 30.0), 0, "VIN", "OUT");
    mt_two_pads("C2", "10u", ct_at(30.0, 40.0), 0, "VIN", "OUT");
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_HEAT_SENSITIVE_DISTANCE, "S:Q1 A:C1 A:C2",
                                        5 * MM, -1);
    mt_expect(item, CP_OBL_FAIL, 4 * MM, 0);
    CHECK(mt_judge(item)->measured.examined == 2U, "two parts");
    CHECK(mt_note_has(item, "The area of C1 is 4 mm from that of Q1."), "the note");
    mt_again();
    mt_two_pads("Q1", "Q", ct_at(30.0, 30.0), 0, "VIN", "OUT");
    mt_two_pads("C1", "10u", ct_at(39.0, 30.0), 0, "VIN", "OUT");
    mt_two_pads("C2", "10u", ct_at(30.0, 40.0), 0, "VIN", "OUT");
    CHECK(mt_open(), "open the corrected board");
    mt_expect(item, CP_OBL_PASS, 6 * MM, 0);
    /* A part without any drawing has no area. */
    mt_again();
    mt_two_pads("Q1", "Q", ct_at(30.0, 30.0), 0, "VIN", "OUT");
    mt_two_pads("C1", "10u", ct_at(39.0, 30.0), 0, "VIN", "OUT");
    part_start("C2", ct_at(30.0, 40.0));
    mt_add(")\n");
    CHECK(mt_open(), "open the board with an empty part");
    CHECK(mt_judge(item)->reason == CP_OBL_REASON_INCOMPLETE
          && mt_judge(item)->measured.skipped == 1U
          && mt_judge(item)->measured.examined == 1U, "one part has no area");
    CHECK(mt_note_has(item, "C2 has neither a courtyard nor shapes"), "the note");
    /* The area without a courtyard is that of the drawings, with the width of their lines. */
    mt_again();
    mt_two_pads("Q1", "Q", ct_at(30.0, 30.0), 0, "VIN", "OUT");
    mt_two_pads("C1", "10u", ct_at(39.0, 30.0), 0, "VIN", "OUT");
    part_start("C2", ct_at(30.0, 35.0));
    for (int side = -1; side <= 1; side += 2) {
        mt_add("(fp_line (start -2 %d) (end 2 %d) (stroke (width 0.2) (type solid))"
               " (layer \"F.SilkS\") (uuid C2_s%d))\n", side, side, side + 1);
    }
    mt_add(")\n");
    CHECK(mt_open(), "open the board with a part that has only drawings");
    mt_expect(item, CP_OBL_FAIL, 3150 * UM, 0);
    CHECK(mt_judge(item)->measured.examined == 2U, "both parts have an area");
}

/* A pin, a net and the hot part itself in the list of the sensitive parts. */
static void test_other_objects(void)
{
    mt_board();
    mt_two_pads("Q1", "Q", ct_at(30.0, 30.0), 0, "VIN", "OUT");
    mt_two_pads("C1", "10u", ct_at(37.0, 30.0), 0, "VIN", "OUT");
    CHECK(mt_open(), "open the board");
    /* Each part counts once. */
    const uint32_t twice = mt_obligation(CP_OBL_HEAT_SENSITIVE_DISTANCE,
                                         "S:Q1 S:Q1.1 A:C1 A:C1.2", 3 * MM, -1);
    mt_expect(twice, CP_OBL_PASS, 4 * MM, 0);
    CHECK(mt_judge(twice)->measured.examined == 1U, "one pair");
    /* A part has no distance to itself, so the check cannot do what the obligation wants. */
    const uint32_t own = mt_obligation(CP_OBL_HEAT_SENSITIVE_DISTANCE, "S:Q1 A:C1 A:Q1", 3 * MM,
                                       -1);
    mt_expect_reason(own, CP_OBL_NOT_CHECKED, CP_OBL_REASON_INCOMPLETE);
    CHECK(mt_note_has(own, "This check did not compare Q1."), "the hot part itself");
    const uint32_t net = mt_obligation(CP_OBL_HEAT_SENSITIVE_DISTANCE, "S:Q1 A:=OUT A:C1",
                                       3 * MM, -1);
    mt_expect_reason(net, CP_OBL_NOT_CHECKED, CP_OBL_REASON_INCOMPLETE);
    CHECK(mt_note_has(net, "Only a part can be sensitive to heat."), "a net is not sensitive");
    static const CpOblRuleId rules[5] = {CP_OBL_HEAT_PAD_VIAS, CP_OBL_HEAT_PLANE_CONTACT,
                                         CP_OBL_HEAT_COPPER_AREA, CP_OBL_HEAT_SENSITIVE_DISTANCE,
                                         CP_OBL_HEAT_TEMPERATURE};
    for (int i = 0; i < 5; ++i) {
        const bool most = (bool)(rules[i] == CP_OBL_HEAT_TEMPERATURE);
        const uint32_t item = mt_obligation(rules[i], i == 3 ? "S:=VIN A:C1" : "S:=VIN",
                                            most ? -1 : 1 * MM, most ? 1 * MM : -1);
        if (most) {
            mt_input(item, CP_OBL_INPUT_POWER, 1 * MM);
            mt_input(item, CP_OBL_INPUT_AMBIENT, 2 * MM);
        }
        CHECK(mt_judge(item)->state == CP_OBL_NOT_CHECKED && mt_note_has(item, "This rule needs"
              " a part"), "a net is not hot");
    }
}

/* ---- The temperature --------------------------------------------------------------------- */

/* The check gives only the ambient temperature, as a lower limit. */
static void test_temperature(void)
{
    mt_board();
    thermal_part();
    part_start("H1", ct_at(60.0, 60.0));
    mt_add(")\n");
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_HEAT_TEMPERATURE, "S:U1", -1, 90 * MM);
    mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NO_INPUT);
    CHECK(mt_note_has(item, "The obligation gives no power."), "no power");
    mt_input(item, CP_OBL_INPUT_POWER, 2 * MM);
    CHECK(mt_note_has(item, "The obligation gives no ambient temperature.")
          && !mt_judge(item)->measured.has_value, "no ambient temperature");
    mt_input(item, CP_OBL_INPUT_AMBIENT, 60 * MM);
    mt_expect(item, CP_OBL_NOT_CHECKED, 60 * MM, 0);
    mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_INCOMPLETE);
    CHECK(mt_note_has(item, "not colder than the ambient temperature of 60 degC."), "the note");
    mt_input(item, CP_OBL_INPUT_AMBIENT, 91 * MM);
    mt_expect(item, CP_OBL_FAIL, 91 * MM, 0);
    const uint32_t hole = mt_obligation(CP_OBL_HEAT_TEMPERATURE, "S:H1", -1, 90 * MM);
    mt_input(hole, CP_OBL_INPUT_POWER, 2 * MM);
    mt_input(hole, CP_OBL_INPUT_AMBIENT, 91 * MM);
    mt_expect_reason(hole, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NOTHING_EXAMINED);
    CHECK(mt_note_has(hole, "H1 has no pad with copper."), "a part without copper");
}

void test_measure_heat(void)
{
    test_temperature();
    test_hole_beside();
    test_doors();
    test_narrow_and_small();
    test_spokes();
    test_not_connected();
    test_two_areas();
    test_many_areas();
    test_no_area();
    test_copper_area();
    test_trace();
    test_equal_pads();
    test_plated_pin();
    test_no_net();
    test_not_measured();
    test_sensitive();
    test_other_objects();
    test_vias_outside();
    test_edge_of_pad();
    test_other_net();
    test_single_holes();
    test_neck();
    test_heat_pads();
    test_heat_fix();
    test_heat_special();
}
