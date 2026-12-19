#include "requirements.h"
#include <limits.h>

typedef struct {
    CpUnit unit;
    CpDimension dimension;
    const char *name;
    int64_t scale;
} UnitInfo;

typedef struct {
    const char *name;
    CpMeasurement measurement;
    CpDimension dimension;
} MeasurementInfo;

static const UnitInfo unit_table[] = {
    {CP_UNIT_UV, CP_DIM_VOLTAGE, "uV", INT64_C(1)},
    {CP_UNIT_MV, CP_DIM_VOLTAGE, "mV", INT64_C(1000)},
    {CP_UNIT_V, CP_DIM_VOLTAGE, "V", INT64_C(1000000)},
    {CP_UNIT_KV, CP_DIM_VOLTAGE, "kV", INT64_C(1000000000)},
    {CP_UNIT_UA, CP_DIM_CURRENT, "uA", INT64_C(1)},
    {CP_UNIT_MA, CP_DIM_CURRENT, "mA", INT64_C(1000)},
    {CP_UNIT_A, CP_DIM_CURRENT, "A", INT64_C(1000000)},
    {CP_UNIT_DEGC, CP_DIM_TEMPERATURE, "degC", INT64_C(1)},
    {CP_UNIT_UW, CP_DIM_POWER, "uW", INT64_C(1)},
    {CP_UNIT_MW, CP_DIM_POWER, "mW", INT64_C(1000)},
    {CP_UNIT_W, CP_DIM_POWER, "W", INT64_C(1000000)},
    {CP_UNIT_KW, CP_DIM_POWER, "kW", INT64_C(1000000000)},
    {CP_UNIT_UOHM, CP_DIM_RESISTANCE, "uohm", INT64_C(1)},
    {CP_UNIT_MOHM, CP_DIM_RESISTANCE, "mohm", INT64_C(1000)},
    {CP_UNIT_OHM, CP_DIM_RESISTANCE, "ohm", INT64_C(1000000)},
    {CP_UNIT_KOHM, CP_DIM_RESISTANCE, "kohm", INT64_C(1000000000)},
    {CP_UNIT_MEGOHM, CP_DIM_RESISTANCE, "Mohm", INT64_C(1000000000000)},
    {CP_UNIT_PF, CP_DIM_CAPACITANCE, "pF", INT64_C(1)},
    {CP_UNIT_NF, CP_DIM_CAPACITANCE, "nF", INT64_C(1000)},
    {CP_UNIT_UF, CP_DIM_CAPACITANCE, "uF", INT64_C(1000000)},
    {CP_UNIT_MF, CP_DIM_CAPACITANCE, "mF", INT64_C(1000000000)},
    {CP_UNIT_F, CP_DIM_CAPACITANCE, "F", INT64_C(1000000000000)},
    {CP_UNIT_UH, CP_DIM_INDUCTANCE, "uH", INT64_C(1)},
    {CP_UNIT_MH, CP_DIM_INDUCTANCE, "mH", INT64_C(1000)},
    {CP_UNIT_H, CP_DIM_INDUCTANCE, "H", INT64_C(1000000)},
    {CP_UNIT_HZ, CP_DIM_FREQUENCY, "Hz", INT64_C(1)},
    {CP_UNIT_KHZ, CP_DIM_FREQUENCY, "kHz", INT64_C(1000)},
    {CP_UNIT_MHZ, CP_DIM_FREQUENCY, "MHz", INT64_C(1000000)},
    {CP_UNIT_NS, CP_DIM_TIME, "ns", INT64_C(1)},
    {CP_UNIT_US, CP_DIM_TIME, "us", INT64_C(1000)},
    {CP_UNIT_MS, CP_DIM_TIME, "ms", INT64_C(1000000)},
    {CP_UNIT_S, CP_DIM_TIME, "s", INT64_C(1000000000)}
};

