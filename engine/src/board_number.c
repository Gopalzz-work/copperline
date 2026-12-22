#include "board_number.h"

enum {
    LIMBS = 7,
    DIGIT_CAP = 40,
    FAST_DIGITS = 18,
    EXPONENT_CAP = 100000,
    MANTISSA_BITS = 53,
    NM_POWER = 6
};

/* The value is digits * 10^power. digits has count significant digits. */
typedef struct {
    unsigned char digits[DIGIT_CAP + 1];
    size_t count;
    long long power;
    bool negative;
} Decimal;

/* A small unsigned integer, least significant limb first. */
typedef struct {
    uint32_t limb[LIMBS];
} Big;

/* The value is mantissa * 2^exponent. */
typedef struct {
    uint64_t mantissa;
    int exponent;
} Binary;

static bool is_digit(char c)
{
    return (bool)(c >= '0' && c <= '9');
}

static long long read_exponent(const char *text, size_t pos, size_t len)
{
    bool negative = false;
    long long value = 0;
    if (pos < len && (text[pos] == '-' || text[pos] == '+')) {
        negative = (bool)(text[pos] == '-');
        pos++;
    }
    for (; pos < len; ++pos) {
        if (value < EXPONENT_CAP) {
            value = value * 10 + (long long)(text[pos] - '0');
        }
    }
    return negative ? -value : value;
}

/* Keep DIGIT_CAP significant digits. A nonzero digit after them becomes one
 * last digit 1, which keeps the direction of a rounding decision. */
static void add_digit(Decimal *out, unsigned char digit)
{
    if (out->count == 0U && digit == 0U) {
        return;
    }
    if (out->count < (size_t)DIGIT_CAP) {
        out->digits[out->count] = digit;
        out->count++;
        return;
    }
    out->power++;
    if (digit != 0U && out->count == (size_t)DIGIT_CAP) {
        out->digits[out->count] = 1U;
        out->count++;
        out->power--;
    }
}

static void read_decimal(const char *text, size_t len, Decimal *out)
{
    bool fraction = false;
    size_t pos = 0U;
    out->count = 0U;
    out->power = 0;
    out->negative = (bool)(text[0] == '-');
    if (out->negative) {
        pos++;
    }
    for (; pos < len && (is_digit(text[pos]) || text[pos] == '.'); ++pos) {
        if (text[pos] == '.') {
            fraction = true;
            continue;
        }
        add_digit(out, (unsigned char)(text[pos] - '0'));
        if (fraction) {
            out->power--;
        }
    }
    if (pos < len) {
        out->power += read_exponent(text, pos + 1U, len);
    }
    while (out->count > 0U && out->digits[out->count - 1U] == 0U) {
        out->count--;
        out->power++;
    }
}

static void big_multiply(Big *value, uint32_t factor)
{
    uint64_t carry = 0U;
    for (size_t i = 0U; i < (size_t)LIMBS; ++i) {
        carry += (uint64_t)value->limb[i] * factor;
        value->limb[i] = (uint32_t)(carry & 0xFFFFFFFFU);
        carry >>= 32U;
    }
}

static void big_add(Big *value, uint32_t addend)
{
    uint64_t carry = addend;
    for (size_t i = 0U; i < (size_t)LIMBS; ++i) {
        carry += value->limb[i];
        value->limb[i] = (uint32_t)(carry & 0xFFFFFFFFU);
        carry >>= 32U;
    }
}

static bool big_less(const Big *left, const Big *right)
{
    for (size_t i = (size_t)LIMBS; i > 0U; --i) {
        if (left->limb[i - 1U] != right->limb[i - 1U]) {
            return (bool)(left->limb[i - 1U] < right->limb[i - 1U]);
        }
    }
    return false;
}

static void big_subtract(Big *value, const Big *other)
{
    uint64_t borrow = 0U;
    for (size_t i = 0U; i < (size_t)LIMBS; ++i) {
        uint64_t take = (uint64_t)other->limb[i] + borrow;
        uint64_t have = value->limb[i];
        borrow = have < take ? 1U : 0U;
        value->limb[i] = (uint32_t)((have + (borrow << 32U) - take) & 0xFFFFFFFFU);
    }
}

/* Round top / bottom to 53 bits, half to even. Both values are positive and
 * leave one free limb, so the shifts cannot lose a bit. */
