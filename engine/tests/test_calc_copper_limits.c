/* Tests at the limits of the current solver: a long track, holes of different sizes, few
 * places for the losses, and inputs that must give NOT CHECKED. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "test_calc_copper_drawing.h"

enum { MAX_LOSSES = 4096 };

static CpCopperAnswer answer;
static CpSheetPatch losses[MAX_LOSSES];
static const double target = 0.04;

/* Two squares of 2 mm with a neck of 1.2 mm between them. */
static CpCopperNet draw_neck(double width, double current) // NOLINT(bugprone-easily-swappable-parameters)
{
    clear_drawing(0.0);
    add_shape(box(0U, 0.0, 0.0, 2.0, 2.0));
    add_shape(box(0U, 3.2, 0.0, 5.2, 2.0));
    add_shape(box(0U, 1.5, 1.0 - 0.5 * width, 3.7, 1.0 + 0.5 * width));
    add_pad(box(0U, 0.0, 0.0, 1.0, 2.0), 0U, 0U);
    add_pad(box(0U, 4.2, 0.0, 5.2, 2.0), 0U, 1U);
    add_terminal(0.0);
    add_terminal(current);
    CpCopperNet net = make_net(1U, 0.3);
    drawing.sheets[0].thickness = exactly(35e-6);
    net.window_nm = 500000;
    return net;
}

/* A track of 8 mm and 0.1 mm between two squares: 80 squares. The voltage
 * drop times the thickness must be the same for each thickness. */
static void test_long_track(void)
{
    static const double thickness[] = {17.241e-6, 35e-6};
    double products[2] = {0.0, 0.0};
    for (size_t i = 0U; i < sizeof thickness / sizeof thickness[0]; ++i) {
        clear_drawing(0.0);
        add_shape(box(0U, 0.0, 0.0, 10.0, 10.0));
        add_shape(box(0U, 18.0, 0.0, 28.0, 10.0));
        add_shape(box(0U, 9.0, 4.95, 19.0, 5.05));
        add_pad(box(0U, 3.0, 4.0, 7.0, 6.0), 0U, 0U);
        add_pad(box(0U, 4.0, 3.0, 6.0, 7.0), 0U, 0U);
        add_pad(box(0U, 21.0, 3.0, 25.0, 7.0), 0U, 1U);
        add_terminal(0.0);
        add_terminal(0.1);
        const CpCopperNet net = make_net(1U, 0.4);
        drawing.sheets[0].thickness = exactly(thickness[i]);
        cp_copper_solve(&work, &net, &answer);
        const double low = answer.sheet.power[CP_SHEET_BEST] * thickness[i];
        const double high = answer.sheet.power[CP_SHEET_WORST] * thickness[i];
        products[0] = i == 0U ? low : products[0];
        products[1] = i == 0U ? high : products[1];
        check((bool)(answer.power.state == CP_CALC_CALCULATED && low < high
                     && fabs(low - products[0]) < 1e-6 * low
                     && fabs(high - products[1]) < 1e-6 * high), "long track: thickness");
    }
}

/* Two equal holes on the two sides of the axis of a turned drawing: each one has half of the
 * current. The squares are not symmetric to this axis. */
static void test_equal_holes(void)
{
    static const double turns[4] = {0.0, 0.37, 0.74, 1.23};
    for (uint32_t i = 0U; i < 4U; ++i) {
        const double low = 0.137 * (double)(i + 1U);
        const double middle = low + 1.5;
        clear_drawing(turns[i]);
        add_shape(box(0U, 0.0, low, 7.0, low + 3.0));
        add_shape(box(1U, 5.8, low, 12.0, low + 3.0));
        add_pad(box(0U, 0.1, low + 0.1, 0.6, low + 2.9), 0U, 0U);
        add_pad(box(1U, 11.4, low + 0.1, 11.9, low + 2.9), 1U, 1U);
        add_hole(6.4, middle - 0.9, 0.2, 1U, exactly(25e-6));
        add_hole(6.4, middle + 0.9, 0.2, 1U, exactly(25e-6));
        add_terminal(0.0);
        add_terminal(4.0);
        CpCopperNet net = make_net(2U, i == 1U ? 0.02 : 0.2);
        net.edge = exactly(10e-6);
        net.window_nm = 200000;
        net.max_cells = 12000U;
        cp_copper_solve(&work, &net, &answer);
        check((bool)(contains(&answer.hole_current, 2.0)
                     && answer.hole_current.high < 1.05 * answer.hole_current.low),
              "holes: two equal ones");
    }
}

