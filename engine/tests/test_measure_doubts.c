#include <math.h>
#include <stdio.h>
#include "measure_all.h"
#include "measure_changes.h"

/* Boards on which something is not known that can change the answer, with an answer that a person calculated from the
 * definition. Each board is a small form of one that gave a wrong answer in a review. */

enum {
    OPEN = 0,  /* The zone has no fill. */
    FULL = 1,  /* The same zone with its fill. */
    FILLS = 2
};

static const CpBoardBox most = {{MM, MM}, {99 * MM, 79 * MM}};
static const char *const fills[FILLS] = {"without the fill", "with the fill"};

static CpBoardPoint at(double x, double y)
{
    const CpBoardPoint point = {(int32_t)lround(x * MM), (int32_t)lround(y * MM)};
    return point;
}

static CpBoardBox box(double left, double top, double right, double bottom)
{
    const CpBoardBox result = {at(left, top), at(right, bottom)};
    return result;
}

static void expect(uint32_t item, CpOblState state, const char *label)
{
    if (mt_judge(item)->state != state) {
        CHECK(false, label);
        ma_print(item, label);
    }
}

static void counterbore(CpBoardPoint place, const char *net)
{
    mt_add("(via (at %.6f %.6f) (size 0.6) (drill 0.3) (layers \"F.Cu\" \"B.Cu\")"
           " (front_post_machining counterbore (size 1) (depth 0.2)) (net \"%s\") (uuid bored))\n",
           (double)place.x / 1e6, (double)place.y / 1e6, net);
}

/* A zone with its fill, or without it. */
static void zone(const char *net, const char *layer, CpBoardBox area, int fill)
{
    mt_zone(net, layer, area, fill == (int)FULL ? &area : NULL, NULL, 0U);
}

/* ---- The planes ----------------------------------------------------------------------------------- */

/* D1.2 is on a pour of GND on F.Cu, and no via is near. In2.Cu has a plane of VCC, and GND has a zone beside it. If
 * this zone has no fill, it is not known that the pour is not the only ground plane. */
static void test_ground_beside_supply(void)
{
    static const CpOblState near[FILLS] = {CP_OBL_NOT_CHECKED, CP_OBL_FAIL};
    static const CpOblState splits[FILLS] = {CP_OBL_NOT_CHECKED, CP_OBL_PASS};
    mt_board();
    for (int fill = 0; fill < (int)FILLS; ++fill) {
        mt_again();
        mt_two_pads("D1", "TVS", at(30, 30), 0, "LINE", "GND");
        mt_plane("GND", "F.Cu", box(30.5, 5, 99, 79), NULL, 0U);
        mt_plane("VCC", "In2.Cu", box(1, 1, 70, 79), NULL, 0U);
        zone("GND", "In2.Cu", box(71, 1, 99, 79), fill);
        CHECK(mt_open(), "a ground zone beside a supply");
        expect(mt_obligation(CP_OBL_PROTECTION_GROUND_VIA_DISTANCE, "S:D1.2 R:=GND", -1, 5 * MM), near[fill], fills[fill]);
        expect(mt_obligation(CP_OBL_DECOUPLING_OWN_GROUND_VIA, "S:D1.2 R:=GND", -1, 5 * MM), near[fill], fills[fill]);
        mt_again();
        mt_plane("VCC", "In2.Cu", box(1, 1, 70, 79), NULL, 0U);
        zone("GND", "In2.Cu", box(71, 1, 99, 79), fill);
        CHECK(mt_open(), "the same without the pour");
        expect(mt_obligation(CP_OBL_RETURN_GROUND_SPLITS, "R:=GND", -1, 1 * MM), splits[fill], fills[fill]);
    }
}

/* The ground pad of D1 is on a small zone, and a track of 0.1 mm goes on to the via of the real plane on B.Cu. */
static void thin_ground(void)
{
    mt_two_pads("J1", "Conn", at(10, 30), 0, "GND", "LINE");
    mt_two_pads("D1", "TVS", at(30, 30), 0, "LINE", "GND");
    mt_track("F.Cu", at(10.8, 30), at(29.2, 30), 800 * UM, "LINE");
    mt_plane("GND", "F.Cu", box(30.2, 28, 33, 32), NULL, 0U);
    mt_track("F.Cu", at(32.8, 30), at(36, 30), 100 * UM, "GND");
    mt_via("G1", at(36, 30), "GND");
    mt_plane("GND", "B.Cu", most, NULL, 0U);
}

/* The width to the ground needs the plane layers. They are not known if only a cutout is on Edge.Cuts, or if a zone on
 * the layer of the small zone has no fill. */
