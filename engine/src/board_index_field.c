#include "board_index_build.h"
#include "board_number.h"

enum {
    MANTISSA_DIGITS = 15,
    EXPONENT_CAP = 400,
    POWER_CAP = 22
};

/* Read one token. A board that cp_board_read accepted has no bad token. */
static CpBoardTokenKind next_token(CpBoardBuilder *builder)
{
    cp_board_lex_next(&builder->lexer, &builder->token);
    if (builder->token.kind == CP_BOARD_BAD) {
        builder->broken = true;
    }
    return builder->token.kind;
}

CpBoardField cp_board_field_next(CpBoardBuilder *builder)
{
    if (builder->broken) {
        return CP_BOARD_FIELD_END;
    }
    CpBoardTokenKind kind = next_token(builder);
    if (kind == CP_BOARD_CLOSE || kind == CP_BOARD_BAD) {
        return CP_BOARD_FIELD_END;
    }
    if (kind == CP_BOARD_END) {
        builder->broken = true;
        return CP_BOARD_FIELD_END;
    }
    if (kind != CP_BOARD_OPEN) {
        return CP_BOARD_FIELD_VALUE;
    }
    builder->open = (uint32_t)builder->token.start;
    CpBoardLexer before = builder->lexer;
    kind = next_token(builder);
    if (kind == CP_BOARD_OPEN || kind == CP_BOARD_CLOSE) {
        /* A list without a name starts with its content. */
        builder->lexer = before;
        builder->token.len = 0U;
    }
    return CP_BOARD_FIELD_LIST;
}

void cp_board_field_skip(CpBoardBuilder *builder)
{
    size_t depth = 1U;
    /* Every token uses at least one byte, so the text length bounds the loop. */
    for (size_t step = 0U; step <= builder->lexer.len && depth > 0U; ++step) {
        CpBoardTokenKind kind = builder->broken ? CP_BOARD_END : next_token(builder);
        if (kind == CP_BOARD_OPEN) {
            depth++;
        } else if (kind == CP_BOARD_CLOSE) {
            depth--;
        } else if (kind == CP_BOARD_END || kind == CP_BOARD_BAD) {
            builder->broken = true;
            return;
        }
    }
}

bool cp_board_token_is(const CpBoardBuilder *builder, const char *name)
{
    const char *text = builder->lexer.text + builder->token.start;
    size_t len = builder->token.len;
    size_t i = 0U;
    while (i < len && name[i] != '\0' && text[i] == name[i]) {
        i++;
    }
    return (bool)(i == len && name[i] == '\0');
}

bool cp_board_next_list(CpBoardBuilder *builder)
{
    CpBoardField field = cp_board_field_next(builder);
    while (field == CP_BOARD_FIELD_VALUE) {
        field = cp_board_field_next(builder);
    }
    return (bool)(field == CP_BOARD_FIELD_LIST);
}

bool cp_board_next_value(CpBoardBuilder *builder)
{
    CpBoardField field = cp_board_field_next(builder);
    while (field == CP_BOARD_FIELD_LIST) {
        cp_board_field_skip(builder);
        field = cp_board_field_next(builder);
    }
    return (bool)(field == CP_BOARD_FIELD_VALUE);
}

size_t cp_board_field_pick(const CpBoardBuilder *builder, const char *const *names,
                           size_t count)
{
    size_t i = 0U;
    while (i < count && !cp_board_token_is(builder, names[i])) {
        i++;
    }
    return i;
}

CpBoardText cp_board_token_text(const CpBoardBuilder *builder)
{
    CpBoardText text = {(uint32_t)builder->token.start, (uint32_t)builder->token.len};
    if (builder->token.kind == CP_BOARD_STRING) {
        text.start++;
        text.len -= 2U;
    }
    if (text.len == 0U) {
        text.start = 0U;
    }
    return text;
}

void cp_board_token_length(CpBoardBuilder *builder, int32_t *length)
{
    if (builder->token.kind != CP_BOARD_NUMBER
        || !cp_board_length_nm(builder->lexer.text + builder->token.start,
                               builder->token.len, length)) {
        builder->broken = true;
    }
}

static double power_of_ten(int exponent)
{
    double result = 1.0;
    for (int i = 0; i < exponent && i < EXPONENT_CAP; ++i) {
        result *= 10.0;
    }
    return result;
}

/* Read a decimal number. The result is exact to the last bit of a double for
 * a number of up to 15 digits, which is more than KiCad writes. */
static double read_number(const CpBoardBuilder *builder)
{
    const char *text = builder->lexer.text + builder->token.start;
    size_t len = builder->token.len;
    size_t pos = text[0] == '-' || text[0] == '+' ? 1U : 0U;
    uint64_t mantissa = 0U;
    int digits = 0;
    int exponent = 0;
    bool fraction = false;
    for (; pos < len && text[pos] != 'e' && text[pos] != 'E'; ++pos) {
        if (text[pos] == '.') {
            fraction = true;
            continue;
        }
        bool used = (bool)(digits < MANTISSA_DIGITS);
        if (used) {
            mantissa = mantissa * 10U + (uint64_t)(unsigned char)(text[pos] - '0');
            digits += mantissa > 0U ? 1 : 0;
        }
        if (used && fraction) {
            exponent--;
        } else if (!used && !fraction && exponent < EXPONENT_CAP) {
            exponent++;
        }
    }
    int written = 0;
    bool minus = (bool)(pos + 1U < len && text[pos + 1U] == '-');
    for (; pos < len; ++pos) {
        if (text[pos] >= '0' && text[pos] <= '9' && written < EXPONENT_CAP) {
            written = written * 10 + (text[pos] - '0');
        }
    }
    exponent += minus ? -written : written;
    double value = (double)mantissa;
    value = exponent < 0 ? value / power_of_ten(-exponent)
        : value * power_of_ten(exponent);
    return text[0] == '-' ? -value : value;
}

