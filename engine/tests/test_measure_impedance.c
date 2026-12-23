#include <math.h>
#include <stdio.h>
#include <string.h>
#include "measure_testing.h"

/* Traces with a controlled impedance. The board of the harness has a mask of 10 um, copper of
 * 35 um on the outer layers and 17.5 um on the inner layers. Between the layers there are 0.2 mm
 * with a permittivity of 4.4, 1.065 mm with 4.6 and 0.2 mm with 4.4. Each test writes the
 * expected cross-section by hand and gives it to the calculator with the frequencies. The file
 * has no permittivity for the mask, so the test uses 3.5. */

enum {
    OHM = MM,
    SIGNAL_Y = 20 * MM
};

static const CpBoardBox most = {{MM, MM}, {99 * MM, 79 * MM}};

static CpBoardPoint at_um(int32_t x, int32_t y)
{
    const CpBoardPoint point = {x * UM, y * UM};
    return point;
}

/* ---- The expected numbers ------------------------------------------------------------ */

/* An outer trace 0.2 mm above its plane. */
static CpFieldTrace outer(int32_t width, int32_t gap, int32_t ground)
{
    const CpFieldTrace trace = {
        .width_lower_nm = width, .width_upper_nm = width, .thickness_nm = 35 * UM,
        .pair_gap_nm = gap, .ground_gap_nm = ground, .lower = {{200 * UM, 4.4}},
        .lower_count = 1U, .coat = {10 * UM, 10 * UM, 3.5}, .frequency_low_hz = 200e6,
        .frequency_high_hz = 5e9};
    return trace;
}

/* A trace on In1.Cu between F.Cu and In2.Cu. */
static CpFieldTrace inner(int32_t width, int32_t gap)
{
    const CpFieldTrace trace = {
        .width_lower_nm = width, .width_upper_nm = width, .thickness_nm = 17500,
        .pair_gap_nm = gap, .lower = {{200 * UM, 4.4}}, .lower_count = 1U,
        .upper = {{1065 * UM, 4.6}}, .upper_count = 1U, .upper_plane = true,
        .side_permittivity = 4.5, .frequency_low_hz = 200e6, .frequency_high_hz = 5e9};
    return trace;
}

static double ohm_of(CpFieldTrace trace)
{
    static CpFieldWork work;
    CpFieldLine line;
    CHECK(cp_field_line(&trace, &work, &line), "the calculator has a result");
    /* The skin effect only increases the impedance, so the middle is not the static value. */
    return (line.impedance.low + line.impedance.high) / 2.0;
}

/* Half of the range of the calculator, in the unit of the answer. */
static int64_t calculator_error(CpFieldTrace trace)
{
    static CpFieldWork work;
    CpFieldLine line;
    CHECK(cp_field_line(&trace, &work, &line), "the calculator has a range");
    return (int64_t)((line.impedance.high - line.impedance.low) / 2.0 * (double)OHM);
}

/* The two ends of the range have these impedances within the error of the answer, and this error
 * is not more than a part of the impedance. */
typedef struct {
    double low;
    double high;
    double error;
} Expected;

static void expect_ohm(uint32_t item, Expected expected, int line)
{
    const CpOblMeasurement *value = &mt_answer(item)->value;
    const double error = (double)value->error / (double)OHM;
    const double low = (double)value->low / (double)OHM;
    const double high = (double)value->high / (double)OHM;
    const bool good = (bool)(value->has_value && fabs(low - expected.low) <= error
                             && fabs(high - expected.high) <= error
                             && error <= expected.error * expected.high);
    if (!good) {
        printf("line %d: %.2f to %.2f +/- %.2f ohm, expected %.2f to %.2f\n%s\n", line, low,
               high, error, expected.low, expected.high, mt_answer(item)->note);
    }
    CHECK(good, "the impedance");
}

/* The same without a permission for more than the error of the calculator: the two numbers are
 * almost equal. */
static void expect_near(uint32_t item, double low, double high, int line)
{
    const CpOblMeasurement *value = &mt_answer(item)->value;
    const bool good = (bool)(fabs((double)value->low / (double)OHM - low) <= 0.005 * low
                             && fabs((double)value->high / (double)OHM - high) <= 0.005 * high);
    const Expected expected = {low, high, 0.04};
    expect_ohm(item, expected, line);
    if (!good) {
        printf("line %d: %.2f to %.2f ohm, expected %.2f to %.2f\n", line,
               (double)value->low / (double)OHM, (double)value->high / (double)OHM, low, high);
    }
    CHECK(good, "the impedance is near");
}

/* ---- One trace ------------------------------------------------------------------------- */

static uint32_t single_rule(int64_t low, int64_t high)
{
    return mt_obligation(CP_OBL_IMPEDANCE_SINGLE, "S:=SIG R:=GND", low * OHM, high * OHM);
}

/* SIG goes from R1.2 to R2.1 at y = 20 mm on the top. */
static void ends(void)
{
    mt_two_pads("R1", "10k", (CpBoardPoint){10 * MM, SIGNAL_Y}, 0, "A", "SIG");
    mt_two_pads("R2", "10k", (CpBoardPoint){50 * MM, SIGNAL_Y}, 0, "SIG", "B");
}

static void straight(int32_t width)
{
    ends();
    mt_track("F.Cu", at_um(10800, 20000), at_um(49200, 20000), width, "SIG");
}

/* The width decides. */
static void test_outer(void)
{
    mt_board();
    straight(200 * UM);
    mt_plane("GND", "In1.Cu", most, NULL, 0U);
    CHECK(mt_open(), "open");
    const uint32_t item = single_rule(45, 55);
    const double narrow = ohm_of(outer(200 * UM, 0, 0));
    expect_near(item, narrow, narrow, __LINE__);
    CHECK(mt_judge(item)->state == CP_OBL_FAIL, "the trace is too narrow");
    CHECK(mt_judge(item)->measured.error > calculator_error(outer(200 * UM, 0, 0))
              + (int64_t)(0.0065 * narrow * (double)OHM), "the error has the mask and far copper");
    CHECK(mt_place_near(item, (CpBoardPoint){11200 * UM, SIGNAL_Y}, 500 * UM), "the place");
    CHECK(mt_note_has(item, "ohm on F.Cu: the trace is 0.2 mm wide and 0.2 mm from In1.Cu."),
          "the note");
    CHECK(mt_note_has(item, "200 MHz to 5 GHz"), "the note has the band");
    CHECK(fabs(narrow - 65.6) < 1.5, "a microstrip formula gives 65.6 ohm");
    mt_again();
    straight(350 * UM);
    mt_plane("GND", "In1.Cu", most, NULL, 0U);
    CHECK(mt_open(), "open with a wider trace");
    const double wide = ohm_of(outer(350 * UM, 0, 0));
    expect_near(item, wide, wide, __LINE__);
    CHECK(mt_judge(item)->state == CP_OBL_PASS, "the corrected trace");
    CHECK(mt_answer(item)->value.examined == 75U, "one section for each 0.5 mm outside the pads");
}

/* Two widths give the two ends of the range. The other side of the board has its own plane. */
static void test_two_layers(void)
{
    mt_board();
    ends();
    mt_track("F.Cu", at_um(10800, 20000), at_um(25000, 20000), 350 * UM, "SIG");
    mt_via("V1", at_um(25000, 20000), "SIG");
    mt_track("B.Cu", at_um(25000, 20000), at_um(40000, 20000), 200 * UM, "SIG");
    mt_via("V2", at_um(40000, 20000), "SIG");
    mt_track("F.Cu", at_um(40000, 20000), at_um(49200, 20000), 350 * UM, "SIG");
    mt_plane("GND", "In1.Cu", most, NULL, 0U);
    mt_plane("GND", "In2.Cu", most, NULL, 0U);
    CHECK(mt_open(), "open");
    const uint32_t item = single_rule(45, 55);
    expect_near(item, ohm_of(outer(350 * UM, 0, 0)), ohm_of(outer(200 * UM, 0, 0)), __LINE__);
    CHECK(mt_judge(item)->state == CP_OBL_FAIL, "one part is too narrow");
    CHECK(mt_note_has(item, "on B.Cu: the trace is 0.2 mm wide and 0.2 mm from In2.Cu."),
          "the note has the layer");
    CHECK(mt_judge(item)->measured.place_count == 2U, "both ends have a place");
}

