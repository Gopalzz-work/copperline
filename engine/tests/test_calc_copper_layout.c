/* Tests for the current in copper with gaps and tolerances, for a narrowed pour
 * (O4), and for nets that must give NOT CHECKED. */
#include <math.h>
#include <stdio.h>
#include "test_calc_copper_drawing.h"

static CpCopperAnswer answer;
/* A coarse solution keeps the test short. */
static const double target = 0.04;

static CpCopperShape track(uint8_t layer, const double ends[4], double width) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpCopperShape shape = {CP_COPPER_TRACK, layer, place(ends[0], ends[1]),
                                 place(ends[2], ends[3]), (int32_t)lround(width * 1e6), 0U, 0U};
    return shape;
}

/* A slit of 20 um divides the copper: the slit is an edge, not a line of the
 * outline that occurs two times. */
static void test_open(void)
{
    clear_drawing(0.0);
    add_shape(box(0U, 0.0, 0.0, 5.0, 1.0));
    add_shape(box(0U, 5.02, 0.0, 12.0, 1.0));
    add_pad(box(0U, 0.0, 0.0, 1.0, 1.0), 0U, 0U);
    add_pad(box(0U, 11.0, 0.0, 12.0, 1.0), 0U, 1U);
    add_terminal(0.0);
    add_terminal(1.0);
    CpCopperNet net = make_net(1U, target);
    net.window_nm = 500000;
    solve_copper(&net, &answer);
    check((bool)(refused(&answer.drop[1], CP_CALC_REASON_INVALID_INPUT)
                 && answer.open_terminal == 1U), "open copper is not checked");
    check(!answer.density_guide.found, "open: no guide for the density");
    /* A track over the slit closes it. */
    const double ends[4] = {4.0, 0.5, 6.0, 0.5};
    add_shape(track(0U, ends, 0.5));
    net.drawing.shape_count = drawing.shape_count;
    solve_copper(&net, &answer);
    check((bool)(answer.drop[1].state == CP_CALC_CALCULATED
                 && answer.drop[1].low > 10.0e-3
                 && answer.drop[1].high < 11.0e-3), "a track closes the slit");
}

/* The range must also contain the answer when the inputs have a tolerance. */
static void test_tolerance(void)
{
    clear_drawing(0.0);
    add_shape(box(0U, 0.0, 0.0, 12.0, 1.0));
    add_pad(box(0U, 0.0, 0.0, 1.0, 1.0), 0U, 0U);
    add_pad(box(0U, 11.0, 0.0, 12.0, 1.0), 0U, 1U);
    add_terminal(0.0);
    add_terminal(1.0);
    CpCopperNet net = make_net(1U, target);
    drawing.sheets[0].thickness = range(0.9 * 17.241e-6, 1.1 * 17.241e-6);
    net.temperature = range(20.0, 60.0);
    net.edge = range(0.0, 25e-6);
    net.window_nm = 500000;
    solve_copper(&net, &answer);
    const double low = 10.0e-3 / 1.1 / 1.05;
    const double high = 10.0e-3 / 0.9 / 0.95 * (1.0 + 0.00393 * 40.0) * 1.005;
    check((bool)(contains(&answer.drop[1], low) && contains(&answer.drop[1], high)),
          "tolerances are in the range");
    check((bool)(answer.drop[1].low > 0.95 * low && answer.drop[1].high < 1.05 * high),
          "the range is not much larger than the tolerances");
}

