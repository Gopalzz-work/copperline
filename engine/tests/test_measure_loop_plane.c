#include "test_measure_loop.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "measure_testing.h"
#include "../src/measure_work.h"

/* The bounds of the loop inductance above planes with openings, and without a stackup. The
 * expected numbers come from two separate programs without code of the engine: boundary elements
 * for the field across a long trace, and the field in an opening of a thin plane in three
 * dimensions. See docs/measurements/loop-inductance.md. */

enum {
    NH = 1000000
};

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

/* A part with a pad for each net, one at first and one at second from the place. */
static void part(const char *name, CpBoardPoint at, CpBoardPoint second)
{
    mt_add("(footprint \"T:P\" (layer \"F.Cu\") (uuid %s) (at %.6f %.6f)\n"
           "(property \"Reference\" \"%s\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"1\" smd rect (at 0 0) (size 0.4 0.4) (layers \"F.Cu\") (net \"VDD\")"
           " (uuid %s_1))\n"
           "(pad \"2\" smd rect (at %.6f %.6f) (size 0.4 0.4) (layers \"F.Cu\") (net \"GND\")"
           " (uuid %s_2)))\n", name, (double)at.x / MM, (double)at.y / MM, name, name,
           (double)second.x / MM, (double)second.y / MM, name);
}

static uint32_t obligation(int64_t max)
{
    return mt_obligation(CP_OBL_DECOUPLING_LOOP_INDUCTANCE, "S:C1.1 V:U1.1 R:=GND", -1, max);
}

/* The bounds of the result in nH. */
static double most(uint32_t item)
{
    const CpOblMeasurement *value = &mt_judge(item)->measured;
    CHECK(value->has_value && !value->incomplete, "a value");
    return (double)(value->high + value->error) / NH;
}

static double least(uint32_t item)
{
    const CpOblMeasurement *value = &mt_judge(item)->measured;
    return (double)(value->low - value->error) / NH;
}

/* ---- Long openings below a trace ------------------------------------------------------------- */

/* The supply trace goes from x = 10 mm to x = 50 mm at y = 30 mm, and a ground via is beside each
 * end of it. */
static void draw_long(double width)
{
    part("U1", point(10, 30), point(-1.2, 0));
    part("C1", point(50, 30), point(1.2, 0));
    mt_track("F.Cu", point(10, 30), point(50, 30), (int32_t)lround(width * MM), "VDD");
    mt_track("F.Cu", point(8.2, 30), point(8.8, 30), 400000, "GND");
    mt_track("F.Cu", point(51.8, 30), point(51.2, 30), 400000, "GND");
    mt_via("v1", point(8.2, 30), "GND");
    mt_via("v2", point(51.8, 30), "GND");
}

/* The width of the trace, the layer of the ground plane, its openings below the trace, a second
 * plane on In2.Cu, and the inductance of the trace above the planes in nH. For a narrow trace above
 * one plane it is from the calculation in three dimensions, which has the ends of the opening. The
 * others are 40 mm of the calculation across the trace. */
typedef struct {
    double width;
    int layer;
    double holes[2][2];
    bool second;
    double known;
} Long;

static void check_long(const Long *row, uint32_t item)
{
    char label[96];
    CpBoardBox holes[2];
    size_t count = 0U;
    for (int i = 0; i < 2; ++i) {
        if (row->holes[i][1] > row->holes[i][0]) {
            holes[count] = box(9.5, 30.0 + row->holes[i][0], 50.5, 30.0 + row->holes[i][1]);
            count++;
        }
    }
    (void)snprintf(label, sizeof label, "width %.2f, layer %d, opening from %.2f to %.2f",
                   row->width, row->layer, row->holes[0][0], row->holes[0][1]);
    mt_again();
    draw_long(row->width);
    mt_plane("GND", row->layer == 1 ? "In1.Cu" : "In2.Cu", box(1, 1, 99, 79), holes, count);
    if (row->second) {
        mt_plane("GND", "In2.Cu", box(1, 1, 99, 79), NULL, 0U);
    }
    CHECK(mt_open(), label);
    /* The vias, the parts and their short traces are not in the known value. */
    CHECK(least(item) < row->known + 1.0, label);
    CHECK(least(item) > 0.35 * row->known, label);
    CHECK(most(item) > row->known, label);
    CHECK(most(item) < 1.6 * row->known + 3.0, label);
}

