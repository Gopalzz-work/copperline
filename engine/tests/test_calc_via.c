/* Unit tests for the inductance and the capacitance of a via. */
#include <math.h>
#include <stdio.h>
#include "../src/calc_via.h"
#include "../src/text.h"

static int failures = 0;

static void check(bool ok, const char *label)
{
    if (!ok) {
        failures++;
        printf("FAIL %s\n", label);
    }
}

/* Johnson, newsletter 6.08: a via of 10 mil between planes at 40 mil, for six
 * distances of the return via. */
static void test_measured(void)
{
    static const struct {
        int32_t distance_nm;
        double measured;
    } points[] = {
        {431800, 0.46e-9}, {508000, 0.54e-9}, {762000, 0.76e-9},
        {1524000, 1.07e-9}, {2286000, 1.25e-9}, {3048000, 1.41e-9}
    };
    for (size_t i = 0U; i < sizeof points / sizeof points[0]; ++i) {
        const CpViaPath path = {1016000, 254000, points[i].distance_nm, 254000};
        CpCalcResult result;
        check(cp_via_inductance(&path, &result), "measured via");
        check((bool)(result.unit == CP_CALC_HENRY
                     && result.low <= points[i].measured
                     && points[i].measured <= result.high
                     && result.high <= 1.5 * result.low),
              "the measured inductance is in the range");
    }
}

/* Two cylinders with different radii, from the image of a cylinder. */
static void test_exact_loop(void)
{
    const CpViaPath path = {1000000, 200000, 1000000, 600000};
    CpViaPath turned = path;
    CpCalcResult result;
    CpCalcResult other;
    const double ratio = (1.0 - 0.01 - 0.09) / (2.0 * 0.1 * 0.3);
    const double exact = 2e-10 * log(ratio + sqrt(ratio * ratio - 1.0));
    check((bool)(cp_via_inductance(&path, &result)
                 && fabs(result.value - exact) <= 1e-9 * exact), "two diameters");
    /* The stated error: 10 % less, and 15 % more than for an even current. */
    const double even = 2e-10 * log(1.0 / (0.1 * 0.3));
    check((bool)(fabs(result.low - 0.9 * exact) <= 1e-9 * exact
                 && fabs(result.high - 1.15 * even) <= 1e-9 * even),
          "range of a loop");
    turned.diameter_nm = path.return_diameter_nm;
    turned.return_diameter_nm = path.diameter_nm;
    check((bool)(cp_via_inductance(&turned, &other)
                 && fabs(result.value - other.value) <= 1e-9 * exact),
          "the signal via and the return via can change places");
}

/* The range without a return via includes the range with one, for each distance
 * from 1.5 to 20 diameters. */
static void test_unknown_return(void)
{
    static const int32_t distances[] = {600000, 700000, 1000000, 3000000, 8000000};
    CpViaPath path = {1600000, 400000, 0, 0};
    CpCalcResult alone;
    CpCalcResult loop = {0};
    check(cp_via_inductance(&path, &alone), "no return via");
    path.return_diameter_nm = 400000;
    for (size_t i = 0U; i < sizeof distances / sizeof distances[0]; ++i) {
        path.return_distance_nm = distances[i];
        check((bool)(cp_via_inductance(&path, &loop)
                     && alone.low <= loop.low * (1.0 + 1e-9)
                     && loop.high <= alone.high * (1.0 + 1e-9)),
              "the range includes a known return via");
    }
    check(loop.high >= 0.999 * alone.high, "return via at 20 diameters");
    path.return_distance_nm = distances[0];
    check((bool)(cp_via_inductance(&path, &loop) && loop.low <= 1.001 * alone.low),
          "return via at 1.5 diameters");
}

/* From a separate field calculation in cylinder coordinates: a via with a barrel
 * of 0.41 mm, 0.71 mm pads and 1.27 mm holes in 1.6 mm of laminate. */
