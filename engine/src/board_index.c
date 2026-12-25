#include "board_format.h"
#include "board_index_build.h"
#include "text.h"

enum {
    ALIGNMENT = 16,
    /* Free records in each array for the updates. */
    SPARE_PART = 8,
    SPARE_RECORDS = 64,
    SMALLEST_TABLE = 16
};

typedef struct {
    unsigned char *memory;
    size_t size;
    size_t used;
    bool full;
} Arena;

/* Take the memory for count records from the arena. */
static void *reserve(Arena *arena, uint32_t count, size_t record)
{
    size_t left = arena->size - arena->used;
    if (arena->full || (size_t)count > (left - left % (size_t)ALIGNMENT) / record) {
        arena->full = true;
        return NULL;
    }
    void *start = arena->memory + arena->used;
    size_t bytes = (size_t)count * record;
    bytes += ((size_t)ALIGNMENT - bytes % (size_t)ALIGNMENT) % (size_t)ALIGNMENT;
    arena->used += bytes;
    return start;
}

/* Divide the memory into the arrays. All records of a workspace have a size
 * that agrees with the alignment, and the start of the memory does too. */
static bool divide(CpBoardIndex *index, const CpBoardCounts *capacity)
{
    Arena arena = {index->memory, index->memory_size, 0U, false};
    uint32_t table = SMALLEST_TABLE;
    index->capacity = *capacity;
    index->items = reserve(&arena, capacity->items, sizeof *index->items);
    index->footprints = reserve(&arena, capacity->footprints, sizeof *index->footprints);
    index->pads = reserve(&arena, capacity->pads, sizeof *index->pads);
    index->copper = reserve(&arena, capacity->copper, sizeof *index->copper);
    index->tracks = reserve(&arena, capacity->tracks, sizeof *index->tracks);
    index->vias = reserve(&arena, capacity->vias, sizeof *index->vias);
    index->zones = reserve(&arena, capacity->zones, sizeof *index->zones);
    index->polygons = reserve(&arena, capacity->polygons, sizeof *index->polygons);
    index->shapes = reserve(&arena, capacity->shapes, sizeof *index->shapes);
    index->labels = reserve(&arena, capacity->labels, sizeof *index->labels);
    index->others = reserve(&arena, capacity->others, sizeof *index->others);
    index->points = reserve(&arena, capacity->points, sizeof *index->points);
    index->arcs = reserve(&arena, capacity->arcs, sizeof *index->arcs);
    index->nets = reserve(&arena, capacity->connected, sizeof *index->nets);
    index->net_items = reserve(&arena, capacity->connected, sizeof *index->net_items);
    index->net_capacity = capacity->connected;
    /* The table has the numbers of the net lists first, and they are others. */
    while (!arena.full && (table / 2U < capacity->connected || table / 2U < capacity->others)) {
        table *= 2U;
    }
    index->net_table = reserve(&arena, table, sizeof *index->net_table);
    index->net_table_size = arena.full ? 0U : table;
    index->memory_used = arena.used;
    return (bool)!arena.full;
}

/* Give each array free records. Without the memory for that, each update with
 * a new object needs a new build. */
static bool arrange(CpBoardIndex *index, const CpBoardCounts *counts)
{
    CpBoardCounts exact = *counts;
    CpBoardCounts spare = *counts;
    for (int i = 0; i < (int)CP_BOARD_TABLE_COUNT; ++i) {
        uint32_t *count = cp_board_table_count(&spare, (CpBoardTable)i);
        *count += *count / (uint32_t)SPARE_PART + (uint32_t)SPARE_RECORDS;
    }
    return divide(index, &spare) ? true : divide(index, &exact);
}

typedef enum {
    FAIL_MEMORY,
    FAIL_OBJECT,
    FAIL_RECORDS
} Failure;

