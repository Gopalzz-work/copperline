/* Unit tests for the exact comparison of the copper of a pad with the shape of the board.
 * The expected results come from the sizes of the shapes, and not from the comparison. */
#include <math.h>
#include <stdio.h>
#include "../src/fab.h"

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
    return cp_fab_sweep_compare(&sweep, CP_FAB_SWEEP_ALL, 0.0, STEP);
}

/* Only the places, without the pieces and the holes. */
static CpFabSwept compare_places(void)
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
        CpFabSwept result = compare_places();
        if (fabs(depth - STEP) > 300.0) {
            wrong += result != (depth > STEP ? CP_FAB_SWEEP_OTHER : CP_FAB_SWEEP_SAME) ? 1 : 0;
            found += depth > STEP ? 1 : 0;
            same += depth < STEP ? 1 : 0;
        }
    }
    check(wrong == 0, "windows at random places");
    check(found > ROUNDS / 2 && same > 10, "enough windows and enough notches");
}

/* Two rectangles that are apart or overlap in one corner. Each place of the corner is near
 * the edge, so only the number of the pieces shows if a strip is missing. */
static void test_corners(void)
{
    int joined = 0;
    int apart = 0;
    for (int i = 0; i < ROUNDS; ++i) {
        double angle = pick(0.0, 2.0 * pi);
        double high = pick(1000.0, 5000.0);
        double wide[2] = {pick(-5000.0, 5000.0), pick(-5000.0, 5000.0)};
        /* The rounding of the files can join or part them. */
        if (fabs(wide[0]) < 20.0 || fabs(wide[1]) < 20.0) {
            continue;
        }
        start(i % CP_FAB_SWEEP_WAYS);
        for (int k = 0; k < 2; ++k) {
            const Box first = {-3.0e5, -2.0e5, 0.0, 0.0};
            const Box second = {-wide[k], -high, 4.0e5, 3.0e5};
            add_box(k == 0 ? CP_FAB_SET_BOARD : CP_FAB_SET_IMAGE, &first, angle, 0.0);
            add_box(k == 0 ? CP_FAB_SET_BOARD : CP_FAB_SET_IMAGE, &second, angle, 0.0);
        }
        bool same = (wide[0] > 0.0) == (wide[1] > 0.0);
        joined += same && wide[0] > 0.0 ? 1 : 0;
        apart += same && wide[0] < 0.0 ? 1 : 0;
        check((compare_all() == CP_FAB_SWEEP_SAME) == same, "pieces that join in a corner");
    }
    check(joined > ROUNDS / 10 && apart > ROUNDS / 10, "enough corners");
}

/* A hole whose deepest place is nearer to its edge than the tolerance. */
static void test_holes(void)
{
    const Box box = {-5.0e5, -4.0e5, 5.0e5, 4.0e5};
    for (int i = 0; i < 80; ++i) {
        double half = i % 2 == 0 ? pick(3100.0, 6000.0) : pick(500.0, 2100.0);
        double angle = pick(0.0, 2.0 * pi);
        const Box window = {1.0e5 - half, -half, 1.0e5 + half, half};
        const Box none = {1.0e5, 0.0, 1.0e5, 0.0};
        for (int k = 0; k < 2; ++k) {
            start(i % CP_FAB_SWEEP_WAYS);
            add_frame(&box, k == 0 ? &window : &none, angle);
            for (size_t e = 0U; e < sweep.count; ++e) {
                sweep.edges[e].set = (uint8_t)CP_FAB_SET_BOARD;
            }
            if (i % 4 < 2) {
                add_box(CP_FAB_SET_IMAGE, &box, angle, 0.0);
            } else {
                add_frame(&box, &window, angle);
            }
            /* A hole of less than 0.006 mm in the shape does not count. A hole in the copper is
             * far from the edge of the shape, so it always counts. */
            bool hole = i % 4 >= 2;
            bool same = k == 0 ? (hole || i % 2 != 0) : !hole;
            check((compare_all() == CP_FAB_SWEEP_SAME) == same, "a small hole");
        }
    }
}

