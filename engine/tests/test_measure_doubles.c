#include "measure_testing.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

/* Pairs with tracks on each other, small arcs, other names and more widths, and copper of which
 * the shape is not known. The numbers with "KiCad" come from kicad-cli 10.0.9 for the same tracks.
 * The other ones follow from the coordinates. */

static CpBoardPoint at_um(int32_t x, int32_t y)
{
    return (CpBoardPoint){x * UM, y * UM};
}

static const char *const turns[2] = {"S:=CK_P S:=CK_N", "S:=CK_N S:=CK_P"};

/* ---- Tracks on each other ------------------------------------------------------------------------- */

/* CK_P is at y = 40 mm, and CK_N is 0.4 mm below it, both from x = 20 to 50 mm and 0.2 mm wide. */
static void two_lines(void)
{
    mt_track("F.Cu", at_um(20000, 40000), at_um(50000, 40000), 200 * UM, "CK_P");
    mt_track("F.Cu", at_um(20000, 40400), at_um(50000, 40400), 200 * UM, "CK_N");
}

/* A second track of CK_N is 0.3 mm wide from x = 30 to 40 mm. KiCad: 0.15 mm. */
static void test_wide_double(void)
{
    const CpBoardBox most = {{MM, MM}, {99 * MM, 79 * MM}};
    for (int i = 0; i < 4; ++i) {
        mt_board();
        if (i / 2 == 0) {
            two_lines();
        }
        mt_track("F.Cu", at_um(30000, 40400), at_um(40000, 40400), 300 * UM, "CK_N");
        if (i / 2 == 1) {
            two_lines();
        }
        mt_plane("GND", "In1.Cu", most, NULL, 0U);
        CHECK(mt_open(), "open a pair with a wide part");
        const uint32_t gap = mt_obligation(CP_OBL_PAIR_GAP, turns[i % 2], 180 * UM, 220 * UM);
        mt_expect(gap, CP_OBL_FAIL, 150 * UM, 0);
        char objects[64];
        (void)snprintf(objects, sizeof objects, "%s R:=GND", turns[i % 2]);
        const uint32_t ohm = mt_obligation(CP_OBL_IMPEDANCE_DIFFERENTIAL, objects, 95 * CP_OBL_SCALE,
                                           115 * CP_OBL_SCALE);
        const CpOblMeasurement *value = &mt_judge(ohm)->measured;
        CHECK(mt_judge(ohm)->state != CP_OBL_PASS, "the narrow gap has a lower impedance");
        CHECK(value->has_value && llabs(value->low - 92400000) < 500000
                  && llabs(value->high - 106500000) < 500000, "the two impedances");
    }
}

static uint32_t now = 1U;

static int32_t any(int32_t count)
{
    now = now * 1103515245U + 12345U;
    return (int32_t)((now >> 16U) % (uint32_t)count);
}

typedef struct {
    int32_t from; /* Millimetres. */
    int32_t to;
    int32_t width;
} Part;

/* Random tracks with random widths on both lines. The smallest gap is 0.4 mm minus half of the two
 * widths, for each two tracks beside each other. */
