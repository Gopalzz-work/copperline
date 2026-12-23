#include "upgrade.h"
#include "json_write.h"
#include "text.h"

/* The report of each step. It starts with the state, one summary and the exact
 * next command. */

typedef struct {
    const char *kind;
    const char *message;
} Approval;

/* Everything that a person or a tool stated about the source revision. */
static const Approval approvals[] = {
    {"schematic_check", "A result of 'check schematic' is for the old files and the old KiCad."},
    {"part_review", "A reviewed part binding is for the old library fingerprints."},
    {"finding_exclusions", "Exclusions stay in the project file, but a person must accept them again for this KiCad."},
    {"human_approval", "A release or review approval is for the old revision."}};

static const Approval limits[] = {
    {"board", "The board is copied without a change. Its content and its parity with the schematic are not compared."},
    {"other_edits", "Edits of the original after the preview are not in the copy. Such an edit stops the adoption."}};

/* Commands */

static bool is_plain(char c)
{
    return (bool)((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
                  || (c >= '0' && c <= '9') || c == '/' || c == '.'
                  || c == '_' || c == '-' || c == ':' || c == '\\'
                  || c == '+' || c == ',' || c == '=');
}

void cp_upgrade_add_argument(CpText *out, const char *text)
{
    /* The adapter of Windows does not permit a double quote in a path. */
    const bool windows = cp_platform_is_path_separator('\\');
    const char quote = windows ? '"' : '\'';
    bool plain = (bool)(text[0] != '\0');
    for (size_t i = 0U; text[i] != '\0'; ++i) {
        plain = (bool)(plain && is_plain(text[i])
                       && (windows || text[i] != '\\'));
    }
    if (plain) {
        cp_text_add(out, text);
        return;
    }
    cp_text_char(out, quote);
    for (size_t i = 0U; text[i] != '\0'; ++i) {
        if (text[i] == '\'' && !windows) {
            cp_text_add(out, "'\\''");
        } else {
            cp_text_char(out, text[i]);
        }
    }
    cp_text_char(out, quote);
}

static void add_option(CpText *out, const char *name, const char *value) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (value != NULL) {
        cp_text_char(out, ' ');
        cp_text_add(out, name);
        cp_text_char(out, ' ');
        cp_upgrade_add_argument(out, value);
    }
}

static void add_adoption(const CpUpgrade *u, CpText *out)
{
    cp_text_add(out, "copperline upgrade ");
    cp_upgrade_add_argument(out, u->request->project);
    add_option(out, "--adopt", u->digest);
    add_option(out, "--preview", u->request->preview);
    if (cp_text_is(u->state, "needs_review")) {
        cp_text_add(out, " --reviewed");
    }
}

/* Before the old KiCad goes away, its evidence can stay. */
static void add_stored_evidence(const CpUpgrade *u, CpText *out)
{
    char path[CP_PATH_CAP];
    if (cp_upgrade_sibling(u, ".copperline-evidence.json", path)
        && cp_platform_entry_kind(path) == CP_ENTRY_NONE) {
        cp_text_add(out, "copperline generate expectation --project ");
        cp_upgrade_add_argument(out, u->request->project);
        add_option(out, "--output", path);
    }
}

static void write_commands(CpUpgrade *u)
{
    CpText next;
    CpText back;
    cp_text_init(&next, u->next, sizeof u->next);
    cp_text_init(&back, u->back, sizeof u->back);
    if (cp_text_is(u->state, "ready_for_confirmation")
        || cp_text_is(u->state, "needs_review")) {
        if (u->request->mode == CP_UPGRADE_PREVIEW && u->digest[0] != '\0') {
            add_adoption(u, &next);
        }
    } else if (cp_text_is(u->state, "up_to_date")) {
        add_stored_evidence(u, &next);
    } else if (cp_text_is(u->state, "adopted")) {
        cp_text_add(&next, "copperline inspect ");
        cp_upgrade_add_argument(&next, u->output);
        cp_text_add(&back, "copperline upgrade ");
        cp_upgrade_add_argument(&back, u->output);
        cp_text_add(&back, " --back");
    } else if (cp_text_is(u->state, "original_ready")) {
        cp_text_add(&next, "copperline inspect ");
        cp_upgrade_add_argument(&next, u->output);
    }
    if (next.failed || back.failed) {
        u->next[0] = '\0';
        u->back[0] = '\0';
    }
}

