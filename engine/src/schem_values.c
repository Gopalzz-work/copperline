#include <float.h>
#include <stdlib.h>
#include <string.h>
#include "schem_values.h"
#include "schem_text.h"
#include "text.h"

/* The part numbers and values of the circuit. No statement is lost: each one
 * is the source of the value, equal to it, overridden by the plan with a
 * reason, or listed as not compared. */

#define COUNT_OF(items) (sizeof(items) / sizeof((items)[0]))

enum { MAX_EXPONENT = 99, SHORT_DIGITS = 12, DOUBLE_DIGITS = 16, MAX_WORDS = 16 };

_Static_assert(DBL_MANT_DIG == 53 && sizeof(double) == sizeof(uint64_t),
               "The rule for float noise needs a binary64 double.");

/* Amounts */

typedef struct {
    const char *text;
    int power;
    CpAmountUnit unit;
} Mark;

static const Mark prefixes[] = {
    {"p", -12, CP_AMOUNT_ANY}, {"n", -9, CP_AMOUNT_ANY},
    {"u", -6, CP_AMOUNT_ANY}, {"\xC2\xB5", -6, CP_AMOUNT_ANY},
    {"\xCE\xBC", -6, CP_AMOUNT_ANY}, {"m", -3, CP_AMOUNT_ANY},
    {"k", 3, CP_AMOUNT_ANY}, {"K", 3, CP_AMOUNT_ANY},
    {"M", 6, CP_AMOUNT_ANY}, {"G", 9, CP_AMOUNT_ANY},
    {"R", 0, CP_AMOUNT_OHM}};

/* A longer text is before its own start. */
static const Mark units[] = {
    {"ohms", 0, CP_AMOUNT_OHM}, {"ohm", 0, CP_AMOUNT_OHM},
    {"Ohm", 0, CP_AMOUNT_OHM}, {"\xCE\xA9", 0, CP_AMOUNT_OHM},
    {"\xE2\x84\xA6", 0, CP_AMOUNT_OHM}, {"F", 0, CP_AMOUNT_FARAD},
    {"Hz", 0, CP_AMOUNT_HERTZ}, {"H", 0, CP_AMOUNT_HENRY},
    {"V", 0, CP_AMOUNT_VOLT}, {"A", 0, CP_AMOUNT_AMPERE},
    {"W", 0, CP_AMOUNT_WATT}, {"%", 0, CP_AMOUNT_PERCENT}};

/* The sign of a tolerance has no meaning before a percentage. */
static const Mark signs[] = {
    {"\xC2\xB1", 0, CP_AMOUNT_ANY}, {"+/-", 0, CP_AMOUNT_ANY},
    {"+-", 0, CP_AMOUNT_ANY}};

static bool is_digit(char c)
{
    return (bool)(c >= '0' && c <= '9');
}

static size_t mark_at(const char *text, const Mark *mark)
{
    size_t i = 0U;
    while (mark->text[i] != '\0' && text[i] == mark->text[i]) {
        i++;
    }
    return mark->text[i] == '\0' ? i : 0U;
}

/* Add the digits at the start of the text. A digit after the point lowers the
 * exponent. Return their number. */
static size_t take_digits(CpAmount *a, const char *text, bool fraction)
{
    size_t i = 0U;
    for (; is_digit(text[i]) && a->count < (size_t)CP_AMOUNT_DIGITS; ++i) {
        a->exponent -= fraction ? 1 : 0;
        if (a->count > 0U || text[i] != '0') {
            a->digits[a->count] = text[i];
            a->count++;
        }
    }
    return i;
}

/* The shortest form, so that equal numbers have equal digits. */
static bool settle(CpAmount *a)
{
    while (a->count > 0U && a->digits[a->count - 1U] == '0') {
        a->count--;
        a->exponent++;
    }
    if (a->count == 0U) {
        a->exponent = 0;
    }
    return (bool)(a->count < (size_t)CP_AMOUNT_DIGITS
                  && a->exponent <= (int)MAX_EXPONENT
                  && a->exponent >= -(int)MAX_EXPONENT);
}

