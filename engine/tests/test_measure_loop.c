#include "measure_testing.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/measure_work.h"
#include "test_measure_loop.h"

/* The inductance of the loop of a decoupling capacitor. The numbers for the comparison come from
 * closed formulas and from separate calculations of the field without code of the engine:
 * docs/layout-measurements.md. */

enum {
    NH = 1000000,
    LIMIT = 4200000 /* Between the loops with vias beside the pads and those with thin traces. */
};

static bool near(double value, double expected, double part)
{
    return (bool)(fabs(value - expected) <= part * fabs(expected));
}

/* ---- The formulas ---------------------------------------------------------------------------- */

static CpLoopWire wire(CpLoopPoint from, CpLoopPoint to, double radius)
{
    const CpLoopWire result = {from, to, radius, 0.0};
    return result;
}

/* The formula of Grover for a rectangle of round wire without a field inside the wire. */
static double rectangle(double wide, double high, double radius)
{
    return 0.4 * (wide * log(2.0 * wide / radius) + high * log(2.0 * high / radius)
                  + 2.0 * hypot(wide, high) - wide * asinh(wide / high) - high * asinh(high / wide)
                  - 2.0 * (wide + high));
}

static double free_loop(double wide, double high, double radius)
{
    const CpLoopPoint corners[5] = {
        {0, 0, 0}, {wide, 0, 0}, {wide, high, 0}, {0, high, 0}, {0, 0, 0}};
    CpLoopWire wires[4];
    double rows[4];
    for (int i = 0; i < 4; ++i) {
        wires[i] = wire(corners[i], corners[i + 1], radius);
    }
    const double energy = cp_loop_energy(wires, 4U, false, rows);
    CHECK(near(rows[0] + rows[1] + rows[2] + rows[3], energy, 1e-9), "the sum of the parts");
    return energy;
}

static void test_wires(void)
{
    double rows[5];
    CHECK(near(rectangle(10.0, 5.0, 0.1), 20.6109, 1e-4), "the closed formula");
    CHECK(near(free_loop(10.0, 5.0, 0.1), rectangle(10.0, 5.0, 0.1), 0.005), "a round wire");
    /* A flat wire of 0.5 mm has the field of a round one with a quarter of its width. */
    CHECK(near(free_loop(20.0, 8.0, 0.125), rectangle(20.0, 8.0, 0.125), 0.005), "a flat wire");
    /* Two vias to a plane and a wire between them are half of a rectangle and its image. */
    const CpLoopPoint corners[4] = {{0, 0, 0}, {0, 0, 1}, {6, 0, 1}, {6, 0, 0}};
    const CpLoopWire vias[3] = {wire(corners[0], corners[1], 0.15),
                                wire(corners[1], corners[2], 0.15),
                                wire(corners[2], corners[3], 0.15)};
    CHECK(near(cp_loop_energy(vias, 3U, true, rows), rectangle(6.0, 2.0, 0.15) / 2.0, 0.02),
          "two vias above a plane");
    /* A long piece in two parts has the same energy as in one. */
    const CpLoopPoint middle = {2, 0, 1};
    const CpLoopWire more[4] = {vias[0], wire(corners[1], middle, 0.15),
                                wire(middle, corners[2], 0.15), vias[2]};
    CHECK(near(cp_loop_energy(more, 4U, true, rows), cp_loop_energy(vias, 3U, true, rows), 0.002),
          "a piece in two parts");
}

static void test_strips(void)
{
    /* Width, thickness, height, and the result of the separate calculation in nH/mm. */
    static const double strips[5][4] = {
        {0.2, 0.035, 0.2, 0.3834}, {0.3, 0.035, 0.2, 0.3221}, {1.0, 0.035, 0.2, 0.1597},
        {0.2, 0.035, 1.5, 0.7678}, {0.15, 0.0175, 0.1, 0.3221}};
    /* The left and the right end of the opening, the height, and the result. */
    static const double slots[8][4] = {
        {-0.45, 0.45, 0.2, 0.1806}, {0.05, 0.95, 0.2, 0.0334}, {0.4, 1.3, 0.2, 0.0025},
        {-0.1, 0.1, 0.2, 0.0228}, {0.0, 20.0, 0.2, 0.0690}, {-0.4, 20.0, 0.2, 0.2907},
        {0.4, 20.0, 0.2, 0.0053}, {-2.0, 3.0, 1.5, 0.1289}};
    for (int i = 0; i < 5; ++i) {
        const CpLoopStrip strip = {strips[i][0], strips[i][1], strips[i][2]};
        CHECK(near(cp_loop_strip(&strip), strips[i][3], 0.002), "a trace above a plane");
        /* A long trace has this inductance for each mm. */
        const CpLoopPoint from = {0, 0, strip.height};
        const CpLoopPoint to = {200, 0, strip.height};
        CpLoopWire line = wire(from, to, (strip.width + strip.thickness) / 4.0);
        double row = 0.0;
        line.strip = cp_loop_strip(&strip);
        CHECK(near(cp_loop_energy(&line, 1U, true, &row) / 200.0, strips[i][3], 0.02),
              "a long trace");
    }
    for (int i = 0; i < 8; ++i) {
        const CpLoopSlot slot = {slots[i][0], slots[i][1], slots[i][2]};
        CHECK(fabs(cp_loop_slot(&slot) - slots[i][3]) < 0.001, "an opening below a line");
    }
    const CpLoopSlot nothing = {0.5, 0.5, 0.2};
    CHECK(cp_loop_slot(&nothing) == 0.0, "no opening");
}

/* Two long flat wires with opposite currents, without a plane. The calculation has its own current
 * in each wire, so its result is never below the smallest one, also if one wire is wide. */
static void test_opposite(void)
{
    /* Both widths, the distances down and to the side, and the result of the separate
     * calculation in nH/mm. */
    static const double pairs[10][5] = {
        {0.3, 6.0, 0.226, 0.0, 0.3153}, {0.3, 6.0, 0.226, 2.0, 0.3161},
        {0.3, 2.0, 0.2, 0.0, 0.2935}, {1.0, 3.0, 0.2, 0.0, 0.1402},
        {2.0, 2.0, 1.535, 0.0, 0.4922}, {0.3, 0.3, 0.2, 0.0, 0.3814},
        {0.3, 0.3, 1.535, 0.0, 1.1307}, {0.2, 1.0, 0.5, 0.5, 0.6574},
        {0.3, 0.3, 0.2, 0.5, 0.6775}, {1.0, 1.0, 0.0, 1.2, 0.4771}};
    for (int i = 0; i < 10; ++i) {
        const double *row = pairs[i];
        const CpLoopPoint ends[4] = {{0, 0, 1}, {200, 0, 1}, {200, row[3], 1 + row[2]},
                                     {0, row[3], 1 + row[2]}};
        const CpLoopWire wires[2] = {wire(ends[0], ends[1], (row[0] + 0.035) / 4.0),
                                     wire(ends[2], ends[3], (row[1] + 0.035) / 4.0)};
        double rows[2];
        const double each = cp_loop_energy(wires, 2U, false, rows) / 200.0;
        CHECK(each > row[4] && each < 2.6 * row[4], "two flat wires");
    }
}

static void test_least(void)
{
    /* Width, thickness, the planes below and above, the copper on the left and on the right,
     * and the result of the separate calculation. */
    static const double spaces[9][7] = {
        {0.3, 0.035, 0.2, 0.0, 0.2, 0.3, 0.2964}, {0.3, 0.035, 0.2, 1.065, 3.0, 0.2, 0.2984},
        {0.2, 0.035, 0.2, 0.2, 0.15, 3.0, 0.2938}, {0.2, 0.035, 0.2, 0.0, 0.2, 0.2, 0.3404},
        {0.3, 0.035, 1.5, 0.0, 0.2, 0.2, 0.3771}, {2.0, 0.035, 1.5, 0.0, 0.2, 0.2, 0.2199},
        {0.2, 0.035, 0.0, 0.0, 0.2, 0.2, 0.4198}, {0.3, 0.035, 0.0, 0.0, 1.0, 1.0, 0.6391},
        {0.5, 0.035, 0.0, 0.0, 3.0, 3.0, 0.7632}};
    for (int i = 0; i < 9; ++i) {
        const double *row = spaces[i];
        const CpLoopSpace space = {row[0], row[1], row[2], row[3], row[4], row[5], 100.0};
        const double least = cp_loop_least(&space);
        CHECK(least <= row[6] && least >= 0.4 * row[6], "the smallest inductance of a trace");
        /* A nearer other place of the way makes it smaller. */
        CpLoopSpace small = space;
        small.reach = row[0] / 2.0 + 0.1;
        CHECK(cp_loop_least(&small) <= least, "with a limit");
        CHECK(cp_loop_least(&small) >= 0.0, "not less than 0");
    }
}

