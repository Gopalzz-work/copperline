#include <math.h>
#include <stdio.h>
#include "measure_testing.h"

/* The limits in the definition of a neck. On each board, one limit decides alone if the copper ends at a place. The thermal pad is 3 mm
 * wide. The expected areas are those of the plan. */

typedef struct {
    double x;
    double y;
} Spot;

static CpBoardPoint at(double x, double y)
{
    const CpBoardPoint point = {(int32_t)floor(x * 1e6 + 0.5), (int32_t)floor(y * 1e6 + 0.5)};
    return point;
}

static CpBoardBox box(double left, double top, double right, double bottom)
{
    const CpBoardBox result = {at(left, top), at(right, bottom)};
    return result;
}

/* A part with a thermal pad of 3 mm, and a pin of another net far away. */
static void thermal_part(double x, double y)
{
    mt_add("(footprint \"T:EP\" (layer \"F.Cu\") (uuid U1) (at %.6f %.6f)\n(property \"Reference\" \"U1\" (at 0 0) (layer \"F.Fab\"))\n"
           "(pad \"9\" smd rect (at 0 0) (size 3 3) (layers \"F.Cu\") (net \"GND\") (uuid U1_9))\n"
           "(pad \"1\" smd rect (at 0 40) (size 0.5 0.5) (layers \"F.Cu\") (net \"OUT\") (uuid U1_1)))\n", x, y);
}

static const CpOblResult *area_with(int64_t limit)
{
    return mt_judge(mt_obligation(CP_OBL_HEAT_COPPER_AREA, "S:U1.9", limit, -1));
}

/* The area is between the two numbers, in mm2. */
static void expect_area(double low, double high, const char *label)
{
    const CpOblResult *judged = area_with(MM);
    const double value = (double)judged->measured.low / 1e6;
    CHECK(judged->measured.has_value && value >= low && value <= high, label);
}

/* ---- A hole that is larger than 4 mm ------------------------------------------------------------------- */

/* A pin with a clearance hole divides a strip, and the copper on both sides of it is narrower than the pad. A hole up to 4 mm is no
 * neck. For a larger one, the definition does not decide it: the rule knows the two areas, and a limit between them is not checked. */
static void test_large_hole(void)
{
    static const double halves[3] = {1.4, 1.6, 2.5};
    for (int side = 0; side < 2; ++side) {
        for (int i = 0; i < 3; ++i) {
            const double half = halves[i];
            const double wide = half + 1.5;
            const CpBoardBox hole = box(35 - half, 20 - half, 35 + half, 20 + half);
            const CpOblRuleId rule = side == 0 ? CP_OBL_HEAT_COPPER_AREA : CP_OBL_HEAT_PLANE_CONTACT;
            const double all = 50.0 * 2.0 * wide - 4.0 * half * half;
            mt_board();
            thermal_part(15, 20);
            mt_via("V1", at(15, 20), "GND");
            mt_add("(footprint \"T:Pin\" (layer \"F.Cu\") (uuid J1) (at 35 20)\n(property \"Reference\" \"J1\" (at 0 0) (layer \"F.Fab\"))\n"
                   "(pad \"1\" thru_hole rect (at 0 0) (size %.6f %.6f) (drill 1) (layers \"*.Cu\") (net \"SIG\") (uuid J1_1)))\n",
                   2.0 * half - 0.8, 2.0 * half - 0.8);
            mt_plane("GND", side == 0 ? "F.Cu" : "B.Cu", box(10, 20 - wide, 60, 20 + wide), &hole, 1U);
            CHECK(mt_open(), "a strip with a pin in it");
            const uint32_t less = mt_obligation(rule, "S:U1.9", (int64_t)(0.4 * all) * MM, -1);
            CHECK(mt_judge(less)->state == CP_OBL_PASS, "the area before the hole is sufficient");
            const uint32_t more = mt_obligation(rule, "S:U1.9", (int64_t)(0.8 * all) * MM, -1);
            CHECK(mt_judge(more)->state == (i == 0 ? CP_OBL_PASS : CP_OBL_NOT_CHECKED), "the area behind the hole");
            const uint32_t most = mt_obligation(rule, "S:U1.9", (int64_t)(1.1 * all) * MM, -1);
            CHECK(mt_judge(most)->state == CP_OBL_FAIL, "more than the complete strip");
        }
    }
}

/* ---- The ring of a relief --------------------------------------------------------------------------------- */

/* The relief on the right side of the pad joins the outside of the zone. The opening goes 0.38 mm from the pad: the gap of 0.3 mm and a
 * half of the smallest width of the zone. It is no neck. With an opening of 0.45 mm, a slot stays. In a zone that gives a relief only to
 * plated pads, the same opening is no relief of the pad. The crossing of two edges in a hatched zone can leave a hole of some nanometres in
 * the copper beside the pad, and it changes nothing. */
