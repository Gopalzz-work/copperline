#include "measure_testing.h"
#include <stdio.h>
#include <stdlib.h>

/* Lengths, vias and distances of single nets and objects. */

/* A part with one pad on the top: a circle with this size. */
static void pin(const char *name, CpBoardPoint at, int32_t size, const char *net)
{
    mt_add("(footprint \"T:P1\" (layer \"F.Cu\") (uuid %s) (at %.6f %.6f)\n"
           "(property \"Reference\" \"%s\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"1\" smd circle (at 0 0) (size %.6f %.6f) (layers \"F.Cu\" \"F.Mask\")\n"
           " (net \"%s\") (uuid %s_1)))\n",
           name, (double)at.x / 1e6, (double)at.y / 1e6, name, (double)size / 1e6,
           (double)size / 1e6, net, name);
}

/* ---- The routed length, compared with KiCad ----------------------------------------------- */

/* Each net has one special shape. All numbers of the table are from KiCad 10.0.9: a custom rule
 * with the constraint "length", and kicad-cli pcb drc for this board. The search of the limit
 * where the violation ends gives each length to 1 nm. */
static void kicad_nets(void)
{
    /* BEND: a quarter of a circle with the radius of 5 mm between two lines. */
    pin("A1", (CpBoardPoint){10 * MM, 10 * MM}, MM, "BEND");
    mt_track("F.Cu", (CpBoardPoint){10 * MM, 10 * MM}, (CpBoardPoint){15 * MM, 10 * MM}, 200 * UM,
             "BEND");
    mt_add("(arc (start 15 10) (mid 18.535534 11.464466) (end 20 15) (width 0.2) (layer \"F.Cu\")"
           " (net \"BEND\") (uuid bend))\n");
    mt_track("F.Cu", (CpBoardPoint){20 * MM, 15 * MM}, (CpBoardPoint){20 * MM, 18 * MM}, 200 * UM,
             "BEND");
    pin("A2", (CpBoardPoint){20 * MM, 18 * MM}, MM, "BEND");
    /* INNER: a via in the pad, a trace on an inner layer, and a via beside the other pad. */
    pin("B1", (CpBoardPoint){30 * MM, 10 * MM}, MM, "INNER");
    mt_via("b1", (CpBoardPoint){30 * MM, 10 * MM}, "INNER");
    mt_track("In1.Cu", (CpBoardPoint){30 * MM, 10 * MM}, (CpBoardPoint){40 * MM, 12 * MM},
             200 * UM, "INNER");
    mt_via("b2", (CpBoardPoint){40 * MM, 12 * MM}, "INNER");
    mt_track("F.Cu", (CpBoardPoint){40 * MM, 12 * MM}, (CpBoardPoint){42 * MM, 12 * MM},
             200 * UM, "INNER");
    pin("B2", (CpBoardPoint){42 * MM, 12 * MM}, MM, "INNER");
    /* EDGE: the trace ends in the pad, but not in its middle. */
    pin("C1", (CpBoardPoint){50 * MM, 10 * MM}, 2 * MM, "EDGE");
    mt_track("F.Cu", (CpBoardPoint){50500 * UM, 10300 * UM}, (CpBoardPoint){60 * MM, 14 * MM},
             200 * UM, "EDGE");
    pin("C2", (CpBoardPoint){60 * MM, 14 * MM}, MM, "EDGE");
    /* FORK: one trace starts in the middle of another one. */
    pin("D1", (CpBoardPoint){10 * MM, 30 * MM}, MM, "FORK");
    pin("D2", (CpBoardPoint){30 * MM, 30 * MM}, MM, "FORK");
    pin("D3", (CpBoardPoint){20 * MM, 35 * MM}, MM, "FORK");
    mt_track("F.Cu", (CpBoardPoint){10 * MM, 30 * MM}, (CpBoardPoint){30 * MM, 30 * MM}, 200 * UM,
             "FORK");
    mt_track("F.Cu", (CpBoardPoint){20 * MM, 30 * MM}, (CpBoardPoint){20 * MM, 35 * MM}, 200 * UM,
             "FORK");
    /* DIE: the pad gives the length from its copper to the chip. */
    mt_add("(footprint \"T:P1\" (layer \"F.Cu\") (uuid E1) (at 40 30)\n"
           "(property \"Reference\" \"E1\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"1\" smd rect (at 0 0) (size 1 1) (layers \"F.Cu\" \"F.Mask\")\n"
           " (net \"DIE\") (die_length 1.25) (uuid E1_1)))\n");
    mt_track("F.Cu", (CpBoardPoint){40 * MM, 30 * MM}, (CpBoardPoint){52 * MM, 30 * MM}, 200 * UM,
             "DIE");
    pin("E2", (CpBoardPoint){52 * MM, 30 * MM}, MM, "DIE");
}

/* The same for arcs. Coordinates are in millimetres. */
static void arc(const char *name, const char *points, const char *layer, const char *net)
{
    mt_add("(arc %s (width 0.25) (layer \"%s\") (net \"%s\") (uuid %s))\n", points, layer, net,
           name);
}

static void kicad_arcs(void)
{
    /* WAVE: two quarters of circles that start and end in the middle of a pad. */
    pin("F1", (CpBoardPoint){10 * MM, 40 * MM}, MM, "WAVE");
    arc("w1", "(start 10 40) (mid 11.464466 43.535534) (end 15 45)", "F.Cu", "WAVE");
    arc("w2", "(start 20 50) (mid 18.535534 46.464466) (end 15 45)", "F.Cu", "WAVE");
    pin("F2", (CpBoardPoint){20 * MM, 50 * MM}, MM, "WAVE");
    /* TURN: the arcs end in vias, and the first arc has the other direction. */
    pin("G1", (CpBoardPoint){30 * MM, 40 * MM}, MM, "TURN");
    arc("t1", "(start 35 45) (mid 31.464466 43.535534) (end 30 40)", "F.Cu", "TURN");
    mt_track("F.Cu", (CpBoardPoint){38 * MM, 45 * MM}, (CpBoardPoint){35 * MM, 45 * MM}, 250 * UM,
             "TURN");
    mt_via("t2", (CpBoardPoint){38 * MM, 45 * MM}, "TURN");
    arc("t3", "(start 38 45) (mid 40.121320 44.121320) (end 41 42)", "B.Cu", "TURN");
    mt_via("t4", (CpBoardPoint){41 * MM, 42 * MM}, "TURN");
    arc("t5", "(start 41 42) (mid 42.5 40.5) (end 44 42)", "F.Cu", "TURN");
    pin("G2", (CpBoardPoint){44 * MM, 42 * MM}, 800 * UM, "TURN");
    /* RING: more than half of a circle, and an arc that is almost a straight line. */
    pin("H1", (CpBoardPoint){55 * MM, 45 * MM}, MM, "RING");
    arc("r1", "(start 55 45) (mid 60 50) (end 60 40)", "F.Cu", "RING");
    arc("r2", "(start 60 40) (mid 65 39.99) (end 70 40)", "F.Cu", "RING");
    pin("H2", (CpBoardPoint){70 * MM, 40 * MM}, MM, "RING");
    /* HOLE: a via on a pad with a hole, on the bottom side. */
    mt_add("(footprint \"T:P1\" (layer \"B.Cu\") (uuid K1) (at 75 50)\n"
           "(property \"Reference\" \"K1\" (at 0 0) (layer \"B.SilkS\"))\n"
           "(pad \"1\" thru_hole circle (at 0 0) (size 1.6 1.6) (drill 0.8)"
           " (layers \"*.Cu\" \"*.Mask\") (net \"HOLE\") (uuid K1_1)))\n");
    mt_via("k2", (CpBoardPoint){75 * MM, 51 * MM}, "HOLE");
    mt_track("In1.Cu", (CpBoardPoint){75 * MM, 51 * MM}, (CpBoardPoint){75 * MM, 60 * MM},
             250 * UM, "HOLE");
    mt_via("k3", (CpBoardPoint){75 * MM, 60 * MM}, "HOLE");
    mt_track("F.Cu", (CpBoardPoint){75 * MM, 60 * MM}, (CpBoardPoint){85 * MM, 60 * MM},
             250 * UM, "HOLE");
    pin("K4", (CpBoardPoint){85 * MM, 60 * MM}, MM, "HOLE");
}

