/* Unit tests for the shared result of the physics calculators. */
#include <math.h>
#include <stdio.h>
#include "../src/calc.h"
#include "../src/text.h"

static int failures = 0;

static const CpCalcLimit limits[] = {
    {"height", CP_CALC_METRE, 1e-5, 1e-2}
};
static const CpCalcModel model = {
    "test.v1", "method", "source", "error", CP_CALC_ERROR_ESTIMATE, limits,
    sizeof limits / sizeof limits[0]
};

static void check(bool ok, const char *label)
{
    if (!ok) {
        failures++;
        printf("FAIL %s\n", label);
    }
}

static bool near(double value, double expected)
{
    return (bool)(fabs(value - expected) <= 1e-12 * fabs(expected));
}

static void test_units(void)
{
    double out = 0.0;
    int32_t nm = 0;
    check((bool)(cp_calc_quantity(1.0, "mil", CP_CALC_METRE, &out)
                 && near(out, 2.54e-5)), "mil to metres");
    check((bool)(cp_calc_quantity(1.9, "mohm/cm", CP_CALC_OHM_PER_METRE, &out)
                 && near(out, 0.19)), "resistance for each length");
    check((bool)(cp_calc_quantity(4.7, "", CP_CALC_RATIO, &out)
                 && near(out, 4.7)), "ratio");
    check(!cp_calc_quantity(1.0, "nH", CP_CALC_FARAD, &out), "other kind");
    check(!cp_calc_quantity(1.0, "mm", CP_CALC_RATIO, &out), "ratio with a unit");
    check(!cp_calc_quantity(1.0, "", CP_CALC_METRE, &out), "length without a unit");
    check(!cp_calc_quantity(1.0, "MM", CP_CALC_METRE, &out), "unknown unit");
    check(!cp_calc_quantity((double)NAN, "mm", CP_CALC_METRE, &out), "NaN");
    check(!cp_calc_quantity((double)INFINITY, "mm", CP_CALC_METRE, &out), "infinity");
    check(!cp_calc_quantity(1.0, NULL, CP_CALC_METRE, &out), "no unit");
    check((bool)(cp_calc_express(2.5e7, CP_CALC_AMPERE_PER_SQUARE_METRE, "A/mm2",
                                 &out) && near(out, 25.0)), "unit of a report");
    check(!cp_calc_express(1.0, CP_CALC_OHM, "nH", &out), "other kind in a report");
    check((bool)(!cp_calc_express((double)NAN, CP_CALC_OHM, "ohm", &out)
                 && near(out, 25.0)), "a refused conversion changes nothing");
    check((bool)(cp_calc_length_nm(63.0, "mil", &nm) && nm == 1600200),
          "length in nanometres");
    check((bool)(cp_calc_length_nm(-0.41, "mm", &nm) && nm == -410000),
          "negative length");
    check((bool)(cp_calc_length_nm(2147.483637, "mm", &nm) && nm == 2147483637),
          "largest coordinate");
    check(!cp_calc_length_nm(2147.483638, "mm", &nm), "above the largest coordinate");
    for (int i = 1; i < (int)CP_CALC_UNIT_COUNT; ++i) {
        const char *text = cp_calc_unit_text((CpCalcUnit)i);
        check((bool)(text[0] != '\0'
                     && cp_calc_quantity(3.0, text, (CpCalcUnit)i, &out)
                     && near(out, 3.0)), "each unit has a name with the factor 1");
    }
    check(cp_text_is(cp_calc_unit_text(CP_CALC_RATIO), ""), "name of a ratio");
    check(cp_text_is(cp_calc_unit_text(CP_CALC_UNIT_COUNT), ""), "unknown unit name");
}

