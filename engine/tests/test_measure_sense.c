#include "measure_testing.h"
#include <stdio.h>
#include <string.h>

/* The sense lines from a shunt R1 to the amplifier U1. The nets of the shunt are SP and SN, and
 * the load current goes from J1.1 through R1 to J1.2. */

#define PINS "S:R1.1 S:R1.2 V:U1.1 V:U1.2"

typedef struct {
    const char *number;
    double x;
    double y;
    double width;
    double height;
    const char *net;
} Pad;

/* A part with rectangular pads. The positions are on the board. */
static void part(const char *name, const Pad *pads, size_t count)
{
    mt_add("(footprint \"T:P\" (layer \"F.Cu\") (uuid %s) (at 0 0)\n"
           "(property \"Reference\" \"%s\" (at 0 0) (layer \"F.SilkS\"))\n", name, name);
    for (size_t i = 0U; i < count; ++i) {
        mt_add("(pad \"%s\" smd rect (at %.6f %.6f) (size %.6f %.6f) (layers \"F.Cu\" \"F.Mask\")\n"
               " (net \"%s\") (uuid %s_%u))\n", pads[i].number, pads[i].x, pads[i].y,
               pads[i].width, pads[i].height, pads[i].net, name, (unsigned)i);
    }
    mt_add(")\n");
}

static CpBoardPoint mm(double x, double y)
{
    const CpBoardPoint point = {(int32_t)(x * 1e6 + 0.5), (int32_t)(y * 1e6 + 0.5)};
    return point;
}

typedef struct {
    double x;
    double y;
} Corner;

static void path(const char *net, const char *layer, const Corner *corners, size_t count)
{
    for (size_t i = 0U; i + 1U < count; ++i) {
        mt_track(layer, mm(corners[i].x, corners[i].y), mm(corners[i + 1U].x, corners[i + 1U].y),
                 200 * UM, net);
    }
}

/* The shunt with its inner edges at x = 21 and 25 mm, and the wide traces of the load. */
static void shunt(void)
{
    const Pad resistor[] = {{"1", 20.0, 20.0, 2.0, 4.0, "SP"}, {"2", 26.0, 20.0, 2.0, 4.0, "SN"}};
    const Pad load[] = {{"1", 10.0, 20.0, 2.0, 2.0, "SP"}, {"2", 36.0, 20.0, 2.0, 2.0, "SN"}};
    part("R1", resistor, 2U);
    part("J1", load, 2U);
    mt_track("F.Cu", mm(10.0, 20.0), mm(20.0, 20.0), 2 * MM, "SP");
    mt_track("F.Cu", mm(26.0, 20.0), mm(36.0, 20.0), 2 * MM, "SN");
}

/* The upper edge of both pins is at y = 30 mm. */
static void amplifier(const char *plus, const char *minus)
{
    const Pad pins[] = {{"1", 22.8, 30.5, 0.3, 1.0, plus}, {"2", 23.2, 30.5, 0.3, 1.0, minus},
                        {"3", 24.0, 30.5, 0.3, 1.0, "OUT"}};
    part("U1", pins, 3U);
}

static void line_minus(void)
{
    const Corner minus[] = {{26.0, 20.0}, {23.2, 20.0}, {23.2, 30.5}};
    path("SN", "F.Cu", minus, 3U);
}

/* Both lines leave the pads at their inner edges, and go down together with a gap of 0.2 mm. */
static void good_lines(void)
{
    const Corner plus[] = {{20.0, 20.0}, {22.8, 20.0}, {22.8, 30.5}};
    path("SP", "F.Cu", plus, 3U);
    line_minus();
}

typedef struct {
    uint32_t starts;
    uint32_t open;
    uint32_t between;
} Items;

static Items items_of(const char *objects)
{
    const Items items = {
        mt_obligation(CP_OBL_SENSE_OFF_PAD_STARTS, objects, -1, 0),
        mt_obligation(CP_OBL_SENSE_UNPAIRED_LENGTH, objects, -1, 2 * MM),
        mt_obligation(CP_OBL_SENSE_PARTS_BETWEEN, objects, -1, 0)};
    return items;
}

/* ---- Lines from the pads ------------------------------------------------------------------- */

static void test_good(void)
{
    mt_board();
    shunt();
    amplifier("SP", "SN");
    good_lines();
    CHECK(mt_open(), "open the good lines");
    const Items items = items_of(PINS);
    mt_expect(items.starts, CP_OBL_PASS, 0, 0);
    CHECK(mt_note_has(items.starts, "Each line starts on the pad of the resistor."), "the note");
    CHECK(mt_judge(items.starts)->measured.examined == 2U, "two lines");
    /* From the edges of the pads to the place where the lines come together: 1.8 mm. */
    mt_expect(items.open, CP_OBL_PASS, 1800 * UM, 1);
    CHECK(mt_note_has(items.open, "The line of U1.1 is 11.8 mm long. For 1.8 mm, the other line is "
                                  "not beside it with a gap of at most 3 times the width."),
          "the note of the length");
    CHECK(mt_place_near(items.open, mm(21.9, 20.0), 2), "the middle of the open part");
    mt_expect(items.between, CP_OBL_PASS, 0, 0);
    CHECK(mt_note_has(items.between, "0 objects of other nets between the lines of U1.1 and U1.2."),
          "the note without an object");
}


static void expect_all(Items items, uint32_t starts, int64_t open, uint32_t between, int line)
{
    mt_expect_at(items.starts, starts > 0U ? CP_OBL_FAIL : CP_OBL_PASS,
                 (int64_t)starts * CP_OBL_SCALE, 0, line);
    mt_expect_at(items.open, open > 2 * MM ? CP_OBL_FAIL : CP_OBL_PASS, open, 2, line);
    mt_expect_at(items.between, between > 0U ? CP_OBL_FAIL : CP_OBL_PASS,
                 (int64_t)between * CP_OBL_SCALE, 0, line);
}

/* The line starts on the trace of the load current, 4 mm before the pad. */
static void test_load_start(void)
{
    const Corner plus[] = {{15.0, 20.0}, {15.0, 28.0}, {22.8, 28.0}, {22.8, 30.5}};
    mt_board();
    shunt();
    amplifier("SP", "SN");
    path("SP", "F.Cu", plus, 4U);
    line_minus();
    CHECK(mt_open(), "open a line from the load trace");
    const Items items = items_of(PINS);
    /* The way back: 2 mm beside the other line, 7.8 mm, 8 mm, and 4 mm of the load trace. */
    expect_all(items, 1U, 19800 * UM, 0U, __LINE__);
    CHECK(mt_note_has(items.starts, "Before the pad of the resistor, the line of U1.1 touches "
                                    "copper of SP that goes to J1.1."), "the note of the start");
    CHECK(mt_place_near(items.starts, mm(10.0, 20.0), 0), "the pad of the load");
    mt_again();
    shunt();
    amplifier("SP", "SN");
    good_lines();
    CHECK(mt_open(), "correct the line");
    expect_all(items, 0U, 1800 * UM, 0U, __LINE__);
}

/* A plane of the net around the pad touches the line. The other line has its own way in a plane
 * that touches only the pad and the pin. */