static void test_random_doubles(void)
{
    enum { BOARDS = 40, PARTS = 3 };
    for (int board = 0; board < (int)BOARDS; ++board) {
        Part parts[2][PARTS + 1];
        int32_t least = INT32_MAX;
        mt_board();
        for (int line = 0; line < 2; ++line) {
            parts[line][0] = (Part){20, 50, 200 * UM};
            for (int i = 1; i <= (int)PARTS; ++i) {
                const int32_t from = 20 + any(29);
                parts[line][i] = (Part){from, from + 1 + any(50 - from), (100 + 25 * any(10)) * UM};
            }
            for (int i = 0; i <= (int)PARTS; ++i) {
                const Part *part = &parts[line][(i + board) % ((int)PARTS + 1)];
                mt_track("F.Cu", at_um(part->from * 1000, 40000 + 400 * line),
                         at_um(part->to * 1000, 40000 + 400 * line), part->width,
                         line == 0 ? "CK_P" : "CK_N");
            }
        }
        for (int i = 0; i < ((int)PARTS + 1) * ((int)PARTS + 1); ++i) {
            const Part *one = &parts[0][i / ((int)PARTS + 1)];
            const Part *two = &parts[1][i % ((int)PARTS + 1)];
            const int32_t gap = 400 * UM - (one->width + two->width) / 2;
            least = one->from < two->to && two->from < one->to && gap < least ? gap : least;
        }
        CHECK(mt_open(), "open random tracks on each other");
        const uint32_t good = mt_obligation(CP_OBL_PAIR_GAP, turns[board % 2], least - 5, -1);
        mt_expect(good, CP_OBL_PASS, least, 0);
        const uint32_t bad = mt_obligation(CP_OBL_PAIR_GAP, turns[1 - board % 2], least + 5, -1);
        mt_expect(bad, CP_OBL_FAIL, least, 0);
    }
}

/* CK_N goes on for 3 mm without CK_P. A second track of CK_N on the first one adds the same length
 * to the line and to its part beside the other line, so KiCad gives 3 mm for each of them. */
static void test_length_of_doubles(void)
{
    static const struct {
        int32_t from;
        int32_t to;
    } parts[4] = {{0, 0}, {33, 38}, {20, 22}, {20, 50}};
    for (int i = 0; i < 8; ++i) {
        mt_board();
        two_lines();
        mt_track("F.Cu", at_um(50000, 40400), at_um(53000, 40400), 200 * UM, "CK_N");
        if (i / 2 > 0) {
            mt_track("F.Cu", at_um(parts[i / 2].from * 1000, 40400),
                     at_um(parts[i / 2].to * 1000, 40400), 200 * UM, "CK_N");
        }
        CHECK(mt_open(), "open a line with a double track");
        const uint32_t item = mt_obligation(CP_OBL_PAIR_UNCOUPLED_LENGTH, turns[i % 2], -1,
                                            3100 * UM);
        mt_expect(item, CP_OBL_PASS, 3 * MM, 2);
    }
}

/* CK_N is beside only 10 of the 30 mm of CK_P, on one side or on both. KiCad counts the 10 mm on both
 * sides as 20 mm, so it gives 10 mm. The other 20 mm have no line beside them. */
static void test_line_on_both_sides(void)
{
    for (int i = 0; i < 4; ++i) {
        mt_board();
        mt_track("F.Cu", at_um(20000, 40000), at_um(50000, 40000), 200 * UM, "CK_P");
        mt_track("F.Cu", at_um(20000, 40400), at_um(30000, 40400), 200 * UM, "CK_N");
        if (i / 2 == 1) {
            mt_track("F.Cu", at_um(20000, 39600), at_um(30000, 39600), 200 * UM, "CK_N");
        }
        CHECK(mt_open(), "open a line on both sides of the other one");
        const uint32_t item = mt_obligation(CP_OBL_PAIR_UNCOUPLED_LENGTH, turns[i % 2], -1, 15 * MM);
        mt_expect(item, CP_OBL_FAIL, 20 * MM, 2);
    }
}

/* A second track of CK_P is 0.08 mm beside the first one, so its middle line is on the copper of the
 * first one, and it hides nothing. The gaps are 0.2 mm and 0.12 mm. */
static void test_track_on_edge(void)
{
    for (int i = 0; i < 2; ++i) {
        mt_board();
        two_lines();
        mt_track("F.Cu", at_um(20000, 40080), at_um(50000, 40080), 200 * UM, "CK_P");
        CHECK(mt_open(), "open a line with a second track at its edge");
        const uint32_t item = mt_obligation(CP_OBL_PAIR_GAP, turns[i], 100 * UM, 250 * UM);
        mt_expect(item, CP_OBL_PASS, 120 * UM, 0);
        CHECK(mt_judge(item)->measured.high == 200 * UM, "the first track is also beside CK_N");
    }
}

/* ---- Arcs --------------------------------------------------------------------------------------- */

