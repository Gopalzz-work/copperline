#include "board.h"
#include "board_lex.h"
#include "board_number.h"
#include "text.h"

enum {
    NAME_SHOWN = 48,
    HEADER_LISTS = 8,
    FIRST_NAMED_DEPTH = 2
};

/* One open list. A list with skip set has no rules: an unknown item or a list
 * that contains it was already recorded. In a list with any set, KiCad skips
 * the content. The name of a list without a name has the length 0. */
typedef struct {
    bool skip;
    bool any;
    uint16_t context;
    uint32_t values;
    CpBoardToken open;
    CpBoardToken name;
} Frame;

typedef struct {
    const char *text;
    CpBoardLexer lexer;
    const CpBoardFormat *format;
    const CpBoardQuery *query;
    CpBoardInfo *info;
    CpError *error;
    Frame frames[CP_BOARD_MAX_DEPTH];
    size_t depth;
    size_t object_frame;
} Reader;

static const char unfinished[] = "The file ends before the board is complete.";

void cp_board_info_init(CpBoardInfo *info)
{
    static const CpBoardInfo empty = {0};
    if (info != NULL) {
        *info = empty;
        info->read_only = true;
    }
}

typedef struct {
    const char *reason;
    const char *problem;
} Fault;

static bool fail_at(Reader *reader, const CpBoardToken *token, const Fault *fault)
{
    char message[CP_ERROR_CAP];
    CpText text;
    cp_text_init(&text, message, sizeof message);
    cp_text_add(&text, "Line ");
    cp_text_uint(&text, token->line);
    cp_text_add(&text, ", column ");
    cp_text_uint(&text, token->column);
    cp_text_add(&text, ": ");
    cp_text_add(&text, fault->problem);
    reader->info->line = token->line;
    reader->info->column = token->column;
    cp_error_set(reader->error, CP_STATUS_INPUT, "invalid_input", fault->reason, message,
        "Provide a complete board file that KiCad can open.");
    return false;
}

static bool malformed(Reader *reader, const CpBoardToken *token, const char *problem)
{
    const Fault fault = {"malformed_board", problem};
    return fail_at(reader, token, &fault);
}

static bool token_is(const Reader *reader, const CpBoardToken *token,
                     const char *name)
{
    for (size_t i = 0U; i < token->len; ++i) {
        if (reader->text[token->start + i] != name[i] || name[i] == '\0') {
            return false;
        }
    }
    return (bool)(name[token->len] == '\0');
}

/* Copy a token for a report. Quotes are removed. Every byte that is not plain
 * printable ASCII becomes '?'. A long name ends with "...". */
static void show_token(const Reader *reader, const CpBoardToken *token,
                       size_t limit, CpText *out)
{
    size_t start = token->start;
    size_t end = token->start + token->len;
    if (token->len == 0U) {
        cp_text_add(out, "*none");
        return;
    }
    if (token->kind == CP_BOARD_STRING) {
        start++;
        end--;
    }
    size_t shown = end - start < limit ? end : start + limit;
    for (size_t i = start; i < shown; ++i) {
        char c = reader->text[i];
        bool plain = (bool)(c >= ' ' && c <= '~' && c != '"' && c != '\\');
        cp_text_char(out, (char)(plain ? c : '?'));
    }
    if (shown < end) {
        cp_text_add(out, "...");
    }
}

/* Read one value of a header list. An optional value can be missing. */
static bool header_value(Reader *reader, char *out, size_t cap, bool optional)
{
    CpBoardToken token;
    CpBoardLexer before = reader->lexer;
    cp_board_lex_next(&reader->lexer, &token);
    if (optional && token.kind == CP_BOARD_CLOSE) {
        reader->lexer = before;
        return true;
    }
    if (token.kind != CP_BOARD_STRING && token.kind != CP_BOARD_SYMBOL
        && token.kind != CP_BOARD_NUMBER) {
        return malformed(reader, &token, reader->lexer.problem != NULL
            ? reader->lexer.problem : "A header value is missing.");
    }
    CpText text;
    cp_text_init(&text, out, cap);
    show_token(reader, &token, cap - 4U, &text);
    return true;
}