static Binary round_ratio(Big top, Big bottom)
{
    Binary result = {0U, 1 - (int)MANTISSA_BITS};
    for (int i = 0; i < LIMBS * 32 && !big_less(&top, &bottom); ++i) {
        big_multiply(&bottom, 2U);
        result.exponent++;
    }
    for (int i = 0; i < LIMBS * 32 && big_less(&top, &bottom); ++i) {
        big_multiply(&top, 2U);
        result.exponent--;
    }
    for (int i = 0; i < MANTISSA_BITS; ++i) {
        result.mantissa *= 2U;
        if (!big_less(&top, &bottom)) {
            big_subtract(&top, &bottom);
            result.mantissa++;
        }
        big_multiply(&top, 2U);
    }
    if (big_less(&bottom, &top)
        || (!big_less(&top, &bottom) && (result.mantissa & 1U) != 0U)) {
        result.mantissa++;
    }
    return result;
}

/* Round a positive binary value to an integer, half away from zero. */
static uint64_t round_integer(Binary value)
{
    if (value.exponent >= 0 || value.exponent < -63) {
        return 0U;
    }
    unsigned shift = (unsigned)(-value.exponent);
    return (value.mantissa + ((uint64_t)1U << (shift - 1U))) >> shift;
}

/* The value has more than six decimals. Repeat KiCad's two roundings. The
 * magnitude is in the range 10^-9 to 10^4 millimetres, so every integer fits. */
static uint64_t convert_exact(const Decimal *value)
{
    Big top = {{0U}};
    Big bottom = {{1U}};
    for (size_t i = 0U; i < value->count; ++i) {
        big_multiply(&top, 10U);
        big_add(&top, value->digits[i]);
    }
    for (long long i = value->power; i < 0; ++i) {
        big_multiply(&bottom, 10U);
    }
    Binary millimetres = round_ratio(top, bottom);
    Big product = {{(uint32_t)(millimetres.mantissa & 0xFFFFFFFFU),
                    (uint32_t)(millimetres.mantissa >> 32U)}};
    Big one = {{1U}};
    big_multiply(&product, 1000000U);
    Binary nanometres = round_ratio(product, one);
    nanometres.exponent += millimetres.exponent;
    return round_integer(nanometres);
}

/* The value is a whole number of nanometres. */
static uint64_t convert_whole(const Decimal *value)
{
    uint64_t result = 0U;
    for (size_t i = 0U; i < value->count; ++i) {
        result = result * 10U + value->digits[i];
    }
    for (long long i = -NM_POWER; i < value->power; ++i) {
        result *= 10U;
    }
    return result;
}

bool cp_board_length_nm(const char *text, size_t len, int32_t *nm)
{
    Decimal value;
    if (text == NULL || nm == NULL || len == 0U || text[0] == '+') {
        return false;
    }
    read_decimal(text, len, &value);
    *nm = 0;
    if (value.count == 0U) {
        return true;
    }
    long long magnitude = value.power + (long long)value.count;
    if (magnitude > 309 || magnitude < -323) {
        return false;
    }
    uint64_t result = 0U;
    if (magnitude > 4) {
        result = (uint64_t)CP_BOARD_MAX_NM;
    } else if (value.power >= -NM_POWER) {
        result = convert_whole(&value);
    } else if (magnitude > -9) {
        result = convert_exact(&value);
    }
    if (result > (uint64_t)CP_BOARD_MAX_NM) {
        result = (uint64_t)CP_BOARD_MAX_NM;
    }
    *nm = value.negative ? -(int32_t)result : (int32_t)result;
    return true;
}

bool cp_board_length_format(char out[CP_BOARD_LENGTH_CAP], int32_t nm)
{
    if (out == NULL || nm <= 0) {
        return false;
    }
    char reversed[CP_BOARD_LENGTH_CAP];
    size_t count = 0U;
    size_t used = 0U;
    for (int32_t rest = nm; rest > 0 || count <= (size_t)NM_POWER; rest /= 10) {
        reversed[count] = (char)('0' + rest % 10);
        count++;
    }
    size_t low = 0U;
    while (low < (size_t)NM_POWER && reversed[low] == '0') {
        low++;
    }
    for (size_t i = count; i > low || i > (size_t)NM_POWER; --i) {
        if (i == (size_t)NM_POWER) {
            out[used] = '.';
            used++;
        }
        out[used] = reversed[i - 1U];
        used++;
    }
    out[used] = '\0';
    return true;
}