/* ---- The layouts --------------------------------------------------------------------------- */

static CpBoardPoint point(double x, double y)
{
    const CpBoardPoint result = {(int32_t)lround(x * MM), (int32_t)lround(y * MM)};
    return result;
}

static CpBoardBox box(double left, double top, double right, double bottom)
{
    const CpBoardBox result = {point(left, top), point(right, bottom)};
    return result;
}

static void part(const char *name, const char *place)
{
    mt_add("(footprint \"T:%c\" (layer \"F.Cu\") (uuid %s) (at %s)\n"
           "(property \"Reference\" \"%s\" (at 0 0) (layer \"F.SilkS\"))\n", name[0], name, place,
           name);
}

/* A pad: the number, then "(at x y) (size x y)", then the net. The UUID is that of no test. */
static void pad(const char *number, const char *place, const char *net)
{
    static unsigned count = 0U;
    count++;
    mt_add("(pad \"%s\" smd rect %s (layers \"F.Cu\" \"F.Mask\") (net \"%s\") (uuid pad%u))\n",
           number, place, net, count);
}

static void track(const char *name, CpBoardPoint from, CpBoardPoint to, double width,
                  const char *net)
{
    mt_add("(segment (start %.6f %.6f) (end %.6f %.6f) (width %.6f) (layer \"F.Cu\")"
           " (net \"%s\") (uuid %s))\n", (double)from.x / MM, (double)from.y / MM,
           (double)to.x / MM, (double)to.y / MM, width, net, name);
}

/* ---- Comparison with the separate calculation --------------------------------------------- */

/* A layout of the separate calculation. ground is the length of the trace from the ground pad to
 * its via, or 0 for a via beside the pad. hole is the side of a square hole below the supply
 * trace, moved by across. edge is the edge of the ground plane. known is the result in nH, and
 * low and high are the bounds of the engine. */
typedef struct {
    double ground;
    double hole;
    double across;
    double edge;
    bool no_plane;
    bool top;     /* A ground trace on the layer of the parts. */
    bool supply;  /* A supply plane with two vias. */
    bool cut;     /* No supply trace. */
    double known;
    double low;
    double high;
} Layout;

/* The parts are 4 mm apart at (40, 30): two pins on the left, and the capacitor on the right. */
static void draw_parts(const Layout *layout)
{
    part("U1", "40 30");
    pad("1", "(at 2 1.6) (size 1 0.6)", "VDD");
    pad("2", "(at 2 2.8) (size 1 0.6)", "GND");
    mt_add(")\n");
    part("C1", "40 30");
    pad("1", "(at 6 1.6) (size 0.8 0.8)", "VDD");
    pad("2", "(at 6 3.2) (size 0.8 0.8)", "GND");
    mt_add(")\n");
    if (!layout->cut) {
        track("t1", point(42, 31.6), point(46, 31.6), 0.3, "VDD");
    }
    if (layout->top) {
        track("t2", point(42, 32.8), point(46, 32.8), 0.3, "GND");
    }
}

static void draw_planes(const Layout *layout)
{
    const double via = layout->ground > 0.0 ? 46.0 + layout->ground : 46.8;
    const double half = layout->hole / 2.0;
    const CpBoardBox holes[3] = {
        box(44.0 - half, 31.6 + layout->across - half, 44.0 + half, 31.6 + layout->across + half),
        box(40.7, 31.1, 41.7, 32.1), box(46.3, 31.1, 47.3, 32.1)};
    const size_t first = layout->hole > 0.0 ? 0U : 1U;
    const size_t end = layout->supply ? 3U : 1U;
    track("t3", point(46, 33.2), point(via, 33.2), layout->ground > 0.0 ? 0.3 : 0.6, "GND");
    track("t4", point(42, 32.8), point(41.2, 32.8), 0.6, "GND");
    mt_via("v1", point(via, 33.2), "GND");
    mt_via("v2", point(41.2, 32.8), "GND");
    mt_plane("GND", "In1.Cu", box(32, layout->edge, 56, 43), &holes[first], end - first);
    if (layout->supply) {
        track("t5", point(42, 31.6), point(41.2, 31.6), 0.6, "VDD");
        track("t6", point(46, 31.6), point(46.8, 31.6), 0.6, "VDD");
        mt_via("v3", point(41.2, 31.6), "VDD");
        mt_via("v4", point(46.8, 31.6), "VDD");
        mt_plane("VDD", "In2.Cu", box(32, 22, 56, 43), NULL, 0U);
    }
}

/* The separate calculation has copper without a thickness, 0.2 mm from the first layer to the
 * plane, and 0.4 mm between the planes. */
static void set_stack(CpMeasure *m, const Layout *layout)
{
    const int64_t middle = layout->supply ? 400000 : 1065000;
    m->stack.top[0] = 0;
    m->stack.top[1] = 200000;
    m->stack.top[2] = 200000 + middle;
    m->stack.top[3] = 400000 + middle;
    for (int i = 0; i < 4; ++i) {
        m->stack.copper[i] = 10;
    }
}

static void compare(const Layout *layout, const char *name)
{
    mt_board();
    draw_parts(layout);
    if (!layout->no_plane) {
        draw_planes(layout);
    }
    CHECK(mt_open(), name);
    CpMeasure *m = mt_work(mt_obligation(CP_OBL_DECOUPLING_LOOP_INDUCTANCE,
                                         "S:C1.1 V:U1.1 R:=GND", -1, NH));
    set_stack(m, layout);
    cp_measure_loop(m);
    const CpOblMeasurement *value = &m->answer->value;
    const double low = (double)(value->low - value->error) / NH;
    const double high = (double)(value->high + value->error) / NH;
    CHECK(value->has_value && !value->incomplete, name);
    CHECK(low < layout->known && layout->known < high, name);
    CHECK(near(low, layout->low, 0.005), name);
    CHECK(near(high, layout->high, 0.005), name);
    if (!near(high, layout->high, 0.005)) {
        printf("     %s: %.3f to %.3f nH\n", name, low, high);
    }
}

static void test_layouts(void)
{
    static const Layout layouts[] = {
        {.edge = 22, .known = 2.128, .low = 1.397, .high = 2.171},
        {.edge = 22, .ground = 2, .known = 2.597, .low = 1.809, .high = 2.616},
        {.edge = 22, .hole = 0.7974, .known = 2.309, .low = 1.397, .high = 2.454},
        {.edge = 22, .hole = 0.7974, .across = 0.5, .known = 2.162, .low = 1.397, .high = 2.218},
        {.edge = 22, .hole = 0.7974, .across = 0.8, .known = 2.132, .low = 1.397, .high = 2.175},
        {.edge = 22, .hole = 0.443, .known = 2.180, .low = 1.397, .high = 2.239},
        {.edge = 31.6, .known = 2.337, .low = 1.397, .high = 2.649},
        {.edge = 31.2, .known = 2.146, .low = 1.397, .high = 2.217},
        {.edge = 32.0, .known = 3.213, .low = 1.397, .high = 4.937},
        {.no_plane = true, .top = true, .known = 4.560, .low = 3.469, .high = 4.815},
        {.edge = 22, .top = true, .known = 1.979, .low = 1.199, .high = 2.171},
        {.edge = 22, .supply = true, .cut = true, .known = 2.055, .low = 0.694, .high = 2.368},
        {.edge = 22, .supply = true, .known = 1.431, .low = 0.372, .high = 2.199}};
    static const char *const names[] = {
        "vias beside the pads", "a longer ground trace", "a hole below the trace",
        "a hole 0.5 mm beside it", "a hole 0.8 mm beside it", "a smaller hole",
        "the edge of the plane below the trace", "the edge 0.4 mm inside",
        "the edge 0.4 mm outside", "a trace without a plane", "a plane and a trace",
        "a supply plane", "a supply plane and a trace"};
    for (size_t i = 0U; i < sizeof layouts / sizeof layouts[0]; ++i) {
        compare(&layouts[i], names[i]);
    }
}

/* ---- A capacitor between two planes ----------------------------------------------------- */

/* The chip at (30, 30) has both pins on the right side, each with a via to its plane: GND on
 * In1.Cu and VDD on In2.Cu. The capacitor is at (34.4, 30), with one pad below the other. */
