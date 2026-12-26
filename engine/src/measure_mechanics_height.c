#include "measure_mechanics.h"
#include <string.h>

/* The height of a part from its properties. KiCad has no field for it: the distributors and
 * the libraries use names such as "Height", "Height - Seated (Max)" or
 * "MAXIMUM_PACKAGE_HEIGHT". */

enum {
    TEXT_CAP = 96,
    NM_PER_MM = 1000000,
    HEIGHT_MAX = 1000, /* mm. A larger number is no height. */
    UNITS = 8
};

static char small(char letter)
{
    return (char)(letter >= 'A' && letter <= 'Z' ? letter + ('a' - 'A') : letter);
}

static bool is_digit(char letter)
{
    return (bool)(letter >= '0' && letter <= '9');
}

/* The text has the word at this position, and no other letter follows. */
static bool has_word(const char *text, const char *word)
{
    size_t i = 0U;
    while (word[i] != '\0' && small(text[i]) == word[i]) {
        i++;
    }
    return (bool)(word[i] == '\0' && (small(text[i]) < 'a' || small(text[i]) > 'z'));
}

static bool names_height(const char *name)
{
    static const char word[] = "height";
    for (size_t i = 0U; name[i] != '\0'; ++i) {
        size_t k = 0U;
        while (word[k] != '\0' && small(name[i + k]) == word[k]) {
            k++;
        }
        if (word[k] == '\0') {
            return true;
        }
    }
    return false;
}

/* ---- The grammar ---------------------------------------------------------------------------- */

/* Only these texts are a known height:
 *
 *     height = part, or part " (" part ")", or part " - " part, with spaces at the ends
 *     part   = ["max "] number [unit] [" max" or " (max)"]
 *     number = digits ["." digits]
 *     unit   = mm, mil, mils, in, inch, inches, um, or the sign for an inch
 *
 * A space before the unit is optional. If only the second part of a range has a unit, it is that of the
 * first part too. If one part has a unit, the other one must have one. The largest part counts. Each
 * other text, such as a list, a tolerance or "typ", is not known. */

/* The place in the text. */
typedef struct {
    const char *text;
    size_t at;
} Cursor;

typedef struct {
    int64_t number; /* In millionths. */
    uint32_t unit;  /* The place in units, or UNITS for none. */
} Quantity;

/* Millionths of a unit in nanometres. */
typedef struct {
    const char *name;
    int64_t times;
    int64_t divided;
} Unit;

static const Unit units[UNITS] = {{"mm", 1, 1},     {"mil", 254, 10000}, {"mils", 254, 10000},
                                  {"in", 254, 10},  {"inch", 254, 10},   {"inches", 254, 10},
                                  {"\"", 254, 10}, {"um", 1, 1000}};

static bool skip_spaces(Cursor *cursor)
{
    const size_t before = cursor->at;
    while (cursor->text[cursor->at] == ' ') {
        cursor->at++;
    }
    return (bool)(cursor->at > before);
}

static bool take_word(Cursor *cursor, const char *word)
{
    if (!has_word(&cursor->text[cursor->at], word)) {
        return false;
    }
    cursor->at += strlen(word);
    return true;
}

/* "max", "max." or "maximum". */
static bool take_max(Cursor *cursor)
{
    if (!take_word(cursor, "max") && !take_word(cursor, "maximum")) {
        return false;
    }
    cursor->at += cursor->text[cursor->at] == '.' ? 1U : 0U;
    return true;
}

/* "max" or "(max)". */
static bool take_max_behind(Cursor *cursor)
{
    if (cursor->text[cursor->at] != '(') {
        return take_max(cursor);
    }
    cursor->at++;
    if (!take_max(cursor) || cursor->text[cursor->at] != ')') {
        return false;
    }
    cursor->at++;
    return true;
}

/* Read digits, and a point with digits. */
static bool take_number(Cursor *cursor, int64_t *value)
{
    const char *text = &cursor->text[cursor->at];
    int64_t digit = NM_PER_MM;
    int64_t whole = 0;
    size_t at = 0U;
    while (is_digit(text[at]) && whole <= (int64_t)HEIGHT_MAX * HEIGHT_MAX) {
        whole = whole * 10 + (text[at] - '0');
        at++;
    }
    *value = whole * NM_PER_MM;
    if (at == 0U || is_digit(text[at])) {
        return false;
    }
    if (text[at] == '.' && is_digit(text[at + 1U])) {
        at++;
        while (is_digit(text[at])) {
            digit /= 10;
            *value += digit * (text[at] - '0');
            at++;
        }
    }
    cursor->at += at;
    return true;
}

