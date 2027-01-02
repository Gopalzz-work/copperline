#include "test_measure_isolation.h"
#include "../src/measure_isolation.h"
#include <math.h>
#include <string.h>

/* Clearance and copper between two sides. */

const char *const ti_objects = "S:U1 R:=GND R:=GND_ISO";
const char *const ti_nets[8] = {"VDD", "IN", "NC1", "GND", "GND_ISO", "NC2", "OUT", "VDD_ISO"};

CpBoardPoint ti_at(double x, double y)
{
    const CpBoardPoint result = {(int32_t)lround(x * (double)MM), (int32_t)lround(y * (double)MM)};
    return result;
}

void ti_coupler(const char *const nets[8])
{
    mt_add("(footprint \"T:SO8W\" (layer \"F.Cu\") (uuid U1) (at 50 40)\n"
           "(property \"Reference\" \"U1\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(fp_rect (start -5 -3) (end 5 3) (stroke (width 0.05) (type solid)) (fill no)"
           " (layer \"F.CrtYd\") (uuid U1_yard))\n");
    for (int i = 0; i < 8; ++i) {
        const double x = i < 4 ? -4.0 : 4.0;
        const double y = i < 4 ? -1.905 + 1.27 * i : 1.905 - 1.27 * (i - 4);
        mt_add("(pad \"%d\" smd rect (at %.3f %.3f) (size 1 0.6) (layers \"F.Cu\" \"F.Mask\")",
               i + 1, x, y);
        if (nets[i] != NULL) {
            mt_add(" (net \"%s\")", nets[i]);
        }
        mt_add(" (uuid U1_%d))\n", i + 1);
    }
    mt_add(")\n");
}

void ti_resistor(const char *name, double x1, double x2, double y, const char *net_one,
                 const char *net_two)
{
    const double x = 0.5 * (x1 + x2);
    mt_add("(footprint \"T:R\" (layer \"F.Cu\") (uuid %s) (at %.6f %.6f)\n"
           "(property \"Reference\" \"%s\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(fp_rect (start %.6f -0.6) (end %.6f 0.6) (stroke (width 0.05) (type solid)) (fill no)"
           " (layer \"F.CrtYd\") (uuid %s_yard))\n", name, x, y, name, x1 - x - 0.6, x2 - x + 0.6,
           name);
    mt_add("(pad \"1\" smd rect (at %.6f 0) (size 1 1) (layers \"F.Cu\" \"F.Mask\") (net \"%s\")"
           " (uuid %s_1))\n", x1 - x, net_one, name);
    mt_add("(pad \"2\" smd rect (at %.6f 0) (size 1 1) (layers \"F.Cu\" \"F.Mask\") (net \"%s\")"
           " (uuid %s_2)))\n", x2 - x, net_two, name);
}

void ti_parts(void)
{
    ti_coupler(ti_nets);
    ti_resistor("R1", 19.0, 21.0, 40.0, "GND", "VDD");
    ti_resistor("R2", 79.0, 81.0, 40.0, "GND_ISO", "VDD_ISO");
}

static uint32_t clearance_rule(void)
{
    return mt_obligation(CP_OBL_ISOLATION_CLEARANCE, ti_objects, 6 * MM, -1);
}

static uint32_t bridge_rule(void)
{
    return mt_obligation(CP_OBL_ISOLATION_BRIDGES, ti_objects, -1, 0);
}

static void open_again(const char *label)
{
    CHECK(mt_open(), label);
}

/* ---- Clearance ---------------------------------------------------------------------- */

static void test_clearance(void)
{
    mt_board();
    ti_parts();
    CHECK(mt_open(), "open the board");
    const uint32_t item = clearance_rule();
    /* The pads of U1 go to x = 46.5 and start at x = 53.5. */
    mt_expect(item, CP_OBL_PASS, 7 * MM, 0);
    CHECK(mt_note_has(item, " are 7 mm apart."), "the note");
    /* A track on the left with its edge at 47.6. */
    mt_again();
    ti_parts();
    mt_track("F.Cu", ti_at(46.0, 38.095), ti_at(47.5, 38.095), 200 * UM, "VDD");
    open_again("a track to the right");
    mt_expect(item, CP_OBL_FAIL, 5900 * UM, 0);
    CHECK(mt_place_near(item, ti_at(47.6, 38.095), 0), "the end of the track");
    CHECK(mt_note_has(item, "a track of VDD and U1.8 are 5.9 mm apart."), "the note");
    CHECK(mt_fix(item)[0] == '\0', "no fix for a track");
    /* Two traces on different layers: 0.2 mm between them, and then an overlap. */
    mt_again();
    ti_parts();
    mt_track("In1.Cu", ti_at(40.0, 20.0), ti_at(50.0, 20.0), 200 * UM, "GND");
    mt_track("In2.Cu", ti_at(50.4, 20.0), ti_at(60.0, 20.0), 200 * UM, "GND_ISO");
    open_again("two layers");
    mt_expect(item, CP_OBL_FAIL, 200 * UM, 0);
    CHECK(mt_note_has(item, "0.2 mm apart, on different layers."), "the note");
    mt_again();
    ti_parts();
    mt_track("In1.Cu", ti_at(40.0, 20.0), ti_at(50.6, 20.0), 200 * UM, "GND");
    mt_track("In2.Cu", ti_at(50.4, 20.0), ti_at(60.0, 20.0), 200 * UM, "GND_ISO");
    open_again("an overlap");
    mt_expect(item, CP_OBL_FAIL, 0, 0);
}

