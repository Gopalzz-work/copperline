#include "board_report.h"
#include "text.h"

/* A small JSON writer. Each object member starts with its own comma, so the
 * first member of an object is written with field_first. */
typedef struct {
    FILE *out;
    bool failed;
} Writer;

static void put(Writer *w, const char *text)
{
    if (!w->failed && fputs(text, w->out) == EOF) {
        w->failed = true;
    }
}

static void put_char(Writer *w, char value)
{
    if (!w->failed && fputc((int)(unsigned char)value, w->out) == EOF) {
        w->failed = true;
    }
}

static void put_string(Writer *w, const char *text)
{
    static const char hex[] = "0123456789abcdef";
    put_char(w, '"');
    for (size_t i = 0U; i < (size_t)CP_PATH_CAP && text[i] != '\0'; ++i) {
        unsigned char c = (unsigned char)text[i];
        if (c == (unsigned char)'"' || c == (unsigned char)'\\') {
            put_char(w, '\\');
            put_char(w, text[i]);
        } else if (c < 32U) {
            put(w, "\\u00");
            put_char(w, hex[((unsigned int)c >> 4U) & 0x0FU]);
            put_char(w, hex[(unsigned int)c & 0x0FU]);
        } else {
            put_char(w, text[i]);
        }
    }
    put_char(w, '"');
}

static void put_uint(Writer *w, unsigned long long value)
{
    char digits[24];
    CpText text;
    cp_text_init(&text, digits, sizeof digits);
    cp_text_uint(&text, value);
    put(w, digits);
}

static void put_nm(Writer *w, int32_t value)
{
    long long wide = value;
    if (wide < 0) {
        put_char(w, '-');
        wide = -wide;
    }
    put_uint(w, (unsigned long long)wide);
}

static void field(Writer *w, const char *name)
{
    put(w, ",\"");
    put(w, name);
    put(w, "\":");
}

static void field_first(Writer *w, const char *name)
{
    put(w, "{\"");
    put(w, name);
    put(w, "\":");
}

static void put_hash(Writer *w, uint64_t hash)
{
    char text[32];
    put_string(w, cp_hash_format(text, hash) ? text : "");
}

static const char *read_only_reason(const CpBoardInfo *info)
{
    if (!info->read_only) {
        return "";
    }
    return info->format->writer_count == 0U
        ? "Copperline can only read this board format."
        : "The board format profile does not cover this generator and version.";
}

static void put_board(Writer *w, const CpBoardResult *result)
{
    const CpBoardInfo *info = &result->info;
    const CpBoardFormat *format = info->format;
    field_first(w, "file");
    put_string(w, result->path);
    if (result->opened) {
        field(w, "bytes");
        put_uint(w, result->bytes);
        field(w, "hash");
        put_hash(w, result->hash);
    }
    if (info->has_number) {
        field(w, "format");
        put_uint(w, info->number);
        field(w, "generator");
        put_string(w, info->generator);
        field(w, "generator_version");
        put_string(w, info->generator_version);
    }
    if (format != NULL) {
        field(w, "profile");
        put_string(w, format->profile);
        field(w, "kicad");
        put_string(w, format->kicad);
        field(w, "read_only");
        put(w, info->read_only ? "true" : "false");
        field(w, "read_only_reason");
        put_string(w, read_only_reason(info));
    }
    put_char(w, '}');
}

static void put_counts(Writer *w, const CpBoardInfo *info)
{
    put_char(w, '{');
    for (size_t i = 0U; i < info->format->count_total; ++i) {
        if (i > 0U) {
            put_char(w, ',');
        }
        put_string(w, info->format->count_names[i]);
        put_char(w, ':');
        put_uint(w, info->counts[i]);
    }
    put_char(w, '}');
}

static const char *item_kind(CpBoardUnknownKind kind)
{
    if (kind == CP_BOARD_UNKNOWN_LIST) {
        return "list";
    }
    return kind == CP_BOARD_UNKNOWN_WORD ? "word" : "value";
}