static void test_ring_of_relief(void)
{
    static const double widths[4] = {0.38, 0.45, 0.38, 0.38};
    mt_board();
    for (int i = 0; i < 4; ++i) {
        const CpBoardBox gaps[3] = {box(21.5, 10, 21.5 + widths[i], 14.35), box(21.5, 14.65, 21.5 + widths[i], 20),
                                    box(22.0, 15.0, 22.00004, 15.00004)};
        mt_again();
        thermal_part(20, 14.5);
        if (i == 2) {
            mt_relief_at_holes();
        }
        mt_plane("GND", "F.Cu", box(10, 10, 60, 20), gaps, i == 3 ? 3U : 2U);
        CHECK(mt_open(), "a relief that joins the outside");
        const bool joined = (bool)(i % 3 == 0);
        expect_area(joined ? 490.0 : 110.0, joined ? 500.0 : 120.0, "the ring of a relief");
    }
}

/* An opening between the rings of the pad is filled if no place of it is farther than two gaps from the pad. */
static void test_opening_at_rings(void)
{
    static const double widths[2] = {0.55, 0.9};
    mt_board();
    for (int i = 0; i < 2; ++i) {
        const double right = 21.5 + widths[i];
        const CpBoardBox gaps[2] = {box(21.5, 12.8, right, 14.35), box(21.5, 14.65, right, 16.2)};
        mt_again();
        thermal_part(20, 14.5);
        mt_plane("GND", "F.Cu", box(10, 12.6, 60, 16.4), gaps, 2U);
        CHECK(mt_open(), "an opening beside the ring of a relief");
        expect_area(i == 0 ? 180.0 : 40.0, i == 0 ? 190.0 : 46.0, "an opening of two gaps");
    }
}

/* Two pads of the plane are at one opening. It is the even hole around one of them, but it is no relief, because the other pad is in it
 * too. The trace above it has one place without a plane. */
static void test_opening_with_two_pads(void)
{
    const CpBoardBox hole = box(38.9, 28.9, 41.1, 31.1);
    for (int i = 0; i < 4; ++i) {
        mt_board();
        mt_two_pads("R1", "10k", at(10, 30.8), 0, "GND", "SIG");
        mt_two_pads("R2", "10k", at(80, 30.8), 0, "SIG", "GND");
        mt_track("F.Cu", at(10.8, 30.8), at(79.2, 30.8), 200 * UM, "SIG");
        for (int k = 0; k < 2; ++k) {
            const bool first = (bool)(k == i % 2);
            if (!first && i >= 2) {
                continue;
            }
            mt_add("(footprint \"T:Pin\" (layer \"F.Cu\") (uuid J%d) (at %.6f 30)\n(property \"Reference\" \"J%d\" (at 0 0) (layer \"F.Fab\"))\n"
                   "(pad \"1\" thru_hole rect (at 0 0) (size 1 1) (drill 0.5) (layers \"*.Cu\") (net \"GND\") (uuid J%d_1)))\n",
                   k + 1, first ? 40.0 : 41.6, k + 1, k + 1);
        }
        mt_plane("GND", "In1.Cu", box(1, 1, 99, 79), &hole, 1U);
        CHECK(mt_open(), "two pads of the plane at an opening");
        mt_expect(mt_obligation(CP_OBL_RETURN_PLANE_CROSSINGS, "S:=SIG R:=GND", -1, 0), i < 2 ? CP_OBL_FAIL : CP_OBL_PASS, i < 2 ? MM : 0, 0);
    }
}

/* ---- The size of an area ------------------------------------------------------------------------------------- */

/* The plane on the back is narrower than the pad, so the area is 0 with an error. A limit in this error is not checked. */
static void test_narrow_plane(void)
{
    mt_board();
    thermal_part(20, 20);
    mt_via("V1", at(20, 20), "GND");
    mt_plane("GND", "B.Cu", box(10, 19, 60, 21), NULL, 0U);
    CHECK(mt_open(), "a narrow plane on the back");
    CHECK(mt_judge(mt_obligation(CP_OBL_HEAT_PLANE_CONTACT, "S:U1.9", 5 * MM, -1))->state == CP_OBL_NOT_CHECKED, "a limit in the error");
    CHECK(mt_judge(mt_obligation(CP_OBL_HEAT_PLANE_CONTACT, "S:U1.9", 10 * MM, -1))->state == CP_OBL_FAIL, "a limit above the error");
}