static void test_planes(void)
{
    const CpBoardBox load = {mm(9.0, 17.0), mm(22.0, 23.0)};
    const CpBoardBox both = {mm(23.1, 19.9), mm(26.0, 30.5)};
    mt_board();
    shunt();
    amplifier("SP", "SN");
    good_lines();
    mt_plane("SP", "F.Cu", load, NULL, 0U);
    CHECK(mt_open(), "open a plane around the pad");
    const Items items = items_of(PINS);
    expect_all(items, 1U, 1800 * UM, 0U, __LINE__);
    mt_again();
    shunt();
    const Pad pins[] = {{"1", 22.8, 30.5, 0.3, 1.0, "SP"}, {"2", 23.4, 30.5, 0.6, 1.0, "SN"}};
    const Corner plus[] = {{20.0, 20.0}, {22.8, 20.0}, {22.8, 30.5}};
    part("U1", pins, 2U);
    path("SP", "F.Cu", plus, 3U);
    mt_plane("SN", "F.Cu", both, NULL, 0U);
    CHECK(mt_open(), "open a line of filled copper");
    mt_expect(items.starts, CP_OBL_PASS, 0, 0);
    mt_expect_reason(items.open, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NOTHING_EXAMINED);
    CHECK(mt_note_has(items.open, "The line of U1.2 has no way along traces of SN. It is not "
                                  "completely routed, or it goes through filled copper."),
          "the note of filled copper");
    mt_expect_reason(items.between, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NOTHING_EXAMINED);
}

/* The line of U1.2 is a via to an inner plane, and the shunt has its own via to this plane. */
static void inner_plane(bool other)
{
    const Corner plus[] = {{20.0, 20.0}, {22.8, 20.0}, {22.8, 30.5}};
    const Corner out[] = {{23.2, 30.5}, {23.2, 33.0}};
    const Corner far[] = {{40.0, 40.0}, {42.0, 40.0}};
    const Pad pad[] = {{"1", 42.0, 40.0, 1.0, 1.0, "SN"}};
    const CpBoardBox box = {mm(15.0, 15.0), mm(45.0, 45.0)};
    const Pad resistor[] = {{"1", 20.0, 20.0, 2.0, 4.0, "SP"}, {"2", 26.0, 20.0, 2.0, 4.0, "SN"}};
    part("R1", resistor, 2U);
    amplifier("SP", "SN");
    path("SP", "F.Cu", plus, 3U);
    path("SN", "F.Cu", out, 2U);
    mt_via("v1", mm(23.2, 33.0), "SN");
    mt_via("v2", mm(26.0, 20.0), "SN");
    mt_plane("SN", "In1.Cu", box, NULL, 0U);
    if (other) {
        part("C9", pad, 1U);
        mt_via("v3", mm(40.0, 40.0), "SN");
        path("SN", "F.Cu", far, 2U);
    }
}

static void test_inner_plane(void)
{
    mt_board();
    inner_plane(false);
    CHECK(mt_open(), "open a plane with only the line");
    const Items items = items_of(PINS);
    mt_expect(items.starts, CP_OBL_PASS, 0, 0);
    CHECK(mt_judge(items.open)->state == CP_OBL_NOT_CHECKED, "no way along traces");
    mt_again();
    inner_plane(true);
    CHECK(mt_open(), "another part uses the plane");
    mt_expect(items.starts, CP_OBL_FAIL, CP_OBL_SCALE, 0);
    CHECK(mt_note_has(items.starts, "the line of U1.2 touches copper of SN that goes to C9.1."),
          "the other part");
}

/* The lines go around a corner with arcs, and then to the left. The middle is at 18, 26 mm. */
static void arc_lines(double inner, double outer)
{
    const double corner = 0.70710678118654752;
    const double radius[2] = {inner, outer};
    const char *nets[2] = {"SP", "SN"};
    const Pad pins[] = {{"1", 11.5, 26.0 + inner, 1.0, 0.3, "SP"},
                        {"2", 11.5, 26.0 + outer, 1.0, 0.3, "SN"}};
    shunt();
    part("U1", pins, 2U);
    for (size_t i = 0U; i < 2U; ++i) {
        const double x = 18.0 + radius[i];
        const double y = 26.0 + radius[i];
        const Corner first[] = {{i == 0U ? 20.0 : 26.0, 20.0}, {x, 20.0}, {x, 26.0}};
        const Corner last[] = {{18.0, y}, {11.5, y}};
        path(nets[i], "F.Cu", first, 3U);
        mt_add("(arc (start %.6f 26) (mid %.6f %.6f) (end 18 %.6f) (width 0.2) (layer \"F.Cu\")"
               " (net \"%s\") (uuid arc%u))\n", x, 18.0 + radius[i] * corner,
               26.0 + radius[i] * corner, y, nets[i], (unsigned)i);
        path(nets[i], "F.Cu", last, 2U);
    }
}

static void test_arcs(void)
{
    mt_board();
    arc_lines(4.8, 5.2);
    CHECK(mt_open(), "open lines with arcs");
    const Items items = items_of(PINS);
    expect_all(items, 0U, 1800 * UM, 0U, __LINE__);
    CHECK(mt_judge(items.open)->measured.error < 10 * UM, "the error of an arc");
    mt_again();
    arc_lines(4.0, 6.0);
    mt_via("v1", mm(21.535534, 29.535534), "GND");
    mt_via("v2", mm(20.474874, 28.474874), "GND");
    mt_via("v3", mm(23.0, 31.0), "GND");
    CHECK(mt_open(), "open arcs with a via between them");
    /* The via with the radius 5 mm counts. The others are 0.5 mm inside and 1.07 mm outside. */
    mt_expect(items.between, CP_OBL_FAIL, CP_OBL_SCALE, 0);
    CHECK(mt_place_near(items.between, mm(21.535534, 29.535534), 0), "the via");
    /* 1 mm, 6 mm, the arc with 9.424778 mm and 6 mm. */
    mt_expect(items.open, CP_OBL_FAIL, 22424778, 100);
}

/* The lines come from the left, and both end with an arc in the pads of the pins. The middle is at
 * 28, 26 mm. The edge of both pads is 0.5 mm to the left of it. */
static void test_arcs_in_pads(void)
{
    const double corner = 0.70710678118654752;
    const double radius[2] = {5.2, 4.8};
    const char *nets[2] = {"SP", "SN"};
    const Pad pins[] = {{"1", 28.0, 31.2, 1.0, 0.3, "SP"}, {"2", 28.0, 30.8, 1.0, 0.3, "SN"}};
    mt_board();
    shunt();
    part("U1", pins, 2U);
    for (size_t i = 0U; i < 2U; ++i) {
        const double x = 28.0 - radius[i];
        const Corner first[] = {{i == 0U ? 20.0 : 26.0, 20.0}, {x, 20.0}, {x, 26.0}};
        path(nets[i], "F.Cu", first, 3U);
        mt_add("(arc (start %.6f 26) (mid %.6f %.6f) (end 28 %.6f) (width 0.2) (layer \"F.Cu\")"
               " (net \"%s\") (uuid arc%u))\n", x, 28.0 - radius[i] * corner,
               26.0 + radius[i] * corner, 26.0 + radius[i], nets[i], (unsigned)i);
    }
    CHECK(mt_open(), "open lines that end with arcs");
    const uint32_t open = mt_obligation(CP_OBL_SENSE_UNPAIRED_LENGTH, PINS, -1, 2 * MM);
    /* The line of U1.2 ends 0.008053369 of the angle before the other one: 0.041878 mm. */
    mt_expect(open, CP_OBL_PASS, 1841878, 100);
    CHECK(mt_judge(open)->measured.error < 10 * UM, "a small error");
}

/* The via is 0.1 mm behind the end of the arc. The way goes to the end of the arc, and the step to
 * the middle of the via is only in the error. */