/* Each model that has the resistivity states how it depends on the temperature. */
static void test_temperature_law(void)
{
    static const char law[] = "0.00393 for each K from 20 degC";
    CpCopperTrace trace = {0};
    CpCalcResult ohm;
    cp_copper_trace(&ohm, &trace);
    CpCopperNet net = {0};
    for (int i = 0; i < 2; ++i) {
        net.heats = (bool)(i == 1);
        cp_copper_start(&net, &answer);
        check((bool)(strstr(answer.drop[1].model->source, law) != NULL
                     && strstr(answer.power.model->source, law) != NULL
                     && strstr(answer.density.model->source, law) != NULL
                     && strstr(answer.hole_density.model->source, law) != NULL
                     && strstr(ohm.model->source, law) != NULL), "models: temperature");
    }
}

/* A hole of 1 mm with 2 A, and one of 0.2 mm with 1 A. */
static void test_hole_sizes(void)
{
    clear_drawing(0.0);
    add_shape(box(1U, 0.0, 0.0, 12.0, 4.0));
    add_shape(box(0U, 1.0, 0.0, 4.0, 4.0));
    add_shape(box(0U, 8.0, 0.0, 11.0, 4.0));
    add_pad(box(1U, 5.0, 0.0, 7.0, 4.0), 1U, 0U);
    add_pad(box(0U, 1.0, 0.0, 1.5, 4.0), 0U, 1U);
    add_pad(box(0U, 10.5, 0.0, 11.0, 4.0), 0U, 2U);
    add_hole(3.0, 2.0, 1.0, 1U, exactly(20e-6));
    add_hole(9.0, 2.0, 0.2, 1U, exactly(20e-6));
    add_terminal(0.0);
    add_terminal(2.0);
    add_terminal(1.0);
    const CpCopperNet net = make_net(2U, target);
    cp_copper_solve(&work, &net, &answer);
    printf("holes: contact %u with %.3f to %.3f A, %.1f to %.1f A/mm2\n", (unsigned)answer.hole,
           answer.hole_current.low, answer.hole_current.high, 1e-6 * answer.hole_density.low,
           1e-6 * answer.hole_density.high);
    check((bool)(answer.hole == 4U && contains(&answer.hole_current, 1.0)
                 && contains(&answer.hole_density, 1.0 / (test_pi * 0.18e-3 * 0.02e-3))),
          "holes: the small one has the highest density");
}

/* The list of losses has all of the power, also when it is short. */
static void test_loss_room(void)
{
    static const uint32_t rooms[] = {1U, 2U, 3U, 5U, 100U, (uint32_t)MAX_LOSSES};
    for (size_t i = 0U; i < sizeof rooms / sizeof rooms[0]; ++i) {
        CpCopperNet net = draw_neck(0.5, 1.0);
        double sum = 0.0;
        net.losses = losses;
        net.loss_capacity = rooms[i];
        cp_copper_solve(&work, &net, &answer);
        for (uint32_t k = 0U; k < answer.sheet.loss_count && k < rooms[i]; ++k) {
            sum += losses[k].flow;
        }
        check((bool)(answer.power.state == CP_CALC_CALCULATED
                     && answer.sheet.loss_count <= rooms[i]
                     && fabs(sum - answer.power.value) < 1e-5 * answer.power.value),
              "losses: all of the power");
    }
}

/* A result names the input that is missing, not one that follows from it. */
static void test_reasons(void)
{
    CpCopperNet net = draw_neck(0.5, 1.0);
    drawing.sheets[0].thickness = range(0.0, 0.0);
    drawing.sheets[0].thickness.given = false;
    cp_copper_solve(&work, &net, &answer);
    check((bool)(refused(&answer.density, CP_CALC_REASON_MISSING_INPUT)
                 && answer.density.subject != NULL && answer.power.subject != NULL
                 && strcmp(answer.density.subject, answer.power.subject) == 0),
          "density: the thickness is missing");
    net = draw_neck(0.5, 1e-200);
    cp_copper_solve(&work, &net, &answer);
    check((bool)(refused(&answer.power, CP_CALC_REASON_OUTSIDE_MODEL_RANGE)
                 && refused(&answer.drop[1], CP_CALC_REASON_OUTSIDE_MODEL_RANGE)
                 && answer.power.given == 1e-200), "a current of 1e-200 A");
    net = draw_neck(0.5, -1e9);
    cp_copper_solve(&work, &net, &answer);
    check(refused(&answer.power, CP_CALC_REASON_OUTSIDE_MODEL_RANGE), "a current of 1e9 A");
}

