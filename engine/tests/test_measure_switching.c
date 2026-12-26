#include "measure_testing.h"
#include <math.h>

/* Converters with switched current. All expected numbers are calculated by hand from the
 * geometry beside them. */

/* ---- The loop -------------------------------------------------------------------------- */

/* A converter with VIN at (50, 40), GND at (50, 44) and the switch pin SW between them at
 * (52, 42). All pads are 1 mm x 1 mm on the top. */
static void converter(void)
{
    mt_add("(footprint \"T:U\" (layer \"F.Cu\") (uuid U1) (at 50 42)\n"
           "(property \"Reference\" \"U1\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"1\" smd rect (at 0 -2) (size 1 1) (layers \"F.Cu\") (net \"VIN\")\n"
           " (pintype \"power_in\") (uuid U1_1))\n"
           "(pad \"2\" smd rect (at 2 0) (size 1 1) (layers \"F.Cu\") (net \"SW\")\n"
           " (pintype \"output\") (uuid U1_2))\n"
           "(pad \"3\" smd rect (at 0 2) (size 1 1) (layers \"F.Cu\") (net \"GND\")\n"
           " (pintype \"power_in\") (uuid U1_3)))\n");
}

/* A capacitor with a pad at (x, 40) and one at (x, 44). */
static void capacitor(const char *name, double x, const char *one, const char *two,
                      const char *attributes)
{
    mt_add("(footprint \"T:C\" (layer \"F.Cu\") (uuid %s) (at %.3f 42) (attr smd%s)\n"
           "(property \"Reference\" \"%s\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"1\" smd rect (at 0 -2) (size 1 1) (layers \"F.Cu\") (net \"%s\")"
           " (uuid %s_1))\n"
           "(pad \"2\" smd rect (at 0 2) (size 1 1) (layers \"F.Cu\") (net \"%s\")"
           " (uuid %s_2)))\n",
           name, x, attributes, name, one, name, two, name);
}

static void track(const char *layer, double x1, double y1, double x2, double y2, double width,
                  const char *net)
{
    const CpBoardPoint from = {(int32_t)lround(x1 * 1e6), (int32_t)lround(y1 * 1e6)};
    const CpBoardPoint to = {(int32_t)lround(x2 * 1e6), (int32_t)lround(y2 * 1e6)};
    mt_track(layer, from, to, (int32_t)lround(width * 1e6), net);
}

/* The traces from x to the converter on the top. */
static void traces(double x)
{
    track("F.Cu", x, 40, 50, 40, 0.5, "VIN");
    track("F.Cu", x, 44, 50, 44, 0.5, "GND");
}

static const char *const loop_text = "S:C1.1 S:U1.1 S:U1.2 S:U1.3 S:C1.2 V:=SW R:=GND";

/* Two ways of 5 mm, 4 mm in the capacitor, and 2 times sqrt(2 * 2 + 2 * 2) mm in U1. */
static const int64_t base_length = 14 * MM + 5656854;

static uint32_t length_of(const char *objects, int64_t max)
{
    return mt_obligation(CP_OBL_SWITCHING_LOOP_LENGTH, objects, -1, max);
}

static uint32_t layers_of(const char *objects, int64_t max)
{
    return mt_obligation(CP_OBL_SWITCHING_LOOP_LAYERS, objects, -1, max * (int64_t)MM);
}

/* A loop on one layer, and the same loop with its ground on the bottom. */
static void test_loop(void)
{
    mt_board();
    converter();
    capacitor("C1", 45, "VIN", "GND", "");
    traces(45);
    CHECK(mt_open(), "the loop on the top");
    const uint32_t length = length_of(loop_text, 20 * MM);
    const uint32_t layers = layers_of(loop_text, 1);
    mt_expect(length, CP_OBL_PASS, base_length, 2);
    mt_expect(layers, CP_OBL_PASS, 1 * MM, 0);
    CHECK(mt_note_has(length, "The loop is C1.1, U1.1, U1.2, U1.3, C1.2. Its longest way is "
                              "5 mm from C1.1 to U1.1."), "the note of the length");
    CHECK(mt_place_near(length, (CpBoardPoint){45 * MM, 40 * MM}, 0), "the place");
    CHECK(mt_note_has(layers, "It uses F.Cu."), "the note of the layers");
    mt_again();
    converter();
    capacitor("C1", 45, "VIN", "GND", "");
    track("F.Cu", 45, 40, 50, 40, 0.5, "VIN");
    track("F.Cu", 45, 44, 46, 44, 0.5, "GND");
    track("B.Cu", 46, 44, 49, 44, 0.5, "GND");
    track("F.Cu", 49, 44, 50, 44, 0.5, "GND");
    mt_via("V1", (CpBoardPoint){46 * MM, 44 * MM}, "GND");
    mt_via("V2", (CpBoardPoint){49 * MM, 44 * MM}, "GND");
    CHECK(mt_open(), "the ground on the bottom");
    /* The middle of the bottom copper is 1.535 mm below that of the top copper. */
    mt_expect(length, CP_OBL_FAIL, base_length + 2 * 1535 * UM, 2);
    mt_expect(layers, CP_OBL_FAIL, 2 * MM, 0);
    CHECK(mt_note_has(layers, "It uses F.Cu and B.Cu."), "the note names both layers");
    CHECK(mt_place_near(layers, (CpBoardPoint){46 * MM, 44 * MM}, 0)
              || mt_place_near(layers, (CpBoardPoint){49 * MM, 44 * MM}, 0),
          "the place is a via");
    CHECK(mt_judge(length)->measured.place_count == 2U, "two ways");
}

