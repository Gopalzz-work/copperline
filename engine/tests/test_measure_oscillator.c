#include "measure_testing.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Oscillators. The normal circuit has a chip U1, a crystal Y1 with four pads to the left of
 * it, and the load capacitors C1 above and C2 below. The points in the text of each case are
 * for a circuit that is not moved. */

static const CpBoardBox whole = {{200 * UM, 200 * UM}, {99800 * UM, 79800 * UM}};
static CpBoardPoint origin; /* The whole circuit moves by this. */

static CpBoardPoint at(double x, double y)
{
    const CpBoardPoint result = {origin.x + (int32_t)lround(x * (double)MM),
                                 origin.y + (int32_t)lround(y * (double)MM)};
    return result;
}

static double mm(int32_t nm)
{
    return (double)nm / (double)MM;
}

static void track(const char *layer, const char *net, CpBoardPoint from, CpBoardPoint to)
{
    mt_track(layer, from, to, 200 * UM, net);
}

static void part_start(const char *name, const char *side, CpBoardPoint place)
{
    mt_add("(footprint \"T:%s\" (layer \"%s.Cu\") (uuid %s) (at %.6f %.6f)\n"
           "(property \"Reference\" \"%s\" (at 0 0) (layer \"%s.SilkS\"))\n",
           name, side, name, mm(place.x), mm(place.y), name, side);
}

typedef struct {
    const char *part;
    int number;
    double x;
    double y;
    const char *net;
    const char *type;
} Pin;

static void pins(const Pin *list, size_t count, const char *size, const char *side)
{
    for (size_t i = 0U; i < count; ++i) {
        mt_add("(pad \"%d\" smd rect (at %.6f %.6f) (size %s) (layers \"%s.Cu\")"
               " (net \"%s\") (pintype \"%s\") (uuid %s_%d))\n",
               list[i].number, list[i].x, list[i].y, size, side, list[i].net, list[i].type,
               list[i].part, list[i].number);
    }
    mt_add(")\n");
}

static void chip(void)
{
    static const Pin list[] = {
        {"U1", 1, 3.0, -1.5, "VDD", "power_in"}, {"U1", 2, 3.0, -0.5, "GND", "power_in"},
        {"U1", 3, 3.0, 0.5, "NRST", "input"},    {"U1", 4, -3.0, -1.5, "SIG_A", "output"},
        {"U1", 5, -3.0, -0.5, "XI", "input"},    {"U1", 6, -3.0, 0.5, "XO", "output"},
        {"U1", 7, -3.0, 1.5, "SIG_B", "output"}};
    part_start("U1", "F", at(30.0, 30.0));
    pins(list, sizeof list / sizeof list[0], "1 0.5", "F");
    track("F.Cu", "SIG_A", at(27.0, 28.5), at(28.5, 28.5));
    track("F.Cu", "SIG_A", at(28.5, 28.5), at(28.5, 24.0));
    track("F.Cu", "SIG_A", at(28.5, 24.0), at(50.0, 24.0));
    track("F.Cu", "SIG_B", at(27.0, 31.5), at(28.5, 31.5));
    track("F.Cu", "SIG_B", at(28.5, 31.5), at(28.5, 36.0));
    track("F.Cu", "SIG_B", at(28.5, 36.0), at(50.0, 36.0));
}

/* The left side of the pads 3 and 4 is at x = 20.2. */
static void crystal(CpBoardPoint place)
{
    static const Pin list[] = {
        {"Y1", 1, 1.1, -0.85, "XI", "passive"}, {"Y1", 2, 1.1, 0.85, "GND", "passive"},
        {"Y1", 3, -1.1, 0.85, "XO", "passive"}, {"Y1", 4, -1.1, -0.85, "GND", "passive"}};
    part_start("Y1", "F", place);
    mt_add("(fp_rect (start -2.1 -1.7) (end 2.1 1.7) (stroke (width 0.05) (type solid)) (fill no)"
           " (layer \"F.CrtYd\") (uuid Y1_yard))\n");
    pins(list, sizeof list / sizeof list[0], "1.4 1.2", "F");
}

static void parts(void)
{
    chip();
    crystal(at(22.0, 30.0));
    mt_two_pads("C1", "12p", at(23.9, 27.0), 0, "XI", "GND");
    mt_two_pads("C2", "12p", at(21.7, 34.0), 0, "XO", "GND");
}

static void ground_vias(void)
{
    track("F.Cu", "GND", at(23.1, 30.85), at(24.2, 30.85));
    mt_via("G1", at(24.2, 30.85), "GND");
    track("F.Cu", "GND", at(24.7, 27.0), at(25.9, 27.0));
    mt_via("G2", at(25.9, 27.0), "GND");
    track("F.Cu", "GND", at(22.5, 34.0), at(23.6, 34.0));
    mt_via("G3", at(23.6, 34.0), "GND");
}

static void routes(void)
{
    track("F.Cu", "XI", at(23.1, 29.15), at(25.5, 29.15));
    track("F.Cu", "XI", at(25.5, 29.15), at(25.5, 29.5));
    track("F.Cu", "XI", at(25.5, 29.5), at(27.0, 29.5));
    track("F.Cu", "XI", at(23.1, 29.15), at(23.1, 27.0));
    track("F.Cu", "XO", at(20.9, 30.85), at(20.9, 34.0));
    track("F.Cu", "XO", at(20.9, 32.5), at(25.5, 32.5));
    track("F.Cu", "XO", at(25.5, 32.5), at(25.5, 30.5));
    track("F.Cu", "XO", at(25.5, 30.5), at(27.0, 30.5));
}

/* Its lower side is 3.05 mm above C1. */
static void other_signal(void)
{
    track("F.Cu", "SDA", at(21.0, 15.0), at(21.0, 23.4));
    track("F.Cu", "SDA", at(21.0, 23.4), at(26.0, 23.4));
    track("F.Cu", "SDA", at(26.0, 23.4), at(26.0, 15.0));
}

static void circuit(void)
{
    parts();
    ground_vias();
    routes();
    other_signal();
}

static void connector(double x, double y)
{
    mt_two_pads("J1", "Header", at(x, y), 0, "SIG_A", "GND");
}

/* A new board with the circuit and a ground plane on this layer. */
static void good_board(const char *layer)
{
    origin = (CpBoardPoint){0, 0};
    mt_board();
    circuit();
    mt_plane("GND", layer, whole, NULL, 0U);
}

/* ---- Acceptance O6 --------------------------------------------------------------- */

/* All obligations of an oscillator, with the objects from the circuit recognition. */
#define PARTS "S:Y1 S:C1 S:C2 S:=XI S:=XO"
enum {
    CHIP = 0,
    SIDE = 1,
    EDGE = 2,
    PLANE_EDGE = 3,
    CONNECTOR = 4,
    GAPS = 5,
    BENEATH = 6,
    SIGNAL = 7,
    ALL = 8
};
static uint32_t items[ALL];

static void add_all(void)
{
    items[CHIP] = mt_obligation(CP_OBL_OSCILLATOR_CHIP_DISTANCE, "S:Y1.1 V:U1.5 S:Y1.3 V:U1.6",
                                -1, 8 * MM);
    items[SIDE] = mt_obligation(CP_OBL_OSCILLATOR_OTHER_SIDE, PARTS " V:U1", -1, 0);
    items[EDGE] = mt_obligation(CP_OBL_OSCILLATOR_BOARD_EDGE_DISTANCE, PARTS, 3 * MM, -1);
    items[PLANE_EDGE] = mt_obligation(CP_OBL_OSCILLATOR_PLANE_EDGE_DISTANCE, PARTS " R:=GND",
                                      1 * MM, -1);
    items[CONNECTOR] = mt_obligation(CP_OBL_OSCILLATOR_CONNECTOR_DISTANCE, PARTS, 10 * MM, -1);
    items[GAPS] = mt_obligation(CP_OBL_OSCILLATOR_GROUND_GAPS, PARTS " R:=GND", -1, 0);
    items[BENEATH] = mt_obligation(CP_OBL_OSCILLATOR_SIGNALS_BENEATH, PARTS " R:=GND", -1, 0);
    items[SIGNAL] = mt_obligation(CP_OBL_OSCILLATOR_SIGNAL_DISTANCE, PARTS " R:=GND", 1 * MM, -1);
}

/* The rules with a bit in failed fail, and all others pass. */
static void expect_only(unsigned failed, int line)
{
    for (unsigned i = 0U; i < (unsigned)ALL; ++i) {
        const CpOblResult *result = mt_judge(items[i]);
        const CpOblState state = (failed & (1U << i)) != 0U ? CP_OBL_FAIL : CP_OBL_PASS;
        if (result->state != state) {
            char label[CP_MEASURE_NOTE_CAP + 64];
            (void)snprintf(label, sizeof label, "rule %u is %d, the note: %s", i,
                           (int)result->state, mt_answer(items[i])->note);
            mt_check(false, __FILE__, line, label);
        }
    }
}

/* The values of the good board. The distance to J1 is from the end of the trace XO at
 * (27, 30.5) with a radius of 0.1 to the corner of the courtyard at (68.5, 59.25). */
static void expect_good_values(void)
{
    const int64_t far = llround((hypot(41.5, 28.75) - 0.1) * (double)MM);
    mt_expect(items[CHIP], CP_OBL_PASS, 4900 * UM, 0);
    mt_expect(items[SIDE], CP_OBL_PASS, 0, 0);
    mt_expect(items[EDGE], CP_OBL_PASS, 20200 * UM, 0);
    mt_expect(items[PLANE_EDGE], CP_OBL_PASS, 20000 * UM, 0);
    mt_expect(items[CONNECTOR], CP_OBL_PASS, far, 2);
    mt_expect(items[GAPS], CP_OBL_PASS, 0, 0);
    mt_expect(items[BENEATH], CP_OBL_PASS, 0, 0);
    mt_expect(items[SIGNAL], CP_OBL_PASS, 3050 * UM, 0);
}

