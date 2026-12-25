/* Tests for copper and holes that are close together but do not touch. The first
 * squares of the solver are larger than these gaps. */
#include <stdio.h>
#include <string.h>
#include "test_calc_copper_drawing.h"

static CpCopperAnswer answer;

static void solve(double target)
{
    CpCopperNet net = make_net(1U, target);
    drawing.sheets[0].thickness = exactly(35e-6);
    net.window_nm = 500000;
    solve_copper(&net, &answer);
}

static bool has_bare_hole(void)
{
    return (bool)(refused(&answer.power, CP_CALC_REASON_INVALID_INPUT)
                  && !answer.density_guide.found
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
        solve(targets[(i / 8) % 2]);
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
        solve(0.2);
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
        solve(0.2);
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
        solve_copper(&net, &answer);
        check(i % 4U == 3U ? answer.power.state == CP_CALC_CALCULATED
                           : (bool)(refused(&answer.power, CP_CALC_REASON_INVALID_INPUT)
                                    && answer.open_terminal == 1U), "a pad beside the edge");
    }
}

int main(void)
{
    test_hole_beside();
    test_hole_at_edge();
    test_hole_in_opening();
    test_pad_beside();
    if (failures > 0) {
        printf("%d calc_copper_gaps checks failed\n", failures);
        return 1;
    }
    printf("calc_copper_gaps tests passed\n");
    return 0;
}
