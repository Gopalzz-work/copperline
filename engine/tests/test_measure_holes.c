#include "measure_testing.h"

/* Boards on which one condition of the reference planes decides alone. A check without this condition gives a wrong
 * PASS or a wrong FAIL on its board, and on no other board of the tests. */

enum {
    ONE = MM /* The unit of a count. */
};

static const CpBoardBox most = {{MM, MM}, {99 * MM, 79 * MM}};
static const CpBoardPoint middle = {40 * MM, 30 * MM};

static CpBoardPoint at_um(int32_t x, int32_t y)
{
    const CpBoardPoint point = {x * UM, y * UM};
    return point;
}

/* The sides of the box have these distances from the middle, in micrometres. */
static CpBoardBox beside(int32_t left, int32_t top, int32_t right, int32_t bottom)
{
    const CpBoardBox box = {{middle.x - left * UM, middle.y - top * UM}, {middle.x + right * UM, middle.y + bottom * UM}};
    return box;
}

/* ---- One hole beneath a trace -------------------------------------------------------------- */

/* SIG goes from R1.2 to R2.1 on F.Cu, with this distance from the middle of the hole. */
static void trace_at(int32_t below)
{
    const int32_t y = middle.y / UM + below;
    mt_two_pads("R1", "10k", at_um(10000, y), 0, "GND", "SIG");
    mt_two_pads("R2", "10k", at_um(80000, y), 0, "SIG", "GND");
    mt_track("F.Cu", at_um(10800, y), at_um(79200, y), 200 * UM, "SIG");
}

/* The plane on In1.Cu with this hole. The trace crosses the hole, so it has one place without a plane. */
static void expect_open(CpBoardBox hole, const char *label)
{
    mt_plane("GND", "In1.Cu", most, &hole, 1U);
    CHECK(mt_open(), label);
    const uint32_t item = mt_obligation(CP_OBL_RETURN_PLANE_CROSSINGS, "S:=SIG R:=GND", -1, 0);
    mt_expect(item, CP_OBL_FAIL, ONE, 0);
}

/* The copper is not equally far from the via on all sides, so the hole is an opening and not a clearance. */
static void test_uneven_hole(void)
{
    mt_board();
    trace_at(2000);
    mt_via("V1", middle, "A");
    expect_open(beside(450, 450, 450, 3000), "a slot with a via at its end");
    mt_again();
    trace_at(600);
    mt_via("V1", middle, "A");
    expect_open(beside(800, 800, 1300, 800), "0.5 mm on the left side of the via and 1 mm on the right side");
}

/* The relief of an own pad has a gap of at most 1.5 mm. */
static void test_wide_relief(void)
{
    mt_board();
    trace_at(1500);
    mt_add("(footprint \"T:Pin\" (layer \"F.Cu\") (uuid J1) (at 40 30)\n"
           "(property \"Reference\" \"J1\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"1\" thru_hole rect (at 0 0) (size 1 1) (drill 0.5) (layers \"*.Cu\") (net \"GND\") (uuid J1_1)))\n");
    expect_open(beside(3000, 3000, 3000, 3000), "2.5 mm around a pad of the plane");
}

/* ---- What is in a hole --------------------------------------------------------------------------- */

/* A trace over the hole around one via. The hole is a clearance hole, or something decides that it is a gap. */
typedef struct {
    const char *label;
    CpBoardBox hole;     /* The distances from the via, in micrometres. */
    const char *more;    /* Other objects. */
    int32_t below;       /* The place of the trace. */
    CpOblState state;
} InHole;

