#include <math.h>
#include <stdio.h>
#include <string.h>
#include "../src/measure_return.h"
#include "measure_testing.h"

/* The way of the return current. The numbers come from the places in the board text. */

enum {
    ONE = MM /* The unit of a count. */
};

static const CpBoardBox most = {{MM, MM}, {99 * MM, 79 * MM}};

static CpBoardPoint at_mm(int32_t x, int32_t y)
{
    const CpBoardPoint point = {x * MM, y * MM};
    return point;
}

/* ---- Copper that connects to no pad ------------------------------------------------- */

static uint32_t loose_rule(void)
{
    return mt_obligation(CP_OBL_RETURN_UNCONNECTED_COPPER, "", -1, 0);
}

/* SIG goes from R1.2 to R2.1 with two tracks, or without the first one. */
static void route_board(bool complete)
{
    mt_two_pads("R1", "10k", at_mm(10, 10), 0, "A", "SIG");
    mt_two_pads("R2", "10k", at_mm(50, 10), 0, "SIG", "B");
    if (complete) {
        mt_track("F.Cu", (CpBoardPoint){10800 * UM, 10 * MM}, at_mm(30, 10), 200 * UM, "SIG");
    }
    mt_track("F.Cu", at_mm(30, 10), (CpBoardPoint){49200 * UM, 10 * MM}, 200 * UM, "SIG");
}

static void test_loose_tracks(void)
{
    mt_board();
    route_board(true);
    /* Two tracks and one via of SIG that touch each other and no pad. */
    mt_track("B.Cu", at_mm(20, 40), at_mm(30, 40), 200 * UM, "SIG");
    mt_track("F.Cu", at_mm(30, 40), at_mm(40, 40), 200 * UM, "SIG");
    mt_via("V1", at_mm(30, 40), "SIG");
    CHECK(mt_open(), "open");
    const uint32_t item = loose_rule();
    mt_expect(item, CP_OBL_FAIL, 3 * ONE, 0);
    CHECK(mt_note_has(item, "2 tracks and 1 via connect to no pad."), "the note");
    CHECK(mt_place_near(item, at_mm(20, 40), 200 * UM), "the first track");
    CHECK(mt_judge(item)->measured.place_count == 3U, "each object has a place");
    CHECK(mt_judge(item)->measured.examined == 5U, "all tracks and vias");
    mt_again();
    route_board(true);
    CHECK(mt_open(), "open without the loose copper");
    mt_expect(item, CP_OBL_PASS, 0, 0);
    CHECK(mt_note_has(item, ""), "no note");
}

/* A track with one end at a pad connects, also if the net is not completely routed. */
static void test_open_end(void)
{
    mt_board();
    route_board(false);
    CHECK(mt_open(), "open");
    const uint32_t item = loose_rule();
    mt_expect(item, CP_OBL_PASS, 0, 0);
    mt_again();
    mt_two_pads("R1", "10k", at_mm(10, 10), 0, "A", "SIG");
    mt_two_pads("R2", "10k", at_mm(50, 12), 0, "SIG", "B");
    mt_track("F.Cu", at_mm(30, 10), (CpBoardPoint){49200 * UM, 10 * MM}, 200 * UM, "SIG");
    CHECK(mt_open(), "open with the part at another place");
    mt_expect(item, CP_OBL_FAIL, 1 * ONE, 0);
    CHECK(mt_note_has(item, "1 track connects to no pad."), "the note");
}

/* One zone with two islands. Only the first one has the pad R1.1, and V1 holds the second. */
static void island_board(bool stitched)
{
    static const CpBoardBox gap = {{40 * MM, MM}, {42 * MM, 79 * MM}};
    mt_two_pads("R1", "10k", at_mm(10, 10), 0, "GND", "SIG");
    mt_plane("GND", "F.Cu", most, &gap, 1U);
    if (stitched) {
        mt_plane("GND", "B.Cu", most, NULL, 0U);
        mt_via("V1", at_mm(20, 30), "GND");
        mt_via("V2", at_mm(60, 30), "GND");
    }
}

static void test_loose_area(void)
{
    mt_board();
    island_board(false);
    CHECK(mt_open(), "open");
    const uint32_t item = loose_rule();
    mt_expect(item, CP_OBL_FAIL, 1 * ONE, 0);
    CHECK(mt_note_has(item, "1 zone area connects to no pad."), "the note");
    CHECK(mt_judge(item)->measured.examined == 2U, "two areas");
    CHECK(mt_place_near(item, at_mm(42, 1), 0), "a corner of the island");
    mt_again();
    island_board(true);
    CHECK(mt_open(), "open with vias to the other side");
    mt_expect(item, CP_OBL_PASS, 0, 0);
    CHECK(mt_judge(item)->measured.examined == 5U, "three areas and two vias");
}

/* The fill of one area can have more polygons that touch. They are one area. */
static void test_area_of_polygons(void)
{
    static const CpBoardBox hole = {{40 * MM, 30 * MM}, {42 * MM, 40 * MM}};
    mt_board();
    mt_two_pads("R1", "10k", at_mm(10, 10), 0, "A", "SIG");
    mt_plane("GND", "F.Cu", most, &hole, 1U);
    CHECK(mt_open(), "open");
    const uint32_t item = loose_rule();
    /* The harness writes four rectangles around the hole. */
    mt_expect(item, CP_OBL_FAIL, 1 * ONE, 0);
    CHECK(mt_judge(item)->measured.place_count == 1U, "one place");
}

static void test_unfilled(void)
{
    mt_board();
    route_board(true);
    mt_add("(zone (net \"GND\") (layer \"B.Cu\") (uuid plane) (hatch edge 0.5)\n"
           "(connect_pads (clearance 0.2)) (min_thickness 0.2)\n"
           "(polygon (pts (xy 1 1) (xy 99 1) (xy 99 79) (xy 1 79))))\n");
    CHECK(mt_open(), "open");
    const uint32_t item = loose_rule();
    mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_OLD_FILLS);
    CHECK(mt_note_has(item, "Fill all zones in KiCad"), "the note says what to do");
}

/* The fill of the zone can connect the via of GND to a pad. The track of SIG has no zone: it is loose copper with each
 * fill. */
static void unfilled_board(bool filled, bool loose)
{
    mt_board();
    route_board(true);
    mt_add("(footprint \"T:Pin\" (layer \"F.Cu\") (uuid J1) (at 70 30)\n"
           "(property \"Reference\" \"J1\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"1\" thru_hole circle (at 0 0) (size 1.8 1.8) (drill 1)"
           " (layers \"*.Cu\" \"*.Mask\") (net \"GND\") (uuid J1_1)))\n");
    mt_via("V1", at_mm(20, 30), "GND");
    mt_track("F.Cu", at_mm(20, 30), at_mm(25, 30), 200 * UM, "GND");
    if (loose) {
        mt_track("F.Cu", at_mm(20, 60), at_mm(25, 60), 200 * UM, "SIG");
    }
    mt_add("(zone (net \"GND\") (layer \"B.Cu\") (uuid plane) (hatch edge 0.5)\n"
           "(connect_pads yes (clearance 0.2)) (min_thickness 0.2)\n"
           "(polygon (pts (xy 1 1) (xy 99 1) (xy 99 79) (xy 1 79)))%s)\n",
           filled ? "\n(filled_polygon (layer \"B.Cu\") (pts (xy 1 1) (xy 1 79) (xy 99 79)"
                    " (xy 99 1)))" : "");
    CHECK(mt_open(), "open");
}

static void test_loose_unfilled(void)
{
    unfilled_board(true, false);
    mt_expect(loose_rule(), CP_OBL_PASS, 0, 0);
    unfilled_board(false, false);
    mt_expect_reason(loose_rule(), CP_OBL_NOT_CHECKED, CP_OBL_REASON_OLD_FILLS);
    unfilled_board(true, true);
    const uint32_t item = loose_rule();
    mt_expect(item, CP_OBL_FAIL, 1 * ONE, 0);
    CHECK(mt_judge(item)->measured.place_count == 1U
          && mt_place_near(item, at_mm(20, 60), 200 * UM), "the place of the track");
    CHECK(mt_note_has(item, "1 track connects to no pad."), "the note");
}

static void add_shape(const char *name, double left, double right, const char *net)
{
    mt_add("(gr_line (start %.3f 60) (end %.3f 60) (stroke (width 0.3) (type solid))"
           " (layer \"F.Cu\")%s%s%s (uuid %s))\n", left, right, net != NULL ? " (net \"" : "",
           net != NULL ? net : "", net != NULL ? "\")" : "", name);
}

/* Shapes on copper, with and without a net. */
static void test_loose_shapes(void)
{
    mt_board();
    route_board(true);
    add_shape("one", 10.0, 20.0, NULL);
    add_shape("two", 19.0, 30.0, NULL);
    add_shape("three", 40.0, 45.0, "SIG");
    CHECK(mt_open(), "open");
    const uint32_t item = loose_rule();
    mt_expect(item, CP_OBL_FAIL, 3 * ONE, 0);
    CHECK(mt_note_has(item, "3 copper shapes connect to no pad."), "the note");
    mt_again();
    route_board(true);
    /* The pad R3.1 of the net C is from 8.8 to 9.6 mm, so it holds both shapes. */
    mt_two_pads("R3", "0", at_mm(10, 60), 0, "C", "D");
    add_shape("one", 9.0, 9.5, NULL);
    add_shape("two", 9.4, 9.9, NULL);
    CHECK(mt_open(), "open with a pad on the shapes");
    mt_expect(item, CP_OBL_PASS, 0, 0);
    CHECK(mt_judge(item)->measured.examined == 4U, "two tracks and two shapes");
}

/* The line of a net tie is a shape without a net between two pads of a footprint. */
static void test_net_tie(void)
{
    mt_board();
    route_board(true);
    mt_add("(footprint \"T:NetTie\" (layer \"F.Cu\") (uuid NT1) (at 40 40)\n"
           "(property \"Reference\" \"NT1\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(net_tie_pad_groups \"1,2\")\n"
           "(fp_poly (pts (xy -0.5 -0.25) (xy 0.5 -0.25) (xy 0.5 0.25) (xy -0.5 0.25))\n"
           " (stroke (width 0) (type solid)) (fill solid) (layer \"F.Cu\") (uuid tie))\n"
           "(pad \"1\" smd circle (at -0.5 0) (size 0.5 0.5) (layers \"F.Cu\") (net \"GND\")"
           " (uuid NT1_1))\n"
           "(pad \"2\" smd circle (at 0.5 0) (size 0.5 0.5) (layers \"F.Cu\") (net \"AGND\")"
           " (uuid NT1_2)))\n");
    CHECK(mt_open(), "open");
    mt_expect(loose_rule(), CP_OBL_PASS, 0, 0);
}

/* A fiducial without a net and a free pad are no loose copper. A shape in a drawing layer
 * and a track without a net are different cases. */
static void test_without_net(void)
{
    mt_board();
    mt_two_pads("R1", "10k", at_mm(10, 10), 0, "A", "SIG");
    mt_add("(footprint \"T:Fid\" (layer \"F.Cu\") (uuid FID1) (at 40 40)\n"
           "(property \"Reference\" \"FID1\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"\" smd circle (at 0 0) (size 1 1) (layers \"F.Cu\") (uuid FID1_1)))\n");
    CHECK(mt_open(), "open");
    const uint32_t item = loose_rule();
    mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NOTHING_EXAMINED);
    mt_again();
    mt_add("(segment (start 10 20) (end 20 20) (width 0.2) (layer \"F.Cu\") (uuid free))\n");
    mt_add("(via (at 20 20) (size 0.6) (drill 0.3) (layers \"F.Cu\" \"B.Cu\") (uuid freevia))\n");
    CHECK(mt_open(), "open with a track without a net");
    mt_expect(item, CP_OBL_FAIL, 2 * ONE, 0);
    CHECK(mt_note_has(item, "1 track and 1 via connect to no pad."), "the note");
    /* A track of a net that ends on it holds both. */
    mt_again();
    mt_two_pads("R1", "10k", at_mm(10, 10), 0, "A", "SIG");
    mt_track("F.Cu", (CpBoardPoint){9200 * UM, 10 * MM}, at_mm(9, 20), 200 * UM, "A");
    mt_track("F.Cu", at_mm(9, 20), at_mm(10, 20), 200 * UM, "A");
    mt_add("(segment (start 10 20) (end 20 20) (width 0.2) (layer \"F.Cu\") (uuid free))\n");
    mt_add("(via (at 20 20) (size 0.6) (drill 0.3) (layers \"F.Cu\" \"B.Cu\") (uuid freevia))\n");
    CHECK(mt_open(), "open with a track with a net");
    mt_expect(item, CP_OBL_PASS, 0, 0);
}

