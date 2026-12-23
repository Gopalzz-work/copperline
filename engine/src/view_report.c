#include "view_report.h"
#include "board_json.h"
#include "board_workspace.h"
#include "text.h"

static const CpRefusalRule view_rules[] = {
    {"nothing_to_draw", NULL, "picture_subject", CP_REFUSAL_QUERY, "0 objects with an area",
     "1 or more"},
    {"invalid_layer", NULL, "picture_layers", CP_REFUSAL_ARGUMENT, NULL,
     "names of copper layers of this board, with commas"},
    {"invalid_area", NULL, "picture_area", CP_REFUSAL_ARGUMENT, "an area that does not fit",
     "an area on the board and 400 to 1280 pixels"},
    {"limit_exceeded", "too much work", "picture_work", CP_REFUSAL_FILE,
     "more than 4000000000 steps", "4000000000 steps"},
    {"limit_exceeded", "larger than the documented limit of 3 MiB", "picture_size",
     CP_REFUSAL_FILE, "more than 3145728 bytes", "3145728 bytes"},
    {"picture_failed", NULL, "picture_size", CP_REFUSAL_FILE, "a size without pixels",
     "400 to 1280 pixels"},
    {"invalid_destination", NULL, "destination", CP_REFUSAL_OUTPUT, "a name that cannot be used",
     "a new .png file in an existing directory"},
    {"usage", "An option value is", "arguments", CP_REFUSAL_ARGUMENT, NULL,
     "each option but --object one time, a value of 1 to 1023 bytes, and 127 for --note"},
    {"usage", "at most 16 selected", "arguments", CP_REFUSAL_ARGUMENT, NULL, "16 objects"},
    {"usage", "The size must", "arguments", CP_REFUSAL_ARGUMENT, NULL,
     "a whole number from 400 to 1280"},
    {"usage", "The line must", "arguments", CP_REFUSAL_ARGUMENT, NULL, "a whole number from 1"},
    {"usage", "fewer lines", "arguments", CP_REFUSAL_ARGUMENT, NULL,
     "at most the total_lines of the text"},
    {"usage", "The area must", "arguments", CP_REFUSAL_ARGUMENT, NULL,
     "LEFT,TOP,WIDTH,HEIGHT in mm, each less than 2147"},
    {"usage", "The side must", "arguments", CP_REFUSAL_ARGUMENT, NULL, "top or bottom"},
    {"usage", "The note must", "arguments", CP_REFUSAL_ARGUMENT, NULL, "127 bytes"},
    {"usage", "Select a part", "arguments", CP_REFUSAL_ARGUMENT, NULL, "1 subject"},
    {"usage", "Use --note", "arguments", CP_REFUSAL_ARGUMENT, NULL, "1 to 16 objects"}
};

const CpRefusalTable cp_view_refusals = {
    view_rules, sizeof view_rules / sizeof view_rules[0], &cp_board_refusals
};

static void put_error(CpBoardJson *json, const CpViewResult *result)
{
    CpRefusalFacts facts = result->refusal;
    facts.file = result->path;
    cp_refusal_write(json, &cp_view_refusals, &result->error, &facts);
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
    if (!result->encoded) {
        cp_board_json_raw(json, "null");
        return;
    }
    cp_hash_fnv1a_update(&hash, view->file, view->file_size);
    cp_board_json_first(json, "file");
    if (result->output == NULL) {
        cp_board_json_raw(json, "null");
    } else {
        cp_board_json_string(json, result->output);
    }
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

bool cp_view_report(const CpViewResult *result, CpSink *out)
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
