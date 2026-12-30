#include <math.h>
#include <stdio.h>
#include "../src/geom_net.h"
#include "../src/measure_current.h"
#include "../src/measure_work.h"
#include "measure_truth.h"

/* The error of a value. A value with the error 0 is exact, so a limit that is equal to it decides. */

static CpBoardPoint at(double x, double y)
{
    const CpBoardPoint point = {(int32_t)lround(x * MM), (int32_t)lround(y * MM)};
    return point;
}

static void expect(uint32_t item, CpOblState state, const char *label)
{
    if (mt_judge(item)->state != state) {
        CHECK(false, label);
        ma_print(item, label);
    }
}

/* ---- Straight lines ------------------------------------------------------------------------- */

static double from_line(CpBoardPoint from, const CpBoardPoint line[2])
{
    const double x = (double)line[1].x - line[0].x;
    const double y = (double)line[1].y - line[0].y;
    const double left = (double)from.x - line[0].x;
    const double top = (double)from.y - line[0].y;
    const double part = fmin(1.0, fmax(0.0, (left * x + top * y) / (x * x + y * y)));
    return hypot(left - part * x, top - part * y);
}

/* The lines do not cross, so an end of one of them is nearest to the other one. */
static double between(const CpBoardPoint one[2], const CpBoardPoint two[2])
{
    return fmin(fmin(from_line(one[0], two), from_line(one[1], two)), fmin(from_line(two[0], one), from_line(two[1], one)));
}

/* Random lines, with one side along an axis or none. If the engine says that the distance is exact, the true distance is
 * that whole number of nanometres. A line that is a little slanted can be nearer or farther by less than 1 nm. */
static void test_slanted_lines(void)
{
    uint32_t seed = 4711U;
    unsigned exact = 0U;
    unsigned other = 0U;
    for (int i = 0; i < 20000; ++i) {
        const int32_t slant = tr_below(&seed, 2U) == 0U ? 0 : tr_from(&seed, -3000, 3000);
        const int32_t left = tr_from(&seed, -900, 900) * 1000 + tr_from(&seed, 0, 999);
        CpBoardPoint one[2] = {{0, 0}, {1000000, slant}};
        const CpBoardPoint two[2] = {{left, tr_from(&seed, 100000, 400000)},
                                     {left + tr_from(&seed, -500000, 500000), tr_from(&seed, 400001, 900000)}};
        const CpGeomShape shapes[2] = {{one, 2U, 50000, false}, {two, 2U, 50000, false}};
        CpGeomGap gap;
        CHECK(cp_geom_distance(&shapes[0], &shapes[1], &gap) == CP_GEOM_OK, "the distance of two lines");
        const double truth = between(one, two) - 100000.0;
        const bool good = cp_geom_exact(&shapes[0], &shapes[1], gap.distance);
        exact += good ? 1U : 0U;
        other += good ? 0U : 1U;
        if (good && fabs(truth - (double)gap.distance) > 0.002) {
            CHECK(false, "an exact distance");
            printf("     %d: the distance is %.4f nm, and the engine says %d nm\n", i, truth, (int)gap.distance);
            return;
        }
    }
    CHECK(exact > 1000U && other > 1000U, "both kinds of lines");
}

/* ---- Distances with a limit --------------------------------------------------------------------- */

/* The two sides of an isolation are pads. With straight edges, the distance is exact. */
static void test_clearance_of_pads(void)
{
    static const char *const kinds[2] = {"rect", "circle"};
    for (int i = 0; i < 2; ++i) {
        mt_board();
        mt_add("(footprint \"T:OPTO\" (layer \"F.Cu\") (uuid U3) (at 44 20)\n"
               "(property \"Reference\" \"U3\" (at 0 0) (layer \"F.Fab\"))\n"
               "(pad \"1\" smd %s (at -0.9 0) (size 1 1) (layers \"F.Cu\") (net \"GND\") (uuid U3_1))\n"
               "(pad \"2\" smd %s (at 0.9 0.1) (size 1 1) (layers \"F.Cu\") (net \"GND_ISO\") (uuid U3_2)))\n", kinds[i],
               kinds[i]);
        CHECK(mt_open(), "two pads of an isolation");
        const uint32_t item = mt_obligation(CP_OBL_ISOLATION_CLEARANCE, "S:U3 R:=GND R:=GND_ISO", i == 0 ? 800 * UM : 802776, -1);
        CHECK((mt_judge(item)->measured.error == 0) == (i == 0), "the error of the clearance");
        CHECK(i == 1 || mt_judge(item)->measured.low == 800 * UM, "the clearance of two rectangles");
        expect(item, i == 0 ? CP_OBL_PASS : CP_OBL_NOT_CHECKED, kinds[i]);
    }
}