/* ---- Copper beside the trace ------------------------------------------------------------- */

/* Ground copper on the top, 0.2 mm from the trace, with or without vias to the plane. */
static void ground_board(bool vias)
{
    const CpBoardBox gap = {{9 * MM, 19625 * UM}, {51 * MM, 20375 * UM}};
    straight(350 * UM);
    mt_plane("GND", "In1.Cu", most, NULL, 0U);
    mt_plane("GND", "F.Cu", most, &gap, 1U);
    for (int32_t x = 10; vias && x <= 50; x += 2) {
        char name[8];
        (void)snprintf(name, sizeof name, "T%d", (int)x);
        mt_via(name, (CpBoardPoint){x * MM, 19 * MM}, "GND");
        (void)snprintf(name, sizeof name, "B%d", (int)x);
        mt_via(name, (CpBoardPoint){x * MM, 21 * MM}, "GND");
    }
}

static void test_ground_beside(void)
{
    const double with = ohm_of(outer(350 * UM, 0, 200 * UM));
    const double without = ohm_of(outer(350 * UM, 0, 0));
    mt_board();
    ground_board(true);
    CHECK(mt_open(), "open");
    const uint32_t item = single_rule(48, 54);
    expect_near(item, with, with, __LINE__);
    CHECK(with < without - 2.0, "the ground copper has an effect");
    CHECK(mt_note_has(item, ", with other copper at 0.2 mm."), "the note");
    /* The vias make the ground copper a little different from an ideal one. */
    CHECK(mt_judge(item)->measured.error > calculator_error(outer(350 * UM, 0, 200 * UM))
              + (int64_t)(0.0075 * with * (double)OHM), "the error has the effect of the vias");
    mt_again();
    ground_board(false);
    CHECK(mt_open(), "open without the vias");
    /* The copper has an unknown potential, so both numbers are possible. */
    expect_ohm(item, (Expected){with, with, 0.08}, __LINE__);
    expect_ohm(item, (Expected){without, without, 0.08}, __LINE__);
    CHECK(mt_judge(item)->state == CP_OBL_NOT_CHECKED, "not decided");
    /* Ground copper with vias on one side only: the result is between the two numbers. */
    mt_again();
    straight(350 * UM);
    mt_plane("GND", "In1.Cu", most, NULL, 0U);
    mt_plane("GND", "F.Cu", (CpBoardBox){{MM, 20375 * UM}, {99 * MM, 79 * MM}},
             &(CpBoardBox){{9 * MM, 20375 * UM}, {11500 * UM, 21 * MM}}, 1U);
    for (int32_t x = 10; x <= 50; x += 2) {
        char name[8];
        (void)snprintf(name, sizeof name, "B%d", (int)x);
        mt_via(name, (CpBoardPoint){x * MM, 21500 * UM}, "GND");
    }
    CHECK(mt_open(), "open with ground copper on one side");
    expect_ohm(item, (Expected){with, with, 0.08}, __LINE__);
    expect_ohm(item, (Expected){without, without, 0.08}, __LINE__);
}

/* Ground copper 0.2 mm beside the trace, with vias at 2 mm that do not connect it to the plane: a
 * gap is before the vias, or the plane has an opening there. */
static void test_ground_without_via(void)
{
    const CpBoardBox gaps[3] = {{{5 * MM, 19625 * UM}, {55 * MM, 20375 * UM}},
                                {{5 * MM, 18700 * UM}, {55 * MM, 19 * MM}},
                                {{5 * MM, 21 * MM}, {55 * MM, 21300 * UM}}};
    const CpBoardBox openings[2] = {{{MM, 16 * MM}, {99 * MM, 18700 * UM}},
                                    {{MM, 21300 * UM}, {99 * MM, 24 * MM}}};
    const double with = ohm_of(outer(350 * UM, 0, 200 * UM));
    const double without = ohm_of(outer(350 * UM, 0, 0));
    mt_board();
    for (int i = 0; i < 2; ++i) {
        mt_again();
        straight(350 * UM);
        mt_plane("GND", "In1.Cu", most, openings, i == 0 ? 0U : 2U);
        mt_plane("GND", "F.Cu", (CpBoardBox){{5 * MM, 16 * MM}, {55 * MM, 24 * MM}}, gaps,
                 i == 0 ? 3U : 1U);
        for (int x = 10; x <= 50; x += 2) {
            char name[8];
            (void)snprintf(name, sizeof name, "T%d", x);
            mt_via(name, (CpBoardPoint){x * MM, 18 * MM}, "GND");
            (void)snprintf(name, sizeof name, "B%d", x);
            mt_via(name, (CpBoardPoint){x * MM, 22 * MM}, "GND");
        }
        CHECK(mt_open(), "open");
        const uint32_t item = single_rule(45, 55);
        expect_ohm(item, (Expected){with, without, 0.08}, __LINE__);
        CHECK(mt_judge(item)->measured.error > 2 * OHM, "the potential is not known");
    }
}

/* A trace of another net beside it, on one side only. Its potential is not known. */
static void test_other_trace(void)
{
    mt_board();
    straight(350 * UM);
    mt_plane("GND", "In1.Cu", most, NULL, 0U);
    mt_track("F.Cu", at_um(20000, 20475), at_um(30000, 20475), 200 * UM, "OTHER");
    CHECK(mt_open(), "open");
    const uint32_t item = single_rule(45, 55);
    const double with = ohm_of(outer(350 * UM, 0, 200 * UM));
    const double without = ohm_of(outer(350 * UM, 0, 0));
    expect_ohm(item, (Expected){with, without, 0.08}, __LINE__);
    expect_ohm(item, (Expected){without, without, 0.08}, __LINE__);
    CHECK(mt_judge(item)->measured.error > 2 * OHM, "a wide error");
    mt_again();
    straight(350 * UM);
    mt_plane("GND", "In1.Cu", most, NULL, 0U);
    mt_track("F.Cu", at_um(20000, 23000), at_um(30000, 23000), 200 * UM, "OTHER");
    CHECK(mt_open(), "open with the other trace far away");
    expect_near(item, without, without, __LINE__);
}

/* Two nets of one obligation that are no pair: each one is copper beside the other one. */
static void test_two_subjects(void)
{
    mt_board();
    straight(350 * UM);
    mt_two_pads("R3", "10k", at_um(10000, 24000), 0, "C", "OTHER");
    mt_two_pads("R4", "10k", at_um(50000, 24000), 0, "OTHER", "D");
    mt_track("F.Cu", at_um(10800, 24000), at_um(15000, 20550), 350 * UM, "OTHER");
    mt_track("F.Cu", at_um(15000, 20550), at_um(45000, 20550), 350 * UM, "OTHER");
    mt_track("F.Cu", at_um(45000, 20550), at_um(49200, 24000), 350 * UM, "OTHER");
    mt_plane("GND", "In1.Cu", most, NULL, 0U);
    CHECK(mt_open(), "open");
    const uint32_t item = mt_obligation(CP_OBL_IMPEDANCE_SINGLE, "S:=SIG S:=OTHER R:=GND",
                                        45 * OHM, 55 * OHM);
    const double with = ohm_of(outer(350 * UM, 0, 200 * UM));
    const double without = ohm_of(outer(350 * UM, 0, 0));
    expect_ohm(item, (Expected){with, without, 0.08}, __LINE__);
    CHECK(mt_judge(item)->measured.error > 2 * OHM, "a wide error");
}

