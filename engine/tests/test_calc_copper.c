/* Tests for the current in copper: exact answers, published examples (O9), and
 * the inputs of a trace that must give NOT CHECKED. */
#include <math.h>
#include <stdio.h>
#include "test_calc_copper_drawing.h"

static CpCopperAnswer answer;
/* A coarse solution keeps the test short. */
static const double target = 0.04;

/* The width of the range as a part of the value. */
static double spread(const CpCalcResult *result)
{
    return (result->high - result->low) / fabs(result->value);
}

static double millivolts(double value)
{
    return value * 1e-3;
}

/* Each strip has 4 squares between its pads, so the drop at 1 A is 4 mV. */
static void test_strip(void)
{
    static const double turns[] = {0.0, 0.3, 0.7853981633974483};
    for (size_t i = 0U; i < sizeof turns / sizeof turns[0]; ++i) {
        clear_drawing(turns[i]);
        add_shape(box(0U, 0.0, 0.0, 6.0, 1.0));
        add_pad(box(0U, 0.0, 0.0, 1.0, 1.0), 0U, 0U);
        add_pad(box(0U, 5.0, 0.0, 6.0, 1.0), 0U, 1U);
        add_terminal(0.0);
        add_terminal(1.0);
        const CpCopperNet net = make_net(1U, target);
        cp_copper_solve(&work, &net, &answer);
        check((bool)(contains(&answer.drop[1], millivolts(4.0))
                     && spread(&answer.drop[1]) < 0.05), "strip: drop");
        check(contains(&answer.drop[0], 0.0), "strip: reference");
        check((bool)(contains(&answer.power, millivolts(4.0))), "strip: power");
        /* 1 A in 1 mm * 17.241 um. */
        check((bool)(contains(&answer.density, 5.8001e7) && spread(&answer.density) < 0.25),
              "strip: density");
        check(refused(&answer.hole_density, CP_CALC_REASON_NOTHING_EXAMINED),
              "strip: no hole");
        check(refused(&answer.drop[2], CP_CALC_REASON_NOTHING_EXAMINED),
              "strip: no third terminal");
    }
}

/* A square corner has 0.5589 squares. */
static void test_corner(void)
{
    static const double points[6][2] = {
        {0.0, 0.0}, {5.0, 0.0}, {5.0, 5.0}, {4.0, 5.0}, {4.0, 1.0}, {0.0, 1.0}
    };
    clear_drawing(0.1);
    add_shape(polygon(0U, points, 6U));
    add_pad(box(0U, 0.0, 0.0, 1.0, 1.0), 0U, 0U);
    add_pad(box(0U, 4.0, 4.0, 5.0, 5.0), 0U, 1U);
    add_terminal(0.0);
    add_terminal(1.0);
    const CpCopperNet net = make_net(1U, target);
    cp_copper_solve(&work, &net, &answer);
    check((bool)(contains(&answer.drop[1], millivolts(6.5589))
                 && spread(&answer.drop[1]) < 0.05), "corner: drop");
    const CpBoardPoint corner = place(4.0, 1.0);
    check((bool)(fabs((double)(answer.density_at.x - corner.x)) < 2e5
                 && fabs((double)(answer.density_at.y - corner.y)) < 2e5),
          "corner: the highest density is at the inner corner");
}

/* A ring between two circles, as one line with a slit. */
static CpCopperShape ring(double inner, double outer) // NOLINT(bugprone-easily-swappable-parameters)
{
    enum { PARTS = 90 };
    const CpCopperShape shape = {CP_COPPER_POLYGON, 0U, {0, 0}, {0, 0}, 0,
                                 drawing.point_count, 2U * ((uint32_t)PARTS + 1U)};
    for (int i = 0; i <= PARTS; ++i) {
        const double angle = 2.0 * test_pi * (double)i / (double)PARTS;
        add_point(outer * cos(angle), outer * sin(angle));
    }
    for (int i = PARTS; i >= 0; --i) {
        const double angle = 2.0 * test_pi * (double)i / (double)PARTS;
        add_point(inner * cos(angle), inner * sin(angle));
    }
    return shape;
}

static void test_ring(void)
{
    clear_drawing(0.0);
    add_shape(ring(0.5, 6.0));
    add_pad(disc(0U, 0.0, 0.0, 2.0), 0U, 1U);
    add_pad(ring(5.0, 6.0), 0U, 0U);
    add_terminal(0.0);
    add_terminal(1.0);
    const CpCopperNet net = make_net(1U, target);
    cp_copper_solve(&work, &net, &answer);
    const double squares = log(5.0) / (2.0 * test_pi);
    /* The ring has 90 sides, so its radius is up to 0.06 % smaller. */
    check((bool)(contains(&answer.drop[1], millivolts(squares))
                 && spread(&answer.drop[1]) < 0.05), "ring: drop");
}