static void test_capacitance(void)
{
    static const double calculated[] = {
        0.290e-12, /* One plane. */
        0.350e-12, /* Two planes. */
        0.560e-12  /* Six planes and a pad on each layer. */
    };
    const CpViaHole hole = {1600000, 710000, 1270000, 4.7};
    CpViaHole other = hole;
    CpCalcResult result;
    CpCalcResult changed;
    check((bool)(cp_via_capacitance(&hole, &result)
                 && result.unit == CP_CALC_FARAD), "capacitance");
    for (size_t i = 0U; i < sizeof calculated / sizeof calculated[0]; ++i) {
        check((bool)(result.low <= calculated[i] && calculated[i] <= result.high),
              "the field calculation is in the range");
    }
    /* Less than two times the capacitance of a cylinder in a deep hole. */
    check((bool)(result.high <= 1.44e-12), "end of the range");
    /* A short via with a large hole, six planes and a pad on each layer. */
    const CpViaHole wide = {1000000, 1000000, 2500000, 2.0};
    check((bool)(cp_via_capacitance(&wide, &changed) && changed.low <= 0.162e-12
                 && 0.162e-12 <= changed.high),
          "more capacitance than a cylinder in a deep hole");
    /* A long via with a small hole and only one plane, near one end. */
    const CpViaHole one = {3200000, 650000, 910000, 20.0};
    check((bool)(cp_via_capacitance(&one, &changed) && changed.low <= 1.46e-12
                 && 1.46e-12 <= changed.high), "much less than the equation");
    other.permittivity = 2.35;
    check((bool)(cp_via_capacitance(&other, &changed)
                 && fabs(2.0 * changed.value - result.value) <= 1e-9 * result.value),
          "half of the permittivity");
    other = hole;
    other.length_nm = 800000;
    check((bool)(cp_via_capacitance(&other, &changed)
                 && fabs(2.0 * changed.value - result.value) <= 1e-9 * result.value),
          "half of the length");
}

/* The ends of the range of the model are in it. */
static void test_ends(void)
{
    CpViaPath path = {40000, 400000, 480000, 400000};
    CpCalcResult result;
    check(cp_via_inductance(&path, &result), "short via, near return via");
    path.length_nm = 8000000;
    check(cp_via_inductance(&path, &result), "long via");
    path.return_distance_nm = 0;
    check(cp_via_inductance(&path, &result), "long via without a return via");
    path.length_nm = 400000;
    check(cp_via_inductance(&path, &result), "short via without a return via");
    CpViaHole hole = {700000, 700000, 1750000, 2.0};
    check((bool)(cp_via_capacitance(&hole, &result) && result.low < result.value
                 && result.value < result.high), "short via, large hole");
    hole = (CpViaHole){3500000, 700000, 980000, 20.0};
    check((bool)(cp_via_capacitance(&hole, &result) && result.low < result.value
                 && result.value < result.high), "long via, small hole");
}

static void check_path(CpViaPath path, CpCalcReason reason, const char *subject)
{
    CpCalcResult result;
    check((bool)(!cp_via_inductance(&path, &result)
                 && result.state == CP_CALC_NOT_CHECKED && result.reason == reason
                 && !result.has_value && result.subject != NULL
                 && cp_text_is(result.subject, subject)), subject);
}

static void check_hole(CpViaHole hole, CpCalcReason reason, const char *subject)
{
    CpCalcResult result;
    check((bool)(!cp_via_capacitance(&hole, &result)
                 && result.state == CP_CALC_NOT_CHECKED && result.reason == reason
                 && !result.has_value && result.subject != NULL
                 && cp_text_is(result.subject, subject)), subject);
}