typedef struct {
    const char *object;
    int64_t with_height;
    int64_t without;
} KicadLength;

static void expect_kicad(CpMeasureHeights heights)
{
    static const KicadLength lengths[] = {
        {"S:=BEND", 15853981, 15853981}, {"S:=INNER", 12685539, 12198039},
        {"S:=EDGE", 10195097, 10195097}, {"S:=FORK", 25000000, 25000000},
        {"S:=DIE", 13250000, 13250000}};
    for (size_t i = 0U; i < sizeof lengths / sizeof lengths[0]; ++i) {
        const uint32_t item = mt_obligation(CP_OBL_GENERAL_TRACE_LENGTH, lengths[i].object, 0,
                                            20 * MM);
        const int64_t length = heights == CP_MEASURE_HEIGHTS_COUNT ? lengths[i].with_height
                                                                   : lengths[i].without;
        mt_expect(item, length > 20 * MM ? CP_OBL_FAIL : CP_OBL_PASS, length, 0);
        CHECK(mt_judge(item)->measured.error < 20, "a small error for a simple net");
        CHECK(mt_judge(item)->measured.examined == 1U, "one net");
    }
}

static void test_length_of_kicad(void)
{
    mt_board();
    kicad_nets();
    CHECK(mt_open(), "open the nets");
    expect_kicad(CP_MEASURE_HEIGHTS_COUNT);
    mt_heights(CP_MEASURE_HEIGHTS_IGNORE);
    mt_again();
    kicad_nets();
    CHECK(mt_open(), "open the nets again");
    expect_kicad(CP_MEASURE_HEIGHTS_IGNORE);
    mt_heights(CP_MEASURE_HEIGHTS_UNKNOWN);
    mt_again();
    kicad_nets();
    CHECK(mt_open(), "open the nets without a known setting");
    const uint32_t flat = mt_obligation(CP_OBL_GENERAL_TRACE_LENGTH, "S:=BEND", 0, 20 * MM);
    const uint32_t high = mt_obligation(CP_OBL_GENERAL_TRACE_LENGTH, "S:=INNER", 0, 20 * MM);
    mt_expect(flat, CP_OBL_PASS, 15853981, 0);
    CHECK(mt_judge(high)->state == CP_OBL_NOT_CHECKED, "the setting is necessary for a via");
}

/* KiCad rounds the middle of an arc and its ends to whole nanometres in its own order. */
static void test_arcs_of_kicad(void)
{
    enum { ORDER = 15 };
    static const KicadLength lengths[] = {
        {"S:=WAVE", 15708302, 15708302}, {"S:=TURN", 23418750, 20278750},
        {"S:=RING", 33563660, 33563660}, {"S:=HOLE", 20570000, 19000000}};
    for (int round = 0; round < 2; ++round) {
        mt_board();
        mt_heights(round == 0 ? CP_MEASURE_HEIGHTS_COUNT : CP_MEASURE_HEIGHTS_IGNORE);
        kicad_arcs();
        CHECK(mt_open(), "open the arcs");
        for (size_t i = 0U; i < sizeof lengths / sizeof lengths[0]; ++i) {
            const uint32_t item = mt_obligation(CP_OBL_GENERAL_TRACE_LENGTH, lengths[i].object, 0,
                                                50 * MM);
            const int64_t length = round == 0 ? lengths[i].with_height : lengths[i].without;
            mt_expect(item, CP_OBL_PASS, length, ORDER);
            CHECK(llabs(mt_judge(item)->measured.low - length)
                      <= mt_judge(item)->measured.error, "inside the error");
        }
    }
}

/* A via in a pad on the top and one on the bottom, with a trace on In1.Cu. KiCad takes the height
 * to the pad that has the smaller address in its memory, so the error has the difference. */
static void test_via_of_two_pads(void)
{
    enum { TOP = 243750, BOTTOM = 1570 * UM - TOP };
    const CpBoardPoint both = {10 * MM, 10 * MM};
    const CpBoardPoint end = {20 * MM, 10 * MM};
    mt_board();
    mt_heights(CP_MEASURE_HEIGHTS_COUNT);
    pin("A1", both, MM, "TWO");
    mt_add("(footprint \"T:P1\" (layer \"B.Cu\") (uuid A2) (at 10 10)\n"
           "(property \"Reference\" \"A2\" (at 0 0) (layer \"B.SilkS\"))\n"
           "(pad \"1\" smd circle (at 0 0) (size 1 1) (layers \"B.Cu\") (net \"TWO\")"
           " (uuid A2_1)))\n");
    mt_via("a", both, "TWO");
    mt_track("In1.Cu", both, end, 200 * UM, "TWO");
    mt_via("b", end, "TWO");
    pin("B1", end, MM, "TWO");
    CHECK(mt_open(), "open a via with two pads");
    const uint32_t item = mt_obligation(CP_OBL_GENERAL_TRACE_LENGTH, "S:=TWO", 0, 50 * MM);
    const CpOblMeasurement *measured = &mt_judge(item)->measured;
    CHECK(measured->low - measured->error <= 10 * MM + 2 * TOP, "the height to the top");
    CHECK(measured->low + measured->error >= 10 * MM + TOP + BOTTOM, "the height to the bottom");
}

/* A rectangle that is larger than pin(). */
static void plate(const char *name, CpBoardPoint at, CpBoardPoint size, const char *angle,
                  const char *net)
{
    mt_add("(footprint \"T:P1\" (layer \"F.Cu\") (uuid %s) (at %.6f %.6f)\n"
           "(property \"Reference\" \"%s\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"1\" smd rect (at 0 0 %s) (size %.6f %.6f) (layers \"F.Cu\" \"F.Mask\")\n"
           " (net \"%s\") (uuid %s_1)))\n",
           name, (double)at.x / 1e6, (double)at.y / 1e6, name, angle, (double)size.x / 1e6,
           (double)size.y / 1e6, net, name);
}

/* A trace between the middle of a large pad and a small pad on its edge. In KiCad, a point on the
 * upper or right edge is not in the pad. */
