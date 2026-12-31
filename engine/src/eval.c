#include "eval.h"
#include "library_guard.h"
#include "preview_files.h"
#include "review_sign.h"
#include "roundtrip.h"
#include "text.h"

bool cp_eval_refuse(CpEval *e, CpStatus status, const char *reason, // NOLINT(bugprone-easily-swappable-parameters)
                    const char *message, const char *recovery)
{
    static const char *const categories[] = {"", "internal", "invalid_input",
        "gate", "stale_or_out_of_scope", "external_tool_failure", "timeout",
        "environment"};
    if (e != NULL && e->error.status == CP_STATUS_OK) {
        cp_error_set(&e->error, status, categories[status], reason, message,
                     recovery);
    }
    return false;
}

/* Start */

static void start_check(CpEval *e)
{
    CpCheck *c = e->check;
    c->mode = CP_CHECK_DESIGN;
    c->context = e->context;
    c->allowed_root = NULL;
    c->has_expectation = false;
    c->file_count = 0U;
    c->kicad.open = false;
    c->kicad.tool.version[0] = '\0';
    cp_error_clear(&c->error);
    for (size_t i = 0U; i < 2U; ++i) {
        c->sides[i].files.count = 0U;
        e->sides[i].files.count = 0U;
        cp_snap_reset(&c->sides[i].snapshot);
        cp_snap_reset(&e->sides[i].snapshot);
    }
}

static void start(CpEval *e, const CpEvalRequest *request, CpContext *context,
                  CpCheck *check)
{
    e->check = check;
    e->request = request;
    e->mode = request->mode;
    e->context = context;
    e->project[0] = '\0';
    e->preview[0] = '\0';
    e->preview_made = false;
    e->digest[0] = '\0';
    e->checkpoint[0] = '\0';
    e->edited[0] = '\0';
    e->problem_file[0] = '\0';
    e->broken[0] = '\0';
    e->decided[0] = '\0';
    e->block_reason[0] = '\0';
    e->summary[0] = '\0';
    e->choices = request->choices;
    e->items.count = 0U;
    e->items.omitted = 0U;
    e->plan.count = 0U;
    e->outside_count = 0U;
    e->link_count = 0U;
    cp_zero_bytes(&e->pin_result, sizeof e->pin_result);
    cp_zero_bytes(&e->classes, sizeof e->classes);
    e->classes.complete = true;
    e->wrong_classes = false;
    cp_zero_bytes(e->asked, sizeof e->asked);
    e->person_connections = false;
    e->proposed_connections = false;
    e->incidental = 0U;
    e->missing = 0U;
    e->compared = false;
    e->open_decisions = 0U;
    e->affected.review_count = 0U;
    e->affected.entry_count = 0U;
    e->affected.digest[0] = '\0';
    e->state = CP_EVAL_INCOMPLETE;
    cp_error_clear(&e->error);
    cp_zero_bytes(&e->tool, sizeof e->tool);
    cp_zero_bytes(&e->binding, sizeof e->binding);
    cp_compare_reset(&e->human, CP_COMPARE_DESIGN);
    cp_compare_reset(&e->requested, CP_COMPARE_DESIGN);
    cp_compare_reset(&e->effect, CP_COMPARE_DESIGN);
    for (size_t i = 0U; i < (size_t)CP_REV_COUNT; ++i) {
        cp_zero_bytes(&e->revisions[i], sizeof e->revisions[i]);
        e->pins[i].count = 0U;
    }
    for (size_t i = 0U; i < e->choices.count; ++i) {
        e->choices.items[i].used = false;
    }
    start_check(e);
}

/* Projects */

bool cp_eval_open(CpEval *e, CpEvalRevisionId id, const char *input)
{
    CpEvalRevision *revision = &e->revisions[id];
    CpContext *x = e->context;
    cp_context_init(x);
    if (!cp_project_locate(x, input, &e->error)
        || !cp_check_temporary(x->root_dir, &e->error)
        || !cp_project_load_profile(x, &e->error)
        || !cp_project_files_read(x->root_dir, &revision->files, &e->error)
        /* A merge can read each file of these revisions. The copy examines the
         * current one, and a board edit can apply to a larger board. */
        || (id != CP_REV_CURRENT
            && !cp_project_files_copy_permits(x->root_dir, &revision->files,
                                              &e->error))) {
        return false;
    }
    revision->recorded = x->toolchain.recorded;
    if (e->project[0] == '\0') {
        (void)cp_copy(e->project, sizeof e->project, x->project_name);
    } else if (!cp_text_is(e->project, x->project_name)) {
        return cp_eval_refuse(e, CP_STATUS_INPUT, "other_project",
            "The baseline or the proposal is another project than the current one.",
            "Give three revisions of the same project.");
    }
    return cp_copy(revision->directory, sizeof revision->directory,
                   x->root_dir);
}