static void draw_chip(void)
{
    const CpBoardBox holes[3] = {box(29.6, 28.6, 30.6, 29.6), box(33.9, 27.7, 34.9, 28.7),
                                 box(33.9, 24.7, 34.9, 25.7)};
    part("U1", "30 30");
    pad("1", "(at 1 -0.5) (size 1 0.4)", "VDD");
    pad("2", "(at 1 0.5) (size 1 0.4)", "GND");
    mt_add(")\n");
    track("tu1", point(31.0, 29.5), point(30.1, 29.1), 0.4, "VDD");
    track("tu2", point(31.0, 30.5), point(30.1, 30.9), 0.4, "GND");
    mt_via("vu1", point(30.1, 29.1), "VDD");
    mt_via("vu2", point(30.1, 30.9), "GND");
    mt_plane("GND", "In1.Cu", box(1, 1, 99, 79), holes, 3U);
    mt_plane("VDD", "In2.Cu", box(1, 1, 99, 79), NULL, 0U);
}

/* The vias of the capacitor at this distance from the middle of its pads. */
static void draw_capacitor(double away, double width)
{
    mt_two_pads("C1", "100n", point(34.4, 30), 90, "GND", "VDD");
    track("tc1", point(34.4, 30.8), point(34.4, 30.8 + away), width, "GND");
    track("tc2", point(34.4, 29.2), point(34.4, 29.2 - away), width, "VDD");
    mt_via("vc1", point(34.4, 30.8 + away), "GND");
    mt_via("vc2", point(34.4, 29.2 - away), "VDD");
}

static uint32_t loop_obligation(int64_t max)
{
    return mt_obligation(CP_OBL_DECOUPLING_LOOP_INDUCTANCE, "S:C1.1 V:U1.1 R:=GND", -1, max);
}

/* The largest part of the range of the result. */
static int64_t most(uint32_t item)
{
    const CpOblMeasurement *value = &mt_judge(item)->measured;
    return value->high + value->error;
}

static int64_t least(uint32_t item)
{
    const CpOblMeasurement *value = &mt_judge(item)->measured;
    return value->low - value->error;
}

/* The fix keeps its promise: the board with the edits has the predicted value. */
static void check_fix(uint32_t item, CpOblState state)
{
    const int64_t predicted = mt_predicted(item);
    CHECK(mt_open_fixed(item), "apply the fix");
    mt_expect(item, state, predicted, 100);
}

/* Acceptance criterion O7: the same capacitor at the same distance, once with vias beside its
 * pads and once with thin traces to them. */
static void test_o7(void)
{
    CpBoardPoint to = {0, 0};
    mt_board();
    draw_chip();
    draw_capacitor(1.0, 0.5);
    CHECK(mt_open(), "vias beside the pads");
    const uint32_t item = loop_obligation(LIMIT);
    CHECK(mt_judge(item)->state == CP_OBL_PASS, "vias beside the pads pass");
    const int64_t beside = most(item);
    mt_again();
    draw_chip();
    draw_capacitor(4.0, 0.15);
    CHECK(mt_open(), "thin traces");
    CHECK(mt_judge(item)->state == CP_OBL_FAIL, "thin traces fail");
    CHECK(least(item) > beside, "the inductance is higher without doubt");
    CHECK(mt_note_has(item, "The largest part of the upper value is "), "the reason");
    CHECK(mt_note_has(item, " nH from C1.2 to U1.1."), "the traces with the largest part");
    CHECK(mt_place_near(item, point(34.4, 29.2), 1000), "the pad with the largest part");
    CHECK(strstr(mt_fix(item), "{\"edit\":\"move\"") != NULL, "the fix moves a via");
    CHECK(strstr(mt_fix(item), "{\"edit\":\"create\",\"type\":\"track\"") != NULL, "a new track");
    CHECK(strstr(mt_fix(item), "{\"edit\":\"delete\"") != NULL, "without the thin track");
    CHECK(mt_fix_move(item, "vc2", &to), "the via of the supply");
    CHECK(to.x == 34400000 && to.y == 28250000, "beside its pad");
    CHECK(mt_predicted(item) < LIMIT, "the prediction is in the limit");
    check_fix(item, CP_OBL_PASS);
}

/* A pad that has no own via gets a new one, and the other copper stays. */
static void test_new_via(void)
{
    mt_board();
    draw_chip();
    mt_two_pads("C1", "100n", point(34.4, 30), 90, "GND", "VDD");
    track("tc1", point(34.4, 30.8), point(34.4, 34), 0.15, "GND");
    track("tc2", point(34.4, 34), point(31, 34), 0.15, "GND");
    track("tc3", point(31, 34), point(31, 30.5), 0.15, "GND");
    track("tc4", point(34.4, 29.2), point(34.4, 28.2), 0.5, "VDD");
    mt_via("vc2", point(34.4, 28.2), "VDD");
    CHECK(mt_open(), "no ground via");
    const uint32_t item = loop_obligation(LIMIT);
    CHECK(mt_judge(item)->state == CP_OBL_FAIL, "the ground trace is too long");
    CHECK(strstr(mt_fix(item), "\"type\":\"via\",\"net\":\"GND\"") != NULL, "a new ground via");
    CHECK(strstr(mt_fix(item), "delete") == NULL && strstr(mt_fix(item), "move") == NULL,
          "the other copper stays");
    check_fix(item, CP_OBL_PASS);
}

/* The state of the loop with thin traces after a change of its ground side. */
static void draw_other_use(int kind)
{
    draw_chip();
    draw_capacitor(4.0, 0.15);
    if (kind == 1) {
        track("tx", point(34.4, 34.8), point(38, 34.8), 0.2, "GND"); /* From the via. */
    } else if (kind == 2) {
        track("tx", point(34.4, 32.5), point(38, 32.5), 0.2, "GND"); /* From the track. */
    } else if (kind == 3) {
        mt_add("(via locked (at 38 38) (size 0.6) (drill 0.3) (layers \"F.Cu\" \"B.Cu\")"
               " (net \"GND\") (uuid other))\n");
    } else if (kind == 4) {
        track("tx", point(34.65, 34.8), point(38, 34.8), 0.2, "GND"); /* From its edge. */
    } else {
        /* Nothing else uses the via. */
    }
}

/* The fix moves a via only if nothing else needs it. */
static void test_shared_via(void)
{
    CpBoardPoint to = {0, 0};
    mt_board();
    for (int kind = 0; kind < 5; ++kind) {
        const bool own = (bool)(kind == 0 || kind == 3);
        mt_again();
        draw_other_use(kind);
        CHECK(mt_open(), "another use of the via");
        /* Both sides are necessary for this limit. */
        const uint32_t item = loop_obligation(LIMIT);
        CHECK(mt_judge(item)->state == CP_OBL_FAIL, "thin traces fail");
        CHECK(mt_fix_move(item, "vc2", &to), "the via of the supply moves");
        CHECK(mt_fix_move(item, "vc1", &to) == own, "the ground via moves without other uses");
        CHECK((strstr(mt_fix(item), "\"type\":\"via\"") != NULL) == !own, "or a new one comes");
        check_fix(item, CP_OBL_PASS);
    }
}

/* Three tracks are more than one fix can remove, so it adds a via. A locked via stays. */
static void test_long_line(void)
{
    CpBoardPoint to = {0, 0};
    mt_board();
    draw_chip();
    mt_two_pads("C1", "100n", point(34.4, 30), 90, "GND", "VDD");
    track("tc1", point(34.4, 30.8), point(34.4, 32), 0.15, "GND");
    track("tc2", point(34.4, 32), point(35.4, 33), 0.15, "GND");
    track("tc3", point(35.4, 33), point(35.4, 35), 0.15, "GND");
    track("tc4", point(34.4, 29.2), point(34.4, 25.2), 0.15, "VDD");
    mt_via("vc1", point(35.4, 35), "GND");
    mt_add("(via (at 34.4 25.2) (size 0.6) (drill 0.3) (layers \"F.Cu\" \"B.Cu\") (locked yes)"
           " (net \"VDD\") (uuid vc2))\n");
    CHECK(mt_open(), "three tracks and a locked via");
    const uint32_t item = loop_obligation(LIMIT);
    CHECK(mt_judge(item)->state == CP_OBL_FAIL, "thin traces fail");
    CHECK(!mt_fix_move(item, "vc1", &to) && !mt_fix_move(item, "vc2", &to), "both vias stay");
    CHECK(strstr(mt_fix(item), "\"type\":\"via\",\"net\":\"GND\"") != NULL
              && strstr(mt_fix(item), "\"type\":\"via\",\"net\":\"VDD\"") != NULL, "two new vias");
    check_fix(item, CP_OBL_PASS);
}