static void test_o6_board_edge(void)
{
    good_board("In1.Cu");
    connector(70.0, 60.0);
    CHECK(mt_open(), "open the good board");
    add_all();
    expect_only(0U, __LINE__);
    expect_good_values();
    /* The oscillator and its chip move to the left edge of the board. */
    mt_again();
    connector(70.0, 60.0);
    origin = (CpBoardPoint){-18700 * UM, 0};
    circuit();
    mt_plane("GND", "In1.Cu", whole, NULL, 0U);
    CHECK(mt_open(), "open the board with the oscillator at the edge");
    expect_only(1U << EDGE, __LINE__);
    mt_expect(items[EDGE], CP_OBL_FAIL, 1500 * UM, 0);
    CHECK(mt_place_near(items[EDGE], (CpBoardPoint){1500 * UM, 29150 * UM}, 2300 * UM),
          "the place is on the left side of the crystal");
    CHECK(mt_note_has(items[EDGE], "Y1.3 is 1.5 mm from the edge of the board."), "the note");
    mt_expect(items[PLANE_EDGE], CP_OBL_PASS, 1300 * UM, 0);
}

/* The signal goes beneath the crystal, on the layer between it and the ground plane. */
static void signal_beneath(const char *layer)
{
    mt_via("S1", at(21.7, 12.0), "SCL");
    mt_track(layer, at(21.7, 12.0), at(21.7, 44.0), 150 * UM, "SCL");
    mt_via("S2", at(21.7, 44.0), "SCL");
}

static void test_o6_signal_beneath(void)
{
    good_board("In2.Cu");
    connector(70.0, 60.0);
    signal_beneath("In1.Cu");
    CHECK(mt_open(), "open the board with a signal beneath the crystal");
    add_all();
    /* By its definition, the distance to another signal is 0 for a signal beneath. */
    expect_only((1U << BENEATH) | (1U << SIGNAL), __LINE__);
    mt_expect(items[BENEATH], CP_OBL_FAIL, 1 * CP_OBL_SCALE, 0);
    mt_expect(items[SIGNAL], CP_OBL_FAIL, 0, 0);
    CHECK(mt_place_near(items[BENEATH], at(21.7, 32.5), 300 * UM), "the place is at the crossing");
    CHECK(strcmp(mt_answer(items[BENEATH])->places[0].layer, "In1.Cu") == 0, "its layer");
    CHECK(mt_note_has(items[BENEATH], "SCL is beneath a track of XO on In1.Cu."), "the note");
    /* On the other side of the plane, it is not beneath the oscillator. */
    mt_again();
    circuit();
    connector(70.0, 60.0);
    signal_beneath("B.Cu");
    mt_plane("GND", "In2.Cu", whole, NULL, 0U);
    CHECK(mt_open(), "open the corrected board");
    expect_only(0U, __LINE__);
    mt_expect(items[SIGNAL], CP_OBL_PASS, 3050 * UM, 0);
    /* A new signal changes the answer that had none. */
    mt_again();
    circuit();
    connector(70.0, 60.0);
    signal_beneath("In1.Cu");
    mt_plane("GND", "In2.Cu", whole, NULL, 0U);
    CHECK(mt_open(), "open the board with the signal again");
    mt_expect(items[BENEATH], CP_OBL_FAIL, 1 * CP_OBL_SCALE, 0);
}

/* ---- The distance to the chip -------------------------------------------------- */

/* Only the chip and the crystal, without traces. */
static void placement(double x)
{
    origin = (CpBoardPoint){0, 0};
    chip();
    crystal(at(x, 30.0));
}

static void test_chip_distance(void)
{
    mt_board();
    placement(12.0);
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_OSCILLATOR_CHIP_DISTANCE,
                                        "S:Y1.1 V:U1.5 S:Y1.3 V:U1.6", -1, 8 * MM);
    mt_expect(item, CP_OBL_FAIL, 14900 * UM, 0);
    CHECK(mt_place_near(item, at(11.6, 30.5), 300 * UM), "the place is on Y1.3");
    CHECK(mt_note_has(item, "Y1.3 is 14.9 mm from U1.6."), "the note");
    CHECK(mt_answer(item)->value.examined == 2U, "two pads");
    /* The fix moves the crystal to a free place beside the chip. */
    CpBoardPoint to = {0, 0};
    CHECK(mt_fix_move(item, "Y1", &to), "the fix moves the crystal");
    const int64_t predicted = mt_predicted(item);
    CHECK(predicted < 3 * MM, "the fix is good");
    mt_again();
    chip();
    crystal(to);
    CHECK(mt_open(), "open the board with the fix");
    mt_expect(item, CP_OBL_PASS, predicted, 0);
    /* The chip is not a subject, but its place has an effect. */
    mt_again();
    origin = (CpBoardPoint){5 * MM, 0};
    chip();
    origin = (CpBoardPoint){0, 0};
    crystal(at(22.0, 30.0));
    CHECK(mt_open(), "open the board with the chip farther away");
    mt_expect(item, CP_OBL_FAIL, 9900 * UM, 0);
}

/* With whole parts, the pads of the ground net do not count. C2 has the longest way: from
 * its corner (21.3, 33.55) to the corner (26.5, 30.75) of U1.6. */
static void test_chip_whole_parts(void)
{
    good_board("In1.Cu");
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_OSCILLATOR_CHIP_DISTANCE,
                                        "S:Y1 S:C1 S:C2 S:=XI S:=XO V:U1 R:=GND", -1, 5 * MM);
    mt_expect(item, CP_OBL_FAIL, llround(hypot(5.2, 2.8) * (double)MM), 2);
    CHECK(mt_answer(item)->value.examined == 4U && mt_answer(item)->value.skipped == 0U,
          "four pads");
    CHECK(mt_note_has(item, "C2.1 is 5.905929 mm from U1.6."), "the note");
    CpBoardPoint to = {0, 0};
    CHECK(mt_fix_move(item, "C2", &to), "the fix moves C2");
    const int64_t predicted = mt_predicted(item);
    mt_again();
    chip();
    crystal(at(22.0, 30.0));
    mt_two_pads("C1", "12p", at(23.9, 27.0), 0, "XI", "GND");
    mt_two_pads("C2", "12p", to, 0, "XO", "GND");
    CHECK(mt_open(), "open the board with the fix");
    mt_expect(item, CP_OBL_PASS, predicted, 0);
}

/* The other parts are too far too, so one move does not help. */
static void test_chip_no_fix(void)
{
    mt_board();
    placement(12.0);
    mt_two_pads("C2", "12p", at(14.0, 40.0), 0, "XO", "GND");
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_OSCILLATOR_CHIP_DISTANCE,
                                        "S:Y1 S:C2 V:U1 R:=GND", -1, 8 * MM);
    mt_expect(item, CP_OBL_FAIL, llround(hypot(12.9, 8.8) * (double)MM), 2 + 2 * MM);
    CHECK(mt_fix(item)[0] == '\0', "no fix");
}

/* The chip drives the crystal through R1. R2 is across the crystal, and R3 goes to ground. */
static void series_board(const char *second)
{
    static const Pin list[] = {
        {"U1", 2, 3.0, -0.5, "GND", "power_in"}, {"U1", 5, -3.0, -0.5, "XI", "input"},
        {"U1", 6, -3.0, 0.5, "XO_R", "output"}};
    origin = (CpBoardPoint){0, 0};
    part_start("U1", "F", at(30.0, 30.0));
    pins(list, sizeof list / sizeof list[0], "1 0.5", "F");
    crystal(at(22.0, 30.0));
    mt_two_pads("R1", "1k", at(23.0, 33.0), 0, "XO", second);
    mt_two_pads("R2", "1M", at(23.0, 36.0), 0, "XI", "XO");
    mt_two_pads("R3", "1M", at(23.0, 39.0), 0, "GND", "XO");
}

static void test_chip_series(void)
{
    mt_board();
    series_board("XO_R");
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_OSCILLATOR_CHIP_DISTANCE,
                                        "S:Y1 V:U1 V:=XO_R R:=GND", -1, 8 * MM);
    mt_expect(item, CP_OBL_PASS, 4900 * UM, 0);
    CHECK(mt_note_has(item, "Y1.3 is 4.9 mm from U1.6."), "the pin behind the resistor");
    /* This one does not name the net behind the resistor. */
    const uint32_t other = mt_obligation(CP_OBL_OSCILLATOR_CHIP_DISTANCE, "S:Y1 V:U1 R:=GND",
                                         -1, 8 * MM);
    mt_expect(other, CP_OBL_PASS, 4900 * UM, 0);
    mt_again();
    series_board("OPEN");
    CHECK(mt_open(), "the resistor does not go to the chip");
    mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_INCOMPLETE);
    CHECK(mt_note_has(item, "Y1.3 has no pin of the chip on its net."), "the note");
    mt_expect_reason(other, CP_OBL_NOT_CHECKED, CP_OBL_REASON_INCOMPLETE);
    CHECK(mt_answer(item)->value.skipped == 1U, "one pad was not compared");
}

/* R2 is across the crystal, so C2 on XO is not near pin 5 on XI. It is near pin 6 behind R1, also
 * if a second resistor is beside R1. */
