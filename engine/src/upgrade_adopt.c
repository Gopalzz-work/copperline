#include "upgrade.h"
#include "platform/platform.h"
#include "review_sign.h"
#include "text.h"

/* The adoption of one exact preview. Each member of the binding is computed
 * again from the files and the installations before a new directory appears. */

#define STAGE_SUFFIX ".copperline-adopt"

static const char again[] =
    "Run 'copperline upgrade' again, look at the new preview and use its digest.";

static bool stale(CpUpgrade *u, const char *reason, const char *message) // NOLINT(bugprone-easily-swappable-parameters)
{
    return cp_upgrade_refuse(u, CP_STATUS_SCOPE, reason, message, again);
}

static bool load(CpUpgrade *u)
{
    char path[CP_PATH_CAP];
    const char *preview = u->request->preview;
    if (preview == NULL) {
        if (!cp_upgrade_sibling(u, CP_UPGRADE_DIR_SUFFIX, path)) {
            return cp_upgrade_refuse(u, CP_STATUS_INPUT, "limit_exceeded",
                "The path of the preview is too long.", "Use a shorter path.");
        }
        preview = path;
    }
    /* The preview directory itself must not be a link. */
    if (cp_platform_entry_kind(preview) != CP_ENTRY_DIR
        || !cp_platform_canonical(u->preview, preview)) {
        return cp_upgrade_refuse(u, CP_STATUS_INPUT, "missing_preview",
            "The project has no preview of an upgrade.",
            "Run 'copperline upgrade <project>' first.");
    }
    if (!cp_preview_load(u->preview, &u->binding, &u->error)) {
        return false;
    }
    cp_preview_digest(&u->binding, u->digest);
    return true;
}

/* The person confirmed this digest, and no other one. */
static bool check_confirmation(CpUpgrade *u)
{
    const CpPreviewBinding *b = &u->binding;
    if (!cp_text_is(u->digest, u->request->digest)) {
        return stale(u, "digest_mismatch",
            "The digest is not that of the preview, so this preview was not confirmed.");
    }
    if (!cp_text_is(b->kind, "upgrade")
        || !cp_text_is(b->project, u->project)) {
        return stale(u, "other_preview",
            "The preview is not an upgrade of this project.");
    }
    (void)cp_copy(u->state, sizeof u->state, b->state);
    if (cp_text_is(b->state, "ready_for_confirmation")) {
        return true;
    }
    if (!cp_text_is(b->state, "needs_review")) {
        return cp_upgrade_refuse(u, CP_STATUS_GATE, "upgrade_blocked",
            "The comparison is not complete, or it found a change of the design. This preview cannot be adopted.",
            "Read report.json in the preview, correct the cause and make a new preview.");
    }
    return (bool)(u->request->reviewed
        || cp_upgrade_refuse(u, CP_STATUS_GATE, "review_not_confirmed",
            "The preview has differences that a person must look at.",
            "Look at the differences in report.json. If they are correct, run the command again with --reviewed."));
}

static bool check_source(CpUpgrade *u)
{
    if (!cp_project_files_read(u->directory, &u->files, &u->error)
        || !cp_upgrade_check_lock(u, &u->files) || !cp_upgrade_is_settled(u)) {
        return false;
    }
    return (bool)(cp_text_is(u->files.digest, u->binding.source)
        || stale(u, "stale_preview",
                 "The project changed after the preview."));
}

static bool member_is(const CpUpgrade *u, const char *name, const char *digest) // NOLINT(bugprone-easily-swappable-parameters)
{
    char path[CP_PATH_CAP];
    char found[CP_SHA256_CAP];
    if (!cp_path_join(path, u->preview, name)) {
        return false;
    }
    if (digest[0] == '\0') {
        return (bool)(cp_platform_entry_kind(path) == CP_ENTRY_NONE);
    }
    return (bool)(cp_project_file_hash(u->preview, path, found)
                  && cp_text_is(found, digest));
}

