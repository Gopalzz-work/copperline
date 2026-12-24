/* Tests for the highest current density in a narrow bridge over a slit. The two sides of the slit
 * are wide copper, so large squares close the slit and hide the bridge. */
#include <math.h>
#include <stdio.h>
#include "test_calc_copper_drawing.h"

/* Lengths are in mm. A hairpin has two arms with a slit between them and wide copper at one
 * end. A current of 1 A goes from the open end of one arm to that of the other one. */
typedef struct {
    double arm;    /* The width of an arm. */
    double length; /* From the open end to the end of the slit. */
    double slit;
    double bridge; /* The width of the bridge. */
    double place;  /* Its distance from the end of the slit. */
    double lean;   /* It goes over the slit by this many times the width of the slit aside. */
    double window;
    double edge; /* The tolerance. */
    double turn;
    double low; /* The range in A/mm2 with 131072 squares and a target of 1 to 3 %. */
    double high;
    uint32_t most[2]; /* The number of squares, for two solutions. */
    bool known;       /* The second one has squares that are small enough for the bridge. */
} Hairpin;

static const Hairpin hairpins[] = {
    {3.9, 29.7, 0.485, 0.058, 5.46, 0.0, 0.388, 0.0, 0.0, 118.9, 138.0, {3000U, 15000U},
     true},
    {3.9, 29.7, 0.485, 0.058, 5.46, 0.0, 0.388, 0.0, 0.37, 116.3, 141.3, {3000U, 12000U},
     true},
    {3.9, 29.7, 0.485, 0.058, 12.3, 0.3, 0.388, 0.0, 0.74, 178.8, 209.5, {3000U, 8000U},
     true},
    {4.0, 60.0, 0.3, 0.05, 4.0, 0.0, 0.24, 0.0, 0.0, 132.5, 154.2, {3000U, 15000U},
     true},
    {3.43, 23.9, 0.481, 0.054, 1.88, -0.07, 0.244, 0.0, 0.0, 78.0, 91.5, {3000U, 8000U},
     true},
    {1.57, 61.6, 0.118, 0.024, 24.44, 0.0, 0.084, 0.0, 0.0, 821.9, 1047.2, {3000U, 8000U},
     false},
    {2.0, 8.0, 0.15, 0.1, 3.0, 0.0, 0.12, 0.05, 0.0, 143.0, 167.0, {8000U, 15000U}, false},
    {3.9, 29.7, 0.3, 0.1, 5.46, 0.0, 0.24, 0.05, 0.0, 106.0, 130.0, {3000U, 20000U}, false},
    {3.9, 29.7, 0.3, 0.1, 5.46, 0.0, 0.24, 0.01, 0.0, 106.0, 130.0, {3000U, 15000U}, true}
};
static CpCopperAnswer answer;

static CpCopperNet draw_hairpin(const Hairpin *pin)
{
    static const double deep = 0.3; /* The part of the bridge in each arm. */
    const double arm = pin->arm;
    const double other = arm + pin->slit;
    const double end = pin->length + arm;
    const double left = pin->length - pin->place - pin->bridge;
    const double right = left + pin->bridge;
    const double aside = pin->lean * (0.5 * pin->slit + deep);
    const double bridge[4][2] = {
        {left - aside, arm - deep}, {right - aside, arm - deep},
        {right + aside, other + deep}, {left + aside, other + deep}
    };
    clear_drawing(pin->turn);
    add_shape(box(0U, 0.0, 0.0, end, arm));
    add_shape(box(0U, 0.0, other, end, other + arm));
    add_shape(box(0U, pin->length, 0.0, end, other + arm));
    add_shape(polygon(0U, bridge, 4U));
    add_pad(box(0U, 0.0, 0.0, 1.0, arm), 0U, 0U);
    add_pad(box(0U, 0.0, other, 1.0, other + arm), 0U, 1U);
    add_terminal(0.0);
    add_terminal(1.0);
    CpCopperNet net = make_net(1U, 0.3);
    drawing.sheets[0].thickness = exactly(35e-6);
    net.window_nm = (int32_t)lround(pin->window * 1e6);
    net.edge = exactly(1e-3 * pin->edge);
    return net;
}

/* A track goes into a strip of 3 mm. A second strip is beside it and joined at the far end, so
 * the slit between them is parallel to the current. A bridge of 0.03 mm goes over the slit. */
