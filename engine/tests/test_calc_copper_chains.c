/* Tests for the highest current density in several narrow bridges that act together: each open
 * bridge changes the voltage over the others. */
#include <math.h>
#include <stdio.h>
#include "test_calc_copper_drawing.h"

static CpCopperAnswer answer;

static void solve(uint32_t max_cells, double target, double window)
{
    CpCopperNet net = make_net(1U, target);
    drawing.sheets[0].thickness = exactly(35e-6);
    net.window_nm = (int32_t)lround(1e6 * window);
    net.max_cells = max_cells;
    cp_copper_solve(&work, &net, &answer);
}

/* Lengths are in mm. A track goes into a plate. 14 islands are above the plate, and each one has
 * a strip to it. Bridges join the islands to a chain. The middle one is very narrow. All other
 * bridges and the plate make a high voltage at its two ends. */
static void draw_islands(double middle)
{
    static const double pitch = 8.0;
    clear_drawing(0.0);
    add_shape(box(0U, -40.0, 8.5, 0.1, 9.5));
    add_shape(box(0U, 0.0, 0.0, 112.0, 18.0));
    for (int i = 0; i < 14; ++i) {
        const bool last = (bool)(i == 13);
        const bool half = (bool)(i == 6);
        const double left = pitch * (double)i;
        const double gap = half ? 1.25 : 1.5;
        const double right = left + pitch - gap;
        const double strip = i == 0 || last ? 6.5 : 1.3;
        const double width = half ? middle : 0.45;
        add_shape(box(0U, left, 138.0, right, 144.0));
        add_shape(box(0U, left, 17.9, left + strip, 138.1));
        if (!last) {
            add_shape(box(0U, right - 0.1, 141.0, right + gap + 0.1, 141.0 + width));
        }
    }
    add_pad(box(0U, -40.0, 8.5, -39.0, 9.5), 0U, 0U);
    add_pad(box(0U, 111.0, 0.0, 112.0, 18.0), 0U, 1U);
    add_terminal(0.0);
    add_terminal(1.0);
}

/* With 33000 squares, an older version left the middle bridge in large ones. */
static void test_islands(double target)
{
    draw_islands(0.01);
    solve(33000U, target, 1.0);
    printf("islands, target %.2f: 50 to 59 A/mm2, calculated %.0f to %.0f, guide %.0f to %.0f\n",
           target, 1e-6 * answer.density.low, 1e-6 * answer.density.high,
           1e-6 * answer.density_guide.low, 1e-6 * answer.density_guide.high);
    /* If the middle bridge has small squares, the range contains the density. */
    const bool known = (bool)(answer.density.state == CP_CALC_CALCULATED);
    check(known ? (bool)(answer.density.low <= 50e6 && answer.density.high >= 59e6)
                : (bool)(refused(&answer.density, CP_CALC_REASON_NOT_CONVERGED)
                         && answer.density_guide.low > 0.0), "islands: density");
    check((bool)(answer.density_guide.given != known), "islands: guide");
    check((bool)(answer.power.state == CP_CALC_CALCULATED
                 && answer.drop[1].state == CP_CALC_CALCULATED), "islands: power");
}

/* The argument is the target in percent. Each target needs some seconds. */
int main(int argc, char **argv)
{
    const uint32_t percent = argc == 2 ? read_number(argv[1]) : 30U;
    test_islands(0.01 * (double)percent);
    if (failures > 0) {
        printf("%d calc_copper_chains checks failed\n", failures);
        return 1;
    }
    printf("calc_copper_chains tests passed\n");
    return 0;
}
