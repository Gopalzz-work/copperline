#include "measure_stack.h"
#include <string.h>
#include "board_lex.h"
#include "board_number.h"
#include "text.h"

/* Read the stackup from (setup (stackup (layer "F.Cu" (type "copper") ...))). */

enum {
    /* The values of KiCad for a new board. */
    DEFAULT_COPPER = 35000,
    DEFAULT_THICKNESS = 1600000,
    DEFAULT_MASK = 10000,
    TOKENS_MAX = 100000,
    NO_LAYER = CP_GEOM_MAX_LAYERS
};

typedef enum {
    ROW_OTHER = 0,
    ROW_COPPER = 1,
    ROW_SHEET = 2,
    ROW_MASK = 3
} RowKind;

/* One (layer ...) of the stackup. copper is its copper layer or NO_LAYER. */
typedef struct {
    RowKind kind;
    uint32_t copper;
    bool bottom;
    bool typed; /* A copper layer has the type of one. */
    CpMeasureSheet sheet;
} Row;

typedef struct {
    CpMeasureStack *stack;
    const CpBoardIndex *index;
    CpBoardLexer lexer;
    CpBoardToken token;
    uint32_t depth;
    uint32_t copper_seen;
    bool broken;
    Row row;
} Reader;

/* ---- Tokens ---------------------------------------------------------------- */

static void next(Reader *reader)
{
    cp_board_lex_next(&reader->lexer, &reader->token);
    if (reader->token.kind == CP_BOARD_OPEN) {
        reader->depth++;
    } else if (reader->token.kind == CP_BOARD_CLOSE && reader->depth > 0U) {
        reader->depth--;
    }
}

static bool ended(const Reader *reader)
{
    return (bool)(reader->token.kind == CP_BOARD_END || reader->token.kind == CP_BOARD_BAD
                  || reader->depth == 0U);
}

/* Compare a token with a word. The quotes of a string do not count. */
static bool is_word(const Reader *reader, const char *word)
{
    const bool quoted = (bool)(reader->token.kind == CP_BOARD_STRING);
    const size_t edge = quoted ? 1U : 0U;
    const size_t len = strlen(word);
    return (bool)((quoted || reader->token.kind == CP_BOARD_SYMBOL)
                  && reader->token.len == len + 2U * edge
                  && memcmp(reader->lexer.text + reader->token.start + edge, word, len) == 0);
}

static bool read_length(Reader *reader, int32_t *length)
{
    next(reader);
    return (bool)(reader->token.kind == CP_BOARD_NUMBER
                  && cp_board_length_nm(reader->lexer.text + reader->token.start,
                                        reader->token.len, length));
}

/* ---- Rows ------------------------------------------------------------------ */

static void start_row(Reader *reader)
{
    const Row empty = {ROW_OTHER, NO_LAYER, false, false, {0, 0.0, 0U}};
    reader->row = empty;
    next(reader);
    for (uint32_t i = 0U; i < reader->stack->copper_count; ++i) {
        const CpBoardText name = reader->index->layers[i].name;
        if (reader->token.kind == CP_BOARD_STRING && reader->token.len == (size_t)name.len + 2U
            && memcmp(reader->lexer.text + reader->token.start + 1U,
                      reader->index->text + name.start, name.len) == 0) {
            reader->row.copper = i;
            reader->row.kind = ROW_COPPER;
        }
    }
    if (is_word(reader, "F.Mask") || is_word(reader, "B.Mask")) {
        reader->row.kind = ROW_MASK;
        reader->row.bottom = is_word(reader, "B.Mask");
    }
}

/* The file has the layers from top to bottom. Each copper layer must be there one
 * time and in its order, with insulation between two of them. */