bool cp_eval_is_settled(CpEval *e)
{
    return cp_tx_is_settled(e->revisions[CP_REV_CURRENT].directory, &e->error);
}

bool cp_eval_read(CpEval *e, CpEvalRevisionId id, const char *name, char *text,
                  size_t *length)
{
    const CpEvalRevision *revision = &e->revisions[id];
    const size_t at = cp_project_files_find(&revision->files, name);
    char path[CP_PATH_CAP];
    char digest[CP_SHA256_CAP];
    CpSha256 hash;
    if (at >= revision->files.count
        || !cp_path_join(path, revision->directory, name)
        || cp_project_read_bounded(revision->directory, path, text,
                                   (size_t)CP_MAX_TREE_FILE_BYTES, length)
            != CP_READ_OK) {
        return cp_eval_refuse(e, CP_STATUS_INPUT, "unreadable_file",
            "A file of the project cannot be read.",
            "Examine the permissions of the files, and run the command again.");
    }
    cp_sha256_init(&hash);
    cp_sha256_update(&hash, text, *length);
    cp_sha256_final(&hash, digest);
    text[*length] = '\0';
    return (bool)(cp_text_is(digest, revision->files.hashes[at])
        || cp_eval_refuse(e, CP_STATUS_INPUT, "source_changed",
            "A file changed while the command read the project.",
            "Finish the save in the other program, and run the command again."));
}

static bool same_record(const RecordedProfile *left,
                        const RecordedProfile *right)
{
    if (!left->present || !right->present) {
        return (bool)(left->present == right->present);
    }
    return (bool)(cp_text_is(left->build_version, right->build_version)
        && cp_hex_equals_ci(left->build_commit, right->build_commit)
        && cp_text_is(left->symbols_fingerprint, right->symbols_fingerprint)
        && cp_text_is(left->footprints_fingerprint,
                      right->footprints_fingerprint));
}

static bool open_revisions(CpEval *e)
{
    const CpEvalRequest *r = e->request;
    const RecordedProfile *recorded = &e->revisions[CP_REV_CURRENT].recorded;
    if (!cp_eval_open(e, CP_REV_CURRENT, r->project)
        || !cp_eval_is_settled(e)) {
        return false;
    }
    if (e->mode == CP_EVAL_EDIT) {
        return true;
    }
    if (!cp_eval_open(e, CP_REV_BASELINE, r->baseline)
        || !cp_eval_open(e, CP_REV_PROPOSED, r->proposed)) {
        return false;
    }
    return (bool)((same_record(recorded,
                               &e->revisions[CP_REV_BASELINE].recorded)
                   && same_record(recorded,
                                  &e->revisions[CP_REV_PROPOSED].recorded))
        || cp_eval_refuse(e, CP_STATUS_SCOPE, "toolchain_differs",
            "The revisions record different KiCad versions or libraries. A design change and an upgrade must be separate.",
            "First upgrade the project with 'copperline upgrade'. Then make the proposal with the new KiCad."));
}

/* Preview */

/* A new preview removes the earlier one at the default place. */
static bool is_in_preview(const CpEval *e, CpEvalRevisionId id)
{
    return (bool)(e->mode == CP_EVAL_REGENERATE
        && cp_platform_entry_kind(e->preview) == CP_ENTRY_DIR
        && cp_guard_is_inside(e->preview, e->revisions[id].directory));
}

/* A preview directory must not be in the libraries of KiCad. */
static bool make_preview(CpEval *e)
{
    const CpEvalRevision *current = &e->revisions[CP_REV_CURRENT];
    const CpPreviewPlace place = {current->directory, e->request->preview,
                                  CP_EVAL_SUFFIX};
    CpContext *x = e->context;
    char parent[CP_PATH_CAP];
    if (!cp_preview_path(&place, e->preview, &e->error)) {
        return false;
    }
    if (is_in_preview(e, CP_REV_BASELINE)
        || is_in_preview(e, CP_REV_PROPOSED)) {
        return cp_eval_refuse(e, CP_STATUS_INPUT, "source_in_preview",
            "The baseline or the proposal is in the directory of the preview, which a new preview replaces.",
            "Copy it to another directory, or name another directory with --preview.");
    }
    cp_context_init(x);
    if (!cp_project_open(x, current->directory, CP_SHEET_FORMATS_EXACT,
                         &e->error)
        || !cp_project_files_have_sheets(&current->files, x, &e->error)) {
        return false;
    }
    if (!cp_toolchain_is_complete(&x->toolchain, &e->error)) {
        return false;
    }
    if (!cp_path_dirname(parent, e->preview)
        || cp_guard_in_libraries(&x->toolchain, parent)) {
        return cp_eval_refuse(e, CP_STATUS_INPUT, "invalid_preview",
            "The preview is in the libraries of KiCad.",
            "Name another directory with --preview.");
    }
    /* A refusal by this check of the sizes keeps the earlier preview. A later
     * refusal does not, because a new preview replaces the earlier one. */
    if (!cp_roundtrip_permits(current->directory, &e->error)
        || !cp_preview_create(&place, e->preview, &e->error)) {
        return false;
    }
    e->preview_made = true;
    return cp_path_join(e->revisions[CP_REV_MERGED].directory, e->preview,
                        CP_PREVIEW_PROJECT);
}