static void test_chip_resistor_across(void)
{
    mt_board();
    uint32_t item = 0U;
    for (int i = 0; i < 4; ++i) {
        mt_again();
        part_start("U1", "F", at(30.0, 30.0));
        mt_add("(pad \"5\" smd rect (at -3 -4) (size 1 0.5) (layers \"F.Cu\") (net \"XI\")"
               " (uuid U1_5))\n(pad \"6\" smd rect (at -3 4) (size 1 0.5) (layers \"F.Cu\")"
               " (net \"XO_R\") (uuid U1_6)))\n");
        part_start("Y1", "F", at(22.0, 30.0));
        mt_add("(pad \"1\" smd rect (at 1.1 -0.85) (size 1.4 1.2) (layers \"F.Cu\") (net \"XI\")"
               " (uuid Y1_1))\n(pad \"3\" smd rect (at -1.1 0.85) (size 1.4 1.2) (layers \"F.Cu\")"
               " (net \"XO\") (uuid Y1_3)))\n");
        mt_two_pads("R1", "1k", at(23.0, 33.0), 0, "XO", "XO_R");
        mt_two_pads("C2", "12p", at(24.0, 24.0), 0, "XO", "GND");
        if ((i & 1) != 0) {
            mt_two_pads("R2", "1M", at(23.0, 28.0), 0, "XI", "XO");
        }
        if ((i & 2) != 0) {
            mt_two_pads("R3", "1k", at(23.0, 35.0), 0, "XO", "XO_R");
        }
        CHECK(mt_open(), "open the board");
        item = i == 0 ? mt_obligation(CP_OBL_OSCILLATOR_CHIP_DISTANCE, "S:C2 V:U1 R:=GND", -1,
                                      5 * MM) : item;
        /* From (23.6, 24.45) to (26.5, 33.75). */
        mt_expect(item, CP_OBL_FAIL, llround(hypot(2.9, 9.3) * (double)MM), 2);
        CHECK(mt_note_has(item, "from U1.6."), "the pin behind the resistor");
    }
}

/* A resistor to the ground net is not in series. */
static void test_chip_resistor_to_ground(void)
{
    mt_board();
    series_board("GND");
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_OSCILLATOR_CHIP_DISTANCE,
                                        "S:Y1 V:U1 R:=GND", -1, 8 * MM);
    mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_INCOMPLETE);
}

/* Pad 2 has no net, and pad 4 has a net that no other pad has. */
static void open_crystal(void)
{
    part_start("Y1", "F", at(22.0, 30.0));
    mt_add("(pad \"1\" smd rect (at 1.1 -0.85) (size 1.4 1.2) (layers \"F.Cu\") (net \"XI\")"
           " (uuid Y1_1))\n(pad \"2\" smd rect (at 1.1 0.85) (size 1.4 1.2) (layers \"F.Cu\")"
           " (uuid Y1_2))\n(pad \"4\" smd rect (at -1.1 -0.85) (size 1.4 1.2) (layers \"F.Cu\")"
           " (net \"unconnected-(Y1-Pad4)\") (uuid Y1_4)))\n");
}

static void test_chip_objects(void)
{
    mt_board();
    placement(22.0);
    CHECK(mt_open(), "open the board");
    const uint32_t alone = mt_obligation(CP_OBL_OSCILLATOR_CHIP_DISTANCE, "S:Y1 V:=XO",
                                         -1, 8 * MM);
    mt_expect_reason(alone, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NOTHING_EXAMINED);
    CHECK(mt_note_has(alone, "The obligation does not name the chip."), "the note");
    const uint32_t gone = mt_obligation(CP_OBL_OSCILLATOR_CHIP_DISTANCE, "S:Y9 V:U1", -1, 8 * MM);
    mt_expect_reason(gone, CP_OBL_NOT_CHECKED, CP_OBL_REASON_OBJECT_MISSING);
    /* Without the name of the ground net, a power pin shows that a net is not for the clock. */
    const uint32_t all = mt_obligation(CP_OBL_OSCILLATOR_CHIP_DISTANCE, "S:Y1 V:U1", -1, 8 * MM);
    mt_expect(all, CP_OBL_PASS, 4900 * UM, 0);
    CHECK(mt_answer(all)->value.examined == 2U, "only the pads for the clock count");
    mt_again();
    chip();
    open_crystal();
    CHECK(mt_open(), "open the board with open pads");
    mt_expect(all, CP_OBL_PASS, 2700 * UM, 0);
    CHECK(mt_answer(all)->value.examined == 1U && mt_answer(all)->value.skipped == 0U,
          "only one pad counts");
    /* A second pad on the net of Y1.4 makes it a net that needs a pin of the chip. */
    mt_again();
    chip();
    open_crystal();
    mt_two_pads("R7", "1k", at(60.0, 60.0), 0, "unconnected-(Y1-Pad4)", "GND");
    CHECK(mt_open(), "open the board with a second pad");
    mt_expect(all, CP_OBL_NOT_CHECKED, 2700 * UM, 0);
}

/* ---- The side of the chip -------------------------------------------------------- */

static void small_part(const char *name, const char *side, CpBoardPoint place)
{
    Pin list[] = {{name, 1, -0.8, 0.0, "XI", "passive"}, {name, 2, 0.8, 0.0, "GND", "passive"}};
    part_start(name, side, place);
    pins(list, 2U, "0.8 0.9", side);
}

static void test_other_side(void)
{
    mt_board();
    placement(22.0);
    small_part("C1", "B", at(24.0, 27.0));
    small_part("C2", "F", at(22.0, 34.0));
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_OSCILLATOR_OTHER_SIDE,
                                        "S:Y1 S:C1.1 S:C1.2 S:C2 S:=XI V:U1", -1, 0);
    mt_expect(item, CP_OBL_FAIL, 1 * CP_OBL_SCALE, 0);
    CHECK(mt_answer(item)->value.examined == 3U, "three parts");
    CHECK(mt_place_near(item, at(24.0, 27.0), 0)
          && strcmp(mt_answer(item)->places[0].layer, "B.Cu") == 0, "the place is that of C1");
    CHECK(mt_note_has(item, "C1 is not on the side of U1."), "the note");
    mt_again();
    placement(22.0);
    small_part("C1", "F", at(24.0, 27.0));
    small_part("C2", "F", at(22.0, 34.0));
    CHECK(mt_open(), "open the corrected board");
    mt_expect(item, CP_OBL_PASS, 0, 0);
    mt_again();
    placement(22.0);
    small_part("C1", "F", at(24.0, 27.0));
    small_part("C2", "F", at(22.0, 34.0));
    small_part("U2", "B", at(60.0, 34.0));
    CHECK(mt_open(), "open the board with a second chip");
    const uint32_t two = mt_obligation(CP_OBL_OSCILLATOR_OTHER_SIDE, "S:Y1 S:C2 V:U1 V:U2",
                                       -1, 0);
    mt_expect_reason(two, CP_OBL_NOT_CHECKED, CP_OBL_REASON_INCOMPLETE);
    CHECK(mt_note_has(two, "chips on both sides"), "the note");
    const uint32_t none = mt_obligation(CP_OBL_OSCILLATOR_OTHER_SIDE, "S:=XI V:U1", -1, 0);
    mt_expect_reason(none, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NOTHING_EXAMINED);
    const uint32_t alone = mt_obligation(CP_OBL_OSCILLATOR_OTHER_SIDE, "S:Y1 V:=XO", -1,
                                         0);
    mt_expect_reason(alone, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NOTHING_EXAMINED);
}

/* The side of the chip counts, not the top of the board. */
static void test_chip_on_bottom(void)
{
    mt_board();
    origin = (CpBoardPoint){0, 0};
    small_part("U1", "B", at(30.0, 30.0));
    small_part("C1", "B", at(24.0, 27.0));
    small_part("C2", "F", at(22.0, 34.0));
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_OSCILLATOR_OTHER_SIDE, "S:C1 S:C2 V:U1", -1, 0);
    mt_expect(item, CP_OBL_FAIL, 1 * CP_OBL_SCALE, 0);
    CHECK(mt_note_has(item, "C2 is not on the side of U1."), "the part on the top");
}

/* ---- The board edge ------------------------------------------------------------------ */

/* Before the routing, a move of the crystal is an exact fix. */
static void test_edge_fix(void)
{
    mt_board();
    placement(3.0);
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_OSCILLATOR_BOARD_EDGE_DISTANCE, "S:Y1 S:=XI S:=XO",
                                        3 * MM, -1);
    mt_expect(item, CP_OBL_FAIL, 1200 * UM, 0);
    CHECK(mt_note_has(item, "XI is not completely routed."), "the trace is not there");
    CpBoardPoint to = {0, 0};
    CHECK(mt_fix_move(item, "Y1", &to), "the fix moves the crystal");
    const int64_t predicted = mt_predicted(item);
    CHECK(predicted >= 3 * MM && predicted < 3500 * UM && to.y == 30 * MM, "a short way");
    mt_again();
    chip();
    crystal(to);
    CHECK(mt_open(), "open the board with the fix");
    mt_expect(item, CP_OBL_NOT_CHECKED, predicted, 0);
    /* With a trace that is also too near, the move does not help. */
    mt_again();
    placement(3.0);
    track("F.Cu", "XI", at(4.1, 29.15), at(4.1, 1.0));
    CHECK(mt_open(), "open the board with a trace");
    mt_expect(item, CP_OBL_FAIL, 900 * UM, 0);
    CHECK(mt_fix(item)[0] == '\0', "no fix");
    mt_again();
    placement(3.0);
    track("F.Cu", "XI", at(4.1, 29.15), at(4.1, 2.0));
    CHECK(mt_open(), "open the board with a crystal that is nearer than its trace");
    mt_expect(item, CP_OBL_FAIL, 1200 * UM, 0);
    CHECK(mt_fix(item)[0] == '\0', "no fix, because the trace is also too near");
}