/* O4: a pour of 10 mm with a neck of 1 mm at x = 20 to 22 mm. */
static void draw_pour(bool neck)
{
    static const double points[12][2] = {
        {0.0, 0.0}, {20.0, 0.0}, {20.0, 4.5}, {22.0, 4.5}, {22.0, 0.0}, {40.0, 0.0},
        {40.0, 10.0}, {22.0, 10.0}, {22.0, 5.5}, {20.0, 5.5}, {20.0, 10.0}, {0.0, 10.0}
    };
    clear_drawing(0.0);
    add_shape(neck ? polygon(0U, points, 12U) : box(0U, 0.0, 0.0, 40.0, 10.0));
    add_pad(box(0U, 0.0, 0.0, 2.0, 10.0), 0U, 0U);
    add_pad(box(0U, 38.0, 0.0, 40.0, 10.0), 0U, 1U);
    add_terminal(0.0);
    add_terminal(5.0);
}

static void test_narrow_pour(void)
{
    /* 5 A in 10 mm * 35 um is 14 A/mm2, and in 1 mm * 35 um 143 A/mm2. */
    for (int neck = 0; neck < 2; ++neck) {
        draw_pour((bool)(neck != 0));
        CpCopperNet net = make_net(1U, target);
        drawing.sheets[0].thickness = exactly(35e-6);
        net.window_nm = 500000;
        solve_copper(&net, &answer);
        const CpSheetGuide *guide = &answer.density_guide;
        check(can_guide(guide, neck == 0 ? 5.0 / (10e-3 * 35e-6) : 5.0 / (1e-3 * 35e-6)),
              "O4: density in the pour");
        check((bool)(neck == 0 || (guide->at.x > 19500000 && guide->at.x < 22500000
                                   && guide->at.y > 4000000 && guide->at.y < 6000000)),
              "O4: the highest density is at the neck");
    }
}

/* Each input that is not there gives NOT CHECKED with its name. */
static void test_net_inputs(void)
{
    draw_pour(false);
    const CpCopperNet good = make_net(1U, target);
    CpCopperNet net = good;
    net.temperature.given = false;
    solve_copper(&net, &answer);
    check(refused(&answer.drop[1], CP_CALC_REASON_MISSING_INPUT), "net: temperature");
    net = good;
    net.edge.given = false;
    solve_copper(&net, &answer);
    check(refused(&answer.power, CP_CALC_REASON_MISSING_INPUT), "net: edge tolerance");
    net = good;
    drawing.sheets[0].thickness.given = false;
    solve_copper(&net, &answer);
    check(refused(&answer.power, CP_CALC_REASON_MISSING_INPUT), "net: copper thickness");
    drawing.sheets[0].thickness = exactly(35e-3);
    solve_copper(&net, &answer);
    check((bool)(refused(&answer.power, CP_CALC_REASON_OUTSIDE_MODEL_RANGE)
                 && answer.power.given == 35e-3), "net: 35 mm of copper");
    drawing.sheets[0].thickness = exactly(35e-6);
    drawing.terminals[1].given = false;
    solve_copper(&net, &answer);
    check(refused(&answer.drop[1], CP_CALC_REASON_MISSING_INPUT), "net: current");
    drawing.terminals[1].given = true;
    drawing.terminals[1].current = 0.0;
    solve_copper(&net, &answer);
    check(refused(&answer.power, CP_CALC_REASON_NOTHING_EXAMINED), "net: no current");
    drawing.terminals[1].current = (double)INFINITY;
    solve_copper(&net, &answer);
    check(refused(&answer.power, CP_CALC_REASON_INVALID_INPUT), "net: endless current");
    drawing.terminals[1].current = 5.0;
    drawing.terminals[1].reference = true;
    solve_copper(&net, &answer);
    check(refused(&answer.power, CP_CALC_REASON_INVALID_INPUT), "net: two references");
    drawing.terminals[1].reference = false;
    net.edge = range(-1e-6, 1e-6);
    solve_copper(&net, &answer);
    check(refused(&answer.power, CP_CALC_REASON_INVALID_INPUT), "net: negative tolerance");
    net.edge = exactly(2e-3);
    solve_copper(&net, &answer);
    check(refused(&answer.power, CP_CALC_REASON_OUTSIDE_MODEL_RANGE), "net: tolerance of 2 mm");
    net = good;
    net.terminal_count = 1U;
    solve_copper(&net, &answer);
    check(refused(&answer.power, CP_CALC_REASON_NOTHING_EXAMINED), "net: one terminal");
}

