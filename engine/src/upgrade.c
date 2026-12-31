#include "upgrade.h"
#include "library_guard.h"
#include "platform/platform.h"
#include "preview_files.h"
#include "project_tx.h"
#include "review_sign.h"
#include "text.h"
#ifdef COPPERLINE_TEST_FAULTS
#include <stdlib.h>
#endif

/* The preview: a staged copy for the new KiCad, the evidence of the old KiCad
 * and the comparison of the two. The binding is the last file, so a stopped
 * command never leaves a directory that can be adopted. */

static const char stored_suffix[] = ".copperline-evidence.json";

#ifdef COPPERLINE_TEST_FAULTS
/* COPPERLINE_TEST_UPGRADE_LOSE has the path of a file to remove. A preview without
 * its first file cannot be removed. */
void cp_upgrade_test_stop(const char *step)
{
    char wanted[32];
    char lost[CP_PATH_CAP];
    if (cp_platform_env_get("COPPERLINE_TEST_UPGRADE_LOSE", lost, sizeof lost)
        == CP_ENV_OK) {
        (void)cp_platform_unlink(lost);
    }
    if (cp_platform_env_get("COPPERLINE_TEST_UPGRADE_STOP", wanted,
                            sizeof wanted) == CP_ENV_OK
        && cp_text_is(wanted, step)) {
        _Exit(9);
    }
}
#endif

bool cp_upgrade_refuse(CpUpgrade *u, CpStatus status, const char *reason, // NOLINT(bugprone-easily-swappable-parameters)
                       const char *message, const char *recovery)
{
    static const char *const categories[] = {"internal", "internal",
        "invalid_input", "gate", "scope", "tool", "timeout", "environment"};
    if (u->error.status == CP_STATUS_OK) {
        cp_error_set(&u->error, status, categories[status], reason, message,
                     recovery);
    }
    return false;
}

static bool io_failed(CpUpgrade *u, const char *message)
{
    return cp_upgrade_refuse(u, CP_STATUS_INTERNAL, "write_failed", message,
        "Check the free space and the permissions of the directory, and run the command again.");
}

/* Paths and files */

bool cp_upgrade_locate(CpUpgrade *u, const char *project)
{
    CpContext *context = u->context;
    cp_context_init(context);
    if (!cp_project_locate(context, project, &u->error)
        || !cp_check_temporary(context->root_dir, &u->error)
        || !cp_project_load_profile(context, &u->error)
        || !cp_copy(u->directory, sizeof u->directory, context->root_dir)
        || !cp_copy(u->project, sizeof u->project, context->project_name)) {
        return cp_upgrade_refuse(u, CP_STATUS_INPUT, "limit_exceeded",
            "The path of the project is too long.", "Use a shorter path.");
    }
    u->recorded = context->toolchain.recorded;
    if (u->recorded.present) {
        CpPreviewTool *tool = &u->source_tool;
        (void)cp_copy(tool->version, sizeof tool->version,
                      u->recorded.build_version);
        (void)cp_copy(tool->commit, sizeof tool->commit,
                      u->recorded.build_commit);
        (void)cp_copy(tool->symbols, sizeof tool->symbols,
                      u->recorded.symbols_fingerprint);
        (void)cp_copy(tool->footprints, sizeof tool->footprints,
                      u->recorded.footprints_fingerprint);
    }
    return true;
}

bool cp_upgrade_check_lock(CpUpgrade *u, const CpProjectFiles *files)
{
    char message[CP_ERROR_CAP];
    CpText text;
    if (files->lock[0] == '\0') {
        return true;
    }
    cp_text_init(&text, message, sizeof message);
    cp_text_add(&text, "A KiCad editor has the project open: ");
    cp_text_add(&text, files->lock);
    if (text.failed) {
        (void)cp_copy(message, sizeof message,
                      "A KiCad editor has the project open.");
    }
    return cp_upgrade_refuse(u, CP_STATUS_INPUT, "project_open", message,
        "Save the project and close KiCad. If KiCad is not open, delete the lock file.");
}

