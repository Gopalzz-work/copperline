/* Unit tests for the shared result of the physics calculators. */
#include <math.h>
#include <stdio.h>
#include "../src/calc.h"
#include "../src/text.h"

static int failures = 0;

enum { HEIGHT = 0, RATIO = 1 };

static const CpCalcLimit limits[] = {
    {"height", CP_CALC_METRE, 1e-5, 1e-2},
    {"ratio", CP_CALC_RATIO, 0.5, 2.0}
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

/* Each unit name with the value of 1 in the unit without a prefix. The numbers
 * come from the definitions, not from calc.c. */
static void test_unit_names(void)
{
    static const struct {
        const char *text;
        CpCalcUnit unit;
        double count; /* This number of units makes total. */
        double total;
    } names[] = {
        {"m", CP_CALC_METRE, 1.0, 1.0},
        {"mm", CP_CALC_METRE, 1000.0, 1.0},
        {"um", CP_CALC_METRE, 1000000.0, 1.0},
        {"nm", CP_CALC_METRE, 1000000000.0, 1.0},
        {"in", CP_CALC_METRE, 10000.0, 254.0},
        {"mil", CP_CALC_METRE, 10000000.0, 254.0},
        {"m2", CP_CALC_SQUARE_METRE, 1.0, 1.0},
        {"mm2", CP_CALC_SQUARE_METRE, 1000000.0, 1.0},
        {"mil2", CP_CALC_SQUARE_METRE, 1550003.1000062, 0.001},
        {"s", CP_CALC_SECOND, 1.0, 1.0},
        {"ns", CP_CALC_SECOND, 1000000000.0, 1.0},
        {"ps", CP_CALC_SECOND, 1000000000000.0, 1.0},
        {"Hz", CP_CALC_HERTZ, 1.0, 1.0},
        {"kHz", CP_CALC_HERTZ, 1.0, 1000.0},
        {"MHz", CP_CALC_HERTZ, 1.0, 1000000.0},
        {"GHz", CP_CALC_HERTZ, 1.0, 1000000000.0},
        {"V", CP_CALC_VOLT, 1.0, 1.0},
        {"mV", CP_CALC_VOLT, 1000.0, 1.0},
        {"uV", CP_CALC_VOLT, 1000000.0, 1.0},
        {"A", CP_CALC_AMPERE, 1.0, 1.0},
        {"mA", CP_CALC_AMPERE, 1000.0, 1.0},
        {"W", CP_CALC_WATT, 1.0, 1.0},
        {"mW", CP_CALC_WATT, 1000.0, 1.0},
        {"ohm", CP_CALC_OHM, 1.0, 1.0},
        {"mohm", CP_CALC_OHM, 1000.0, 1.0},
        {"uohm", CP_CALC_OHM, 1000000.0, 1.0},
        {"H", CP_CALC_HENRY, 1.0, 1.0},
        {"uH", CP_CALC_HENRY, 1000000.0, 1.0},
        {"nH", CP_CALC_HENRY, 1000000000.0, 1.0},
        {"pH", CP_CALC_HENRY, 1000000000000.0, 1.0},
        {"F", CP_CALC_FARAD, 1.0, 1.0},
        {"nF", CP_CALC_FARAD, 1000000000.0, 1.0},
        {"pF", CP_CALC_FARAD, 1000000000000.0, 1.0},
        {"degC", CP_CALC_DEGC, 1.0, 1.0},
        {"K", CP_CALC_KELVIN, 1.0, 1.0},
        {"1/K", CP_CALC_PER_KELVIN, 1.0, 1.0},
        {"ohm m", CP_CALC_OHM_METRE, 1.0, 1.0},
        {"nohm m", CP_CALC_OHM_METRE, 1000000000.0, 1.0},
        {"ohm/m", CP_CALC_OHM_PER_METRE, 1.0, 1.0},
        {"mohm/cm", CP_CALC_OHM_PER_METRE, 10.0, 1.0},
        {"H/m", CP_CALC_HENRY_PER_METRE, 1.0, 1.0},
        {"nH/mm", CP_CALC_HENRY_PER_METRE, 1000000.0, 1.0},
        {"F/m", CP_CALC_FARAD_PER_METRE, 1.0, 1.0},
        {"pF/mm", CP_CALC_FARAD_PER_METRE, 1000000000.0, 1.0},
        {"s/m", CP_CALC_SECOND_PER_METRE, 1.0, 1.0},
        {"ps/mm", CP_CALC_SECOND_PER_METRE, 1000000000.0, 1.0},
        {"A/m2", CP_CALC_AMPERE_PER_SQUARE_METRE, 1.0, 1.0},
        {"A/mm2", CP_CALC_AMPERE_PER_SQUARE_METRE, 1.0, 1000000.0},
        {"W/(m K)", CP_CALC_WATT_PER_METRE_KELVIN, 1.0, 1.0},
        {"W/(m2 K)", CP_CALC_WATT_PER_SQUARE_METRE_KELVIN, 1.0, 1.0},
        {"K/W", CP_CALC_KELVIN_PER_WATT, 1.0, 1.0}
    };
    for (size_t i = 0U; i < sizeof names / sizeof names[0]; ++i) {
        double out = 0.0;
        const bool read = cp_calc_quantity(names[i].count, names[i].text,
                                           names[i].unit, &out);
        check((bool)(read && near(out, names[i].total)), names[i].text);
        const bool shown = cp_calc_express(names[i].total, names[i].unit,
                                           names[i].text, &out);
        check((bool)(shown && near(out, names[i].count)), names[i].text);
    }
}

static const CpCalcBounds wide = {CP_CALC_OHM, false, true, 0.0, 100.0};

static bool not_checked(const CpCalcResult *r, CpCalcReason reason, bool value)
{
    return (bool)(r->state == CP_CALC_NOT_CHECKED && r->reason == reason
                  && r->has_value == value
                  && cp_calc_judge(r, &wide) == CP_CALC_VERDICT_NOT_CHECKED);
}

/* Start a result and examine all limits with correct inputs. */
static CpCalcResult ready(void)
{
    CpCalcResult r = {0};
    cp_calc_start(&r, &model, CP_CALC_OHM);
    check(cp_calc_require(&r, HEIGHT, 1e-3), "height inside");
    check(cp_calc_require(&r, RATIO, 1.0), "ratio inside");
    return r;
}

static CpCalcResult calculated(void)
{
    CpCalcResult r = ready();
    check(cp_calc_finish(&r, 50.0, 49.0, 51.0), "finish");
    return r;
}

static void test_result(void)
{
    CpCalcResult r = {0};
    check(not_checked(&r, CP_CALC_REASON_UNFINISHED, false), "zeroed result");
    check((bool)(!cp_calc_finish(&r, 50.0, 49.0, 51.0)
                 && not_checked(&r, CP_CALC_REASON_UNFINISHED, false)),
          "finish without start");
    r = calculated();
    check((bool)(r.state == CP_CALC_CALCULATED && r.has_value
                 && r.reason == CP_CALC_REASON_NONE && r.model == &model
                 && cp_calc_judge(&r, &wide) == CP_CALC_VERDICT_PASS), "calculated");
    check((bool)(!cp_calc_finish(&r, 50.0, 49.0, 51.0)
                 && not_checked(&r, CP_CALC_REASON_UNFINISHED, false)),
          "finish only one time");

    cp_calc_start(&r, &model, CP_CALC_OHM);
    check((bool)(cp_calc_require(&r, HEIGHT, 1e-5)
                 && cp_calc_require(&r, HEIGHT, 1e-2)), "both ends are valid");
    check(cp_calc_judge(&r, &wide) == CP_CALC_VERDICT_NOT_CHECKED, "open result");
    check((bool)(!cp_calc_finish(&r, 50.0, 49.0, 51.0)
                 && not_checked(&r, CP_CALC_REASON_UNFINISHED, false)),
          "one limit is not examined");

    for (int i = 0; i < 7; ++i) {
        CpCalcModel other = model;
        const char **const texts[] = {&other.id, &other.method, &other.source,
                                      &other.error};
        if (i < 4) {
            *texts[i] = i == 1 ? "" : NULL;
        } else if (i == 4) {
            other.limit_count = (size_t)CP_CALC_LIMIT_CAP + 1U;
        } else {
            other.limits = NULL;
        }
        cp_calc_start(&r, i == 6 ? NULL : &other, CP_CALC_OHM);
        check(not_checked(&r, CP_CALC_REASON_UNFINISHED, false), "no usable model");
        check((bool)(!cp_calc_require(&r, HEIGHT, 1e-3)
                     && !cp_calc_finish(&r, 50.0, 49.0, 51.0)
                     && not_checked(&r, CP_CALC_REASON_UNFINISHED, false)),
              "a calculation without a usable model");
    }
    cp_calc_start(&r, &model, CP_CALC_UNIT_COUNT);
    check(r.state == CP_CALC_NOT_CHECKED, "unknown unit");

    const double bad[][3] = {
        {(double)NAN, 1.0, 2.0}, {1.0, (double)-INFINITY, 2.0},
        {1.0, 0.5, (double)INFINITY}, {1.0, 1.5, 2.0}, {3.0, 1.0, 2.0}
    };
    for (size_t i = 0U; i < sizeof bad / sizeof bad[0]; ++i) {
        r = ready();
        check((bool)(!cp_calc_finish(&r, bad[i][0], bad[i][1], bad[i][2])
                     && not_checked(&r, CP_CALC_REASON_NOT_CONVERGED, false)),
              "a value outside its own error range is no result");
    }
    for (int i = 0; i < (int)CP_CALC_REASON_COUNT; ++i) {
        check(!cp_text_is(cp_calc_reason_text((CpCalcReason)i), "unknown"),
              "each reason has a word");
    }
    check(cp_text_is(cp_calc_reason_text(CP_CALC_REASON_COUNT), "unknown"),
          "unknown reason");
}

/* Each refusal, before or after finish, leaves a result that cannot pass. */
static void test_refuse(void)
{
    const CpCalcLimit band = {"frequency", CP_CALC_HERTZ, 1e6, 1e9};
    for (int after = 0; after < 2; ++after) {
        for (int i = -1; i <= (int)CP_CALC_REASON_COUNT; ++i) {
            CpCalcResult r = after == 1 ? calculated() : ready();
            const bool plain = (bool)(i > (int)CP_CALC_REASON_NONE
                && i < (int)CP_CALC_REASON_COUNT
                && i != (int)CP_CALC_REASON_OUTSIDE_MODEL_RANGE);
            const CpCalcReason kept = plain ? (CpCalcReason)i
                                            : CP_CALC_REASON_UNFINISHED;
            cp_calc_refuse(&r, (CpCalcReason)i, "input");
            check((bool)(!cp_calc_finish(&r, 50.0, 49.0, 51.0)
                         && not_checked(&r, kept,
                                kept == CP_CALC_REASON_MISSING_INPUT)),
                  "refusal");
        }
        CpCalcResult r = after == 1 ? calculated() : ready();
        check(!cp_calc_require(&r, RATIO, 2.5), "outside a limit");
        check((bool)(!cp_calc_finish(&r, 50.0, 49.0, 51.0)
                     && not_checked(&r, CP_CALC_REASON_OUTSIDE_MODEL_RANGE, false)
                     && cp_text_is(r.subject, "ratio") && near(r.given, 2.5)
                     && near(r.limit.high, 2.0)), "the range and the input");
        r = after == 1 ? calculated() : ready();
        check((bool)(!cp_calc_require_range(&r, &band, 1e10)
                     && !cp_calc_finish(&r, 50.0, 49.0, 51.0)
                     && not_checked(&r, CP_CALC_REASON_OUTSIDE_MODEL_RANGE, false)
                     && cp_text_is(r.subject, "frequency")), "other range");
        r = after == 1 ? calculated() : ready();
        check((bool)(!cp_calc_require_range(&r, NULL, 1.0)
                     && !cp_calc_finish(&r, 50.0, 49.0, 51.0)
                     && not_checked(&r, CP_CALC_REASON_UNFINISHED, false)),
              "no range");
        r = after == 1 ? calculated() : ready();
        check((bool)(!cp_calc_require(&r, 2U, 1.0)
                     && !cp_calc_finish(&r, 50.0, 49.0, 51.0)
                     && not_checked(&r, CP_CALC_REASON_UNFINISHED, false)),
              "unknown limit");
        r = after == 1 ? calculated() : ready();
        check((bool)(!cp_calc_require(&r, HEIGHT, (double)NAN)
                     && not_checked(&r, CP_CALC_REASON_OUTSIDE_MODEL_RANGE, false)),
              "NaN is outside");
        const CpCalcLimit no_end = {"height", CP_CALC_METRE, 0.0, (double)INFINITY};
        r = after == 1 ? calculated() : ready();
        check((bool)(!cp_calc_require_range(&r, &no_end, (double)INFINITY)
                     && not_checked(&r, CP_CALC_REASON_OUTSIDE_MODEL_RANGE, false)),
              "an infinite input is outside");
    }
}

static void test_priority(void)
{
    CpCalcResult r = ready();
    cp_calc_refuse(&r, CP_CALC_REASON_MISSING_INPUT, "frequency");
    check(!cp_calc_finish(&r, 50.0, 49.0, 51.0), "guide value");
    check((bool)(not_checked(&r, CP_CALC_REASON_MISSING_INPUT, true)
                 && near(r.value, 50.0)), "a missing input keeps a guide value");
    check(!cp_calc_require(&r, HEIGHT, 2e-2), "outside after a missing input");
    check((bool)(not_checked(&r, CP_CALC_REASON_OUTSIDE_MODEL_RANGE, false)
                 && cp_text_is(r.subject, "height")),
          "a stronger reason removes the guide value");
    cp_calc_refuse(&r, CP_CALC_REASON_MISSING_INPUT, "frequency");
    cp_calc_refuse(&r, CP_CALC_REASON_NOT_CONVERGED, NULL);
    check((bool)(!cp_calc_finish(&r, 50.0, 49.0, 51.0)
                 && not_checked(&r, CP_CALC_REASON_OUTSIDE_MODEL_RANGE, false)
                 && cp_text_is(r.subject, "height")), "the first reason stays");

    r = ready();
    cp_calc_refuse(&r, CP_CALC_REASON_MISSING_INPUT, "height");
    check((bool)(!cp_calc_finish(&r, (double)NAN, (double)NAN, (double)NAN)
                 && not_checked(&r, CP_CALC_REASON_MISSING_INPUT, false)
                 && cp_text_is(r.subject, "height")),
          "a missing input keeps its name without a value");
}

/* A result from parts has the reason of the part that is not calculated. */
static void test_parts(void)
{
    for (int i = (int)CP_CALC_REASON_MISSING_INPUT; i < (int)CP_CALC_REASON_COUNT;
         ++i) {
        if (i == (int)CP_CALC_REASON_OUTSIDE_MODEL_RANGE) {
            continue;
        }
        CpCalcResult source = ready();
        CpCalcResult sum = ready();
        cp_calc_refuse(&source, (CpCalcReason)i, "copper");
        check((bool)(!cp_calc_use(&sum, &source)
                     && !cp_calc_finish(&sum, 50.0, 49.0, 51.0)
                     && not_checked(&sum, (CpCalcReason)i,
                                    i == (int)CP_CALC_REASON_MISSING_INPUT)
                     && cp_text_is(sum.subject, "copper")),
              "reason and subject of a part");
    }
    CpCalcResult r = ready();
    check(!cp_calc_require(&r, HEIGHT, 2e-2), "a part outside");
    CpCalcResult part = ready();
    CpCalcResult whole = ready();
    check((bool)(!cp_calc_use(&whole, &part)
                 && !cp_calc_finish(&whole, 50.0, 49.0, 51.0)
                 && not_checked(&whole, CP_CALC_REASON_UNFINISHED, false)),
          "a part that is not finished");
    whole = ready();
    check((bool)(!cp_calc_use(&whole, NULL)
                 && !cp_calc_finish(&whole, 50.0, 49.0, 51.0)
                 && not_checked(&whole, CP_CALC_REASON_UNFINISHED, false)),
          "no part");
    whole = ready();
    check((bool)(!cp_calc_use(&whole, &r)
                 && not_checked(&whole, CP_CALC_REASON_OUTSIDE_MODEL_RANGE, false)
                 && near(whole.given, 2e-2) && near(whole.limit.high, 1e-2)),
          "a part outside its range");
    part = calculated();
    whole = ready();
    check((bool)(cp_calc_use(&whole, &part)
                 && cp_calc_finish(&whole, 50.0, 49.0, 51.0)), "a part with a value");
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
        {true, true, 50.5, 55.0, CP_CALC_VERDICT_UNDECIDED},
        {true, true, 45.0, 50.5, CP_CALC_VERDICT_UNDECIDED},
        {false, true, 0.0, 49.5, CP_CALC_VERDICT_UNDECIDED},
        {true, false, 51.0, 0.0, CP_CALC_VERDICT_UNDECIDED},
        {true, false, 51.1, 0.0, CP_CALC_VERDICT_FAIL},
        {false, true, 0.0, 48.9, CP_CALC_VERDICT_FAIL},
        {false, true, 0.0, 51.0, CP_CALC_VERDICT_PASS},
        {false, false, 0.0, 0.0, CP_CALC_VERDICT_NOT_CHECKED},
        {true, true, 55.0, 45.0, CP_CALC_VERDICT_NOT_CHECKED},
        {true, true, (double)NAN, 55.0, CP_CALC_VERDICT_NOT_CHECKED},
        {true, false, (double)-INFINITY, 0.0, CP_CALC_VERDICT_NOT_CHECKED},
        {false, true, 0.0, (double)NAN, CP_CALC_VERDICT_NOT_CHECKED},
        {false, true, 0.0, (double)INFINITY, CP_CALC_VERDICT_NOT_CHECKED}
    };
    const CpCalcResult r = calculated();
    CpCalcBounds bounds = wide;
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        bounds.has_min = cases[i].has_min;
        bounds.has_max = cases[i].has_max;
        bounds.min = cases[i].min;
        bounds.max = cases[i].max;
        check(cp_calc_judge(&r, &bounds) == cases[i].verdict, "verdict");
    }
    bounds = wide;
    bounds.unit = CP_CALC_HENRY;
    check(cp_calc_judge(&r, &bounds) == CP_CALC_VERDICT_NOT_CHECKED,
          "a limit in another unit never passes");
}

int main(void)
{
    test_units();
    test_unit_names();
    test_result();
    test_refuse();
    test_priority();
    test_parts();
    test_judge();
    if (failures != 0) {
        printf("%d calculation checks failed\n", failures);
        return 1;
    }
    printf("calculation checks passed\n");
    return 0;
}