/* A track that ends 0.5 um before the pad does not touch it. In the second board, it goes 5 um into
 * the pad, and a pad without a net holds a track without a net. */
static void test_nearly_touching(void)
{
    mt_board();
    mt_two_pads("R2", "10k", at_mm(50, 10), 0, "SIG", "B");
    /* The pad has a corner at 48.8 mm, 9.55 mm. The round end of the track has a radius of 0.1 mm,
     * and its middle is 0.1005 mm from the corner. */
    mt_track("F.Cu", (CpBoardPoint){30 * MM, 9478936}, (CpBoardPoint){48728936, 9478936}, 200 * UM,
             "SIG");
    CHECK(mt_open(), "open");
    const uint32_t item = loose_rule();
    mt_expect(item, CP_OBL_FAIL, ONE, 0);
    mt_again();
    mt_two_pads("R2", "10k", at_mm(50, 10), 0, "SIG", "B");
    mt_track("F.Cu", at_mm(30, 10), (CpBoardPoint){48705 * UM, 10 * MM}, 200 * UM, "SIG");
    mt_add("(footprint \"T:Fid\" (layer \"F.Cu\") (uuid FID1) (at 40 40)\n"
           "(property \"Reference\" \"FID1\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"\" smd circle (at 0 0) (size 1 1) (layers \"F.Cu\") (uuid FID1_1)))\n");
    mt_add("(segment (start 40 40) (end 45 40) (width 0.2) (layer \"F.Cu\") (uuid free))\n");
    CHECK(mt_open(), "open with tracks that touch the pads");
    mt_expect(item, CP_OBL_PASS, 0, 0);
}

/* Two objects on different layers do not touch without a via. */
static void test_layers_apart(void)
{
    mt_board();
    route_board(true);
    mt_track("B.Cu", at_mm(20, 10), at_mm(20, 30), 200 * UM, "SIG");
    CHECK(mt_open(), "open");
    const uint32_t item = loose_rule();
    mt_expect(item, CP_OBL_FAIL, 1 * ONE, 0);
    mt_again();
    route_board(true);
    mt_track("B.Cu", at_mm(20, 10), at_mm(20, 30), 200 * UM, "SIG");
    mt_add("(via blind (at 20 10) (size 0.6) (drill 0.3) (layers \"F.Cu\" \"In1.Cu\")"
           " (net \"SIG\") (uuid V1))\n");
    CHECK(mt_open(), "open with a blind via");
    mt_expect(item, CP_OBL_FAIL, 1 * ONE, 0);
    mt_again();
    route_board(true);
    mt_track("B.Cu", at_mm(20, 10), at_mm(20, 30), 200 * UM, "SIG");
    mt_via("V1", at_mm(20, 10), "SIG");
    CHECK(mt_open(), "open with a through via");
    mt_expect(item, CP_OBL_PASS, 0, 0);
}

static void test_unconnected(void)
{
    test_loose_tracks();
    test_open_end();
    test_loose_area();
    test_area_of_polygons();
    test_unfilled();
    test_loose_unfilled();
    test_loose_shapes();
    test_net_tie();
    test_without_net();
    test_layers_apart();
    test_nearly_touching();
}

/* ---- Areas of a ground plane ---------------------------------------------------------- */

static uint32_t splits_rule(const char *grounds)
{
    return mt_obligation(CP_OBL_RETURN_GROUND_SPLITS, grounds, -1, 0);
}

/* A plane layer with two areas of GND: 39 x 78 mm and 57 x 78 mm. */
static void split_board(void)
{
    static const CpBoardBox gap = {{40 * MM, MM}, {42 * MM, 79 * MM}};
    mt_two_pads("R1", "10k", at_mm(10, 10), 0, "GND", "SIG");
    mt_plane("GND", "In1.Cu", most, &gap, 1U);
    mt_via("V1", at_mm(20, 30), "GND");
    mt_via("V2", at_mm(60, 30), "GND");
}

static void test_split_plane(void)
{
    mt_board();
    split_board();
    CHECK(mt_open(), "open");
    const uint32_t item = splits_rule("R:=GND");
    mt_expect(item, CP_OBL_FAIL, ONE, 0);
    CHECK(mt_note_has(item, "In1.Cu has 2 areas of ground that do not connect: 2 of GND."),
          "the note");
    const CpOblResult *result = mt_judge(item);
    CHECK(result->measured.place_count == 1U && result->measured.places[0].x > 1 * MM
          && result->measured.places[0].x < 40 * MM, "a place in the smaller area");
    mt_again();
    split_board();
    mt_plane("GND", "In2.Cu", most, NULL, 0U);
    CHECK(mt_open(), "open with a second plane that connects both areas");
    mt_expect(item, CP_OBL_PASS, 0, 0);
}

/* Two nets are never one area, also if they have a net tie. */
static void test_two_grounds(void)
{
    static const CpBoardBox left = {{MM, MM}, {40 * MM, 79 * MM}};
    static const CpBoardBox right = {{41 * MM, MM}, {99 * MM, 79 * MM}};
    mt_board();
    mt_two_pads("R1", "0", at_mm(10, 10), 0, "GND", "AGND");
    mt_plane("AGND", "In1.Cu", left, NULL, 0U);
    mt_plane("GND", "In1.Cu", right, NULL, 0U);
    mt_plane("GND", "In2.Cu", most, NULL, 0U);
    CHECK(mt_open(), "open");
    const uint32_t both = splits_rule("R:=GND R:=AGND");
    mt_expect(both, CP_OBL_FAIL, ONE, 0);
    CHECK(mt_note_has(both, "In1.Cu has 2 areas of ground that do not connect: 1 of GND, 1 of "
                            "AGND."), "the note has both nets");
    const uint32_t one = splits_rule("R:=GND");
    mt_expect(one, CP_OBL_PASS, 0, 0);
}

/* The layer with the most areas counts. Three areas on B.Cu, and only one has a via. */
static void test_worst_layer_of_ground(void)
{
    static const CpBoardBox gaps[2] = {{{40 * MM, MM}, {42 * MM, 79 * MM}},
                                       {{50 * MM, MM}, {52 * MM, 79 * MM}}};
    mt_board();
    mt_two_pads("R1", "10k", at_mm(10, 10), 0, "GND", "SIG");
    mt_plane("GND", "In1.Cu", most, NULL, 0U);
    mt_plane("GND", "B.Cu", most, gaps, 2U);
    mt_via("V1", at_mm(70, 30), "GND");
    CHECK(mt_open(), "open");
    const uint32_t item = splits_rule("R:=GND");
    mt_expect(item, CP_OBL_FAIL, 2 * ONE, 0);
    const CpOblResult *result = mt_judge(item);
    CHECK(result->measured.place_count == 2U && result->measured.places[0].x < 40 * MM
          && result->measured.places[1].x > 42 * MM && result->measured.places[1].x < 50 * MM,
          "the larger area is first");
}

static void test_no_ground_plane(void)
{
    static const CpBoardBox small = {{MM, MM}, {20 * MM, 79 * MM}};
    mt_board();
    mt_two_pads("R1", "10k", at_mm(10, 10), 0, "GND", "SIG");
    mt_plane("GND", "In1.Cu", small, NULL, 0U);
    CHECK(mt_open(), "open with GND on 18 % of the board");
    const uint32_t item = splits_rule("R:=GND");
    mt_expect_reason(item, CP_OBL_FAIL, CP_OBL_REASON_ABSENT);
    CHECK(mt_note_has(item, "No layer has a ground plane."), "the note");
    mt_expect_reason(splits_rule("R:=NONE"), CP_OBL_NOT_CHECKED, CP_OBL_REASON_OBJECT_MISSING);
    mt_again_without_edge();
    mt_two_pads("R1", "10k", at_mm(10, 10), 0, "GND", "SIG");
    mt_plane("GND", "In1.Cu", most, NULL, 0U);
    CHECK(mt_open(), "open without an edge");
    mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NOTHING_EXAMINED);
    CHECK(mt_note_has(item, "The board has no edge"), "the note says why");
}

/* An area can have more pieces, which vias connect. It has one place. */
/* A plane is filled copper of a zone. GND has vias and a trace, and only VDD has a plane. AGND has
 * the same, beside a plane of GND. */
static void test_ring_is_no_plane(void)
{
    const CpBoardBox holes[3] = {
        {{19500 * UM, 19500 * UM}, {20500 * UM, 20500 * UM}},
        {{39500 * UM, 19500 * UM}, {40500 * UM, 20500 * UM}},
        {{59500 * UM, 19500 * UM}, {60500 * UM, 20500 * UM}}};
    static const char *const nets[2] = {"GND", "AGND"};
    mt_board();
    const uint32_t item = splits_rule("R:=GND R:=AGND");
    for (int i = 0; i < 2; ++i) {
        mt_again();
        mt_two_pads("R1", "1", (CpBoardPoint){19200 * UM, 20 * MM}, 0, "SIG", nets[i]);
        mt_two_pads("R2", "1", (CpBoardPoint){60800 * UM, 20 * MM}, 0, nets[i], "SIG");
        mt_two_pads("R3", "1", at_mm(20, 60), 0, nets[1 - i], nets[1 - i]);
        mt_track("F.Cu", at_mm(20, 20), at_mm(60, 20), 200 * UM, nets[i]);
        for (int32_t k = 1; k <= 3; ++k) {
            const char name[3] = {'V', (char)('0' + k), '\0'};
            mt_via(name, at_mm(20 * k, 20), nets[i]);
        }
        mt_plane(i == 0 ? "VDD" : "GND", "In2.Cu", most, holes, 3U);
        CHECK(mt_open(), "open the board");
        if (i == 0) {
            mt_expect_reason(item, CP_OBL_FAIL, CP_OBL_REASON_ABSENT);
        } else {
            mt_expect(item, CP_OBL_PASS, 0, 0);
        }
    }
}

/* KiCad fills a zone on all its layers together. Here VDD with a higher priority takes all of
 * In2.Cu, so GND has no copper there, and the zone is complete. */
static void test_covered_layer(void)
{
    static const char *const area = "(pts (xy 1 1) (xy 99 1) (xy 99 79) (xy 1 79))";
    mt_board();
    const uint32_t item = splits_rule("R:=GND");
    for (int i = 0; i < 2; ++i) {
        mt_again();
        mt_two_pads("R1", "10k", at_mm(20, 20), 0, "GND", "VDD");
        mt_plane("VDD", "In2.Cu", most, NULL, 0U);
        mt_add("(zone (net \"GND\") (layers \"In1.Cu\" \"In2.Cu\") (uuid two) (hatch edge 0.5)\n"
               "(connect_pads (clearance 0.2)) (min_thickness 0.2) (fill %s(thermal_gap 0.3)\n"
               " (thermal_bridge_width 0.3))\n(polygon %s)\n", i == 0 ? "yes " : "", area);
        mt_add(i == 0 ? "(filled_polygon (layer \"In1.Cu\") %s))\n" : ") %.0s\n", area);
        CHECK(mt_open(), "open the board");
        if (i == 0) {
            mt_expect(item, CP_OBL_PASS, 0, 0);
        } else {
            CHECK(mt_judge(item)->state == CP_OBL_NOT_CHECKED, "a zone without a fill");
        }
    }
}