/* Two rectangular pads are exactly 0.8 mm apart. Two round pads have the same distance at an angle, so their distance is not
 * exact. Each of the two pairs can be the nearest one, so the error is the larger one, for each order in the file. */
static void test_clearance_of_two_pairs(void)
{
    static const char *const pads[4] = {
        "(pad \"1\" smd rect (at -0.9 0) (size 1 1) (layers \"F.Cu\") (net \"GND\") (uuid U3_1))\n",
        "(pad \"2\" smd rect (at 0.9 0) (size 1 1) (layers \"F.Cu\") (net \"GND_ISO\") (uuid U3_2))\n",
        "(pad \"3\" smd circle (at -0.9 10) (size 1 1) (layers \"F.Cu\") (net \"GND\") (uuid U3_3))\n",
        "(pad \"4\" smd circle (at 0.18 11.44) (size 1 1) (layers \"F.Cu\") (net \"GND_ISO\") (uuid U3_4))\n"};
    for (int i = 0; i < 2; ++i) {
        mt_board();
        mt_add("(footprint \"T:OPTO\" (layer \"F.Cu\") (uuid U3) (at 44 20)\n"
               "(property \"Reference\" \"U3\" (at 0 0) (layer \"F.Fab\"))\n%s%s%s%s)\n", pads[2 * i], pads[2 * i + 1],
               pads[2 - 2 * i], pads[3 - 2 * i]);
        CHECK(mt_open(), "two pairs of pads of an isolation");
        const uint32_t item = mt_obligation(CP_OBL_ISOLATION_CLEARANCE, "S:U3 R:=GND R:=GND_ISO", 800 * UM, -1);
        CHECK(mt_judge(item)->measured.low == 800 * UM && mt_judge(item)->measured.error > 0, "the error of the other pair");
        expect(item, CP_OBL_NOT_CHECKED, "the distance of two pairs");
    }
}

/* The two ground vias are 5 mm from the layer change. One of them is beside it, and its distance is exact. The other one is
 * at an angle. Each of the two can be the nearest one, so the error is the larger one, for each order in the file. */
static void test_equal_vias(void)
{
    int64_t errors[3] = {0, 0, 0};
    for (int i = 0; i < 3; ++i) {
        const CpBoardBox full = {at(1, 1), at(99, 79)};
        const CpBoardBox hole = {at(49.5, 29.5), at(50.5, 30.5)};
        mt_board();
        mt_two_pads("R1", "10k", at(20, 30), 0, "GND", "SIG");
        mt_track("F.Cu", at(20.8, 30), at(50, 30), 200 * UM, "SIG");
        mt_via("V1", at(50, 30), "SIG");
        mt_track("B.Cu", at(50, 30), at(80, 30), 200 * UM, "SIG");
        for (int k = 0; k < 2; ++k) {
            if (i == 2 || i == k) {
                mt_via("G1", at(55, 30), "GND");
            }
            if (i < 2 && i != k) {
                mt_via("G2", at(53, 34), "GND");
            }
        }
        mt_plane("GND", "In1.Cu", full, &hole, 1U);
        mt_plane("GND", "In2.Cu", full, &hole, 1U);
        CHECK(mt_open(), "two ground vias at the same distance");
        const uint32_t item = mt_obligation(CP_OBL_RETURN_GROUND_VIA_DISTANCE, "S:=SIG R:=GND", -1, 10 * MM);
        CHECK(mt_judge(item)->measured.high == 4400 * UM, "the distance of the ground vias");
        errors[i] = mt_judge(item)->measured.error;
    }
    CHECK(errors[0] == errors[1] && errors[0] > errors[2], "the error of two ground vias");
}

