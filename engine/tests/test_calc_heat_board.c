/* Tests for the heat of a current, for a board with different sides, and for boards
 * that are NOT CHECKED. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "test_calc_heat_drawing.h"

enum { MAX_PATCHES = 4096 };

static CpHeatAnswer answer;
static CpHeatJoule joule;
static CpSheetPatch patches[MAX_PATCHES];

/* A strip that is the full board, so that all of it has one temperature. */
static CpCopperNet draw_heater(double current)
{
    clear_drawing(0.0);
    add_shape(box((uint8_t)CP_COPPER_BOARD_LAYER, 0.0, 0.0, 60.0, 10.0));
    add_shape(box(0U, 0.0, 0.0, 60.0, 10.0));
    add_pad(box(0U, 0.0, 0.0, 0.5, 10.0), 0U, 0U);
    add_pad(box(0U, 59.5, 0.0, 60.0, 10.0), 0U, 1U);
    add_terminal(0.0);
    add_terminal(current);
    CpCopperNet net = make_net(2U, 0.04);
    drawing.sheets[0].thickness = exactly(35e-6);
    drawing.sheets[1].thickness = exactly(35e-6);
    net.window_nm = 500000;
    net.losses = patches;
    net.loss_capacity = (uint32_t)MAX_PATCHES;
    return net;
}

static void solve_joule(const CpCopperNet *net, const CpHeatBoard *board)
{
    cp_heat_joule(&work, net, board, &joule);
    check(has_no_density(&joule.copper), "joule: each density is NOT CHECKED");
}

/* No result can stay when the other half has none: the resistance of the copper
 * needs its temperature. */
static bool joule_refused(CpCalcReason reason)
{
    return (bool)(refused(&joule.copper.power, reason) && refused(&joule.copper.drop[1], reason)
                  && !joule.copper.density_guide.found && refused(&joule.heat.peak, reason));
}

static void test_joule(void)
{
    CpCopperNet net = draw_heater(10.0);
    CpHeatBoard board = make_board(0U);
    board.contact_count = 0U;
    solve_joule(&net, &board);
    /* rise * 2 * 10 * 6e-4 = 100 * r20 * (1 + 0.00393 * (5 + rise)) */
    const double r20 = CP_COPPER_RESISTIVITY * 59.0e-3 / (10e-3 * 35e-6);
    const double cooling = 2.0 * 10.0 * 6e-4;
    const double rise = 100.0 * r20 * (1.0 + 0.00393 * 5.0) / (cooling - 100.0 * r20 * 0.00393);
    printf("heater: rise %.2f K, calculated peak %.2f to %.2f degC in %u rounds\n", rise,
           joule.heat.peak.low, joule.heat.peak.high, (unsigned)joule.rounds);
    check((bool)(contains(&joule.heat.peak, 25.0 + rise)
                 && joule.heat.peak.high < 25.0 + 1.2 * rise), "joule: temperature");
    check(contains(&joule.copper.power, rise * cooling), "joule: power");
    check((bool)(joule.copper.drop[1].model->error_kind == CP_CALC_ERROR_ESTIMATE
                 && joule.copper.power.model->error_kind == CP_CALC_ERROR_ESTIMATE
                 && joule.heat.source[0].model->error_kind == CP_CALC_ERROR_ESTIMATE),
          "joule: the results are estimates");
}

