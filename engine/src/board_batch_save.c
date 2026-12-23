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

enum {
    CHUNK = 16384,
    CHUNK_STEPS = CP_MAX_TREE_FILE_BYTES / CHUNK + 2
};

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

static bool source_changed(CpError *error)
{
    return scope(error, "source_changed", "The project changed while the command read it.",
                 "Finish the save in the other program, and run the command again.");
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
            "Copperline cannot save a board file of more than 16777216 bytes (16 MiB).",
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

static bool is_file_hash(const CpProjectFiles *files, const char *name, CpSha256 *hash)
{
    char found[CP_SHA256_CAP];
    const size_t at = cp_project_files_find(files, name);
    cp_sha256_final(hash, found);
    return (bool)(at < files->count && cp_text_is(files->hashes[at], found));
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
    return is_file_hash(&w->save->current, w->save->board, &hash);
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

/* Staging */

static bool make_parents(const char *root, const char *name) // NOLINT(bugprone-easily-swappable-parameters)
{
    char part[CP_SHEET_FILE_CAP] = {0};
    char path[CP_PATH_CAP];
    for (size_t i = 0U; name[i] != '\0' && i + 1U < sizeof part; ++i) {
        if (name[i] == '/'
            && (!cp_path_join(path, root, part)
                || (cp_platform_entry_kind(path) != CP_ENTRY_DIR
                    && cp_platform_mkdir(path) != CP_DIR_OK))) {
            return false;
        }
        part[i] = name[i];
    }
    return true;
}

/* A file that cannot be read to its end, or that has more bytes than permitted,
 * is not the file of the list. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool copy_bytes(CpPlatformFile *from, CpPlatformFile *to, CpError *error)
{
    /* Too large for the stack. The engine has one thread. */
    static char chunk[CHUNK]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    for (size_t i = 0U; i < (size_t)CHUNK_STEPS; ++i) {
        size_t got = 0U;
        if (cp_platform_file_read(from, chunk, sizeof chunk, &got) != CP_FILE_OK) {
            return source_changed(error);
        }
        if (got == 0U) {
            return true;
        }
        if (cp_platform_file_write(to, chunk, got) != CP_FILE_OK) {
            return write_failed(error);
        }
    }
    return source_changed(error);
}

/* The file was there when the list of the files was made. */
static bool copy_file(const Work *w, const char *name)
{
    const CpBoardSave *save = w->save;
    char from[CP_PATH_CAP];
    char to[CP_PATH_CAP];
    CpPlatformFile source = {-1, NULL, false, {0}};
    CpPlatformFile target = {-1, NULL, false, {0}};
    if (!make_parents(save->staged, name) || !cp_path_join(from, save->directory, name)
        || !cp_path_join(to, save->staged, name)) {
        return write_failed(w->error);
    }
    if (cp_platform_file_open(&source, save->directory, from) != CP_FILE_OK) {
        return source_changed(w->error);
    }
    if (cp_platform_file_create(&target, save->staged, to) != CP_FILE_OK) {
        (void)cp_platform_file_close(&source);
        return write_failed(w->error);
    }
    const bool copied = copy_bytes(&source, &target, w->error);
    const bool closed = cp_platform_file_close(&target);
    const bool good = (bool)(cp_platform_file_close(&source) && closed);
    return (bool)(copied && (good || write_failed(w->error)));
}

/* The new text of a file that the batch changes, or a text without data. */
static CpObjectText new_text(const Work *w, const char *name)
{
    const CpBoardBatch *batch = w->request->batch;
    CpObjectText text = {NULL, 0U};
    if (cp_text_is(name, w->save->board)) {
        text.data = w->request->board->data;
        text.len = w->request->board->len;
    } else if (batch->project_len > 0U && cp_text_is(name, w->save->project)) {
        text.data = batch->memory.data + batch->project_start;
        text.len = batch->project_len;
    }
    return text;
}

static bool stage_file(const Work *w, const char *name)
{
    const CpObjectText text = new_text(w, name);
    if (text.data == NULL) {
        return copy_file(w, name);
    }
    return cp_preview_put(w->save->staged, name, text.data, text.len, w->error)
        || write_failed(w->error);
}

static bool stage(const Work *w)
{
    CpBoardSave *save = w->save;
    if (!cp_path_join(save->staged, save->preview, CP_PREVIEW_PROJECT)
        || cp_platform_mkdir(save->staged) != CP_DIR_OK) {
        return write_failed(w->error);
    }
    for (size_t i = 0U; i < save->current.count; ++i) {
        if (!stage_file(w, save->current.names[i])) {
            return false;
        }
    }
    return cp_project_files_read(save->staged, &save->merged, w->error);
}

/* The staged project has the files of the project, except for the new texts, and
 * the project did not change. */
static bool check_staged(const Work *w)
{
    static CpProjectFiles now; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    const CpProjectFiles *old = &w->save->current;
    const CpProjectFiles *new = &w->save->merged;
    bool good = (bool)(old->count == new->count);
    for (size_t i = 0U; i < old->count && good; ++i) {
        const CpObjectText text = new_text(w, old->names[i]);
        good = cp_text_is(old->names[i], new->names[i]);
        if (good && text.data != NULL) {
            CpSha256 hash;
            cp_sha256_init(&hash);
            cp_sha256_update(&hash, text.data, text.len);
            good = is_file_hash(new, new->names[i], &hash);
        } else if (good) {
            good = cp_text_is(old->hashes[i], new->hashes[i]);
        }
    }
    if (!cp_project_files_read(w->save->directory, &now, w->error)) {
        return false;
    }
    return (bool)((good && cp_text_is(now.digest, old->digest)) || source_changed(w->error));
}

/* Preview */

static void hash_request(const CpBoardBatch *batch, char out[CP_SHA256_CAP])
{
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
    hash_request(w->request->batch, binding->request);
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

static bool make_preview(const Work *w)
{
    CpBoardSave *save = w->save;
    const CpToolchain *toolchain = w->request->toolchain;
    const CpPreviewPlace place = {save->directory, w->request->preview, SUFFIX};
    char parent[CP_PATH_CAP];
    if (!cp_preview_path(&place, save->preview, w->error)) {
        return false;
    }
    if (!cp_path_dirname(parent, save->preview) || cp_guard_in_libraries(toolchain, parent)) {
        return refuse(w->error, "invalid_preview",
            "The preview is in the libraries of KiCad.", "Name another directory.");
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
                  && check_files(&w) && make_preview(&w));
}

bool cp_board_save_finish(const CpBoardSaveRequest *request, CpBoardSave *save,
                          CpError *error)
{
    const Work w = {request, save, error};
    if (stage(&w) && check_staged(&w) && store(&w)) {
        return true;
    }
    CpError ignored;
    cp_error_clear(&ignored);
    (void)cp_preview_discard(save->preview, &ignored);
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