static void kicad_edges(void)
{
    const CpBoardPoint size = {3200 * UM, 3200 * UM};
    /* UP: the small pad is on the upper edge, so the whole way becomes a straight line. */
    pin("A1", (CpBoardPoint){11 * MM, 12400 * UM}, 620 * UM, "UP");
    plate("A2", (CpBoardPoint){12500 * UM, 14 * MM}, size, "0", "UP");
    mt_track("F.Cu", (CpBoardPoint){11 * MM, 12500 * UM}, (CpBoardPoint){12500 * UM, 14 * MM},
             250 * UM, "UP");
    mt_track("F.Cu", (CpBoardPoint){11 * MM, 12400 * UM}, (CpBoardPoint){11 * MM, 12500 * UM},
             250 * UM, "UP");
    /* DOWN: the same way to the lower edge. All of it is in the pad, and KiCad does not cut it. */
    pin("B1", (CpBoardPoint){21 * MM, 15600 * UM}, 620 * UM, "DOWN");
    plate("B2", (CpBoardPoint){22500 * UM, 14 * MM}, size, "0", "DOWN");
    mt_track("F.Cu", (CpBoardPoint){21 * MM, 15500 * UM}, (CpBoardPoint){22500 * UM, 14 * MM},
             250 * UM, "DOWN");
    mt_track("F.Cu", (CpBoardPoint){21 * MM, 15600 * UM}, (CpBoardPoint){21 * MM, 15500 * UM},
             250 * UM, "DOWN");
    /* LEFT and BACK: the way leaves the pad, and comes back through the pad to its left edge. */
    static const char *const nets[2] = {"LEFT", "BACK"};
    for (int32_t i = 0; i < 2; ++i) {
        const int32_t x = (40 + 10 * i) * MM;
        const CpBoardPoint out = {x + 750 * UM, 12250 * UM};
        const CpBoardPoint edge = {x - 750 * UM, 14 * MM};
        plate(i == 0 ? "C1" : "E1", (CpBoardPoint){x, 14 * MM}, (CpBoardPoint){1500 * UM, 4 * MM},
              i == 0 ? "0" : "180", nets[i]);
        pin(i == 0 ? "C2" : "E2", edge, 600 * UM, nets[i]);
        mt_track("F.Cu", out, (CpBoardPoint){x, 14 * MM}, 200 * UM, nets[i]);
        mt_track("F.Cu", edge, out, 200 * UM, nets[i]);
    }
    /* TILT and ROUND: the small pad is on an edge that is not exact in KiCad. */
    const CpBoardPoint turned = {2828427, 2828427};
    plate("F1", (CpBoardPoint){60 * MM, 14 * MM}, turned, "45", "TILT");
    pin("F2", (CpBoardPoint){61 * MM, 15 * MM}, 600 * UM, "TILT");
    mt_track("F.Cu", (CpBoardPoint){60 * MM, 14 * MM}, (CpBoardPoint){60500 * UM, 15 * MM},
             200 * UM, "TILT");
    mt_track("F.Cu", (CpBoardPoint){60500 * UM, 15 * MM}, (CpBoardPoint){61 * MM, 15 * MM},
             200 * UM, "TILT");
    pin("G1", (CpBoardPoint){70 * MM, 14 * MM}, 3 * MM, "ROUND");
    pin("G2", (CpBoardPoint){71200 * UM, 14900 * UM}, 600 * UM, "ROUND");
    mt_track("F.Cu", (CpBoardPoint){70 * MM, 14 * MM}, (CpBoardPoint){70500 * UM, 14900 * UM},
             200 * UM, "ROUND");
    mt_track("F.Cu", (CpBoardPoint){70500 * UM, 14900 * UM}, (CpBoardPoint){71200 * UM, 14900 * UM},
             200 * UM, "ROUND");
    /* OUT and IN: a corner in the middle of the way, or the end of it, is on the round edge. */
    static const char *const rounds[2] = {"OUT", "IN"};
    for (int32_t i = 0; i < 2; ++i) {
        const CpBoardPoint middle = {(80 + 8 * i) * MM, 14 * MM};
        const CpBoardPoint edge = {middle.x + 900 * UM, middle.y + 1200 * UM};
        const CpBoardPoint far = {middle.x, middle.y - 2 * MM};
        pin(i == 0 ? "H1" : "K1", middle, 3 * MM, rounds[i]);
        pin(i == 0 ? "H2" : "K2", i == 0 ? far : edge, 400 * UM, rounds[i]);
        mt_track("F.Cu", middle, i == 0 ? edge : far, 200 * UM, rounds[i]);
        mt_track("F.Cu", i == 0 ? edge : far, i == 0 ? far : edge, 200 * UM, rounds[i]);
    }
}

static void test_edges_of_kicad(void)
{
    static const KicadLength lengths[] = {
        {"S:=UP", 2193171, 0}, {"S:=DOWN", 2200272, 0}, {"S:=LEFT", 3807886, 0},
        {"S:=BACK", 4958829, 0}, {"S:=TILT", 1618034, 0}, {"S:=ROUND", 1500015, 0},
        {"S:=OUT", 4824154, 0}, {"S:=IN", 5324154, 0}};
    mt_board();
    kicad_edges();
    CHECK(mt_open(), "open ways at the edge of a pad");
    for (size_t i = 0U; i < sizeof lengths / sizeof lengths[0]; ++i) {
        const uint32_t item = mt_obligation(CP_OBL_GENERAL_TRACE_LENGTH, lengths[i].object, 0,
                                            50 * MM);
        const CpOblMeasurement *measured = &mt_judge(item)->measured;
        CHECK(llabs(measured->low - lengths[i].with_height) <= measured->error,
              "inside the error");
        CHECK(i >= 3U || llabs(measured->low - lengths[i].with_height) < 100, "almost the same");
    }
}

/* A pad with a turned shape, for example an oval or a rectangle with round corners. */
static void turned_pad(const char *name, const char *at, const char *shape, const char *net)
{
    mt_add("(footprint \"T:P1\" (layer \"F.Cu\") (uuid %s) (at %s)\n"
           "(property \"Reference\" \"%s\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"1\" smd %s (layers \"F.Cu\" \"F.Mask\") (net \"%s\") (uuid %s_1)))\n",
           name, at, name, shape, net, name);
}

/* An arc crosses the round edge of a pad beside one of the points that KiCad has for the arc. The
 * point is not on the arc, and KiCad goes to the edge first and then to this point. The length is
 * then up to 0.5 um larger. It depends on the lines of KiCad for the edge, so it is a part of the
 * error. */
static void test_arcs_at_round_edges(void)
{
    static const KicadLength lengths[] = {
        {"S:=NEAR", 3359123, 0}, {"S:=OVAL", 2398246, 0}, {"S:=RECT", 8609514, 0}};
    mt_board();
    pin("A1", (CpBoardPoint){76638606, 4624025}, 647966, "NEAR");
    turned_pad("A2", "77.983519 1.892594",
               "roundrect (at 0 0 285) (size 0.675669 0.920127) (roundrect_rratio 0.25)", "NEAR");
    mt_add("(arc (start 76.638606 4.624025) (mid 76.764776 2.989327) (end 77.983519 1.892594)"
           " (width 0.2) (layer \"F.Cu\") (net \"NEAR\") (uuid a3))\n");
    pin("B1", (CpBoardPoint){28127218, 65851514}, 400 * UM, "OVAL");
    turned_pad("B2", "29.794633 64.250431", "oval (at 0 0 300) (size 0.957214 1.270333)", "OVAL");
    mt_add("(arc (start 28.127218 65.851514) (mid 28.768796 64.850883) (end 29.794633 64.250431)"
           " (width 0.2) (layer \"F.Cu\") (net \"OVAL\") (uuid b3))\n");
    /* RECT: a point is in the pad, and the arc beside it is not. */
    turned_pad("C1", "30.748566 2.503386", "rect (at 0 0 345) (size 0.620824 0.517982)", "RECT");
    mt_via("c4", (CpBoardPoint){33297549, 4955865}, "RECT");
    mt_track("In2.Cu", (CpBoardPoint){33297549, 4955865}, (CpBoardPoint){35093513, 4338690},
             300 * UM, "RECT");
    mt_via("c5", (CpBoardPoint){35093513, 4338690}, "RECT");
    turned_pad("C2", "35.093513 4.338690",
               "roundrect (at 0 0 60) (size 1.424940 1.212982) (roundrect_rratio 0.25)", "RECT");
    mt_add("(arc (start 30.748566 2.503386) (mid 32.611652 3.117870) (end 33.297549 4.955865)"
           " (width 0.2) (layer \"F.Cu\") (net \"RECT\") (uuid c3))\n");
    CHECK(mt_open(), "open arcs that end in pads with round edges");
    for (size_t i = 0U; i < sizeof lengths / sizeof lengths[0]; ++i) {
        const uint32_t item = mt_obligation(CP_OBL_GENERAL_TRACE_LENGTH, lengths[i].object, 0,
                                            50 * MM);
        const CpOblMeasurement *measured = &mt_judge(item)->measured;
        CHECK(llabs(measured->low - lengths[i].with_height) <= measured->error,
              "inside the error");
        CHECK(measured->error < 4 * UM, "an error of a known size");
    }
}

