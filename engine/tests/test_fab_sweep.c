/* Unit tests for the exact comparison of the copper of a pad with the shape of the board.
 * The expected results come from the sizes of the shapes, and not from the comparison. */
#include <math.h>
#include <stdio.h>
#include "../src/fab_sweep.h"

enum { ROUNDS = 400, STEP = 6500, MANY = CP_FAB_SWEEP_ACTIVE / 2 + 1 };

static const double pi = 3.14159265358979323846;
static int failures = 0;
static CpFabSweep sweep;
static CpGerberGrid grid;
static CpGerberStore store;
static unsigned random_state = 71U;

static void check(bool ok, const char *label)
{
    if (!ok) {
        failures++;
        printf("FAIL %s\n", label);
    }
}

static double pick(double low, double high)
{
    random_state = random_state * 1664525U + 1013904223U;
    return low + (high - low) * (double)(random_state >> 8U) / 16777216.0;
}

static void start(int way)
{
    const CpFabLocal middle = {0.0, 0.0};
    grid.steps = 0U;
    grid.incomplete = false;
    cp_fab_sweep_start(&sweep, &grid, middle, way);
}

static CpFabLocal turned(double x, double y, double angle)
{
    CpFabLocal at = {x * cos(angle) - y * sin(angle), x * sin(angle) + y * cos(angle)};
    return at;
}

/* A rectangle, after a turn around 0 0. */
typedef struct {
    double left;
    double low;
    double right;
    double high;
} Box;

static void add_box(CpFabSet set, const Box *box, double angle, double radius)
{
    const CpFabLocal corners[4] = {turned(box->left, box->low, angle), turned(box->right, box->low, angle),
                                   turned(box->right, box->high, angle), turned(box->left, box->high, angle)};
    if (!(box->right > box->left) || !(box->high > box->low)) {
        return;
    }
    cp_fab_sweep_outline(&sweep, set, !(radius > 0.0), radius);
    for (size_t i = 0U; i < 4U; ++i) {
        cp_fab_sweep_side(&sweep, corners[i], corners[(i + 1U) % 4U]);
    }
    cp_fab_sweep_end(&sweep);
}

static CpFabSwept compare_all(void)
{
    return cp_fab_sweep_compare(&sweep, CP_FAB_SWEEP_EXTRA | CP_FAB_SWEEP_MISSING, 0.0, STEP);
}

/* Four pieces around a window. They cover each other. */
static void add_frame(const Box *box, const Box *window, double angle)
{
    const Box parts[4] = {{box->left, box->low, window->left, box->high}, {window->right, box->low, box->right, box->high},
                          {box->left, box->low, box->right, window->low}, {box->left, window->high, box->right, box->high}};
    for (size_t i = 0U; i < 4U; ++i) {
        add_box(CP_FAB_SET_IMAGE, &parts[i], angle, 0.0);
    }
}

/* A window at a random place. The depth is the distance of its deepest place from the edge
 * of the rectangle. */
static void test_windows(void)
{
    int found = 0;
    int same = 0;
    int wrong = 0;
    for (int i = 0; i < ROUNDS; ++i) {
        const Box box = {-pick(1.0e5, 2.0e6), -pick(1.0e5, 2.0e6), pick(1.0e5, 2.0e6), pick(1.0e5, 2.0e6)};
        double angle = pick(0.0, 2.0 * pi);
        double half = i % 4 == 0 ? pick(5.0, 100.0) : pick(100.0, 9.0e4);
        CpFabLocal at = {pick(box.left + half, box.right - half), pick(box.low + half, box.high - half)};
        if (i % 3 == 0) {
            /* Near the left edge the window can be a notch that the tolerance permits. */
            at.x = box.left + half + pick(0.0, 7000.0);
            half = fmin(half, 4000.0);
        }
        const Box window = {at.x - half, at.y - half, at.x + half, at.y + half};
        double depth = 0.0;
        for (int k = 0; k <= 400; ++k) {
            double x = window.left + 2.0 * half * (double)(k % 21) / 20.0;
            double y = window.low + 2.0 * half * (double)(k / 21) / 19.0;
            depth = fmax(depth, fmin(fmin(x - box.left, box.right - x), fmin(y - box.low, box.high - y)));
        }
        start(i % CP_FAB_SWEEP_WAYS);
        add_box(CP_FAB_SET_BOARD, &box, angle, 0.0);
        add_frame(&box, &window, angle);
        CpFabSwept result = compare_all();
        if (fabs(depth - STEP) > 300.0) {
            wrong += result != (depth > STEP ? CP_FAB_SWEEP_OTHER : CP_FAB_SWEEP_SAME) ? 1 : 0;
            found += depth > STEP ? 1 : 0;
            same += depth < STEP ? 1 : 0;
        }
    }
    check(wrong == 0, "windows at random places");
    check(found > ROUNDS / 2 && same > 10, "enough windows and enough notches");
}

