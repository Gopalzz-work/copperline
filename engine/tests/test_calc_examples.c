/* Published examples for the calculators (test O9 of the specification). Each
 * calculator runs on an example and must agree with the published value. Then one
 * unit changes, and the calculator must not agree. */
#include <math.h>
#include <stdio.h>
#include "../src/calc.h"
#include "../src/calc_field.h"
#include "../src/calc_field_width.h"
#include "../src/calc_return.h"
#include "../src/calc_via.h"

enum { INPUT_CAP = 8 };

/* An input with its unit, and the wrong unit of a second run. NULL: no second run
 * for this input. */
typedef struct {
    double number;
    const char *unit;
    const char *wrong;
} Input;

typedef bool (*Calculate)(const double *values, CpCalcResult *result);

typedef struct {
    const char *name;
    Calculate calculate;
    Input inputs[INPUT_CAP];
    CpCalcUnit unit;
    double published;
    /* The accuracy of the publication and the effect of an input that it does not
     * have, as a ratio. */
    double tolerance;
    double exact;     /* The value must agree with it by this ratio. 0: the error
                       * range must agree. */
} Example;

static int failures = 0;
static CpFieldWork work;

static void check(bool ok, const char *name, const char *label)
{
    if (!ok) {
        failures++;
        printf("FAIL %s: %s\n", name, label);
    }
}

static int32_t nanometres(double metres)
{
    return (int32_t)lround(metres * 1e9);
}

/* Width, trace thickness, height, permittivity, lowest and highest frequency. */
static CpFieldTrace outer_trace(const double *in)
{
    CpFieldTrace trace = {.lower_count = 1U};
    trace.width_lower_nm = nanometres(in[0]);
    trace.width_upper_nm = nanometres(in[0]);
    trace.thickness_nm = nanometres(in[1]);
    trace.lower[0].thickness_nm = nanometres(in[2]);
    trace.lower[0].permittivity = in[3];
    trace.frequency_low_hz = in[4];
    trace.frequency_high_hz = in[5];
    return trace;
}

static bool microstrip(const double *in, CpCalcResult *result)
{
    const CpFieldTrace trace = outer_trace(in);
    CpFieldLine line;
    const bool ok = cp_field_line(&trace, &work, &line);
    *result = line.impedance;
    return ok;
}

static bool microstrip_delay(const double *in, CpCalcResult *result)
{
    const CpFieldTrace trace = outer_trace(in);
    CpFieldLine line;
    const bool ok = cp_field_line(&trace, &work, &line);
    *result = line.delay;
    return ok;
}

/* The width for an impedance of 75.3 ohm, from 0.1 mm to 3 mm. */
static bool microstrip_width(const double *in, CpCalcResult *result)
{
    const CpFieldTrace trace = outer_trace(in);
    const CpFieldGoal goal = {75.3, 0.05, 100000, 3000000};
    CpFieldWidth width;
    const bool ok = cp_field_width(&trace, &goal, &work, &width);
    *result = width.line.impedance;
    result->unit = CP_CALC_METRE;
    result->value = (double)width.width_nm * 1e-9;
    result->low = (double)width.low_nm * 1e-9;
    result->high = (double)width.high_nm * 1e-9;
    return ok;
}

/* The height is the distance to each of the two planes. */
static bool stripline(const double *in, CpCalcResult *result)
{
    CpFieldTrace trace = outer_trace(in);
    CpFieldLine line;
    trace.upper[0] = trace.lower[0];
    trace.upper_count = 1U;
    trace.upper_plane = true;
    trace.side_permittivity = in[3];
    const bool ok = cp_field_line(&trace, &work, &line);
    *result = line.impedance;
    return ok;
}

/* The last input is the gap. */
static bool differential(const double *in, CpCalcResult *result)
{
    CpFieldTrace trace = outer_trace(in);
    CpFieldLine line;
    trace.pair_gap_nm = nanometres(in[6]);
    const bool ok = cp_field_line(&trace, &work, &line);
    *result = line.impedance;
    return ok;
}

static bool common(const double *in, CpCalcResult *result)
{
    CpFieldTrace trace = outer_trace(in);
    CpFieldLine line;
    trace.pair_gap_nm = nanometres(in[6]);
    const bool ok = cp_field_line(&trace, &work, &line);
    *result = line.common;
    return ok;
}