static void test_objects_in_hole(void)
{
    static const InHole rows[] = {
        /* The smallest distance is 0.57 mm, with the tolerance, and the largest one 1 mm: below 0.6. */
        {"a smallest distance of 0.52 mm", {{820, 920}, {920, 920}}, "", 600, CP_OBL_FAIL},
        {"a smallest distance of 0.6 mm", {{900, 920}, {920, 920}}, "", 600, CP_OBL_PASS},
        /* Copper of the net A goes out of the ring by less than 0.05 mm, or by more. */
        {"a fill 0.03 mm outside of the ring", {{900, 900}, {900, 900}},
         "(zone (net \"A\") (layer \"In1.Cu\") (uuid low) (hatch edge 0.5) (connect_pads (clearance 0)) (min_thickness 0.2) (fill yes)"
         " (polygon (pts (xy 39.8 29.8) (xy 40.2 29.8) (xy 40.2 30.2) (xy 39.8 30.2)))\n"
         "(filled_polygon (layer \"In1.Cu\") (pts (xy 39.67 30) (xy 40 29.67) (xy 40.33 30) (xy 40 30.33))))\n", 600, CP_OBL_PASS},
        {"a fill 0.08 mm outside of the ring", {{900, 900}, {900, 900}},
         "(zone (net \"A\") (layer \"In1.Cu\") (uuid low) (hatch edge 0.5) (connect_pads (clearance 0)) (min_thickness 0.2) (fill yes)"
         " (polygon (pts (xy 39.8 29.8) (xy 40.2 29.8) (xy 40.2 30.2) (xy 39.8 30.2)))\n"
         "(filled_polygon (layer \"In1.Cu\") (pts (xy 39.62 30) (xy 40 29.62) (xy 40.38 30) (xy 40 30.38))))\n", 600, CP_OBL_FAIL},
        {"a drawing on copper", {{900, 900}, {900, 900}},
         "(gr_line (start 39.5 29.4) (end 40.5 29.4) (stroke (width 0.1) (type solid)) (layer \"In1.Cu\") (uuid line))\n", 600, CP_OBL_FAIL},
        /* A via of the plane is no object, also without a ring on this layer. */
        {"a ground via without a ring", {{900, 900}, {900, 900}},
         "(via (at 40.6 29.9) (size 0.4) (drill 0.2) (layers \"F.Cu\" \"B.Cu\") (remove_unused_layers yes) (keep_end_layers yes)"
         " (zone_layer_connections) (net \"GND\") (uuid V2))\n", 600, CP_OBL_PASS},
        {"a teardrop of the plane", {{900, 900}, {900, 900}},
         "(zone (net \"GND\") (layer \"In1.Cu\") (uuid drop) (hatch edge 0.5) (priority 9) (attr (teardrop (type padvia)))"
         " (connect_pads yes (clearance 0)) (min_thickness 0.1) (fill yes) (polygon (pts (xy 40.4 29.9) (xy 41 29.8) (xy 41 30.2) (xy 40.4 30.1)))\n"
         "(filled_polygon (layer \"In1.Cu\") (pts (xy 40.4 29.9) (xy 41 29.8) (xy 41 30.2) (xy 40.4 30.1))))\n", 600, CP_OBL_PASS}};
    mt_board();
    for (size_t i = 0U; i < sizeof rows / sizeof rows[0]; ++i) {
        const InHole *row = &rows[i];
        const CpBoardBox hole = beside(row->hole.min.x, row->hole.min.y, row->hole.max.x, row->hole.max.y);
        mt_again();
        trace_at(row->below);
        mt_via("V1", middle, "A");
        mt_add("%s", row->more);
        mt_plane("GND", "In1.Cu", most, &hole, 1U);
        CHECK(mt_open(), row->label);
        const uint32_t item = mt_obligation(CP_OBL_RETURN_PLANE_CROSSINGS, "S:=SIG R:=GND", -1, 0);
        CHECK(mt_judge(item)->state == row->state, row->label);
    }
}

/* A pin has a drilled hole and copper on the outer layers only. Its clearance hole in an inner plane is as that of a via. */
static void test_pin_without_copper(void)
{
    const CpBoardBox hole = beside(900, 900, 900, 900);
    mt_board();
    trace_at(600);
    mt_add("(footprint \"T:Pin\" (layer \"F.Cu\") (uuid J1) (at 40 30)\n(property \"Reference\" \"J1\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"1\" thru_hole circle (at 0 0) (size 1.2 1.2) (drill 0.8) (layers \"*.Cu\") (remove_unused_layers yes) (keep_end_layers yes)"
           " (zone_layer_connections) (net \"A\") (uuid J1_1)))\n");
    mt_plane("GND", "In1.Cu", most, &hole, 1U);
    CHECK(mt_open(), "a pin without copper on the layer");
    mt_expect(mt_obligation(CP_OBL_RETURN_PLANE_CROSSINGS, "S:=SIG R:=GND", -1, 0), CP_OBL_PASS, 0, 0);
}