/* The four pieces without a window, and the same with a slit or with more copper. */
static void test_edges(void)
{
    const Box box = {-1.0e6, -5.0e5, 1.0e6, 5.0e5};
    const Box closed = {2.0e5, 1.0e5, 2.0e5, 1.0e5};
    const Box slit = {2.0e5, -5.0e5, 2.00010e5, 5.0e5};
    for (int i = 0; i < 90; ++i) {
        double angle = (double)i * pi / 45.0;
        start(0);
        add_box(CP_FAB_SET_BOARD, &box, angle, 0.0);
        add_frame(&box, &closed, angle);
        check(compare_all() == CP_FAB_SWEEP_SAME, "pieces that touch");
        start(0);
        add_box(CP_FAB_SET_BOARD, &box, angle, 0.0);
        add_frame(&box, &slit, angle);
        check(compare_all() == CP_FAB_SWEEP_OTHER, "a slit of 10 nm");
    }
    for (int more = -9000; more <= 9000; more += 1500) {
        double change = (double)more;
        const Box other = {box.left - change, box.low, box.right, box.high};
        bool small = fabs(change) < STEP;
        start(0);
        add_box(CP_FAB_SET_BOARD, &box, 0.3, 0.0);
        add_box(CP_FAB_SET_IMAGE, &other, 0.3, 0.0);
        check((compare_all() == CP_FAB_SWEEP_SAME) == small, "another edge");
        start(0);
        add_box(CP_FAB_SET_BOARD, &box, 0.3, 0.0);
        add_box(CP_FAB_SET_IMAGE, &other, 0.3, 0.0);
        unsigned kind = change > 0.0 ? CP_FAB_SWEEP_MISSING : CP_FAB_SWEEP_EXTRA;
        check(cp_fab_sweep_compare(&sweep, kind, 0.0, STEP) == CP_FAB_SWEEP_SAME, "only the other kind of difference");
    }
    start(0);
    add_box(CP_FAB_SET_BOARD, &box, 0.3, 0.0);
    check(compare_all() == CP_FAB_SWEEP_OTHER, "no copper");
    start(0);
    add_box(CP_FAB_SET_IMAGE, &box, 0.3, 0.0);
    check(compare_all() == CP_FAB_SWEEP_OTHER, "no shape");
    start(0);
    check(compare_all() == CP_FAB_SWEEP_SAME, "nothing");
}

/* Round shapes: a point and a line with a radius, a ring, and a shape that a margin made
 * smaller. */
static void test_round(void)
{
    const CpFabLocal zero = {0.0, 0.0};
    const CpFabLocal end = {8.0e5, 3.0e5};
    const Box box = {-5.0e5, -4.0e5, 5.0e5, 4.0e5};
    const Box smaller = {-4.5e5, -3.5e5, 4.5e5, 3.5e5};
    const Box wrong = {-4.5e5, -3.5e5, 4.5e5, 3.4e5};
    for (int i = 0; i < 2; ++i) {
        start(0);
        cp_fab_sweep_ring(&sweep, CP_FAB_SET_BOARD, zero, 5.0e5, 0.0);
        cp_fab_sweep_outline(&sweep, CP_FAB_SET_IMAGE, false, i == 0 ? 5.0e5 : 5.1e5);
        cp_fab_sweep_side(&sweep, zero, zero);
        cp_fab_sweep_end(&sweep);
        check((compare_all() == CP_FAB_SWEEP_SAME) == (i == 0), "a circle");
        start(0);
        cp_fab_sweep_ring(&sweep, CP_FAB_SET_BOARD, zero, 5.0e5, 2.0e5);
        cp_fab_sweep_ring(&sweep, CP_FAB_SET_IMAGE, zero, 5.0e5, i == 0 ? 2.0e5 : 0.0);
        check((compare_all() == CP_FAB_SWEEP_SAME) == (i == 0), "a ring");
        start(0);
        cp_fab_sweep_outline(&sweep, CP_FAB_SET_BOARD, false, 2.0e5);
        cp_fab_sweep_side(&sweep, zero, end);
        cp_fab_sweep_end(&sweep);
        cp_fab_sweep_outline(&sweep, CP_FAB_SET_IMAGE, false, 2.0e5);
        cp_fab_sweep_side(&sweep, i == 0 ? end : zero, zero);
        cp_fab_sweep_end(&sweep);
        check((compare_all() == CP_FAB_SWEEP_SAME) == (i == 0), "a line");
        start(0);
        add_box(CP_FAB_SET_BOARD, &box, 0.7, 0.0);
        add_box(CP_FAB_SET_IMAGE, i == 0 ? &smaller : &wrong, 0.7, 0.0);
        check((cp_fab_sweep_compare(&sweep, CP_FAB_SWEEP_EXTRA | CP_FAB_SWEEP_MISSING, 5.0e4, STEP)
               == CP_FAB_SWEEP_SAME) == (i == 0), "a smaller shape");
    }
    /* A contour with a radius has round corners outside, and its middle is empty. */
    start(0);
    add_box(CP_FAB_SET_BOARD, &box, 0.7, 2.0e4);
    add_box(CP_FAB_SET_IMAGE, &box, 0.7, 2.0e4);
    check(compare_all() == CP_FAB_SWEEP_SAME, "a frame");
    start(0);
    add_box(CP_FAB_SET_BOARD, &box, 0.7, 2.0e4);
    add_box(CP_FAB_SET_BOARD, &box, 0.7, 0.0);
    add_box(CP_FAB_SET_IMAGE, &box, 0.7, 2.0e4);
    check(compare_all() == CP_FAB_SWEEP_OTHER, "a frame that is not filled");
}

