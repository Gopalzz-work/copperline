#include "test_measure_isolation.h"
#include <math.h>
#include <stdlib.h>

/* Creepage between two sides. */

static uint32_t rule(int64_t least)
{
    return mt_obligation(CP_OBL_ISOLATION_CREEPAGE, ti_objects, least, -1);
}

static void wall(double x1, double y1, double x2, double y2)
{
    mt_add("(gr_line (start %.6f %.6f) (end %.6f %.6f) (stroke (width 0.1) (type solid))"
           " (layer \"Edge.Cuts\") (uuid w%.0f%.0f%.0f%.0f))\n",
           x1, y1, x2, y2, x1 * 10.0, y1 * 10.0, x2 * 10.0, y2 * 10.0);
}

static void slot(double x1, double y1, double x2, double y2)
{
    mt_add("(gr_rect (start %.6f %.6f) (end %.6f %.6f) (stroke (width 0.1) (type solid))"
           " (fill no) (layer \"Edge.Cuts\") (uuid slot))\n", x1, y1, x2, y2);
}

/* A hole without a plating. */
static void hole(double x, double y, double width, double height)
{
    mt_add("(footprint \"T:Hole\" (layer \"F.Cu\") (uuid H1) (at %.6f %.6f)\n"
           "(property \"Reference\" \"H1\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"\" np_thru_hole oval (at 0 0) (size %.6f %.6f) (drill oval %.6f %.6f)"
           " (layers \"*.Cu\" \"*.Mask\") (uuid h1)))\n", x, y, width, height, width, height);
}

static void open_again(const char *label)
{
    CHECK(mt_open(), label);
}

/* The two references and one part across the barrier, with 14 mm between its pads. */
static uint32_t far_parts(int64_t least)
{
    ti_resistor("R1", 41.0, 43.0, 70.0, "VDD", "GND");
    ti_resistor("R3", 45.0, 60.0, 60.0, "GND", "GND_ISO");
    return mt_obligation(CP_OBL_ISOLATION_CREEPAGE, "S:R3 R:=GND R:=GND_ISO", least, -1);
}

/* ---- A slot ------------------------------------------------------------------------ */

/* From the corner of pin 1 at (46.5, 37.795) to the corners of the slot at (49.5, 35) and
 * (50.5, 35), and then to pin 8: 2 * sqrt(3^2 + 2.795^2) + 1. */
static const int64_t AROUND_SLOT = 9200494;

static void with_slot(int32_t groove)
{
    mt_again();
    ti_parts();
    slot(49.5, 35.0, 50.5, 45.0);
    mt_groove(groove);
    CHECK(mt_open(), "a slot of 1 mm");
}

static void test_slot(void)
{
    mt_board();
    ti_parts();
    CHECK(mt_open(), "open the board");
    const uint32_t item = rule(8 * MM);
    mt_expect(item, CP_OBL_FAIL, 7 * MM, 0);
    CHECK(mt_note_has(item, "7 mm apart along the surface."), "the note");
    const int64_t straight = mt_judge(item)->measured.error;
    with_slot(0);
    /* The groove width is not known: a failure is sure, and a PASS is not. */
    mt_expect(item, CP_OBL_NOT_CHECKED, AROUND_SLOT, 1);
    CHECK(mt_judge(item)->reason == CP_OBL_REASON_INCOMPLETE, "the groove width is not known");
    CHECK(mt_note_has(item, "The narrowest slot between them is 1 mm wide."), "the slot");
    mt_expect(rule(10 * MM), CP_OBL_FAIL, AROUND_SLOT, 1);
    with_slot(1 * MM);
    mt_expect(rule(8 * MM), CP_OBL_PASS, AROUND_SLOT, 1);
    CHECK(mt_note_has(item, "The smallest groove width of the project is 1 mm."), "the width");
    CHECK(mt_judge(item)->measured.error == straight + 2, "each of the two corners is rounded");
    with_slot(1 * MM + 1);
    mt_expect(item, CP_OBL_FAIL, 7 * MM, 0);
    CHECK(mt_note_has(item, "The narrowest slot between them is 1 mm wide."), "the slot");
}