/* With an edge tolerance of 25 um, a track of 40 um can be away. */
static void test_thin_track(void)
{
    const double ends[4] = {1.5, 1.0, 4.5, 1.0};
    clear_drawing(0.0);
    add_shape(box(0U, 0.0, 0.0, 2.0, 2.0));
    add_shape(box(0U, 4.0, 0.0, 6.0, 2.0));
    add_shape(track(0U, ends, 0.04));
    add_pad(box(0U, 0.0, 0.0, 1.0, 2.0), 0U, 0U);
    add_pad(box(0U, 5.0, 0.0, 6.0, 2.0), 0U, 1U);
    add_terminal(0.0);
    add_terminal(0.1);
    CpCopperNet net = make_net(1U, 0.2);
    drawing.sheets[0].distance.given = false; /* No hole needs it. */
    solve_copper(&net, &answer);
    check((bool)(contains(&answer.drop[1], 5.1e-3) && contains(&answer.drop[1], 5.2e-3)),
          "thin track: about 51 squares");
    net.edge = exactly(25e-6);
    solve_copper(&net, &answer);
    check((bool)(refused(&answer.drop[1], CP_CALC_REASON_NOT_CONVERGED)
                 && answer.open_terminal == 1U && answer.sheet.rounds < 20U),
          "thin track: it can be away");
}

static void test_net_shapes(void)
{
    draw_pour(false);
    const CpCopperNet good = make_net(1U, target);
    CpCopperNet net = good;
    net.drawing.shape_count = 0U;
    solve_copper(&net, &answer);
    check(refused(&answer.power, CP_CALC_REASON_NOTHING_EXAMINED), "net: no copper");
    net = good;
    net.contacts = NULL;
    solve_copper(&net, &answer);
    check(refused(&answer.power, CP_CALC_REASON_INVALID_INPUT), "net: no contacts");
    net = good;
    net.window_nm = 10;
    solve_copper(&net, &answer);
    check(refused(&answer.power, CP_CALC_REASON_INVALID_INPUT), "net: window of 10 nm");
    net = good;
    drawing.shapes[0].point_count = 2U;
    solve_copper(&net, &answer);
    check(refused(&answer.power, CP_CALC_REASON_INVALID_INPUT), "net: polygon of 2 points");
    drawing.shapes[0].point_count = 4U;
    add_hole(5.0, 5.0, 0.3, 0U, range(18e-6, 25e-6));
    net.contact_count = drawing.contact_count;
    drawing.contacts[2].plating.given = false;
    solve_copper(&net, &answer);
    check(refused(&answer.power, CP_CALC_REASON_MISSING_INPUT), "net: hole plating");
    drawing.contacts[2].plating = exactly(1e-3);
    solve_copper(&net, &answer);
    check(refused(&answer.power, CP_CALC_REASON_OUTSIDE_MODEL_RANGE), "net: 1 mm of plating");
    drawing.contacts[2].plating = exactly(20e-6);
    drawing.contacts[2].bottom = 1U;
    solve_copper(&net, &answer);
    check(refused(&answer.power, CP_CALC_REASON_INVALID_INPUT), "net: hole to no layer");
    solve_copper(NULL, &answer);
    check(refused(&answer.power, CP_CALC_REASON_NOTHING_EXAMINED), "no net");
    solve_copper(&good, NULL);
}

int main(void)
{
    test_open();
    test_tolerance();
    test_narrow_pour();
    test_net_inputs();
    test_thin_track();
    test_net_shapes();
    if (failures > 0) {
        printf("%d calc_copper_layout checks failed\n", failures);
        return 1;
    }
    printf("calc_copper_layout tests passed\n");
    return 0;
}