/* Three vias cut one arc: two at its start and one at its end. The length depends on their order,
 * and KiCad took the last one of the file first. */
static void test_orders_of_vias(void)
{
    static const int64_t kicad = 13817841;
    const CpBoardPoint points[4] = {
        {18160467, 8501598}, {20820304, 9198117}, {22597720, 8774598}, {24037334, 9546731}};
    mt_board();
    turned_pad("A1", "17.002421 9.478713", "oval (at 0 0 300) (size 1.303045 0.463890)", "THREE");
    turned_pad("A2", "24.037334 9.546731", "oval (at 0 0 75) (size 1.251964 0.669913)", "THREE");
    turned_pad("A3", "18.160467 9.303801",
               "roundrect (at 0 0 75) (size 0.756427 1.308687) (roundrect_rratio 0.25)", "THREE");
    mt_track("F.Cu", (CpBoardPoint){17002421, 9478713}, points[0], 300 * UM, "THREE");
    mt_via("a4", points[0], "THREE");
    mt_add("(arc (start 18.160467 8.501598) (mid 19.692376 8.078505) (end 20.820304 9.198117)"
           " (width 0.2) (layer \"B.Cu\") (net \"THREE\") (uuid a5))\n");
    mt_via("a6", points[1], "THREE");
    mt_track("In2.Cu", points[1], points[2], 400 * UM, "THREE");
    mt_track("In2.Cu", points[2], points[3], 200 * UM, "THREE");
    mt_via("a7", points[3], "THREE");
    mt_track("F.Cu", (CpBoardPoint){18160467, 9303801}, points[0], 200 * UM, "THREE");
    mt_add("(via (at 18.160467 8.501598) (size 0.5) (drill 0.25) (layers \"F.Cu\" \"B.Cu\")"
           " (net \"THREE\") (uuid a8))\n");
    CHECK(mt_open(), "open an arc with three vias");
    const uint32_t item = mt_obligation(CP_OBL_GENERAL_TRACE_LENGTH, "S:=THREE", 0, 50 * MM);
    const CpOblMeasurement *measured = &mt_judge(item)->measured;
    CHECK(llabs(measured->low - kicad) <= measured->error, "inside the error");
    CHECK(measured->error < 200, "a small error");
}

/* A pad with one arc from its middle. The length is from KiCad. */
typedef struct {
    const char *net;
    const char *shape;
    const char *more; /* What comes behind the layers. */
    const char *at;
    const char *points; /* The middle and the end of the arc. */
    int64_t length;
    int64_t error;      /* The largest one that is permitted for this shape. */
} PadArc;

#define SIDE_AT "67.249908 66.803"
#define SIDE_TO "(mid 67.757817 72.601304) (end 73.413465 73.976784)"
#define ROUND_AT "37.757373 28.92449"
#define ROUND_TO "(mid 36.424601 27.455311) (end 36.936189 25.538792)"
#define ROUND_MORE "(roundrect_rratio 0.4719)"
#define ROUND_SHAPE(x) \
    "roundrect (at 0 0 261.3) (size 1.848882 1.827524) (drill (offset " x " 0))"
#define FREE_SHAPE "custom (at 0 0) (size 0.3 0.3)"
#define FREE_MORE "(options (clearance outline) (anchor circle)) (primitives (gr_poly (pts" \
    " (xy -0.5 -0.4) (xy 0.7 -0.3) (xy 0.4 0.6) (xy -0.3 0.5)) (width 0) (fill yes)))"

/* KiCad gives an arc points that are up to 0.5 um beside it. It takes the place where the arc
 * crosses the edge of the pad, and goes to the first of these points outside. */
static void test_arcs_at_pads(void)
{
    static const PadArc arcs[] = {
        /* The place is behind the point, by a few nanometres more or less. */
        {"SIDE0", "rect (at 0 0 17) (size 1.5898 0.985) (drill (offset 0.318 0.098))", "",
         SIDE_AT, SIDE_TO, 12429694, 100},
        {"SIDE1", "rect (at 0 0 17) (size 1.5898 0.985) (drill (offset 0.3181 0.098))", "",
         SIDE_AT, SIDE_TO, 12429435, 100},
        {"SIDE2", "rect (at 0 0 17) (size 1.5898 0.985) (drill (offset 0.3177 0.098))", "",
         SIDE_AT, SIDE_TO, 12428482, 100},
        /* KiCad has lines for a round edge, so the place is not known better than to 5 um. */
        {"ROUND0", ROUND_SHAPE("0"), ROUND_MORE, ROUND_AT, ROUND_TO, 4129739, 3 * UM},
        {"ROUND1", ROUND_SHAPE("0.0011"), ROUND_MORE, ROUND_AT, ROUND_TO, 4129473, 3 * UM},
        {"ROUND2", ROUND_SHAPE("-0.001"), ROUND_MORE, ROUND_AT, ROUND_TO, 4129215, 3 * UM},
        /* One corner of four is round, and the arc crosses this one. */
        {"CUT", "roundrect (at 0 0 120) (size 1.04719 1.455591)",
         "(roundrect_rratio 0.241) (chamfer_ratio 0.378)"
         " (chamfer top_left bottom_left bottom_right)",
         "82.532758 37.800276", "(mid 81.138087 38.223117) (end 81.025704 39.676139)", 3084576,
         3 * UM},
        {"FREE0", FREE_SHAPE, FREE_MORE, "35.745 53.053203",
         "(mid 38.103514 50.899318) (end 40.874114 52.488527)", 6832365, 3 * UM},
        {"FREE1", FREE_SHAPE, FREE_MORE, "45.761 56.869177",
         "(mid 44.604207 57.935355) (end 44.786 59.498)", 3266194, 3 * UM},
        {"OVAL", "oval (at 0 0 17) (size 0.8336 0.6468)", "", "66.111981 17.094733",
         "(mid 66.448924 16.417023) (end 67.174468 16.632445)", 1640232, 4 * UM},
        {"SLOPE", "trapezoid (at 0 0 45) (size 1.5417 1.0052)", "(rect_delta 0 0.302)",
         "11.973 13.665", "(mid 11.592234 9.343709) (end 15.409 7.281952)", 9185947, 100}};
    const size_t count = sizeof arcs / sizeof arcs[0];
    mt_board();
    for (size_t i = 0U; i < count; ++i) {
        const PadArc *one = &arcs[i];
        mt_add("(footprint \"T:P1\" (layer \"F.Cu\") (uuid %s) (at %s)\n"
               "(property \"Reference\" \"%s\" (at 0 0) (layer \"F.SilkS\"))\n"
               "(pad \"1\" smd %s (layers \"F.Cu\") %s (net \"%s\") (uuid %s_1)))\n",
               one->net, one->at, one->net, one->shape, one->more, one->net, one->net);
        mt_add("(arc (start %s) %s (width 0.1) (layer \"F.Cu\") (net \"%s\") (uuid %s_2))\n",
               one->at, one->points, one->net, one->net);
    }
    CHECK(mt_open(), "open the pads with an arc");
    for (size_t i = 0U; i < count; ++i) {
        char object[16];
        (void)snprintf(object, sizeof object, "S:=%s", arcs[i].net);
        const uint32_t item = mt_obligation(CP_OBL_GENERAL_TRACE_LENGTH, object, 0, 50 * MM);
        const CpOblMeasurement *measured = &mt_judge(item)->measured;
        CHECK(llabs(measured->low - arcs[i].length) <= measured->error, arcs[i].net);
        CHECK(measured->error <= arcs[i].error, "the error is not larger than necessary");
        CHECK(measured->error >= 3 + 4, "a part for the edge of the pad and one for the arc");
    }
}

