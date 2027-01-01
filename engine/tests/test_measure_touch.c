#include <math.h>
#include <stdio.h>
#include "measure_testing.h"

/* A pad on the edge of a wide trace, before the branch to the protection part or behind it. The expected number comes from the
 * plan of the board: each board has a trace from the connector, straight or an arc, with any width, direction and place, a branch
 * to the protection part, and one pad at a known depth in the edge of the trace. */

typedef struct {
    double x;
    double y;
} Spot;

/* A trace: a straight one, or an arc with this radius. side is 1 or -1: the side of the pad. */
typedef struct {
    Spot start;
    double angle;
    double length;
    double half;
    double radius; /* 0 is a straight trace. The center is on the side -1. */
    double side;
} Plan;

static uint32_t seed = 1U;

static double any(double low, double high)
{
    seed = seed * 1664525U + 1013904223U;
    return low + (high - low) * ((double)(seed >> 8U) / 16777216.0);
}

static CpBoardPoint point(Spot spot)
{
    const CpBoardPoint at = {(int32_t)floor(spot.x * 1e6 + 0.5), (int32_t)floor(spot.y * 1e6 + 0.5)};
    return at;
}

/* The direction of the trace at this length. */
static double angle_at(const Plan *plan, double along)
{
    return plan->radius > 0.0 ? plan->angle - along / plan->radius : plan->angle;
}

/* The place at a length along the trace and at a distance to the side of it. */
static Spot spot_at(const Plan *plan, double along, double beside)
{
    const double first = plan->angle;
    const double last = angle_at(plan, along);
    Spot spot = plan->start;
    if (plan->radius > 0.0) {
        /* From the start to the center, and back to the trace. */
        spot.x += plan->radius * sin(first) - plan->radius * sin(last);
        spot.y += -plan->radius * cos(first) + plan->radius * cos(last);
    } else {
        spot.x += along * cos(first);
        spot.y += along * sin(first);
    }
    spot.x -= beside * sin(last);
    spot.y += beside * cos(last);
    return spot;
}

/* A part with one pad on the line, and another one 2.5 mm beside it. */
static void part(const char *name, Spot at, double size, double angle, const char *shape, const char *other)
{
    mt_add("(footprint \"T:P\" (layer \"F.Cu\") (uuid %s) (at 0 0)\n(property \"Reference\" \"%s\" (at 0 0) (layer \"F.Fab\"))\n"
           "(pad \"1\" smd %s (at %.6f %.6f %.9f) (size %.6f %.6f) (layers \"F.Cu\") (net \"LINE\") (uuid %s_1))\n"
           "(pad \"2\" smd rect (at %.6f %.6f) (size 0.5 0.5) (layers \"F.Cu\") (net \"%s\") (uuid %s_2)))\n",
           name, name, shape, at.x, at.y, -angle * 57.29577951308232, size, size, name, at.x, at.y + 30.0, other, name);
}

static void write_trace(const Plan *plan)
{
    const CpBoardPoint from = point(spot_at(plan, 0.0, 0.0));
    const CpBoardPoint mid = point(spot_at(plan, 0.5 * plan->length, 0.0));
    const CpBoardPoint to = point(spot_at(plan, plan->length, 0.0));
    const int32_t width = 2 * (int32_t)floor(plan->half * 1e6 + 0.5);
    if (plan->radius > 0.0) {
        mt_add("(arc (start %.6f %.6f) (mid %.6f %.6f) (end %.6f %.6f) (width %.6f) (layer \"F.Cu\") (net \"LINE\") (uuid T1))\n",
               (double)from.x / 1e6, (double)from.y / 1e6, (double)mid.x / 1e6, (double)mid.y / 1e6, (double)to.x / 1e6,
               (double)to.y / 1e6, (double)width / 1e6);
    } else {
        /* Two tracks are one straight trace. */
        const CpBoardPoint cut = point(spot_at(plan, any(0.05, 0.95) * plan->length, 0.0));
        mt_track("F.Cu", from, cut, width, "LINE");
        mt_track("F.Cu", cut, to, width, "LINE");
    }
}

