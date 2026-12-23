/* Tests for the highest current density: a published example (O9), inner corners,
 * and more than one layer. */
#include <math.h>
#include <stdio.h>
#include "test_calc_copper_drawing.h"

static CpCopperAnswer answer;

/* O9, Einarsson, "Power and signal integrity of printed circuit boards" (Chalmers
 * 2025), table 4.11: the density of 2 A in tracks of 35 um, from another solver. */
static void test_published_density(void)
{
    static const double rows[3][2] = {{0.5, 114.0}, {0.9, 63.5}, {1.3, 44.0}};
    double milliamperes = 0.0;
    check(cp_calc_quantity(2.0, "mA", CP_CALC_AMPERE, &milliamperes), "2 mA");
    for (size_t i = 0U; i < 4U; ++i) {
        const size_t row = i % 3U;
        const double width = rows[row][0];
        const double density = 1e6 * rows[row][1];
        clear_drawing(0.0);
        add_shape(box(0U, 0.0, 0.0, 6.0, width));
        add_pad(box(0U, 0.0, 0.0, 1.0, width), 0U, 0U);
        add_pad(box(0U, 5.0, 0.0, 6.0, width), 0U, 1U);
        add_terminal(0.0);
        /* One unit changed in the last one: 2 A is read as 2 mA. */
        add_terminal(i < 3U ? 2.0 : milliamperes);
        const CpCopperNet net = make_net(1U, 0.1);
        drawing.sheets[0].thickness = exactly(35e-6);
        cp_copper_solve(&work, &net, &answer);
        printf("table 4.11, %.1f mm and %.3f A: printed %.1f A/mm2 for 2 A, calculated %.3f to "
               "%.3f A/mm2\n", width, drawing.terminals[1].current, rows[row][1],
               1e-6 * answer.density.low, 1e-6 * answer.density.high);
        check((bool)(answer.density.state == CP_CALC_CALCULATED
                     && contains(&answer.density, density) == (i < 3U)),
              "table 4.11: density in a track");
    }
}

/* A track with a square bend. Near the inner corner, the exact density in units of
 * the density in the arms is 0.7515 (width / distance)^(1/3), from a conformal map
 * of the bend (Schwarz-Christoffel). factor is the highest mean in a window, from
 * the integral of that map, for all angles and starting points: +-4 %. */
typedef struct {
    double width; /* Of the arms, in mm. */
    double length;
    double window;
    double factor;
    double turn;
    double target;
    uint32_t cells;
} Bend;

static void solve_bend(const Bend *bend)
{
    const double inner = bend->length - bend->width;
    const double points[6][2] = {
        {0.0, 0.0}, {bend->length, 0.0}, {bend->length, bend->length}, {inner, bend->length},
        {inner, bend->width}, {0.0, bend->width}
    };
    clear_drawing(bend->turn);
    add_shape(polygon(0U, points, 6U));
    add_pad(box(0U, 0.0, 0.0, 0.2 * bend->width, bend->width), 0U, 0U);
    add_pad(box(0U, inner, bend->length - 0.2 * bend->width, bend->length, bend->length), 0U, 1U);
    add_terminal(0.0);
    add_terminal(1.0);
    CpCopperNet net = make_net(1U, bend->target);
    drawing.sheets[0].thickness = exactly(35e-6);
    net.window_nm = (int32_t)lround(bend->window * 1e6);
    net.max_cells = bend->cells;
    cp_copper_solve(&work, &net, &answer);
}

static void test_bends(void)
{
    static const Bend bends[] = {
        {50.0, 300.0, 0.1, 9.525, 0.0, 0.1, 0U}, {50.0, 300.0, 0.1, 9.525, 0.4, 0.1, 0U},
        {1.0, 8.0, 0.3, 1.807, 0.0, 0.2, 0U}, {1.0, 8.0, 0.3, 1.807, 0.4, 0.1, 0U},
        {1.0, 8.0, 0.3, 1.807, 1.4827, 0.2, 0U}, {1.0, 8.0, 0.1, 2.596, 0.0, 0.1, 0U},
        {1.0, 8.0, 0.1, 2.596, 1.4827, 0.2, 0U}
    };
    for (size_t i = 0U; i < sizeof bends / sizeof bends[0]; ++i) {
        const double density = bends[i].factor / (bends[i].width * 1e-3 * 35e-6);
        solve_bend(&bends[i]);
        printf("bend of %.0f mm, window %.1f mm: exact %.2f A/mm2, calculated %.2f to %.2f\n",
               bends[i].width, bends[i].window, 1e-6 * density, 1e-6 * answer.density.low,
               1e-6 * answer.density.high);
        check((bool)(contains(&answer.density, density)
                     && answer.density.high < 1.4 * answer.density.low), "bend: density");
    }
    /* With room for only a few squares, they are larger than the window. */
    Bend few = bends[1];
    few.cells = 6000U;
    solve_bend(&few);
    check((bool)(refused(&answer.density, CP_CALC_REASON_NOT_CONVERGED)
                 && answer.power.state == CP_CALC_CALCULATED), "bend: squares too large");
}

/* A narrow track on layer 1 and a wide one on layer 0, with holes between them. */
static void test_layers(void)
{
    clear_drawing(0.0);
    add_shape(box(0U, 0.0, 0.0, 12.0, 4.0));
    add_shape(box(1U, 8.0, 0.0, 12.0, 4.0));
    add_shape(box(1U, 11.0, 1.5, 20.0, 2.5));
    add_pad(box(0U, 0.0, 0.0, 1.0, 4.0), 0U, 0U);
    add_pad(box(1U, 19.0, 1.5, 20.0, 2.5), 1U, 1U);
    add_terminal(0.0);
    add_terminal(1.0);
    CpCopperNet net = make_net(2U, 0.2);
    drawing.sheets[0].thickness = exactly(35e-6);
    drawing.sheets[1].thickness = exactly(35e-6);
    net.window_nm = 500000;
    cp_copper_solve(&work, &net, &answer);
    check(refused(&answer.density, CP_CALC_REASON_INVALID_INPUT), "layers: no hole");
    add_hole(9.0, 1.0, 0.6, 1U, exactly(25e-6));
    add_hole(9.0, 3.0, 0.6, 1U, exactly(25e-6));
    net.contact_count = drawing.contact_count;
    cp_copper_solve(&work, &net, &answer);
    check((bool)(contains(&answer.density, 1.0 / (1e-3 * 35e-6)) && answer.density_layer == 1U
                 && answer.density_at.x > 11000000 && answer.density.high < 45e6),
          "layers: the track has the highest density");
}

int main(void)
{
    test_published_density();
    test_bends();
    test_layers();
    if (failures > 0) {
        printf("%d calc_copper_density checks failed\n", failures);
        return 1;
    }
    printf("calc_copper_density tests passed\n");
    return 0;
}