/* An open change leaves a mix of two revisions. */
bool cp_upgrade_is_settled(CpUpgrade *u)
{
    return cp_tx_is_settled(u->directory, &u->error);
}

bool cp_upgrade_sibling(const CpUpgrade *u, const char *suffix,
                        char out[CP_PATH_CAP])
{
    return (bool)(cp_copy(out, CP_PATH_CAP, u->directory)
                  && cp_append(out, CP_PATH_CAP, suffix));
}

bool cp_upgrade_new_path(CpUpgrade *u, const char *path, char out[CP_PATH_CAP])
{
    char parent[CP_PATH_CAP];
    char canonical[CP_PATH_CAP];
    char name[CP_NAME_CAP];
    char local[CP_PATH_CAP] = "./";
    if (!cp_path_split_parent(parent, name, path)
        && !(cp_append(local, sizeof local, path)
             && cp_path_split_parent(parent, name, local))) {
        return cp_upgrade_refuse(u, CP_STATUS_INPUT, "invalid_destination",
            "The new directory has no valid name.",
            "Give the path of a new directory in an existing directory.");
    }
    if (!cp_platform_canonical(canonical, parent)
        || !cp_path_join(out, canonical, name)) {
        return cp_upgrade_refuse(u, CP_STATUS_INPUT, "invalid_destination",
            "The directory for the new directory does not exist.",
            "Give the path of a new directory in an existing directory.");
    }
    if (!cp_toolchain_is_complete(&u->tools, &u->error)) {
        return false;
    }
    if (cp_guard_is_inside(u->directory, canonical)
        || cp_platform_is_within(out, u->directory)
        || cp_guard_in_libraries(&u->tools, canonical)) {
        return cp_upgrade_refuse(u, CP_STATUS_INPUT, "invalid_destination",
            "The new directory must be outside the project and outside the KiCad libraries.",
            "Give the path of a new directory next to the project.");
    }
    return true;
}

bool cp_upgrade_write_file(CpUpgrade *u, const char *directory,
                           const char *name, // NOLINT(bugprone-easily-swappable-parameters)
                           const char *text, size_t length)
{
    char path[CP_PATH_CAP];
    CpPlatformFile file = {-1, NULL, false, {0}};
    if (!cp_path_join(path, directory, name)
        || cp_platform_file_create(&file, directory, path) != CP_FILE_OK) {
        return io_failed(u, "A file of the upgrade cannot be made.");
    }
    const CpFileResult wrote = cp_platform_file_write(&file, text, length);
    if (!cp_platform_file_close(&file) || wrote != CP_FILE_OK) {
        return io_failed(u, "A file of the upgrade cannot be written.");
    }
    return true;
}

void cp_upgrade_request_digest(const CpPreviewTool *target,
                               CpEvidenceKind evidence, const char *reviews,
                               char out[CP_SHA256_CAP])
{
    static const char *const kinds[] = {"no evidence", "recorded toolchain",
                                        "given evidence", "stored evidence"};
    CpSha256 hash;
    cp_sha256_init(&hash);
    cp_sha256_line(&hash, "upgrade");
    cp_sha256_line(&hash, target->version);
    cp_sha256_line(&hash, target->commit);
    cp_sha256_line(&hash, kinds[evidence]);
    cp_sha256_line(&hash, reviews);
    cp_sha256_final(&hash, out);
}

/* The directory of the preview. It must also be outside each library. */
static bool make_directory(CpUpgrade *u)
{
    char path[CP_PATH_CAP];
    const CpPreviewPlace place = {u->directory, u->request->preview,
                                  CP_UPGRADE_DIR_SUFFIX};
    const bool named = (bool)(u->request->preview != NULL);
    if (!named && !cp_upgrade_sibling(u, CP_UPGRADE_DIR_SUFFIX, path)) {
        return cp_upgrade_refuse(u, CP_STATUS_INPUT, "limit_exceeded",
            "The path of the preview is too long.",
            "Give a shorter path with --preview.");
    }
    return (bool)(cp_upgrade_new_path(u, named ? u->request->preview : path,
                                      u->preview)
                  && cp_preview_create(&place, u->preview, &u->error));
}