/* The branch goes away at 0.6 of the length, on the other side than the pad. depth is how far the pad goes into the trace. */
static void write_plan(const Plan *plan, double along, double depth, bool round)
{
    const double size = any(0.4, 1.4);
    const double leave = 0.6 * plan->length;
    const double beside = plan->side * (plan->half + 0.5 * size - depth);
    const Spot away = spot_at(plan, leave, -plan->side * (plan->half + 2.0));
    part("J1", spot_at(plan, 0.0, 0.0), any(0.5, 1.7), plan->angle, "rect", "GND");
    part("D1", away, 0.5, angle_at(plan, leave), "rect", "GND");
    part("R1", spot_at(plan, along, beside), size, angle_at(plan, along), round ? "circle" : "rect", "OUT");
    part("U1", spot_at(plan, plan->length, 0.0), 0.5, 0.0, "circle", "GND");
    write_trace(plan);
    mt_track("F.Cu", point(spot_at(plan, leave, 0.0)), point(away), 300 * UM, "LINE");
}

static int64_t value_of(const Plan *plan, double along, double depth, bool round)
{
    mt_again();
    write_plan(plan, along, depth, round);
    CHECK(mt_open(), "a pad on the edge of a trace");
    const uint32_t item = mt_obligation(CP_OBL_PROTECTION_PATH_ORDER, "S:D1.1 V:J1.1", -1, 0);
    const CpOblResult *judged = mt_judge(item);
    if (judged->state == CP_OBL_NOT_CHECKED) {
        return judged->measured.low == MM / 2 && judged->measured.error == MM / 2 ? -1 : -2;
    }
    return judged->state == (judged->measured.low == 0 ? CP_OBL_PASS : CP_OBL_FAIL) ? judged->measured.low : -2;
}

/* An arc of up to a half circle. Its place on the board is in the middle of it. */
static Plan any_plan(bool arc, int number)
{
    static const double widths[6] = {0.2, 0.25, 0.5, 1.0, 2.0, 3.0};
    Plan plan;
    plan.half = number % 2 == 0 ? 0.5 * widths[number / 2 % 6] : any(0.08, 1.5);
    plan.angle = any(-3.1, 3.1);
    plan.radius = arc ? any(7.0, 15.0) : 0.0;
    plan.length = arc ? plan.radius * any(1.5, 3.0) : any(15.0, 28.0);
    plan.side = number % 4 < 2 ? 1.0 : -1.0;
    plan.start = (Spot){50.0, 40.0};
    const Spot middle = spot_at(&plan, 0.5 * plan.length, 0.0);
    plan.start.x += any(49.0, 51.0) - middle.x;
    plan.start.y += any(24.0, 26.0) - middle.y;
    return plan;
}

static void test_edge_of_trace(bool arc)
{
    mt_board();
    mt_measure_once();
    for (int i = 0; i < (arc ? 40 : 80); i += (int)MT_EACH) {
        const Plan plan = any_plan(arc, i);
        const double depth = any(0.005, fmin(0.35, plan.half));
        const double early = any(0.2, 0.45) * plan.length;
        const double late = any(0.8, 0.95) * plan.length;
        char text[120];
        (void)snprintf(text, sizeof text, "number %d, width %.3f, angle %.3f, radius %.3f, depth %.4f", i, 2.0 * plan.half, plan.angle,
                       plan.radius, depth);
        CHECK(value_of(&plan, early, depth, (bool)(i % 3 == 0)) == MM, text);
        CHECK(value_of(&plan, late, depth, (bool)(i % 3 == 0)) == 0, text);
    }
}

