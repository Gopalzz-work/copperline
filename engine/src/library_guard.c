#include "library_guard.h"
#include "inspect.h"
#include "kicad_adapter.h"
#include "kicad_library.h"
#include "platform/platform.h"
#include "text.h"

enum {
    MAX_ANCESTORS = CP_PATH_CAP / 2
};

typedef struct {
    CpDirIdentity items[MAX_ANCESTORS];
    size_t count;
} Ancestors;

typedef struct {
    Ancestors ancestors;
    CpKlibTable table;
    char text[CP_MAX_TABLE_BYTES + 1];
    char own[CP_PATH_CAP];
} Guard;

/* Too large for the stack. One process runs one command. */
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
static Guard guard;

/* The parent of a canonical path. False for the top directory. */
static bool parent_of(char path[CP_PATH_CAP])
{
    char next[CP_PATH_CAP];
    if (!cp_path_dirname(next, path)) {
        return false;
    }
    /* C: is the current directory of the drive, and C:/ is its top. */
    if (next[1] == ':' && next[2] == '\0' && !cp_append(next, sizeof next, "/")) {
        return false;
    }
    if (cp_text_is(next, path)) {
        return false;
    }
    return cp_copy(path, CP_PATH_CAP, next);
}

/* The directory and each directory above it. One that has no identity cannot
 * be a protected directory, because a protected directory has one. */
static bool list_ancestors(const char *directory, Ancestors *out)
{
    char path[CP_PATH_CAP];
    out->count = 0U;
    if (!cp_copy(path, sizeof path, directory)
        || !cp_platform_path_identity(path, &out->items[0])) {
        return false;
    }
    out->count = 1U;
    while (parent_of(path)) {
        if (out->count >= (size_t)MAX_ANCESTORS) {
            return false;
        }
        if (cp_platform_path_identity(path, &out->items[out->count])) {
            out->count++;
        }
    }
    return true;
}

/* A path without an entry protects nothing. An entry without an identity can
 * be each directory of the list, so the answer is the safe one. */
static bool has_ancestor(const Ancestors *list, const char *root)
{
    CpDirIdentity id = {0U, 0U};
    if (!cp_platform_path_identity(root, &id)) {
        return (bool)(cp_platform_entry_kind(root) != CP_ENTRY_NONE);
    }
    for (size_t i = 0U; i < list->count; ++i) {
        if (list->items[i].part1 == id.part1
            && list->items[i].part2 == id.part2) {
            return true;
        }
    }
    return false;
}

bool cp_guard_is_inside(const char *root, const char *directory)
{
    if (root == NULL || directory == NULL || root[0] == '\0') {
        return false;
    }
    /* Without the identities the answer must be the safe one. */
    return (bool)(!list_ancestors(directory, &guard.ancestors)
                  || has_ancestor(&guard.ancestors, root));
}

/* A symbol library is a file, and a footprint library is a directory. The
 * canonical path follows a link of the library. */
static bool in_library(const char *folder, const char *file, bool symbols) // NOLINT(bugprone-easily-swappable-parameters)
{
    char path[CP_PATH_CAP];
    char real[CP_PATH_CAP];
    if (!cp_path_join(path, folder, file)) {
        return true;
    }
    if (!cp_platform_canonical(real, path)) {
        return (bool)(cp_platform_entry_kind(path) != CP_ENTRY_NONE);
    }
    return (bool)((symbols && !parent_of(real))
                  || has_ancestor(&guard.ancestors, real));
}

/* An installation can have no table. A table that is there but cannot be read
 * completely can name a library behind any directory. */
static bool in_table(const char *share, bool symbols)
{
    char table[CP_PATH_CAP];
    char sample[CP_PATH_CAP];
    char folder[CP_PATH_CAP];
    size_t length = 0U;
    if (!cp_path_join(folder, share, symbols ? "symbols" : "footprints")
        || has_ancestor(&guard.ancestors, folder)
        || !(symbols ? cp_adapter_symbol_paths(share, table, sample)
                     : cp_adapter_footprint_paths(share, table, sample))) {
        return true;
    }
    if (cp_platform_entry_kind(table) == CP_ENTRY_NONE) {
        return false;
    }
    if (cp_project_read_bounded(NULL, table, guard.text,
                                (size_t)CP_MAX_TABLE_BYTES, &length)
            != CP_READ_OK
        || cp_klib_table_parse(guard.text, length, symbols, &guard.table)
            != CP_KLIB_OK) {
        return true;
    }
    for (size_t i = 0U; i < guard.table.count; ++i) {
        const CpKlibRow *row = &guard.table.rows[i];
        if (row->supported && in_library(folder, row->file, symbols)) {
            return true;
        }
    }
    return false;
}

static bool in_share(const char *share)
{
    char path[CP_PATH_CAP];
    if (share[0] == '\0') {
        return false;
    }
    return (bool)(has_ancestor(&guard.ancestors, share)
                  || !cp_path_join(path, share, "template")
                  || has_ancestor(&guard.ancestors, path)
                  || !cp_path_join(path, share, "3dmodels")
                  || has_ancestor(&guard.ancestors, path)
                  || in_table(share, true) || in_table(share, false));
}

/* KICAD_SHARE replaces only the libraries that a command reads. A program has
 * its own ones beside its directory, and the name of the directory does not
 * matter. A program without such a directory protects nothing. */
static bool beside_program(const CpCandidate *item, bool link)
{
    static const char *const places[] = {
        "share/kicad", "SharedSupport", "Resources/kicad"
    };
    char root[CP_PATH_CAP];
    if (!cp_copy(root, sizeof root, link ? item->launch_path : item->path)
        || !parent_of(root)) {
        return false;
    }
    /* The parent of the top directory is the top directory. */
    (void)parent_of(root);
    for (size_t i = 0U; i < sizeof places / sizeof places[0]; ++i) {
        if (!cp_path_join(guard.own, root, places[i])
            || (!cp_text_is(guard.own, item->library_root)
                && in_share(guard.own))) {
            return true;
        }
    }
    return false;
}

bool cp_guard_opened(const CpDirRef *directory)
{
    CpDirIdentity id = {0U, 0U};
    const CpDirIdentity *checked = &guard.ancestors.items[0];
    return (bool)(guard.ancestors.count > 0U
                  && cp_platform_dir_identity_ref(directory, &id)
                  && id.part1 == checked->part1 && id.part2 == checked->part2);
}

bool cp_guard_in_libraries(const CpToolchain *toolchain, const char *directory)
{
    if (toolchain == NULL || directory == NULL) {
        return true;
    }
    /* An installation that is not in the list has libraries too. An empty list
     * says that no search found the selected installation. */
    if (toolchain->limit_exceeded || toolchain->search_failed
        || toolchain->candidate_count == 0U) {
        return true;
    }
    if (!list_ancestors(directory, &guard.ancestors)) {
        return true;
    }
    for (size_t i = 0U; i < toolchain->candidate_count; ++i) {
        const CpCandidate *item = &toolchain->candidates[i];
        const char *share = item->library_root;
        bool seen = false;
        for (size_t k = 0U; k < i && !seen; ++k) {
            seen = cp_text_is(toolchain->candidates[k].library_root, share);
        }
        /* A link and the real program can be in different directories. */
        if ((!seen && in_share(share)) || beside_program(item, false)
            || (!cp_text_is(item->path, item->launch_path)
                && beside_program(item, true))) {
            return true;
        }
    }
    return false;
}