/* A short arc between a trapezoid and a round pad that are on each other. The way of KiCad depends on
 * the order of the two pads. KiCad 10.0.9 gives 0.380618 mm and 0.3806 mm (rounded to 0.1 um). The
 * error was 15 nm and 0.15 um too small. */
static void test_arcs_between_pads(void)
{
    static const struct {
        const char *net;
        const char *ends[2];
        const char *middle;
        const char *slope;
        const char *round;
        int64_t kicad;
        int64_t rounded;
    } arcs[2] = {
        {"BACK0", {"65.391774 3.393368", "65.197162 3.066277"}, "65.304759 3.2237",
         "(at 0 0 29.7) (size 0.9879 1.1679) (layers \"F.Cu\") (rect_delta 0.0557 0)",
         "0.7651 0.7651", 380618, 1},
        {"BACK1", {"40.46464 52.213738", "40.188511 52.475434"}, "40.351813 52.371216",
         "(at 0 0) (size 0.5529 0.9326) (layers \"F.Cu\") (rect_delta 0 0.1884)",
         "0.7634 0.7634", 380600, 50}};
    mt_board();
    for (int i = 0; i < 2; ++i) {
        const char *net = arcs[i].net;
        for (int k = 0; k < 2; ++k) {
            mt_add("(footprint \"T:P1\" (layer \"F.Cu\") (uuid %s_%d) (at %s)\n"
                   "(property \"Reference\" \"%s_%d\" (at 0 0) (layer \"F.SilkS\"))\n",
                   net, k, arcs[i].ends[k], net, k);
            if (k == 0) {
                mt_add("(pad \"1\" smd trapezoid %s", arcs[i].slope);
            } else {
                mt_add("(pad \"1\" smd circle (at 0 0) (size %s) (layers \"F.Cu\")", arcs[i].round);
            }
            mt_add(" (net \"%s\") (uuid %s_%dp)))\n", net, net, k);
        }
        mt_add("(arc (start %s) (mid %s) (end %s) (width 0.1) (layer \"F.Cu\") (net \"%s\")"
               " (uuid %s_arc))\n", arcs[i].ends[0], arcs[i].middle, arcs[i].ends[1], net, net);
    }
    CHECK(mt_open(), "open the arcs between two pads");
    for (int i = 0; i < 2; ++i) {
        char object[16];
        (void)snprintf(object, sizeof object, "S:=%s", arcs[i].net);
        const uint32_t item = mt_obligation(CP_OBL_GENERAL_TRACE_LENGTH, object, 0, 50 * MM);
        const CpOblMeasurement *measured = &mt_judge(item)->measured;
        CHECK(llabs(measured->low - arcs[i].kicad) + arcs[i].rounded <= measured->error, object);
        CHECK(measured->error <= 10 * UM, "the error is not larger than necessary");
    }
}

/* ---- Length and vias ---------------------------------------------------------------------- */

static void two_nets(int32_t length)
{
    pin("A1", (CpBoardPoint){10 * MM, 10 * MM}, MM, "A");
    pin("A2", (CpBoardPoint){10 * MM + length, 10 * MM}, MM, "A");
    mt_track("F.Cu", (CpBoardPoint){10 * MM, 10 * MM}, (CpBoardPoint){10 * MM + length, 10 * MM},
             200 * UM, "A");
    pin("B1", (CpBoardPoint){10 * MM, 20 * MM}, MM, "B");
    pin("B2", (CpBoardPoint){25 * MM, 20 * MM}, MM, "B");
    mt_track("F.Cu", (CpBoardPoint){10 * MM, 20 * MM}, (CpBoardPoint){20 * MM, 20 * MM}, 200 * UM,
             "B");
    mt_via("b1", (CpBoardPoint){20 * MM, 20 * MM}, "B");
    mt_via("b2", (CpBoardPoint){20500 * UM, 20 * MM}, "B");
    mt_track("F.Cu", (CpBoardPoint){20 * MM, 20 * MM}, (CpBoardPoint){25 * MM, 20 * MM}, 200 * UM,
             "B");
}

static void test_range(void)
{
    mt_board();
    two_nets(30 * MM);
    CHECK(mt_open(), "open two nets");
    const uint32_t one = mt_obligation(CP_OBL_GENERAL_TRACE_LENGTH, "S:=A", 0, 25 * MM);
    const uint32_t both = mt_obligation(CP_OBL_GENERAL_TRACE_LENGTH, "S:=A S:=B", 20 * MM, -1);
    const uint32_t vias = mt_obligation(CP_OBL_GENERAL_VIA_COUNT, "S:=A S:=B", CP_OBL_SCALE,
                                        2 * CP_OBL_SCALE);
    mt_expect(one, CP_OBL_FAIL, 30 * MM, 0);
    CHECK(mt_note_has(one, "A is 30 mm long."), "the note");
    CHECK(mt_place_near(one, (CpBoardPoint){10 * MM, 10 * MM}, 0), "the place");
    CHECK(mt_judge(both)->state == CP_OBL_FAIL, "B is too short");
    CHECK(mt_judge(both)->measured.low == 15 * MM && mt_judge(both)->measured.high == 30 * MM,
          "the two ends of the range");
    CHECK(mt_note_has(both, "B is 15 mm long. A is 30 mm long."), "both nets in the note");
    CHECK(mt_judge(vias)->state == CP_OBL_FAIL, "A has no via");
    CHECK(mt_judge(vias)->measured.low == 0
          && mt_judge(vias)->measured.high == 2 * CP_OBL_SCALE, "0 to 2 vias");
    CHECK(mt_note_has(vias, "A has 0 vias. B has 2 vias."), "the numbers in the note");
    /* A net with another role gives no length. */
    const uint32_t role = mt_obligation(CP_OBL_GENERAL_TRACE_LENGTH, "S:=B V:=A R:=GND", 0,
                                        25 * MM);
    CHECK(mt_judge(role)->measured.high == 15 * MM, "only the subject");
    const uint32_t part = mt_obligation(CP_OBL_GENERAL_VIA_COUNT, "S:B1", 0, CP_OBL_SCALE);
    mt_expect(part, CP_OBL_FAIL, 2 * CP_OBL_SCALE, 0);
    mt_again();
    two_nets(24 * MM);
    CHECK(mt_open(), "open a shorter net");
    mt_expect(one, CP_OBL_PASS, 24 * MM, 0);
}

