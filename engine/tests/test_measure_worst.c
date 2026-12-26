#include <math.h>
#include <stdio.h>
#include <string.h>
#include "measure_all.h"

/* The worst value of several objects.
 *
 * One more object never makes the answer better. So the limits of the true value for two objects
 * together contain the limit of each one alone on its bad side, and two objects never pass if one of
 * them does not. The first test compares each two of the listed objects for each rule that can have
 * several of them. The next tests are boards on which the areas and widths are known. */

enum {
    LIST_MAX = 16,
    TEXT = 512,
    NAME = 32
};

/* ---- Two objects and each one alone ------------------------------------------------------------ */

typedef struct {
    CpOblRuleId first;
    CpOblRuleId last;
    const char *others; /* The objects that are always there. */
    char role;
    const char *list;
} Row;

#define NETS "=CLK =FB =SW =DP =VBUS =VOUT =OUT =OPTO =VDD =ARC"

/* The rules that are not here compare all their objects with each other, such as a group of nets, a
 * pair, a loop or the two sides of an isolation, or they are for the complete board. */
static const Row rows[] = {
    {CP_OBL_DECOUPLING_PIN_DISTANCE, CP_OBL_DECOUPLING_LOOP_INDUCTANCE, "V:U1.1 R:=GND", 'S',
     "C1 C2 C3"},
    {CP_OBL_DECOUPLING_OWN_GROUND_VIA, CP_OBL_DECOUPLING_OWN_GROUND_VIA, "R:=GND", 'S',
     "C1 C2 C3 C4 C5 C6 C7"},
    {CP_OBL_DECOUPLING_THIN_CONNECTION, CP_OBL_DECOUPLING_THIN_CONNECTION, "", 'S',
     "C1 C2 C3 C4 C5 C6 C7"},
    {CP_OBL_SWITCHING_NODE_AREA, CP_OBL_SWITCHING_NODE_AREA, "", 'S', NETS},
    {CP_OBL_SWITCHING_FEEDBACK_DISTANCE, CP_OBL_SWITCHING_FEEDBACK_DISTANCE, "S:=FB R:=GND", 'A',
     "=SW L1 =VOUT C6 =CLK"},
    {CP_OBL_OSCILLATOR_CHIP_DISTANCE, CP_OBL_OSCILLATOR_OTHER_SIDE, "V:U1", 'S', "Y1 C4 C5"},
    {CP_OBL_OSCILLATOR_BOARD_EDGE_DISTANCE, CP_OBL_OSCILLATOR_BOARD_EDGE_DISTANCE,
     "S:Y1 S:=XI S:=XO R:=GND", 'S', "C4 C5 C1.2"},
    {CP_OBL_OSCILLATOR_CONNECTOR_DISTANCE, CP_OBL_OSCILLATOR_CONNECTOR_DISTANCE,
     "S:Y1 S:=XI S:=XO R:=GND", 'A', "J1 TP1 L1 U2"},
    {CP_OBL_OSCILLATOR_PLANE_EDGE_DISTANCE, CP_OBL_OSCILLATOR_PLANE_EDGE_DISTANCE,
     "S:Y1 S:=XI S:=XO R:=GND", 'S', "C4 C5"},
    {CP_OBL_OSCILLATOR_GROUND_GAPS, CP_OBL_OSCILLATOR_SIGNAL_DISTANCE,
     "S:Y1 S:=XI S:=XO R:=GND", 'S', "C4 C5"},
    {CP_OBL_IMPEDANCE_SINGLE, CP_OBL_IMPEDANCE_SINGLE, "R:=GND", 'S', "=CLK =FB =DP =DN =ARC"},
    {CP_OBL_IMPEDANCE_TRACE_WIDTH, CP_OBL_RETURN_GROUND_VIA_DISTANCE, "R:=GND", 'S', NETS},
    {CP_OBL_CRITICAL_CLOCK_EDGE_DISTANCE, CP_OBL_CRITICAL_LAYERS, "", 'S', NETS},
    /* A net of the obligation is no signal for the other one, so these are far from each other. */
    {CP_OBL_CRITICAL_SPACING, CP_OBL_CRITICAL_SPACING, "R:=GND", 'S', "=CLK =FB =ISO_OUT =VDD"},
    {CP_OBL_CRITICAL_GUARD_RING_GAPS, CP_OBL_CRITICAL_GUARD_RING_GAPS, "R:=GND", 'S',
     "=SENS =CLK =FB"},
    {CP_OBL_CURRENT_COPPER_WIDTH, CP_OBL_CURRENT_VIA_COUNT, "", 'S', NETS},
    {CP_OBL_CURRENT_DENSITY, CP_OBL_CURRENT_TEMPERATURE, "", 'S', NETS},
    {CP_OBL_HEAT_PAD_VIAS, CP_OBL_HEAT_PLANE_CONTACT, "", 'S', "U2.9 U2.2 J2.1 J2.2 C7.2 L1.2"},
    {CP_OBL_HEAT_COPPER_AREA, CP_OBL_HEAT_COPPER_AREA, "", 'S',
     "U2.9 U2.2 J2.1 J2.2 C7.2 L1.2 R3 X1.1 X1.2"},
    {CP_OBL_HEAT_SENSITIVE_DISTANCE, CP_OBL_HEAT_SENSITIVE_DISTANCE, "S:U2", 'A',
     "C6 C7 L1 X1 TP1"},
    {CP_OBL_HEAT_TEMPERATURE, CP_OBL_HEAT_TEMPERATURE, "", 'S', "U1 U2 R3"},
    {CP_OBL_PROTECTION_CONNECTOR_DISTANCE, CP_OBL_PROTECTION_TRACE_WIDTH, "V:J1.1 R:=GND", 'S',
     "D1.2 C6.1 C7.1 U2.1"},
    {CP_OBL_MECHANICS_LOCK_OFFSET, CP_OBL_MECHANICS_LOCK_OFFSET, "", 'S', "J1 J2 U1 TP1"},
    {CP_OBL_PROTECTION_GROUND_VIA_DISTANCE, CP_OBL_PROTECTION_GROUND_VIA_DISTANCE, "R:=GND", 'S',
     "D1.1 C1.2 C2.2 C6.2 R2.1"},
    {CP_OBL_MECHANICS_POLARITY, CP_OBL_MECHANICS_POLARITY, "", 'S', "D1 U1 U2 C3 TP1"},
    {CP_OBL_MECHANICS_TEST_ACCESS, CP_OBL_MECHANICS_TEST_ACCESS, "", 'S', NETS},
    {CP_OBL_GENERAL_TRACE_LENGTH, CP_OBL_GENERAL_VIA_COUNT, "", 'S', NETS},
    {CP_OBL_GENERAL_DISTANCE, CP_OBL_GENERAL_DISTANCE, "S:U2", 'A',
     "L1 R1 X1 =CLK =ARC TP2 C6.1"}};