static void test_pieces(void)
{
    static const CpBoardBox gaps[2] = {{{40 * MM, MM}, {42 * MM, 79 * MM}},
                                       {{60 * MM, MM}, {62 * MM, 79 * MM}}};
    mt_board();
    mt_two_pads("R1", "10k", at_mm(10, 10), 0, "GND", "SIG");
    mt_plane("GND", "In1.Cu", most, gaps, 2U);
    mt_plane("GND", "In2.Cu", most, NULL, 0U);
    mt_via("V1", at_mm(20, 30), "GND");
    mt_via("V2", at_mm(50, 30), "GND");
    CHECK(mt_open(), "open");
    const uint32_t item = splits_rule("R:=GND");
    mt_expect(item, CP_OBL_FAIL, ONE, 0);
    CHECK(mt_judge(item)->measured.place_count == 1U
          && mt_judge(item)->measured.places[0].x > 62 * MM, "the piece without a via");
    mt_again();
    mt_two_pads("R1", "10k", at_mm(10, 10), 0, "GND", "SIG");
    mt_plane("GND", "In1.Cu", most, gaps, 1U);
    mt_plane("GND", "B.Cu", most, gaps, 1U);
    CHECK(mt_open(), "open with two layers that each have two areas");
    mt_expect(item, CP_OBL_FAIL, ONE, 0);
    CHECK(mt_note_has(item, "In1.Cu has 2 areas"), "the first layer");
}

/* The answer has eight places at most. */
static void test_many_areas(void)
{
    CpBoardBox gaps[10];
    for (int32_t i = 0; i < 10; ++i) {
        gaps[i] = (CpBoardBox){{(8 + 8 * i) * MM, MM}, {(9 + 8 * i) * MM, 79 * MM}};
    }
    mt_board();
    mt_two_pads("R1", "10k", at_mm(10, 10), 0, "GND", "SIG");
    mt_plane("GND", "In1.Cu", most, gaps, 8U);
    CHECK(mt_open(), "open with nine areas");
    const uint32_t item = splits_rule("R:=GND");
    mt_expect(item, CP_OBL_FAIL, 8 * ONE, 0);
    CHECK(mt_judge(item)->measured.place_count == 8U && !mt_judge(item)->measured.places_cut,
          "a place for each area");
    mt_again();
    mt_two_pads("R1", "10k", at_mm(10, 10), 0, "GND", "SIG");
    mt_plane("GND", "In1.Cu", most, gaps, 10U);
    CHECK(mt_open(), "open with eleven areas");
    mt_expect(item, CP_OBL_FAIL, 10 * ONE, 0);
    CHECK(mt_judge(item)->measured.place_count == 8U && mt_judge(item)->measured.places_cut,
          "there are more places");
    /* The first two areas are smaller than all others, so they have no place. */
    for (int32_t i = 0; i < 10; ++i) {
        const int32_t x = i < 2 ? 3 + 3 * i : 16 + 10 * (i - 2);
        gaps[i] = (CpBoardBox){{x * MM, MM}, {(x + 1) * MM, 79 * MM}};
    }
    mt_again();
    mt_two_pads("R1", "10k", at_mm(10, 10), 0, "GND", "SIG");
    mt_plane("GND", "In1.Cu", most, gaps, 10U);
    CHECK(mt_open(), "open with two narrow areas");
    mt_expect(item, CP_OBL_FAIL, 10 * ONE, 0);
    for (uint32_t i = 0U; i < 8U; ++i) {
        CHECK(mt_judge(item)->measured.places[i].x > 7 * MM, "a place in a large area");
    }
}

static void test_splits(void)
{
    test_pieces();
    test_ring_is_no_plane();
    test_covered_layer();
    test_many_areas();
    test_split_plane();
    test_two_grounds();
    test_worst_layer_of_ground();
    test_no_ground_plane();
}

/* ---- Ground vias at a layer change ------------------------------------------------------- */

static uint32_t missing_rule(void)
{
    return mt_obligation(CP_OBL_RETURN_MISSING_GROUND_VIA, "S:=SIG R:=GND", -1, 0);
}

static uint32_t near_rule(void)
{
    return mt_obligation(CP_OBL_RETURN_GROUND_VIA_DISTANCE, "S:=SIG R:=GND", -1, 2 * MM);
}

static CpBoardBox around(CpBoardPoint at, int32_t distance)
{
    const CpBoardBox box = {{at.x - distance, at.y - distance}, {at.x + distance, at.y + distance}};
    return box;
}

/* SIG goes from R1.2 on F.Cu to V1, on B.Cu to V2, and on F.Cu to R2.1. */
static void hop_trace(void)
{
    mt_two_pads("R1", "10k", at_mm(10, 30), 0, "GND", "SIG");
    mt_two_pads("R2", "10k", at_mm(80, 30), 0, "SIG", "GND");
    mt_track("F.Cu", (CpBoardPoint){10800 * UM, 30 * MM}, at_mm(30, 30), 200 * UM, "SIG");
    mt_via("V1", at_mm(30, 30), "SIG");
    mt_track("B.Cu", at_mm(30, 30), at_mm(60, 30), 200 * UM, "SIG");
    mt_via("V2", at_mm(60, 30), "SIG");
    mt_track("F.Cu", at_mm(60, 30), (CpBoardPoint){79200 * UM, 30 * MM}, 200 * UM, "SIG");
}

/* The plane of a net with the clearance holes of V1 and V2, and another hole. */
static void hop_plane(const char *net, const char *layer, const CpBoardBox *more)
{
    CpBoardBox holes[3] = {around(at_mm(30, 30), 500 * UM), around(at_mm(60, 30), 500 * UM)};
    if (more != NULL) {
        holes[2] = *more;
    }
    mt_plane(net, layer, most, holes, more != NULL ? 3U : 2U);
}

static void hop_board(void)
{
    hop_trace();
    hop_plane("GND", "In1.Cu", NULL);
    hop_plane("GND", "In2.Cu", NULL);
}

/* The number after this name in the edit with this number, or 0. */
static int32_t fix_number(uint32_t item, int edit, const char *name)
{
    const char *at = mt_fix(item);
    long value = 0;
    for (int i = 0; at != NULL && i <= edit; ++i) {
        at = strstr(i == 0 ? at : at + 1, "{\"edit\":\"create\",\"type\":\"via\"");
    }
    at = at != NULL ? strstr(at, name) : NULL;
    return at != NULL && sscanf(at + strlen(name), "%ld", &value) == 1 ? (int32_t)value : 0;
}

/* Put the vias of the fix into the text of the board. */
static int apply_vias(uint32_t item)
{
    int count = 0;
    CpBoardPoint at[2];
    for (int i = 0; i < 2; ++i) {
        at[i].x = fix_number(item, i, "\"x_nm\":");
        at[i].y = fix_number(item, i, "\"y_nm\":");
        count += at[i].x != 0 ? 1 : 0;
    }
    mt_again();
    hop_board();
    for (int i = 0; i < count; ++i) {
        mt_via(i == 0 ? "F1" : "F2", at[i], "GND");
    }
    return count;
}

static void test_no_via(void)
{
    mt_board();
    hop_board();
    CHECK(mt_open(), "open");
    const uint32_t missing = missing_rule();
    const uint32_t near = near_rule();
    mt_expect(missing, CP_OBL_FAIL, 2 * ONE, 0);
    CHECK(mt_note_has(missing, "At a via of SIG, the reference changes from GND on In1.Cu to GND "
                               "on In2.Cu, and no ground via connects these two areas. 2 layer "
                               "changes have no ground via."), "the note");
    CHECK(mt_place_near(missing, at_mm(30, 30), 0)
          && mt_judge(missing)->measured.place_count == 2U
          && mt_judge(missing)->measured.places[1].x == 60 * MM, "both vias");
    CHECK(mt_judge(missing)->measured.examined == 5U, "three tracks and two vias");
    mt_expect_reason(near, CP_OBL_FAIL, CP_OBL_REASON_ABSENT);
    CHECK(strstr(mt_fix(near), "\"net\":\"GND\"") != NULL
          && fix_number(near, 1, "\"size_nm\":") == 600 * UM
          && fix_number(near, 1, "\"drill_nm\":") == 300 * UM, "two vias with the same size");
    const int64_t after = mt_predicted(near);
    /* 0.8 mm from middle to middle is the smallest distance: 0.2 mm of clearance. */
    CHECK(after >= 200 * UM && after < 300 * UM, "the predicted distance");
    CHECK(mt_predicted(missing) == 0, "the predicted number");
    for (int i = 0; i < 2; ++i) {
        const int32_t y = fix_number(near, i, "\"y_nm\":") - 30 * MM;
        CHECK(y >= 600 * UM || y <= -600 * UM, "0.2 mm from the traces beside the via");
    }
    CHECK(apply_vias(near) == 2, "a via for each layer change");
    CHECK(mt_open(), "open with the fix");
    mt_expect(near, CP_OBL_PASS, after, 0);
    mt_expect(missing, CP_OBL_PASS, 0, 0);
    CHECK(mt_note_has(missing, ""), "no note");
}

/* One via near V1. It is on both planes, so it also counts for V2. */
static void test_far_via(void)
{
    mt_board();
    hop_board();
    mt_via("G1", at_mm(30, 32), "GND");
    CHECK(mt_open(), "open");
    const uint32_t near = near_rule();
    mt_expect(missing_rule(), CP_OBL_PASS, 0, 0);
    /* sqrt(30^2 + 2^2) - 0.6 mm. */
    mt_expect(near, CP_OBL_FAIL, 29466593, 2);
    CHECK(mt_note_has(near, "The nearest ground via that connects them is 29.466"), "the note");
    CHECK(mt_place_near(near, at_mm(60, 30), 0), "the place is V2");
    CHECK(mt_judge(near)->measured.error == 2, "the positions of the board are whole nanometres");
    CHECK(mt_predicted(near) == 1400 * UM, "V1 is then the farthest one");
    mt_again();
    hop_board();
    mt_via("G1", at_mm(30, 32), "GND");
    mt_via("G2", at_mm(60, 32), "GND");
    CHECK(mt_open(), "open with a via near V2");
    mt_expect(near, CP_OBL_PASS, 1400 * UM, 2);
    mt_again();
    hop_board();
    mt_via("G1", at_mm(30, 32), "GND");
    mt_via("G2", at_mm(60, 34), "GND");
    CHECK(mt_open(), "open after a move of G2");
    mt_expect(near, CP_OBL_FAIL, 3400 * UM, 2);
}

/* Without the second plane, both sides of the trace have In1 as the nearest plane. */
static void test_one_plane(void)
{
    mt_board();
    hop_trace();
    hop_plane("GND", "In1.Cu", NULL);
    CHECK(mt_open(), "open");
    mt_expect(missing_rule(), CP_OBL_PASS, 0, 0);
    const uint32_t near = near_rule();
    CHECK(mt_judge(near)->state == CP_OBL_PASS && mt_answer(near)->value.none_found,
          "nothing to measure");
    CHECK(mt_note_has(near, "The trace has no layer change to another reference plane."),
          "the note");
}

/* The plane of the other side is a supply. */
static void test_supply_plane(void)
{
    mt_board();
    hop_trace();
    hop_plane("GND", "In1.Cu", NULL);
    hop_plane("VDD", "In2.Cu", NULL);
    mt_via("G1", at_mm(30, 32), "GND");
    CHECK(mt_open(), "open");
    const uint32_t missing = missing_rule();
    mt_expect(missing, CP_OBL_FAIL, 2 * ONE, 0);
    CHECK(mt_note_has(missing, "from GND on In1.Cu to VDD on In2.Cu. A ground via cannot connect "
                               "two nets."), "the note");
    CHECK(mt_fix(missing)[0] == '\0', "no via can help");
    mt_expect_reason(near_rule(), CP_OBL_FAIL, CP_OBL_REASON_ABSENT);
}

/* V1 is above an island of In2: a frame of 0.5 mm without copper around 20..40 mm. */
static void test_island(void)
{
    static const CpBoardBox main_area = {{45 * MM, MM}, {99 * MM, 79 * MM}};
    static const CpBoardBox island = {{20 * MM, 20 * MM}, {44 * MM, 40 * MM}};
    const CpBoardBox one = around(at_mm(30, 30), 500 * UM);
    const CpBoardBox two = around(at_mm(60, 30), 500 * UM);
    mt_board();
    hop_trace();
    hop_plane("GND", "In1.Cu", NULL);
    mt_plane("GND", "In2.Cu", main_area, &two, 1U);
    mt_plane("GND", "In2.Cu", island, &one, 1U);
    mt_via("G1", at_mm(50, 30), "GND");
    CHECK(mt_open(), "open");
    const uint32_t missing = missing_rule();
    mt_expect(missing, CP_OBL_FAIL, ONE, 0);
    CHECK(mt_place_near(missing, at_mm(30, 30), 0), "G1 is not on the island");
    mt_again();
    hop_trace();
    hop_plane("GND", "In1.Cu", NULL);
    mt_plane("GND", "In2.Cu", main_area, &two, 1U);
    mt_plane("GND", "In2.Cu", island, &one, 1U);
    mt_via("G1", at_mm(50, 30), "GND");
    mt_via("G2", at_mm(40, 30), "GND");
    CHECK(mt_open(), "open with a via on the island");
    mt_expect(missing, CP_OBL_PASS, 0, 0);
    /* V1 to G2 is 10 - 0.6 mm, and V2 to G1 too. */
    mt_expect(near_rule(), CP_OBL_FAIL, 9400 * UM, 2);
}