static void test_width_to_ground(void)
{
    static const CpOblState states[] = {CP_OBL_FAIL, CP_OBL_NOT_CHECKED, CP_OBL_NOT_CHECKED};
    static const char *const names[] = {"all is known", "only a cutout", "a supply without a fill"};
    mt_board();
    for (int kind = 0; kind < 3; ++kind) {
        if (kind == 1) {
            mt_again_without_edge();
            mt_add("(gr_rect (start 90 70) (end 95 75) (stroke (width 0.1) (type solid)) (fill no)"
                   " (layer \"Edge.Cuts\") (uuid cut))\n");
        } else {
            mt_again();
        }
        thin_ground();
        if (kind == 2) {
            zone("VCC", "F.Cu", box(40, 1, 99, 79), OPEN);
        }
        CHECK(mt_open(), names[kind]);
        expect(mt_obligation(CP_OBL_PROTECTION_TRACE_WIDTH, "S:D1.1 V:J1.2", 500 * UM, -1), states[kind], names[kind]);
        expect(mt_obligation(CP_OBL_PROTECTION_GROUND_VIA_DISTANCE, "S:D1.2 R:=GND", -1, 20 * MM),
               kind == 0 ? CP_OBL_PASS : CP_OBL_NOT_CHECKED, names[kind]);
    }
}

/* The plane height of a limit for a pair needs the plane layers too. The traces are 0.2 mm above In1.Cu and 1.3 mm above
 * In2.Cu. */
static void test_height_of_pair(void)
{
    const CpOblLimit limit = {.scale = CP_OBL_PLANE_HEIGHTS, .has_min = true, .min = 2 * MM};
    static const CpOblState states[FILLS] = {CP_OBL_NOT_CHECKED, CP_OBL_PASS};
    CpOblObject objects[CP_OBL_OBJECTS_EACH];
    mt_board();
    for (int fill = 0; fill < (int)FILLS; ++fill) {
        mt_again();
        mt_track("F.Cu", at(20, 30), at(60, 30), 200 * UM, "P");
        mt_track("F.Cu", at(20, 30.4), at(60, 30.4), 200 * UM, "N");
        mt_track("F.Cu", at(20, 31.5), at(60, 31.5), 200 * UM, "CLK");
        mt_two_pads("R1", "0", at(20, 31), 90, "CLK", "P");
        mt_plane("GND", "In2.Cu", most, NULL, 0U);
        zone("GND", "In1.Cu", most, fill);
        CHECK(mt_open(), "a pair above two planes");
        const size_t count = mt_read_objects("S:=P S:=N R:=GND", objects);
        const uint32_t item = mt_obligation_of(CP_OBL_PAIR_SPACING, objects, count, &limit);
        CHECK(item != 0U, "a limit in plane heights");
        expect(item, states[fill], fills[fill]);
    }
}

/* ---- Something that is not there ------------------------------------------------------------------- */

/* In2.Cu has two areas of GND. The only ground via of the layer change is in the first one. */
static void test_ground_in_two_halves(void)
{
    mt_board();
    for (int fill = 0; fill < (int)FILLS; ++fill) {
        const CpBoardBox hole = box(29.5, 29.5, 30.5, 30.5);
        const CpBoardBox left = box(1, 1, 49, 79);
        const CpBoardBox right = box(51, 1, 99, 79);
        mt_again();
        mt_two_pads("R1", "10k", at(10, 30), 0, "GND", "SIG");
        mt_two_pads("R2", "10k", at(40, 30), 0, "SIG", "GND");
        mt_track("F.Cu", at(10.8, 30), at(30, 30), 200 * UM, "SIG");
        mt_via("V1", at(30, 30), "SIG");
        mt_track("B.Cu", at(30, 30), at(38, 30), 200 * UM, "SIG");
        mt_via("V2", at(38, 30), "SIG");
        mt_track("F.Cu", at(38, 30), at(39.2, 30), 200 * UM, "SIG");
        mt_via("G1", at(30, 33.6), "GND");
        mt_via("G2", at(38, 33.6), "GND");
        const CpBoardBox holes[2] = {hole, box(37.5, 29.5, 38.5, 30.5)};
        mt_plane("GND", "In1.Cu", most, holes, 2U);
        mt_plane("GND", "In2.Cu", right, NULL, 0U);
        mt_zone("GND", "In2.Cu", left, fill == (int)FULL ? &left : NULL, holes, 2U);
        CHECK(mt_open(), "a ground plane in two halves");
        const CpOblState state = fill == (int)FULL ? CP_OBL_PASS : CP_OBL_NOT_CHECKED;
        expect(mt_obligation(CP_OBL_RETURN_GROUND_VIA_DISTANCE, "S:=SIG R:=GND", -1, 5 * MM), state, fills[fill]);
        expect(mt_obligation(CP_OBL_RETURN_MISSING_GROUND_VIA, "S:=SIG R:=GND", -1, 0), state, fills[fill]);
    }
}

/* The via of C1 is in a strip of GND on In1.Cu. All zones without a fill are far away from it. A small one can join the
 * strip and the large area, and then G1 is nearer than G2. A large one between two small ones can be the ground plane
 * instead of the only filled zone. The note gives this reason. */
