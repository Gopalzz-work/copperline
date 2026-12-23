#include "sim_decimal.h"
#include "status.h"

typedef struct {
    CpDimension dimension;
    int places;
    CpUnit unit;
    const char *model_unit;
} SimUnit;

static const SimUnit sim_units[] = {
    {CP_DIM_VOLTAGE, 12, CP_UNIT_V, "V"},
    {CP_DIM_CURRENT, 12, CP_UNIT_A, "A"},
    {CP_DIM_TEMPERATURE, 6, CP_UNIT_DEGC, "degC"},
    {CP_DIM_POWER, 12, CP_UNIT_W, "W"},
    {CP_DIM_RESISTANCE, 12, CP_UNIT_OHM, "Ohm"},
    {CP_DIM_CAPACITANCE, 18, CP_UNIT_F, "F"},
    {CP_DIM_INDUCTANCE, 12, CP_UNIT_H, "H"},
    {CP_DIM_FREQUENCY, 6, CP_UNIT_HZ, "Hz"},
    {CP_DIM_TIME, 15, CP_UNIT_S, "s"}
};

enum {
    EXPONENT_DIGITS = 3,
    MAX_PLACES = 18
};

/* The digits before the point start at whole, the others at fraction. */
typedef struct {
    const char *text;
    size_t whole;
    size_t whole_count;
    size_t fraction;
    size_t fraction_count;
    int exponent;
    bool negative;
} Decimal;

static const SimUnit *find_dimension(CpDimension dimension)
{
    for (size_t i = 0U; i < sizeof sim_units / sizeof sim_units[0]; ++i) {
        if (sim_units[i].dimension == dimension) {
            return &sim_units[i];
        }
    }
    return NULL;
}

static bool is_digit(char c)
{
    return (bool)(c >= '0' && c <= '9');
}

static size_t count_digits(const Decimal *d, size_t len, size_t start) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t at = start;
    while (at < len && is_digit(d->text[at])) {
        at++;
    }
    return at - start;
}

static bool read_exponent(Decimal *d, size_t len, size_t start) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t at = start;
    bool negative = false;
    if (at < len && (d->text[at] == '-' || d->text[at] == '+')) {
        negative = (bool)(d->text[at] == '-');
        at++;
    }
    const size_t count = count_digits(d, len, at);
    if (count == 0U || count > (size_t)EXPONENT_DIGITS || at + count != len) {
        return false;
    }
    int value = 0;
    for (size_t i = 0U; i < count; ++i) {
        value = value * 10 + (int)(d->text[at + i] - '0');
    }
    d->exponent = negative ? -value : value;
    return true;
}

static bool read_parts(Decimal *d, size_t len)
{
    size_t at = 0U;
    if (len > 0U && (d->text[0] == '-' || d->text[0] == '+')) {
        d->negative = (bool)(d->text[0] == '-');
        at = 1U;
    }
    d->whole = at;
    d->whole_count = count_digits(d, len, at);
    at += d->whole_count;
    if (d->whole_count == 0U) {
        return false;
    }
    if (at < len && d->text[at] == '.') {
        at++;
        d->fraction = at;
        d->fraction_count = count_digits(d, len, at);
        at += d->fraction_count;
        if (d->fraction_count == 0U) {
            return false;
        }
    }
    if (at < len && (d->text[at] == 'e' || d->text[at] == 'E')) {
        return read_exponent(d, len, at + 1U);
    }
    return (bool)(at == len);
}

/* After the last digit, each digit is zero. */
static uint64_t digit_at(const Decimal *d, size_t index)
{
    char c = '0';
    if (index < d->whole_count) {
        c = d->text[d->whole + index];
    } else if (index < d->whole_count + d->fraction_count) {
        c = d->text[d->fraction + (index - d->whole_count)];
    }
    return (uint64_t)(unsigned char)(c - '0');
}

/* Keep the first digits and round the others. The sum of the longest text,
 * the largest exponent and MAX_PLACES limits keep. */
static bool scale_digits(const Decimal *d, int keep, uint64_t *out)
{
    const uint64_t limit = (uint64_t)INT64_MAX;
    uint64_t value = UINT64_C(0);
    *out = value;
    if (keep < 0) {
        return true;
    }
    for (size_t i = 0U; i < (size_t)keep; ++i) {
        const uint64_t digit = digit_at(d, i);
        if (value > (limit - digit) / UINT64_C(10)) {
            return false;
        }
        value = value * UINT64_C(10) + digit;
    }
    if (digit_at(d, (size_t)keep) >= UINT64_C(5)) {
        if (value >= limit) {
            return false;
        }
        value++;
    }
    *out = value;
    return true;
}

