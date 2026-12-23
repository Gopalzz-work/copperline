/* Unit tests for the impedance of traces: exact solutions, an independent
 * solution, the effect of each input and the refusals. */
#include <math.h>
#include <stdio.h>
#include "../src/calc.h"
#include "../src/calc_field.h"
#include "../src/calc_field_grid.h"
#include "../src/calc_field_solve.h"
#include "../src/text.h"

static int failures = 0;
static CpFieldWork work;

static const double pi = 3.14159265358979323846;
static const double light_speed = 299792458.0;

static void check(bool ok, const char *label)
{
    if (!ok) {
        failures++;
        printf("FAIL %s\n", label);
    }
}

static bool holds(const CpCalcResult *result, double value)
{
    return (bool)(result->low <= value && value <= result->high);
}

static CpFieldTrace outer_trace(void)
{
    const CpFieldTrace trace = {
        .width_lower_nm = 390000, .width_upper_nm = 390000,
        .thickness_nm = 35000, .lower = {{200000, 4.3}}, .lower_count = 1U,
        .frequency_low_hz = 2e8, .frequency_high_hz = 5e9
    };
    return trace;
}

static CpFieldTrace inner_trace(void)
{
    const CpFieldTrace trace = {
        .width_lower_nm = 120000, .width_upper_nm = 110000,
        .thickness_nm = 17000, .pair_gap_nm = 150000,
        .lower = {{200000, 4.5}}, .lower_count = 1U,
        .upper = {{400000, 4.2}}, .upper_count = 1U, .upper_plane = true,
        .side_permittivity = 4.0, .frequency_low_hz = 5e8,
        .frequency_high_hz = 5e9
    };
    return trace;
}

/* The line without its frequencies. The range has only the error of the grid. */
static CpFieldLine without_frequency(CpFieldTrace trace)
{
    CpFieldLine line;
    trace.frequency_low_hz = 0.0;
    trace.frequency_high_hz = 0.0;
    check((bool)(!cp_field_line(&trace, &work, &line) && line.impedance.has_value),
          "a line without frequencies can only guide");
    return line;
}

/* Cohn: a trace in the middle between two planes, wide compared with the
 * distance. The two edges then have no effect on each other. */
static void test_exact_edge(void)
{
    static const int32_t thicknesses[] = {50000, 200000, 500000};
    for (size_t i = 0U; i < sizeof thicknesses / sizeof thicknesses[0]; ++i) {
        const int32_t height = (1000000 - thicknesses[i]) / 2;
        const CpFieldTrace trace = {
            .width_lower_nm = 3000000, .width_upper_nm = 3000000,
            .thickness_nm = thicknesses[i], .lower = {{height, 1.0}},
            .lower_count = 1U, .upper = {{height, 1.0}}, .upper_count = 1U,
            .upper_plane = true, .side_permittivity = 1.0
        };
        const double x = (double)thicknesses[i] / 1e6;
        const double a = 1.0 / (1.0 - x);
        const double edge = (2.0 * a * log(a + 1.0) - (a - 1.0) * log(a * a - 1.0))
                            / pi;
        const double exact = 4.0 * 3.0 * a + 4.0 * edge;
        CpFieldRange range = {0.0, 0.0};
        check(cp_field_grid_build(&trace, &work.grid), "grid of a wide trace");
        check(cp_field_solve(&trace, CP_FIELD_SINGLE, true, &work, &range),
              "solution of a wide trace");
        check((bool)(range.low <= exact && exact <= range.high),
              "the exact capacitance is between the bounds");
        check((bool)(range.high <= range.low * 1.003), "the bounds are near");
    }
}

