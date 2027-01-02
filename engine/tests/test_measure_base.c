#include <stdio.h>
#include <string.h>
#include "measure_testing.h"
#include "../src/measure_work.h"

/* The parts that all measurements share. */

/* ---- Planes without their single holes --------------------------------------------- */

static const CpBoardBox ground = {{MM, MM}, {99 * MM, 79 * MM}};

static CpBoardPoint at_mm(int32_t x, int32_t y)
{
    const CpBoardPoint point = {x * MM, y * MM};
    return point;
}

/* A square around a point. */
static CpBoardBox around(CpBoardPoint at, int32_t half)
{
    const CpBoardBox box = {{at.x - half, at.y - half}, {at.x + half, at.y + half}};
    return box;
}

static CpMeasureCover cover_of(CpMeasure *m, const char *one, const char *two)
{
    const uint32_t pair[2] = {one != NULL ? mt_net(one) : CP_BOARD_NONE,
                              two != NULL ? mt_net(two) : CP_BOARD_NONE};
    CpMeasureCover cover = {0};
    CHECK(cp_measure_cover(m, mt_net("GND"), 1U, pair, &cover), "a cover of the plane");
    return cover;
}

/* A plane with a part, so that each net has a pad and the obligation has an object. */
static uint32_t open_plane(const CpBoardBox *holes, size_t count)
{
    mt_two_pads("R1", "10k", at_mm(10, 10), 0, "SIG", "GND");
    mt_plane("GND", "In1.Cu", ground, holes, count);
    CHECK(mt_open(), "open the board");
    return mt_obligation(CP_OBL_DECOUPLING_PIN_DISTANCE, "S:R1.1 V:R1.1", -1, MM);
}

/* The hole around one via is closed. A slot with a via in it, and the joined holes of two
 * vias, are open. */
static void test_single_holes(void)
{
    const CpBoardPoint single = at_mm(20, 40);
    const CpBoardBox holes[4] = {
        around(single, 500 * UM),
        {{39500 * UM, 39500 * UM}, {41300 * UM, 40500 * UM}},
        {{55 * MM, 39500 * UM}, {65 * MM, 40500 * UM}},
        {{70 * MM, 40 * MM}, {72 * MM, 42 * MM}}};
    mt_board();
    mt_via("V1", single, "SIG");
    mt_via("V2", at_mm(40, 40), "SIG");
    mt_via("V3", (CpBoardPoint){40800 * UM, 40 * MM}, "SIG");
    mt_via("V4", at_mm(60, 40), "SIG");
    CpMeasure *m = mt_work(open_plane(holes, 4U));
    const CpMeasureCover cover = cover_of(m, NULL, NULL);
    CHECK(cover.mesh->hole_count == 4U, "four holes");
    CHECK(cp_measure_is_covered(m, &cover, single), "one via");
    CHECK(!cp_measure_is_covered(m, &cover, at_mm(40, 40)), "two vias in one hole");
    CHECK(!cp_measure_is_covered(m, &cover, at_mm(60, 40)), "a slot with a via");
    CHECK(!cp_measure_is_covered(m, &cover, at_mm(71, 41)), "a hole without a via");
    CHECK(cp_measure_is_covered(m, &cover, at_mm(30, 30)), "copper");
    CHECK(cp_measure_is_covered(m, &cover, at_mm(99, 79)), "the edge is copper");
    CHECK(!cp_measure_is_covered(m, &cover, (CpBoardPoint){500 * UM, 40 * MM}), "outside");
    CHECK(cp_measure_cover_piece(m, &cover, single) == 1U
          && cp_measure_cover_piece(m, &cover, at_mm(30, 30)) == 1U
          && cp_measure_cover_piece(m, &cover, at_mm(40, 40)) == 0U, "the piece of copper");

    /* A line over all four holes: three openings with 1.8, 10 and 2 mm. */
    CpGeomOpening list[8];
    CpGeomCover openings = {.openings = list, .capacity = 8U};
    const CpGeomSide line = {at_mm(10, 40), at_mm(80, 40)};
    CHECK(cp_measure_openings(m, &cover, &line, &openings) && openings.count == 2U
          && openings.open_length == 11800 * UM, "the single hole is no opening");
}

