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
    CpMeasureCover cover = {.pair = {one != NULL ? mt_net(one) : CP_BOARD_NONE,
                                     two != NULL ? mt_net(two) : CP_BOARD_NONE}};
    CHECK(cp_measure_cover(m, mt_net("GND"), 1U, &cover), "a cover of the plane");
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
    const CpBoardPoint line[2] = {at_mm(10, 40), at_mm(80, 40)};
    const CpGeomShape shape = {line, 2U, 0, false};
    CHECK(cp_measure_openings(m, &cover, &shape, &openings) && openings.count == 2U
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

void test_measure_base(void)
{
    test_single_holes();
    test_plane_edge();
    test_pair_holes();
    test_relief();
    test_way_of_round_pads();
}

void test_measure_fix(void)
{
    test_measure_trial();
}