static void test_far_zones(void)
{
    static const CpOblRuleId rules[] = {CP_OBL_DECOUPLING_OWN_GROUND_VIA, CP_OBL_PROTECTION_GROUND_VIA_DISTANCE};
    static const CpOblState joined[FILLS] = {CP_OBL_NOT_CHECKED, CP_OBL_PASS};
    static const CpOblState larger[FILLS] = {CP_OBL_NOT_CHECKED, CP_OBL_FAIL};
    mt_board();
    for (int i = 0; i < 2 * (int)FILLS; ++i) {
        const int fill = i % (int)FILLS;
        const bool join = (bool)(i < (int)FILLS);
        mt_again();
        mt_two_pads("C1", "100n", at(20, 30), 0, "VCC", "GND");
        mt_track("F.Cu", at(20.8, 30), at(22, 30), 300 * UM, "GND");
        mt_via("G1", at(22, 30), "GND");
        if (join) {
            mt_plane("GND", "In1.Cu", box(18, 28, 90, 34), NULL, 0U);
            mt_plane("GND", "In1.Cu", box(1, 40, 99, 79), NULL, 0U);
            zone("GND", "In1.Cu", box(80, 33, 86, 41), fill);
            mt_track("F.Cu", at(22, 30), at(22, 45), 300 * UM, "GND");
            mt_via("G2", at(22, 45), "GND");
        } else {
            mt_plane("VCC", "In1.Cu", box(1, 36, 99, 79), NULL, 0U);
            mt_plane("GND", "In1.Cu", box(18, 28, 24, 34), NULL, 0U);
            zone("GND", "In1.Cu", box(40, 1, 42, 3), fill);
            zone("GND", "In1.Cu", box(50, 1, 99, 34), fill);
            zone("GND", "In1.Cu", box(40, 5, 42, 7), fill);
        }
        CHECK(mt_open(), "zones far from the via");
        for (size_t rule = 0U; rule < 2U; ++rule) {
            const uint32_t item = mt_obligation(rules[rule], "S:C1.2 R:=GND", -1, 5 * MM);
            expect(item, join ? joined[fill] : larger[fill], fills[fill]);
            CHECK(fill == (int)FULL || mt_note_has(item, "so its largest area is not known."), "the reason");
        }
    }
}

typedef struct {
    const char *label;
    CpOblState state;
} Unknown;

/* The via of C1 is in a small area of GND on In1.Cu, so C1 has no via to the ground plane. More copper of GND can connect
 * the two areas, and then the via counts. A counterbore can cut the
 * large area, so it is not known which area is the largest one. A text has no net, so it changes nothing. */
static void test_missing_via(void)
{
    static const Unknown kinds[] = {
        {"all is known", CP_OBL_FAIL}, {"a zone without a fill", CP_OBL_NOT_CHECKED},
        {"a hatched drawing", CP_OBL_NOT_CHECKED}, {"a text", CP_OBL_FAIL}, {"a counterbore", CP_OBL_NOT_CHECKED},
        {"old fills", CP_OBL_NOT_CHECKED}};
    static const CpOblRuleId rules[] = {CP_OBL_DECOUPLING_OWN_GROUND_VIA, CP_OBL_PROTECTION_GROUND_VIA_DISTANCE};
    const CpBoardBox link = box(15, 35, 30, 38);
    mt_board();
    for (int kind = 0; kind < 6; ++kind) {
        mt_again();
        mt_two_pads("C1", "100n", at(20, 30), 0, "VCC", "GND");
        mt_track("F.Cu", at(20.8, 30), at(22, 30), 300 * UM, "GND");
        mt_via("G1", at(22, 30), "GND");
        mt_plane("GND", "In1.Cu", box(18, 28, 24, 36), NULL, 0U);
        mt_plane("GND", "In1.Cu", box(1, 37, 99, 79), NULL, 0U);
        if (kind == 1) {
            zone("GND", "In1.Cu", link, OPEN);
        } else if (kind == 2) {
            mt_add("(gr_rect (start 15 35) (end 30 38) (stroke (width 0.1) (type solid)) (fill hatch)"
                   " (layer \"In1.Cu\") (net \"GND\") (uuid drawn))\n");
        } else if (kind == 3) {
            mt_add("(gr_text \"TEXT\" (at 22 36.5) (layer \"In1.Cu\") (uuid words)\n"
                   " (effects (font (size 1 1) (thickness 0.15))))\n");
        } else if (kind == 4) {
            counterbore(at(80, 70), "GND");
        }
        mt_fills_old((bool)(kind == 5));
        CHECK(mt_open(), kinds[kind].label);
        for (size_t i = 0U; i < 2U; ++i) {
            const uint32_t item = mt_obligation(rules[i], "S:C1.2 R:=GND", -1, 5 * MM);
            expect(item, kinds[kind].state, kinds[kind].label);
            CHECK(kind != 1 || mt_note_has(item, "If KiCad filled a zone and it has no copper, there is no space for it."),
                  "what to do for a zone that is empty after a fill");
        }
    }
    mt_fills_old(false);
}

/* The nearest signal is a filled zone, and its box is as near as its copper. After an edit, a new fill can move the edge of
 * this zone, so an old fill gives no value. */