/* A trace that is an arc: the shortest way touches the inner side of the arc, with the radius
 * 2.25 mm around (47.5, 40). It has two tangents of sqrt(2.5^2 - 2.25^2) mm, and
 * pi - 2 acos(2.25 / 2.5) of the circle. */
static void test_arc(void)
{
    const double tangents = 2.0 * sqrt(2.5 * 2.5 - 2.25 * 2.25);
    const double turn = 2.25 * (3.14159265358979 - 2.0 * acos(2.25 / 2.5));
    mt_board();
    converter();
    capacitor("C1", 45, "VIN", "GND", "");
    mt_add("(arc (start 45 40) (mid 47.5 37.5) (end 50 40) (width 0.5) (layer \"F.Cu\")"
           " (net \"VIN\") (uuid A1))\n");
    track("F.Cu", 45, 44, 50, 44, 0.5, "GND");
    CHECK(mt_open(), "an arc");
    const uint32_t item = length_of(loop_text, 30 * MM);
    mt_expect(item, CP_OBL_PASS,
              base_length - 5 * MM + (int64_t)llround((tangents + turn) * 1e6), 7300);
    CHECK(mt_judge(item)->measured.error >= 6300, "the error of an arc");
}

/* With capacitors in parallel, the one with the shortest loop counts. */
static void test_parallel(void)
{
    mt_board();
    converter();
    capacitor("C1", 40, "VIN", "GND", "");
    capacitor("C2", 46, "VIN", "GND", "");
    capacitor("C3", 48, "VIN", "GND", " dnp");
    capacitor("C4", 49, "VIN", "OUT", "");
    capacitor("C5", 43, "VIN", "GND", "");
    traces(40);
    CHECK(mt_open(), "five capacitors");
    const uint32_t best = length_of(loop_text, 20 * MM);
    /* C2 has two ways of 4 mm. C1 would have two ways of 10 mm. */
    mt_expect(best, CP_OBL_PASS, base_length - 2 * MM, 2);
    CHECK(mt_note_has(best, "The loop is C2.1, U1.1, U1.2, U1.3, C2.2."), "C2 is the best");
    mt_expect(layers_of(loop_text, 1), CP_OBL_PASS, 1 * MM, 0);
    /* C2 is not fitted now, and C6 is nearer but has no trace. */
    mt_again();
    converter();
    capacitor("C1", 40, "VIN", "GND", "");
    capacitor("C2", 46, "VIN", "GND", " dnp");
    capacitor("C5", 43, "VIN", "GND", "");
    capacitor("C6", 53, "VIN", "GND", "");
    traces(40);
    CHECK(mt_open(), "C2 is not fitted");
    mt_expect(best, CP_OBL_FAIL, base_length + 4 * MM, 2);
    CHECK(mt_note_has(best, "The loop is C5.1, U1.1"), "C5 is the best");
}

/* A loop of two capacitors in parallel. The search for the best capacitor must not put the first
 * one also at the place of the second one: this loop has no way along copper. */
static void test_two_capacitors(void)
{
    mt_board();
    converter();
    capacitor("C1", 40, "VIN", "GND", "");
    capacitor("C2", 43, "VIN", "GND", "");
    capacitor("C3", 46, "VIN", "GND", "");
    traces(40);
    CHECK(mt_open(), "three capacitors");
    /* Two ways of 3 mm, and 4 mm from pad to pad in each capacitor. */
    const uint32_t item = length_of("S:C1.1 S:C2.1 S:C2.2 S:C1.2", 20 * MM);
    mt_expect(item, CP_OBL_PASS, 14 * MM, 2);
    CHECK(mt_note_has(item, "The loop is C1.1, C2.1, C2.2, C1.2."), "both are in the loop");
    mt_expect(layers_of("S:C1.1 S:C2.1 S:C2.2 S:C1.2", 1), CP_OBL_PASS, 1 * MM, 0);
}

/* VIN and GND have a second pad 4 mm farther from the capacitor. The nearer pads count, also if
 * the pin is the first one of the loop. */
