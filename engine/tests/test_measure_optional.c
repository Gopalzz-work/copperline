#include <math.h>
#include <stdio.h>
#include <string.h>
#include "../src/measure_return.h"
#include "../src/measure_work.h"
#include "measure_all.h"
#include "measure_changes.h"

/* An optional part has another meaning in each family: it can be a load, an end of a trace, a connector or a way to
 * the next net. Each board has such a part, and the part is there, or it is not fitted, or it is gone and its traces
 * are still there. The answers come from the definitions. */

enum { THERE = 0, UNFITTED = 1, GONE = 2, KINDS = 3 };

static CpBoardPoint at(double x, double y)
{
    const CpBoardPoint point = {(int32_t)lround(x * MM), (int32_t)lround(y * MM)};
    return point;
}

typedef struct {
    CpOblRuleId rule;
    const char *part;    /* The optional part. */
    const char *objects; /* Of the obligation. */
    int64_t min;
    int64_t max;
    CpOblState states[KINDS];
    const char *label;
} Case;

static const Case cases[] = {
    /* The trace to an optional part is a part of the oscillator, so its net needs a name. */
    {CP_OBL_OSCILLATOR_BOARD_EDGE_DISTANCE, "R7", "S:Y1 S:=XO", MM, -1,
     {CP_OBL_NOT_CHECKED, CP_OBL_NOT_CHECKED, CP_OBL_PASS}, "a trace to one optional part"},
    /* The way to the chip goes through R5. */
    {CP_OBL_OSCILLATOR_CHIP_DISTANCE, "R5", "S:Y1 V:U1 S:=XO S:=XIN R:=GND", -1, 30 * MM,
     {CP_OBL_PASS, CP_OBL_NOT_CHECKED, CP_OBL_NOT_CHECKED}, "a resistor to the chip"},
    /* A resistor beside another part is not in series. */
    {CP_OBL_OSCILLATOR_CHIP_DISTANCE, "C5", "S:Y1 V:U1 S:=XO S:=XIN R:=GND", -1, 30 * MM,
     {CP_OBL_NOT_CHECKED, CP_OBL_PASS, CP_OBL_PASS}, "a part beside the resistor to the chip"},
    /* The trace from J1 to D1 is 0.2 mm wide, and that from J9 is 0.1 mm wide. */
    {CP_OBL_PROTECTION_TRACE_WIDTH, "J9", "S:D1.1", 150 * UM, -1,
     {CP_OBL_FAIL, CP_OBL_PASS, CP_OBL_PASS}, "a second connector"},
    /* No trace goes to R9. */
    {CP_OBL_GENERAL_TRACE_LENGTH, "R9", "S:=SIG", 0, 40 * MM,
     {CP_OBL_NOT_CHECKED, CP_OBL_PASS, CP_OBL_PASS}, "a pad without a trace"},
    /* 30 mm on the board, and 5 mm in E1. KiCad also counts them for a part that is not fitted. */
    {CP_OBL_GENERAL_TRACE_LENGTH, "E1", "S:=SIG", 0, 32 * MM,
     {CP_OBL_FAIL, CP_OBL_FAIL, CP_OBL_PASS}, "the length to a die"},
    /* The loop through C2 is 20 mm long, and through C1 30 mm. */
    {CP_OBL_SWITCHING_LOOP_LENGTH, "C2", "S:C1.1 S:U1.1 S:U1.2 S:U1.3 S:C1.2 V:=SW R:=GND", -1, 25 * MM,
     {CP_OBL_PASS, CP_OBL_FAIL, CP_OBL_FAIL}, "a capacitor in parallel"},
    /* The second pad of K1 has no net. It has the side of K1, and it is 0.5 mm from the other side. */
    {CP_OBL_ISOLATION_CLEARANCE, "K1", "S:U1 R:=GND R:=GND_ISO", 700 * UM, -1,
     {CP_OBL_FAIL, CP_OBL_PASS, CP_OBL_PASS}, "a pin without a net"}};

static void three_pads(const char *name, CpBoardPoint place)
{
    mt_add("(footprint \"T:U\" (layer \"F.Cu\") (uuid %s) (at %.3f %.3f)\n"
           "(property \"Reference\" \"%s\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"1\" smd rect (at 0 -2) (size 1 1) (layers \"F.Cu\") (net \"VIN\") (uuid %s_1))\n"
           "(pad \"2\" smd rect (at 2 0) (size 1 1) (layers \"F.Cu\") (net \"SW\") (uuid %s_2))\n"
           "(pad \"3\" smd rect (at 0 2) (size 1 1) (layers \"F.Cu\") (net \"GND\") (uuid %s_3)))\n",
           name, place.x / 1e6, place.y / 1e6, name, name, name, name);
}

