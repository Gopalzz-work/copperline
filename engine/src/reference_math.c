#include "reference_math.h"
#include "status.h"
#include "text.h"

enum {
    MAX_EXPONENT = 200,
    MAX_SHIFT = 20,
    LIMBS = 4,
    MICRO_EXPONENT = -6,
    WORD_BITS = 64
};

static const uint64_t DIGITS_18 = 1000000000000000000ULL;
static const uint64_t DIGITS_17 = 100000000000000000ULL;

/* Names of requirements_units.c, in the base units V, A, s and degC. */
static const CpRefUnit UNITS[] = {
    {"uV", {1, 0, 0, 0}, -6},     {"mV", {1, 0, 0, 0}, -3},
    {"V", {1, 0, 0, 0}, 0},       {"kV", {1, 0, 0, 0}, 3},
    {"uA", {0, 1, 0, 0}, -6},     {"mA", {0, 1, 0, 0}, -3},
    {"A", {0, 1, 0, 0}, 0},       {"degC", {0, 0, 0, 1}, 0},
    {"uW", {1, 1, 0, 0}, -6},     {"mW", {1, 1, 0, 0}, -3},
    {"W", {1, 1, 0, 0}, 0},       {"kW", {1, 1, 0, 0}, 3},
    {"uohm", {1, -1, 0, 0}, -6},  {"mohm", {1, -1, 0, 0}, -3},
    {"ohm", {1, -1, 0, 0}, 0},    {"kohm", {1, -1, 0, 0}, 3},
    {"Mohm", {1, -1, 0, 0}, 6},   {"pF", {-1, 1, 1, 0}, -12},
    {"nF", {-1, 1, 1, 0}, -9},    {"uF", {-1, 1, 1, 0}, -6},
    {"mF", {-1, 1, 1, 0}, -3},    {"F", {-1, 1, 1, 0}, 0},
    {"uH", {1, -1, 1, 0}, -6},    {"mH", {1, -1, 1, 0}, -3},
    {"H", {1, -1, 1, 0}, 0},      {"Hz", {0, 0, -1, 0}, 0},
    {"kHz", {0, 0, -1, 0}, 3},    {"MHz", {0, 0, -1, 0}, 6},
    {"ns", {0, 0, 1, 0}, -9},     {"us", {0, 0, 1, 0}, -6},
    {"ms", {0, 0, 1, 0}, -3},     {"s", {0, 0, 1, 0}, 0},
    {"1", {0, 0, 0, 0}, 0},       {"%", {0, 0, 0, 0}, -2},
    {"degC/W", {-1, -1, 0, 1}, 0}};

static const char *const OP_NAMES[CP_REF_OP_COUNT] = {
    "", "add", "subtract", "multiply", "divide"};

void cp_ref_set_add(CpRefSet *set, size_t index)
{
    if (set != NULL && index < (size_t)CP_REF_SET_BITS) {
        set->bits[index / (size_t)WORD_BITS] |=
            (uint64_t)1U << (index % (size_t)WORD_BITS);
    }
}

bool cp_ref_set_has(const CpRefSet *set, size_t index)
{
    if (set == NULL || index >= (size_t)CP_REF_SET_BITS) {
        return false;
    }
    uint64_t word = set->bits[index / (size_t)WORD_BITS];
    return (bool)(((word >> (index % (size_t)WORD_BITS)) & 1U) != 0U);
}

void cp_ref_set_join(CpRefSet *into, const CpRefSet *from)
{
    for (size_t i = 0U; i < (size_t)CP_REF_SET_WORDS; ++i) {
        into->bits[i] |= from->bits[i];
    }
}

bool cp_ref_set_meet(const CpRefSet *left, const CpRefSet *right)
{
    uint64_t common = 0U;
    for (size_t i = 0U; i < (size_t)CP_REF_SET_WORDS; ++i) {
        common |= left->bits[i] & right->bits[i];
    }
    return (bool)(common != 0U);
}

bool cp_ref_set_empty(const CpRefSet *set)
{
    return (bool)!cp_ref_set_meet(set, set);
}

