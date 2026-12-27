/* Tests for the search for narrow copper in the drawn shapes: which narrow copper cannot carry a
 * current from one side to the other, and how many edges the search can hold. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "test_calc_copper_drawing.h"

enum {
    LAYERS = CP_COPPER_MAX_LAYERS,
    OUTLINE = 40000 /* Points. The shapes of all layers use them together. */
};

static CpCopperAnswer answer;
static CpBoardPoint outline[OUTLINE];
static CpCopperShape rings[LAYERS];
static CpCopperSheet sheets[LAYERS];

static void solve(double window, uint32_t max_cells) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpCopperNet net = make_net(1U, 0.3);
    drawing.sheets[0].thickness = exactly(35e-6);
    net.window_nm = (int32_t)lround(1e6 * window);
    net.max_cells = max_cells;
    solve_copper(&net, &answer);
}

/* The squares that the search still takes as narrow copper after the last solution. */
static uint32_t count_narrow(void)
{
    uint32_t count = 0U;
    for (uint32_t i = 0U; i < work.tree.count; ++i) {
        count += work.tree.cells[i].child == CP_TREE_NONE && work.narrow[i] != 0U ? 1U : 0U;
    }
    return count;
}

/* With few squares, only narrow copper that carries a current stays in squares that are too
 * large. */
static void check_narrow(bool carries, uint32_t max_cells, const char *label) // NOLINT(bugprone-easily-swappable-parameters)
{
    solve(0.5, max_cells);
    const uint32_t count = count_narrow();
    printf("%s: %u narrow of %u squares\n", label, (unsigned)count, (unsigned)answer.sheet.cells);
    check((bool)(answer.power.state == CP_CALC_CALCULATED && (count > 0U) == carries), label);
}

/* Lengths are in mm. A plate with a slit from the top. The current goes around the slit. */
static void draw_slit(double turn)
{
    clear_drawing(turn);
    add_shape(box(0U, 0.0, 0.0, 8.0, 2.0));
    add_shape(box(0U, 0.0, 0.0, 3.0, 8.0));
    add_shape(box(0U, 5.0, 0.0, 8.0, 8.0));
    add_pad(box(0U, 0.0, 7.0, 3.0, 8.0), 0U, 0U);
    add_pad(box(0U, 5.0, 7.0, 8.0, 8.0), 0U, 1U);
    add_terminal(0.0);
    add_terminal(1.0);
}

/* A very narrow and short tip joins only one side of the slit. If it touches the other side, it
 * carries a current. */
static void test_tip(void)
{
    draw_slit(0.4);
    add_shape(box(0U, 2.9, 6.0, 3.1, 6.004));
    check_narrow(false, 6000U, "a tip on one side");
    draw_slit(0.4);
    add_shape(box(0U, 2.9, 6.0, 5.1, 6.004));
    check_narrow(true, 3000U, "a bridge over the slit");
}

/* The copper gets as narrow as its squares at each sharp corner. A second notch opposite to
 * the first one leaves a narrow neck. */
static void test_corner(void)
{
    static const double one[7][2] = {{0.0, 0.0}, {10.0, 0.0}, {10.0, 4.0}, {6.0, 4.0},
                                     {5.0, 2.0}, {4.5, 4.0}, {0.0, 4.0}};
    static const double two[10][2] = {{0.0, 0.0}, {4.4, 0.0}, {5.0, 1.996}, {5.8, 0.0},
                                      {10.0, 0.0}, {10.0, 4.0}, {6.0, 4.0}, {5.0, 2.0},
                                      {4.5, 4.0}, {0.0, 4.0}};
    for (int i = 0; i < 2; ++i) {
        const bool neck = (bool)(i == 1);
        clear_drawing(0.3);
        add_shape(neck ? polygon(0U, two, 10U) : polygon(0U, one, 7U));
        add_shape(box(0U, 0.0, 3.0, 1.0, 6.0));
        add_shape(box(0U, 9.0, 3.0, 10.0, 6.0));
        add_shape(box(0U, 0.0, 5.0, 10.0, 6.0));
        add_pad(box(0U, 0.0, 0.0, 0.2, 4.0), 0U, 0U);
        add_pad(box(0U, 9.8, 0.0, 10.0, 4.0), 0U, 1U);
        add_terminal(0.0);
        add_terminal(1.0);
        check_narrow(neck, neck ? 3000U : 6000U, neck ? "two corners with a neck" : "a corner");
    }
}

/* A strip beside a pad has the potential of the pad along its side. If the strip goes on to
 * other copper, it carries a current. */
