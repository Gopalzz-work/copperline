#include "board_index_build.h"

static bool is_octal(char c)
{
    return (bool)(c >= '0' && c <= '7');
}

/* The value of a hexadecimal digit, or 16. */
static unsigned int hex_digit(char c)
{
    if (c >= '0' && c <= '9') {
        return (unsigned int)(c - '0');
    }
    if (c >= 'a' && c <= 'f') {
        return (unsigned int)(c - 'a') + 10U;
    }
    return c >= 'A' && c <= 'F' ? (unsigned int)(c - 'A') + 10U : 16U;
}

CpBoardCursor cp_board_text_open(const CpBoardIndex *index, CpBoardText text)
{
    CpBoardCursor cursor = {index->text, text.start, text.start + text.len, false};
    cursor.escapes = (bool)(text.start > 0U && index->text[text.start - 1U] == '"');
    return cursor;
}

/* Read \x41 or \101. The cursor is after the backslash. */
static unsigned int read_code(CpBoardCursor *cursor)
{
    unsigned int value = 0U;
    uint32_t digits = 0U;
    if (cursor->text[cursor->pos] == 'x') {
        cursor->pos++;
        while (digits < 2U && cursor->pos < cursor->end
               && hex_digit(cursor->text[cursor->pos]) < 16U) {
            value = value * 16U + hex_digit(cursor->text[cursor->pos]);
            cursor->pos++;
            digits++;
        }
        return digits > 0U ? value : (unsigned int)'x';
    }
    while (digits < 3U && cursor->pos < cursor->end
           && is_octal(cursor->text[cursor->pos])) {
        value = value * 8U + (unsigned int)(cursor->text[cursor->pos] - '0');
        cursor->pos++;
        digits++;
    }
    return digits > 0U ? value & 255U : (unsigned int)'\\';
}

int cp_board_text_next(CpBoardCursor *cursor)
{
    static const char names[] = "\"\\abfnrtv";
    static const char values[] = "\"\\\a\b\f\n\r\t\v";
    if (cursor->pos >= cursor->end) {
        return -1;
    }
    char c = cursor->text[cursor->pos];
    cursor->pos++;
    if (c != '\\' || !cursor->escapes || cursor->pos >= cursor->end) {
        return (int)(unsigned char)c;
    }
    c = cursor->text[cursor->pos];
    for (size_t i = 0U; i < sizeof names - 1U; ++i) {
        if (c == names[i]) {
            cursor->pos++;
            return (int)(unsigned char)values[i];
        }
    }
    return (int)read_code(cursor);
}

bool cp_board_text_is(const CpBoardIndex *index, CpBoardText text, const char *value)
{
    CpBoardCursor cursor = cp_board_text_open(index, text);
    size_t pos = 0U;
    int c = cp_board_text_next(&cursor);
    while (c >= 0 && value[pos] != '\0' && c == (int)(unsigned char)value[pos]) {
        pos++;
        c = cp_board_text_next(&cursor);
    }
    return (bool)(c < 0 && value[pos] == '\0');
}

bool cp_board_text_equal(const CpBoardIndex *index, CpBoardText left, CpBoardText right)
{
    CpBoardCursor first = cp_board_text_open(index, left);
    CpBoardCursor second = cp_board_text_open(index, right);
    int c = 0;
    int d = 0;
    while (c >= 0 && c == d) {
        c = cp_board_text_next(&first);
        d = cp_board_text_next(&second);
    }
    return (bool)(c == d);
}

bool cp_board_text_copy(const CpBoardIndex *index, CpBoardText text, char *out, size_t cap)
{
    CpBoardCursor cursor = cp_board_text_open(index, text);
    size_t pos = 0U;
    int c = cp_board_text_next(&cursor);
    if (cap == 0U) {
        return false;
    }
    while (c >= 0 && pos + 1U < cap) {
        out[pos] = (char)(unsigned char)c;
        pos++;
        c = cp_board_text_next(&cursor);
    }
    out[pos] = '\0';
    return (bool)(c < 0);
}