/* The digest of the request also has the kind of the evidence and the reviews.
 * The person confirmed the digest of this binding, so only a review, its history
 * or its inputs can be different. */
static bool check_request(CpUpgrade *u)
{
    const CpPreviewBinding *b = &u->binding;
    for (unsigned kind = 0U; kind <= (unsigned)CP_EVIDENCE_STORED; ++kind) {
        char request[CP_SHA256_CAP];
        u->evidence = (CpEvidenceKind)kind;
        cp_upgrade_request_digest(&b->target_tool, u->evidence,
                                  u->affected.digest, request);
        if (cp_text_is(request, b->request)
            && (kind == 0U) == (b->baseline[0] == '\0')) {
            return true;
        }
    }
    return stale(u, "stale_preview",
        "A review of the project, a decision or a file of the review changed after the preview.");
}

static bool check_preview(CpUpgrade *u)
{
    char path[CP_PATH_CAP];
    const CpPreviewBinding *b = &u->binding;
    CpError ignored;
    cp_error_clear(&ignored);
    if (!cp_path_join(path, u->preview, CP_PREVIEW_PROJECT)
        || cp_platform_entry_kind(path) != CP_ENTRY_DIR
        || !cp_project_files_read(path, &u->staged, &ignored)
        || !cp_text_is(u->staged.digest, b->output)) {
        return stale(u, "preview_changed",
            "A file of the staged project is not that of the preview.");
    }
    if (u->staged.lock[0] != '\0') {
        return cp_upgrade_refuse(u, CP_STATUS_INPUT, "preview_open",
            "A KiCad editor has the project of the preview open.",
            "Close it without saving. If KiCad is not open, delete the lock file in the preview. Then run the command again.");
    }
    if (!member_is(u, CP_PREVIEW_REPORT, b->report)) {
        return stale(u, "preview_changed",
            "The report is not that of the preview.");
    }
    if (!member_is(u, CP_UPGRADE_EVIDENCE, b->baseline)) {
        return stale(u, "preview_changed",
            "The evidence is not that of the preview.");
    }
    cp_review_affected(u->directory, path, cp_review_authority(), &u->affected);
    return check_request(u);
}

static bool tool_changed(CpUpgrade *u, const CpPreviewTool *tool, bool other)
{
    char message[CP_ERROR_CAP];
    CpText text;
    cp_text_init(&text, message, sizeof message);
    cp_text_add(&text, "KiCad ");
    cp_text_add(&text, tool->version);
    cp_text_add(&text, " (commit ");
    cp_text_add(&text, tool->commit);
    cp_text_add(&text, other ? ") has other libraries than at the preview."
                             : ") of the preview is not installed.");
    return stale(u, "toolchain_changed", message);
}

/* The recorded KiCad made the evidence of the preview only if it was installed.
 * Then it must still be here. Else the preview already said that it is not. */
static bool check_tools(CpUpgrade *u)
{
    const CpPreviewTool *source = &u->binding.source_tool;
    const CpPreviewTool *target = &u->binding.target_tool;
    u->source_tool = *source;
    u->target_tool = *target;
    if (!cp_upgrade_find_tools(u, u->directory)) {
        return false;
    }
    u->target_index = cp_upgrade_find_tool(u, target);
    u->source_index = cp_upgrade_find_tool(u, source);
    if (u->target_index == u->tools.candidate_count) {
        return tool_changed(u, target, cp_upgrade_has_build(u, target));
    }
    return (bool)(u->evidence != CP_EVIDENCE_MADE
        || u->source_index < u->tools.candidate_count
        || tool_changed(u, source, cp_upgrade_has_build(u, source)));
}

/* Output */

