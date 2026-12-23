#include "board_batch_part.h"
#include "board_batch_save.h"
#include "json_write.h"
#include "preview_files.h"
#include "text.h"

/* The report of a saved batch: what a person reads before the confirmation, and
 * what Copperline needs to find the changes of others after it. */

typedef struct {
    const CpBoardSaveRequest *request;
    const CpBoardSave *save;
} Report;

static const char *const actions[] = {"changed", "created", "deleted"};

/* The text of the object without the white space before it. */
static CpObjectText object_text(const CpBoardBatch *batch, size_t start, size_t len)
{
    CpObjectText text = {batch->memory.data + start, len};
    while (text.len > 0U && text.data[0] != '(') {
        text.data++;
        text.len--;
    }
    return text;
}

static void write_hash(CpJsonWriter *w, const char *key, uint64_t hash, bool present)
{
    char text[32] = {0};
    (void)(present && cp_hash_format(text, hash));
    cp_json_write_optional(w, key, text);
}

static void write_object(CpJsonWriter *w, const CpBoardBatch *batch, const CpBatchPatch *patch)
{
    CpDigestItem old = {{0U, 0U}, 0U, CP_NAME_OTHER, false};
    CpDigestItem new = old;
    char uuid[CP_OBJECT_UUID_CAP] = {0};
    bool has_old = (bool)(patch->action != CP_BATCH_CREATED);
    bool has_new = (bool)(patch->action != CP_BATCH_DELETED);
    if (has_old) {
        cp_batch_digest_item(object_text(batch, patch->old_text, patch->old_len), &old);
    }
    if (has_new) {
        cp_batch_digest_item(object_text(batch, patch->new_text, patch->new_len), &new);
    }
    cp_batch_digest_uuid(has_new ? &new : &old, uuid);
    cp_json_write_object(w, NULL);
    cp_json_write_text(w, "action", actions[patch->action]);
    cp_json_write_text(w, "type", cp_object_name_text(has_new ? new.type : old.type));
    /* A turned rectangle becomes a polygon. */
    cp_json_write_optional(w, "type_before", has_old ? cp_object_name_text(old.type) : "");
    cp_json_write_optional(w, "uuid", uuid);
    cp_json_write_uint(w, "first_edit", patch->edit);
    cp_json_write_uint(w, "last_edit", patch->last);
    write_hash(w, "before", old.content, has_old);
    write_hash(w, "after", new.content, has_new);
    cp_json_write_end(w);
}