bool cp_eval_stage(CpEval *e)
{
    CpEvalRevision *merged = &e->revisions[CP_REV_MERGED];
    const CpEvalRevision *current = &e->revisions[CP_REV_CURRENT];
    const CpRoundtripRequest request = {current->directory, merged->directory,
        NULL, NULL, NULL, false, CP_RT_MODE_ROUND_TRIP, false, false,
        NULL};
    cp_context_init(e->context);
    if (!cp_roundtrip_run(e->context, &request, &e->check->copy)) {
        e->error = e->context->error;
        return cp_eval_refuse(e, CP_STATUS_INTERNAL, "copy_failed",
            "The project cannot be copied to the preview.",
            "Examine the project with 'copperline inspect'.");
    }
    if (!cp_project_files_read(merged->directory, &merged->files,
                               &e->error)) {
        return false;
    }
    return (bool)(cp_text_is(merged->files.digest, current->files.digest)
        || cp_eval_refuse(e, CP_STATUS_INPUT, "source_changed",
            "The project changed while the command read it.",
            "Finish the save in the other program, and run the command again."));
}

/* Each source must still have the bytes that the preview is made from. */
static bool same_sources(CpEval *e)
{
    static const CpEvalRevisionId ids[] = {CP_REV_CURRENT, CP_REV_BASELINE,
                                           CP_REV_PROPOSED, CP_REV_MERGED};
    static CpProjectFiles now; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    for (size_t i = 0U; i < sizeof ids / sizeof ids[0]; ++i) {
        const CpEvalRevision *revision = &e->revisions[ids[i]];
        if (e->mode == CP_EVAL_EDIT && (ids[i] == CP_REV_BASELINE
                                        || ids[i] == CP_REV_PROPOSED)) {
            continue;
        }
        if (!cp_project_files_read(revision->directory, &now, &e->error)) {
            return false;
        }
        if (!cp_text_is(now.digest, revision->files.digest)) {
            return cp_eval_refuse(e, CP_STATUS_INPUT, "source_changed",
                "A project changed while the command read it.",
                "Finish the save in the other program, and run the command again.");
        }
    }
    return true;
}

static void hash_request(const CpEval *e, char out[CP_SHA256_CAP])
{
    static const char *const modes[] = {"edit", "regenerate", "apply"};
    static const char *const fits[] = {"", "yes", "no"};
    static const char *const decisions[] = {"", "keep", "take"};
    const CpEvalRequest *r = e->request;
    CpSha256 hash;
    cp_sha256_init(&hash);
    cp_sha256_line(&hash, modes[r->mode]);
    cp_sha256_line(&hash, r->sheet != NULL ? r->sheet : "");
    cp_sha256_line(&hash, r->reference != NULL ? r->reference : "");
    cp_sha256_line(&hash, r->value != NULL ? r->value : "");
    cp_sha256_line(&hash, fits[r->fit]);
    cp_sha256_line(&hash, r->scope_all ? "all" : "");
    for (size_t i = 0U; i < r->scope_count; ++i) {
        cp_sha256_line(&hash, r->scopes[i].file);
        cp_sha256_line(&hash, r->scopes[i].reference);
    }
    for (size_t i = 0U; i < e->choices.count; ++i) {
        cp_sha256_line(&hash, e->choices.items[i].id);
        cp_sha256_line(&hash, decisions[e->choices.items[i].decision]);
    }
    cp_sha256_final(&hash, out);
}

static bool write_stored(const void *context, CpSink *sink)
{
    return cp_eval_report(context, true, sink);
}