static void draw_two_pads(void)
{
    mt_add("(footprint \"T:U\" (layer \"F.Cu\") (uuid U1) (at 50 42)\n"
           "(property \"Reference\" \"U1\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"1\" smd rect (at 0 -2) (size 1 1) (layers \"F.Cu\") (net \"VIN\") (uuid U1_1))\n"
           "(pad \"1\" smd rect (at 0 -6) (size 1 1) (layers \"F.Cu\") (net \"VIN\") (uuid U1_4))\n"
           "(pad \"2\" smd rect (at 2 0) (size 1 1) (layers \"F.Cu\") (net \"SW\") (uuid U1_2))\n"
           "(pad \"3\" smd rect (at 0 2) (size 1 1) (layers \"F.Cu\") (net \"GND\") (uuid U1_3))\n"
           "(pad \"3\" smd rect (at 0 6) (size 1 1) (layers \"F.Cu\") (net \"GND\")"
           " (uuid U1_5)))\n");
    capacitor("C1", 45, "VIN", "GND", "");
    traces(45);
    track("F.Cu", 50, 40, 50, 36, 0.5, "VIN");
    track("F.Cu", 50, 44, 50, 48, 0.5, "GND");
}

static void test_two_pads(void)
{
    static const char *const texts[2] = {"S:C1.1 S:U1.1 S:U1.2 S:U1.3 S:C1.2 V:=SW R:=GND",
                                         "S:U1.1 S:U1.2 S:U1.3 S:C1.2 S:C1.1 V:=SW R:=GND"};
    for (int i = 0; i < 2; ++i) {
        mt_board();
        draw_two_pads();
        CHECK(mt_open(), "pins with two pads");
        mt_expect(length_of(texts[i], 20 * MM), CP_OBL_PASS, base_length, 2);
    }
}

/* The pads of the capacitor in the other order, with crossed traces on two layers. */
static void test_turned(void)
{
    mt_board();
    converter();
    capacitor("C1", 45, "VIN", "GND", " dnp");
    mt_add("(footprint \"T:C\" (layer \"F.Cu\") (uuid C2) (at 47 42)\n"
           "(property \"Reference\" \"C2\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"1\" smd rect (at 0 2) (size 1 1) (layers \"F.Cu\") (net \"GND\")"
           " (uuid C2_1))\n"
           "(pad \"2\" smd rect (at 0 -2) (size 1 1) (layers \"F.Cu\") (net \"VIN\")"
           " (uuid C2_2)))\n");
    traces(47);
    CHECK(mt_open(), "pad 2 has the supply");
    /* No current flows through the part that the obligation names, also with C2 beside it. */
    const uint32_t gone = length_of(loop_text, 20 * MM);
    CHECK(mt_judge(gone)->state == CP_OBL_NOT_CHECKED
          && mt_note_has(gone, "C1 is marked as not fitted."), "a named part is not fitted");
    const uint32_t item = length_of("S:C2.2 S:U1.1 S:U1.2 S:U1.3 S:C2.1 V:=SW R:=GND", 20 * MM);
    mt_expect(item, CP_OBL_PASS, base_length - 4 * MM, 2);
    CHECK(mt_note_has(item, "The loop is C2.2, U1.1, U1.2, U1.3, C2.1."), "the pads of C2");
}

/* A gate loop has a resistor and no capacitor. A pin with two pads uses the nearer one. */
static void test_gate(void)
{
    mt_board();
    mt_add("(footprint \"T:D\" (layer \"F.Cu\") (uuid U2) (at 20 20)\n"
           "(property \"Reference\" \"U2\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"1\" smd rect (at 0 0) (size 1 1) (layers \"F.Cu\") (net \"DRV\")"
           " (uuid U2_1))\n"
           "(pad \"2\" smd rect (at 0 30) (size 1 1) (layers \"F.Cu\") (net \"GND\")"
           " (uuid U2_2a))\n"
           "(pad \"2\" smd rect (at 0 4) (size 1 1) (layers \"F.Cu\") (net \"GND\")"
           " (uuid U2_2b)))\n");
    mt_two_pads("R1", "10", (CpBoardPoint){25 * MM, 20 * MM}, 0, "DRV", "GATE");
    mt_add("(footprint \"T:Q\" (layer \"F.Cu\") (uuid Q1) (at 30 20)\n"
           "(property \"Reference\" \"Q1\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"G\" smd rect (at 0 0) (size 1 1) (layers \"F.Cu\") (net \"GATE\")"
           " (uuid Q1_1))\n"
           "(pad \"S\" smd rect (at 0 4) (size 1 1) (layers \"F.Cu\") (net \"GND\")"
           " (uuid Q1_2)))\n");
    track("F.Cu", 20, 20, 24.2, 20, 0.3, "DRV");
    track("F.Cu", 25.8, 20, 30, 20, 0.3, "GATE");
    track("F.Cu", 30, 24, 20, 24, 0.3, "GND");
    track("F.Cu", 20, 24, 20, 50, 0.3, "GND");
    CHECK(mt_open(), "a gate driver");
    const uint32_t item = length_of("S:U2.1 S:R1.1 S:R1.2 S:Q1.G S:Q1.S S:U2.2", 29 * MM);
    /* A rectangle of 10 mm x 4 mm. */
    mt_expect(item, CP_OBL_PASS, 28 * MM, 2);
}

