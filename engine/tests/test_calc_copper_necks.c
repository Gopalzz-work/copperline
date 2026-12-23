/* Tests for the highest current density in necks that are narrower or shorter than
 * the window. */
#include <stdio.h>
#include "test_calc_copper_drawing.h"

static CpCopperAnswer answer;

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

/* A neck of 1.25 windows or longer has its own density, also at the worst place
 * for the steps of the window, which is 1/8 of the window beside the middle. */
static void test_short_necks(void)
{
    static const double widths[2] = {0.025, 0.1};
    static const double lengths[2] = {0.625, 0.75};
    static const double turns[2] = {0.0, 0.7854};
    /* Each pair of two values of the four inputs is in this half of all 16 drawings. */
    for (size_t i = 0U; i < 8U; ++i) {
        const double width = widths[(i + i / 2U + i / 4U) % 2U];
        const double shift = i < 4U ? 0.03125 : 0.0625;
        const CpCopperNet net = draw_long_neck(width, lengths[i % 2U], shift,
                                               turns[i / 2U % 2U], 0.06);
        const double density = 0.06 / (width * 1e-3 * 35e-6);
        cp_copper_solve(&work, &net, &answer);
        check((bool)(contains(&answer.density, density) && answer.density.high < 1.3 * density),
              "short neck: density");
    }
}

/* Two necks of 0.025 mm with wide copper between them, in the middle of the drawing. */
static CpCopperNet draw_two_necks(double length, double gap) // NOLINT(bugprone-easily-swappable-parameters)
{
    const double middle = 2.0 + length;
    const double last = middle + gap + length;
    clear_drawing(0.0);
    add_shape(box(0U, 0.0, 0.0, 2.0, 2.0));
    add_shape(box(0U, middle, 0.0, middle + gap, 2.0));
    add_shape(box(0U, last, 0.0, last + 2.0, 2.0));
    add_shape(box(0U, 1.5, 0.9875, last + 0.5, 1.0125));
    add_pad(box(0U, 0.0, 0.0, 1.0, 2.0), 0U, 0U);
    add_pad(box(0U, last + 1.0, 0.0, last + 2.0, 2.0), 0U, 1U);
    add_terminal(0.0);
    add_terminal(0.06);
    CpCopperNet net = make_net(1U, 0.1);
    drawing.sheets[0].thickness = exactly(35e-6);
    net.window_nm = 500000;
    return net;
}

/* Shorter necks look less dense. The numbers are the highest mean in units of the
 * density in the neck. They come from a separate program with finite differences
 * on a fixed grid of 3 um, for the same drawing and the same places of the window. */
static void test_neck_means(void)
{
    static const double pairs[2][3] = {{0.05, 0.25, 0.305}, {0.0625, 0.35, 0.350}};
    /* One neck of 0.1 mm x 0.25 mm. */
    CpCopperNet net = draw_long_neck(0.1, 0.25, 0.0, 0.0, 0.06);
    cp_copper_solve(&work, &net, &answer);
    check(contains(&answer.density, 0.660 * 0.06 / (0.1e-3 * 35e-6)), "neck of half a window");
    /* The highest mean is where both necks are in the window. In the second drawing,
     * its middle has a low density. */
    for (size_t i = 0U; i < 2U; ++i) {
        const double density = pairs[i][2] * 0.06 / (0.025e-3 * 35e-6);
        net = draw_two_necks(pairs[i][0], pairs[i][1]);
        cp_copper_solve(&work, &net, &answer);
        printf("two short necks: %.1f A/mm2, calculated %.1f to %.1f\n", 1e-6 * density,
               1e-6 * answer.density.low, 1e-6 * answer.density.high);
        check(contains(&answer.density, density), "two short necks");
    }
}

int main(void)
{
    test_narrow_copper();
    test_short_necks();
    test_neck_means();
    if (failures > 0) {
        printf("%d calc_copper_necks checks failed\n", failures);
        return 1;
    }
    printf("calc_copper_necks tests passed\n");
    return 0;
}
