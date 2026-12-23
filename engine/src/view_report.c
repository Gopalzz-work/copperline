#include "view_report.h"
#include "board_json.h"
#include "board_workspace.h"
#include "text.h"

static void put_error(CpBoardJson *json, const CpViewResult *result)
{
    const CpError *error = &result->error;
    cp_board_json_field(json, "error");
    cp_board_json_first(json, "category");
    cp_board_json_string(json, error->category);
    cp_board_json_field(json, "code");
    cp_board_json_uint(json, (unsigned long long)error->status);
    cp_board_json_field(json, "reason");
    cp_board_json_string(json, error->reason);
    cp_board_json_field(json, "message");
    cp_board_json_string(json, error->message);
    cp_board_json_field(json, "recovery");
    cp_board_json_string(json, error->recovery);
    if (result->line > 0U) {
        cp_board_json_field(json, "line");
        cp_board_json_uint(json, result->line);
        cp_board_json_field(json, "column");
        cp_board_json_uint(json, result->column);
    }
    cp_board_json_raw(json, "}");
}

static void put_picture(CpBoardJson *json, const CpViewResult *result)
{
    const CpView *view = result->view;
    uint64_t hash = cp_board_hash_start();
    cp_board_json_field(json, "picture");
    if (result->output == NULL) {
        cp_board_json_raw(json, "null");
        return;
    }
    cp_hash_fnv1a_update(&hash, view->file, view->file_size);
    cp_board_json_first(json, "file");
    cp_board_json_string(json, result->output);
    cp_board_json_field(json, "width");
    cp_board_json_uint(json, (unsigned long long)view->scene.frame.width);
    cp_board_json_field(json, "height");
    cp_board_json_uint(json, (unsigned long long)view->scene.frame.height);
    cp_board_json_field(json, "bytes");
    cp_board_json_uint(json, view->file_size);
    cp_board_json_field(json, "hash");
    cp_board_json_hash(json, hash);
    cp_board_json_raw(json, "}");
}

/* Copy one line without its line feed. Return its length in the page. */
static size_t next_line(const CpViewFacts *facts, size_t at, char *line)
{
    size_t len = 0U;
    while (len + 1U < (size_t)CP_VIEW_LINE_CAP && at + len < facts->len
           && facts->text[at + len] != '\n') {
        line[len] = facts->text[at + len];
        len++;
    }
    line[len] = '\0';
    return len + 1U;
}

static void put_facts(CpBoardJson *json, const CpViewFacts *facts)
{
    char line[CP_VIEW_LINE_CAP];
    cp_board_json_field(json, "text");
    cp_board_json_first(json, "first_line");
    cp_board_json_uint(json, facts->first);
    cp_board_json_field(json, "total_lines");
    cp_board_json_uint(json, facts->total);
    cp_board_json_field(json, "next_line");
    if (facts->next > 0U) {
        cp_board_json_uint(json, facts->next);
    } else {
        cp_board_json_raw(json, "null");
    }
    cp_board_json_field(json, "lines");
    for (size_t at = 0U; at < facts->len;) {
        cp_board_json_raw(json, at > 0U ? "," : "[");
        at += next_line(facts, at, line);
        cp_board_json_string(json, line);
    }
    cp_board_json_raw(json, facts->len > 0U ? "]}" : "[]}");
}

bool cp_view_report(const CpViewResult *result, FILE *out)
{
    CpBoardJson json;
    bool ok = (bool)(result->error.status == CP_STATUS_OK);
    cp_board_json_init(&json, out);
    cp_board_json_first(&json, "schema");
    cp_board_json_string(&json, "copperline.board-view.v1");
    cp_board_json_field(&json, "ok");
    cp_board_json_bool(&json, ok);
    cp_board_json_field(&json, "operation");
    cp_board_json_string(&json, "inspect view");
    cp_board_json_field(&json, "board");
    cp_board_json_first(&json, "file");
    cp_board_json_string(&json, result->path);
    if (result->opened) {
        cp_board_json_field(&json, "hash");
        cp_board_json_hash(&json, result->hash);
    }
    cp_board_json_raw(&json, "}");
    if (!ok) {
        put_error(&json, result);
    } else if (result->view != NULL && result->facts != NULL) {
        put_picture(&json, result);
        put_facts(&json, result->facts);
    }
    return cp_board_json_finish(&json);
}