/* A blind via that ends at In1 does not connect the two planes. */
static void test_blind_via(void)
{
    mt_board();
    hop_board();
    mt_add("(via blind (at 30 32) (size 0.6) (drill 0.3) (layers \"F.Cu\" \"In1.Cu\")"
           " (net \"GND\") (uuid G1))\n");
    CHECK(mt_open(), "open");
    mt_expect(missing_rule(), CP_OBL_FAIL, 2 * ONE, 0);
}

/* The hole of V1 in In1 is a part of a slot, but the trace leaves the slot. */
static void test_via_in_slot(void)
{
    const CpBoardBox slot = {{29 * MM, 29500 * UM}, {31 * MM, 33 * MM}};
    mt_board();
    hop_trace();
    hop_plane("GND", "In1.Cu", &slot);
    hop_plane("GND", "In2.Cu", NULL);
    CHECK(mt_open(), "open");
    mt_expect(missing_rule(), CP_OBL_FAIL, 2 * ONE, 0);
}

/* B.Cu has no plane at V1, because the opening of In2 is very large. */
static void test_side_without_plane(void)
{
    const CpBoardBox large = {{20 * MM, 20 * MM}, {45 * MM, 40 * MM}};
    const CpBoardBox two = around(at_mm(60, 30), 500 * UM);
    const CpBoardBox holes[2] = {large, two};
    mt_board();
    hop_trace();
    hop_plane("GND", "In1.Cu", NULL);
    mt_plane("GND", "In2.Cu", most, holes, 2U);
    CHECK(mt_open(), "open");
    const uint32_t missing = missing_rule();
    mt_expect(missing, CP_OBL_FAIL, ONE, 0);
    CHECK(mt_place_near(missing, at_mm(60, 30), 0), "V2");
    CHECK(mt_note_has(missing, "At 1 layer change, the trace has no plane for more than 4 mm"),
          "the note");
}

/* A pad with a plated hole and tracks on both sides also changes the layer. */
static void test_pad_as_via(void)
{
    static const CpBoardBox hole = {{29 * MM, 29 * MM}, {31 * MM, 31 * MM}};
    mt_board();
    mt_two_pads("R1", "10k", at_mm(10, 30), 0, "GND", "SIG");
    mt_track("F.Cu", (CpBoardPoint){10800 * UM, 30 * MM}, at_mm(30, 30), 200 * UM, "SIG");
    mt_track("B.Cu", at_mm(30, 30), at_mm(60, 30), 200 * UM, "SIG");
    mt_add("(footprint \"T:J\" (layer \"F.Cu\") (uuid J1) (at 30 30)\n"
           "(property \"Reference\" \"J1\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"1\" thru_hole circle (at 0 0) (size 1.6 1.6) (drill 1) (layers \"*.Cu\")"
           " (net \"SIG\") (uuid J1_1)))\n");
    mt_plane("GND", "In1.Cu", most, &hole, 1U);
    mt_plane("GND", "In2.Cu", most, &hole, 1U);
    mt_via("G1", at_mm(30, 35), "GND");
    CHECK(mt_open(), "open");
    const uint32_t near = near_rule();
    /* 5 - 0.8 - 0.3 mm. */
    mt_expect(near, CP_OBL_FAIL, 3900 * UM, 2);
    CHECK(mt_note_has(near, "At J1.1, the reference changes"), "the note");
    CHECK(mt_judge(near)->measured.examined == 3U, "two tracks and the pad");
}

/* A board with this number of inner layers, and 0.2 mm between all layers. */
static void equal_layers(int inner)
{
    mt_again_empty();
    mt_add("(kicad_pcb (version 20260206) (generator \"pcbnew\") (generator_version \"10.0\")\n"
           "(general (thickness 1.6))\n(layers (0 \"F.Cu\" signal)");
    for (int i = 1; i <= inner; ++i) {
        mt_add(" (%d \"In%d.Cu\" signal)", 2 + 2 * i, i);
    }
    mt_add(" (2 \"B.Cu\" signal) (25 \"Edge.Cuts\" user) (31 \"F.CrtYd\" user))\n(setup (stackup\n"
           "(layer \"F.Cu\" (type \"copper\") (thickness 0.035))\n");
    for (int i = 1; i <= inner + 1; ++i) {
        char name[16] = "B";
        if (i <= inner) {
            (void)snprintf(name, sizeof name, "In%d", i);
        }
        mt_add("(layer \"dielectric %d\" (type \"core\") (thickness 0.2) (epsilon_r 4.4))\n"
               "(layer \"%s.Cu\" (type \"copper\") (thickness 0.035))\n", i, name);
    }
    mt_add("))\n(gr_rect (start 0 0) (end 100 80) (stroke (width 0.1) (type solid)) (fill no)\n"
           " (layer \"Edge.Cuts\") (uuid edge))\n");
}

/* On In2.Cu, the planes above and below the trace are both its reference. */
static void test_two_references(void)
{
    mt_board();
    for (int i = 0; i < 2; ++i) {
        equal_layers(2);
        mt_two_pads("R1", "10k", at_mm(10, 30), 0, "GND", "SIG");
        mt_track("F.Cu", (CpBoardPoint){10800 * UM, 30 * MM}, at_mm(30, 30), 200 * UM, "SIG");
        mt_via("V1", at_mm(30, 30), "SIG");
        mt_track("In2.Cu", at_mm(30, 30), at_mm(60, 30), 200 * UM, "SIG");
        hop_plane("GND", "In1.Cu", NULL);
        hop_plane("GND", "B.Cu", NULL);
        if (i == 1) {
            mt_via("G1", at_mm(30, 32), "GND");
        }
        CHECK(mt_open(), "open");
        const uint32_t near = near_rule();
        if (i == 0) {
            mt_expect_reason(near, CP_OBL_FAIL, CP_OBL_REASON_ABSENT);
            CHECK(mt_note_has(near, "from GND on In1.Cu to GND on B.Cu"), "the note");
        } else {
            mt_expect(near, CP_OBL_PASS, 1400 * UM, 2);
        }
    }
}

/* The trace leaves the via on three layers. A blind via near it connects only two of the three
 * planes, so the via that connects all of them counts. */
static void test_three_planes(void)
{
    mt_board();
    equal_layers(4);
    mt_two_pads("R1", "10k", at_mm(10, 30), 0, "GND", "SIG");
    mt_track("F.Cu", (CpBoardPoint){10800 * UM, 30 * MM}, at_mm(30, 30), 200 * UM, "SIG");
    mt_via("V1", at_mm(30, 30), "SIG");
    mt_track("In2.Cu", at_mm(30, 30), at_mm(50, 30), 200 * UM, "SIG");
    mt_track("In4.Cu", at_mm(30, 30), at_mm(50, 30), 200 * UM, "SIG");
    hop_plane("GND", "In1.Cu", NULL);
    hop_plane("GND", "In3.Cu", NULL);
    hop_plane("GND", "B.Cu", NULL);
    mt_add("(via blind (at 30 32) (size 0.6) (drill 0.3) (layers \"F.Cu\" \"In3.Cu\")"
           " (net \"GND\") (uuid G1))\n");
    mt_via("G2", at_mm(30, 35), "GND");
    CHECK(mt_open(), "open");
    mt_expect(near_rule(), CP_OBL_FAIL, 4400 * UM, 2);
}

/* The island beneath V1 has a radius of 2 mm. The area at the via counts, and not the areas
 * that the trace reaches later. */
static void test_small_island(void)
{
    const CpBoardBox holes[2] = {around(at_mm(30, 30), 3 * MM), around(at_mm(60, 30), 500 * UM)};
    const CpBoardBox one = around(at_mm(30, 30), 500 * UM);
    mt_board();
    hop_trace();
    hop_plane("GND", "In1.Cu", NULL);
    mt_plane("GND", "In2.Cu", most, holes, 2U);
    mt_plane("GND", "In2.Cu", around(at_mm(30, 30), 2 * MM), &one, 1U);
    mt_via("G1", at_mm(60, 32), "GND");
    mt_via("G2", (CpBoardPoint){31200 * UM, 31200 * UM}, "GND");
    CHECK(mt_open(), "open");
    /* V1 to G2 is sqrt(1.2^2 + 1.2^2) - 0.6 = 1.097 mm, and V2 to G1 is 1.4 mm. */
    mt_expect(near_rule(), CP_OBL_PASS, 1400 * UM, 2);
}

/* V1 is above an island on each plane. G1 connects these two islands, but not to a plane, so it is
 * no ground via. */
static void test_two_islands(void)
{
    const CpBoardBox holes[2] = {around(at_mm(30, 30), 5 * MM), around(at_mm(60, 30), 500 * UM)};
    const CpBoardBox one = around(at_mm(30, 30), 500 * UM);
    mt_board();
    hop_trace();
    for (int i = 1; i <= 2; ++i) {
        const char *layer = i == 1 ? "In1.Cu" : "In2.Cu";
        mt_plane("GND", layer, most, holes, 2U);
        mt_plane("GND", layer, around(at_mm(30, 30), 4 * MM), &one, 1U);
    }
    mt_via("G1", at_mm(30, 32), "GND");
    mt_via("G2", at_mm(60, 32), "GND");
    CHECK(mt_open(), "open");
    const uint32_t missing = missing_rule();
    mt_expect(missing, CP_OBL_FAIL, ONE, 0);
    CHECK(mt_place_near(missing, at_mm(30, 30), 0), "the layer change above the islands");
}

/* V1 is in the pad of R1. The plane has a slot there, and the track leaves it. */
static void test_via_in_pad(void)
{
    const CpBoardPoint at = {10800 * UM, 30 * MM};
    const CpBoardBox slot = {{10300 * UM, 29500 * UM}, {11300 * UM, 34 * MM}};
    const CpBoardBox hole = around(at, 500 * UM);
    mt_board();
    mt_two_pads("R1", "10k", at_mm(10, 30), 0, "GND", "SIG");
    mt_track("F.Cu", at, at_mm(40, 30), 200 * UM, "SIG");
    mt_via("V1", at, "SIG");
    mt_track("B.Cu", at, at_mm(40, 30), 200 * UM, "SIG");
    mt_plane("GND", "In1.Cu", most, &slot, 1U);
    mt_plane("GND", "In2.Cu", most, &hole, 1U);
    CHECK(mt_open(), "open");
    mt_expect(missing_rule(), CP_OBL_FAIL, ONE, 0);
}

/* The trace goes from one area of In1 to the other one, and there is no other plane. */
static void test_two_areas(void)
{
    const CpBoardBox gap = {{29500 * UM, MM}, {30500 * UM, 79 * MM}};
    mt_board();
    hop_trace();
    mt_plane("GND", "In1.Cu", most, &gap, 1U);
    CHECK(mt_open(), "open");
    const uint32_t missing = missing_rule();
    mt_expect(missing, CP_OBL_FAIL, ONE, 0);
    CHECK(mt_note_has(missing, "changes from GND on In1.Cu to another area of GND on In1.Cu, and "
                               "no ground via connects these two areas."), "the note");
    CHECK(mt_fix(missing)[0] == '\0', "one via cannot be on both areas");
}

/* The vias of a pair have one common hole. It is no slot for this pair, also if the tracks at the
 * via are very short. */