/* An unplated hole without copper on this layer is the object of its clearance hole. */
static void test_unplated_hole(void)
{
    const CpBoardBox hole = beside(900, 900, 900, 900);
    mt_board();
    trace_at(600);
    mt_add("(footprint \"T:Hole\" (layer \"F.Cu\") (uuid H1) (at 40 30)\n(property \"Reference\" \"H1\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"\" np_thru_hole circle (at 0 0) (size 0.8 0.8) (drill 0.8) (layers \"F&B.Cu\" \"*.Mask\") (uuid H1_1)))\n");
    mt_plane("GND", "In1.Cu", most, &hole, 1U);
    CHECK(mt_open(), "an unplated hole");
    mt_expect(mt_obligation(CP_OBL_RETURN_PLANE_CROSSINGS, "S:=SIG R:=GND", -1, 0), CP_OBL_PASS, 0, 0);
}

/* The relief of a pin of the plane overlaps with the hole of the next pin. No part of the opening around the pin is a relief then, also
 * not the part on the other side. */
static void test_relief_beside_hole(void)
{
    mt_board();
    for (int i = 0; i < 2; ++i) {
        /* The spokes end beneath the pad, so the two sides and the area beneath the pad are one hole of the filled zone. */
        const CpBoardBox parts[3] = {beside(900, 900, -150, 900), beside(150, 550, 150, 550), beside(-150, 900, i == 0 ? 900 : 2900, 900)};
        mt_again();
        trace_at(-750);
        for (int k = 0; k < 2; ++k) {
            mt_add("(footprint \"T:Pin\" (layer \"F.Cu\") (uuid J%d) (at %d 30)\n(property \"Reference\" \"J%d\" (at 0 0) (layer \"F.SilkS\"))\n"
                   "(pad \"1\" thru_hole rect (at 0 0) (size 1.2 1.2) (drill 0.8) (layers \"*.Cu\") (net \"%s\") (uuid J%d_1)))\n",
                   k + 1, 40 + 2 * k, k + 1, k == 0 ? "GND" : "A", k + 1);
        }
        mt_plane("GND", "In1.Cu", most, parts, 3U);
        CHECK(mt_open(), "a relief beside a hole");
        mt_expect(mt_obligation(CP_OBL_RETURN_PLANE_CROSSINGS, "S:=SIG R:=GND", -1, 0), i == 0 ? CP_OBL_PASS : CP_OBL_FAIL, i == 0 ? 0 : 2 * ONE, 0);
    }
}

/* A ground trace divides the hole of a pin with a hatched shape. The trace of SIG is above the part without the pin, but the answer is for
 * the complete hole, so the copper in it is not known. */
static void test_hatched_pin_in_divided_hole(void)
{
    static const char *const fills[2] = {"yes", "hatch"};
    const CpBoardBox hole = beside(900, 900, 900, 900);
    mt_board();
    for (int i = 0; i < 2; ++i) {
        mt_again();
        trace_at(850);
        mt_add("(footprint \"T:Pin\" (layer \"F.Cu\") (uuid J1) (at 40 30)\n(property \"Reference\" \"J1\" (at 0 0) (layer \"F.SilkS\"))\n"
               "(pad \"1\" smd custom (at 0 0) (size 0.3 0.3) (layers \"In1.Cu\") (net \"A\") (options (clearance outline) (anchor circle))"
               " (primitives (gr_poly (pts (xy -0.3 -0.3) (xy 0.3 -0.3) (xy 0.3 0.3) (xy -0.3 0.3)) (width 0) (fill %s))) (uuid J1_1)))\n", fills[i]);
        mt_track("In1.Cu", at_um(38000, 30600), at_um(42000, 30600), 100 * UM, "GND");
        mt_plane("GND", "In1.Cu", most, &hole, 1U);
        CHECK(mt_open(), "a pin in a divided hole");
        const uint32_t item = mt_obligation(CP_OBL_RETURN_PLANE_CROSSINGS, "S:=SIG R:=GND", -1, 0);
        CHECK(mt_judge(item)->state == (i == 0 ? CP_OBL_PASS : CP_OBL_NOT_CHECKED), "the hole with the pin");
    }
}