static void test_long_openings(void)
{
    static const Long rows[] = {
        {0.30, 1, {{0.00, 0.00}, {0.00, 0.00}}, false, 12.88},
        {0.30, 1, {{-0.76, 0.76}, {0.00, 0.00}}, false, 24.27},
        {0.30, 1, {{-0.76, 0.76}, {0.00, 0.00}}, true, 21.99},
        {0.30, 1, {{-1.50, 1.50}, {0.00, 0.00}}, false, 29.98},
        {0.30, 1, {{-2.90, 2.90}, {0.00, 0.00}}, false, 36.31},
        {0.30, 1, {{-3.50, 3.50}, {0.00, 0.00}}, false, 38.30},
        {0.30, 1, {{-8.00, 8.00}, {0.00, 0.00}}, true, 26.79},
        {1.00, 1, {{-1.12, 1.12}, {0.00, 0.00}}, false, 16.72},
        {0.20, 1, {{-1.00, 2.50}, {0.00, 0.00}}, false, 32.07},
        {0.15, 1, {{-0.50, 0.50}, {0.00, 0.00}}, false, 25.24},
        {1.00, 1, {{0.10, 1.50}, {0.00, 0.00}}, false, 7.86},
        {2.00, 1, {{-0.40, 0.60}, {0.00, 0.00}}, false, 4.88},
        {2.00, 1, {{0.30, 20.00}, {0.00, 0.00}}, false, 5.02},
        {0.30, 2, {{-2.50, 2.50}, {0.00, 0.00}}, false, 33.78},
        {1.00, 2, {{-1.00, 3.50}, {0.00, 0.00}}, false, 22.31},
        {0.30, 1, {{-20.00, -0.15}, {0.15, 20.00}}, false, 16.15},
        {0.30, 1, {{-20.00, -0.05}, {0.05, 20.00}}, false, 25.85},
        {1.00, 1, {{-20.00, -0.30}, {0.30, 20.00}}, false, 8.97},
        {0.50, 1, {{-4.00, -0.20}, {0.60, 1.50}}, false, 10.85},
        {0.30, 2, {{-20.00, -0.30}, {0.30, 20.00}}, false, 32.20},
        {1.00, 2, {{-20.00, -0.10}, {0.10, 20.00}}, false, 39.26},
        {1.00, 2, {{-20.00, -1.00}, {1.00, 20.00}}, false, 20.31}};
    mt_board();
    draw_long(0.3);
    CHECK(mt_open(), "the start");
    const uint32_t item = obligation(90 * NH);
    for (size_t i = 0U; i < sizeof rows / sizeof rows[0]; ++i) {
        check_long(&rows[i], item);
    }
}

/* The trace is above the middle of an opening of 1.52 mm. Its inductance is about 24 nH, so it must
 * not fail with a limit of 27 nH. */
static void test_limit_above_opening(void)
{
    const CpBoardBox hole = box(9.5, 29.24, 50.5, 30.76);
    mt_board();
    draw_long(0.3);
    mt_plane("GND", "In1.Cu", box(1, 1, 99, 79), &hole, 1U);
    CHECK(mt_open(), "an opening");
    const uint32_t item = obligation(27 * NH);
    CHECK(mt_judge(item)->state == CP_OBL_NOT_CHECKED, "the limit is between the bounds");
}

/* ---- Gaps across a trace --------------------------------------------------------------------- */

/* A filled zone with this outline. */
static void area(const char *net, const char *layer, const CpBoardPoint *points, size_t count)
{
    static unsigned number = 0U;
    number++;
    mt_add("(zone (net \"%s\") (layer \"%s\") (uuid area%u) (hatch edge 0.5)\n"
           "(connect_pads (clearance 0.2)) (min_thickness 0.2) (fill yes (thermal_gap 0.3)"
           " (thermal_bridge_width 0.3))\n", net, layer, number % 1000U);
    for (int i = 0; i < 2; ++i) {
        mt_add(i == 0 ? "(polygon (pts" : "(filled_polygon (layer \"%s\") (pts", layer);
        for (size_t k = 0U; k < count; ++k) {
            mt_add(" (xy %.6f %.6f)", (double)points[k].x / MM, (double)points[k].y / MM);
        }
        mt_add("))\n");
    }
    mt_add(")\n");
}