/* The filled copper of two planes, with holes, and with more than 64 corners. */
static void saw(const char *net, const char *name, double x, double tooth)
{
    mt_add("(zone (net \"%s\") (layer \"In1.Cu\") (uuid %s) (hatch edge 0.5)\n"
           "(connect_pads (clearance 0.2)) (min_thickness 0.2) (fill yes (thermal_gap 0.3)"
           " (thermal_bridge_width 0.3))\n(polygon (pts (xy 1 1) (xy 99 1) (xy 99 79) (xy 1 79)))\n"
           "(filled_polygon (layer \"In1.Cu\") (pts\n", net, name);
    for (int i = 0; i <= 80; ++i) {
        mt_add(" (xy %.3f %.3f)", i % 2 == 0 ? x : x + tooth, 1.0 + 0.9 * i);
    }
    mt_add(" (xy %.3f 73) (xy %.3f 1))))\n", tooth > 0.0 ? 1.0 : 99.0, tooth > 0.0 ? 1.0 : 99.0);
}

static void test_planes(void)
{
    const CpBoardBox left = {{1 * MM, 1 * MM}, {45 * MM, 79 * MM}};
    const CpBoardBox right = {{52 * MM, 1 * MM}, {99 * MM, 79 * MM}};
    mt_board();
    ti_parts();
    mt_plane("GND", "In1.Cu", left, NULL, 0U);
    mt_plane("GND_ISO", "In2.Cu", right, NULL, 0U);
    CHECK(mt_open(), "open the board");
    const uint32_t item = clearance_rule();
    /* From U1.1 at x = 46.5 to the plane at x = 52. */
    mt_expect(item, CP_OBL_FAIL, 5500 * UM, 0);
    /* The points of both saws are at the same y: 44 + 2 = 46 and 56 - 3.5 = 52.5. */
    mt_again();
    ti_parts();
    saw("GND", "z1", 44.0, 2.0);
    saw("GND_ISO", "z2", 56.0, -9.5);
    open_again("two saws");
    /* 46 to 46.5: the pads of U1 are at x = 46.5 below the second plane. */
    mt_expect(item, CP_OBL_FAIL, 0, 0);
    mt_again();
    ti_parts();
    saw("GND", "z1", 44.0, 4.0);
    saw("GND_ISO", "z2", 57.0, -4.0);
    open_again("two saws with 5 mm");
    mt_expect(item, CP_OBL_FAIL, 5 * MM, 0);
    /* The zones are not filled after the last edit. */
    mt_filled(MT_FILLED_NOT);
    mt_again();
    ti_parts();
    saw("GND", "z1", 40.0, 4.0);
    saw("GND_ISO", "z2", 60.0, -4.0);
    open_again("old fills");
    mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_OLD_FILLS);
    mt_filled(MT_FILLED_ALL);
}

/* ---- The search with boxes ------------------------------------------------------------------ */

enum {
    CORNERS_MAX = 20000
};

/* The same numbers on each computer. */
static uint32_t next_random(uint32_t *state)
{
    *state = *state * 1664525U + 1013904223U;
    return *state >> 8U;
}

/* A closed line around a point, from 0.4 mm to 1 mm away from it or nearer, or a line without an
 * area. */
static CpGeomShape star(uint32_t *state, CpBoardPoint middle, uint32_t count, CpBoardPoint *points)
{
    const double turn = 2.0 * acos(-1.0) / (double)count;
    const double size = next_random(state) % 2U == 0U ? 0.2 : 1.0;
    for (uint32_t i = 0U; i < count; ++i) {
        const double radius = size * (0.4 + 0.6 * (double)(next_random(state) % 1000U) / 1000.0);
        const CpBoardPoint by = ti_at(radius * cos(turn * i), radius * sin(turn * i));
        points[i].x = middle.x + by.x;
        points[i].y = middle.y + by.y;
    }
    const uint32_t kind = next_random(state) % 4U;
    const CpGeomShape shape = {points, count, kind == 0U ? 50 * UM : 0, (bool)(kind < 3U)};
    return shape;
}

static bool same_gap(const CpMeasure *m, const CpIsoOutline *one, const CpIsoOutline *two)
{
    const CpGeomGap none = {INT64_MAX, {0, 0}, {0, 0}};
    CpGeomGap slow = none;
    CpGeomGap fast = none;
    CpGeomGap limited = none;
    const bool good = (bool)(cp_geom_distance(one->shape, two->shape, &slow) == CP_GEOM_OK
                             && cp_iso_compare(m, one, two, &fast));
    /* A best distance that is not larger stays, and one that is larger by 1 nm does not. */
    limited.distance = slow.distance;
    const bool kept = (bool)(cp_iso_compare(m, one, two, &limited)
                             && limited.distance == slow.distance && limited.to.x == 0);
    limited.distance = slow.distance + 1;
    return (bool)(good && kept && fast.distance == slow.distance
                  && cp_iso_compare(m, one, two, &limited) && limited.distance == slow.distance);
}