/* A zone area at the supply via vc2 or its track. */
typedef struct {
    const char *layer;
    CpBoardBox area;
    CpBoardPoint pad; /* A part that is only on this area. */
    bool second;      /* The area has a second via. */
    bool moves;       /* The fix can move vc2. */
    const char *label;
} Use;

static CpBoardRef pad_of(const CpBoardIndex *index, const char *part_name, const char *name)
{
    const uint32_t footprint = cp_board_footprint_find(index, part_name, 0U);
    const CpBoardRef ref = {CP_BOARD_KIND_PAD, cp_board_pad_find(index, footprint, name, 0U)};
    return ref;
}

static bool deletes(uint32_t item, const char *name)
{
    char uuid[CP_OBL_UUID_CAP];
    char edit[CP_OBL_UUID_CAP + 32];
    mt_uuid(name, strlen(name), uuid);
    (void)snprintf(edit, sizeof edit, "{\"edit\":\"delete\",\"uuid\":\"%s\"", uuid);
    return (bool)(strstr(mt_fix(item), edit) != NULL);
}

static bool has_supply(uint32_t item)
{
    CpMeasure *m = mt_work(item);
    CpMeasureWay way = {.found = false};
    return (bool)(cp_measure_way(m, pad_of(m->index, "R9", "1"), pad_of(m->index, "C1", "2"), &way)
                  && way.found);
}

/* An area of a zone that gets its net only through the via or its track keeps its connection. */
static void test_zone_at_via(void)
{
    const Use uses[] = {
        {"B.Cu", box(33.4, 23, 37, 26), {36000000, 24000000}, false, false, "on the bottom"},
        {"B.Cu", box(33.4, 23, 39, 26), {36000000, 24000000}, true, true, "with a second via"},
        {"B.Cu", box(33.4, 23, 37, 29), {36000000, 24000000}, false, true, "up to the new place"},
        {"F.Cu", box(34.3, 25.8, 37, 27), {36000000, 26400000}, false, false, "at the track"},
        {"In1.Cu", box(34.0, 24.8, 34.8, 25.6), {0, 0}, false, false, "in a hole of a plane"}};
    CpBoardPoint to = {0, 0};
    mt_board();
    for (size_t i = 0U; i < sizeof uses / sizeof uses[0]; ++i) {
        const Use *use = &uses[i];
        mt_again();
        draw_chip();
        draw_capacitor(4.0, 0.1);
        mt_plane("VDD", use->layer, use->area, NULL, 0U);
        if (use->second) {
            mt_via("vx", point(38, 25.4), "VDD");
        }
        if (use->pad.x > 0) {
            mt_add("(footprint \"T:R\" (layer \"%s\") (uuid R9) (at %.6f %.6f)\n"
                   "(property \"Reference\" \"R9\" (at 0 0) (layer \"F.SilkS\"))\n"
                   "(pad \"1\" smd rect (at 0 0) (size 0.6 0.6) (layers \"%s\") (net \"VDD\")"
                   " (uuid R9_1)))\n", use->layer, (double)use->pad.x / MM,
                   (double)use->pad.y / MM, use->layer);
        }
        CHECK(mt_open(), use->label);
        const uint32_t item = loop_obligation(LIMIT);
        CHECK(mt_judge(item)->state == CP_OBL_FAIL, use->label);
        CHECK(use->pad.x == 0 || has_supply(item), use->label);
        CHECK(mt_fix_move(item, "vc2", &to) == use->moves, use->label);
        CHECK((strstr(mt_fix(item), "\"type\":\"via\"") == NULL) == use->moves, use->label);
        CHECK(deletes(item, "tc2") == use->moves, use->label);
        check_fix(item, CP_OBL_PASS);
        CHECK(use->pad.x == 0 || has_supply(item), use->label);
    }
}

/* The fix moves no locked track, no via that is only on some layers, and no larger via. */
static void test_other_vias(void)
{
    static const char *const ways[] = {
        "(segment (start 34.4 29.2) (end 34.4 25.2) (width 0.15) (layer \"F.Cu\") (net \"VDD\")"
        " (uuid tc2))\n(via (at 34.4 25.2) (size 0.6) (drill 0.3) (layers \"F.Cu\" \"B.Cu\")"
        " (net \"VDD\") (uuid vc2))\n",
        "(segment (start 34.4 29.2) (end 34.4 25.2) (width 0.15) (locked yes) (layer \"F.Cu\")"
        " (net \"VDD\") (uuid tc2))\n(via (at 34.4 25.2) (size 0.6) (drill 0.3)"
        " (layers \"F.Cu\" \"B.Cu\") (net \"VDD\") (uuid vc2))\n",
        "(segment (start 34.4 29.2) (end 34.4 25.2) (width 0.15) (layer \"F.Cu\") (net \"VDD\")"
        " (uuid tc2))\n(via blind (at 34.4 25.2) (size 0.6) (drill 0.3)"
        " (layers \"F.Cu\" \"In2.Cu\") (net \"VDD\") (uuid vc2))\n",
        "(segment (start 34.4 29.2) (end 34.4 25.2) (width 0.15) (layer \"F.Cu\") (net \"VDD\")"
        " (uuid tc2))\n(via (at 34.4 25.2) (size 0.61) (drill 0.3) (layers \"F.Cu\" \"B.Cu\")"
        " (net \"VDD\") (uuid vc2))\n"};
    static const char *const labels[] = {"an own via", "a locked track", "a blind via",
                                         "a larger via"};
    CpBoardPoint to = {0, 0};
    mt_board();
    for (size_t i = 0U; i < sizeof ways / sizeof ways[0]; ++i) {
        mt_again();
        draw_chip();
        mt_two_pads("C1", "100n", point(34.4, 30), 90, "GND", "VDD");
        track("tc1", point(34.4, 30.8), point(34.4, 34.8), 0.15, "GND");
        mt_via("vc1", point(34.4, 34.8), "GND");
        mt_add("%s", ways[i]);
        CHECK(mt_open(), labels[i]);
        const uint32_t item = loop_obligation(LIMIT);
        CHECK(mt_judge(item)->state == CP_OBL_FAIL, labels[i]);
        CHECK(mt_fix_move(item, "vc2", &to) == (i == 0U), labels[i]);
        CHECK(deletes(item, "tc2") == (i == 0U), labels[i]);
        CHECK((strstr(mt_fix(item), "\"type\":\"via\",\"net\":\"VDD\"") != NULL) == (i != 0U),
              labels[i]);
        check_fix(item, CP_OBL_PASS);
    }
}

/* No fix is better than one that does not help. */
static void test_no_fix(void)
{
    mt_board();
    draw_chip();
    draw_capacitor(1.0, 0.5);
    CHECK(mt_open(), "vias beside the pads");
    const uint32_t item = loop_obligation(NH / 2);
    CHECK(mt_judge(item)->state == CP_OBL_FAIL, "too much for this limit");
    CHECK(mt_fix(item)[0] == '\0', "the vias are already beside the pads");
    /* A rule area leaves no place for a via. */
    mt_again();
    draw_chip();
    draw_capacitor(4.0, 0.15);
    mt_add("(zone (net \"\") (layers \"F.Cu\" \"In1.Cu\" \"In2.Cu\" \"B.Cu\") (uuid area)\n"
           "(hatch edge 0.5) (keepout (tracks allowed) (vias not_allowed) (pads allowed)"
           " (copperpour allowed) (footprints allowed))\n"
           "(fill (thermal_gap 0.5) (thermal_bridge_width 0.5))\n"
           "(polygon (pts (xy 31.5 26) (xy 38 26) (xy 38 34) (xy 31.5 34))))\n");
    CHECK(mt_open(), "a rule area");
    const uint32_t other = loop_obligation(LIMIT);
    CHECK(mt_judge(other)->state == CP_OBL_FAIL, "thin traces fail");
    CHECK(mt_fix(other)[0] == '\0', "no place for a via");
}

/* ---- Other boards ---------------------------------------------------------------------------- */

static void expect_open(uint32_t item, const char *note, const char *label)
{
    const CpOblResult *result = mt_judge(item);
    CHECK(result->state == CP_OBL_NOT_CHECKED && !result->has_value, label);
    CHECK(mt_note_has(item, note), label);
}

