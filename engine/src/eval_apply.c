#include "eval.h"
#include "preview_files.h"
#include "text.h"

/* Apply the files of a confirmed preview. The project, the staged project, the
 * report and the tool are read again and compared with the binding. The
 * baseline, the proposal, the request and the state are only covered by the
 * digest: their result is in the staged project. */

static bool find_preview(CpEval *e)
{
    const CpPreviewPlace place = {e->revisions[CP_REV_CURRENT].directory,
                                  e->request->preview, CP_EVAL_SUFFIX};
    if (!cp_preview_path(&place, e->preview, &e->error)) {
        return false;
    }
    if (cp_platform_entry_kind(e->preview) != CP_ENTRY_DIR) {
        return cp_eval_refuse(e, CP_STATUS_INPUT, "missing_preview",
            "There is no preview at this place.",
            "Make a preview, or name its directory with --preview.");
    }
    return cp_preview_load(e->preview, &e->binding, &e->error);
}

static bool check_digest(CpEval *e)
{
    const CpPreviewBinding *b = &e->binding;
    cp_preview_digest(b, e->digest);
    if (!cp_text_is(e->digest, e->request->digest)) {
        return cp_eval_refuse(e, CP_STATUS_SCOPE, "digest_mismatch",
            "The digest is not that of this preview.",
            "Review the report of the preview, and use the digest of that report.");
    }
    if (!cp_text_is(b->kind, "edit") || !cp_text_is(b->project, e->project)) {
        return cp_eval_refuse(e, CP_STATUS_SCOPE, "other_preview",
            "The preview is not a design change of this project.",
            "Name the directory of the correct preview with --preview.");
    }
    if (!cp_text_is(b->state, "ready_for_confirmation")
        && !cp_text_is(b->state, "needs_review")) {
        return cp_eval_refuse(e, CP_STATUS_GATE, "preview_blocked",
            "This preview has an open decision or a blocking difference, so it cannot be applied.",
            "Read report.json of the preview, decide each item, and make a new preview.");
    }
    return true;
}

static bool check_content(CpEval *e)
{
    CpEvalRevision *merged = &e->revisions[CP_REV_MERGED];
    char report[CP_SHA256_CAP];
    char path[CP_PATH_CAP];
    if (!cp_path_join(merged->directory, e->preview, CP_PREVIEW_PROJECT)
        || !cp_path_join(path, e->preview, CP_PREVIEW_REPORT)
        || cp_platform_entry_kind(merged->directory) != CP_ENTRY_DIR
        || cp_platform_entry_kind(path) != CP_ENTRY_FILE
        || !cp_project_files_read(merged->directory, &merged->files,
                                  &e->error)
        || !cp_project_file_hash(e->preview, path, report)
        || !cp_text_is(merged->files.digest, e->binding.output)
        || !cp_text_is(report, e->binding.report)) {
        /* A link in the preview is also a change of it. */
        cp_error_clear(&e->error);
        return cp_eval_refuse(e, CP_STATUS_SCOPE, "preview_changed",
            "The files of the preview are not those that Copperline wrote.",
            "Make a new preview. To keep a change that you made in the preview, make it in the project.");
    }
    return true;
}

static bool check_source(CpEval *e)
{
    const CpProjectFiles *now = &e->revisions[CP_REV_CURRENT].files;
    if (!cp_text_is(now->digest, e->binding.source)) {
        return cp_text_is(now->digest, e->binding.output)
            ? cp_eval_refuse(e, CP_STATUS_SCOPE, "already_applied",
                "The project already has the files of this preview.",
                "Make a new preview for the next change.")
            : cp_eval_refuse(e, CP_STATUS_SCOPE, "stale_preview",
                "The project changed after the preview. Nothing was applied.",
                "Make a new preview from the current files, and review it.");
    }
    if (now->lock[0] != '\0') {
        return cp_eval_refuse(e, CP_STATUS_INPUT, "project_open",
            "KiCad has the project open. Its next save would replace the change.",
            "Close the project in KiCad. If KiCad is not open, remove the lock file that open_file names.");
    }
    return true;
}

static bool check_tool(CpEval *e)
{
    CpToolchain *t = &e->context->toolchain;
    if (!cp_toolchain_resolve(t, e->revisions[CP_REV_CURRENT].directory,
                              &e->error)) {
        return false;
    }
    if (t->selected_index < 0
        || (size_t)t->selected_index >= t->candidate_count) {
        return cp_eval_refuse(e, CP_STATUS_ENV, "no_toolchain",
            "No KiCad is available for this project.",
            "Install the KiCad that the preview used.");
    }
    cp_preview_tool_set(&e->tool, &t->candidates[t->selected_index]);
    return (bool)(cp_preview_tool_equal(&e->tool, &e->binding.target_tool)
        || cp_eval_refuse(e, CP_STATUS_SCOPE, "toolchain_changed",
            "The selected KiCad or its libraries are not those of the preview.",
            "Make a new preview with the current KiCad."));
}

/* The project must now have exactly the files of the preview. */
static bool check_result(CpEval *e)
{
    static CpProjectFiles now; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    if (!cp_project_files_read(e->revisions[CP_REV_CURRENT].directory, &now,
                               &e->error)) {
        return false;
    }
    return (bool)(cp_text_is(now.digest, e->binding.output)
        || cp_eval_refuse(e, CP_STATUS_INTERNAL, "apply_not_verified",
            "The change is in the project, but another program changed a file at the same time.",
            "Compare the project with the preview. Run 'copperline tx <project>' to restore the checkpoint."));
}

bool cp_eval_apply(CpEval *e)
{
    if (e == NULL) {
        return false;
    }
    const CpEvalRevision *current = &e->revisions[CP_REV_CURRENT];
    const CpEvalRevision *merged = &e->revisions[CP_REV_MERGED];
    if (!cp_eval_open(e, CP_REV_CURRENT, e->request->project)
        || !cp_eval_is_settled(e) || !find_preview(e) || !check_digest(e)
        || !check_content(e) || !check_source(e) || !check_tool(e)
        || !cp_tx_plan(&current->files, &merged->files, &e->plan,
                       &e->error)) {
        return false;
    }
    if (!cp_copy(e->plan.kind, sizeof e->plan.kind, "edit")
        || !cp_copy(e->plan.preview, sizeof e->plan.preview, e->digest)
        || !cp_tx_apply(current->directory, merged->directory, &e->plan,
                        e->checkpoint, &e->error)) {
        return false;
    }
    e->state = CP_EVAL_APPLIED;
    return check_result(e);
}