/* The same slot from the edge of the board. */
static void with_notch(int32_t groove)
{
    mt_again_without_edge();
    ti_parts();
    wall(0.0, 0.0, 49.5, 0.0);
    wall(49.5, 0.0, 49.5, 45.0);
    wall(49.5, 45.0, 50.5, 45.0);
    wall(50.5, 45.0, 50.5, 0.0);
    wall(50.5, 0.0, 100.0, 0.0);
    wall(100.0, 0.0, 100.0, 80.0);
    wall(100.0, 80.0, 0.0, 80.0);
    wall(0.0, 80.0, 0.0, 0.0);
    mt_groove(groove);
    CHECK(mt_open(), "a notch of 1 mm");
}

static void test_notch(void)
{
    mt_board();
    with_notch(0);
    const uint32_t item = rule(8 * MM);
    mt_expect(item, CP_OBL_NOT_CHECKED, AROUND_SLOT, 1);
    CHECK(mt_note_has(item, "The narrowest slot between them is 1 mm wide."), "the slot");
    with_notch(1 * MM);
    mt_expect(item, CP_OBL_PASS, AROUND_SLOT, 1);
    with_notch(1 * MM + 1);
    mt_expect(item, CP_OBL_FAIL, 7 * MM, 0);
}

/* A round hole of 3 mm between two pads: the way touches the circle. */
static void test_hole(void)
{
    mt_board();
    mt_groove(1 * MM);
    ti_resistor("R1", 41.0, 45.0, 40.0, "VDD", "GND");
    ti_resistor("R2", 55.0, 59.0, 40.0, "GND_ISO", "VDD_ISO");
    ti_resistor("R3", 45.0, 55.0, 60.0, "GND", "GND_ISO");
    hole(50.0, 40.5, 3.0, 3.0);
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_ISOLATION_CREEPAGE, "S:R3 R:=GND R:=GND_ISO",
                                        9010 * UM, -1);
    /* The nearest pads are 9 mm apart: R3.1 to R3.2 without the hole. */
    mt_expect(item, CP_OBL_FAIL, 9 * MM, 0);
    CHECK(mt_note_has(item, "R3.1 and R3.2"), "the other pads");
    mt_again();
    ti_resistor("R1", 41.0, 45.0, 40.0, "VDD", "GND");
    ti_resistor("R2", 55.0, 59.0, 40.0, "GND_ISO", "VDD_ISO");
    ti_resistor("R3", 45.0, 57.0, 60.0, "GND", "GND_ISO");
    hole(50.0, 40.5, 3.0, 3.0);
    open_again("a hole between the pads");
    /* From (45.5, 39.5), which is 4.5 mm to the left of the center and 1 mm above it. The line
     * touches the circle with the radius 1.5: its length is sqrt(4.5^2 + 1 - 2.25) = 4.3589.
     * The angle between the center and the touch point is acos(1.5 / 4.6098) = 1.23937, and the
     * angle of the pad above the horizontal line is atan(1 / 4.5) = 0.21867. The rest of the
     * half circle is pi - 2 * 1.23937 - 2 * 0.21867 = 0.22552, times 1.5 mm = 0.33828. */
    mt_expect(item, CP_OBL_PASS, 9056082, 100);
    CHECK(mt_judge(item)->measured.error >= 5 * UM, "the error of a curve");
}

/* Three slots with their upper ends at y = 30, 33 and 38. The way touches the first and the last
 * one. The end of the middle one is 1 mm below it, so a way over this one is longer. */
