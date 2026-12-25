#include "tx_files.h"
#include "text.h"

enum {
    CHUNK = 16384,
    CHUNK_STEPS = CP_MAX_TREE_BOARD_BYTES / CHUNK + 2
};

/* Too large for the stack. The engine has one thread. */
static char chunk[CHUNK]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

bool cp_tx_spot_close(CpTxSpot *spot)
{
    spot->dir = NULL;
    return cp_platform_dir_close(&spot->own);
}

bool cp_tx_dir_make(const CpDirRef *parent, const char *name)
{
    CpDirRef child;
    const CpDirResult made = cp_platform_dir_make_at(parent, name);
    if (made == CP_DIR_EXISTS) {
        return (bool)(cp_platform_entry_kind_at(parent, name) == CP_ENTRY_DIR);
    }
    cp_platform_dir_init(&child);
    if (made != CP_DIR_OK || !cp_platform_dir_open_at(parent, name, &child)) {
        return false;
    }
    const bool moded = cp_platform_dir_mode_copy(parent, &child);
    const bool closed = cp_platform_dir_close(&child);
    return (bool)(moded && closed && cp_platform_dir_flush(parent));
}

/* Go down one directory. */
static CpTxSpotResult enter(CpTxSpot *spot, const char *name, bool make)
{
    CpDirRef next;
    const CpEntryKind kind = cp_platform_entry_kind_at(spot->dir, name);
    if (kind == CP_ENTRY_NONE && !make) {
        return CP_TX_SPOT_ABSENT;
    }
    cp_platform_dir_init(&next);
    if ((kind != CP_ENTRY_NONE && kind != CP_ENTRY_DIR)
        || (kind == CP_ENTRY_NONE && !cp_tx_dir_make(spot->dir, name))
        || !cp_platform_dir_open_at(spot->dir, name, &next)) {
        return CP_TX_SPOT_REFUSED;
    }
    const bool closed = cp_platform_dir_close(&spot->own);
    spot->own = next;
    spot->dir = &spot->own;
    return closed ? CP_TX_SPOT_OK : CP_TX_SPOT_REFUSED;
}

CpTxSpotResult cp_tx_spot_open(const CpDirRef *root, const char *path,
                               bool make, CpTxSpot *spot)
{
    size_t used = 0U;
    cp_platform_dir_init(&spot->own);
    spot->dir = root;
    spot->name[0] = '\0';
    if (!cp_is_relative_name(path)) {
        return CP_TX_SPOT_REFUSED;
    }
    for (size_t i = 0U; i < (size_t)CP_SHEET_FILE_CAP && path[i] != '\0'; ++i) {
        if (used + 1U >= sizeof spot->name) {
            return CP_TX_SPOT_REFUSED;
        }
        if (path[i] != '/') {
            spot->name[used] = path[i];
            used++;
            spot->name[used] = '\0';
            continue;
        }
        const CpTxSpotResult result = enter(spot, spot->name, make);
        if (result != CP_TX_SPOT_OK) {
            return result;
        }
        used = 0U;
        spot->name[0] = '\0';
    }
    return CP_TX_SPOT_OK;
}

/* Hash the open file, and write its bytes to the other file if there is one. */
static bool stream(CpPlatformFile *from, CpPlatformFile *to, // NOLINT(bugprone-easily-swappable-parameters)
                   char out[CP_SHA256_CAP])
{
    CpSha256 hash;
    cp_sha256_init(&hash);
    for (size_t i = 0U; i < (size_t)CHUNK_STEPS; ++i) {
        size_t got = 0U;
        if (cp_platform_file_read(from, chunk, sizeof chunk, &got)
            != CP_FILE_OK) {
            return false;
        }
        if (got == 0U) {
            cp_sha256_final(&hash, out);
            return true;
        }
        cp_sha256_update(&hash, chunk, got);
        if (to != NULL
            && cp_platform_file_write(to, chunk, got) != CP_FILE_OK) {
            return false;
        }
    }
    return false;
}

CpTxFileState cp_tx_file_read(const CpDirRef *dir, const char *name,
                              char hash[CP_SHA256_CAP])
{
    char found[CP_SHA256_CAP];
    CpPlatformFile file = {-1, NULL, false, {0}};
    const CpEntryKind kind = cp_platform_entry_kind_at(dir, name);
    hash[0] = '\0';
    if (kind == CP_ENTRY_NONE) {
        return CP_TX_FILE_ABSENT;
    }
    if (kind != CP_ENTRY_FILE
        || cp_platform_file_open_at(&file, dir, name) != CP_FILE_OK) {
        return CP_TX_FILE_OTHER;
    }
    const bool read = stream(&file, NULL, found);
    const bool closed = cp_platform_file_close(&file);
    return read && closed && cp_copy(hash, CP_SHA256_CAP, found)
        ? CP_TX_FILE_SAME : CP_TX_FILE_OTHER;
}

CpTxFileState cp_tx_file_state(const CpDirRef *dir, const char *name, // NOLINT(bugprone-easily-swappable-parameters)
                               const char *hash)
{
    char found[CP_SHA256_CAP];
    const CpTxFileState state = cp_tx_file_read(dir, name, found);
    return state == CP_TX_FILE_SAME && !cp_text_is(found, hash)
        ? CP_TX_FILE_OTHER : state;
}

/* The new file gets the permission bits of the file at the spot. */
static bool copy_mode(const CpTxSpot *mode, CpPlatformFile *to)
{
    CpPlatformFile file = {-1, NULL, false, {0}};
    if (mode == NULL) {
        return true;
    }
    if (cp_platform_file_open_at(&file, mode->dir, mode->name) != CP_FILE_OK) {
        return false;
    }
    const bool copied = cp_platform_file_mode_copy(&file, to);
    return (bool)(cp_platform_file_close(&file) && copied);
}

bool cp_tx_file_copy(const CpTxSpot *from, const CpDirRef *to,
                     const char *to_name, const char *hash, // NOLINT(bugprone-easily-swappable-parameters)
                     const CpTxSpot *mode)
{
    char found[CP_SHA256_CAP];
    CpPlatformFile source = {-1, NULL, false, {0}};
    CpPlatformFile target = {-1, NULL, false, {0}};
    if (cp_platform_file_open_at(&source, from->dir, from->name)
        != CP_FILE_OK) {
        return false;
    }
    if (cp_platform_file_create_at(&target, to, to_name) != CP_FILE_OK) {
        (void)cp_platform_file_close(&source);
        return false;
    }
    const bool good = (bool)(stream(&source, &target, found)
        && cp_text_is(found, hash) && copy_mode(mode, &target)
        && cp_platform_file_flush(&target));
    const bool closed = cp_platform_file_close(&target);
    return (bool)(cp_platform_file_close(&source) && closed && good);
}

bool cp_tx_file_put(const CpDirRef *dir, const char *name, const char *text, // NOLINT(bugprone-easily-swappable-parameters)
                    size_t length)
{
    CpPlatformFile file = {-1, NULL, false, {0}};
    if (cp_platform_file_create_at(&file, dir, name) != CP_FILE_OK) {
        return false;
    }
    const bool good = (bool)(cp_platform_file_write(&file, text, length)
                             == CP_FILE_OK && cp_platform_file_flush(&file));
    return (bool)(cp_platform_file_close(&file) && good);
}