/* Summary */

static size_t rewritten_files(const CpUpgrade *u)
{
    size_t count = 0U;
    for (size_t i = 0U; i < u->files.count; ++i) {
        const size_t at = cp_project_files_find(&u->staged, u->files.names[i]);
        const bool same = (bool)(at < u->staged.count
            && cp_text_is(u->files.hashes[i], u->staged.hashes[at]));
        count += !same && !cp_text_is(u->files.names[i],
                                      "copperline-toolchain.json") ? 1U : 0U;
    }
    return count;
}

static void add_untested(const CpUpgrade *u, CpText *out)
{
    if (u->untested_index >= u->tools.candidate_count
        || cp_adapter_version_compare(
               u->tools.candidates[u->untested_index].version,
               u->target_tool.version) <= 0) {
        return;
    }
    cp_text_add(out, " KiCad ");
    cp_text_add(out, u->tools.candidates[u->untested_index].version);
    cp_text_add(out, " is also installed, but this Copperline release is not tested with it, so ");
    cp_text_add(out, u->target_tool.version);
    cp_text_add(out, " is the newest supported one. You can still use the other one outside Copperline.");
}

static void add_missing_evidence(const CpUpgrade *u, CpText *out)
{
    if (u->check->basis != CP_SOURCE_NONE || !u->check->complete) {
        return;
    }
    if (u->conversion) {
        cp_text_add(out, " The project has an older file format, and this upgrade is only for KiCad 10 and newer projects. Save it with KiCad 10 first.");
    } else if (u->evidence != CP_EVIDENCE_NONE) {
        cp_text_add(out, " The evidence is not for these files or not from the recorded KiCad.");
    } else {
        cp_text_add(out, " The recorded KiCad ");
        cp_text_add(out, u->source_tool.version);
        cp_text_add(out, " is not installed with its libraries. Install it next to the new one, or give a file of 'copperline generate expectation --project' with --evidence, and run the command again.");
    }
}

static void add_preview(const CpUpgrade *u, CpText *out)
{
    cp_text_add(out, "KiCad ");
    cp_text_add(out, u->source_tool.version[0] == '\0'
                         ? "(not recorded)" : u->source_tool.version);
    cp_text_add(out, " to ");
    cp_text_add(out, u->target_tool.version);
    cp_text_add(out, ". ");
    cp_text_add(out, u->check->summary);
    const size_t count = rewritten_files(u);
    if (count == 0U) {
        cp_text_add(out, " No design file is rewritten.");
    } else {
        cp_text_char(out, ' ');
        cp_text_uint(out, (unsigned long long)count);
        cp_text_add(out, count == 1U ? " file is rewritten in the copy."
                                     : " files are rewritten in the copy.");
    }
    if (!u->recorded.present) {
        cp_text_add(out, " The project has no recorded KiCad, so the comparison is only with the target.");
    }
    add_missing_evidence(u, out);
}

static void add_success(const CpUpgrade *u, CpText *out)
{
    if (cp_text_is(u->state, "up_to_date")) {
        cp_text_add(out, "The project already has the newest supported KiCad ");
        cp_text_add(out, u->target_tool.version);
        cp_text_add(out, ". Nothing was made.");
        if (u->next[0] != '\0') {
            cp_text_add(out, " If a newer KiCad will replace this one, run the next command before that. It keeps the evidence for the upgrade.");
        }
    } else if (cp_text_is(u->state, "adopted")) {
        cp_text_add(out, "The upgraded copy for KiCad ");
        cp_text_add(out, u->target_tool.version);
        cp_text_add(out, " is ready. Continue in the copy. The original project is unchanged. No approval of the original applies to the copy.");
    } else if (cp_text_is(u->state, "original_ready")) {
        cp_text_add(out, "The original project is unchanged");
        if (u->source_tool.version[0] != '\0') {
            cp_text_add(out, ", and its KiCad ");
            cp_text_add(out, u->source_tool.version);
            cp_text_add(out, " can read it");
        } else {
            cp_text_add(out, ". It has no recorded KiCad, so use the one that you had before");
        }
        cp_text_add(out, ". Continue in the original directory. The newer copy stays as it is.");
        if (u->copy_changed) {
            cp_text_add(out, " The newer copy has edits that are not in the original.");
        }
    }
}