/* The hole of the two vias of a pair is no gap for this pair. A third via of one of them makes it a gap. */
static void test_three_vias_of_pair(void)
{
    mt_board();
    for (int i = 0; i < 2; ++i) {
        const CpBoardBox hole = beside(1050, 650, i == 0 ? 1050 : 1850, 650);
        mt_again();
        trace_at(560);
        mt_two_pads("R3", "10k", at_um(60000, 50000), 0, "SIG_N", "GND");
        mt_track("F.Cu", at_um(70000, 50000), at_um(75000, 50000), 200 * UM, "SIG_N");
        mt_via("V1", at_um(middle.x / UM - 400, middle.y / UM), "SIG");
        mt_via("V2", at_um(middle.x / UM + 400, middle.y / UM), "SIG_N");
        if (i == 1) {
            mt_via("V3", at_um(middle.x / UM + 1200, middle.y / UM), "SIG_N");
        }
        mt_plane("GND", "In1.Cu", most, &hole, 1U);
        CHECK(mt_open(), "the vias of a pair in one hole");
        mt_expect(mt_obligation(CP_OBL_RETURN_PLANE_CROSSINGS, "S:=SIG S:=SIG_N R:=GND", -1, 0), i == 0 ? CP_OBL_PASS : CP_OBL_FAIL,
                  i == 0 ? 0 : ONE, 0);
    }
}

/* The holes of two vias overlap, and a trace of the plane goes between them. It separates the holes as a narrow filled area does, so each of
 * them is the hole of its via. */
static void test_trace_between_holes(void)
{
    static const struct {
        int32_t end;   /* The trace goes from 2 mm above the middle to here. 0 is no trace. */
        int32_t left;  /* From the middle to the left side of the hole. */
        bool island;   /* A trace of another net is beside the left via. */
        int32_t gaps;
    } cases[] = {{2000, 1435, false, 0}, {0, 1435, false, 1}, {700, 1435, false, 2}, {2000, 2100, false, 1}, {2000, 1435, true, 1}};
    mt_board();
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        const CpBoardBox hole = beside(cases[i].left, 800, 1435, 800);
        mt_again();
        trace_at(600);
        mt_via("V1", at_um(middle.x / UM - 635, middle.y / UM), "A");
        mt_via("V2", at_um(middle.x / UM + 635, middle.y / UM), "B");
        if (cases[i].end != 0) {
            mt_track("In1.Cu", at_um(middle.x / UM, middle.y / UM - 2000), at_um(middle.x / UM, middle.y / UM + cases[i].end), 150 * UM, "GND");
        }
        if (cases[i].island) {
            mt_track("In1.Cu", at_um(middle.x / UM - 800, middle.y / UM - 600), at_um(middle.x / UM - 400, middle.y / UM - 600), 150 * UM, "B");
        }
        mt_plane("GND", "In1.Cu", most, &hole, 1U);
        CHECK(mt_open(), "a trace of the plane between two holes");
        mt_expect(mt_obligation(CP_OBL_RETURN_PLANE_CROSSINGS, "S:=SIG R:=GND", -1, 0), cases[i].gaps == 0 ? CP_OBL_PASS : CP_OBL_FAIL,
                  cases[i].gaps * ONE, 0);
    }
}

/* For the impedance, the clearance hole of a via of the trace itself is no opening, and that of another net is one. This is also true for a
 * part of a hole that a trace of the plane divides. */
static void test_owner_of_hole(void)
{
    static const struct {
        bool own;
        bool two;     /* Two holes that overlap, and a trace of the plane between them. */
        bool divided; /* A trace of the plane is between the via and the trace above. */
        const char *open; /* How much of the trace has an opening beneath it. */
    } cases[] = {{true, false, false, NULL}, {true, false, true, NULL}, {false, false, true, "2.496 mm of SIG"},
                 {true, true, true, "1.997 mm of SIG"}, {false, true, true, "3.495 mm of SIG"}};
    mt_board();
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        const int32_t left = cases[i].two ? 635 : 0;
        const int32_t below = cases[i].two ? 600 : 850;
        const CpBoardBox hole = cases[i].two ? beside(1435, 800, 1435, 800) : beside(900, 900, 900, 900);
        const CpBoardPoint via = at_um(middle.x / UM - left, middle.y / UM);
        mt_again();
        trace_at(below);
        mt_via("V1", via, cases[i].own ? "SIG" : "A");
        if (cases[i].own) {
            mt_track("F.Cu", via, at_um(via.x / UM, middle.y / UM + below), 200 * UM, "SIG");
        }
        if (cases[i].two) {
            mt_via("V2", at_um(middle.x / UM + left, middle.y / UM), "B");
            mt_track("In1.Cu", at_um(middle.x / UM, middle.y / UM - 2000), at_um(middle.x / UM, middle.y / UM + 2000), 150 * UM, "GND");
        } else if (cases[i].divided) {
            mt_track("In1.Cu", at_um(38000, 30600), at_um(42000, 30600), 100 * UM, "GND");
        }
        mt_plane("GND", "In1.Cu", most, &hole, 1U);
        CHECK(mt_open(), "the owner of a hole");
        const uint32_t item = mt_obligation(CP_OBL_IMPEDANCE_SINGLE, "S:=SIG R:=GND", 10 * MM, 200 * MM);
        CHECK(mt_judge(item)->state == (cases[i].open == NULL ? CP_OBL_PASS : CP_OBL_NOT_CHECKED), "the impedance above a hole");
        CHECK(cases[i].open == NULL || mt_note_has(item, cases[i].open), cases[i].open);
    }
}