/* Evidence of the source */

static bool copy_evidence(CpUpgrade *u, const char *file, CpEvidenceKind kind)
{
    char path[CP_PATH_CAP];
    size_t length = 0U;
    char *text = u->check->text;
    if (!cp_platform_canonical(path, file)
        || cp_project_read_bounded(NULL, path, text,
                                   (size_t)CP_EXPECT_MAX_BYTES, &length)
            != CP_READ_OK) {
        return cp_upgrade_refuse(u, CP_STATUS_INPUT, "unreadable_evidence",
            "The evidence file cannot be read.",
            "Use a file of 'copperline generate expectation --project'.");
    }
    u->evidence = kind;
    return cp_upgrade_write_file(u, u->preview, CP_UPGRADE_EVIDENCE, text,
                                 length);
}

/* The recorded KiCad reads a private copy of the project: the netlist, the
 * electrical rules and the drawing. */
bool cp_upgrade_read_recorded(CpUpgrade *u, const char *directory)
{
    const CpCheckRequest request = {CP_CHECK_BASELINE, directory, NULL, NULL,
                                    NULL, false};
    cp_toolchain_pin(u->tools.candidates[u->source_index].path);
    const CpStatus status = cp_check_baseline(&request, u->context, u->check);
    cp_toolchain_pin(NULL);
    if (status == CP_STATUS_OK) {
        return true;
    }
    u->error = u->check->error;
    return cp_upgrade_refuse(u, CP_STATUS_INTERNAL, "evidence_failed",
        "The recorded KiCad cannot read the project.",
        "Open the project with its own KiCad and correct it.");
}

static bool make_evidence(CpUpgrade *u)
{
    CpCheck *c = u->check;
    size_t length = 0U;
    if (!cp_upgrade_read_recorded(u, u->directory)) {
        return false;
    }
    if (!cp_expect_write(&c->sides[0].snapshot, &c->expectation,
                         &c->expect_work, c->text, sizeof c->text, &length)) {
        return cp_upgrade_refuse(u, CP_STATUS_INPUT, "limit_exceeded",
            "The evidence of the project is too large.",
            "Divide the project.");
    }
    u->evidence = CP_EVIDENCE_MADE;
    return cp_upgrade_write_file(u, u->preview, CP_UPGRADE_EVIDENCE, c->text,
                                 length);
}

static bool find_evidence(CpUpgrade *u)
{
    char stored[CP_PATH_CAP];
    if (u->request->evidence != NULL) {
        return copy_evidence(u, u->request->evidence, CP_EVIDENCE_GIVEN);
    }
    if (!u->recorded.present || u->conversion
        || cp_preview_tool_equal(&u->source_tool, &u->target_tool)) {
        return true;
    }
    if (u->source_index < u->tools.candidate_count) {
        return make_evidence(u);
    }
    return cp_upgrade_sibling(u, stored_suffix, stored)
        && cp_platform_path_kind(stored) == CP_FS_FILE
        ? copy_evidence(u, stored, CP_EVIDENCE_STORED) : true;
}

/* The staged project */

static bool copy_with(CpUpgrade *u, const char *from, const char *to, // NOLINT(bugprone-easily-swappable-parameters)
                      CpRoundtripMode mode)
{
    CpRoundtripRequest request = {from, to, NULL, NULL, NULL, false, mode,
                                  false, true, NULL};
    cp_context_init(u->context);
    cp_roundtrip_result_init(&u->copy);
    if (!cp_roundtrip_run(u->context, &request, &u->copy)) {
        u->error = u->context->error;
        return cp_upgrade_refuse(u, CP_STATUS_INTERNAL, "copy_failed",
            "The staged copy of the project cannot be made.",
            "Report this defect with the command that you used.");
    }
    return true;
}