static void test_via_behind_arc(void)
{
    const Pad pins[] = {{"1", 24.0, 35.0, 0.3, 1.0, "SP"}, {"2", 30.0, 30.5, 0.3, 1.0, "SN"}};
    const Corner first[] = {{20.0, 20.0}, {22.0, 20.0}};
    const Corner below[] = {{24.0, 22.1}, {24.0, 30.0}};
    const Corner last[] = {{24.0, 30.0}, {24.0, 35.0}};
    const Corner minus[] = {{26.0, 20.0}, {30.0, 24.0}, {30.0, 30.5}};
    mt_board();
    shunt();
    part("U1", pins, 2U);
    path("SP", "F.Cu", first, 2U);
    mt_add("(arc (start 22 20) (mid 23.414214 20.585786) (end 24 22) (width 0.2) (layer \"F.Cu\")"
           " (net \"SP\") (uuid turn))\n");
    mt_via("v1", mm(24.0, 22.1), "SP");
    path("SP", "B.Cu", below, 2U);
    mt_via("v2", mm(24.0, 30.0), "SP");
    path("SP", "F.Cu", last, 2U);
    path("SN", "F.Cu", minus, 3U);
    CHECK(mt_open(), "open an arc with a via behind it");
    const uint32_t open = mt_obligation(CP_OBL_SENSE_UNPAIRED_LENGTH, PINS, -1, 2 * MM);
    /* 1 mm, a quarter of a circle of 2 mm, 7.9 mm and 4.5 mm. */
    mt_expect(open, CP_OBL_FAIL, 16541593, 20);
    CHECK(mt_judge(open)->measured.error >= 200 * UM
              && mt_judge(open)->measured.error < 210 * UM, "two times the step");
}

/* ---- Resistors, capacitors and test points on the lines ------------------------------------ */

/* The resistors R2 and R3 are 4 mm behind the shunt. C1 is behind them or before them. */
static void filter(bool behind, const char *name)
{
    const Pad two[] = {{"1", 22.8, 24.0, 0.3, 0.3, "SP"}, {"2", 22.8, 24.6, 0.3, 0.3, "IP"}};
    const Pad three[] = {{"2", 23.2, 24.0, 0.3, 0.3, "SN"}, {"1", 23.2, 24.6, 0.3, 0.3, "IN"}};
    const double y = behind ? 28.0 : 22.0;
    const char *nets[2] = {behind ? "IP" : "SP", behind ? "IN" : "SN"};
    const Pad one[] = {{"1", 21.5, y, 0.5, 0.5, nets[0]}, {"2", 24.5, y, 0.5, 0.5, nets[1]}};
    const Corner lines[4][3] = {{{20.0, 20.0}, {22.8, 20.0}, {22.8, 24.0}},
                                {{26.0, 20.0}, {23.2, 20.0}, {23.2, 24.0}},
                                {{22.8, 24.6}, {22.8, 30.5}, {22.8, 30.5}},
                                {{23.2, 24.6}, {23.2, 30.5}, {23.2, 30.5}}};
    const Corner stubs[2][2] = {{{22.8, y}, {21.5, y}}, {{23.2, y}, {24.5, y}}};
    part(name, two, 2U);
    part("R3", three, 2U);
    part("C1", one, 2U);
    path("SP", "F.Cu", lines[0], 3U);
    path("SN", "F.Cu", lines[1], 3U);
    path("IP", "F.Cu", lines[2], 2U);
    path("IN", "F.Cu", lines[3], 2U);
    path(nets[0], "F.Cu", stubs[0], 2U);
    path(nets[1], "F.Cu", stubs[1], 2U);
}

static void test_filter(void)
{
    mt_board();
    shunt();
    amplifier("IP", "IN");
    filter(true, "R2");
    CHECK(mt_open(), "open a filter");
    const Items items = items_of(PINS);
    const Items more = items_of(PINS " V:C1.1 V:C1.2");
    expect_all(items, 0U, 1800 * UM, 0U, __LINE__);
    CHECK(mt_note_has(items.open, "The line of U1.1 is 10.9 mm long."), "without the resistor");
    mt_again();
    shunt();
    amplifier("IP", "IN");
    filter(false, "R2");
    CHECK(mt_open(), "move the capacitor before the resistors");
    mt_expect(items.starts, CP_OBL_FAIL, 2 * CP_OBL_SCALE, 0);
    CHECK(mt_note_has(items.starts, "that goes to C1.1."), "the capacitor");
    mt_expect(more.starts, CP_OBL_PASS, 0, 0);
    mt_again();
    shunt();
    amplifier("IP", "IN");
    filter(true, "L2");
    CHECK(mt_open(), "the part is not a resistor");
    mt_expect_reason(items.starts, CP_OBL_NOT_CHECKED, CP_OBL_REASON_INCOMPLETE);
    CHECK(mt_note_has(items.starts, "U1.1 has no line to a pad of the sense resistor in the "
                                    "netlist. Each line that was measured starts on the pad of the "
                                    "resistor."), "the note without a line");
}

/* A resistor behind which a capacitor goes to ground, and one that goes to the other pin of the
 * amplifier. Only the second one leads to a pin that measures. */
static void branch(const char *net)
{
    const Pad four[] = {{"1", 21.5, 24.0, 0.4, 0.4, "SP"}, {"2", 21.5, 25.0, 0.4, 0.4, net}};
    const Corner stub[] = {{22.8, 24.0}, {21.5, 24.0}};
    part("R4", four, 2U);
    path("SP", "F.Cu", stub, 2U);
}

static void test_branch(void)
{
    mt_board();
    shunt();
    amplifier("SP", "SN");
    good_lines();
    branch("OUT");
    CHECK(mt_open(), "open a resistor on the line");
    const Items items = items_of(PINS);
    mt_expect(items.starts, CP_OBL_FAIL, CP_OBL_SCALE, 0);
    CHECK(mt_note_has(items.starts, "that goes to R4.1."), "R4 leads to no pin that measures");
    const Items more = items_of(PINS " V:U1.3");
    mt_expect(more.starts, CP_OBL_PASS, 0, 0);
    /* The other net of the shunt is not a way to a pin that measures. */
    mt_again();
    shunt();
    amplifier("SP", "SN");
    good_lines();
    branch("SN");
    CHECK(mt_open(), "a resistor to the other line");
    mt_expect(items.starts, CP_OBL_FAIL, CP_OBL_SCALE, 0);
}

/* A resistor from pin U1.3 to a net, and one from this net to the pad of the shunt. */
static void long_way(uint32_t pads)
{
    const Pad five[] = {{"1", 24.0, 40.0, 0.4, 0.4, "OUT"}, {"2", 24.0, 41.0, 0.4, 0.4, "REF"}};
    const Pad six[] = {{"1", 26.0, 40.0, 0.4, 0.4, "SN"}, {"2", 26.0, 41.0, 0.4, 0.4, "REF"}};
    shunt();
    amplifier("SP", "SN");
    good_lines();
    part("R5", five, 2U);
    part("R6", six, 2U);
    for (uint32_t i = 2U; i < pads; ++i) {
        char name[16];
        const Pad pad[] = {{"1", 40.0 + (double)i, 60.0, 0.5, 0.5, "REF"}};
        (void)snprintf(name, sizeof name, "TP%u", (unsigned)i);
        part(name, pad, 1U);
    }
}

/* A net with more than 16 pads is a supply, so no sense line goes through it. */
static void test_large_net(void)
{
    mt_board();
    long_way(16U);
    CHECK(mt_open(), "open a net with 16 pads");
    const uint32_t item = mt_obligation(CP_OBL_SENSE_OFF_PAD_STARTS, "S:R1.1 S:R1.2 V:U1.3", -1, 0);
    CHECK(!mt_note_has(item, "U1.3 has no line to a pad"), "there is a line in the netlist");
    mt_again();
    long_way(17U);
    CHECK(mt_open(), "open a net with 17 pads");
    CHECK(mt_note_has(item, "U1.3 has no line to a pad of the sense resistor in the netlist."),
          "no line");
}

/* R4 is parallel to the shunt. The way from it to the pins of the amplifier goes through the other
 * net of the shunt, so R4 is not a part of a line. */
static void test_parallel_resistor(void)
{
    mt_board();
    shunt();
    amplifier("IP", "IN");
    filter(true, "R2");
    branch("SN");
    CHECK(mt_open(), "open a filter with a resistor from line to line");
    const uint32_t item = mt_obligation(CP_OBL_SENSE_OFF_PAD_STARTS, PINS, -1, 0);
    mt_expect(item, CP_OBL_FAIL, CP_OBL_SCALE, 0);
    CHECK(mt_note_has(item, "that goes to R4.1."), "the parallel resistor");
}