static void test_old_zone_near_crystal(void)
{
    mt_board();
    for (int old = 0; old < 2; ++old) {
        mt_again();
        mt_two_pads("Y1", "16MHz", at(50, 40), 0, "XI", "XO");
        mt_two_pads("C9", "100n", at(10, 10), 0, "VCC", "GND");
        mt_plane("SIG", "F.Cu", box(60, 20, 90, 60), NULL, 0U);
        mt_fills_old((bool)(old == 1));
        CHECK(mt_open(), "a zone beside a crystal");
        const CpOblState state = old == 1 ? CP_OBL_NOT_CHECKED : CP_OBL_PASS;
        expect(mt_obligation(CP_OBL_OSCILLATOR_SIGNAL_DISTANCE, "S:Y1 R:=GND", 5 * MM, -1), state, "the fill of the zone");
        expect(mt_obligation(CP_OBL_OSCILLATOR_SIGNAL_DISTANCE, "S:Y1 R:=GND", 20 * MM, -1),
               old == 1 ? CP_OBL_NOT_CHECKED : CP_OBL_FAIL, "the fill of the zone");
    }
    mt_fills_old(false);
}

/* ---- A part in series that is not fitted --------------------------------------------------------------- */

/* The current goes from J1.2 through F1 and F2 to U1.1. VIN and VOUT have a capacitor, so they also have copper
 * between two pads without the fuses. R9 can be in parallel to F1. */
static void fuse_board(bool parallel)
{
    mt_two_pads("J1", "Conn", at(10, 30), 0, "GND", "VIN");
    mt_track("F.Cu", at(10.8, 30), at(24.2, 30), 700 * UM, "VIN");
    mt_two_pads("C1", "10u", at(14, 27.2), 90, "VIN", "GND");
    mt_track("F.Cu", at(14, 28), at(14, 30), 700 * UM, "VIN");
    mt_two_pads("F1", "Fuse", at(25, 30), 0, "VIN", "MID");
    mt_track("F.Cu", at(25.8, 30), at(39.2, 30), 700 * UM, "MID");
    mt_two_pads("F2", "Fuse", at(40, 30), 0, "MID", "VOUT");
    mt_track("F.Cu", at(40.8, 30), at(59.2, 30), 700 * UM, "VOUT");
    mt_two_pads("C2", "10u", at(50, 27.2), 90, "VOUT", "GND");
    mt_track("F.Cu", at(50, 28), at(50, 30), 700 * UM, "VOUT");
    mt_two_pads("U1", "Load", at(60, 30), 0, "VOUT", "GND");
    if (parallel) {
        mt_two_pads("R9", "0", at(25, 33), 0, "VIN", "MID");
        mt_track("F.Cu", at(24.2, 30), at(24.2, 33), 700 * UM, "VIN");
        mt_track("F.Cu", at(25.8, 33), at(25.8, 30), 700 * UM, "MID");
    }
}

static void test_fuse(void)
{
    static const struct {
        const char *label;
        const char *part;
        bool parallel;
        CpOblState state;
    } kinds[] = {{"the fuses are there", NULL, false, CP_OBL_PASS},
                 {"the first fuse is not fitted", "F1", false, CP_OBL_NOT_CHECKED},
                 {"the second fuse is not fitted", "F2", false, CP_OBL_NOT_CHECKED},
                 {"a resistor is in parallel to the fuse", "F1", true, CP_OBL_PASS},
                 {"the capacitor is not fitted", "C1", false, CP_OBL_PASS}};
    static const char *const objects = "S:=VIN S:=VOUT V:J1.2 V:U1.1";
    mt_board();
    for (size_t i = 0U; i < sizeof kinds / sizeof kinds[0]; ++i) {
        mt_again();
        fuse_board(kinds[i].parallel);
        CHECK((kinds[i].part == NULL || mc_not_fitted(kinds[i].part)) && mt_open(), kinds[i].label);
        const uint32_t width = mt_obligation(CP_OBL_CURRENT_COPPER_WIDTH, objects, 500 * UM, -1);
        expect(width, kinds[i].state, kinds[i].label);
        CHECK(kinds[i].state == CP_OBL_PASS || mt_note_has(width, "so no path connects J1.2 and U1.1."), "the note");
        const uint32_t density = mt_obligation(CP_OBL_CURRENT_DENSITY, objects, -1, (int64_t)1000 * MM);
        mt_input(density, CP_OBL_INPUT_CURRENT, MM);
        expect(density, kinds[i].state, kinds[i].label);
    }
}

/* ---- The error of a distance ----------------------------------------------------------------------------- */

/* Two parallel traces have an exact distance, so a value at the limit passes. The distance to an arc is only known to
 * 1 um, so the same value has no result. */