/* Two parts 10 mm apart with a straight supply trace at y = 40 mm. The ground pads have vias, and a
 * wide ground trace that goes far around. The via of C1 is at x = second. */
static void draw_two(double second)
{
    part("U1", point(45, 40), point(0, 2));
    part("C1", point(55, 40), point(0, 2));
    mt_track("F.Cu", point(45, 40), point(55, 40), 300000, "VDD");
    mt_track("F.Cu", point(45, 42), point(45, 70), 2000000, "GND");
    mt_track("F.Cu", point(45, 70), point(second, 70), 2000000, "GND");
    mt_track("F.Cu", point(second, 70), point(second, 42), 2000000, "GND");
    mt_track("F.Cu", point(second, 42), point(55, 42), 300000, "GND");
    mt_via("v1", point(45, 42), "GND");
    mt_via("v2", point(second, 42), "GND");
}

/* A gap through all of the plane at this place of the trace. lean is the distance along the trace
 * for each mm across it. */
static void draw_split(double at, double gap, double lean)
{
    const double wide = gap / 2.0 * sqrt(1.0 + lean * lean);
    const double top = at - 39.0 * lean;
    const double end = at + 39.0 * lean;
    const CpBoardPoint left[4] = {point(1, 1), point(top - wide, 1), point(end - wide, 79),
                                  point(1, 79)};
    const CpBoardPoint right[4] = {point(top + wide, 1), point(99, 1), point(99, 79),
                                   point(end + wide, 79)};
    area("GND", "In1.Cu", left, 4U);
    area("GND", "In1.Cu", right, 4U);
}

/* No current goes across a gap through all of the plane. For a gap of 0.2 mm and 79 mm, the
 * formula for a thin slot gives 6.8 nH more than for the closed plane. */
static void test_splits(void)
{
    static const double leans[3] = {0.0, 0.3, 1.0};
    mt_board();
    draw_two(55);
    mt_plane("GND", "In1.Cu", box(1, 1, 99, 79), NULL, 0U);
    CHECK(mt_open(), "a closed plane");
    const uint32_t item = obligation(13 * NH);
    CHECK(mt_judge(item)->state == CP_OBL_PASS, "a closed plane passes");
    const double closed = most(item);
    for (int i = 0; i < 30; ++i) {
        char label[64];
        const double at = 49.0 + 0.05 * (double)(i % 10);
        const double gap = i % 2 == 0 ? 0.2 : 0.1;
        const double lean = leans[i / 10];
        (void)snprintf(label, sizeof label, "gap %.2f at %.2f, lean %.1f", gap, at, lean);
        mt_again();
        draw_two(55);
        draw_split(at, gap, lean);
        CHECK(mt_open(), label);
        CHECK(mt_judge(item)->state != CP_OBL_PASS, label);
        CHECK(most(item) > closed + 6.8, label);
    }
}

/* The gap is below the pads of the capacitor. So no trace is across it, but the supply trace is
 * above one piece of the plane and the ground trace above the other one. */
static void test_split_below_pad(void)
{
    mt_board();
    draw_two(58);
    mt_plane("GND", "In1.Cu", box(1, 1, 99, 79), NULL, 0U);
    CHECK(mt_open(), "a closed plane");
    const uint32_t item = obligation(13 * NH);
    CHECK(mt_judge(item)->state == CP_OBL_PASS, "a closed plane passes");
    for (int i = 0; i < 5; ++i) {
        mt_again();
        draw_two(58);
        draw_split(54.9 + 0.05 * (double)i, 0.3, 0.0);
        CHECK(mt_open(), "a gap below the pads");
        CHECK(mt_judge(item)->state != CP_OBL_PASS, "the current goes far around");
        CHECK(most(item) > 20.0, "the way far around");
    }
}

