#include "board_report.h"
#include "text.h"

/* The sizes of the parts of a report around its lists of items: the members of
 * a list, and a second list with one item. */
enum { ITEMS_REST = 60, OTHER_LIST = 220 };

static const char *read_only_reason(const CpBoardInfo *info)
{
    if (!info->read_only) {
        return "";
    }
    return info->format->writer_count == 0U
        ? "Copperline can only read this board format."
        : "The board format profile does not cover this generator and version.";
}

static void put_board(CpBoardJson *json, const CpBoardResult *result)
{
    const CpBoardInfo *info = &result->info;
    const CpBoardFormat *format = info->format;
    cp_board_json_first(json, "file");
    cp_board_json_string(json, result->path);
    if (result->opened) {
        cp_board_json_field(json, "bytes");
        cp_board_json_uint(json, result->bytes);
        cp_board_json_field(json, "hash");
        cp_board_json_hash(json, result->hash);
    }
    if (info->has_number) {
        cp_board_json_field(json, "format");
        cp_board_json_uint(json, info->number);
        cp_board_json_field(json, "generator");
        cp_board_json_string(json, info->generator);
        cp_board_json_field(json, "generator_version");
        cp_board_json_string(json, info->generator_version);
    }
    if (format != NULL) {
        cp_board_json_field(json, "profile");
        cp_board_json_string(json, format->profile);
        cp_board_json_field(json, "kicad");
        cp_board_json_string(json, format->kicad);
        cp_board_json_field(json, "read_only");
        cp_board_json_bool(json, info->read_only);
        cp_board_json_field(json, "read_only_reason");
        cp_board_json_string(json, read_only_reason(info));
    }
    cp_board_json_raw(json, "}");
}

static void put_counts(CpBoardJson *json, const CpBoardInfo *info)
{
    cp_board_json_raw(json, "{");
    for (size_t i = 0U; i < info->format->count_total; ++i) {
        if (i > 0U) {
            cp_board_json_raw(json, ",");
        }
        cp_board_json_string(json, info->format->count_names[i]);
        cp_board_json_raw(json, ":");
        cp_board_json_uint(json, info->counts[i]);
    }
    cp_board_json_raw(json, "}");
}

static const char *item_kind(CpBoardUnknownKind kind)
{
    if (kind == CP_BOARD_UNKNOWN_LIST) {
        return "list";
    }
    return kind == CP_BOARD_UNKNOWN_WORD ? "word" : "value";
}

static void put_item(CpBoardJson *json, const CpBoardUnknown *item)
{
    cp_board_json_first(json, "kind");
    cp_board_json_string(json, item_kind(item->kind));
    cp_board_json_field(json, "path");
    cp_board_json_string(json, item->path);
    cp_board_json_field(json, "line");
    cp_board_json_uint(json, item->line);
    cp_board_json_field(json, "column");
    cp_board_json_uint(json, item->column);
    cp_board_json_field(json, "count");
    cp_board_json_uint(json, item->count);
    cp_board_json_raw(json, "}");
}

/* The number of items that keep the report within the size of a normal reply,
 * and at least one. rest is the size of all that comes after the items. */
static size_t items_that_fit(const CpBoardJson *json, const CpBoardItemList *list, size_t rest)
{
    CpBoardJson size;
    cp_board_json_init(&size, NULL);
    for (size_t i = 0U; i < list->listed; ++i) {
        put_item(&size, &list->items[i]);
        cp_board_json_raw(&size, ",");
        if (i > 0U && json->bytes + size.bytes + rest > (size_t)CP_BOARD_REPORT_SHORT) {
            return i;
        }
    }
    return list->listed;
}

static void put_items(CpBoardJson *json, const CpBoardItemList *list, size_t rest)
{
    size_t count = items_that_fit(json, list, rest);
    cp_board_json_first(json, "total");
    cp_board_json_uint(json, list->total);
    cp_board_json_field(json, "truncated");
    cp_board_json_bool(json, (bool)(list->truncated || count < list->listed));
    cp_board_json_field(json, "items");
    cp_board_json_raw(json, "[");
    for (size_t i = 0U; i < count; ++i) {
        if (i > 0U) {
            cp_board_json_raw(json, ",");
        }
        put_item(json, &list->items[i]);
    }
    cp_board_json_raw(json, "]}");
}

/* Write the value that the reader measured for this error. Return false for an
 * error without such a value. */
static bool measured_text(const CpBoardResult *result, CpText *text)
{
    const CpBoardInfo *info = &result->info;
    if (cp_text_is(result->error.category, "unsupported_format")
        && info->unknown.total > 0U) {
        cp_text_uint(text, info->unknown.total);
        cp_text_add(text, " unknown items");
        return true;
    }
    if (cp_text_is(result->error.category, "unsupported_format") && info->has_number) {
        cp_text_add(text, "format ");
        cp_text_uint(text, info->number);
        return true;
    }
    return false;
}

