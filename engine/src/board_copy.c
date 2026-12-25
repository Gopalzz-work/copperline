#include <string.h>
#include "board_copy.h"
#include "platform/platform.h"
#include "text.h"

enum {
    CHUNK_BYTES = 4096,
    COPY_NAME_MAX = 110,  /* The documented limit for the name of the copy. */
    COPY_PATH_MAX = 1022, /* The same for its path, as given and without links. */
    STAGE_STEM_MAX = 40   /* The longest name that the staging directory keeps. */
};

/* The name in the private directory. It is short, because the move of the copy
 * to its name permits only 259 characters in a path on Windows. */
static const char staged_name[] = "copy";

typedef struct {
    CpDirRef parent;
    CpDirRef stage;
    CpDirIdentity owned;
    char parent_path[CP_PATH_CAP];
    char base[CP_NAME_CAP];
    char dest[CP_PATH_CAP];
    char stage_name[CP_NAME_CAP];
    char stage_path[CP_PATH_CAP];
} Destination;

static bool fail_input(CpError *error, const char *reason, const char *message)
{
    cp_error_set(error, CP_STATUS_INPUT, "invalid_input", reason, message,
        "Name a new .kicad_pcb file in an existing directory.");
    return false;
}

static const char io_recovery[] = "Check the permissions, the free space and the length of the path, then retry with a new file name or a shorter directory.";

static bool fail_io(CpError *error, const char *reason, const char *message)
{
    cp_error_set(error, CP_STATUS_INTERNAL, "io_error", reason, message, io_recovery);
    return false;
}

/* The staging directory can stay after an earlier error. */
static bool fail_close(CpError *error, const char *message)
{
    cp_error_replace(error, CP_STATUS_INTERNAL, "io_error", "cleanup_failed", message,
        io_recovery);
    return false;
}

/* Split the copy path. A name without a directory is in the current one. */
static bool split_path(const char *path, Destination *dest)
{
    char full[CP_PATH_CAP];
    char parent[CP_PATH_CAP];
    CpText text;
    bool has_parent = false;
    for (size_t i = 0U; i < (size_t)CP_PATH_CAP && path[i] != '\0'; ++i) {
        has_parent = (bool)(has_parent || cp_platform_is_path_separator(path[i]));
    }
    cp_text_init(&text, full, sizeof full);
    cp_text_add(&text, has_parent ? "" : "./");
    cp_text_add(&text, path);
    return (bool)(!text.failed && cp_path_split_parent(parent, dest->base, full)
                  && cp_platform_canonical(dest->parent_path, parent));
}

/* A link can make the path longer or shorter, so the result must not depend on
 * the path that the caller gave. */
static bool join_dest(Destination *dest)
{
    return (bool)(cp_path_join(dest->dest, dest->parent_path, dest->base)
                  && strlen(dest->dest) <= (size_t)COPY_PATH_MAX);
}

static bool fail_limit(CpError *error)
{
    return fail_input(error, "limit_exceeded",
        "The path of the copy is longer than the documented limit.");
}

/* The staging directory has the name of the copy, or for a long name its hash.
 * Thus the path of the staged file has at most 22 characters more than the path
 * of the copy: 17 for the suffix, and 5 for the staged name with its separator. */
static bool name_stage(Destination *dest)
{
    char hash_text[32];
    uint64_t hash = cp_board_hash_start();
    size_t len = strlen(dest->base);
    CpText text;
    cp_text_init(&text, dest->stage_name, sizeof dest->stage_name);
    if (len <= (size_t)STAGE_STEM_MAX) {
        cp_text_add(&text, dest->base);
    } else {
        cp_hash_fnv1a_text(&hash, dest->base);
        if (!cp_hash_format(hash_text, hash)) {
            return false;
        }
        cp_text_add(&text, "copy-");
        cp_text_add(&text, &hash_text[sizeof "fnv1a64:" - 1U]);
    }
    cp_text_add(&text, ".copperline-stage");
    return (bool)(!text.failed && len <= (size_t)COPY_NAME_MAX
                  && cp_path_join(dest->stage_path, dest->parent_path, dest->stage_name));
}

static bool prepare(const char *path, Destination *dest, CpError *error)
{
    char staged[CP_PATH_CAP];
    cp_platform_dir_init(&dest->parent);
    cp_platform_dir_init(&dest->stage);
    if (strlen(path) > (size_t)COPY_PATH_MAX) {
        return fail_limit(error);
    }
    if (!split_path(path, dest)) {
        return fail_input(error, "invalid_destination",
            "The copy must name a new file in an existing directory.");
    }
    if (!join_dest(dest) || !name_stage(dest)
        || !cp_path_join(staged, dest->stage_path, staged_name)) {
        return fail_limit(error);
    }
    if (cp_platform_entry_kind(dest->dest) != CP_ENTRY_NONE) {
        return fail_input(error, "destination_exists",
            "The copy already exists. Copperline never overwrites it.");
    }
    if (!cp_platform_dir_open(&dest->parent, dest->parent_path)) {
        return fail_input(error, "invalid_destination",
            "The directory of the copy cannot be opened.");
    }
    return true;
}