static bool header_number(Reader *reader)
{
    CpBoardToken token;
    uint32_t value = 0U;
    cp_board_lex_next(&reader->lexer, &token);
    bool valid = (bool)(token.kind == CP_BOARD_NUMBER && token.len < 10U);
    for (size_t i = 0U; valid && i < token.len; ++i) {
        char c = reader->text[token.start + i];
        valid = (bool)(c >= '0' && c <= '9');
        value = value * 10U + (uint32_t)(unsigned char)(c - '0');
    }
    if (!valid) {
        return malformed(reader, &token, "The board format number is not valid.");
    }
    reader->info->number = value;
    reader->info->has_number = true;
    return true;
}

/* Read the values of one header list. Set *more to false at the first list
 * that is not part of the header. Boards from before the generator lists name
 * the program and its version in a "host" list. */
static bool header_list(Reader *reader, bool *more)
{
    CpBoardInfo *info = reader->info;
    CpBoardToken token;
    cp_board_lex_next(&reader->lexer, &token);
    bool valid = true;
    if (token.kind == CP_BOARD_SYMBOL && token_is(reader, &token, "version")) {
        valid = header_number(reader);
    } else if (token.kind == CP_BOARD_SYMBOL && token_is(reader, &token, "generator")) {
        valid = header_value(reader, info->generator, sizeof info->generator, false);
    } else if (token.kind == CP_BOARD_SYMBOL
               && token_is(reader, &token, "generator_version")) {
        valid = header_value(reader, info->generator_version,
                             sizeof info->generator_version, false);
    } else if (token.kind == CP_BOARD_SYMBOL && token_is(reader, &token, "host")) {
        valid = (bool)(header_value(reader, info->generator, sizeof info->generator, false)
            && header_value(reader, info->generator_version,
                            sizeof info->generator_version, true));
    } else {
        *more = false;
        return true;
    }
    if (!valid) {
        return false;
    }
    cp_board_lex_next(&reader->lexer, &token);
    if (token.kind != CP_BOARD_CLOSE) {
        return malformed(reader, &token, "A header list is not closed.");
    }
    return true;
}

static bool board_start(Reader *reader)
{
    static const Fault fault = {"not_a_board",
                                "This is not the start of a KiCad board."};
    CpBoardToken token;
    cp_board_lex_next(&reader->lexer, &token);
    if (token.kind == CP_BOARD_OPEN) {
        cp_board_lex_next(&reader->lexer, &token);
        if (token.kind == CP_BOARD_SYMBOL
            && token_is(reader, &token, cp_board_format_newest()->root_name)) {
            return true;
        }
    }
    return fail_at(reader, &token, &fault);
}

/* Find the format before the grammar check, so a board in another format gets
 * one clear answer and not a list of unknown items. */
static bool read_header(Reader *reader)
{
    bool more = true;
    if (!board_start(reader)) {
        return false;
    }
    for (int i = 0; i < HEADER_LISTS && more; ++i) {
        CpBoardToken token;
        cp_board_lex_next(&reader->lexer, &token);
        if (token.kind == CP_BOARD_BAD) {
            return malformed(reader, &token, reader->lexer.problem);
        }
        if (token.kind != CP_BOARD_OPEN) {
            break;
        }
        if (!header_list(reader, &more)) {
            return false;
        }
    }
    return true;
}

static bool wrong_format(Reader *reader)
{
    const CpBoardFormat *newest = cp_board_format_newest();
    const CpBoardFormat *target = cp_board_format_upgrade(reader->info->number);
    const CpBoardInfo *info = reader->info;
    bool newer = (bool)(info->has_number && info->number > newest->number);
    char message[CP_ERROR_CAP];
    char recovery[CP_ERROR_CAP];
    CpText text;
    cp_text_init(&text, message, sizeof message);
    if (info->has_number) {
        cp_text_add(&text, "The board uses the KiCad board format ");
        cp_text_uint(&text, info->number);
    } else {
        cp_text_add(&text, "The board does not start with a KiCad board format number");
    }
    if (info->generator_version[0] != '\0') {
        cp_text_add(&text, ", saved by ");
        cp_text_add(&text, info->generator);
        cp_text_add(&text, " ");
        cp_text_add(&text, info->generator_version);
    }
    cp_text_add(&text, ". The newest format that Copperline reads is ");
    cp_text_uint(&text, newest->number);
    cp_text_add(&text, " (KiCad ");
    cp_text_add(&text, newest->kicad);
    cp_text_add(&text, ").");
    cp_text_init(&text, recovery, sizeof recovery);
    if (newer) {
        cp_text_add(&text, "Use a Copperline version that supports this format. "
            "KiCad cannot save a board in an older format.");
    } else {
        cp_text_add(&text, "Copy the board. Then run 'kicad-cli pcb upgrade --force <copy>' with KiCad ");
        cp_text_add(&text, target->kicad);
        cp_text_add(&text, " and use the copy. Keep the original.");
    }
    cp_error_set(reader->error, CP_STATUS_SCOPE, "unsupported_format",
        newer ? "board_format_newer" : "board_format_older", message, recovery);
    return false;
}

