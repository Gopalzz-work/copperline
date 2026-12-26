#include "test_measure_loop.h"
#include <math.h>
#include <stdio.h>
#include "measure_testing.h"
#include "../src/measure_work.h"

/* The loop rule first reads only the copper near the pads. The bounds must stay correct with less
 * copper, so these tests compare them with the bounds from all copper of both nets. */

enum {
    BOARDS = 150,
    NH = 1000000
};

static uint32_t state = 1U;

/* A random number from low to high, in steps of 0.01 mm. */
static double pick(double low, double high)
{
    state = state * 1664525U + 1013904223U;
    const double part = (double)(state >> 12U) / (double)(UINT32_MAX >> 12U);
    return low + floor(part * (high - low) * 100.0) / 100.0;
}

static CpBoardPoint point(double x, double y)
{
    const CpBoardPoint result = {(int32_t)lround(x * MM), (int32_t)lround(y * MM)};
    return result;
}

/* A part with the supply pad at the place and the ground pad below it. */
static void part(const char *name, double x, double y, double low)
{
    mt_add("(footprint \"T:P\" (layer \"F.Cu\") (uuid %s) (at %.6f %.6f)\n"
           "(property \"Reference\" \"%s\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"1\" smd rect (at 0 0) (size 0.4 0.4) (layers \"F.Cu\") (net \"VDD\")"
           " (uuid %s_1))\n"
           "(pad \"2\" smd rect (at 0 %.6f) (size 0.4 0.4) (layers \"F.Cu\") (net \"GND\")"
           " (uuid %s_2)))\n", name, x, y, name, name, low, name);
}

static uint32_t obligation(void)
{
    return mt_obligation(CP_OBL_DECOUPLING_LOOP_INDUCTANCE, "S:C1.1 V:U1.1 R:=GND", -1,
                         100 * NH);
}

/* ---- Random boards --------------------------------------------------------------------- */

static void add_plane(const char *net, const char *layer, double left, double right)
{
    CpBoardBox holes[6];
    const size_t count = (size_t)pick(0.0, 6.99);
    const CpBoardBox all = {point(left, 5), point(right, 75)};
    for (size_t i = 0U; i < count; ++i) {
        const double x = pick(36.0, 64.0);
        const double y = pick(26.0, 54.0);
        const bool upright = (bool)(pick(0.0, 1.0) < 0.5);
        const double wide = upright ? pick(0.1, 1.0) : pick(1.0, 20.0);
        const double high = upright ? pick(1.0, 20.0) : pick(0.1, 1.0);
        const CpBoardBox hole = {point(x, y), point(fmin(x + wide, 95.0), fmin(y + high, 75.0))};
        holes[i] = hole;
    }
    mt_plane(net, layer, all, holes, count);
}

/* A trace from the supply pad of the capacitor to that of the chip, through a place far away. */
static void add_far_way(double x, double y, double far)
{
    mt_track("F.Cu", point(x, y), point(x, y - far), 300 * UM, "VDD");
    mt_track("F.Cu", point(x, y - far), point(50, 40.0 - far), 300 * UM, "VDD");
    if (pick(0.0, 1.0) < 0.6) {
        mt_track("F.Cu", point(50, 40.0 - far), point(50, 40), 300 * UM, "VDD");
    }
}

static void add_vias(const char *net, int count, double low, double high)
{
    for (int i = 0; i < count; ++i) {
        const double angle = pick(0.0, 6.28);
        const double far = pick(low, high);
        char name[16];
        (void)snprintf(name, sizeof name, "%c%d_%d", net[0], (int)low, i);
        mt_via(name, point(50.0 + far * cos(angle), 41.0 + far * sin(angle)), net);
    }
}

static void draw(void)
{
    const double x = 50.0 + pick(1.2, 4.0);
    const double y = 40.0 + pick(-1.0, 1.0);
    const double by = pick(0.7, 1.5);
    mt_again();
    part("U1", 50, 40, 1.27);
    part("C1", x, y, 1.2);
    mt_track("F.Cu", point(50, 40), point(x, y), (int32_t)(pick(0.1, 0.5) * MM), "VDD");
    mt_track("F.Cu", point(50, 41.27), point(50.0 - by, 41.27), 250 * UM, "GND");
    mt_via("v1", point(50.0 - by, 41.27), "GND");
    mt_track("F.Cu", point(x, y + 1.2), point(x + by, y + 1.2), 250 * UM, "GND");
    mt_via("v2", point(x + by, y + 1.2), "GND");
    if (pick(0.0, 1.0) < 0.5) {
        add_far_way(x, y, pick(1.0, 24.0));
    }
    add_vias("GND", (int)pick(0.0, 3.99), 5.0, 9.0);
    add_vias("VDD", (int)pick(0.0, 3.99), 5.0, 9.0);
    add_plane("GND", "In1.Cu", pick(5.0, 44.0), 95.0);
    if (pick(0.0, 1.0) < 0.7) {
        add_plane("VDD", "In2.Cu", 5.0, pick(60.0, 95.0));
    }
    if (pick(0.0, 1.0) < 0.3) {
        add_plane("GND", "B.Cu", 5.0, 95.0);
    }
}