static void arc(double radius, double degrees, const char *net)
{
    const double turn = degrees * acos(-1.0) / 180.0;
    mt_add("(arc (start %.6f 40) (mid %.6f %.6f) (end %.6f %.6f) (width 0.2) (layer \"F.Cu\")"
           " (net \"%s\") (uuid %s))\n", 50.0 + radius - 100.0 * floor(radius / 100.0 + 0.5),
           50.0 - 100.0 * floor(radius / 100.0 + 0.5) + radius * cos(turn / 2.0),
           40.0 + radius * sin(turn / 2.0),
           50.0 - 100.0 * floor(radius / 100.0 + 0.5) + radius * cos(turn),
           40.0 + radius * sin(turn), net, net);
}

/* KiCad loses two arcs of 0.9 degrees with a radius of 300 mm, so the length is that of the longer
 * arc: radius x angle. KiCad: 4.7187 mm. It couples two arcs of 0.5 degrees with a radius of
 * 100 mm, so only the difference of the two lengths would count, but the longer arc covers it. */
static void test_flat_arcs(void)
{
    static const struct {
        double radius;
        double degrees;
        int64_t kicad;
    } arcs[2] = {{300.0, 0.9, 4718700}, {100.0, 0.5, 0}};
    for (int i = 0; i < 4; ++i) {
        mt_board();
        arc(arcs[i / 2].radius, arcs[i / 2].degrees, "CK_P");
        arc(arcs[i / 2].radius + 0.4, arcs[i / 2].degrees, "CK_N");
        CHECK(mt_open(), "open two flat arcs");
        const uint32_t item = mt_obligation(CP_OBL_PAIR_UNCOUPLED_LENGTH, turns[i % 2], -1, 10 * MM);
        mt_expect(item, CP_OBL_PASS, arcs[i / 2].kicad, 150);
        const double length = (arcs[i / 2].radius + 0.4) * arcs[i / 2].degrees * acos(-1.0) / 180.0;
        CHECK(i / 2 == 1 || fabs((double)mt_judge(item)->measured.low - length * 1e6) <= 100.0,
              "radius x angle");
    }
}

static void part_of_circle(double radius, const double degrees[2], const char *net, const char *name)
{
    const double first = degrees[0] * acos(-1.0) / 180.0;
    const double last = degrees[1] * acos(-1.0) / 180.0;
    const double middle = (first + last) / 2.0;
    mt_add("(arc (start %.6f %.6f) (mid %.6f %.6f) (end %.6f %.6f) (width 0.1) (layer \"F.Cu\")"
           " (net \"%s\") (uuid %s))\n", 50.0 + radius * cos(first), 40.0 + radius * sin(first),
           50.0 + radius * cos(middle), 40.0 + radius * sin(middle), 50.0 + radius * cos(last),
           40.0 + radius * sin(last), net, name);
}

/* A short arc of CK_N hides the middle part of the long one, so the two long arcs are beside each
 * other in two parts. Their coupled length counts one time, also if the long arc of CK_N is there two
 * times. A second arc of CK_P is alone. */
static void test_arcs_in_two_parts(void)
{
    for (int i = 0; i < 4; ++i) {
        mt_board();
        part_of_circle(5.0, (const double[2]){0.0, 90.0}, "CK_P", "long1");
        part_of_circle(6.0, (const double[2]){0.0, 90.0}, "CK_N", "long2");
        if (i / 2 == 0) {
            part_of_circle(5.5, (const double[2]){40.0, 50.0}, "CK_N", "short");
        } else {
            part_of_circle(6.0, (const double[2]){0.0, 90.0}, "CK_N", "again");
        }
        part_of_circle(5.0, (const double[2]){120.0, 210.0}, "CK_P", "alone");
        CHECK(mt_open(), "open two arcs with a third one between them");
        const uint32_t item = mt_obligation(CP_OBL_PAIR_UNCOUPLED_LENGTH, turns[i % 2], -1,
                                            100 * UM);
        /* CK_P has pi/2 (5 + 5) mm. Without pi/2 x 6 and pi/18 x 5.5 of CK_N, it is 5.3233 mm, as
         * in KiCad. KiCad counts the arc that is there two times also two times. */
        const double expected = acos(-1.0) * (i / 2 == 0 ? 2.0 - 5.5 / 18.0 : 2.0) * MM;
        mt_expect(item, CP_OBL_FAIL, llround(expected), 10);
    }
}