/* The closing side of a polygon is copper too. This one is nearest to the trace. */
static void test_closing_side(void)
{
    mt_board();
    straight(350 * UM);
    mt_plane("GND", "In1.Cu", most, NULL, 0U);
    mt_add("(gr_poly (pts (xy 40 20.375) (xy 40 21) (xy 20 21) (xy 20 20.375))"
           " (stroke (width 0) (type solid)) (fill solid) (layer \"F.Cu\") (net \"OTHER\")"
           " (uuid poly))\n");
    CHECK(mt_open(), "open");
    const uint32_t item = single_rule(45, 55);
    const double with = ohm_of(outer(350 * UM, 0, 200 * UM));
    const double without = ohm_of(outer(350 * UM, 0, 0));
    expect_ohm(item, (Expected){with, without, 0.08}, __LINE__);
    CHECK(mt_judge(item)->measured.error > 2 * OHM, "the copper is near");
}

/* A trace without the solder mask. */
static void test_mask(void)
{
    CpFieldTrace bare = outer(350 * UM, 0, 0);
    bare.coat = (CpFieldCoat){0, 0, 0.0};
    mt_board();
    ends();
    mt_track("F.Cu", at_um(10800, 20000), at_um(30000, 20000), 350 * UM, "SIG");
    mt_add("(segment (start 30 20) (end 49.2 20) (width 0.35) (layers \"F.Cu\" \"F.Mask\")"
           " (net \"SIG\") (uuid open))\n");
    mt_plane("GND", "In1.Cu", most, NULL, 0U);
    CHECK(mt_open(), "open");
    const uint32_t item = single_rule(45, 55);
    const double coated = ohm_of(outer(350 * UM, 0, 0));
    CHECK(ohm_of(bare) > 1.007 * coated, "the mask has an effect");
    expect_near(item, coated, ohm_of(bare), __LINE__);
}

/* A via and a pad beside the trace are shorter than 1 mm along it. */
static void test_short_copper(void)
{
    mt_board();
    straight(350 * UM);
    mt_plane("GND", "In1.Cu", most, NULL, 0U);
    mt_via("V1", at_um(20000, 20600), "OTHER");
    mt_track("F.Cu", at_um(25000, 20400), at_um(25000, 25000), 200 * UM, "OTHER");
    CHECK(mt_open(), "open");
    const uint32_t item = single_rule(45, 55);
    const double alone = ohm_of(outer(350 * UM, 0, 0));
    expect_near(item, alone, alone, __LINE__);
}

/* ---- Inner traces -------------------------------------------------------------------------- */

static void inner_board(const CpBoardBox *hole)
{
    ends();
    mt_via("V1", at_um(10800, 20000), "SIG");
    mt_via("V2", at_um(49200, 20000), "SIG");
    mt_track("In1.Cu", at_um(10800, 20000), at_um(49200, 20000), 150 * UM, "SIG");
    mt_plane("GND", "In2.Cu", most, hole, hole != NULL ? 1U : 0U);
}

/* The trace on In1.Cu is between the planes on F.Cu and In2.Cu. */
static void test_inner(void)
{
    const CpBoardBox pads[2] = {{{8 * MM, 19 * MM}, {11300 * UM, 21 * MM}},
                                {{48700 * UM, 19 * MM}, {52 * MM, 21 * MM}}};
    const CpBoardBox hole = {{20 * MM, 19500 * UM}, {30 * MM, 20500 * UM}};
    mt_board();
    inner_board(NULL);
    mt_plane("GND", "F.Cu", most, pads, 2U);
    CHECK(mt_open(), "open");
    const uint32_t item = mt_obligation(CP_OBL_IMPEDANCE_SINGLE, "S:=SIG R:=GND", 50 * OHM,
                                        60 * OHM);
    const double both = ohm_of(inner(150 * UM, 0));
    CpFieldTrace open = inner(150 * UM, 0);
    open.upper_plane = false;
    open.upper[1] = (CpFieldLayer){17500, 4.5};
    open.upper[2] = (CpFieldLayer){200 * UM, 4.4};
    open.upper_count = 3U;
    const double one = ohm_of(open);
    expect_near(item, both, both, __LINE__);
    CHECK(mt_note_has(item, "on In1.Cu: the trace is 0.15 mm wide and 0.2 mm from F.Cu"),
          "the nearest plane");
    /* An opening in the far plane above a part of the trace. */
    mt_again();
    inner_board(&hole);
    mt_plane("GND", "F.Cu", most, pads, 2U);
    CHECK(mt_open(), "open with an opening in the far plane");
    CHECK(one > both + 1.0, "the far plane has an effect");
    expect_ohm(item, (Expected){both, one, 0.06}, __LINE__);
}

/* A board with four layers. The lengths are in millimetres: the mask, the dielectrics from the
 * top, and the copper of the inner layers. middle is the permittivity of the dielectric in the
 * middle, and the others have 4.4. */
typedef struct {
    double mask;
    double sheet[3];
    double inner;
    double middle;
} Build;

static void four_layers(Build build)
{
    mt_again_empty();
    mt_add("(kicad_pcb (version 20260206) (generator \"pcbnew\") (generator_version \"10.0\")\n"
           "(general (thickness 1.6))\n(layers (0 \"F.Cu\" signal) (4 \"In1.Cu\" signal)"
           " (6 \"In2.Cu\" signal) (2 \"B.Cu\" signal) (25 \"Edge.Cuts\" user)"
           " (1 \"F.Mask\" user) (31 \"F.CrtYd\" user))\n(setup (stackup\n");
    if (build.mask > 0.0) {
        mt_add("(layer \"F.Mask\" (type \"Top Solder Mask\") (thickness %.4f))\n", build.mask);
    }
    mt_add("(layer \"F.Cu\" (type \"copper\") (thickness 0.035))\n");
    for (int i = 0; i < 3; ++i) {
        mt_add("(layer \"dielectric %d\" (type \"core\") (thickness %.4f) (epsilon_r %.2f))\n"
               "(layer \"%s.Cu\" (type \"copper\") (thickness %.4f))\n", i + 1, build.sheet[i],
               i == 1 ? build.middle : 4.4,
               i == 0 ? "In1" : i == 1 ? "In2" : "B", i == 2 ? 0.035 : build.inner);
    }
    mt_add("))\n(gr_rect (start 0 0) (end 100 80) (stroke (width 0.1) (type solid)) (fill no)\n"
           " (layer \"Edge.Cuts\") (uuid edge))\n");
}

