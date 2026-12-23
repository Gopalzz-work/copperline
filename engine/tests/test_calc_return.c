/* Unit tests for the return current of a trace. */
#include <math.h>
#include <stdio.h>
#include "../src/calc_return.h"
#include "../src/text.h"

static int failures = 0;

static const double pi = 3.14159265358979323846;

static void check(bool ok, const char *label)
{
    if (!ok) {
        failures++;
        printf("FAIL %s\n", label);
    }
}

static const CpReturnTrace outer = {390000, 35000, 200000, 0, 35000, 1e8};
static const CpReturnTrace inner = {120000, 17000, 200000, 400000, 35000, 1e8};

static bool holds(const CpCalcResult *result, double value)
{
    return (bool)(result->low <= value && value <= result->high);
}

/* The share of a wire between two planes, as the sum of its images. */
static double image_sum(double height, double planes, double distance)
{
    double share = 0.0;
    for (int n = -20000; n <= 20000; ++n) {
        const double at = 2.0 * (double)n * planes + height;
        share += atan(distance / at) / pi;
    }
    return 2.0 * share;
}

/* Separate solutions: the field equation in a plane of 35 um for a wire at
 * 200 um, and the images of a wire between two planes. */
static void test_exact(void)
{
    static const struct {
        double frequency_hz;
        double share; /* Not farther than 200 um. */
    } points[] = {{1e9, 0.498}, {1e7, 0.490}, {3e6, 0.481}};
    CpReturnTrace trace = {1000, 1000, 200000, 0, 35000, 0.0};
    CpCalcResult result;
    for (size_t i = 0U; i < sizeof points / sizeof points[0]; ++i) {
        trace.frequency_hz = points[i].frequency_hz;
        check((bool)(cp_return_within(&trace, 200000, &result)
                     && holds(&result, points[i].share)
                     && result.unit == CP_CALC_RATIO), "resistance of the plane");
    }
    trace.other_height_nm = 599000;
    trace.frequency_hz = 1e9;
    check((bool)(cp_return_within(&trace, 300000, &result)
                 && fabs(result.value - image_sum(2.0, 8.0, 3.0)) <= 1e-4),
          "images between two planes");
}

/* The share increases with the distance, up to that of the plane. */
static void test_distances(void)
{
    CpCalcResult result = {0};
    CpCalcResult plane = {.model = NULL};
    double last = 0.0;
    check(cp_return_plane(&inner, &plane), "share of the plane");
    for (int32_t distance = 10000; distance <= 5120000; distance *= 2) {
        check((bool)(cp_return_within(&inner, distance, &result)
                     && result.value > last && result.value <= plane.high),
              "a larger distance has more current");
        last = result.value;
    }
    check(fabs(result.low - plane.low) <= 1e-6, "all current of the plane");
    check((bool)(cp_return_within(&outer, 1000000000, &result)
                 && fabs(result.value - 1.0) <= 0.001), "one plane has all current");
}

static void test_planes(void)
{
    CpReturnTrace turned = inner;
    CpCalcResult near = {.model = NULL};
    CpCalcResult far = {.model = NULL};
    turned.height_nm = inner.other_height_nm;
    turned.other_height_nm = inner.height_nm;
    check((bool)(cp_return_plane(&inner, &near) && cp_return_plane(&turned, &far)),
          "two planes");
    check(fabs(near.value + far.value - 1.0) <= 1e-12, "the planes have all current");
    check((bool)(holds(&near, 400.0 / 617.0) && holds(&near, 417.0 / 617.0)),
          "the current is on one of the faces of the trace");
    check(near.value > far.value, "the near plane has more current");
    /* The field equation in two planes for a wire at a quarter of the distance
     * between them: the resistance moves current to the far plane. */
    turned = (CpReturnTrace){1000, 1000, 100000, 299000, 35000, 3e6};
    check((bool)(cp_return_plane(&turned, &near) && holds(&near, 0.7343)),
          "resistance of the near plane");
    turned.height_nm = 299000;
    turned.other_height_nm = 100000;
    turned.frequency_hz = 3e6;
    check((bool)(cp_return_plane(&turned, &far) && holds(&far, 0.2657)),
          "resistance of the far plane");
    /* At a large distance it is the same current. */
    check((bool)(cp_return_within(&turned, 10000000, &far) && holds(&far, 0.2657)),
          "resistance of the far plane at a large distance");
}

static double even_part(double x)
{
    return x * atan(x) - log(1.0 + x * x) / 2.0;
}

/* A wide trace has a wide return current. */
static void test_width(void)
{
    CpReturnTrace trace = outer;
    CpCalcResult narrow = {.model = NULL};
    CpCalcResult wide = {.model = NULL};
    trace.width_nm = 1000;
    check(cp_return_within(&trace, 200000, &narrow), "narrow trace");
    trace.width_nm = 1000000;
    check(cp_return_within(&trace, 200000, &wide), "wide trace");
    check((bool)(wide.value < narrow.value && wide.low < narrow.low),
          "the width of the trace");
    /* All current in two wires at the edges. */
    const double edges = (atan(700.0 / 200.0) - atan(300.0 / 200.0)) / pi;
    check(holds(&wide, edges), "current at the edges of the trace");
    /* The same current in each part of the width. */
    const double even = 2.0 / (5.0 * pi) * (even_part(3.5) - even_part(-1.5));
    check(fabs(wide.value - even) <= 1e-4, "even current in the trace");
    trace.width_nm = 390000;
    trace.frequency_hz = 1e10;
    check((bool)(cp_return_within(&trace, 200000, &narrow)
                 && cp_return_within(&outer, 200000, &wide)
                 && narrow.low > wide.low
                 && fabs(narrow.value - wide.value) <= 1e-12),
          "a higher frequency has a smaller error");
}

