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
    char share[CP_PATH_CAP];
    char root[CP_PATH_CAP];
    char part[CP_PATH_CAP];
    char folder[CP_PATH_CAP];
    char file[CP_PATH_CAP];
    char sample[CP_PATH_CAP];
    char temporary[CP_PATH_CAP];
    char setting[CP_PATH_CAP];
    /* The answer when a directory or a library cannot be examined. */
    bool unsure;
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
 * be each directory of the list, so the answer is that of the caller. */
static bool has_ancestor(const Ancestors *list, const char *root)
{
    CpDirIdentity id = {0U, 0U};
    if (!cp_platform_path_identity(root, &id)) {
        return (bool)(guard.unsure
                      && cp_platform_entry_kind(root) != CP_ENTRY_NONE);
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
    guard.unsure = true;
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
        return guard.unsure;
    }
    if (!cp_platform_canonical(real, path)) {
        return (bool)(guard.unsure
                      && cp_platform_entry_kind(path) != CP_ENTRY_NONE);
    }
    if (symbols && !parent_of(real)) {
        return guard.unsure;
    }
    return has_ancestor(&guard.ancestors, real);
}

/* A table only adds the libraries that are behind a link. A table that cannot be
 * read, such as one of KiCad 9, adds nothing, and the directory is protected
 * without it. */
static bool in_table(const char *share, bool symbols)
{
    size_t length = 0U;
    if (!cp_path_join(guard.folder, share,
                      symbols ? "symbols" : "footprints")) {
        return guard.unsure;
    }
    if (has_ancestor(&guard.ancestors, guard.folder)) {
        return true;
    }
    if (!(symbols ? cp_adapter_symbol_paths(share, guard.file, guard.sample)
                  : cp_adapter_footprint_paths(share, guard.file,
                                               guard.sample))) {
        return guard.unsure;
    }
    if (cp_project_read_bounded(NULL, guard.file, guard.text,
                                (size_t)CP_MAX_TABLE_BYTES, &length)
            != CP_READ_OK
        || cp_klib_table_parse(guard.text, length, symbols, &guard.table)
            != CP_KLIB_OK) {
        return false;
    }
    for (size_t i = 0U; i < guard.table.count; ++i) {
        const CpKlibRow *row = &guard.table.rows[i];
        if (row->supported && in_library(guard.folder, row->file, symbols)) {
            return true;
        }
    }
    return false;
}

/* A link to 3D models without a target adds nothing. */
static bool in_models(const char *share)
{
    CpDirIdentity id = {0U, 0U};
    if (!cp_path_join(guard.part, share, "3dmodels")) {
        return guard.unsure;
    }
    return (bool)((cp_platform_entry_kind(guard.part) != CP_ENTRY_LINK
                   || cp_platform_path_identity(guard.part, &id))
                  && has_ancestor(&guard.ancestors, guard.part));
}

/* Each KiCad installs one of these, also without its library packages. The data
 * directory of a user, ~/.local/share/kicad, has them one level lower. A name
 * without an answer counts as there. */
static bool is_installed(const char *share)
{
    static const char *const names[] = {
        "template", "symbols", "footprints", "3dmodels"
    };
    for (size_t i = 0U; i < sizeof names / sizeof names[0]; ++i) {
        if (!cp_path_join(guard.part, share, names[i])
            || cp_platform_entry_kind(guard.part) != CP_ENTRY_NONE) {
            return true;
        }
    }
    return false;
}

static bool in_template(const char *share)
{
    return cp_path_join(guard.part, share, "template")
        ? has_ancestor(&guard.ancestors, guard.part) : guard.unsure;
}

static bool in_share(const char *share)
{
    if (share[0] == '\0') {
        return false;
    }
    return (bool)(has_ancestor(&guard.ancestors, share)
                  || in_template(share) || in_models(share)
                  || in_table(share, true) || in_table(share, false));
}

/* Remove the last name of a path. PATH and KICAD_CLI can have each separator of
 * the platform, and "/." at the end is no name. False for the top directory. */
static bool cut_name(char *path)
{
    size_t end = 0U;
    while (path[end] != '\0') {
        end++;
    }
    while (end > 0U
           && (cp_platform_is_path_separator(path[end - 1U])
               || (end > 1U && path[end - 1U] == '.'
                   && cp_platform_is_path_separator(path[end - 2U])))) {
        end--;
    }
    while (end > 0U && !cp_platform_is_path_separator(path[end - 1U])) {
        end--;
    }
    if (end == 0U) {
        return false;
    }
    path[end] = '\0';
    return true;
}