/* In2.Cu has an opening along the complete trace, and B.Cu is a complete plane behind it. */
static void test_broken_plane(void)
{
    const CpBoardBox pads[2] = {{{8 * MM, 19 * MM}, {11300 * UM, 21 * MM}},
                                {{48700 * UM, 19 * MM}, {52 * MM, 21 * MM}}};
    const CpBoardBox hole = {{8 * MM, 19300 * UM}, {52 * MM, 20700 * UM}};
    const CpBoardBox beside = {{8 * MM, 20085 * UM}, {52 * MM, 22 * MM}};
    CpFieldTrace trace = inner(150 * UM, 0);
    trace.side_permittivity = 4.4;
    trace.upper[0] = (CpFieldLayer){300 * UM, 4.4};
    const double near = ohm_of(trace);
    trace.upper[0] = (CpFieldLayer){1017500, 4.4};
    const double far = ohm_of(trace);
    mt_board();
    four_layers((Build){0.0, {0.2, 0.3, 0.7}, 0.0175, 4.4});
    inner_board(&hole);
    mt_plane("GND", "F.Cu", most, pads, 2U);
    mt_plane("GND", "B.Cu", most, NULL, 0U);
    CHECK(mt_open(), "open");
    const uint32_t item = mt_obligation(CP_OBL_IMPEDANCE_SINGLE, "S:=SIG R:=GND", 50 * OHM,
                                        60 * OHM);
    /* The rest of In2 is not known, so both are possible. */
    CHECK(far > near + 3.0, "In2 has an effect");
    const double middle = (near + far) / 2.0;
    CHECK(fabs((double)mt_answer(item)->value.low / (double)OHM - middle) < 0.01 * middle,
          "the value is in the middle");
    expect_ohm(item, (Expected){near, near, 0.1}, __LINE__);
    expect_ohm(item, (Expected){far, far, 0.1}, __LINE__);
    /* The opening is 0.01 mm beside the trace. */
    four_layers((Build){0.0, {0.2, 0.3, 0.7}, 0.0175, 4.4});
    inner_board(&beside);
    mt_plane("GND", "F.Cu", most, pads, 2U);
    mt_plane("GND", "B.Cu", most, NULL, 0U);
    CHECK(mt_open(), "open with an opening beside the trace");
    expect_ohm(item, (Expected){near, near, 0.1}, __LINE__);
    expect_ohm(item, (Expected){far, far, 0.1}, __LINE__);
}

/* ---- Planes --------------------------------------------------------------------------------- */

/* An opening beneath the trace gives no value for this part, also if it is only near it. */
static void test_openings(void)
{
    const CpBoardBox wide = {{20 * MM, 18 * MM}, {24 * MM, 22 * MM}};
    const CpBoardBox near = {{20 * MM, 20325 * UM}, {24 * MM, 22 * MM}};
    const CpBoardBox narrow = {{20 * MM, 18 * MM}, {20600 * UM, 22 * MM}};
    const CpBoardBox beside = {{15 * MM, 20575 * UM}, {45 * MM, 22 * MM}};
    const double alone = ohm_of(outer(350 * UM, 0, 0));
    mt_board();
    straight(350 * UM);
    mt_plane("GND", "In1.Cu", most, &wide, 1U);
    CHECK(mt_open(), "open");
    const uint32_t item = single_rule(45, 55);
    CHECK(mt_judge(item)->state == CP_OBL_NOT_CHECKED, "a part has no value");
    CHECK(mt_judge(item)->reason == CP_OBL_REASON_INCOMPLETE, "incomplete");
    expect_near(item, alone, alone, __LINE__);
    CHECK(mt_judge(item)->measured.skipped >= 8U && mt_judge(item)->measured.skipped <= 10U,
          "4 mm to 4.4 mm have no value");
    CHECK(mt_note_has(item, "mm of SIG have no value: the nearest plane has an opening"),
          "the note");
    mt_again();
    straight(350 * UM);
    mt_plane("GND", "In1.Cu", most, &near, 1U);
    CHECK(mt_open(), "open with an opening 0.15 mm beside the trace");
    CHECK(mt_judge(item)->measured.skipped > 0U, "less than one height is not valid");
    mt_again();
    straight(350 * UM);
    mt_plane("GND", "In1.Cu", most, &narrow, 1U);
    CHECK(mt_open(), "open with an opening of 0.6 mm along the trace");
    expect_near(item, alone, alone, __LINE__);
    CHECK(mt_judge(item)->state == CP_OBL_PASS, "too short for an effect");
    mt_again();
    straight(350 * UM);
    mt_plane("GND", "In1.Cu", most, &beside, 1U);
    CHECK(mt_open(), "open with an opening at two heights");
    /* A separate calculation with line charges gives 1.3 % more impedance. */
    expect_ohm(item, (Expected){alone, alone * 1.013, 0.05}, __LINE__);
    CHECK(mt_judge(item)->measured.skipped == 0U, "a valid part");
}

/* Without a plane beneath the complete trace there is no model. */
static void test_no_plane(void)
{
    const CpBoardBox half = {{MM, 40 * MM}, {99 * MM, 79 * MM}};
    mt_board();
    straight(350 * UM);
    mt_plane("GND", "In1.Cu", half, NULL, 0U);
    CHECK(mt_open(), "open with a plane at another place");
    const uint32_t item = single_rule(45, 55);
    mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_OUTSIDE_MODEL);
    CHECK(mt_note_has(item, "The impedance cannot be calculated: the nearest plane has an "
                            "opening beneath the trace"), "the note");
    mt_again();
    straight(350 * UM);
    mt_via("V1", at_um(70000, 20000), "GND");
    CHECK(mt_open(), "open without a plane");
    mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_OUTSIDE_MODEL);
    CHECK(mt_note_has(item, "no other layer is a plane layer."), "the note without a plane");
}

/* The nearest plane is In2.Cu, and In1.Cu has a trace of another net beneath a part of SIG. */
static void test_between(void)
{
    CpFieldTrace high = outer(350 * UM, 0, 0);
    high.lower[1] = (CpFieldLayer){17500, 4.5};
    high.lower[2] = (CpFieldLayer){1065 * UM, 4.6};
    high.lower_count = 3U;
    high.frequency_high_hz = 4e9;
    const double alone = ohm_of(high);
    mt_board();
    straight(350 * UM);
    mt_plane("GND", "In2.Cu", most, NULL, 0U);
    mt_track("In1.Cu", at_um(20500, 10000), at_um(20500, 30000), 200 * UM, "OTHER");
    CHECK(mt_open(), "open with a trace across SIG");
    const uint32_t item = single_rule(100, 140);
    expect_ohm(item, (Expected){alone, alone, 0.06}, __LINE__);
    /* The upper end of the band is not valid, so the error has a part for this. */
    CHECK(mt_judge(item)->measured.error > calculator_error(high) / 2 * 3, "a larger error");
    mt_again();
    straight(350 * UM);
    mt_plane("GND", "In2.Cu", most, NULL, 0U);
    mt_track("In1.Cu", at_um(20000, 20000), at_um(30000, 20000), 200 * UM, "OTHER");
    CHECK(mt_open(), "open with a trace along SIG");
    CHECK(mt_judge(item)->measured.skipped > 18U, "10 mm have no value");
    CHECK(mt_note_has(item, "other copper is between the trace and its plane."), "the note");
}

/* An opening at two heights on each side of the trace, one after the other. */
static void test_edges(void)
{
    const CpBoardBox both[2] = {{{15 * MM, 18 * MM}, {45 * MM, 19425 * UM}},
                                {{15 * MM, 20575 * UM}, {45 * MM, 22 * MM}}};
    const CpBoardBox complete[2] = {{{5 * MM, 18 * MM}, {55 * MM, 19425 * UM}},
                                    {{5 * MM, 20575 * UM}, {55 * MM, 22 * MM}}};
    const double alone = ohm_of(outer(350 * UM, 0, 0));
    mt_board();
    straight(350 * UM);
    mt_plane("GND", "In1.Cu", most, both, 1U);
    CHECK(mt_open(), "open with one opening");
    const uint32_t item = single_rule(45, 55);
    const int64_t one = mt_judge(item)->measured.error;
    expect_ohm(item, (Expected){alone, alone * 1.013, 0.05}, __LINE__);
    mt_again();
    straight(350 * UM);
    mt_plane("GND", "In1.Cu", most, both, 2U);
    CHECK(mt_open(), "open with two openings");
    /* A separate calculation with line charges gives 4.5 % more impedance. */
    expect_ohm(item, (Expected){alone, alone * 1.045, 0.05}, __LINE__);
    CHECK(mt_judge(item)->measured.error > one + OHM / 2, "two edges have a larger error");
    CHECK(mt_judge(item)->measured.skipped == 0U, "a valid part");
    mt_again();
    straight(350 * UM);
    mt_plane("GND", "In1.Cu", most, complete, 2U);
    CHECK(mt_open(), "open with openings along the complete trace");
    CHECK(mt_judge(item)->measured.low == mt_judge(item)->measured.high, "one cross-section");
    expect_ohm(item, (Expected){alone * 1.045, alone * 1.045, 0.05}, __LINE__);
}