/* A pin with a plated hole where the net changes its layer, and a via at this distance. */
static void pin_and_via(const char *net, int32_t y, bool hole, int32_t distance)
{
    const CpBoardPoint middle = {20 * MM, y};
    char name[16];
    (void)snprintf(name, sizeof name, "%s1", net);
    pin(name, (CpBoardPoint){10 * MM, y}, MM, net);
    if (hole) {
        mt_add("(footprint \"T:H1\" (layer \"F.Cu\") (uuid %sh) (at 20 %.6f)\n"
               "(property \"Reference\" \"%sh\" (at 0 0) (layer \"F.SilkS\"))\n"
               "(pad \"1\" thru_hole circle (at 0 0) (size 1.6 1.6) (drill 0.8)"
               " (layers \"*.Cu\" \"*.Mask\") (net \"%s\") (uuid %sh_1)))\n",
               net, (double)y / 1e6, net, net, net);
    }
    if (distance >= 0) {
        (void)snprintf(name, sizeof name, "%sv", net);
        mt_via(name, (CpBoardPoint){middle.x + distance, y}, net);
    }
    mt_track("F.Cu", (CpBoardPoint){10 * MM, y}, middle, 200 * UM, net);
    mt_track("B.Cu", middle, (CpBoardPoint){30 * MM, y}, 200 * UM, net);
    mt_add("(footprint \"T:P1\" (layer \"B.Cu\") (uuid %s2) (at 30 %.6f)\n"
           "(property \"Reference\" \"%s2\" (at 0 0) (layer \"B.SilkS\"))\n"
           "(pad \"1\" smd circle (at 0 0) (size 1 1) (layers \"B.Cu\") (net \"%s\")"
           " (uuid %s2_1)))\n", net, (double)y / 1e6, net, net, net);
}

/* The numbers of KiCad 10.0.9 for "via_count": a pin is no via, also with traces on two layers. */
static void test_vias_of_pins(void)
{
    static const char *const nets[3] = {"S:=PIN", "S:=BOTH", "S:=ALONE"};
    static const int64_t counts[3] = {0, 1, 1};
    mt_board();
    pin_and_via("PIN", 10 * MM, true, -1);
    pin_and_via("BOTH", 20 * MM, true, 600 * UM);
    pin_and_via("ALONE", 30 * MM, false, 0);
    CHECK(mt_open(), "open the pins and vias");
    for (size_t i = 0U; i < 3U; ++i) {
        const uint32_t item = mt_obligation(CP_OBL_GENERAL_VIA_COUNT, nets[i], 0,
                                            9 * CP_OBL_SCALE);
        mt_expect(item, CP_OBL_PASS, counts[i] * CP_OBL_SCALE, 0);
    }
}

static void test_open_nets(void)
{
    mt_board();
    pin("A1", (CpBoardPoint){10 * MM, 10 * MM}, MM, "A");
    pin("A2", (CpBoardPoint){20 * MM, 10 * MM}, MM, "A");
    mt_two_pads("R1", "0", (CpBoardPoint){40 * MM, 20 * MM}, 0, "", "");
    mt_plane("Z", "F.Cu", (CpBoardBox){{50 * MM, 10 * MM}, {60 * MM, 20 * MM}}, NULL, 0U);
    CHECK(mt_open(), "open a net without a trace");
    const uint32_t length = mt_obligation(CP_OBL_GENERAL_TRACE_LENGTH, "S:=A", 0, 25 * MM);
    CHECK(mt_judge(length)->state == CP_OBL_NOT_CHECKED, "not routed");
    CHECK(mt_note_has(length, "A is not completely routed."), "the note");
    const uint32_t vias = mt_obligation(CP_OBL_GENERAL_VIA_COUNT, "S:=A", 0, CP_OBL_SCALE);
    CHECK(mt_judge(vias)->state == CP_OBL_NOT_CHECKED, "the number of vias is not final");
    const uint32_t none = mt_obligation(CP_OBL_GENERAL_TRACE_LENGTH, "S:R1.1", 0, 25 * MM);
    CHECK(mt_judge(none)->state == CP_OBL_NOT_CHECKED, "a pad without a net");
    CHECK(mt_note_has(none, "There is no net that the check can measure."), "the reason");
    const uint32_t zone = mt_obligation(CP_OBL_GENERAL_TRACE_LENGTH, "S:=Z", 0, 25 * MM);
    CHECK(mt_note_has(zone, "This does not include its zones and shapes."), "a zone is no trace");
    const uint32_t person = mt_obligation(CP_OBL_GENERAL_PERSON_CHECK, "S:R1", -1, -1);
    CHECK(!mt_judge(person)->measured.ran, "a person must do this check");
}

/* ---- The distance of objects --------------------------------------------------------------- */

static void distances(int32_t x)
{
    pin("A1", (CpBoardPoint){10 * MM, 40 * MM}, MM, "A");
    mt_two_pads("R1", "33", (CpBoardPoint){x, 40 * MM}, 0, "A", "B");
    mt_two_pads("R2", "33", (CpBoardPoint){40 * MM, 40 * MM}, 0, "C", "D");
    mt_via("v", (CpBoardPoint){20 * MM, 50 * MM}, "C");
    mt_add("(segment (start 20 50) (end 60 50) (width 0.2) (layer \"B.Cu\") (net \"C\")"
           " (uuid t))\n");
    mt_add("(zone (net \"E\") (layer \"F.Cu\") (uuid z) (hatch edge 0.5) (connect_pads"
           " (clearance 0.2)) (min_thickness 0.2) (fill yes (thermal_gap 0.3)"
           " (thermal_bridge_width 0.3)) (polygon (pts (xy 70 40) (xy 80 40) (xy 80 50)"
           " (xy 70 50))) (filled_polygon (layer \"F.Cu\") (pts (xy 70 40) (xy 80 40) (xy 80 50)"
           " (xy 70 50))))\n");
    mt_add("(zone (net \"F\") (layer \"F.Cu\") (uuid u) (hatch edge 0.5) (connect_pads"
           " (clearance 0.2)) (min_thickness 0.2) (fill (thermal_gap 0.3)"
           " (thermal_bridge_width 0.3)) (polygon (pts (xy 70 60) (xy 80 60) (xy 80 70)"
           " (xy 70 70)))"
           ")\n");
    mt_add("(footprint \"T:H\" (layer \"F.Cu\") (uuid H1) (at 90 70)\n"
           "(property \"Reference\" \"H1\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"\" np_thru_hole circle (at 0 0) (size 3 3) (drill 3)"
           " (layers \"*.Cu\" \"*.Mask\")"
           " (uuid H1_1)))\n");
}