/* A window or a target that is not usable has its own name in each result. */
static void test_window_name(void)
{
    static const int32_t windows[4] = {0, 500, -1, INT32_MAX};
    for (size_t i = 0U; i < 4U; ++i) {
        const CpCalcReason reason = i == 0U ? CP_CALC_REASON_MISSING_INPUT
                                            : CP_CALC_REASON_INVALID_INPUT;
        CpCopperNet net = draw_neck(0.5, 1.0);
        net.window_nm = windows[i];
        cp_copper_solve(&work, &net, &answer);
        check((bool)(refused(&answer.power, reason) && refused(&answer.drop[1], reason)
                     && refused(&answer.density, reason)
                     && strcmp(answer.power.subject, "density window") == 0
                     && strcmp(answer.drop[1].subject, "density window") == 0
                     && strcmp(answer.density.subject, "density window") == 0),
              "the density window is named");
    }
    CpCopperNet net = draw_neck(0.5, 1.0);
    net.target = (double)INFINITY;
    cp_copper_solve(&work, &net, &answer);
    check((bool)(refused(&answer.power, CP_CALC_REASON_INVALID_INPUT)
                 && strstr(answer.power.subject, "target") != NULL), "the target is named");
}

/* Copper or a pad that the solver cannot use must not be ignored. */
static void test_ignored(void)
{
    CpCopperNet net = draw_neck(0.5, 1.0);
    add_shape(box(1U, 0.0, 0.0, 6.0, 2.0));
    net.drawing.shape_count = drawing.shape_count;
    net.drawing.point_count = drawing.point_count;
    cp_copper_solve(&work, &net, &answer);
    check(refused(&answer.power, CP_CALC_REASON_INVALID_INPUT), "copper on a layer without data");
    drawing.shapes[3].layer = (uint8_t)CP_COPPER_BOARD_LAYER;
    cp_copper_solve(&work, &net, &answer);
    check(answer.power.state == CP_CALC_CALCULATED, "the outline of the board has no current");
    net = draw_neck(0.5, 1.0);
    add_pad(box(0U, 20.0, 0.0, 21.0, 1.0), 0U, 1U);
    net.contact_count = drawing.contact_count;
    net.drawing.point_count = drawing.point_count;
    cp_copper_solve(&work, &net, &answer);
    check((bool)(refused(&answer.power, CP_CALC_REASON_INVALID_INPUT)
                 && answer.open_terminal == 1U), "a second pad without copper");
    /* A hole that touches no copper. */
    net = draw_neck(0.5, 1.0);
    add_hole(20.0, 1.0, 0.3, 0U, exactly(25e-6));
    net.contact_count = drawing.contact_count;
    cp_copper_solve(&work, &net, &answer);
    check((bool)(refused(&answer.power, CP_CALC_REASON_INVALID_INPUT)
                 && strcmp(answer.power.subject, "hole without copper") == 0), "a hole beside");
    drawing.contacts[net.contact_count - 1U].area.start.x = 1500000;
    cp_copper_solve(&work, &net, &answer);
    check(answer.power.state == CP_CALC_CALCULATED, "a hole in the copper");
}

/* The current of the reference can be given. Then it must be the sum. */
static void test_sum(void)
{
    const CpCopperNet net = draw_neck(0.5, 1.0);
    drawing.terminals[0].given = true;
    drawing.terminals[0].current = -1.0;
    cp_copper_solve(&work, &net, &answer);
    check(answer.power.state == CP_CALC_CALCULATED, "sum of the currents: 0");
    drawing.terminals[0].current = -3.0;
    cp_copper_solve(&work, &net, &answer);
    check((bool)(refused(&answer.power, CP_CALC_REASON_INVALID_INPUT)
                 && strcmp(answer.power.subject, "sum of the currents") == 0),
          "sum of the currents: 2 A have no terminal");
    drawing.terminals[0].current = (double)NAN;
    cp_copper_solve(&work, &net, &answer);
    check(refused(&answer.power, CP_CALC_REASON_INVALID_INPUT), "sum of the currents: no number");
    drawing.terminals[0].given = false;
    cp_copper_solve(&work, &net, &answer);
    check(answer.power.state == CP_CALC_CALCULATED, "sum of the currents: not given");
    cp_copper_start(&net, NULL);
    check(cp_copper_edge_nm(NULL) == 0, "no edge tolerance");
}