/* The search in groups gives the same distance as a comparison of all lines. */
static void test_groups(void)
{
    static const uint32_t counts[] = {1, 2, 5, 64, 65, 66, 128, 129, 130, 700, 6000, CORNERS_MAX};
    static CpBoardPoint points[2][CORNERS_MAX];
    enum { COUNTS = sizeof counts / sizeof counts[0], ROUNDS = 4 };
    uint32_t state = 7U;
    mt_board();
    ti_parts();
    CHECK(mt_open(), "open the board");
    CpMeasure *m = mt_work(clearance_rule());
    for (uint32_t i = 0U; i < (uint32_t)(COUNTS * COUNTS * ROUNDS); ++i) {
        const uint32_t one = counts[i % COUNTS];
        const uint32_t two = counts[i / COUNTS % COUNTS];
        /* From one in the other one to 2 mm apart. */
        const double away = (double)(next_random(&state) % 4000U) / 1000.0;
        CpBoardBox boxes[2] = {{{0, 0}, {0, 0}}, {{0, 0}, {0, 0}}};
        if (one * two > 2000000U) {
            continue;
        }
        CpGeomShape shapes[2] = {star(&state, ti_at(20.0, 20.0), one, points[0]),
                                 star(&state, ti_at(20.0 + away, 20.3), two, points[1])};
        for (uint32_t k = 0U; k < 2U; ++k) {
            shapes[k].filled = (bool)(shapes[k].filled && shapes[k].count > 2U);
            CHECK(cp_geom_box(&shapes[k], &boxes[k]) == CP_GEOM_OK, "the box");
        }
        m->blocks.count = 0U;
        const CpIsoOutline first = cp_iso_outline(m, &shapes[0], boxes[0]);
        m->blocks.count = 1000U;
        const CpIsoOutline second = cp_iso_outline(m, &shapes[1], boxes[1]);
        CHECK(same_gap(m, &first, &second), "the distance of two outlines");
    }
}

/* Filled copper with 36,000 corners, and 400 tracks between the two sides. */
static void large_zone(const char *net, double x, double tooth)
{
    enum { TEETH = 36000 };
    mt_add("(zone (net \"%s\") (layer \"In1.Cu\") (uuid z%s) (hatch edge 0.5)\n"
           "(connect_pads (clearance 0.2)) (min_thickness 0.2) (fill yes (thermal_gap 0.3)"
           " (thermal_bridge_width 0.3))\n(polygon (pts (xy 1 1) (xy 99 1) (xy 99 79) (xy 1 79)))\n"
           "(filled_polygon (layer \"In1.Cu\") (pts\n", net, net);
    for (int i = 0; i <= (int)TEETH; ++i) {
        mt_add("(xy %.2f %.4f)", i % 2 == 0 ? x : x + tooth, 1.0 + 0.002 * i);
    }
    mt_add(" (xy %.0f 79) (xy %.0f 1))))\n", tooth > 0.0 ? 1.0 : 99.0, tooth > 0.0 ? 1.0 : 99.0);
}

static void test_large_zones(void)
{
    mt_board();
    ti_parts();
    large_zone("GND", 38.0, 2.0);
    large_zone("GND_ISO", 61.0, -2.0);
    for (int i = 0; i < 400; ++i) {
        const double x = 41.5 + 0.8 * (i % 10) + (i % 20 < 10 ? 0.0 : 9.5);
        const double y = 5.0 + 0.17 * i;
        mt_track("In1.Cu", ti_at(x, y), ti_at(x + 0.3, y), 100 * UM, "LOOSE");
    }
    mt_track("B.Cu", ti_at(50.0, 60.0), ti_at(50.0, 61.0), 100 * UM, "BETWEEN");
    CHECK(mt_open(), "two zones with 36,000 corners");
    const uint32_t item = mt_obligation(CP_OBL_ISOLATION_BRIDGES, ti_objects, -1, 0);
    (void)clearance_rule();
    /* Before the search with boxes, this needed 2.5 s. */
    CHECK(mt_time_all() < 1.5, "the time for large zones");
    mt_expect(item, CP_OBL_FAIL, 269 * MM, 0);
}

/* A resistor near the barrier moves away from it. */
static void test_clearance_fix(void)
{
    CpBoardPoint to = {0, 0};
    mt_board();
    ti_parts();
    ti_resistor("R3", 46.0, 48.0, 50.0, "GND", "IN");
    ti_resistor("R4", 53.0, 55.0, 50.0, "GND_ISO", "OUT");
    CHECK(mt_open(), "open the board");
    const uint32_t item = clearance_rule();
    mt_expect(item, CP_OBL_FAIL, 4 * MM, 0);
    CHECK(mt_note_has(item, "R3.2 and R4.1 are 4 mm apart."), "the note");
    CHECK(mt_fix_move(item, "R3", &to), "move R3");
    const int64_t predicted = mt_predicted(item);
    CHECK(predicted >= 6 * MM && predicted <= 7 * MM, "the new distance");
    mt_again();
    ti_parts();
    ti_resistor("R3", (double)to.x / (double)MM - 1.0, (double)to.x / (double)MM + 1.0,
                (double)to.y / (double)MM, "GND", "IN");
    ti_resistor("R4", 53.0, 55.0, 50.0, "GND_ISO", "OUT");
    open_again("the corrected board");
    mt_expect(item, CP_OBL_PASS, predicted, 0);
    /* A track of the same side then gives the distance: R4 starts at x = 52.5. */
    mt_again();
    ti_parts();
    ti_resistor("R3", 46.0, 48.0, 50.0, "GND", "IN");
    ti_resistor("R4", 53.0, 55.0, 50.0, "GND_ISO", "OUT");
    mt_track("In1.Cu", ti_at(40.0, 50.0), ti_at(46.38, 50.0), 200 * UM, "IN");
    open_again("a track that is almost as near");
    mt_expect(item, CP_OBL_FAIL, 4 * MM, 0);
    CHECK(mt_fix_move(item, "R3", &to), "move R3 farther than the track");
    CHECK(mt_predicted(item) == 6020 * UM && predicted > 6020 * UM, "the distance of the track");
    /* A track of the same side is as near as R3, so a move is not sufficient. */
    mt_again();
    ti_parts();
    ti_resistor("R3", 46.0, 48.0, 50.0, "GND", "IN");
    ti_resistor("R4", 53.0, 55.0, 50.0, "GND_ISO", "OUT");
    mt_track("F.Cu", ti_at(44.0, 50.0), ti_at(48.3, 50.0), 200 * UM, "IN");
    mt_track("F.Cu", ti_at(53.0, 50.0), ti_at(53.0, 60.0), 1 * MM, "GND_ISO");
    open_again("tracks at both parts");
    mt_expect(item, CP_OBL_FAIL, 4 * MM, 0);
    CHECK(mt_fix(item)[0] == '\0', "no fix");
}