/* The digits with an optional fraction. Return the bytes, or 0. */
static size_t take_decimal(CpAmount *a, const char *text)
{
    size_t at = take_digits(a, text, false);
    if (at == 0U || text[at] != '.') {
        return at;
    }
    size_t more = take_digits(a, &text[at + 1U], true);
    return more == 0U ? 0U : at + 1U + more;
}

static size_t take_power(CpAmount *a, const char *text)
{
    size_t at = 0U;
    int power = 0;
    if (text[0] != 'e' && text[0] != 'E') {
        return 0U;
    }
    bool negative = (bool)(text[1] == '-');
    at = negative || text[1] == '+' ? 2U : 1U;
    for (; is_digit(text[at]) && power <= (int)MAX_EXPONENT; ++at) {
        power = power * 10 + (text[at] - '0');
    }
    a->exponent += negative ? -power : power;
    return at;
}

/* The digit after this one, which is not 9. */
static char next_digit(char digit)
{
    static const char digits[] = "123456789";
    return digits[digit - '0'];
}

/* Keep twelve digits, and round the last one. */
static CpAmount shorten(const CpAmount *a)
{
    CpAmount out = *a;
    bool carry = (bool)(a->digits[SHORT_DIGITS] >= '5');
    out.exponent += (int)a->count - (int)SHORT_DIGITS;
    out.count = (size_t)SHORT_DIGITS;
    for (size_t i = out.count; i > 0U && carry; --i) {
        carry = (bool)(out.digits[i - 1U] == '9');
        char next = '0';
        if (!carry) {
            next = next_digit(out.digits[i - 1U]);
        }
        out.digits[i - 1U] = next;
    }
    if (carry) {
        out.digits[0] = '1';
        out.exponent++;
    }
    return out;
}

/* The bits of the nearest double. The bits of two positive doubles that follow
 * each other differ by one. */
static uint64_t double_bits(const CpAmount *a)
{
    char text[CP_AMOUNT_DIGITS + 8];
    CpText out;
    union {
        double value;
        uint64_t bits;
    } number = {0.0};
    cp_text_init(&out, text, sizeof text);
    for (size_t i = 0U; i < a->count; ++i) {
        cp_text_char(&out, a->digits[i]);
    }
    cp_text_add(&out, a->exponent < 0 ? "e-" : "e");
    cp_text_uint(&out, (unsigned long long)abs(a->exponent));
    number.value = strtod(text, NULL);
    return number.bits;
}

/* A program that computes 10 * 1e-6 writes 0.000009999999999999999. A number
 * with 16 digits or more is the short decimal of 12 digits or less that is not
 * more than one unit in the last place of a double away, if there is one. */
static void drop_noise(CpAmount *a)
{
    if (a->count < (size_t)DOUBLE_DIGITS) {
        return;
    }
    CpAmount shorter = shorten(a);
    if (!settle(&shorter)) {
        return;
    }
    uint64_t left = double_bits(a);
    uint64_t right = double_bits(&shorter);
    if ((left > right ? left - right : right - left) <= 1U) {
        *a = shorter;
    }
}

bool cp_amount_from_number(const char *text, CpAmountUnit unit, CpAmount *out)
{
    if (text == NULL || out == NULL) {
        return false;
    }
    cp_zero_bytes(out, sizeof *out);
    out->unit = unit;
    size_t at = take_decimal(out, text);
    if (at == 0U) {
        return false;
    }
    at += take_power(out, &text[at]);
    if (text[at] != '\0' || !settle(out)) {
        return false;
    }
    drop_noise(out);
    return true;
}

static const Mark *find_mark(const char *text, const Mark *marks, size_t count)
{
    for (size_t i = 0U; i < count; ++i) {
        if (mark_at(text, &marks[i]) > 0U) {
            return &marks[i];
        }
    }
    return NULL;
}

static bool separator_at(const char *text)
{
    return (bool)(text[0] == ' ' || text[0] == '/'
                  || (text[0] == ',' && (text[1] == ' ' || text[1] == '\0')));
}

