#include "spice_syntax.h"

/* The characters that end an item of a statement. */
static const char delimiters[] = " ,(){}'=";

bool cp_spice_fault(CpSpiceCursor *cursor, const char *message)
{
    if (cursor->fault == NULL) {
        cursor->fault = message;
    }
    return false;
}

/* Characters */

char cp_spice_lower(char c)
{
    if (c >= 'A' && c <= 'Z') {
        return (char)(c - 'A' + 'a');
    }
    return c;
}

bool cp_spice_is_digit(char c)
{
    return (bool)(c >= '0' && c <= '9');
}

bool cp_spice_is_letter(char c)
{
    return (bool)(c >= 'a' && c <= 'z');
}

bool cp_spice_in_list(const char *list, char c)
{
    size_t i = 0U;
    while (list[i] != '\0' && list[i] != c) {
        i++;
    }
    return (bool)(list[i] != '\0');
}

static bool is_identifier_char(char c)
{
    return (bool)(cp_spice_is_letter(c) || cp_spice_is_digit(c) || c == '_');
}

/* Words */

bool cp_spice_word_is(const CpSpiceWord *word, const char *expected)
{
    size_t i = 0U;
    while (i < word->count && expected[i] == word->text[i]) {
        i++;
    }
    return (bool)(i == word->count && expected[i] == '\0');
}

bool cp_spice_word_in(const CpSpiceWord *word, const char *const *list,
                      size_t count)
{
    for (size_t i = 0U; i < count; ++i) {
        if (cp_spice_word_is(word, list[i])) {
            return true;
        }
    }
    return false;
}

bool cp_spice_same_word(const CpSpiceWord *left, const CpSpiceWord *right)
{
    size_t i = 0U;
    while (i < left->count && i < right->count
           && left->text[i] == right->text[i]) {
        i++;
    }
    return (bool)(i == left->count && i == right->count);
}

CpSpiceWord cp_spice_next_word(const char *text, size_t *position)
{
    CpSpiceWord word = {NULL, 0U};
    size_t i = *position;
    while (text[i] == ' ') {
        i++;
    }
    word.text = &text[i];
    while (text[i] != ' ' && text[i] != '\0') {
        i++;
        word.count++;
    }
    *position = i;
    return word;
}

CpSpiceWord cp_spice_next_identifier(const char *text, size_t *position)
{
    CpSpiceWord word = {NULL, 0U};
    size_t i = *position;
    while (text[i] != '\0' && !is_identifier_char(text[i])) {
        i++;
    }
    word.text = &text[i];
    while (is_identifier_char(text[i])) {
        i++;
        word.count++;
    }
    *position = i;
    return word;
}

bool cp_spice_is_identifier(const CpSpiceWord *word)
{
    if (word->count == 0U || cp_spice_is_digit(word->text[0])) {
        return false;
    }
    for (size_t i = 0U; i < word->count; ++i) {
        if (!is_identifier_char(word->text[i])) {
            return false;
        }
    }
    return true;
}

/* Numbers */

static size_t skip_digits(const char *text, size_t count, size_t at) // NOLINT(bugprone-easily-swappable-parameters)
{
    while (at < count && cp_spice_is_digit(text[at])) {
        at++;
    }
    return at;
}

/* The end of an exponent, or at if the text has none. */
static size_t skip_exponent(const char *text, size_t count, size_t at) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t digits = at + 1U;
    if (at >= count || text[at] != 'e') {
        return at;
    }
    if (digits < count && (text[digits] == '+' || text[digits] == '-')) {
        digits++;
    }
    const size_t end = skip_digits(text, count, digits);
    return end > digits ? end : at;
}

/* ngspice reads e and d as the start of an exponent, and the next letter as a
 * scale factor: 1ek is 1000. It reads 0xc as 12. */
static bool is_unit(const char *text, size_t count)
{
    if (count == 0U) {
        return true;
    }
    return (bool)(text[0] != 'e' && text[0] != 'x'
                  && (text[0] != 'd' || count == 1U
                      || !cp_spice_in_list("tgkunpfam+-", text[1])));
}

size_t cp_spice_number_length(const char *text, size_t count)
{
    const size_t whole = skip_digits(text, count, 0U);
    size_t at = whole;
    if (at < count && text[at] == '.') {
        at = skip_digits(text, count, at + 1U);
        if (at == whole + 1U && whole == 0U) {
            return 0U;
        }
    }
    if (at == 0U) {
        return 0U;
    }
    at = skip_exponent(text, count, at);
    if (!is_unit(&text[at], count - at)) {
        return 0U;
    }
    while (at < count && cp_spice_is_letter(text[at])) {
        at++;
    }
    return at < count && (is_identifier_char(text[at]) || text[at] == '.')
        ? 0U : at;
}

bool cp_spice_is_number(const CpSpiceWord *word)
{
    const size_t sign = word->count > 0U
        && (word->text[0] == '+' || word->text[0] == '-') ? 1U : 0U;
    const size_t length = cp_spice_number_length(&word->text[sign],
                                                 word->count - sign);
    return (bool)(length > 0U && length + sign == word->count);
}

/* Statements */

bool cp_spice_is_assignment(const char *text, size_t at)
{
    return (bool)(text[at] == '=' && text[at + 1U] != '='
                  && (at == 0U || !cp_spice_in_list("=<>!", text[at - 1U])));
}

void cp_spice_skip_spaces(CpSpiceCursor *cursor)
{
    while (cursor->text[cursor->at] == ' ') {
        cursor->at++;
    }
}

bool cp_spice_at(CpSpiceCursor *cursor, char c)
{
    cp_spice_skip_spaces(cursor);
    return (bool)(cursor->text[cursor->at] == c);
}

bool cp_spice_take(CpSpiceCursor *cursor, char c)
{
    if (!cp_spice_at(cursor, c)) {
        return false;
    }
    cursor->at++;
    return true;
}

CpSpiceWord cp_spice_item(const CpSpiceCursor *cursor)
{
    CpSpiceWord word = {&cursor->text[cursor->at], 0U};
    while (word.text[word.count] != '\0'
           && !cp_spice_in_list(delimiters, word.text[word.count])) {
        word.count++;
    }
    return word;
}

bool cp_spice_at_key(CpSpiceCursor *cursor)
{
    cp_spice_skip_spaces(cursor);
    size_t end = cursor->at + cp_spice_item(cursor).count;
    if (end == cursor->at) {
        return false;
    }
    while (cursor->text[end] == ' ') {
        end++;
    }
    return cp_spice_is_assignment(cursor->text, end);
}

bool cp_spice_enclosed(CpSpiceCursor *cursor, CpSpiceWord *inside)
{
    const char open = cursor->text[cursor->at];
    char close = open;
    size_t depth = 1U;
    size_t i = cursor->at + 1U;
    if (open == '{') {
        close = '}';
    } else if (open == '(') {
        close = ')';
    }
    inside->text = &cursor->text[i];
    while (cursor->text[i] != '\0') {
        if (cursor->text[i] == close) {
            depth--;
        } else if (cursor->text[i] == open) {
            depth++;
        }
        if (depth == 0U) {
            inside->count = i - cursor->at - 1U;
            cursor->at = i + 1U;
            return true;
        }
        i++;
    }
    return cp_spice_fault(cursor, "A bracket or a quotation mark is not closed.");
}