/* A trace of another net on the free side of an inner trace. */
static void test_close_copper(void)
{
    CpFieldTrace free = inner(150 * UM, 0);
    free.lower[0] = (CpFieldLayer){200 * UM, 4.4};
    free.upper_plane = false;
    free.upper[1] = (CpFieldLayer){17500, 4.5};
    free.upper[2] = (CpFieldLayer){200 * UM, 4.4};
    free.upper_count = 3U;
    CpFieldTrace covered = inner(150 * UM, 0);
    const double alone = ohm_of(free);
    const double both = ohm_of(covered);
    mt_board();
    ends();
    mt_via("V1", at_um(10800, 20000), "SIG");
    mt_via("V2", at_um(49200, 20000), "SIG");
    mt_track("In1.Cu", at_um(10800, 20000), at_um(49200, 20000), 150 * UM, "SIG");
    mt_plane("GND", "F.Cu", most, &(CpBoardBox){{8 * MM, 19 * MM}, {11300 * UM, 21 * MM}}, 1U);
    CHECK(mt_open(), "open with one plane");
    const uint32_t item = mt_obligation(CP_OBL_IMPEDANCE_SINGLE, "S:=SIG R:=GND", 50 * OHM,
                                        80 * OHM);
    expect_near(item, alone, alone, __LINE__);
    mt_again();
    ends();
    mt_via("V1", at_um(10800, 20000), "SIG");
    mt_via("V2", at_um(49200, 20000), "SIG");
    mt_track("In1.Cu", at_um(10800, 20000), at_um(49200, 20000), 150 * UM, "SIG");
    mt_plane("GND", "F.Cu", most, &(CpBoardBox){{8 * MM, 19 * MM}, {11300 * UM, 21 * MM}}, 1U);
    mt_track("In2.Cu", at_um(20000, 20000), at_um(30000, 20000), 3 * MM, "OTHER");
    CHECK(mt_open(), "open with a wide trace beneath");
    expect_ohm(item, (Expected){both, alone, 0.06}, __LINE__);
}

/* The calculator is for lengths to 10 mm. */
static void test_model_range(void)
{
    mt_board();
    ends();
    mt_track("F.Cu", at_um(10800, 20000), at_um(15000, 20000), 350 * UM, "SIG");
    mt_track("F.Cu", at_um(15000, 20000), at_um(45000, 20000), 11 * MM, "SIG");
    mt_track("F.Cu", at_um(45000, 20000), at_um(49200, 20000), 350 * UM, "SIG");
    mt_plane("GND", "In1.Cu", most, NULL, 0U);
    CHECK(mt_open(), "open with a very wide part");
    const uint32_t item = single_rule(45, 55);
    const double ohm = ohm_of(outer(350 * UM, 0, 0));
    expect_near(item, ohm, ohm, __LINE__);
    CHECK(mt_judge(item)->reason == CP_OBL_REASON_INCOMPLETE, "a part has no value");
    CHECK(mt_note_has(item, "30 mm of SIG have no value: the cross-section is outside the range"),
          "the note");
}

/* ---- Boards that are not complete ------------------------------------------------------------ */

static void test_not_known(void)
{
    mt_board();
    straight(350 * UM);
    mt_plane("GND", "In1.Cu", most, NULL, 0U);
    mt_plane("SIG", "F.Cu", (CpBoardBox){{30 * MM, 19 * MM}, {33 * MM, 21 * MM}}, NULL, 0U);
    CHECK(mt_open(), "open with a zone on the trace");
    const uint32_t item = single_rule(45, 55);
    CHECK(mt_judge(item)->state == CP_OBL_NOT_CHECKED, "the zone has no width");
    CHECK(mt_note_has(item, "without a middle line"), "the note");
    mt_again();
    ends();
    mt_track("F.Cu", at_um(10800, 20000), at_um(30000, 20000), 350 * UM, "SIG");
    mt_plane("GND", "In1.Cu", most, NULL, 0U);
    CHECK(mt_open(), "open with a trace that is not complete");
    CHECK(mt_judge(item)->state == CP_OBL_NOT_CHECKED, "not completely routed");
    CHECK(mt_note_has(item, "not completely routed"), "the note of the route");
    mt_again();
    straight(350 * UM);
    mt_add("(zone (net \"GND\") (layer \"In1.Cu\") (uuid plane) (hatch edge 0.5)\n"
           "(connect_pads (clearance 0.2)) (min_thickness 0.2)\n"
           "(polygon (pts (xy 1 1) (xy 99 1) (xy 99 79) (xy 1 79))))\n");
    CHECK(mt_open(), "open with a zone that is not filled");
    CHECK(mt_judge(item)->state == CP_OBL_NOT_CHECKED, "not filled");
    CHECK(mt_answer(item)->value.incomplete, "incomplete");
}

/* The start of a board with two layers. */
static void two_layers(const char *setup)
{
    mt_again_empty();
    mt_add("(kicad_pcb (version 20260206) (generator \"pcbnew\") (generator_version \"10.0\")\n"
           "(general (thickness 0.3)) (paper \"A4\")\n"
           "(layers (0 \"F.Cu\" signal) (2 \"B.Cu\" signal) (25 \"Edge.Cuts\" user)"
           " (1 \"F.Mask\" user) (3 \"B.Mask\" user) (5 \"F.SilkS\" user)"
           " (31 \"F.CrtYd\" user) (35 \"F.Fab\" user))\n%s", setup);
    mt_add("(gr_rect (start 0 0) (end 100 80) (stroke (width 0.1) (type solid)) (fill no)\n"
           " (layer \"Edge.Cuts\") (uuid edge))\n");
    straight(350 * UM);
    mt_plane("GND", "B.Cu", most, NULL, 0U);
}

static void test_stackup(void)
{
    mt_board();
    two_layers("");
    CHECK(mt_open(), "open without a stackup");
    const uint32_t item = single_rule(45, 55);
    CHECK(mt_judge(item)->state == CP_OBL_NOT_CHECKED && !mt_answer(item)->value.has_value,
          "no value without a stackup");
    CHECK(mt_note_has(item, "The board file has no stackup"), "the note");
    two_layers("(setup (stackup (layer \"F.Cu\" (type \"copper\") (thickness 0.035))\n"
               "(layer \"dielectric 1\" (type \"core\") (thickness 0.2))\n"
               "(layer \"B.Cu\" (type \"copper\") (thickness 0.035))))\n");
    CHECK(mt_open(), "open without a permittivity");
    CHECK(!mt_answer(item)->value.has_value && mt_answer(item)->value.incomplete,
          "no value without a permittivity");
    CHECK(mt_note_has(item, "without epsilon_r"), "the note of the permittivity");
    /* Two sheets with the same material and a mask with a permittivity. */
    two_layers("(setup (stackup (layer \"F.Mask\" (type \"Top Solder Mask\") (thickness 0.02)"
               " (epsilon_r 3.3)) (layer \"F.Cu\" (type \"copper\") (thickness 0.07))\n"
               "(layer \"dielectric 1\" (type \"core\") (thickness 0.12) (epsilon_r 4.2)"
               " addsublayer (thickness 0.18) (epsilon_r 4.2))\n"
               "(layer \"B.Cu\" (type \"copper\") (thickness 0.035))))\n");
    CHECK(mt_open(), "open with a stackup");
    CpFieldTrace trace = outer(350 * UM, 0, 0);
    trace.thickness_nm = 70 * UM;
    trace.lower[0] = (CpFieldLayer){300 * UM, 4.2};
    trace.coat = (CpFieldCoat){20 * UM, 20 * UM, 3.3};
    const double ohm = ohm_of(trace);
    expect_near(item, ohm, ohm, __LINE__);
}