static void test_hop_of_pair(void)
{
    const CpBoardBox holes[3] = {around(at_mm(30, 30), 500 * UM), around(at_mm(60, 30), 500 * UM),
                                 around((CpBoardPoint){30 * MM, 30800 * UM}, 500 * UM)};
    const CpBoardPoint left = {29700 * UM, 30 * MM};
    const CpBoardPoint right = {30300 * UM, 30 * MM};
    mt_board();
    mt_two_pads("R1", "10k", at_mm(10, 30), 0, "GND", "SIG");
    mt_track("F.Cu", (CpBoardPoint){10800 * UM, 30 * MM}, left, 200 * UM, "SIG");
    mt_track("F.Cu", left, at_mm(30, 30), 200 * UM, "SIG");
    mt_via("V1", at_mm(30, 30), "SIG");
    mt_via("V2", (CpBoardPoint){30 * MM, 30800 * UM}, "SIG_N");
    mt_track("B.Cu", at_mm(30, 30), right, 200 * UM, "SIG");
    mt_track("B.Cu", right, at_mm(60, 30), 200 * UM, "SIG");
    mt_plane("GND", "In1.Cu", most, holes, 3U);
    mt_plane("GND", "In2.Cu", most, holes, 3U);
    CHECK(mt_open(), "open");
    const uint32_t pair = mt_obligation(CP_OBL_RETURN_MISSING_GROUND_VIA,
                                        "S:=SIG S:=SIG_N R:=GND", -1, 0);
    mt_expect(pair, CP_OBL_FAIL, ONE, 0);
}

/* An area of the net of the trace is no reference for it. */
static void test_own_area(void)
{
    const CpBoardBox holes[2] = {around(at_mm(30, 30), 5 * MM), around(at_mm(60, 30), 500 * UM)};
    mt_board();
    hop_trace();
    hop_plane("GND", "In1.Cu", NULL);
    mt_plane("GND", "In2.Cu", most, holes, 2U);
    mt_plane("SIG", "In2.Cu", around(at_mm(30, 30), 4500 * UM), NULL, 0U);
    CHECK(mt_open(), "open");
    const uint32_t missing = missing_rule();
    mt_expect(missing, CP_OBL_FAIL, ONE, 0);
    CHECK(mt_place_near(missing, at_mm(60, 30), 0), "only V2 has two references");
}

/* A via helps V1, but V2 has a supply on the other side. In1 or In2 can also have a hole near V1
 * that is too near for a new via at one place. */
static void test_fix_of_one(void)
{
    const CpBoardBox left[2] = {around(at_mm(30, 30), 500 * UM),
                                {{29 * MM, 31050 * UM}, {31 * MM, 33 * MM}}};
    const CpBoardBox right = around(at_mm(60, 30), 500 * UM);
    mt_board();
    mt_two_pads("R9", "10k", at_mm(10, 60), 0, "A", "B");
    hop_trace();
    hop_plane("GND", "In1.Cu", NULL);
    mt_plane("GND", "In2.Cu", (CpBoardBox){{MM, MM}, {45 * MM, 79 * MM}}, left, 2U);
    mt_plane("VDD", "In2.Cu", (CpBoardBox){{46 * MM, MM}, {99 * MM, 79 * MM}}, &right, 1U);
    CHECK(mt_open(), "open");
    const uint32_t missing = missing_rule();
    mt_expect(missing, CP_OBL_FAIL, 2 * ONE, 0);
    CHECK(mt_predicted(missing) == ONE, "one layer change stays");
    const int32_t x = fix_number(missing, 0, "\"x_nm\":") - 30 * MM;
    const int32_t y = fix_number(missing, 0, "\"y_nm\":") - 30 * MM;
    CHECK(x > -2 * MM && x < 2 * MM && y < 0, "all of the via is on both planes");
    mt_expect_reason(near_rule(), CP_OBL_FAIL, CP_OBL_REASON_ABSENT);
    CHECK(mt_fix(near_rule())[0] == '\0', "the distance stays without a value");
}

/* Both planes have a split at x = 40.5 mm. V1 is above the smaller areas, and a via that connects
 * only these is no ground via. V2 has a ground via. */
static void test_fix_on_islands(void)
{
    const CpBoardBox one = around(at_mm(30, 30), 500 * UM);
    const CpBoardBox two = around(at_mm(60, 30), 500 * UM);
    mt_board();
    hop_trace();
    for (int i = 0; i < 2; ++i) {
        const char *layer = i == 0 ? "In1.Cu" : "In2.Cu";
        mt_plane("GND", layer, (CpBoardBox){{MM, MM}, {40 * MM, 79 * MM}}, &one, 1U);
        mt_plane("GND", layer, (CpBoardBox){{41 * MM, MM}, {99 * MM, 79 * MM}}, &two, 1U);
    }
    mt_via("G2", at_mm(60, 32), "GND");
    CHECK(mt_open(), "open");
    const uint32_t missing = missing_rule();
    mt_expect(missing, CP_OBL_FAIL, ONE, 0);
    CHECK(mt_fix(missing)[0] == '\0', "a via on the islands does not help");
    CHECK(mt_fix(near_rule())[0] == '\0', "also not for the distance");
}

/* In1.Cu has a split beside V1. The new via must be on the side of V1. */
static void test_fix_beside_split(void)
{
    const CpBoardPoint place = at_mm(30, 30);
    const CpBoardBox hole = around(place, 360 * UM);
    mt_board();
    mt_track("F.Cu", at_mm(30, 10), place, 200 * UM, "SIG");
    mt_via("V1", place, "SIG");
    mt_track("B.Cu", place, at_mm(30, 10), 200 * UM, "SIG");
    mt_plane("GND", "In1.Cu", (CpBoardBox){{MM, MM}, {30400 * UM, 79 * MM}}, &hole, 1U);
    mt_plane("GND", "In1.Cu", (CpBoardBox){{30410 * UM, MM}, {99 * MM, 79 * MM}}, NULL, 0U);
    mt_plane("GND", "In2.Cu", most, &hole, 1U);
    CHECK(mt_open(), "open");
    const uint32_t missing = missing_rule();
    mt_expect(missing, CP_OBL_FAIL, ONE, 0);
    const int32_t x = fix_number(missing, 0, "\"x_nm\":");
    CHECK(x != 0 && x <= 30100 * UM, "the via is on the side of V1");
    CHECK(mt_open_fixed(missing), "the edit is valid");
    mt_expect(missing, CP_OBL_PASS, 0, 0);
}

/* The planes have openings of 6 mm around V1 and V2, each with another via. The area at a layer
 * change is then that at the nearest place of the trace above the plane, but not farther than
 * 4 mm. */
static void test_hop_in_wide_hole(void)
{
    mt_board();
    const uint32_t missing = missing_rule();
    for (int32_t i = 0; i < 2; ++i) {
        const int32_t half = (3 + 2 * i) * MM;
        const CpBoardBox holes[2] = {around(at_mm(30, 30), half), around(at_mm(60, 30), half)};
        mt_again();
        hop_trace();
        mt_via("N1", at_mm(30, 32), "N");
        mt_via("N2", at_mm(60, 32), "N");
        mt_plane("GND", "In1.Cu", most, holes, 2U);
        mt_plane("GND", "In2.Cu", most, holes, 2U);
        CHECK(mt_open(), "open");
        if (i == 0) {
            mt_expect(missing, CP_OBL_FAIL, 2 * ONE, 0);
        } else {
            CHECK(mt_note_has(missing, "2 layer changes"), "there is no plane near the vias");
        }
    }
}

/* Two layer changes beside each other. Other copper around V2 leaves only the side of V1 free, and
 * the new via for V1 is there too. The two new vias keep their distance. */
static void two_changes(CpBoardPoint one, CpBoardPoint two)
{
    const CpBoardPoint places[2] = {one, two};
    const CpBoardBox holes[2] = {around(one, 360 * UM), around(two, 360 * UM)};
    const CpBoardPoint corner = {two.x + 800 * UM, two.y + 800 * UM};
    static const char *const nets[2] = {"SIG", "SIH"};
    for (int k = 0; k < 2; ++k) {
        const CpBoardPoint start = {places[k].x, 10800 * UM};
        mt_track("F.Cu", start, places[k], 200 * UM, nets[k]);
        mt_via(k == 0 ? "V1" : "V2", places[k], nets[k]);
        mt_track("B.Cu", places[k], start, 200 * UM, nets[k]);
    }
    mt_track("F.Cu", (CpBoardPoint){two.x - 200 * UM, corner.y}, corner, 200 * UM, "D1");
    mt_track("F.Cu", corner, (CpBoardPoint){corner.x, two.y - 2 * MM}, 200 * UM, "D1");
    mt_plane("GND", "In1.Cu", most, holes, 2U);
    mt_plane("GND", "In2.Cu", most, holes, 2U);
}

static void test_fix_with_two_vias(void)
{
    int fixes = 0;
    mt_board();
    const uint32_t near = mt_obligation(CP_OBL_RETURN_GROUND_VIA_DISTANCE, "S:=SIG S:=SIH R:=GND",
                                        -1, 350 * UM);
    for (int32_t i = 0; i < 8; ++i) {
        mt_again();
        two_changes(at_mm(30, 30), (CpBoardPoint){31850 * UM + 100 * UM * i, 30 * MM});
        CHECK(mt_open(), "open");
        mt_expect_reason(near, CP_OBL_FAIL, CP_OBL_REASON_ABSENT);
        if (mt_fix(near)[0] == '\0') {
            continue;
        }
        const double x = fix_number(near, 1, "\"x_nm\":") - fix_number(near, 0, "\"x_nm\":");
        const double y = fix_number(near, 1, "\"y_nm\":") - fix_number(near, 0, "\"y_nm\":");
        const int64_t predicted = mt_predicted(near);
        CHECK(hypot(x, y) >= 0.8 * (double)MM, "0.2 mm between two vias of 0.6 mm");
        CHECK(mt_open_fixed(near), "each edit is valid");
        mt_expect(near, CP_OBL_PASS, predicted, 0);
        fixes++;
    }
    CHECK(fixes > 4, "corrections with two vias");
}

/* A text on copper has no outline in the index, so no new via goes to a place where it can be. */
static void test_fix_beside_text(void)
{
    static const char *const kinds[4] = {
        "(gr_text \"REV\" (at 30 37) (layer \"F.Cu\") (uuid t1) (effects (font (size 1 1)"
        " (thickness 0.15))))\n",
        "(gr_text \"REV\" (at 30 37) (layer \"F.SilkS\") (uuid t1) (effects (font (size 1 1)"
        " (thickness 0.15))))\n",
        "(dimension (type aligned) (layer \"B.Cu\") (uuid d1))\n",
        "(zone (net 0) (net_name \"\") (layers \"In1.Cu\") (uuid area) (hatch edge 0.5)\n"
        "(keepout (tracks allowed) (vias not_allowed) (pads allowed) (copperpour allowed)\n"
        " (footprints allowed))\n"
        "(polygon (pts (xy 20 30.1) (xy 40 30.1) (xy 40 40) (xy 20 40))))\n"};
    mt_board();
    const uint32_t near = near_rule();
    for (int i = 0; i < 4; ++i) {
        mt_again();
        hop_board();
        mt_via("G2", at_mm(60, 32), "GND");
        mt_add("%s", kinds[i]);
        CHECK(mt_open(), "open");
        const bool below = (bool)(fix_number(near, 0, "\"y_nm\":") > 30 * MM);
        /* The letters are at most 6.15 mm from the point of the text, so the via goes up. */
        CHECK(i != 0 || (mt_fix(near)[0] != '\0' && !below), "beside the text");
        CHECK(i != 3 || (mt_fix(near)[0] != '\0' && !below), "outside of the rule area");
        CHECK(i != 1 || (mt_fix(near)[0] != '\0' && below), "beneath silkscreen");
        CHECK(i != 2 || mt_fix(near)[0] == '\0', "the place of a dimension is not known");
    }
}

/* A net without its last track can still get a layer change. */
static void test_unrouted_hop(void)
{
    mt_board();
    mt_two_pads("R1", "10k", at_mm(10, 30), 0, "GND", "SIG");
    mt_two_pads("R2", "10k", at_mm(80, 30), 0, "SIG", "GND");
    mt_track("F.Cu", (CpBoardPoint){10800 * UM, 30 * MM}, at_mm(30, 30), 200 * UM, "SIG");
    hop_plane("GND", "In1.Cu", NULL);
    CHECK(mt_open(), "open");
    const uint32_t missing = missing_rule();
    mt_expect_reason(missing, CP_OBL_NOT_CHECKED, CP_OBL_REASON_INCOMPLETE);
    CHECK(mt_note_has(missing, "SIG is not completely routed."), "the note");
    mt_expect_reason(near_rule(), CP_OBL_NOT_CHECKED, CP_OBL_REASON_INCOMPLETE);
}