static bool project_file_in(const CpUpgrade *u, const char *directory,
                            char out[CP_PATH_CAP])
{
    return (bool)(cp_path_join(out, directory, u->project)
                  && cp_append(out, CP_PATH_CAP, ".kicad_pro"));
}

static bool remove_directory(const char *path)
{
    CpDirIdentity identity;
    return (bool)(cp_platform_dir_identity(path, &identity)
                  && cp_platform_remove_owned_tree(path, &identity));
}

static bool stage_project(CpUpgrade *u)
{
    char source[CP_PATH_CAP];
    char target[CP_PATH_CAP];
    char converted[CP_PATH_CAP];
    bool good = (bool)(project_file_in(u, u->directory, source)
        && cp_path_join(target, u->preview, CP_PREVIEW_PROJECT)
        && cp_path_join(converted, u->preview, "converted"));
    if (good && u->conversion) {
        good = (bool)(copy_with(u, source, converted, CP_RT_MODE_CONVERT)
                      && project_file_in(u, converted, source));
        CP_UPGRADE_STOP("converted");
    }
    good = (bool)(good
                  && copy_with(u, source, target, CP_RT_MODE_TOOLCHAIN_ONLY));
    if (good && u->conversion && !remove_directory(converted)) {
        return io_failed(u, "A temporary copy cannot be removed.");
    }
    return (bool)((good && cp_project_files_read(target, &u->staged,
                                                 &u->error))
                  || cp_upgrade_refuse(u, CP_STATUS_INPUT, "limit_exceeded",
                         "A path of the preview is too long.",
                         "Give a shorter path with --preview."));
}

/* The comparison */

/* The copy is the first one with a record of its KiCad. No result of an earlier
 * KiCad can exist, so a person must accept that. */
static bool is_first_record(const CpUpgrade *u)
{
    const CpCheck *c = u->check;
    return (bool)(!u->recorded.present && !u->conversion
                  && u->evidence == CP_EVIDENCE_NONE
                  && c->verdict == CP_VERDICT_INSPECTION
                  && !c->sides[0].older && c->resave.blocking == 0U
                  && c->comparison.blocking == 0U);
}

/* The board */

/* KiCad examines the board of the project with both builds. Another board has no
 * project file, so KiCad does not know its rules. */
static bool prove_board(CpUpgrade *u)
{
    char source[CP_PATH_CAP];
    char staged[CP_PATH_CAP];
    char target[CP_PATH_CAP];
    char name[CP_NAME_CAP];
    if (u->request->board == NULL
        || !cp_copy(name, sizeof name, u->project)
        || !cp_append(name, sizeof name, ".kicad_pcb")
        || cp_project_files_find(&u->files, name) == u->files.count) {
        return true;
    }
    if (!cp_path_join(source, u->directory, name)
        || !cp_path_join(staged, u->preview, CP_PREVIEW_PROJECT)
        || !cp_path_join(target, staged, name)) {
        return io_failed(u, "A path of the preview is too long.");
    }
    const CpUpgradeBoardJob job = {source, target,
        u->recorded.present && u->source_index < u->tools.candidate_count
            ? u->tools.candidates[u->source_index].path : NULL,
        u->tools.candidates[u->target_index].path};
    (void)cp_copy(u->board_name, sizeof u->board_name, name);
    u->request->board(&job, &u->board);
    return true;
}

/* The new KiCad must examine the board with its rules, also if a person must
 * look at the schematic. Without a verdict of the old KiCad, a board that
 * Copperline itself refuses is no failure of the new one. */
static bool board_stops(const CpUpgradeBoard *b)
{
    const bool refused = (bool)(b->error.status == CP_STATUS_INPUT
                                || b->error.status == CP_STATUS_SCOPE);
    return (bool)(b->rules_lost
                  || (b->after == NULL && (b->before != NULL || !refused)));
}