static void add_oscillator(const char *part, bool there)
{
    mt_two_pads("Y1", "16MHz", at(30, 40), 0, "XI", "XO");
    mt_track("F.Cu", at(30.8, 40), at(39.2, 40), 200 * UM, "XO");
    if (strcmp(part, "R5") != 0 || there) {
        mt_two_pads("R5", "100", at(40, 40), 0, "XO", "XIN");
    }
    mt_two_pads("C8", "18p", at(35, 39.2), 90, "XO", "GND");
    mt_track("F.Cu", at(40.8, 40), at(49.2, 40), 200 * UM, "XIN");
    mt_two_pads("U1", "MCU", at(50, 40), 0, "XIN", "GND");
    if (there && strcmp(part, "C5") == 0) {
        mt_two_pads("C5", "1n", at(40, 43), 0, "XO", "XIN");
    } else if (there && strcmp(part, "R7") == 0) {
        mt_two_pads("R7", "1M", at(20, 40), 0, "GND", "XI");
        mt_track("F.Cu", at(20.8, 40), at(29.2, 40), 200 * UM, "XI");
    }
}

static void add_line(const char *part, bool there)
{
    const bool line = (bool)(strcmp(part, "J9") == 0);
    const char *net = line ? "LINE" : "SIG";
    mt_two_pads(line ? "J1" : "R1", "In", at(9.2, 20), 0, "GND", net);
    mt_track("F.Cu", at(10, 20), at(20, 20), 200 * UM, net);
    mt_track("F.Cu", at(20, 20), at(40, 20), line ? 100 * UM : 200 * UM, net);
    if (line) {
        mt_two_pads("D1", "TVS", at(20, 19.2), 90, net, "GND");
        mt_track("F.Cu", at(20, 18.4), at(20, 17), 500 * UM, "GND");
        mt_via("V1", at(20, 17), "GND");
        mt_plane("GND", "In1.Cu", (CpBoardBox){at(1, 1), at(99, 79)}, NULL, 0U);
    }
    if (!there) {
        return;
    }
    if (strcmp(part, "E1") == 0) {
        mt_add("(footprint \"T:E\" (layer \"F.Cu\") (uuid E1) (at 40 20)\n"
               "(property \"Reference\" \"E1\" (at 0 0) (layer \"F.SilkS\"))\n"
               "(pad \"1\" smd rect (at 0 0) (size 0.4 0.4) (layers \"F.Cu\") (net \"SIG\") (die_length 5)"
               " (uuid E1_1)))\n");
    } else {
        mt_two_pads(part, "Out", strcmp(part, "R9") == 0 ? at(60, 60) : at(40.8, 20), 0, net, "GND");
    }
}

static void add_loop(bool there)
{
    three_pads("U1", at(50, 42));
    for (int i = 0; i < 2; ++i) {
        const double y = 40 + 4 * i;
        mt_track("F.Cu", at(40, y), at(50, y), 500 * UM, i == 0 ? "VIN" : "GND");
    }
    for (int i = 0; i < 2 && (i == 0 || there); ++i) {
        mt_add("(footprint \"T:C\" (layer \"F.Cu\") (uuid C%d) (at %d 42)\n"
               "(property \"Reference\" \"C%d\" (at 0 0) (layer \"F.SilkS\"))\n"
               "(pad \"1\" smd rect (at 0 -2) (size 1 1) (layers \"F.Cu\") (net \"VIN\") (uuid C%d_1))\n"
               "(pad \"2\" smd rect (at 0 2) (size 1 1) (layers \"F.Cu\") (net \"GND\") (uuid C%d_2)))\n",
               i + 1, i == 0 ? 40 : 45, i + 1, i + 1, i + 1);
    }
}

static void add_barrier(bool there)
{
    mt_two_pads("U1", "Opto", at(50, 20), 0, "GND", "GND_ISO");
    mt_track("F.Cu", at(50.8, 20), at(60, 20), 200 * UM, "GND_ISO");
    mt_track("F.Cu", at(60, 20), at(60, 40), 200 * UM, "GND_ISO");
    if (there) {
        mt_add("(footprint \"T:K\" (layer \"F.Cu\") (uuid K1) (at 58 40)\n"
               "(property \"Reference\" \"K1\" (at 0 0) (layer \"F.SilkS\"))\n"
               "(pad \"1\" smd rect (at -4 0) (size 1 1) (layers \"F.Cu\") (net \"GND\") (uuid K1_1))\n"
               "(pad \"2\" smd rect (at 0.9 0) (size 1 1) (layers \"F.Cu\") (uuid K1_2)))\n");
    }
}

static void add_board(const Case *test, bool there)
{
    switch (cp_obl_rule(test->rule)->family) {
    case CP_OBL_FAMILY_OSCILLATOR:
        add_oscillator(test->part, there);
        break;
    case CP_OBL_FAMILY_SWITCHING:
        add_loop(there);
        break;
    case CP_OBL_FAMILY_ISOLATION:
        add_barrier(there);
        break;
    default:
        add_line(test->part, there);
        break;
    }
}