/* Heat of 1 W in a square between four pads at the ground. Its power is 0.035144
 * W2 divided by the sheet conductance. The first squares fit into it exactly:
 * two of them have a side of 2^20 nm. */
static void test_square_between_pads(void)
{
    static const double unit = 1.048576;
    static const double pads[4][4] = {
        {2.0, 2.0, 4.0, 3.0}, {2.0, 3.0, 3.0, 3.5}, {3.5, 3.0, 4.0, 3.5}, {2.0, 3.5, 4.0, 4.5}
    };
    static const CpSheetLayer layer = {
        {999.0, 999.0}, {1.0, 1.0}, {0.0, 0.0}, {0.0, 0.0}, {0.0, 0.0}
    };
    static const CpSheetTerminal ground = {0.0, true};
    static const CpSheetPatch heat = {{3 << 20, 3 << 20}, 1 << 19, 0U, 1.0};
    static CpSheetContact contacts[4];
    CpSheetProblem problem = {0};
    CpSheetResult result;
    clear_drawing(0.0);
    add_shape(box((uint8_t)CP_COPPER_BOARD_LAYER, 0.0, 0.0, 8.0 * unit, 8.0 * unit));
    add_shape(box(0U, 0.0, 0.0, 8.0 * unit, 8.0 * unit));
    for (size_t i = 0U; i < 4U; ++i) {
        contacts[i].area = box(0U, unit * pads[i][0], unit * pads[i][1], unit * pads[i][2],
                               unit * pads[i][3]);
    }
    problem.drawing.shapes = drawing.shapes;
    problem.drawing.shape_count = drawing.shape_count;
    problem.drawing.points = drawing.points;
    problem.drawing.point_count = drawing.point_count;
    problem.layers = &layer;
    problem.layer_count = 1U;
    problem.contacts = contacts;
    problem.contact_count = 4U;
    problem.terminals = &ground;
    problem.terminal_count = 1U;
    problem.patches = &heat;
    problem.patch_count = 1U;
    problem.board = true;
    problem.window_nm = 1 << 20;
    problem.target = 1e3; /* Stop at the first squares. */
    problem.max_cells = (uint32_t)CP_TREE_MAX_CELLS;
    cp_sheet_solve(&work, &problem, &result);
    check((bool)(result.status == CP_SHEET_SOLVED && result.power[CP_SHEET_BEST] < 3.5144e-5
                 && result.power[CP_SHEET_WORST] > 3.5144e-5),
          "heat between four pads");
}

/* The rounding of each potential depends on the highest one, also if its own value is 0. A
 * strip fits into the first squares exactly, so its range has only the rounding. */
static void test_rounding(void)
{
    static const double unit = 1.048576;
    clear_drawing(0.0);
    add_shape(box(0U, 0.0, 0.0, 8.0 * unit, 8.0 * unit));
    add_pad(box(0U, 0.0, 0.0, 0.5 * unit, 8.0 * unit), 0U, 0U);
    add_pad(box(0U, 3.5 * unit, 0.0, 4.5 * unit, 8.0 * unit), 0U, 1U);
    add_pad(box(0U, 7.5 * unit, 0.0, 8.0 * unit, 8.0 * unit), 0U, 2U);
    add_terminal(0.0);
    add_terminal(2.0);
    add_terminal(-1.0);
    CpCopperNet net = make_net(1U, 0.3);
    net.window_nm = 1 << 20;
    cp_copper_solve(&work, &net, &answer);
    const CpCalcResult *zero = &answer.drop[2];
    printf("rounding: %.3e to %.3e V beside %.3e V\n", zero->low, zero->high,
           answer.drop[1].value);
    check((bool)(contains(zero, 0.0) && contains(&answer.drop[1], 3.0 / 8.0 * 1e-3)
                 && zero->high - zero->low >= 1.9e-6 * answer.drop[1].value),
          "a potential of 0 has the rounding of the highest one");
}

int main(void)
{
    test_long_track();
    test_equal_holes();
    test_temperature_law();
    test_hole_sizes();
    test_loss_room();
    test_reasons();
    test_window_name();
    test_ignored();
    test_sum();
    test_square_between_pads();
    test_rounding();
    if (failures > 0) {
        printf("%d calc_copper_limits checks failed\n", failures);
        return 1;
    }
    printf("calc_copper_limits tests passed\n");
    return 0;
}