static size_t split(const char *list, char names[LIST_MAX][NAME])
{
    size_t count = 0U;
    for (const char *at = list; *at != '\0' && count < (size_t)LIST_MAX; at += strspn(at, " ")) {
        const size_t len = strcspn(at, " ");
        (void)snprintf(names[count], (size_t)NAME, "%.*s", (int)len, at);
        count++;
        at += len;
    }
    return count;
}

/* The result with one or two of the objects. */
static CpOblResult measure(CpOblRuleId rule, const Row *row, const char *one, const char *two)
{
    char text[TEXT];
    (void)snprintf(text, sizeof text, "%s%s%c:%s", row->others, row->others[0] != '\0' ? " " : "",
                   row->role, one);
    if (two != NULL) {
        const size_t len = strlen(text);
        (void)snprintf(text + len, sizeof text - len, " %c:%s", row->role, two);
    }
    return *mt_judge_only(ma_add(ma_example(rule), text, MA_LIMIT_WIDE));
}

/* The limits of both do not hide the bad side of one alone. */
static bool contains(CpOblBound bound, const CpOblMeasurement *both, const CpOblMeasurement *one)
{
    const bool top = (bool)(both->high + both->error >= one->high + one->error);
    const bool bottom = (bool)(both->low - both->error <= one->low - one->error);
    if (!one->has_value || !both->has_value) {
        /* A value cannot go away without a reason. */
        return (bool)(!one->has_value || both->skipped > 0U || both->incomplete || both->absent);
    }
    return (bool)((bound == CP_OBL_BOUND_MIN || top) && (bound == CP_OBL_BOUND_MAX || bottom));
}