static void write_outstanding(CpJsonWriter *w)
{
    static const char *const items[][2] = {
        {"rules_check", "Copperline did not check the changed board with the rules of KiCad."},
        {"approvals", "No approval of the earlier board is valid for the changed board."}};
    cp_json_write_array(w, "outstanding");
    for (size_t i = 0U; i < sizeof items / sizeof items[0]; ++i) {
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "code", items[i][0]);
        cp_json_write_text(w, "message", items[i][1]);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

static bool write_report(const void *context, CpSink *sink)
{
    const Report *report = context;
    const CpBoardBatch *batch = report->request->batch;
    const CpBoardSave *save = report->save;
    size_t counts[3] = {0U, 0U, 0U};
    CpJsonWriter w;
    for (size_t i = 0U; i < batch->count; ++i) {
        counts[batch->patches[i].action]++;
    }
    cp_json_write_init_sink(&w, sink);
    cp_json_write_object(&w, NULL);
    cp_json_write_text(&w, "schema", CP_BOARD_SAVE_SCHEMA);
    cp_json_write_text(&w, "authority", "draft");
    cp_json_write_bool(&w, "approvals_carried_over", false);
    cp_json_write_text(&w, "state", save->binding.state);
    cp_json_write_text(&w, "project", save->binding.project);
    cp_json_write_text(&w, "board", save->board);
    cp_json_write_optional(&w, "checkpoint", save->checkpoint);
    write_hash(&w, "base", batch->base, true);
    write_hash(&w, "result", batch->result, true);
    cp_json_write_bool(&w, "refill_needed", batch->refill_needed);
    cp_json_write_bool(&w, "project_file_changed", (bool)(batch->project_len > 0U));
    for (size_t i = 0U; i < 3U; ++i) {
        cp_json_write_uint(&w, actions[i], counts[i]);
    }
    write_outstanding(&w);
    cp_json_write_array(&w, "objects");
    for (size_t i = 0U; i < batch->count; ++i) {
        write_object(&w, batch, &batch->patches[i]);
    }
    cp_json_write_end(&w);
    cp_json_write_end(&w);
    return cp_json_write_finish(&w);
}

bool cp_board_save_report(const CpBoardSaveRequest *request, CpBoardSave *save,
                          CpError *error)
{
    Report report = {request, save};
    return cp_preview_report(save->preview, write_report, &report, save->binding.report,
                             error);
}

/* Read the report again */

static bool read_hash(CpJsonPull *pull, uint64_t *hash)
{
    static const char prefix[] = "fnv1a64:";
    const size_t start = sizeof prefix - 1U;
    char again[32];
    *hash = 0U;
    if (!cp_json_pull_string(pull)) {
        return false;
    }
    for (size_t i = start; i < start + 16U && pull->text[i] != '\0'; ++i) {
        char c = pull->text[i];
        unsigned digit = c >= 'a' ? (unsigned)(c - 'a') + 10U : (unsigned)(c - '0');
        *hash = (*hash << 4U) | (digit & 0xfU);
    }
    return (bool)(cp_hash_format(again, *hash) && cp_text_is(pull->text, again));
}

static bool is_null(const CpJsonPull *pull)
{
    return (bool)(pull->token.kind == CP_JSON_TOKEN_NULL);
}

/* A hash, or null for an object that is not there. */
static bool read_state(CpJsonPull *pull, uint64_t *hash, bool *present)
{
    *hash = 0U;
    *present = (bool)!is_null(pull);
    return *present ? read_hash(pull, hash) : cp_json_pull_skip(pull);
}

typedef struct {
    char action[16];
    char type[40];
    char type_before[40];
    char uuid[CP_OBJECT_UUID_CAP];
    uint64_t before;
    uint64_t after;
    bool has_before;
    bool has_after;
} Row;

static bool read_text(CpJsonPull *pull, char *out, size_t cap)
{
    return (bool)(cp_json_pull_string(pull) && cp_copy(out, cap, pull->text));
}

/* A text that is not empty, or null. out is empty for null. */
static bool read_optional(CpJsonPull *pull, char *out, size_t cap)
{
    return is_null(pull) ? cp_json_pull_skip(pull)
                         : (bool)(read_text(pull, out, cap) && out[0] != '\0');
}

static bool read_row_member(CpJsonPull *pull, Row *row, unsigned *seen)
{
    static const char *const known[] = {"action", "type", "uuid", "before", "after",
                                        "type_before"};
    unsigned at = 0U;
    while (at < 6U && !cp_text_is(pull->text, known[at])) {
        at++;
    }
    if (at < 6U && !cp_json_pull_once(pull, seen, 1U << at)) {
        return false;
    }
    if (!cp_json_pull_value(pull)) {
        return false;
    }
    switch (at) {
    case 0U:
        return read_text(pull, row->action, sizeof row->action);
    case 1U:
        return read_text(pull, row->type, sizeof row->type);
    case 2U:
        return read_optional(pull, row->uuid, sizeof row->uuid);
    case 3U:
        return read_state(pull, &row->before, &row->has_before);
    case 4U:
        return read_state(pull, &row->after, &row->has_after);
    case 5U:
        return read_optional(pull, row->type_before, sizeof row->type_before);
    default:
        return cp_json_pull_skip(pull);
    }
}

/* The object of a row, with the UUID in the written form. */
static bool read_item(const Row *row, CpDigestUndo *change)
{
    char uuid[CP_OBJECT_UUID_CAP];
    if (!cp_batch_digest_identity(row->type, row->uuid, &change->item)) {
        return false;
    }
    cp_batch_digest_uuid(&change->item, uuid);
    change->before = change->item;
    if (row->has_before
        && !cp_batch_digest_identity(row->type_before, row->uuid, &change->before)) {
        return false;
    }
    change->before.content = row->before;
    return (bool)(cp_text_is(row->uuid, uuid)
                  && row->has_before == (row->type_before[0] != '\0'));
}

static bool read_row(CpBoardSaveCheck *check)
{
    CpJsonPull *pull = &check->pull;
    Row row = {{0}, {0}, {0}, {0}, 0U, 0U, false, false};
    unsigned seen = 0U;
    if (check->change_count >= (size_t)CP_BATCH_MAX_EDITS || !cp_json_pull_object(pull)) {
        return false;
    }
    while (cp_json_pull_member(pull)) {
        if (!read_row_member(pull, &row, &seen)) {
            return false;
        }
    }
    CpDigestUndo *change = &check->changes[check->change_count];
    size_t action = 0U;
    while (action < 3U && !cp_text_is(row.action, actions[action])) {
        action++;
    }
    if (pull->failed || seen != 63U || action == 3U
        || !read_item(&row, change)
        || row.has_before != (action != (size_t)CP_BATCH_CREATED)
        || row.has_after != (action != (size_t)CP_BATCH_DELETED)) {
        return false;
    }
    change->action = (CpBatchAction)action;
    change->item.content = row.has_after ? row.after : row.before;
    check->change_count++;
    return true;
}

static bool read_objects(CpBoardSaveCheck *check)
{
    if (!cp_json_pull_array(&check->pull)) {
        return false;
    }
    while (cp_json_pull_item(&check->pull)) {
        if (!read_row(check)) {
            return false;
        }
    }
    return (bool)!check->pull.failed;
}

/* The members that the comparison needs. The hash of the report is that of the
 * preview, so the other members are not examined. */
static bool read_member(CpBoardSaveCheck *check, unsigned *seen)
{
    CpJsonPull *pull = &check->pull;
    if (cp_text_is(pull->text, "schema")) {
        return (bool)(cp_json_pull_once(pull, seen, 1U) && cp_json_pull_value(pull)
                      && cp_json_pull_string(pull)
                      && cp_text_is(pull->text, CP_BOARD_SAVE_SCHEMA));
    }
    if (cp_text_is(pull->text, "base")) {
        return (bool)(cp_json_pull_once(pull, seen, 2U) && cp_json_pull_value(pull)
                      && read_hash(pull, &check->base));
    }
    if (cp_text_is(pull->text, "checkpoint")) {
        return (bool)(cp_json_pull_once(pull, seen, 8U) && cp_json_pull_value(pull)
                      && read_optional(pull, check->save.checkpoint,
                                       sizeof check->save.checkpoint));
    }
    if (cp_text_is(pull->text, "objects")) {
        return (bool)(cp_json_pull_once(pull, seen, 4U) && cp_json_pull_value(pull)
                      && read_objects(check));
    }
    return (bool)(cp_json_pull_value(pull) && cp_json_pull_skip(pull));
}

bool cp_board_save_parse(CpBoardSaveCheck *check, size_t len)
{
    unsigned seen = 0U;
    check->change_count = 0U;
    check->base = 0U;
    if (!cp_json_pull_init(&check->pull, check->report, len)
        || !cp_json_pull_object(&check->pull)) {
        return false;
    }
    while (cp_json_pull_member(&check->pull)) {
        if (!read_member(check, &seen)) {
            return false;
        }
    }
    return (bool)(cp_json_pull_finish(&check->pull) && seen == 15U);
}