/* More width adds the field of a flat capacitor with the layers in series. */
static void test_exact_layers(void)
{
    CpFieldTrace trace = {
        .width_lower_nm = 2000000, .width_upper_nm = 2000000,
        .thickness_nm = 35000, .lower = {{100000, 2.0}, {50000, 8.0}},
        .lower_count = 2U, .upper = {{60000, 3.0}, {90000, 6.0}},
        .upper_count = 2U, .upper_plane = true, .side_permittivity = 4.0
    };
    CpFieldRange first = {0.0, 0.0};
    CpFieldRange second = {0.0, 0.0};
    check((bool)(cp_field_grid_build(&trace, &work.grid)
                 && cp_field_solve(&trace, CP_FIELD_SINGLE, false, &work, &first)),
          "solution of layers");
    trace.width_lower_nm += 1000000;
    trace.width_upper_nm += 1000000;
    check((bool)(cp_field_grid_build(&trace, &work.grid)
                 && cp_field_solve(&trace, CP_FIELD_SINGLE, false, &work, &second)),
          "solution of wider layers");
    const double added = 1.0 / (0.1 / 2.0 + 0.05 / 8.0)
                         + 1.0 / (0.06 / 3.0 + 0.09 / 6.0);
    check((bool)(second.low - first.high <= added && added <= second.high - first.low),
          "layers in series");
    check((bool)(fabs((second.low + second.high - first.low - first.high) / 2.0
                      - added) <= 0.001 * added), "layers in series, middle");
}

/* The expected values come from a separate boundary-element calculation, which
 * has charge on the surfaces and no grid. */
static void test_independent(void)
{
    CpFieldTrace trace = outer_trace();
    CpFieldLine line = without_frequency(trace);
    check(holds(&line.impedance, 47.747), "outer trace");
    trace.width_upper_nm = 360000;
    line = without_frequency(trace);
    check(holds(&line.impedance, 48.280), "outer trace with inclined sides");
    trace.coat = (CpFieldCoat){30000, 15000, 3.8};
    line = without_frequency(trace);
    check(holds(&line.impedance, 46.746), "outer trace with solder mask");
    trace = outer_trace();
    trace.width_lower_nm = 200000;
    trace.width_upper_nm = 200000;
    trace.lower[0].thickness_nm = 150000;
    trace.pair_gap_nm = 150000;
    line = without_frequency(trace);
    check((bool)(line.pair && holds(&line.impedance, 2.0 * 47.471)),
          "differential impedance of an outer pair");
    check(holds(&line.common, 66.604 / 2.0), "common impedance of an outer pair");
    line = without_frequency(inner_trace());
    check(holds(&line.impedance, 2.0 * 50.977),
          "differential impedance of an inner pair");
    check(holds(&line.common, 77.402 / 2.0), "common impedance of an inner pair");
    check((bool)(line.impedance.high <= 1.01 * line.impedance.low
                 && line.common.high <= 1.01 * line.common.low),
          "the range of the grid is small");
}

static bool same(const CpCalcResult *a, const CpCalcResult *b, double ratio)
{
    return (bool)(fabs(a->value - b->value) <= ratio * b->value);
}

/* Two descriptions of one cross section have the same impedance. */
static void test_same_section(void)
{
    CpFieldTrace trace = inner_trace();
    const CpFieldLine line = without_frequency(trace);
    const CpFieldLayer below = trace.lower[0];
    trace.lower[0] = trace.upper[0];
    trace.upper[0] = below;
    trace.width_lower_nm = 110000;
    trace.width_upper_nm = 120000;
    CpFieldLine other = without_frequency(trace);
    check((bool)(same(&other.impedance, &line.impedance, 0.0005)
                 && same(&other.common, &line.common, 0.0005)
                 && same(&other.delay, &line.delay, 0.0005)), "turned stackup");
    trace = outer_trace();
    const CpFieldLine whole = without_frequency(trace);
    trace.lower[0].thickness_nm = 70000;
    trace.lower[1] = (CpFieldLayer){130000, 4.3};
    trace.lower_count = 2U;
    other = without_frequency(trace);
    check(same(&other.impedance, &whole.impedance, 0.0005), "layer in two parts");
    trace = outer_trace();
    trace.coat = (CpFieldCoat){20000, 20000, 1.0};
    other = without_frequency(trace);
    check(same(&other.impedance, &whole.impedance, 0.0005), "solder mask of air");
    trace.coat = (CpFieldCoat){35000, 20000, 1.0};
    other = without_frequency(trace);
    check(same(&other.impedance, &whole.impedance, 0.0005),
          "solder mask as thick as the trace");
    trace = outer_trace();
    trace.pair_gap_nm = 8000000;
    other = without_frequency(trace);
    check((bool)(fabs(other.impedance.value - 2.0 * whole.impedance.value) <= 0.1
                 && fabs(2.0 * other.common.value - whole.impedance.value) <= 0.05),
          "two traces that are far apart");
}