/* These have no result, so they are never the same. */
static void test_unknown(void)
{
    const Box box = {-1.0e6, -5.0e5, 1.0e6, 5.0e5};
    const CpFabLocal corners[3] = {{0.0, 0.0}, {3.0e5, 0.0}, {0.0, 3.0e5}};
    const double level = -0.2718281828;
    start(0);
    add_box(CP_FAB_SET_BOARD, &box, level, 0.0);
    add_box(CP_FAB_SET_IMAGE, &box, level, 0.0);
    check(compare_all() == CP_FAB_SWEEP_FLAT, "a side with the direction of the line");
    start(1);
    add_box(CP_FAB_SET_BOARD, &box, level, 0.0);
    add_box(CP_FAB_SET_IMAGE, &box, level, 0.0);
    check(compare_all() == CP_FAB_SWEEP_SAME, "the next direction");
    /* A contour that goes two times around its places. */
    for (int i = 0; i < 2; ++i) {
        CpFabSet set = i == 0 ? CP_FAB_SET_IMAGE : CP_FAB_SET_BOARD;
        start(0);
        add_box(CP_FAB_SET_BOARD, &box, 0.0, 0.0);
        add_box(CP_FAB_SET_IMAGE, &box, 0.0, 0.0);
        cp_fab_sweep_outline(&sweep, set, true, 0.0);
        for (size_t k = 0U; k < 6U; ++k) {
            cp_fab_sweep_side(&sweep, corners[k % 3U], corners[(k + 1U) % 3U]);
        }
        cp_fab_sweep_end(&sweep);
        check(compare_all() == CP_FAB_SWEEP_UNKNOWN, "a contour that covers itself");
    }
    start(0);
    cp_fab_sweep_outline(&sweep, CP_FAB_SET_IMAGE, false, 1.0e4);
    cp_fab_sweep_side(&sweep, corners[0], corners[1]);
    cp_fab_sweep_side(&sweep, corners[2], corners[0]);
    cp_fab_sweep_end(&sweep);
    check(compare_all() == CP_FAB_SWEEP_UNKNOWN, "sides without a joint");
    start(0);
    for (size_t i = 0U; i <= (size_t)CP_FAB_SWEEP_EDGES / 4U; ++i) {
        add_box(CP_FAB_SET_IMAGE, &box, 0.0, 0.0);
    }
    check(compare_all() == CP_FAB_SWEEP_UNKNOWN, "too many edges");
    start(0);
    for (int i = 0; i < MANY; ++i) {
        const Box bar = {(double)i * 100.0, -9.0e8, (double)i * 100.0 + 50.0, 9.0e8};
        add_box(CP_FAB_SET_BOARD, &bar, 0.01 - 0.2718281828, 0.0);
    }
    check(compare_all() == CP_FAB_SWEEP_UNKNOWN, "too many edges at one place");
    start(0);
    add_box(CP_FAB_SET_BOARD, &box, 0.3, 0.0);
    add_box(CP_FAB_SET_IMAGE, &box, 0.3, 0.0);
    grid.step_limit = 20U;
    check(compare_all() == CP_FAB_SWEEP_UNKNOWN, "too many steps");
    grid.step_limit = CP_GERBER_MAX_STEPS;
}

int main(void)
{
    cp_gerber_store_init(&store);
    cp_gerber_grid_init(&grid, &store);
    test_windows();
    test_edges();
    test_round();
    test_unknown();
    if (failures > 0) {
        printf("%d checks failed\n", failures);
        return 1;
    }
    printf("PASS fab sweep\n");
    return 0;
}
