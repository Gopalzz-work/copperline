#include <math.h>
#include <stdio.h>
#include <string.h>
#include "measure_all.h"

/* Boards with a known answer, for objects that a rule can leave out by mistake: a zone without a fill, a
 * counterbore, a part that is not fitted, a pad of a circuit before a fuse, the copper of a net tie, the
 * thermal relief of a pin, and copper far away. */

static CpBoardPoint at(double x, double y)
{
    const CpBoardPoint point = {(int32_t)lround(x * MM), (int32_t)lround(y * MM)};
    return point;
}

static void expect(uint32_t item, CpOblState state, const char *label)
{
    if (mt_judge(item)->state != state) {
        CHECK(false, label);
        ma_print(item, label);
    }
}

/* A zone with its fill, or without one. */
static void zone(const char *net, const char *layer, CpBoardBox box, bool filled)
{
    static unsigned number;
    if (filled) {
        mt_plane(net, layer, box, NULL, 0U);
        return;
    }
    number++;
    mt_add("(zone (net \"%s\") (layer \"%s\") (uuid open%u) (hatch edge 0.5) (connect_pads"
           " (clearance 0.2)) (min_thickness 0.2) (fill (thermal_gap 0.3)"
           " (thermal_bridge_width 0.3)) (polygon (pts (xy %.6f %.6f) (xy %.6f %.6f)"
           " (xy %.6f %.6f) (xy %.6f %.6f))))\n", net, layer, number, box.min.x / 1e6,
           box.min.y / 1e6, box.max.x / 1e6, box.min.y / 1e6, box.max.x / 1e6, box.max.y / 1e6,
           box.min.x / 1e6, box.max.y / 1e6);
}

/* A test pad. type can be "(attr dnp)". */
static void pad(const char *name, CpBoardPoint place, double size, const char *layer, const char *net)
{
    mt_add("(footprint \"T:P\" (layer \"%s\") (uuid %s) (at %.6f %.6f)\n"
           "(property \"Reference\" \"%s\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"1\" smd rect (at 0 0) (size %.3f %.3f) (layers \"%s\" \"F.Mask\") (net \"%s\")"
           " (uuid %s_1)))\n", layer, name, place.x / 1e6, place.y / 1e6, name, size, size, layer, net,
           name);
}

static const CpBoardBox FULL = {{MM, MM}, {99 * MM, 79 * MM}};

/* ---- A zone without a fill ------------------------------------------------------------------------ */

/* The zone is over the narrow track. Without its fill, the width is not known. */
static void test_open_zone(void)
{
    mt_board();
    for (int filled = 1; filled >= 0; --filled) {
        const CpOblState state = filled == 1 ? CP_OBL_PASS : CP_OBL_NOT_CHECKED;
        mt_again();
        mt_two_pads("J1", "In", at(10, 20), 0, "GND", "LINE");
        mt_two_pads("D1", "TVS", at(40, 20), 0, "LINE", "GND");
        mt_track("F.Cu", at(40.8, 20), at(42, 20), 800 * UM, "GND");
        mt_via("V2", at(42, 20), "GND");
        mt_track("F.Cu", at(10.8, 20), at(39.2, 20), 200 * UM, "LINE");
        zone("LINE", "F.Cu", (CpBoardBox){at(10.5, 19), at(39.5, 21)}, filled == 1);
        mt_two_pads("C1", "100n", at(60, 40), 0, "VDD", "GND");
        mt_track("F.Cu", at(60.8, 40), at(63, 40), 200 * UM, "GND");
        mt_via("V1", at(63, 40), "GND");
        zone("GND", "F.Cu", (CpBoardBox){at(60.5, 38), at(65, 42)}, filled == 1);
        zone("GND", "In1.Cu", FULL, true);
        CHECK(mt_open(), "a zone above a narrow track");
        expect(mt_obligation(CP_OBL_PROTECTION_TRACE_WIDTH, "S:D1.1 V:J1.2 R:=GND", 400 * UM, -1), state,
               "the width of the line");
        expect(mt_obligation(CP_OBL_DECOUPLING_THIN_CONNECTION, "S:C1.2", -1, 0), state,
               "the connection of a capacitor");
    }
}