static void test_edge_names(void)
{
    good_board("In1.Cu");
    CHECK(mt_open(), "open the board");
    const uint32_t some = mt_obligation(CP_OBL_OSCILLATOR_BOARD_EDGE_DISTANCE,
                                        "S:Y1 S:C1 S:C2 S:=XI", 3 * MM, -1);
    mt_expect(some, CP_OBL_NOT_CHECKED, 20200 * UM, 0);
    CHECK(mt_note_has(some, "The obligation does not name the net XO of Y1.3."), "the note");
    CHECK(!mt_note_has(some, "GND"), "the ground net needs no name");
    const uint32_t gone = mt_obligation(CP_OBL_OSCILLATOR_BOARD_EDGE_DISTANCE, "S:Y1 S:C7",
                                        3 * MM, -1);
    mt_expect_reason(gone, CP_OBL_NOT_CHECKED, CP_OBL_REASON_OBJECT_MISSING);
    mt_again_without_edge();
    circuit();
    CHECK(mt_open(), "open the board without an edge");
    const uint32_t item = mt_obligation(CP_OBL_OSCILLATOR_BOARD_EDGE_DISTANCE, PARTS, 3 * MM, -1);
    mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NOTHING_EXAMINED);
}

/* An obligation can also name one track. Its net has other copper, so it needs a name too. */
static void test_named_track(void)
{
    origin = (CpBoardPoint){0, 0};
    mt_board();
    chip();
    part_start("Y1", "F", at(22.0, 30.0));
    mt_add(")\n");
    mt_add("(segment (start 23 29) (end 23 2) (width 0.2) (layer \"F.Cu\") (net \"XI\")"
           " (uuid clock))\n");
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_OSCILLATOR_BOARD_EDGE_DISTANCE, "S:Y1 S:-clock",
                                        3 * MM, -1);
    mt_expect(item, CP_OBL_FAIL, 1900 * UM, 0);
    CHECK(mt_fix(item)[0] == '\0', "no fix for a track");
    /* A crystal without pads has no copper. */
    const uint32_t none = mt_obligation(CP_OBL_OSCILLATOR_SIGNALS_BENEATH, "S:Y1 R:=GND", -1, 0);
    mt_expect_reason(none, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NOTHING_EXAMINED);
    CHECK(mt_note_has(none, "The oscillator has no copper."), "the note");
}

/* ---- Connectors ------------------------------------------------------------------------ */

/* The courtyard of J1 is 1.5 mm to each side. The crystal starts at x = 20.2. */
static void test_connector(void)
{
    mt_board();
    placement(22.0);
    connector(16.0, 30.0);
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_OSCILLATOR_CONNECTOR_DISTANCE, "S:Y1 S:=XI S:=XO",
                                        4 * MM, -1);
    mt_expect(item, CP_OBL_FAIL, 2700 * UM, 0);
    CHECK(mt_note_has(item, "Y1.3 is 2.7 mm from the area of J1."), "the note");
    CpBoardPoint to = {0, 0};
    CHECK(mt_fix_move(item, "Y1", &to), "the fix moves the crystal");
    const int64_t predicted = mt_predicted(item);
    CHECK(predicted >= 4 * MM && predicted < 4500 * UM, "a short way");
    mt_again();
    chip();
    crystal(to);
    connector(16.0, 30.0);
    CHECK(mt_open(), "open the board with the fix");
    mt_expect(item, CP_OBL_NOT_CHECKED, predicted, 0);
    /* The connector is not in the obligation. */
    mt_again();
    placement(22.0);
    connector(20.0, 30.0);
    CHECK(mt_open(), "open the board with the crystal on the connector");
    mt_expect(item, CP_OBL_FAIL, 0, 0);
    mt_again();
    placement(22.0);
    CHECK(mt_open(), "open the board without a connector");
    mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_INCOMPLETE);
    CHECK(mt_note_has(item, "The board has no connector."), "none found");
    /* A new part changes the answer, also if no net of the oscillator changes. */
    mt_again();
    placement(22.0);
    mt_two_pads("J1", "Header", at(20.0, 30.0), 0, "SIG_A", "SIG_B");
    CHECK(mt_open(), "open the board with a new connector");
    mt_expect(item, CP_OBL_FAIL, 0, 0);
}

/* The letters of the reference, and the role "away from", say what a connector is. */
static void test_connector_kinds(void)
{
    static const char *const names[] = {"J7", "P2", "CN1", "CON3", "CONN4", "USB1", "JST2"};
    good_board("In1.Cu");
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_OSCILLATOR_CONNECTOR_DISTANCE, PARTS, 4 * MM, -1);
    mt_expect_reason(item, CP_OBL_PASS, CP_OBL_REASON_NONE);
    for (size_t i = 0U; i < sizeof names / sizeof names[0]; ++i) {
        mt_again();
        circuit();
        mt_two_pads(names[i], "Header", at(16.0, 30.0), 0, "SIG_A", "GND");
        CHECK(mt_open(), "open the board");
        mt_expect(item, CP_OBL_FAIL, 2700 * UM, 0);
    }
    mt_again();
    circuit();
    mt_two_pads("X1", "Header", at(16.0, 30.0), 0, "SIG_A", "GND");
    mt_two_pads("PS1", "Supply", at(16.0, 32.0), 0, "SIG_A", "GND");
    CHECK(mt_open(), "open the board with X1");
    CHECK(mt_judge(item)->state == CP_OBL_PASS, "X1 is not a connector");
    CHECK(mt_note_has(item, "Not in the obligation, and possibly a connector: X1."), "the note");
    const uint32_t named = mt_obligation(CP_OBL_OSCILLATOR_CONNECTOR_DISTANCE, PARTS " A:X1",
                                         4 * MM, -1);
    mt_expect(named, CP_OBL_FAIL, 2700 * UM, 0);
    CHECK(!mt_note_has(named, "possibly"), "X1 is in the obligation");
}

/* The note names only the first six parts. */
static void test_many_unknown(void)
{
    good_board("In1.Cu");
    for (int i = 1; i <= 8; ++i) {
        char name[8];
        (void)snprintf(name, sizeof name, "X%d", i);
        mt_two_pads(name, "Header", at(60.0, 5.0 + 5.0 * i), 0, "SIG_A", "GND");
    }
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_OSCILLATOR_CONNECTOR_DISTANCE, PARTS, 4 * MM, -1);
    CHECK(mt_judge(item)->state == CP_OBL_PASS, "no connector");
    CHECK(mt_note_has(item, "The board has no connector. Not in the obligation, and possibly a "
                      "connector: X1, X2, X3, X4, X5, X6 and 2 more parts."), "the note");
}

/* A part with a different role is no connector. One without an outline is not compared. */
static void test_connector_special(void)
{
    good_board("In1.Cu");
    connector(16.0, 30.0);
    CHECK(mt_open(), "open the board");
    const uint32_t served = mt_obligation(CP_OBL_OSCILLATOR_CONNECTOR_DISTANCE, PARTS " V:J1",
                                          4 * MM, -1);
    mt_expect_reason(served, CP_OBL_PASS, CP_OBL_REASON_NONE);
    mt_again();
    circuit();
    connector(16.0, 30.0);
    part_start("J2", "F", at(12.0, 30.0));
    mt_add(")\n");
    CHECK(mt_open(), "open the board with a connector without pads");
    const uint32_t item = mt_obligation(CP_OBL_OSCILLATOR_CONNECTOR_DISTANCE, PARTS, 2 * MM, -1);
    mt_expect(item, CP_OBL_NOT_CHECKED, 2700 * UM, 0);
    CHECK(mt_note_has(item, "J2 has no courtyard and no drawing."), "the note");
}

/* ---- The edge of the ground plane --------------------------------------------------- */

#define WITH_GROUND PARTS " R:=GND"

/* The same circuit with another ground plane on In1.Cu. */
static void plane_with(const CpBoardBox *holes, size_t count)
{
    mt_again();
    circuit();
    mt_plane("GND", "In1.Cu", whole, holes, count);
}

static void test_plane_edge(void)
{
    const CpBoardBox slot = {{10 * MM, 10 * MM}, {12 * MM, 40 * MM}};
    const CpBoardBox half = {{21 * MM, 200 * UM}, {99800 * UM, 79800 * UM}};
    good_board("In1.Cu");
    plane_with(&slot, 1U);
    CHECK(mt_open(), "open the board with a slot");
    const uint32_t item = mt_obligation(CP_OBL_OSCILLATOR_PLANE_EDGE_DISTANCE, WITH_GROUND,
                                        10 * MM, -1);
    mt_expect(item, CP_OBL_FAIL, 8200 * UM, 0);
    CHECK(mt_place_near(item, at(20.2, 30.0), 1500 * UM)
          && strcmp(mt_answer(item)->places[0].layer, "In1.Cu") == 0, "the place");
    CHECK(mt_note_has(item, "Y1.3 is 8.2 mm from the edge of the plane of GND on In1.Cu."),
          "the note");
    CHECK(mt_answer(item)->value.examined == 16U, "8 pads and 8 tracks");
    mt_again();
    circuit();
    mt_plane("GND", "In1.Cu", half, NULL, 0U);
    CHECK(mt_open(), "open the board with a plane that is too small");
    mt_expect(item, CP_OBL_FAIL, 0, 0);
    CHECK(mt_note_has(item, "Y1.3 is not completely above the plane of GND on In1.Cu."),
          "the note");
    plane_with(NULL, 0U);
    CHECK(mt_open(), "open the corrected board");
    mt_expect(item, CP_OBL_PASS, 20 * MM, 0);
    mt_again();
    circuit();
    mt_plane("GND", "F.Cu", whole, NULL, 0U);
    CHECK(mt_open(), "open the board with ground on the layer of the crystal only");
    mt_expect_reason(item, CP_OBL_FAIL, CP_OBL_REASON_ABSENT);
    CHECK(mt_note_has(item, "No other layer has a plane of GND."), "the note");
}