static void mark_seen(Reader *reader, size_t entry)
{
    const CpBoardQuery *query = reader->query;
    if (query != NULL && query->seen != NULL && entry < query->seen_count) {
        query->seen[entry] = 1U;
    }
}

static void item_path(const Reader *reader, const CpBoardToken *token,
                      char out[CP_BOARD_PATH_CAP])
{
    CpText text;
    cp_text_init(&text, out, CP_BOARD_PATH_CAP);
    for (size_t i = 0U; i < reader->depth; ++i) {
        show_token(reader, &reader->frames[i].name, NAME_SHOWN, &text);
        cp_text_char(&text, '/');
    }
    show_token(reader, token, NAME_SHOWN, &text);
}

static void add_item(Reader *reader, CpBoardItemList *list,
                     const CpBoardToken *token, CpBoardUnknownKind kind)
{
    char path[CP_BOARD_PATH_CAP];
    item_path(reader, token, path);
    list->total++;
    for (size_t i = 0U; i < list->listed; ++i) {
        if (list->items[i].kind == kind && cp_text_is(list->items[i].path, path)) {
            list->items[i].count++;
            return;
        }
    }
    if (list->listed >= (size_t)CP_BOARD_MAX_UNKNOWN) {
        list->truncated = true;
        return;
    }
    CpBoardUnknown *item = &list->items[list->listed];
    item->kind = kind;
    item->line = token->line;
    item->column = token->column;
    item->count = 1U;
    if (cp_copy(item->path, sizeof item->path, path)) {
        list->listed++;
    }
}

/* Find the rules for a child list. A list without a rule of its own can still
 * match a rule for each word, number or string name, or for no name. */
static size_t find_child(const Reader *reader, const Frame *parent,
                         const CpBoardToken *name)
{
    const CpBoardFormat *format = reader->format;
    if (name->len == 0U) {
        return cp_board_find_list(format, parent->context, "*none", 5U);
    }
    if (name->kind == CP_BOARD_NUMBER) {
        return cp_board_find_list(format, parent->context, "*number", 7U);
    }
    if (name->kind == CP_BOARD_STRING) {
        return cp_board_find_list(format, parent->context, "*string", 7U);
    }
    const char *text = reader->text + name->start;
    size_t entry = format->entry_count;
    if (text[0] != '*') {
        entry = cp_board_find_list(format, parent->context, text, name->len);
    }
    if (entry == format->entry_count) {
        entry = cp_board_find_list(format, parent->context, "*word", 5U);
    }
    return entry;
}

/* Set the rules of the new top frame from its parent. */
static void enter_list(Reader *reader, Frame *frame, const Frame *parent)
{
    const CpBoardFormat *format = reader->format;
    if (parent == NULL) {
        frame->context = format->root;
        return;
    }
    size_t entry = find_child(reader, parent, &frame->name);
    if (entry == format->entry_count) {
        add_item(reader, &reader->info->unknown, &frame->name, CP_BOARD_UNKNOWN_LIST);
        frame->skip = true;
        return;
    }
    const CpBoardEntry *rule = &format->entries[entry];
    mark_seen(reader, entry);
    frame->context = rule->target;
    frame->any = (bool)(parent->any || (rule->legacy && rule->name[0] == '*'));
    if (frame->any && !parent->any) {
        add_item(reader, &reader->info->skipped, &frame->name, CP_BOARD_UNKNOWN_LIST);
    }
    if (rule->counter != (uint16_t)CP_BOARD_NOT_COUNTED) {
        reader->info->counts[rule->counter]++;
    }
}