static bool close_handles(Destination *dest)
{
    bool stage_closed = cp_platform_dir_close(&dest->stage);
    bool parent_closed = cp_platform_dir_close(&dest->parent);
    return (bool)(stage_closed && parent_closed);
}

/* Each error about a staging directory that stays names it, because the
 * directory of a long name does not have that name. */
static void name_in_message(char message[CP_ERROR_CAP], const char *before,
                            const Destination *dest, const char *after)
{
    CpText text;
    cp_text_init(&text, message, CP_ERROR_CAP);
    cp_text_add(&text, before);
    cp_text_add(&text, " '");
    cp_text_add(&text, dest->stage_name);
    cp_text_add(&text, "' ");
    cp_text_add(&text, after);
}

static bool create_stage(Destination *dest, CpError *error)
{
    char message[CP_ERROR_CAP];
    CpDirResult made = cp_platform_stage_create(&dest->parent, dest->stage_name,
        dest->stage_path, &dest->stage, &dest->owned);
    if (made == CP_DIR_EXISTS) {
        name_in_message(message, "The staging directory", dest,
            "of the copy already exists. Remove it after checking ownership.");
        return fail_input(error, "staging_exists", message);
    }
    if (made == CP_DIR_UNCERTAIN) {
        name_in_message(message, "The staging directory", dest,
            "was created, but its identity is not known. Inspect it and remove it.");
        cp_error_cleanup(error, "io_error", message, dest->stage_path, "");
        return false;
    }
    if (made != CP_DIR_OK) {
        return fail_io(error, "write_failed", "The staging directory cannot be created.");
    }
#ifdef COPPERLINE_TEST_FAULTS
    cp_test_stage_env_swap(dest->stage_path, "COPPERLINE_TEST_STAGE_SWAP_AFTER_CREATE");
#endif
    return true;
}

static bool write_stage(const Destination *dest, const CpBoardWorkspace *board,
                        CpError *error)
{
    CpPlatformFile file = {-1, NULL, false, {0}};
    if (cp_platform_file_create_at(&file, &dest->stage, staged_name) != CP_FILE_OK) {
        return fail_io(error, "write_failed", "The staged copy cannot be created.");
    }
    CpFileResult wrote = cp_platform_file_write(&file, board->data, board->len);
    bool closed = cp_platform_file_close(&file);
    if (wrote != CP_FILE_OK || !closed) {
        return fail_io(error, "write_failed", "The staged copy cannot be written completely.");
    }
    return true;
}

/* The changes before a position of the source file. */
typedef struct {
    const CpBoardChange *items;
    size_t count;
    size_t next;
    size_t removed;
    size_t added;
} ChangeCursor;

/* Go to the change that contains this position or comes after it. */
static void find_change(ChangeCursor *cursor, size_t at)
{
    for (size_t i = cursor->next; i < cursor->count; ++i) {
        const CpBoardChange *change = &cursor->items[i];
        if (at < change->start || at - change->start < change->old_len) {
            break;
        }
        cursor->removed += change->old_len;
        cursor->added += change->new_len;
        cursor->next++;
    }
}

/* Compare one source byte range with the board in memory. */
static bool same_range(const CpBoardWorkspace *board, ChangeCursor *cursor,
                       size_t offset, const char *chunk, size_t len)
{
    for (size_t i = 0U; i < len; ++i) {
        size_t at = offset + i;
        find_change(cursor, at);
        if (cursor->next < cursor->count && at >= cursor->items[cursor->next].start) {
            continue;
        }
        at = at - cursor->removed + cursor->added;
        if (at >= board->len || board->data[at] != chunk[i]) {
            return false;
        }
    }
    return true;
}

/* Compare an open file with the board in memory outside the changed bytes.
 * expected is the length that the file must have. */
static bool compare_file(CpPlatformFile *file, const CpBoardWorkspace *board,
                         ChangeCursor cursor, size_t expected, uint64_t *hash)
{
    char chunk[CHUNK_BYTES];
    size_t offset = 0U;
    *hash = cp_board_hash_start();
    for (size_t step = 0U; step <= expected + 1U; ++step) {
        size_t got = 0U;
        if (cp_platform_file_read(file, chunk, sizeof chunk, &got) != CP_FILE_OK) {
            return false;
        }
        if (got == 0U) {
            break;
        }
        if (offset + got > expected || !same_range(board, &cursor, offset, chunk, got)) {
            return false;
        }
        cp_hash_fnv1a_update(hash, (const unsigned char *)chunk, got);
        offset += got;
    }
    return (bool)(offset == expected);
}