/* If the error does not decide that the pad touches the arc, or that it is before the branch, the rule is not checked. */
static void test_not_sure(void)
{
    const Plan arc = {{30.0, 30.0}, 0.3, 30.0, 1.0, 14.0, 1.0};
    const Plan line = {{30.0, 30.0}, 0.0, 30.0, 1.0, 0.0, 1.0};
    mt_board();
    CHECK(value_of(&arc, 10.0, 0.0, true) == -1, "a pad exactly on the edge of an arc");
    /* The same pad as the protection part: the branch to it is 0 or a half of the width. */
    const uint32_t branch = mt_obligation(CP_OBL_PROTECTION_SIDE_BRANCH, "S:R1.1 V:J1.1", -1, 300 * UM);
    CHECK(mt_judge(branch)->state == CP_OBL_NOT_CHECKED, "a branch that is perhaps 0");
    CHECK(value_of(&arc, 10.0, 0.1, true) == MM, "a pad in the edge of an arc");
    mt_expect(branch, CP_OBL_PASS, 0, 0);
    seed = 7U;
    const double half = 0.5 * any(0.4, 1.4);
    for (int i = 0; i < 4; ++i) {
        static const double moves[4] = {-0.1, -0.02, 0.02, 0.1};
        static const int64_t values[4] = {MM, -1, -1, 0};
        seed = 7U;
        /* The branch is 0.3 mm wide, so the path leaves the trace 0.15 mm before its middle. */
        CHECK(value_of(&line, 18.0 - 0.15 + half + moves[i], 0.1, false) == values[i], "a pad at the place where the path leaves");
    }
}

/* The path goes along the edge of a trace with coordinates that are not round: its error is some nanometres. */
static void test_path_on_edge(void)
{
    mt_board();
    mt_add("(footprint \"T:P\" (layer \"F.Cu\") (uuid J1) (at 5 20)\n(property \"Reference\" \"J1\" (at 0 0) (layer \"F.Fab\"))\n"
           "(pad \"1\" thru_hole rect (at 0 0) (size 1.7 1.7) (drill 1) (layers \"*.Cu\") (net \"LINE\") (uuid J1_1)))\n"
           "(footprint \"T:P\" (layer \"F.Cu\") (uuid U1) (at 17.659 20.35)\n(property \"Reference\" \"U1\" (at 0 0) (layer \"F.Fab\"))\n"
           "(pad \"1\" smd rect (at 0 0) (size 0.95 0.8) (layers \"F.Cu\") (net \"LINE\") (uuid U1_1))\n"
           "(pad \"2\" smd rect (at 0 3) (size 0.95 0.8) (layers \"F.Cu\") (net \"OUT\") (uuid U1_2)))\n"
           "(footprint \"T:P\" (layer \"F.Cu\") (uuid D1) (at 42.543 14.1)\n(property \"Reference\" \"D1\" (at 0 0) (layer \"F.Fab\"))\n"
           "(pad \"1\" smd rect (at 0 0) (size 1 1) (layers \"F.Cu\") (net \"LINE\") (uuid D1_1))\n"
           "(pad \"2\" smd rect (at 0 -3) (size 1 1) (layers \"F.Cu\") (net \"GND\") (uuid D1_2)))\n");
    mt_track("F.Cu", (CpBoardPoint){5 * MM, 20 * MM}, (CpBoardPoint){54189 * UM, 20 * MM}, 500 * UM, "LINE");
    mt_track("F.Cu", (CpBoardPoint){54189 * UM, 20 * MM}, (CpBoardPoint){60 * MM, 20 * MM}, 500 * UM, "LINE");
    mt_track("F.Cu", (CpBoardPoint){42543 * UM, 20 * MM}, (CpBoardPoint){42543 * UM, 14100 * UM}, 500 * UM, "LINE");
    CHECK(mt_open(), "a path on the edge of a trace");
    mt_expect(mt_obligation(CP_OBL_PROTECTION_PATH_ORDER, "S:D1.1 V:J1.1", -1, 0), CP_OBL_FAIL, MM, 0);
}

/* The path is a narrow trace that goes across a wide one of the same net. A pad is at the edge of the wide trace, near the place where the
 * path is. The path goes along the wide trace at 20 degrees, across it at 70 degrees, and at 45 degrees it is not sure. */