static void end_copper(Reader *reader)
{
    CpMeasureStack *stack = reader->stack;
    const bool apart = (bool)(reader->copper_seen == 0U
                              || (stack->sheet_count > 0U
                                  && stack->sheets[stack->sheet_count - 1U].above + 1U
                                      == reader->copper_seen));
    if (reader->row.copper != reader->copper_seen || reader->row.sheet.thickness <= 0
        || !reader->row.typed || !apart) {
        reader->broken = true;
        return;
    }
    stack->copper[reader->copper_seen] = reader->row.sheet.thickness;
    reader->copper_seen++;
    if (reader->copper_seen < stack->copper_count) {
        stack->top[reader->copper_seen] = stack->top[reader->row.copper]
            + reader->row.sheet.thickness;
    }
}

/* Insulation above the first or below the last copper layer has no effect. */
static void end_sheet(Reader *reader)
{
    CpMeasureStack *stack = reader->stack;
    if (reader->row.sheet.thickness <= 0) {
        reader->broken = true;
    } else if (reader->copper_seen > 0U && reader->copper_seen < stack->copper_count) {
        if (stack->sheet_count >= (uint32_t)CP_MEASURE_CORES) {
            reader->broken = true;
            return;
        }
        reader->row.sheet.above = reader->copper_seen - 1U;
        stack->sheets[stack->sheet_count] = reader->row.sheet;
        stack->sheet_count++;
        stack->top[reader->copper_seen] += reader->row.sheet.thickness;
    }
    reader->row.sheet.thickness = 0;
    reader->row.sheet.permittivity = 0.0;
}

static void end_row(Reader *reader)
{
    if (reader->row.kind == ROW_COPPER) {
        end_copper(reader);
    } else if (reader->row.kind == ROW_SHEET) {
        end_sheet(reader);
    } else if (reader->row.kind == ROW_MASK) {
        reader->stack->mask[reader->row.bottom ? 1 : 0] = reader->row.sheet;
    } else if (reader->copper_seen > 0U && reader->copper_seen < reader->stack->copper_count) {
        /* Nobody knows what this is, but it is between two copper layers. */
        reader->broken = true;
    } else {
        /* A layer outside, such as the silk screen. */
    }
}

/* One value in a row, such as (thickness 0.1). */
static void read_value(Reader *reader)
{
    int32_t value = 0;
    next(reader);
    if (is_word(reader, "type")) {
        next(reader);
        if (reader->row.kind == ROW_OTHER
            && (is_word(reader, "core") || is_word(reader, "prepreg"))) {
            reader->row.kind = ROW_SHEET;
        }
        reader->row.typed = (bool)(reader->row.typed || is_word(reader, "copper"));
    } else if (is_word(reader, "thickness")) {
        reader->broken = (bool)(!read_length(reader, &reader->row.sheet.thickness)
                                || reader->broken);
    } else if (is_word(reader, "epsilon_r") && read_length(reader, &value)) {
        reader->row.sheet.permittivity = (double)value / 1000000.0;
    }
}

/* Read a row to its end. The word addsublayer starts another sheet of the same
 * insulation. */
static void read_row(Reader *reader)
{
    const uint32_t depth = reader->depth;
    start_row(reader);
    for (uint32_t i = 0U; i < (uint32_t)TOKENS_MAX && !ended(reader) && reader->depth >= depth;
         ++i) {
        next(reader);
        if (reader->token.kind == CP_BOARD_OPEN && reader->depth == depth + 1U) {
            read_value(reader);
        } else if (reader->depth == depth && reader->row.kind == ROW_SHEET
                   && is_word(reader, "addsublayer")) {
            end_sheet(reader);
        }
    }
    end_row(reader);
}

/* ---- Build ----------------------------------------------------------------- */

static void clear_layers(CpMeasureStack *stack, uint32_t copper_count)
{
    const CpMeasureStack empty = {.stated = false};
    *stack = empty;
    stack->copper_count = copper_count < (uint32_t)CP_GEOM_MAX_LAYERS
        ? copper_count : (uint32_t)CP_GEOM_MAX_LAYERS;
}

/* The token starts a list at this depth. Then go on to its name. */
static bool starts_list(Reader *reader, uint32_t depth)
{
    const bool starts = (bool)(reader->token.kind == CP_BOARD_OPEN && reader->depth == depth);
    if (starts) {
        next(reader);
    }
    return starts;
}