/* ---- Holes without a ring ------------------------------------------------------------------- */

static const char *const NO_RINGS = "(remove_unused_layers yes) (keep_end_layers no)";

typedef struct {
    const char *start;  /* A via or a part at (30, 60), without its settings for the rings. */
    const char *end;
    int64_t creepage;   /* KiCad 10.0.9 gives these values. */
    int64_t clearance;
} Bare;

static void bare_board(const Bare *hole, const char *layer)
{
    mt_again();
    ti_parts();
    mt_add("%s%s%s", hole->start, NO_RINGS, hole->end);
    mt_track(layer, ti_at(35.0, 60.0), ti_at(45.0, 60.0), 200 * UM, "GND_ISO");
}

/* A plated hole is copper at each face, also where the pad or via has no ring. */
static void test_bare_holes(void)
{
    static const Bare holes[] = {
        {"(via (at 30 60) (size 1.2) (drill 0.6) (layers \"F.Cu\" \"B.Cu\")", " (net \"GND\")"
         " (uuid V1))\n", 4300 * UM, 4600 * UM},
        /* The ring on the back is larger. KiCad uses the largest one for the creepage. */
        {"(via (at 30 60) (size 1.2) (drill 0.6) (layers \"F.Cu\" \"B.Cu\")",
         " (padstack (mode front_inner_back) (layer \"Inner\" (size 0.8)) (layer \"B.Cu\""
         " (size 2)))\n(net \"GND\") (uuid V1))\n", 3900 * UM, 4600 * UM},
        {"(footprint \"T:P\" (layer \"F.Cu\") (uuid P1) (at 30 60)\n(pad \"1\" thru_hole circle"
         " (at 0 0) (size 3 3) (drill 2) (layers \"*.Cu\")", " (net \"GND\") (uuid P1_1)))\n",
         3900 * UM, 3900 * UM},
        {"(footprint \"T:P\" (layer \"F.Cu\") (uuid P1) (at 30 60)\n(pad \"1\" thru_hole circle"
         " (at 0 0) (size 3 3) (drill oval 1.4 2.4) (layers \"*.Cu\")", " (net \"GND\")"
         " (uuid P1_1)))\n", 4200 * UM, 4200 * UM},
        /* A blind via does not come to the front. */
        {"(via blind (at 30 60) (size 1.2) (drill 0.6) (layers \"In1.Cu\" \"B.Cu\")",
         " (net \"GND\") (uuid V1))\n", 7 * MM, 4600 * UM}
    };
    mt_board();
    ti_parts();
    CHECK(mt_open(), "open the board");
    const uint32_t clearance = clearance_rule();
    const uint32_t creepage = mt_obligation(CP_OBL_ISOLATION_CREEPAGE, ti_objects, 6 * MM, -1);
    for (size_t i = 0U; i < sizeof holes / sizeof holes[0]; ++i) {
        bare_board(&holes[i], "F.Cu");
        open_again("a hole without a ring");
        mt_expect(clearance, CP_OBL_FAIL, holes[i].clearance, 0);
        mt_expect(creepage, holes[i].creepage < 6 * MM ? CP_OBL_FAIL : CP_OBL_PASS,
                  holes[i].creepage, 0);
    }
    /* A pin that is connected on the front, and a trace of the other side on the back. */
    bare_board(&holes[2], "B.Cu");
    mt_track("F.Cu", ti_at(30.0, 60.0), ti_at(20.0, 60.0), 200 * UM, "GND");
    open_again("a pin with a ring on the front");
    mt_expect(creepage, CP_OBL_FAIL, 3900 * UM, 0);
    /* The ring on the front and the trace on the back. */
    mt_expect(clearance, CP_OBL_FAIL, 3400 * UM, 0);
}