/* Read the name after an opening parenthesis. A list without a name, such as
 * "()" or "((a))", starts with its content. That token is read again later. */
static bool list_name(Reader *reader, Frame *frame)
{
    CpBoardLexer before = reader->lexer;
    cp_board_lex_next(&reader->lexer, &frame->name);
    if (frame->name.kind == CP_BOARD_BAD) {
        return malformed(reader, &frame->name, reader->lexer.problem);
    }
    if (frame->name.kind == CP_BOARD_END) {
        return malformed(reader, &frame->name, unfinished);
    }
    if (frame->name.kind != CP_BOARD_SYMBOL && frame->name.kind != CP_BOARD_NUMBER
        && frame->name.kind != CP_BOARD_STRING) {
        reader->lexer = before;
        frame->name = frame->open;
        frame->name.len = 0U;
    }
    return true;
}

static bool open_list(Reader *reader, const CpBoardToken *open)
{
    static const Fault fault = {"limit_exceeded",
        "The lists are nested deeper than the documented limit of 64."};
    const Frame *parent = reader->depth > 0U
        ? &reader->frames[reader->depth - 1U] : NULL;
    if (reader->depth >= (size_t)CP_BOARD_MAX_DEPTH) {
        return fail_at(reader, open, &fault);
    }
    Frame *frame = &reader->frames[reader->depth];
    frame->skip = (bool)(parent != NULL && parent->skip);
    frame->any = false;
    frame->context = 0U;
    frame->values = 0U;
    frame->open = *open;
    if (!frame->skip) {
        if (!list_name(reader, frame)) {
            return false;
        }
        enter_list(reader, frame, parent);
    }
    reader->depth++;
    if (reader->depth > reader->info->depth) {
        reader->info->depth = reader->depth;
    }
    return true;
}

static char ascii_lower(char c)
{
    return (char)(c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c);
}

/* Compare the UUID in the current list with the requested UUID. The list
 * around it is the object. Letter case has no meaning in a UUID. */
static void match_object(Reader *reader, const CpBoardToken *token)
{
    const CpBoardQuery *query = reader->query;
    if (query == NULL || query->uuid == NULL
        || reader->depth < (size_t)FIRST_NAMED_DEPTH) {
        return;
    }
    size_t quote = token->kind == CP_BOARD_STRING ? 1U : 0U;
    size_t len = token->len - 2U * quote;
    const char *text = reader->text + token->start + quote;
    for (size_t i = 0U; i < len; ++i) {
        if (query->uuid[i] == '\0'
            || ascii_lower(query->uuid[i]) != ascii_lower(text[i])) {
            return;
        }
    }
    if (query->uuid[len] != '\0') {
        return;
    }
    CpBoardObject *object = &reader->info->object;
    const Frame *owner = &reader->frames[reader->depth - 2U];
    CpText type;
    object->matches++;
    object->start = owner->open.start;
    object->depth = reader->depth - 1U;
    reader->object_frame = object->depth;
    cp_text_init(&type, object->type, sizeof object->type);
    show_token(reader, &owner->name, NAME_SHOWN, &type);
}

static uint32_t value_bit(CpBoardTokenKind kind)
{
    switch (kind) {
    case CP_BOARD_NUMBER:
        return (uint32_t)CP_BOARD_VALUE_NUMBER;
    case CP_BOARD_STRING:
        return (uint32_t)CP_BOARD_VALUE_STRING;
    case CP_BOARD_SYMBOL:
        return (uint32_t)CP_BOARD_VALUE_SYMBOL;
    case CP_BOARD_BAR:
        return (uint32_t)CP_BOARD_VALUE_BAR;
    default:
        return 0U;
    }
}