/* The space between a trace and its plane has the thickness of the copper layer between them, which
 * is large here. The mask has no permittivity in the file, so its effect is a part of the error. */
static void test_thick_layers(void)
{
    CpFieldTrace trace = outer(350 * UM, 0, 0);
    trace.lower[0] = (CpFieldLayer){305 * UM, 4.4};
    trace.coat = (CpFieldCoat){60 * UM, 60 * UM, 4.0};
    const double low = ohm_of(trace);
    trace.coat.permittivity = 3.0;
    const double high = ohm_of(trace);
    mt_board();
    four_layers((Build){0.06, {0.1, 0.1, 1.0}, 0.105, 4.4});
    straight(350 * UM);
    mt_plane("GND", "In2.Cu", most, NULL, 0U);
    CHECK(mt_open(), "open");
    const uint32_t item = single_rule(45, 80);
    CHECK(high > 1.01 * low, "the mask has an effect");
    expect_near(item, (low + high) / 2.0, (low + high) / 2.0, __LINE__);
    CHECK(mt_judge(item)->measured.error > (int64_t)((high - low) / 2.0 * (double)OHM) + OHM / 4,
          "the error has the mask and the calculation");
    /* The resin beside the copper of In1 comes from the material above it or below it. */
    mt_again();
    four_layers((Build){0.0, {0.1, 0.1, 1.0}, 0.105, 3.0});
    straight(350 * UM);
    mt_plane("GND", "In2.Cu", most, NULL, 0U);
    CHECK(mt_open(), "open with two materials");
    trace.coat = (CpFieldCoat){0, 0, 0.0};
    trace.lower[0] = (CpFieldLayer){205 * UM, 4.4};
    trace.lower[1] = (CpFieldLayer){100 * UM, 3.0};
    trace.lower_count = 2U;
    const double upper = ohm_of(trace);
    trace.lower[0] = (CpFieldLayer){100 * UM, 4.4};
    trace.lower[1] = (CpFieldLayer){205 * UM, 3.0};
    const double lower = ohm_of(trace);
    CHECK(lower > 1.03 * upper, "the resin has an effect");
    expect_ohm(item, (Expected){upper, upper, 0.08}, __LINE__);
    expect_ohm(item, (Expected){lower, lower, 0.08}, __LINE__);
}

/* An arc has the same cross-section as a straight track, and a track in a pad has none. */
static void test_arc_and_pad(void)
{
    mt_board();
    ends();
    mt_track("F.Cu", at_um(10700, 20000), at_um(10900, 20000), 800 * UM, "SIG");
    mt_track("F.Cu", at_um(10800, 20000), at_um(20000, 20000), 350 * UM, "SIG");
    mt_add("(arc (start 20 20) (mid 30 10) (end 40 20) (width 0.35) (layer \"F.Cu\")"
           " (net \"SIG\") (uuid bend))\n");
    mt_track("F.Cu", at_um(40000, 20000), at_um(49200, 20000), 350 * UM, "SIG");
    mt_plane("GND", "In1.Cu", most, NULL, 0U);
    CHECK(mt_open(), "open");
    const uint32_t item = single_rule(45, 55);
    const double ohm = ohm_of(outer(350 * UM, 0, 0));
    expect_near(item, ohm, ohm, __LINE__);
}

/* ---- A pair ---------------------------------------------------------------------------------- */

static uint32_t pair_rule(const char *objects, int64_t low, int64_t high)
{
    return mt_obligation(CP_OBL_IMPEDANCE_DIFFERENTIAL, objects, low * OHM, high * OHM);
}

/* D+ and D- go from two pads with a pitch of 1.6 mm to a parallel part with this gap from
 * x = 15 mm to 45 mm, and to two other pads. */
static void pair_board(int32_t gap, int32_t width)
{
    const int32_t half = (gap + 200 * UM) / 2;
    const CpBoardPoint one[4] = {{10 * MM, 19200 * UM}, {15 * MM, SIGNAL_Y - half},
                                 {45 * MM, SIGNAL_Y - half}, {50 * MM, 19200 * UM}};
    const CpBoardPoint two[4] = {{10 * MM, 20800 * UM}, {15 * MM, SIGNAL_Y + half},
                                 {45 * MM, SIGNAL_Y + half}, {50 * MM, 20800 * UM}};
    mt_two_pads("U1", "PHY", (CpBoardPoint){10 * MM, SIGNAL_Y}, 270, "D-", "D+");
    mt_two_pads("J1", "USB", (CpBoardPoint){50 * MM, SIGNAL_Y}, 270, "D-", "D+");
    for (int i = 0; i < 3; ++i) {
        mt_track("F.Cu", one[i], one[i + 1], 200 * UM, "D-");
        mt_track("F.Cu", two[i], two[i + 1], width, "D+");
    }
    mt_plane("GND", "In1.Cu", most, NULL, 0U);
}

static void test_pair(void)
{
    mt_board();
    pair_board(400 * UM, 200 * UM);
    CHECK(mt_open(), "open");
    const uint32_t item = pair_rule("S:=D+ S:=D- R:=GND", 90, 110);
    const double loose = ohm_of(outer(200 * UM, 400 * UM, 0));
    expect_near(item, loose, loose, __LINE__);
    CHECK(mt_judge(item)->state == CP_OBL_FAIL, "the gap is too large");
    CHECK(mt_note_has(item, "ohm on F.Cu: the trace is 0.2 mm wide and 0.2 mm from In1.Cu, with a "
                            "gap of 0.4 mm. This is for"), "the note");
    CHECK(mt_place_near(item, (CpBoardPoint){15250 * UM, SIGNAL_Y}, 300 * UM),
          "the middle of the pair");
    CHECK(mt_judge(item)->measured.examined == 60U, "only the parallel part of 30 mm");
    mt_again();
    pair_board(150 * UM, 200 * UM);
    CHECK(mt_open(), "open with a smaller gap");
    const double tight = ohm_of(outer(200 * UM, 150 * UM, 0));
    expect_near(item, tight, tight, __LINE__);
    CHECK(mt_judge(item)->state == CP_OBL_PASS, "the corrected pair");
    CHECK(loose > 110.0 && tight < 110.0 && tight > 90.0, "the limit is between the two");
}

/* Two widths: the result is between that of two narrow and of two wide traces. */
static void test_pair_widths(void)
{
    mt_board();
    pair_board(150 * UM, 260 * UM);
    CHECK(mt_open(), "open");
    const uint32_t item = pair_rule("S:=D+ S:=D- R:=GND", 90, 110);
    /* The gap is 0.03 mm smaller, because the wide trace has the same middle line. */
    expect_ohm(item, (Expected){ohm_of(outer(260 * UM, 120 * UM, 0)),
                                ohm_of(outer(200 * UM, 120 * UM, 0)), 0.12}, __LINE__);
}