/* The via is at the edge of the plane, and traces of the plane close the opening around it. In the filled zones it is no hole, so the look is
 * at the opening itself. */
static void test_opening_at_zone_edge(void)
{
    const CpBoardBox hole = beside(900, 900, 900, 0);
    const CpBoardBox zone = {{MM, MM}, {99 * MM, middle.y}};
    mt_board();
    trace_at(-600);
    mt_via("V1", middle, "A");
    mt_track("In1.Cu", at_um(39000, 29900), at_um(39000, 31000), 200 * UM, "GND");
    mt_track("In1.Cu", at_um(39000, 31000), at_um(41000, 31000), 200 * UM, "GND");
    mt_track("In1.Cu", at_um(41000, 31000), at_um(41000, 29900), 200 * UM, "GND");
    mt_plane("GND", "In1.Cu", zone, &hole, 1U);
    CHECK(mt_open(), "an opening at the edge of a zone");
    mt_expect(mt_obligation(CP_OBL_RETURN_PLANE_CROSSINGS, "S:=SIG R:=GND", -1, 0), CP_OBL_PASS, 0, 0);
}

/* A via of the plane is at one end of a slot, such as a hole of a hatched zone. The slot goes away from the via on one side only, so it is no
 * relief. A hole around the via is one. */
static void test_slot_at_own_via(void)
{
    mt_board();
    trace_at(1000);
    mt_via("V1", middle, "GND");
    expect_open(beside(295, 295, 295, 1500), "a slot at a via of the plane");
    for (int i = 0; i < 2; ++i) {
        const int32_t size = i == 0 ? 900 : 1500;
        const CpBoardBox hole = beside(size, size, size, size);
        mt_again();
        trace_at(700);
        mt_via("V1", middle, "GND");
        mt_plane("GND", "In1.Cu", most, &hole, 1U);
        CHECK(mt_open(), "a hole around a via of the plane");
        mt_expect(mt_obligation(CP_OBL_RETURN_PLANE_CROSSINGS, "S:=SIG R:=GND", -1, 0), i == 0 ? CP_OBL_PASS : CP_OBL_FAIL, i == 0 ? 0 : ONE, 0);
    }
}

/* A via in the pad of a pin adds no copper to it, so the hole around the pad has one object. A via that goes out of the pad has a hole
 * of its own there. */
static void test_via_in_pin(void)
{
    static const int32_t places[2] = {300, 700};
    const CpBoardBox hole = beside(1300, 1300, 1300, 1300);
    mt_board();
    for (int i = 0; i < 2; ++i) {
        mt_again();
        trace_at(1200);
        mt_add("(footprint \"T:Pin\" (layer \"F.Cu\") (uuid J1) (at 40 30)\n"
               "(property \"Reference\" \"J1\" (at 0 0) (layer \"F.SilkS\"))\n"
               "(pad \"1\" thru_hole rect (at 0 0) (size 1.6 1.6) (drill 0.5) (layers \"*.Cu\") (net \"AGND\") (uuid J1_1)))\n");
        mt_via("V1", at_um(middle.x / UM + places[i], middle.y / UM), "AGND");
        mt_plane("GND", "In1.Cu", most, &hole, 1U);
        CHECK(mt_open(), "a via in the pad of a pin");
        mt_expect(mt_obligation(CP_OBL_RETURN_PLANE_CROSSINGS, "S:=SIG R:=GND", -1, 0), i == 0 ? CP_OBL_PASS : CP_OBL_FAIL, i == 0 ? 0 : ONE, 0);
    }
}