/* Inputs that make all results of a current and its heat NOT CHECKED. */
static void test_joule_inputs(void)
{
    CpCopperNet net = draw_heater(10.0);
    CpHeatBoard board = make_board(0U);
    board.contact_count = 0U;
    board.top.given = false;
    solve_joule(&net, &board);
    check((bool)(joule_refused(CP_CALC_REASON_MISSING_INPUT)
                 && strcmp(joule.copper.power.subject, joule.heat.peak.subject) == 0),
          "joule: a missing input of the board");
    board.top = exactly(10.0);
    board.ambient.given = false;
    solve_joule(&net, &board);
    check((bool)(joule_refused(CP_CALC_REASON_MISSING_INPUT)
                 && strcmp(joule.copper.power.subject, "ambient temperature") == 0
                 && strcmp(joule.heat.peak.subject, "ambient temperature") == 0),
          "joule: the ambient temperature is missing");
    board.ambient = exactly(500.0);
    solve_joule(&net, &board);
    check((bool)(joule_refused(CP_CALC_REASON_OUTSIDE_MODEL_RANGE)
                 && joule.copper.power.given == 500.0
                 && strcmp(joule.copper.power.limit.input, "ambient temperature") == 0),
          "joule: the ambient temperature is outside of the model");
    board.ambient = exactly(25.0);
    /* The heat of another net has no place in this calculation. */
    board.losses = patches;
    board.loss_count = 1U;
    solve_joule(&net, &board);
    check((bool)(joule_refused(CP_CALC_REASON_INVALID_INPUT)
                 && strcmp(joule.heat.peak.subject, "losses of the board") == 0),
          "joule: the board has losses");
    board.loss_count = 0U;
    /* The losses of a net with one layer have no place in a board with two. */
    net.sheet_count = 1U;
    solve_joule(&net, &board);
    check((bool)(joule_refused(CP_CALC_REASON_INVALID_INPUT)
                 && strcmp(joule.heat.peak.subject, "layers of the net") == 0),
          "joule: the layers of the net and of the board");
    net.sheet_count = 2U;
    net.loss_capacity = 5U;
    solve_joule(&net, &board);
    check(joule_refused(CP_CALC_REASON_INVALID_INPUT), "joule: few places for the losses");
    /* Here the copper has no constant temperature. */
    net = draw_heater(45.0);
    solve_joule(&net, &board);
    check(joule_refused(CP_CALC_REASON_OUTSIDE_MODEL_RANGE), "joule: no constant temperature");
    net.edge.given = false;
    solve_joule(&net, &board);
    check((bool)(joule_refused(CP_CALC_REASON_MISSING_INPUT)
                 && strcmp(joule.copper.power.subject, joule.heat.peak.subject) == 0),
          "joule: a missing input of the net");
    net.losses = NULL;
    solve_joule(&net, &board);
    check(joule_refused(CP_CALC_REASON_INVALID_INPUT), "joule: no room");
    solve_joule(NULL, &board);
    check(joule_refused(CP_CALC_REASON_NOTHING_EXAMINED), "joule: no net");
    cp_heat_joule(&work, &net, &board, NULL);
}

/* A pad over each full side of a board of 50 mm x 50 mm. The two pads have the
 * temperatures T1 and T2:
 *     1 W = area * (10 T1 + 0.3 / 1.5e-3 (T1 - T2)), 0.3 / 1.5e-3 (T1 - T2) = 500 T2 */
static void test_two_sides(void)
{
    clear_drawing(0.0);
    add_shape(box((uint8_t)CP_COPPER_BOARD_LAYER, 0.0, 0.0, 50.0, 50.0));
    add_shape(box(0U, 0.0, 0.0, 50.0, 50.0));
    add_shape(box(1U, 0.0, 0.0, 50.0, 50.0));
    add_pad(box(0U, 0.0, 0.0, 50.0, 50.0), 0U, 0U);
    add_pad(box(1U, 0.0, 0.0, 50.0, 50.0), 1U, 1U);
    sources[0] = exactly(1.0);
    sources[1] = exactly(0.0);
    CpHeatBoard board = make_board(2U);
    board.bottom = exactly(500.0);
    cp_heat_solve(&work, &board, &answer);
    const double top = 1.0 / (2.5e-3 * (10.0 + 200.0 * 500.0 / 700.0));
    check((bool)(contains(&answer.source[0], 25.0 + top)
                 && contains(&answer.source[1], 25.0 + top * 200.0 / 700.0)),
          "two sides: temperatures");
}