/* The largest number of layers, in equal parts of one layer. */
static void test_many_layers(void)
{
    CpFieldTrace trace = inner_trace();
    const CpFieldLine whole = without_frequency(trace);
    for (size_t i = 0U; i < (size_t)CP_FIELD_LAYER_CAP; ++i) {
        trace.lower[i] = (CpFieldLayer){200000 / CP_FIELD_LAYER_CAP, 4.5};
        trace.upper[i] = (CpFieldLayer){400000 / CP_FIELD_LAYER_CAP, 4.2};
    }
    trace.lower_count = (size_t)CP_FIELD_LAYER_CAP;
    trace.upper_count = (size_t)CP_FIELD_LAYER_CAP;
    const CpFieldLine parts = without_frequency(trace);
    check((bool)(same(&parts.impedance, &whole.impedance, 0.0005)
                 && same(&parts.common, &whole.common, 0.0005)), "all layers");
}

static double impedance_of(CpFieldTrace trace)
{
    return without_frequency(trace).impedance.value;
}

/* Each input changes the impedance in the correct direction. */
static void test_directions(void)
{
    const double base = impedance_of(outer_trace());
    CpFieldTrace trace = outer_trace();
    trace.width_lower_nm = 420000;
    trace.width_upper_nm = 420000;
    check((bool)(impedance_of(trace) < base), "a wider trace");
    trace = outer_trace();
    trace.thickness_nm = 50000;
    check((bool)(impedance_of(trace) < base), "a thicker trace");
    trace = outer_trace();
    trace.lower[0].thickness_nm = 220000;
    check((bool)(impedance_of(trace) > base), "a higher trace");
    trace = outer_trace();
    trace.lower[0].permittivity = 4.6;
    check((bool)(impedance_of(trace) < base), "a higher permittivity");
    trace = outer_trace();
    trace.ground_gap_nm = 200000;
    const double ground = impedance_of(trace);
    check((bool)(ground < base), "ground copper beside the trace");
    trace.ground_gap_nm = 150000;
    check((bool)(impedance_of(trace) < ground), "ground copper that is nearer");
    trace = outer_trace();
    trace.coat = (CpFieldCoat){25000, 15000, 3.8};
    const double coated = impedance_of(trace);
    check((bool)(coated < base), "solder mask");
    trace.coat.trace_nm = 25000;
    check((bool)(impedance_of(trace) < coated), "thicker solder mask");
    trace = outer_trace();
    trace.upper[0] = (CpFieldLayer){400000, 4.3};
    trace.upper_count = 1U;
    trace.side_permittivity = 4.3;
    const double covered = impedance_of(trace);
    check((bool)(covered < base), "laminate on the trace");
    trace.upper_plane = true;
    check((bool)(impedance_of(trace) < covered), "a second plane");
}