CpSimDecimalStatus cp_sim_decimal_parse(const char *text, size_t len,
                                        int places, int64_t *out)
{
    if (out == NULL) {
        return CP_SIM_DECIMAL_MALFORMED;
    }
    *out = 0;
    if (text == NULL || len > (size_t)CP_SIM_DECIMAL_MAX_CHARS || places < 0
        || places > (int)MAX_PLACES) {
        return CP_SIM_DECIMAL_MALFORMED;
    }
    Decimal d = {text, 0U, 0U, 0U, 0U, 0, false};
    if (!read_parts(&d, len)) {
        return CP_SIM_DECIMAL_MALFORMED;
    }
    uint64_t value = UINT64_C(0);
    if (!scale_digits(&d, (int)d.whole_count + d.exponent + places, &value)) {
        return CP_SIM_DECIMAL_RANGE;
    }
    *out = d.negative ? -(int64_t)value : (int64_t)value;
    return CP_SIM_DECIMAL_OK;
}

bool cp_sim_places(CpDimension dimension, int *places)
{
    const SimUnit *unit = find_dimension(dimension);
    if (unit == NULL || places == NULL) {
        return false;
    }
    *places = unit->places;
    return true;
}

CpUnit cp_sim_si_unit(CpDimension dimension)
{
    const SimUnit *unit = find_dimension(dimension);
    return unit == NULL ? CP_UNIT_NONE : unit->unit;
}

const char *cp_sim_model_unit(CpDimension dimension)
{
    const SimUnit *unit = find_dimension(dimension);
    return unit == NULL ? "" : unit->model_unit;
}

static uint64_t magnitude_of(int64_t value)
{
    return value < 0 ? (uint64_t)(-(value + 1)) + UINT64_C(1)
                     : (uint64_t)value;
}

static void add_signed(CpText *text, int64_t value)
{
    if (value < 0) {
        cp_text_char(text, '-');
    }
    cp_text_uint(text, (unsigned long long)magnitude_of(value));
}

static bool finish(const CpText *text, char *out)
{
    if (text->failed) {
        out[0] = '\0';
    }
    return (bool)!text->failed;
}

bool cp_sim_override_text(const CpQuantity *quantity, char *out, size_t cap)
{
    if (quantity == NULL || out == NULL || cap == 0U) {
        return false;
    }
    out[0] = '\0';
    CpDimension dimension = CP_DIM_NONE;
    int places = 0;
    int64_t scale = 0;
    const CpQuantity one = {INT64_C(1), quantity->unit};
    if (!cp_unit_dimension(quantity->unit, &dimension)
        || !cp_sim_places(dimension, &places)
        || !cp_quantity_canonical(&one, &scale)) {
        return false;
    }
    /* Each scale is a power of ten. */
    int exponent = -places;
    for (int i = 0; i < (int)MAX_PLACES && scale >= 10; ++i) {
        scale /= 10;
        exponent++;
    }
    CpText text;
    cp_text_init(&text, out, cap);
    add_signed(&text, quantity->value_micro);
    cp_text_char(&text, 'e');
    add_signed(&text, (int64_t)exponent);
    return finish(&text, out);
}

bool cp_sim_value_text(int64_t steps, CpDimension dimension, char *out, // NOLINT(bugprone-easily-swappable-parameters)
                       size_t cap)
{
    int places = 0;
    if (out == NULL || cap == 0U) {
        return false;
    }
    out[0] = '\0';
    if (!cp_sim_places(dimension, &places)) {
        return false;
    }
    char digits[MAX_PLACES + 1] = {0};
    uint64_t left = magnitude_of(steps);
    size_t used = 0U;
    for (size_t i = (size_t)places; i > 0U; --i) {
        digits[i - 1U] = (char)('0' + (int)(left % UINT64_C(10)));
        left /= UINT64_C(10);
        if (used == 0U && digits[i - 1U] != '0') {
            used = i;
        }
    }
    digits[used] = '\0';
    CpText text;
    cp_text_init(&text, out, cap);
    if (steps < 0) {
        cp_text_char(&text, '-');
    }
    cp_text_uint(&text, (unsigned long long)left);
    if (used > 0U) {
        cp_text_char(&text, '.');
        cp_text_add(&text, digits);
    }
    return finish(&text, out);
}

bool cp_sim_steps_to_si(int64_t steps, CpDimension dimension, double *value) // NOLINT(bugprone-easily-swappable-parameters)
{
    int places = 0;
    if (value == NULL) {
        return false;
    }
    *value = 0.0;
    if (!cp_sim_places(dimension, &places)) {
        return false;
    }
    /* A power of ten up to 10^18 is exact, so there is one rounding of the
     * integer and one of the quotient. */
    double scale = 1.0;
    for (int i = 0; i < places; ++i) {
        scale *= 10.0;
    }
    *value = (double)steps / scale;
    return true;
}