static void test_strip(void)
{
    for (int i = 0; i < 2; ++i) {
        const bool longer = (bool)(i == 1);
        draw_slit(0.0);
        add_shape(box(0U, 3.4, 5.0, 4.6, 6.004));
        add_shape(box(0U, 4.0, 5.2, 5.1, 5.8));
        add_pad(box(0U, 3.4, 5.0, 4.6, 6.0), 0U, 2U);
        add_terminal(0.2);
        if (longer) {
            add_shape(box(0U, 2.9, 6.0, 3.5, 6.004));
        }
        check_narrow(longer, longer ? 3000U : 6000U,
                     longer ? "a strip that goes on" : "a strip beside a pad");
    }
}

/* Two discs overlap by 0.2 um, so there is a neck of 0.063 mm between two round edges. A second
 * way joins the discs. The search does not find this neck, and an older version gave a range for
 * the density that was too low. solve() proves that the density has no range. */
static void test_round_neck(void)
{
    static const double middle = 9.9998;
    clear_drawing(0.0);
    add_shape(disc(0U, 0.0, 0.0, 10.0));
    add_shape(disc(0U, middle, 0.0, 10.0));
    add_shape(box(0U, -1.5, -12.0, 1.5, 0.0));
    add_shape(box(0U, middle - 1.5, -12.0, middle + 1.5, 0.0));
    add_shape(box(0U, -1.5, -12.0, middle + 1.5, -8.0));
    add_shape(box(0U, -64.5, -0.25, -4.0, 0.25));
    add_pad(box(0U, -64.5, -0.25, -64.2, 0.25), 0U, 0U);
    add_pad(box(0U, middle + 3.0, -1.0, middle + 4.0, 1.0), 0U, 1U);
    add_terminal(0.0);
    add_terminal(1.0);
    solve(0.05, 15000U);
    /* With small squares, another implementation gives 122.0 to 129.1 squares. The range here must
     * contain these values, and it can be 20 % wider at each end. */
    const double low = answer.drop[1].low / CP_COPPER_RESISTIVITY * 35e-6;
    const double high = answer.drop[1].high / CP_COPPER_RESISTIVITY * 35e-6;
    printf("two discs: %.1f to %.1f squares\n", low, high);
    check((bool)(answer.drop[1].state == CP_CALC_CALCULATED && low <= 122.0 && low >= 0.8 * 122.0
                 && high >= 129.1 && high <= 1.2 * 129.1), "a neck between two discs");
}

/* All layers use one outline. Each layer adds its lines to the list, so this list can need
 * more room than the points. */
static void solve_layers(uint32_t layers)
{
    CpCopperNet net = make_net(1U, 0.3);
    for (uint32_t i = 0U; i < layers; ++i) {
        const CpCopperShape ring = {CP_COPPER_POLYGON, (uint8_t)i, {0, 0}, {0, 0}, 0, 0U, OUTLINE};
        rings[i] = ring;
        sheets[i].thickness = exactly(35e-6);
        sheets[i].distance = exactly(0.1e-3);
    }
    net.drawing.shapes = rings;
    net.drawing.shape_count = layers;
    net.drawing.points = outline;
    net.drawing.point_count = OUTLINE;
    net.sheets = sheets;
    net.sheet_count = layers;
    net.window_nm = 2000000;
    net.max_cells = 3000U;
    solve_copper(&net, &answer);
}

static void test_edges(void)
{
    static const char reason[] = "copper edges: at most 1048576 in all layers and pads";
    for (uint32_t i = 0U; i < (uint32_t)OUTLINE; ++i) {
        const double angle = 2.0 * test_pi * (double)i / (double)OUTLINE;
        outline[i].x = (int32_t)lround(40e6 * cos(angle));
        outline[i].y = (int32_t)lround(40e6 * sin(angle));
    }
    for (int i = 0; i < 2; ++i) {
        const uint32_t layers = i == 0 ? (uint32_t)LAYERS : 2U;
        clear_drawing(0.0);
        add_hole(-20.0, 0.0, 1.0, (uint8_t)(layers - 1U), exactly(25e-6));
        add_pad(disc(0U, 20.0, 0.0, 5.0), 0U, 0U);
        add_pad(disc(0U, -20.0, 5.0, 5.0), 0U, 1U);
        add_terminal(0.0);
        add_terminal(1.0);
        solve_layers(layers);
        const bool full = (bool)(refused(&answer.power, CP_CALC_REASON_INVALID_INPUT)
                                 && strcmp(answer.power.subject, reason) == 0);
        check(i == 0 ? full
                     : (bool)(answer.power.state == CP_CALC_CALCULATED), "edges of all layers");
    }
}

int main(void)
{
    test_tip();
    test_corner();
    test_strip();
    test_round_neck();
    test_edges();
    if (failures > 0) {
        printf("%d calc_copper_local checks failed\n", failures);
        return 1;
    }
    printf("calc_copper_local tests passed\n");
    return 0;
}