/* The nearest edge of the plane is not that of a closed hole. */
static void test_plane_edge(void)
{
    const CpBoardBox holes[2] = {
        around(at_mm(20, 40), 500 * UM), {{30 * MM, 40 * MM}, {32 * MM, 42 * MM}}};
    mt_board();
    mt_via("V1", at_mm(20, 40), "SIG");
    CpMeasure *m = mt_work(open_plane(holes, 2U));
    const CpMeasureCover cover = cover_of(m, NULL, NULL);
    const CpBoardPoint line[2] = {at_mm(18, 40), at_mm(22, 40)};
    const CpGeomShape above = {line, 2U, 100 * UM, false};
    const CpBoardPoint corner = {30 * MM, 40 * MM};
    const CpGeomShape beside = {&corner, 1U, 100 * UM, false};
    CpGeomGap gap;
    bool found = false;
    CHECK(cp_measure_plane_edge(m, &cover, &above, &gap, &found) && found
          && gap.distance == 7900 * UM && gap.to.x == 30 * MM, "the edge of the open hole");
    CHECK(cp_measure_plane_edge(m, &cover, &beside, &gap, &found) && found
          && gap.distance == 0, "not completely above the plane");
}

/* The holes of the two vias of a pair do not count for this pair. */
static void test_pair_holes(void)
{
    const CpBoardBox holes[1] = {{{39500 * UM, 39500 * UM}, {41300 * UM, 40500 * UM}}};
    mt_board();
    mt_via("V1", at_mm(40, 40), "SIG");
    mt_via("V2", (CpBoardPoint){40800 * UM, 40 * MM}, "OTHER");
    mt_two_pads("R2", "10k", at_mm(10, 20), 0, "OTHER", "GND");
    CpMeasure *m = mt_work(open_plane(holes, 1U));
    CpMeasureCover cover = cover_of(m, NULL, NULL);
    CHECK(!cp_measure_is_covered(m, &cover, at_mm(40, 40)), "two vias of no pair");
    cover = cover_of(m, "SIG", "OTHER");
    CHECK(cp_measure_is_covered(m, &cover, at_mm(40, 40)), "two vias of the pair");
    cover = cover_of(m, "OTHER", "SIG");
    CHECK(cp_measure_is_covered(m, &cover, at_mm(40, 40)), "the other order");
    cover = cover_of(m, "SIG", "GND");
    CHECK(!cp_measure_is_covered(m, &cover, at_mm(40, 40)), "another pair");
}

/* The four parts of a thermal relief around a pin of the plane. The spokes are 0.3 mm wide. */
static void test_relief(void)
{
    const int32_t in = 150 * UM;
    const int32_t out = 1100 * UM;
    const CpBoardBox holes[4] = {
        {{50 * MM - out, 40 * MM - out}, {50 * MM - in, 40 * MM - in}},
        {{50 * MM + in, 40 * MM - out}, {50 * MM + out, 40 * MM - in}},
        {{50 * MM - out, 40 * MM + in}, {50 * MM - in, 40 * MM + out}},
        {{50 * MM + in, 40 * MM + in}, {50 * MM + out, 40 * MM + out}}};
    mt_board();
    mt_add("(footprint \"T:P\" (layer \"F.Cu\") (uuid J1) (at 50 40)\n"
           "(property \"Reference\" \"J1\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"1\" thru_hole rect (at 0 0) (size 1.6 1.6) (drill 0.9) (layers \"*.Cu\")\n"
           " (net \"GND\") (uuid J1_1)))\n");
    CpMeasure *m = mt_work(open_plane(holes, 4U));
    CpMeasureCover cover = cover_of(m, NULL, NULL);
    CHECK(cover.mesh->hole_count == 4U, "four parts of the relief");
    CHECK(cp_measure_is_covered(m, &cover, (CpBoardPoint){49 * MM, 39 * MM}), "a relief");
    /* A via of another net in one of the parts makes a slot. */
    mt_again();
    mt_add("(footprint \"T:P\" (layer \"F.Cu\") (uuid J1) (at 50 40)\n"
           "(property \"Reference\" \"J1\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"1\" thru_hole rect (at 0 0) (size 1.6 1.6) (drill 0.9) (layers \"*.Cu\")\n"
           " (net \"GND\") (uuid J1_1)))\n");
    mt_via("V1", (CpBoardPoint){48950 * UM, 38950 * UM}, "SIG");
    m = mt_work(open_plane(holes, 4U));
    cover = cover_of(m, NULL, NULL);
    CHECK(!cp_measure_is_covered(m, &cover, (CpBoardPoint){49 * MM, 39 * MM}),
          "a relief with a via of another net");
}