static void put_error(CpBoardJson *json, const CpBoardResult *result)
{
    char measured[CP_NAME_CAP];
    CpText text;
    CpRefusalFacts facts = result->refusal;
    cp_text_init(&text, measured, sizeof measured);
    if (facts.file == NULL) {
        facts.file = result->path;
    }
    if (facts.measured == NULL && measured_text(result, &text)) {
        facts.measured = measured;
    }
    cp_refusal_write(json, result->table == NULL ? &cp_board_refusals : result->table,
                     &result->error, &facts);
    if (result->info.line > 0U) {
        cp_board_json_field(json, "line");
        cp_board_json_uint(json, result->info.line);
        cp_board_json_field(json, "column");
        cp_board_json_uint(json, result->info.column);
    }
    cp_board_json_raw(json, "}");
    if (result->info.unknown.total > 0U) {
        cp_board_json_field(json, "unknown_items");
        put_items(json, &result->info.unknown, (size_t)ITEMS_REST + (size_t)OTHER_LIST);
        cp_board_json_field(json, "skipped_items");
        put_items(json, &result->info.skipped, (size_t)ITEMS_REST);
    }
}

bool cp_board_report_heading(CpBoardJson *json, const CpBoardHeading *heading,
                             const CpBoardResult *result)
{
    bool ok = (bool)(result->error.status == CP_STATUS_OK);
    cp_board_json_first(json, "schema");
    cp_board_json_string(json, heading->schema);
    cp_board_json_field(json, "ok");
    cp_board_json_bool(json, (bool)(ok && !result->rejected));
    cp_board_json_field(json, "operation");
    cp_board_json_string(json, heading->operation);
    if (result->path != NULL) {
        cp_board_json_field(json, "board");
        put_board(json, result);
    }
    if (!ok) {
        put_error(json, result);
    }
    return ok;
}

bool cp_board_inspect_report(const CpBoardResult *result, CpSink *out)
{
    static const CpBoardHeading heading = {"copperline.board-inspect.v1", "inspect"};
    CpBoardJson json;
    cp_board_json_init(&json, out);
    if (cp_board_report_heading(&json, &heading, result)) {
        cp_board_json_field(&json, "counts");
        put_counts(&json, &result->info);
        cp_board_json_field(&json, "skipped_items");
        put_items(&json, &result->info.skipped, (size_t)ITEMS_REST);
    }
    return cp_board_json_finish(&json);
}

static void put_track(CpBoardJson *json, const CpBoardTrack *track)
{
    cp_board_json_first(json, "start_x_nm");
    cp_board_json_int(json, track->start_x);
    cp_board_json_field(json, "start_y_nm");
    cp_board_json_int(json, track->start_y);
    cp_board_json_field(json, "end_x_nm");
    cp_board_json_int(json, track->end_x);
    cp_board_json_field(json, "end_y_nm");
    cp_board_json_int(json, track->end_y);
    cp_board_json_field(json, "width_nm");
    cp_board_json_int(json, track->width);
    cp_board_json_raw(json, "}");
}

static void put_edit(CpBoardJson *json, const CpBoardResult *result)
{
    if (!result->edited) {
        cp_board_json_raw(json, "null");
        return;
    }
    cp_board_json_first(json, "uuid");
    cp_board_json_string(json, result->uuid);
    cp_board_json_field(json, "type");
    cp_board_json_string(json, result->info.object.type);
    cp_board_json_field(json, "first_byte");
    cp_board_json_uint(json, result->before.width_start);
    cp_board_json_field(json, "bytes_before");
    cp_board_json_uint(json, result->before.width_end - result->before.width_start);
    cp_board_json_field(json, "bytes_after");
    cp_board_json_uint(json, result->after.width_end - result->after.width_start);
    cp_board_json_field(json, "before");
    put_track(json, &result->before);
    cp_board_json_field(json, "after");
    put_track(json, &result->after);
    cp_board_json_raw(json, "}");
}

bool cp_board_copy_report(const CpBoardResult *result, CpSink *out)
{
    static const CpBoardHeading heading = {"copperline.board-copy.v1", "roundtrip"};
    CpBoardJson json;
    cp_board_json_init(&json, out);
    if (cp_board_report_heading(&json, &heading, result)) {
        cp_board_json_field(&json, "copy");
        cp_board_json_first(&json, "file");
        cp_board_json_string(&json, result->copy_path);
        cp_board_json_field(&json, "bytes");
        cp_board_json_uint(&json, result->copy_bytes);
        cp_board_json_field(&json, "hash");
        cp_board_json_hash(&json, result->copy_hash);
        cp_board_json_field(&json, "identical");
        cp_board_json_bool(&json, (bool)(result->copy_bytes == result->bytes
                && result->copy_hash == result->hash));
        cp_board_json_raw(&json, "}");
        cp_board_json_field(&json, "edit");
        put_edit(&json, result);
    }
    return cp_board_json_finish(&json);
}