static void expect_unknown(const char *objects, const char *note)
{
    const uint32_t item = length_of(objects, 20 * MM);
    CHECK(mt_judge(item)->state == CP_OBL_NOT_CHECKED, objects);
    CHECK(note[0] == '\0' || mt_note_has(item, note), note);
    CHECK(mt_judge(layers_of(objects, 4))->state == CP_OBL_NOT_CHECKED, "no layers");
}

/* Objects that make no loop, and a net that is not routed. */
static void test_no_loop(void)
{
    mt_board();
    converter();
    capacitor("C1", 45, "VIN", "GND", "");
    track("F.Cu", 45, 40, 50, 40, 0.5, "VIN");
    CHECK(mt_open(), "no ground trace");
    expect_unknown(loop_text, "The copper does not connect the pads of the loop");
    expect_unknown("S:C1.1 S:U1.3 S:U1.1 S:C1.2", "C1.1 and U1.3 follow each other in the loop, "
                   "but they have neither the same net nor the same part.");
    expect_unknown("S:U1.1 S:U1.2 S:U1.3", "All pads of the loop are in one part.");
    expect_unknown("S:C1 S:U1", "The loop needs the name of each pad");
    expect_unknown("S:=VIN S:=GND", "The loop needs the name of each pad");
    expect_unknown("S:C1.1", "A loop needs at least two pads.");
    expect_unknown("S:C1.1 S:U1.1 S:U1.9 S:C1.2", "");
    mt_again();
    converter();
    capacitor("C1", 45, "VIN", "GND", " dnp");
    traces(45);
    CHECK(mt_open(), "the only capacitor is not fitted");
    expect_unknown(loop_text, "C1 is marked as not fitted.");
}

/* ---- The switch node --------------------------------------------------------------------- */

/* The inductor: pad 1 at (60, 42) and pad 2 at (66, 42), 2 mm x 2 mm, and a courtyard from
 * (58, 38) to (68, 46). */
static void inductor(const char *yard)
{
    mt_add("(footprint \"T:L\" (layer \"F.Cu\") (uuid L1) (at 63 42)\n"
           "(property \"Reference\" \"L1\" (at 0 0) (layer \"F.SilkS\"))\n%s"
           "(pad \"1\" smd rect (at -3 0) (size 2 2) (layers \"F.Cu\") (net \"SW\")"
           " (uuid L1_1))\n"
           "(pad \"2\" smd rect (at 3 0) (size 2 2) (layers \"F.Cu\") (net \"OUT\")"
           " (uuid L1_2)))\n", yard);
}

static const char *const yard = "(fp_rect (start -5 -4) (end 5 4) (stroke (width 0.05)"
                                " (type solid)) (fill no) (layer \"F.CrtYd\") (uuid L1_y))\n";

/* The trace is 1 mm wide and goes from x = 51.5 (the edge of U1.2) to the edge of L1.1 at
 * x = 59: 7.5 mm2, and 4 mm2 for L1.1. */
static void test_area(void)
{
    mt_board();
    converter();
    inductor(yard);
    track("F.Cu", 52, 42, 60, 42, 1.0, "SW");
    CHECK(mt_open(), "the switch node on the top");
    const uint32_t item = mt_obligation(CP_OBL_SWITCHING_NODE_AREA, "S:=SW", -1, 12 * MM);
    mt_expect(item, CP_OBL_PASS, 11500 * UM, 0);
    CHECK(mt_judge(item)->measured.error < 20 * UM, "a small error");
    CHECK(mt_note_has(item, "SW has 11.5 mm2 on F.Cu."), "the note");
    mt_again();
    converter();
    inductor(yard);
    track("F.Cu", 52, 42, 60, 42, 1.0, "SW");
    mt_via("V1", (CpBoardPoint){55 * MM, 42 * MM}, "SW");
    mt_plane("SW", "B.Cu", (CpBoardBox){{53 * MM, 40 * MM}, {58 * MM, 45 * MM}}, NULL, 0U);
    CHECK(mt_open(), "more copper on the bottom");
    /* 25 mm2 on the bottom, and a ring with a diameter of 0.6 mm on each inner layer. */
    const double rings = 2.0 * 3.14159265358979 * 0.3 * 0.3;
    mt_expect(item, CP_OBL_FAIL, 36500 * UM + (int64_t)llround(rings * 1e6), 5 * UM);
    CHECK(mt_judge(item)->measured.examined == 4U, "four layers");
    CHECK(mt_judge(item)->measured.error > 1000, "round edges have an error");
    CHECK(mt_note_has(item, "SW has 25 mm2 on B.Cu."), "the note");
}