static void test_path_across(void)
{
    static const double angles[3] = {20.0, 45.0, 70.0};
    static const double places[3] = {-0.8, -0.1, -0.2};
    static const int64_t values[3] = {MM, MM / 2, 0};
    mt_board();
    for (int i = 0; i < 3; ++i) {
        const double angle = angles[i] / 57.29577951308232;
        const Spot from = {40.0 - 15.0 * cos(angle), 30.0 - 15.0 * sin(angle)};
        const Spot to = {40.0 + 15.0 * cos(angle), 30.0 + 15.0 * sin(angle)};
        mt_again();
        part("J1", from, 0.5, 0.0, "rect", "GND");
        part("D1", to, 0.5, 0.0, "rect", "GND");
        part("R1", (Spot){40.0 + places[i], 31.05}, 0.2, 0.0, "rect", "OUT");
        mt_track("F.Cu", point(from), point(to), 200 * UM, "LINE");
        mt_track("F.Cu", point((Spot){30.0, 30.0}), point((Spot){50.0, 30.0}), 2 * MM, "LINE");
        CHECK(mt_open(), "a path across a trace");
        mt_expect(mt_obligation(CP_OBL_PROTECTION_PATH_ORDER, "S:D1.1 V:J1.1", -1, 0),
                  i == 0 ? CP_OBL_FAIL : i == 1 ? CP_OBL_NOT_CHECKED : CP_OBL_PASS, values[i], 0);
    }
}

/* A wide trace ends with a round end, and the path goes on in a narrow one. A pad touches only the round end, so it is before the protection
 * part. */
static void test_round_end(void)
{
    mt_board();
    part("J1", (Spot){20.0, 10.0}, 1.5, 0.0, "rect", "GND");
    part("D1", (Spot){20.0, 45.0}, 1.5, 0.0, "rect", "GND");
    part("R1", (Spot){20.55, 30.85}, 0.3, 0.0, "rect", "OUT");
    mt_track("F.Cu", point((Spot){20.0, 10.0}), point((Spot){20.0, 30.0}), 2 * MM, "LINE");
    mt_track("F.Cu", point((Spot){20.0, 30.0}), point((Spot){20.0, 45.0}), 300 * UM, "LINE");
    CHECK(mt_open(), "a pad at the end of a trace");
    mt_expect(mt_obligation(CP_OBL_PROTECTION_PATH_ORDER, "S:D1.1 V:J1.1", -1, 0), CP_OBL_FAIL, MM, 0);
}

/* The path comes to this layer through a via and goes away to the right. A pad on the left side touches only the ring of the via, so the
 * path comes to it before the protection part. */
static void test_ring_of_via(void)
{
    mt_board();
    part("J1", (Spot){15.0, 20.0}, 1.5, 0.0, "rect", "GND");
    part("D1", (Spot){45.0, 20.0}, 1.5, 0.0, "rect", "GND");
    part("R1", (Spot){34.465, 20.0}, 0.5, 0.0, "rect", "OUT");
    mt_track("F.Cu", point((Spot){15.0, 20.0}), point((Spot){25.0, 20.0}), 300 * UM, "LINE");
    mt_via("V1", point((Spot){25.0, 20.0}), "LINE");
    mt_track("B.Cu", point((Spot){25.0, 20.0}), point((Spot){35.0, 20.0}), 300 * UM, "LINE");
    mt_via("V2", point((Spot){35.0, 20.0}), "LINE");
    mt_track("F.Cu", point((Spot){35.0, 20.0}), point((Spot){45.0, 20.0}), 300 * UM, "LINE");
    CHECK(mt_open(), "a pad at the ring of a via");
    mt_expect(mt_obligation(CP_OBL_PROTECTION_PATH_ORDER, "S:D1.1 V:J1.1", -1, 0), CP_OBL_FAIL, MM, 0);
}

/* At the corner of two wide traces, the path goes along the inner edge. A pad at the outer side of the corner touches only the copper of
 * the second trace before the path comes to it, so it is not sure. */
static void test_outer_corner(void)
{
    mt_board();
    part("J1", (Spot){20.0, 10.0}, 1.5, 0.0, "rect", "GND");
    part("D1", (Spot){45.0, 30.0}, 1.5, 0.0, "rect", "GND");
    part("R1", (Spot){20.5, 31.02}, 0.1, 0.0, "rect", "OUT");
    mt_track("F.Cu", point((Spot){20.0, 10.0}), point((Spot){20.0, 30.0}), 2 * MM, "LINE");
    mt_track("F.Cu", point((Spot){20.0, 30.0}), point((Spot){45.0, 30.0}), 2 * MM, "LINE");
    CHECK(mt_open(), "a pad at a corner");
    mt_expect(mt_obligation(CP_OBL_PROTECTION_PATH_ORDER, "S:D1.1 V:J1.1", -1, 0), CP_OBL_NOT_CHECKED, MM / 2, 0);
}