static void test_ground_vias(void)
{
    test_no_via();
    test_far_via();
    test_one_plane();
    test_supply_plane();
    test_island();
    test_blind_via();
    test_via_in_slot();
    test_side_without_plane();
    test_pad_as_via();
    test_two_references();
    test_three_planes();
    test_small_island();
    test_two_islands();
    test_via_in_pad();
    test_two_areas();
    test_hop_of_pair();
    test_own_area();
    test_fix_of_one();
    test_fix_on_islands();
    test_fix_beside_split();
    test_hop_in_wide_hole();
    test_fix_with_two_vias();
    test_fix_beside_text();
    test_unrouted_hop();
}

/* ---- Places where a trace leaves its plane ------------------------------------------------ */

static uint32_t crossing_rule(const char *objects)
{
    return mt_obligation(CP_OBL_RETURN_PLANE_CROSSINGS, objects, -1, 0);
}

/* NET goes from R1.2 at 10.8 mm to R2.1 at 79.2 mm, on F.Cu. */
static void straight_trace(void)
{
    mt_two_pads("R1", "10k", at_mm(10, 30), 0, "GND", "SIG");
    mt_two_pads("R2", "10k", at_mm(80, 30), 0, "SIG", "GND");
    mt_track("F.Cu", (CpBoardPoint){10800 * UM, 30 * MM}, (CpBoardPoint){79200 * UM, 30 * MM},
             200 * UM, "SIG");
}

/* The trace above a plane with one opening. The result is the only place. */
static uint32_t open_crossing(CpBoardBox opening)
{
    mt_board();
    straight_trace();
    mt_plane("GND", "In1.Cu", most, &opening, 1U);
    CHECK(mt_open(), "open");
    return crossing_rule("S:=SIG");
}

/* O4: only the trace P of the pair crosses the split. */
static void test_split_under_pair(void)
{
    mt_board();
    for (int corrected = 0; corrected < 2; ++corrected) {
        const CpBoardBox split = {
            {40 * MM, 20 * MM}, {42 * MM, corrected == 0 ? 30200 * UM : 29500 * UM}};
        mt_again();
        straight_trace();
        mt_two_pads("R3", "10k", at_mm(10, 33), 0, "GND", "SIG_N");
        mt_two_pads("R4", "10k", at_mm(80, 33), 0, "SIG_N", "GND");
        mt_track("F.Cu", (CpBoardPoint){10800 * UM, 33 * MM}, (CpBoardPoint){13 * MM, 30400 * UM},
                 200 * UM, "SIG_N");
        mt_track("F.Cu", (CpBoardPoint){13 * MM, 30400 * UM}, (CpBoardPoint){77 * MM, 30400 * UM},
                 200 * UM, "SIG_N");
        mt_track("F.Cu", (CpBoardPoint){77 * MM, 30400 * UM}, (CpBoardPoint){79200 * UM, 33 * MM},
                 200 * UM, "SIG_N");
        mt_plane("GND", "In1.Cu", most, &split, 1U);
        CHECK(mt_open(), "open");
        const uint32_t item = crossing_rule("S:=SIG S:=SIG_N R:=GND");
        if (corrected != 0) {
            mt_expect(item, CP_OBL_PASS, 0, 0);
            continue;
        }
        mt_expect(item, CP_OBL_FAIL, ONE, 0);
        CHECK(mt_place_near(item, at_mm(40, 30), 2) && mt_judge(item)->measured.place_count == 1U,
              "the place is where the trace P leaves the plane");
        CHECK(mt_note_has(item, "The trace of SIG on F.Cu has no plane on In1.Cu for 2 mm."),
              "the note");
        CHECK(mt_judge(item)->measured.examined == 4U, "four tracks");
    }
}

/* O6: the clearance holes of two vias are one slot beneath a clock. */
static void test_holes_under_clock(void)
{
    const int32_t places[2][2] = {{29500 * UM, 30500 * UM}, {29 * MM, 31 * MM}};
    mt_board();
    for (int corrected = 0; corrected < 2; ++corrected) {
        const CpBoardPoint one = {40 * MM, places[corrected][0]};
        const CpBoardPoint two = {40 * MM, places[corrected][1]};
        const CpBoardBox holes[2] = {around(one, 550 * UM), around(two, 550 * UM)};
        mt_again();
        straight_trace();
        mt_via("V1", one, "A");
        mt_via("V2", two, "B");
        mt_plane("GND", "In1.Cu", most, holes, 2U);
        CHECK(mt_open(), "open");
        const uint32_t item = crossing_rule("S:=SIG R:=GND");
        mt_expect(item, corrected != 0 ? CP_OBL_PASS : CP_OBL_FAIL, corrected != 0 ? 0 : ONE, 0);
        CHECK(corrected != 0 || (mt_place_near(item, (CpBoardPoint){39450 * UM, 30 * MM}, 2)
                                 && mt_judge(item)->measured.place_count == 1U),
              "the place is the edge of the slot");
    }
}

/* A via without copper on the layer of the plane has a clearance hole around its drilled hole. One
 * such hole does not count, but it does with a track in it. */
static void test_single_holes(void)
{
    const CpBoardPoint at = {40 * MM, 30200 * UM};
    const CpBoardBox hole = around(at, 400 * UM);
    mt_board();
    for (int i = 0; i < 2; ++i) {
        mt_again();
        straight_trace();
        mt_add("(via (at 40 30.2) (size 0.6) (drill 0.3) (layers \"F.Cu\" \"B.Cu\")"
               " (remove_unused_layers yes) (keep_end_layers yes) (free yes)"
               " (zone_layer_connections) (net \"A\") (uuid V1))\n");
        if (i == 1) {
            mt_track("In1.Cu", at, (CpBoardPoint){40150 * UM, 30350 * UM}, 100 * UM, "B");
        }
        mt_plane("GND", "In1.Cu", most, &hole, 1U);
        CHECK(mt_open(), "open");
        mt_expect(crossing_rule("S:=SIG R:=GND"), i == 0 ? CP_OBL_PASS : CP_OBL_FAIL,
                  i == 0 ? 0 : ONE, 0);
    }
}

/* A full list must not give a result. */
static void test_full_list(void)
{
    const CpMeasureOpen open = {.end = 1.0};
    mt_board();
    straight_trace();
    CHECK(mt_open(), "open");
    CpMeasure *m = mt_work(crossing_rule("S:=SIG"));
    m->opens.count = (uint32_t)CP_MEASURE_OPENS;
    CHECK(!cp_measure_open_add(m, &open) && m->answer->value.incomplete, "the list is full");
}

/* O6: a reset trace near the edge crosses a split from the edge. */
static void test_reset_over_split(void)
{
    mt_board();
    for (int corrected = 0; corrected < 2; ++corrected) {
        const CpBoardBox split = {{40 * MM, corrected == 0 ? MM : 10 * MM}, {41 * MM, 79 * MM}};
        mt_again();
        mt_two_pads("U1", "MCU", at_mm(10, 3), 0, "GND", "NRST");
        mt_two_pads("SW1", "RESET", at_mm(80, 3), 0, "NRST", "GND");
        mt_track("F.Cu", at_mm(11, 3), (CpBoardPoint){12 * MM, 1500 * UM}, 200 * UM, "NRST");
        mt_track("F.Cu", (CpBoardPoint){12 * MM, 1500 * UM}, (CpBoardPoint){78 * MM, 1500 * UM},
                 200 * UM, "NRST");
        mt_track("F.Cu", (CpBoardPoint){78 * MM, 1500 * UM}, at_mm(79, 3), 200 * UM, "NRST");
        mt_plane("GND", "In1.Cu", most, &split, 1U);
        CHECK(mt_open(), "open");
        const uint32_t item = crossing_rule("S:=NRST R:=GND");
        mt_expect(item, corrected != 0 ? CP_OBL_PASS : CP_OBL_FAIL, corrected != 0 ? 0 : ONE, 0);
        CHECK(corrected != 0 || (mt_place_near(item, (CpBoardPoint){40 * MM, 1500 * UM}, 2)
                                 && mt_judge(item)->measured.place_count == 1U),
              "the place of the split");
    }
}

/* The outer edge, and a part of the trace without a plane at its start or everywhere. */
static void test_edge_of_plane(void)
{
    const CpBoardBox right = {{60 * MM, MM}, {99 * MM, 79 * MM}};
    const CpBoardBox start = {{5 * MM, 25 * MM}, {15 * MM, 35 * MM}};
    const CpBoardBox all = {{5 * MM, 25 * MM}, {85 * MM, 35 * MM}};
    uint32_t item = open_crossing(right);
    mt_expect(item, CP_OBL_FAIL, ONE, 0);
    CHECK(mt_place_near(item, at_mm(60, 30), 2), "the outer edge");
    CHECK(mt_note_has(item, "for 19.2 mm."), "from 60 to 79.2 mm");
    item = open_crossing(start);
    mt_expect(item, CP_OBL_FAIL, ONE, 0);
    CHECK(mt_place_near(item, at_mm(15, 30), 2), "the plane starts here");
    item = open_crossing(all);
    mt_expect(item, CP_OBL_FAIL, ONE, 0);
    CHECK(mt_place_near(item, (CpBoardPoint){10800 * UM, 30 * MM}, 0), "the start of the trace");
}

/* An opening of 0.008 mm at a corner can be an error of the geometry, so it does not count. */
static void test_corner(void)
{
    mt_board();
    straight_trace();
    /* The line cuts the corner of a triangle 0.01 mm from its end. */
    mt_add("(zone (net \"GND\") (layer \"In1.Cu\") (uuid plane) (hatch edge 0.5)\n"
           "(connect_pads (clearance 0.2)) (min_thickness 0.2) (fill yes)\n"
           "(polygon (pts (xy 1 1) (xy 99 1) (xy 99 79) (xy 1 79)))\n"
           "(filled_polygon (layer \"In1.Cu\") (pts (xy 1 1) (xy 99 1) (xy 99 79) (xy 60 79)\n"
           " (xy 40 29.99) (xy 20 79) (xy 1 79))))\n");
    CHECK(mt_open(), "open");
    mt_expect(crossing_rule("S:=SIG"), CP_OBL_PASS, 0, 0);
}

/* The area of another net starts behind the gap. */
static void test_other_net(void)
{
    static const CpBoardBox gap = {{40 * MM, 29 * MM}, {41 * MM, 31 * MM}};
    static const CpBoardBox behind = {{50 * MM, MM}, {99 * MM, 79 * MM}};
    static const CpBoardBox left = {{MM, MM}, {50 * MM, 79 * MM}};
    static const CpBoardBox right = {{50040 * UM, MM}, {99 * MM, 79 * MM}};
    mt_board();
    straight_trace();
    mt_plane("GND", "In1.Cu", left, NULL, 0U);
    mt_plane("VDD", "In1.Cu", right, NULL, 0U);
    CHECK(mt_open(), "open");
    const uint32_t item = crossing_rule("S:=SIG");
    mt_expect(item, CP_OBL_FAIL, ONE, 0);
    CHECK(mt_note_has(item, "for 0.04 mm."), "only the gap has no plane");
    /* A plane of the net of the trace, or a teardrop, is no reference. */
    mt_again();
    straight_trace();
    mt_plane("GND", "In1.Cu", left, NULL, 0U);
    mt_plane("SIG", "In1.Cu", behind, NULL, 0U);
    CHECK(mt_open(), "open with a plane of SIG");
    mt_expect(item, CP_OBL_FAIL, ONE, 0);
    CHECK(mt_place_near(item, at_mm(50, 30), 2), "the edge of the ground plane");
    mt_again();
    straight_trace();
    mt_plane("GND", "In1.Cu", most, &gap, 1U);
    mt_add("(zone (net \"VDD\") (layer \"In1.Cu\") (uuid drop) (hatch edge 0.5)\n"
           "(attr (teardrop (type padvia))) (connect_pads (clearance 0)) (min_thickness 0.1)"
           " (fill yes)\n(polygon (pts (xy 40 29) (xy 41 29) (xy 41 31) (xy 40 31)))\n"
           "(filled_polygon (layer \"In1.Cu\") (pts (xy 40 29) (xy 41 29) (xy 41 31) (xy 40 31))))"
           "\n");
    CHECK(mt_open(), "open with a teardrop in the gap");
    mt_expect(item, CP_OBL_FAIL, ONE, 0);
}