/* A person must look at each difference of the board. */
static const char *board_state(const CpUpgrade *u, const char *state)
{
    const CpUpgradeBoard *b = &u->board;
    if (u->board_name[0] == '\0') {
        return state;
    }
    if (board_stops(b)) {
        return "blocked";
    }
    const bool same = (bool)(b->compared && b->complete && b->problems == 0U
        && b->states.count == 0U && b->changed + b->added + b->resolved + b->unknown == 0U);
    return same || !cp_text_is(state, "ready_for_confirmation")
        ? state : "needs_review";
}

/* Only a complete check with an accepted source and a known result permits an
 * adoption. Each other result blocks it, also one that is new to this code. */
static const char *adoption_state(const CpUpgrade *u, CpStatus status)
{
    const CpCheck *c = u->check;
    const bool first = is_first_record(u);
    const bool wanted = u->evidence == CP_EVIDENCE_NONE
        ? (bool)(c->basis == CP_SOURCE_RECORDED || first)
        : (bool)(c->basis == CP_SOURCE_EVIDENCE);
    if (!c->complete || !wanted || c->error.status != CP_STATUS_OK
        || c->comparison.blocking > 0U) {
        return "blocked";
    }
    if (c->verdict == CP_VERDICT_PASS && status == CP_STATUS_OK
        && c->comparison.review == 0U) {
        return "ready_for_confirmation";
    }
    return (c->verdict == CP_VERDICT_REVIEW || first)
        && status == CP_STATUS_GATE
        ? "needs_review" : "blocked";
}

static bool compare(CpUpgrade *u)
{
    CpCheck *c = u->check;
    char target[CP_PATH_CAP];
    char evidence[CP_PATH_CAP];
    if (!cp_path_join(target, u->preview, CP_PREVIEW_PROJECT)
        || !cp_path_join(evidence, u->preview, CP_UPGRADE_EVIDENCE)) {
        return io_failed(u, "A path of the preview is too long.");
    }
    const CpCheckRequest request = {CP_CHECK_UPGRADE, u->directory, target,
        u->evidence == CP_EVIDENCE_NONE ? NULL : evidence, NULL,
        (bool)(u->board_name[0] != '\0')};
    const CpStatus status = cp_check_run(&request, u->context, c);
    if (c->error.status != CP_STATUS_OK && c->error.status != CP_STATUS_GATE
        && c->error.status != CP_STATUS_TOOL
        && c->error.status != CP_STATUS_TIMEOUT) {
        u->error = c->error;
        return false;
    }
    u->checked = true;
    return cp_copy(u->state, sizeof u->state,
                   board_state(u, adoption_state(u, status)));
}

/* The files that the preview speaks about must still be the same. */
static bool files_stay(CpUpgrade *u)
{
    char path[CP_PATH_CAP];
    char before[CP_SHA256_CAP];
    char staged[CP_SHA256_CAP];
    (void)cp_copy(before, sizeof before, u->files.digest);
    (void)cp_copy(staged, sizeof staged, u->staged.digest);
    if (!cp_path_join(path, u->preview, CP_PREVIEW_PROJECT)
        || !cp_project_files_read(u->directory, &u->files, &u->error)
        || !cp_project_files_read(path, &u->staged, &u->error)
        || !cp_upgrade_check_lock(u, &u->files)) {
        return cp_upgrade_refuse(u, CP_STATUS_INPUT, "unreadable_project",
            "The project cannot be read again.", "Run the command again.");
    }
    return (bool)((cp_text_is(before, u->files.digest)
                   && cp_text_is(staged, u->staged.digest))
        || cp_upgrade_refuse(u, CP_STATUS_SCOPE, "source_changed",
            "A file of the project changed during the preview.",
            "Save and close the project, and run the command again."));
}

static bool store_report(CpUpgrade *u)
{
    CpSink sink;
    char path[CP_PATH_CAP];
    CpCheck *c = u->check;
    cp_upgrade_describe(u);
    /* The writer reads the complete check from the other half. */
    cp_sink_buffer(&sink, c->text, sizeof c->text / 2U);
    if (!cp_upgrade_report_write(u, true, &sink) || cp_sink_overflowed(&sink)
        || !cp_upgrade_write_file(u, u->preview, CP_PREVIEW_REPORT, c->text,
                                  sink.len)) {
        return io_failed(u, "The report of the preview cannot be written.");
    }
    return (bool)((cp_path_join(path, u->preview, CP_PREVIEW_REPORT)
                   && cp_project_file_hash(u->preview, path,
                                           u->binding.report))
                  || io_failed(u, "The report cannot be read again."));
}