/* Each layer has an effect, also if all other layers are equal. */
static void test_each_layer(void)
{
    CpFieldTrace same_layers = inner_trace();
    same_layers.pair_gap_nm = 0;
    same_layers.side_permittivity = 4.0;
    same_layers.lower[0] = (CpFieldLayer){100000, 4.0};
    same_layers.lower[1] = (CpFieldLayer){100000, 4.0};
    same_layers.lower_count = 2U;
    same_layers.upper[0] = same_layers.lower[0];
    same_layers.upper[1] = same_layers.lower[0];
    same_layers.upper_count = 2U;
    const double base = impedance_of(same_layers);
    for (size_t i = 0U; i < 2U; ++i) {
        CpFieldTrace trace = same_layers;
        trace.lower[i].permittivity = 3.0;
        check((bool)(impedance_of(trace) > 1.005 * base), "one layer below");
        trace = same_layers;
        trace.upper[i].permittivity = 3.0;
        check((bool)(impedance_of(trace) > 1.005 * base), "one layer above");
    }
    CpFieldTrace trace = same_layers;
    trace.side_permittivity = 3.0;
    check((bool)(impedance_of(trace) > 1.0005 * base), "resin beside the trace");
}

/* An equal permittivity everywhere gives the delay of that material. */
static void test_delay(void)
{
    CpFieldTrace trace = inner_trace();
    CpFieldLine line;
    trace.upper[0].permittivity = 4.41;
    trace.lower[0].permittivity = 4.41;
    trace.side_permittivity = 4.41;
    check(cp_field_line(&trace, &work, &line), "one material");
    check((bool)(fabs(line.delay.value * light_speed - 2.1) <= 0.0001),
          "delay in one material");
    check((bool)(line.delay.unit == CP_CALC_SECOND_PER_METRE
                 && line.impedance.unit == CP_CALC_OHM
                 && line.common.unit == CP_CALC_OHM), "units");
    check((bool)(line.impedance.low > 0.994 * line.impedance.value),
          "one material has no dispersion");
    trace = outer_trace();
    check(cp_field_line(&trace, &work, &line), "outer trace");
    check((bool)(line.delay.low * light_speed > sqrt((4.3 + 1.0) / 2.0)
                 && line.delay.high * light_speed < sqrt(4.3)),
          "delay between air and laminate");
    check((bool)(!line.pair && line.common.state == CP_CALC_NOT_CHECKED
                 && !line.common.has_value), "one trace has no common impedance");
}

/* The skin effect is that of a separate calculation of the eddy currents: at
 * 100 MHz it adds 1.71 % and at 1 GHz 0.50 %. */
static void test_frequency_range(void)
{
    CpFieldTrace trace = outer_trace();
    CpFieldLine line;
    const CpFieldLine lossless = without_frequency(trace);
    trace.lower[0].permittivity = 1.0;
    const CpFieldLine air = without_frequency(trace);
    trace.frequency_low_hz = 1e8;
    trace.frequency_high_hz = 1e9;
    check(cp_field_line(&trace, &work, &line), "100 MHz");
    check((bool)(line.impedance.high >= 1.0171 * air.impedance.high
                 && line.impedance.high <= 1.0171 * 1.003 * air.impedance.high),
          "skin effect at 100 MHz");
    trace.frequency_low_hz = 1e9;
    check(cp_field_line(&trace, &work, &line), "1 GHz");
    check((bool)(line.impedance.high >= 1.0050 * air.impedance.high
                 && line.impedance.high <= 1.0050 * 1.003 * air.impedance.high),
          "skin effect at 1 GHz");
    check((bool)(line.impedance.low >= air.impedance.low * (1.0 - 1e-9)
                 && line.impedance.low <= air.impedance.low * (1.0 + 1e-9)),
          "no dispersion in air");
    trace = outer_trace();
    trace.frequency_high_hz = 1e10;
    check(cp_field_line(&trace, &work, &line), "10 GHz");
    check((bool)(line.impedance.low < 0.99 * lossless.impedance.low
                 && line.impedance.low > 0.98 * lossless.impedance.low),
          "dispersion at 10 GHz");
    check((bool)(line.impedance.value >= lossless.impedance.value * (1.0 - 1e-9)
                 && line.impedance.value <= lossless.impedance.value * (1.0 + 1e-9)),
          "the frequency changes only the range");
}