static void test_value_at_limit(void)
{
    mt_board();
    for (int arc = 0; arc < 2; ++arc) {
        mt_again();
        mt_two_pads("R1", "10k", at(10, 30), 0, "GND", "CLK");
        mt_two_pads("R2", "10k", at(80, 30), 0, "CLK", "GND");
        mt_track("F.Cu", at(10.8, 30), at(79.2, 30), 200 * UM, "CLK");
        if (arc == 0) {
            mt_track("F.Cu", at(20, 30.4), at(70, 30.4), 200 * UM, "SIG");
        } else {
            mt_add("(arc (start 40 35.4) (mid 45 30.4) (end 50 35.4) (width 0.2) (layer \"F.Cu\")"
                   " (net \"SIG\") (uuid arc))\n");
        }
        CHECK(mt_open(), "two traces with a distance of 0.2 mm");
        const uint32_t item = mt_obligation(CP_OBL_CRITICAL_SPACING, "S:=CLK", 200 * UM, -1);
        const CpOblMeasurement *value = &mt_answer(item)->value;
        CHECK(arc == 0 ? value->error == 0 && value->low == 200 * UM : value->error >= UM, "the error of the distance");
        expect(item, arc == 0 ? CP_OBL_PASS : CP_OBL_NOT_CHECKED, arc == 0 ? "an exact distance" : "the distance to an arc");
    }
}

/* A curved trace near a round cutout: each of the two curves has an error of 1 um. */
static void test_two_curves(void)
{
    mt_board();
    mt_two_pads("R1", "10k", at(20, 20), 0, "GND", "NRST");
    mt_add("(arc (start 20.8 20) (mid 30 29.2) (end 39.2 20) (width 0.2) (layer \"F.Cu\") (net \"NRST\") (uuid arc))\n");
    mt_add("(gr_circle (center 30 34) (end 32 34) (stroke (width 0.1) (type solid)) (fill no)\n"
           " (layer \"Edge.Cuts\") (uuid cut))\n");
    CHECK(mt_open(), "a curved trace near a round cutout");
    const uint32_t item = mt_obligation(CP_OBL_CRITICAL_CLOCK_EDGE_DISTANCE, "S:=NRST", 1 * MM, -1);
    CHECK(mt_judge(item)->measured.error == 2 * UM, "the error of both curves");
    mt_expect(item, CP_OBL_PASS, 2700 * UM, 2 * UM);
}

/* Two tracks of CLK, and near each one something of another net. order is the order of the two tracks and of the two
 * neighbours in the file. */
static const CpOblMeasurement *measure_pair_of_tracks(const char *const parts[4], int order)
{
    static const int orders[2][4] = {{0, 1, 2, 3}, {1, 0, 3, 2}};
    mt_again();
    mt_two_pads("R1", "10k", at(10, 30), 0, "GND", "CLK");
    mt_two_pads("R2", "10k", at(80, 30), 0, "CLK", "GND");
    for (int i = 0; i < 4; ++i) {
        mt_add("%s", parts[orders[order][i]]);
    }
    CHECK(mt_open(), "two tracks in this order");
    return &mt_answer(mt_obligation(CP_OBL_CRITICAL_SPACING, "S:=CLK R:=GND", 150 * UM, -1))->value;
}

#define TRACK_OF(from, to, net, name) \
    "(segment (start " from ") (end " to ") (width 0.2) (layer \"F.Cu\") (net \"" net "\") (uuid " name "))\n"

/* A straight track is 0.2 mm from the trace, and an arc 0.5 um more. The arc has an error of 1 um, so it can be the nearest
 * one. This does not depend on the order in the file. */
static void test_order_of_curve(void)
{
    static const char arc[] = "(arc (start 55 35.4005) (mid 60 30.4005) (end 65 35.4005) (width 0.2)"
                              " (layer \"F.Cu\") (net \"SIG\") (uuid arc))\n";
    static const char *const parts[4] = {
        TRACK_OF("10.8 30", "40 30", "CLK", "one"), TRACK_OF("40 30", "79.2 30", "CLK", "two"),
        TRACK_OF("15 30.4", "35 30.4", "SIG", "straight"), arc};
    mt_board();
    for (int order = 0; order < 2; ++order) {
        const CpOblMeasurement *value = measure_pair_of_tracks(parts, order);
        CHECK(value->low == 200 * UM && value->error >= 400 && value->error <= 1000,
              order == 0 ? "the straight track is first" : "the arc is first");
    }
}

/* One track of the trace is on a via of another net, so the distance is 0. The other one is in a zone without a fill. The
 * check names the zone in each order. */
static void test_order_of_open_zone(void)
{
    static const char open[] = "(zone (net \"OTHER\") (layer \"F.Cu\") (uuid open) (hatch edge 0.5)"
                               " (connect_pads yes (clearance 0.2)) (min_thickness 0.2)\n"
                               " (polygon (pts (xy 50 25) (xy 60 25) (xy 60 35) (xy 50 35))))\n";
    static const char *const parts[4] = {
        TRACK_OF("10.8 30", "40 30", "CLK", "one"), TRACK_OF("40 30", "79.2 30", "CLK", "two"),
        "(via (at 25 30) (size 0.6) (drill 0.3) (layers \"F.Cu\" \"B.Cu\") (net \"SIG\") (uuid via))\n", open};
    mt_board();
    for (int order = 0; order < 2; ++order) {
        const CpOblMeasurement *value = measure_pair_of_tracks(parts, order);
        CHECK(value->has_value && value->high == 0 && value->incomplete,
              order == 0 ? "the via is at the first track" : "the zone is at the first track");
    }
}