static void test_point(CpBoardPoint via)
{
    const Pad pad[] = {{"1", 20.0, 26.0, 1.0, 1.0, "SP"}};
    const Corner stub[] = {{22.8, 26.0}, {20.0, 26.0}};
    shunt();
    amplifier("SP", "SN");
    good_lines();
    part("TP1", pad, 1U);
    path("SP", "F.Cu", stub, 2U);
    mt_via("v1", via, "GND");
}

/* A test point on the line counts only without its role. Its line has a branch of 2.3 mm. The
 * via is between the test point and the pin U1.2, but not between the two lines. */
static void test_test_point(void)
{
    mt_board();
    test_point(mm(22.2, 27.0));
    CHECK(mt_open(), "open a test point");
    const Items items = items_of(PINS);
    const Items more = items_of(PINS " V:TP1.1");
    expect_all(items, 1U, 1800 * UM, 0U, __LINE__);
    CHECK(mt_note_has(items.starts, "that goes to TP1.1."), "the test point");
    expect_all(more, 0U, 4100 * UM, 0U, __LINE__);
    CHECK(mt_note_has(more.open, "The line of TP1.1 is 10.1 mm long. For 4.1 mm"), "its line");
    CHECK(mt_judge(more.starts)->measured.examined == 3U, "three lines");
    /* With only the test point on one line, its line is one of the two. */
    const Items two = items_of("S:R1.1 S:R1.2 V:TP1.1 V:U1.2");
    mt_expect(two.between, CP_OBL_FAIL, CP_OBL_SCALE, 0);
    CHECK(mt_place_near(two.between, mm(22.2, 27.0), 0), "the via");
    CHECK(mt_note_has(two.between, "1 object of other nets between the lines of TP1.1 and U1.2: "
                                   "a via of GND."), "the note of the via");
    mt_again();
    test_point(mm(20.0, 28.0));
    CHECK(mt_open(), "move the via");
    mt_expect(two.between, CP_OBL_PASS, 0, 0);
}

/* The shunt has its own small pads for the lines. */
static void test_four_pads(bool joined)
{
    const Pad resistor[] = {{"1", 20.0, 20.0, 2.0, 4.0, "SP"}, {"2", 26.0, 20.0, 2.0, 4.0, "SN"},
                            {"3", 20.0, 23.0, 1.0, 1.0, "SP"}, {"4", 26.0, 23.0, 1.0, 1.0, "SN"}};
    const Corner plus[] = {{20.0, 23.0}, {22.8, 23.0}, {22.8, 30.5}};
    const Corner minus[] = {{26.0, 23.0}, {23.2, 23.0}, {23.2, 30.5}};
    const Corner join[] = {{20.7, 23.0}, {20.7, 21.0}};
    part("R1", resistor, 4U);
    amplifier("SP", "SN");
    path("SP", "F.Cu", plus, 3U);
    path("SN", "F.Cu", minus, 3U);
    path("SP", "F.Cu", join, joined ? 2U : 0U);
}

static void test_own_pads(void)
{
    mt_board();
    test_four_pads(false);
    CHECK(mt_open(), "open a shunt with four pads");
    const Items items = items_of("S:R1.3 S:R1.4 V:U1.1 V:U1.2");
    /* From x = 20.5 to 22.8 mm. The large pads are not connected to these lines. */
    expect_all(items, 0U, 2300 * UM, 0U, __LINE__);
    mt_again();
    test_four_pads(true);
    CHECK(mt_open(), "join the large pad with the line");
    mt_expect(items.starts, CP_OBL_FAIL, CP_OBL_SCALE, 0);
    CHECK(mt_note_has(items.starts, "that goes to R1.1."), "the large pad");
}

/* ---- Vias and layers ----------------------------------------------------------------------- */

/* The line goes down in a via of the pad and comes up again near the pin. */
static void via_lines(CpBoardPoint via, bool both, double up)
{
    const double x = (double)via.x / 1e6;
    const Corner plus[] = {{x, 20.0}, {22.8, 20.0}, {22.8, 29.0}};
    const Corner end[] = {{22.8, 29.0}, {22.8, 30.5}};
    shunt();
    amplifier("SP", "SN");
    mt_via("v1", via, "SP");
    mt_via("v2", mm(22.8, 29.0), "SP");
    path("SP", "B.Cu", plus, 3U);
    path("SP", "F.Cu", end, 2U);
    if (both) {
        const Corner minus[] = {{26.0, 20.0}, {23.2, 20.0}, {23.2, 29.0}};
        const Corner last[] = {{up, 29.0}, {23.2, 30.5}};
        mt_via("v3", mm(26.0, 20.0), "SN");
        path("SN", "B.Cu", minus, 3U);
        mt_track("B.Cu", mm(23.2, 29.0), mm(up, 29.0), 200 * UM, "SN");
        mt_via("v4", mm(up, 29.0), "SN");
        path("SN", "F.Cu", last, 2U);
    } else {
        line_minus();
    }
}

static void test_vias(void)
{
    mt_board();
    via_lines(mm(20.5, 20.0), true, 23.7);
    CHECK(mt_open(), "open lines on the other side");
    const Items items = items_of(PINS);
    mt_expect(items.starts, CP_OBL_PASS, 0, 0);
    /* The via is completely in the pad, so the way starts in its middle: 2.3 mm for U1.1, and
     * 2.8 mm to x = 23.2 mm for U1.2. The two verticals on the bottom run together from y = 20 to
     * 29 mm. U1.2 also has 0.5 mm on the bottom, and a slope of 0.5 mm x 1.5 mm. It comes to the
     * side of its pin at x = 23.35 mm, after 70 % of 1.581139 mm. */
    mt_expect(items.open, CP_OBL_FAIL, 2800 * UM + 500 * UM + 1106797, 2);
    mt_expect(items.between, CP_OBL_PASS, 0, 0);
    mt_again();
    via_lines(mm(18.0, 20.0), true, 23.7);
    CHECK(mt_open(), "move the via to the load trace");
    mt_expect(items.starts, CP_OBL_FAIL, CP_OBL_SCALE, 0);
    mt_again();
    via_lines(mm(20.5, 20.0), false, 23.7);
    CHECK(mt_open(), "one line on the other side");
    /* U1.1 is alone up to y = 29 mm, and U1.2 is alone for 10.8 mm. */
    mt_expect(items.open, CP_OBL_FAIL, 11300 * UM, 2);
    mt_expect(items.between, CP_OBL_PASS, 0, 0);
    /* Near the end of the trace, the ring of the via touches its side: the way can go directly to
     * the via, and this step of 0.4 mm belongs to the error. */
    mt_again();
    via_lines(mm(20.5, 20.0), true, 23.6);
    CHECK(mt_open(), "a via that touches the side of the trace");
    const CpOblMeasurement *side = &mt_judge(items.open)->measured;
    const int64_t open = 2800 * UM + 400 * UM + 1034945;
    CHECK(side->has_value && side->low - side->error <= open && open <= side->low + side->error,
          "the step is a part of the error");
}

/* The via is completely in the pad of the shunt. The filled copper of the load also covers the pad,
 * but the line on the bottom starts on the pad. */
static void test_via_in_pad(void)
{
    mt_board();
    via_lines(mm(20.5, 20.0), true, 23.7);
    mt_plane("SP", "F.Cu", (CpBoardBox){mm(9.0, 17.0), mm(21.2, 23.0)}, NULL, 0U);
    CHECK(mt_open(), "open a via in the pad with filled copper around it");
    const uint32_t item = mt_obligation(CP_OBL_SENSE_OFF_PAD_STARTS, PINS, -1, 0);
    mt_expect(item, CP_OBL_PASS, 0, 0);
    mt_again();
    via_lines(mm(21.1, 20.0), true, 23.7);
    mt_plane("SP", "F.Cu", (CpBoardBox){mm(9.0, 17.0), mm(21.2, 23.0)}, NULL, 0U);
    CHECK(mt_open(), "move the via to the edge of the pad");
    mt_expect(item, CP_OBL_FAIL, CP_OBL_SCALE, 0);
}