/* The result is calculated in the band that it states and not outside it. */
static void test_band(CpFieldTrace trace)
{
    CpFieldLine line;
    const CpFieldLine guide = without_frequency(trace);
    check((bool)(guide.band_low_hz > 0.0 && guide.band_high_hz > guide.band_low_hz),
          "the band is known without a frequency");
    trace.frequency_low_hz = 1.02 * guide.band_low_hz;
    trace.frequency_high_hz = 0.99 * guide.band_high_hz;
    check(cp_field_line(&trace, &work, &line), "inside the band");
    trace.frequency_low_hz = 0.98 * guide.band_low_hz;
    check((bool)(!cp_field_line(&trace, &work, &line)
                 && line.impedance.reason == CP_CALC_REASON_OUTSIDE_MODEL_RANGE
                 && line.delay.reason == CP_CALC_REASON_OUTSIDE_MODEL_RANGE
                 && !line.impedance.has_value), "below the band");
    trace.frequency_low_hz = 1.02 * guide.band_low_hz;
    trace.frequency_high_hz = 1.01 * guide.band_high_hz;
    check((bool)(!cp_field_line(&trace, &work, &line)
                 && (line.impedance.reason == CP_CALC_REASON_OUTSIDE_MODEL_RANGE
                     || line.common.reason == CP_CALC_REASON_OUTSIDE_MODEL_RANGE)),
          "above the band");
}

/* The skin effect, the thickness of the copper and the size of the cross section
 * each set one end of a band. */
static void test_bands(void)
{
    CpFieldTrace trace = outer_trace();
    test_band(trace);
    trace.width_lower_nm = 130000;
    trace.width_upper_nm = 130000;
    trace.lower[0].thickness_nm = 75000;
    test_band(trace);
    /* Skin depth: a third of the thickness. */
    const double third = 1.72e-8 / (pi * 4e-7 * pi) / (35e-6 / 3.0 * 35e-6 / 3.0);
    check((bool)(without_frequency(trace).band_low_hz > 1.1 * third),
          "the skin effect sets the lowest frequency");
    check(fabs(without_frequency(outer_trace()).band_low_hz - third) <= 0.001 * third,
          "the thickness sets the lowest frequency");
    trace = inner_trace();
    test_band(trace);
    const double size = 2.0 * 120e-6 + 150e-6 + 2.0 * 200e-6 + 400e-6;
    const double highest = 0.1 * light_speed / (sqrt(4.5) * size);
    check(fabs(without_frequency(trace).band_high_hz - highest) <= 0.001 * highest,
          "the common signal sets the highest frequency");
}

/* All results of the line have the same refusal. */
static void check_refusal(const CpFieldTrace *trace, CpCalcReason reason,
                          const char *subject)
{
    CpFieldLine line;
    const bool ok = cp_field_line(trace, &work, &line);
    const CpCalcResult *results[] = {&line.impedance, &line.delay, &line.common};
    check((bool)(!ok), subject);
    for (size_t i = 0U; i < (line.pair ? 3U : 2U); ++i) {
        check((bool)(results[i]->state == CP_CALC_NOT_CHECKED
                     && results[i]->reason == reason
                     && results[i]->subject != NULL
                     && cp_text_is(results[i]->subject, subject)
                     && results[i]->model != NULL && !results[i]->has_value),
              subject);
    }
}

/* The bounds of a small gap between two traces that are nearly triangles are too
 * far apart. The common impedance does not use this gap. */
static void test_grid(void)
{
    const CpFieldTrace trace = {
        .width_lower_nm = 1000, .width_upper_nm = 51000, .thickness_nm = 25000,
        .pair_gap_nm = 1016, .lower = {{51215, 1.8}}, .lower_count = 1U
    };
    CpFieldLine line;
    check((bool)(!cp_field_line(&trace, &work, &line)
                 && line.impedance.reason == CP_CALC_REASON_NOT_CONVERGED
                 && line.delay.reason == CP_CALC_REASON_NOT_CONVERGED
                 && !line.impedance.has_value && !line.delay.has_value),
          "bounds that are far apart");
    check((bool)(line.common.reason == CP_CALC_REASON_MISSING_INPUT
                 && line.common.has_value), "bounds of the common impedance");
}