/* ---- The area in which unknown copper has an effect --------------------------------------------------------- */

/* The edge of the plane is 9 mm from the crystal. The counterbore is 6 mm from it and can make an opening of the plane that
 * is nearer. */
static void test_counterbore_at_plane(void)
{
    mt_board();
    for (int bored = 0; bored < 2; ++bored) {
        mt_again();
        mt_two_pads("Y1", "16MHz", at(50, 40), 0, "XI", "XO");
        mt_plane("GND", "In1.Cu", box(1, 1, 60.2, 79), NULL, 0U);
        if (bored == 1) {
            counterbore(at(50, 47), "GND");
        }
        CHECK(mt_open(), "a counterbore beside a crystal");
        expect(mt_obligation(CP_OBL_OSCILLATOR_PLANE_EDGE_DISTANCE, "S:Y1 R:=GND", 5 * MM, -1),
               bored == 1 ? CP_OBL_NOT_CHECKED : CP_OBL_PASS, "the edge of the plane");
    }
}

/* The obligation names the feedback net and the switch net only by a pin at x = 10. At x = 50, SW goes beneath FB, and the
 * plane is between them. A counterbore there can open the plane. */
static void test_counterbore_at_feedback(void)
{
    mt_board();
    for (int bored = 0; bored < 2; ++bored) {
        mt_again();
        mt_two_pads("R1", "1k", at(10, 40), 0, "A", "FB");
        mt_two_pads("R2", "1k", at(80, 40), 0, "FB", "GND");
        mt_two_pads("L1", "1u", at(10, 49), 0, "OUT", "SW");
        mt_two_pads("D2", "1u", at(80, 58), 0, "SW", "GND");
        mt_track("F.Cu", at(10.8, 40), at(79.2, 40), 200 * UM, "FB");
        mt_track("F.Cu", at(10.8, 49), at(12, 52), 200 * UM, "SW");
        mt_via("V1", at(12, 52), "SW");
        mt_track("B.Cu", at(12, 52), at(50, 52), 200 * UM, "SW");
        mt_track("B.Cu", at(50, 52), at(50, 36), 200 * UM, "SW");
        mt_track("B.Cu", at(50, 52), at(79.2, 58), 200 * UM, "SW");
        mt_via("V2", at(79.2, 58), "SW");
        mt_plane("GND", "In1.Cu", most, NULL, 0U);
        if (bored == 1) {
            counterbore(at(52, 40), "GND");
        }
        CHECK(mt_open(), "a switch net beneath a feedback net");
        expect(mt_obligation(CP_OBL_SWITCHING_FEEDBACK_DISTANCE, "S:R1.2 A:L1.2 R:=GND", 5 * MM, -1),
               bored == 1 ? CP_OBL_NOT_CHECKED : CP_OBL_PASS, "the distance from the switch net");
    }
}

/* The loop from C1 to U1 goes 5 mm away from the two parts, and a counterbore is there. */
static void test_counterbore_in_loop(void)
{
    mt_board();
    for (int bored = 0; bored < 2; ++bored) {
        mt_again();
        mt_two_pads("C1", "10u", at(40, 40), 90, "VIN", "GND");
        mt_two_pads("U1", "Buck", at(43, 40), 90, "VIN", "GND");
        mt_track("F.Cu", at(40, 39.2), at(43, 39.2), 500 * UM, "GND");
        mt_track("F.Cu", at(40, 40.8), at(40, 45.8), 500 * UM, "VIN");
        mt_track("F.Cu", at(40, 45.8), at(43, 45.8), 500 * UM, "VIN");
        mt_track("F.Cu", at(43, 45.8), at(43, 40.8), 500 * UM, "VIN");
        if (bored == 1) {
            counterbore(at(41.5, 45.8), "VIN");
        }
        CHECK(mt_open(), "a loop with a detour");
        expect(mt_obligation(CP_OBL_SWITCHING_LOOP_LENGTH, "S:C1.1 S:U1.1 S:U1.2 S:C1.2", -1, 20 * MM),
               bored == 1 ? CP_OBL_NOT_CHECKED : CP_OBL_PASS, "the length of the loop");
    }
}

/* The nearest signal has its via 4.2 mm away, with a counterbore. Without the copper of this via, the distance is larger,
 * so a distance that is too small is not proven. */