/* KiCad takes two names as a pair if they differ in P and N, before a last part of digits and "_".
 * It then takes the outer arc for both, so nothing is without the other line. For other names,
 * the difference of the two arcs of 90 degrees counts: 0.4 mm x pi / 2. */
static void test_pair_names(void)
{
    static const struct {
        const char *nets[2];
        bool pair;
    } names[] = {{{"CK_P", "CK_N"}, true}, {{"CK_P_1", "CK_N_1"}, true},
                 {{"CK_P_", "CK_N_"}, true}, {{"CK_P1", "CK_N1"}, true},
                 {{"CK+", "CK-"}, true}, {{"CK_P1A", "CK_N1A"}, false},
                 {{"CK_p", "CK_n"}, false}};
    for (size_t i = 0U; i < 2U * (sizeof names / sizeof names[0]); ++i) {
        const char *const *nets = names[i / 2U].nets;
        char objects[64];
        mt_board();
        arc(3.0, 90.0, nets[0]);
        arc(3.4, 90.0, nets[1]);
        CHECK(mt_open(), "open two quarters of a circle");
        (void)snprintf(objects, sizeof objects, "S:=%s S:=%s", nets[i % 2U], nets[1U - i % 2U]);
        const uint32_t item = mt_obligation(CP_OBL_PAIR_UNCOUPLED_LENGTH, objects, -1, UM);
        if (names[i / 2U].pair) {
            mt_expect(item, CP_OBL_PASS, 0, 50);
        } else {
            mt_expect(item, CP_OBL_FAIL, 628319, 50);
        }
    }
}

/* ---- Impedance ------------------------------------------------------------------------------------ */

/* Other copper is 0.01 mm beside the trace from x = 30 to 35 mm, so the calculator refuses this
 * part. The note and the places name the smallest and the largest value. */
static void test_undecided_note(void)
{
    const CpBoardBox most = {{MM, MM}, {99 * MM, 79 * MM}};
    mt_board();
    mt_track("F.Cu", at_um(20000, 40000), at_um(60000, 40000), 350 * UM, "SIG");
    mt_track("F.Cu", at_um(30000, 40285), at_um(35000, 40285), 200 * UM, "OTHER");
    mt_plane("GND", "In1.Cu", most, NULL, 0U);
    CHECK(mt_open(), "open a trace with copper beside a part");
    const uint32_t item = mt_obligation(CP_OBL_IMPEDANCE_SINGLE, "S:=SIG R:=GND",
                                        45 * CP_OBL_SCALE, 55 * CP_OBL_SCALE);
    CHECK(mt_judge(item)->state != CP_OBL_PASS, "the two values are not in the range");
    CHECK(mt_note_has(item, "The smallest impedance is 32.3 ohm") &&
              mt_note_has(item, "The largest impedance is 49.8 ohm"), "both values");
    CHECK(mt_place_near(item, at_um(30250, 40000), 250 * UM), "the place of the smallest one");
    CHECK(mt_judge(item)->measured.place_count == 2U
              && (mt_answer(item)->places[1].x < 30 * MM || mt_answer(item)->places[1].x > 35 * MM),
          "the place of the largest one");
}

