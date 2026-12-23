#include "json_write.h"
#include "relayout.h"

/* The report copperline.relayout.v1. */

typedef struct {
    const char *code;
    const char *message;
} Limit;

static const Limit limits[] = {
    {"electrical_rules", "Copperline did not run the electrical rules check. Run it in KiCad and compare it with the source project."},
    {"readability", "No person reviewed the sheet."},
    {"text_variables", "The width of a text with a text variable is the width of its name."},
    {"earlier_manifest", "A manifest of an earlier command, such as copperline-schematic.json, is copied without a change. It has the hash of the sheet before the layout change."}};

static void write_counts(CpJsonWriter *w, const CpRelayoutCounts *c)
{
    cp_json_write_object(w, "blocks");
    cp_json_write_uint(w, "total", c->blocks);
    cp_json_write_uint(w, "moved", c->moved_blocks);
    cp_json_write_uint(w, "stretched", c->stretched_blocks);
    cp_json_write_uint(w, "locked", c->locked_blocks);
    cp_json_write_end(w);
    cp_json_write_object(w, "elements");
    cp_json_write_uint(w, "total", c->elements);
    cp_json_write_uint(w, "moved", c->moved_elements);
    cp_json_write_uint(w, "locked", c->locked_elements);
    cp_json_write_uint(w, "longer_wires", c->longer_wires);
    cp_json_write_uint(w, "free_texts", c->free_texts);
    cp_json_write_uint(w, "moved_texts", c->moved_texts);
    cp_json_write_end(w);
    cp_json_write_object(w, "files");
    cp_json_write_uint(w, "total", c->files);
    cp_json_write_uint(w, "changed", c->changed_files);
    cp_json_write_uint(w, "identical", c->files - c->changed_files);
    cp_json_write_end(w);
}

static void write_result(CpJsonWriter *w, const CpRelayout *run)
{
    static const char *const checks[] = {"nets", "symbols", "names",
        "identifiers", "places", "bytes"};
    cp_json_write_text(w, "project", run->context->project_name);
    cp_json_write_text(w, "destination", run->destination);
    cp_json_write_text(w, "sheet", run->sheet);
    cp_json_write_text(w, "paper", run->map.paper);
    cp_json_write_array(w, "instances");
    for (size_t i = 0U; i < run->instance_count; ++i) {
        cp_json_write_text(w, NULL, run->instances[i]);
    }
    cp_json_write_end(w);
    write_counts(w, &run->counts);
    cp_json_write_array(w, "equal_after_readback");
    for (size_t i = 0U; i < sizeof checks / sizeof checks[0]; ++i) {
        cp_json_write_text(w, NULL, checks[i]);
    }
    cp_json_write_end(w);
    cp_json_write_array(w, "not_checked");
    for (size_t i = 0U; i < sizeof limits / sizeof limits[0]; ++i) {
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "code", limits[i].code);
        cp_json_write_text(w, "message", limits[i].message);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

static void write_error(CpJsonWriter *w, const CpSchemError *error)
{
    if (error->error.status == CP_STATUS_OK) {
        cp_json_write_null(w, "error");
        return;
    }
    cp_json_write_object(w, "error");
    cp_json_write_text(w, "category", error->error.category);
    cp_json_write_text(w, "reason", error->error.reason);
    cp_json_write_optional(w, "subject", error->subject);
    cp_json_write_text(w, "message", error->error.message);
    cp_json_write_text(w, "recovery", error->error.recovery);
    cp_json_write_end(w);
}

bool cp_relayout_report_write(const CpRelayout *run, FILE *out)
{
    if (run == NULL || out == NULL) {
        return false;
    }
    CpJsonWriter w;
    cp_json_write_init(&w, out);
    cp_json_write_object(&w, NULL);
    cp_json_write_text(&w, "schema", "copperline.relayout.v1");
    cp_json_write_text(&w, "operation", "relayout_sheet");
    cp_json_write_bool(&w, "ok", (bool)(run->published
        && run->error.error.status == CP_STATUS_OK));
    cp_json_write_text(&w, "status", run->published ? "written" : "refused");
    cp_json_write_text(&w, "summary", run->published
        ? "The new project is a copy of the source. Only coordinates in the named sheet differ. All connections, symbols, texts and identifiers are equal."
        : "No project was written.");
    if (run->published) {
        write_result(&w, run);
    }
    write_error(&w, &run->error);
    cp_json_write_end(&w);
    return cp_json_write_finish(&w);
}
