/* Tests for a net with two long arms that are close together: only the drawn copper joins them. */
#include <stdio.h>
#include "test_calc_copper_drawing.h"

static CpCopperAnswer answer;

static void solve(uint32_t layers, double target) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpCopperNet net = make_net(layers, target);
    for (uint32_t i = 0U; i < layers; ++i) {
        drawing.sheets[i].thickness = exactly(35e-6);
    }
    net.window_nm = 500000;
    solve_copper(&net, &answer);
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
    static const double gaps[2] = {1.0, 0.7};
    for (int i = 0; i < 2; ++i) {
        const double gap = gaps[i];
        const double squares = 46.0 + 2.0 * 0.5589 + 0.5 * gap;
        const double drop = 2.0 * squares * CP_COPPER_RESISTIVITY / 35e-6;
        draw_arms(gap, i == 0 ? 0.4 : 0.0);
        solve(1U, 0.3);
        printf("arms with a gap of %.2f mm: %.2f mV, calculated %.2f to %.2f with %u squares\n",
               gap, 1e3 * drop, 1e3 * answer.drop[1].low, 1e3 * answer.drop[1].high,
               (unsigned int)answer.sheet.cells);
        check((bool)(contains(&answer.drop[1], 0.998 * drop)
                     && contains(&answer.drop[1], 1.002 * drop)
                     && answer.drop[1].high < 1.4 * answer.drop[1].low), "two arms: drop");
    }
}

/* A narrow track on the second layer connects the arms. It is narrower than the
 * squares of a coarse solution, but it has the highest density. The arms have 18 + 1.1
 * squares from there, and half a square for each mm of their gap. The track has 110
 * squares, and its two holes and wide ends have between 4 and 8. */
static void test_bridge(void)
{
    const double density = 2.0 * 24.1 / (24.1 + 116.0) / (0.1e-3 * 35e-6);
    draw_arms(10.0, 0.0);
    add_shape(box(1U, 29.95, 0.7, 30.05, 13.3));
    add_shape(box(1U, 29.6, 0.7, 30.4, 1.5));
    add_shape(box(1U, 29.6, 12.5, 30.4, 13.3));
    add_hole(30.0, 1.0, 0.4, 1U, exactly(25e-6));
    add_hole(30.0, 13.0, 0.4, 1U, exactly(25e-6));
    solve(2U, 0.3);
    printf("bridge: %.0f A/mm2, guide %.0f in layer %u\n", 1e-6 * density,
           1e-6 * answer.density_guide.value, (unsigned int)answer.density_guide.layer);
    check((bool)(can_guide(&answer.density_guide, density) && answer.density_guide.layer == 1U),
          "a narrow track on the second layer");
}

int main(void)
{
    test_two_arms();
    test_bridge();
    if (failures > 0) {
        printf("%d calc_copper_arms checks failed\n", failures);
        return 1;
    }
    printf("calc_copper_arms tests passed\n");
    return 0;
}