/* A narrow gap around a piece of the plane, with the ground via of the capacitor in the middle. The
 * supply trace goes across the gap, or it ends above it. No current goes across the gap, so one
 * plane as a mirror is not valid. The upper bound must then be the one without a mirror. */
static void test_islands(void)
{
    static const double lefts[] = {48.0, 50.05, 51.5, 54.9, 55.0, 55.1};
    mt_board();
    draw_two(58);
    mt_plane("GND", "In1.Cu", box(1, 1, 99, 79), NULL, 0U);
    CHECK(mt_open(), "a closed plane");
    const uint32_t item = obligation(13 * NH);
    CHECK(mt_judge(item)->state == CP_OBL_PASS, "a closed plane passes");
    for (size_t i = 0U; i < sizeof lefts / sizeof lefts[0]; ++i) {
        /* The gap has corners less than 3 mm from the traces, so it is no gap through all of the
         * plane. */
        const CpBoardBox gap = box(lefts[i] - 0.1, 38, 60, 44.4);
        mt_again();
        draw_two(58);
        mt_plane("GND", "In1.Cu", box(1, 1, 99, 79), &gap, 1U);
        mt_plane("GND", "In1.Cu", box(lefts[i] + 0.1, 38.2, 59.8, 44.2), NULL, 0U);
        CHECK(mt_open(), "a piece of the plane");
        CHECK(most(item) > 25.0, "the plane is no mirror");
    }
}

/* The supply trace is above one piece of the plane and the ground trace above another one, and the
 * two parts are above the gaps between them. So no trace goes from one piece to the other one. */
static void test_two_pieces(void)
{
    const CpBoardBox gaps[] = {
        box(44.9, 39.4, 45.1, 65.1), box(54.9, 39.4, 55.1, 65.1), box(44.9, 64.9, 55.1, 65.1),
        box(37.9, 39.4, 38.1, 75.1), box(61.9, 39.4, 62.1, 75.1), box(37.9, 74.9, 62.1, 75.1),
        box(37.9, 39.4, 45.1, 39.6), box(54.9, 39.4, 62.1, 39.6)};
    const size_t count = sizeof gaps / sizeof gaps[0];
    double values[2] = {0.0, 0.0};
    mt_board();
    for (int i = 0; i < 2; ++i) {
        mt_again();
        part("U1", point(45, 40), point(0, 2));
        part("C1", point(55, 40), point(0, 2));
        mt_track("F.Cu", point(45, 40), point(55, 40), 300000, "VDD");
        mt_track("F.Cu", point(55, 42), point(58, 42), 300000, "GND");
        mt_track("F.Cu", point(58, 42), point(58, 70), 2000000, "GND");
        mt_track("F.Cu", point(58, 70), point(42, 70), 2000000, "GND");
        mt_track("F.Cu", point(42, 70), point(42, 42), 2000000, "GND");
        mt_track("F.Cu", point(42, 42), point(45, 42), 300000, "GND");
        mt_plane("GND", "In1.Cu", box(1, 1, 99, 79), gaps, i == 0 ? 0U : count);
        CHECK(mt_open(), "traces above two pieces");
        values[i] = most(obligation(13 * NH));
    }
    CHECK(values[0] < 20.0, "a closed plane is a mirror");
    CHECK(values[1] > 2.0 * values[0], "two pieces are no mirror");
}

/* A slot in the plane, turned by an angle from the direction across the trace, at a place of the
 * trace. The four pieces around it are one plane. */
typedef struct {
    double gap;
    double low;
    double high;
    double angle;
    double at;
} Slot;

static void draw_slot(const Slot *slot)
{
    const double turn = slot->angle * 3.14159265358979323846 / 180.0;
    const double half = slot->gap / 2.0;
    const double places[4][2] = {{-half, slot->low}, {half, slot->low}, {half, slot->high},
                                 {-half, slot->high}};
    const CpBoardPoint outer[4] = {point(1, 1), point(99, 1), point(99, 79), point(1, 79)};
    CpBoardPoint inner[4];
    for (int i = 0; i < 4; ++i) {
        /* The left side of the trace is that with the larger y. */
        inner[i] = point(slot->at + cos(turn) * places[i][0] - sin(turn) * places[i][1],
                         40.0 + sin(turn) * places[i][0] + cos(turn) * places[i][1]);
    }
    for (int i = 0; i < 4; ++i) {
        const int next = (i + 1) % 4;
        const CpBoardPoint piece[4] = {outer[i], outer[next], inner[next], inner[i]};
        area("GND", "In1.Cu", piece, 4U);
    }
}