static bool via_inductance(const double *in, CpCalcResult *result)
{
    const CpViaPath path = {nanometres(in[0]), nanometres(in[1]), 0, 0};
    return cp_via_inductance(&path, result);
}

static bool via_loop(const double *in, CpCalcResult *result)
{
    const CpViaPath path = {nanometres(in[0]), nanometres(in[1]),
                            nanometres(in[2]), nanometres(in[1])};
    return cp_via_inductance(&path, result);
}

static bool via_capacitance(const double *in, CpCalcResult *result)
{
    const CpViaHole hole = {nanometres(in[0]), nanometres(in[1]),
                            nanometres(in[2]), in[3]};
    return cp_via_capacitance(&hole, result);
}

/* Height, distance and frequency. The trace is thin and narrow. */
static bool return_within(const double *in, CpCalcResult *result)
{
    const CpReturnTrace trace = {10000, 5000, nanometres(in[0]), 0, 35000, in[2]};
    return cp_return_within(&trace, nanometres(in[1]), result);
}

/* Height to the plane, height to the other plane and frequency. */
static bool return_plane(const double *in, CpCalcResult *result)
{
    const CpReturnTrace trace = {10000, 5000, nanometres(in[0]),
                                 nanometres(in[1]), 35000, in[2]};
    return cp_return_plane(&trace, result);
}

static const Example examples[] = {
    /* Johnson and Graham, High-Speed Digital Design, 7.3 and 7.2. */
    {"via inductance", via_inductance,
     {{1.6, "mm", "mil"}, {0.41, "mm", "mil"}},
     CP_CALC_HENRY, 1.2e-9, 0.005, 0.005},
    {"via capacitance", via_capacitance,
     {{1.6, "mm", "mil"}, {0.71, "mm", "mil"}, {1.27, "mm", "mil"}, {4.7, "", NULL}},
     CP_CALC_FARAD, 0.53e-12, 0.01, 0.01},
    /* Johnson, High-Speed Digital Design Online Newsletter 6.08: measured. */
    {"via with a return via at 0.02 in", via_loop,
     {{40.0, "mil", "um"}, {10.0, "mil", "um"}, {20.0, "mil", "um"}},
     CP_CALC_HENRY, 0.54e-9, 0.01, 0.0},
    {"via with a return via at 0.12 in", via_loop,
     {{40.0, "mil", "um"}, {10.0, "mil", "um"}, {120.0, "mil", "um"}},
     CP_CALC_HENRY, 1.41e-9, 0.01, 0.0},
    /* Ott, Electromagnetic Compatibility Engineering, 10.6. */
    {"return current within 1 height", return_within,
     {{0.2, "mm", "mil"}, {0.2, "mm", "mil"}, {100.0, "MHz", "kHz"}},
     CP_CALC_RATIO, 0.50, 0.01, 0.01},
    {"return current within 3 heights", return_within,
     {{0.2, "mm", "mil"}, {0.6, "mm", "mil"}, {100.0, "MHz", "kHz"}},
     CP_CALC_RATIO, 0.80, 0.01, 0.01},
    {"return current within 20 heights", return_within,
     {{0.2, "mm", "mil"}, {4.0, "mm", "mil"}, {100.0, "MHz", "kHz"}},
     CP_CALC_RATIO, 0.97, 0.01, 0.01},
    {"return current in the near plane", return_plane,
     {{0.2, "mm", "mil"}, {0.6, "mm", "mil"}, {100.0, "MHz", "kHz"}},
     CP_CALC_RATIO, 0.75, 0.01, 0.01},
    {"return current in the far plane", return_plane,
     {{0.6, "mm", "mil"}, {0.2, "mm", "mil"}, {100.0, "MHz", "kHz"}},
     CP_CALC_RATIO, 0.25, 0.01, 0.01},
    /* Steer, Microwave and RF Design II, 3.5 example 2, 3.7 example 1 and 5.6
     * example 1. Their traces have no thickness. Here it is 3.5 um, which
     * decreases the impedance by about 1 %. The equation for the inner trace has
     * an error of 1 %: the exact value without thickness is 42.44 ohm. The delay
     * and the common impedance are from the same calculation as the example before
     * them, so one wrong unit is sufficient. */
    {"outer trace", microstrip,
     {{600.0, "um", "mil"}, {3.5, "um", "mil"}, {635.0, "um", "mil"},
      {4.1, "", NULL}, {5.0, "GHz", "MHz"}, {7.0, "GHz", "MHz"}},
     CP_CALC_OHM, 75.3, 0.003, 0.0},
    {"width of an outer trace", microstrip_width,
     {{600.0, "um", NULL}, {3.5, "um", NULL}, {635.0, "um", "mil"},
      {4.1, "", NULL}, {5.0, "GHz", NULL}, {7.0, "GHz", NULL}},
     CP_CALC_METRE, 600e-6, 0.0, 0.03},
    {"delay of an outer trace", microstrip_delay,
     {{600.0, "um", NULL}, {3.5, "um", NULL}, {635.0, "um", "mil"},
      {4.1, "", NULL}, {5.0, "GHz", NULL}, {7.0, "GHz", NULL}},
     CP_CALC_SECOND_PER_METRE, 5.7456e-9 /* sqrt(2.967) / c */, 0.003, 0.0},
    {"inner trace", stripline,
     {{0.5, "mm", "mil"}, {3.5, "um", "mil"}, {0.49825, "mm", "mil"},
      {5.6, "", NULL}, {5.0, "GHz", "MHz"}, {6.0, "GHz", "MHz"}},
     CP_CALC_OHM, 42.77, 0.015, 0.0},
    {"differential impedance", differential,
     {{500.0, "um", "mil"}, {3.5, "um", "mil"}, {500.0, "um", "mil"},
      {10.0, "", NULL}, {3.9, "GHz", "MHz"}, {4.1, "GHz", "MHz"},
      {250.0, "um", "mil"}},
     CP_CALC_OHM, 74.0, 0.01, 0.0},
    {"common impedance", common,
     {{500.0, "um", NULL}, {3.5, "um", NULL}, {500.0, "um", NULL},
      {10.0, "", NULL}, {3.9, "GHz", NULL}, {4.1, "GHz", NULL},
      {250.0, "um", "mil"}},
     CP_CALC_OHM, 29.5, 0.01, 0.0}
};