static bool fail(CpBoardIndex *index, CpError *error, Failure failure)
{
    static const CpBoardIndex empty = {0};
    *index = empty;
    if (failure == FAIL_MEMORY) {
        cp_error_set(error, CP_STATUS_INPUT, "invalid_input", "limit_exceeded",
            "The index of this board does not fit in the memory limit.",
            "Use a smaller board, or remove fill polygons and graphics that you do not need from a copy.");
    } else if (failure == FAIL_OBJECT) {
        cp_error_set(error, CP_STATUS_INPUT, "invalid_input", "unsupported_object",
            "An object of this board has a form that the board index does not support.",
            "Open the board in KiCad, save a copy and use the copy.");
    } else {
        cp_error_set(error, CP_STATUS_INTERNAL, "internal_error", "index_mismatch",
            "The board text does not agree with the board reader.", "Report this problem.");
    }
    return false;
}

/* Move the reader after the name of the board list. */
static void start_board(CpBoardBuilder *builder, CpBoardIndex *index, bool counting)
{
    static const CpBoardBuilder empty = {0};
    *builder = empty;
    builder->index = index;
    builder->counting = counting;
    cp_board_lex_init(&builder->lexer, index->text, index->len);
    index->layer_count = 0U;
    index->copper_count = 0U;
    builder->broken = (bool)(cp_board_field_next(builder) != CP_BOARD_FIELD_LIST);
}

/* The index has its own names for the parts of an object. In a format with
 * other names, a position would be missing or wrong. The header is at the
 * start of each board that cp_board_read accepts. */
static const CpBoardFormat *unknown_positions(CpBoardIndex *index)
{
    CpBoardBuilder builder;
    uint32_t number = 0U;
    start_board(&builder, index, true);
    /* The reader of the board also uses the last number, and it also stops at
     * the first list that is not part of the header. */
    for (int i = 0; i < (int)CP_BOARD_HEADER_LISTS && cp_board_next_list(&builder); ++i) {
        if (cp_board_token_is(&builder, "version")) {
            cp_board_field_count(&builder, &number);
        } else if (cp_board_token_is(&builder, "generator")
                   || cp_board_token_is(&builder, "generator_version")
                   || cp_board_token_is(&builder, "host")) {
            cp_board_field_skip(&builder);
        } else {
            break;
        }
    }
    const CpBoardFormat *format = cp_board_format_find(number);
    return format != NULL && !format->indexed ? format : NULL;
}

static bool refuse_format(CpBoardIndex *index, CpError *error,
                          const CpBoardFormat *format)
{
    static const CpBoardIndex empty = {0};
    char message[CP_ERROR_CAP];
    CpText text;
    *index = empty;
    cp_text_init(&text, message, sizeof message);
    cp_text_add(&text, "Copperline does not know the positions of the objects in the board format ");
    cp_text_uint(&text, format->number);
    cp_text_add(&text, " (KiCad ");
    cp_text_add(&text, format->kicad);
    cp_text_add(&text, ").");
    cp_error_set(error, CP_STATUS_SCOPE, "unsupported_format", "board_format_not_indexed",
        message, "'copperline inspect' without a question and 'copperline roundtrip' can "
        "read and copy this board. Use a board of a supported format for all other work.");
    return false;
}

bool cp_board_index_build(CpBoardIndex *index, const CpBoardWorkspace *workspace,
                          CpError *error)
{
    static const CpBoardIndex empty = {0};
    CpBoardBuilder builder;
    if (index == NULL || workspace == NULL || error == NULL) {
        return false;
    }
    cp_error_clear(error);
    *index = empty;
    if (workspace->data == NULL || workspace->index == NULL
        || workspace->len > (size_t)INT32_MAX) {
        return fail(index, error, FAIL_MEMORY);
    }
    index->text = workspace->data;
    index->len = workspace->len;
    index->memory = workspace->index;
    index->memory_size = workspace->index_size;
    const CpBoardFormat *format = unknown_positions(index);
    if (format != NULL) {
        return refuse_format(index, error, format);
    }
    start_board(&builder, index, true);
    cp_board_read_items(&builder, index->len);
    if (builder.broken) {
        return fail(index, error, FAIL_OBJECT);
    }
    if (!arrange(index, &builder.counts)) {
        return fail(index, error, FAIL_MEMORY);
    }
    cp_board_clear_nets(index);
    start_board(&builder, index, false);
    cp_board_read_items(&builder, index->len);
    index->counts = builder.counts;
    index->missing_layers = builder.counts.missing_layers;
    if (builder.broken || builder.full || !cp_board_index_link(index)) {
        return fail(index, error, FAIL_RECORDS);
    }
    return true;
}