static const MeasurementInfo measurement_table[] = {
    {"voltage", CP_MEASUREMENT_VOLTAGE, CP_DIM_VOLTAGE},
    {"steady_state_voltage", CP_MEASUREMENT_STEADY_STATE_VOLTAGE,
     CP_DIM_VOLTAGE},
    {"voltage_drop", CP_MEASUREMENT_VOLTAGE_DROP, CP_DIM_VOLTAGE},
    {"current", CP_MEASUREMENT_CURRENT, CP_DIM_CURRENT},
    {"power", CP_MEASUREMENT_POWER, CP_DIM_POWER},
    {"temperature", CP_MEASUREMENT_TEMPERATURE, CP_DIM_TEMPERATURE},
    {"resistance", CP_MEASUREMENT_RESISTANCE, CP_DIM_RESISTANCE},
    {"capacitance", CP_MEASUREMENT_CAPACITANCE, CP_DIM_CAPACITANCE},
    {"inductance", CP_MEASUREMENT_INDUCTANCE, CP_DIM_INDUCTANCE},
    {"frequency", CP_MEASUREMENT_FREQUENCY, CP_DIM_FREQUENCY},
    {"time", CP_MEASUREMENT_TIME, CP_DIM_TIME}
};

static bool text_equal(const char *left, const char *right)
{
    if (left == NULL || right == NULL) {
        return false;
    }
    for (size_t i = 0U; i < 48U; ++i) {
        if (left[i] != right[i]) {
            return false;
        }
        if (left[i] == '\0') {
            return true;
        }
    }
    return false;
}

static const UnitInfo *find_unit(CpUnit unit)
{
    for (size_t i = 0U; i < sizeof unit_table / sizeof unit_table[0]; ++i) {
        if (unit_table[i].unit == unit) {
            return &unit_table[i];
        }
    }
    return NULL;
}

static const MeasurementInfo *find_measurement(CpMeasurement measurement)
{
    for (size_t i = 0U; i < sizeof measurement_table / sizeof measurement_table[0]; ++i) {
        if (measurement_table[i].measurement == measurement) {
            return &measurement_table[i];
        }
    }
    return NULL;
}

const char *cp_unit_name(CpUnit unit)
{
    const UnitInfo *info = find_unit(unit);
    return info == NULL ? "unknown" : info->name;
}

bool cp_unit_parse(const char *name, CpUnit *unit)
{
    if (unit == NULL) {
        return false;
    }
    *unit = CP_UNIT_NONE;
    if (name == NULL) {
        return false;
    }
    for (size_t i = 0U; i < sizeof unit_table / sizeof unit_table[0]; ++i) {
        if (text_equal(name, unit_table[i].name)) {
            *unit = unit_table[i].unit;
            return true;
        }
    }
    return false;
}

bool cp_unit_dimension(CpUnit unit, CpDimension *dimension)
{
    if (dimension == NULL) {
        return false;
    }
    *dimension = CP_DIM_NONE;
    const UnitInfo *info = find_unit(unit);
    if (info == NULL) {
        return false;
    }
    *dimension = info->dimension;
    return true;
}

static bool scaled_multiply(int64_t value, int64_t factor, int64_t *out)
{
    if (out == NULL || factor <= 0) {
        return false;
    }
    if (value > 0 && value > INT64_MAX / factor) {
        return false;
    }
    if (value < 0 && value < INT64_MIN / factor) {
        return false;
    }
    *out = value * factor;
    return true;
}

bool cp_quantity_canonical(const CpQuantity *quantity, int64_t *canonical)
{
    if (quantity == NULL || canonical == NULL) {
        return false;
    }
    *canonical = 0;
    const UnitInfo *info = find_unit(quantity->unit);
    if (info == NULL) {
        return false;
    }
    return scaled_multiply(quantity->value_micro, info->scale, canonical);
}

bool cp_quantity_compare(const CpQuantity *left, const CpQuantity *right,
                         int *order)
{
    if (left == NULL || right == NULL || order == NULL) {
        return false;
    }
    CpDimension left_dimension = CP_DIM_NONE;
    CpDimension right_dimension = CP_DIM_NONE;
    if (!cp_unit_dimension(left->unit, &left_dimension)
        || !cp_unit_dimension(right->unit, &right_dimension)
        || left_dimension != right_dimension) {
        return false;
    }
    int64_t left_value = 0;
    int64_t right_value = 0;
    if (!cp_quantity_canonical(left, &left_value)
        || !cp_quantity_canonical(right, &right_value)) {
        return false;
    }
    if (left_value < right_value) {
        *order = -1;
    } else if (left_value > right_value) {
        *order = 1;
    } else {
        *order = 0;
    }
    return true;
}

static bool append_char(char *out, size_t cap, size_t *used, char value)
{
    if (*used + 2U > cap) {
        return false;
    }
    out[*used] = value;
    *used = *used + 1U;
    out[*used] = '\0';
    return true;
}