static void test_more_slots(void)
{
    static const double places[3][2] = {{47.5, 30.0}, {49.5, 33.0}, {55.5, 38.0}};
    mt_board();
    mt_groove(200 * UM);
    const uint32_t item = far_parts(8 * MM);
    mt_track("F.Cu", ti_at(20.0, 35.0), ti_at(45.0, 35.0), 200 * UM, "GND");
    mt_track("F.Cu", ti_at(80.0, 42.0), ti_at(58.0, 42.0), 200 * UM, "GND_ISO");
    for (size_t i = 0U; i < 3U; ++i) {
        mt_add("(gr_rect (start %.1f %.1f) (end %.1f 79) (stroke (width 0.1) (type solid))"
               " (fill no) (layer \"Edge.Cuts\") (uuid slot%zu))\n", places[i][0], places[i][1],
               places[i][0] + 0.5, i);
    }
    CHECK(mt_open(), "three slots");
    /* sqrt(2.5^2 + 5^2) + 0.5 + sqrt(8^2 + 8^2) + sqrt(2^2 + 4^2) - 0.2. */
    mt_expect(item, CP_OBL_PASS, 21676014, 5);
}

/* The same as with_notch, but the notch has a round end and the lines of the slot come first. */
static void test_round_notch(void)
{
    mt_board();
    mt_again_without_edge();
    ti_parts();
    wall(49.5, 0.0, 49.5, 20.0);
    wall(49.5, 20.0, 49.5, 44.5);
    mt_add("(gr_arc (start 50.5 44.5) (mid 50 45) (end 49.5 44.5) (stroke (width 0.1)"
           " (type solid)) (layer \"Edge.Cuts\") (uuid arc))\n");
    wall(50.5, 44.5, 50.5, 0.0);
    wall(50.5, 0.0, 100.0, 0.0);
    wall(100.0, 0.0, 100.0, 80.0);
    wall(100.0, 80.0, 0.0, 80.0);
    wall(0.0, 80.0, 0.0, 0.0);
    wall(0.0, 0.0, 49.5, 0.0);
    mt_groove(1 * MM);
    CHECK(mt_open(), "a notch with a round end");
    const uint32_t item = rule(8 * MM);
    /* The center of the arc is 3.5 mm to the right of the pad and 2.295 mm below it, so the line to
     * the circle is sqrt(3.5^2 + 2.295^2 - 0.5^2) = 4.15531. The angle of the arc is
     * 2 * (pi / 2 + atan(2.295 / 3.5) - acos(0.5 / 4.18528)) = 1.40024. */
    mt_expect(item, CP_OBL_PASS, 9010740, 1 * UM);
    /* A cut-out that is before the edge of the board in the file. */
    mt_again_without_edge();
    ti_parts();
    slot(49.5, 35.0, 50.5, 45.0);
    mt_add("(gr_rect (start 0 0) (end 100 80) (stroke (width 0.1) (type solid)) (fill no)"
           " (layer \"Edge.Cuts\") (uuid outer))\n");
    open_again("a slot before the edge");
    mt_expect(item, CP_OBL_PASS, AROUND_SLOT, 1);
}

/* The right wall of the notch has an angle of 45 degrees near its end. At y = 44.8, the notch is
 * 1 mm wide. A line from the right wall at 90 degrees is 1.414 mm long, but the way crosses the
 * notch where it is narrower than the groove width of 1.2 mm. */
static void test_slanted_notch(void)
{
    mt_board();
    mt_again_without_edge();
    ti_parts();
    wall(0.0, 0.0, 49.5, 0.0);
    wall(49.5, 0.0, 49.5, 45.0);
    wall(49.5, 45.0, 50.3, 45.0);
    wall(50.3, 45.0, 51.3, 44.0);
    wall(51.3, 44.0, 51.3, 0.0);
    wall(51.3, 0.0, 100.0, 0.0);
    wall(100.0, 0.0, 100.0, 80.0);
    wall(100.0, 80.0, 0.0, 80.0);
    wall(0.0, 80.0, 0.0, 0.0);
    mt_track("F.Cu", ti_at(40.0, 44.8), ti_at(48.4, 44.8), 200 * UM, "GND");
    mt_track("F.Cu", ti_at(60.0, 44.8), ti_at(52.6, 44.8), 200 * UM, "GND_ISO");
    mt_groove(1200 * UM);
    CHECK(mt_open(), "a notch with a slanted wall");
    mt_expect(rule(8 * MM), CP_OBL_FAIL, 4 * MM, 1);
}

