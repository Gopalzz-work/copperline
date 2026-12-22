#include "schem_text.h"
#include "status.h"
#include "text.h"

static char lower(char c)
{
    return (char)(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
}

static bool digit(char c)
{
    return (bool)(c >= '0' && c <= '9');
}

static size_t length_of(const char *text)
{
    size_t length = 0U;
    while (text[length] != '\0') {
        length++;
    }
    return length;
}

static bool starts_with(const char *text, const char *word)
{
    size_t i = 0U;
    while (word[i] != '\0') {
        if (text[i] != word[i]) {
            return false;
        }
        i++;
    }
    return true;
}

/* KiCad reads each of these tokens as one other character. */
static bool escape_token(const char *text)
{
    static const char *const tokens[] = {"{slash}", "{backslash}", "{space}",
        "{dblquote}", "{quote}", "{lt}", "{gt}", "{bar}", "{colon}", "{comma}",
        "{tab}", "{return}", "{brace}", "{amp}"};
    for (size_t i = 0U; i < sizeof tokens / sizeof tokens[0]; ++i) {
        if (starts_with(text, tokens[i])) {
            return true;
        }
    }
    return false;
}

const char *cp_schem_text_problem(const char *text)
{
    if (text == NULL || !cp_utf8_valid(text, length_of(text))) {
        return "invalid_utf8";
    }
    for (size_t i = 0U; text[i] != '\0'; ++i) {
        unsigned char c = (unsigned char)text[i];
        if (c < 32U || c == 127U
            || (c == 0xC2U && (unsigned char)text[i + 1U] < 0xA0U)) {
            return "control_character";
        }
        if ((text[i] == '$' || text[i] == '@') && text[i + 1U] == '{') {
            return "text_variable";
        }
        if (escape_token(&text[i])) {
            return "escape_token";
        }
    }
    return NULL;
}

/* True for a range such as [0..7] at the start of the text. */
static bool bus_range(const char *text)
{
    size_t i = 1U;
    size_t digits = 0U;
    for (; digit(text[i]); ++i) {
        digits++;
    }
    if (text[0] != '[' || digits == 0U || text[i] != '.'
        || text[i + 1U] != '.') {
        return false;
    }
    return digit(text[i + 2U]);
}

const char *cp_schem_net_problem(const char *name)
{
    const char *problem = cp_schem_text_problem(name);
    if (problem != NULL) {
        return problem;
    }
    for (size_t i = 0U; name[i] != '\0'; ++i) {
        char before = ' ';
        if (i > 0U) {
            before = name[i - 1U];
        }
        bool markup = (bool)(before == '~' || before == '_' || before == '^');
        if ((name[i] == '{' && !markup) || bus_range(&name[i])) {
            return "bus_name";
        }
    }
    return NULL;
}

static bool reserved(const char *stem)
{
    static const char *const names[] = {"con", "prn", "aux", "nul"};
    for (size_t i = 0U; i < sizeof names / sizeof names[0]; ++i) {
        if (cp_schem_same_name(stem, names[i])) {
            return true;
        }
    }
    if (length_of(stem) != 4U || !digit(stem[3])) {
        return false;
    }
    char head[4] = {lower(stem[0]), lower(stem[1]), lower(stem[2]), '\0'};
    return (bool)(cp_text_is(head, "com") || cp_text_is(head, "lpt"));
}

static bool stem_char(char c)
{
    return (bool)((lower(c) >= 'a' && lower(c) <= 'z') || digit(c) || c == '_'
                  || c == '-');
}

bool cp_schem_stem_ok(const char *stem)
{
    if (stem == NULL || stem[0] == '\0' || stem[0] == '-') {
        return false;
    }
    size_t length = 0U;
    for (; stem[length] != '\0'; ++length) {
        if (!stem_char(stem[length]) || length + 2U > (size_t)CP_STEM_CAP) {
            return false;
        }
    }
    return (bool)!reserved(stem);
}

bool cp_schem_sheet_stem(const char *path, char out[CP_STEM_CAP])
{
    CpText text;
    cp_text_init(&text, out, CP_STEM_CAP);
    cp_text_add(&text, "sheet");
    for (size_t i = 0U; path[i] != '\0'; ++i) {
        char c = path[i];
        if (c == '/') {
            c = '-';
        } else if (!stem_char(c)) {
            c = '_';
        }
        cp_text_char(&text, c);
    }
    return (bool)!text.failed;
}

bool cp_schem_same_name(const char *left, const char *right)
{
    size_t i = 0U;
    while (left[i] != '\0' && lower(left[i]) == lower(right[i])) {
        i++;
    }
    return (bool)(left[i] == '\0' && right[i] == '\0');
}

/* Compare the numbers at the two places and step over them. */
static int compare_numbers(const char **left, const char **right)
{
    while (**left == '0' && digit((*left)[1])) {
        (*left)++;
    }
    while (**right == '0' && digit((*right)[1])) {
        (*right)++;
    }
    int order = 0;
    while (digit(**left) && digit(**right)) {
        if (order == 0 && **left != **right) {
            order = **left < **right ? -1 : 1;
        }
        (*left)++;
        (*right)++;
    }
    if (digit(**left) != digit(**right)) {
        return digit(**left) ? 1 : -1;
    }
    return order;
}

int cp_schem_natural_compare(const char *left, const char *right)
{
    const char *a = left;
    const char *b = right;
    while (*a != '\0' && *b != '\0') {
        int order = 0;
        if (digit(*a) && digit(*b)) {
            order = compare_numbers(&a, &b);
        } else {
            order = (int)(unsigned char)*a - (int)(unsigned char)*b;
            a++;
            b++;
        }
        if (order != 0) {
            return order < 0 ? -1 : 1;
        }
    }
    if (*a != *b) {
        return *a == '\0' ? -1 : 1;
    }
    /* 01 and 1 are equal numbers, but not equal texts. */
    return cp_string_compare(left, right);
}

size_t cp_schem_columns(const char *text)
{
    size_t columns = 0U;
    for (size_t i = 0U; text[i] != '\0'; ++i) {
        columns += ((unsigned char)text[i] & 0xC0U) == 0x80U ? 0U : 1U;
    }
    return columns;
}