/* Without the other copper, the lower bound can only be smaller, because the current can have
 * more ways. The upper bound is that of a possible current, so it can be a little larger. In a few
 * boards, the openings cut the ground plane in two pieces, and no loop is complete. */
static void compare(uint32_t item, unsigned board, uint32_t *used)
{
    const CpMeasureLoopPads pads = {{2U, 3U}, {0U, 1U}};
    CpMeasure *m = mt_work(item);
    CpMeasureLoopSum all = {.least = 0.0};
    char label[64];
    const bool complete = (bool)(cp_measure_loop_read(m, &pads, 2U)
                                 && cp_measure_loop_bounds(m, &pads, &all));
    (void)snprintf(label, sizeof label, "random board %u", board);
    for (uint32_t i = 0U; complete && i < 2U; ++i) {
        CpMeasureLoopSum near;
        if (cp_measure_loop_read(m, &pads, i) && cp_measure_loop_bounds(m, &pads, &near)
            && !m->loop.outside) {
            CHECK(near.least <= all.least + 2e-4, label);
            CHECK(near.most <= 1.5 * all.most, label);
            (*used)++;
        }
    }
    cp_measure_trial_end(m);
}

/* The way goes near the edge of the first area, and there is ground copper behind the edge. */
static void test_copper_behind_edge(uint32_t item)
{
    uint32_t used = 0U;
    for (unsigned i = 0U; i < 5U; ++i) {
        const double high = 40.0 - 4.7 - 0.2 * i;
        mt_again();
        part("U1", 50, 40, 1.27);
        part("C1", 53, 40, 1.27);
        mt_track("F.Cu", point(50, 40), point(50, high), 200 * UM, "VDD");
        mt_track("F.Cu", point(50, high), point(53, high), 200 * UM, "VDD");
        mt_track("F.Cu", point(53, high), point(53, 40), 200 * UM, "VDD");
        mt_track("F.Cu", point(50, 41.27), point(53, 41.27), 250 * UM, "GND");
        mt_track("F.Cu", point(40, 34.0), point(60, 34.0), 300 * UM, "GND");
        CHECK(mt_open(), "open the board with a way near the edge");
        compare(item, 1000U + i, &used);
    }
    CHECK(used > 0U, "the larger area has all of the way");
}

/* Another hole of the ground net is a little farther away than the edge of the first area. The
 * field around the first hole is between the two planes. */
static void test_hole_behind_edge(uint32_t item)
{
    uint32_t used = 0U;
    for (unsigned i = 0U; i < 3U; ++i) {
        mt_again();
        part("U1", 50, 40, 1.27);
        part("C1", 56, 40, 1.27);
        mt_track("F.Cu", point(50, 40), point(56, 40), 200 * UM, "VDD");
        mt_track("F.Cu", point(50, 41.27), point(49, 41.27), 250 * UM, "GND");
        mt_track("F.Cu", point(56, 41.27), point(57, 41.27), 250 * UM, "GND");
        mt_via("v1", point(49, 41.27), "GND");
        mt_via("v2", point(57, 41.27), "GND");
        const CpBoardBox all = {point(5, 5), point(95, 75)};
        mt_plane("VDD", "In1.Cu", all, NULL, 0U);
        mt_plane("GND", "In2.Cu", all, NULL, 0U);
        mt_via("v3", point(49.0 - 5.85 + 0.05 * i, 41.27), "GND");
        CHECK(mt_open(), "open the board with a hole behind the edge");
        compare(item, 2000U + i, &used);
    }
    /* The edge of the first area is nearer than the distance of the vias, so only the second one counts. */
    CHECK(used == 3U, "the second area has all of the way");
}

static void test_random_areas(void)
{
    uint32_t used = 0U;
    mt_board();
    const uint32_t item = obligation();
    for (unsigned i = 0U; i < (unsigned)BOARDS; ++i) {
        state = i + 1U;
        draw();
        CHECK(mt_open(), "open a random board");
        compare(item, i, &used);
    }
    CHECK(used > 3U * (uint32_t)BOARDS / 2U, "most loops need only the copper near the pads");
    test_copper_behind_edge(item);
    test_hole_behind_edge(item);
}

void test_loop_areas(void)
{
    test_random_areas();
}