/* The clearance hole of one via is no edge. Two that overlap are one. */
static void test_plane_edge_vias(void)
{
    const CpBoardBox single = {{19 * MM, 29500 * UM}, {20 * MM, 30500 * UM}};
    const CpBoardBox both = {{18400 * UM, 29500 * UM}, {20 * MM, 30500 * UM}};
    good_board("In1.Cu");
    plane_with(&single, 1U);
    mt_via("S1", at(19.5, 30.0), "SCL");
    CHECK(mt_open(), "open the board with a via");
    const uint32_t item = mt_obligation(CP_OBL_OSCILLATOR_PLANE_EDGE_DISTANCE, WITH_GROUND,
                                        1 * MM, -1);
    mt_expect(item, CP_OBL_PASS, 20 * MM, 0);
    plane_with(&both, 1U);
    mt_via("S1", at(19.5, 30.0), "SCL");
    mt_via("S2", at(18.9, 30.0), "SCM");
    CHECK(mt_open(), "open the board with two vias");
    mt_expect(item, CP_OBL_FAIL, 200 * UM, 0);
}

static void empty_zone(const char *net, const char *layer)
{
    mt_add("(zone (net \"%s\") (layer \"%s\") (uuid empty) (hatch edge 0.5)\n"
           "(connect_pads (clearance 0.2)) (min_thickness 0.2) (fill (thermal_gap 0.3)\n"
           " (thermal_bridge_width 0.3))\n(polygon (pts (xy 1 1) (xy 99 1) (xy 99 79) (xy 1 79)))"
           ")\n", net, layer);
}

/* The rules about the plane do not guess if the plane is not known. */
static void test_plane_not_known(void)
{
    static const CpOblRuleId rules[] = {
        CP_OBL_OSCILLATOR_PLANE_EDGE_DISTANCE, CP_OBL_OSCILLATOR_GROUND_GAPS,
        CP_OBL_OSCILLATOR_SIGNALS_BENEATH, CP_OBL_OSCILLATOR_SIGNAL_DISTANCE};
    /* Another zone of GND on this layer is filled. */
    good_board("In1.Cu");
    empty_zone("GND", "In1.Cu");
    CHECK(mt_open(), "open the board with a filled zone and a zone without a fill");
    mt_expect_reason(mt_obligation(rules[1], WITH_GROUND, -1, 0), CP_OBL_NOT_CHECKED,
                     CP_OBL_REASON_NO_VALUE);
    good_board("In2.Cu");
    empty_zone("GND", "In1.Cu");
    CHECK(mt_open(), "open the board with a zone without a fill");
    for (size_t i = 0U; i < sizeof rules / sizeof rules[0]; ++i) {
        const bool count = (bool)(i == 1U || i == 2U);
        const uint32_t item = mt_obligation(rules[i], WITH_GROUND, count ? -1 : 1 * MM,
                                            count ? 0 : -1);
        mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NO_VALUE);
        CHECK(mt_note_has(item, "A zone of GND on In1.Cu has no filled copper"), "the note");
        /* Only nets, and no part. */
        const uint32_t nets = mt_obligation(rules[i], "S:=XI S:=XO R:=GND", count ? -1 : 1 * MM,
                                            count ? 0 : -1);
        mt_expect_reason(nets, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NO_VALUE);
        CHECK(mt_note_has(nets, "The obligation does not name a part of the oscillator."),
              "the note");
        const uint32_t gone = mt_obligation(rules[i], "S:Y1 S:=XI R:=GNDA", count ? -1 : 1 * MM,
                                            count ? 0 : -1);
        mt_expect_reason(gone, CP_OBL_NOT_CHECKED, CP_OBL_REASON_OBJECT_MISSING);
    }
}

/* Without an edge, nobody knows which layer is a plane layer, so "no plane" is no result. */
static void test_plane_without_edge(void)
{
    mt_again_without_edge();
    circuit();
    CHECK(mt_open(), "open a board without an edge and without a plane");
    const uint32_t edge = mt_obligation(CP_OBL_OSCILLATOR_PLANE_EDGE_DISTANCE, WITH_GROUND, 1 * MM,
                                        -1);
    const uint32_t gaps = mt_obligation(CP_OBL_OSCILLATOR_GROUND_GAPS, WITH_GROUND, -1, 0);
    CHECK(mt_judge(edge)->state == CP_OBL_NOT_CHECKED && !mt_judge(edge)->measured.absent,
          "the distance is not known");
    CHECK(mt_judge(gaps)->state == CP_OBL_NOT_CHECKED && !mt_judge(gaps)->measured.has_value,
          "the gaps are not known");
}

/* On In1.Cu, the ground net has only copper far from the crystal, and another plane is beneath it. The next
 * layer has the ground there. The definition does not say which one is the plane. */
static void test_plane_on_other_layer(void)
{
    const CpBoardBox left = {{200 * UM, 200 * UM}, {60 * MM, 79800 * UM}};
    const CpBoardBox right = {{61 * MM, 200 * UM}, {99800 * UM, 79800 * UM}};
    good_board("In2.Cu");
    mt_plane("VDD", "In1.Cu", left, NULL, 0U);
    mt_plane("GND", "In1.Cu", right, NULL, 0U);
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_OSCILLATOR_PLANE_EDGE_DISTANCE, WITH_GROUND,
                                        1 * MM, -1);
    mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NO_VALUE);
    CHECK(mt_note_has(item, "In1.Cu is the nearest plane layer with copper of GND, but beneath the "
                      "oscillator it has the plane of another net. In2.Cu has copper of GND there."),
          "the note");
    /* Without a plane beneath it, the nearest one is the ground plane. */
    mt_again();
    circuit();
    mt_plane("VDD", "In1.Cu", left, NULL, 0U);
    mt_plane("GND", "In1.Cu", right, NULL, 0U);
    CHECK(mt_open(), "open the board without In2.Cu");
    mt_expect(item, CP_OBL_FAIL, 0, 0);
    const uint32_t gaps = mt_obligation(CP_OBL_OSCILLATOR_GROUND_GAPS, WITH_GROUND, -1, 0);
    mt_expect(gaps, CP_OBL_FAIL, 1 * CP_OBL_SCALE, 0);
    /* Copper on less than a quarter of the board is no plane. */
    const CpBoardBox small = {{15 * MM, 20 * MM}, {30 * MM, 40 * MM}};
    mt_again();
    circuit();
    mt_plane("GND", "In1.Cu", small, NULL, 0U);
    CHECK(mt_open(), "open the board with a small area");
    mt_expect_reason(item, CP_OBL_FAIL, CP_OBL_REASON_ABSENT);
}

/* The oscillator is on the bottom. Its plane is the nearest one from there. */
static void bottom_parts(void)
{
    static const Pin list[] = {
        {"Y1", 1, 1.1, -0.85, "XI", "passive"}, {"Y1", 2, 1.1, 0.85, "GND", "passive"},
        {"Y1", 3, -1.1, 0.85, "XO", "passive"}, {"Y1", 4, -1.1, -0.85, "GND", "passive"}};
    static const Pin pads[] = {{"U1", 5, -3.0, -0.5, "XI", "input"},
                               {"U1", 6, -3.0, 0.5, "XO", "output"}};
    part_start("U1", "B", at(30.0, 30.0));
    pins(pads, 2U, "1 0.5", "B");
    part_start("Y1", "B", at(22.0, 30.0));
    pins(list, 4U, "1.4 1.2", "B");
    track("B.Cu", "XI", at(23.1, 29.15), at(27.0, 29.5));
    track("B.Cu", "XO", at(20.9, 30.85), at(20.9, 32.5));
    track("B.Cu", "XO", at(20.9, 32.5), at(27.0, 30.5));
}

static void test_bottom(void)
{
    const CpBoardBox slot = {{10 * MM, 10 * MM}, {12 * MM, 40 * MM}};
    origin = (CpBoardPoint){0, 0};
    mt_board();
    bottom_parts();
    mt_plane("GND", "In1.Cu", whole, NULL, 0U);
    mt_plane("GND", "In2.Cu", whole, &slot, 1U);
    track("In1.Cu", "SCL", at(22.0, 20.0), at(22.0, 40.0));
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_OSCILLATOR_PLANE_EDGE_DISTANCE,
                                        "S:Y1 S:=XI S:=XO R:=GND", 10 * MM, -1);
    mt_expect(item, CP_OBL_FAIL, 8200 * UM, 0);
    const uint32_t beneath = mt_obligation(CP_OBL_OSCILLATOR_SIGNALS_BENEATH,
                                           "S:Y1 S:=XI S:=XO R:=GND", -1, 0);
    mt_expect(beneath, CP_OBL_PASS, 0, 0);
    mt_again();
    bottom_parts();
    mt_two_pads("C1", "12p", at(23.9, 27.0), 0, "XI", "GND");
    mt_plane("GND", "In2.Cu", whole, NULL, 0U);
    CHECK(mt_open(), "open the board with a part on the top");
    const uint32_t both = mt_obligation(CP_OBL_OSCILLATOR_PLANE_EDGE_DISTANCE,
                                        "S:Y1 S:C1 S:=XI S:=XO R:=GND", 10 * MM, -1);
    CHECK(mt_judge(both)->state == CP_OBL_NOT_CHECKED, "the side is not clear");
    CHECK(mt_note_has(both, "The parts of the oscillator are on both sides"), "the note");
}

/* A crystal with leads: the pins are in clearance holes of the plane. */
static void lead_crystal(void)
{
    part_start("Y1", "F", at(22.0, 30.0));
    mt_add("(pad \"1\" thru_hole circle (at -2.44 0) (size 0.8 0.8) (drill 0.5)"
           " (layers \"*.Cu\") (net \"XI\") (uuid Y1_1))\n"
           "(pad \"2\" thru_hole circle (at 2.44 0) (size 0.8 0.8) (drill 0.5)"
           " (layers \"*.Cu\") (net \"XO\") (uuid Y1_2)))\n");
}