/* The binding is the last file, so that an incomplete preview has none. */
static bool store(CpEval *e)
{
    CpPreviewBinding *b = &e->binding;
    const char *state = e->state == CP_EVAL_READY || e->state == CP_EVAL_REVIEW
        ? cp_eval_state_name(e->state) : "blocked";
    const bool regenerate = (bool)(e->mode == CP_EVAL_REGENERATE);
    bool good = (bool)(cp_copy(b->kind, sizeof b->kind, "edit")
        && cp_copy(b->project, sizeof b->project, e->project)
        && cp_copy(b->source, sizeof b->source,
                   e->revisions[CP_REV_CURRENT].files.digest)
        && cp_copy(b->baseline, sizeof b->baseline, regenerate
                   ? e->revisions[CP_REV_BASELINE].files.digest : "")
        && cp_copy(b->proposed, sizeof b->proposed, regenerate
                   ? e->revisions[CP_REV_PROPOSED].files.digest : "")
        && cp_copy(b->output, sizeof b->output,
                   e->revisions[CP_REV_MERGED].files.digest)
        && cp_copy(b->state, sizeof b->state, state));
    hash_request(e, b->request);
    b->source_tool = e->tool;
    b->target_tool = e->tool;
    if (!good || !cp_preview_report(e->preview, write_stored, e, b->report,
                                    &e->error)
        || !cp_preview_store(e->preview, b, &e->error)) {
        return cp_eval_refuse(e, CP_STATUS_INTERNAL, "write_failed",
            "The preview cannot be written.",
            "Check the free space, and run the command again.");
    }
    cp_preview_digest(b, e->digest);
    return true;
}

static bool check_choices(CpEval *e)
{
    for (size_t i = 0U; i < e->choices.count; ++i) {
        if (!e->choices.items[i].used) {
            return cp_eval_refuse(e, CP_STATUS_INPUT, "unknown_decision",
                "A decision names an item that this change does not have. The item is different now, or it is gone.",
                "Run the command without --keep and --take, and use the identifiers of the new report.");
        }
    }
    return true;
}

static bool open_kicad(CpEval *e)
{
    const char *const projects[] = {e->request->project, e->request->baseline,
                                    e->request->proposed};
    if (!cp_check_open_kicad(e->check, projects,
                             sizeof projects / sizeof projects[0])) {
        e->error = e->check->error;
        return false;
    }
    return true;
}

static bool preview(CpEval *e)
{
    if (!open_kicad(e) || !open_revisions(e) || !make_preview(e)) {
        return false;
    }
    if ((e->mode == CP_EVAL_EDIT ? !cp_eval_edit(e) : !cp_eval_stage(e))
        || !cp_eval_merge(e)
        || !cp_preview_unlock(e->revisions[CP_REV_MERGED].directory,
                              &e->error)
        || !cp_eval_compare(e) || !check_choices(e)) {
        return false;
    }
    cp_preview_tool_set(&e->tool, &e->check->kicad.tool);
    if (!same_sources(e)) {
        return false;
    }
    cp_review_affected(e->revisions[CP_REV_CURRENT].directory,
                       e->revisions[CP_REV_MERGED].directory, cp_review_authority(),
                       &e->affected);
    cp_eval_conclude(e);
    return (bool)(e->state == CP_EVAL_NO_CHANGE || store(e));
}

/* A refused command and a change of nothing leave no directory. */
static void clean(CpEval *e, bool good)
{
    CpError error;
    if (!e->preview_made || (good && e->state != CP_EVAL_NO_CHANGE)) {
        return;
    }
    cp_error_clear(&error);
    if (!cp_preview_discard(e->preview, &error)) {
        if (e->error.status == CP_STATUS_OK) {
            e->error = error;
        } else {
            cp_error_add_directory(&e->error, e->preview);
        }
    }
    e->preview_made = false;
}

CpStatus cp_eval_run(const CpEvalRequest *request, CpContext *context,
                     CpCheck *check, CpEval *e)
{
    if (request == NULL || context == NULL || check == NULL || e == NULL
        || request->project == NULL
        || (request->mode == CP_EVAL_EDIT
            && (request->sheet == NULL || request->reference == NULL
                || (request->value == NULL
                    && request->fit == CP_FIT_UNSTATED)))
        || (request->mode == CP_EVAL_REGENERATE
            && (request->baseline == NULL || request->proposed == NULL))
        || (request->mode == CP_EVAL_APPLY && request->digest == NULL)) {
        return CP_STATUS_INTERNAL;
    }
    cp_toolchain_reuse(true);
    start(e, request, context, check);
    const bool apply = (bool)(request->mode == CP_EVAL_APPLY);
    const bool good = apply ? cp_eval_apply(e) : preview(e);
    if (!good) {
        (void)cp_eval_refuse(e, CP_STATUS_INTERNAL, "eval_failed",
            "The command stopped without a stated reason.",
            "Report this defect with the command that you used.");
    }
    if (e->check->kicad.open) {
        (void)cp_kicad_close(&e->check->kicad, &e->error);
    }
    cp_toolchain_reuse(false);
    clean(e, (bool)(good && e->error.status == CP_STATUS_OK));
    return cp_eval_summarize(e);
}