/* The feedback net is on the top and the switch net on the bottom. A ground plane is between them. */
static void test_open_plane(void)
{
    mt_board();
    for (int filled = 1; filled >= 0; --filled) {
        mt_again();
        mt_two_pads("R1", "1k", at(30, 19.2), 90, "FB", "A");
        mt_track("F.Cu", at(30, 20), at(30, 40), 200 * UM, "FB");
        mt_two_pads("L1", "1u", at(70, 60), 0, "SW", "VOUT");
        mt_track("B.Cu", at(29, 10), at(29, 30), 200 * UM, "SW");
        mt_via("V1", at(29, 10), "SW");
        mt_track("F.Cu", at(29, 10), at(69.2, 10), 200 * UM, "SW");
        mt_track("F.Cu", at(69.2, 10), at(69.2, 60), 200 * UM, "SW");
        pad("TP1", at(30, 40), 1.0, "F.Cu", "FB");
        zone("GND", "In1.Cu", FULL, filled == 1);
        CHECK(mt_open(), "a plane between the feedback net and the switch net");
        expect(mt_obligation(CP_OBL_SWITCHING_FEEDBACK_DISTANCE, "S:=FB A:=SW R:=GND", 1400 * UM, -1),
               filled == 1 ? CP_OBL_PASS : CP_OBL_NOT_CHECKED, "the plane hides the switch net");
    }
}

/* A counterbore of the switch net removes some of its copper. */
static void test_own_counterbore(void)
{
    mt_board();
    for (int bored = 0; bored < 2; ++bored) {
        mt_again();
        pad("TP1", at(30, 30), 1.0, "F.Cu", "SW");
        zone("SW", "F.Cu", (CpBoardBox){at(25, 25), at(35, 35)}, true);
        mt_add("(via (at 31.5 31.5) (size 0.6) (drill 0.3) (layers \"F.Cu\" \"B.Cu\") %s (net \"SW\")"
               " (uuid V1))\n", bored == 1 ? "(front_post_machining counterbore (size 4) (depth 0.5))" : "");
        CHECK(mt_open(), "a counterbore in the switch net");
        expect(mt_obligation(CP_OBL_SWITCHING_NODE_AREA, "S:=SW", -1, 95 * (int64_t)CP_OBL_SCALE),
               bored == 1 ? CP_OBL_NOT_CHECKED : CP_OBL_FAIL, "the area of the switch net");
    }
}

/* ---- The order in the file ----------------------------------------------------------------------- */

/* The trace has two planes beneath it, and one of them has no fill. */
static void test_plane_order(void)
{
    const MaBoard board = {.layers = 4U};
    CpOblState first = CP_OBL_NOT_CHECKED;
    for (uint32_t i = 0U; i < 12U; ++i) {
        ma_board(&board);
        zone("GND_ISO", "In1.Cu", (CpBoardBox){at(1, 60), at(8, 79)}, false);
        zone("GND_ISO", "In1.Cu", (CpBoardBox){at(20, 20), at(30, 30)}, false);
        mt_shuffle(i);
        CHECK(mt_open(), "two planes in another order");
        const MaExample *example = ma_example(CP_OBL_RETURN_PLANE_CROSSINGS);
        const CpOblState state = mt_judge(ma_add(example, example->objects, MA_LIMIT_WIDE))->state;
        first = i == 0U ? state : first;
        CHECK(state == first, "the order of the zones has no effect");
    }
}

/* ---- The thermal relief of a pin --------------------------------------------------------------------- */

typedef struct {
    const char *name;
    int pins;
    double size;
    double pitch;
    double offset; /* From the middle of the trace to that of the pins. */
    int planes;
    bool own; /* The pins have the net of the plane. */
} Row;

/* The four openings around the pin, with a gap and with spokes of 0.5 mm. The corners have two openings that
 * touch each other. */