/* A zone with two filled areas on the top, and each area has its own copper. */
static void two_areas(const char *net, CpBoardBox one, CpBoardBox two)
{
    const CpBoardBox *const boxes[2] = {&one, &two};
    mt_add("(zone (net \"%s\") (layer \"F.Cu\") (uuid areas) (hatch edge 0.5) (connect_pads"
           " (clearance 0.2)) (min_thickness 0.2) (fill yes (thermal_gap 0.3)"
           " (thermal_bridge_width 0.3)) (polygon (pts (xy 5 5) (xy 90 5) (xy 90 70)"
           " (xy 5 70)))", net);
    for (size_t i = 0U; i < 2U; ++i) {
        const double x[2] = {(double)boxes[i]->min.x / 1e6, (double)boxes[i]->max.x / 1e6};
        const double y[2] = {(double)boxes[i]->min.y / 1e6, (double)boxes[i]->max.y / 1e6};
        mt_add(" (filled_polygon (layer \"F.Cu\") (pts (xy %.6f %.6f) (xy %.6f %.6f)"
               " (xy %.6f %.6f) (xy %.6f %.6f)))", x[0], y[0], x[1], y[0], x[1], y[1], x[0], y[1]);
    }
    mt_add(")\n");
}

static void test_two_areas(void)
{
    const CpBoardBox load = {mm(9.0, 17.0), mm(22.0, 23.0)};
    const CpBoardBox far = {mm(50.0, 50.0), mm(55.0, 55.0)};
    mt_board();
    for (int i = 0; i < 2; ++i) {
        mt_again();
        shunt();
        amplifier("SP", "SN");
        good_lines();
        two_areas("SP", i == 0 ? far : load, i == 0 ? load : far);
        CHECK(mt_open(), "open a zone with two areas");
        const uint32_t item = mt_obligation(CP_OBL_SENSE_OFF_PAD_STARTS, PINS, -1, 0);
        mt_expect(item, CP_OBL_FAIL, CP_OBL_SCALE, 0);
    }
}

/* Filled copper on the top touches the line. A via goes from it to two inner planes, and only the
 * second one has a via to the pad of another part. */
static void test_deep_copper(void)
{
    const Pad pad[] = {{"1", 42.0, 40.0, 1.0, 1.0, "SP"}};
    const Corner far[] = {{40.0, 40.0}, {42.0, 40.0}};
    mt_board();
    shunt();
    amplifier("SP", "SN");
    const Corner plus[] = {{20.5, 20.0}, {22.8, 20.0}, {22.8, 30.5}};
    path("SP", "F.Cu", plus, 3U);
    line_minus();
    part("C9", pad, 1U);
    path("SP", "F.Cu", far, 2U);
    mt_via("v1", mm(18.0, 26.0), "SP");
    mt_via("v2", mm(40.0, 40.0), "SP");
    mt_plane("SP", "In1.Cu", (CpBoardBox){mm(16.0, 25.0), mm(20.0, 28.0)}, NULL, 0U);
    mt_plane("SP", "In2.Cu", (CpBoardBox){mm(16.0, 25.0), mm(45.0, 45.0)}, NULL, 0U);
    mt_plane("SP", "F.Cu", (CpBoardBox){mm(17.0, 25.0), mm(22.75, 28.0)}, NULL, 0U);
    CHECK(mt_open(), "open copper on three layers");
    const uint32_t item = mt_obligation(CP_OBL_SENSE_OFF_PAD_STARTS, PINS, -1, 0);
    mt_expect(item, CP_OBL_FAIL, CP_OBL_SCALE, 0);
    CHECK(mt_note_has(item, "that goes to C9.1."), "the pad behind the second plane");
}

/* Filled copper on the line touches a trace that goes on to two other areas. The first one ends
 * there, and a pad is in the second one. */
static void test_two_branches(void)
{
    const Pad pad[] = {{"1", 10.0, 40.0, 1.0, 1.0, "SP"}};
    mt_board();
    mt_track("F.Cu", mm(22.0, 26.0), mm(10.0, 26.0), 200 * UM, "SP");
    shunt();
    amplifier("SP", "SN");
    good_lines();
    part("C9", pad, 1U);
    mt_plane("SP", "F.Cu", (CpBoardBox){mm(17.0, 25.0), mm(19.0, 27.0)}, NULL, 0U);
    mt_plane("SP", "F.Cu", (CpBoardBox){mm(9.0, 25.0), mm(12.0, 45.0)}, NULL, 0U);
    mt_plane("SP", "F.Cu", (CpBoardBox){mm(21.5, 25.0), mm(22.75, 28.0)}, NULL, 0U);
    CHECK(mt_open(), "open a trace with two branches");
    const uint32_t item = mt_obligation(CP_OBL_SENSE_OFF_PAD_STARTS, PINS, -1, 0);
    mt_expect(item, CP_OBL_FAIL, CP_OBL_SCALE, 0);
    CHECK(mt_note_has(item, "that goes to C9.1."), "the pad in the second area");
}

/* ---- Two ways ------------------------------------------------------------------------------ */

/* R1 has two pads for each net, and its own copper connects them. The minus line is short. */
static void two_pads_each(double y)
{
    const Pad resistor[] = {{"1", 20.0, 20.0, 2.0, 4.0, "SP"}, {"2", 26.0, 20.0, 2.0, 4.0, "SN"},
                            {"3", 20.0, 32.0, 1.0, 1.0, "SP"}, {"4", 26.0, y, 1.0, 1.0, "SN"}};
    const Corner minus[] = {{26.0, y}, {23.2, y}, {23.2, 30.5}};
    part("R1", resistor, 4U);
    amplifier("SP", "SN");
    path("SN", "F.Cu", minus, 3U);
}

static void test_ways(void)
{
    const char *objects = "S:R1.1 S:R1.3 S:R1.4 V:U1.1 V:U1.2";
    const Corner both[] = {{20.0, 20.0}, {20.0, 32.0}};
    const Corner stub[] = {{20.0, 28.0}, {22.8, 28.0}, {22.8, 30.5}};
    mt_board();
    two_pads_each(28.0);
    path("SP", "F.Cu", both, 2U);
    path("SP", "F.Cu", stub, 3U);
    CHECK(mt_open(), "open a trace between two pads of the resistor");
    const uint32_t open = mt_obligation(CP_OBL_SENSE_UNPAIRED_LENGTH, objects, -1, 2 * MM);
    /* 2.8 mm to the trace, and 3.5 mm to the small pad. The large pad is 6 mm away. */
    mt_expect(open, CP_OBL_FAIL, 6300 * UM, 2);
    /* The first way comes to a trace of the pad after 3.8 mm, and this trace has 7 mm. The second
     * way comes later to a trace of the pad, but this trace has only 1 mm. */
    const Corner first[] = {{20.0, 20.0}, {20.0, 29.0}, {22.8, 29.0}, {22.8, 30.5}};
    const Corner second[] = {{22.8, 29.0}, {22.0, 21.0}, {20.0, 21.0}};
    mt_again();
    two_pads_each(29.0);
    path("SP", "F.Cu", first, 4U);
    path("SP", "F.Cu", second, 3U);
    CHECK(mt_open(), "open two ways to the pad");
    mt_expect(open, CP_OBL_FAIL, 8039900 + 1 * MM, 2);
}

/* ---- The limit for the gap ----------------------------------------------------------------- */