static bool store_binding(CpUpgrade *u)
{
    CpPreviewBinding *b = &u->binding;
    char path[CP_PATH_CAP];
    cp_zero_bytes(b, sizeof *b);
    (void)cp_copy(b->kind, sizeof b->kind, "upgrade");
    (void)cp_copy(b->project, sizeof b->project, u->project);
    (void)cp_copy(b->source, sizeof b->source, u->files.digest);
    (void)cp_copy(b->output, sizeof b->output, u->staged.digest);
    (void)cp_copy(b->state, sizeof b->state, u->state);
    b->source_tool = u->source_tool;
    b->target_tool = u->target_tool;
    if (u->evidence != CP_EVIDENCE_NONE
        && (!cp_path_join(path, u->preview, CP_UPGRADE_EVIDENCE)
            || !cp_project_file_hash(u->preview, path, b->baseline))) {
        return io_failed(u, "The evidence cannot be read again.");
    }
    cp_upgrade_request_digest(&b->target_tool, u->evidence,
                              u->affected.digest, b->request);
    if (!store_report(u)) {
        return false;
    }
    cp_preview_digest(b, u->digest);
    CP_UPGRADE_STOP("reported");
    return cp_preview_store(u->preview, b, &u->error);
}

/* Read the files of the source, and note an older format. */
static bool read_source(CpUpgrade *u)
{
    CpContext *context = u->context;
    cp_context_init(context);
    if (!cp_project_files_read(u->directory, &u->files, &u->error)
        || !cp_upgrade_check_lock(u, &u->files) || !cp_upgrade_is_settled(u)) {
        return false;
    }
    if (!cp_project_open_files(context, u->request->project,
                               CP_SHEET_FORMATS_UPGRADE, &u->error)
        || !cp_project_files_have_sheets(&u->files, context, &u->error)
        || !cp_upgrade_check_board(u)) {
        return false;
    }
    u->conversion = false;
    for (size_t i = 0U; i < context->sheet_count; ++i) {
        u->conversion = (bool)(u->conversion
            || context->sheets[i].format_version
                != cp_adapter_schematic_format());
    }
    return true;
}

static bool is_board_name(const char *name)
{
    static const char suffix[] = ".kicad_pcb";
    const size_t tail = sizeof suffix - 1U;
    size_t length = 0U;
    while (name[length] != '\0') {
        length++;
    }
    return (bool)(length > tail && cp_text_is(&name[length - tail], suffix));
}

/* A copy with a board is only possible when nothing converts one of the two. */
static bool check_boards(CpUpgrade *u)
{
    for (size_t i = 0U; i < u->files.count; ++i) {
        const char *name = u->files.names[i];
        if (is_board_name(name) && (u->conversion
                || cp_upgrade_format(u->directory, name)
                    != cp_adapter_footprint_format())) {
            char message[CP_ERROR_CAP];
            CpText text;
            cp_text_init(&text, message, sizeof message);
            cp_text_add(&text, "The board cannot go with this upgrade, because its format or the format of the schematic is not that of the target: ");
            cp_text_add(&text, name);
            return cp_upgrade_refuse(u, CP_STATUS_SCOPE, "board_incompatible",
                text.failed ? "A board cannot go with this upgrade." : message,
                "Upgrade the schematic and the board together in KiCad, on a copy of the project.");
        }
    }
    return true;
}