/* ---- The size of a clearance hole --------------------------------------------------- */

/* The opening is a circle around a via or pin, and the corners of its square have copper. */
static void round_hole(CpBoardPoint at, double radius, double clearance)
{
    static const double sine[9] = {0.0, 0.19509, 0.38268, 0.55557, 0.70711,
                                   0.83147, 0.92388, 0.98079, 1.0};
    const double x = (double)at.x / 1e6;
    const double y = (double)at.y / 1e6;
    mt_add("(zone (net \"GND\") (layer \"In1.Cu\") (uuid ring) (hatch edge 0.5)\n"
           "(connect_pads (clearance %.3f)) (min_thickness 0.2) (fill yes)\n"
           "(polygon (pts (xy 1 1) (xy 99 1) (xy 99 79) (xy 1 79)))\n", clearance);
    for (int i = 0; i < 4; ++i) {
        const double right = i == 0 || i == 3 ? radius : -radius;
        const double down = i < 2 ? radius : -radius;
        mt_add("(filled_polygon (layer \"In1.Cu\") (pts (xy %.6f %.6f)", x + right, y + down);
        for (int k = 0; k < 9; ++k) {
            mt_add(" (xy %.6f %.6f)", x + right * sine[k], y + down * sine[8 - k]);
        }
        mt_add("))\n");
    }
    mt_add(")\n");
}

typedef struct {
    double size;      /* Of the pad. */
    double distance;  /* From the pad to the plane. */
    double clearance; /* Of the zone. */
    bool closed;
} RoundHole;

/* A hole is a clearance hole only up to 4 mm: a pad of 3 mm with 0.5 mm on each side. A larger one is an
 * opening of the plane, also if one pin is in it: the return current has no copper there. */
static void test_large_holes(void)
{
    static const RoundHole holes[9] = {
        {0.6, 0.2, 0.2, true}, {0.6, 1.6, 0.2, true}, {1.6, 1.2, 0.2, true},
        {3.0, 0.5, 0.2, true}, {3.3, 0.5, 0.2, false}, {1.6, 2.0, 0.2, false},
        {0.6, 8.0, 0.2, false}, {1.6, 3.0, 3.0, false}, {6.0, 0.5, 0.5, false}};
    const CpBoardPoint at = at_mm(50, 40);
    mt_board();
    const uint32_t gaps = mt_obligation(CP_OBL_RETURN_PLANE_CROSSINGS, "S:=SIG R:=GND", -1, 0);
    for (size_t i = 0U; i < sizeof holes / sizeof holes[0]; ++i) {
        const double radius = holes[i].size / 2.0 + holes[i].distance;
        const CpBoardBox square = around(at, (int32_t)(radius * 1e6 + 0.5));
        mt_again();
        mt_two_pads("R1", "10k", at_mm(10, 42), 0, "IN", "SIG");
        mt_two_pads("R2", "10k", at_mm(90, 42), 0, "SIG", "OUT");
        mt_track("F.Cu", (CpBoardPoint){10800 * UM, 42 * MM}, (CpBoardPoint){89200 * UM, 42 * MM},
                 200 * UM, "SIG");
        mt_add("(footprint \"T:P\" (layer \"F.Cu\") (uuid J1) (at 50 40)\n"
               "(property \"Reference\" \"J1\" (at 0 0) (layer \"F.SilkS\"))\n"
               "(pad \"1\" thru_hole circle (at 0 0) (size %.3f %.3f) (drill 0.3)\n"
               " (layers \"*.Cu\") (net \"VDD\") (uuid J1_1)))\n", holes[i].size, holes[i].size);
        mt_plane("GND", "In1.Cu", ground, &square, 1U);
        round_hole(at, radius, holes[i].clearance);
        CHECK(mt_open(), "open the board");
        CpMeasure *m = mt_work(gaps);
        const CpMeasureCover cover = cover_of(m, NULL, NULL);
        CHECK(cover.mesh->hole_count == 1U
              && cp_measure_is_covered(m, &cover, at_mm(50, 40)) == holes[i].closed,
              "the hole is a clearance hole");
        /* The trace is 2 mm beside the middle, so it is above each hole that is not closed. */
        mt_expect(gaps, holes[i].closed ? CP_OBL_PASS : CP_OBL_FAIL, holes[i].closed ? 0 : MM, 0);
    }
}

