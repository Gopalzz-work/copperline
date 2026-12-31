#include "board_batch_save.h"
#include "board_batch_part.h"
#include "check.h"
#include "library_guard.h"
#include "platform/platform.h"
#include "preview_files.h"
#include "project_tx.h"
#include "text.h"
#include "tx_journal.h"

/* The same place as the previews of "eval", so that "copperline eval --apply"
 * finds it. */
#define SUFFIX ".copperline-preview"
#define KIND "edit"
/* The directory of the transactions is "<project>.copperline". */
#define STATE ".copperline"

typedef struct {
    const CpBoardSaveRequest *request;
    CpBoardSave *save;
    CpError *error;
} Work;

static bool refuse(CpError *error, const char *reason, const char *message, // NOLINT(bugprone-easily-swappable-parameters)
                   const char *recovery)
{
    cp_error_set(error, CP_STATUS_INPUT, "invalid_input", reason, message, recovery);
    return false;
}

static bool scope(CpError *error, const char *reason, const char *message, // NOLINT(bugprone-easily-swappable-parameters)
                  const char *recovery)
{
    cp_error_set(error, CP_STATUS_SCOPE, "stale_or_out_of_scope", reason, message, recovery);
    return false;
}

static bool write_failed(CpError *error)
{
    cp_error_set(error, CP_STATUS_INTERNAL, "io_error", "write_failed",
        "The preview of the board cannot be written.",
        "Check the free space and the permissions of the directory of the preview.");
    return false;
}

static bool no_board(CpError *error)
{
    return refuse(error, "board_not_found",
        "The project has no board with the name of the project.",
        "Copperline saves only the board that KiCad opens with the project.");
}

static bool check_batch(const Work *w)
{
    const CpBoardBatch *batch = w->request->batch;
    const CpBoardWorkspace *board = w->request->board;
    if (batch->state != CP_BATCH_APPLIED || board->len != batch->result_len
        || cp_batch_hash(board) != batch->result) {
        return refuse(w->error, "batch_not_applied",
            "The board in memory is not the result of the batch.",
            "Apply the batch to the board in memory first.");
    }
    if (batch->count == 0U && batch->project_len == 0U) {
        return refuse(w->error, "no_change", "The batch changes nothing.",
                      "Nothing was written. No preview is necessary.");
    }
    if (batch->base_len > (size_t)CP_BOARD_SAVE_MAX_BYTES
        || batch->result_len > (size_t)CP_BOARD_SAVE_MAX_BYTES) {
        return refuse(w->error, "board_too_large",
            "Copperline cannot save a board file of more than 134217728 bytes (128 MiB).",
            "Nothing was written. Change this board in KiCad.");
    }
    return true;
}

static bool long_path(CpError *error)
{
    return refuse(error, "invalid_project_path", "A path of the project is too long.",
                  "Use a shorter path.");
}

/* Find the project and the names of its two files. */
static bool open_project(CpContext *context, const char *project, CpBoardSave *save,
                         CpError *error)
{
    cp_context_init(context);
    if (!cp_project_locate(context, project, error)
        || !cp_check_temporary(context->root_dir, error)
        || !cp_tx_is_settled(context->root_dir, error)) {
        return false;
    }
    if (!cp_copy(save->directory, sizeof save->directory, context->root_dir)
        || !cp_copy(save->binding.project, sizeof save->binding.project,
                    context->project_name)
        || !cp_copy(save->board, sizeof save->board, context->project_name)
        || !cp_append(save->board, sizeof save->board, ".kicad_pcb")
        || !cp_copy(save->project, sizeof save->project, context->project_filename)) {
        return long_path(error);
    }
    return true;
}

static bool read_checkpoints(CpBoardSave *save, CpError *error)
{
    return cp_tx_checkpoints(save->directory, save->checkpoints, &save->checkpoint_count,
                             error);
}

/* The hash of all journals. A damaged checkpoint can have none. */
static bool hash_checkpoints(CpBoardSave *save, CpError *error)
{
    char root[CP_PATH_CAP];
    CpSha256 all;
    if (!read_checkpoints(save, error)) {
        return false;
    }
    if (!cp_copy(root, sizeof root, save->directory) || !cp_append(root, sizeof root, STATE)) {
        return long_path(error);
    }
    cp_sha256_init(&all);
    for (size_t i = 0U; i < save->checkpoint_count; ++i) {
        const char *name = save->checkpoints[i].name;
        char directory[CP_PATH_CAP];
        char path[CP_PATH_CAP];
        char hash[CP_SHA256_CAP] = {0};
        if (!cp_path_join(directory, root, name) || !cp_path_join(path, directory, CP_TX_JOURNAL_FILE)) {
            return long_path(error);
        }
        cp_sha256_line(&all, name);
        cp_sha256_line(&all, cp_project_file_hash(root, path, hash) ? hash : "");
    }
    cp_sha256_final(&all, save->history);
    return true;
}