static size_t relief(CpBoardBox *holes, double x, double y, double size)
{
    const double near = size / 2.0;
    const double far = near + 0.5;
    size_t count = 0U;
    for (int i = 0; i < 4; ++i) {
        const double sx = i % 2 == 0 ? -1.0 : 1.0;
        const double sy = i < 2 ? -1.0 : 1.0;
        const double one[4] = {x + sx * 0.25, y + sy * near, x + sx * far, y + sy * far};
        const double two[4] = {x + sx * near, y + sy * 0.25, x + sx * far, y + sy * far};
        holes[count].min = at(fmin(one[0], one[2]), fmin(one[1], one[3]));
        holes[count].max = at(fmax(one[0], one[2]), fmax(one[1], one[3]));
        holes[count + 1U].min = at(fmin(two[0], two[2]), fmin(two[1], two[3]));
        holes[count + 1U].max = at(fmax(two[0], two[2]), fmax(two[1], two[3]));
        count += 2U;
    }
    return count;
}

static void draw_row(const Row *row)
{
    static CpBoardBox holes[8 * 20];
    size_t count = 0U;
    mt_again();
    mt_two_pads("R1", "0", at(9.2, 20), 0, "A", "SIG");
    mt_two_pads("R2", "0", at(90.8, 20), 0, "SIG", "B");
    mt_track("F.Cu", at(10, 20), at(90, 20), 350 * UM, "SIG");
    for (int i = 0; i < row->pins; ++i) {
        const double x = 18.0 + row->pitch * (double)i;
        const double y = 20.0 + row->offset;
        mt_add("(footprint \"T:J\" (layer \"B.Cu\") (uuid J%d) (at %.3f %.3f)\n"
               "(property \"Reference\" \"J%d\" (at 0 0) (layer \"B.SilkS\"))\n"
               "(pad \"1\" thru_hole rect (at 0 0) (size %.3f %.3f) (drill 1) (layers \"*.Cu\")"
               " (net \"%s\") (uuid J%d_1)))\n", i, x, y, i, row->size, row->size,
               row->own ? "GND" : "P", i);
        if (row->own) {
            count += relief(&holes[count], x, y, row->size);
        } else {
            const double far = row->size / 2.0 + 0.5;
            holes[count].min = at(x - far, y - far);
            holes[count].max = at(x + far, y + far);
            count++;
        }
    }
    mt_plane("GND", "In1.Cu", FULL, holes, count);
    if (row->planes == 2) {
        mt_plane("GND", "In2.Cu", FULL, holes, count);
    }
}

static void test_reliefs(void)
{
    static const Row rows[] = {
        {"no pins", 0, 3.0, 5.08, 1.875, 1, true},
        {"12 pins of 3 mm", 12, 3.0, 5.08, 1.875, 1, true},
        {"12 pins of 3 mm with a second plane", 12, 3.0, 5.08, 1.875, 2, true},
        {"20 pins of 1.7 mm", 20, 1.7, 2.54, 1.225, 1, true},
        {"4 pins of 5 mm", 4, 5.0, 12.0, 2.875, 1, true},
        {"20 pins of other nets", 20, 1.7, 2.54, 1.225, 1, false}};
    const int64_t ohm = (int64_t)CP_OBL_SCALE;
    mt_board();
    for (size_t i = 0U; i < sizeof rows / sizeof rows[0]; ++i) {
        draw_row(&rows[i]);
        CHECK(mt_open(), rows[i].name);
        expect(mt_obligation(CP_OBL_IMPEDANCE_SINGLE, "S:=SIG R:=GND", 20 * ohm, 200 * ohm),
               rows[i].pins == 0 ? CP_OBL_PASS : CP_OBL_NOT_CHECKED, rows[i].name);
    }
}

/* ---- Two vias in a way ----------------------------------------------------------------------------- */

/* SIG goes from the top through V1 to the bottom, and there to V2. The next track starts in V2, but not at
 * its middle. The plane beneath has an opening there, and the board has no ground via. */