/* A part with a hole without a ring keeps its distance with the wall of the hole. */
static void test_bare_fix(void)
{
    uint32_t item = 0U;
    mt_board();
    for (int i = 0; i < 2; ++i) {
        mt_again();
        ti_parts();
        mt_add("(footprint \"T:P\" (layer \"F.Cu\") (uuid U2) (at 42 60)\n(property \"Reference\""
               " \"U2\" (at 0 0) (layer \"F.SilkS\"))\n(pad \"1\" smd rect (at -6 0) (size 1 1)"
               " (layers \"F.Cu\") (net \"GND\") (uuid U2_1))\n(pad \"2\" thru_hole circle (at 0 0)"
               " (size 3 3) (drill 2) (layers \"*.Cu\") %s (net \"GND\") (uuid U2_2)))\n",
               i == 0 ? "" : NO_RINGS);
        mt_track("F.Cu", ti_at(45.0, 60.0), ti_at(55.0, 60.0), 200 * UM, "GND_ISO");
        open_again("a pin near the other side");
        item = i == 0 ? clearance_rule() : item;
        mt_expect(item, CP_OBL_FAIL, i == 0 ? 1400 * UM : 1900 * UM, 0);
        CHECK(mt_fix(item)[0] != '\0' && mt_open_fixed(item), "a move of the part");
        CHECK(mt_judge(item)->state == CP_OBL_PASS, "the part is far enough away");
    }
}

/* ---- The sides ------------------------------------------------------------------------------ */

static void test_sides(void)
{
    /* IN goes to R5 and then to X. This net is on the left, two parts from the reference. */
    mt_board();
    ti_parts();
    ti_resistor("R5", 28.0, 30.0, 60.0, "VDD", "MID");
    ti_resistor("R6", 32.0, 34.0, 60.0, "MID", "FAR");
    mt_track("In1.Cu", ti_at(33.0, 60.0), ti_at(50.0, 60.0), 200 * UM, "FAR");
    CHECK(mt_open(), "open the board");
    const uint32_t item = clearance_rule();
    const uint32_t swapped = mt_obligation(CP_OBL_ISOLATION_CLEARANCE, "S:U1 R:=GND_ISO R:=GND",
                                           6 * MM, -1);
    /* From (50.1, 60) to U1.5 with its corner at (53.5, 42.205): sqrt(3.4^2 + 17.795^2) = 18.1,
     * so the pads of U1 are nearer. */
    mt_expect(item, CP_OBL_PASS, 7 * MM, 0);
    mt_expect(swapped, CP_OBL_PASS, 7 * MM, 0);
    mt_again();
    ti_parts();
    ti_resistor("R5", 28.0, 30.0, 60.0, "VDD", "MID");
    ti_resistor("R6", 32.0, 34.0, 60.0, "MID", "FAR");
    mt_track("In1.Cu", ti_at(33.0, 40.0), ti_at(50.0, 40.0), 200 * UM, "FAR");
    open_again("a net two parts away");
    /* From x = 50.1 to x = 53.5, and 0.235 mm down: sqrt(3.4^2 + 0.235^2) is not smaller, because
     * the pads U1.6 and U1.7 start at y = 40.335 and end at 39.665. The end of the track is
     * round: from (50, 40) to (53.5, 40.335) is 3.516 mm, minus 0.1 mm. */
    mt_expect(item, CP_OBL_FAIL, 3415996, 2);
    /* The nets of U1 without another part: NC1 is on the left and NC2 on the right. */
    mt_again();
    ti_parts();
    mt_track("F.Cu", ti_at(46.0, 40.635), ti_at(48.0, 40.635), 200 * UM, "NC1");
    open_again("a net of the coupler");
    mt_expect(item, CP_OBL_FAIL, 5400 * UM, 0);
    mt_again();
    ti_parts();
    mt_track("F.Cu", ti_at(54.0, 40.635), ti_at(52.0, 40.635), 200 * UM, "NC2");
    open_again("a net of the coupler on the right");
    mt_expect(item, CP_OBL_FAIL, 5400 * UM, 0);
}

/* A pin without a net has the side of its part. */
static void test_pin_without_net(void)
{
    mt_board();
    ti_parts();
    CHECK(mt_open(), "open the board");
    const uint32_t item = clearance_rule();
    mt_again();
    ti_parts();
    mt_add("(footprint \"T:P2\" (layer \"F.Cu\") (uuid U3) (at 44 50)\n"
           "(property \"Reference\" \"U3\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"1\" smd rect (at -2 0) (size 1 1) (layers \"F.Cu\") (net \"GND\") (uuid u1))\n"
           "(pad \"2\" smd rect (at 4 0) (size 1 1) (layers \"F.Cu\") (uuid u2)))\n");
    ti_resistor("R4", 53.0, 55.0, 50.0, "GND_ISO", "OUT");
    open_again("a pin that is not connected");
    mt_expect(item, CP_OBL_FAIL, 4 * MM, 0);
    CHECK(mt_note_has(item, "U3.2 and R4.1 are 4 mm apart."), "the pin");
}