/* The edge of the board from the other corner and in the other direction, and the same for a slot.
 * The way goes around the slot in each case. */
static void test_directions(void)
{
    static const double edge[4][2] = {{0.0, 0.0}, {100.0, 0.0}, {100.0, 80.0}, {0.0, 80.0}};
    static const double cut[4][2] = {{49.5, 35.0}, {50.5, 35.0}, {50.5, 45.0}, {49.5, 45.0}};
    mt_board();
    ti_parts();
    CHECK(mt_open(), "open the board");
    const uint32_t item = rule(8 * MM);
    for (size_t i = 0U; i < 8U; ++i) {
        const size_t outer = i % 2U != 0U ? 3U : 1U;
        const size_t inner = i / 2U % 2U != 0U ? 3U : 1U;
        mt_again_without_edge();
        ti_parts();
        for (size_t k = 0U; k < 4U; ++k) {
            const size_t one = (i / 4U * 2U + k * outer) % 4U;
            const size_t two = (one + outer) % 4U;
            wall(edge[one][0], edge[one][1], edge[two][0], edge[two][1]);
        }
        for (size_t k = 0U; k < 4U; ++k) {
            const size_t one = (i / 4U + k * inner) % 4U;
            const size_t two = (one + inner) % 4U;
            wall(cut[one][0], cut[one][1], cut[two][0], cut[two][1]);
        }
        mt_groove(1 * MM);
        open_again("an edge and a slot in two directions");
        mt_expect(item, CP_OBL_PASS, AROUND_SLOT, 1);
    }
}

/* Lines of the edge that cross or touch. KiCad 10.0.9 says for each of them that the edge is not
 * valid. */
static void test_crossed_edge(void)
{
    static const struct {
        double x1;
        double y1;
        double x2;
        double y2;
        bool crossed;
    } slots[] = {
        {49.5, -2.0, 50.5, 45.0, true},  {49.5, 45.0, 50.5, -2.0, true},
        {49.5, 0.0, 50.5, 45.0, true},   {50.5, 45.0, 49.5, 0.0, true},
        {49.5, -2.0, 50.5, 82.0, true},  {-1.0, 35.0, 1.0, 45.0, true},
        {0.0, 0.0, 100.0, 80.0, true},   {49.5, 0.001, 50.5, 45.0, false}
    };
    mt_board();
    ti_parts();
    CHECK(mt_open(), "open the board");
    const uint32_t item = rule(8 * MM);
    for (size_t i = 0U; i < sizeof slots / sizeof slots[0]; ++i) {
        mt_again();
        ti_parts();
        slot(slots[i].x1, slots[i].y1, slots[i].x2, slots[i].y2);
        mt_groove(1 * MM);
        open_again("a slot at the edge");
        if (slots[i].crossed) {
            CHECK(mt_judge(item)->state == CP_OBL_NOT_CHECKED, "a slot over the edge");
            CHECK(mt_note_has(item, "The lines of the board edge cross or touch each other."),
                  "the reason");
        } else {
            mt_expect(item, CP_OBL_PASS, AROUND_SLOT, 1);
        }
    }
    /* One line that crosses itself, far from the first corner. */
    mt_again_without_edge();
    ti_parts();
    const CpBoardPoint knot[6] = {ti_at(0.0, 0.0), ti_at(100.0, 0.0), ti_at(100.0, 80.0),
                                  ti_at(60.0, 80.0), ti_at(50.0, 70.0), ti_at(60.0, 70.0)};
    const CpBoardPoint rest[3] = {ti_at(50.0, 80.0), ti_at(0.0, 80.0), ti_at(0.0, 0.0)};
    for (size_t i = 0U; i < 8U; ++i) {
        const CpBoardPoint from = i < 6U ? knot[i] : rest[i - 6U];
        const CpBoardPoint to = i < 5U ? knot[i + 1U] : rest[i - 5U];
        wall((double)from.x / (double)MM, (double)from.y / (double)MM,
             (double)to.x / (double)MM, (double)to.y / (double)MM);
    }
    open_again("an edge that crosses itself");
    CHECK(mt_judge(item)->state == CP_OBL_NOT_CHECKED, "an edge that crosses itself");
    CHECK(mt_note_has(item, "cross or touch"), "the reason");
}