static void test_refusals(void)
{
    const CpCalcReason missing = CP_CALC_REASON_MISSING_INPUT;
    const CpCalcReason invalid = CP_CALC_REASON_INVALID_INPUT;
    const CpCalcReason outside = CP_CALC_REASON_OUTSIDE_MODEL_RANGE;
    check_path((CpViaPath){0, 400000, 0, 0}, missing, "via length");
    check_path((CpViaPath){1600000, 0, 0, 0}, missing, "via diameter");
    check_path((CpViaPath){1600000, -1, 0, 0}, invalid, "via diameter");
    check_path((CpViaPath){1600000, 400000, -1, 400000}, invalid,
               "return via distance");
    check_path((CpViaPath){1600000, 400000, 800000, 0}, missing,
               "return via diameter");
    check_path((CpViaPath){399999, 400000, 0, 0}, outside,
               "via length divided by its diameter");
    check_path((CpViaPath){8000001, 400000, 0, 0}, outside,
               "via length divided by its diameter");
    check_path((CpViaPath){8000001, 400000, 800000, 400000}, outside,
               "via length divided by its diameter");
    check_path((CpViaPath){39999, 400000, 800000, 400000}, outside,
               "via length divided by its diameter");
    check_path((CpViaPath){0, 400000, 800000, 400000}, missing, "via length");
    check_path((CpViaPath){1600000, 0, 800000, 400000}, missing, "via diameter");
    check_path((CpViaPath){1600000, 400000, 479999, 400000}, outside,
               "via distance divided by the sum of the radii");
    check_path((CpViaPath){1600000, 100000, 10000000, 98000}, outside,
               "via distance divided by the sum of the radii");
    check_path((CpViaPath){10000001, 600000, 0, 0}, outside, "dimension of the via");
    check_path((CpViaPath){10000001, 600000, 1200000, 600000}, outside,
               "dimension of the via");
    check_path((CpViaPath){10000, 9999, 20000, 10000}, outside,
               "dimension of the via");
    check_path((CpViaPath){9999, 10000, 0, 0}, outside, "dimension of the via");
    check_hole((CpViaHole){10000001, 2100000, 4000000, 4.3}, outside,
               "dimension of the via");
    check_hole((CpViaHole){100000, 99999, 150000, 4.3}, outside,
               "dimension of the via");
    check_hole((CpViaHole){0, 700000, 1300000, 4.3}, missing, "via length");
    check_hole((CpViaHole){1600000, 0, 1300000, 4.3}, missing, "pad diameter");
    check_hole((CpViaHole){1600000, 700000, 0, 4.3}, missing,
               "clearance hole diameter");
    check_hole((CpViaHole){1600000, 700000, 1300000, 0.0}, missing, "permittivity");
    check_hole((CpViaHole){1600000, 700000, 1300000, 0.5}, outside,
               "relative permittivity");
    check_hole((CpViaHole){1600000, 700000, 1300000, 1.9}, outside,
               "relative permittivity");
    check_hole((CpViaHole){1600000, 700000, 1300000, (double)NAN}, outside,
               "relative permittivity");
    check_hole((CpViaHole){1600000, 700000, 700000, 4.3}, outside,
               "clearance hole divided by the pad diameter");
    check_hole((CpViaHole){1600000, 700000, 1750001, 4.3}, outside,
               "clearance hole divided by the pad diameter");
    check_hole((CpViaHole){1600000, 700000, 979999, 4.3}, outside,
               "clearance hole divided by the pad diameter");
    check_hole((CpViaHole){1600000, 700000, 1300000, 20.1}, outside,
               "relative permittivity");
    check_hole((CpViaHole){699999, 700000, 1300000, 4.3}, outside,
               "via length divided by the pad diameter");
    check_hole((CpViaHole){3500001, 700000, 1300000, 4.3}, outside,
               "via length divided by the pad diameter");
}

static void test_null(void)
{
    const CpViaPath path = {1600000, 400000, 0, 0};
    const CpViaHole hole = {1600000, 700000, 1300000, 4.3};
    CpCalcResult result;
    check(!cp_via_inductance(&path, NULL), "no result");
    check(!cp_via_capacitance(&hole, NULL), "no result for the capacitance");
    check((bool)(!cp_via_inductance(NULL, &result)
                 && result.reason == CP_CALC_REASON_INVALID_INPUT), "no via");
    check((bool)(!cp_via_capacitance(NULL, &result)
                 && result.reason == CP_CALC_REASON_INVALID_INPUT), "no hole");
}

int main(void)
{
    test_measured();
    test_exact_loop();
    test_unknown_return();
    test_capacitance();
    test_ends();
    test_refusals();
    test_null();
    if (failures != 0) {
        printf("%d via checks failed\n", failures);
        return 1;
    }
    printf("via checks passed\n");
    return 0;
}