/* Calculate the hash of the board before the batch from the result and the old
 * text of each change, and compare it with the file. */
static bool is_base(const Work *w)
{
    const CpBoardBatch *batch = w->request->batch;
    const CpBoardWorkspace *board = w->request->board;
    CpSha256 hash;
    size_t copied = 0U;
    cp_sha256_init(&hash);
    for (size_t i = 0U; i < batch->count; ++i) {
        const CpBatchPatch *patch = &batch->patches[i];
        cp_sha256_update(&hash, board->data + copied, patch->new_start - copied);
        cp_sha256_update(&hash, batch->memory.data + patch->old_text, patch->old_len);
        copied = patch->new_start + patch->new_len;
    }
    cp_sha256_update(&hash, board->data + copied, board->len - copied);
    return cp_board_save_is_file(&w->save->current, w->save->board, &hash);
}

/* The record is the file that the new text was made from. Only a file of Copperline can change in this
 * way: see cp_project_file_is_unread. */
static bool check_record(const Work *w)
{
    const CpBoardSaveRecord *record = w->request->record;
    if (record == NULL) {
        return true;
    }
    const CpProjectFiles *files = &w->save->current;
    const size_t at = cp_project_files_find(files, record->name);
    if (!cp_is_relative_name(record->name) || !cp_project_file_is_unread(record->name)
        || cp_project_file_is_local(record->name)
        || record->len > cp_project_file_limit(record->name)) {
        return refuse(w->error, "invalid_record", "This record cannot be saved with a board.",
                      "Nothing was changed. Use the name and the size of a Copperline record.");
    }
    return cp_text_is(at < files->count ? files->hashes[at] : "", record->base)
        || scope(w->error, "record_changed",
                 "The record beside the board is not the file that the new record was made from.",
                 "Nothing was changed. Read the board and its record again.");
}

static bool check_files(const Work *w)
{
    const CpBoardSave *save = w->save;
    const char *project = w->request->batch->project_base;
    const size_t at = cp_project_files_find(&save->current, save->project);
    if (cp_project_files_find(&save->current, save->board) >= save->current.count) {
        return no_board(w->error);
    }
    if (!is_base(w)) {
        return scope(w->error, "board_changed",
            "The board file is not the revision that the batch was made for.",
            "Nothing was changed. Open the board again and make a new preview.");
    }
    return project[0] == '\0'
        || (at < save->current.count && cp_text_is(save->current.hashes[at], project))
        || scope(w->error, "project_changed",
                 "The project file is not the revision that the batch was made for.",
                 "Nothing was changed. Read the project file again and make a new preview.");
}

/* Preview */

static void hash_request(const CpBoardSaveRequest *request, char out[CP_SHA256_CAP])
{
    const CpBoardBatch *batch = request->batch;
    char number[24];
    CpSha256 hash;
    cp_sha256_init(&hash);
    cp_sha256_line(&hash, CP_BOARD_SAVE_SCHEMA);
    for (size_t i = 0U; i < batch->count; ++i) {
        const CpBatchPatch *patch = &batch->patches[i];
        const size_t values[3] = {patch->old_start, patch->old_len, patch->new_len};
        for (size_t k = 0U; k < 3U; ++k) {
            CpText text;
            cp_text_init(&text, number, sizeof number);
            cp_text_uint(&text, values[k]);
            cp_sha256_line(&hash, number);
        }
        cp_sha256_update(&hash, batch->memory.data + patch->new_text, patch->new_len);
    }
    cp_sha256_update(&hash, batch->memory.data + batch->project_start, batch->project_len);
    if (request->record != NULL) {
        cp_sha256_line(&hash, request->record->name);
        cp_sha256_update(&hash, request->record->data, request->record->len);
    }
    cp_sha256_final(&hash, out);
}