const CpRefUnit *cp_ref_unit_find(const char *name)
{
    for (size_t i = 0U; i < sizeof UNITS / sizeof UNITS[0]; ++i) {
        if (cp_text_is(name, UNITS[i].name)) {
            return &UNITS[i];
        }
    }
    return NULL;
}

bool cp_ref_dims_equal(const CpRefDims *left, const CpRefDims *right)
{
    return (bool)(left->volt == right->volt && left->ampere == right->ampere
                  && left->second == right->second
                  && left->degree == right->degree);
}

const char *cp_ref_op_name(CpRefOp op)
{
    size_t index = (size_t)op;
    return index < (size_t)CP_REF_OP_COUNT ? OP_NAMES[index] : "";
}

CpRefOp cp_ref_op_parse(const char *name)
{
    for (size_t i = 1U; i < (size_t)CP_REF_OP_COUNT; ++i) {
        if (cp_text_is(name, OP_NAMES[i])) {
            return (CpRefOp)i;
        }
    }
    return CP_REF_OP_NONE;
}

bool cp_ref_dims_apply(CpRefOp op, const CpRefDims *a, const CpRefDims *b,
                       CpRefDims *out)
{
    if (op == CP_REF_OP_ADD || op == CP_REF_OP_SUBTRACT) {
        *out = *a;
        return cp_ref_dims_equal(a, b);
    }
    int sign = op == CP_REF_OP_DIVIDE ? -1 : 1;
    const CpRefDims result = {a->volt + (sign * b->volt),
        a->ampere + (sign * b->ampere), a->second + (sign * b->second),
        a->degree + (sign * b->degree)};
    *out = result;
    return (bool)(op == CP_REF_OP_MULTIPLY || op == CP_REF_OP_DIVIDE);
}

/* A magnitude before the last rounding. rest is true when digits below mag
 * were not zero. */
typedef struct {
    bool negative;
    bool rest;
    bool up;
    uint64_t mag;
    int exp;
} Raw;

static uint64_t magnitude(int64_t value)
{
    return value < 0 ? (uint64_t)0U - (uint64_t)value : (uint64_t)value;
}

/* Round in the stated direction, remove trailing zeros and check the size. */
static bool settle(const Raw *raw, CpRefNumber *out)
{
    uint64_t mag = raw->mag;
    int exp = raw->exp;
    bool rest = raw->rest;
    while (mag >= DIGITS_18) {
        rest = (bool)(rest || mag % 10U != 0U);
        mag /= 10U;
        exp++;
    }
    if (rest && raw->up != raw->negative) {
        mag++;
    }
    while (mag != 0U && mag % 10U == 0U) {
        mag /= 10U;
        exp++;
    }
    if (mag == 0U) {
        exp = 0;
    }
    if (exp > MAX_EXPONENT || exp < -MAX_EXPONENT) {
        return false;
    }
    out->mant = raw->negative ? -(int64_t)mag : (int64_t)mag;
    out->exp = exp;
    return true;
}

static int digit_count(uint64_t mag)
{
    int count = 0;
    while (mag != 0U) {
        mag /= 10U;
        count++;
    }
    return count;
}

static int compare_magnitude(const CpRefNumber *left, const CpRefNumber *right)
{
    uint64_t a = magnitude(left->mant);
    uint64_t b = magnitude(right->mant);
    int a_digits = digit_count(a);
    int b_digits = digit_count(b);
    int order = (a_digits + left->exp) - (b_digits + right->exp);
    if (order != 0) {
        return order < 0 ? -1 : 1;
    }
    for (; a_digits < b_digits; ++a_digits) {
        a *= 10U;
    }
    for (; b_digits < a_digits; ++b_digits) {
        b *= 10U;
    }
    if (a == b) {
        return 0;
    }
    return a < b ? -1 : 1;
}

static int sign_of(int64_t value)
{
    if (value == 0) {
        return 0;
    }
    return value < 0 ? -1 : 1;
}

