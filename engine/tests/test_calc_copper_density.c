/* Tests for the highest current density: a published example (O9), necks that are
 * narrower than the window, large squares, and more than one layer. */
#include "test_calc_copper.h"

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
        const CpCopperNet net = make_net(1U, 0.04);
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

/* Two squares of 2 mm with a neck between them. shift makes the first one longer,
 * so that the neck is not in the middle. The window is 0.5 mm. */
static CpCopperNet draw_long_neck(double width, double length, double shift, double turn, // NOLINT(bugprone-easily-swappable-parameters)
                                  double current)
{
    const double end = 2.0 + length;
    clear_drawing(turn);
    add_shape(box(0U, -2.0 * shift, 0.0, 2.0, 2.0));
    add_shape(box(0U, end, 0.0, end + 2.0, 2.0));
    add_shape(box(0U, 1.5, 1.0 - 0.5 * width, end + 0.5, 1.0 + 0.5 * width));
    add_pad(box(0U, -2.0 * shift, 0.0, 1.0, 2.0), 0U, 0U);
    add_pad(box(0U, end + 1.0, 0.0, end + 2.0, 2.0), 0U, 1U);
    add_terminal(0.0);
    add_terminal(current);
    CpCopperNet net = make_net(1U, 0.3);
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
        const CpCopperNet net = draw_long_neck(width, 1.2, 0.0, i % 2U == 0U ? 0.0 : 0.4, 0.06);
        cp_copper_solve(&work, &net, &answer);
        const double density = 0.06 / (width * 1e-3 * 35e-6);
        printf("neck of %.4f mm: %.1f A/mm2, calculated %.1f to %.1f\n", width, 1e-6 * density,
               1e-6 * answer.density.low, 1e-6 * answer.density.high);
        check((bool)(contains(&answer.density, density)
                     && answer.density.high < 1.6 * density
                     && answer.density.low > 0.6 * density), "narrow copper: density");
    }
}

/* A neck from 1.05 to 2 windows long, at different places in the squares of the
 * solution. */
static void test_short_necks(void)
{
    static const double widths[2] = {0.025, 0.1};
    static const double lengths[4] = {0.525, 0.6, 0.75, 1.0};
    for (size_t i = 0U; i < 16U; ++i) {
        const double width = widths[i % 2U];
        const double length = lengths[i / 2U % 4U];
        const double shift = i < 8U ? 0.0625 : 0.125;
        const CpCopperNet net = draw_long_neck(width, length, shift, i < 8U ? 0.4 : 0.0, 0.06);
        const double density = 0.06 / (width * 1e-3 * 35e-6);
        cp_copper_solve(&work, &net, &answer);
        check((bool)(contains(&answer.density, density) && answer.density.high < 1.3 * density),
              "short neck: density");
    }
    /* A neck of half a window: at least half of its density. */
    const CpCopperNet net = draw_long_neck(0.025, 0.25, 0.0, 0.0, 0.06);
    cp_copper_solve(&work, &net, &answer);
    check((bool)(answer.density.state == CP_CALC_CALCULATED
                 && answer.density.high > 0.5 * 0.06 / (0.025e-3 * 35e-6)),
          "neck of half a window");
}

/* A plane of 300 mm with two inner corners at a bridge. The window is 0.1 mm. A
 * solution with a range of 0.5 % has 5.9 A/mm2 there. */
static void test_large_plane(void)
{
    static const uint32_t cells[2] = {0U, 6000U};
    for (size_t i = 0U; i < 2U; ++i) {
        clear_drawing(0.0);
        add_shape(box(0U, 0.0, 0.0, 300.0, 40.0));
        add_shape(box(0U, 0.0, 41.0, 300.0, 100.0));
        add_shape(box(0U, 0.0, 30.0, 140.0, 60.0));
        add_shape(box(0U, 150.0, 30.0, 300.0, 60.0));
        add_pad(box(0U, 0.0, 0.0, 5.0, 100.0), 0U, 0U);
        add_pad(box(0U, 295.0, 0.0, 300.0, 100.0), 0U, 1U);
        add_terminal(0.0);
        add_terminal(10.0);
        CpCopperNet net = make_net(1U, 0.1);
        drawing.sheets[0].thickness = exactly(35e-6);
        net.max_cells = cells[i];
        cp_copper_solve(&work, &net, &answer);
        printf("large plane, %u squares: %.2f to %.2f A/mm2\n", (unsigned)answer.sheet.cells,
               1e-6 * answer.density.low, 1e-6 * answer.density.high);
        check(contains(&answer.density, 5.9e6), "large plane: density");
        check((bool)(i > 0U || answer.density.high < 1.4 * answer.density.low),
              "large plane: the squares are small enough");
    }
}

/* A turned track between two squares. No side is on the grid of the solver, so
 * the squares at the highest place are not fully copper. A solution with a range
 * of 0.4 % has 30.6 A/mm2 there. */
static void test_turned_track(void)
{
    static const double targets[] = {0.2, 0.08, 0.04};
    for (size_t i = 0U; i < sizeof targets / sizeof targets[0]; ++i) {
        clear_drawing(1.4827);
        add_shape(box(0U, 0.0, 0.0, 13.35, 13.35));
        add_shape(box(0U, 13.11, 0.0, 13.46, 6.83));
        add_shape(box(0U, 13.11, 6.48, 14.46, 7.83));
        add_pad(box(0U, 0.0, 0.0, 9.6, 5.6), 0U, 0U);
        add_pad(box(0U, 13.3, 6.7, 14.46, 7.83), 0U, 1U);
        add_terminal(0.0);
        add_terminal(1.0);
        CpCopperNet net = make_net(1U, targets[i]);
        drawing.sheets[0].thickness = exactly(35e-6);
        net.window_nm = 300000;
        cp_copper_solve(&work, &net, &answer);
        check(contains(&answer.density, 30.6e6), "turned track: density");
    }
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
    test_narrow_copper();
    test_short_necks();
    test_large_plane();
    test_turned_track();
    test_layers();
    if (failures > 0) {
        printf("%d calc_copper_density checks failed\n", failures);
        return 1;
    }
    printf("calc_copper_density tests passed\n");
    return 0;
}