/* The lines of the pair have two widths, and ground copper is 0.5 mm beside the narrow one. */
static void test_two_widths(void)
{
    const CpBoardBox most = {{MM, MM}, {99 * MM, 79 * MM}};
    int64_t values[2][2];
    for (int i = 0; i < 2; ++i) {
        mt_board();
        mt_track("F.Cu", at_um(20000, 40000), at_um(50000, 40000), 200 * UM, "CK_P");
        mt_track("F.Cu", at_um(20000, 40700), at_um(50000, 40700), 800 * UM, "CK_N");
        mt_track("F.Cu", at_um(20000, 39300), at_um(50000, 39300), 200 * UM, "GND");
        for (int k = 0; k < 16; ++k) {
            char name[8];
            (void)snprintf(name, sizeof name, "G%d", k);
            mt_via(name, at_um(20000 + 2000 * k, 39000), "GND");
        }
        mt_plane("GND", "In1.Cu", most, NULL, 0U);
        CHECK(mt_open(), "open a pair with two widths");
        const uint32_t item = mt_obligation(CP_OBL_IMPEDANCE_DIFFERENTIAL,
                                            i == 0 ? "S:=CK_P S:=CK_N R:=GND"
                                                   : "S:=CK_N S:=CK_P R:=GND",
                                            10 * CP_OBL_SCALE, 300 * CP_OBL_SCALE);
        CHECK(mt_judge(item)->measured.has_value && mt_judge(item)->measured.examined > 0U,
              "the pair is examined");
        values[i][0] = mt_judge(item)->measured.low;
        values[i][1] = mt_judge(item)->measured.high;
    }
    CHECK(values[0][0] == values[1][0] && values[0][1] == values[1][1], "each order is equal");
}

/* ---- Width ---------------------------------------------------------------------------------------- */

/* One track is too wide. It gets the width of the longest good track, and the largest width is then
 * that of the other good track. */
static void test_predicted_width(void)
{
    mt_board();
    mt_track("F.Cu", at_um(20000, 40000), at_um(50000, 40000), 200 * UM, "CK_P");
    mt_track("F.Cu", at_um(50000, 40000), at_um(60000, 40000), 250 * UM, "CK_P");
    mt_track("F.Cu", at_um(20000, 41000), at_um(50000, 41000), 200 * UM, "CK_N");
    mt_track("F.Cu", at_um(50000, 41000), at_um(60000, 41000), 500 * UM, "CK_N");
    CHECK(mt_open(), "open a pair with a track that is too wide");
    const uint32_t item = mt_obligation(CP_OBL_PAIR_WIDTH, turns[0], 180 * UM, 300 * UM);
    CHECK(mt_judge(item)->state == CP_OBL_FAIL, "a track is too wide");
    CHECK(mt_predicted(item) == 250 * UM, "the largest width after the edit");
}

/* ---- Copper that is not known ------------------------------------------------------------------------ */

static void unfilled(int32_t top)
{
    mt_add("(zone (net \"PWR\") (layer \"F.Cu\") (uuid empty) (hatch edge 0.5)\n"
           "(connect_pads yes (clearance 0.2)) (min_thickness 0.2)\n"
           "(polygon (pts (xy 15 %.3f) (xy 25 %.3f) (xy 25 %.3f) (xy 15 %.3f))))\n",
           (double)top / 1e3, (double)top / 1e3, (double)top / 1e3 + 2.0, (double)top / 1e3 + 2.0);
}

/* A zone without a fill is 0.9 mm from the trace, and the next trace is 3.8 mm away. If the zone is
 * farther than that trace, it has no effect. */
static void test_unfilled_zone(void)
{
    for (int i = 0; i < 4; ++i) {
        mt_board();
        if (i / 2 == 1) {
            unfilled(i % 2 == 0 ? 11000 : 14500);
        }
        mt_track("F.Cu", at_um(10000, 10000), at_um(30000, 10000), 200 * UM, "CLK");
        mt_track("F.Cu", at_um(10000, 14000), at_um(30000, 14000), 200 * UM, "SIG");
        if (i / 2 == 0) {
            unfilled(i % 2 == 0 ? 11000 : 14500);
        }
        CHECK(mt_open(), "open a trace beside a zone without a fill");
        const uint32_t item = mt_obligation(CP_OBL_CRITICAL_SPACING, "S:=CLK", 2 * MM, -1);
        if (i % 2 == 0) {
            CHECK(mt_judge(item)->state == CP_OBL_NOT_CHECKED, "the zone can be too near");
            CHECK(mt_judge(item)->measured.incomplete || mt_judge(item)->measured.skipped > 0U,
                  "the zone is not compared");
        } else {
            mt_expect(item, CP_OBL_PASS, 3800 * UM, 5);
        }
    }
}