static void test_way_in_via(void)
{
    const CpBoardBox small = {at(49.5, 19.5), at(51.7, 20.5)};
    const CpBoardBox large = {at(47, 17), at(53.5, 23)};
    static const double starts[] = {51.2, 51.3, 51.45};
    mt_board();
    for (size_t i = 0U; i < sizeof starts / sizeof starts[0]; ++i) {
        mt_again();
        mt_two_pads("R1", "0", at(9.2, 20), 0, "A", "SIG");
        mt_track("F.Cu", at(10, 20), at(50, 20), 150 * UM, "SIG");
        mt_via("V1", at(50, 20), "SIG");
        mt_track("B.Cu", at(50, 20), at(51.2, 20), 150 * UM, "SIG");
        mt_via("V2", at(51.2, 20), "SIG");
        mt_track("B.Cu", at(starts[i], 20), at(90, 20), 150 * UM, "SIG");
        pad("TP2", at(90, 20), 1.0, "B.Cu", "SIG");
        mt_plane("GND", "In1.Cu", FULL, &small, 1U);
        mt_plane("GND", "In2.Cu", FULL, &large, 1U);
        CHECK(mt_open(), "a way with two vias");
        expect(mt_obligation(CP_OBL_RETURN_MISSING_GROUND_VIA, "S:=SIG R:=GND", -1, 0), CP_OBL_FAIL,
               "two tracks end in the same via");
    }
}

/* ---- Parts that are not fitted ------------------------------------------------------------------------ */

/* A resistor with two pads. Put it on the board only if it is not NULL. */
static void not_fitted(const char *name, CpBoardPoint place, const char *net_one, const char *net_two)
{
    mt_add("(footprint \"T:R\" (layer \"F.Cu\") (uuid %s) (at %.6f %.6f) (attr smd dnp)\n"
           "(property \"Reference\" \"%s\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(property \"Height\" \"4 mm\" (at 0 0) (layer \"F.Fab\"))\n"
           "(fp_rect (start -1.5 -0.8) (end 1.5 0.8) (stroke (width 0.05) (type solid)) (fill no)"
           " (layer \"F.CrtYd\") (uuid %s_y))\n"
           "(pad \"1\" smd rect (at -0.8 0) (size 0.8 0.9) (layers \"F.Cu\" \"F.Mask\") (net \"%s\")"
           " (uuid %s_1))\n"
           "(pad \"2\" smd rect (at 0.8 0) (size 0.8 0.9) (layers \"F.Cu\" \"F.Mask\") (net \"%s\")"
           " (uuid %s_2)))\n", name, place.x / 1e6, place.y / 1e6, name, name, net_one, name, net_two,
           name);
}

/* The two sense lines go from R1 to U1. R2 on the short way is not fitted. R3 is on a long way. */
static void sense_board(bool detour)
{
    mt_again();
    mt_two_pads("R1", "10m", at(10, 20), 90, "IN", "OUT"); /* Pads at (10, 20.8) and (10, 19.2). */
    mt_track("F.Cu", at(10, 20.8), at(20, 20.8), 200 * UM, "IN");
    mt_track("F.Cu", at(10, 19.2), at(30, 19.2), 200 * UM, "OUT");
    not_fitted("R2", at(20.8, 20.8), "IN", "FILT");
    mt_track("F.Cu", at(21.6, 20.8), at(30, 20.8), 200 * UM, "FILT");
    mt_two_pads("U1", "Amp", at(30, 20), 90, "FILT", "OUT");
    if (detour) {
        mt_track("F.Cu", at(20, 20.8), at(20, 40), 200 * UM, "IN");
        mt_track("F.Cu", at(20, 40), at(49.2, 40), 200 * UM, "IN");
        mt_two_pads("R3", "10", at(50, 40), 0, "IN", "FILT");
        mt_track("F.Cu", at(50.8, 40), at(50.8, 20.8), 200 * UM, "FILT");
        mt_track("F.Cu", at(50.8, 20.8), at(30, 20.8), 200 * UM, "FILT");
    }
}

static void test_fitted_way(void)
{
    static const CpOblRuleId rules[] = {CP_OBL_SENSE_UNPAIRED_LENGTH, CP_OBL_SENSE_OFF_PAD_STARTS,
                                        CP_OBL_SENSE_PARTS_BETWEEN};
    mt_board();
    for (int detour = 0; detour < 2; ++detour) {
        sense_board((bool)(detour == 1));
        CHECK(mt_open(), "a sense line with a part that is not fitted");
        for (size_t i = 0U; i < sizeof rules / sizeof rules[0]; ++i) {
            const uint32_t item = mt_obligation(rules[i], "S:R1.1 S:R1.2 V:U1.1 V:U1.2", -1,
                                                i == 0U ? 3 * MM : 0);
            const CpOblState state = mt_judge(item)->state;
            const bool start = (bool)(rules[i] == CP_OBL_SENSE_OFF_PAD_STARTS);
            CHECK(detour == 1 && i > 0U ? state == CP_OBL_PASS || (!start && state == CP_OBL_FAIL)
                                        : state != CP_OBL_PASS, cp_obl_rule(rules[i])->name);
        }
    }
}

