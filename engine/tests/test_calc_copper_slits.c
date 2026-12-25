/* Tests for the highest current density at places that large squares hide: the end of a
 * narrow slit, and a bend with nearly the density of a neck. */
#include <math.h>
#include <stdio.h>
#include "test_calc_copper_drawing.h"

static CpCopperAnswer answer;

/* A track of 1 mm with a square bend and then a neck of 2 mm with long tapers. The
 * neck starts 6 mm behind the bend, so each place has its own exact density. The highest
 * mean in a window of 0.1 mm at the bend is 2.596 times the density in the track, from a
 * conformal map (see test_calc_copper_density.c). */
static void solve_bend_and_neck(double neck)
{
    const double right = 8.137;
    const double top = 14.071;
    const double middle = right - 0.5;
    const double points[14][2] = {
        {0.0, 0.0}, {right, 0.0}, {right, 3.0}, {middle + 0.5 * neck, 7.0},
        {middle + 0.5 * neck, 9.0}, {right, 13.0}, {right, top}, {right - 1.0, top},
        {right - 1.0, 13.0}, {middle - 0.5 * neck, 9.0}, {middle - 0.5 * neck, 7.0},
        {right - 1.0, 3.0}, {right - 1.0, 1.0}, {0.0, 1.0}
    };
    clear_drawing(0.37);
    add_shape(polygon(0U, points, 14U));
    add_pad(box(0U, 0.0, 0.0, 0.2, 1.0), 0U, 0U);
    add_pad(box(0U, right - 1.0, top - 0.2, right, top), 0U, 1U);
    add_terminal(0.0);
    add_terminal(1.0);
    CpCopperNet net = make_net(1U, 0.3);
    drawing.sheets[0].thickness = exactly(35e-6);
    net.window_nm = 100000;
    solve_copper(&net, &answer);
}

static void test_bend_and_neck(void)
{
    static const double necks[2] = {0.34, 0.46};
    for (uint32_t i = 0U; i < 2U; ++i) {
        const double neck = necks[i];
        const double density = fmax(2.596, 1.0 / neck) / (1e-3 * 35e-6);
        solve_bend_and_neck(neck);
        const CpSheetGuide *guide = &answer.density_guide;
        const double away = fmin(distance_to(guide, 7.137, 1.0), distance_to(guide, 7.637, 8.0));
        printf("bend and neck: %.1f A/mm2, guide %.1f at %.3f mm\n", 1e-6 * density,
               1e-6 * guide->value, away);
        check((bool)(can_guide(guide, density) && away < 1.2), "bend and neck: density");
    }
}

/* Two slits in the edge of a track of 5 mm, 8 mm from each other. For a slit without
 * width and with the depth d in a track of the width w, the exact density at the
 * distance r from its end is K / sqrt(2 pi r), where K is the density in the track
 * times sqrt(2 w tan(pi d / (2 w))). This is the known formula for a crack. The highest
 * mean in a window of the side s is 1.994 K / sqrt(2 pi s), from an integral. With the
 * widths here, it is 1 to 3 % higher. */
static double solve_slits(double width, double depth, double turn, double shift)
{
    const double track = 5.0;
    const double window = 0.05;
    const double at[2] = {8.0, 16.0 + shift};
    const double first = track - depth / 1.15;
    const double second = track - depth;
    const double half = 0.5 * width;
    const double points[12][2] = {
        {0.0, 0.0}, {28.5, 0.0}, {28.5, track}, {at[1] + half, track}, {at[1] + half, second},
        {at[1] - half, second}, {at[1] - half, track}, {at[0] + half, track},
        {at[0] + half, first}, {at[0] - half, first}, {at[0] - half, track}, {0.0, track}
    };
    clear_drawing(turn);
    add_shape(polygon(0U, points, 12U));
    add_pad(box(0U, 0.0, 0.0, 0.2, track), 0U, 0U);
    add_pad(box(0U, 28.3, 0.0, 28.5, track), 0U, 1U);
    add_terminal(0.0);
    add_terminal(1.0);
    CpCopperNet net = make_net(1U, 0.2);
    drawing.sheets[0].thickness = exactly(35e-6);
    net.window_nm = 50000;
    solve_copper(&net, &answer);
    const double end = 1.994 * sqrt(track / test_pi * tan(0.5 * test_pi * depth / track) / window);
    return end / (track * 1e-3 * 35e-6);
}

/* The end of the deeper slit must not stay hidden behind the other one, also if the
 * squares of the first network close it. */
static void test_slits(void)
{
    static const struct {
        double width;
        double depth;
        double turn;
        double shift;
    } slits[] = {
        {0.0125, 0.69, 0.0, 0.0}, {0.0075, 0.69, 0.37, 0.3}, {0.0125, 0.3, 0.74, 0.3}
    };
    for (size_t i = 0U; i < sizeof slits / sizeof slits[0]; ++i) {
        const double density = solve_slits(slits[i].width, slits[i].depth, slits[i].turn,
                                           slits[i].shift);
        const CpSheetGuide *guide = &answer.density_guide;
        const double away = distance_to(guide, 16.0 + slits[i].shift, 5.0 - slits[i].depth);
        printf("slits of %.4f mm, turn %.2f: formula %.2f A/mm2, guide %.2f at %.3f mm\n",
               slits[i].width, slits[i].turn, 1e-6 * density, 1e-6 * guide->value, away);
        check((bool)(can_guide(guide, density) && away < 0.1),
              "slits: density at the end of the deeper one");
    }
}

int main(void)
{
    test_bend_and_neck();
    test_slits();
    if (failures > 0) {
        printf("%d calc_copper_slits checks failed\n", failures);
        return 1;
    }
    printf("calc_copper_slits tests passed\n");
    return 0;
}