static void test_objects(void)
{
    mt_board();
    draw_chip();
    draw_capacitor(1.0, 0.5);
    mt_add("(footprint \"T:C\" (layer \"F.Cu\") (uuid C2) (at 50 30) (attr smd dnp)\n"
           "(property \"Reference\" \"C2\" (at 0 0) (layer \"F.SilkS\"))\n");
    pad("1", "(at 0 0) (size 1 1)", "VDD");
    pad("2", "(at 2 0) (size 1 1)", "GND");
    mt_add(")\n");
    mt_two_pads("C3", "100n", point(50, 40), 0, "VDD", "SIG");
    mt_two_pads("C4", "100n", point(50, 50), 0, "GND", "SIG");
    mt_two_pads("U2", "x", point(60, 50), 0, "VDD", "SIG");
    mt_add("(footprint \"T:C\" (layer \"F.Cu\") (uuid C5) (at 60 30)\n"
           "(property \"Reference\" \"C5\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"1\" smd rect (at 0 0) (size 1 1) (layers \"F.Cu\") (uuid C5_1))\n"
           "(pad \"2\" smd rect (at 2 0) (size 1 1) (layers \"F.Cu\") (uuid C5_2)))\n");
    CHECK(mt_open(), "different objects");
    const CpOblRuleId rule = CP_OBL_DECOUPLING_LOOP_INDUCTANCE;
    expect_open(mt_obligation(rule, "S:C2 V:U1.1 R:=GND", -1, NH), "C2 is marked as not fitted.",
                "not fitted");
    expect_open(mt_obligation(rule, "S:C3 V:U1.1 R:=GND", -1, NH),
                "C3 is not between the net of the pin and the ground net.", "no ground pad");
    expect_open(mt_obligation(rule, "S:C4 V:U1.1 R:=GND", -1, NH),
                "C4 is not between the net of the pin and the ground net.", "no supply pad");
    expect_open(mt_obligation(rule, "S:C5 V:U1.1 R:=GND", -1, NH),
                "C5 is not between the net of the pin and the ground net.", "pads without a net");
    expect_open(mt_obligation(rule, "S:C1 V:U1.2 R:=GND", -1, NH),
                "C1 is not between the net of the pin and the ground net.", "a ground pin");
    expect_open(mt_obligation(rule, "S:C1 V:U2.1 R:=GND", -1, NH), "U2 has no ground pin.",
                "a chip without a ground pin");
    expect_open(mt_obligation(rule, "S:C1 V:U1 R:=GND", -1, NH),
                "The loop needs the supply pin and the name of the ground net.", "no pin");
    const uint32_t both = mt_obligation(rule, "S:C1.1 S:C1.2 S:C3 V:U1.1 R:=GND", -1, 9 * NH);
    CHECK(mt_judge(both)->state != CP_OBL_PASS, "one capacitor is not compared");
    CHECK(mt_judge(both)->measured.examined == 1U && mt_judge(both)->measured.skipped == 1U,
          "the number of loops");
}

static void test_copper(void)
{
    mt_board();
    draw_chip();
    mt_two_pads("C1", "100n", point(34.4, 30), 90, "GND", "VDD");
    CHECK(mt_open(), "no trace to the capacitor");
    const uint32_t item = loop_obligation(LIMIT);
    expect_open(item, "C1.2 and U1.1 have no complete loop of copper.", "not routed");
    mt_again();
    draw_chip();
    draw_capacitor(1.0, 0.5);
    mt_add("(zone (net \"GND\") (layer \"B.Cu\") (uuid empty) (hatch edge 0.5)\n"
           "(connect_pads (clearance 0.2)) (min_thickness 0.2) (fill yes (thermal_gap 0.3)"
           " (thermal_bridge_width 0.3))\n"
           "(polygon (pts (xy 1 1) (xy 99 1) (xy 99 79) (xy 1 79))))\n");
    CHECK(mt_open(), "a zone without a fill");
    CHECK(mt_judge(item)->state == CP_OBL_NOT_CHECKED, "without a fill");
    CHECK(mt_judge(item)->measured.incomplete, "the copper is not known");
}

/* Two parts with a ground plane on the next layer, on one side of the board. open is a board
 * without the supply trace. */
static void draw_mirror(bool bottom, bool open)
{
    const char *side = bottom ? "B" : "F";
    const char *const nets[2] = {"VDD", "GND"};
    const char *const names[2] = {"U1", "C1"};
    for (int i = 0; i < 2; ++i) {
        mt_add("(footprint \"T:X\" (layer \"%s.Cu\") (uuid %s) (at %d 30)\n"
               "(property \"Reference\" \"%s\" (at 0 0) (layer \"%s.SilkS\"))\n", side, names[i],
               30 + 5 * i, names[i], side);
        for (int k = 0; k < 2; ++k) {
            mt_add("(pad \"%d\" smd rect (at 0 %d) (size 0.8 0.8) (layers \"%s.Cu\")"
                   " (net \"%s\") (uuid p%d%d))\n", k + 1, k == 0 ? -1 : 1, side, nets[k], i, k);
        }
        mt_add(")\n");
    }
    if (!open) {
        mt_track(bottom ? "B.Cu" : "F.Cu", point(30, 29), point(35, 29), 300000, "VDD");
    }
    mt_track(bottom ? "B.Cu" : "F.Cu", point(30, 31), point(35, 31), 300000, "GND");
    mt_plane("GND", bottom ? "In2.Cu" : "In1.Cu", box(1, 1, 99, 79), NULL, 0U);
    mt_via("v", point(35, 32), "GND");
    mt_track(bottom ? "B.Cu" : "F.Cu", point(35, 32), point(35, 31), 300000, "GND");
}

/* A long way with many corners, and a way with many vias. The calculation has a limited number of
 * places, so it says that there is no result. */
static void test_long_ways(void)
{
    mt_board();
    draw_chip();
    mt_two_pads("C1", "100n", point(34.4, 30), 90, "GND", "VDD");
    track("tc1", point(34.4, 30.8), point(34.4, 31.8), 0.3, "GND");
    mt_via("vc1", point(34.4, 31.8), "GND");
    CHECK(mt_open(), "the start");
    const uint32_t item = loop_obligation(9 * NH);
    mt_again();
    draw_mirror(false, true);
    for (int i = 0; i < 60; ++i) {
        const double x = 35.0 + 0.4 * i;
        mt_track("F.Cu", point(x, i % 2 == 0 ? 29.0 : 20.0), point(x, i % 2 == 0 ? 20.0 : 29.0),
                 150000, "VDD");
        mt_track("F.Cu", point(x, i % 2 == 0 ? 20.0 : 29.0),
                 point(x + 0.4, i % 2 == 0 ? 20.0 : 29.0), 150000, "VDD");
    }
    mt_track("F.Cu", point(59, 29), point(59, 28), 150000, "VDD");
    mt_track("F.Cu", point(59, 28), point(60, 28), 150000, "VDD");
    mt_track("F.Cu", point(60, 28), point(60, 15), 150000, "VDD");
    mt_track("F.Cu", point(60, 15), point(30, 15), 150000, "VDD");
    mt_track("F.Cu", point(30, 15), point(30, 29), 150000, "VDD");
    CHECK(mt_open(), "many corners");
    expect_open(item, "too far away along the copper to calculate the loop.", "too many corners");
    mt_again();
    draw_mirror(false, true);
    for (int i = 0; i < 12; ++i) {
        const double x = 35.0 - 0.4 * i;
        mt_track(i % 2 == 0 ? "F.Cu" : "B.Cu", point(x, i == 0 ? 29.0 : i % 2 == 0 ? 10.0 : 25.0),
                 point(x, i % 2 == 0 ? 25.0 : 10.0), 150000, "VDD");
        mt_track(i % 2 == 0 ? "F.Cu" : "B.Cu", point(x, i % 2 == 0 ? 25.0 : 10.0),
                 point(x - 0.4, i % 2 == 0 ? 25.0 : 10.0), 150000, "VDD");
        mt_add("(via (at %.3f %d) (size 0.3) (drill 0.15) (layers \"F.Cu\" \"B.Cu\")"
               " (net \"VDD\") (uuid hop%d))\n", x - 0.4, i % 2 == 0 ? 25 : 10, i);
    }
    mt_track("F.Cu", point(30.2, 10), point(30, 10), 150000, "VDD");
    mt_track("F.Cu", point(30, 10), point(30, 29), 150000, "VDD");
    CHECK(mt_open(), "many vias");
    expect_open(item, "too far away along the copper to calculate the loop.", "too many vias");
}