static void test_states(void)
{
    static const char *const kinds[KINDS] = {"fitted", "not fitted", "gone"};
    mt_board();
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        for (int kind = 0; kind < (int)KINDS; ++kind) {
            char text[96];
            mt_again();
            add_board(&cases[i], (bool)(kind != (int)GONE));
            CHECK((kind != (int)UNFITTED || mc_not_fitted(cases[i].part)) && mt_open(), cases[i].label);
            const uint32_t item = mt_obligation(cases[i].rule, cases[i].objects, cases[i].min, cases[i].max);
            (void)snprintf(text, sizeof text, "%s, %s", cases[i].label, kinds[kind]);
            if (mt_judge(item)->state != cases[i].states[kind]) {
                CHECK(false, text);
                ma_print(item, text);
            }
        }
    }
}

/* A part such as X1 is possibly a connector, so the note names it. */
static void test_possible_connector(void)
{
    mt_board();
    for (int kind = 0; kind < 2; ++kind) {
        mt_again();
        add_oscillator("", true);
        mt_two_pads("J1", "In", at(80, 40), 0, "A", "B");
        mt_two_pads("X1", "Plug", at(80, 60), 0, "A", "B");
        CHECK((kind == (int)THERE || mc_not_fitted("X1")) && mt_open(), "a part X1");
        const uint32_t item = mt_obligation(CP_OBL_OSCILLATOR_CONNECTOR_DISTANCE, "S:Y1 S:=XO", MM, -1);
        CHECK(mt_judge(item)->has_value && mt_note_has(item, "possibly a connector: X1") == (kind == (int)THERE),
              "the note names a part X1");
    }
}

/* Two pairs of nets with resistors in series. T1 and T2 connect the first net of one line to the second net of the
 * other line, and they are more parts than those of the pair. */
static void test_partner(void)
{
    mt_board();
    for (int kind = 0; kind < 2; ++kind) {
        CpMeasureTraces traces;
        mt_again();
        mt_two_pads("U1", "PHY", at(5, 20), 270, "A1", "B1");
        mt_two_pads("R1", "22", at(15, 19), 0, "A1", "A2");
        mt_two_pads("R2", "22", at(15, 21), 0, "B1", "B2");
        mt_two_pads("U2", "PHY", at(25, 20), 90, "A2", "B2");
        mt_two_pads("T1", "1p", at(15, 30), 0, "A1", "B2");
        mt_two_pads("T2", "1p", at(15, 40), 0, "A1", "B2");
        CHECK((kind == (int)THERE || (mc_not_fitted("T1") && mc_not_fitted("T2"))) && mt_open(), "two pairs");
        const uint32_t item = mt_obligation(CP_OBL_PAIR_GAP, "S1:=A1 S2:=B1 S1:=A2 S2:=B2", -1, MM);
        CHECK(cp_measure_traces(mt_work(item), &traces) && traces.count == 4U, "the traces");
        const uint32_t wanted = mt_net(kind == (int)THERE ? "B2" : "B1");
        CHECK(traces.list[0].pair[0] == wanted || traces.list[0].pair[1] == wanted, "the partner of the first net");
    }
}

/* The correction for a capacitor puts a via beside its pad. A pad of another capacitor can take this via, but not
 * the pad of an optional one. */
static void test_new_via(void)
{
    char fixes[KINDS][CP_MEASURE_FIX_CAP];
    const CpBoardBox full = {{MM, MM}, {99 * MM, 79 * MM}};
    mt_board();
    for (int kind = 0; kind < (int)KINDS; ++kind) {
        mt_again();
        mt_two_pads("C1", "100n", at(20, 20), 0, "VDD", "GND");
        if (kind != (int)GONE) {
            mt_two_pads("C2", "100n", at(23.2, 20), 180, "VDD", "GND");
        }
        mt_plane("GND", "In1.Cu", full, NULL, 0U);
        CHECK((kind != (int)UNFITTED || mc_not_fitted("C2")) && mt_open(), "a capacitor without a via");
        const uint32_t item = mt_obligation(CP_OBL_DECOUPLING_OWN_GROUND_VIA, "S:C1 R:=GND", -1, 2 * MM);
        CHECK(mt_judge(item)->state == CP_OBL_FAIL, "no via");
        (void)snprintf(fixes[kind], sizeof fixes[kind], "%s", mt_fix(item));
    }
    CHECK(fixes[GONE][0] != '\0' && strcmp(fixes[UNFITTED], fixes[GONE]) == 0
          && strcmp(fixes[UNFITTED], fixes[THERE]) != 0, "the place of the new via");
}

void test_measure_optional(void)
{
    test_states();
    test_possible_connector();
    test_partner();
    test_new_via();
}