/* ---- Slots with more than one width --------------------------------------------------------- */

/* A closed line of up to 8 corners. */
static void outline(const CpBoardPoint *points, size_t count)
{
    mt_add("(gr_poly (pts");
    for (size_t i = 0U; i < count; ++i) {
        mt_add(" (xy %.6f %.6f)", (double)points[i].x / (double)MM,
               (double)points[i].y / (double)MM);
    }
    mt_add(") (stroke (width 0.1) (type solid)) (fill no) (layer \"Edge.Cuts\") (uuid form))\n");
}

static void test_forms(void)
{
    /* An L of 1 mm: the upper arm goes to the right behind the pads. */
    const CpBoardPoint angle[6] = {ti_at(49.5, 34.0), ti_at(58.0, 34.0), ti_at(58.0, 35.0),
                                   ti_at(50.5, 35.0), ti_at(50.5, 45.0), ti_at(49.5, 45.0)};
    /* Its width goes from 0.5 mm at y = 35 to 3 mm at y = 45. */
    const CpBoardPoint wedge[4] = {ti_at(49.75, 35.0), ti_at(50.25, 35.0), ti_at(51.5, 45.0),
                                   ti_at(48.5, 45.0)};
    mt_board();
    ti_parts();
    outline(angle, 6U);
    mt_groove(1500 * UM);
    CHECK(mt_open(), "an angle");
    const uint32_t item = rule(8 * MM);
    mt_expect(item, CP_OBL_FAIL, 7 * MM, 0);
    mt_again();
    ti_parts();
    outline(angle, 6U);
    mt_groove(1 * MM);
    open_again("the arms are not narrower");
    mt_expect(item, CP_OBL_PASS, AROUND_SLOT, 1);
    /* A way over the narrow end is allowed, but its place is not known. The length is between
     * 7 mm straight over the wedge, and 2 * sqrt(3.25^2 + 2.795^2) + 0.5 around its end. */
    mt_again();
    ti_parts();
    outline(wedge, 4U);
    open_again("a wedge");
    mt_expect(item, CP_OBL_NOT_CHECKED, 9073103, 1);
    CHECK(mt_judge(item)->reason == CP_OBL_REASON_UNDECIDED, "a wedge is not decided");
    CHECK(llabs(mt_judge(item)->measured.error - 2073103) < 20, "the error of the wedge");
}

/* ---- Over the edge to the other face --------------------------------------------------------- */