static void test_lead_crystal(void)
{
    const CpBoardBox holes[2] = {{{18760 * UM, 29200 * UM}, {20360 * UM, 30800 * UM}},
                                 {{23640 * UM, 29200 * UM}, {25240 * UM, 30800 * UM}}};
    origin = (CpBoardPoint){0, 0};
    mt_board();
    lead_crystal();
    mt_plane("GND", "B.Cu", whole, holes, 2U);
    CHECK(mt_open(), "open the board");
    const uint32_t edge = mt_obligation(CP_OBL_OSCILLATOR_PLANE_EDGE_DISTANCE, "S:Y1 R:=GND",
                                        1 * MM, -1);
    const uint32_t gaps = mt_obligation(CP_OBL_OSCILLATOR_GROUND_GAPS, "S:Y1 R:=GND", -1, 0);
    mt_expect(edge, CP_OBL_PASS, 18960 * UM, 0);
    mt_expect(gaps, CP_OBL_PASS, 0, 0);
}

/* ---- Gaps in the ground plane ----------------------------------------------------------- */

static void test_gaps(void)
{
    const CpBoardBox slots[2] = {{{21800 * UM, 20 * MM}, {22200 * UM, 40 * MM}},
                                 {{23 * MM, 26 * MM}, {24 * MM, 28 * MM}}};
    const CpBoardBox half = {{21 * MM, 200 * UM}, {99800 * UM, 79800 * UM}};
    good_board("In1.Cu");
    plane_with(slots, 1U);
    CHECK(mt_open(), "open the board with a slot beneath the crystal");
    const uint32_t item = mt_obligation(CP_OBL_OSCILLATOR_GROUND_GAPS, WITH_GROUND, -1, 0);
    mt_expect(item, CP_OBL_FAIL, 1 * CP_OBL_SCALE, 0);
    CHECK(mt_note_has(item, "1 gap beneath the oscillator in the plane of GND on In1.Cu."),
          "the note");
    CHECK(mt_place_near(item, at(22.0, 30.0), 6 * MM)
          && mt_answer(item)->value.place_count == 1U, "one place");
    plane_with(slots, 2U);
    CHECK(mt_open(), "open the board with two slots");
    mt_expect(item, CP_OBL_FAIL, 2 * CP_OBL_SCALE, 0);
    mt_again();
    circuit();
    mt_plane("GND", "In1.Cu", half, slots, 2U);
    CHECK(mt_open(), "open the board with a plane that ends beneath the crystal");
    mt_expect(item, CP_OBL_FAIL, 3 * CP_OBL_SCALE, 0);
    CHECK(mt_answer(item)->value.place_count == 3U, "three places");
    mt_again();
    circuit();
    CHECK(mt_open(), "open the board without a plane");
    mt_expect(item, CP_OBL_FAIL, 1 * CP_OBL_SCALE, 0);
    CHECK(mt_note_has(item, "No other layer has a plane of GND. So the result is at least one gap."), "the note");
    CHECK(!mt_note_has(item, "not proven"), "the note gives the reason");
    plane_with(NULL, 0U);
    CHECK(mt_open(), "open the corrected board");
    mt_expect(item, CP_OBL_PASS, 0, 0);
}

static void test_gap_details(void)
{
    const CpBoardBox touching = {{15 * MM, 20 * MM}, {20200 * UM, 40 * MM}};
    const CpBoardBox between = {{21700 * UM, 29900 * UM}, {22300 * UM, 30100 * UM}};
    const CpBoardBox single = {{21500 * UM, 29500 * UM}, {22500 * UM, 30500 * UM}};
    const CpBoardBox both = {{21500 * UM, 29100 * UM}, {22500 * UM, 30900 * UM}};
    /* 0.6 um is in the range of the rounding errors of the shapes. */
    const CpBoardBox narrow = {{21 * MM, 30 * MM}, {23 * MM, 30 * MM + 600}};
    good_board("In1.Cu");
    plane_with(&touching, 1U);
    CHECK(mt_open(), "open the board with a slot that touches the crystal");
    const uint32_t item = mt_obligation(CP_OBL_OSCILLATOR_GROUND_GAPS, WITH_GROUND, -1, 0);
    mt_expect(item, CP_OBL_PASS, 0, 0);
    plane_with(&between, 1U);
    CHECK(mt_open(), "open the board with a slot between the pads");
    mt_expect(item, CP_OBL_FAIL, 1 * CP_OBL_SCALE, 0);
    CHECK(mt_place_near(item, at(22.0, 30.0), 500 * UM)
          && strcmp(mt_answer(item)->texts[0].one, mt_answer(item)->texts[0].two) != 0,
          "the place names the crystal");
    plane_with(&single, 1U);
    mt_via("S1", at(22.0, 30.0), "SCL");
    CHECK(mt_open(), "open the board with a via between the pads");
    mt_expect(item, CP_OBL_PASS, 0, 0);
    plane_with(&both, 1U);
    mt_via("S1", at(22.0, 29.6), "SCL");
    mt_via("S2", at(22.0, 30.4), "SCM");
    CHECK(mt_open(), "open the board with two vias in one hole");
    mt_expect(item, CP_OBL_FAIL, 1 * CP_OBL_SCALE, 0);
    plane_with(&narrow, 1U);
    CHECK(mt_open(), "open the board with a slot that is no slot");
    mt_expect(item, CP_OBL_PASS, 0, 0);
}

/* Compare the number of gaps with a simple rule. All shapes are rectangles: a part with two
 * pads covers the rectangle around them. */
static uint32_t seed = 1U;

static int32_t pick(int32_t count)
{
    seed = seed * 1103515245U + 12345U;
    return (int32_t)((seed >> 16) % (uint32_t)count);
}

static bool overlap(CpBoardBox one, CpBoardBox two)
{
    return (bool)(one.min.x < two.max.x && two.min.x < one.max.x
                  && one.min.y < two.max.y && two.min.y < one.max.y);
}

/* Holes in cells of 2.4 mm, so that they do not touch. The plane starts at x = 14 mm. */
static size_t random_holes(CpBoardBox *holes)
{
    size_t count = 0U;
    for (int32_t row = 0; row < 4; ++row) {
        for (int32_t column = 0; column < 4; ++column) {
            const CpBoardPoint corner = {15000 * UM + column * 2400 * UM + pick(8) * 100 * UM,
                                         20000 * UM + row * 2400 * UM + pick(8) * 100 * UM};
            if (pick(2) == 0) {
                const CpBoardBox hole = {
                    corner, {corner.x + (1 + pick(15)) * 100 * UM,
                             corner.y + (1 + pick(15)) * 100 * UM}};
                holes[count] = hole;
                count++;
            }
        }
    }
    return count;
}

/* The distance of the two pads of a part to a rectangle without copper, in nanometres. */
static double pads_gap(CpBoardPoint place, CpBoardBox hole)
{
    double best = 1e9;
    for (int32_t i = -1; i <= 1; i += 2) {
        const double x = (double)place.x + i * 0.8 * (double)MM;
        const double right = (double)hole.min.x - (x + 0.4 * (double)MM);
        const double left = x - 0.4 * (double)MM - (double)hole.max.x;
        const double low = (double)hole.min.y - ((double)place.y + 0.45 * (double)MM);
        const double high = (double)place.y - 0.45 * (double)MM - (double)hole.max.y;
        best = fmin(best, hypot(fmax(0.0, fmax(left, right)), fmax(0.0, fmax(low, high))));
    }
    return best;
}

static void test_random_gaps(void)
{
    static const char *const names[] = {"Y1", "C1", "C2"};
    const CpBoardBox plane = {{14 * MM, 200 * UM}, {99800 * UM, 79800 * UM}};
    const CpBoardBox outside = {{0, 0}, {14 * MM, 80 * MM}};
    origin = (CpBoardPoint){0, 0};
    for (int round = 0; round < 60; ++round) {
        CpBoardBox holes[16];
        CpBoardBox areas[3];
        const size_t count = random_holes(holes);
        int64_t expected = 0;
        double edge = 1e9;
        mt_board();
        for (size_t i = 0U; i < 3U; ++i) {
            const CpBoardPoint place = {14000 * UM + pick(100) * 100 * UM,
                                        20000 * UM + pick(100) * 100 * UM};
            mt_two_pads(names[i], "x", place, 0, i == 1U ? "XO" : "XI", "GND");
            areas[i].min = (CpBoardPoint){place.x - 1200 * UM, place.y - 450 * UM};
            areas[i].max = (CpBoardPoint){place.x + 1200 * UM, place.y + 450 * UM};
            edge = fmin(edge, pads_gap(place, outside));
            for (size_t k = 0U; k < count; ++k) {
                edge = fmin(edge, pads_gap(place, holes[k]));
            }
        }
        for (size_t i = 0U; i < count; ++i) {
            expected += overlap(holes[i], areas[0]) || overlap(holes[i], areas[1])
                || overlap(holes[i], areas[2]) ? 1 : 0;
        }
        expected += overlap(outside, areas[0]) || overlap(outside, areas[1])
            || overlap(outside, areas[2]) ? 1 : 0;
        mt_plane("GND", "In1.Cu", plane, holes, count);
        CHECK(mt_open(), "open a random board");
        const uint32_t item = mt_obligation(CP_OBL_OSCILLATOR_GROUND_GAPS,
                                            "S:Y1 S:C1 S:C2 R:=GND", -1, 0);
        (void)mt_judge(item);
        CHECK(mt_answer(item)->value.has_value
              && mt_answer(item)->value.high == expected * CP_OBL_SCALE, "the number of gaps");
        const uint32_t distance = mt_obligation(CP_OBL_OSCILLATOR_PLANE_EDGE_DISTANCE,
                                                "S:Y1 S:C1 S:C2 R:=GND", 1 * MM, -1);
        (void)mt_judge(distance);
        CHECK(mt_answer(distance)->value.has_value
              && llabs(mt_answer(distance)->value.high - llround(edge)) <= 2,
              "the distance to the edge of the plane");
    }
}

