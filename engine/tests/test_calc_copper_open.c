/* Tests for a net whose copper does not join its terminals. */
#include <stdio.h>
#include "test_calc_copper_drawing.h"

static CpCopperAnswer answer;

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
        CpCopperNet net = make_net(1U, 0.2);
        drawing.sheets[0].thickness = exactly(35e-6);
        net.window_nm = 500000;
        solve_copper(&net, &answer);
        check((bool)(refused(&answer.drop[1], CP_CALC_REASON_INVALID_INPUT)
                     && answer.open_terminal == 1U), "two tracks without a connection");
    }
}

int main(void)
{
    test_no_path();
    if (failures > 0) {
        printf("%d calc_copper_open checks failed\n", failures);
        return 1;
    }
    printf("calc_copper_open tests passed\n");
    return 0;
}