/* ---- Ways between round pads ------------------------------------------------------- */

typedef struct {
    const char *shape;
    const char *ratio;
    double height;
} RoundPad;

/* Two pads with a track from (20, 40) to (57, 40) between their middles. */
static void round_pads(const RoundPad *form, double width)
{
    for (int i = 0; i < 2; ++i) {
        mt_add("(footprint \"T:P\" (layer \"F.Cu\") (uuid J%d) (at %d 40)\n"
               "(property \"Reference\" \"J%d\" (at 0 0) (layer \"F.SilkS\"))\n"
               "(pad \"1\" smd %s (at 0 0) (size %.3f %.3f) (layers \"F.Cu\")\n"
               " %s (net \"SIG\") (uuid J%d_1)))\n",
               i + 1, i == 0 ? 20 : 57, i + 1, form->shape, width, form->height, form->ratio,
               i + 1);
    }
    mt_track("F.Cu", at_mm(20, 40), at_mm(57, 40), 200 * UM, "SIG");
}

/* The outline of a square pad with completely round corners has only one place. */
static void test_way_of_round_pads(void)
{
    static const RoundPad forms[5] = {
        {"circle", "", 1.0}, {"roundrect", "(roundrect_rratio 0.5)", 1.0}, {"oval", "", 1.0},
        {"roundrect", "(roundrect_rratio 0.5)", 0.6}, {"roundrect", "(roundrect_rratio 0.2)", 1.0}};
    mt_board();
    for (int i = 0; i < 10; ++i) {
        const double width = i < 5 ? 1.0 : 2.0;
        mt_again();
        round_pads(&forms[i % 5], width);
        CHECK(mt_open(), "open the board");
        CpMeasure *m = mt_work(mt_obligation(CP_OBL_GENERAL_TRACE_LENGTH, "S:=SIG", -1, MM));
        const CpBoardNet *net = &m->index->nets[mt_net("SIG")];
        const CpBoardRef *pads = &m->index->net_items[net->first_item];
        const int64_t expected = 37 * MM - (int64_t)(width * MM);
        CpMeasureWay way = {.found = false};
        CHECK(net->pad_count == 2U && cp_measure_way(m, pads[0], pads[1], &way) && way.found,
              "there is a way");
        CHECK(way.length >= expected - 2 * UM && way.length <= expected + way.error
              && way.error < 100 * UM, "the length between the edges of the pads");
    }
}

/* ---- The note ------------------------------------------------------------------------ */

/* The note names each object that is not on the board, up to four of them. A person then knows
 * what to correct. */
static void test_missing_objects(void)
{
    mt_board();
    mt_two_pads("R1", "10k", at_mm(10, 10), 0, "SIG", "GND");
    CHECK(mt_open(), "open the board");
    const uint32_t pin = mt_obligation(CP_OBL_DECOUPLING_PIN_DISTANCE, "S:R1.1 V:U7.3", -1, MM);
    CHECK(mt_note_has(pin, "The object U7.3 is not on the board."), "the missing pin");
    CHECK(!mt_note_has(pin, "R1.1 is not"), "the other pin is there");
    const uint32_t net = mt_obligation(CP_OBL_CRITICAL_LAYERS, "S:=CLK S:=SIG", -1, MM);
    CHECK(mt_note_has(net, "The net CLK is not on the board."), "the missing net");
    const uint32_t many = mt_obligation(CP_OBL_MECHANICS_POLARITY,
                                        "S:D1 S:D2 S:D3 S:D4 S:D5 S:D6", -1, 0);
    CHECK(mt_note_has(many, "The object D4 is not on the board. 2 other objects are not there."),
          "four names and a number");
    mt_expect_reason(many, CP_OBL_NOT_CHECKED, CP_OBL_REASON_OBJECT_MISSING);
}