/* A part that is not fitted has no body and no height. A display with a 3D model has a body. */
static void test_bodies(void)
{
    static const char model[] = "(model \"display.step\" (offset (xyz 0 0 0)) (scale (xyz 1 1 1))"
                                " (rotate (xyz 0 0 0)))";
    static const char *const above[] = {"", model,
                                        "(property \"Height\" \"4 mm\" (at 0 0) (layer \"F.Fab\"))"};
    mt_board();
    for (size_t i = 0U; i < 1U + sizeof above / sizeof above[0]; ++i) {
        mt_again();
        pad("TP1", at(30, 30), 1.5, "F.Cu", "NODE");
        if (i == 0U) {
            not_fitted("R9", at(30, 30), "A", "B");
        } else {
            mt_add("(footprint \"T:D\" (layer \"F.Cu\") (uuid DS1) (at 30 30)\n"
                   "(property \"Reference\" \"DS1\" (at 0 0) (layer \"F.SilkS\"))\n"
                   "(fp_rect (start -9 -9) (end 9 9) (stroke (width 0.1) (type solid)) (fill no)"
                   " (layer \"F.SilkS\") (uuid frame)) %s)\n", above[i - 1U]);
        }
        mt_add("(zone (net \"\") (layer \"F.Cu\") (uuid area) (name \"low\") (hatch edge 0.5) (keepout"
               " (tracks allowed) (vias allowed) (pads allowed) (copperpour allowed)"
               " (footprints not_allowed)) (polygon (pts (xy 20 20) (xy 40 20) (xy 40 40) (xy 20 40))))\n");
        CHECK(mt_open(), "a part above a test point");
        expect(mt_obligation(CP_OBL_MECHANICS_TEST_ACCESS, "S:=NODE", -1, 0),
               i <= 1U ? CP_OBL_PASS : CP_OBL_FAIL, "the body above the test point");
        if (i == 0U) {
            const CpOblResult *result = mt_judge(mt_obligation(CP_OBL_MECHANICS_HEIGHT, "S:#area", -1,
                                                               2 * MM));
            CHECK(result->state != CP_OBL_FAIL, "the height of a part that is not fitted");
        }
    }
}

/* ---- The ground plane of an oscillator ------------------------------------------------------------------ */

/* A zone of the ground on In1.Cu with this outline and one filled polygon of the same shape. */
static void ground_shape(const char *points)
{
    static unsigned number;
    number++;
    mt_add("(zone (net \"GND\") (layer \"In1.Cu\") (uuid side%u) (hatch edge 0.5) (connect_pads"
           " (clearance 0.2)) (min_thickness 0.2) (fill yes (thermal_gap 0.3)"
           " (thermal_bridge_width 0.3)) (polygon (pts %s)) (filled_polygon (layer \"In1.Cu\")"
           " (pts %s)))\n", number, points, points);
}

#define LEFT "(xy 1 1) (xy 15 1) (xy 15 79) (xy 1 79)"
#define RIGHT "(xy 85 1) (xy 99 1) (xy 99 79) (xy 85 79)"

/* The supply has the copper beneath the oscillator on In1.Cu, and the ground has some copper at the sides of
 * it: two areas, the same areas with a strip far away, an L, and a ring. In2.Cu is a full ground plane. */