static uint32_t take_unit(Cursor *cursor)
{
    const size_t before = cursor->at;
    (void)skip_spaces(cursor);
    for (uint32_t i = 0U; i < (uint32_t)UNITS; ++i) {
        if (take_word(cursor, units[i].name)) {
            return i;
        }
    }
    cursor->at = before;
    return (uint32_t)UNITS;
}

static bool take_part(Cursor *cursor, Quantity *part)
{
    const bool most = take_max(cursor);
    if (most && !skip_spaces(cursor)) {
        return false;
    }
    if (!take_number(cursor, &part->number)) {
        return false;
    }
    part->unit = take_unit(cursor);
    const size_t before = cursor->at;
    if (most || !skip_spaces(cursor) || !take_max_behind(cursor)) {
        cursor->at = before;
    }
    return true;
}

static int64_t height_of(const Quantity *part)
{
    const Unit *unit = part->unit < (uint32_t)UNITS ? &units[part->unit] : &units[0];
    /* A part of a nanometre makes the part higher. */
    return (part->number * unit->times + unit->divided - 1) / unit->divided;
}

/* The second part in parentheses, or behind a line with a space on both sides. */
static bool take_second(Cursor *cursor, bool *range, Quantity *part)
{
    const char sign = cursor->text[cursor->at];
    *range = (bool)(sign == '-');
    if (sign != '-' && sign != '(') {
        return false;
    }
    cursor->at++;
    if ((*range && !skip_spaces(cursor)) || !take_part(cursor, part)) {
        return false;
    }
    if (*range) {
        return true;
    }
    cursor->at++;
    return (bool)(cursor->text[cursor->at - 1U] == ')');
}

/* Return false if the text is not one of the grammar. */
static bool read_height(const char *text, int64_t *height)
{
    Cursor cursor = {text, 0U};
    Quantity first = {0, 0U};
    Quantity second = {0, 0U};
    bool range = false;
    (void)skip_spaces(&cursor);
    if (!take_part(&cursor, &first)) {
        return false;
    }
    second = first;
    const bool space = skip_spaces(&cursor);
    if (text[cursor.at] != '\0') {
        if (!space || !take_second(&cursor, &range, &second)) {
            return false;
        }
        first.unit = range && first.unit == (uint32_t)UNITS ? second.unit : first.unit;
        (void)skip_spaces(&cursor);
    }
    if (text[cursor.at] != '\0'
        || (first.unit == (uint32_t)UNITS) != (second.unit == (uint32_t)UNITS)) {
        return false;
    }
    const int64_t one = height_of(&first);
    const int64_t two = height_of(&second);
    *height = one > two ? one : two;
    return (bool)(*height <= (int64_t)HEIGHT_MAX * NM_PER_MM);
}

/* ---- The part --------------------------------------------------------------------------------- */

/* What the fields of a part say about its height. */
typedef struct {
    bool found; /* One of them has a height. */
    bool clear; /* All of them have one that is known. */
} Texts;

/* A text without a number, such as "~", says nothing about the height. */
static Texts read_texts(const CpMeasure *m, uint32_t part, int64_t *height)
{
    const CpBoardFootprint *record = &m->index->footprints[part];
    bool found = false;
    bool clear = true;
    for (uint32_t i = 0U; i < record->label_count; ++i) {
        const CpBoardLabel *label = &m->index->labels[record->first_label + i];
        char name[TEXT_CAP];
        char text[TEXT_CAP];
        int64_t next = 0;
        /* A name or a text that does not fit can be a height too. */
        const bool named = cp_board_text_copy(m->index, label->name, name, sizeof name);
        const bool whole = cp_board_text_copy(m->index, label->text, text, sizeof text);
        if ((named && !names_height(name))
            || (whole && strpbrk(text, "0123456789") == NULL)) {
            continue;
        }
        const bool read = (bool)(named && whole && read_height(text, &next));
        clear = (bool)(clear && read);
        *height = read && (!found || next > *height) ? next : *height;
        found = (bool)(found || read);
    }
    const Texts texts = {found, clear};
    return texts;
}

bool cp_mech_part_height(const CpMeasure *m, uint32_t part, int64_t *height)
{
    const Texts texts = read_texts(m, part, height);
    return (bool)(texts.found && texts.clear);
}

bool cp_mech_names_height(const CpMeasure *m, uint32_t part)
{
    int64_t height = 0;
    const Texts texts = read_texts(m, part, &height);
    return (bool)(texts.found || !texts.clear);
}