/* The end of a word: the end of the text, a separator or a tolerance. */
static bool word_end(const char *text)
{
    return (bool)(text[0] == '\0' || separator_at(text)
                  || find_mark(text, signs, COUNT_OF(signs)) != NULL);
}

static size_t skip_separators(const char *text)
{
    size_t at = 0U;
    while (separator_at(&text[at])) {
        at++;
    }
    return at;
}

/* A rating or a tolerance. It never goes without its unit. */
static bool is_rating(CpAmountUnit unit)
{
    return (bool)(unit >= CP_AMOUNT_VOLT);
}

/* A unit after the prefix, or after a space, as in 10k ohm. */
static size_t take_unit(CpAmount *a, const char *text, bool prefix)
{
    size_t at = prefix && text[0] == ' ' ? 1U : 0U;
    const Mark *unit = find_mark(&text[at], units, COUNT_OF(units));
    if (unit == NULL || a->unit != CP_AMOUNT_ANY
        || (prefix && unit->unit == CP_AMOUNT_PERCENT)) {
        return 0U;
    }
    size_t end = at + mark_at(&text[at], unit);
    if (at > 0U && (is_rating(unit->unit) || !word_end(&text[end]))) {
        return 0U;
    }
    a->unit = unit->unit;
    return end;
}

/* A prefix, more digits as in 4k7 and 6V3, and a unit. Each one is optional.
 * Return the bytes. */
static size_t take_marks(CpAmount *a, const char *text, bool whole)
{
    size_t at = 0U;
    const Mark *prefix = find_mark(text, prefixes, COUNT_OF(prefixes));
    if (prefix != NULL) {
        at = mark_at(text, prefix);
        a->unit = prefix->unit;
        if (whole) {
            at += take_digits(a, &text[at], true);
        }
        a->exponent += prefix->power;
    }
    at += take_unit(a, &text[at], (bool)(prefix != NULL));
    if (prefix == NULL && whole && a->unit == CP_AMOUNT_VOLT) {
        at += take_digits(a, &text[at], true);
    }
    return at;
}

/* 1/4 and 1/4W are one number. Return the bytes, or 0 if the denominator does
 * not give a finite decimal. */
static size_t take_fraction(CpAmount *a, const char *text)
{
    unsigned bottom = 0U;
    size_t at = 2U;
    for (; at < 6U && is_digit(text[at]); ++at) {
        bottom = bottom * 10U + (unsigned)(text[at] - '0');
    }
    /* A denominator below 100,000 has less than 17 factors of 2 or 5. */
    unsigned long long top = 1ULL;
    int exponent = 0;
    while (exponent > -17 && bottom > 0U && top % bottom != 0ULL) {
        top *= 10ULL;
        exponent--;
    }
    if (bottom == 0U || top % bottom != 0ULL || is_digit(text[at])) {
        return 0U;
    }
    char digits[24];
    CpText out;
    cp_text_init(&out, digits, sizeof digits);
    cp_text_uint(&out, top / bottom);
    (void)take_digits(a, digits, false);
    a->exponent += exponent;
    size_t unit = text[at] == ' ' ? at + 1U : at;
    if (text[unit] == 'W') {
        a->unit = CP_AMOUNT_WATT;
        at = unit + 1U;
    }
    return at;
}

/* Digits, the character / and more digits. The unit after them says what they
 * mean: 1/50V is 1 with a rating of 50 V, and 1/4W is one number. */
typedef enum { JOIN_NONE, JOIN_RATING, JOIN_FRACTION, JOIN_UNCLEAR } Join;

static Join join_at(const char *text)
{
    size_t top = 0U;
    while (is_digit(text[top])) {
        top++;
    }
    if (top == 0U || text[top] != '/' || !is_digit(text[top + 1U])) {
        return JOIN_NONE;
    }
    CpAmount second;
    cp_zero_bytes(&second, sizeof second);
    size_t at = top + 1U;
    at += take_decimal(&second, &text[at]);
    (void)take_marks(&second, &text[at], false);
    if (second.unit == CP_AMOUNT_VOLT || second.unit == CP_AMOUNT_PERCENT) {
        return JOIN_RATING;
    }
    bool one = (bool)(top == 1U && text[0] == '1');
    CpAmount value;
    cp_zero_bytes(&value, sizeof value);
    size_t length = one ? take_fraction(&value, text) : 0U;
    return length > 0U && word_end(&text[length]) ? JOIN_FRACTION
                                                  : JOIN_UNCLEAR;
}