/* "amp" becomes "amp-kicad-10.0.9", and that becomes "amp-kicad-10.0.10". */
static bool default_output(const CpUpgrade *u, char out[CP_PATH_CAP])
{
    static const char word[] = "-kicad-";
    const size_t length = sizeof word - 1U;
    size_t end = 0U;
    size_t at = 0U;
    if (!cp_copy(out, CP_PATH_CAP, u->directory)) {
        return false;
    }
    while (out[end] != '\0') {
        end++;
    }
    at = end;
    while (at > 0U && ((out[at - 1U] >= '0' && out[at - 1U] <= '9')
                       || out[at - 1U] == '.')) {
        at--;
    }
    if (at > length && at < end) {
        size_t same = 0U;
        while (same < length && out[at - length + same] == word[same]) {
            same++;
        }
        end = same == length ? at - length : end;
    }
    out[end] = '\0';
    return (bool)(cp_append(out, CP_PATH_CAP, word)
                  && cp_append(out, CP_PATH_CAP,
                               u->binding.target_tool.version));
}

static bool find_output(CpUpgrade *u)
{
    char path[CP_PATH_CAP];
    const char *wanted = u->request->output;
    if (wanted == NULL && default_output(u, path)) {
        wanted = path;
    }
    if (wanted == NULL) {
        return cp_upgrade_refuse(u, CP_STATUS_INPUT, "limit_exceeded",
            "The path of the upgraded copy is too long.",
            "Give a shorter path with --output.");
    }
    if (!cp_upgrade_new_path(u, wanted, path)) {
        return false;
    }
    if (cp_platform_entry_kind(path) != CP_ENTRY_NONE) {
        return cp_upgrade_refuse(u, CP_STATUS_INPUT, "destination_exists",
            "The directory of the upgraded copy already exists. Copperline never replaces it.",
            "Give a new directory with --output.");
    }
    if (cp_platform_is_within(u->preview, path)) {
        return cp_upgrade_refuse(u, CP_STATUS_INPUT, "invalid_destination",
            "The upgraded copy must be outside the preview.",
            "Give a new directory next to the project with --output.");
    }
    if (!cp_upgrade_relative(path, u->directory, u->record.source_directory)) {
        return cp_upgrade_refuse(u, CP_STATUS_INPUT, "invalid_destination",
            "There is no relative path from the upgraded copy to the original project.",
            "Give a new directory next to the project with --output.");
    }
    return cp_copy(u->output, sizeof u->output, path);
}

static void fill_record(CpUpgrade *u)
{
    CpUpgradeRecord *r = &u->record;
    const CpPreviewBinding *b = &u->binding;
    (void)cp_copy(r->project, sizeof r->project, u->project);
    (void)cp_copy(r->preview, sizeof r->preview, u->digest);
    (void)cp_copy(r->source_digest, sizeof r->source_digest, b->source);
    cp_upgrade_digest_without(&u->staged, CP_UPGRADE_RECORD,
                              r->target_digest);
    r->source_tool = b->source_tool;
    r->target_tool = b->target_tool;
}

/* Copy the staged project with the checks of a round trip. */
static bool copy_stage(CpUpgrade *u, const char *stage)
{
    char project[CP_PATH_CAP];
    char from[CP_PATH_CAP];
    const bool good = (bool)(cp_path_join(project, u->preview,
                                          CP_PREVIEW_PROJECT)
        && cp_path_join(from, project, u->project)
        && cp_append(from, sizeof from, ".kicad_pro"));
    CpRoundtripRequest request = {from, stage, NULL, NULL, NULL, false,
                                  CP_RT_MODE_ROUND_TRIP, false, false, NULL};
    if (!good) {
        return false;
    }
    cp_context_init(u->context);
    cp_roundtrip_result_init(&u->copy);
    cp_toolchain_pin(u->tools.candidates[u->target_index].path);
    const bool copied = cp_roundtrip_run(u->context, &request, &u->copy);
    cp_toolchain_pin(NULL);
    if (!copied) {
        u->error = u->context->error;
    }
    return copied;
}

/* The copy must be the staged files and the new record. Local files of the KiCad
 * window and backups can also be there, because they are no part of a design. */