/* ---- A narrow track in a wide one ------------------------------------------------------------------ */

/* The width of a trace is a width that somebody chose. A narrow track with all of its copper in a wide one is an error in
 * the design, and the rules for the width find it. */
static void test_hidden_track(void)
{
    static const struct {
        CpOblRuleId rule;
        const char *objects;
    } rules[] = {{CP_OBL_IMPEDANCE_TRACE_WIDTH, "S:=D_P"}, {CP_OBL_PAIR_WIDTH, "S:=D_P S:=D_N"}};
    for (int hidden = 0; hidden < 2; ++hidden) {
        mt_board();
        mt_two_pads("R1", "10k", at(20, 30), 0, "GND", "D_P");
        mt_two_pads("R2", "10k", at(60, 30), 0, "D_P", "GND");
        mt_two_pads("R3", "10k", at(20, 32), 0, "GND", "D_N");
        mt_two_pads("R4", "10k", at(60, 32), 0, "D_N", "GND");
        mt_track("F.Cu", at(20.8, 30), at(59.2, 30), 300 * UM, "D_P");
        mt_track("F.Cu", at(20.8, 32), at(59.2, 32), 300 * UM, "D_N");
        if (hidden == 1) {
            mt_track("F.Cu", at(30, 30), at(40, 30), 100 * UM, "D_P");
        }
        CHECK(mt_open(), "a narrow track in a wide one");
        for (size_t i = 0U; i < sizeof rules / sizeof rules[0]; ++i) {
            const uint32_t item = mt_obligation(rules[i].rule, rules[i].objects, 250 * UM, 350 * UM);
            expect(item, hidden == 1 ? CP_OBL_FAIL : CP_OBL_PASS, cp_obl_rule(rules[i].rule)->name);
            CHECK(mt_judge(item)->measured.low == (hidden == 1 ? 100 * UM : 300 * UM), "the narrowest track");
        }
    }
}

/* ---- The store of the circles ------------------------------------------------------------------------- */

/* The same place in the store has circles of many points. A result of another point or of another triangle is never the
 * answer. */
static void test_kept_circles(void)
{
    const CpBoardBox full = {at(1, 1), at(60, 60)};
    static CpBoardBox holes[256];
    uint32_t seed = 99U;
    for (int i = 0; i < 256; ++i) {
        const CpBoardPoint corner = at(4 + 3 * (i % 16), 4 + 3 * (i / 16));
        const CpBoardBox hole = {corner, {corner.x + MM, corner.y + MM}};
        holes[i] = hole;
    }
    mt_board();
    mt_plane("GND", "F.Cu", full, holes, 256U);
    CHECK(mt_open(), "a plane with many holes");
    CpMeasure *m = mt_work(mt_obligation(CP_OBL_SWITCHING_NODE_AREA, "S:=GND", -1, MM));
    const CpGeomMesh *mesh = cp_measure_mesh(m, mt_net("GND"), 0U);
    CHECK(mesh != NULL, "the mesh of the plane");
    unsigned wrong = 0U;
    for (int i = 0; mesh != NULL && i < 60000; ++i) {
        /* Many triangles for one point, and many points for some triangles. */
        const bool one = (bool)(i % 2 == 0);
        const int32_t triangle = (int32_t)tr_below(&seed, one ? mesh->triangle_count : 8U);
        const CpBoardPoint middle = {(one ? 6 : tr_from(&seed, 2, 59)) * MM, (one ? 6 : tr_from(&seed, 2, 59)) * MM};
        const CpMeasureCircleAt place = {triangle, middle, one ? 1e6 : (double)tr_from(&seed, 1, 3) * 1e6};
        const CpGeomCircle kept = cp_measure_circle(m, mesh, &place);
        const CpGeomCircle fresh = cp_geom_circle_at(mesh, triangle, middle, place.enough);
        const bool same = (bool)(kept.width == fresh.width && kept.center.x == fresh.center.x
                                 && kept.center.y == fresh.center.y && kept.triangle == fresh.triangle);
        wrong += same ? 0U : 1U;
    }
    CHECK(wrong == 0U, "a circle from the store");
}