static void test_sides_not_known(void)
{
    static const char *const names[8] = {"VDD", "IN", "NC1", "GND", "GND_ISO", "NC2", "OUT",
                                         "VDD_ISO"};
    mt_board();
    ti_parts();
    ti_resistor("R9", 40.0, 60.0, 60.0, "GND", "GND_ISO");
    CHECK(mt_open(), "open the board");
    const uint32_t item = clearance_rule();
    const uint32_t bridges = bridge_rule();
    const uint32_t both = mt_obligation(CP_OBL_ISOLATION_CLEARANCE, "S:U1 S:R9 R:=GND R:=GND_ISO",
                                        6 * MM, -1);
    mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NOTHING_EXAMINED);
    mt_expect_reason(bridges, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NOTHING_EXAMINED);
    CHECK(mt_note_has(item, "R9 connects the two sides, but it is no subject."), "the part");
    CHECK(mt_place_near(item, ti_at(50.0, 60.0), 0), "its place");
    mt_expect(both, CP_OBL_PASS, 7 * MM, 0);
    /* LOOSE connects U1 with a part that has no reference. */
    const char *loose[8];
    for (size_t i = 0U; i < 8U; ++i) {
        loose[i] = i == 1U ? "LOOSE" : names[i];
    }
    mt_again();
    ti_coupler(loose);
    ti_resistor("R1", 19.0, 21.0, 40.0, "GND", "VDD");
    ti_resistor("R2", 79.0, 81.0, 40.0, "GND_ISO", "VDD_ISO");
    ti_resistor("R8", 19.0, 21.0, 60.0, "LOOSE", "ALONE");
    open_again("a net without a side");
    mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_INCOMPLETE);
    CHECK(mt_note_has(item, "The net LOOSE of U1 has no side."), "the net");
    /* A failure of the known copper is a failure also then. */
    mt_again();
    ti_coupler(loose);
    ti_resistor("R1", 19.0, 21.0, 40.0, "GND", "VDD");
    ti_resistor("R2", 79.0, 81.0, 40.0, "GND_ISO", "VDD_ISO");
    ti_resistor("R8", 19.0, 21.0, 60.0, "LOOSE", "ALONE");
    mt_track("F.Cu", ti_at(46.0, 38.095), ti_at(47.5, 38.095), 200 * UM, "VDD");
    open_again("a net without a side and a short distance");
    mt_expect(item, CP_OBL_FAIL, 5900 * UM, 0);
    /* A pad that is as far from the left pads as from the right ones. */
    mt_again();
    ti_parts();
    mt_add("(footprint \"T:P3\" (layer \"F.Cu\") (uuid U2) (at 50 20)\n"
           "(property \"Reference\" \"U2\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"1\" smd rect (at -4 0) (size 1 1) (layers \"F.Cu\") (net \"GND\") (uuid u1))\n"
           "(pad \"2\" smd rect (at 0 0) (size 1 1) (layers \"F.Cu\") (net \"TAP\") (uuid u2))\n"
           "(pad \"3\" smd rect (at 4 0) (size 1 1) (layers \"F.Cu\") (net \"GND_ISO\")"
           " (uuid u3)))\n");
    open_again("a middle tap");
    const uint32_t tap = mt_obligation(CP_OBL_ISOLATION_CLEARANCE, "S:U1 S:U2 R:=GND R:=GND_ISO",
                                       6 * MM, -1);
    mt_expect_reason(tap, CP_OBL_NOT_CHECKED, CP_OBL_REASON_INCOMPLETE);
    CHECK(mt_note_has(tap, "The net TAP of U2 has no side."), "the middle tap");
}

/* A side without any copper. */
static void test_empty_side(void)
{
    mt_board();
    ti_resistor("R1", 19.0, 21.0, 40.0, "GND", "VDD");
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_ISOLATION_CLEARANCE, "S:R1 R:=GND R:=GND_ISO",
                                        6 * MM, -1);
    CHECK(mt_judge(item)->state == CP_OBL_NOT_CHECKED, "one net is not there");
}

/* ---- Copper without a side ----------------------------------------------------------- */

typedef struct {
    double x;
    double y;
    int64_t count;
} Place;

/* The left copper goes to x = 45 for y from 10 to 70, and the right one starts at 55. */
static void two_planes(void)
{
    const CpBoardBox left = {{10 * MM, 10 * MM}, {45 * MM, 70 * MM}};
    const CpBoardBox right = {{55 * MM, 10 * MM}, {90 * MM, 70 * MM}};
    mt_plane("GND", "In1.Cu", left, NULL, 0U);
    mt_plane("GND_ISO", "In1.Cu", right, NULL, 0U);
}

static void test_bridges(void)
{
    static const Place places[] = {
        {50.0, 60.0, 1}, {45.5, 15.0, 1}, {54.5, 15.0, 1}, {44.0, 60.0, 0}, {30.0, 60.0, 0},
        {56.0, 60.0, 0}, {5.0, 60.0, 0},  {50.0, 77.0, 1}, {50.0, 5.0, 1}, {40.0, 75.0, 0}
    };
    mt_board();
    ti_parts();
    two_planes();
    CHECK(mt_open(), "open the board");
    const uint32_t item = bridge_rule();
    mt_expect(item, CP_OBL_PASS, 0, 0);
    CHECK(mt_note_has(item, "No copper without a side"), "the note");
    for (size_t i = 0U; i < sizeof places / sizeof places[0]; ++i) {
        mt_again();
        ti_parts();
        two_planes();
        mt_track("In2.Cu", ti_at(places[i].x, places[i].y), ti_at(places[i].x + 0.1, places[i].y),
                 200 * UM, "LOOSE");
        open_again("one piece");
        mt_expect(item, places[i].count > 0 ? CP_OBL_FAIL : CP_OBL_PASS, places[i].count * MM, 0);
    }
    CHECK(mt_judge(item)->measured.examined == 2U, "the space and one object");
    /* The right edge of this copper is exactly above the edge of the left plane. */
    const CpBoardBox same = {{40 * MM, 55 * MM}, {45 * MM, 60 * MM}};
    mt_again();
    ti_parts();
    two_planes();
    mt_plane("LOOSE", "In2.Cu", same, NULL, 0U);
    open_again("a piece with the edge of a plane");
    mt_expect(item, CP_OBL_PASS, 0, 0);
}