static bool is_whole(const char *text, size_t length)
{
    size_t i = 0U;
    while (i < length && text[i] != '.') {
        i++;
    }
    return (bool)(i == length);
}

/* The amount at the start of the text. Return its bytes, or 0. */
static size_t take_amount(CpAmount *a, const char *text)
{
    Join join = join_at(text);
    if (join == JOIN_FRACTION) {
        return take_fraction(a, text);
    }
    size_t at = join == JOIN_UNCLEAR ? 0U : take_decimal(a, text);
    if (at == 0U || text[at] != ' ') {
        return at == 0U ? 0U
            : at + take_marks(a, &text[at], is_whole(text, at));
    }
    /* 4.7 uF, or 10 1%. Another word can be a unit that is not known. */
    size_t next = at + skip_separators(&text[at]);
    size_t marks = take_marks(a, &text[at + 1U], false);
    if (marks > 0U) {
        return at + 1U + marks;
    }
    return is_digit(text[next]) || text[at + 1U] == '/' || word_end(&text[next])
        ? at : 0U;
}

bool cp_amount_from_text(const char *text, CpAmount *out, size_t *rest)
{
    if (text == NULL || out == NULL || rest == NULL) {
        return false;
    }
    cp_zero_bytes(out, sizeof *out);
    size_t at = take_amount(out, text);
    if (at == 0U || !word_end(&text[at]) || !settle(out)) {
        return false;
    }
    *rest = at + skip_separators(&text[at]);
    return true;
}

/* The text after the amount */

/* A rating or a tolerance has the unit and the amount. Each other word has no
 * unit, and only its bytes count. */
typedef struct {
    CpAmount amount;
    const char *text;
    size_t length;
} Word;

static bool take_rating(Word *word, const char *text)
{
    const Mark *sign = find_mark(text, signs, COUNT_OF(signs));
    size_t skip = sign == NULL ? 0U : mark_at(text, sign);
    cp_zero_bytes(word, sizeof *word);
    size_t length = take_amount(&word->amount, &text[skip]);
    word->text = text;
    word->length = skip + length;
    return (bool)(length > 0U && word_end(&text[word->length])
        && (sign == NULL ? is_rating(word->amount.unit)
                         : word->amount.unit == CP_AMOUNT_PERCENT)
        && settle(&word->amount));
}

static void take_word(Word *word, const char *text)
{
    if (take_rating(word, text)) {
        return;
    }
    cp_zero_bytes(word, sizeof *word);
    word->text = text;
    const Mark *sign = find_mark(text, signs, COUNT_OF(signs));
    word->length = sign == NULL ? 1U : mark_at(text, sign);
    while (!word_end(&text[word->length])) {
        word->length++;
    }
}

/* Return false for more words than the list has. */
static bool take_words(const char *text, Word words[MAX_WORDS], size_t *count)
{
    size_t at = skip_separators(text);
    *count = 0U;
    while (text[at] != '\0' && *count < (size_t)MAX_WORDS) {
        take_word(&words[*count], &text[at]);
        at += words[*count].length;
        at += skip_separators(&text[at]);
        *count += 1U;
    }
    return (bool)(text[at] == '\0');
}

static bool same_word(const Word *left, const Word *right)
{
    if (left->amount.unit != CP_AMOUNT_ANY) {
        return cp_amount_same(&left->amount, &right->amount);
    }
    return (bool)(left->length == right->length
                  && memcmp(left->text, right->text, left->length) == 0);
}