static void check_refusal(CpReturnTrace trace, CpCalcReason reason,
                          const char *subject)
{
    CpCalcResult results[2];
    check(!cp_return_plane(&trace, &results[0]), subject);
    check(!cp_return_within(&trace, 200000, &results[1]), subject);
    for (size_t i = 0U; i < 2U; ++i) {
        check((bool)(results[i].state == CP_CALC_NOT_CHECKED
                     && results[i].reason == reason && results[i].subject != NULL
                     && cp_text_is(results[i].subject, subject)), subject);
    }
}

static void test_refusals(void)
{
    CpReturnTrace trace = inner;
    trace.width_nm = 0;
    check_refusal(trace, CP_CALC_REASON_MISSING_INPUT, "trace width");
    trace = inner;
    trace.thickness_nm = -5;
    check_refusal(trace, CP_CALC_REASON_INVALID_INPUT, "trace thickness");
    trace = inner;
    trace.height_nm = 10000001;
    check_refusal(trace, CP_CALC_REASON_OUTSIDE_MODEL_RANGE,
                  "height above the plane");
    trace = inner;
    trace.other_height_nm = -1;
    check_refusal(trace, CP_CALC_REASON_INVALID_INPUT, "height to the other plane");
    trace = inner;
    trace.plane_nm = 0;
    check_refusal(trace, CP_CALC_REASON_MISSING_INPUT, "plane thickness");
    trace = inner;
    trace.frequency_hz = -1.0;
    check_refusal(trace, CP_CALC_REASON_INVALID_INPUT, "lowest frequency");
    trace.frequency_hz = (double)NAN;
    check_refusal(trace, CP_CALC_REASON_INVALID_INPUT, "lowest frequency");
    trace.frequency_hz = 0.5;
    check_refusal(trace, CP_CALC_REASON_OUTSIDE_MODEL_RANGE,
                  "spread in the plane divided by the height");
    trace.frequency_hz = 1e6;
    check_refusal(trace, CP_CALC_REASON_OUTSIDE_MODEL_RANGE,
                  "spread in the plane divided by the height");
    /* At 1.245 MHz the spread is half of the height. */
    trace.frequency_hz = 1.23e6;
    check_refusal(trace, CP_CALC_REASON_OUTSIDE_MODEL_RANGE,
                  "spread in the plane divided by the height");
    trace.frequency_hz = 1.26e6;
    CpCalcResult result;
    check((bool)(cp_return_plane(&trace, &result)
                 && cp_return_within(&trace, 200000, &result)), "limit of the spread");
    trace.frequency_hz = 0.0;
    check_refusal(trace, CP_CALC_REASON_MISSING_INPUT, "lowest frequency");
}

static void test_other_refusals(void)
{
    CpCalcResult result;
    CpReturnTrace trace = inner;
    trace.frequency_hz = 0.0;
    check((bool)(!cp_return_plane(&trace, &result) && result.has_value),
          "a share without a frequency can guide");
    check((bool)(!cp_return_within(&trace, 200000, &result) && result.has_value),
          "a share within a distance without a frequency can guide");
    const CpReturnTrace small = {1000, 1000, 2000, 1500, 35000, 0.0};
    check((bool)(!cp_return_within(&small, 1000000, &result) && result.has_value),
          "a rounding error does not remove the value");
    check((bool)(!cp_return_plane(&outer, &result)
                 && result.reason == CP_CALC_REASON_MISSING_INPUT),
          "one plane has no share");
    check((bool)(!cp_return_within(&outer, 0, &result)
                 && result.reason == CP_CALC_REASON_MISSING_INPUT), "no distance");
    check((bool)(!cp_return_within(&outer, -1, &result)
                 && result.reason == CP_CALC_REASON_INVALID_INPUT),
          "negative distance");
    check((bool)(!cp_return_within(&outer, 999, &result)
                 && result.reason == CP_CALC_REASON_OUTSIDE_MODEL_RANGE),
          "distance below the range");
    check((bool)(!cp_return_plane(NULL, &result)
                 && result.reason == CP_CALC_REASON_INVALID_INPUT), "no trace");
    check((bool)(!cp_return_within(NULL, 200000, &result)
                 && result.reason == CP_CALC_REASON_INVALID_INPUT),
          "no trace for a distance");
    check((bool)(!cp_return_plane(&inner, NULL)
                 && !cp_return_within(&inner, 200000, NULL)), "no result");
}

int main(void)
{
    test_exact();
    test_distances();
    test_planes();
    test_width();
    test_refusals();
    test_other_refusals();
    if (failures != 0) {
        printf("%d return current checks failed\n", failures);
        return 1;
    }
    printf("return current checks passed\n");
    return 0;
}