/* Overlapping copper counts one time. A pin names its net. A net that is not routed is not
 * complete, and a zone without a fill also. */
static void test_area_limits(void)
{
    mt_board();
    converter();
    inductor(yard);
    CHECK(mt_open(), "no trace");
    const uint32_t item = mt_obligation(CP_OBL_SWITCHING_NODE_AREA, "S:U1.2 S:=SW", -1,
                                        12 * MM);
    mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_INCOMPLETE);
    const uint32_t less = mt_obligation(CP_OBL_SWITCHING_NODE_AREA, "S:=SW", -1, 4 * MM);
    mt_expect(less, CP_OBL_FAIL, 5 * MM, 0);
    mt_again();
    converter();
    inductor(yard);
    track("F.Cu", 52, 42, 60, 42, 1.0, "SW");
    track("F.Cu", 52, 42, 60, 42, 1.0, "SW");
    mt_add("(zone (net \"SW\") (layer \"B.Cu\") (uuid Z1) (hatch edge 0.5)\n"
           " (connect_pads (clearance 0.2)) (min_thickness 0.2) (fill yes)\n"
           " (polygon (pts (xy 53 40) (xy 58 40) (xy 58 45) (xy 53 45))))\n");
    CHECK(mt_open(), "a zone without a fill");
    CHECK(mt_judge(item)->state == CP_OBL_NOT_CHECKED, "the fill is not known");
    const uint32_t lost = mt_obligation(CP_OBL_SWITCHING_NODE_AREA, "S:=LX", -1, 4 * MM);
    CHECK(mt_judge(lost)->state != CP_OBL_PASS, "a net that is not there");
    const uint32_t part = mt_obligation(CP_OBL_SWITCHING_NODE_AREA, "S:U1", -1, 4 * MM);
    CHECK(mt_judge(part)->state == CP_OBL_NOT_CHECKED, "a part has more than one net");
    /* Eight nets are the most. */
    mt_again();
    for (int i = 1; i < 10; ++i) {
        const char name[3] = {'N', (char)('0' + i), '\0'};
        track("F.Cu", 10, 10.0 * i, 20, 10.0 * i, 1.0, name);
    }
    CHECK(mt_open(), "nine nets");
    CHECK(mt_judge(mt_obligation(CP_OBL_SWITCHING_NODE_AREA, "S:=N1 S:=N2 S:=N3 S:=N4 S:=N5 "
                                 "S:=N6 S:=N7 S:=N8", -1, 900 * MM))->state == CP_OBL_PASS,
          "eight nets");
    mt_expect_reason(mt_obligation(CP_OBL_SWITCHING_NODE_AREA, "S:=N1 S:=N2 S:=N3 S:=N4 S:=N5 "
                                   "S:=N6 S:=N7 S:=N8 S:=N9", -1, 900 * MM), CP_OBL_NOT_CHECKED,
                     CP_OBL_REASON_NOTHING_EXAMINED);
}

/* ---- The feedback net ------------------------------------------------------------------- */

/* A converter with SW at (50, 42) and FB at (50, 50), and the resistor pad R1.1 with FB at
 * (50, 60). The trace of FB goes down from its pin, and the trace of SW goes to the right, so
 * both are fan-out. */
static void feedback(void)
{
    mt_add("(footprint \"T:U\" (layer \"F.Cu\") (uuid U1) (at 50 42)\n"
           "(property \"Reference\" \"U1\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"2\" smd rect (at 0 0) (size 1 1) (layers \"F.Cu\") (net \"SW\")\n"
           " (uuid U1_2))\n"
           "(pad \"4\" smd rect (at 0 8) (size 1 1) (layers \"F.Cu\") (net \"FB\")\n"
           " (uuid U1_4)))\n");
    mt_add("(footprint \"T:R\" (layer \"F.Cu\") (uuid R1) (at 50 60)\n"
           "(property \"Reference\" \"R1\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"1\" smd rect (at 0 0) (size 1 1) (layers \"F.Cu\") (net \"FB\")\n"
           " (uuid R1_1))\n"
           "(pad \"2\" smd rect (at 0 3) (size 1 1) (layers \"F.Cu\") (net \"GND\")\n"
           " (uuid R1_2)))\n");
    track("F.Cu", 50, 42, 60, 42, 1.0, "SW");
    track("F.Cu", 50, 50, 50, 60, 0.25, "FB");
}

