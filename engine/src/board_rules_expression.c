#include <string.h>
#include "board_rules.h"

/* KiCad accepts some expressions and calculates them in another way than they
 * look. This part finds them. It does not calculate. */

enum { MAX_BRACKETS = 32 };

typedef enum {
    /* The start, or an operator. */
    BEFORE_NONE = 0,
    BEFORE_VALUE = 1,
    BEFORE_TEXT = 2,
    /* A value with "!" before it. */
    BEFORE_NOT = 3
} Before;

/* One level of brackets. */
typedef struct {
    /* The operator "&&" or "||", or 0. */
    char logic;
    /* The brackets of a function. */
    bool call;
    bool negated;
} Level;

typedef struct {
    const char *text;
    size_t len;
    size_t at;
    Level levels[MAX_BRACKETS];
    size_t depth;
    /* The part before the current one. */
    Before before;
    /* The operator before is "<", "<=", ">" or ">=". */
    bool ordered;
    /* The operator before is "!". */
    bool negated;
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
    const char first = s->levels[s->depth].logic;
    s->unsafe = (bool)(s->unsafe || (first != '\0' && first != c));
    s->levels[s->depth].logic = c;
}

/* The result of "!" is only safe without a comparison: "!A.Width < 1mm" is
 * "(!A.Width) < 1mm" for KiCad. */
static void end_value(Scan *s, bool negated)
{
    s->before = negated ? BEFORE_NOT : BEFORE_VALUE;
    s->negated = false;
    s->ordered = false;
}

static void open_bracket(Scan *s)
{
    if (s->depth + 1U == (size_t)MAX_BRACKETS) {
        s->unsafe = true;
        return;
    }
    /* The name of a function kept the "!" before it. */
    const bool call = (bool)(s->before == BEFORE_VALUE || s->before == BEFORE_NOT);
    const Level level = {'\0', call, (bool)(s->negated || s->before == BEFORE_NOT)};
    s->depth++;
    s->levels[s->depth] = level;
    s->ordered = (bool)(s->ordered && !call);
    s->negated = false;
    s->before = BEFORE_NONE;
}

/* A text in brackets is still a text. */
static void close_bracket(Scan *s)
{
    const Level *level = &s->levels[s->depth];
    if (s->depth == 0U) {
        s->unsafe = true;
        return;
    }
    if (level->call || level->negated || s->before != BEFORE_TEXT) {
        end_value(s, level->negated);
    }
    s->depth--;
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

/* An operator or a bracket. A calculation is not safe: "1/2 mm" is 0, and
 * "1.5 - 1mm" is below 0. A sign is safe. */
static void read_operator(Scan *s, char c)
{
    switch (c) {
    case '(':
        open_bracket(s);
        return;
    case ')':
        close_bracket(s);
        return;
    case '&':
    case '|':
        read_logic(s, c);
        break;
    case '<':
    case '>':
        s->unsafe = (bool)(s->unsafe || s->before == BEFORE_TEXT
                           || s->before == BEFORE_NOT);
        s->ordered = true;
        s->before = BEFORE_NONE;
        return;
    case '!':
    case '=':
        /* "=" is also the second character of "<=" and ">=". */
        s->unsafe = (bool)(s->unsafe || s->before == BEFORE_NOT);
        s->negated = (bool)(c == '!' && char_at(s, s->at + 1U) != '=');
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
    Scan s = {text, len, 0U, {{0}}, 0U, BEFORE_NONE, false, false, false};
    for (; s.at < len; ++s.at) {
        const char c = text[s.at];
        if (c == '\'') {
            read_text(&s);
        } else if (is_name(c)) {
            s.at = skip_name(&s, s.at) - 1U;
            end_value(&s, s.negated);
        } else if (!is_blank(c)) {
            read_operator(&s, c);
        }
    }
    return s.unsafe;
}