static void wide_lines(int32_t gap, const char *layer, int32_t width)
{
    const double x = 22.8 + 0.2 + (double)gap / 1e6;
    const Pad pins[] = {{"1", 22.8, 30.5, 0.3, 1.0, "SP"}, {"2", x, 30.5, 0.3, 1.0, "SN"}};
    const Corner plus[] = {{20.0, 20.0}, {22.8, 20.0}, {22.8, 25.0}};
    const Corner minus[] = {{26.0, 20.0}, {x, 20.0}, {x, 30.5}};
    shunt();
    part("U1", pins, 2U);
    path("SP", "F.Cu", plus, 3U);
    mt_track("F.Cu", mm(22.8, 25.0), mm(22.8, 26.0), width, "SP");
    mt_track("F.Cu", mm(22.8, 26.0), mm(22.8, 30.5), 200 * UM, "SP");
    path("SN", layer, minus, 3U);
}

static void test_gap(void)
{
    mt_board();
    wide_lines(600 * UM, "F.Cu", 200 * UM);
    CHECK(mt_open(), "open a gap of 3 times the width");
    const Items items = items_of(PINS);
    mt_expect(items.open, CP_OBL_PASS, 1800 * UM, 2);
    mt_again();
    wide_lines(601 * UM, "F.Cu", 200 * UM);
    CHECK(mt_open(), "a wider gap");
    mt_expect(items.open, CP_OBL_FAIL, 11800 * UM, 2);
    /* A wider trace permits a wider gap. */
    mt_again();
    wide_lines(601 * UM, "F.Cu", 250 * UM);
    CHECK(mt_open(), "a wide part on the line");
    mt_expect(items.open, CP_OBL_FAIL, 10800 * UM, 2);
    mt_again();
    wide_lines(700 * UM, "F.Cu", 250 * UM);
    CHECK(mt_open(), "three times the width of the wider line");
    mt_expect(items.open, CP_OBL_FAIL, 10800 * UM, 2);
}

/* The distance of the middle lines grows from 0.75 to 0.85 mm. The gap is 0.6 mm where the
 * distance at a right angle to the other line is 0.8 mm: 0.80004 mm to the side, at y = 25.004
 * mm. */
static void test_growing_gap(void)
{
    const Pad pins[] = {{"1", 22.8, 30.5, 0.3, 1.0, "SP"}, {"2", 23.65, 30.5, 0.3, 1.0, "SN"}};
    const Corner plus[] = {{20.0, 20.0}, {22.8, 20.0}, {22.8, 30.5}};
    const Corner minus[] = {{26.0, 20.0}, {23.55, 20.0}, {23.65, 30.0}};
    mt_board();
    shunt();
    part("U1", pins, 2U);
    path("SP", "F.Cu", plus, 3U);
    path("SN", "F.Cu", minus, 3U);
    CHECK(mt_open(), "open a gap that grows");
    const uint32_t open = mt_obligation(CP_OBL_SENSE_UNPAIRED_LENGTH, PINS, -1, 2 * MM);
    mt_expect(open, CP_OBL_FAIL, 6796 * UM, 1 * UM);
    CHECK(mt_place_near(open, mm(22.8, 27.502), 1 * UM), "the part with the wide gap");
}

/* ---- Objects between the lines ------------------------------------------------------------- */

/* The lines are at x = 22 and 25 mm. */
static void apart(void)
{
    const Pad pins[] = {{"1", 22.0, 30.5, 0.3, 1.0, "SP"}, {"2", 25.0, 30.5, 0.3, 1.0, "SN"},
                        {"3", 23.5, 30.5, 0.3, 1.0, "OUT"}};
    const Corner plus[] = {{20.0, 20.0}, {22.0, 20.0}, {22.0, 30.5}};
    const Corner minus[] = {{26.0, 20.0}, {25.0, 20.0}, {25.0, 30.5}};
    shunt();
    part("U1", pins, 3U);
    path("SP", "F.Cu", plus, 3U);
    path("SN", "F.Cu", minus, 3U);
}

static void test_between(void)
{
    const Pad five[] = {{"1", 23.5, 22.0, 0.5, 0.5, "VDD"}, {"2", 23.5, 23.0, 0.5, 0.5, "GND"}};
    const Corner clock[] = {{23.0, 24.0}, {24.0, 24.0}, {24.0, 25.0}};
    const CpBoardBox area = {mm(22.5, 26.0), mm(24.5, 27.0)};
    const CpBoardBox below = {mm(22.5, 26.0), mm(24.5, 27.0)};
    const CpBoardBox outside = {mm(26.0, 26.0), mm(28.0, 27.0)};
    mt_board();
    apart();
    CHECK(mt_open(), "open two lines with a space");
    const Items items = items_of(PINS);
    /* The pin U1.3 is between the two pins, and not between the lines. */
    mt_expect(items.between, CP_OBL_PASS, 0, 0);
    mt_again();
    apart();
    part("C5", five, 2U);
    path("CLK", "F.Cu", clock, 3U);
    mt_plane("GND", "F.Cu", area, NULL, 0U);
    mt_plane("GND", "B.Cu", below, NULL, 0U);
    mt_plane("GND", "F.Cu", outside, NULL, 0U);
    mt_via("v1", mm(23.5, 28.0), "GND");
    mt_via("v2", mm(23.5, 29.0), "SN");
    mt_via("v3", mm(26.0, 28.0), "GND");
    mt_track("B.Cu", mm(20.0, 25.0), mm(28.0, 25.0), 200 * UM, "BUS");
    mt_add("(segment (start 23 29.5) (end 24 29.5) (width 0.2) (layer \"F.Cu\") (uuid free))\n");
    CHECK(mt_open(), "put objects between the lines");
    /* Two pads, one trace, one filled area and one via. */
    mt_expect(items.between, CP_OBL_FAIL, 5 * CP_OBL_SCALE, 0);
    CHECK(mt_judge(items.between)->measured.place_count == 5U, "five places");
    CHECK(mt_note_has(items.between, "5 objects of other nets between the lines of U1.1 and U1.2: "
                                     "C5.1, C5.2, a track of CLK, a via of GND and more."),
          "the note of the objects");
}

/* A trace that goes between the lines at an end, or through both ends. */
static void test_through(void)
{
    mt_board();
    apart();
    mt_track("F.Cu", mm(23.0, 17.0), mm(23.0, 32.0), 200 * UM, "CLK");
    CHECK(mt_open(), "a trace goes through both ends");
    const Items items = items_of(PINS);
    mt_expect(items.between, CP_OBL_FAIL, CP_OBL_SCALE, 0);
    mt_again();
    apart();
    mt_track("F.Cu", mm(23.0, 17.0), mm(23.0, 19.9), 200 * UM, "CLK");
    CHECK(mt_open(), "a trace ends before the lines");
    mt_expect(items.between, CP_OBL_PASS, 0, 0);
    mt_again();
    apart();
    mt_plane("GND", "F.Cu", (CpBoardBox){mm(22.5, 17.0), mm(24.5, 21.0)}, NULL, 0U);
    CHECK(mt_open(), "an area comes in at one end");
    mt_expect(items.between, CP_OBL_FAIL, CP_OBL_SCALE, 0);
}

/* A trace of another net ends at the short line between the two pins. */
static void test_edge_of_area(void)
{
    static const struct {
        double end;
        uint32_t count;
    } cases[] = {{30.0, 0U}, {29.999, 0U}, {29.99, 1U}};
    mt_board();
    for (size_t i = 0U; i < 3U; ++i) {
        mt_again();
        apart();
        mt_track("F.Cu", mm(23.5, 33.0), mm(23.5, cases[i].end), 200 * UM, "CLK");
        CHECK(mt_open(), "a trace that comes to the end of the lines");
        const uint32_t item = mt_obligation(CP_OBL_SENSE_PARTS_BETWEEN, PINS, -1, 0);
        CHECK(mt_judge(item)->measured.low == (int64_t)cases[i].count * CP_OBL_SCALE,
              "only a trace that comes in");
    }
}