int cp_ref_number_compare(const CpRefNumber *left, const CpRefNumber *right)
{
    int a = sign_of(left->mant);
    int b = sign_of(right->mant);
    if (a != b) {
        return a < b ? -1 : 1;
    }
    return a == 0 ? 0 : a * compare_magnitude(left, right);
}

/* Both numbers are not zero. The exponent of a is not below that of b. */
static bool add_ordered(const CpRefNumber *a, const CpRefNumber *b, bool up,
                        CpRefNumber *out)
{
    uint64_t large = magnitude(a->mant);
    uint64_t small = magnitude(b->mant);
    int exp = a->exp;
    while (exp > b->exp && large < DIGITS_17) {
        large *= 10U;
        exp--;
    }
    bool rest = false;
    for (int i = 0; i < MAX_SHIFT && i < exp - b->exp; ++i) {
        rest = (bool)(rest || small % 10U != 0U);
        small /= 10U;
    }
    int64_t sum = a->mant < 0 ? -(int64_t)large : (int64_t)large;
    sum += b->mant < 0 ? -(int64_t)small : (int64_t)small;
    if (rest && up && b->mant > 0) {
        sum++;
    }
    if (rest && !up && b->mant < 0) {
        sum--;
    }
    const Raw raw = {(bool)(sum < 0), false, up, magnitude(sum), exp};
    return settle(&raw, out);
}

static bool add(const CpRefNumber *a, const CpRefNumber *b, bool up,
                CpRefNumber *out)
{
    if (a->mant == 0 || b->mant == 0) {
        *out = a->mant == 0 ? *b : *a;
        return true;
    }
    return a->exp >= b->exp ? add_ordered(a, b, up, out)
                            : add_ordered(b, a, up, out);
}

/* The exact product of two magnitudes in 32-bit limbs, low limb first. */
static void multiply_exact(uint64_t a, uint64_t b, uint64_t limbs[LIMBS]) // NOLINT(bugprone-easily-swappable-parameters)
{
    const uint64_t mask = 0xFFFFFFFFULL;
    uint64_t low = (a & mask) * (b & mask);
    uint64_t left = (a >> 32U) * (b & mask);
    uint64_t right = (a & mask) * (b >> 32U);
    uint64_t high = (a >> 32U) * (b >> 32U);
    uint64_t middle = (low >> 32U) + (left & mask) + (right & mask);
    high += (left >> 32U) + (right >> 32U) + (middle >> 32U);
    limbs[0] = low & mask;
    limbs[1] = middle & mask;
    limbs[2] = high & mask;
    limbs[3] = high >> 32U;
}

static uint64_t divide_ten(uint64_t limbs[LIMBS])
{
    uint64_t rest = 0U;
    for (size_t i = (size_t)LIMBS; i > 0U; --i) {
        uint64_t part = (rest << 32U) | limbs[i - 1U];
        limbs[i - 1U] = part / 10U;
        rest = part % 10U;
    }
    return rest;
}

static bool multiply(const CpRefNumber *a, const CpRefNumber *b, bool up,
                     CpRefNumber *out)
{
    uint64_t limbs[LIMBS];
    multiply_exact(magnitude(a->mant), magnitude(b->mant), limbs);
    Raw raw = {(bool)((a->mant < 0) != (b->mant < 0)), false, up, 0U,
               a->exp + b->exp};
    while (limbs[2] != 0U || limbs[3] != 0U) {
        raw.rest = (bool)(divide_ten(limbs) != 0U || raw.rest);
        raw.exp++;
    }
    raw.mag = (limbs[1] << 32U) | limbs[0];
    return settle(&raw, out);
}

static bool divide(const CpRefNumber *a, const CpRefNumber *b, bool up,
                   CpRefNumber *out)
{
    uint64_t divisor = magnitude(b->mant);
    if (divisor == 0U) {
        return false;
    }
    uint64_t rest = magnitude(a->mant) % divisor;
    Raw raw = {(bool)((a->mant < 0) != (b->mant < 0)), false, up,
               magnitude(a->mant) / divisor, a->exp - b->exp};
    while (rest != 0U && raw.mag < DIGITS_17
           && raw.exp > -(2 * MAX_EXPONENT)) {
        rest *= 10U;
        raw.mag = (raw.mag * 10U) + (rest / divisor);
        rest %= divisor;
        raw.exp--;
    }
    raw.rest = (bool)(rest != 0U);
    return settle(&raw, out);
}