/* The worst loop counts, and an edit changes the result. */
static void test_edits(void)
{
    /* The worst capacitor is the last or the first one. Two obligations that only have another
     * order are the same, so the names are different. */
    static const char *const names[2] = {"C2", "C3"};
    static const char *const both_texts[2] = {"S:C1.1 S:C2.1 V:U1.1 R:=GND",
                                              "S:C3.1 S:C1.1 V:U1.1 R:=GND"};
    mt_board();
    draw_chip();
    draw_capacitor(1.0, 0.5);
    CHECK(mt_open(), "one capacitor");
    const uint32_t one = loop_obligation(9 * NH);
    const int64_t first = most(one);
    for (int i = 0; i < 2; ++i) {
        char text[64];
        (void)snprintf(text, sizeof text, "S:%s.1 V:U1.1 R:=GND", names[i]);
        mt_again();
        draw_chip();
        draw_capacitor(1.0, 0.5);
        mt_two_pads(names[i], "100n", point(44.4, 30), 90, "GND", "VDD");
        track("te1", point(44.4, 30.8), point(44.4, 33), 0.3, "GND");
        track("te2", point(44.4, 29.2), point(44.4, 27), 0.3, "VDD");
        mt_via("ve1", point(44.4, 33), "GND");
        mt_via("ve2", point(44.4, 27), "VDD");
        CHECK(mt_open(), "two capacitors");
        const CpOblRuleId rule = CP_OBL_DECOUPLING_LOOP_INDUCTANCE;
        const uint32_t far = mt_obligation(rule, text, -1, 9 * NH);
        const uint32_t both = mt_obligation(rule, both_texts[i], -1, 9 * NH);
        CHECK(most(one) == first, "another capacitor changes nothing");
        CHECK(most(far) > first && most(both) == most(far), "the worst one counts");
        CHECK(least(both) >= least(one) && least(both) >= least(far), "for both bounds");
        CHECK(mt_judge(both)->measured.examined == 2U, "two loops");
        CHECK(mt_place_near(both, point(44.4, 29.2), 2000000), "the place of the worst one");
    }
    /* The trace becomes thinner. */
    mt_again();
    draw_chip();
    draw_capacitor(1.0, 0.2);
    CHECK(mt_open(), "thinner traces");
    CHECK(most(one) > first, "a higher inductance");
}

/* All parts on the bottom are the same as on the top. */
static void test_sides(void)
{
    mt_board();
    draw_mirror(false, false);
    CHECK(mt_open(), "parts on the top");
    const uint32_t item = loop_obligation(9 * NH);
    const int64_t top[2] = {least(item), most(item)};
    mt_again();
    draw_mirror(true, false);
    CHECK(mt_open(), "parts on the bottom");
    CHECK(llabs(least(item) - top[0]) < 1000 && llabs(most(item) - top[1]) < 1000,
          "the same on both sides");
}

/* A capacitor with wires, and a chip with its parts on the other side. */
static void test_holes(void)
{
    mt_board();
    part("U1", "30 30");
    pad("1", "(at 0 -1) (size 0.8 0.8)", "VDD");
    pad("2", "(at 0 1) (size 0.8 0.8)", "GND");
    mt_add(")\n(footprint \"T:C\" (layer \"B.Cu\") (uuid C1) (at 35 30)\n"
           "(property \"Reference\" \"C1\" (at 0 0) (layer \"B.SilkS\"))\n"
           "(pad \"1\" thru_hole circle (at 0 -1.25) (size 1.6 1.6) (drill 0.8)"
           " (layers \"*.Cu\" \"*.Mask\") (net \"VDD\") (uuid C1_1))\n"
           "(pad \"2\" thru_hole circle (at 0 1.25) (size 1.6 1.6) (drill 0.8)"
           " (layers \"*.Cu\" \"*.Mask\") (net \"GND\") (uuid C1_2)))\n");
    mt_track("F.Cu", point(30, 29), point(35, 28.75), 300000, "VDD");
    mt_track("F.Cu", point(30, 31), point(35, 31.25), 300000, "GND");
    CHECK(mt_open(), "a capacitor with wires on the bottom");
    const uint32_t item = loop_obligation(20 * NH);
    CHECK(mt_judge(item)->state == CP_OBL_PASS, "a loop with a value");
    /* A rectangle of 5 mm x 2.5 mm with a radius of 0.1 mm to 0.4 mm, and 1.5 mm of height. */
    CHECK(most(item) > 4 * NH && most(item) < 12 * NH, "the size of the value");
    CHECK(least(item) > NH, "not zero");
}

/* Ground planes on In1.Cu and on B.Cu, and the supply in between or below. patch is a piece of
 * supply copper on In2.Cu with two holes. */
static void draw_three_planes(bool patch)
{
    const CpBoardBox hole = box(29.6, 28.6, 30.6, 29.6);
    const CpBoardBox other = box(33.9, 27.7, 34.9, 28.7);
    const CpBoardBox holes[2] = {hole, other};
    draw_capacitor(1.0, 0.5);
    part("U1", "30 30");
    pad("1", "(at 1 -0.5) (size 1 0.4)", "VDD");
    pad("2", "(at 1 0.5) (size 1 0.4)", "GND");
    mt_add(")\n");
    track("tu1", point(31.0, 29.5), point(30.1, 29.1), 0.4, "VDD");
    track("tu2", point(31.0, 30.5), point(30.1, 30.9), 0.4, "GND");
    mt_via("vu1", point(30.1, 29.1), "VDD");
    mt_via("vu2", point(30.1, 30.9), "GND");
    mt_plane("GND", "In1.Cu", box(1, 1, 99, 79), holes, 2U);
    mt_plane(patch ? "VDD" : "GND", "B.Cu", box(1, 1, 99, 79), holes, patch ? 0U : 2U);
    if (patch) {
        mt_plane("VDD", "In2.Cu", box(33.9, 25, 34.9, 28.7), NULL, 0U);
        mt_via("vx", point(34.4, 25.5), "VDD");
    } else {
        mt_plane("VDD", "In2.Cu", box(1, 1, 99, 79), NULL, 0U);
    }
}

static void test_planes(void)
{
    mt_board();
    draw_chip();
    draw_capacitor(1.0, 0.5);
    CHECK(mt_open(), "two planes");
    const uint32_t item = loop_obligation(9 * NH);
    const int64_t two[2] = {least(item), most(item)};
    mt_again();
    draw_three_planes(false);
    CHECK(mt_open(), "three planes");
    CHECK(near((double)most(item), (double)two[1], 0.02), "a plane below changes little");
    CHECK(near((double)least(item), (double)two[0], 0.02), "also for the smallest value");
    mt_again();
    draw_three_planes(true);
    CHECK(mt_open(), "the supply plane on the bottom");
    CHECK(most(item) > two[1] + NH / 4, "longer vias");
    CHECK(least(item) > NH / 2 && least(item) < most(item), "the current can leave at In2.Cu");
    CHECK(least(item) < two[0] + NH / 100, "so the via below In2.Cu adds nothing to the least");
}

/* A trace of the supply on In2.Cu is between the two ground planes, so they cannot be mirrors
 * together. One plane more gives the current one more possible way, so the bound does not grow. */
static void test_trace_between(void)
{
    int64_t values[2] = {0, 0};
    mt_board();
    for (int i = 0; i < 2; ++i) {
        mt_again();
        part("U1", "30 30");
        pad("1", "(at 0 -1) (size 0.8 0.8)", "VDD");
        pad("2", "(at 0 1) (size 0.8 0.8)", "GND");
        mt_add(")\n");
        part("C1", "40 30");
        pad("1", "(at 0 -1) (size 0.8 0.8)", "VDD");
        pad("2", "(at 0 1) (size 0.8 0.8)", "GND");
        mt_add(")\n");
        track("t1", point(30, 29), point(30, 28), 0.3, "VDD");
        track("t2", point(40, 29), point(40, 28), 0.3, "VDD");
        track("t3", point(30, 31), point(30, 32), 0.3, "GND");
        track("t4", point(40, 31), point(40, 32), 0.3, "GND");
        mt_via("v1", point(30, 28), "VDD");
        mt_via("v2", point(40, 28), "VDD");
        mt_via("v3", point(30, 32), "GND");
        mt_via("v4", point(40, 32), "GND");
        mt_track("In2.Cu", point(30, 28), point(40, 28), 300000, "VDD");
        const CpBoardBox holes[2] = {box(29.5, 27.5, 30.5, 28.5), box(39.5, 27.5, 40.5, 28.5)};
        mt_plane("GND", "In1.Cu", box(1, 1, 99, 79), holes, 2U);
        if (i == 1) {
            mt_plane("GND", "B.Cu", box(1, 1, 99, 79), holes, 2U);
        }
        CHECK(mt_open(), "a trace between two planes");
        values[i] = most(loop_obligation(90 * NH));
        CHECK(least(loop_obligation(90 * NH)) > 0, "a smallest value");
    }
    printf("     trace between two planes: %.2f nH, with one plane %.2f nH\n",
           (double)values[1] / NH, (double)values[0] / NH);
    CHECK(values[0] < 90 * NH && values[1] <= values[0] + NH / 100, "one more plane");
}