static bool check_value(Reader *reader, const CpBoardToken *token)
{
    Frame *frame = &reader->frames[reader->depth - 1U];
    const CpBoardFormat *format = reader->format;
    const CpBoardContext *rules = &format->contexts[frame->context];
    if (token->kind == CP_BOARD_SYMBOL) {
        size_t word = cp_board_find_word(format, frame->context,
            reader->text + token->start, token->len);
        if (word < format->entry_count) {
            mark_seen(reader, word);
            return true;
        }
    }
    if ((rules->values & value_bit(token->kind)) == 0U
        || frame->values >= rules->max_values) {
        add_item(reader, &reader->info->unknown, token,
            token->kind == CP_BOARD_SYMBOL ? CP_BOARD_UNKNOWN_WORD
                                           : CP_BOARD_UNKNOWN_VALUE);
        return true;
    }
    int32_t nm = 0;
    if (token->kind == CP_BOARD_NUMBER && frame->values < rules->lengths
        && !cp_board_length_nm(reader->text + token->start, token->len, &nm)) {
        return malformed(reader, token, "KiCad cannot read this length.");
    }
    if (rules->identity) {
        match_object(reader, token);
    }
    frame->values++;
    return true;
}

static void close_list(Reader *reader, const CpBoardToken *token)
{
    if (reader->object_frame == reader->depth) {
        reader->info->object.end = token->start + token->len;
        reader->object_frame = 0U;
    }
    reader->depth--;
}

/* Apply one token inside the board. */
static bool read_token(Reader *reader, const CpBoardToken *token)
{
    if (token->kind == CP_BOARD_CLOSE) {
        close_list(reader, token);
        return true;
    }
    if (token->kind == CP_BOARD_OPEN) {
        return open_list(reader, token);
    }
    return reader->frames[reader->depth - 1U].skip ? true
        : check_value(reader, token);
}

/* read_header checked that the first token opens the board. */
static bool read_lists(Reader *reader)
{
    bool started = false;
    CpBoardToken token;
    /* Every token uses at least one byte, so the file length bounds the loop. */
    for (size_t step = 0U; step <= reader->lexer.len; ++step) {
        cp_board_lex_next(&reader->lexer, &token);
        if (token.kind == CP_BOARD_BAD) {
            return malformed(reader, &token, reader->lexer.problem);
        }
        if (token.kind == CP_BOARD_END) {
            break;
        }
        if (reader->depth == 0U && started) {
            return malformed(reader, &token, "Text follows the end of the board.");
        }
        started = true;
        if (!read_token(reader, &token)) {
            return false;
        }
    }
    return reader->depth == 0U ? true
        : malformed(reader, &token, unfinished);
}

static bool unknown_items(Reader *reader)
{
    const CpBoardInfo *info = reader->info;
    const CpBoardUnknown *first = &info->unknown.items[0];
    char message[CP_ERROR_CAP];
    CpText text;
    cp_text_init(&text, message, sizeof message);
    cp_text_add(&text, "Unknown items in the board: ");
    cp_text_uint(&text, info->unknown.total);
    cp_text_add(&text, ". The KiCad ");
    cp_text_add(&text, info->format->kicad);
    cp_text_add(&text, " board format ");
    cp_text_uint(&text, info->format->number);
    cp_text_add(&text, " does not define them. The first is ");
    cp_text_add(&text, first->path);
    cp_text_add(&text, " in line ");
    cp_text_uint(&text, first->line);
    cp_text_add(&text, ".");
    reader->info->line = first->line;
    reader->info->column = first->column;
    cp_error_set(reader->error, CP_STATUS_SCOPE, "unsupported_format",
        "unknown_board_items", message,
        "Use a board that the supported KiCad version saved. If KiCad opens this board, report the listed items.");
    return false;
}

bool cp_board_read(const char *text, size_t len, const CpBoardQuery *query,
                   CpBoardInfo *info, CpError *error)
{
    if (text == NULL || info == NULL || error == NULL) {
        return false;
    }
    Reader reader;
    cp_board_info_init(info);
    cp_error_clear(error);
    reader.text = text;
    reader.query = query;
    reader.info = info;
    reader.error = error;
    reader.depth = 0U;
    reader.object_frame = 0U;
    cp_board_lex_init(&reader.lexer, text, len);
    if (!read_header(&reader)) {
        return false;
    }
    info->format = info->has_number ? cp_board_format_find(info->number) : NULL;
    reader.format = info->format;
    if (info->format == NULL) {
        return wrong_format(&reader);
    }
    info->read_only = (bool)!cp_board_format_writer(info->format, info->generator,
                                                    info->generator_version);
    cp_board_lex_init(&reader.lexer, text, len);
    if (!read_lists(&reader)) {
        return false;
    }
    return info->unknown.total == 0U ? true : unknown_items(&reader);
}