static void read_stackup(Reader *reader, uint32_t start)
{
    const uint32_t depth = reader->depth;
    for (uint32_t i = 0U; i < (uint32_t)TOKENS_MAX && !ended(reader) && reader->depth >= depth;
         ++i) {
        next(reader);
        if (starts_list(reader, depth + 1U) && is_word(reader, "layer")) {
            read_row(reader);
        }
    }
    reader->stack->stated = (bool)(!reader->broken && reader->copper_seen > 0U
                                   && reader->copper_seen == reader->stack->copper_count);
    uint64_t hash = 14695981039346656037ULL;
    cp_hash_fnv1a_update(&hash, (const unsigned char *)reader->lexer.text + start,
                         reader->token.start - start);
    reader->stack->hash = hash == 0U ? 1U : hash;
}

/* Find a direct child list of the list at source. Return false if there is none.
 * The reader is then behind its name. */
static bool find_list(Reader *reader, const CpBoardSource *source, const char *name)
{
    cp_board_lex_init(&reader->lexer, reader->index->text, source->end);
    reader->lexer.pos = source->start;
    reader->depth = 0U;
    next(reader);
    while (!ended(reader)) {
        next(reader);
        if (starts_list(reader, 2U) && is_word(reader, name)) {
            return true;
        }
    }
    return false;
}

static const CpBoardSource *setting(const CpBoardIndex *index, const char *type)
{
    for (uint32_t i = 0U; i < index->counts.others; ++i) {
        const CpBoardOther *other = &index->others[i];
        if (other->footprint == CP_BOARD_NONE && cp_board_text_is(index, other->type, type)) {
            return &other->source;
        }
    }
    return NULL;
}

/* KiCad gives a new board equal insulation between its copper layers. */
static void use_default(Reader *reader, int32_t thickness)
{
    CpMeasureStack *stack = reader->stack;
    const int64_t count = (int64_t)stack->copper_count;
    const int64_t copper = count * DEFAULT_COPPER;
    const int64_t rest = (int64_t)thickness - copper - 2 * (int64_t)DEFAULT_MASK;
    const int64_t sheet = count > 1 && rest > 0 ? rest / (count - 1) : 0;
    for (uint32_t i = 0U; i < stack->copper_count; ++i) {
        stack->copper[i] = DEFAULT_COPPER;
        stack->top[i] = (int64_t)i * (sheet + DEFAULT_COPPER);
        if (i + 1U < stack->copper_count) {
            const CpMeasureSheet row = {(int32_t)sheet, 0.0, i};
            stack->sheets[i] = row;
            stack->sheet_count = i + 1U;
        }
    }
}

void cp_measure_stack_read(CpMeasureStack *stack, const CpBoardIndex *index)
{
    Reader reader = {.stack = stack, .index = index};
    const CpBoardSource *source = setting(index, "setup");
    int32_t thickness = DEFAULT_THICKNESS;
    clear_layers(stack, index->copper_count);
    const bool found = (bool)(source != NULL && find_list(&reader, source, "stackup"));
    if (found) {
        read_stackup(&reader, (uint32_t)reader.token.start);
    }
    if (stack->stated) {
        return;
    }
    clear_layers(stack, index->copper_count);
    stack->refused = found;
    source = setting(index, "general");
    if (source != NULL && find_list(&reader, source, "thickness")
        && !read_length(&reader, &thickness)) {
        thickness = DEFAULT_THICKNESS;
    }
    use_default(&reader, thickness);
}

int64_t cp_measure_stack_between(const CpMeasureStack *stack, uint32_t one, uint32_t two)
{
    const uint32_t upper = one < two ? one : two;
    const uint32_t lower = one < two ? two : one;
    if (lower >= stack->copper_count || upper == lower) {
        return 0;
    }
    return stack->top[lower] - stack->top[upper] - stack->copper[upper];
}

int64_t cp_measure_stack_middle(const CpMeasureStack *stack, uint32_t layer)
{
    return layer < stack->copper_count ? stack->top[layer] + stack->copper[layer] / 2 : 0;
}