/* Two traces of 40 mm that are exactly above each other, on the two sides of the board. wall is a
 * ground plane between them. */
static void draw_pair(double width, bool wall)
{
    part("U1", "10 30");
    pad("1", "(at 0 0) (size 1 1)", "VDD");
    pad("2", "(at -2 0) (size 1 1)", "GND");
    mt_add(")\n");
    part("C1", "50 30");
    pad("1", "(at 2 0) (size 1 1)", "GND");
    pad("2", "(at 0 0) (size 1 1)", "VDD");
    mt_add(")\n");
    track("t1", point(10, 30), point(50, 30), width, "VDD");
    mt_track("B.Cu", point(8, 30), point(52, 30), (int32_t)lround(width * MM), "GND");
    mt_via("v1", point(8, 30), "GND");
    mt_via("v2", point(52, 30), "GND");
    if (wall) {
        mt_plane("GND", "In1.Cu", box(1, 1, 99, 79), NULL, 0U);
    }
}

static void test_pair(void)
{
    mt_board();
    for (int i = 0; i < 2; ++i) {
        const double width = i == 0 ? 2.0 : 0.3;
        /* Without a plane, the mirror of each trace is in the middle between both. */
        const CpLoopStrip half = {width, 0.035, 1.535 / 2.0};
        const double known = 2.0 * 40.0 * cp_loop_strip(&half) * NH;
        mt_again();
        draw_pair(width, false);
        CHECK(mt_open(), "two traces above each other");
        const uint32_t item = loop_obligation(90 * NH);
        CHECK((double)least(item) < known, "both share the field between them");
        CHECK((double)least(item) > 0.5 * known, "but most of the field is known");
        CHECK((double)most(item) > known && (double)most(item) < 1.5 * known, "the upper bound");
        mt_again();
        draw_pair(width, true);
        CHECK(mt_open(), "with a plane between them");
        const CpLoopStrip above = {width, 0.035, 0.2};
        const double plane = 40.0 * cp_loop_strip(&above) * NH;
        CHECK((double)least(item) < 1.1 * plane && (double)least(item) > 0.5 * plane, "the plane");
        CHECK((double)most(item) > plane && (double)most(item) < 1.5 * plane + 2.0 * NH, "above");
    }
}

/* The capacitor is on the bottom, so each of the two traces is the only copper of a pad. Both give
 * a part of the lower bound, and they share the field between them. */
static void test_shared_field(void)
{
    const double widths[2] = {2.0, 0.3};
    /* Each trace has the field up to the middle between both. */
    const double bounds[2] = {5.262, 30.175};
    mt_board();
    for (int i = 0; i < 2; ++i) {
        const CpLoopStrip half = {widths[i], 0.035, 1.535 / 2.0};
        const double known = 2.0 * 40.0 * cp_loop_strip(&half) * NH;
        mt_again();
        part("U1", "10 30");
        pad("1", "(at 0 0) (size 1 1)", "VDD");
        pad("2", "(at -2 0) (size 1 1)", "GND");
        mt_add(")\n(footprint \"T:C\" (layer \"B.Cu\") (uuid C1) (at 50 30)\n"
               "(property \"Reference\" \"C1\" (at 0 0) (layer \"B.SilkS\"))\n"
               "(pad \"1\" smd rect (at 0 0) (size 1 1) (layers \"B.Cu\") (net \"GND\")"
               " (uuid pb1))\n"
               "(pad \"2\" smd rect (at 2 0) (size 1 1) (layers \"B.Cu\") (net \"VDD\")"
               " (uuid pb2)))\n");
        mt_via("v1", point(8, 30), "GND");
        mt_via("v2", point(52, 30), "VDD");
        track("t1", point(10, 30), point(50, 30), widths[i], "VDD");
        track("t2", point(50, 30), point(52, 30), 0.3, "VDD");
        mt_track("B.Cu", point(8, 30), point(50, 30), (int32_t)lround(widths[i] * MM), "GND");
        CHECK(mt_open(), "traces above each other");
        const uint32_t item = loop_obligation(90 * NH);
        CHECK((double)least(item) < known, "the lower bound");
        CHECK(near((double)least(item), bounds[i] * NH, 0.001), "a half of the field for each");
        CHECK((double)most(item) > known && (double)most(item) < 1.5 * known, "the upper bound");
    }
}

/* The supply trace goes 40 mm away on the top and comes back below the plane to a capacitor on the
 * bottom. The plane separates the two fields, so the lower bound has nearly all of both. */
static void test_fold(void)
{
    const CpBoardBox hole = box(49.5, 28.5, 50.5, 29.5);
    const CpLoopStrip above = {0.3, 0.035, 0.2175};
    const CpLoopStrip below = {0.3, 0.035, 1.2825};
    const double known = 40.0 * (cp_loop_strip(&above) + cp_loop_strip(&below)) * NH;
    mt_board();
    part("U1", "10 30");
    pad("1", "(at 0 -1) (size 0.8 0.8)", "VDD");
    pad("2", "(at 0 1) (size 0.8 0.8)", "GND");
    mt_add(")\n(footprint \"T:C\" (layer \"B.Cu\") (uuid C1) (at 10 30)\n"
           "(property \"Reference\" \"C1\" (at 0 0) (layer \"B.SilkS\"))\n"
           "(pad \"1\" smd rect (at 0 -1) (size 0.8 0.8) (layers \"B.Cu\") (net \"VDD\")"
           " (uuid pb1))\n"
           "(pad \"2\" smd rect (at 0 3) (size 0.8 0.8) (layers \"B.Cu\") (net \"GND\")"
           " (uuid pb2)))\n");
    track("t1", point(10, 29), point(50, 29), 0.3, "VDD");
    mt_track("B.Cu", point(50, 29), point(10, 29), 300000, "VDD");
    track("t2", point(10, 31), point(10, 32), 0.3, "GND");
    mt_track("B.Cu", point(10, 33), point(10, 32), 300000, "GND");
    mt_via("v1", point(50, 29), "VDD");
    mt_via("v2", point(10, 32), "GND");
    mt_plane("GND", "In1.Cu", box(1, 1, 99, 79), &hole, 1U);
    CHECK(mt_open(), "a trace that comes back");
    const uint32_t item = loop_obligation(90 * NH);
    CHECK((double)least(item) > 0.8 * known && (double)least(item) < 1.05 * known, "both sides");
    CHECK((double)most(item) > known && (double)most(item) < 1.2 * known + 3 * NH, "above");
}

/* With a second via beside each via of the capacitor, no via has all of the current. */
static void test_more_vias(void)
{
    int64_t values[2] = {0, 0};
    mt_board();
    for (int i = 0; i < 2; ++i) {
        mt_again();
        draw_chip();
        draw_capacitor(1.0, 0.5);
        if (i > 0) {
            track("tx1", point(34.4, 31.8), point(35.4, 31.8), 0.5, "GND");
            mt_via("vx1", point(35.4, 31.8), "GND");
            track("tx2", point(34.4, 28.2), point(33.4, 28.2), 0.5, "VDD");
            mt_via("vx2", point(33.4, 28.2), "VDD");
        }
        CHECK(mt_open(), "one via or two vias");
        values[i] = least(loop_obligation(90 * NH));
    }
    /* Only the two parts still have all of the current. */
    CHECK(values[1] < values[0] / 2 + NH / 10, "a smaller lower bound");
}

/* Two equal supply traces of 10 mm around an empty area: each has a half of the current, and the
 * loop has about half of the inductance of one trace. */