/* The word of this unit with the same number of such words before it. */
static const Word *partner(const Word *words, size_t at, const Word *others, // NOLINT(bugprone-easily-swappable-parameters)
                           size_t count)
{
    size_t before = 0U;
    for (size_t i = 0U; i < at; ++i) {
        before += words[i].amount.unit == words[at].amount.unit ? 1U : 0U;
    }
    for (size_t i = 0U; i < count; ++i) {
        if (others[i].amount.unit != words[at].amount.unit) {
            continue;
        }
        if (before == 0U) {
            return &others[i];
        }
        before--;
    }
    return NULL;
}

/* The order of a voltage and a tolerance makes no difference. */
static bool same_rest(const char *left, const char *right)
{
    Word words[MAX_WORDS];
    Word others[MAX_WORDS];
    size_t count = 0U;
    size_t other_count = 0U;
    if (!take_words(left, words, &count)
        || !take_words(right, others, &other_count)) {
        return cp_text_is(left, right);
    }
    bool same = (bool)(count == other_count);
    for (size_t i = 0U; i < count && same; ++i) {
        const Word *other = partner(words, i, others, other_count);
        same = (bool)(other != NULL && same_word(&words[i], other));
    }
    return same;
}

/* A missing unit is usual for a resistance, but not for a rating. */
static bool units_agree(CpAmountUnit left, CpAmountUnit right)
{
    return (bool)(left == right
                  || (left == CP_AMOUNT_ANY && !is_rating(right))
                  || (right == CP_AMOUNT_ANY && !is_rating(left)));
}

bool cp_amount_same(const CpAmount *left, const CpAmount *right)
{
    if (left == NULL || right == NULL || left->count != right->count
        || left->exponent != right->exponent
        || !units_agree(left->unit, right->unit)) {
        return false;
    }
    size_t i = 0U;
    while (i < left->count && left->digits[i] == right->digits[i]) {
        i++;
    }
    return (bool)(i == left->count);
}

CpStatementResult cp_value_match(const CpAmount *left, const char *left_rest, // NOLINT(bugprone-easily-swappable-parameters)
                                 const CpAmount *right, const char *right_rest)
{
    if (left_rest == NULL || right_rest == NULL
        || !cp_amount_same(left, right)) {
        return CP_STATEMENT_NOT_COMPARED;
    }
    if ((left_rest[0] == '\0') != (right_rest[0] == '\0')) {
        return CP_STATEMENT_AMOUNT_ONLY;
    }
    return same_rest(left_rest, right_rest) ? CP_STATEMENT_EQUAL
                                            : CP_STATEMENT_NOT_COMPARED;
}

/* The power of three below the first digit, from pico to giga. */
static int scale_of(const CpAmount *a)
{
    int top = a->exponent + (int)a->count - 1;
    int scale = -12;
    while (scale < 9 && top >= scale + 3) {
        scale += 3;
    }
    return a->count == 0U ? 0 : scale;
}

/* The digit at a place, or 0 before the first and after the last one. */
static char digit_at(const CpAmount *amount, int place)
{
    if (place < 0 || place >= (int)amount->count) {
        return '0';
    }
    return amount->digits[place];
}

bool cp_amount_write(const CpAmount *amount, char out[CP_NAME_CAP])
{
    static const char *const names[] = {"p", "n", "u", "m", "", "k", "M", "G"};
    if (amount == NULL || out == NULL) {
        return false;
    }
    CpText text;
    cp_text_init(&text, out, (size_t)CP_NAME_CAP);
    int scale = scale_of(amount);
    /* The number of digits before the point. */
    int whole = (int)amount->count + amount->exponent - scale;
    if (whole <= 0) {
        cp_text_char(&text, '0');
    }
    for (int i = 0; i < whole; ++i) {
        cp_text_char(&text, digit_at(amount, i));
    }
    if (whole < (int)amount->count) {
        cp_text_char(&text, '.');
        for (int i = whole; i < (int)amount->count; ++i) {
            cp_text_char(&text, digit_at(amount, i));
        }
    }
    cp_text_add(&text, names[(scale + 12) / 3]);
    cp_text_add(&text, amount->unit == CP_AMOUNT_HERTZ ? "Hz" : "");
    return (bool)!text.failed;
}

/* Statements */

