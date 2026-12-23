/* Tests at the limits of the current solver: copper that is narrower than the
 * window, holes of different sizes, few places for the losses, and inputs that
 * must give NOT CHECKED. */
#include "test_calc_copper.h"

enum { MAX_LOSSES = 4096 };

static CpCopperAnswer answer;
static CpSheetPatch losses[MAX_LOSSES];
static const double target = 0.04;

/* Two squares of 2 mm with a neck of 1.2 mm between them. */
static CpCopperNet draw_neck(double width, double turn, double current) // NOLINT(bugprone-easily-swappable-parameters)
{
    clear_drawing(turn);
    add_shape(box(0U, 0.0, 0.0, 2.0, 2.0));
    add_shape(box(0U, 3.2, 0.0, 5.2, 2.0));
    add_shape(box(0U, 1.5, 1.0 - 0.5 * width, 3.7, 1.0 + 0.5 * width));
    add_pad(box(0U, 0.0, 0.0, 1.0, 2.0), 0U, 0U);
    add_pad(box(0U, 4.2, 0.0, 5.2, 2.0), 0U, 1U);
    add_terminal(0.0);
    add_terminal(current);
    CpCopperNet net = make_net(1U, 0.2);
    drawing.sheets[0].thickness = exactly(35e-6);
    net.window_nm = 500000;
    return net;
}

/* The mean is over the copper in the window, also when that is little. */
static void test_narrow_copper(void)
{
    static const double parts[] = {4.0, 8.0, 10.0, 20.0};
    for (size_t i = 0U; i < 2U * (sizeof parts / sizeof parts[0]); ++i) {
        const double width = 0.5 / parts[i / 2U];
        const CpCopperNet net = draw_neck(width, i % 2U == 0U ? 0.0 : 0.4, 0.06);
        cp_copper_solve(&work, &net, &answer);
        const double density = 0.06 / (width * 1e-3 * 35e-6);
        printf("neck of %.4f mm: %.1f A/mm2, calculated %.1f to %.1f\n", width, 1e-6 * density,
               1e-6 * answer.density.low, 1e-6 * answer.density.high);
        check((bool)(contains(&answer.density, density)
                     && answer.density.high < 1.6 * density
                     && answer.density.low > 0.6 * density), "narrow copper: density");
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
        CpCopperNet net = draw_neck(0.5, 0.0, 1.0);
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
    CpCopperNet net = draw_neck(0.5, 0.0, 1.0);
    drawing.sheets[0].thickness = range(0.0, 0.0);
    drawing.sheets[0].thickness.given = false;
    cp_copper_solve(&work, &net, &answer);
    check((bool)(refused(&answer.density, CP_CALC_REASON_MISSING_INPUT)
                 && answer.density.subject != NULL
                 && answer.density.subject == answer.power.subject),
          "density: the thickness is missing");
    net = draw_neck(0.5, 0.0, 1e-200);
    cp_copper_solve(&work, &net, &answer);
    check((bool)(refused(&answer.power, CP_CALC_REASON_OUTSIDE_MODEL_RANGE)
                 && refused(&answer.drop[1], CP_CALC_REASON_OUTSIDE_MODEL_RANGE)
                 && answer.power.given == 1e-200), "a current of 1e-200 A");
    net = draw_neck(0.5, 0.0, -1e9);
    cp_copper_solve(&work, &net, &answer);
    check(refused(&answer.power, CP_CALC_REASON_OUTSIDE_MODEL_RANGE), "a current of 1e9 A");
}

/* Copper or a pad that the solver cannot use must not be ignored. */
static void test_ignored(void)
{
    CpCopperNet net = draw_neck(0.5, 0.0, 1.0);
    add_shape(box(1U, 0.0, 0.0, 6.0, 2.0));
    net.drawing.shape_count = drawing.shape_count;
    net.drawing.point_count = drawing.point_count;
    cp_copper_solve(&work, &net, &answer);
    check(refused(&answer.power, CP_CALC_REASON_INVALID_INPUT), "copper on a layer without data");
    drawing.shapes[3].layer = (uint8_t)CP_COPPER_BOARD_LAYER;
    cp_copper_solve(&work, &net, &answer);
    check(answer.power.state == CP_CALC_CALCULATED, "the outline of the board has no current");
    net = draw_neck(0.5, 0.0, 1.0);
    add_pad(box(0U, 20.0, 0.0, 21.0, 1.0), 0U, 1U);
    net.contact_count = drawing.contact_count;
    net.drawing.point_count = drawing.point_count;
    cp_copper_solve(&work, &net, &answer);
    check((bool)(refused(&answer.power, CP_CALC_REASON_INVALID_INPUT)
                 && answer.open_terminal == 1U), "a second pad without copper");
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

int main(void)
{
    test_narrow_copper();
    test_hole_sizes();
    test_loss_room();
    test_reasons();
    test_ignored();
    test_square_between_pads();
    if (failures > 0) {
        printf("%d calc_copper_limits checks failed\n", failures);
        return 1;
    }
    printf("calc_copper_limits tests passed\n");
    return 0;
}