/* An answer always has a note, also if the check compared nothing or has nothing to say. */
static void test_note_of_each_answer(void)
{
    mt_board();
    CHECK(mt_open(), "open an empty board");
    const uint32_t loose = mt_obligation(CP_OBL_RETURN_UNCONNECTED_COPPER, "", -1, 0);
    const uint32_t yards = mt_obligation(CP_OBL_MECHANICS_COURTYARD_OVERLAPS, "", -1, 0);
    mt_expect_reason(loose, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NOTHING_EXAMINED);
    CHECK(mt_note_has(loose, "The board has nothing that this check can compare."), "no copper");
    CHECK(mt_note_has(yards, "The board has nothing that this check can compare."), "no parts");
    mt_again();
    mt_two_pads("R1", "10k", at_mm(10, 10), 0, "SIG", "GND");
    mt_two_pads("R2", "10k", at_mm(20, 10), 0, "SIG", "GND");
    CHECK(mt_open(), "open a board with two parts");
    mt_expect(yards, CP_OBL_PASS, 0, 0);
    CHECK(mt_note_has(yards, "The check compared 2 objects."), "the number of objects");
}

/* The note names each net, and it has space for some. */
static void test_long_note(void)
{
    enum { NETS = 9 };
    char objects[NETS * 90] = "";
    mt_board();
    for (int i = 0; i < (int)NETS; ++i) {
        char net[90];
        (void)snprintf(net, sizeof net, "SHEET%d/A_LONG_NAME_OF_A_SUBSHEET/ANOTHER_NAME/SIGNAL", i);
        mt_track("F.Cu", at_mm(10, 10 + 5 * i), at_mm(40, 10 + 5 * i), 200 * UM, net);
        const size_t len = strlen(objects);
        (void)snprintf(objects + len, sizeof objects - len, "S:=%s ", net);
    }
    CHECK(mt_open(), "open a board with long names");
    const uint32_t item = mt_obligation(CP_OBL_CRITICAL_LAYERS, objects, -1, CP_OBL_SCALE);
    const char *note = mt_answer(item)->note;
    static const char rest[] = "uses F.Cu. This note has no space for the rest.";
    const size_t len = strlen(note);
    CHECK(len > 400U && len < (size_t)CP_MEASURE_NOTE_CAP && len > sizeof rest
          && strcmp(note + len - (sizeof rest - 1U), rest) == 0, "the end of the note");
    if (mt_failures() > 0) {
        printf("     %s\n", note);
    }
}

/* A step is complete only if it was complete each time. A later good step does not correct a bad one. */
static void test_steps(void)
{
    const unsigned one = CP_MEASURE_STEP_NEAR;
    const unsigned two = CP_MEASURE_STEP_EDGE;
    mt_board();
    CpMeasure *m = mt_work(open_plane(NULL, 0U));
    m->shown = 0U;
    m->missed = 0U;
    cp_measure_step(m, one, true);
    CHECK(m->shown == one && m->missed == 0U, "a complete step");
    cp_measure_step(m, one, false);
    cp_measure_step(m, one, true);
    cp_measure_step(m, two, false);
    CHECK(m->shown == one && m->missed == (one | two), "two steps that were not complete");
}

void test_measure_base(void)
{
    test_steps();
    test_long_note();
    test_note_of_each_answer();
    test_missing_objects();
    test_single_holes();
    test_plane_edge();
    test_pair_holes();
    test_relief();
    test_large_holes();
    test_way_of_round_pads();
}

void test_measure_fix(void)
{
    test_measure_trial();
    test_measure_room();
}
