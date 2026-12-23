/* Unit tests for the effects of the frequency on the impedance: the skin effect,
 * the dispersion and the band in which the model is valid. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "../src/calc.h"
#include "../src/calc_field.h"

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

/* The skin effect is that of a separate calculation of the eddy currents: at
 * 100 MHz it adds 1.71 % and at 1 GHz 0.50 %. */
static void test_frequency_range(void)
{
    CpFieldTrace trace = outer_trace();
    CpFieldLine line;
    /* The range is true only with these vias, so the model must name them. */
    const char *error = without_frequency(trace).impedance.model->error;
    check((bool)(strstr(error, "ground copper on the same layer at 3 heights") != NULL
                 && strstr(error, "at 3 plane distances") != NULL
                 && strstr(error, "more than 8 plane distances") != NULL),
          "the model gives the distances of the vias");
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
    check((bool)(line.impedance.value >= air.impedance.value * (1.0 - 1e-9)
                 && line.impedance.value <= air.impedance.value * (1.0 + 1e-9)),
          "the frequency changes only the range");
}

/* What the skin effect adds to the impedance at 300 MHz, from the same separate
 * calculation. The current is also on the sides of the traces and, with two
 * planes, on both faces. */
static void test_skin_effect(void)
{
    const CpFieldTrace base = {
        .width_lower_nm = 150000, .width_upper_nm = 150000,
        .thickness_nm = 35000, .lower = {{100000, 1.0}}, .lower_count = 1U
    };
    CpFieldTrace traces[] = {base, base, base, base};
    static const double added[] = {0.0303, 0.0301, 0.0254, 0.0331};
    traces[0].pair_gap_nm = 60000;
    traces[1].ground_gap_nm = 60000;
    traces[1].lower[0].thickness_nm = 150000;
    traces[2].width_lower_nm = 120000;
    traces[2].width_upper_nm = 120000;
    traces[2].thickness_nm = 17000;
    traces[2].upper[0] = (CpFieldLayer){150000, 1.0};
    traces[2].upper_count = 1U;
    traces[2].upper_plane = true;
    traces[2].side_permittivity = 1.0;
    traces[3] = traces[2];
    traces[3].ground_gap_nm = 60000;
    for (size_t i = 0U; i < sizeof traces / sizeof traces[0]; ++i) {
        const double lossless = without_frequency(traces[i]).impedance.high;
        CpFieldLine line;
        traces[i].frequency_low_hz = 3e8;
        traces[i].frequency_high_hz = 3e8;
        check(cp_field_line(&traces[i], &work, &line), "300 MHz");
        check((bool)(line.impedance.high >= (1.0 + added[i]) * lossless
                     && line.impedance.high <= (1.002 + added[i]) * lossless),
              "skin effect in a small gap or between two planes");
    }
}

/* A separate solution of the full field, for a flat trace: between a layer of
 * 1.23 mm on 4.98 mm of air and 3.02 mm of the same material it has 3.04 % less
 * impedance and 0.46 % more delay at 1.094 GHz. No other cross section in a
 * search had more dispersion for its size. */
static void test_dispersion(void)
{
    CpFieldTrace trace = {
        .width_lower_nm = 293000, .width_upper_nm = 293000,
        .thickness_nm = 15000, .lower = {{1230000, 3.0}, {4980000, 1.0}},
        .lower_count = 2U, .coat = {3020000, 3020000, 3.0}
    };
    CpFieldLine line;
    CpFieldLine slow;
    const CpFieldLine lossless = without_frequency(trace);
    trace.frequency_low_hz = 1.094e9;
    trace.frequency_high_hz = 1.094e9;
    check(cp_field_line(&trace, &work, &line), "1.094 GHz");
    const double spread = 1.0 - line.impedance.low / lossless.impedance.low;
    check((bool)(spread >= 0.0304 && spread <= 0.0316),
          "the range includes the dispersion");
    /* At a quarter of the frequency the skin effect is two times larger. */
    trace.frequency_low_hz = 2.735e8;
    trace.frequency_high_hz = 2.735e8;
    check(cp_field_line(&trace, &work, &slow), "273.5 MHz");
    const double skin = (slow.impedance.high / lossless.impedance.high
                         + slow.impedance.low / lossless.impedance.low - 2.0) / 2.0;
    const double most = 1.0 + spread + skin;
    check((bool)(skin > 0.001 && fabs(line.impedance.high / lossless.impedance.high
                                      - most) <= 0.05 * skin),
          "the impedance range has both effects");
    check((bool)(fabs(line.delay.high / lossless.delay.high - most) <= 0.05 * skin
                 && line.delay.low >= lossless.delay.low * (1.0 - 1e-9)),
          "the delay range has both effects");
}

/* The common impedance has its own effects: the field and the current are
 * different from those of the differential signal. */
