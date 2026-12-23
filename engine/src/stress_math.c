#include "stress_eval.h"
#include "text.h"

/* Exact products and one curve. The units are those of cp_quantity_canonical:
 * 1 V, 1 A, 1 W and 1 ohm are each 10^12 units, and 1 K has 10^6 units. */

static const int64_t unit_one = INT64_C(1000000000000);

bool cp_stress_power_v2r(int64_t voltage, int64_t resistance, int64_t *out) // NOLINT(bugprone-easily-swappable-parameters)
{
    return cp_rail_scale(voltage, voltage, resistance, CP_ROUND_UP, out);
}

bool cp_stress_power_vi(int64_t voltage, int64_t current, int64_t *out) // NOLINT(bugprone-easily-swappable-parameters)
{
    return cp_rail_scale(voltage, current, unit_one, CP_ROUND_UP, out);
}

bool cp_stress_power_i2r(int64_t current, int64_t resistance, int64_t *out) // NOLINT(bugprone-easily-swappable-parameters)
{
    int64_t voltage = 0;
    return (bool)(cp_rail_scale(current, resistance, unit_one, CP_ROUND_UP,
                                &voltage)
                  && cp_stress_power_vi(voltage, current, out));
}

/* The limit on the line between two points. */
static bool between(const CpStressPoint *a, const CpStressPoint *b,
                    int64_t temperature, int64_t *out)
{
    int64_t part = 0;
    int64_t left = 0;
    int64_t span = 0;
    if (!cp_rail_subtract(temperature, a->temperature, &left)
        || !cp_rail_subtract(b->temperature, a->temperature, &span)) {
        return false;
    }
    bool falls = (bool)(b->limit < a->limit);
    int64_t height = falls ? a->limit - b->limit : b->limit - a->limit;
    if (!cp_rail_scale(height, left, span, falls ? CP_ROUND_UP : CP_ROUND_DOWN,
                       &part)) {
        return false;
    }
    *out = falls ? a->limit - part : a->limit + part;
    return true;
}

bool cp_stress_curve_limit(const CpStressPoint *points, size_t count,
                           const CpStressRange *temperature, int64_t *out)
{
    int64_t least = INT64_MAX;
    if (count < 2U || temperature->low < points[0].temperature
        || temperature->low > temperature->high) {
        return false;
    }
    if (temperature->high > points[count - 1U].temperature) {
        /* A curve that ends at zero permits nothing above its end. */
        *out = 0;
        return (bool)(points[count - 1U].limit == 0);
    }
    for (size_t i = 0U; i + 1U < count; ++i) {
        const CpStressPoint *a = &points[i];
        const CpStressPoint *b = &points[i + 1U];
        int64_t from = temperature->low > a->temperature ? temperature->low
                                                         : a->temperature;
        int64_t to = temperature->high < b->temperature ? temperature->high
                                                        : b->temperature;
        int64_t ends[2] = {0, 0};
        if (from > to) {
            continue;
        }
        if (!between(a, b, from, &ends[0]) || !between(a, b, to, &ends[1])) {
            return false;
        }
        least = ends[0] < least ? ends[0] : least;
        least = ends[1] < least ? ends[1] : least;
    }
    *out = least;
    return (bool)(least != INT64_MAX);
}

/* The temperature has six decimal places, and each other value has twelve. */
bool cp_stress_format(int64_t value, CpDimension dimension,
                      char out[CP_RAIL_VALUE_CAP])
{
    const char *unit = dimension == CP_DIM_TEMPERATURE ? " degC"
        : dimension == CP_DIM_POWER ? " W"
        : dimension == CP_DIM_RESISTANCE ? " ohm" : "";
    return (bool)(cp_rail_format(value, dimension == CP_DIM_TEMPERATURE
                                            ? CP_DIM_NONE : dimension, out)
                  && cp_append(out, (size_t)CP_RAIL_VALUE_CAP, unit));
}