static void compare(CpOblRuleId rule, const Row *row, const char *one, const char *two)
{
    const CpOblResult both = measure(rule, row, one, two);
    const CpOblResult alone[2] = {measure(rule, row, one, NULL), measure(rule, row, two, NULL)};
    for (size_t i = 0U; i < 2U; ++i) {
        const bool good = contains(cp_obl_rule(rule)->bound, &both.measured, &alone[i].measured);
        const bool passed = (bool)(both.state == CP_OBL_PASS && alone[i].state != CP_OBL_PASS);
        if (!good || passed) {
            CHECK(false, cp_obl_rule(rule)->name);
            printf("     %s with %s and %s: %.6f..%.6f +- %.6f, but %s alone %.6f..%.6f +- %.6f\n",
                   cp_obl_rule(rule)->name, one, two, (double)both.measured.low / 1e6,
                   (double)both.measured.high / 1e6, (double)both.measured.error / 1e6,
                   i == 0U ? one : two, (double)alone[i].measured.low / 1e6,
                   (double)alone[i].measured.high / 1e6, (double)alone[i].measured.error / 1e6);
        }
    }
}

static void test_two_objects(void)
{
    static char names[LIST_MAX][NAME];
    const MaBoard board = {.layers = 4U, .features = MA_ARCS | MA_CUSTOM_PADS | MA_UNPLATED};
    size_t pairs = 0U;
    mt_board();
    ma_board(&board);
    CHECK(mt_open(), "the board of all rules");
    mt_measure_once();
    for (size_t i = 0U; i < sizeof rows / sizeof rows[0]; ++i) {
        const size_t count = split(rows[i].list, names);
        for (int id = (int)rows[i].first; id <= (int)rows[i].last; ++id) {
            for (size_t k = 0U; k < count * count; ++k) {
                if (k / count < k % count) {
                    compare((CpOblRuleId)id, &rows[i], names[k / count], names[k % count]);
                    pairs++;
                }
            }
        }
    }
    printf("     compared %zu pairs\n", pairs);
    CHECK(pairs > 500U, "the number of pairs");
}

/* ---- Boards with a known answer ------------------------------------------------------------- */

static CpBoardPoint at(double x, double y)
{
    const CpBoardPoint point = {(int32_t)(x * MM), (int32_t)(y * MM)};
    return point;
}

/* 10 mm x 14 mm of copper with two tips. Each tip is a triangle with a base of 3 mm and a height of
 * 6 mm, so it has 9 mm2. The pad is 3 mm wide. The shortest line from a corner of the base to the other
 * side of the tip is 3 mm * sin(atan(4)) = 2.91 mm, so only the 1.06 mm2 before this line certainly
 * count, and the area has 142.12 mm2 or more. */
static void area_with_tips(const char *layer, double x, double y)
{
    mt_add("(zone (net \"GND\") (layer \"%s\") (uuid tips%c) (hatch edge 0.5)\n"
           " (connect_pads yes (clearance 0.2)) (min_thickness 0.1)\n"
           " (fill yes (thermal_gap 0.3) (thermal_bridge_width 0.3))\n", layer, layer[2]);
    static const double corners[10][2] = {{0, 0}, {10, 0}, {10, 14}, {8, 14}, {6.5, 20},
                                          {5, 14}, {4, 14}, {2.5, 20}, {1, 14}, {0, 14}};
    for (int part = 0; part < 2; ++part) {
        mt_add(part == 0 ? " (polygon (pts" : " (filled_polygon (layer \"%s\") (pts", layer);
        for (size_t i = 0U; i < 10U; ++i) {
            mt_add(" (xy %.6f %.6f)", x + corners[i][0], y + corners[i][1]);
        }
        mt_add("))\n");
    }
    mt_add(")\n");
}