/* O9, Texas Instruments SLYT273: a plane of 15 x 20 squares of 5 mm, with the
 * ground plane as a second equal resistance. A node of its network is the same
 * as a disc with a radius of 0.1985 squares. Columns and rows start at 1.
 *
 * The article stops its iteration when no node changes by more than 1 uV. That is
 * up to 0.57 mV too low: the network itself has the volts in exact. */
typedef struct {
    double column;
    double row;
    double printed;
    double exact;
} Node;

/* With the last printed digit and the error of this calculation. */
static const double stop_error = 7e-4;

static const Node nodes[] = {
    {12.0, 5.0, 0.9929, 0.99344}, {1.0, 1.0, 0.9952, 0.99575}, {15.0, 1.0, 0.9939, 0.99447},
    {1.0, 20.0, 0.9991, 0.99920}, {15.0, 20.0, 0.9966, 0.99699}
};

enum { PLANE_COLUMNS = 15, PLANE_ROWS = 20, PLANE_SWEEPS = 20000 };

/* The plane with a border, so that each square has four neighbours. */
typedef struct {
    double volts[PLANE_ROWS + 2][PLANE_COLUMNS + 2];
    double square; /* Resistance of a square and of its ground. */
} Plane;

/* The voltage of a square from its neighbours. The border has no resistance to
 * it, so it is left out. */