static uint32_t distance_of(const char *objects, int64_t min)
{
    return mt_obligation(CP_OBL_SWITCHING_FEEDBACK_DISTANCE, objects, min, -1);
}

static const char *const feedback_text = "S:=FB A:=SW A:L1 R:=GND";

/* The fan-out of the converter does not count, so R1.1 has the smallest distance. */
static void test_fan_out(void)
{
    mt_board();
    feedback();
    inductor(yard);
    CHECK(mt_open(), "only the fan-out is near");
    /* From (50.5, 59.5) to the corner of the inductor at (58, 46), and to that of its pad at
     * (59, 43). */
    const uint32_t item = distance_of(feedback_text, 5 * MM);
    mt_expect(item, CP_OBL_PASS, (int64_t)llround(hypot(7.5, 13.5) * 1e6), 2);
    const uint32_t node = distance_of("S:=FB A:=SW R:=GND", 5 * MM);
    mt_expect(node, CP_OBL_PASS, (int64_t)llround(hypot(8.5, 16.5) * 1e6), 2);
    CHECK(mt_note_has(node, "R1.1 is "), "the note names the resistor");
    /* A trace of FB goes below the inductor, 2 mm from its area. */
    mt_again();
    feedback();
    inductor(yard);
    track("F.Cu", 50, 60, 64, 60, 0.25, "FB");
    track("F.Cu", 64, 60, 64, 48, 0.25, "FB");
    CHECK(mt_open(), "a trace beside the inductor");
    mt_expect(item, CP_OBL_FAIL, 1875 * UM, 2);
    CHECK(mt_note_has(item, "a track of FB is 1.875 mm from L1."), "the note");
    CHECK(mt_place_near(item, (CpBoardPoint){64 * MM, 47875 * UM}, 200 * UM), "the place");
    /* The pad of SW is 5 mm above: from (61, 43) to (64, 48), with half of the width. */
    mt_expect(node, CP_OBL_PASS, (int64_t)llround((hypot(3.0, 5.0) - 0.125) * 1e6), 2);
}

/* The feedback trace goes on the bottom through the area of the inductor. The planes are on
 * the two inner layers, each with one more hole or without one. */
static void below(const CpBoardBox *first, const CpBoardBox *second, bool two_planes)
{
    const CpBoardBox board = {{1 * MM, 1 * MM}, {99 * MM, 79 * MM}};
    CpBoardBox holes[2] = {{{63500 * UM, 59500 * UM}, {64500 * UM, 60500 * UM}},
                           {{0, 0}, {0, 0}}};
    feedback();
    inductor(yard);
    track("F.Cu", 50, 60, 64, 60, 0.25, "FB");
    mt_via("V1", (CpBoardPoint){64 * MM, 60 * MM}, "FB");
    track("B.Cu", 64, 60, 64, 40, 0.25, "FB");
    if (first != NULL) {
        holes[1] = *first;
    }
    mt_plane("GND", "In1.Cu", board, holes, first != NULL ? 2U : 1U);
    if (second != NULL) {
        holes[1] = *second;
    }
    if (two_planes) {
        mt_plane("GND", "In2.Cu", board, holes, second != NULL ? 2U : 1U);
    }
}

/* From the via on the top at y = 59.7 to the area of the inductor at y = 46. */
static const int64_t above_plane = 13700 * UM;

static void test_plane(void)
{
    const CpBoardBox beneath = {{63 * MM, 41 * MM}, {65 * MM, 43 * MM}};
    const CpBoardBox beside = {{60 * MM, 40 * MM}, {62 * MM, 44 * MM}};
    mt_board();
    below(NULL, NULL, false);
    CHECK(mt_open(), "a plane without an opening");
    const uint32_t item = distance_of(feedback_text, 5 * MM);
    mt_expect(item, CP_OBL_PASS, above_plane, 2);
    mt_again();
    below(&beneath, NULL, false);
    CHECK(mt_open(), "an opening above the trace");
    mt_expect(item, CP_OBL_FAIL, 0, 2);
    CHECK(mt_note_has(item, "a track of FB is 0 mm from L1."), "the note");
    /* The nearest line to the inductor through this opening ends at x = 62.1, because the plane
     * must go 0.1 mm past the line: 64 - 62.1 - 0.125 = 1.775 mm. */
    mt_again();
    below(&beside, NULL, false);
    CHECK(mt_open(), "an opening beside the trace");
    mt_expect(item, CP_OBL_FAIL, 1775 * UM, 40 * UM);
    CHECK(mt_judge(item)->measured.low - mt_judge(item)->measured.error <= 1775 * UM
              && mt_judge(item)->measured.low + mt_judge(item)->measured.error >= 1775 * UM,
          "the range has the exact value");
    CHECK(mt_place_near(item, (CpBoardPoint){63875 * UM, 42 * MM}, 2100 * UM), "the place on FB");
}

