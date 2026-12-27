#include "fab.h"
#include "board_number.h"

/* The fields of the board that the index does not have. This file reads them from the
 * text of the board. */

/* The field starts with this name. Give its value. */
static bool field_at(const char *text, size_t left, const char *name, CpFabField *field)
{
    size_t i = 0U;
    while (i < left && name[i] != '\0' && text[i] == name[i]) {
        i++;
    }
    bool space = (bool)(i < left && (text[i] == ' ' || text[i] == '\n' || text[i] == '\r'
                                     || text[i] == '\t'));
    if (name[i] != '\0' || !space) {
        return false;
    }
    field->text = &text[i];
    field->len = left - i;
    return true;
}

bool cp_fab_find_field(const CpFabWork *work, const CpBoardSource *source, const char *name,
                       CpFabField *field)
{
    const char *text = work->board.text;
    size_t depth = 0U;
    bool quoted = false;
    for (size_t at = source->start; at < source->end; ++at) {
        char c = text[at];
        if (quoted) {
            at += c == '\\' ? 1U : 0U;
            quoted = (bool)(c != '"');
        } else if (c == '"') {
            quoted = true;
        } else if (c == '(' && depth == 1U
                   && field_at(&text[at + 1U], source->end - at - 1U, name, field)) {
            return true;
        } else if (c == '(') {
            depth++;
        } else if (c == ')' && depth <= 1U) {
            return false;
        } else if (c == ')') {
            depth--;
        }
    }
    return false;
}

static bool blank(char c)
{
    return (bool)(c == ' ' || c == '\n' || c == '\r' || c == '\t');
}

static bool number_letter(char c)
{
    return (bool)((c >= '0' && c <= '9') || c == '.' || c == '-' || c == '+' || c == 'e' || c == 'E');
}

CpFabReading cp_fab_take_number(CpFabField *field, int32_t *value)
{
    size_t start = 0U;
    bool known = true;
    while (start < field->len && blank(field->text[start])) {
        start++;
    }
    size_t end = start;
    while (end < field->len && field->text[end] != ')' && !blank(field->text[end])) {
        known = (bool)(known && number_letter(field->text[end]));
        end++;
    }
    const char *number = &field->text[start];
    field->text += end;
    field->len -= end;
    if (end == start) {
        return CP_FAB_READ_NONE;
    }
    return known && cp_board_length_nm(number, end - start, value) ? CP_FAB_READ_VALUE
        : CP_FAB_READ_UNKNOWN;
}

CpFabReading cp_fab_find_number(const CpFabWork *work, const CpBoardSource *source,
                               const char *name, int32_t *value)
{
    CpFabField field = {"", 0U};
    return cp_fab_find_field(work, source, name, &field) ? cp_fab_take_number(&field, value)
        : CP_FAB_READ_NONE;
}