static void test_parallel_slit(void)
{
    static const double density = 132.5e6; /* 118 to 147 A/mm2 with 131072 squares. */
    clear_drawing(0.0);
    add_shape(box(0U, 0.0, 1.25, 100.1, 1.75));
    add_shape(box(0U, 100.0, 0.0, 115.0, 3.0));
    add_shape(box(0U, 100.0, 3.25, 115.0, 5.25));
    add_shape(box(0U, 112.0, 0.0, 115.0, 5.25));
    add_shape(box(0U, 104.97, 2.7, 105.0, 3.55));
    add_pad(box(0U, 0.0, 1.25, 0.3, 1.75), 0U, 0U);
    add_pad(box(0U, 114.5, 0.0, 115.0, 2.4), 0U, 1U);
    add_terminal(0.0);
    add_terminal(1.0);
    CpCopperNet net = make_net(1U, 0.02);
    drawing.sheets[0].thickness = exactly(35e-6);
    net.window_nm = 200000;
    net.max_cells = 15000U;
    cp_copper_solve(&work, &net, &answer);
    printf("slit parallel to the current: %.0f A/mm2, calculated %.0f to %.0f\n",
           1e-6 * density, 1e-6 * answer.density.low, 1e-6 * answer.density.high);
    check((bool)(contains(&answer.density, density)
                 || refused(&answer.density, CP_CALC_REASON_NOT_CONVERGED)),
          "a bridge over a slit parallel to the current: density");
}

/* With few squares, the density can be NOT CHECKED. A range that does not contain the density
 * of the bridge is never right. */
static void test_bridges(void)
{
    for (size_t i = 0U; i < sizeof hairpins / sizeof hairpins[0]; ++i) {
        const Hairpin *pin = &hairpins[i];
        const double density = 0.5e6 * (pin->low + pin->high);
        for (size_t k = 0U; k < 2U; ++k) {
            CpCopperNet net = draw_hairpin(pin);
            net.max_cells = pin->most[k];
            cp_copper_solve(&work, &net, &answer);
            printf("bridge %u, %u squares: %.0f A/mm2, calculated %.0f to %.0f\n", (unsigned)i,
                   (unsigned)pin->most[k], 1e-6 * density, 1e-6 * answer.density.low,
                   1e-6 * answer.density.high);
            check((bool)(contains(&answer.density, density)
                         || refused(&answer.density, CP_CALC_REASON_NOT_CONVERGED)),
                  "a bridge over a slit: density");
        }
        check((bool)(!pin->known || contains(&answer.density, density)),
              "a bridge over a slit: enough squares");
    }
}

/* A bridge with so many points that the search cannot draw it. */
static void test_fine_edge(void)
{
    const Hairpin *pin = &hairpins[0];
    const double density = 0.5e6 * (pin->low + pin->high);
    const double left = pin->length - pin->place - pin->bridge;
    (void)draw_hairpin(pin);
    drawing.shape_count--;
    CpCopperShape bridge = polygon(0U, NULL, 0U);
    for (int i = 0; i < 1600; ++i) {
        const bool up = (bool)(i < 800);
        const double part = (double)(up ? i : 1599 - i) / 799.0;
        add_point(up ? left + pin->bridge : left, pin->arm - 0.3 + part * (pin->slit + 0.6));
    }
    bridge.point_count = 1600U;
    add_shape(bridge);
    CpCopperNet net = make_net(1U, 0.3);
    drawing.sheets[0].thickness = exactly(35e-6);
    net.window_nm = (int32_t)lround(pin->window * 1e6);
    net.max_cells = 15000U;
    cp_copper_solve(&work, &net, &answer);
    check((bool)(contains(&answer.density, density)
                 || refused(&answer.density, CP_CALC_REASON_NOT_CONVERGED)),
          "a bridge with many points");
}

/* The same slit without a bridge has a density, so the search does not refuse each slit. */
static void test_open_slit(void)
{
    CpCopperNet net = draw_hairpin(&hairpins[0]);
    drawing.shape_count--;
    net.drawing.shape_count = drawing.shape_count;
    net.max_cells = 15000U;
    cp_copper_solve(&work, &net, &answer);
    check((bool)(answer.density.state == CP_CALC_CALCULATED
                 && answer.density.high < 40e6), "a slit without a bridge");
}

int main(void)
{
    test_bridges();
    test_parallel_slit();
    test_fine_edge();
    test_open_slit();
    if (failures > 0) {
        printf("%d calc_copper_bridges checks failed\n", failures);
        return 1;
    }
    printf("calc_copper_bridges tests passed\n");
    return 0;
}
