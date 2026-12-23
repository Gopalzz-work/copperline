#include <string.h>
#include "board_rules.h"

/* KiCad accepts some expressions and calculates them in another way than they
 * look. This part finds them. It does not calculate. */

/* The operator "&&" or "||" in each level of brackets, or 0. */
enum { MAX_BRACKETS = 32 };

typedef enum {
    /* The start, or an operator. */
    BEFORE_NONE = 0,
    BEFORE_VALUE = 1,
    BEFORE_TEXT = 2
} Before;

typedef struct {
    const char *text;
    size_t len;
    size_t at;
    char operators[MAX_BRACKETS];
    size_t depth;
    /* The part before the current one. */
    Before before;
    /* The operator before is "<", "<=", ">" or ">=". */
    bool ordered;
    bool unsafe;
} Scan;

static bool is_blank(char c)
{
    return (bool)(c == ' ' || c == '\t' || c == '\r' || c == '\n');
}

/* A letter, a digit, a point or a byte of a UTF-8 character. */
static bool is_name(char c)
{
    return (bool)((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
                  || (c >= '0' && c <= '9') || c == '_' || c == '.'
                  || (unsigned char)c >= 0x80U);
}

/* The character at a position, or 0 after the end. */
static char char_at(const Scan *s, size_t at)
{
    if (at < s->len) {
        return s->text[at];
    }
    return '\0';
}

static size_t skip_blanks(const Scan *s, size_t at)
{
    while (is_blank(char_at(s, at))) {
        at++;
    }
    return at;
}

static size_t skip_name(const Scan *s, size_t at)
{
    while (is_name(char_at(s, at))) {
        at++;
    }
    return at;
}

/* KiCad calculates "||" before "&&", but most languages do the opposite. So the
 * two in one pair of brackets give another rule than the author reads. */
static void read_logic(Scan *s, char c)
{
    const char first = s->operators[s->depth];
    s->unsafe = (bool)(s->unsafe || (first != '\0' && first != c));
    s->operators[s->depth] = c;
}

static void read_bracket(Scan *s, char c)
{
    if (c == '(') {
        s->unsafe = (bool)(s->unsafe || s->depth + 1U == (size_t)MAX_BRACKETS);
        s->depth += s->unsafe ? 0U : 1U;
        s->operators[s->depth] = '\0';
        s->before = BEFORE_NONE;
    } else {
        s->unsafe = (bool)(s->unsafe || s->depth == 0U);
        s->depth -= s->depth > 0U ? 1U : 0U;
        s->before = BEFORE_VALUE;
    }
    s->ordered = false;
}

/* KiCad compares a text with a number as if the number in the text is 0. */
static void read_text(Scan *s)
{
    size_t end = s->at + 1U;
    while (end < s->len && s->text[end] != '\'') {
        end++;
    }
    s->unsafe = (bool)(s->unsafe || end == s->len || s->ordered);
    s->before = BEFORE_TEXT;
    s->ordered = false;
    s->at = end;
}

/* "!A.Width < 1mm" is "(!A.Width) < 1mm" for KiCad. Only a pair of brackets and a
 * function are safe after "!". */
static void read_not(Scan *s)
{
    const size_t start = skip_blanks(s, s->at + 1U);
    const size_t end = skip_blanks(s, skip_name(s, start));
    s->unsafe = (bool)(s->unsafe || char_at(s, end) != '(');
}

/* An operator or a bracket. A calculation is not safe: "1/2 mm" is 0, and
 * "1.5 - 1mm" is below 0. A sign is safe. */
static void read_operator(Scan *s, char c)
{
    const char next = char_at(s, s->at + 1U);
    switch (c) {
    case '(':
    case ')':
        read_bracket(s, c);
        return;
    case '&':
    case '|':
        read_logic(s, c);
        break;
    case '<':
    case '>':
        s->unsafe = (bool)(s->unsafe || s->before == BEFORE_TEXT);
        s->ordered = true;
        s->before = BEFORE_NONE;
        return;
    case '!':
        if (next != '=') {
            read_not(s);
        }
        break;
    case '=':
        /* The second character of "<=" and ">=". */
        s->before = BEFORE_NONE;
        return;
    case ',':
        break;
    case '-':
        s->unsafe = (bool)(s->unsafe || s->before != BEFORE_NONE);
        return;
    default:
        s->unsafe = true;
        break;
    }
    s->ordered = false;
    s->before = BEFORE_NONE;
}

bool cp_rules_expression_unsafe(const char *text, size_t len)
{
    Scan s = {text, len, 0U, {0}, 0U, BEFORE_NONE, false, false};
    for (; s.at < len; ++s.at) {
        const char c = text[s.at];
        if (c == '\'') {
            read_text(&s);
        } else if (is_name(c)) {
            s.at = skip_name(&s, s.at) - 1U;
            s.before = BEFORE_VALUE;
            s.ordered = false;
        } else if (!is_blank(c)) {
            read_operator(&s, c);
        }
    }
    return s.unsafe;
}