/* The second plane is complete, or has the same opening, or one at another place. */
static void test_two_planes(void)
{
    const CpBoardBox beneath = {{63 * MM, 41 * MM}, {65 * MM, 43 * MM}};
    const CpBoardBox beside = {{60 * MM, 40 * MM}, {62 * MM, 44 * MM}};
    const CpBoardBox other_side = {{66 * MM, 40 * MM}, {67500 * UM, 44 * MM}};
    mt_board();
    below(&beneath, NULL, true);
    CHECK(mt_open(), "the second plane is complete");
    const uint32_t item = distance_of(feedback_text, 5 * MM);
    mt_expect(item, CP_OBL_PASS, above_plane, 2);
    mt_again();
    below(&beneath, &beneath, true);
    CHECK(mt_open(), "both planes have the opening");
    mt_expect(item, CP_OBL_FAIL, 0, 2);
    mt_again();
    below(&beside, &other_side, true);
    CHECK(mt_open(), "openings at different places");
    CHECK(mt_judge(item)->state == CP_OBL_NOT_CHECKED, "the planes hide each other's opening");
    CHECK(mt_note_has(item, "openings at different places"), "the note");
}

/* The clearance hole of one via is no opening. Without the name of the ground net, a plane
 * between the layers makes the result unsure only if it matters. */
static void test_plane_details(void)
{
    const CpBoardBox clearance = {{64100 * UM, 42500 * UM}, {65100 * UM, 43500 * UM}};
    mt_board();
    below(&clearance, NULL, false);
    mt_via("V2", (CpBoardPoint){64600 * UM, 43 * MM}, "VIN");
    CHECK(mt_open(), "a hole with a via");
    const uint32_t item = distance_of(feedback_text, 5 * MM);
    mt_expect(item, CP_OBL_PASS, above_plane, 2);
    mt_again();
    below(&clearance, NULL, false);
    CHECK(mt_open(), "the same hole without the via");
    /* The opening is above the edge of the trace. */
    mt_expect(item, CP_OBL_FAIL, 0, 10 * UM);
    CHECK(mt_judge(item)->measured.low <= mt_judge(item)->measured.error, "0 is in the range");
    /* A slot with two vias of one net is an opening, also for a net that comes first in the
     * file. */
    const CpBoardBox slot = {{63200 * UM, 42500 * UM}, {65 * MM, 43500 * UM}};
    mt_again();
    below(&slot, NULL, false);
    mt_via("V2", (CpBoardPoint){63700 * UM, 43 * MM}, "VIN");
    mt_via("V3", (CpBoardPoint){64500 * UM, 43 * MM}, "VIN");
    CHECK(mt_open(), "a slot with two vias");
    mt_expect(item, CP_OBL_FAIL, 0, 40 * UM);
    const uint32_t unnamed = distance_of("S:=FB A:=SW A:L1", 5 * MM);
    CHECK(mt_judge(unnamed)->state == CP_OBL_NOT_CHECKED, "the plane is not named");
    CHECK(mt_note_has(unnamed, "Name the ground net"), "the note asks for it");
    mt_again();
    feedback();
    inductor(yard);
    track("F.Cu", 50, 60, 64, 60, 0.25, "FB");
    track("F.Cu", 64, 60, 64, 48, 0.25, "FB");
    mt_plane("GND", "In1.Cu", (CpBoardBox){{1 * MM, 1 * MM}, {99 * MM, 79 * MM}}, NULL, 0U);
    CHECK(mt_open(), "all on the top");
    mt_expect(unnamed, CP_OBL_FAIL, 1875 * UM, 2);
}

/* The inductor and the feedback trace are both below the plane. */
static void test_bottom(void)
{
    const CpBoardBox hole = {{63500 * UM, 59500 * UM}, {64500 * UM, 60500 * UM}};
    mt_board();
    feedback();
    mt_add("(footprint \"T:L\" (layer \"B.Cu\") (uuid L1) (at 63 42)\n"
           "(property \"Reference\" \"L1\" (at 0 0) (layer \"B.SilkS\"))\n"
           "(fp_rect (start -5 -4) (end 5 4) (stroke (width 0.05) (type solid)) (fill no)"
           " (layer \"B.CrtYd\") (uuid L1_y))\n"
           "(pad \"1\" smd rect (at -3 0) (size 2 2) (layers \"B.Cu\") (net \"SW\") (uuid L1_1))\n"
           "(pad \"2\" smd rect (at 3 0) (size 2 2) (layers \"B.Cu\") (net \"OUT\")"
           " (uuid L1_2)))\n");
    track("F.Cu", 50, 60, 64, 60, 0.25, "FB");
    mt_via("V1", (CpBoardPoint){64 * MM, 60 * MM}, "FB");
    track("B.Cu", 64, 60, 64, 48, 0.25, "FB");
    mt_plane("GND", "In1.Cu", (CpBoardBox){{1 * MM, 1 * MM}, {99 * MM, 79 * MM}}, &hole, 1U);
    CHECK(mt_open(), "both on the bottom");
    mt_expect(distance_of("S:=FB A:L1 R:=GND", 5 * MM), CP_OBL_FAIL, 1875 * UM, 2);
}