/* The binding is the last file, so that an incomplete preview has none. */
static bool store(const Work *w)
{
    CpBoardSave *save = w->save;
    CpPreviewBinding *binding = &save->binding;
    const CpToolchain *toolchain = w->request->toolchain;
    const char *state = w->request->batch->refill_needed ? "needs_review"
                                                         : "ready_for_confirmation";
    cp_preview_tool_set(&binding->source_tool,
                        &toolchain->candidates[toolchain->selected_index]);
    binding->target_tool = binding->source_tool;
    hash_request(w->request, binding->request);
    if (!cp_copy(binding->kind, sizeof binding->kind, KIND)
        || !cp_copy(binding->source, sizeof binding->source, save->current.digest)
        || !cp_copy(binding->output, sizeof binding->output, save->merged.digest)
        || !cp_copy(binding->state, sizeof binding->state, state)
        || !cp_board_save_report(w->request, save, w->error)
        || !cp_preview_store(save->preview, binding, w->error)) {
        return write_failed(w->error);
    }
    cp_preview_digest(binding, save->digest);
    return true;
}

/* A new directory in an earlier preview would change it. So the engineer could not
 * apply it. Each step makes path shorter, up to the root. */
static bool is_in_preview(char path[CP_PATH_CAP])
{
    char file[CP_PATH_CAP];
    size_t len = 0U;
    while (len + 1U < (size_t)CP_PATH_CAP && path[len] != '\0') {
        len++;
    }
    for (size_t i = len; i > 0U; --i) {
        if (i < len && path[i] != '/') {
            continue;
        }
        path[i] = '\0';
        if (cp_path_join(file, path, CP_PREVIEW_MARKER)
            && cp_platform_entry_kind(file) == CP_ENTRY_FILE
            && cp_path_join(file, path, CP_PREVIEW_FILE)
            && cp_platform_entry_kind(file) == CP_ENTRY_FILE) {
            return true;
        }
    }
    return false;
}

static bool make_preview(const Work *w)
{
    CpBoardSave *save = w->save;
    const CpToolchain *toolchain = w->request->toolchain;
    const CpPreviewPlace place = {save->directory, w->request->preview, SUFFIX};
    char parent[CP_PATH_CAP];
    if (!cp_preview_path(&place, save->preview, w->error)) {
        return false;
    }
    if (!cp_toolchain_is_complete(toolchain, w->error)) {
        return false;
    }
    if (!cp_path_dirname(parent, save->preview) || cp_guard_in_libraries(toolchain, parent)) {
        return refuse(w->error, "invalid_preview",
            "The preview is in the libraries of KiCad.", "Name another directory.");
    }
    if (is_in_preview(parent)) {
        return refuse(w->error, "invalid_preview",
            "The preview is in the directory of another preview.", "Name another directory.");
    }
    return cp_preview_create(&place, save->preview, w->error);
}

bool cp_board_save_start(const CpBoardSaveRequest *request, CpContext *context,
                         CpBoardSave *save, CpError *error)
{
    const Work w = {request, save, error};
    cp_zero_bytes(save, sizeof *save);
    if (request->toolchain->selected_index < 0
        || (size_t)request->toolchain->selected_index >= request->toolchain->candidate_count) {
        cp_error_set(error, CP_STATUS_ENV, "environment", "no_toolchain",
            "No KiCad is available for this project.", "Install the supported KiCad.");
        return false;
    }
    return (bool)(check_batch(&w) && open_project(context, request->project, save, error)
                  && hash_checkpoints(save, error)
                  && cp_project_files_read(save->directory, &save->current, error)
                  && check_files(&w) && check_record(&w) && make_preview(&w));
}

bool cp_board_save_finish(const CpBoardSaveRequest *request, CpBoardSave *save,
                          CpError *error)
{
    const Work w = {request, save, error};
    if (cp_board_save_stage(request, save, error) && store(&w)) {
        return true;
    }
    cp_error_clear(&save->ignored);
    if (!cp_preview_discard(save->preview, &save->ignored)) {
        cp_error_add_directory(error, save->preview);
    }
    return false;
}

bool cp_board_save_preview(const CpBoardSaveRequest *request, CpContext *context,
                           CpBoardSave *save, CpError *error)
{
    return (bool)(cp_board_save_start(request, context, save, error)
                  && cp_board_save_finish(request, save, error));
}

/* Difference */

static bool preview_changed(CpError *error)
{
    return scope(error, "preview_changed",
        "The files of the preview are not those that Copperline wrote.",
        "Make a new preview.");
}