typedef struct {
    CpSchematic *design;
    const CpSchemPlan *plan;
    CpSchemError *error;
    size_t index;
    const CpPlanComponent *planned;
    const CpCircuitStatement *source; /* The source of the value, or NULL. */
} Values;

static CpAmountUnit field_unit(CpCircuitField field)
{
    static const struct {
        CpCircuitField field;
        CpAmountUnit unit;
    } known[] = {
        {CP_FIELD_RESISTANCE, CP_AMOUNT_OHM},
        {CP_FIELD_DISPLAY_RESISTANCE, CP_AMOUNT_OHM},
        {CP_FIELD_CAPACITANCE, CP_AMOUNT_FARAD},
        {CP_FIELD_DISPLAY_CAPACITANCE, CP_AMOUNT_FARAD},
        {CP_FIELD_INDUCTANCE, CP_AMOUNT_HENRY},
        {CP_FIELD_DISPLAY_INDUCTANCE, CP_AMOUNT_HENRY},
        {CP_FIELD_FREQUENCY, CP_AMOUNT_HERTZ},
        {CP_FIELD_DISPLAY_FREQUENCY, CP_AMOUNT_HERTZ}};
    for (size_t i = 0U; i < COUNT_OF(known); ++i) {
        if (known[i].field == field) {
            return known[i].unit;
        }
    }
    return CP_AMOUNT_ANY;
}

static bool is_number(CpCircuitField field)
{
    return (bool)(field >= CP_FIELD_RESISTANCE && field <= CP_FIELD_FREQUENCY);
}

bool cp_schem_field_compared(CpCircuitField field)
{
    return (bool)(field == CP_FIELD_PART_NUMBER
                  || (field >= CP_FIELD_RESISTANCE
                      && field <= CP_FIELD_DISPLAY_VALUE));
}

static bool refuse(const Values *v, const char *field, const char *reason, // NOLINT(bugprone-easily-swappable-parameters)
                   const char *message)
{
    char subject[CP_SCHEM_SUBJECT_CAP];
    CpText text;
    cp_text_init(&text, subject, sizeof subject);
    cp_text_add(&text, v->design->graph.components[v->index]
                           .source_component_id);
    cp_text_add(&text, ": ");
    cp_text_add(&text, field);
    return cp_schem_refuse(v->error, reason, subject, message);
}

/* The one statement of the fields from first to last. Return false for two. */
static bool one_statement(const Values *v, CpCircuitField first, // NOLINT(bugprone-easily-swappable-parameters)
                          CpCircuitField last, const CpCircuitStatement **out)
{
    const CpCircuitGraph *graph = &v->design->graph;
    const CpCircuitComponent *c = &graph->components[v->index];
    *out = NULL;
    for (size_t i = 0U; i < c->statement_count; ++i) {
        const CpCircuitStatement *s = &graph->statements[c->statement_start + i];
        if (s->field < first || s->field > last) {
            continue;
        }
        if (*out != NULL) {
            return refuse(v, cp_circuit_field_name(s->field), "ambiguous_value",
                "The circuit states more than one value. State the value in the plan, with an override for each other value.");
        }
        *out = s;
    }
    return true;
}

/* The unit of the one number that the circuit states, or any unit. */
static CpAmountUnit number_unit(const Values *v)
{
    const CpCircuitGraph *graph = &v->design->graph;
    const CpCircuitComponent *c = &graph->components[v->index];
    CpAmountUnit unit = CP_AMOUNT_ANY;
    size_t count = 0U;
    for (size_t i = 0U; i < c->statement_count; ++i) {
        CpCircuitField field = graph->statements[c->statement_start + i].field;
        if (is_number(field)) {
            unit = field_unit(field);
            count++;
        }
    }
    return count == 1U ? unit : CP_AMOUNT_ANY;
}

/* Compare a statement with the value: the amounts, and then the text after
 * them. out gets the place of a text that only one of them has. */