static void test_ground_sides(void)
{
    static const char *const boards[][2] = {
        {LEFT, RIGHT},
        {"(xy 1 1) (xy 99 1) (xy 99 79) (xy 85 79) (xy 85 4) (xy 15 4) (xy 15 79) (xy 1 79)", NULL},
        {"(xy 1 1) (xy 99 1) (xy 99 4) (xy 15 4) (xy 15 79) (xy 1 79)", NULL},
        {"(xy 1 1) (xy 99 1) (xy 99 79) (xy 85 79) (xy 85 4) (xy 15 4) (xy 15 76) (xy 84.9 76)"
         " (xy 84.9 79) (xy 1 79)", NULL}};
    CpOblState first = CP_OBL_NOT_CHECKED;
    mt_board();
    for (size_t i = 0U; i < sizeof boards / sizeof boards[0]; ++i) {
        mt_again();
        mt_two_pads("Y1", "16MHz", at(50, 40), 0, "XI", "XO");
        mt_plane("VDD", "In1.Cu", (CpBoardBox){at(16, 5), at(84, 75)}, NULL, 0U);
        for (size_t k = 0U; k < 2U && boards[i][k] != NULL; ++k) {
            ground_shape(boards[i][k]);
        }
        mt_plane("GND", "In2.Cu", FULL, NULL, 0U);
        CHECK(mt_open(), "a ground area at the sides of an oscillator");
        const CpOblState state = mt_judge(mt_obligation(CP_OBL_OSCILLATOR_GROUND_GAPS, "S:Y1 R:=GND",
                                                        -1, 0))->state;
        first = i == 0U ? state : first;
        CHECK(state == first && state != CP_OBL_FAIL, "one rule for all shapes of the ground area");
    }
}

/* ---- Insulation -------------------------------------------------------------------------------------------- */

static void isolated_part(void)
{
    mt_add("(footprint \"T:O\" (layer \"F.Cu\") (uuid U1) (at 50 40)\n"
           "(property \"Reference\" \"U1\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"1\" smd rect (at -5 0) (size 3 3) (layers \"F.Cu\") (net \"GND\") (uuid U1_1))\n"
           "(pad \"2\" smd rect (at 5 0) (size 3 3) (layers \"F.Cu\") (net \"GND_ISO\")"
           " (uuid U1_2)))\n");
}

/* The shape of NetTie-2_SMD_Pad0.5mm of the KiCad library: the polygon has no net. */
static void net_tie(CpBoardPoint place)
{
    mt_add("(footprint \"NetTie:NetTie-2_SMD_Pad0.5mm\" (layer \"F.Cu\") (uuid NT1) (at %.6f %.6f)\n"
           "(property \"Reference\" \"NT1\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(net_tie_pad_groups \"1, 2\")\n"
           "(fp_poly (pts (xy -0.5 -0.25) (xy 0.5 -0.25) (xy 0.5 0.25) (xy -0.5 0.25))"
           " (stroke (width 0) (type solid)) (fill yes) (layer \"F.Cu\") (uuid tie))\n"
           "(pad \"1\" smd circle (at -0.5 0) (size 0.5 0.5) (layers \"F.Cu\") (net \"SH_A\")"
           " (uuid NT1_1))\n"
           "(pad \"2\" smd circle (at 0.5 0) (size 0.5 0.5) (layers \"F.Cu\") (net \"SH_B\")"
           " (uuid NT1_2)))\n", place.x / 1e6, place.y / 1e6);
}

/* Each shield has 0.2 mm to one side. A net tie at any distance makes one piece of them. */
static void test_far_tie(void)
{
    mt_board();
    for (int i = 0; i < 14; ++i) {
        const double y = 43.0 + 2.0 * i;
        mt_again();
        isolated_part();
        mt_track("F.Cu", at(44, 41.8), at(44, y), 200 * UM, "SH_A");
        mt_track("F.Cu", at(44, y), at(49.5, y), 200 * UM, "SH_A");
        mt_track("F.Cu", at(56, 41.8), at(56, y), 200 * UM, "SH_B");
        mt_track("F.Cu", at(56, y), at(50.5, y), 200 * UM, "SH_B");
        net_tie(at(50, y));
        CHECK(mt_open(), "two shields with a net tie");
        const uint32_t item = mt_obligation(CP_OBL_ISOLATION_BRIDGES, "S:U1 R:=GND R:=GND_ISO", -1, 0);
        expect(item, CP_OBL_FAIL, "a net tie at a distance");
    }
}