/* CK_N has a trace that is 0.3 mm away. The zone without a fill is 0.9 mm from CK_P, so it has no
 * effect. The first line that the search takes is CK_P or CK_N. */
static void test_unfilled_beside_pair(void)
{
    for (int i = 0; i < 4; ++i) {
        mt_board();
        if (i / 2 == 1) {
            unfilled(37000);
        }
        two_lines();
        mt_track("F.Cu", at_um(20000, 40900), at_um(50000, 40900), 200 * UM, "SIG");
        if (i / 2 == 0) {
            unfilled(37000);
        }
        CHECK(mt_open(), "open a pair beside a zone without a fill");
        const uint32_t item = mt_obligation(CP_OBL_PAIR_SPACING, turns[i % 2], 250 * UM, -1);
        mt_expect(item, CP_OBL_PASS, 300 * UM, 0);
        /* Without this trace, the zone can be the nearest copper. */
        mt_board();
        two_lines();
        unfilled(37000);
        CHECK(mt_open(), "open a pair with only the zone");
        const uint32_t alone = mt_obligation(CP_OBL_PAIR_SPACING, turns[i % 2], 250 * UM, -1);
        CHECK(mt_judge(alone)->state == CP_OBL_NOT_CHECKED, "the zone can be too near");
    }
}

/* ---- A large outline ------------------------------------------------------------------------------ */

/* The line that closes an outline of 100 corners is the nearest one: 2.9 mm. */
static void test_closing_line(void)
{
    mt_board();
    mt_add("(zone (net \"GND\") (layer \"F.Cu\") (uuid large) (hatch edge 0.5)\n"
           "(connect_pads yes (clearance 0.2)) (min_thickness 0.1) (fill yes (thermal_gap 0.3)\n"
           " (thermal_bridge_width 0.3))\n");
    for (int form = 0; form < 2; ++form) {
        mt_add(form == 0 ? "(polygon (pts" : "(filled_polygon (layer \"F.Cu\") (pts");
        mt_add(" (xy 40 60)");
        for (int i = 0; i < 97; ++i) {
            mt_add(" (xy %.3f %d)", 39.9 - 0.35 * (double)i, i % 2 == 1 ? 60 : 59);
        }
        mt_add(" (xy 5 10) (xy 40 10)))\n");
    }
    mt_add(")\n");
    mt_track("F.Cu", at_um(43000, 35000), at_um(50000, 35000), 200 * UM, "ISO");
    mt_add("(footprint \"T:U\" (layer \"F.Cu\") (uuid U1) (at 50 75)\n"
           "(property \"Reference\" \"U1\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"1\" smd rect (at -30 0) (size 1 1) (layers \"F.Cu\") (net \"GND\") (uuid U1_1))\n"
           "(pad \"2\" smd rect (at 30 0) (size 1 1) (layers \"F.Cu\") (net \"ISO\") (uuid U1_2)))\n");
    CHECK(mt_open(), "open a zone with 100 corners");
    const uint32_t item = mt_obligation(CP_OBL_ISOLATION_CLEARANCE, "S:U1 R:=GND R:=ISO", 8 * MM, -1);
    mt_expect(item, CP_OBL_FAIL, 2900 * UM, 5);
}

void test_measure_doubles(void)
{
    test_wide_double();
    test_random_doubles();
    test_length_of_doubles();
    test_line_on_both_sides();
    test_track_on_edge();
    test_flat_arcs();
    test_arcs_in_two_parts();
    test_predicted_width();
    test_pair_names();
    test_undecided_note();
    test_two_widths();
    test_unfilled_zone();
    test_unfilled_beside_pair();
    test_closing_line();
}