static bool append_text(char *out, size_t cap, size_t *used, const char *value)
{
    for (size_t i = 0U; value != NULL && value[i] != '\0'; ++i) {
        if (!append_char(out, cap, used, value[i])) {
            return false;
        }
    }
    return true;
}

static bool append_uint(char *out, size_t cap, size_t *used, uint64_t value)
{
    char digits[24] = {0};
    size_t count = 0U;
    if (value == 0ULL) {
        return append_char(out, cap, used, '0');
    }
    while (value > 0ULL && count < sizeof digits) {
        digits[sizeof digits - 1U - count] =
            (char)('0' + (int)(value % 10ULL));
        count++;
        value /= 10ULL;
    }
    for (size_t i = 0U; i < count; ++i) {
        if (!append_char(out, cap, used, digits[sizeof digits - count + i])) {
            return false;
        }
    }
    return true;
}

static bool append_fraction(char *out, size_t cap, size_t *used, uint32_t frac)
{
    char digits[6] = {0};
    uint32_t value = frac;
    for (size_t i = 0U; i < 6U; ++i) {
        digits[5U - i] = (char)('0' + (int)(value % 10U));
        value /= 10U;
    }
    size_t last = 5U;
    while (last > 0U && digits[last] == '0') {
        last--;
    }
    if (digits[last] == '0') {
        return true;
    }
    if (!append_char(out, cap, used, '.')) {
        return false;
    }
    for (size_t i = 0U; i <= last; ++i) {
        if (!append_char(out, cap, used, digits[i])) {
            return false;
        }
    }
    return true;
}

bool cp_quantity_format(const CpQuantity *quantity, char *out, size_t cap)
{
    if (quantity == NULL || out == NULL || cap == 0U) {
        return false;
    }
    out[0] = '\0';
    const UnitInfo *info = find_unit(quantity->unit);
    if (info == NULL) {
        return false;
    }
    size_t used = 0U;
    int64_t value = quantity->value_micro;
    uint64_t magnitude = 0ULL;
    if (value < 0) {
        if (!append_char(out, cap, &used, '-')) {
            return false;
        }
        magnitude = (uint64_t)(-(value + 1)) + 1ULL;
    } else {
        magnitude = (uint64_t)value;
    }
    uint64_t whole = magnitude / (uint64_t)CP_QUANTITY_SCALE;
    uint32_t fraction = (uint32_t)(magnitude % (uint64_t)CP_QUANTITY_SCALE);
    if (!append_uint(out, cap, &used, whole)
        || !append_fraction(out, cap, &used, fraction)
        || !append_char(out, cap, &used, ' ')
        || !append_text(out, cap, &used, info->name)) {
        out[0] = '\0';
        return false;
    }
    return true;
}

const char *cp_measurement_name(CpMeasurement measurement)
{
    const MeasurementInfo *info = find_measurement(measurement);
    return info == NULL ? "unknown" : info->name;
}

bool cp_measurement_parse(const char *name, CpMeasurement *measurement)
{
    if (measurement == NULL) {
        return false;
    }
    *measurement = CP_MEASUREMENT_NONE;
    if (name == NULL) {
        return false;
    }
    for (size_t i = 0U;
         i < sizeof measurement_table / sizeof measurement_table[0]; ++i) {
        if (text_equal(name, measurement_table[i].name)) {
            *measurement = measurement_table[i].measurement;
            return true;
        }
    }
    return false;
}

bool cp_measurement_dimension(CpMeasurement measurement,
                              CpDimension *dimension)
{
    if (dimension == NULL) {
        return false;
    }
    *dimension = CP_DIM_NONE;
    const MeasurementInfo *info = find_measurement(measurement);
    if (info == NULL) {
        return false;
    }
    *dimension = info->dimension;
    return true;
}

const char *cp_operating_point_name(CpOperatingPoint point)
{
    switch (point) {
    case CP_OPERATING_NOMINAL: return "nominal";
    case CP_OPERATING_WORST_CASE: return "worst_case";
    case CP_OPERATING_TRANSIENT: return "transient";
    default: return "unknown";
    }
}

const char *cp_load_mode_name(CpLoadMode mode)
{
    switch (mode) {
    case CP_LOAD_MODE_UNSPECIFIED: return "unspecified";
    case CP_LOAD_MODE_CONTINUOUS: return "continuous";
    case CP_LOAD_MODE_PEAK: return "peak";
    default: return "unknown";
    }
}