/* A text and a counterbore far away have no effect. */
static void test_far_copper(void)
{
    static const char *const others[] = {
        "(gr_text \"REV A\" (at 5 75) (layer \"B.Cu\") (uuid text) (effects (font (size 1 1)"
        " (thickness 0.15))))\n",
        "(footprint \"T:H\" (layer \"F.Cu\") (uuid H1) (at 5 75)\n"
        "(property \"Reference\" \"H1\" (at 0 0) (layer \"F.SilkS\"))\n"
        "(pad \"\" np_thru_hole circle (at 0 0) (size 3 3) (drill 3) (layers \"*.Cu\" \"*.Mask\")"
        " (front_post_machining countersink (size 5) (angle 82)) (uuid H1_1)))\n"};
    static const CpOblRuleId rules[] = {CP_OBL_ISOLATION_CLEARANCE, CP_OBL_ISOLATION_CREEPAGE,
                                        CP_OBL_ISOLATION_BRIDGES, CP_OBL_MECHANICS_TEST_ACCESS};
    mt_board();
    for (size_t i = 0U; i < 2U; ++i) {
        mt_again();
        isolated_part();
        pad("TP1", at(80, 20), 1.5, "F.Cu", "NODE");
        mt_add("%s", others[i]);
        CHECK(mt_open(), "copper far away");
        for (size_t k = 0U; k < sizeof rules / sizeof rules[0]; ++k) {
            const bool least = (bool)(cp_obl_rule(rules[k])->bound == CP_OBL_BOUND_MIN);
            expect(mt_obligation(rules[k], k == 3U ? "S:=NODE" : "S:U1 R:=GND R:=GND_ISO",
                                 least ? 5 * MM : -1, least ? -1 : 0), CP_OBL_PASS,
                   cp_obl_rule(rules[k])->name);
        }
    }
}

/* ---- A circuit before a part in series --------------------------------------------------------------------- */

/* J1, net A, F1, net B, D1 and U2. U3 is on net A before the fuse. */
static void test_early_circuit(void)
{
    static const double stubs[] = {0.0, 6.0, 10.0, 12.0};
    mt_board();
    for (size_t i = 0U; i < sizeof stubs / sizeof stubs[0]; ++i) {
        const double x = 11.0 + stubs[i];
        mt_again();
        mt_two_pads("J1", "In", at(10.2, 20), 0, "GND", "A");
        mt_track("F.Cu", at(11, 20), at(24, 20), 300 * UM, "A");
        mt_two_pads("F1", "1A", at(24.8, 20), 0, "A", "B");
        mt_track("F.Cu", at(25.6, 20), at(40, 20), 300 * UM, "B");
        mt_two_pads("D1", "TVS", at(30, 20.8), 90, "GND", "B");
        mt_two_pads("U2", "Chip", at(40.8, 20), 0, "B", "GND");
        mt_track("F.Cu", at(x, 20), at(x, 26), 300 * UM, "A");
        mt_two_pads("U3", "Chip", at(x + 0.8, 26), 0, "A", "GND");
        CHECK(mt_open(), "a circuit before the fuse");
        expect(mt_obligation(CP_OBL_PROTECTION_SIDE_BRANCH, "S:D1.2 V:J1.2", -1, 1 * MM), CP_OBL_FAIL,
               "the pin of the circuit before the fuse");
    }
}

/* ---- Lists that are too small ------------------------------------------------------------------------------- */

/* The crystal has 70 other parts on one net. A signal is 1 mm from the last one. */
static void test_many_chips(void)
{
    mt_board();
    mt_two_pads("Y1", "8M", at(10, 60), 0, "XI", "XO");
    mt_track("F.Cu", at(9.2, 60), at(9.2, 40), 200 * UM, "XI");
    mt_track("F.Cu", at(9.2, 40), at(90, 40), 200 * UM, "XI");
    for (int i = 0; i < 70; ++i) {
        char name[24];
        (void)snprintf(name, sizeof name, "U%d", i + 1);
        pad(name, at(10.0 + (double)i, 40), 0.5, "F.Cu", "XI");
    }
    pad("TP1", at(10.8, 55), 0.5, "F.Cu", "XO");
    mt_track("F.Cu", at(10.8, 60), at(10.8, 55), 200 * UM, "XO");
    zone("GND", "In1.Cu", FULL, true);
    pad("TP2", at(79.5, 41.5), 0.5, "F.Cu", "SIG");
    pad("TP3", at(79.5, 45), 0.5, "F.Cu", "SIG");
    mt_track("F.Cu", at(79.5, 41.5), at(79.5, 45), 200 * UM, "SIG");
    CHECK(mt_open(), "a crystal with many parts");
    expect(mt_obligation(CP_OBL_OSCILLATOR_SIGNAL_DISTANCE, "S:Y1 S:=XI S:=XO R:=GND", 100 * UM, -1),
           CP_OBL_NOT_CHECKED, "more parts than the list has");
}