/* The current goes around a slot. The last number is what the slot adds, from the separate
 * calculation in three dimensions. It is the same at each place of the trace. */
static void check_slot(const double row[5], double at, uint32_t item, const double closed[2])
{
    char label[96];
    for (int i = 0; i < (row[3] > 0.0 ? 2 : 1); ++i) {
        const Slot slot = {row[0], row[1], row[2], i == 0 ? row[3] : -row[3], at};
        (void)snprintf(label, sizeof label, "a slot of %.2f mm at %.3f mm and %.0f degrees",
                       slot.gap, at, slot.angle);
        mt_again();
        draw_two(55);
        draw_slot(&slot);
        CHECK(mt_open(), label);
        CHECK(most(item) > closed[1] + row[4], label);
        /* A slot that is longer than the reach of 3 mm: the plane is no mirror, and the lower bound
         * has a short piece without a plane. */
        CHECK(row[2] > 3.0 || most(item) < closed[1] + 9.0 * row[4], label);
        CHECK(least(item) <= closed[0] + (row[2] > 3.0 ? row[4] : 0.001), label);
    }
}

static void test_slots(void)
{
    static const double slots[][5] = {
        {0.2, -2.5, 2.5, 0, 0.570}, {0.2, -2.5, 2.5, 20, 0.560}, {0.2, -2.5, 2.5, 45, 0.512},
        {0.2, -2.5, 2.5, 70, 0.374}, {0.1, -2.0, 2.0, 45, 0.325}, {0.5, -1.0, 2.6, 30, 0.473},
        {0.2, -0.5, 2.5, 10, 0.194}, {0.3, -2.5, 2.5, 85, 0.239},
        {0.2, -12.0, 12.0, 0, 2.419}, {0.2, -38.0, 20.0, 0, 4.768}, {0.2, -38.0, 38.0, 0, 6.544}};
    static const double narrow[5] = {0.05, -2.0, 2.0, 0, 0.310};
    mt_board();
    draw_two(55);
    mt_plane("GND", "In1.Cu", box(1, 1, 99, 79), NULL, 0U);
    CHECK(mt_open(), "a closed plane");
    const uint32_t item = obligation(13 * NH);
    const double closed[2] = {least(item), most(item)};
    for (size_t i = 0U; i < sizeof slots / sizeof slots[0]; ++i) {
        check_slot(slots[i], 50.0, item, closed);
    }
    for (int i = 0; i < 10; ++i) {
        check_slot(narrow, 50.0 + 0.025 * (double)i, item, closed);
    }
}

/* ---- A board without a stackup --------------------------------------------------------------- */

static void start_without_stackup(bool four)
{
    mt_again_empty();
    mt_add("(kicad_pcb (version 20260206) (generator \"pcbnew\") (generator_version \"10.0\")\n"
           "(general (thickness 1.6))\n(layers (0 \"F.Cu\" signal)%s\n"
           "(2 \"B.Cu\" signal) (5 \"F.SilkS\" user) (25 \"Edge.Cuts\" user))\n"
           "(gr_rect (start 0 0) (end 100 80) (stroke (width 0.1) (type solid)) (fill no)\n"
           " (layer \"Edge.Cuts\") (uuid edge))\n",
           four ? " (4 \"In1.Cu\" signal) (6 \"In2.Cu\" signal)" : "");
}

/* A trace of 20 mm above a plane, as in the review. */
static void draw_board(const char *layer)
{
    part("U1", point(30, 29.5), point(0, 1));
    part("C1", point(50, 29.5), point(0, 1));
    mt_track("F.Cu", point(30, 29.5), point(50, 29.5), 300000, "VDD");
    mt_track("F.Cu", point(30, 30.5), point(30, 31.2), 300000, "GND");
    mt_track("F.Cu", point(50, 30.5), point(50, 31.2), 300000, "GND");
    mt_via("v1", point(30, 31.2), "GND");
    mt_via("v2", point(50, 31.2), "GND");
    mt_plane("GND", layer, box(1, 1, 99, 79), NULL, 0U);
}