/* More pieces than the check has places for. */
static void test_many_pieces(void)
{
    start(0);
    for (int i = 0; i < CP_FAB_SWEEP_EDGES / 4 - 1; ++i) {
        const Box dot = {(double)(i % 200) * 2.0e4, (double)(i / 200) * 2.0e4,
                         (double)(i % 200) * 2.0e4 + 1.0e4, (double)(i / 200) * 2.0e4 + 1.0e4};
        add_box(CP_FAB_SET_IMAGE, &dot, 0.3, 0.0);
    }
    check(compare_all() != CP_FAB_SWEEP_SAME, "many pieces without a shape");
}

/* The arcs that KiCad 10.0.9 draws as straight lines. The files of installed_fab_limits and of
 * the random boards with arcs show the same limits. */
static void test_arcs(void)
{
    static const struct {
        CpBoardPoint start;
        CpBoardPoint mid;
        CpBoardPoint end;
        bool straight;
    } arcs[] = {
        /* A radius of 2.02 m and of 2.14 m, with the middle below. */
        {{100000000, 100000000}, {118000000, 99919801}, {136000000, 100000000}, false},
        {{100000000, 100000000}, {118000000, 99924298}, {136000000, 100000000}, true},
        /* The same arc of 2.14 m with its middle above, so that it is nearer to 0. */
        {{100000000, 100000000}, {118000000, 100075702}, {136000000, 100000000}, false},
        {{0, 0}, {18000000, -75702}, {36000000, 0}, false},
        /* The middle is outside in x. */
        {{100000000, 100000000}, {99924298, 118000000}, {100000000, 136000000}, true},
        {{100000000, 100000000}, {100075702, 118000000}, {100000000, 136000000}, false},
        /* On one line, also with the largest numbers. */
        {{0, 0}, {1000, 1000}, {3000, 3000}, true},
        {{-2147483637, -2147483637}, {0, 0}, {2147483637, 2147483637}, true},
        {{0, 0}, {5000000, 0}, {9000000, 0}, true},
        {{0, 0}, {0, 5000000}, {0, 9000000}, true},
        {{0, 0}, {5000000, 1}, {10000000, 0}, true},
        /* One half is exactly horizontal or vertical, and the circle is very large or not. */
        {{0, 0}, {0, 1000000}, {1, 2000000}, true},
        {{0, 0}, {1000000, 0}, {2000000, 1}, true},
        {{0, 0}, {0, 5000000}, {5000000, 9000000}, false},
        {{0, 0}, {5000000, 0}, {9000000, 3000000}, false},
        /* A half circle, a corner, and a circle that ends at its start. */
        {{0, 0}, {5000000, 5000000}, {10000000, 0}, false},
        {{0, 0}, {0, 5000000}, {5000000, 5000000}, false},
        {{0, 0}, {5000000, 0}, {0, 0}, false},
        {{7, 7}, {8, 9}, {9, 7}, false}};
    for (size_t i = 0U; i < sizeof arcs / sizeof arcs[0]; ++i) {
        char label[64];
        (void)snprintf(label, sizeof label, "form of the arc %zu", i);
        check(cp_fab_straight_arc(arcs[i].start, arcs[i].mid, arcs[i].end) == arcs[i].straight, label);
        check(cp_fab_straight_arc(arcs[i].end, arcs[i].mid, arcs[i].start) == arcs[i].straight, label);
    }
    /* An angle of 0.09 degrees and of 0.11 degrees, and a length of 90 nm and 200 nm. */
    static const struct {
        double radius;
        double angle;
        bool shorter;
    } tracks[] = {{3.0e8, 0.09, true}, {3.0e8, 0.11, false}, {3.0e8, 359.0, false},
                  {1.0e3, 5.0, true}, {1.0e3, 90.0, false}};
    for (size_t i = 0U; i < sizeof tracks / sizeof tracks[0]; ++i) {
        CpBoardSegment track = {0};
        double angle = tracks[i].angle * pi / 180.0;
        double radius = tracks[i].radius;
        track.start.x = (int32_t)lround(radius);
        track.mid.x = (int32_t)lround(radius * cos(angle / 2.0));
        track.mid.y = (int32_t)lround(radius * sin(angle / 2.0));
        track.end.x = (int32_t)lround(radius * cos(angle));
        track.end.y = (int32_t)lround(radius * sin(angle));
        check(cp_fab_short_arc(&track) == tracks[i].shorter, "a short arc");
    }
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
    test_corners();
    test_holes();
    test_many_pieces();
    test_arcs();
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