static void test_distance(void)
{
    mt_board();
    mt_filled(MT_FILLED_EMPTY);
    distances(20 * MM);
    CHECK(mt_open(), "open the objects");
    /* The pad of A1 ends at 10.5 mm. The pads of R1 are from 18.8 to 19.6 and 20.4 to 21.2. */
    const uint32_t parts = mt_obligation(CP_OBL_GENERAL_DISTANCE, "S:A1 A:R1", -1, 5 * MM);
    mt_expect(parts, CP_OBL_FAIL, 8300 * UM, 2);
    CHECK(mt_note_has(parts, "A1 is 8.3 mm from R1."), "the note");
    CHECK(mt_place_near(parts, (CpBoardPoint){10500 * UM, 40 * MM}, 2), "the place");
    const uint32_t pins = mt_obligation(CP_OBL_GENERAL_DISTANCE, "S:A1.1 A:R1.2 V:R2 R:=C",
                                        5 * MM, 25 * MM);
    /* To pad 2 it is 9.9 mm. The other part starts at 38.8 mm. The ground net does not count. */
    CHECK(mt_judge(pins)->state == CP_OBL_FAIL, "R2 is too far away");
    CHECK(llabs(mt_judge(pins)->measured.low - 9900 * UM) <= 2
          && llabs(mt_judge(pins)->measured.high - 28300 * UM) <= 2, "the two ends of the range");
    CHECK(mt_note_has(pins, "A1.1 is 9.9 mm from R1.2. A1.1 is 28.3 mm from R2."), "both");
    CHECK(mt_judge(pins)->measured.examined == 2U, "two pairs of objects");
    CHECK(mt_judge(pins)->measured.place_count == 2U, "two places");
    /* On all layers: the track on the bottom starts at the via, and its copper at 49.9 mm. */
    const uint32_t track = mt_obligation(CP_OBL_GENERAL_DISTANCE, "S:-t A:R2", 5 * MM, -1);
    mt_expect(track, CP_OBL_PASS, 9450 * UM, 2);
    const uint32_t via = mt_obligation(CP_OBL_GENERAL_DISTANCE, "S:@v A:#z", 60 * MM, -1);
    mt_expect(via, CP_OBL_FAIL, 49700 * UM, 2);
    CHECK(mt_note_has(via, "a via of C is 49.7 mm from a zone of E."), "a via and a zone");
    const uint32_t net = mt_obligation(CP_OBL_GENERAL_DISTANCE, "S:=C A:R1.2", 5 * MM, -1);
    /* From the middle of the via: 0.4 mm to the side and 9.55 mm up, less its radius of 0.3 mm. */
    mt_expect(net, CP_OBL_PASS, 9258373, 2);
    mt_again();
    distances(13 * MM);
    CHECK(mt_open(), "open the moved part");
    mt_expect(parts, CP_OBL_PASS, 1300 * UM, 2);
    mt_expect(track, CP_OBL_PASS, 9450 * UM, 2);
}

/* A part on each side of the pad, with the near pad first or last. */
static void test_distance_around(void)
{
    static const CpBoardPoint places[] = {
        {30 * MM, 40 * MM}, {40 * MM, 30 * MM}, {50 * MM, 40 * MM}, {40 * MM, 50 * MM}};
    for (size_t i = 0U; i < 8U; ++i) {
        const CpBoardPoint at = places[i / 2U];
        const bool level = (bool)(i / 2U % 2U == 0U);
        mt_board();
        pin("A1", (CpBoardPoint){40 * MM, 40 * MM}, MM, "A");
        mt_two_pads("R1", "33", at, (level ? 0 : 90) + (i % 2U == 0U ? 0 : 180), "B", "C");
        CHECK(mt_open(), "open a part beside the pad");
        const uint32_t item = mt_obligation(CP_OBL_GENERAL_DISTANCE, "S:A1 A:R1", 9 * MM, -1);
        /* 10 mm less 0.5 mm, 0.8 mm to the middle of the pad and 0.4 mm of the pad. */
        mt_expect(item, CP_OBL_FAIL, 8300 * UM, 2);
    }
}

/* An arc has a larger error than two rectangles, in each order. */
static void test_distance_errors(void)
{
    mt_board();
    mt_add("(arc (start 16 38) (mid 17 40) (end 16 42) (width 0.2) (layer \"F.Cu\") (net \"A\")"
           " (uuid near))\n");
    mt_add("(arc (start 56 38) (mid 57 40) (end 56 42) (width 0.2) (layer \"F.Cu\") (net \"A\")"
           " (uuid far))\n");
    mt_two_pads("R1", "33", (CpBoardPoint){20 * MM, 40 * MM}, 0, "E", "B");
    mt_two_pads("R2", "33", (CpBoardPoint){25 * MM, 40 * MM}, 0, "C", "D");
    CHECK(mt_open(), "open arcs and pads");
    static const char *const objects[] = {"S:R1 A:R2", "S:R1 A:-near", "S:R1 A:R2 A:-far",
                                          "S:R1 A:-near A:R2"};
    int64_t errors[4] = {0, 0, 0, 0};
    for (size_t i = 0U; i < 4U; ++i) {
        const uint32_t item = mt_obligation(CP_OBL_GENERAL_DISTANCE, objects[i], 1 * MM, -1);
        errors[i] = mt_judge(item)->measured.error;
    }
    CHECK(errors[1] > 0 && errors[0] == 0, "an arc is not exact, and pads beside each other are");
    CHECK(errors[2] == errors[1] && errors[3] == errors[1], "the largest error counts");
    /* A part with the role of a reference is an object like each other one. */
    const uint32_t reference = mt_obligation(CP_OBL_GENERAL_DISTANCE, "S:R1 A:-far R:R2",
                                             5 * MM, -1);
    CHECK(mt_judge(reference)->state == CP_OBL_FAIL
              && mt_judge(reference)->measured.low == 2600 * UM, "R2 is the nearest");
}

static void test_distance_open(void)
{
    mt_board();
    distances(20 * MM);
    CHECK(mt_open(), "open the objects");
    const uint32_t hole = mt_obligation(CP_OBL_GENERAL_DISTANCE, "S:A1 A:H1", -1, 5 * MM);
    CHECK(mt_judge(hole)->state == CP_OBL_NOT_CHECKED, "a hole has no copper");
    CHECK(mt_judge(hole)->measured.skipped == 1U, "nothing was compared");
    CHECK(mt_note_has(hole, "A1 and H1 could not be compared."), "the note");
    /* Nobody says that KiCad filled the zone. */
    const uint32_t zone = mt_obligation(CP_OBL_GENERAL_DISTANCE, "S:A1 A:#u", -1, 5 * MM);
    CHECK(mt_judge(zone)->state == CP_OBL_NOT_CHECKED, "a zone without a fill");
    CHECK(!mt_judge(zone)->measured.has_value, "no value");
    /* The net of this zone also has a pad, but the zone can be nearer. */
    mt_again();
    distances(20 * MM);
    pin("F1", (CpBoardPoint){75 * MM, 75 * MM}, MM, "F");
    CHECK(mt_open(), "open a pad on the net of the zone");
    const uint32_t both = mt_obligation(CP_OBL_GENERAL_DISTANCE, "S:A1 A:=F", -1, 5 * MM);
    CHECK(mt_judge(both)->state == CP_OBL_NOT_CHECKED && !mt_judge(both)->measured.has_value,
          "the distance to the pad is no result");
    mt_filled(MT_FILLED_EMPTY);
    mt_again();
    distances(20 * MM);
    CHECK(mt_open(), "open the board after a fill");
    CHECK(mt_judge(zone)->state == CP_OBL_NOT_CHECKED, "a zone without copper has no distance");
    const uint32_t some = mt_obligation(CP_OBL_GENERAL_DISTANCE, "S:A1 A:H1 A:R1", -1, 5 * MM);
    CHECK(mt_judge(some)->state == CP_OBL_FAIL, "a violation is there without the hole");
    const uint32_t missing = mt_obligation(CP_OBL_GENERAL_DISTANCE, "S:A1 A:R9", -1, 5 * MM);
    CHECK(mt_judge(missing)->state == CP_OBL_NOT_CHECKED, "a part that is not there");
    CHECK(mt_note_has(missing, "There are no two objects that the check can compare."), "the note");
    mt_filled(MT_FILLED_ALL);
}

/* The fan-out of a part that both nets connect to does not count: A and B start at R1 with a
 * distance of 0.8 mm, go apart, and then run at 1.8 mm from edge to edge. */