void cp_upgrade_describe(CpUpgrade *u)
{
    CpText out;
    write_commands(u);
    cp_text_init(&out, u->summary, sizeof u->summary);
    if (u->checked) {
        add_preview(u, &out);
    } else if (u->error.status != CP_STATUS_OK) {
        cp_text_add(&out, u->error.message);
    } else {
        add_success(u, &out);
    }
    if (u->error.status == CP_STATUS_OK || u->checked) {
        add_untested(u, &out);
    }
    if (out.failed) {
        (void)cp_copy(u->summary, sizeof u->summary, u->checked
            ? u->check->summary : u->error.message);
    }
}

/* Report */

static void write_tool(CpJsonWriter *w, const char *key, // NOLINT(bugprone-easily-swappable-parameters)
                       const CpPreviewTool *tool, bool installed)
{
    if (tool->version[0] == '\0') {
        cp_json_write_null(w, key);
        return;
    }
    cp_json_write_object(w, key);
    cp_json_write_text(w, "version", tool->version);
    cp_json_write_text(w, "commit", tool->commit);
    cp_json_write_text(w, "symbols", tool->symbols);
    cp_json_write_text(w, "footprints", tool->footprints);
    cp_json_write_bool(w, "installed", installed);
    cp_json_write_end(w);
}