/* guard.root is the directory above that of the program. */
static bool in_place(const CpCandidate *item, const char *place)
{
    if (!cp_path_join(guard.share, guard.root, place)) {
        return guard.unsure;
    }
    return (bool)(!cp_text_is(guard.share, item->library_root)
                  && is_installed(guard.share) && in_share(guard.share));
}

/* KICAD_SHARE replaces only the libraries that a command reads. A program has
 * its own ones beside its directory, and the name of the directory does not
 * matter. A program without installed libraries there protects nothing. */
static bool beside_program(const CpCandidate *item, bool link)
{
    static const char *const places[] = {
        "share/kicad", "SharedSupport", "Resources/kicad"
    };
    if (!cp_copy(guard.root, sizeof guard.root,
                 link ? item->launch_path : item->path)
        || !cut_name(guard.root)) {
        return false;
    }
    /* The parent of the top directory is the top directory. */
    (void)cut_name(guard.root);
    for (size_t i = 0U; i < sizeof places / sizeof places[0]; ++i) {
        if (in_place(item, places[i])) {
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

/* Examine each installation of the list. */
static bool in_candidates(const CpToolchain *toolchain)
{
    for (size_t i = 0U; i < toolchain->candidate_count; ++i) {
        const CpCandidate *item = &toolchain->candidates[i];
        const char *share = item->library_root;
        bool seen = false;
        for (size_t k = 0U; k < i && !seen; ++k) {
            seen = cp_text_is(toolchain->candidates[k].library_root, share);
        }
        /* Only a person names a directory of another form, with KICAD_SHARE. */
        seen = (bool)(seen || (!toolchain->has_explicit_share
                               && !is_installed(share)));
        /* A link and the real program can be in different directories. */
        if ((!seen && in_share(share)) || beside_program(item, false)
            || (!cp_text_is(item->path, item->launch_path)
                && beside_program(item, true))) {
            return true;
        }
    }
    return false;
}

bool cp_guard_in_libraries(const CpToolchain *toolchain, const char *directory)
{
    guard.unsure = true;
    if (toolchain == NULL || directory == NULL) {
        return true;
    }
    /* An installation that is not in the list has libraries too. An empty list
     * says that no search found the selected installation. */
    if (toolchain->limit_exceeded || toolchain->search_failed
        || toolchain->candidate_count == 0U) {
        return true;
    }
    return (bool)(!list_ancestors(directory, &guard.ancestors)
                  || in_candidates(toolchain));
}

bool cp_guard_in_known_libraries(const CpToolchain *toolchain,
                                 const char *directory)
{
    guard.unsure = false;
    return (bool)(toolchain != NULL && directory != NULL
                  && list_ancestors(directory, &guard.ancestors)
                  && in_candidates(toolchain));
}

static bool refuse_temporary(CpError *error)
{
    cp_error_set(error, CP_STATUS_INPUT, "invalid_input",
        "invalid_destination",
        "The directory for temporary files must be outside the installed KiCad libraries. A library directory that cannot be examined gives the same result.",
        "Set TMPDIR, TMP and TEMP to a directory outside the KiCad libraries.");
    return false;
}

bool cp_guard_private(const CpToolchain *toolchain, const char *directory,
                      CpError *error)
{
    return (bool)(cp_toolchain_is_complete(toolchain, error)
                  && (!cp_guard_in_libraries(toolchain, directory)
                      || refuse_temporary(error)));
}

bool cp_guard_temporary(const CpToolchain *toolchain, CpError *error)
{
    static const char *const names[] = {"TMPDIR", "TMP", "TEMP"};
    if (!cp_toolchain_is_complete(toolchain, error)) {
        return false;
    }
    if (!cp_platform_temp_directory(guard.temporary)) {
        guard.temporary[0] = '\0';
    } else if (cp_guard_in_libraries(toolchain, guard.temporary)) {
        return refuse_temporary(error);
    }
    for (size_t i = 0U; i < sizeof names / sizeof names[0]; ++i) {
        if (cp_platform_env_get(names[i], guard.setting, sizeof guard.setting)
                == CP_ENV_OK
            && guard.setting[0] != '\0'
            && cp_platform_canonical(guard.part, guard.setting)
            && !cp_text_is(guard.part, guard.temporary)
            && cp_copy(guard.temporary, sizeof guard.temporary, guard.part)
            && cp_guard_in_libraries(toolchain, guard.temporary)) {
            return refuse_temporary(error);
        }
    }
    return true;
}