static void test_distance_of_nets(void)
{
    mt_board();
    mt_two_pads("R1", "33", (CpBoardPoint){20 * MM, 40 * MM}, 0, "A", "B");
    const CpBoardPoint left[] = {{19200 * UM, 40 * MM}, {19 * MM, 41 * MM}, {19 * MM, 55 * MM}};
    const CpBoardPoint right[] = {{20800 * UM, 40 * MM}, {21 * MM, 41 * MM}, {21 * MM, 55 * MM}};
    for (size_t i = 0U; i < 2U; ++i) {
        mt_track("F.Cu", left[i], left[i + 1U], 200 * UM, "A");
        mt_track("F.Cu", right[i], right[i + 1U], 200 * UM, "B");
    }
    CHECK(mt_open(), "open two nets of one part");
    const uint32_t nets = mt_obligation(CP_OBL_GENERAL_DISTANCE, "S:=A A:=B", 1 * MM, -1);
    mt_expect(nets, CP_OBL_PASS, 1800 * UM, 2);
    CHECK(mt_note_has(nets, "A is 1.8 mm from B."), "the note");
    const uint32_t pads = mt_obligation(CP_OBL_GENERAL_DISTANCE, "S:R1.1 A:R1.2", 1 * MM, -1);
    mt_expect(pads, CP_OBL_FAIL, 800 * UM, 2);
}

/* An antenna: pad 1 with a line and then a polygon to x + 11 mm. Pad 2 is alone. */
static void antenna(int32_t x, const char *more)
{
    mt_add("(footprint \"T:ANT\" (layer \"F.Cu\") (uuid AE1) (at %.6f 40)\n"
           "(property \"Reference\" \"AE1\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(fp_poly (pts (xy 9 -2) (xy 11 -2) (xy 11 2) (xy 9 2)) (stroke (width 0) (type solid))"
           " (fill solid) (layer \"F.Cu\") (uuid AE1_p))\n"
           "(fp_line (start 0 0) (end 10 0) (stroke (width 0.5) (type solid)) (layer \"F.Cu\")"
           " (uuid AE1_l))\n%s"
           "(pad \"1\" smd rect (at 0 0) (size 1 1) (layers \"F.Cu\") (net \"ANT\")"
           " (uuid AE1_1))\n"
           "(pad \"2\" smd rect (at 0 5) (size 1 1) (layers \"F.Cu\") (net \"B\")"
           " (uuid AE1_2)))\n", (double)x / 1e6, more);
}

/* Drawn copper of a footprint is copper of the part, of the pin that it touches, and of the net of
 * this pin. The polygon ends at 31 mm, and the pads of R1 start at 31.8 mm. */
static void test_distance_of_drawn_copper(void)
{
    static const char *const objects[] = {"S:AE1 A:R1", "S:AE1.1 A:R1", "S:=ANT A:=A",
                                          "S:R1.1 A:AE1.1", "S:=A A:=ANT", "S:AE1.2 A:R1.1"};
    for (size_t i = 0U; i < 6U; ++i) {
        mt_board();
        antenna(20 * MM, "");
        mt_two_pads("R1", "33", (CpBoardPoint){33 * MM, 40 * MM}, 0, "A", "D");
        CHECK(mt_open(), "open an antenna");
        const uint32_t item = mt_obligation(CP_OBL_GENERAL_DISTANCE, objects[i], 5 * MM, -1);
        if (i < 5U) {
            mt_expect(item, CP_OBL_FAIL, 800 * UM, 2);
        } else {
            CHECK(mt_judge(item)->state == CP_OBL_PASS, "the other pin has no drawn copper");
        }
        mt_again();
        antenna(15 * MM, "");
        mt_two_pads("R1", "33", (CpBoardPoint){33 * MM, 40 * MM}, 0, "A", "D");
        CHECK(mt_open(), "move the antenna");
        CHECK(i == 5U || mt_judge(item)->measured.low == 5800 * UM, "the new distance");
    }
}

/* A part with both nets has a fan-out. Its drawn copper can be in it, so a distance from there is
 * not certain. Drawn copper on pads of both nets connects them, as in a net tie. */
static void test_distance_of_shared_part(void)
{
    static const int32_t places[] = {40, 60};
    for (size_t i = 0U; i < 4U; ++i) {
        const bool tie = (bool)(i >= 2U);
        mt_board();
        antenna(20 * MM, tie ? "(fp_line (start 0 0) (end 0 5) (stroke (width 0.5) (type solid))"
                               " (layer \"F.Cu\") (uuid AE1_n))\n" : "");
        mt_two_pads("R1", "33", (CpBoardPoint){places[i % 2U] * MM, 40 * MM}, 0, "B", "D");
        mt_two_pads("R2", "33", (CpBoardPoint){51 * MM, 40 * MM}, 0, "ANT", "E");
        CHECK(mt_open(), "open an antenna with two nets, and two parts");
        const uint32_t nets = mt_obligation(CP_OBL_GENERAL_DISTANCE, "S:=ANT A:=B", 5 * MM, -1);
        /* From R2 to R1: 10.2 mm, or 8.2 mm on the other side. From the polygon to R1: 7.8 mm. */
        if (i == 0U) {
            CHECK(mt_judge(nets)->state == CP_OBL_NOT_CHECKED, "the polygon is nearer");
            CHECK(mt_note_has(nets, "ANT and B could not be compared."), "the note");
        } else {
            mt_expect(nets, CP_OBL_PASS, i == 2U ? 10200 * UM : 8200 * UM, 2);
        }
    }
}

/* A text on copper has no outline in the index, so it makes the result uncertain if it can be
 * nearer. */
static void test_distance_of_text(void)
{
    static const char *const places[] = {"-9 0", "11 0"};
    for (size_t i = 0U; i < 4U; ++i) {
        char text[256];
        (void)snprintf(text, sizeof text, "(fp_text user \"ABCD\" (at %s) (layer \"%s\")"
                       " (uuid AE1_t) (effects (font (size 1 1) (thickness 0.15))))\n",
                       places[i % 2U], i < 2U ? "F.Cu" : "F.SilkS");
        mt_board();
        antenna(20 * MM, text);
        mt_two_pads("R1", "33", (CpBoardPoint){33 * MM, 40 * MM}, 0, "A", "D");
        CHECK(mt_open(), "open an antenna with a text");
        const uint32_t item = mt_obligation(CP_OBL_GENERAL_DISTANCE, "S:R1 A:AE1", 500 * UM, -1);
        CHECK(mt_judge(item)->state == (i == 1U ? CP_OBL_NOT_CHECKED : CP_OBL_PASS),
              "only a near text on copper has an effect");
    }
    mt_board();
    antenna(20 * MM, "(fp_text_box \"ABCD\" (start -9 0) (end -5 2) (layer \"F.Cu\") (uuid AE1_t)"
                     " (effects (font (size 1 1) (thickness 0.15))))\n");
    mt_two_pads("R1", "33", (CpBoardPoint){33 * MM, 40 * MM}, 0, "A", "D");
    CHECK(mt_open(), "open an antenna with a text box");
    const uint32_t box = mt_obligation(CP_OBL_GENERAL_DISTANCE, "S:R1 A:AE1", 500 * UM, -1);
    CHECK(mt_judge(box)->state == CP_OBL_NOT_CHECKED, "the place of the box is not known");
}

void test_measure_general(void)
{
    test_length_of_kicad();
    test_arcs_of_kicad();
    test_via_of_two_pads();
    test_edges_of_kicad();
    test_arcs_at_round_edges();
    test_orders_of_vias();
    test_arcs_at_pads();
    test_arcs_between_pads();
    test_range();
    test_vias_of_pins();
    test_open_nets();
    test_distance();
    test_distance_around();
    test_distance_errors();
    test_distance_open();
    test_distance_of_nets();
    test_distance_of_drawn_copper();
    test_distance_of_shared_part();
    test_distance_of_text();
}