/* Each filled area of a zone is an object. */
static void test_two_areas_between(void)
{
    mt_board();
    apart();
    two_areas("GND", (CpBoardBox){mm(22.5, 22.0), mm(24.5, 23.0)},
              (CpBoardBox){mm(22.5, 26.0), mm(24.5, 27.0)});
    CHECK(mt_open(), "open a zone with two areas between the lines");
    const uint32_t item = mt_obligation(CP_OBL_SENSE_PARTS_BETWEEN, PINS, -1, 0);
    mt_expect(item, CP_OBL_FAIL, 2 * CP_OBL_SCALE, 0);
}

/* One line changes to the bottom in the middle. There, no layer has both lines. */
static void test_half_on_layer(void)
{
    const Pad pins[] = {{"1", 22.0, 30.5, 0.3, 1.0, "SP"}, {"2", 25.0, 30.5, 0.3, 1.0, "SN"}};
    const Corner plus[] = {{20.0, 20.0}, {22.0, 20.0}, {22.0, 30.5}};
    const Corner minus[] = {{26.0, 20.0}, {25.0, 20.0}, {25.0, 25.0}};
    const Corner below[] = {{25.0, 25.0}, {25.0, 29.5}};
    const Corner last[] = {{25.0, 29.5}, {25.0, 30.5}};
    mt_board();
    for (int i = 0; i < 2; ++i) {
        mt_again();
        shunt();
        part("U1", pins, 2U);
        path("SP", i == 0 ? "F.Cu" : "B.Cu", plus, 3U);
        path("SN", "F.Cu", minus, 3U);
        mt_via("n1", mm(25.0, 25.0), "SN");
        path("SN", "B.Cu", below, 2U);
        mt_via("n2", mm(25.0, 29.5), "SN");
        path("SN", "F.Cu", last, 2U);
        if (i == 1) {
            mt_via("p1", mm(20.5, 20.0), "SP");
            mt_via("p2", mm(22.0, 30.4), "SP");
        }
        mt_track("F.Cu", mm(23.0, 22.0), mm(24.0, 22.0), 200 * UM, "TOP1");
        mt_track("F.Cu", mm(23.0, 27.0), mm(24.0, 27.0), 200 * UM, "TOP2");
        mt_track("B.Cu", mm(23.0, 22.0), mm(24.0, 22.0), 200 * UM, "LOW1");
        mt_track("B.Cu", mm(23.0, 27.0), mm(24.0, 27.0), 200 * UM, "LOW2");
        CHECK(mt_open(), "a line with a part on the bottom");
        const uint32_t item = mt_obligation(CP_OBL_SENSE_PARTS_BETWEEN, PINS, -1, 0);
        mt_expect(item, CP_OBL_FAIL, CP_OBL_SCALE, 0);
        CHECK(mt_note_has(item, i == 0 ? "a track of TOP1." : "a track of LOW2."), "the trace");
    }
}

/* A drawing with a net is copper of this net. */
static void drawing(const char *net)
{
    mt_add("(gr_rect (start 23 24) (end 24 25) (stroke (width 0.1) (type solid)) (fill yes)"
           " (layer \"F.Cu\") (net \"%s\") (uuid draw))\n", net);
}

static void test_drawing(void)
{
    mt_board();
    apart();
    drawing("GND");
    CHECK(mt_open(), "a drawing between the lines");
    const Items items = items_of(PINS);
    mt_expect(items.between, CP_OBL_FAIL, CP_OBL_SCALE, 0);
    /* The drawing with the net of the line touches it, and nothing else. */
    mt_again();
    apart();
    drawing("SP");
    mt_track("F.Cu", mm(22.0, 24.5), mm(23.5, 24.5), 200 * UM, "SP");
    CHECK(mt_open(), "a drawing on the line");
    mt_expect(items.between, CP_OBL_PASS, 0, 0);
    mt_expect(items.starts, CP_OBL_PASS, 0, 0);
    mt_expect(items.open, CP_OBL_FAIL, 11 * MM, 2);
}

/* An object counts only where both lines are on its layer. */
static void test_layers(void)
{
    mt_board();
    wide_lines(600 * UM, "B.Cu", 200 * UM);
    mt_via("v1", mm(26.0, 20.0), "SN");
    mt_via("v2", mm(23.6, 30.4), "SN");
    CHECK(mt_open(), "lines on two layers");
    const Items items = items_of(PINS);
    /* To the middle of the via in the pad: 26 - 23.6 mm. Then 10.4 mm to the other via. */
    mt_expect(items.open, CP_OBL_FAIL, 12800 * UM, 2);
    mt_expect_reason(items.between, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NOTHING_EXAMINED);
    CHECK(mt_note_has(items.between, "The two lines have no trace on the same layer."), "the note");
}

/* ---- What cannot be measured --------------------------------------------------------------- */

static void test_not_connected(void)
{
    const Corner plus[] = {{20.0, 20.0}, {22.8, 20.0}, {22.8, 25.0}};
    mt_board();
    shunt();
    amplifier("SP", "SN");
    line_minus();
    path("SP", "F.Cu", plus, 3U);
    CHECK(mt_open(), "open a line that ends in the middle");
    const Items items = items_of(PINS);
    CHECK(mt_judge(items.starts)->state == CP_OBL_NOT_CHECKED, "one line is measured");
    CHECK(mt_judge(items.starts)->measured.examined == 1U
              && mt_judge(items.starts)->measured.skipped == 1U, "one line of two");
    CHECK(mt_note_has(items.starts, "The copper of SP does not connect the line of U1.1 to the "
                                    "pad of the resistor."), "the note of the open line");
    CHECK(!mt_judge(items.open)->measured.has_value, "no length");
    CHECK(!mt_judge(items.between)->measured.has_value, "no objects");
    mt_again();
    shunt();
    amplifier("SP", "SN");
    good_lines();
    CHECK(mt_open(), "complete the line");
    expect_all(items, 0U, 1800 * UM, 0U, __LINE__);
}

/* The pin has one resistor to its end of the shunt. If another one goes to the other end, nobody can say which copper is
 * the line. A way with more resistors to the other end is no line, and a pad without a net leads to no copper. */
static void test_ways_to_both_ends(void)
{
    const Pad line[] = {{"1", 22.8, 23.6, 0.4, 0.4, "SP"}, {"2", 22.8, 24.4, 0.4, 0.4, "SF"}};
    const Pad other[] = {{"1", 21.0, 26.0, 0.4, 0.4, "SF"}, {"2", 28.0, 26.0, 0.4, 0.4, "SN"}};
    const Pad first[] = {{"1", 21.0, 26.0, 0.4, 0.4, "SF"}, {"2", 20.0, 26.0, 0.4, 0.4, "MID"}};
    const Pad last[] = {{"1", 20.0, 28.0, 0.4, 0.4, "MID"}, {"2", 28.0, 26.0, 0.4, 0.4, "SN"}};
    const Pad open[] = {{"1", 21.0, 29.0, 0.4, 0.4, "SF"}, {"2", 20.0, 29.0, 0.4, 0.4, ""}};
    const Corner plus[] = {{20.0, 20.0}, {22.8, 20.0}, {22.8, 23.6}};
    const Corner filtered[] = {{22.8, 24.4}, {22.8, 30.5}};
    const Corner side[] = {{26.0, 20.0}, {28.0, 26.0}};
    mt_board();
    for (int i = 0; i < 2; ++i) {
        const bool both = (bool)(i == 0);
        mt_again();
        shunt();
        amplifier("SF", "SN");
        part("R10", line, 2U);
        part("R11", both ? other : first, 2U);
        if (!both) {
            part("R12", last, 2U);
            part("R13", open, 2U);
        }
        path("SP", "F.Cu", plus, 3U);
        path("SF", "F.Cu", filtered, 2U);
        path("SN", "F.Cu", side, 2U);
        line_minus();
        CHECK(mt_open(), "resistors to both ends of the shunt");
        const uint32_t item = mt_obligation(CP_OBL_SENSE_OFF_PAD_STARTS, PINS, -1, 0);
        CHECK(mt_judge(item)->state == (both ? CP_OBL_NOT_CHECKED : CP_OBL_PASS), "one way or two ways");
        CHECK(!both || mt_note_has(item, "is not the only way through resistors"), "the note");
    }
}