/* The heat of a current that the caller supplies. */
static void test_board_losses(void)
{
    static const CpSheetPatch loss = {{27500000, 17500000}, 5000000, 0U, 1.5};
    draw_pad(IN_PAD);
    CpHeatBoard board = make_board(0U);
    board.contacts = &drawing.contacts[1]; /* Only the holes. */
    board.contact_count = drawing.contact_count - 1U;
    board.losses = patches;
    board.loss_count = 1U;
    board.loss_scale = exactly(1.0);
    patches[0] = loss;
    cp_heat_solve(&work, &board, &answer);
    check((bool)(answer.peak.state == CP_CALC_CALCULATED && answer.peak.low > 80.0),
          "losses: heat");
    patches[0].flow = 0.0;
    cp_heat_solve(&work, &board, &answer);
    check(refused(&answer.peak, CP_CALC_REASON_NOTHING_EXAMINED), "losses: no heat");
    patches[0].flow = -1.5;
    cp_heat_solve(&work, &board, &answer);
    check(refused(&answer.peak, CP_CALC_REASON_INVALID_INPUT), "losses: negative heat");
    patches[0].flow = (double)NAN;
    cp_heat_solve(&work, &board, &answer);
    check(refused(&answer.peak, CP_CALC_REASON_INVALID_INPUT), "losses: not a number");
    patches[0].flow = 1.5;
    board.loss_scale = range(-1.0, 1.0);
    cp_heat_solve(&work, &board, &answer);
    check(refused(&answer.peak, CP_CALC_REASON_INVALID_INPUT), "losses: negative scale");
    board.loss_scale.given = false;
    cp_heat_solve(&work, &board, &answer);
    check(refused(&answer.peak, CP_CALC_REASON_MISSING_INPUT), "losses: missing scale");
}

/* A hole of 0.3 mm near the edge of the board, at x = 60 mm. */
static void test_hole_at_edge(void)
{
    static const int32_t places[4] = {60160000, 60200000, 61000000, 60100000};
    for (size_t i = 0U; i < 4U; ++i) {
        draw_pad(IN_PAD);
        const CpHeatBoard board = make_board(1U);
        drawing.contacts[1].area.start.x = places[i];
        cp_heat_solve(&work, &board, &answer);
        check(i == 3U ? answer.peak.state == CP_CALC_CALCULATED
                      : (bool)(refused(&answer.peak, CP_CALC_REASON_INVALID_INPUT)
                               && strcmp(answer.peak.subject, "hole or copper beside the board")
                                      == 0), "board: hole at the edge");
    }
}

/* Holes and sources that are not usable. */
static void test_board_contacts(void)
{
    draw_pad(IN_PAD);
    const CpHeatBoard good = make_board(1U);
    CpHeatBoard board = good;
    board.contacts = NULL;
    cp_heat_solve(&work, &board, &answer);
    check(refused(&answer.peak, CP_CALC_REASON_INVALID_INPUT), "board: no contacts");
    board = good;
    board.sources = NULL;
    cp_heat_solve(&work, &board, &answer);
    check(refused(&answer.peak, CP_CALC_REASON_INVALID_INPUT), "board: no sources");
    board = good;
    drawing.contacts[1].plating.given = false;
    cp_heat_solve(&work, &board, &answer);
    check(refused(&answer.source[0], CP_CALC_REASON_MISSING_INPUT), "board: hole plating");
    drawing.contacts[1].plating = exactly(1e-3);
    cp_heat_solve(&work, &board, &answer);
    check(refused(&answer.source[0], CP_CALC_REASON_OUTSIDE_MODEL_RANGE),
          "board: 1 mm of plating");
    drawing.contacts[1].plating = exactly(20e-6);
    drawing.contacts[1].area = box(0U, 28.0, 18.0, 28.3, 18.3);
    cp_heat_solve(&work, &board, &answer);
    check(refused(&answer.source[0], CP_CALC_REASON_INVALID_INPUT), "board: square hole");
    /* A hole and a piece of copper 100 mm beside the board. */
    draw_pad(IN_PAD);
    drawing.contacts[1].area.start.x += 100000000;
    cp_heat_solve(&work, &board, &answer);
    check((bool)(refused(&answer.peak, CP_CALC_REASON_INVALID_INPUT)
                 && strcmp(answer.peak.subject, "hole or copper beside the board") == 0),
          "board: hole beside");
    draw_pad(IN_PAD);
    add_shape(box(1U, 160.0, 10.0, 170.0, 20.0));
    board = make_board(1U);
    cp_heat_solve(&work, &board, &answer);
    check((bool)(refused(&answer.peak, CP_CALC_REASON_INVALID_INPUT)
                 && strcmp(answer.peak.subject, "hole or copper beside the board") == 0),
          "board: copper beside");
    cp_heat_solve(NULL, &good, &answer);
    check(refused(&answer.peak, CP_CALC_REASON_NOTHING_EXAMINED), "board: no memory");
}

