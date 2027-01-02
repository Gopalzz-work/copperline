#include "board_batch_save.h"
#include "platform/platform.h"
#include "preview_files.h"
#include "text.h"

/* The files of the preview of a batch. This is a file of its own, so that its
 * buffers are not on the stack while cp_board_save_finish writes the binding. */

enum {
    CHUNK = 16384
};

typedef struct {
    const CpBoardSaveRequest *request;
    CpBoardSave *save;
    CpError *error;
} Work;

static bool source_changed(CpError *error)
{
    cp_error_set(error, CP_STATUS_SCOPE, "stale_or_out_of_scope", "source_changed",
        "The project changed while the command read it.",
        "Finish the save in the other program, and run the command again.");
    return false;
}

static bool write_failed(CpError *error)
{
    cp_error_set(error, CP_STATUS_INTERNAL, "io_error", "write_failed",
        "The preview of the board cannot be written.",
        "Check the free space and the permissions of the directory of the preview.");
    return false;
}

bool cp_board_save_is_file(const CpProjectFiles *files, const char *name,
                           CpSha256 *hash)
{
    char found[CP_SHA256_CAP];
    const size_t at = cp_project_files_find(files, name);
    cp_sha256_final(hash, found);
    return (bool)(at < files->count && cp_text_is(files->hashes[at], found));
}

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
static bool copy_bytes(CpPlatformFile *from, CpPlatformFile *to, size_t most, CpError *error)
{
    /* Too large for the stack. The engine has one thread. */
    static char chunk[CHUNK]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    for (size_t i = 0U; i < most / (size_t)CHUNK + 2U; ++i) {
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
    const bool copied = copy_bytes(&source, &target, cp_project_file_limit(name), w->error);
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
    } else if (w->request->record != NULL && cp_text_is(name, w->request->record->name)) {
        text.data = w->request->record->data;
        text.len = w->request->record->len;
    }
    return text;
}

/* The record is a new file of the project. */
static bool adds_record(const Work *w)
{
    const CpProjectFiles *files = &w->save->current;
    return (bool)(w->request->record != NULL
                  && cp_project_files_find(files, w->request->record->name) >= files->count);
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
    if (adds_record(w) && !stage_file(w, w->request->record->name)) {
        return false;
    }
    return cp_project_files_read(save->staged, &save->merged, w->error);
}

/* The staged project has the files of the project, except for the new texts, and
 * the project did not change. Each name is in a list one time, so the numbers of the files show that
 * none is missing. */
static bool check_staged(const Work *w)
{
    static CpProjectFiles now; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    const CpProjectFiles *old = &w->save->current;
    const CpProjectFiles *new = &w->save->merged;
    bool good = (bool)(new->count == old->count + (adds_record(w) ? 1U : 0U));
    for (size_t i = 0U; i < new->count && good; ++i) {
        const CpObjectText text = new_text(w, new->names[i]);
        const size_t at = cp_project_files_find(old, new->names[i]);
        if (text.data != NULL) {
            CpSha256 hash;
            cp_sha256_init(&hash);
            cp_sha256_update(&hash, text.data, text.len);
            good = cp_board_save_is_file(new, new->names[i], &hash);
        } else {
            good = (bool)(at < old->count && cp_text_is(old->hashes[at], new->hashes[i]));
        }
    }
    if (!cp_project_files_read(w->save->directory, &now, w->error)) {
        return false;
    }
    return (bool)((good && cp_text_is(now.digest, old->digest)) || source_changed(w->error));
}

bool cp_board_save_stage(const CpBoardSaveRequest *request, CpBoardSave *save,
                         CpError *error)
{
    const Work w = {request, save, error};
    return (bool)(stage(&w) && check_staged(&w));
}
