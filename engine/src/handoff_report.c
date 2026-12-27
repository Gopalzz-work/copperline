#include "copperline/copperline.h"
#include "handoff_internal.h"
#include "command_text.h"
#include "text.h"

/* The list of a package, and the report of both commands. */

static void write_missing(CpJsonWriter *w, const CpHandoff *h)
{
    cp_json_write_array(w, "missing");
    for (size_t i = 0U; i < h->missing_count; ++i) {
        cp_json_write_text(w, NULL, h->missing[i]);
    }
    cp_json_write_end(w);
}

static void write_blocking(CpJsonWriter *w, const CpHandoff *h)
{
    cp_json_write_object(w, "blocking");
    cp_json_write_array(w, "rows");
    for (size_t i = 0U; h->judged && i < h->review.row_count; ++i) {
        if (cp_review_row_blocks(&h->review.rows[i])) {
            cp_json_write_text(w, NULL, h->review.rows[i].key);
        }
    }
    cp_json_write_end(w);
    cp_json_write_array(w, "inputs");
    for (size_t i = 0U; h->judged && i < h->review.input_count; ++i) {
        if (cp_review_input_blocks(&h->review, i)) {
            cp_json_write_text(w, NULL, h->review.inputs[i].id);
        }
    }
    cp_json_write_end(w);
    cp_json_write_end(w);
}

/* The rows for a stage that needs the board. */
static void write_later(CpJsonWriter *w, const CpHandoff *h)
{
    cp_json_write_array(w, "later");
    for (size_t i = 0U; h->judged && i < h->review.row_count; ++i) {
        if (!h->review.rows[i].due) {
            cp_json_write_text(w, NULL, h->review.rows[i].key);
        }
    }
    cp_json_write_end(w);
}

static void write_decisions(CpJsonWriter *w, const CpHandoff *h)
{
    cp_json_write_array(w, "decisions");
    for (size_t i = 0U; i < h->review.item_count; ++i) {
        const CpReviewItem *item = &h->review.items[i];
        const bool shown = (bool)(h->mark && item->last != NULL);
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "item", item->id);
        cp_json_write_text(w, "state", cp_handoff_decision_state(h));
        cp_json_write_optional(w, "person", shown
            ? item->last->authority.person : "");
        cp_json_write_optional(w, "date", shown
            ? item->last->decision.date : "");
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

void cp_handoff_write_list(const CpHandoff *h, CpSink *sink)
{
    CpJsonWriter w;
    cp_json_write_init_sink(&w, sink);
    cp_json_write_object(&w, NULL);
    cp_json_write_text(&w, "schema", CP_HANDOFF_SCHEMA);
    cp_json_write_text(&w, "engine_version", COPPERLINE_VERSION);
    cp_json_write_text(&w, "review", h->review.name);
    cp_json_write_text(&w, "project",
                       h->review.inputs[CP_REVIEW_IN_DESIGN].path);
    cp_json_write_text(&w, "manifest", h->review.manifest);
    cp_json_write_text(&w, "mark", h->mark ? "approved" : "draft");
    cp_json_write_bool(&w, "complete", h->complete);
    cp_json_write_text(&w, "scope", cp_handoff_scope);
    write_missing(&w, h);
    write_blocking(&w, h);
    write_decisions(&w, h);
    write_later(&w, h);
    cp_json_write_array(&w, "files");
    for (size_t i = 0U; i < h->files.count; ++i) {
        const CpHandoffFile *file = &h->files.files[i];
        cp_json_write_object(&w, NULL);
        cp_json_write_text(&w, "path", file->path);
        cp_json_write_text(&w, "role", file->role);
        cp_json_write_text(&w, "id", file->id);
        cp_json_write_text(&w, "sha256", file->hash);
        cp_json_write_uint(&w, "bytes", file->bytes);
        cp_json_write_end(&w);
    }
    cp_json_write_end(&w);
    cp_json_write_end(&w);
    sink->failed = (bool)(!cp_json_write_finish(&w) || sink->failed);
}

/* Report */

static const char *summary_of(const CpHandoff *h)
{
    if (h->error.status != CP_STATUS_OK) {
        return h->error.message;
    }
    if (h->approved && (h->generate || h->list.approved)) {
        return "The package is complete, and a person approved this exact manifest. It is for the schematic only.";
    }
    return h->approved
        ? "The revision is approved, but this package has the mark of a draft."
        : "The package is complete, but it is a draft. No valid approval of a person covers this exact manifest.";
}

/* A command that helps now, or an empty text. */
static void next_command(const CpHandoff *h, char *out, size_t cap)
{
    char path[CP_PATH_CAP];
    CpText text;
    out[0] = '\0';
    if (h->generate || h->error.status != CP_STATUS_OK || h->list.approved
        || !cp_path_join(path, h->root, h->review.name)) {
        return;
    }
    cp_text_init(&text, out, cap);
    cp_text_add(&text, h->approved ? "copperline generate handoff"
                                   : "copperline review");
    cp_command_argument(&text, path);
    cp_text_add(&text, h->approved
        ? " --output <new-directory> --require approved" : "");
}

static void write_problems(CpJsonWriter *w, const CpHandoff *h)
{
    cp_json_write_uint(w, "problem_count",
                       (unsigned long long)h->problem_count);
    cp_json_write_array(w, "problems");
    for (size_t i = 0U; i < h->problem_count
         && i < (size_t)CP_HANDOFF_MAX_PROBLEMS; ++i) {
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "reason", h->problems[i].reason);
        cp_json_write_optional(w, "subject", h->problems[i].subject);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

bool cp_handoff_report(const CpHandoff *h, CpSink *sink)
{
    char next[CP_REVIEW_COMMAND_CAP];
    CpJsonWriter w;
    if (h == NULL || sink == NULL) {
        return false;
    }
    /* A result of the review is not a fact about a package with a problem. */
    const bool sound = (bool)(h->judged && h->problem_count == 0U
                              && (!h->generate || h->written));
    next_command(h, next, sizeof next);
    cp_json_write_init_sink(&w, sink);
    cp_json_write_object(&w, NULL);
    cp_json_write_text(&w, "schema", CP_HANDOFF_REPORT_SCHEMA);
    cp_json_write_text(&w, "operation", h->generate ? "generate_handoff"
                                                    : "check_handoff");
    cp_json_write_bool(&w, "ok", (bool)(h->error.status == CP_STATUS_OK));
    cp_json_write_text(&w, "summary", summary_of(h));
    cp_json_write_optional(&w, "next", next);
    cp_json_write_optional(&w, "package", h->name);
    cp_json_write_bool(&w, "written", h->written);
    cp_json_write_optional(&w, "manifest",
                           h->judged ? h->review.manifest : "");
    cp_json_write_bool(&w, "complete", (bool)(sound && h->complete));
    cp_json_write_text(&w, "authority",
                       sound && h->approved ? "approved" : "draft");
    cp_json_write_text(&w, "mark", sound && h->approved
        && (h->generate || h->list.approved) ? "approved" : "draft");
    cp_json_write_uint(&w, "files", (unsigned long long)(h->generate
        ? h->files.count : h->list.files.count));
    write_missing(&w, h);
    write_blocking(&w, h);
    write_later(&w, h);
    write_problems(&w, h);
    cp_json_write_text(&w, "scope", cp_handoff_scope);
    cp_review_write_error(&w, &h->error);
    cp_json_write_end(&w);
    return cp_json_write_finish(&w);
}