/* ---- The steps of a value --------------------------------------------------------------------------------- */

enum {
    ROUTED = CP_MEASURE_STEP_ROUTED,
    NEAR = CP_MEASURE_STEP_NEAR,
    EDGE = CP_MEASURE_STEP_EDGE,
    PLANE = CP_MEASURE_STEP_PLANE,
    LAYERS = CP_MEASURE_STEP_LAYERS,
    PAIR = CP_MEASURE_STEP_PAIR,
    LOOP = CP_MEASURE_STEP_LOOP,
    PART = CP_MEASURE_STEP_PART,
    COPPER = CP_MEASURE_STEP_COPPER,
    LAST_STEP = COPPER
};

/* The shared steps that each rule needs. The other rules have only steps of their own. A rule with a value and without one
 * of its steps is not complete, also if the rule itself does not say so. */
static const struct {
    CpOblRuleId rule;
    unsigned steps;
} needs[] = {
    {CP_OBL_CRITICAL_CLOCK_EDGE_DISTANCE, ROUTED | EDGE},
    {CP_OBL_CRITICAL_GUARD_RING_GAPS, ROUTED},
    {CP_OBL_CRITICAL_LAYERS, ROUTED},
    {CP_OBL_CRITICAL_RESET_EDGE_DISTANCE, ROUTED | EDGE},
    {CP_OBL_CRITICAL_SPACING, ROUTED | NEAR},
    {CP_OBL_CURRENT_COPPER_WIDTH, COPPER},
    {CP_OBL_CURRENT_DENSITY, COPPER},
    {CP_OBL_CURRENT_VOLTAGE_DROP, COPPER},
    {CP_OBL_CURRENT_VIA_COUNT, COPPER},
    {CP_OBL_DECOUPLING_LOOP_INDUCTANCE, LOOP | COPPER},
    {CP_OBL_DECOUPLING_OWN_GROUND_VIA, LAYERS | COPPER},
    {CP_OBL_DECOUPLING_PIN_DISTANCE, NEAR},
    {CP_OBL_DECOUPLING_VALUE_ORDER, NEAR},
    {CP_OBL_GENERAL_PERSON_CHECK, 2U * (unsigned)LAST_STEP - 1U}, /* A rule without a condition: it needs each step. */
    {CP_OBL_GENERAL_TRACE_LENGTH, ROUTED},
    {CP_OBL_GENERAL_VIA_COUNT, ROUTED},
    {CP_OBL_HEAT_SENSITIVE_DISTANCE, PART},
    {CP_OBL_IMPEDANCE_DIFFERENTIAL, ROUTED | PLANE | LAYERS | PAIR},
    {CP_OBL_IMPEDANCE_SINGLE, ROUTED | PLANE | LAYERS},
    {CP_OBL_IMPEDANCE_TRACE_WIDTH, ROUTED},
    {CP_OBL_ISOLATION_CREEPAGE, EDGE},
    {CP_OBL_MATCHING_GROUP_SPREAD, ROUTED},
    {CP_OBL_MATCHING_LAYERS, ROUTED},
    {CP_OBL_MATCHING_PAIR_SKEW, ROUTED},
    {CP_OBL_MATCHING_VIA_DIFFERENCE, ROUTED},
    {CP_OBL_OSCILLATOR_BOARD_EDGE_DISTANCE, EDGE},
    {CP_OBL_OSCILLATOR_CHIP_DISTANCE, NEAR},
    {CP_OBL_OSCILLATOR_GROUND_GAPS, COPPER},
    {CP_OBL_OSCILLATOR_PLANE_EDGE_DISTANCE, PLANE | COPPER},
    {CP_OBL_PAIR_GAP, ROUTED | PAIR},
    {CP_OBL_PAIR_SPACING, ROUTED | NEAR},
    {CP_OBL_PAIR_UNCOUPLED_LENGTH, ROUTED},
    {CP_OBL_PAIR_UNPAIRED_VIAS, ROUTED},
    {CP_OBL_PAIR_WIDTH, ROUTED},
    {CP_OBL_PROTECTION_FILTER_COUPLING, PART},
    {CP_OBL_PROTECTION_GROUND_VIA_DISTANCE, LAYERS | COPPER},
    {CP_OBL_PROTECTION_PATH_ORDER, ROUTED},
    {CP_OBL_PROTECTION_SIDE_BRANCH, ROUTED},
    {CP_OBL_PROTECTION_TRACE_WIDTH, LAYERS | COPPER},
    {CP_OBL_RETURN_GROUND_SPLITS, LAYERS | COPPER},
    {CP_OBL_RETURN_GROUND_VIA_DISTANCE, ROUTED | LAYERS},
    {CP_OBL_RETURN_MISSING_GROUND_VIA, ROUTED | LAYERS},
    {CP_OBL_RETURN_PLANE_CROSSINGS, ROUTED | PLANE | LAYERS},
    {CP_OBL_STACKUP_PLANE_DISTANCE, LAYERS},
    {CP_OBL_SWITCHING_FEEDBACK_DISTANCE, ROUTED | PLANE},
    {CP_OBL_SWITCHING_LOOP_LAYERS, COPPER},
    {CP_OBL_SWITCHING_LOOP_LENGTH, COPPER},
    {CP_OBL_SWITCHING_NODE_AREA, ROUTED}};