static void test_ring(void)
{
    const CpLoopStrip strip = {0.3, 0.035, 0.2175};
    mt_board();
    part("U1", "30 30");
    pad("1", "(at 0 0) (size 0.8 0.8)", "VDD");
    pad("2", "(at -1.5 0) (size 0.8 0.8)", "GND");
    mt_add(")\n");
    part("C1", "40 30");
    pad("1", "(at 0 0) (size 0.8 0.8)", "VDD");
    pad("2", "(at 1.5 0) (size 0.8 0.8)", "GND");
    mt_add(")\n");
    for (int i = 0; i < 2; ++i) {
        const double side = i == 0 ? 28.0 : 32.0;
        mt_track("F.Cu", point(30, 30), point(30, side), 300000, "VDD");
        mt_track("F.Cu", point(30, side), point(40, side), 300000, "VDD");
        mt_track("F.Cu", point(40, side), point(40, 30), 300000, "VDD");
        mt_via(i == 0 ? "v1" : "v2", point(i == 0 ? 28.5 : 41.5, 30), "GND");
    }
    mt_plane("GND", "In1.Cu", box(1, 1, 99, 79), NULL, 0U);
    CHECK(mt_open(), "two traces beside each other");
    const uint32_t item = loop_obligation(90 * NH);
    CHECK((double)least(item) < 7.0 * cp_loop_strip(&strip) * NH, "half of the current");
    CHECK((double)most(item) > 7.0 * cp_loop_strip(&strip) * NH, "the upper bound");
}

/* Two parts 5 mm apart with a supply trace, and a ground via below each of them. */
static void draw_two(void)
{
    part("U1", "30 30");
    pad("1", "(at 0 -1) (size 0.8 0.8)", "VDD");
    pad("2", "(at 0 1) (size 0.8 0.8)", "GND");
    mt_add(")\n");
    part("C1", "35 30");
    pad("1", "(at 0 -1) (size 0.8 0.8)", "VDD");
    pad("2", "(at 0 1) (size 0.8 0.8)", "GND");
    mt_add(")\n");
    track("t1", point(30, 29), point(35, 29), 0.3, "VDD");
    mt_via("v1", point(30, 32), "GND");
    mt_via("v2", point(35, 32), "GND");
}

/* The ground plane has two pieces with a gap of 0.4 mm. Each has a via, and only a long trace on
 * the top connects the two sides. */
static void test_two_pieces(void)
{
    int64_t values[2] = {0, 0};
    mt_board();
    for (int i = 0; i < 2; ++i) {
        const double gap = i == 0 ? 0.0 : 0.2;
        mt_again();
        draw_two();
        track("t2", point(30, 31), point(30, 41), 0.3, "GND");
        track("t3", point(30, 41), point(35, 41), 0.3, "GND");
        track("t4", point(35, 41), point(35, 31), 0.3, "GND");
        mt_plane("GND", "In1.Cu", box(1, 1, 32.5 - gap, 79), NULL, 0U);
        mt_plane("GND", "In1.Cu", box(32.5 + gap, 1, 99, 79), NULL, 0U);
        CHECK(mt_open(), "a plane with two pieces");
        values[i] = most(loop_obligation(90 * NH));
    }
    CHECK(values[0] < 3 * NH, "one plane");
    CHECK(values[1] > values[0] + 5 * NH, "the current cannot go across the gap");
}

/* A patch of ground copper on the bottom, which is too small for a mirror. The current of a via
 * starts with the width of its hole and not with that of the patch. */
static void test_patch(void)
{
    mt_board();
    draw_two();
    track("t2", point(30, 31), point(30, 32), 0.3, "GND");
    track("t3", point(35, 31), point(35, 32), 0.3, "GND");
    mt_plane("GND", "B.Cu", box(29.5, 30.1, 35.5, 33.9), NULL, 0U);
    CHECK(mt_open(), "a patch");
    const uint32_t item = loop_obligation(90 * NH);
    CHECK(near((double)most(item), 8.691 * NH, 0.001), "the current grows from the hole");
}

/* An arc, a pad with its own shape, a board without a stackup and without an edge. */
static void test_other_shapes(void)
{
    static const char start[] =
        "(kicad_pcb (version 20260206) (generator \"pcbnew\") (generator_version \"10.0\")\n"
        "(general (thickness 1.6))\n"
        "(layers (0 \"F.Cu\" signal) (4 \"In1.Cu\" signal) (6 \"In2.Cu\" signal)\n"
        "(2 \"B.Cu\" signal) (5 \"F.SilkS\" user) (25 \"Edge.Cuts\" user))\n";
    mt_board();
    draw_mirror(false, true);
    mt_add("(arc (start 30 29) (mid 32.5 28) (end 35 29) (width 0.3) (layer \"F.Cu\")"
           " (net \"VDD\") (uuid arc1))\n");
    CHECK(mt_open(), "an arc");
    const uint32_t item = loop_obligation(9 * NH);
    CHECK(mt_judge(item)->state == CP_OBL_PASS, "a loop with an arc");
    const int64_t arc = most(item);
    mt_again();
    draw_mirror(false, false);
    CHECK(mt_open(), "a straight trace");
    CHECK(most(item) < arc && most(item) > arc / 2, "the arc is a little longer");
    mt_again_empty();
    mt_add("%s", start);
    draw_mirror(false, false);
    CHECK(mt_open(), "without a stackup and an edge");
    CHECK(mt_judge(item)->has_value || mt_judge(item)->measured.incomplete, "no refusal");
    mt_again();
    draw_mirror(false, false);
    mt_add("(footprint \"T:C\" (layer \"F.Cu\") (uuid C9) (at 45 30)\n"
           "(property \"Reference\" \"C9\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"1\" smd custom (at 0 -1) (size 0.4 0.4) (layers \"F.Cu\") (net \"VDD\")\n"
           "(options (clearance outline) (anchor rect)) (primitives (gr_poly (pts (xy -0.5 -0.4)"
           " (xy 0.5 -0.4) (xy 0.5 0.4) (xy -0.5 0.4)) (width 0) (fill yes))) (uuid C9_1))\n"
           "(pad \"2\" smd rect (at 0 1) (size 0.8 0.8) (layers \"F.Cu\") (net \"GND\")"
           " (uuid C9_2)))\n");
    mt_track("F.Cu", point(35, 29), point(45, 29), 300000, "VDD");
    mt_track("F.Cu", point(35, 31), point(45, 31), 300000, "GND");
    CHECK(mt_open(), "a pad with its own shape");
    const uint32_t other = mt_obligation(CP_OBL_DECOUPLING_LOOP_INDUCTANCE, "S:C9.1 V:U1.1 R:=GND",
                                         -1, 30 * NH);
    CHECK(mt_judge(other)->state == CP_OBL_PASS && most(other) > most(item), "it has a value");
}

/* A wide chip with short ways: the straight lines through the parts are the largest part. */
static void test_large_parts(void)
{
    mt_board();
    part("U1", "30 30");
    pad("1", "(at 0 -3) (size 0.4 0.4)", "VDD");
    pad("2", "(at 0 3) (size 0.4 0.4)", "GND");
    mt_add(")\n");
    part("C1", "31 30");
    pad("1", "(at 0 -3) (size 0.4 0.4)", "VDD");
    pad("2", "(at 0 3) (size 0.4 0.4)", "GND");
    mt_add(")\n");
    track("t1", point(30, 27), point(31, 27), 0.4, "VDD");
    track("t2", point(30, 33), point(31, 33), 0.4, "GND");
    CHECK(mt_open(), "wide parts");
    const uint32_t item = loop_obligation(9 * NH);
    CHECK(mt_judge(item)->state == CP_OBL_PASS, "a narrow loop");
    CHECK(mt_note_has(item, " nH in the two parts."), "the parts have the largest part");
    /* A rectangle of 1 mm x 6 mm with the radius of a flat wire of 0.4 mm. */
    const double known = rectangle(6.0, 1.0, (0.4 + 0.035) / 4.0);
    CHECK((double)most(item) > known * NH && (double)most(item) < 1.15 * known * NH,
          "the closed formula");
    CHECK((double)least(item) < known * NH, "the lower bound");
}

void test_measure_loop(void)
{
    test_wires();
    test_strips();
    test_opposite();
    test_least();
    test_layouts();
    test_o7();
    test_new_via();
    test_shared_via();
    test_long_line();
    test_zone_at_via();
    test_other_vias();
    test_no_fix();
    test_objects();
    test_copper();
    test_long_ways();
    test_edits();
    test_sides();
    test_holes();
    test_planes();
    test_trace_between();
    test_pair();
    test_shared_field();
    test_fold();
    test_ring();
    test_more_vias();
    test_two_pieces();
    test_patch();
    test_other_shapes();
    test_large_parts();
    test_loop_planes();
    test_loop_areas();
}