static bool complete_stage(CpUpgrade *u, const char *stage)
{
    char path[CP_PATH_CAP];
    char digest[CP_SHA256_CAP];
    if (!cp_path_join(path, stage, CP_UPGRADE_RECORD)
        || (cp_platform_entry_kind(path) == CP_ENTRY_FILE
            && !cp_platform_unlink(path))
        || !cp_upgrade_record_write(u, stage)
        || !cp_project_files_read(stage, &u->staged, &u->error)) {
        return false;
    }
    cp_upgrade_digest_without(&u->staged, CP_UPGRADE_RECORD, digest);
    return (bool)((cp_text_is(digest, u->record.target_digest)
                   && cp_project_files_find(&u->staged, CP_UPGRADE_RECORD)
                       < u->staged.count)
        || stale(u, "preview_changed",
                 "The copy is not equal to the staged project."));
}

/* The original and the rename are the last two things. A change of the original
 * during the copy also stops the adoption. */
static bool publish(CpUpgrade *u, const char *stage, // NOLINT(bugprone-easily-swappable-parameters)
                    const CpDirIdentity *owned)
{
    char parent_path[CP_PATH_CAP];
    char stage_name[CP_NAME_CAP];
    char name[CP_NAME_CAP];
    CpDirRef parent;
    CpDirRef root;
    if (!check_source(u)) {
        return false;
    }
    cp_platform_dir_init(&parent);
    cp_platform_dir_init(&root);
    const bool good = (bool)(cp_path_basename(stage_name, stage)
            == CP_PATH_NAME_OK
        && cp_path_split_parent(parent_path, name, u->output)
        && cp_platform_dir_open(&parent, parent_path)
        && cp_platform_dir_open_at(&parent, stage_name, &root)
        && cp_platform_publish(&parent, stage_name, &root, owned, name));
    (void)cp_platform_dir_close(&root);
    (void)cp_platform_dir_close(&parent);
    return (bool)(good
        || cp_upgrade_refuse(u, CP_STATUS_INTERNAL, "write_failed",
            "The upgraded copy cannot get its final name.",
            "Check that no other program uses the directory, and run the command again."));
}

static bool write_output(CpUpgrade *u)
{
    char stage[CP_PATH_CAP];
    CpDirIdentity owned;
    if (!cp_copy(stage, sizeof stage, u->output)
        || !cp_append(stage, sizeof stage, STAGE_SUFFIX)
        || cp_platform_entry_kind(stage) != CP_ENTRY_NONE) {
        return cp_upgrade_refuse(u, CP_STATUS_INPUT, "staging_exists",
            "A stopped adoption left a directory with the end " STAGE_SUFFIX ".",
            "Delete this directory and run the command again.");
    }
    if (!copy_stage(u, stage)
        || !cp_platform_dir_identity(stage, &owned)) {
        return cp_upgrade_refuse(u, CP_STATUS_INTERNAL, "copy_failed",
            "The upgraded copy cannot be made.",
            "Check the free space and run the command again.");
    }
    CP_UPGRADE_STOP("adopting");
    fill_record(u);
    if (complete_stage(u, stage) && publish(u, stage, &owned)) {
        return true;
    }
    if (!cp_platform_remove_owned_tree(stage, &owned)) {
        cp_error_cleanup(&u->error, "internal",
            "The incomplete upgraded copy cannot be removed.", stage,
            " The project is unchanged.");
        return false;
    }
    return cp_upgrade_refuse(u, CP_STATUS_INTERNAL, "copy_failed",
        "The upgraded copy cannot be made.",
        "Check the free space and run the command again.");
}

bool cp_upgrade_adopt(CpUpgrade *u)
{
    if (!load(u) || !check_confirmation(u) || !check_source(u)
        || !check_preview(u) || !check_tools(u) || !find_output(u)
        || !write_output(u)) {
        u->output[0] = '\0';
        return false;
    }
    return cp_copy(u->state, sizeof u->state, "adopted");
}