static void test_over_edge(void)
{
    /* The insulation is 0.2 + 1.065 + 0.2 mm and two inner copper layers of 0.0175 mm. */
    mt_board();
    const uint32_t item = far_parts(8 * MM);
    mt_track("F.Cu", ti_at(10.0, 10.0), ti_at(2.1, 10.0), 200 * UM, "GND");
    mt_track("B.Cu", ti_at(10.0, 14.0), ti_at(3.1, 14.0), 200 * UM, "GND_ISO");
    CHECK(mt_open(), "two tracks at the left edge");
    /* With the bottom face turned up: sqrt((2.1 + 1.5 + 3.1)^2 + 4^2) - 0.2. */
    mt_expect(item, CP_OBL_FAIL, 7603204, 2);
    CHECK(mt_judge(item)->measured.error < 50 * UM, "the error of the way");
    CHECK(mt_note_has(item, "apart along the surface, over the edge to the other face."),
          "the way");
    /* The same with the sides changed. */
    mt_again();
    (void)far_parts(8 * MM);
    mt_track("F.Cu", ti_at(10.0, 10.0), ti_at(2.1, 10.0), 200 * UM, "GND_ISO");
    mt_track("B.Cu", ti_at(10.0, 14.0), ti_at(3.1, 14.0), 200 * UM, "GND");
    open_again("the other way");
    mt_expect(item, CP_OBL_FAIL, 7603204, 2);
    /* Tracks one above the other in the middle of the board: 40 mm to the edge. */
    mt_again();
    (void)far_parts(8 * MM);
    mt_track("F.Cu", ti_at(30.0, 40.0), ti_at(40.0, 40.0), 200 * UM, "GND");
    mt_track("B.Cu", ti_at(30.0, 40.0), ti_at(40.0, 40.0), 200 * UM, "GND_ISO");
    open_again("tracks in the middle");
    mt_expect(item, CP_OBL_PASS, 14 * MM, 0);
    /* A hole of 2 mm: 1 mm to its wall, 1.5 mm down and 2 mm away. */
    mt_again();
    (void)far_parts(8 * MM);
    mt_track("F.Cu", ti_at(20.0, 30.0), ti_at(27.9, 30.0), 200 * UM, "GND");
    mt_track("B.Cu", ti_at(20.0, 30.0), ti_at(26.9, 30.0), 200 * UM, "GND_ISO");
    hole(30.0, 30.0, 2.0, 2.0);
    open_again("a hole at both tracks");
    mt_expect(item, CP_OBL_FAIL, 4500 * UM, 1100);
}

/* Two tracks on different faces, with a slot of 0.6 mm between them. Each one ends 1.1 mm from
 * the slot. The end of the slot is at y = 40. */
static void beside_slot(const char *left, const char *right, int32_t groove, double y)
{
    mt_again();
    mt_groove(groove);
    (void)far_parts(8 * MM);
    mt_track("F.Cu", ti_at(20.0, y), ti_at(28.6, y), 200 * UM, left);
    mt_track("B.Cu", ti_at(40.0, y), ti_at(31.4, y), 200 * UM, right);
    slot(29.7, 20.0, 30.3, 40.0);
    open_again("two tracks beside a slot");
}

static void test_over_more_walls(void)
{
    /* The way goes down along three walls. It meets the slot at a distance s from its end:
     * 2 * sqrt(1.1^2 + (2 - s)^2) + sqrt((2 s + 0.6)^2 + 1.5^2) - 0.2 is the smallest for
     * s = 0.632 mm. */
    static const int64_t least = 5703389;
    mt_board();
    const uint32_t item = far_parts(8 * MM);
    for (size_t i = 0U; i < 2U; ++i) {
        beside_slot(i == 0U ? "GND" : "GND_ISO", i == 0U ? "GND_ISO" : "GND", 500 * UM, 38.0);
        mt_expect(item, CP_OBL_FAIL, least, 20 * UM);
        const CpOblMeasurement *value = &mt_judge(item)->measured;
        CHECK(value->low >= least && value->low - value->error <= least, "the error of the way");
    }
    /* A slot narrower than the groove width is crossed: 1.1 + 0.6 + 1.1 mm, with 1.5 mm down
     * at one of its walls, and without 0.2 mm. */
    beside_slot("GND", "GND_ISO", 1 * MM, 38.07);
    mt_expect(item, CP_OBL_FAIL, 4100 * UM, 2);
}

/* The first example of test_over_edge, with a long way between the pins on the top face, and with
 * another form of the edge. */
