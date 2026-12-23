/* Tests for copper and holes that are close together but do not touch. The first
 * squares of the solver are larger than these gaps. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "test_calc_copper_drawing.h"

static CpCopperAnswer answer;

static void solve(uint32_t layers, double target, double window) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpCopperNet net = make_net(layers, target);
    for (uint32_t i = 0U; i < layers; ++i) {
        drawing.sheets[i].thickness = exactly(35e-6);
    }
    net.window_nm = (int32_t)lround(window * 1e6);
    cp_copper_solve(&work, &net, &answer);
}

static bool has_bare_hole(void)
{
    return (bool)(refused(&answer.power, CP_CALC_REASON_INVALID_INPUT)
                  && refused(&answer.density, CP_CALC_REASON_INVALID_INPUT)
                  && strcmp(answer.power.subject, "hole without copper") == 0);
}

/* A pour of 40 mm x 10 mm with a current from left to right. */
static void draw_pour(double turn)
{
    clear_drawing(turn);
    add_shape(box(0U, 0.0, 0.0, 40.0, 10.0));
    add_pad(box(0U, 0.0, 0.0, 2.0, 10.0), 0U, 0U);
    add_pad(box(0U, 38.0, 0.0, 40.0, 10.0), 0U, 1U);
    add_terminal(0.0);
    add_terminal(5.0);
}

/* A hole beside an edge has no copper, also if the distance is only 10 um. */
static void test_hole_beside(void)
{
    static const double distances[4] = {0.01, 0.05, 0.5, 1.0};
    static const double targets[2] = {0.04, 0.2};
    for (int i = 0; i < 64; ++i) {
        const double drill = i % 2 == 0 ? 0.3 : 1.0;
        const double away = distances[(i / 2) % 4] + 0.5 * drill;
        draw_pour(i / 32 == 0 ? 0.0 : 0.3);
        if ((i / 16) % 2 == 0) {
            add_hole(40.0 + away, 6.0, drill, 0U, exactly(25e-6));
        } else {
            add_hole(17.0, 10.0 + away, drill, 0U, exactly(25e-6));
        }
        solve(1U, targets[(i / 8) % 2], 0.5);
        check(has_bare_hole(), "a hole beside the edge");
    }
}

/* The same hole touches the copper if it is a little nearer. */
static void test_hole_at_edge(void)
{
    for (int i = 0; i < 2; ++i) {
        const double drill = i == 0 ? 0.3 : 1.0;
        draw_pour(i == 0 ? 0.0 : 0.3);
        add_hole(17.0, 10.0 + 0.5 * drill - 0.05, drill, 0U, exactly(25e-6));
        solve(1U, 0.2, 0.5);
        check(answer.power.state == CP_CALC_CALCULATED, "a hole at the edge");
    }
}

/* A hole through an opening of 2 mm in a plane. */
static void test_hole_in_opening(void)
{
    for (int i = 0; i < 5; ++i) {
        clear_drawing(i / 3 == 0 ? 0.0 : 0.3);
        add_shape(box(0U, 0.0, 0.0, 40.0, 14.0));
        add_shape(box(0U, 0.0, 16.0, 40.0, 30.0));
        add_shape(box(0U, 0.0, 13.0, 19.0, 17.0));
        add_shape(box(0U, 21.0, 13.0, 40.0, 17.0));
        add_pad(box(0U, 0.0, 0.0, 2.0, 30.0), 0U, 0U);
        add_pad(box(0U, 38.0, 0.0, 40.0, 30.0), 0U, 1U);
        add_terminal(0.0);
        add_terminal(5.0);
        /* The hole has 0.75 mm, 0.02 mm and no distance to the plane. */
        const double steps[3] = {0.0, 0.73, 0.8};
        add_hole(20.0 + steps[i % 3], 15.0, 0.5, 0U, exactly(25e-6));
        solve(1U, 0.2, 0.5);
        check(i % 3 == 2 ? answer.power.state == CP_CALC_CALCULATED : has_bare_hole(),
              "a hole in an opening");
    }
}

/* A pad a little beside the edge tolerance has no copper, also if the terminal has a
 * second pad. In the tolerance it is at the copper. */
static void test_pad_beside(void)
{
    static const double gaps[4] = {30e-3, 37e-3, 0.5, 20e-3};
    for (uint32_t i = 0U; i < 24U; ++i) {
        const double gap = gaps[i % 4U];
        const double low = 3.0 + 0.0137 * (double)i;
        draw_pour(i % 3U == 0U ? 0.0 : 0.11 * (double)i);
        add_pad(box(0U, 40.0 + gap, low, 41.0 + gap, low + 1.0), 0U, 1U);
        CpCopperNet net = make_net(1U, 0.2);
        net.edge = exactly(25e-6);
        net.window_nm = 500000;
        net.max_cells = 3000U;
        cp_copper_solve(&work, &net, &answer);
        check(i % 4U == 3U ? answer.power.state == CP_CALC_CALCULATED
                           : (bool)(refused(&answer.power, CP_CALC_REASON_INVALID_INPUT)
                                    && answer.open_terminal == 1U), "a pad beside the edge");
    }
}