/* The resistor has 7 pins for each of its two sides, so there are 49 pairs of lines. */
static void test_many_lines(void)
{
    char objects[256] = "S:R1.1 S:R1.2";
    mt_board();
    mt_two_pads("R1", "10m", at(50, 40), 0, "HIGH", "LOW");
    for (int i = 0; i < 14; ++i) {
        const double x = i % 2 == 0 ? 49.2 : 50.8;
        const double y = 30.0 - (double)(i / 2);
        char name[24];
        (void)snprintf(name, sizeof name, "U%d", i + 1);
        pad(name, at(x, y), 0.5, "F.Cu", i % 2 == 0 ? "HIGH" : "LOW");
        (void)snprintf(&objects[strlen(objects)], sizeof objects - strlen(objects), " V:%s.1", name);
    }
    mt_track("F.Cu", at(49.2, 40), at(49.2, 24), 200 * UM, "HIGH");
    mt_track("F.Cu", at(50.8, 40), at(50.8, 24), 200 * UM, "LOW");
    CHECK(mt_open(), "a resistor with many lines");
    const uint32_t item = mt_obligation(CP_OBL_SENSE_PARTS_BETWEEN, objects, -1, 0);
    expect(item, CP_OBL_NOT_CHECKED, "more pairs of lines than the list has");
    CHECK(mt_note_has(item, "pairs of lines more than the check can compare."), "the note");
}

/* Six nodes have a target only on the bottom. The note names four of them. */
static void test_many_nodes(void)
{
    mt_board();
    for (int i = 0; i < 6; ++i) {
        const double x = 10.0 + 5.0 * (double)i;
        char name[24];
        char net[24];
        (void)snprintf(net, sizeof net, "NODE%d", i + 1);
        (void)snprintf(name, sizeof name, "TP%d", 2 * i + 1);
        mt_add("(footprint \"T:B\" (layer \"B.Cu\") (uuid %s) (at %.3f 20)\n"
               "(property \"Reference\" \"%s\" (at 0 0) (layer \"B.SilkS\"))\n"
               "(pad \"1\" smd rect (at 0 0) (size 1 1) (layers \"B.Cu\" \"B.Mask\") (net \"%s\")"
               " (uuid %s_1)))\n", name, x, name, net, name);
        (void)snprintf(name, sizeof name, "TP%d", 2 * i + 2);
        mt_add("(footprint \"T:B\" (layer \"B.Cu\") (uuid %s) (at %.3f 25)\n"
               "(property \"Reference\" \"%s\" (at 0 0) (layer \"B.SilkS\"))\n"
               "(pad \"1\" smd rect (at 0 0) (size 1 1) (layers \"B.Cu\" \"B.Mask\") (net \"%s\")"
               " (uuid %s_1)))\n", name, x, name, net, name);
    }
    CHECK(mt_open(), "six nodes on the bottom");
    const uint32_t item = mt_obligation(CP_OBL_MECHANICS_TEST_ACCESS, "", -1, 0);
    expect(item, CP_OBL_PASS, "each node has a target");
    CHECK(mt_note_has(item, " and 2 other nodes."), "the note");
}

void test_measure_dropped(void)
{
    test_open_zone();
    test_open_plane();
    test_own_counterbore();
    test_plane_order();
    test_reliefs();
    test_way_in_via();
    test_fitted_way();
    test_bodies();
    test_ground_sides();
    test_far_tie();
    test_far_copper();
    test_early_circuit();
    test_many_chips();
    test_many_lines();
    test_many_nodes();
}