static void test_board_inputs(void)
{
    draw_pad(IN_PAD);
    const CpHeatBoard good = make_board(1U);
    CpHeatBoard board = good;
    board.top.given = false;
    cp_heat_solve(&work, &board, &answer);
    check((bool)(refused(&answer.source[0], CP_CALC_REASON_MISSING_INPUT)
                 && refused(&answer.peak, CP_CALC_REASON_MISSING_INPUT)),
          "board: missing coefficient");
    board = good;
    board.ambient.given = false;
    cp_heat_solve(&work, &board, &answer);
    check(refused(&answer.source[0], CP_CALC_REASON_MISSING_INPUT), "board: missing ambient");
    board = good;
    board.sheet_count = 1U;
    cp_heat_solve(&work, &board, &answer);
    check(refused(&answer.peak, CP_CALC_REASON_OUTSIDE_MODEL_RANGE), "board: one sheet");
    board = good;
    board.drawing.shapes = &drawing.shapes[1];
    board.drawing.shape_count = 2U;
    cp_heat_solve(&work, &board, &answer);
    check(refused(&answer.peak, CP_CALC_REASON_NOTHING_EXAMINED), "board: no outline");
    board = good;
    board.source_count = 0U;
    board.contact_count = 0U;
    cp_heat_solve(&work, &board, &answer);
    check(refused(&answer.peak, CP_CALC_REASON_NOTHING_EXAMINED), "board: no heat");
    board = good;
    sources[0] = exactly(-1.0);
    cp_heat_solve(&work, &board, &answer);
    check(refused(&answer.source[0], CP_CALC_REASON_INVALID_INPUT), "board: negative heat");
    sources[0].given = false;
    cp_heat_solve(&work, &board, &answer);
    check(refused(&answer.source[0], CP_CALC_REASON_MISSING_INPUT), "board: missing heat");
    sources[0] = exactly(1.5);
    drawing.contacts[0].area = box(0U, 70.0, 0.0, 72.0, 2.0);
    cp_heat_solve(&work, &board, &answer);
    check(refused(&answer.source[0], CP_CALC_REASON_INVALID_INPUT), "board: a part beside it");
    cp_heat_solve(&work, NULL, &answer);
    check(refused(&answer.peak, CP_CALC_REASON_NOTHING_EXAMINED), "no board");
    cp_heat_solve(&work, &good, NULL);
}

int main(void)
{
    test_joule();
    test_joule_inputs();
    test_two_sides();
    test_board_losses();
    test_board_inputs();
    test_board_contacts();
    test_hole_at_edge();
    if (failures > 0) {
        printf("%d calc_heat_board checks failed\n", failures);
        return 1;
    }
    printf("calc_heat_board tests passed\n");
    return 0;
}