static void put_items(Writer *w, const CpBoardItemList *list)
{
    field_first(w, "total");
    put_uint(w, list->total);
    field(w, "truncated");
    put(w, list->truncated ? "true" : "false");
    field(w, "items");
    put_char(w, '[');
    for (size_t i = 0U; i < list->listed; ++i) {
        const CpBoardUnknown *item = &list->items[i];
        if (i > 0U) {
            put_char(w, ',');
        }
        field_first(w, "kind");
        put_string(w, item_kind(item->kind));
        field(w, "path");
        put_string(w, item->path);
        field(w, "line");
        put_uint(w, item->line);
        field(w, "column");
        put_uint(w, item->column);
        field(w, "count");
        put_uint(w, item->count);
        put_char(w, '}');
    }
    put(w, "]}");
}

static void put_error(Writer *w, const CpBoardResult *result)
{
    const CpError *error = &result->error;
    field(w, "error");
    field_first(w, "category");
    put_string(w, error->category);
    field(w, "code");
    put_uint(w, (unsigned long long)error->status);
    field(w, "reason");
    put_string(w, error->reason);
    field(w, "message");
    put_string(w, error->message);
    field(w, "recovery");
    put_string(w, error->recovery);
    if (result->info.line > 0U) {
        field(w, "line");
        put_uint(w, result->info.line);
        field(w, "column");
        put_uint(w, result->info.column);
    }
    put_char(w, '}');
    if (result->info.unknown.total > 0U) {
        field(w, "unknown_items");
        put_items(w, &result->info.unknown);
        field(w, "skipped_items");
        put_items(w, &result->info.skipped);
    }
}

typedef struct {
    const char *schema;
    const char *operation;
} Heading;

/* Write the common start. Return true when the command was successful. */
static bool put_heading(Writer *w, const Heading *heading, const CpBoardResult *result)
{
    bool ok = (bool)(result->error.status == CP_STATUS_OK);
    field_first(w, "schema");
    put_string(w, heading->schema);
    field(w, "ok");
    put(w, ok ? "true" : "false");
    field(w, "operation");
    put_string(w, heading->operation);
    if (result->path != NULL) {
        field(w, "board");
        put_board(w, result);
    }
    if (!ok) {
        put_error(w, result);
    }
    return ok;
}

static bool finish(Writer *w)
{
    put(w, "}\n");
    return (bool)(!w->failed && fflush(w->out) == 0);
}

bool cp_board_inspect_report(const CpBoardResult *result, FILE *out)
{
    static const Heading heading = {"copperline.board-inspect.v1", "inspect"};
    Writer w = {out, false};
    if (put_heading(&w, &heading, result)) {
        field(&w, "counts");
        put_counts(&w, &result->info);
        field(&w, "skipped_items");
        put_items(&w, &result->info.skipped);
    }
    return finish(&w);
}

static void put_track(Writer *w, const CpBoardTrack *track)
{
    field_first(w, "start_x_nm");
    put_nm(w, track->start_x);
    field(w, "start_y_nm");
    put_nm(w, track->start_y);
    field(w, "end_x_nm");
    put_nm(w, track->end_x);
    field(w, "end_y_nm");
    put_nm(w, track->end_y);
    field(w, "width_nm");
    put_nm(w, track->width);
    put_char(w, '}');
}

static void put_edit(Writer *w, const CpBoardResult *result)
{
    if (!result->edited) {
        put(w, "null");
        return;
    }
    field_first(w, "uuid");
    put_string(w, result->uuid);
    field(w, "type");
    put_string(w, result->info.object.type);
    field(w, "first_byte");
    put_uint(w, result->before.width_start);
    field(w, "bytes_before");
    put_uint(w, result->before.width_end - result->before.width_start);
    field(w, "bytes_after");
    put_uint(w, result->after.width_end - result->after.width_start);
    field(w, "before");
    put_track(w, &result->before);
    field(w, "after");
    put_track(w, &result->after);
    put_char(w, '}');
}

bool cp_board_copy_report(const CpBoardResult *result, FILE *out)
{
    static const Heading heading = {"copperline.board-copy.v1", "roundtrip"};
    Writer w = {out, false};
    if (put_heading(&w, &heading, result)) {
        field(&w, "copy");
        field_first(&w, "file");
        put_string(&w, result->copy_path);
        field(&w, "bytes");
        put_uint(&w, result->copy_bytes);
        field(&w, "hash");
        put_hash(&w, result->copy_hash);
        field(&w, "identical");
        put(&w, result->copy_bytes == result->bytes
                && result->copy_hash == result->hash ? "true" : "false");
        put_char(&w, '}');
        field(&w, "edit");
        put_edit(&w, result);
    }
    return finish(&w);
}