/* A track ends in an opening. The next track starts there, straight or as an arc, and goes over a strip of the plane that is
 * narrower than the track, and then over a second opening. This is a second place. */
static void test_strip_between_openings(void)
{
    mt_board();
    const uint32_t item = crossing_rule("S:=SIG");
    for (int i = 0; i < 4; ++i) {
        const bool strip = (bool)(i % 2 == 0);
        const CpBoardBox slots[2] = {{{29 * MM, 39900 * UM}, {41 * MM, 40050 * UM}},
                                     {{38 * MM, (strip ? 40250 : 40040) * UM}, {45 * MM, 45 * MM}}};
        mt_again();
        mt_two_pads("R1", "10k", at_mm(10, 30), 0, "GND", "SIG");
        mt_track("F.Cu", at_mm(30, 40), at_mm(40, 40), 300 * UM, "SIG");
        if (i < 2) {
            mt_track("F.Cu", at_mm(40, 40), at_mm(40, 60), 300 * UM, "SIG");
        } else {
            mt_add("(arc (start 40 40) (mid 50 50) (end 60 40) (width 0.3) (layer \"F.Cu\") (net \"SIG\") (uuid arc))\n");
        }
        mt_plane("GND", "In1.Cu", most, slots, 2U);
        CHECK(mt_open(), "a strip of the plane between two openings");
        CHECK(mt_judge(item)->measured.place_count == (strip ? 2U : 1U), strip ? "two places" : "one place");
    }
}

/* More tracks that meet in one opening are one place. Two crossings are two places. */
static void test_one_place(void)
{
    const CpBoardBox slot = {{40 * MM, 20 * MM}, {44 * MM, 50 * MM}};
    mt_board();
    mt_two_pads("R1", "10k", at_mm(10, 30), 0, "GND", "SIG");
    mt_two_pads("R2", "10k", at_mm(80, 30), 0, "SIG", "GND");
    mt_two_pads("R3", "10k", at_mm(80, 40), 0, "SIG", "GND");
    mt_track("F.Cu", (CpBoardPoint){10800 * UM, 30 * MM}, at_mm(42, 30), 200 * UM, "SIG");
    mt_track("F.Cu", at_mm(42, 30), (CpBoardPoint){79200 * UM, 30 * MM}, 200 * UM, "SIG");
    mt_track("F.Cu", at_mm(42, 30), at_mm(42, 40), 200 * UM, "SIG");
    mt_track("F.Cu", at_mm(42, 40), (CpBoardPoint){79200 * UM, 40 * MM}, 200 * UM, "SIG");
    mt_plane("GND", "In1.Cu", most, &slot, 1U);
    CHECK(mt_open(), "open");
    const uint32_t item = crossing_rule("S:=SIG");
    mt_expect(item, CP_OBL_FAIL, ONE, 0);
    /* 2 + 2 + 10 + 2 mm. */
    CHECK(mt_note_has(item, "for 16 mm."), "the length of all parts");
    mt_again();
    mt_two_pads("R1", "10k", at_mm(10, 30), 0, "GND", "SIG");
    mt_two_pads("R2", "10k", at_mm(10, 40), 0, "GND", "SIG");
    mt_track("F.Cu", (CpBoardPoint){10800 * UM, 30 * MM}, at_mm(60, 30), 200 * UM, "SIG");
    mt_track("F.Cu", at_mm(60, 30), at_mm(60, 40), 200 * UM, "SIG");
    mt_track("F.Cu", at_mm(60, 40), (CpBoardPoint){10800 * UM, 40 * MM}, 200 * UM, "SIG");
    mt_plane("GND", "In1.Cu", most, &slot, 1U);
    CHECK(mt_open(), "open with a trace that comes back");
    mt_expect(item, CP_OBL_FAIL, 2 * ONE, 0);
    CHECK(mt_note_has(item, "2 places of the trace have no plane."), "the note");
    CHECK(mt_judge(item)->measured.place_count == 2U, "both have the same length");
}

/* A branch starts in the middle of another track, or on another layer without a via. */
static void test_branches(void)
{
    const CpBoardBox slot = {{40 * MM, 20 * MM}, {44 * MM, 50 * MM}};
    mt_board();
    for (int i = 0; i < 3; ++i) {
        mt_again();
        if (i == 0) {
            mt_track("F.Cu", at_mm(42, 30), at_mm(42, 40), 200 * UM, "SIG");
        }
        straight_trace();
        if (i > 0) {
            mt_track(i == 1 ? "F.Cu" : "B.Cu", at_mm(42, 30), at_mm(42, 40), 200 * UM, "SIG");
        }
        mt_plane("GND", "In1.Cu", most, &slot, 1U);
        mt_plane("GND", "In2.Cu", most, &slot, 1U);
        CHECK(mt_open(), "open");
        const uint32_t item = crossing_rule("S:=SIG");
        mt_expect(item, CP_OBL_FAIL, i == 2 ? 2 * ONE : ONE, 0);
    }
}

/* The trace on F.Cu ends at R2.1, and a track on B.Cu starts beneath this pad without a via. */
static void test_beneath_pad(void)
{
    const CpBoardBox slot = {{75 * MM, 20 * MM}, {85 * MM, 45 * MM}};
    mt_board();
    straight_trace();
    mt_track("B.Cu", (CpBoardPoint){79200 * UM, 30 * MM}, at_mm(79, 36), 200 * UM, "SIG");
    mt_plane("GND", "In1.Cu", most, &slot, 1U);
    mt_plane("GND", "In2.Cu", most, &slot, 1U);
    CHECK(mt_open(), "open");
    mt_expect(crossing_rule("S:=SIG"), CP_OBL_FAIL, 2 * ONE, 0);
}

/* A trace on F.Cu and B.Cu has only one reference for each layer. */
static void test_far_plane(void)
{
    const CpBoardBox left = {{15 * MM, 25 * MM}, {17 * MM, 35 * MM}};
    const CpBoardBox middle = {{40 * MM, 25 * MM}, {42 * MM, 35 * MM}};
    mt_board();
    hop_trace();
    hop_plane("GND", "In1.Cu", &middle);
    hop_plane("GND", "In2.Cu", &left);
    CHECK(mt_open(), "open with a slot in the plane on the other side");
    const uint32_t item = crossing_rule("S:=SIG");
    mt_expect(item, CP_OBL_PASS, 0, 0);
    mt_again();
    hop_trace();
    hop_plane("GND", "In1.Cu", &left);
    hop_plane("GND", "In2.Cu", &middle);
    CHECK(mt_open(), "open with a slot in the near plane");
    mt_expect(item, CP_OBL_FAIL, 2 * ONE, 0);
}

/* SIG goes from V1 to V2 on In1.Cu, in an opening of the plane there. */
static void test_trace_in_plane(void)
{
    const CpBoardBox own = {{29 * MM, 29 * MM}, {61 * MM, 31 * MM}};
    const CpBoardBox slot = {{40 * MM, 25 * MM}, {42 * MM, 35 * MM}};
    mt_board();
    for (int i = 0; i < 3; ++i) {
        mt_again();
        mt_two_pads("R1", "10k", at_mm(10, 30), 0, "GND", "SIG");
        mt_two_pads("R2", "10k", at_mm(80, 30), 0, "SIG", "GND");
        mt_track("F.Cu", (CpBoardPoint){10800 * UM, 30 * MM}, at_mm(28, 30), 200 * UM, "SIG");
        mt_via("V1", at_mm(28, 30), "SIG");
        mt_track("In1.Cu", at_mm(28, 30), at_mm(62, 30), 200 * UM, "SIG");
        mt_via("V2", at_mm(62, 30), "SIG");
        mt_track("F.Cu", at_mm(62, 30), (CpBoardPoint){79200 * UM, 30 * MM}, 200 * UM, "SIG");
        mt_plane("GND", "In1.Cu", most, &own, 1U);
        if (i > 0) {
            mt_plane("GND", "In2.Cu", most, &slot, i == 2 ? 1U : 0U);
        }
        CHECK(mt_open(), "open");
        const uint32_t item = crossing_rule("S:=SIG");
        mt_expect(item, i == 1 ? CP_OBL_PASS : CP_OBL_FAIL, i == 1 ? 0 : ONE, 0);
        CHECK(i != 0 || mt_note_has(item, "on In1.Cu has no other layer with a plane, for 34 mm."),
              "the plane on the same layer does not count");
        CHECK(i != 2 || mt_note_has(item, "has no plane on In2.Cu for 2 mm."), "the slot");
    }
}

/* An arc with a radius of 10 mm around (40, 30) crosses a slot of 2 mm two times. */
static void test_arc(void)
{
    const CpBoardBox slot = {{20 * MM, 24 * MM}, {60 * MM, 26 * MM}};
    mt_board();
    mt_two_pads("R1", "10k", (CpBoardPoint){29200 * UM, 30 * MM}, 0, "GND", "SIG");
    mt_two_pads("R2", "10k", (CpBoardPoint){50800 * UM, 30 * MM}, 0, "SIG", "GND");
    mt_add("(arc (start 30 30) (mid 40 20) (end 50 30) (width 0.2) (layer \"F.Cu\")"
           " (net \"SIG\") (uuid arc))\n");
    mt_plane("GND", "In1.Cu", most, &slot, 1U);
    CHECK(mt_open(), "open");
    const uint32_t item = crossing_rule("S:=SIG");
    mt_expect(item, CP_OBL_FAIL, 2 * ONE, 0);
    /* y = 26 mm at x = 40 - sqrt(100 - 16) mm. The angle from asin(0.4) to asin(0.6) gives a
     * length of 2.3198 mm. */
    CHECK(mt_place_near(item, (CpBoardPoint){30834849, 26 * MM}, 2 * UM)
          || mt_place_near(item, (CpBoardPoint){48000 * UM, 24 * MM}, 2 * UM), "on the arc");
    CHECK(mt_note_has(item, "for 2.3"), "the length on the arc");
}

/* The via is in a slot in both planes, so both parts of the trace start there. */
static void test_via_place(void)
{
    const CpBoardBox slot = {{28 * MM, 29500 * UM}, {32 * MM, 30500 * UM}};
    mt_board();
    hop_trace();
    hop_plane("GND", "In1.Cu", &slot);
    hop_plane("GND", "In2.Cu", &slot);
    CHECK(mt_open(), "open");
    const uint32_t item = crossing_rule("S:=SIG");
    mt_expect(item, CP_OBL_FAIL, ONE, 0);
    CHECK(mt_place_near(item, at_mm(28, 30), 2), "the start of the slot");
}

/* The trace on B.Cu goes through the via and does not end there. Both parts come to the via, so they are one place. */
static void test_through_via(void)
{
    const CpBoardBox slot = {{28 * MM, 29500 * UM}, {32 * MM, 30500 * UM}};
    mt_board();
    mt_two_pads("R1", "10k", at_mm(10, 30), 0, "GND", "SIG");
    mt_track("F.Cu", (CpBoardPoint){10800 * UM, 30 * MM}, at_mm(30, 30), 200 * UM, "SIG");
    mt_via("V1", at_mm(30, 30), "SIG");
    mt_track("B.Cu", at_mm(30, 20), at_mm(30, 40), 200 * UM, "SIG");
    hop_plane("GND", "In1.Cu", &slot);
    hop_plane("GND", "In2.Cu", &slot);
    CHECK(mt_open(), "open");
    const uint32_t item = crossing_rule("S:=SIG");
    mt_expect(item, CP_OBL_FAIL, ONE, 0);
    CHECK(mt_note_has(item, "for 3 mm."), "2 mm on F.Cu and 1 mm on B.Cu");
}

/* A track of the same net on the back is beside the via, in the corner of its box but not on its copper. Or it goes beneath a via that ends on
 * an inner layer. The two parts without a plane are then two places. */