/* The parallel part from two pads to the first bend has their pitch. */
static void pitch_board(bool bend)
{
    mt_two_pads("U1", "PHY", (CpBoardPoint){10 * MM, SIGNAL_Y}, 270, "D-", "D+");
    mt_two_pads("J1", "USB", (CpBoardPoint){50 * MM, SIGNAL_Y}, 270, "D-", "D+");
    mt_plane("GND", "In1.Cu", most, NULL, 0U);
    if (!bend) {
        mt_track("F.Cu", at_um(10000, 19200), at_um(50000, 19200), 200 * UM, "D-");
        mt_track("F.Cu", at_um(50000, 20800), at_um(10000, 20800), 200 * UM, "D+");
        return;
    }
    /* The straight part from the pad has two tracks, and one of them has the other direction. */
    mt_track("F.Cu", at_um(10000, 19200), at_um(13000, 19200), 200 * UM, "D-");
    mt_track("F.Cu", at_um(13000, 19200), at_um(15000, 19200), 200 * UM, "D-");
    mt_track("F.Cu", at_um(15000, 19200), at_um(16000, 19825), 200 * UM, "D-");
    mt_track("F.Cu", at_um(16000, 19825), at_um(49000, 19825), 200 * UM, "D-");
    mt_track("F.Cu", at_um(49000, 19825), at_um(50000, 19200), 200 * UM, "D-");
    mt_track("F.Cu", at_um(15000, 20800), at_um(10000, 20800), 200 * UM, "D+");
    mt_track("F.Cu", at_um(15000, 20800), at_um(16000, 20175), 200 * UM, "D+");
    mt_track("F.Cu", at_um(16000, 20175), at_um(49000, 20175), 200 * UM, "D+");
    mt_track("F.Cu", at_um(49000, 20175), at_um(50000, 20800), 200 * UM, "D+");
}

static void test_pitch(void)
{
    mt_board();
    pitch_board(true);
    CHECK(mt_open(), "open");
    const uint32_t item = pair_rule("S:=D+ S:=D- R:=GND", 90, 110);
    const double tight = ohm_of(outer(200 * UM, 150 * UM, 0));
    expect_near(item, tight, tight, __LINE__);
    CHECK(mt_judge(item)->measured.examined == 66U, "33 mm without the start");
    mt_again();
    pitch_board(false);
    CHECK(mt_open(), "open with only the straight part from the pads");
    const double wide = ohm_of(outer(200 * UM, 1400 * UM, 0));
    expect_near(item, wide, wide, __LINE__);
}

/* Without a second trace beside the first one, there is no pair. */
static void test_no_pair(void)
{
    mt_board();
    pair_board(150 * UM, 200 * UM);
    CHECK(mt_open(), "open");
    const uint32_t item = pair_rule("S:=D+ R:=GND", 90, 110);
    mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NOTHING_EXAMINED);
    CHECK(mt_answer(item)->value.incomplete, "one net is no pair");
    CHECK(mt_note_has(item, "does not name the net beside D+"), "the note");
    mt_again();
    mt_two_pads("U1", "PHY", (CpBoardPoint){10 * MM, SIGNAL_Y}, 270, "D-", "D+");
    mt_two_pads("J1", "USB", (CpBoardPoint){50 * MM, 30 * MM}, 270, "D-", "D+");
    mt_track("F.Cu", at_um(10000, 19200), at_um(50000, 29200), 200 * UM, "D-");
    mt_track("F.Cu", at_um(10000, 20800), at_um(10000, 30800), 200 * UM, "D+");
    mt_track("F.Cu", at_um(10000, 30800), at_um(50000, 30800), 200 * UM, "D+");
    mt_plane("GND", "In1.Cu", most, NULL, 0U);
    CHECK(mt_open(), "open with traces at an angle");
    const uint32_t both = pair_rule("S:=D+ S:=D- R:=GND", 90, 110);
    mt_expect_reason(both, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NOTHING_EXAMINED);
    CHECK(mt_note_has(both, "The two traces are parallel on no layer."), "the note without");
}

/* Capacitors in series make four nets. The rank gives the line of each net. */
static void test_series(void)
{
    static const char *const nets[2][2] = {{"A-", "B-"}, {"A+", "B+"}};
    static const char *const parts[2] = {"C1", "C2"};
    mt_board();
    mt_two_pads("U1", "PHY", (CpBoardPoint){10 * MM, SIGNAL_Y}, 270, "A-", "A+");
    mt_two_pads("J1", "USB", (CpBoardPoint){70 * MM, SIGNAL_Y}, 270, "B-", "B+");
    for (int i = 0; i < 2; ++i) {
        const int32_t sign = i == 0 ? -1 : 1;
        const int32_t middle = SIGNAL_Y + sign * 175 * UM;
        const int32_t pad = SIGNAL_Y + sign * 800 * UM;
        const int32_t second = SIGNAL_Y + sign * 200 * UM;
        mt_two_pads(parts[i], "100n", (CpBoardPoint){40 * MM, pad}, 0, nets[i][0], nets[i][1]);
        mt_track("F.Cu", (CpBoardPoint){10 * MM, pad}, (CpBoardPoint){12 * MM, middle}, 200 * UM,
                 nets[i][0]);
        mt_track("F.Cu", (CpBoardPoint){12 * MM, middle}, (CpBoardPoint){37 * MM, middle},
                 200 * UM, nets[i][0]);
        mt_track("F.Cu", (CpBoardPoint){37 * MM, middle}, (CpBoardPoint){39200 * UM, pad},
                 200 * UM, nets[i][0]);
        mt_track("F.Cu", (CpBoardPoint){40800 * UM, pad}, (CpBoardPoint){43 * MM, second},
                 200 * UM, nets[i][1]);
        mt_track("F.Cu", (CpBoardPoint){43 * MM, second}, (CpBoardPoint){68 * MM, second},
                 200 * UM, nets[i][1]);
        mt_track("F.Cu", (CpBoardPoint){68 * MM, second}, (CpBoardPoint){70 * MM, pad}, 200 * UM,
                 nets[i][1]);
    }
    mt_plane("GND", "In1.Cu", most, NULL, 0U);
    CHECK(mt_open(), "open");
    const uint32_t item = pair_rule("S1:=A- S1:=B- S2:=A+ S2:=B+ R:=GND", 90, 110);
    expect_near(item, ohm_of(outer(200 * UM, 150 * UM, 0)), ohm_of(outer(200 * UM, 200 * UM, 0)),
                __LINE__);
    CHECK(mt_judge(item)->measured.examined == 100U, "25 mm on each side of the capacitors");
}

/* Two arcs with the same middle are parallel. */
static void test_pair_arcs(void)
{
    mt_board();
    mt_two_pads("U1", "PHY", (CpBoardPoint){20 * MM, SIGNAL_Y}, 0, "D-", "D+");
    mt_two_pads("J1", "USB", (CpBoardPoint){40 * MM, SIGNAL_Y}, 180, "D-", "D+");
    mt_track("F.Cu", at_um(19200, 20000), at_um(19825, 25000), 200 * UM, "D-");
    mt_track("F.Cu", at_um(20800, 20000), at_um(20175, 25000), 200 * UM, "D+");
    mt_add("(arc (start 19.825 25) (mid 30 35.175) (end 40.175 25) (width 0.2)"
           " (layer \"F.Cu\") (net \"D-\") (uuid outer))\n"
           "(arc (start 39.825 25) (mid 30 34.825) (end 20.175 25) (width 0.2)"
           " (layer \"F.Cu\") (net \"D+\") (uuid inner))\n");
    mt_track("F.Cu", at_um(40175, 25000), at_um(40800, 20000), 200 * UM, "D-");
    mt_track("F.Cu", at_um(39825, 25000), at_um(39200, 20000), 200 * UM, "D+");
    mt_plane("GND", "In1.Cu", most, NULL, 0U);
    CHECK(mt_open(), "open");
    const uint32_t item = pair_rule("S:=D+ S:=D- R:=GND", 90, 110);
    const double tight = ohm_of(outer(200 * UM, 150 * UM, 0));
    expect_near(item, tight, tight, __LINE__);
    CHECK(mt_judge(item)->measured.examined >= 61U && mt_judge(item)->measured.examined <= 65U,
          "the arcs of 31 mm");
    /* The arcs have a radius of 1 and 1.35 mm, so their straight parts have larger angles. */
    mt_again();
    mt_two_pads("U1", "PHY", (CpBoardPoint){20 * MM, SIGNAL_Y}, 0, "D-", "D+");
    mt_two_pads("J1", "USB", (CpBoardPoint){22 * MM, SIGNAL_Y}, 180, "D-", "D+");
    mt_add("(arc (start 19.65 20) (mid 21 21.35) (end 22.35 20) (width 0.2)"
           " (layer \"F.Cu\") (net \"D-\") (uuid outer))\n"
           "(arc (start 22 20) (mid 21 21) (end 20 20) (width 0.2)"
           " (layer \"F.Cu\") (net \"D+\") (uuid inner))\n");
    mt_plane("GND", "In1.Cu", most, NULL, 0U);
    CHECK(mt_open(), "open with small arcs");
    expect_near(item, tight, tight, __LINE__);
    CHECK(mt_judge(item)->measured.examined == 9U, "the outer arc of 4.24 mm");
}