/* Read the copy back. Every byte must be equal to the board in memory. */
static bool verify_copy(const CpDirRef *dir, const char *name,
                        const CpBoardWorkspace *board)
{
    static const ChangeCursor none = {NULL, 0U, 0U, 0U, 0U};
    CpPlatformFile file = {-1, NULL, false, {0}};
    uint64_t hash = 0U;
    if (cp_platform_file_open_at(&file, dir, name) != CP_FILE_OK) {
        return false;
    }
    bool same = compare_file(&file, board, none, board->len, &hash);
    bool closed = cp_platform_file_close(&file);
    return (bool)(same && closed);
}

/* Read the source again. It must have the bytes that were read at the start,
 * and the copy must be equal to it outside the changed bytes. */
static bool verify_source(const CpBoardCopyRequest *request, ChangeCursor changes)
{
    ChangeCursor all = changes;
    CpPlatformFile file = {-1, NULL, false, {0}};
    uint64_t hash = 0U;
    find_change(&all, SIZE_MAX);
    size_t len = request->board->len - all.added + all.removed;
    if (cp_platform_file_open(&file, NULL, request->source_path) != CP_FILE_OK) {
        return false;
    }
    bool same = compare_file(&file, request->board, changes, len, &hash);
    bool closed = cp_platform_file_close(&file);
    return (bool)(same && closed && hash == request->source_hash);
}

static bool publish(const Destination *dest, CpError *error)
{
    char staged[CP_PATH_CAP];
#ifdef COPPERLINE_TEST_FAULTS
    cp_test_stage_env_swap(dest->stage_path, "COPPERLINE_TEST_STAGE_SWAP_BEFORE_PUBLISH");
#endif
    if (!cp_platform_dir_matches_at(&dest->parent, dest->stage_name, &dest->owned)
        || !cp_path_join(staged, dest->stage_path, staged_name)
        || !cp_platform_rename(staged, dest->dest)) {
        return fail_io(error, "publish_failed",
            "The complete copy cannot be moved to its name.");
    }
    return true;
}

static bool fill_and_publish(const CpBoardCopyRequest *request, ChangeCursor changes,
                             const Destination *dest, CpError *error)
{
    if (!write_stage(dest, request->board, error)) {
        return false;
    }
    if (!verify_copy(&dest->stage, staged_name, request->board)) {
        return fail_io(error, "verify_failed", "The staged copy is not equal to the board.");
    }
    if (!verify_source(request, changes)) {
        return fail_input(error, "source_changed",
            "The original board changed during the copy.");
    }
    if (!publish(dest, error)) {
        return false;
    }
    if (!verify_copy(&dest->parent, dest->base, request->board)) {
        return fail_io(error, "verify_failed",
            "The published copy is not equal to the board. Do not use it.");
    }
    return true;
}

bool cp_board_copy_write(const CpBoardCopyRequest *request,
                         char out_path[CP_PATH_CAP], CpError *error)
{
    return cp_board_copy_write_batch(request, &request->change, 1U, out_path, error);
}

bool cp_board_copy_write_batch(const CpBoardCopyRequest *request,
                               const CpBoardChange *changes, size_t count,
                               char out_path[CP_PATH_CAP], CpError *error)
{
    ChangeCursor cursor = {changes, count, 0U, 0U, 0U};
    Destination dest;
    out_path[0] = '\0';
    dest.owned.part1 = 0U;
    dest.owned.part2 = 0U;
    if (!prepare(request->copy_path, &dest, error)) {
        return false;
    }
    if (!create_stage(&dest, error)) {
        return close_handles(&dest) ? false
            : fail_close(error, "A directory handle cannot be closed.");
    }
    bool written = fill_and_publish(request, cursor, &dest, error);
    bool removed = cp_platform_remove_owned_at(&dest.parent, dest.stage_name,
        dest.stage_path, &dest.stage, &dest.owned);
    bool closed = close_handles(&dest);
    if (removed && !closed) {
        return fail_close(error, written
            ? "The copy is complete, but a directory handle cannot be closed."
            : "The copy failed, and a directory handle cannot be closed.");
    }
    if (!removed) {
        char message[CP_ERROR_CAP];
        name_in_message(message, written ? "The copy is complete, but its staging directory"
                                         : "The copy failed, and its staging directory",
            &dest, "cannot be removed. Inspect it and remove it.");
        cp_error_cleanup(error, "io_error", message, dest.stage_path, "");
        return false;
    }
    return written ? cp_copy(out_path, CP_PATH_CAP, dest.dest) : false;
}