/* The pad has a narrow tongue. It counts completely, also behind the place where it gets narrower. */
static void test_tongue_of_pad(void)
{
    mt_board();
    mt_add("(footprint \"T:EP\" (layer \"F.Cu\") (uuid U1) (at 20 20)\n(property \"Reference\" \"U1\" (at 0 0) (layer \"F.Fab\"))\n"
           "(pad \"9\" smd custom (at 0 0) (size 3 3) (layers \"F.Cu\") (net \"GND\") (zone_connect 2) (options (clearance outline)"
           " (anchor rect)) (primitives (gr_poly (pts (xy 1 -0.5) (xy 11.5 -0.5) (xy 11.5 0.5) (xy 1 0.5)) (width 0) (fill yes)))"
           " (uuid U1_9)))\n");
    mt_plane("GND", "F.Cu", box(10, 10, 20, 30), NULL, 0U);
    CHECK(mt_open(), "a pad with a tongue");
    expect_area(214.3, 214.7, "a pad with a tongue");
}

/* ---- Holes with any shape --------------------------------------------------------------------------------------- */

static uint32_t seed = 1U;

static double any(double low, double high)
{
    seed = seed * 1664525U + 1013904223U;
    return low + (high - low) * ((double)(seed >> 8U) / 16777216.0);
}

/* A cell of the plane with a round hole in it: a left half and a right half. Return the area of the hole. */
static double cell(CpBoardBox area, Spot middle, double radius)
{
    enum { SIDES = 24, HALF = SIDES / 2 };
    static const double turn = 6.283185307179586;
    Spot rim[SIDES];
    double hole = 0.0;
    for (int i = 0; i < (int)SIDES; ++i) {
        const double angle = turn * ((double)i - 0.25 * (double)SIDES) / (double)SIDES;
        rim[i] = (Spot){middle.x + radius * cos(angle), middle.y + radius * sin(angle)};
    }
    for (int side = 0; side < 2; ++side) {
        const double edge = (double)(side == 0 ? area.max.x : area.min.x) / 1e6;
        const int step = side == 0 ? 1 : (int)SIDES - 1;
        mt_add("(filled_polygon (layer \"F.Cu\") (pts (xy %.6f %.6f) (xy %.6f %.6f) (xy %.6f %.6f)", middle.x,
               (double)area.max.y / 1e6, edge, (double)area.max.y / 1e6, edge, (double)area.min.y / 1e6);
        mt_add(" (xy %.6f %.6f)", middle.x, (double)area.min.y / 1e6);
        for (int i = 0, k = 0; i <= (int)HALF; ++i, k = (k + step) % (int)SIDES) {
            mt_add(" (xy %.6f %.6f)", rim[k].x, rim[k].y);
        }
        mt_add("))\n");
    }
    for (int i = 0; i < (int)SIDES; ++i) {
        const Spot next = rim[(i + 1) % (int)SIDES];
        hole += 0.5 * (rim[i].x * next.y - rim[i].y * next.x);
    }
    return fabs(hole);
}

/* A row of vias with round clearance holes divides the plane. Vias of the plane are on the edges of the holes. No hole is a neck. */
static void test_row_of_round_holes(void)
{
    enum { HOLES = 6 };
    mt_board();
    for (int i = 0; i < 40; i += (int)MT_EACH) {
        Spot vias[HOLES];
        double radii[HOLES];
        double area = 50.0 * 2.2 * (double)HOLES;
        mt_again();
        thermal_part(20, 15);
        mt_add("(zone (net \"GND\") (layer \"F.Cu\") (uuid fill) (hatch edge 0.5) (connect_pads yes (clearance 0.2)) (min_thickness 0.2)\n"
               "(fill yes (thermal_gap 0.3) (thermal_bridge_width 0.3)) (polygon (pts (xy 10 10) (xy 60 10) (xy 60 23.2) (xy 10 23.2)))\n");
        for (int k = 0; k < (int)HOLES; ++k) {
            const double top = 10.0 + 2.2 * (double)k;
            vias[k] = (Spot){any(34.0, 36.0), any(top + 1.05, top + 1.15)};
            radii[k] = any(0.6, 0.9);
            area -= cell(box(10, top, 60, top + 2.2), vias[k], radii[k]);
        }
        mt_add(")\n");
        for (int k = 0; k < (int)HOLES; ++k) {
            char name[2][8];
            const double angle = any(0.0, 6.28);
            (void)snprintf(name[0], sizeof name[0], "S%d", k);
            (void)snprintf(name[1], sizeof name[1], "G%d", k);
            mt_via(name[0], at(vias[k].x, vias[k].y), "SIG");
            if (k % 2 == 1) {
                mt_via(name[1], at(vias[k].x + (radii[k] + 0.2) * cos(angle), vias[k].y + (radii[k] + 0.2) * sin(angle)), "GND");
            }
        }
        CHECK(mt_open(), "a row of round holes");
        expect_area(area - 1.0, area + 2.0, "the area behind a row of round holes");
    }
}

void test_measure_necks(void)
{
    test_large_hole();
    test_ring_of_relief();
    test_opening_at_rings();
    test_opening_with_two_pads();
    test_narrow_plane();
    test_tongue_of_pad();
    test_row_of_round_holes();
}