static CpCalcUnit kind_of(const char *unit)
{
    double out = 0.0;
    if (cp_calc_quantity(1.0, unit, CP_CALC_METRE, &out)) {
        return CP_CALC_METRE;
    }
    return cp_calc_quantity(1.0, unit, CP_CALC_HERTZ, &out) ? CP_CALC_HERTZ
                                                            : CP_CALC_RATIO;
}

/* wrong is the input that gets the wrong unit. INPUT_CAP: none. */
static bool read_inputs(const Example *example, size_t wrong, double *values)
{
    for (size_t i = 0U; i < (size_t)INPUT_CAP; ++i) {
        const Input *input = &example->inputs[i];
        const char *unit = i == wrong ? input->wrong : input->unit;
        values[i] = 0.0;
        if (unit != NULL
            && !cp_calc_quantity(input->number, unit, kind_of(unit), &values[i])) {
            return false;
        }
    }
    return true;
}

/* The published value, with its accuracy, is in the stated error range. */
static bool agrees(const Example *example, const CpCalcResult *result)
{
    const double margin = example->tolerance * example->published;
    return (bool)(result->state == CP_CALC_CALCULATED
                  && result->unit == example->unit
                  && result->low <= example->published + margin
                  && result->high >= example->published - margin
                  && (!(example->exact > 0.0)
                      || fabs(result->value - example->published)
                             <= example->exact * example->published));
}

static void run_example(const Example *example)
{
    double values[INPUT_CAP];
    CpCalcResult result;
    size_t changed = 0U;
    check(read_inputs(example, (size_t)INPUT_CAP, values), example->name, "inputs");
    check(example->calculate(values, &result), example->name, "calculated");
    check(agrees(example, &result), example->name, "agrees with the publication");
    for (size_t i = 0U; i < (size_t)INPUT_CAP; ++i) {
        if (example->inputs[i].wrong != NULL) {
            changed++;
            check(read_inputs(example, i, values), example->name, "wrong inputs");
            (void)example->calculate(values, &result);
            check(!agrees(example, &result), example->name,
                  "a wrong unit does not agree");
        }
    }
    check((bool)(changed > 0U), example->name, "has an input with a unit");
}

int main(void)
{
    for (size_t i = 0U; i < sizeof examples / sizeof examples[0]; ++i) {
        run_example(&examples[i]);
    }
    if (failures != 0) {
        printf("%d published examples failed\n", failures);
        return 1;
    }
    printf("published examples passed\n");
    return 0;
}