/* The feedback pin is a hole, and all other copper of the net is on the bottom below the
 * plane. */
static void test_nothing_counts(void)
{
    const CpBoardBox hole = {{49 * MM, 49 * MM}, {51 * MM, 51 * MM}};
    mt_board();
    mt_add("(footprint \"T:U\" (layer \"F.Cu\") (uuid U1) (at 50 42)\n"
           "(property \"Reference\" \"U1\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"2\" smd rect (at 0 0) (size 1 1) (layers \"F.Cu\") (net \"SW\")\n"
           " (uuid U1_2))\n"
           "(pad \"4\" thru_hole circle (at 0 8) (size 1 1) (drill 0.5) (layers \"*.Cu\")\n"
           " (net \"FB\") (uuid U1_4)))\n"
           "(footprint \"T:R\" (layer \"B.Cu\") (uuid R1) (at 50 60)\n"
           "(property \"Reference\" \"R1\" (at 0 0) (layer \"B.SilkS\"))\n"
           "(pad \"1\" smd rect (at 0 0) (size 1 1) (layers \"B.Cu\") (net \"FB\")\n"
           " (uuid R1_1)))\n");
    inductor(yard);
    track("F.Cu", 50, 42, 60, 42, 1.0, "SW");
    track("B.Cu", 50, 50, 64, 42, 0.25, "FB");
    track("B.Cu", 50, 50, 50, 60, 0.25, "FB");
    mt_plane("GND", "In1.Cu", (CpBoardBox){{1 * MM, 1 * MM}, {99 * MM, 79 * MM}}, &hole, 1U);
    CHECK(mt_open(), "all copper is below the plane");
    const uint32_t item = distance_of(feedback_text, 5 * MM);
    CHECK(mt_judge(item)->state == CP_OBL_PASS && mt_judge(item)->measured.none_found,
          "no copper counts");
    const uint32_t output = distance_of("S:=OUT A:=SW A:L1 R:=GND", 5 * MM);
    CHECK(mt_judge(output)->measured.not_applicable, "the converter senses at its output");
    CHECK(mt_note_has(output, "OUT is a net of the inductor"), "the note");
}

/* An inductor without an area, a net that is not routed, and objects that do not fit. */
static void test_feedback_limits(void)
{
    mt_board();
    feedback();
    mt_add("(footprint \"T:R\" (layer \"F.Cu\") (uuid R2) (at 20 20)\n"
           "(property \"Reference\" \"R2\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"1\" smd rect (at 0 0) (size 1 1) (layers \"F.Cu\") (net \"FB\")\n"
           " (uuid R2_1))\n"
           "(pad \"2\" smd rect (at 3 0) (size 1 1) (layers \"F.Cu\") (uuid R2_2)))\n");
    inductor("");
    CHECK(mt_open(), "R2.1 has no trace");
    CHECK(mt_judge(distance_of("S:=FB A:=SW", 5 * MM))->state == CP_OBL_NOT_CHECKED,
          "the feedback net is not routed");
    mt_again();
    feedback();
    inductor("");
    CHECK(mt_open(), "an inductor without an area");
    const uint32_t item = distance_of(feedback_text, 5 * MM);
    CHECK(mt_judge(item)->state == CP_OBL_NOT_CHECKED, "the area is not known");
    CHECK(mt_judge(item)->measured.skipped == 1U, "the inductor is skipped");
    CHECK(mt_judge(distance_of("S:=FB S:=GND A:=SW", 5 * MM))->state == CP_OBL_NOT_CHECKED,
          "two feedback nets");
    CHECK(mt_judge(distance_of("S:=FB A:=FB", 5 * MM))->state == CP_OBL_NOT_CHECKED,
          "the same net");
    CHECK(mt_judge(distance_of("S:=FB A:L9", 5 * MM))->state == CP_OBL_NOT_CHECKED,
          "a part that is not there");
}

void test_measure_switching(void)
{
    test_loop();
    test_arc();
    test_parallel();
    test_two_capacitors();
    test_two_pads();
    test_turned();
    test_gate();
    test_no_loop();
    test_area();
    test_area_limits();
}

/* The search for an opening of a plane needs the most time of this family. */
void test_measure_feedback(void)
{
    test_fan_out();
    test_plane();
}

void test_measure_feedback_more(void)
{
    test_two_planes();
    test_plane_details();
    test_bottom();
    test_nothing_counts();
    test_feedback_limits();
}