/* A filled zone of another net in the hole is no clearance of the via. */
static void test_island_in_hole(void)
{
    const CpBoardBox island = beside(500, 500, 500, 500);
    mt_board();
    trace_at(600);
    mt_via("V1", middle, "AGND");
    mt_plane("AGND", "In1.Cu", island, NULL, 0U);
    expect_open(beside(1300, 1300, 1300, 1300), "an island in the hole");
}

/* A zone without a fill beneath the only place without a plane can cover this place. */
static void test_open_zone_in_slot(void)
{
    const CpBoardBox slot = beside(2000, 10000, 2000, 10000);
    mt_board();
    trace_at(0);
    mt_zone("VCC", "In1.Cu", slot, NULL, NULL, 0U);
    mt_plane("GND", "In1.Cu", most, &slot, 1U);
    CHECK(mt_open(), "a zone without a fill in a slot");
    const uint32_t item = mt_obligation(CP_OBL_RETURN_PLANE_CROSSINGS, "S:=SIG R:=GND", -1, 0);
    CHECK(mt_judge(item)->state == CP_OBL_NOT_CHECKED, "the zone can cover the place");
}

/* ---- Two tracks from one via ----------------------------------------------------------------- */

/* On B.Cu, one track of SIG is above GND and one is above AGND. The return current can use each of them, so the
 * order in the file must not decide. */
static void test_two_branches(void)
{
    enum { ORDERS = 6 };
    const CpBoardBox hole = beside(500, 500, 500, 500);
    const CpBoardBox halves[2] = {{{MM, MM}, {99 * MM, 30 * MM}}, {{MM, 30 * MM}, {99 * MM, 79 * MM}}};
    const CpBoardBox parts[2] = {beside(500, 500, 500, 0), beside(500, 0, 500, 500)};
    mt_board();
    for (uint32_t i = 0U; i < (uint32_t)ORDERS; ++i) {
        mt_again();
        mt_two_pads("R1", "10k", at_um(10000, 30000), 0, "GND", "SIG");
        mt_two_pads("R2", "10k", at_um(40000, 10000), 0, "GND", "SIG");
        mt_two_pads("R3", "10k", at_um(40000, 50000), 0, "GND", "SIG");
        mt_track("F.Cu", at_um(10800, 30000), middle, 200 * UM, "SIG");
        mt_track("B.Cu", middle, at_um(40000, 12000), 200 * UM, "SIG");
        mt_track("B.Cu", middle, at_um(40000, 48000), 200 * UM, "SIG");
        mt_via("V1", middle, "SIG");
        mt_via("V2", at_um(40000, 12000), "SIG");
        mt_via("V3", at_um(40000, 48000), "SIG");
        mt_track("F.Cu", at_um(40000, 12000), at_um(40800, 10000), 200 * UM, "SIG");
        mt_track("F.Cu", at_um(40000, 48000), at_um(40800, 50000), 200 * UM, "SIG");
        mt_via("G1", at_um(38000, 28000), "GND");
        mt_plane("GND", "In1.Cu", most, &hole, 1U);
        mt_plane("GND", "In2.Cu", halves[0], &parts[0], 1U);
        mt_plane("AGND", "In2.Cu", halves[1], &parts[1], 1U);
        mt_shuffle(i);
        CHECK(mt_open(), "two tracks above different planes");
        const uint32_t missing = mt_obligation(CP_OBL_RETURN_MISSING_GROUND_VIA, "S:=SIG R:=GND", -1, 0);
        const uint32_t near = mt_obligation(CP_OBL_RETURN_GROUND_VIA_DISTANCE, "S:=SIG R:=GND", -1, 5 * MM);
        CHECK(mt_note_has(missing, "At 1 layer change, more tracks go to one layer"), "the reason");
        CHECK(mt_judge(missing)->state != CP_OBL_PASS && mt_judge(near)->state != CP_OBL_PASS, "no result");
        CHECK(mt_answer(near)->value.incomplete, "the distance is not complete");
    }
}

/* ---- Copper near a trace with an impedance --------------------------------------------------- */