static void test_pieces(void)
{
    const CpBoardBox wide = {{20 * MM, 20 * MM}, {80 * MM, 60 * MM}};
    const CpBoardBox shield = {{47500 * UM, 50 * MM}, {52500 * UM, 60 * MM}};
    mt_board();
    ti_parts();
    two_planes();
    mt_plane("SHIELD", "In2.Cu", shield, NULL, 0U);
    /* One trace that leaves the space and comes back, and one via. */
    mt_track("F.Cu", ti_at(50.0, 20.0), ti_at(30.0, 20.0), 200 * UM, "LOOP");
    mt_track("F.Cu", ti_at(30.0, 20.0), ti_at(30.0, 24.0), 200 * UM, "LOOP");
    mt_track("F.Cu", ti_at(30.0, 24.0), ti_at(50.0, 24.0), 200 * UM, "LOOP");
    mt_via("V1", ti_at(50.0, 30.0), "ALONE");
    CHECK(mt_open(), "open the board");
    const uint32_t item = bridge_rule();
    mt_expect(item, CP_OBL_FAIL, 3 * MM, 0);
    CHECK(mt_judge(item)->measured.place_count == 3U, "three places");
    /* A plane below both sides, without a net. */
    mt_again();
    ti_parts();
    two_planes();
    mt_plane("BELOW", "In2.Cu", wide, NULL, 0U);
    open_again("a plane below both sides");
    mt_expect(item, CP_OBL_FAIL, 1 * MM, 0);
    CHECK(mt_note_has(item, "a zone of BELOW on In2.Cu is between the two sides"), "the note");
    /* Two tracks of one net that do not touch. */
    mt_again();
    ti_parts();
    two_planes();
    mt_track("B.Cu", ti_at(50.0, 20.0), ti_at(50.0, 22.0), 200 * UM, "LOOP");
    mt_track("B.Cu", ti_at(50.0, 23.0), ti_at(50.0, 25.0), 200 * UM, "LOOP");
    open_again("two pieces of one net");
    mt_expect(item, CP_OBL_FAIL, 2 * MM, 0);
    /* Only one of the two is between the sides. */
    mt_again();
    ti_parts();
    two_planes();
    mt_track("B.Cu", ti_at(20.0, 20.0), ti_at(20.0, 22.0), 200 * UM, "LOOP");
    mt_track("B.Cu", ti_at(50.0, 23.0), ti_at(50.0, 25.0), 200 * UM, "LOOP");
    open_again("one piece between the sides, and one outside");
    mt_expect(item, CP_OBL_FAIL, 1 * MM, 0);
    CHECK(mt_place_near(item, ti_at(50.1, 24.0), 1100 * UM), "the piece between the sides");
    /* The same with a via that touches one of them. */
    mt_again();
    ti_parts();
    two_planes();
    mt_track("B.Cu", ti_at(50.0, 20.0), ti_at(50.0, 22.0), 200 * UM, "LOOP");
    mt_via("V1", ti_at(50.0, 22.0), "LOOP");
    open_again("a track with a via");
    mt_expect(item, CP_OBL_FAIL, 1 * MM, 0);
}

/* The wall of a plated hole between the sides is copper also without a ring. */
static void test_bridge_of_hole(void)
{
    mt_board();
    ti_parts();
    two_planes();
    CHECK(mt_open(), "open the board");
    const uint32_t item = bridge_rule();
    mt_expect(item, CP_OBL_PASS, 0, 0);
    mt_again();
    ti_parts();
    two_planes();
    mt_add("(via (at 50 60) (size 1.2) (drill 0.6) (layers \"F.Cu\" \"B.Cu\") %s (net \"LOOSE\")"
           " (uuid V1))\n", NO_RINGS);
    mt_add("(footprint \"T:P\" (layer \"F.Cu\") (uuid P1) (at 50 20)\n(pad \"1\" thru_hole circle"
           " (at 0 0) (size 3 3) (drill 2) (layers \"*.Cu\") %s (net \"ALONE\") (uuid P1_1)))\n",
           NO_RINGS);
    /* An unplated hole is no copper. */
    mt_add("(footprint \"T:H\" (layer \"F.Cu\") (uuid H1) (at 50 65)\n(pad \"\" np_thru_hole"
           " circle (at 0 0) (size 2 2) (drill 2) (layers \"*.Cu\") (uuid H1_1)))\n");
    open_again("holes without a ring");
    mt_expect(item, CP_OBL_FAIL, 2 * MM, 0);
    CHECK(mt_place_near(item, ti_at(51.0, 20.0), 1100 * UM), "the place");
}

/* A counterbore far away has no effect. If there are more of them than the measurement can keep, one of them can be
 * near, so there is no result. */
static void test_far_counterbores(void)
{
    mt_board();
    for (int many = 0; many < 2; ++many) {
        mt_again();
        ti_parts();
        if (many == 0) {
            mt_add("(via (at 92 73.5) (size 0.6) (drill 0.3) (layers \"F.Cu\" \"B.Cu\")"
                   " (front_post_machining counterbore (size 1) (depth 0.2)) (net \"LOOSE\") (uuid bore0))\n");
        } else {
            mt_many_counterbores("LOOSE");
        }
        open_again("counterbores far away");
        const CpOblState state = many == 0 ? CP_OBL_PASS : CP_OBL_NOT_CHECKED;
        CHECK(mt_judge(clearance_rule())->state == state, "the clearance");
        CHECK(mt_judge(bridge_rule())->state == state, "the bridges");
    }
}