/* ---- The width -------------------------------------------------------------------------- */

static void width_board(int32_t middle, bool near)
{
    ends();
    mt_track("F.Cu", at_um(10800, 20000), at_um(20000, 20000), 350 * UM, "SIG");
    mt_track("F.Cu", at_um(20000, 20000), at_um(30000, 20000), middle, "SIG");
    mt_track("F.Cu", at_um(30000, 20000), at_um(49200, 20000), 350 * UM, "SIG");
    if (near) {
        mt_track("F.Cu", at_um(20000, 20400), at_um(30000, 20400), 200 * UM, "OTHER");
    }
}

/* Set the width of the only track in the fix. */
static bool fix_has_width(uint32_t item, const char *width)
{
    return (bool)(strstr(mt_fix(item), "set_width") != NULL && strstr(mt_fix(item), width) != NULL);
}

static void test_width(void)
{
    mt_board();
    width_board(200 * UM, false);
    CHECK(mt_open(), "open");
    const uint32_t item = mt_obligation(CP_OBL_IMPEDANCE_TRACE_WIDTH, "S:=SIG", 310 * UM, 420 * UM);
    mt_expect(item, CP_OBL_FAIL, 200 * UM, 0);
    CHECK(mt_judge(item)->measured.high == 350 * UM, "the widest track");
    CHECK(mt_judge(item)->measured.examined == 3U, "three tracks");
    CHECK(mt_place_near(item, at_um(20000, 20000), 0), "the narrow track");
    CHECK(mt_note_has(item, "The narrowest track is 0.2 mm wide, and the widest one is 0.35 mm."),
          "the note");
    CHECK(fix_has_width(item, "\"width_nm\":350000"), "the fix");
    CHECK(mt_predicted(item) == 350 * UM, "the prediction");
    mt_again();
    width_board(350 * UM, false);
    CHECK(mt_open(), "open with the fix");
    mt_expect(item, CP_OBL_PASS, 350 * UM, 0);
    CHECK(mt_note_has(item, "All tracks are 0.35 mm wide."), "the note after the fix");
    mt_again();
    width_board(200 * UM, true);
    CHECK(mt_open(), "open with another trace 0.2 mm beside it");
    mt_expect(item, CP_OBL_FAIL, 200 * UM, 0);
    CHECK(strcmp(mt_fix(item), "") == 0, "no space for a wider track");
    mt_again();
    width_board(200 * UM, false);
    mt_track("F.Cu", at_um(30000, 20000), at_um(31000, 20000), 250 * UM, "SIG");
    CHECK(mt_open(), "open with two narrow tracks");
    CHECK(fix_has_width(item, "\"width_nm\":350000},{"), "the fix has two edits");
    CHECK(mt_predicted(item) == 350 * UM, "the prediction for both");
    mt_again();
    width_board(200 * UM, false);
    for (int32_t i = 0; i < CP_MEASURE_EDITS; ++i) {
        mt_track("F.Cu", at_um(30000 + i * 1000, 20000), at_um(31000 + i * 1000, 20000),
                 250 * UM, "SIG");
    }
    CHECK(mt_open(), "open with too many narrow tracks for one fix");
    CHECK(strcmp(mt_fix(item), "") == 0, "a new route is better");
    mt_again();
    width_board(500 * UM, true);
    CHECK(mt_open(), "open with a track that is too wide");
    CHECK(mt_judge(item)->state == CP_OBL_FAIL, "too wide");
    CHECK(fix_has_width(item, "\"width_nm\":350000") && mt_predicted(item) == 350 * UM,
          "a narrower track needs no space");
}

/* The prediction is for the end of the range that was outside. */
static void test_width_prediction(void)
{
    static const int32_t middle[2] = {200 * UM, 500 * UM};
    const int32_t after[2] = {330 * UM, 400 * UM};
    mt_board();
    for (int i = 0; i < 3; ++i) {
        mt_again();
        ends();
        mt_track("F.Cu", at_um(10800, 20000), at_um(20000, 20000), 330 * UM, "SIG");
        if (i < 2) {
            mt_track("F.Cu", at_um(20000, 20000), at_um(30000, 20000), middle[i], "SIG");
        } else {
            mt_add("(segment (start 20 20) (end 30 20) (width 0.2) (layer \"F.Cu\")"
                   " (net \"SIG\") (locked yes) (uuid fixed))\n");
        }
        mt_track("F.Cu", at_um(30000, 20000), at_um(49200, 20000), 400 * UM, "SIG");
        CHECK(mt_open(), "open");
        const uint32_t item = mt_obligation(CP_OBL_IMPEDANCE_TRACE_WIDTH, "S:=SIG", 310 * UM,
                                            420 * UM);
        CHECK(mt_judge(item)->state == CP_OBL_FAIL, "one track is outside");
        CHECK(i < 2 ? (bool)(fix_has_width(item, "\"width_nm\":330000")
                             && mt_predicted(item) == after[i])
                    : (bool)(strcmp(mt_fix(item), "") == 0), "the prediction, or a locked track");
    }
}

/* What the width does not know. */
static void test_width_limits(void)
{
    mt_board();
    ends();
    mt_track("F.Cu", at_um(10800, 20000), at_um(49200, 20000), 200 * UM, "SIG");
    mt_two_pads("R3", "10k", (CpBoardPoint){10 * MM, 40 * MM}, 0, "NC", "NC2");
    CHECK(mt_open(), "open");
    const uint32_t item = mt_obligation(CP_OBL_IMPEDANCE_TRACE_WIDTH, "S:=SIG", 310 * UM, 420 * UM);
    mt_expect(item, CP_OBL_FAIL, 200 * UM, 0);
    CHECK(strcmp(mt_fix(item), "") == 0, "no track has the correct width");
    const uint32_t none = mt_obligation(CP_OBL_IMPEDANCE_TRACE_WIDTH, "S:=NC", 310 * UM, 420 * UM);
    CHECK(mt_judge(none)->reason == CP_OBL_REASON_NOTHING_EXAMINED, "a net without a track");
    const uint32_t gone = mt_obligation(CP_OBL_IMPEDANCE_SINGLE, "S:=GONE", 45 * OHM, 55 * OHM);
    CHECK(mt_judge(gone)->reason == CP_OBL_REASON_OBJECT_MISSING, "a net that is not there");
}

void test_measure_impedance(void)
{
    test_outer();
    test_two_layers();
    test_ground_beside();
    test_ground_without_via();
    test_other_trace();
    test_two_subjects();
    test_closing_side();
    test_mask();
    test_short_copper();
    test_inner();
    test_broken_plane();
    test_openings();
    test_no_plane();
    test_between();
    test_edges();
    test_close_copper();
    test_model_range();
    test_not_known();
    test_stackup();
    test_thick_layers();
    test_arc_and_pad();
    test_pair();
    test_pair_widths();
    test_pitch();
    test_no_pair();
    test_series();
    test_pair_arcs();
    test_width();
    test_width_prediction();
    test_width_limits();
}