/* ---- Signals beneath ----------------------------------------------------------------- */

/* Without a plane, all layers count. SCL goes beneath C2 and two tracks, and is still one
 * signal. R5 on the bottom has a pad beneath the crystal. */
static void test_beneath_without_plane(void)
{
    static const Pin pads[] = {{"R5", 1, -0.8, 0.0, "SCM", "passive"},
                               {"R5", 2, 0.8, 0.0, "VDD", "passive"}};
    origin = (CpBoardPoint){0, 0};
    mt_board();
    circuit();
    mt_two_pads("C9", "100n", at(40.0, 30.0), 0, "VDD", "GND");
    track("B.Cu", "SCL", at(22.4, 32.0), at(22.4, 38.0));
    track("In1.Cu", "VDD", at(22.4, 20.0), at(22.4, 38.0));
    part_start("R5", "B", at(23.0, 30.0));
    pins(pads, 2U, "0.8 0.9", "B");
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_OSCILLATOR_SIGNALS_BENEATH, WITH_GROUND, -1, 0);
    mt_expect(item, CP_OBL_FAIL, 2 * CP_OBL_SCALE, 0);
    CHECK(mt_note_has(item, "No other layer has a plane of GND.")
          && mt_note_has(item, "SCM is beneath Y1.1 on B.Cu.")
          && mt_note_has(item, "SCL is beneath C2.2 on B.Cu.")
          && mt_note_has(item, "2 signals beneath the oscillator."), "the note");
    CHECK(mt_answer(item)->value.place_count == 2U
          && strcmp(mt_answer(item)->places[0].layer, "B.Cu") == 0, "two places");
    const uint32_t gap = mt_obligation(CP_OBL_OSCILLATOR_SIGNAL_DISTANCE, WITH_GROUND, 1 * MM, -1);
    mt_expect(gap, CP_OBL_FAIL, 0, 0);
    /* A supply net is no signal. */
    mt_again();
    circuit();
    mt_two_pads("C9", "100n", at(40.0, 30.0), 0, "VDD", "GND");
    track("In1.Cu", "VDD", at(22.4, 20.0), at(22.4, 38.0));
    CHECK(mt_open(), "open the board with only a supply beneath");
    mt_expect(item, CP_OBL_PASS, 0, 0);
    /* Without its capacitor, the same net is a signal: see "a supply net". */
    mt_again();
    circuit();
    track("In1.Cu", "VDD", at(22.4, 20.0), at(22.4, 38.0));
    CHECK(mt_open(), "open the board without the capacitor");
    mt_expect(item, CP_OBL_FAIL, 1 * CP_OBL_SCALE, 0);
}

/* A trace between the pads touches no copper of the crystal, but it is beneath it. */
static void test_between_pads(void)
{
    good_board("In1.Cu");
    track("F.Cu", "SCL", at(22.0, 28.0), at(22.0, 31.0));
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_OSCILLATOR_SIGNALS_BENEATH, WITH_GROUND, -1, 0);
    const uint32_t gap = mt_obligation(CP_OBL_OSCILLATOR_SIGNAL_DISTANCE, WITH_GROUND,
                                       100 * UM, -1);
    mt_expect(item, CP_OBL_FAIL, 1 * CP_OBL_SCALE, 0);
    CHECK(mt_note_has(item, "SCL is beneath Y1 on F.Cu."), "the note");
    mt_expect(gap, CP_OBL_FAIL, 0, 0);
    CHECK(mt_note_has(gap, "SCL is beneath Y1 on F.Cu."), "the note of the distance");
    mt_again();
    circuit();
    mt_plane("GND", "In1.Cu", whole, NULL, 0U);
    track("F.Cu", "SCL", at(22.0, 24.0), at(22.0, 28.2));
    CHECK(mt_open(), "open the board with the trace above the crystal");
    mt_expect(item, CP_OBL_PASS, 0, 0);
    /* The end of SCL at (22, 28.3) is this far from the corner of Y1.4 at (21.6, 28.55). */
    mt_expect(gap, CP_OBL_PASS, llround((hypot(0.4, 0.35) - 0.1) * (double)MM), 2);
}

/* The pads with a radius of 0.4 mm are at x = 19.56 and x = 24.44. A trace between them is
 * beneath the crystal up to the common tangent of the two pads at y = 29.6. */
static void test_between_round_pads(void)
{
    for (int i = 0; i < 2; ++i) {
        const double y = i == 0 ? 29.6 : 29.4;
        origin = (CpBoardPoint){0, 0};
        mt_board();
        lead_crystal();
        mt_plane("GND", "In1.Cu", whole, NULL, 0U);
        track("F.Cu", "SCL", at(21.0, y), at(23.0, y));
        CHECK(mt_open(), "open the board");
        const uint32_t item = mt_obligation(CP_OBL_OSCILLATOR_SIGNALS_BENEATH, "S:Y1 R:=GND",
                                            -1, 0);
        mt_expect(item, i == 0 ? CP_OBL_FAIL : CP_OBL_PASS, i == 0 ? CP_OBL_SCALE : 0, 0);
    }
}

/* C1 has leads, and its ground pad has copper on In1.Cu. This is no plane there, so it is still not clear
 * which layer has the plane. */
static void test_ground_pad_with_hole(void)
{
    const CpBoardBox left = {{200 * UM, 200 * UM}, {60 * MM, 79800 * UM}};
    const CpBoardBox right = {{61 * MM, 200 * UM}, {99800 * UM, 79800 * UM}};
    origin = (CpBoardPoint){0, 0};
    mt_board();
    crystal(at(22.0, 30.0));
    part_start("C1", "F", at(22.0, 26.0));
    mt_add("(pad \"1\" thru_hole circle (at 0 0) (size 0.8 0.8) (drill 0.5) (layers \"*.Cu\")"
           " (net \"GND\") (uuid C1_1)))\n");
    mt_plane("VDD", "In1.Cu", left, NULL, 0U);
    mt_plane("GND", "In1.Cu", right, NULL, 0U);
    mt_plane("GND", "In2.Cu", whole, NULL, 0U);
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_OSCILLATOR_GROUND_GAPS, "S:Y1 S:C1 R:=GND", -1, 0);
    mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NO_VALUE);
    CHECK(mt_note_has(item, "In2.Cu has copper of GND there."), "the plane");
}

/* The ground pad of the crystal has a via with a ring on In1.Cu. This ring is no plane there, so
 * it is still not clear which layer has the plane. */
static void test_via_in_ground_pad(void)
{
    const CpBoardBox left = {{200 * UM, 200 * UM}, {60 * MM, 79800 * UM}};
    const CpBoardBox right = {{61 * MM, 200 * UM}, {99800 * UM, 79800 * UM}};
    const CpBoardBox hole = {{22600 * UM, 30350 * UM}, {23600 * UM, 31350 * UM}};
    origin = (CpBoardPoint){0, 0};
    mt_board();
    uint32_t item = 0U;
    for (int i = 0; i < 2; ++i) {
        mt_again();
        circuit();
        if (i == 1) {
            mt_via("G9", at(23.1, 30.85), "GND");
        }
        mt_plane("VDD", "In1.Cu", left, &hole, (size_t)i);
        mt_plane("GND", "In1.Cu", right, NULL, 0U);
        mt_plane("GND", "In2.Cu", whole, NULL, 0U);
        CHECK(mt_open(), "open the board");
        item = i == 0 ? mt_obligation(CP_OBL_OSCILLATOR_GROUND_GAPS, WITH_GROUND, -1, 0) : item;
        mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NO_VALUE);
        CHECK(mt_note_has(item, "In2.Cu has copper of GND there."), "the plane");
    }
}

/* A small ground area beneath the crystal is a plane if the rest of its layer is filled too. This
 * is not known if the board has no edge, or if a zone of another net has no fill. */
static void test_plane_layer_not_known(void)
{
    static const char *const notes[3] = {
        "The board has no edge", "A zone on In1.Cu has no fill", ""};
    const CpBoardBox ground = {{10 * MM, 20 * MM}, {40 * MM, 40 * MM}};
    const CpBoardBox rest = {{41 * MM, MM}, {99 * MM, 79 * MM}};
    origin = (CpBoardPoint){0, 0};
    mt_board();
    uint32_t item = 0U;
    for (int i = 0; i < 3; ++i) {
        if (i == 0) {
            mt_again_without_edge();
        } else {
            mt_again();
        }
        circuit();
        mt_plane("GND", "In1.Cu", i == 0 ? whole : ground, NULL, 0U);
        if (i == 1) {
            empty_zone("VDD", "In1.Cu");
        }
        if (i == 2) {
            mt_plane("VDD", "In1.Cu", rest, NULL, 0U);
        }
        CHECK(mt_open(), "open the board");
        item = i == 0 ? mt_obligation(CP_OBL_OSCILLATOR_GROUND_GAPS, WITH_GROUND, -1, 0) : item;
        if (i < 2) {
            mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NO_VALUE);
        } else {
            mt_expect(item, CP_OBL_PASS, 0, 0);
        }
        CHECK(mt_note_has(item, notes[i]), "the note");
    }
}

