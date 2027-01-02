#include <stdio.h>
#include "measure_testing.h"

/* Boards that KiCad filled: fixtures/measure/README.md describes them. The expected values come from the design of the boards and
 * from a second program that uses the definitions of the documents and no code of the engine. */

enum {
    NAME = 96
};

static bool open_fixture(const char *fixtures, const char *name)
{
    static char path[1024];
    const int used = snprintf(path, sizeof path, "%s/%s", fixtures, name);
    mt_board();
    mt_measure_once();
    mt_filled(MT_FILLED_EMPTY);
    return (bool)(used > 0 && (size_t)used < sizeof path && mt_open_file(path));
}

/* Compare all results of this board with those of a new measurement. */
static void compare_once(uint32_t item)
{
    mt_compare_with_new();
    CHECK(mt_judge(item)->measured.ran, "the last result");
}

/* ---- Thermal pads of the library ------------------------------------------------------------- */

typedef struct {
    const char *pin;
    double area;    /* Of the copper at the pad, in square millimetres. */
    int vias;       /* That connect to the plane. */
    double contact; /* The area of the plane. */
} HeatRow;

/* U1 to U4: the reliefs of the vias of the footprint go past the thermal pad. U5 and U11: the pad on the back is larger than the
 * pad beneath the part, and the only plane is on the back. U6: the thermal vias have another number than the pad. U7, U8 and U12: the pour around the tab ends less than one relief gap
 * before the lead with the same number. U9: ground vias in a power area, with discs of the ground zone beneath their rings. U10: the
 * holes of the pins overlap in two rows, and the copper between the rows is narrower than the pad. */
static void test_library_pads(const char *fixtures)
{
    static const HeatRow rows[] = {
        {"U1.9", 1130.3, 4, 1130.3},   {"U2.9", 1128.5, 6, 1128.5},    {"U3.11", 1130.2, 6, 1130.2},
        {"U4.25", 1130.0, 9, 1130.0},  {"U5.45", 1120.9, 5, 1120.9},   {"U6.9", 1130.3, 4, 1130.3},
        {"U7.2", 507.0, 0, 0.0},       {"U8.2", 470.6, 0, 0.0},        {"U9.2", 101.47, 3, 663.9},
        {"U10.9", 8.1, 6, 1131.0},     {"U11.21", 1112.6, 21, 1112.6}, {"U12.2", 532.9, 0, 0.0}};
    CHECK(open_fixture(fixtures, "heat-pads.kicad_pcb"), "open the thermal pads of the library");
    for (size_t i = 0U; i < sizeof rows / sizeof rows[0]; ++i) {
        char pin[NAME];
        (void)snprintf(pin, sizeof pin, "S:%s", rows[i].pin);
        const uint32_t area = mt_obligation(CP_OBL_HEAT_COPPER_AREA, pin, 90 * MM, -1);
        const uint32_t vias = mt_obligation(CP_OBL_HEAT_PAD_VIAS, pin, 2 * MM, -1);
        const uint32_t contact = mt_obligation(CP_OBL_HEAT_PLANE_CONTACT, pin, 650 * MM, -1);
        mt_expect(area, rows[i].area > 90.0 ? CP_OBL_PASS : CP_OBL_FAIL, (int64_t)(rows[i].area * 1e6), MM / 2);
        mt_expect(vias, rows[i].vias > 0 ? CP_OBL_PASS : CP_OBL_FAIL, rows[i].vias * (int64_t)MM, 0);
        mt_expect(contact, rows[i].vias > 0 ? CP_OBL_PASS : CP_OBL_FAIL, (int64_t)(rows[i].contact * 1e6), MM / 2);
    }
    /* The copper gets narrower along a way, so the place of a neck has an error of about W * W / 5. */
    const uint32_t near = mt_obligation(CP_OBL_HEAT_COPPER_AREA, "S:U10.9", 9 * MM, -1);
    CHECK(mt_judge(near)->state == CP_OBL_NOT_CHECKED, "a limit near the value");
    compare_once(near);
}

/* ---- Clearance holes, for each rule that uses them ------------------------------------------- */

typedef struct {
    const char *name; /* Of the trace. */
    int gaps;         /* Where the trace leaves the plane. */
    CpOblState impedance;
} TraceRow;