/* The pad is 2 um away from the inner edge of an arc, and another trace connects it. Straight lines between points of this edge go nearer
 * to the pad, but the pad does not touch the arc. */
static void test_beside_inner_edge(void)
{
    const Plan arc = {{35.0, 45.0}, 0.3, 42.0, 1.0, 15.0, -1.0};
    mt_board();
    for (int i = 0; i < 9; ++i) {
        const double along = 10.0 + 0.1 * (double)i;
        mt_again();
        write_plan(&arc, along, -0.002, true);
        /* A trace from the pad to the end of the arc, across the circle. */
        mt_track("F.Cu", point(spot_at(&arc, along, -1.5)), point(spot_at(&arc, 42.0, 0.0)), 200 * UM, "LINE");
        CHECK(mt_open(), "a pad beside the inner edge of an arc");
        mt_expect(mt_obligation(CP_OBL_PROTECTION_PATH_ORDER, "S:D1.1 V:J1.1", -1, 0), CP_OBL_PASS, 0, 0);
    }
}

/* The protection part is 0 um to 1.6 um away from the inner edge of the arc, and another trace connects it too. So the branch is 0, or it is the way
 * through this trace. It is never sure that it is long. */
static void test_branch_on_edge(void)
{
    const Plan arc = {{35.0, 45.0}, 0.3, 42.0, 1.0, 15.0, -1.0};
    unsigned open = 0U;
    mt_board();
    for (int i = 0; i < 9; ++i) {
        const double along = 10.0 + 0.1 * (double)i;
        mt_again();
        write_plan(&arc, along, -0.0002 * (double)i, true);
        mt_track("F.Cu", point(spot_at(&arc, along, -1.5)), point(spot_at(&arc, 42.0, 0.0)), 200 * UM, "LINE");
        CHECK(mt_open(), "a protection part on the edge of an arc");
        const CpOblState state = mt_judge(mt_obligation(CP_OBL_PROTECTION_SIDE_BRANCH, "S:R1.1 V:J1.1", -1, 300 * UM))->state;
        CHECK(i > 5 || state != CP_OBL_FAIL, "a branch that is perhaps 0");
        open += state == CP_OBL_NOT_CHECKED ? 1U : 0U;
    }
    CHECK(open > 0U, "the error does not decide some of them");
}

/* It is not sure that the path of the first connector comes to the pad before the branch. But that of the second connector does. */
static void test_second_connector(void)
{
    const Plan line = {{30.0, 30.0}, 0.0, 30.0, 1.0, 0.0, 1.0};
    seed = 7U;
    const double along = 18.0 - 0.15 + 0.5 * any(0.4, 1.4) - 0.02;
    mt_board();
    for (int i = 0; i < 2; ++i) {
        mt_again();
        seed = 7U;
        write_plan(&line, along, 0.1, false);
        part("J2", spot_at(&line, 27.0, 0.0), 1.0, 0.0, "rect", "GND");
        CHECK(mt_open(), "two connectors");
        mt_expect(mt_obligation(CP_OBL_PROTECTION_PATH_ORDER, i == 0 ? "S:D1.1 V:J1.1" : "S:D1.1 V:J1.1 V:J2.1", -1, 0),
                  i == 0 ? CP_OBL_NOT_CHECKED : CP_OBL_FAIL, i == 0 ? MM / 2 : MM, 0);
    }
}

void test_measure_touch(void)
{
    test_path_across();
    test_round_end();
    test_ring_of_via();
    test_outer_corner();
    test_beside_inner_edge();
    test_second_connector();
    test_branch_on_edge();
    test_path_on_edge();
    test_edge_of_trace(false);
    test_edge_of_trace(true);
    test_not_sure();
}