static uint32_t next_random(uint32_t *state)
{
    *state = *state * 1664525U + 1013904223U;
    return *state >> 8;
}

/* A possible build of a board of 1.6 mm with four layers. */
static void random_stack(CpMeasureStack *stack, uint32_t *state)
{
    const int32_t copper = 17500 + (int32_t)(next_random(state) % 52500U);
    int64_t rest = 1600000 - 4 * (int64_t)copper;
    int64_t top = 0;
    stack->stated = true;
    for (uint32_t i = 0U; i < 4U; ++i) {
        /* The other sheets need at least 60 um each, and the last one gets the rest. */
        const int64_t more = i < 2U ? rest - (3 - (int64_t)i) * 60000 : 0;
        const int64_t sheet =
            more > 0 ? 60000 + (int64_t)next_random(state) % more : (i == 2U ? rest : 0);
        stack->copper[i] = copper;
        stack->top[i] = top;
        top += sheet + copper;
        rest -= sheet;
    }
}

/* The bounds without a stackup contain those of each possible stackup. */
static void check_heights(uint32_t item, const char *label)
{
    const double bounds[2] = {least(item), most(item)};
    uint32_t state = 7U;
    CHECK(mt_note_has(item, "The board file has no stackup, so these are the bounds"), label);
    for (int i = 0; i < 25; ++i) {
        CpMeasure *m = mt_work(item);
        const CpMeasureStack stack = m->stack;
        CHECK(!stack.stated, label);
        random_stack(&m->stack, &state);
        cp_measure_loop(m);
        const CpOblMeasurement *value = &m->answer->value;
        CHECK(value->has_value && !value->incomplete, label);
        CHECK((double)(value->low - value->error) / NH >= bounds[0], label);
        CHECK((double)(value->high + value->error) / NH <= bounds[1], label);
        m->stack = stack;
    }
}

static void test_no_stackup(void)
{
    mt_board();
    draw_board("In2.Cu");
    CHECK(mt_open(), "with a stackup");
    const uint32_t item = obligation(15 * NH);
    CHECK(mt_judge(item)->state == CP_OBL_NOT_CHECKED, "15 nH is between the bounds");
    const double stated[2] = {least(item), most(item)};
    start_without_stackup(true);
    draw_board("In2.Cu");
    CHECK(mt_open(), "without a stackup");
    CHECK(mt_judge(item)->state == CP_OBL_NOT_CHECKED, "the heights are not known");
    CHECK(least(item) < stated[0] && most(item) > stated[1], "larger bounds");
    check_heights(item, "a plane on In2.Cu");
    static const char *const layers[2] = {"In1.Cu", "B.Cu"};
    for (int i = 0; i < 2; ++i) {
        start_without_stackup(true);
        draw_board(layers[i]);
        CHECK(mt_open(), layers[i]);
        check_heights(item, layers[i]);
    }
    start_without_stackup(true);
    draw_long(0.3);
    mt_plane("VDD", "In1.Cu", box(1, 1, 99, 79), NULL, 0U);
    mt_track("B.Cu", point(8.2, 30), point(51.8, 30), 300000, "GND");
    CHECK(mt_open(), "a ground trace on the bottom");
    check_heights(item, "a ground trace on the bottom");
}

/* On a board with two layers, the thickness of the board nearly gives the height. */
static void test_two_layers(void)
{
    mt_board();
    start_without_stackup(false);
    draw_board("B.Cu");
    CHECK(mt_open(), "two layers");
    const uint32_t item = obligation(25 * NH);
    CHECK(mt_judge(item)->state == CP_OBL_PASS, "a clear result");
    CHECK(most(item) < 1.6 * least(item), "narrow bounds");
}

void test_loop_planes(void)
{
    test_long_openings();
    test_limit_above_opening();
    test_splits();
    test_split_below_pad();
    test_islands();
    test_two_pieces();
    test_slots();
    test_no_stackup();
    test_two_layers();
}