static double read_angle(const CpBoardBuilder *builder)
{
    double angle = read_number(builder);
    if (!(angle > -1.0e9 && angle < 1.0e9)) {
        return 0.0;
    }
    /* Whole turns are exact in a double, as in KiCad's own loop. */
    double turns = (double)(int64_t)(angle / 360.0);
    angle -= turns * 360.0;
    if (angle < 0.0) {
        angle += 360.0;
    }
    return angle >= 360.0 ? 0.0 : angle;
}

void cp_board_field_position(CpBoardBuilder *builder, CpBoardPoint *point,
                             double *angle)
{
    size_t values = 0U;
    while (cp_board_next_value(builder)) {
        values += builder->token.kind == CP_BOARD_NUMBER ? 1U : 0U;
        if (builder->token.kind != CP_BOARD_NUMBER || values > 3U) {
            continue;
        }
        if (values <= 2U) {
            cp_board_token_length(builder, values == 1U ? &point->x : &point->y);
        } else if (angle != NULL) {
            *angle = read_angle(builder);
        }
    }
}

void cp_board_field_point(CpBoardBuilder *builder, CpBoardPoint *point)
{
    cp_board_field_position(builder, point, NULL);
}

void cp_board_field_length(CpBoardBuilder *builder, int32_t *length)
{
    if (cp_board_next_value(builder)) {
        cp_board_token_length(builder, length);
        cp_board_field_skip(builder);
    }
}

void cp_board_field_number(CpBoardBuilder *builder, double *number)
{
    if (cp_board_next_value(builder)) {
        if (builder->token.kind == CP_BOARD_NUMBER) {
            *number = read_number(builder);
        }
        cp_board_field_skip(builder);
    }
}

void cp_board_field_count(CpBoardBuilder *builder, uint32_t *number)
{
    double value = 0.0;
    cp_board_field_number(builder, &value);
    if (value >= 0.0 && value < 4294967295.0) {
        *number = (uint32_t)value;
    }
}

void cp_board_field_text(CpBoardBuilder *builder, CpBoardText *text)
{
    if (cp_board_next_value(builder)) {
        *text = cp_board_token_text(builder);
        cp_board_field_skip(builder);
    }
}

void cp_board_field_flag(CpBoardBuilder *builder, bool *flag)
{
    *flag = true;
    if (cp_board_next_value(builder)) {
        *flag = (bool)!(cp_board_token_is(builder, "no")
                        || cp_board_token_is(builder, "false"));
        cp_board_field_skip(builder);
    }
}

/* Read the name after a number in a legacy net list: (net 1 "GND"). */
static bool declared_net(const CpBoardBuilder *builder, const CpBoardOther *other,
                         const CpBoardToken *number, CpBoardText *name)
{
    CpBoardBuilder reader = *builder;
    const char *text = builder->lexer.text;
    cp_board_lex_init(&reader.lexer, text, other->source.end);
    reader.lexer.pos = other->type.start + other->type.len;
    bool same = (bool)(cp_board_field_next(&reader) == CP_BOARD_FIELD_VALUE
                       && reader.token.len == number->len);
    for (size_t i = 0U; same && i < number->len; ++i) {
        same = (bool)(text[reader.token.start + i] == text[number->start + i]);
    }
    if (!same || cp_board_field_next(&reader) != CP_BOARD_FIELD_VALUE) {
        return false;
    }
    *name = cp_board_token_text(&reader);
    return true;
}

/* A current board has only names. An older one declares each net with a number
 * at its start. */
static void numbered_net(const CpBoardBuilder *builder, const CpBoardToken *number,
                         CpBoardText *name)
{
    static const char type[] = "net";
    const CpBoardIndex *index = builder->index;
    uint32_t count = cp_board_stored(builder) ? builder->counts.others : 0U;
    for (uint32_t i = 0U; i < count; ++i) {
        const CpBoardOther *other = &index->others[i];
        if (other->type.len == (uint32_t)(sizeof type - 1U)
            && cp_board_text_is(index, other->type, type)
            && declared_net(builder, other, number, name)) {
            return;
        }
    }
}

void cp_board_field_net(CpBoardBuilder *builder, CpBoardText *name)
{
    static const CpBoardText empty = {0U, 0U};
    *name = empty;
    if (!cp_board_next_value(builder)) {
        return;
    }
    CpBoardToken number = builder->token;
    if (number.kind != CP_BOARD_NUMBER) {
        *name = cp_board_token_text(builder);
        cp_board_field_skip(builder);
        return;
    }
    if (cp_board_next_value(builder)) {
        *name = cp_board_token_text(builder);
        cp_board_field_skip(builder);
    } else if (builder->counting) {
        /* The names are not in the index yet, and the count needs none. */
        name->start = (uint32_t)number.start;
        name->len = (uint32_t)number.len;
    } else {
        numbered_net(builder, &number, name);
    }
}