static double plane_volts(const Plane *plane, int row, int column) // NOLINT(bugprone-easily-swappable-parameters)
{
    static const int steps[4][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
    double sum = row == 5 && column == 12 ? -10.0 * plane->square : 0.0;
    double count = 0.0;
    for (size_t i = 0U; i < 4U; ++i) {
        const int r = row + steps[i][0];
        const int c = column + steps[i][1];
        if (r >= 1 && r <= PLANE_ROWS && c >= 1 && c <= PLANE_COLUMNS) {
            sum += plane->volts[r][c];
            count += 1.0;
        }
    }
    return sum / count;
}

/* Repeat until no voltage changes by more than stop. The source has 1 V. */
static void settle_plane(Plane *plane, double thickness, double stop) // NOLINT(bugprone-easily-swappable-parameters)
{
    double most = INFINITY;
    plane->square = 2.0 * CP_COPPER_RESISTIVITY * (1.0 + 0.00393 * 5.0) / thickness;
    for (int i = 0; i < (int)PLANE_SWEEPS && most > stop; ++i) {
        most = 0.0;
        for (int k = 0; k < (int)PLANE_ROWS * (int)PLANE_COLUMNS; ++k) {
            const int row = k / (int)PLANE_COLUMNS + 1;
            const int column = k % (int)PLANE_COLUMNS + 1;
            const double next = row == 18 && column == 3 ? 1.0
                                                         : plane_volts(plane, row, column);
            most = fmax(most, fabs(next - plane->volts[row][column]));
            plane->volts[row][column] = next;
        }
    }
}

/* The printed digits come from the stop of the article: with its order of the
 * calculations, from 1/2 oz to 3 oz of copper, the same digits appear. */
static void test_published_stop(void)
{
    static Plane plane;
    for (size_t i = 0U; i < sizeof plane.volts / sizeof plane.volts[0]; ++i) {
        for (size_t k = 0U; k < sizeof plane.volts[0] / sizeof plane.volts[0][0]; ++k) {
            plane.volts[i][k] = 1.0;
        }
    }
    settle_plane(&plane, 0.5 * 35.6e-6, 1e-12);
    settle_plane(&plane, 3.0 * 35.6e-6, 1e-6);
    for (size_t i = 0U; i < sizeof nodes / sizeof nodes[0]; ++i) {
        const double volts = plane.volts[(size_t)nodes[i].row][(size_t)nodes[i].column];
        check(fabs(volts - nodes[i].printed) < 0.6e-4, "SLYT273: digits after an early stop");
    }
    settle_plane(&plane, 3.0 * 35.6e-6, 1e-12);
    for (size_t i = 0U; i < sizeof nodes / sizeof nodes[0]; ++i) {
        const double volts = plane.volts[(size_t)nodes[i].row][(size_t)nodes[i].column];
        check(fabs(volts - nodes[i].exact) < 1e-5, "SLYT273: digits after the full iteration");
    }
}

static void add_node(double column, double row, double current) // NOLINT(bugprone-easily-swappable-parameters)
{
    add_pad(disc(0U, 5.0 * column - 2.5, 5.0 * row - 2.5, 2.0 * 0.1985 * 5.0), 0U,
            drawing.terminal_count);
    add_terminal(current);
}

static CpCopperNet make_plane(double thickness)
{
    CpCopperNet net = make_net(1U, target);
    drawing.sheets[0].thickness = exactly(thickness);
    net.temperature = exactly(25.0);
    net.window_nm = 1000000;
    return net;
}

static void test_published_plane(void)
{
    double mil = 0.0;
    clear_drawing(0.0);
    add_shape(box(0U, 0.0, 0.0, 75.0, 100.0));
    add_node(3.0, 18.0, 0.0);
    for (size_t i = 0U; i < sizeof nodes / sizeof nodes[0]; ++i) {
        add_node(nodes[i].column, nodes[i].row, i == 0U ? 10.0 : 0.0);
    }
    const CpCopperNet net = make_plane(3.0 * 35.6e-6);
    cp_copper_solve(&work, &net, &answer);
    for (size_t i = 0U; i < sizeof nodes / sizeof nodes[0]; ++i) {
        const CpCalcResult *drop = &answer.drop[i + 1U];
        const double volts = 1.0 - 2.0 * drop->value;
        printf("SLYT273 node %u: printed %.4f V, exact %.5f V, calculated %.5f to %.5f V\n",
               (unsigned)i, nodes[i].printed, nodes[i].exact, 1.0 - 2.0 * drop->high,
               1.0 - 2.0 * drop->low);
        check((bool)(drop->state == CP_CALC_CALCULATED
                     && fabs(volts - nodes[i].printed) < stop_error), "SLYT273: printed value");
        check(fabs(volts - nodes[i].exact) < 1e-4, "SLYT273: value of its network");
    }
    /* One unit changed: the 3 ounces are read as 3 mil. */
    check(cp_calc_quantity(3.0, "mil", CP_CALC_METRE, &mil), "3 mil");
    const CpCopperNet wrong = make_plane(mil);
    cp_copper_solve(&work, &wrong, &answer);
    check((bool)(answer.drop[1].state == CP_CALC_CALCULATED
                 && fabs(1.0 - 2.0 * answer.drop[1].low - nodes[0].printed) > stop_error),
          "SLYT273: another unit does not match");
}

/* O9, ROHM "Resistance of copper foil": 3 mm x 50 mm x 35 um at 25 degC has
 * 8.17 mohm. Its graph uses 0.49 mohm for 1 mm x 1 mm at 25 degC and 0.63 mohm
 * at 100 degC, which is copper with 1.68e-8 ohm m at 20 degC. */
static void test_published_trace(void)
{
    CpCalcResult result;
    CpCopperTrace trace = {exactly(50e-3), exactly(3e-3), exactly(35e-6), exactly(1.68e-8),
                           exactly(25.0)};
    double mil = 0.0;
    cp_copper_trace(&result, &trace);
    check((bool)(result.state == CP_CALC_CALCULATED && fabs(result.value - 8.17e-3) < 2e-5),
          "ROHM: 8.17 mohm");
    check(cp_calc_quantity(3.0, "mil", CP_CALC_METRE, &mil), "3 mil");
    trace.width = exactly(mil);
    cp_copper_trace(&result, &trace);
    check((bool)(result.state == CP_CALC_CALCULATED && fabs(result.value - 8.17e-3) > 0.1),
          "ROHM: another unit does not match");
    trace.width = exactly(1e-3);
    trace.length = exactly(1e-3);
    trace.temperature = exactly(100.0);
    cp_copper_trace(&result, &trace);
    check(fabs(result.value - 0.63e-3) < 0.005e-3, "ROHM: 0.63 mohm at 100 degC");
    /* SLYT273: a square of 1/2 oz at 65 degC has 0.00114 ohm. */
    trace.resistivity = exactly(1.7241e-8);
    trace.thickness = exactly(17.8e-6);
    trace.temperature = exactly(65.0);
    cp_copper_trace(&result, &trace);
    check(fabs(result.value - 0.00114) < 0.000005, "SLYT273: resistance of a square");
}

/* O9, Ganssle and others, "Embedded Hardware: Know It All" (Newnes 2008), appendix
 * C, as in the Phase 2 specification: a track of 0.25 mm in 1 oz copper has 19
 * mohm for each cm at 25 degC. That is a track of 10 mil in copper of 1.4 mil. */
static void test_published_centimetre(void)
{
    CpCalcResult result;
    double width = 0.0;
    double thickness = 0.0;
    CpCopperTrace trace = {exactly(1e-2), exactly(0.0), exactly(0.0),
                           exactly(CP_COPPER_RESISTIVITY), exactly(25.0)};
    check((bool)(cp_calc_quantity(10.0, "mil", CP_CALC_METRE, &width)
                 && cp_calc_quantity(1.4, "mil", CP_CALC_METRE, &thickness)), "10 mil, 1.4 mil");
    trace.width = exactly(width);
    trace.thickness = exactly(thickness);
    cp_copper_trace(&result, &trace);
    printf("1 cm of 10 mil in 1.4 mil copper: printed 19 mohm, calculated %.2f mohm\n",
           1e3 * result.value);
    check((bool)(result.state == CP_CALC_CALCULATED && lround(1e3 * result.value) == 19),
          "Ganssle: 19 mohm for 1 cm");
    /* With the rounded width, and 1 oz as 34 to 38 um. */
    trace.width = exactly(0.25e-3);
    trace.thickness = range(34e-6, 38e-6);
    cp_copper_trace(&result, &trace);
    check((bool)(contains(&result, 19e-3) && result.high < 21e-3), "Ganssle: 0.25 mm");
    /* One unit changed: the 0.25 mm are read as 0.25 inch. */
    trace.width = exactly(0.25 * 0.0254);
    cp_copper_trace(&result, &trace);
    check((bool)(result.state == CP_CALC_CALCULATED && result.high < 0.1 * 19e-3),
          "Ganssle: another unit does not match");
}

static void test_trace_inputs(void)
{
    CpCalcResult result;
    CpCopperTrace trace = {exactly(50e-3), range(2.9e-3, 3.1e-3), exactly(35e-6),
                           exactly(1.7241e-8), range(20.0, 60.0)};
    cp_copper_trace(&result, &trace);
    check((bool)(contains(&result, 1.7241e-8 * 50e-3 / (3.1e-3 * 35e-6))
                 && contains(&result, 1.7241e-8 * 1.1572 * 50e-3 / (2.9e-3 * 35e-6))),
          "trace: tolerances");
    trace.temperature.given = false;
    cp_copper_trace(&result, &trace);
    check((bool)(refused(&result, CP_CALC_REASON_MISSING_INPUT) && result.subject != NULL),
          "trace: missing temperature");
    trace.temperature = exactly(250.0);
    cp_copper_trace(&result, &trace);
    check((bool)(refused(&result, CP_CALC_REASON_OUTSIDE_MODEL_RANGE)
                 && result.given == 250.0), "trace: too hot for the model");
    trace.temperature = range(60.0, 20.0);
    cp_copper_trace(&result, &trace);
    check(refused(&result, CP_CALC_REASON_INVALID_INPUT), "trace: range in the wrong order");
    trace.temperature = exactly((double)NAN);
    cp_copper_trace(&result, &trace);
    check(refused(&result, CP_CALC_REASON_INVALID_INPUT), "trace: not a number");
    cp_copper_trace(&result, NULL);
    check(refused(&result, CP_CALC_REASON_NOTHING_EXAMINED), "trace: none");
    cp_copper_trace(NULL, &trace);
}

/* Two layers and two holes. Each hole has the area pi * (0.3 - 0.02) * 0.02
 * mm2 and a length of 1.5 mm, so both have together 0.7350 mohm. */
static void test_holes(void)
{
    clear_drawing(0.0);
    add_shape(box(0U, 0.0, 0.0, 11.0, 1.0));
    add_shape(box(1U, 9.0, 0.0, 20.0, 1.0));
    add_pad(box(0U, 0.0, 0.0, 1.0, 1.0), 0U, 0U);
    add_pad(box(1U, 19.0, 0.0, 20.0, 1.0), 1U, 1U);
    add_hole(10.0, 0.25, 0.3, 1U, exactly(20e-6));
    add_hole(10.0, 0.75, 0.3, 1U, exactly(20e-6));
    add_terminal(0.0);
    add_terminal(2.0);
    CpCopperNet net = make_net(2U, 0.1);
    cp_copper_solve(&work, &net, &answer);
    check(contains(&answer.hole_current, 1.0), "holes: half of the current each");
    check(contains(&answer.hole_density, 1.0 / (test_pi * 0.28e-3 * 0.02e-3)),
          "holes: density in the plating");
    check((bool)(answer.hole == 2U || answer.hole == 3U), "holes: the hole is named");
    const double thick = answer.drop[1].value;
    drawing.contacts[2].plating = exactly(10e-6);
    drawing.contacts[3].plating = exactly(10e-6);
    cp_copper_solve(&work, &net, &answer);
    /* The area falls from 0.28 * 0.02 to 0.29 * 0.01. */
    const double more = 2.0 * 0.5 * CP_COPPER_RESISTIVITY * 1.5e-3 / test_pi
        * (1.0 / (0.29e-3 * 0.01e-3) - 1.0 / (0.28e-3 * 0.02e-3));
    check((bool)(fabs(answer.drop[1].value - thick - more) < 0.01 * thick),
          "holes: thinner plating");
}

int main(void)
{
    test_published_trace();
    test_published_centimetre();
    test_trace_inputs();
    test_strip();
    test_corner();
    test_ring();
    test_holes();
    test_published_plane();
    test_published_stop();
    if (failures > 0) {
        printf("%d calc_copper checks failed\n", failures);
        return 1;
    }
    printf("calc_copper tests passed\n");
    return 0;
}