/* The trace is 0.2 mm above its plane. Ground copper beside it counts up to a distance of 1 mm. */
static void test_copper_beside_trace(void)
{
    int64_t low[2] = {0, 0};
    mt_board();
    for (uint32_t i = 0U; i < 2U; ++i) {
        const CpBoardBox guard = {{15 * MM, 30700 * UM}, {75 * MM, 32 * MM}};
        mt_again();
        trace_at(0);
        mt_plane("GND", "In1.Cu", most, NULL, 0U);
        if (i == 1U) {
            mt_plane("GND", "F.Cu", guard, NULL, 0U);
        }
        CHECK(mt_open(), "copper 0.6 mm beside a trace");
        const uint32_t item = mt_obligation(CP_OBL_IMPEDANCE_SINGLE, "S:=SIG R:=GND", 10 * MM, 200 * MM);
        CHECK(mt_judge(item)->state == CP_OBL_PASS, "the impedance has a value");
        low[i] = mt_answer(item)->value.low;
    }
    CHECK(low[1] < low[0], "copper at three heights makes the impedance smaller");
}

/* A counterbore counts up to 10 times the thickness of the board, which is 16 mm. */
static void test_counterbore_beside_trace(void)
{
    mt_board();
    trace_at(0);
    mt_plane("GND", "In1.Cu", most, NULL, 0U);
    mt_add("(via (at 40 44) (size 0.6) (drill 0.3) (layers \"F.Cu\" \"B.Cu\")"
           " (front_post_machining counterbore (size 1) (depth 0.2)) (net \"GND\") (uuid bored))\n");
    CHECK(mt_open(), "a counterbore 14 mm beside a trace");
    const uint32_t item = mt_obligation(CP_OBL_IMPEDANCE_SINGLE, "S:=SIG R:=GND", 10 * MM, 200 * MM);
    CHECK(mt_judge(item)->state == CP_OBL_NOT_CHECKED, "the impedance is not known");
}

/* ---- The largest area of a plane ------------------------------------------------------------- */

static void add_teardrop(void)
{
    mt_add("(zone (net \"GND\") (layer \"In1.Cu\") (uuid drop) (hatch edge 0.5) (priority 9)\n"
           "(attr (teardrop (type padvia))) (connect_pads yes (clearance 0)) (min_thickness 0.1)\n"
           "(fill yes) (polygon (pts (xy 40 29.7) (xy 41 29.9) (xy 41 30.1) (xy 40 30.3)))\n"
           "(filled_polygon (layer \"In1.Cu\") (pts (xy 40 29.7) (xy 41 29.9) (xy 41 30.1) (xy 40 30.3))))\n");
}

/* On In1.Cu, GND has only a track with a teardrop. The plane there is VDD. A teardrop in an opening of its own plane is also no plane. */
static void test_teardrop_is_no_plane(void)
{
    const CpBoardBox hole = beside(4000, 4000, 4000, 4000);
    mt_board();
    mt_two_pads("C1", "100n", at_um(40000, 27000), 90, "GND", "VDD");
    mt_track("F.Cu", at_um(40000, 27800), middle, 300 * UM, "GND");
    mt_via("G1", middle, "GND");
    mt_track("In1.Cu", middle, at_um(42000, 30000), 200 * UM, "GND");
    add_teardrop();
    mt_plane("VDD", "In1.Cu", most, &hole, 1U);
    CHECK(mt_open(), "a teardrop on the layer of another plane");
    const uint32_t item = mt_obligation(CP_OBL_DECOUPLING_OWN_GROUND_VIA, "S:C1 R:=GND", -1, 1 * MM);
    mt_expect_reason(item, CP_OBL_FAIL, CP_OBL_REASON_ABSENT);
    mt_again();
    trace_at(0);
    mt_via("G1", middle, "GND");
    add_teardrop();
    expect_open(hole, "a teardrop in an opening of its plane");
}

/* A value that is larger than the area of the check needs the complete board. The edge of the plane is 38.55 mm from
 * the crystal, and the counterbore is only 20 mm away. */