static unsigned steps_of(CpOblRuleId rule)
{
    unsigned steps = 0U;
    for (size_t i = 0U; i < sizeof needs / sizeof needs[0]; ++i) {
        steps |= needs[i].rule == rule ? needs[i].steps : 0U;
    }
    return steps;
}

/* The rule gave a value, and only the steps without this one were complete. */
static bool is_proven(CpOblRuleId rule, unsigned missing)
{
    const CpMeasureRange range = {MM, MM, 0};
    CpMeasure *m = mt_work(tr_item(rule));
    cp_measure_value(m, range);
    cp_measure_examined(m, 1U);
    cp_measure_step(m, ~missing, true);
    cp_measure_prove(m, rule);
    return (bool)!m->answer->value.incomplete;
}

static void test_steps(void)
{
    mt_board();
    ma_board(&(MaBoard){.layers = 4U});
    CHECK(mt_open(), "the board with a circuit for each rule");
    tr_start();
    for (int id = 0; id < (int)CP_OBL_RULE_COUNT; ++id) {
        const CpOblRuleId rule = (CpOblRuleId)id;
        const char *name = cp_obl_rule(rule)->name;
        const unsigned steps = steps_of(rule);
        CHECK(is_proven(rule, 0U), name);
        for (unsigned step = 1U; step <= (unsigned)LAST_STEP; step <<= 1U) {
            CHECK(is_proven(rule, step) == ((steps & step) == 0U), name);
        }
    }
}

/* The two ends of the way have the same place in the store of the pads. */
static void test_kept_pads(void)
{
    enum { PADS = 1023, ROW = 90 };
    mt_board();
    mt_add("(footprint \"T:P\" (layer \"F.Cu\") (uuid J1) (at 5 70)\n"
           "(property \"Reference\" \"J1\" (at 0 0) (layer \"F.Fab\"))\n"
           "(pad \"1\" smd rect (at 0 0) (size 0.8 0.8) (layers \"F.Cu\") (net \"WAY\") (uuid J1_1)))\n"
           "(footprint \"T:P\" (layer \"F.Cu\") (uuid X1) (at 5 5)\n"
           "(property \"Reference\" \"X1\" (at 0 0) (layer \"F.Fab\"))\n");
    for (int i = 0; i < (int)PADS; ++i) {
        mt_add("(pad \"%d\" smd rect (at %d %d) (size 0.5 0.5) (layers \"F.Cu\") (uuid X1_%d))\n", i + 1, i % (int)ROW,
               i / (int)ROW, i);
    }
    mt_add(")\n(footprint \"T:P\" (layer \"F.Cu\") (uuid U1) (at 20 70)\n"
           "(property \"Reference\" \"U1\" (at 0 0) (layer \"F.Fab\"))\n"
           "(pad \"1\" smd rect (at 0 0) (size 0.8 0.8) (layers \"F.Cu\") (net \"WAY\") (uuid U1_1)))\n");
    mt_track("F.Cu", at(5, 70), at(20, 70), 300 * UM, "WAY");
    CHECK(mt_open(), "a part with many pads between the two ends");
    const uint32_t item = mt_obligation(CP_OBL_CURRENT_COPPER_WIDTH, "S:=WAY V:J1.1 V:U1.1", MM / 5, -1);
    expect(item, CP_OBL_PASS, "the pads at one place of the store");
    CHECK(mt_answer(item)->value.high == 300 * UM, "the width of the track");
}