static void test_other_edges(void)
{
    mt_board();
    mt_groove(100 * UM);
    ti_parts();
    slot(49.5, 5.0, 50.5, 75.0);
    mt_track("F.Cu", ti_at(10.0, 10.0), ti_at(2.1, 10.0), 200 * UM, "GND");
    mt_track("B.Cu", ti_at(10.0, 20.0), ti_at(3.1, 20.0), 200 * UM, "GND_ISO");
    CHECK(mt_open(), "a long slot between the pins");
    const uint32_t pins = rule(8 * MM);
    /* sqrt((2.1 + 1.5 + 3.1)^2 + 10^2) - 0.2. */
    mt_expect(pins, CP_OBL_PASS, 11837026, 2);
    /* The left edge has a step at y = 12, before the place where the way comes to the bottom face:
     * 10 + (2.1 + 1.5) * 4 / 6.7 = 12.149. So the way goes over the corner, and is 4221 nm
     * longer than in test_over_edge. */
    mt_board();
    mt_again_without_edge();
    wall(0.0, 0.0, 100.0, 0.0);
    wall(100.0, 0.0, 100.0, 80.0);
    wall(100.0, 80.0, -1.0, 80.0);
    wall(-1.0, 80.0, -1.0, 12.0);
    wall(-1.0, 12.0, 0.0, 12.0);
    wall(0.0, 12.0, 0.0, 0.0);
    const uint32_t item = far_parts(8 * MM);
    mt_track("F.Cu", ti_at(10.0, 10.0), ti_at(2.1, 10.0), 200 * UM, "GND");
    mt_track("B.Cu", ti_at(10.0, 14.0), ti_at(3.1, 14.0), 200 * UM, "GND_ISO");
    CHECK(mt_open(), "a step in the edge");
    const CpOblMeasurement *value = &mt_judge(item)->measured;
    CHECK(value->low >= 7607424 && value->low <= 7607425 + 50 * UM, "a way over the corner");
    CHECK(value->low - value->error <= 7607426, "the error of the way");
}

/* Tracks on two faces of a board without a known thickness. */
static void thin_board(const char *layers, const char *back)
{
    mt_again_empty();
    mt_add("(kicad_pcb (version 20260206) (generator \"pcbnew\") (generator_version \"10.0\")\n"
           "(general (thickness 0))\n(layers (0 \"F.Cu\" signal) %s (2 \"B.Cu\" signal)"
           " (1 \"F.Mask\" user) (3 \"B.Mask\" user) (5 \"F.SilkS\" user) (25 \"Edge.Cuts\" user)"
           " (31 \"F.CrtYd\" user))\n(gr_rect (start 0 0) (end 100 80) (stroke (width 0.1)"
           " (type solid)) (fill no) (layer \"Edge.Cuts\") (uuid edge))\n", layers);
    (void)far_parts(8 * MM);
    mt_track("F.Cu", ti_at(10.0, 10.0), ti_at(2.1, 10.0), 200 * UM, "GND");
    mt_track(back, ti_at(10.0, 24.0), ti_at(3.1, 24.0), 200 * UM, "GND_ISO");
}

static void test_no_thickness(void)
{
    static const char *const layers[2] = {"", "(4 \"In1.Cu\" signal) (6 \"In2.Cu\" signal)"};
    mt_board();
    const uint32_t item = far_parts(8 * MM);
    for (size_t i = 0U; i < 2U; ++i) {
        thin_board(layers[i], "B.Cu");
        open_again("a board with a thickness of 0");
        mt_expect(item, CP_OBL_NOT_CHECKED, 14 * MM, 2);
        CHECK(mt_note_has(item, "The thickness of the board is not known"), "the reason");
        /* The way on the top face is too short in all cases. */
        mt_expect(far_parts(15 * MM), CP_OBL_FAIL, 14 * MM, 2);
        /* Without copper on the other face, the thickness has no effect. */
        thin_board(layers[i], "F.Cu");
        open_again("copper on one face");
        mt_expect(item, CP_OBL_PASS, 13800 * UM, 2);
    }
}