static void test_counterbore_of_signal(void)
{
    mt_board();
    for (int bored = 0; bored < 2; ++bored) {
        const CpOblState state = bored == 1 ? CP_OBL_NOT_CHECKED : CP_OBL_FAIL;
        mt_again();
        mt_two_pads("Y1", "16MHz", at(50, 40), 0, "XI", "XO");
        mt_track("F.Cu", at(20, 60), at(60, 60), 200 * UM, "CLK");
        mt_track("F.Cu", at(20, 61), at(60, 61), 200 * UM, "CLK_N");
        mt_two_pads("R1", "10k", at(60, 60.5), 90, "CLK_N", "CLK");
        mt_track("F.Cu", at(55, 45), at(70, 45), 200 * UM, "RST");
        mt_plane("GND", "In1.Cu", most, NULL, 0U);
        if (bored == 1) {
            counterbore(at(50, 45), "SIG");
            mt_add("(via (at 30 55) (size 0.6) (drill 0.3) (layers \"F.Cu\" \"B.Cu\")"
                   " (front_post_machining counterbore (size 1) (depth 0.2)) (net \"SIG\") (uuid bored2))\n");
        } else {
            mt_via("V1", at(50, 45), "SIG");
            mt_via("V2", at(30, 55), "SIG");
        }
        CHECK(mt_open(), "a via with a counterbore");
        expect(mt_obligation(CP_OBL_OSCILLATOR_SIGNAL_DISTANCE, "S:Y1 R:=GND", 5 * MM, -1), state,
               "the distance from a crystal");
        expect(mt_obligation(CP_OBL_CRITICAL_SPACING, "S:=RST R:=GND", 5 * MM, -1), state, "the distance from a reset");
        expect(mt_obligation(CP_OBL_PAIR_SPACING, "S:=CLK S:=CLK_N R:=GND", 5 * MM, -1), state, "the distance from a pair");
    }
}

/* ---- Copper without an effect --------------------------------------------------------------------------------- */

/* A supply zone without a fill is beneath the line, and a ground zone without a fill is far away. The rules for the line and
 * for the pads do not measure them. */
static void test_zones_of_other_nets(void)
{
    static const char *const nets[] = {"VDD", "GND"};
    mt_board();
    for (int i = 0; i < 2 * (int)FILLS; ++i) {
        const int fill = i % (int)FILLS;
        const char *net = nets[i / (int)FILLS];
        mt_again();
        mt_two_pads("J1", "In", at(10, 20), 0, "GND", "LINE");
        mt_track("F.Cu", at(10.8, 20), at(39.2, 20), 300 * UM, "LINE");
        mt_two_pads("D1", "TVS", at(20, 19.2), 90, "LINE", "GND");
        mt_track("F.Cu", at(20, 18.4), at(20, 16), 300 * UM, "GND");
        mt_via("G1", at(20, 16), "GND");
        mt_two_pads("U1", "MCU", at(40, 20), 0, "LINE", "GND");
        mt_two_pads("U2", "MCU", at(40, 50), 0, "GND", "XI");
        mt_two_pads("Y1", "16MHz", at(44, 50), 0, "XI", "XO");
        mt_two_pads("C4", "10p", at(44, 52), 0, "XI", "GND");
        mt_plane("GND", "In1.Cu", most, NULL, 0U);
        zone(net, "B.Cu", net == nets[0] ? box(12, 16, 18, 26) : box(90, 70, 95, 75), fill);
        if (net == nets[1]) {
            zone("GND", "B.Cu", box(39, 48, 45, 52), fill); /* Between the crystal and the chip. */
        }
        CHECK(mt_open(), "zones that the rules do not measure");
        expect(mt_obligation(CP_OBL_PROTECTION_PATH_ORDER, "S:D1.1 V:J1.2 R:=GND", -1, 0), CP_OBL_PASS, fills[fill]);
        /* The width to the ground uses all copper of the ground net. */
        expect(mt_obligation(CP_OBL_PROTECTION_TRACE_WIDTH, "S:D1.1 V:J1.2 R:=GND", 300 * UM, -1),
               net == nets[1] && fill == (int)OPEN ? CP_OBL_NOT_CHECKED : CP_OBL_PASS, fills[fill]);
        expect(mt_obligation(CP_OBL_PROTECTION_GROUND_VIA_DISTANCE, "S:D1.2 R:=GND", -1, 5 * MM), CP_OBL_PASS, fills[fill]);
        expect(mt_obligation(CP_OBL_OSCILLATOR_CHIP_DISTANCE, "S:Y1.1 S:C4 V:U2 R:=GND", -1, 5 * MM), CP_OBL_PASS,
               fills[fill]);
    }
}

/* XO of the crystal goes only to the place of C9, which is not fitted, and its trace comes near the edge of the board. The
 * obligation must name this net. */
static void test_net_without_name(void)
{
    mt_board();
    for (int track = 0; track < 2; ++track) {
        mt_again();
        mt_two_pads("Y1", "16MHz", at(50, 40), 0, "XI", "XO");
        mt_two_pads("C9", "10p", at(50, 2), 0, "XO", "GND");
        mt_two_pads("U1", "MCU", at(40, 40), 0, "GND", "XI");
        mt_track("F.Cu", at(40.8, 40), at(49.2, 40), 200 * UM, "XI");
        if (track == 1) {
            mt_track("F.Cu", at(50.8, 40), at(49.2, 2), 200 * UM, "XO");
        }
        CHECK(mc_not_fitted("C9") && mt_open(), "a crystal with a net without a chip");
        const uint32_t item = mt_obligation(CP_OBL_OSCILLATOR_BOARD_EDGE_DISTANCE, "S:Y1 S:=XI", 5 * MM, -1);
        expect(item, track == 1 ? CP_OBL_NOT_CHECKED : CP_OBL_PASS, "the net XO");
        CHECK(track == 0 || mt_note_has(item, "The obligation does not name the net XO of Y1.2."), "the note");
    }
}