/* A counterbore can cut the copper of a side that is the nearest to a loose piece. Then it is not known if this piece is
 * between the sides. */
static void test_cut_at_bridge(void)
{
    mt_board();
    for (int cut = 0; cut < 2; ++cut) {
        mt_again();
        ti_parts();
        two_planes();
        mt_track("B.Cu", ti_at(50.0, 20.0), ti_at(50.0, 22.0), 200 * UM, "LOOSE");
        mt_track("F.Cu", ti_at(40.0, 20.0), ti_at(48.0, 20.0), 200 * UM, "GND");
        mt_add("(via (at 48 20) (size 0.6) (drill 0.3) (layers \"F.Cu\" \"B.Cu\")%s (net \"GND\") (uuid bore0))\n",
               cut == 0 ? "" : " (front_post_machining counterbore (size 1) (depth 0.2))");
        open_again("a loose piece near a via of a side");
        CHECK(mt_judge(bridge_rule())->state == (cut == 0 ? CP_OBL_FAIL : CP_OBL_NOT_CHECKED), "the counterbore");
    }
}

/* The sides are 7 mm apart. A counterbore at one of the two ends can take the copper there away, so a FAIL is not sure. A
 * hatched shape of one side has copper at a place that is not known. So a PASS is not sure if it can be nearer. */
static void test_unknown_copper_near(void)
{
    static const double bores[2] = {45.0, 55.0};
    static const struct {
        const char *net;
        double x;
        CpOblState state;
    } shapes[] = {{"GND", 48.0, CP_OBL_NOT_CHECKED}, {"GND_ISO", 51.0, CP_OBL_NOT_CHECKED}, {"GND", 30.0, CP_OBL_PASS},
                  {"LOOSE", 48.0, CP_OBL_PASS}};
    mt_board();
    for (size_t i = 0U; i < 2U; ++i) {
        mt_again();
        ti_parts();
        mt_add("(via (at %.1f 40) (size 0.6) (drill 0.3) (layers \"F.Cu\" \"B.Cu\")"
               " (front_post_machining counterbore (size 1) (depth 0.2)) (net \"LOOSE\") (uuid bore0))\n", bores[i]);
        open_again("a counterbore at one end");
        const uint32_t item = mt_obligation(CP_OBL_ISOLATION_CLEARANCE, ti_objects, 8 * MM, -1);
        CHECK(mt_judge(item)->state == CP_OBL_NOT_CHECKED, "the copper at one end is possibly not there");
    }
    for (size_t i = 0U; i < sizeof shapes / sizeof shapes[0]; ++i) {
        mt_again();
        ti_parts();
        mt_add("(gr_rect (start %.1f 39) (end %.1f 41) (stroke (width 0) (type solid)) (fill hatch) (layer \"F.Cu\")"
               " (net \"%s\") (uuid hatched))\n", shapes[i].x, shapes[i].x + 1.0, shapes[i].net);
        open_again("a hatched shape");
        CHECK(mt_judge(clearance_rule())->state == shapes[i].state, shapes[i].net);
    }
}

/* A pad without a net in the middle of the coupler, and a text on copper. */
static void test_bridge_kinds(void)
{
    static const char *const nets[8] = {"VDD", "IN", NULL, "GND", "GND_ISO", "NC2", "OUT",
                                        "VDD_ISO"};
    static const double places[] = {50.0, 20.0};
    mt_board();
    ti_coupler(nets);
    ti_resistor("R1", 19.0, 21.0, 40.0, "GND", "VDD");
    ti_resistor("R2", 79.0, 81.0, 40.0, "GND_ISO", "VDD_ISO");
    CHECK(mt_open(), "open the board");
    const uint32_t item = bridge_rule();
    /* Pin 3 is in the row of the left pins. */
    mt_expect(item, CP_OBL_PASS, 0, 0);
    mt_again();
    ti_parts();
    mt_add("(footprint \"T:Heat\" (layer \"F.Cu\") (uuid H1) (at 50 40)\n"
           "(property \"Reference\" \"H1\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"\" smd rect (at 0 0) (size 2 2) (layers \"F.Cu\") (uuid h1)))\n");
    open_again("a pad without a net");
    mt_expect(item, CP_OBL_FAIL, 1 * MM, 0);
    CHECK(mt_place_near(item, ti_at(51.0, 40.0), 1 * MM), "the place");
    for (size_t i = 0U; i < 2U; ++i) {
        mt_again();
        ti_parts();
        mt_add("(gr_text \"HV\" (at %.1f 40) (layer \"B.Cu\") (uuid text) (effects (font (size 1 1)"
               " (thickness 0.15))))\n", places[i]);
        open_again("a text on copper");
        CHECK(mt_judge(item)->state == (i == 0U ? CP_OBL_NOT_CHECKED : CP_OBL_PASS),
              "only a text between the sides");
    }
}

void test_measure_isolation(void)
{
    test_clearance();
    test_planes();
    test_groups();
    test_large_zones();
    test_clearance_fix();
    test_bare_holes();
    test_bare_fix();
    test_sides();
    test_pin_without_net();
    test_sides_not_known();
    test_empty_side();
    test_bridges();
    test_pieces();
    test_bridge_of_hole();
    test_bridge_kinds();
    test_far_counterbores();
    test_cut_at_bridge();
    test_unknown_copper_near();
    test_measure_isolation_creepage();
}