/* ---- Copper that is hidden ------------------------------------------------------------------- */

/* A zone with two arms. The slot is between the upper arm and the track of the other side. */
static void test_hidden(void)
{
    static const double arms[8][2] = {{30.0, 20.0}, {48.0, 20.0}, {48.0, 22.0}, {40.0, 22.0},
                                      {40.0, 28.0}, {48.0, 28.0}, {48.0, 30.0}, {30.0, 30.0}};
    mt_board();
    mt_groove(1 * MM);
    const uint32_t item = far_parts(6 * MM);
    slot(49.5, 19.0, 50.5, 26.0);
    mt_track("F.Cu", ti_at(52.0, 21.0), ti_at(52.0, 21.5), 200 * UM, "GND_ISO");
    mt_add("(zone (net \"GND\") (layer \"F.Cu\") (uuid z1) (hatch edge 0.5)\n"
           "(connect_pads (clearance 0.2)) (min_thickness 0.2) (fill yes (thermal_gap 0.3)"
           " (thermal_bridge_width 0.3))\n(polygon (pts (xy 30 20) (xy 48 20) (xy 48 30)"
           " (xy 30 30)))\n(filled_polygon (layer \"F.Cu\") (pts");
    for (size_t i = 0U; i < 8U; ++i) {
        mt_add(" (xy %.1f %.1f)", arms[i][0], arms[i][1]);
    }
    mt_add(")))\n");
    CHECK(mt_open(), "a zone with two arms");
    /* (48, 20) to (49.5, 19) to (50.5, 19) to the track: sqrt(3.25) + 1 + 2.5 - 0.1. */
    mt_expect(item, CP_OBL_FAIL, 5202776, 2);
    CHECK(mt_place_near(item, ti_at(48.0, 20.0), 1), "the corner of the zone");
}

/* ---- No way ---------------------------------------------------------------------------------- */

static void test_no_way(void)
{
    mt_board();
    mt_again_without_edge();
    ti_parts();
    CHECK(mt_open(), "no edge");
    const uint32_t item = rule(8 * MM);
    mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NOTHING_EXAMINED);
    CHECK(mt_note_has(item, "The board has no edge."), "no edge");
    mt_again_without_edge();
    ti_parts();
    wall(0.0, 0.0, 100.0, 0.0);
    open_again("one line");
    mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NOTHING_EXAMINED);
    CHECK(mt_note_has(item, "The edge of the board is not a closed line."), "an open edge");
    /* Two boards with 2 mm between them. */
    mt_again_without_edge();
    ti_parts();
    slot(0.0, 0.0, 49.0, 80.0);
    mt_add("(gr_rect (start 51 0) (end 100 80) (stroke (width 0.1) (type solid)) (fill no)"
           " (layer \"Edge.Cuts\") (uuid second))\n");
    open_again("two boards");
    mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NO_VALUE);
    CHECK(mt_note_has(item, "No way along the surface connects the two sides."), "two boards");
    /* A trace over a slot. */
    mt_again();
    ti_parts();
    mt_groove(1 * MM);
    slot(49.5, 35.0, 50.5, 45.0);
    mt_track("F.Cu", ti_at(46.0, 38.095), ti_at(49.8, 38.095), 200 * UM, "VDD");
    open_again("a trace over a slot");
    CHECK(mt_judge(item)->state != CP_OBL_PASS, "copper over the edge");
    CHECK(mt_note_has(item, "a track of VDD goes over the edge of the board or of a hole."),
          "the trace");
}

void test_measure_isolation_creepage(void)
{
    test_slot();
    test_notch();
    test_hole();
    test_more_slots();
    test_round_notch();
    test_slanted_notch();
    test_directions();
    test_crossed_edge();
    test_forms();
    test_over_edge();
    test_over_more_walls();
    test_other_edges();
    test_no_thickness();
    test_hidden();
    test_no_way();
}
