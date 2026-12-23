#include "measure_testing.h"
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
    CHECK(errors[1] > errors[0] && errors[0] > 0, "an arc is not exact");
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
    /* The distance to a zone without a fill is too large, so it can be a wrong violation. */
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
    const uint32_t some = mt_obligation(CP_OBL_GENERAL_DISTANCE, "S:A1 A:H1 A:R1", -1, 5 * MM);
    CHECK(mt_judge(some)->state == CP_OBL_FAIL, "a violation is there without the hole");
    const uint32_t missing = mt_obligation(CP_OBL_GENERAL_DISTANCE, "S:A1 A:R9", -1, 5 * MM);
    CHECK(mt_judge(missing)->state == CP_OBL_NOT_CHECKED, "a part that is not there");
    CHECK(mt_note_has(missing, "There are no two objects that the check can compare."), "the note");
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

void test_measure_general(void)
{
    test_length_of_kicad();
    test_arcs_of_kicad();
    test_edges_of_kicad();
    test_range();
    test_open_nets();
    test_distance();
    test_distance_around();
    test_distance_errors();
    test_distance_open();
    test_distance_of_nets();
}