static void test_lengths(void)
{
    CpFieldTrace trace = outer_trace();
    trace.width_lower_nm = 0;
    check_refusal(&trace, CP_CALC_REASON_MISSING_INPUT, "trace width");
    trace.width_lower_nm = -1;
    check_refusal(&trace, CP_CALC_REASON_INVALID_INPUT, "trace width");
    trace.width_lower_nm = 999;
    check_refusal(&trace, CP_CALC_REASON_OUTSIDE_MODEL_RANGE, "trace width");
    trace.width_lower_nm = 10000001;
    check_refusal(&trace, CP_CALC_REASON_OUTSIDE_MODEL_RANGE, "trace width");
    trace = outer_trace();
    trace.width_upper_nm = 0;
    check_refusal(&trace, CP_CALC_REASON_MISSING_INPUT, "trace width");
    trace = outer_trace();
    trace.thickness_nm = 0;
    check_refusal(&trace, CP_CALC_REASON_MISSING_INPUT, "trace thickness");
    trace = outer_trace();
    trace.pair_gap_nm = -100;
    check_refusal(&trace, CP_CALC_REASON_INVALID_INPUT, "gap of the pair");
    trace = outer_trace();
    trace.ground_gap_nm = 500;
    check_refusal(&trace, CP_CALC_REASON_OUTSIDE_MODEL_RANGE, "gap to ground copper");
    trace = outer_trace();
    trace.lower[0].thickness_nm = 0;
    check_refusal(&trace, CP_CALC_REASON_MISSING_INPUT, "layer thickness");
    trace = outer_trace();
    trace.width_lower_nm = 460001;
    check_refusal(&trace, CP_CALC_REASON_OUTSIDE_MODEL_RANGE,
                  "difference of the face widths divided by the trace thickness");
    trace = outer_trace();
    trace.lower[0].thickness_nm = 6000000;
    trace.lower[1] = trace.lower[0];
    trace.lower_count = 2U;
    check_refusal(&trace, CP_CALC_REASON_OUTSIDE_MODEL_RANGE,
                  "length in the cross section");
}

static void test_layers(void)
{
    CpFieldTrace trace = outer_trace();
    trace.lower_count = 0U;
    check_refusal(&trace, CP_CALC_REASON_MISSING_INPUT, "layer above the lower plane");
    trace.lower_count = (size_t)CP_FIELD_LAYER_CAP + 1U;
    check_refusal(&trace, CP_CALC_REASON_INVALID_INPUT, "number of layers");
    trace = outer_trace();
    trace.lower[0].permittivity = 0.0;
    check_refusal(&trace, CP_CALC_REASON_MISSING_INPUT, "layer permittivity");
    trace.lower[0].permittivity = 0.99;
    check_refusal(&trace, CP_CALC_REASON_OUTSIDE_MODEL_RANGE, "layer permittivity");
    trace.lower[0].permittivity = (double)NAN;
    check_refusal(&trace, CP_CALC_REASON_OUTSIDE_MODEL_RANGE, "layer permittivity");
    trace = outer_trace();
    trace.upper_plane = true;
    check_refusal(&trace, CP_CALC_REASON_MISSING_INPUT, "layer below the upper plane");
    trace = inner_trace();
    trace.side_permittivity = 0.0;
    check_refusal(&trace, CP_CALC_REASON_MISSING_INPUT,
                  "permittivity beside the trace");
    trace = inner_trace();
    trace.upper[0].permittivity = 21.0;
    check_refusal(&trace, CP_CALC_REASON_OUTSIDE_MODEL_RANGE, "layer permittivity");
    trace = inner_trace();
    trace.coat.trace_nm = 10000;
    check_refusal(&trace, CP_CALC_REASON_INVALID_INPUT, "solder mask on an inner trace");
    trace = outer_trace();
    trace.coat = (CpFieldCoat){20000, 20000, 0.0};
    check_refusal(&trace, CP_CALC_REASON_MISSING_INPUT, "solder mask permittivity");
    trace.coat = (CpFieldCoat){0, 0, -3.5};
    check_refusal(&trace, CP_CALC_REASON_MISSING_INPUT,
                  "solder mask thickness on the laminate");
    trace.coat = (CpFieldCoat){0, 20000, 3.5};
    check_refusal(&trace, CP_CALC_REASON_MISSING_INPUT,
                  "solder mask thickness on the laminate");
    trace.coat = (CpFieldCoat){20000, 0, 3.5};
    check_refusal(&trace, CP_CALC_REASON_MISSING_INPUT,
                  "solder mask thickness on the trace");
}