bool cp_ref_number_make(int64_t micro, const CpRefUnit *unit, CpRefNumber *out)
{
    if (unit == NULL || magnitude(micro) >= DIGITS_18) {
        return false;
    }
    const Raw raw = {(bool)(micro < 0), false, false, magnitude(micro),
                     unit->exp + MICRO_EXPONENT};
    return settle(&raw, out);
}

/* A single value has no direction, because it has only one corner. */
static void set_leaf(CpRefRange *range, size_t index)
{
    cp_zero_bytes(&range->up, sizeof range->up);
    cp_zero_bytes(&range->down, sizeof range->down);
    if (cp_ref_number_compare(&range->lo, &range->hi) != 0) {
        cp_ref_set_add(&range->up, index);
    }
}

bool cp_ref_range_make(const int64_t micro[2], const CpRefUnit *unit,
                       size_t index, CpRefRange *out)
{
    cp_zero_bytes(out, sizeof *out);
    if (unit == NULL || micro[0] > micro[1]
        || !cp_ref_number_make(micro[0], unit, &out->lo)
        || !cp_ref_number_make(micro[1], unit, &out->hi)) {
        return false;
    }
    out->dims = unit->dims;
    set_leaf(out, index);
    return true;
}

bool cp_ref_range_tolerance(CpRefRange *range, int64_t tolerance, size_t index) // NOLINT(bugprone-easily-swappable-parameters)
{
    const int64_t whole = 100000000;
    if (tolerance < 0 || tolerance >= whole || range->lo.mant <= 0) {
        return false;
    }
    const CpRefNumber low = {whole - tolerance, -8};
    const CpRefNumber high = {whole + tolerance, -8};
    if (!multiply(&range->lo, &low, false, &range->lo)
        || !multiply(&range->hi, &high, true, &range->hi)) {
        return false;
    }
    set_leaf(range, index);
    return true;
}

static int range_sign(const CpRefRange *range)
{
    if (range->lo.mant >= 0) {
        return 1;
    }
    return range->hi.mant <= 0 ? -1 : 0;
}

/* Add the inputs of one operand. A negative sign turns their direction. With
 * the sign 0 the direction is not known. */
static void follow(CpRefRange *out, const CpRefRange *in, int sign)
{
    if (sign >= 0) {
        cp_ref_set_join(&out->up, &in->up);
        cp_ref_set_join(&out->down, &in->down);
    }
    if (sign <= 0) {
        cp_ref_set_join(&out->up, &in->down);
        cp_ref_set_join(&out->down, &in->up);
    }
}

static bool range_sum(const CpRefRange *a, const CpRefRange *b, bool subtract,
                      CpRefRange *out)
{
    CpRefNumber low = subtract ? b->hi : b->lo;
    CpRefNumber high = subtract ? b->lo : b->hi;
    if (subtract) {
        low.mant = -low.mant;
        high.mant = -high.mant;
    }
    follow(out, a, 1);
    follow(out, b, subtract ? -1 : 1);
    return (bool)(add(&a->lo, &low, false, &out->lo)
                  && add(&a->hi, &high, true, &out->hi));
}

/* Compare the results of all four corners. */
static bool range_corners(CpRefOp op, const CpRefRange *a, const CpRefRange *b,
                          CpRefRange *out)
{
    const CpRefNumber *left[2] = {&a->lo, &a->hi};
    const CpRefNumber *right[2] = {&b->lo, &b->hi};
    bool product = (bool)(op == CP_REF_OP_MULTIPLY);
    for (size_t i = 0U; i < 4U; ++i) {
        CpRefNumber low = {0, 0};
        CpRefNumber high = {0, 0};
        const CpRefNumber *x = left[i / 2U];
        const CpRefNumber *y = right[i % 2U];
        bool ok = product ? (bool)(multiply(x, y, false, &low)
                                   && multiply(x, y, true, &high))
                          : (bool)(divide(x, y, false, &low)
                                   && divide(x, y, true, &high));
        if (!ok) {
            return false;
        }
        if (i == 0U || cp_ref_number_compare(&low, &out->lo) < 0) {
            out->lo = low;
        }
        if (i == 0U || cp_ref_number_compare(&high, &out->hi) > 0) {
            out->hi = high;
        }
    }
    follow(out, a, range_sign(b));
    follow(out, b, product ? range_sign(a) : -range_sign(a));
    return true;
}