/* A chip with one thermal pad of 3 mm x 3 mm. */
static void chip(const char *name, CpBoardPoint place, const char *net)
{
    mt_add("(footprint \"T:QFN\" (layer \"F.Cu\") (uuid %s) (at %.6f %.6f)\n"
           "(property \"Reference\" \"%s\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"1\" smd rect (at 0 0) (size 3 3) (layers \"F.Cu\") (net \"%s\")"
           " (uuid %s_1)))\n", name, place.x / 1e6, place.y / 1e6, name, net, name);
}

static void expect(uint32_t item, CpOblState state, const char *label)
{
    if (mt_judge(item)->state != state) {
        CHECK(false, label);
        ma_print(item, label);
    }
}

/* U2 has the area with the tips, and U1 has 143.5 mm2 exactly. So with a minimum of 143 mm2, U2 has no
 * answer, and both together have none. */
static void test_areas(void)
{
    const int64_t least = 143 * (int64_t)CP_OBL_SCALE;
    mt_board();
    chip("U1", at(15, 15), "VDD");
    chip("U2", at(55, 17), "GND");
    mt_plane("VDD", "F.Cu", (CpBoardBox){at(10, 10), at(24.35, 20)}, NULL, 0U);
    area_with_tips("F.Cu", 50, 10);
    mt_plane("VDD", "In1.Cu", (CpBoardBox){at(10, 10), at(24.35, 20)}, NULL, 0U);
    area_with_tips("In1.Cu", 50, 10);
    mt_via("V1", at(15, 15), "VDD");
    mt_via("V2", at(55, 17), "GND");
    CHECK(mt_open(), "an area with tips");
    static const CpOblRuleId rules[2] = {CP_OBL_HEAT_COPPER_AREA, CP_OBL_HEAT_PLANE_CONTACT};
    for (size_t i = 0U; i < 2U; ++i) {
        expect(mt_obligation(rules[i], "S:U1", least, -1), CP_OBL_PASS, "143.5 mm2");
        const uint32_t tips = mt_obligation(rules[i], "S:U2", least, -1);
        expect(tips, CP_OBL_NOT_CHECKED, "142.1 mm2 or more");
        const uint32_t both = mt_obligation(rules[i], "S:U1 S:U2", least, -1);
        expect(both, CP_OBL_NOT_CHECKED, "both areas");
        const CpOblMeasurement *value = &mt_judge(both)->measured;
        CHECK(value->low - value->error <= 14212 * (int64_t)CP_OBL_SCALE / 100,
              "the lower limit has only the start of the tips");
    }
}

/* In1.Cu has the area with the tips, and four vias reach it. In2.Cu has 144.5 mm2, and one via reaches
 * it. It is not clear which area is larger, so the number is 1 or 4. */
static void test_number_of_vias(void)
{
    mt_board();
    chip("U2", at(55, 17), "GND");
    area_with_tips("In1.Cu", 50, 10);
    mt_plane("GND", "In2.Cu", (CpBoardBox){at(50, 10), at(64.45, 20)}, NULL, 0U);
    mt_via("V1", at(55, 17), "GND");
    for (int i = 0; i < 3; ++i) {
        mt_add("(via blind (at %d 16) (size 0.6) (drill 0.3) (layers \"F.Cu\" \"In1.Cu\")"
               " (net \"GND\") (uuid blind%d))\n", 54 + i, i);
    }
    CHECK(mt_open(), "two areas with other vias");
    expect(mt_obligation(CP_OBL_HEAT_PAD_VIAS, "S:U2", 3 * (int64_t)CP_OBL_SCALE, -1),
           CP_OBL_NOT_CHECKED, "one via or four");
    expect(mt_obligation(CP_OBL_HEAT_PAD_VIAS, "S:U2", 5 * (int64_t)CP_OBL_SCALE, -1),
           CP_OBL_FAIL, "never five vias");
}