/* The trace is .48 mm beside the vias, so it goes across the edge of their holes. */
static void test_trace_beside_holes(void)
{
    static const TraceRow rows[] = {
        {"TA", 0, CP_OBL_PASS},         /* One via. */
        {"TB0", 0, CP_OBL_PASS},        /* A ground via in its hole, at 0.75 mm from the middle. */
        {"TB1", 0, CP_OBL_PASS},        /* 0.85 mm */
        {"TB2", 0, CP_OBL_PASS},        /* 1 mm */
        {"TB3", 0, CP_OBL_PASS},        /* 1 mm, along the trace. */
        {"TB4", 0, CP_OBL_PASS},        /* 1.15 mm */
        {"TB5", 0, CP_OBL_PASS},        /* 1.4 mm */
        {"TC", 3, CP_OBL_NOT_CHECKED},  /* Three vias in a row, and their holes overlap. */
        {"TD", 0, CP_OBL_NOT_CHECKED},  /* Three vias in a row, and there is copper between their holes. The sum counts for the impedance. */
        {"TE", 1, CP_OBL_NOT_CHECKED},  /* A trace of another net in the hole. */
        {"TF", 0, CP_OBL_PASS},         /* A trace of the ground net in the hole. */
        {"TG", 0, CP_OBL_PASS},         /* An unplated hole. */
        {"TH", 0, CP_OBL_PASS},         /* A power area with a ground via, and a disc of the ground zone beneath its ring. */
        {"TI", 2, CP_OBL_NOT_CHECKED},  /* The same with two ground vias, and their holes overlap. */
        {"TJ", 0, CP_OBL_PASS},         /* Two ground vias in the hole of one signal via. */
        {"TK", 1, CP_OBL_PASS}};        /* Two signal vias and a ground via. The gap is short for the impedance. */
    for (size_t i = 0U; i < sizeof rows / sizeof rows[0]; ++i) {
        char crossing[NAME];
        char impedance[NAME];
        (void)snprintf(crossing, sizeof crossing, "S:=%s", rows[i].name);
        (void)snprintf(impedance, sizeof impedance, "S:=%s R:=GND", rows[i].name);
        mt_expect(mt_obligation(CP_OBL_RETURN_PLANE_CROSSINGS, crossing, -1, 0), rows[i].gaps == 0 ? CP_OBL_PASS : CP_OBL_FAIL,
                  rows[i].gaps * (int64_t)MM, 0);
        CHECK(mt_judge(mt_obligation(CP_OBL_IMPEDANCE_SINGLE, impedance, 60 * MM, 90 * MM))->state == rows[i].impedance, impedance);
    }
}

/* A trace that changes its layer, with a ground via at some distances from its via. */
static void test_layer_changes(void)
{
    static const double places[5] = {0.75, 0.85, 1.0, 1.15, 1.4};
    for (int i = 0; i < 5; ++i) {
        char net[NAME];
        char both[NAME];
        const int64_t apart = (int64_t)(places[i] * 1e6 + 0.5) - (int64_t)500 * UM;
        (void)snprintf(net, sizeof net, "S:=R%d", i);
        (void)snprintf(both, sizeof both, "S:=R%d R:=GND", i);
        mt_expect(mt_obligation(CP_OBL_RETURN_PLANE_CROSSINGS, net, -1, 0), CP_OBL_PASS, 0, 0);
        mt_expect(mt_obligation(CP_OBL_RETURN_MISSING_GROUND_VIA, both, -1, 0), CP_OBL_PASS, 0, 0);
        mt_expect(mt_obligation(CP_OBL_RETURN_GROUND_VIA_DISTANCE, both, -1, MM), CP_OBL_PASS, apart, UM);
    }
}

/* A crystal above a signal via with two ground vias beside it, and one above a row of four signal vias. Then a feedback trace above
 * and a switching trace beneath such places. */
static void test_other_planes(void)
{
    const uint32_t edge = mt_obligation(CP_OBL_OSCILLATOR_PLANE_EDGE_DISTANCE, "S:Y1 S:C1 S:C2 S:=XI0 S:=XO0 V:U1 R:=GND", MM, -1);
    const uint32_t gaps = mt_obligation(CP_OBL_OSCILLATOR_GROUND_GAPS, "S:Y1 S:C1 S:C2 S:=XI0 S:=XO0 V:U1 R:=GND", -1, 0);
    const uint32_t near = mt_obligation(CP_OBL_OSCILLATOR_PLANE_EDGE_DISTANCE, "S:Y2 S:C3 S:C4 S:=XI1 S:=XO1 V:U2 R:=GND", MM, -1);
    const uint32_t row = mt_obligation(CP_OBL_OSCILLATOR_GROUND_GAPS, "S:Y2 S:C3 S:C4 S:=XI1 S:=XO1 V:U2 R:=GND", -1, 0);
    mt_expect(edge, CP_OBL_PASS, 13361605, 5 * UM);
    mt_expect(gaps, CP_OBL_PASS, 0, 0);
    mt_expect(near, CP_OBL_FAIL, 249500, 5 * UM);
    mt_expect(row, CP_OBL_FAIL, MM, 0);
    const uint32_t closed = mt_obligation(CP_OBL_SWITCHING_FEEDBACK_DISTANCE, "S:=FB0 A:=SW0 A:L1 R:=GND", 5 * MM, -1);
    const uint32_t open = mt_obligation(CP_OBL_SWITCHING_FEEDBACK_DISTANCE, "S:=FB1 A:=SW1 A:L2 R:=GND", 5 * MM, -1);
    CHECK(mt_judge(closed)->state == CP_OBL_PASS, "the planes are between the two traces");
    CHECK(mt_judge(open)->state != CP_OBL_PASS, "a row of holes between the two traces");
    compare_once(open);
}

void test_measure_fixtures(const char *fixtures)
{
    test_library_pads(fixtures);
    CHECK(open_fixture(fixtures, "openings.kicad_pcb"), "open the openings of planes");
    test_trace_beside_holes();
    test_layer_changes();
    test_other_planes();
}