static void test_result(void)
{
    CpCalcResult r = {0};
    check((bool)(r.state == CP_CALC_NOT_CHECKED && !r.has_value),
          "a zeroed result is not checked");
    cp_calc_start(&r, &model, CP_CALC_OHM);
    check((bool)(cp_calc_require(&r, &limits[0], 1e-5)
                 && cp_calc_require(&r, &limits[0], 1e-2)), "both ends are valid");
    check((bool)(cp_calc_finish(&r, 50.0, 49.0, 51.0)
                 && r.state == CP_CALC_CALCULATED && r.has_value
                 && r.reason == CP_CALC_REASON_NONE && r.model == &model),
          "calculated");
    check(!cp_calc_finish(&r, 60.0, 59.0, 61.0), "finish only one time");
    check(near(r.value, 50.0), "the first value stays");

    cp_calc_start(&r, &model, CP_CALC_OHM);
    check(!cp_calc_require(&r, &limits[0], 2e-2), "outside the range");
    cp_calc_refuse(&r, CP_CALC_REASON_MISSING_INPUT, "frequency");
    check((bool)(!cp_calc_finish(&r, 50.0, 49.0, 51.0) && !r.has_value
                 && r.state == CP_CALC_NOT_CHECKED
                 && r.reason == CP_CALC_REASON_OUTSIDE_MODEL_RANGE
                 && cp_text_is(r.subject, "height") && near(r.given, 2e-2)
                 && near(r.limit.high, 1e-2)), "the first reason stays, no value");
    cp_calc_start(&r, &model, CP_CALC_OHM);
    check(!cp_calc_require(&r, &limits[0], (double)NAN), "NaN is outside");

    cp_calc_start(&r, &model, CP_CALC_OHM);
    cp_calc_refuse(&r, CP_CALC_REASON_MISSING_INPUT, "frequency");
    check((bool)(!cp_calc_finish(&r, 50.0, 49.0, 51.0) && r.has_value
                 && r.state == CP_CALC_NOT_CHECKED),
          "a missing input keeps a guide value");
    const double bad[][3] = {
        {(double)NAN, 1.0, 2.0}, {1.0, (double)-INFINITY, 2.0},
        {1.0, 0.5, (double)INFINITY}, {1.0, 1.5, 2.0}, {3.0, 1.0, 2.0}
    };
    for (size_t i = 0U; i < sizeof bad / sizeof bad[0]; ++i) {
        cp_calc_start(&r, &model, CP_CALC_OHM);
        check((bool)(!cp_calc_finish(&r, bad[i][0], bad[i][1], bad[i][2])
                     && !r.has_value && r.state == CP_CALC_NOT_CHECKED
                     && r.reason == CP_CALC_REASON_NOT_CONVERGED),
              "a value outside its own error range is no result");
    }
    for (int i = 0; i < (int)CP_CALC_REASON_COUNT; ++i) {
        check(!cp_text_is(cp_calc_reason_text((CpCalcReason)i), "unknown"),
              "each reason has a word");
    }
    check(cp_text_is(cp_calc_reason_text(CP_CALC_REASON_COUNT), "unknown"),
          "unknown reason");
}

static void test_judge(void)
{
    static const struct {
        bool has_min;
        bool has_max;
        double min;
        double max;
        CpCalcVerdict verdict;
    } cases[] = {
        {true, true, 45.0, 55.0, CP_CALC_VERDICT_PASS},
        {true, true, 49.0, 51.0, CP_CALC_VERDICT_PASS},
        {true, true, 49.5, 55.0, CP_CALC_VERDICT_UNDECIDED},
        {true, true, 45.0, 50.5, CP_CALC_VERDICT_UNDECIDED},
        {true, false, 51.0, 0.0, CP_CALC_VERDICT_UNDECIDED},
        {true, false, 51.1, 0.0, CP_CALC_VERDICT_FAIL},
        {false, true, 0.0, 48.9, CP_CALC_VERDICT_FAIL},
        {false, true, 0.0, 51.0, CP_CALC_VERDICT_PASS},
        {false, false, 0.0, 0.0, CP_CALC_VERDICT_NOT_CHECKED},
        {true, true, 55.0, 45.0, CP_CALC_VERDICT_NOT_CHECKED},
        {true, true, (double)NAN, 55.0, CP_CALC_VERDICT_NOT_CHECKED},
        {false, true, 0.0, (double)NAN, CP_CALC_VERDICT_NOT_CHECKED}
    };
    CpCalcResult r = {0};
    CpCalcBounds bounds = {CP_CALC_OHM, false, true, 0.0, 100.0};
    check(cp_calc_judge(&r, &bounds) == CP_CALC_VERDICT_NOT_CHECKED,
          "a zeroed result never passes");
    cp_calc_start(&r, &model, CP_CALC_OHM);
    cp_calc_refuse(&r, CP_CALC_REASON_MISSING_INPUT, "frequency");
    (void)cp_calc_finish(&r, 50.0, 49.0, 51.0);
    check(cp_calc_judge(&r, &bounds) == CP_CALC_VERDICT_NOT_CHECKED,
          "a guide value never passes");
    cp_calc_start(&r, &model, CP_CALC_OHM);
    check(cp_calc_finish(&r, 50.0, 49.0, 51.0), "value to judge");
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        bounds.has_min = cases[i].has_min;
        bounds.has_max = cases[i].has_max;
        bounds.min = cases[i].min;
        bounds.max = cases[i].max;
        check(cp_calc_judge(&r, &bounds) == cases[i].verdict, "verdict");
    }
    bounds = (CpCalcBounds){CP_CALC_HENRY, true, true, 45.0, 55.0};
    check(cp_calc_judge(&r, &bounds) == CP_CALC_VERDICT_NOT_CHECKED,
          "a limit in another unit never passes");
}

int main(void)
{
    test_units();
    test_result();
    test_judge();
    if (failures != 0) {
        printf("%d calculation checks failed\n", failures);
        return 1;
    }
    printf("calculation checks passed\n");
    return 0;
}