static CpStatementResult match_value(const Values *v,
                                     const CpCircuitStatement *s,
                                     CpSchemStatement *out)
{
    const char *value = v->design->components[v->index].value;
    CpAmount left;
    CpAmount right;
    size_t rest = 0U;
    size_t value_rest = 0U;
    if (cp_text_is(s->text, value) && !is_number(s->field)) {
        return CP_STATEMENT_EQUAL;
    }
    CpAmountUnit unit = field_unit(s->field);
    bool read = is_number(s->field)
        ? cp_amount_from_number(s->text, unit, &left)
        : cp_amount_from_text(s->text, &left, &rest);
    if (!read || !cp_amount_from_text(value, &right, &value_rest)) {
        return CP_STATEMENT_NOT_COMPARED;
    }
    if (left.unit == CP_AMOUNT_ANY) {
        left.unit = unit;
    }
    if (right.unit == CP_AMOUNT_ANY) {
        right.unit = number_unit(v);
    }
    const char *own = is_number(s->field) ? "" : &s->text[rest];
    CpStatementResult found =
        cp_value_match(&left, own, &right, &value[value_rest]);
    if (found == CP_STATEMENT_AMOUNT_ONLY) {
        out->rest_in_value = (bool)(own[0] == '\0');
        out->rest = out->rest_in_value ? value_rest : rest;
    }
    return found;
}

/* The index of the override, or the count of the plan. */
static size_t find_override(const Values *v, CpCircuitField field)
{
    for (size_t i = 0U; i < v->planned->override_count; ++i) {
        size_t at = v->planned->override_start + i;
        if (v->plan->overrides[at].field == field) {
            return at;
        }
    }
    return v->plan->override_count;
}

static bool is_display(CpCircuitField field)
{
    return (bool)(field >= CP_FIELD_DISPLAY_RESISTANCE
                  && field <= CP_FIELD_DISPLAY_VALUE);
}

static bool take_text(Values *v, const CpCircuitStatement *s)
{
    CpSchemComponent *c = &v->design->components[v->index];
    v->source = s;
    return (bool)((cp_schem_text_problem(s->text) == NULL
                   && cp_copy(c->value, sizeof c->value, s->text))
                  || refuse(v, cp_circuit_field_name(s->field),
                         "unsupported_text",
                         "KiCad gives a special meaning to this text. State the value in the plan, with an override."));
}

static bool take_number(Values *v, const CpCircuitStatement *s)
{
    CpSchemComponent *c = &v->design->components[v->index];
    CpAmount amount;
    v->source = s;
    return (bool)((cp_amount_from_number(s->text, field_unit(s->field), &amount)
                   && cp_amount_write(&amount, c->value))
                  || refuse(v, cp_circuit_field_name(s->field),
                         "unsupported_value",
                         "The number is negative, too large or too small, or it has too many digits. State the value in the plan, with an override."));
}

/* A display text with the same amount and more text, for example a tolerance,
 * becomes the value, so that nothing of it is lost. */
static bool take_full_text(Values *v)
{
    const CpCircuitGraph *graph = &v->design->graph;
    const CpCircuitComponent *c = &graph->components[v->index];
    for (size_t i = 0U; i < c->statement_count; ++i) {
        const CpCircuitStatement *s = &graph->statements[c->statement_start + i];
        CpSchemStatement found = {CP_STATEMENT_NOT_COMPARED, 0U, 0U, false};
        if (is_display(s->field)
            && find_override(v, s->field) >= v->plan->override_count
            && match_value(v, s, &found) == CP_STATEMENT_AMOUNT_ONLY
            && !found.rest_in_value) {
            return take_text(v, s);
        }
    }
    return true;
}

/* The value of the plan, a number, a display text, or the orderable ID. */
static bool choose_value(Values *v)
{
    CpSchemComponent *c = &v->design->components[v->index];
    const CpCircuitStatement *s = NULL;
    c->value_source = CP_VALUE_PLAN;
    if (v->planned->value[0] != '\0') {
        return cp_copy(c->value, sizeof c->value, v->planned->value);
    }
    if (!one_statement(v, CP_FIELD_RESISTANCE, CP_FIELD_FREQUENCY, &s)
        || (s == NULL && !one_statement(v, CP_FIELD_DISPLAY_RESISTANCE,
                                        CP_FIELD_DISPLAY_FREQUENCY, &s))
        || (s == NULL && !one_statement(v, CP_FIELD_DISPLAY_VALUE,
                                        CP_FIELD_DISPLAY_VALUE, &s))) {
        return false;
    }
    if (s == NULL) {
        c->value_source = CP_VALUE_PART;
        return cp_copy(c->value, sizeof c->value,
                       v->design->parts[c->part].orderable_id);
    }
    c->value_source = CP_VALUE_CIRCUIT;
    return (bool)((is_number(s->field) ? take_number(v, s) : take_text(v, s))
                  && take_full_text(v));
}