static void test_beside_via(void)
{
    const CpBoardBox slot = {{28 * MM, 28 * MM}, {32 * MM, 32 * MM}};
    for (int i = 0; i < 2; ++i) {
        const int32_t more = i == 0 ? 560 * UM : 0;
        mt_board();
        mt_two_pads("R1", "10k", at_mm(10, 30), 0, "GND", "SIG");
        mt_track("F.Cu", (CpBoardPoint){10800 * UM, 30 * MM}, at_mm(30, 30), 150 * UM, "SIG");
        mt_add("(via%s (at 30 30) (size 0.6) (drill 0.3) (layers \"F.Cu\" \"%s\") (net \"SIG\") (uuid V1))\n", i == 0 ? "" : " blind",
               i == 0 ? "B.Cu" : "In1.Cu");
        mt_track("B.Cu", (CpBoardPoint){25 * MM, 35 * MM + more}, (CpBoardPoint){35 * MM, 25 * MM + more}, 150 * UM, "SIG");
        mt_via("V2", (CpBoardPoint){35 * MM, 25 * MM + more}, "SIG");
        mt_track("F.Cu", (CpBoardPoint){35 * MM, 25 * MM + more}, (CpBoardPoint){20 * MM, 25 * MM + more}, 150 * UM, "SIG");
        mt_track("F.Cu", (CpBoardPoint){20 * MM, 25 * MM + more}, at_mm(20, 30), 150 * UM, "SIG");
        const CpBoardBox holes[2] = {slot, around((CpBoardPoint){35 * MM, 25 * MM + more}, 500 * UM)};
        mt_plane("GND", "In1.Cu", most, holes, 2U);
        mt_plane("GND", "In2.Cu", most, holes, 2U);
        CHECK(mt_open(), "a track beside a via");
        mt_expect(crossing_rule("S:=SIG"), CP_OBL_FAIL, 2 * ONE, 0);
    }
}

/* The clearance holes of the two vias of a pair overlap. */
static void test_vias_of_pair(void)
{
    const CpBoardPoint one = {40 * MM, 30 * MM};
    const CpBoardPoint two = {40 * MM, 30800 * UM};
    const CpBoardBox holes[2] = {around(one, 500 * UM), around(two, 500 * UM)};
    mt_board();
    straight_trace();
    mt_via("V1", one, "SIG");
    mt_via("V2", two, "SIG_N");
    mt_two_pads("R3", "10k", at_mm(50, 40), 0, "SIG_N", "GND");
    mt_track("F.Cu", two, at_mm(49, 40), 200 * UM, "SIG_N");
    mt_plane("GND", "In1.Cu", most, holes, 2U);
    CHECK(mt_open(), "open");
    mt_expect(crossing_rule("S:=SIG S:=SIG_N"), CP_OBL_PASS, 0, 0);
    mt_expect(crossing_rule("S:=SIG"), CP_OBL_FAIL, ONE, 0);
}

/* A pair with a capacitor in each line has four nets. The names show that A_P is beside A_N, and
 * not B_P. In A_PX and A_NX, the letter is not at the end, so they are no pair. */
static void test_names_of_pair(void)
{
    const CpBoardPoint one = {30 * MM, 30 * MM};
    const CpBoardPoint two = {30 * MM, 30800 * UM};
    const CpBoardBox holes[2] = {around(one, 500 * UM), around(two, 500 * UM)};
    static const char *const second[3] = {"A_P", "B_P", "A_PX"};
    for (int i = 0; i < 3; ++i) {
        mt_board();
        mt_two_pads("U1", "PHY", at_mm(10, 50), 270, i == 2 ? "A_NX" : "A_N",
                    i == 2 ? "A_PX" : "A_P");
        mt_two_pads("J1", "USB", at_mm(80, 50), 270, "B_N", "B_P");
        mt_two_pads("C1", "100n", at_mm(45, 48), 0, i == 2 ? "A_NX" : "A_N", "B_N");
        mt_two_pads("C2", "100n", at_mm(45, 52), 0, i == 2 ? "A_PX" : "A_P", "B_P");
        mt_track("F.Cu", at_mm(20, 30), at_mm(40, 30), 200 * UM, i == 2 ? "A_NX" : "A_N");
        mt_via("V1", one, i == 2 ? "A_NX" : "A_N");
        mt_via("V2", two, second[i]);
        mt_plane("GND", "In1.Cu", most, holes, 2U);
        CHECK(mt_open(), "open");
        const uint32_t item = crossing_rule(i == 2 ? "S:=A_NX S:=B_N S:=B_P S:=A_PX"
                                                   : "S:=A_N S:=B_N S:=B_P S:=A_P");
        const int64_t count = mt_answer(item)->value.high;
        CHECK(count == (i == 0 ? 0 : ONE), "only the vias of the pair have no slot");
    }
}

/* A subject without a trace. */
static void test_no_trace(void)
{
    mt_board();
    mt_two_pads("R1", "10k", at_mm(10, 30), 0, "", "SIG");
    mt_plane("GND", "In1.Cu", most, NULL, 0U);
    CHECK(mt_open(), "open");
    const uint32_t item = crossing_rule("S:R1.1");
    mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NOTHING_EXAMINED);
    CHECK(mt_note_has(item, "R1.1 has no net, so it has no trace."), "the note");
}

/* In1 is in the middle between the planes on F.Cu and In2. */
static void middle_board(bool stackup, const CpBoardBox *top, const CpBoardBox *bottom)
{
    mt_again_empty();
    mt_add("(kicad_pcb (version 20260206) (generator \"pcbnew\") (generator_version \"10.0\")\n"
           "(general (thickness 1.6))\n(layers (0 \"F.Cu\" signal) (4 \"In1.Cu\" signal)"
           " (6 \"In2.Cu\" signal) (2 \"B.Cu\" signal) (25 \"Edge.Cuts\" user)"
           " (31 \"F.CrtYd\" user))\n(setup");
    if (stackup) {
        mt_add(" (stackup (layer \"F.Cu\" (type \"copper\") (thickness 0.035))\n"
               "(layer \"dielectric 1\" (type \"core\") (thickness 0.2) (epsilon_r 4.4))\n"
               "(layer \"In1.Cu\" (type \"copper\") (thickness 0.035))\n"
               "(layer \"dielectric 2\" (type \"core\") (thickness 0.2) (epsilon_r 4.4))\n"
               "(layer \"In2.Cu\" (type \"copper\") (thickness 0.035))\n"
               "(layer \"dielectric 3\" (type \"core\") (thickness 1) (epsilon_r 4.4))\n"
               "(layer \"B.Cu\" (type \"copper\") (thickness 0.035)))");
    }
    mt_add(")\n(gr_rect (start 0 0) (end 100 80) (stroke (width 0.1) (type solid)) (fill no)\n"
           " (layer \"Edge.Cuts\") (uuid edge))\n");
    mt_track("In1.Cu", at_mm(20, 30), at_mm(80, 30), 200 * UM, "SIG");
    mt_plane("GND", "F.Cu", most, top, top != NULL ? 1U : 0U);
    mt_plane("GND", "In2.Cu", most, bottom, bottom != NULL ? 1U : 0U);
}

static void test_two_planes(void)
{
    const CpBoardBox left = {{30 * MM, 20 * MM}, {32 * MM, 40 * MM}};
    const CpBoardBox right = {{50 * MM, 20 * MM}, {52 * MM, 40 * MM}};
    mt_board();
    middle_board(true, NULL, &right);
    CHECK(mt_open(), "open with a slot below");
    const uint32_t item = crossing_rule("S:=SIG");
    mt_expect(item, CP_OBL_FAIL, ONE, 0);
    middle_board(true, &left, &right);
    CHECK(mt_open(), "open with two slots");
    mt_expect(item, CP_OBL_FAIL, 2 * ONE, 0);
    middle_board(true, &left, &left);
    CHECK(mt_open(), "open with a slot through both planes");
    mt_expect(item, CP_OBL_FAIL, ONE, 0);
    CHECK(mt_note_has(item, "for 2 mm."), "the length counts one time");
    middle_board(false, &left, NULL);
    CHECK(mt_open(), "open without a stackup");
    mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NOTHING_EXAMINED);
    CHECK(mt_note_has(item, "The board file has no stackup, so the nearest plane layer of an "
                            "inner trace is not known."), "the note");
}

/* A plane on the layer of the trace is not its reference. */
static void test_no_plane(void)
{
    mt_board();
    straight_trace();
    CHECK(mt_open(), "open without a plane");
    const uint32_t item = crossing_rule("S:=SIG");
    mt_expect_reason(item, CP_OBL_FAIL, CP_OBL_REASON_ABSENT);
    mt_again();
    straight_trace();
    mt_plane("GND", "F.Cu", (CpBoardBox){{MM, 31 * MM}, {99 * MM, 79 * MM}}, NULL, 0U);
    CHECK(mt_open(), "open with a plane beside the trace");
    mt_expect_reason(item, CP_OBL_FAIL, CP_OBL_REASON_ABSENT);
    CHECK(mt_note_has(item, "The trace has no other layer with a plane."), "the note");
}

/* What the rule cannot compare. */
static void test_open_questions(void)
{
    const CpBoardBox split = {{40 * MM, 20 * MM}, {42 * MM, 40 * MM}};
    mt_board();
    straight_trace();
    mt_plane("GND", "In1.Cu", most, NULL, 0U);
    mt_plane("SIG", "F.Cu", (CpBoardBox){{70 * MM, 29 * MM}, {75 * MM, 31 * MM}}, NULL, 0U);
    CHECK(mt_open(), "open with a zone on the trace");
    const uint32_t item = crossing_rule("S:=SIG");
    mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_INCOMPLETE);
    CHECK(mt_note_has(item, "1 zone or shape without a middle line"), "the note");
    mt_again();
    straight_trace();
    mt_plane("GND", "In1.Cu", most, NULL, 0U);
    mt_add("(gr_line (start 70 30) (end 75 30) (stroke (width 0.3) (type solid)) (layer \"F.Cu\")"
           " (net \"SIG\") (uuid line))\n");
    CHECK(mt_open(), "open with a shape on the trace");
    mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_INCOMPLETE);
    mt_again();
    mt_two_pads("R1", "10k", at_mm(10, 30), 0, "GND", "SIG");
    mt_two_pads("R2", "10k", at_mm(80, 30), 0, "SIG", "GND");
    mt_track("F.Cu", (CpBoardPoint){10800 * UM, 30 * MM}, at_mm(50, 30), 200 * UM, "SIG");
    mt_plane("GND", "In1.Cu", most, NULL, 0U);
    CHECK(mt_open(), "open with a trace that is not complete");
    mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_INCOMPLETE);
    mt_again();
    mt_two_pads("R1", "10k", at_mm(10, 30), 0, "GND", "SIG");
    mt_two_pads("R2", "10k", at_mm(80, 30), 0, "SIG", "GND");
    mt_track("F.Cu", (CpBoardPoint){10800 * UM, 30 * MM}, at_mm(50, 30), 200 * UM, "SIG");
    mt_plane("GND", "In1.Cu", most, &split, 1U);
    CHECK(mt_open(), "open with a split beneath the first track");
    mt_expect(item, CP_OBL_FAIL, ONE, 0);
    mt_expect_reason(crossing_rule("S:R1"), CP_OBL_NOT_CHECKED, CP_OBL_REASON_NOTHING_EXAMINED);
    CHECK(mt_note_has(crossing_rule("S:R1"), "Name the net of its trace"), "a part has no trace");
}

static void test_crossings(void)
{
    test_split_under_pair();
    test_holes_under_clock();
    test_single_holes();
    test_full_list();
    test_reset_over_split();
    test_edge_of_plane();
    test_corner();
    test_other_net();
    test_one_place();
    test_branches();
    test_beneath_pad();
    test_far_plane();
    test_trace_in_plane();
    test_arc();
    test_strip_between_openings();
    test_via_place();
    test_through_via();
    test_beside_via();
    test_vias_of_pair();
    test_names_of_pair();
    test_no_trace();
    test_two_planes();
    test_no_plane();
    test_open_questions();
}

void test_measure_return(void)
{
    test_crossings();
    test_unconnected();
    test_splits();
    test_ground_vias();
}