static bool digest_board(const char *directory, const char *name, CpBoardDigest *digest, // NOLINT(bugprone-easily-swappable-parameters)
                         CpError *error)
{
    /* Too large for the stack. The engine has one thread. */
    static CpBoardInfo info; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    char path[CP_PATH_CAP];
    CpBoardWorkspace board = {NULL, 0U, 0U, 0U, NULL, 0U};
    cp_board_info_init(&info);
    if (!cp_path_join(path, directory, name)
        || !cp_board_workspace_open(&board, path, error)) {
        return false;
    }
    const bool good = cp_board_read(board.data, board.len, NULL, &info, error);
    if (good) {
        cp_board_digest(digest, &board);
    }
    cp_board_workspace_release(&board);
    return good;
}

/* Read the report of the preview. The staged project and the report must be
 * those of the binding. */
static bool load_preview(CpBoardSaveCheck *check, CpError *error)
{
    CpBoardSave *save = &check->save;
    char project[CP_NAME_CAP];
    char path[CP_PATH_CAP];
    char hash[CP_SHA256_CAP];
    size_t len = 0U;
    (void)cp_copy(project, sizeof project, save->binding.project);
    if (!cp_preview_load(save->preview, &save->binding, error)) {
        return false;
    }
    if (!cp_path_join(save->staged, save->preview, CP_PREVIEW_PROJECT)
        || !cp_path_join(path, save->preview, CP_PREVIEW_REPORT)
        || !cp_project_files_read(save->staged, &save->merged, error)
        || !cp_text_is(save->merged.digest, save->binding.output)
        || !cp_project_file_hash(save->preview, path, hash)
        || !cp_text_is(hash, save->binding.report)) {
        return preview_changed(error);
    }
    if (!cp_text_is(project, save->binding.project)
        || cp_project_read_bounded(save->preview, path, check->report,
                                   (size_t)CP_BOARD_REPORT_BYTES, &len) != CP_READ_OK
        || !cp_board_save_parse(check, len)) {
        return scope(error, "other_preview",
            "The preview is not a batch of board edits of this project.",
            "Name the directory of the correct preview.");
    }
    return true;
}

/* Find the newest transaction with this preview. The preview stays on the disk
 * after an apply, so the project can have the changes of the batch. A person can
 * put the old files back by hand and apply the preview again, so two transactions
 * can have it. */
static bool find_apply(CpBoardSaveCheck *check, CpError *error)
{
    CpBoardSave *save = &check->save;
    CpTxView *view = &check->view;
    check->applied = false;
    cp_preview_digest(&save->binding, save->digest);
    if (!read_checkpoints(save, error)) {
        return false;
    }
    for (size_t i = save->checkpoint_count; i > 0U; --i) {
        const CpTxCheckpoint *item = &save->checkpoints[i - 1U];
        /* A damaged checkpoint has no kind. It can be that of the preview. */
        if (item->kind[0] != '\0' && !cp_text_is(item->kind, KIND)) {
            continue;
        }
        if (!cp_tx_view(save->directory, item->name, view, error)) {
            return false;
        }
        if (cp_text_is(view->plan.preview, save->digest)) {
            check->applied = cp_text_is(view->state, "applied");
            return !cp_text_is(view->state, "review")
                || scope(error, "undo_incomplete",
                         "An undo of this preview restored only some files.",
                         "Look at the project in KiCad, and make a new preview.");
        }
    }
    return true;
}

/* The files of the project now. The list refuses a link in the project. */
static bool read_now(CpBoardSaveCheck *check, CpError *error)
{
    CpBoardSave *save = &check->save;
    if (!cp_project_files_read(save->directory, &save->current, error)) {
        return false;
    }
    return cp_project_files_find(&save->current, save->board) < save->current.count
        ? digest_board(save->directory, save->board, &check->now, error)
        : no_board(error);
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
bool cp_board_save_difference(const char *project, const char *preview,
                              CpContext *context, CpBoardSaveCheck *check,
                              CpBoardDifference *difference, CpError *error)
{
    CpBoardSave *save = &check->save;
    cp_zero_bytes(save, sizeof *save);
    if (!open_project(context, project, save, error)) {
        return false;
    }
    const CpPreviewPlace place = {save->directory, preview, SUFFIX};
    if (!cp_preview_path(&place, save->preview, error) || !load_preview(check, error)
        || !find_apply(check, error)
        || !digest_board(save->staged, save->board, &check->before, error)) {
        return false;
    }
    /* The staged board has the changes of the batch. Take them out if the project
     * does not have them. */
    if (!check->applied
        && !cp_board_digest_undo(&check->before, check->changes, check->change_count,
                                 check->base)) {
        return preview_changed(error);
    }
    if (!read_now(check, error)) {
        return false;
    }
    cp_board_digest_compare(&check->before, &check->now, difference);
    return true;
}