static void test_other_refusals(void)
{
    CpFieldLine line;
    CpFieldTrace trace = outer_trace();
    trace.frequency_low_hz = 6e9;
    check_refusal(&trace, CP_CALC_REASON_INVALID_INPUT, "frequencies of the signal");
    trace.frequency_low_hz = -1.0;
    check_refusal(&trace, CP_CALC_REASON_INVALID_INPUT, "frequencies of the signal");
    trace.frequency_low_hz = (double)NAN;
    check_refusal(&trace, CP_CALC_REASON_INVALID_INPUT, "frequencies of the signal");
    trace = outer_trace();
    trace.frequency_high_hz = 0.0;
    check((bool)(!cp_field_line(&trace, &work, &line)
                 && line.impedance.reason == CP_CALC_REASON_MISSING_INPUT
                 && line.delay.reason == CP_CALC_REASON_MISSING_INPUT
                 && line.impedance.has_value), "only one frequency");
    trace = outer_trace();
    check(!cp_field_line(&trace, &work, NULL), "no line");
    check((bool)(!cp_field_line(NULL, &work, &line)
                 && line.impedance.reason == CP_CALC_REASON_INVALID_INPUT), "no trace");
    check((bool)(!cp_field_line(&trace, NULL, &line)
                 && line.delay.reason == CP_CALC_REASON_INVALID_INPUT), "no work");
    CpFieldRange range = {0.0, 0.0};
    work.grid.columns = 1U;
    check(!cp_field_solve(&trace, CP_FIELD_SINGLE, true, &work, &range), "no grid");
    trace.lower_count = 0U;
    check(!cp_field_grid_build(&trace, &work.grid), "grid without a layer");
}

/* The smallest and the largest cross section also have a result. */
static void test_extremes(void)
{
    CpFieldTrace trace = {
        .width_lower_nm = 1000, .width_upper_nm = 1000, .thickness_nm = 1000,
        .pair_gap_nm = 10000000, .ground_gap_nm = 10000000,
        .lower = {{5000000, 20.0}, {1000, 1.0}, {4000000, 10.0}},
        .lower_count = 3U
    };
    CpFieldLine line = without_frequency(trace);
    check((bool)(line.impedance.high <= 1.02 * line.impedance.low),
          "narrow trace far from the plane");
    trace.width_lower_nm = 10000000;
    trace.width_upper_nm = 10000000;
    trace.pair_gap_nm = 0;
    trace.lower[0] = (CpFieldLayer){1000, 1.0};
    trace.lower_count = 1U;
    line = without_frequency(trace);
    check((bool)(fabs(line.impedance.value / (376.73 / 10000.0) - 1.0) <= 0.01),
          "wide trace near the plane");
}

int main(void)
{
    test_exact_edge();
    test_exact_layers();
    test_independent();
    test_same_section();
    test_many_layers();
    test_directions();
    test_each_layer();
    test_delay();
    test_frequency_range();
    test_bands();
    test_grid();
    test_lengths();
    test_layers();
    test_other_refusals();
    test_extremes();
    if (failures != 0) {
        printf("%d impedance checks failed\n", failures);
        return 1;
    }
    printf("impedance checks passed\n");
    return 0;
}