/* ---- The list of what a rule read ------------------------------------------------------------------- */

/* A rule that is complete, and that read one more thing before its end. No rule has code for the zone. */
typedef enum { NOTHING, OTHER_AREA, OTHER_LAYER, AREA, AREA_OF_NET, NET, READS } Read;

static bool is_complete_after(CpOblRuleId rule, Read read, const char *net)
{
    const CpMeasureRange range = {MM, MM, 0};
    const CpBoardBox near = {at(48, 48), at(60, 60)};
    const CpBoardBox far = {at(60, 60), at(70, 70)};
    CpMeasure *m = mt_work(tr_item(rule));
    cp_measure_value(m, range);
    cp_measure_examined(m, 1U);
    cp_measure_step(m, UINT32_MAX, true);
    if (read == OTHER_AREA || read == AREA) {
        cp_measure_reads_area(m, cp_measure_layer_set(1U), read == AREA ? near : far);
    } else if (read == OTHER_LAYER) {
        cp_measure_reads_area(m, cp_measure_layer_set(2U), near);
    } else if (read == AREA_OF_NET) {
        cp_measure_reads_area_of(m, mt_net(net), cp_measure_layer_set(1U), near);
    } else if (read == NET) {
        cp_measure_reads_net(m, mt_net(net));
    } else {
        /* Only the objects of the obligation. */
    }
    cp_measure_prove(m, rule);
    return (bool)!m->answer->value.incomplete;
}

/* A hatched drawing counts if it is in the list of what the rule read, and only then. */
static void test_drawing_in_list(void)
{
    static const struct {
        CpOblRuleId rule;
        bool area; /* The copper of other nets has an effect too. */
    } rules[] = {{CP_OBL_CRITICAL_LAYERS, true}, {CP_OBL_SENSE_OFF_PAD_STARTS, true}, {CP_OBL_PROTECTION_TRACE_WIDTH, false}};
    mt_board();
    ma_board(&(MaBoard){.layers = 4U});
    mt_add("(gr_rect (start 40 40) (end 50 50) (stroke (width 0) (type solid)) (fill hatch) (layer \"F.Cu\") (net \"ZONE\")"
           " (uuid area))\n");
    mt_via("OV", at(90, 70), "ALONE");
    CHECK(mt_open(), "a hatched drawing");
    tr_start();
    for (size_t i = 0U; i < sizeof rules / sizeof rules[0]; ++i) {
        const char *name = cp_obl_rule(rules[i].rule)->name;
        for (int read = 0; read < (int)READS; ++read) {
            const bool counts = (bool)((read == (int)AREA && rules[i].area) || read == (int)AREA_OF_NET || read == (int)NET);
            CHECK(is_complete_after(rules[i].rule, (Read)read, "ZONE") == !counts, name);
            CHECK(is_complete_after(rules[i].rule, (Read)read, "ALONE") == !(read == (int)AREA && rules[i].area), name);
        }
    }
}

void test_measure_exact(void)
{
    test_steps();
    test_drawing_in_list();
    test_slanted_lines();
    test_clearance_of_pads();
    test_clearance_of_two_pairs();
    test_equal_vias();
    test_hidden_track();
    test_kept_circles();
    test_kept_pads();
}