static bool compare_statement(Values *v, size_t at)
{
    const CpCircuitStatement *s = &v->design->graph.statements[at];
    CpSchemStatement *out = &v->design->statements[at];
    const char *name = cp_circuit_field_name(s->field);
    const CpSchemComponent *c = &v->design->components[v->index];
    size_t override = find_override(v, s->field);
    bool stated = (bool)(override < v->plan->override_count);
    out->override = override;
    out->result = CP_STATEMENT_NOT_COMPARED;
    out->rest = 0U;
    out->rest_in_value = false;
    if (!cp_schem_field_compared(s->field)) {
        return true;
    }
    CpStatementResult found = CP_STATEMENT_NOT_COMPARED;
    if (s->field != CP_FIELD_PART_NUMBER) {
        found = match_value(v, s, out);
    } else if (cp_text_is(s->text, v->design->parts[c->part].orderable_id)) {
        found = CP_STATEMENT_EQUAL;
    }
    bool same = (bool)(found == CP_STATEMENT_EQUAL);
    if ((same || found == CP_STATEMENT_AMOUNT_ONLY) && !stated) {
        out->result = same && s == v->source ? CP_STATEMENT_USED : found;
        return true;
    }
    if (same) {
        return refuse(v, name, "unused_override",
            "The circuit agrees with the project. Remove this override from the plan.");
    }
    if (stated && !cp_text_is(v->plan->overrides[override].circuit, s->text)) {
        return refuse(v, name, "stale_override",
            "The circuit does not state the value that this override names.");
    }
    if (stated) {
        out->result = CP_STATEMENT_OVERRIDDEN;
        return true;
    }
    return s->field == CP_FIELD_PART_NUMBER
        ? refuse(v, name, "part_number_conflict",
            "The circuit states another manufacturer part number than the part record. Correct one of them, or add an override with a reason to the plan.")
        : refuse(v, name, "value_conflict",
            "The circuit states another value than the plan, or than another field. Correct one of them, or add an override with a reason to the plan.");
}

/* Each override of the plan must name a field that the circuit states. */
static bool overrides_apply(const Values *v)
{
    const CpCircuitGraph *graph = &v->design->graph;
    const CpCircuitComponent *c = &graph->components[v->index];
    for (size_t i = 0U; i < v->planned->override_count; ++i) {
        const CpPlanOverride *item =
            &v->plan->overrides[v->planned->override_start + i];
        bool found = false;
        for (size_t k = 0U; k < c->statement_count; ++k) {
            found = (bool)(found || graph->statements[c->statement_start + k]
                                        .field == item->field);
        }
        if (!found) {
            return refuse(v, cp_circuit_field_name(item->field),
                "unused_override", "The circuit does not state this field.");
        }
    }
    return true;
}

bool cp_schem_take_values(CpSchematic *design, const CpSchemPlan *plan,
                          size_t component, CpSchemError *error)
{
    if (design == NULL || plan == NULL
        || component >= design->graph.component_count) {
        return false;
    }
    const CpCircuitComponent *c = &design->graph.components[component];
    size_t planned = cp_schem_plan_component(plan, c->source_component_id);
    if (planned >= plan->component_count) {
        return false;
    }
    Values v = {design, plan, error, component, &plan->components[planned],
                NULL};
    if (!choose_value(&v) || !overrides_apply(&v)) {
        return false;
    }
    for (size_t i = 0U; i < c->statement_count; ++i) {
        if (!compare_statement(&v, c->statement_start + i)) {
            return false;
        }
    }
    return true;
}