/* Without its trace, nobody knows where the load current of J1.1 joins the net: on the pad or on the line. */
static void test_load_without_trace(void)
{
    static const CpOblState states[3] = {CP_OBL_NOT_CHECKED, CP_OBL_PASS, CP_OBL_FAIL};
    const Pad resistor[] = {{"1", 20.0, 20.0, 2.0, 4.0, "SP"}, {"2", 26.0, 20.0, 2.0, 4.0, "SN"}};
    const Pad load[] = {{"1", 20.0, 40.0, 2.0, 2.0, "SP"}};
    mt_board();
    for (int i = 0; i < 3; ++i) {
        mt_again();
        part("R1", resistor, 2U);
        part("J1", load, 1U);
        amplifier("SP", "SN");
        good_lines();
        if (i > 0) {
            mt_track("F.Cu", mm(i == 1 ? 20.0 : 22.8, 24.0), mm(20.0, 40.0), 200 * UM, "SP");
        }
        if (i == 1) {
            mt_track("F.Cu", mm(20.0, 20.0), mm(20.0, 24.0), 200 * UM, "SP");
        }
        CHECK(mt_open(), "a load with and without its trace");
        const uint32_t item = mt_obligation(CP_OBL_SENSE_OFF_PAD_STARTS, PINS, -1, 0);
        CHECK(mt_judge(item)->state == states[i], "the start of the line");
        CHECK(i != 0 || mt_note_has(item, "SP is not completely routed."), "the note");
    }
}

/* The pad of a test point is near the pad of the shunt: 10 um with a trace between them, or
 * without a gap and without a trace. */
static void test_beside_pad(bool touches)
{
    const Pad pad[] = {{"1", 20.0, touches ? 17.5 : 17.49, 1.0, 1.0, "SP"}};
    mt_board();
    shunt();
    amplifier("REF", "SN");
    line_minus();
    part("TP1", pad, 1U);
    if (!touches) {
        mt_track("F.Cu", mm(20.0, 17.49), mm(20.0, 20.0), 200 * UM, "SP");
    }
    CHECK(mt_open(), "open two pads beside each other");
    const Items items = items_of("S:R1.1 S:R1.2 V:TP1.1 V:U1.2");
    mt_expect(items.starts, CP_OBL_PASS, 0, 0);
    mt_expect(items.open, CP_OBL_FAIL, 11800 * UM, 2);
}

/* The trace goes past the corner of the pin with a distance of 0.06 mm. Its copper then touches the
 * pin, so the line ends there. The error has two times this step. */
static void test_near_pad(void)
{
    const Pad pins[] = {{"1", 23.36, 30.5, 1.0, 1.0, "SP"}, {"2", 25.0, 30.5, 0.3, 1.0, "SN"}};
    const Corner plus[] = {{20.0, 20.0}, {22.8, 20.0}, {22.8, 30.2}, {23.1, 30.5}};
    const Corner minus[] = {{26.0, 20.0}, {25.0, 20.0}, {25.0, 30.5}};
    mt_board();
    shunt();
    part("U1", pins, 2U);
    path("SP", "F.Cu", plus, 4U);
    path("SN", "F.Cu", minus, 3U);
    CHECK(mt_open(), "open a trace that goes past the pin");
    const uint32_t open = mt_obligation(CP_OBL_SENSE_UNPAIRED_LENGTH, PINS, -1, 2 * MM);
    mt_expect(open, CP_OBL_FAIL, 12 * MM, 2);
    /* Along the middle lines, 0.06 mm to the right are 0.084853 mm. */
    const int64_t error = mt_judge(open)->measured.error;
    CHECK(error > 84853 && error < 125 * UM, "the step is a part of the error");
}

/* Each of the pins has its own line to the pad. */
static void test_many_pins(void)
{
    Pad pads[16];
    char numbers[16][4];
    char objects[256] = "S:R1.1 S:R1.2 V:U1.2";
    size_t len = strlen(objects);
    mt_board();
    shunt();
    amplifier("SP", "SN");
    good_lines();
    for (size_t i = 0U; i < 16U; ++i) {
        const Pad pad = {numbers[i], 40.0 + (double)i, 60.0, 0.5, 0.5, "SP"};
        (void)snprintf(numbers[i], sizeof numbers[i], "%u", (unsigned)i + 1U);
        pads[i] = pad;
        len += (size_t)snprintf(objects + len, sizeof objects - len, " V:X1.%s", numbers[i]);
    }
    part("X1", pads, 16U);
    CHECK(mt_open(), "open many pins");
    const Items items = items_of(objects);
    CHECK(mt_judge(items.starts)->state == CP_OBL_NOT_CHECKED
              && mt_note_has(items.starts, "There are too many pins for this check."), "17 pins");
}

static void test_objects(void)
{
    const Pad other_pad[] = {{"1", 60.0, 60.0, 1.0, 1.0, "OUT"}};
    mt_board();
    shunt();
    amplifier("SP", "SN");
    good_lines();
    part("TP9", other_pad, 1U);
    CHECK(mt_open(), "open the good lines");
    const Items one = items_of("S:R1.1 V:U1.1");
    mt_expect(one.starts, CP_OBL_PASS, 0, 0);
    CHECK(mt_judge(one.open)->state == CP_OBL_NOT_CHECKED
              && mt_judge(one.between)->state == CP_OBL_NOT_CHECKED, "one line");
    CHECK(mt_note_has(one.open, "The check needs two sense lines. All pins are on the line of SP."),
          "the note of one line");
    const Items nets = items_of("S:R1.1 S:R1.2 V:=SP");
    CHECK(mt_judge(nets.starts)->state == CP_OBL_NOT_CHECKED
              && mt_note_has(nets.starts, "The check needs the pins that measure."), "a net");
    const Items other = items_of(PINS " V:U1.3");
    CHECK(mt_judge(other.starts)->state == CP_OBL_NOT_CHECKED
              && mt_note_has(other.starts, "U1.3 has no line to a pad of the sense resistor in the "
                                           "netlist."), "a pin of another net");
    const Items three = items_of("S:R1.1 S:R1.2 S:U1.3 V:U1.1 V:U1.2 V:TP9.1");
    CHECK(mt_note_has(three.open, "The pins are on more than two nets of the resistor."),
          "three lines");
    /* The other end of the shunt has no role, so the line does not go through the shunt. */
    const Items through = items_of("S:R1.1 V:U1.1 V:U1.2");
    CHECK(mt_note_has(through.starts, "U1.2 has no line"), "not through the shunt");
    mt_again();
    amplifier("SP", "SN");
    good_lines();
    CHECK(mt_open(), "remove the shunt");
    CHECK(mt_judge(one.starts)->state == CP_OBL_NOT_CHECKED, "no shunt");
}

void test_measure_sense(void)
{
    test_good();
    test_load_start();
    test_planes();
    test_inner_plane();
    test_arcs();
    test_arcs_in_pads();
    test_via_behind_arc();
    test_filter();
    test_branch();
    test_large_net();
    test_parallel_resistor();
    test_test_point();
    test_own_pads();
    test_vias();
    test_via_in_pad();
    test_two_areas();
    test_deep_copper();
    test_two_branches();
    test_ways();
    test_gap();
    test_growing_gap();
    test_between();
    test_through();
    test_edge_of_area();
    test_two_areas_between();
    test_half_on_layer();
    test_drawing();
    test_layers();
    test_beside_pad(false);
    test_beside_pad(true);
    test_near_pad();
    test_many_pins();
    test_not_connected();
    test_load_without_trace();
    test_ways_to_both_ends();
    test_objects();
}