/* Two arms of 2 mm x 46 mm with a small gap. Their pads are side by side. */
static void draw_arms(double gap, double turn) // NOLINT(bugprone-easily-swappable-parameters)
{
    clear_drawing(turn);
    add_shape(box(0U, 0.0, 0.0, 50.0, 2.0));
    add_shape(box(0U, 0.0, 2.0 + gap, 50.0, 4.0 + gap));
    add_shape(box(0U, 48.0, 0.0, 50.0, 4.0 + gap));
    add_pad(box(0U, 0.0, 0.0, 2.0, 2.0), 0U, 0U);
    add_pad(box(0U, 0.0, 2.0 + gap, 2.0, 4.0 + gap), 0U, 1U);
    add_terminal(0.0);
    add_terminal(2.0);
}

/* The way has 46 squares, two corners of 0.5589 squares each, and the gap at the
 * end. The corners are close together, which has an effect of less than 0.1. */
static void test_two_arms(void)
{
    static const double gaps[3] = {1.0, 0.4, 1.0};
    for (int i = 0; i < 3; ++i) {
        const double gap = gaps[i];
        const double squares = 46.0 + 2.0 * 0.5589 + 0.5 * gap;
        const double drop = 2.0 * squares * CP_COPPER_RESISTIVITY / 35e-6;
        draw_arms(gap, i < 2 ? 0.0 : 0.4);
        solve(1U, 0.2, 0.5);
        printf("arms with a gap of %.2f mm: %.2f mV, calculated %.2f to %.2f with %u squares\n",
               gap, 1e3 * drop, 1e3 * answer.drop[1].low, 1e3 * answer.drop[1].high,
               (unsigned int)answer.sheet.cells);
        check((bool)(contains(&answer.drop[1], 0.998 * drop)
                     && contains(&answer.drop[1], 1.002 * drop)
                     && answer.drop[1].high < 1.25 * answer.drop[1].low), "two arms: drop");
    }
}

/* Two tracks without a connection. The result must name the open net, and not say that
 * the solution did not converge. */
static void test_no_path(void)
{
    static const double turns[4] = {0.0, 0.3, 0.5, 0.7};
    for (int i = 0; i < 8; ++i) {
        const double gap = i % 2 == 0 ? 0.1 : 0.3;
        clear_drawing(turns[i / 2]);
        add_shape(box(0U, 0.0, 0.0, 20.0, 1.0));
        add_shape(box(0U, 8.0, 1.0 + gap, 28.0, 2.0 + gap));
        add_pad(box(0U, 0.0, 0.0, 1.0, 1.0), 0U, 0U);
        add_pad(box(0U, 27.0, 1.0 + gap, 28.0, 2.0 + gap), 0U, 1U);
        add_terminal(0.0);
        add_terminal(1.0);
        solve(1U, 0.2, 0.5);
        check((bool)(refused(&answer.drop[1], CP_CALC_REASON_INVALID_INPUT)
                     && answer.open_terminal == 1U), "two tracks without a connection");
    }
}

/* A narrow track on the second layer connects the arms. It is narrower than the
 * squares of a coarse solution, but it has the highest density. The arms have 18 + 1.1
 * squares from there, and half a square for each mm of their gap. The track has 110
 * squares, and its two holes and wide ends have between 4 and 8. */
static void test_bridge(void)
{
    const double low = 2.0 * 24.1 / (24.1 + 118.0) / (0.1e-3 * 35e-6);
    const double high = 2.0 * 24.1 / (24.1 + 114.0) / (0.1e-3 * 35e-6);
    draw_arms(10.0, 0.0);
    add_shape(box(1U, 29.95, 0.7, 30.05, 13.3));
    add_shape(box(1U, 29.6, 0.7, 30.4, 1.5));
    add_shape(box(1U, 29.6, 12.5, 30.4, 13.3));
    add_hole(30.0, 1.0, 0.4, 1U, exactly(25e-6));
    add_hole(30.0, 13.0, 0.4, 1U, exactly(25e-6));
    solve(2U, 0.3, 0.5);
    printf("bridge: %.0f to %.0f A/mm2, calculated %.0f to %.0f in layer %u\n", 1e-6 * low,
           1e-6 * high, 1e-6 * answer.density.low, 1e-6 * answer.density.high,
           (unsigned int)answer.density_layer);
    check((bool)(contains(&answer.density, low) && contains(&answer.density, high)
                 && answer.density.high < 1.8 * answer.density.low
                 && answer.density_layer == 1U), "a narrow track on the second layer");
}

int main(void)
{
    test_hole_beside();
    test_hole_at_edge();
    test_hole_in_opening();
    test_pad_beside();
    test_two_arms();
    test_no_path();
    test_bridge();
    if (failures > 0) {
        printf("%d calc_copper_gaps checks failed\n", failures);
        return 1;
    }
    printf("calc_copper_gaps tests passed\n");
    return 0;
}
