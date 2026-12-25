#include "measure_mechanics.h"
#include <string.h>

/* The height of a part from its properties. KiCad has no field for it: the distributors and
 * the libraries use names such as "Height", "Height - Seated (Max)" or
 * "MAXIMUM_PACKAGE_HEIGHT". */

enum {
    TEXT_CAP = 96,
    NM_PER_MM = 1000000,
    HEIGHT_MAX = 1000 /* mm. A larger number is no height. */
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

/* Read a number in millionths. Return the number of its letters, or 0. */
static size_t read_number(const char *text, int64_t *value)
{
    int64_t digit = NM_PER_MM;
    int64_t whole = 0;
    size_t at = 0U;
    while (is_digit(text[at]) && whole <= (int64_t)HEIGHT_MAX * HEIGHT_MAX) {
        whole = whole * 10 + (text[at] - '0');
        at++;
    }
    *value = whole * NM_PER_MM;
    if (at > 0U && text[at] == '.' && is_digit(text[at + 1U])) {
        at++;
        while (is_digit(text[at])) {
            digit /= 10;
            *value += digit * (text[at] - '0');
            at++;
        }
    }
    return is_digit(text[at]) || text[at] == ',' || text[at] == '.' ? 0U : at;
}

/* Millionths of a unit in nanometres. */
typedef struct {
    const char *name;
    int64_t times;
    int64_t divided;
} Unit;

/* The number with the unit behind it. Return false for another unit. */
static bool use_unit(const char *text, int64_t number, int64_t *height)
{
    static const Unit units[] = {
        {"mm", 1, 1}, {"mil", 254, 10000}, {"mils", 254, 10000}, {"in", 254, 10},
        {"inch", 254, 10}, {"inches", 254, 10}, {"\"", 254, 10}, {"um", 1, 1000}
    };
    for (size_t i = 0U; i < sizeof units / sizeof units[0]; ++i) {
        if (has_word(text, units[i].name)) {
            *height = number * units[i].times / units[i].divided;
            return true;
        }
    }
    *height = number;
    return (bool)(text[0] == '\0' || has_word(text, "max"));
}

/* The length of the letters at the start of the text. */
static size_t letters_of(const char *text)
{
    size_t len = 0U;
    while (small(text[len]) >= 'a' && small(text[len]) <= 'z') {
        len++;
    }
    return len;
}

/* The text has only numbers, units and "max". With anything else, such as a tolerance or "typ", the
 * largest height is not known. A text without a number says nothing about the height. */
static bool is_clear(const char *text)
{
    static const char *const words[] = {"mm", "mil", "mils", "in", "inch", "inches", "um", "max",
                                        "maximum"};
    static const char signs[] = " .,()/\"";
    bool clear = true;
    for (size_t i = 0U; clear && text[i] != '\0'; ++i) {
        const size_t len = letters_of(&text[i]);
        /* "0.5 mm - 1.5 mm" is a range. */
        const bool range = (bool)(text[i] == '-' && i > 0U && text[i - 1U] == ' '
                                  && text[i + 1U] == ' ');
        bool known = (bool)(len == 0U && (is_digit(text[i]) || range
                                          || strchr(signs, text[i]) != NULL));
        for (size_t k = 0U; !known && len > 0U && k < sizeof words / sizeof words[0]; ++k) {
            known = has_word(&text[i], words[k]);
        }
        clear = known;
        i += len > 0U ? len - 1U : 0U;
    }
    return (bool)(clear || strpbrk(text, "0123456789") == NULL);
}

static bool is_mm(const char *text)
{
    return has_word(text, "mm");
}

/* "1.2", "1.2 mm", "47 mil" or "0.047\" (1.20mm)". Millimetres come before another unit, and the
 * largest number counts. */
static bool read_height(const char *text, int64_t *height)
{
    bool found = false;
    bool mm = false;
    for (size_t i = 0U; text[i] != '\0'; ++i) {
        int64_t number = 0;
        int64_t next = 0;
        const bool starts = (bool)(i == 0U || text[i - 1U] == ' ' || text[i - 1U] == '(');
        const size_t len = starts ? read_number(&text[i], &number) : 0U;
        const char *unit = &text[i + len];
        while (unit[0] == ' ') {
            unit++;
        }
        if (len == 0U || !use_unit(unit, number, &next)) {
            continue;
        }
        if (!found || (is_mm(unit) && !mm) || (is_mm(unit) == mm && next > *height)) {
            *height = next;
            mm = is_mm(unit);
            found = true;
        }
        i += len - 1U;
    }
    return (bool)(found && *height <= (int64_t)HEIGHT_MAX * NM_PER_MM);
}

bool cp_mech_part_height(const CpMeasure *m, uint32_t part, int64_t *height)
{
    const CpBoardFootprint *record = &m->index->footprints[part];
    bool found = false;
    bool clear = true;
    for (uint32_t i = 0U; i < record->label_count; ++i) {
        const CpBoardLabel *label = &m->index->labels[record->first_label + i];
        char name[TEXT_CAP];
        char text[TEXT_CAP];
        int64_t next = 0;
        if (cp_board_text_copy(m->index, label->name, name, sizeof name) && names_height(name)
            && cp_board_text_copy(m->index, label->text, text, sizeof text)) {
            const bool read = read_height(text, &next);
            clear = (bool)(clear && is_clear(text));
            *height = read && (!found || next > *height) ? next : *height;
            found = (bool)(found || read);
        }
    }
    return (bool)(found && clear);
}
