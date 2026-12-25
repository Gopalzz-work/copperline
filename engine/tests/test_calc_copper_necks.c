/* Tests for the highest current density in necks that are narrower or shorter than
 * the window. */
#include <stdio.h>
#include "test_calc_copper_drawing.h"

static CpCopperAnswer answer;

/* True if the guide has the density and its place is in the necks between two values of x. */
static bool is_in_neck(double density, double left, double right) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpSheetGuide *guide = &answer.density_guide;
    const double away = distance_to(guide, 0.5 * (left + right), 1.0);
    printf("neck: %.1f A/mm2, guide %.1f at %.3f mm\n", 1e-6 * density, 1e-6 * guide->value, away);
    return (bool)(can_guide(guide, density) && away < 0.5 * (right - left) + 0.25);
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
    for (size_t i = 0U; i < sizeof parts / sizeof parts[0]; ++i) {
        const double width = 0.5 / parts[i];
        const CpCopperNet net = draw_long_neck(width, 1.2, 0.0, i % 2U == 0U ? 0.0 : 0.4, 0.06);
        solve_copper(&net, &answer);
        const double density = 0.06 / (width * 1e-3 * 35e-6);
        check(is_in_neck(density, 2.0, 3.2), "narrow copper: density");
    }
}

/* A neck of 1.25 windows or longer has its own density, also at the worst place
 * for the steps of the window, which is 1/8 of the window beside the middle. */
static void test_short_necks(void)
{
    static const double widths[2] = {0.025, 0.1};
    static const double lengths[2] = {0.625, 0.75};
    static const double turns[2] = {0.0, 0.7854};
    for (size_t i = 0U; i < 4U; ++i) {
        const double width = widths[(i + i / 2U) % 2U];
        const double shift = i < 2U ? 0.03125 : 0.0625;
        const CpCopperNet net = draw_long_neck(width, lengths[i % 2U], shift,
                                               turns[i / 2U], 0.06);
        const double density = 0.06 / (width * 1e-3 * 35e-6);
        solve_copper(&net, &answer);
        check(is_in_neck(density, 2.0, 2.0 + lengths[i % 2U]), "short neck: density");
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
    CpCopperNet net = make_net(1U, 0.2);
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
    solve_copper(&net, &answer);
    check(is_in_neck(0.660 * 0.06 / (0.1e-3 * 35e-6), 2.0, 2.25), "neck of half a window");
    /* The highest mean is where both necks are in the window. In the second drawing,
     * its middle has a low density. */
    for (size_t i = 0U; i < 2U; ++i) {
        const double density = pairs[i][2] * 0.06 / (0.025e-3 * 35e-6);
        net = draw_two_necks(pairs[i][0], pairs[i][1]);
        solve_copper(&net, &answer);
        check(is_in_neck(density, 2.0, 2.0 + 2.0 * pairs[i][0] + pairs[i][1]), "two short necks");
    }
}

/* A track of 0.18 mm with a neck of 0.4 mm x 0.09 mm beside a way of 3 mm. The two ways divide the
 * current by their squares. An older version gave a range that ended 11 % too low. The guide can
 * be at another place of the track, because the track has half of this density. */
static void test_neck_beside_way(void)
{
    const double track = 18.2 / 0.18 + 0.4 / 0.09;
    const double way = 18.6 / 3.0;
    const double density = way / (way + track) / (0.09e-3 * 35e-6);
    clear_drawing(0.0);
    add_shape(box(0U, 0.0, 0.91, 9.1, 1.09));
    add_shape(box(0U, 9.5, 0.91, 18.6, 1.09));
    add_shape(box(0U, 9.0, 0.955, 9.6, 1.045));
    add_shape(box(0U, -0.2, 2.0, 18.8, 5.0));
    for (int i = 0; i < 2; ++i) {
        const double left = i == 0 ? -0.2 : 18.6;
        add_shape(box(0U, left, 0.91, left + 0.2, 5.0));
        add_pad(box(0U, left, 0.91, left + 0.2, 5.0), 0U, (uint32_t)i);
    }
    add_terminal(0.0);
    add_terminal(1.0);
    CpCopperNet net = make_net(1U, 0.1);
    drawing.sheets[0].thickness = exactly(35e-6);
    net.window_nm = 320000;
    net.max_cells = 30000U;
    solve_copper(&net, &answer);
    check(can_guide(&answer.density_guide, density), "a neck beside a wide way");
}

int main(void)
{
    test_narrow_copper();
    test_short_necks();
    test_neck_means();
    test_neck_beside_way();
    if (failures > 0) {
        printf("%d calc_copper_necks checks failed\n", failures);
        return 1;
    }
    printf("calc_copper_necks tests passed\n");
    return 0;
}