CpRefMath cp_ref_range_apply(CpRefOp op, const CpRefRange *a,
                             const CpRefRange *b, CpRefRange *out)
{
    CpRefRange result;
    cp_zero_bytes(&result, sizeof result);
    cp_zero_bytes(out, sizeof *out);
    if (!cp_ref_dims_apply(op, &a->dims, &b->dims, &result.dims)) {
        return CP_REF_MATH_UNIT;
    }
    if (op == CP_REF_OP_DIVIDE && b->lo.mant <= 0 && b->hi.mant >= 0) {
        return CP_REF_MATH_ZERO;
    }
    bool sum = (bool)(op == CP_REF_OP_ADD || op == CP_REF_OP_SUBTRACT);
    bool ok = sum ? range_sum(a, b, (bool)(op == CP_REF_OP_SUBTRACT), &result)
                  : range_corners(op, a, b, &result);
    if (!ok) {
        return CP_REF_MATH_RANGE;
    }
    *out = result;
    return CP_REF_MATH_OK;
}

bool cp_ref_range_wide(const CpRefRange *range)
{
    return cp_ref_set_meet(&range->up, &range->down);
}

/* Write the digits with a decimal point after the first point digits. */
static void write_plain(CpText *text, const char *digits, int count, int point) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (point <= 0) {
        cp_text_add(text, "0.");
        for (int i = point; i < 0; ++i) {
            cp_text_char(text, '0');
        }
    }
    for (int i = 0; i < count; ++i) {
        if (i == point && i > 0) {
            cp_text_char(text, '.');
        }
        cp_text_char(text, digits[i]);
    }
    for (int i = count; i < point; ++i) {
        cp_text_char(text, '0');
    }
}

bool cp_ref_number_format(const CpRefNumber *number, const CpRefUnit *unit,
                          bool up, char out[CP_REF_NUMBER_CAP])
{
    const uint64_t limit = 1000000000U;
    Raw raw = {(bool)(number->mant < 0), false, up, magnitude(number->mant),
               number->exp - unit->exp};
    while (raw.mag >= limit) {
        raw.rest = (bool)(raw.rest || raw.mag % 10U != 0U);
        raw.mag /= 10U;
        raw.exp++;
    }
    CpRefNumber rounded = {0, 0};
    CpText text;
    cp_text_init(&text, out, (size_t)CP_REF_NUMBER_CAP);
    if (!settle(&raw, &rounded)) {
        return false;
    }
    if (rounded.mant == 0) {
        cp_text_add(&text, "0");
        return (bool)!text.failed;
    }
    char digits[CP_REF_SET_BITS / 8] = {0};
    uint64_t mag = magnitude(rounded.mant);
    int count = digit_count(mag);
    for (int i = count; i > 0; --i) {
        digits[i - 1] = (char)('0' + (int)(mag % 10U));
        mag /= 10U;
    }
    if (rounded.mant < 0) {
        cp_text_char(&text, '-');
    }
    int point = count + rounded.exp;
    bool plain = (bool)(point > -MAX_SHIFT && point <= MAX_SHIFT);
    write_plain(&text, digits, count, plain ? point : count);
    if (!plain) {
        cp_text_add(&text, rounded.exp < 0 ? "e-" : "e");
        cp_text_uint(&text, (unsigned long long)(rounded.exp < 0
                                                     ? -rounded.exp
                                                     : rounded.exp));
    }
    return (bool)!text.failed;
}