/* The fill of a zone of a signal, on the layer between the crystal and its plane. */
static void test_signal_zone(void)
{
    const CpBoardBox area = {{15 * MM, 29 * MM}, {21 * MM, 40 * MM}};
    good_board("In2.Cu");
    mt_plane("SCL", "In1.Cu", area, NULL, 0U);
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_OSCILLATOR_SIGNALS_BENEATH, WITH_GROUND, -1, 0);
    mt_expect(item, CP_OBL_FAIL, 1 * CP_OBL_SCALE, 0);
    mt_again();
    circuit();
    mt_plane("GND", "In2.Cu", whole, NULL, 0U);
    empty_zone("SCL", "In1.Cu");
    CHECK(mt_open(), "open the board with a signal zone without a fill");
    mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NO_VALUE);
    mt_fills_old(true);
    mt_again();
    circuit();
    mt_plane("GND", "In2.Cu", whole, NULL, 0U);
    CHECK(mt_open(), "the fills are old");
    mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NO_VALUE);
}

/* ---- The distance to other signals --------------------------------------------------- */

static void test_signal_distance(void)
{
    good_board("In1.Cu");
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_OSCILLATOR_SIGNAL_DISTANCE, WITH_GROUND,
                                        4 * MM, -1);
    /* SIG_A and SIG_B start 1 mm from the clock pins, but this is the fan-out of the chip. */
    mt_expect(item, CP_OBL_FAIL, 3050 * UM, 0);
    CHECK(mt_note_has(item, "C1.1 is 3.05 mm from a track of SDA on F.Cu."), "the note");
    CHECK(mt_place_near(item, at(23.5, 26.55), 1200 * UM)
          && strcmp(mt_answer(item)->places[0].layer, "F.Cu") == 0, "the place is on C1");
    /* The chip can be known only by its part. */
    const uint32_t by_part = mt_obligation(CP_OBL_OSCILLATOR_SIGNAL_DISTANCE,
                                           "S:Y1 S:C1 S:C2 V:U1 R:=GND", 4 * MM, -1);
    mt_expect(by_part, CP_OBL_FAIL, 3050 * UM, 0);
    /* A signal that goes back to the clock after the fan-out counts. */
    mt_again();
    circuit();
    mt_plane("GND", "In1.Cu", whole, NULL, 0U);
    track("F.Cu", "SIG_A", at(28.5, 25.0), at(25.6, 25.0));
    track("F.Cu", "SIG_A", at(25.6, 25.0), at(25.6, 28.0));
    CHECK(mt_open(), "open the board with a chip signal near the oscillator");
    /* From the side of C1.2 at x = 25.1 to the track, whose middle is at x = 25.6. */
    mt_expect(item, CP_OBL_FAIL, 400 * UM, 0);
}

/* A signal zone on two layers. The fill behind the ground plane is nearer, but does not
 * count. The left side of the crystal is at x = 20.2. */
static void test_signal_layers(void)
{
    good_board("In1.Cu");
    mt_add("(zone (net \"SCL\") (layers \"F.Cu\" \"B.Cu\") (uuid two) (hatch edge 0.5)\n"
           "(connect_pads (clearance 0.2)) (min_thickness 0.2) (fill yes (thermal_gap 0.3)\n"
           " (thermal_bridge_width 0.3))\n(polygon (pts (xy 17 28) (xy 19.2 28) (xy 19.2 32)"
           " (xy 17 32)))\n(filled_polygon (layer \"F.Cu\") (pts (xy 17 28) (xy 18.2 28)"
           " (xy 18.2 32) (xy 17 32)))\n(filled_polygon (layer \"B.Cu\") (pts (xy 17 28)"
           " (xy 19.2 28) (xy 19.2 32) (xy 17 32))))\n");
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_OSCILLATOR_SIGNAL_DISTANCE, WITH_GROUND,
                                        1 * MM, -1);
    mt_expect(item, CP_OBL_PASS, 2 * MM, 0);
}

static void test_no_other_signal(void)
{
    static const Pin pads[] = {{"U1", 5, -3.0, -0.5, "XI", "input"},
                               {"U1", 6, -3.0, 0.5, "XO", "output"}};
    origin = (CpBoardPoint){0, 0};
    mt_board();
    part_start("U1", "F", at(30.0, 30.0));
    pins(pads, 2U, "1 0.5", "F");
    crystal(at(22.0, 30.0));
    routes();
    mt_two_pads("C1", "12p", at(23.9, 27.0), 0, "XI", "GND");
    mt_two_pads("C2", "12p", at(21.7, 34.0), 0, "XO", "GND");
    mt_plane("GND", "In1.Cu", whole, NULL, 0U);
    track("B.Cu", "SCL", at(22.0, 20.0), at(22.0, 40.0));
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_OSCILLATOR_SIGNAL_DISTANCE, WITH_GROUND,
                                        1 * MM, -1);
    mt_expect_reason(item, CP_OBL_PASS, CP_OBL_REASON_NONE);
    CHECK(mt_note_has(item, "No other signal is on the layers from the oscillator to its ground "
                      "plane."), "the note");
    /* A trace that is not in the obligation has an effect. */
    mt_again();
    part_start("U1", "F", at(30.0, 30.0));
    pins(pads, 2U, "1 0.5", "F");
    crystal(at(22.0, 30.0));
    routes();
    mt_two_pads("C1", "12p", at(23.9, 27.0), 0, "XI", "GND");
    mt_two_pads("C2", "12p", at(21.7, 34.0), 0, "XO", "GND");
    mt_plane("GND", "In1.Cu", whole, NULL, 0U);
    track("F.Cu", "SCL", at(5.0, 20.0), at(5.0, 40.0));
    CHECK(mt_open(), "open the board with a signal");
    mt_expect(item, CP_OBL_PASS, 15100 * UM, 0);
}

/* ---- An oscillator module -------------------------------------------------------------- */

/* The trace of the output belongs to other rules, so its way beneath the module and to the
 * edge of the board is not a finding here. */
static void module(const char *enable)
{
    const Pin list[] = {
        {"X1", 1, -1.1, 0.85, enable, "input"}, {"X1", 2, 1.1, 0.85, "GND", "power_in"},
        {"X1", 3, 1.1, -0.85, "MCLK", "output"}, {"X1", 4, -1.1, -0.85, "VCC", "power_in"}};
    part_start("X1", "F", at(22.0, 30.0));
    pins(list, sizeof list / sizeof list[0], "1.4 1.2", "F");
    mt_two_pads("C1", "100n", at(23.9, 27.0), 0, "VCC", "GND");
    mt_two_pads("R1", "33", at(40.0, 29.15), 0, "MCLK", "CLK");
    mt_two_pads("R2", "10k", at(17.0, 34.0), 0, "OSC_EN", "VCC");
    track("F.Cu", "MCLK", at(23.1, 29.15), at(39.2, 29.15));
    track("In1.Cu", "MCLK", at(22.0, 1.0), at(22.0, 40.0));
    mt_plane("GND", "In2.Cu", whole, NULL, 0U);
}

static void test_module(void)
{
    origin = (CpBoardPoint){0, 0};
    mt_board();
    module("OSC_EN");
    CHECK(mt_open(), "open the board");
    const char *const nets = "S:X1 V:=MCLK V:=OSC_EN";
    const char *const all = "S:X1 V:=MCLK V:=OSC_EN R:=GND";
    const uint32_t edge = mt_obligation(CP_OBL_OSCILLATOR_BOARD_EDGE_DISTANCE, nets, 3 * MM, -1);
    mt_expect(edge, CP_OBL_PASS, 20200 * UM, 0);
    const uint32_t beneath = mt_obligation(CP_OBL_OSCILLATOR_SIGNALS_BENEATH, all, -1, 0);
    mt_expect(beneath, CP_OBL_PASS, 0, 0);
    const uint32_t gaps = mt_obligation(CP_OBL_OSCILLATOR_GROUND_GAPS, all, -1, 0);
    mt_expect(gaps, CP_OBL_PASS, 0, 0);
    /* CLK starts at the other pad of R1, at (40.4, 29.6). For the net MCLK, this pad is the
     * fan-out of R1. So the distance is from the corner of X1.2 at (23.8, 30.25). */
    const uint32_t gap = mt_obligation(CP_OBL_OSCILLATOR_SIGNAL_DISTANCE, all, 3 * MM, -1);
    mt_expect(gap, CP_OBL_PASS, llround(hypot(16.6, 0.65) * (double)MM), 2);
    mt_again();
    module("ENABLE");
    mt_two_pads("R3", "10k", at(17.0, 38.0), 0, "ENABLE", "VCC");
    CHECK(mt_open(), "the enable pin has a different net");
    mt_expect(gaps, CP_OBL_NOT_CHECKED, 0, 0);
    CHECK(mt_note_has(gaps, "The obligation does not name the net ENABLE of X1.1."), "the note");
}

void test_measure_oscillator(void)
{
    test_o6_board_edge();
    test_o6_signal_beneath();
    test_chip_distance();
    test_chip_whole_parts();
    test_chip_no_fix();
    test_chip_series();
    test_chip_resistor_to_ground();
    test_chip_resistor_across();
    test_chip_objects();
    test_other_side();
    test_chip_on_bottom();
    test_edge_fix();
    test_edge_names();
    test_named_track();
    test_connector();
    test_connector_kinds();
    test_connector_special();
    test_many_unknown();
    test_plane_edge();
    test_plane_edge_vias();
    test_plane_not_known();
    test_plane_without_edge();
    test_plane_on_other_layer();
    test_bottom();
    test_lead_crystal();
    test_gaps();
    test_gap_details();
    test_random_gaps();
    test_beneath_without_plane();
    test_between_pads();
    test_between_round_pads();
    test_ground_pad_with_hole();
    test_via_in_ground_pad();
    test_plane_layer_not_known();
    test_signal_zone();
    test_signal_distance();
    test_signal_layers();
    test_no_other_signal();
    test_module();
}
