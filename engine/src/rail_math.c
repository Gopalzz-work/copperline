#include "rail_math.h"
#include "status.h"

enum { RATIO_DIGITS = 6, VALUE_DIGITS = 12 };

typedef struct {
    uint64_t high;
    uint64_t low;
} Wide;

bool cp_rail_add(int64_t left, int64_t right, int64_t *out)
{
    if (out == NULL || (right > 0 && left > INT64_MAX - right)
        || (right < 0 && left < INT64_MIN - right)) {
        return false;
    }
    *out = left + right;
    return true;
}

bool cp_rail_subtract(int64_t left, int64_t right, int64_t *out)
{
    if (out == NULL || (right < 0 && left > INT64_MAX + right)
        || (right > 0 && left < INT64_MIN + right)) {
        return false;
    }
    *out = left - right;
    return true;
}

static Wide multiply(uint64_t left, uint64_t right)
{
    const uint64_t mask = 0xFFFFFFFFULL;
    uint64_t low = (left & mask) * (right & mask);
    uint64_t cross = (left >> 32U) * (right & mask) + (low >> 32U);
    uint64_t other = (left & mask) * (right >> 32U) + (cross & mask);
    const Wide out = {(left >> 32U) * (right >> 32U) + (cross >> 32U)
                          + (other >> 32U),
                      (other << 32U) | (low & mask)};
    return out;
}

/* Binary long division, 64 steps. The high word is below the divisor, so the
 * quotient has 64 bits. The divisor is below 2^63, so the rest does not
 * overflow. */
static uint64_t divide(Wide value, uint64_t divisor, uint64_t *rest)
{
    uint64_t quotient = 0U;
    uint64_t remainder = value.high;
    for (unsigned i = 0U; i < 64U; ++i) {
        remainder = (remainder << 1U) | ((value.low >> (63U - i)) & 1U);
        quotient <<= 1U;
        if (remainder >= divisor) {
            remainder -= divisor;
            quotient |= 1U;
        }
    }
    *rest = remainder;
    return quotient;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
bool cp_rail_scale(int64_t value, int64_t factor, int64_t divisor,
                   CpRounding rounding, int64_t *out)
{
    if (out == NULL || value < 0 || factor < 0 || divisor <= 0) {
        return false;
    }
    const Wide product = multiply((uint64_t)value, (uint64_t)factor);
    if (product.high >= (uint64_t)divisor) {
        return false;
    }
    uint64_t rest = 0U;
    uint64_t quotient = divide(product, (uint64_t)divisor, &rest);
    if (quotient >= (uint64_t)INT64_MAX) {
        return false;
    }
    *out = (int64_t)quotient + (rounding == CP_ROUND_UP && rest > 0U ? 1 : 0);
    return true;
}

static const char *unit_text(CpDimension dimension)
{
    switch (dimension) {
    case CP_DIM_VOLTAGE: return " V";
    case CP_DIM_CURRENT: return " A";
    case CP_DIM_TIME: return " ms";
    case CP_DIM_NONE:
    case CP_DIM_TEMPERATURE:
    case CP_DIM_POWER:
    case CP_DIM_RESISTANCE:
    case CP_DIM_CAPACITANCE:
    case CP_DIM_INDUCTANCE:
    case CP_DIM_FREQUENCY:
    default: return "";
    }
}

bool cp_rail_format(int64_t value, CpDimension dimension, // NOLINT(bugprone-easily-swappable-parameters)
                    char out[CP_RAIL_VALUE_CAP])
{
    size_t places = dimension == CP_DIM_NONE ? (size_t)RATIO_DIGITS
                                             : (size_t)VALUE_DIGITS;
    uint64_t size = value < 0 ? (uint64_t)(-(value + 1)) + 1U
                              : (uint64_t)value;
    char fraction[VALUE_DIGITS + 1] = {0};
    size_t used = 0U;
    for (size_t i = places; i > 0U; --i) {
        fraction[i - 1U] = (char)('0' + (int)(size % 10U));
        size /= 10U;
        if (used == 0U && fraction[i - 1U] != '0') {
            used = i;
        }
    }
    fraction[used] = '\0';
    CpText text;
    cp_text_init(&text, out, CP_RAIL_VALUE_CAP);
    if (value < 0) {
        cp_text_char(&text, '-');
    }
    cp_text_uint(&text, (unsigned long long)size);
    if (used > 0U) {
        cp_text_char(&text, '.');
        cp_text_add(&text, fraction);
    }
    cp_text_add(&text, unit_text(dimension));
    return (bool)!text.failed;
}