/* The largest coordinate of a board file. The area of the part must not leave the range of the numbers. */
static void test_largest_coordinate(void)
{
    mt_board();
    mt_add("(footprint \"T:P\" (layer \"F.Cu\") (uuid J1) (at 2147.4 40)\n"
           "(property \"Reference\" \"J1\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"1\" smd rect (at 0.08 0) (size 1 1) (layers \"F.Cu\") (net \"GND\") (uuid J1_1))\n"
           "(pad \"2\" smd circle (at 0 -2) (size 2 2) (layers \"F.Cu\") (net \"SIG\") (uuid J1_2)))\n");
    mt_two_pads("Y1", "16MHz", at(50, 40), 0, "XI", "XO");
    CHECK(mt_open(), "a part at the largest coordinate");
    (void)mt_judge(mt_obligation(CP_OBL_OSCILLATOR_CONNECTOR_DISTANCE, "S:Y1 A:J1", 5 * MM, -1));
    (void)mt_judge(mt_obligation(CP_OBL_HEAT_SENSITIVE_DISTANCE, "S:J1 A:Y1", 5 * MM, -1));
    (void)mt_judge(mt_obligation(CP_OBL_GENERAL_DISTANCE, "S:J1 A:Y1", 5 * MM, -1));
}

/* ---- Other rules of one meaning --------------------------------------------------------------------------- */

/* R9 is a place without a part, and no trace goes to its pad. The trace is complete without it, for each rule. */
static void test_routed(void)
{
    static const CpOblState states[2] = {CP_OBL_NOT_CHECKED, CP_OBL_PASS};
    mt_board();
    for (int unfitted = 0; unfitted < 2; ++unfitted) {
        const char *label = unfitted == 1 ? "R9 is not fitted" : "R9 is there";
        mt_again();
        mt_two_pads("R1", "10k", at(10, 30), 0, "GND", "SIG");
        mt_two_pads("R2", "10k", at(60, 30), 0, "SIG", "GND");
        mt_two_pads("R9", "10k", at(60, 50), 0, "SIG", "GND");
        mt_track("F.Cu", at(10.8, 30), at(59.2, 30), 200 * UM, "SIG");
        mt_plane("GND", "In1.Cu", most, NULL, 0U);
        CHECK((unfitted == 0 || mc_not_fitted("R9")) && mt_open(), label);
        expect(mt_obligation(CP_OBL_GENERAL_TRACE_LENGTH, "S:=SIG", -1, 60 * MM), states[unfitted], label);
        expect(mt_obligation(CP_OBL_IMPEDANCE_TRACE_WIDTH, "S:=SIG", 100 * UM, 300 * UM), states[unfitted], label);
        expect(mt_obligation(CP_OBL_IMPEDANCE_SINGLE, "S:=SIG R:=GND", 10 * MM, 200 * MM), states[unfitted], label);
    }
}

/* A counterbore is near the area of the complete part, but not near the one of its ground pad. A part and its pin give
 * the same answer. */
static void test_pin_and_part(void)
{
    mt_board();
    for (int y = 34; y <= 46; ++y) {
        mt_again();
        mt_two_pads("D1", "TVS", at(30, 30), 90, "LINE", "GND");
        mt_track("F.Cu", at(30, 29.2), at(30, 27), 300 * UM, "GND");
        mt_via("G1", at(30, 27), "GND");
        mt_plane("GND", "In1.Cu", most, NULL, 0U);
        counterbore(at(30, y), "GND");
        CHECK(mt_open(), "a counterbore below a part");
        const uint32_t part = mt_obligation(CP_OBL_PROTECTION_GROUND_VIA_DISTANCE, "S:D1 R:=GND", -1, 5 * MM);
        const uint32_t pin = mt_obligation(CP_OBL_PROTECTION_GROUND_VIA_DISTANCE, "S:D1.2 R:=GND", -1, 5 * MM);
        const CpOblState state = mt_judge(part)->state;
        CHECK(mt_judge(pin)->state == state, "a pin and its part");
    }
}

void test_measure_doubts(void)
{
    test_ground_beside_supply();
    test_width_to_ground();
    test_height_of_pair();
    test_ground_in_two_halves();
    test_far_zones();
    test_missing_via();
    test_old_zone_near_crystal();
    test_fuse();
    test_value_at_limit();
    test_two_curves();
    test_order_of_curve();
    test_order_of_open_zone();
    test_counterbore_at_plane();
    test_counterbore_at_feedback();
    test_counterbore_in_loop();
    test_counterbore_of_signal();
    test_zones_of_other_nets();
    test_net_without_name();
    test_largest_coordinate();
    test_routed();
    test_pin_and_part();
}