static void write_installed(CpJsonWriter *w, const CpUpgrade *u)
{
    cp_json_write_array(w, "installed");
    for (size_t i = 0U; i < u->tools.candidate_count; ++i) {
        const CpCandidate *item = &u->tools.candidates[i];
        const bool libraries = (bool)(item->libraries_checked
            && item->symbols.status == CP_LIB_OK
            && item->footprints.status == CP_LIB_OK);
        cp_json_write_object(w, NULL);
        cp_json_write_optional(w, "version", item->version);
        cp_json_write_optional(w, "commit", item->commit);
        cp_json_write_text(w, "path", item->path);
        cp_json_write_text(w, "status", item->compatibility);
        cp_json_write_bool(w, "can_be_target",
                           (bool)(item->supported && libraries));
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

static void write_changed(CpJsonWriter *w, const char *file, const char *change) // NOLINT(bugprone-easily-swappable-parameters)
{
    cp_json_write_object(w, NULL);
    cp_json_write_text(w, "file", file);
    cp_json_write_text(w, "change", change);
    cp_json_write_end(w);
}

static void write_changes(CpJsonWriter *w, const CpUpgrade *u)
{
    const bool libraries = (bool)(u->recorded.present
        && !(cp_text_is(u->source_tool.symbols, u->target_tool.symbols)
             && cp_text_is(u->source_tool.footprints,
                           u->target_tool.footprints)));
    cp_json_write_object(w, "changes");
    cp_json_write_bool(w, "file_formats", u->conversion);
    cp_json_write_bool(w, "installed_libraries", libraries);
    cp_json_write_uint(w, "rewritten_files", rewritten_files(u));
    cp_json_write_array(w, "files");
    for (size_t i = 0U; i < u->files.count; ++i) {
        const char *name = u->files.names[i];
        const size_t at = cp_project_files_find(&u->staged, name);
        if (at == u->staged.count) {
            write_changed(w, name, "removed");
        } else if (!cp_text_is(u->files.hashes[i], u->staged.hashes[at])) {
            write_changed(w, name, cp_text_is(name,
                "copperline-toolchain.json") ? "toolchain_record"
                                             : "rewritten");
        }
    }
    for (size_t i = 0U; i < u->staged.count; ++i) {
        const char *name = u->staged.names[i];
        if (cp_project_files_find(&u->files, name) == u->files.count) {
            write_changed(w, name, cp_text_is(name,
                "copperline-toolchain.json") ? "toolchain_record" : "added");
        }
    }
    cp_json_write_end(w);
    cp_json_write_end(w);
}

static void write_items(CpJsonWriter *w, const CpComparison *c)
{
    enum { MAX_ITEMS = 32 };
    size_t used = 0U;
    cp_json_write_array(w, "differences");
    for (size_t i = 0U; i < c->stored && used < (size_t)MAX_ITEMS; ++i) {
        const CpDifference *item = &c->items[i];
        if (item->level == CP_LEVEL_NOTE) {
            continue;
        }
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "kind", cp_diff_name(item->kind));
        cp_json_write_text(w, "level", item->level == CP_LEVEL_BLOCKING
                                           ? "blocking" : "review");
        cp_json_write_text(w, "subject", item->subject);
        cp_json_write_text(w, "before", item->expected);
        cp_json_write_text(w, "after", item->actual);
        cp_json_write_end(w);
        used++;
    }
    cp_json_write_end(w);
}

static const char *verdict_name(CpVerdict verdict)
{
    switch (verdict) {
    case CP_VERDICT_PASS:
        return "no_design_change";
    case CP_VERDICT_FAIL:
        return "design_changed";
    case CP_VERDICT_REVIEW:
        return "review_required";
    case CP_VERDICT_INSPECTION:
        return "inspection_only";
    case CP_VERDICT_INCOMPLETE:
    default:
        return "incomplete";
    }
}

static void write_comparison(CpJsonWriter *w, const CpUpgrade *u)
{
    static const char *const evidence[] = {"none", "recorded_toolchain",
                                           "given_file", "stored_file"};
    const CpCheck *c = u->check;
    const CpComparison *all = &c->comparison;
    cp_json_write_object(w, "comparison");
    cp_json_write_bool(w, "complete", c->complete);
    cp_json_write_text(w, "verdict", verdict_name(c->verdict));
    cp_json_write_text(w, "evidence", evidence[u->evidence]);
    cp_json_write_optional(w, "evidence_problem",
        c->basis == CP_SOURCE_NONE ? c->evidence_problem : "");
    cp_json_write_uint(w, "sheets", all->compared[CP_PART_HIERARCHY]);
    cp_json_write_uint(w, "components", all->compared[CP_PART_COMPONENTS]);
    cp_json_write_uint(w, "pins", all->compared[CP_PART_CONNECTIVITY]);
    cp_json_write_uint(w, "blocking", all->blocking);
    cp_json_write_uint(w, "review", all->review);
    cp_json_write_uint(w, "notes",
                       all->count - all->blocking - all->review);
    cp_json_write_object(w, "findings");
    cp_json_write_uint(w, "new", all->classes[CP_FINDING_NEW]);
    cp_json_write_uint(w, "removed", all->classes[CP_FINDING_FIXED]);
    cp_json_write_uint(w, "unchanged", all->classes[CP_FINDING_UNCHANGED]
                                           + all->classes[CP_FINDING_MOVED]);
    cp_json_write_uint(w, "excluded", all->classes[CP_FINDING_EXCLUDED]);
    cp_json_write_end(w);
    write_items(w, all);
    cp_json_write_end(w);
}

static void write_approvals(CpJsonWriter *w, const CpUpgrade *u)
{
    cp_json_write_array(w, "affected_approvals");
    for (size_t i = 0U; i < sizeof approvals / sizeof approvals[0]; ++i) {
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "kind", approvals[i].kind);
        cp_json_write_text(w, "result", "not_carried_over");
        cp_json_write_text(w, "message", approvals[i].message);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
    cp_json_write_array(w, "not_checked");
    for (size_t i = 0U; i < sizeof limits / sizeof limits[0]; ++i) {
        if (i == 0U && !u->files.board_present) {
            continue;
        }
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "code", limits[i].kind);
        cp_json_write_text(w, "message", limits[i].message);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

static void write_error(CpJsonWriter *w, const CpError *error)
{
    if (error->status == CP_STATUS_OK || error->reason[0] == '\0') {
        cp_json_write_null(w, "error");
        return;
    }
    cp_json_write_object(w, "error");
    cp_json_write_text(w, "category", error->category);
    cp_json_write_uint(w, "code", (unsigned long long)error->status);
    cp_json_write_text(w, "reason", error->reason);
    cp_json_write_text(w, "message", error->message);
    cp_json_write_text(w, "recovery", error->recovery);
    cp_json_write_end(w);
}

/* The complete result of 'check upgrade'. The text goes to the second half of
 * the work buffer, because the report itself is in the first half. */
static void write_check(CpJsonWriter *w, const CpUpgrade *u)
{
    const size_t half = sizeof u->check->text / 2U;
    char *text = &u->check->text[half];
    CpSink sink;
    cp_sink_buffer(&sink, text, sizeof u->check->text - half);
    if (!cp_check_report_write(u->check, &sink)
        || cp_sink_overflowed(&sink)) {
        w->failed = true;
        return;
    }
    size_t length = sink.len;
    while (length > 0U && text[length - 1U] == '\n') {
        length--;
    }
    cp_json_write_checked(w, "check", text, length);
}

/* The members that only the output of the command has. */
static void write_command_part(CpJsonWriter *w, const CpUpgrade *u)
{
    cp_json_write_optional(w, "next", u->next);
    if (u->back[0] != '\0') {
        cp_json_write_text(w, "back", u->back);
    }
    cp_json_write_optional(w, "digest", u->digest);
    cp_json_write_optional(w, "directory", u->directory);
    cp_json_write_optional(w, "preview", u->preview);
    cp_json_write_optional(w, u->request->mode == CP_UPGRADE_BACK
                                  ? "original" : "output", u->output);
}

static void write_body(CpJsonWriter *w, const CpUpgrade *u, bool stored)
{
    const CpUpgradeMode mode = u->request->mode;
    const size_t count = u->tools.candidate_count;
    write_tool(w, "source_toolchain", &u->source_tool,
               (bool)(u->source_index < count));
    write_tool(w, "target_toolchain", &u->target_tool, mode == CP_UPGRADE_BACK
        ? (bool)(cp_upgrade_find_tool(u, &u->target_tool) < count)
        : (bool)(u->target_index < count));
    if (!stored) {
        write_installed(w, u);
    }
    if (u->checked) {
        write_changes(w, u);
        write_comparison(w, u);
    }
    if (u->checked || cp_text_is(u->state, "adopted")) {
        write_approvals(w, u);
    }
    if (mode == CP_UPGRADE_BACK && u->state[0] != '\0') {
        cp_json_write_bool(w, "newer_copy_has_edits", u->copy_changed);
    }
    if (stored) {
        write_check(w, u);
    }
}

bool cp_upgrade_report_write(const CpUpgrade *u, bool stored, CpSink *sink)
{
    static const char *const operations[] = {"upgrade_preview",
                                             "upgrade_adopt", "upgrade_back"};
    CpJsonWriter w;
    if (u == NULL || sink == NULL || u->request == NULL) {
        return false;
    }
    cp_json_write_init_sink(&w, sink);
    cp_json_write_object(&w, NULL);
    cp_json_write_text(&w, "schema", CP_UPGRADE_SCHEMA);
    cp_json_write_text(&w, "operation", operations[u->request->mode]);
    cp_json_write_bool(&w, "ok", (bool)(stored
        ? cp_text_is(u->state, "ready_for_confirmation")
        : u->error.status == CP_STATUS_OK));
    cp_json_write_optional(&w, "state", u->state);
    cp_json_write_text(&w, "summary", u->summary);
    if (!stored) {
        write_command_part(&w, u);
    }
    cp_json_write_text(&w, "authority", "draft");
    cp_json_write_optional(&w, "project", u->project);
    write_body(&w, u, stored);
    if (!stored) {
        write_error(&w, &u->error);
    }
    cp_json_write_end(&w);
    return cp_json_write_finish(&w);
}