static bool fill_preview(CpUpgrade *u)
{
    char staged[CP_PATH_CAP];
    CP_UPGRADE_STOP("started");
    if (!find_evidence(u)) {
        return false;
    }
    cp_toolchain_pin(u->tools.candidates[u->target_index].path);
    bool good = stage_project(u);
    CP_UPGRADE_STOP("staged");
    good = (bool)(good && prove_board(u));
    cp_toolchain_pin(u->tools.candidates[u->target_index].path);
    good = (bool)(good && compare(u) && files_stay(u));
    cp_toolchain_pin(NULL);
    if (!good || !cp_path_join(staged, u->preview, CP_PREVIEW_PROJECT)) {
        return false;
    }
    cp_review_affected(u->directory, staged, cp_review_authority(), &u->affected);
    return store_binding(u);
}

static void set_status(CpUpgrade *u)
{
    const CpError *error = &u->check->error;
    if (error->status != CP_STATUS_OK) {
        u->error = *error;
    } else if (!cp_text_is(u->state, "ready_for_confirmation")) {
        /* The report has the reasons. This is a gate and not an error. */
        u->error.status = CP_STATUS_GATE;
    }
}

static bool make_preview(CpUpgrade *u)
{
    /* This is in the longest call paths. The engine has one thread. */
    static CpError ignored; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    if (!cp_upgrade_find_tools(u, u->directory)
        || !cp_upgrade_choose_target(u) || !read_source(u)) {
        return false;
    }
    if (u->recorded.present && !u->conversion
        && cp_preview_tool_equal(&u->source_tool, &u->target_tool)) {
        return cp_copy(u->state, sizeof u->state, "up_to_date");
    }
    if (!check_boards(u) || !cp_roundtrip_permits(u->directory, &u->error)
        || !make_directory(u)) {
        return false;
    }
    if (!fill_preview(u)) {
        cp_error_clear(&ignored);
        (void)cp_upgrade_refuse(u, CP_STATUS_INTERNAL, "preview_failed",
            "The preview cannot be made.",
            "Report this defect with the command that you used.");
        if (!cp_preview_discard(u->preview, &ignored)) {
            cp_error_add_directory(&u->error, u->preview);
        }
        /* The report does not have these two errors now. */
        cp_error_keep_directories(&u->error, u->board.error.recovery);
        if (u->checked) {
            cp_error_keep_directories(&u->error, u->check->error.recovery);
        }
        u->preview[0] = '\0';
        u->board_name[0] = '\0';
        u->checked = false;
        u->state[0] = '\0';
        return false;
    }
    set_status(u);
    return true;
}

/* The installer of a newer KiCad can have removed each supported one, so the
 * explanation is also for a preview that found no KiCad. */
bool cp_upgrade_preview(CpUpgrade *u)
{
    return (bool)(make_preview(u) || cp_upgrade_explain_newer(u));
}

static void start(CpUpgrade *u, const CpUpgradeRequest *request,
                  CpContext *context, CpCheck *check)
{
    cp_zero_bytes(u, sizeof *u);
    u->request = request;
    u->context = context;
    u->check = check;
    cp_error_clear(&u->error);
}

CpStatus cp_upgrade_run(const CpUpgradeRequest *request, CpContext *context,
                        CpCheck *check, CpUpgrade *u)
{
    if (request == NULL || context == NULL || check == NULL || u == NULL
        || request->project == NULL
        || (request->mode == CP_UPGRADE_ADOPT && request->digest == NULL)) {
        return CP_STATUS_INTERNAL;
    }
    start(u, request, context, check);
    bool good = cp_upgrade_locate(u, request->project);
    if (good && request->mode == CP_UPGRADE_PREVIEW) {
        good = cp_upgrade_preview(u);
    } else if (good && request->mode == CP_UPGRADE_ADOPT) {
        good = cp_upgrade_adopt(u);
    } else if (good) {
        good = request->from != NULL ? cp_upgrade_return(u)
                                     : cp_upgrade_back(u);
    }
    cp_toolchain_pin(NULL);
    if (!good) {
        (void)cp_upgrade_refuse(u, CP_STATUS_INTERNAL, "internal",
            "The command stopped without a stated reason.",
            "Report this defect with the command that you used.");
    }
    cp_upgrade_describe(u);
    return u->error.status;
}