static void test_far_plane_edge(void)
{
    mt_board();
    for (int bored = 0; bored < 2; ++bored) {
        mt_again();
        mt_two_pads("Y1", "16MHz", at_um(50000, 40000), 0, "XI", "XO");
        mt_add("(via (at 72 40) (size 0.6) (drill 0.3) (layers \"F.Cu\" \"B.Cu\") %s (net \"GND\") (uuid bored))\n",
               bored == 1 ? "(front_post_machining counterbore (size 1) (depth 0.2))" : "");
        mt_plane("GND", "In1.Cu", most, NULL, 0U);
        CHECK(mt_open(), "a counterbore nearer than the edge");
        const uint32_t item = mt_obligation(CP_OBL_OSCILLATOR_PLANE_EDGE_DISTANCE, "S:Y1 R:=GND", 25 * MM, -1);
        CHECK(mt_judge(item)->state == (bored == 1 ? CP_OBL_NOT_CHECKED : CP_OBL_PASS), "the edge of the plane");
    }
}

/* ---- More objects without a known shape than the store has --------------------------------------- */

/* The counterbore of SIG is the last one of the file. */
static void test_full_store_of_cuts(void)
{
    mt_board();
    mt_many_counterbores("GND");
    mt_two_pads("R1", "10k", at_um(10000, 30000), 0, "GND", "SIG");
    mt_two_pads("R2", "10k", at_um(60000, 30000), 180, "GND", "SIG");
    mt_track("F.Cu", at_um(10800, 30000), middle, 200 * UM, "SIG");
    mt_track("F.Cu", middle, at_um(59200, 30000), 200 * UM, "SIG");
    mt_add("(via (at 40 30) (size 0.6) (drill 0.3) (layers \"F.Cu\" \"B.Cu\")"
           " (front_post_machining counterbore (size 1) (depth 0.2)) (net \"SIG\") (uuid last))\n");
    mt_plane("GND", "In1.Cu", most, NULL, 0U);
    mt_plane("GND", "In2.Cu", most, NULL, 0U);
    CHECK(mt_open(), "more counterbores than the store has");
    const uint32_t length = mt_obligation(CP_OBL_GENERAL_TRACE_LENGTH, "S:=SIG", -1, 90 * MM);
    CHECK(mt_judge(length)->state == CP_OBL_NOT_CHECKED, "the length of the trace");
    const uint32_t apart = mt_obligation(CP_OBL_STACKUP_PLANE_DISTANCE, "", -1, 5 * MM);
    CHECK(mt_judge(apart)->state == CP_OBL_NOT_CHECKED, "the distance of the planes");
}

/* Zones without a fill in a corner, and then a hatched drawing beneath the only place without a plane. */
static void test_full_store_of_zones(void)
{
    enum { ZONES = 1030 };
    const CpBoardBox slot = beside(2000, 10000, 2000, 10000);
    mt_board();
    for (int i = 0; i < ZONES; ++i) {
        mt_add("(zone (net \"GND\") (layer \"In1.Cu\") (uuid z%d) (hatch edge 0.5) (connect_pads (clearance 0.2))"
               " (min_thickness 0.2) (polygon (pts (xy 97 76) (xy 98 76) (xy 98 77))))\n", i);
    }
    mt_add("(gr_rect (start 39 29) (end 41 31) (stroke (width 0.1) (type solid)) (fill hatch)"
           " (layer \"In1.Cu\") (net \"VCC\") (uuid drawn))\n");
    trace_at(0);
    mt_plane("GND", "In1.Cu", most, &slot, 1U);
    CHECK(mt_open(), "more zones without a fill than the store has");
    const uint32_t item = mt_obligation(CP_OBL_RETURN_PLANE_CROSSINGS, "S:=SIG R:=GND", -1, 0);
    CHECK(mt_judge(item)->state == CP_OBL_NOT_CHECKED, "the place without a plane");
}

void test_measure_holes(void)
{
    test_uneven_hole();
    test_wide_relief();
    test_slot_at_own_via();
    test_objects_in_hole();
    test_pin_without_copper();
    test_unplated_hole();
    test_relief_beside_hole();
    test_hatched_pin_in_divided_hole();
    test_three_vias_of_pair();
    test_trace_between_holes();
    test_owner_of_hole();
    test_opening_at_zone_edge();
    test_via_in_pin();
    test_island_in_hole();
    test_open_zone_in_slot();
    test_two_branches();
    test_copper_beside_trace();
    test_counterbore_beside_trace();
    test_teardrop_is_no_plane();
    test_far_plane_edge();
    test_full_store_of_cuts();
    test_full_store_of_zones();
}