/* Two round pads of 1 mm with 0.54 mm between their middles: the copper between them is as wide as
 * the line through the two points where the circles cross. The error there is several micrometres.
 * The track of VOUT is exactly as wide as the limit. */
static void test_widths(void)
{
    const double chord = 2.0 * sqrt(0.25 - 0.27 * 0.27);
    const int64_t least = (int64_t)llround(chord * 1000.0) * UM - UM;
    mt_board();
    for (int i = 0; i < 2; ++i) {
        mt_add("(footprint \"T:R\" (layer \"F.Cu\") (uuid J%d) (at %.6f 10)\n"
               "(property \"Reference\" \"J%d\" (at 0 0) (layer \"F.SilkS\"))\n"
               "(pad \"1\" smd circle (at 0 0) (size 1 1) (layers \"F.Cu\") (net \"VIN\")"
               " (uuid J%d_1)))\n", i + 1, 10.0 + 0.54 * i, i + 1, i + 1);
    }
    mt_two_pads("R1", "0", at(20, 20), 0, "", "VOUT");
    mt_two_pads("R2", "0", at(40, 20), 0, "VOUT", "");
    mt_track("F.Cu", at(20.8, 20), at(39.2, 20), (int32_t)least + 4, "VOUT");
    CHECK(mt_open(), "two round pads");
    const uint32_t vin = mt_obligation(CP_OBL_CURRENT_COPPER_WIDTH, "S:=VIN", least, -1);
    expect(vin, CP_OBL_NOT_CHECKED, "the width between the circles");
    const uint32_t vout = mt_obligation(CP_OBL_CURRENT_COPPER_WIDTH, "S:=VOUT", least, -1);
    expect(vout, CP_OBL_PASS, "the track");
    expect(mt_obligation(CP_OBL_CURRENT_COPPER_WIDTH, "S:=VIN S:=VOUT", least, -1),
           CP_OBL_NOT_CHECKED, "both nets");
}

/* The pad of C1 has a curve, so its distance has an error of 1 um. It is 0.5 um nearer than C2. */
static void test_distances(void)
{
    mt_board();
    mt_two_pads("U1", "Chip", at(20, 20), 0, "VDD", "GND");
    mt_two_pads("C2", "100n", at(20, 23.9), 0, "VDD", "GND");
    mt_add("(footprint \"T:C\" (layer \"F.Cu\") (uuid C1) (at 15.4005 20)\n"
           "(property \"Reference\" \"C1\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"1\" smd custom (at 0 0) (size 0.2 0.2) (layers \"F.Cu\") (net \"VDD\")\n"
           " (options (clearance outline) (anchor rect)) (primitives\n"
           " (gr_circle (center 0 0) (end 0.4 0) (width 0) (fill yes))) (uuid C1_1))\n"
           "(pad \"2\" smd rect (at -2 0) (size 0.8 0.8) (layers \"F.Cu\") (net \"GND\")"
           " (uuid C1_2)))\n");
    CHECK(mt_open(), "a pad with a curve");
    const CpOblRuleId rule = CP_OBL_DECOUPLING_PIN_DISTANCE;
    const int64_t most = 3 * MM + 10;
    expect(mt_obligation(rule, "S:C2 V:U1.1", -1, most), CP_OBL_PASS, "3 mm");
    expect(mt_obligation(rule, "S:C1 V:U1.1", -1, most), CP_OBL_NOT_CHECKED, "2.9995 mm +- 1 um");
    expect(mt_obligation(rule, "S:C1 S:C2 V:U1.1", -1, most), CP_OBL_NOT_CHECKED, "both");
}

void test_measure_worst(void)
{
    test_two_objects();
    test_areas();
    test_number_of_vias();
    test_widths();
    test_distances();
}