static void test_common(void)
{
    CpFieldTrace trace = {
        .width_lower_nm = 150000, .width_upper_nm = 150000,
        .thickness_nm = 35000, .pair_gap_nm = 60000, .lower = {{100000, 1.0}},
        .lower_count = 1U
    };
    CpFieldLine line;
    CpFieldLine lossless = without_frequency(trace);
    trace.frequency_low_hz = 3e8;
    trace.frequency_high_hz = 3e8;
    check(cp_field_line(&trace, &work, &line), "pair at 300 MHz");
    const double skin = line.common.high / lossless.common.high - 1.0;
    check((bool)(skin >= 0.0187 && skin <= 0.0207),
          "skin effect in the common impedance");
    trace = (CpFieldTrace){
        .width_lower_nm = 100000, .width_upper_nm = 100000,
        .thickness_nm = 15000, .pair_gap_nm = 100000,
        .lower = {{1230000, 3.0}, {4980000, 1.0}}, .lower_count = 2U,
        .coat = {3020000, 3020000, 3.0}, .frequency_low_hz = 1.093e9,
        .frequency_high_hz = 1.093e9
    };
    lossless = without_frequency(trace);
    check(cp_field_line(&trace, &work, &line), "pair at 1.093 GHz");
    const double spread = 1.0 - line.common.low / lossless.common.low;
    check((bool)(spread >= 0.0303 && spread <= 0.0316),
          "dispersion of the common impedance");
    check(line.common.high > (1.0 + spread) * lossless.common.high,
          "the upper end has the dispersion too");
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
    trace.frequency_low_hz = 0.95 * guide.band_low_hz;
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
    /* At the end of the band the skin effect is 5 %. */
    CpFieldLine line;
    const double lossless = without_frequency(trace).impedance.high;
    trace.frequency_low_hz = 1.03 * without_frequency(trace).band_low_hz;
    trace.frequency_high_hz = trace.frequency_low_hz;
    check(cp_field_line(&trace, &work, &line), "near the end of the band");
    trace.frequency_low_hz = 1.001 * line.band_low_hz;
    check(cp_field_line(&trace, &work, &line), "at the end of the band");
    check(fabs(line.impedance.high / lossless - 1.05) <= 0.001, "limit of 5 %");
    trace = outer_trace();
    trace.width_lower_nm = 20000;
    trace.width_upper_nm = 17500;
    check(fabs(without_frequency(trace).band_low_hz - 4.0 * third) <= 0.004 * third,
          "the width of the upper face sets the lowest frequency");
    trace.width_lower_nm = 17500;
    trace.width_upper_nm = 20000;
    check(fabs(without_frequency(trace).band_low_hz - 4.0 * third) <= 0.004 * third,
          "the width of the lower face sets the lowest frequency");
    trace = inner_trace();
    test_band(trace);
    const double size = 2.0 * 120e-6 + 150e-6 + 2.0 * 200e-6 + 400e-6 + 17e-6;
    const double highest = 0.1 * light_speed / (sqrt(4.5) * size);
    check(fabs(without_frequency(trace).band_high_hz - highest) <= 0.001 * highest,
          "the common signal sets the highest frequency");
    trace = outer_trace();
    trace.coat = (CpFieldCoat){500000, 400000, 9.0};
    const double coated = 0.1 * light_speed / (3.0 * (390e-6 + 400e-6 + 35e-6 + 500e-6));
    check(fabs(without_frequency(trace).band_high_hz - coated) <= 0.001 * coated,
          "the solder mask is a part of the cross section");
}

/* Near the plane the effect of the copper does not increase in proportion. */
static void test_estimate(void)
{
    CpFieldTrace trace = outer_trace();
    trace.width_lower_nm = 100000;
    trace.width_upper_nm = 100000;
    trace.lower[0].thickness_nm = 25000;
    test_band(trace);
    trace.ground_gap_nm = 10000;
    test_band(trace);
    trace = inner_trace();
    trace.thickness_nm = 35000;
    trace.pair_gap_nm = 20000;
    test_band(trace);
    trace.pair_gap_nm = 0;
    trace.upper[0].thickness_nm = 20000;
    test_band(trace);
    /* Here the estimate is 1.8 % too low. */
    trace = (CpFieldTrace){
        .width_lower_nm = 103207, .width_upper_nm = 70899, .thickness_nm = 43510,
        .pair_gap_nm = 289761, .ground_gap_nm = 75414, .lower = {{403145, 4.3}},
        .lower_count = 1U, .upper = {{874736, 4.3}}, .upper_count = 1U,
        .upper_plane = true, .side_permittivity = 4.3
    };
    test_band(trace);
}

int main(void)
{
    test_frequency_range();
    test_skin_effect();
    test_dispersion();
    test_common();
    test_bands();
    test_estimate();
    if (failures != 0) {
        printf("%d frequency checks failed\n", failures);
        return 1;
    }
    printf("frequency checks passed\n");
    return 0;
}
