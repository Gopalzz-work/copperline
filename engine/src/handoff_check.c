#include "handoff_internal.h"
#include "copperline/copperline.h"
#include "inspect.h"
#include "text.h"

/* Examine a package again: its files, its list, its review and its mark. */

static bool find_package(CpHandoff *h, const char *input)
{
    char parent[CP_PATH_CAP];
    if (cp_platform_path_ok(input) && cp_platform_canonical(h->root, input)
        && cp_platform_path_kind(h->root) == CP_FS_DIR
        && cp_path_split_parent(parent, h->name, h->root)) {
        return true;
    }
    h->root[0] = '\0';
    return cp_handoff_refuse(h, CP_STATUS_INPUT, "missing_package",
        "The package is not a directory that exists.",
        "Name the directory that 'copperline generate handoff' made.");
}

static bool read_list(CpHandoff *h)
{
    char path[CP_PATH_CAP];
    size_t length = 0U;
    if (!cp_path_join(path, h->root, CP_HANDOFF_LIST)
        || cp_platform_entry_kind(path) != CP_ENTRY_FILE
        || cp_project_read_bounded(h->root, path, h->text,
               (size_t)CP_HANDOFF_LIST_BYTES, &length) != CP_READ_OK) {
        return cp_handoff_refuse(h, CP_STATUS_GATE, "missing_list",
            "The directory has no " CP_HANDOFF_LIST ", so it is not a complete package. An interrupted run leaves such a directory.",
            "Write a new package with 'copperline generate handoff'.");
    }
    return cp_handoff_parse(h->text, length, &h->list, &h->error);
}

/* The bytes of each file in the list. */
static void check_listed(CpHandoff *h)
{
    static const char *const derived[] = {CP_HANDOFF_PAGE, CP_HANDOFF_MATRIX};
    for (size_t i = 0U; i < h->list.files.count; ++i) {
        const CpHandoffFile *file = &h->list.files.files[i];
        char path[CP_PATH_CAP];
        char hash[CP_SHA256_CAP];
        if (!cp_path_join(path, h->root, file->path)
            || cp_platform_entry_kind(path) != CP_ENTRY_FILE) {
            cp_handoff_problem(h, "file_missing", file->path);
        } else if (!cp_project_file_hash(h->root, path, hash)
                   || !cp_text_is(hash, file->hash)) {
            cp_handoff_problem(h, "file_changed", file->path);
        }
    }
    for (size_t i = 0U; i < sizeof derived / sizeof derived[0]; ++i) {
        if (cp_handoff_find(&h->list.files, derived[i])
            == h->list.files.count) {
            cp_handoff_problem(h, "file_not_listed", derived[i]);
        }
    }
    if (!h->list.approved
        && cp_handoff_find(&h->list.files, CP_HANDOFF_DRAFT)
            == h->list.files.count) {
        cp_handoff_problem(h, "file_not_listed", CP_HANDOFF_DRAFT);
    }
}

/* No other file can have the role "derived". */
static bool is_derived_entry(const CpHandoffFile *file)
{
    return (bool)(cp_text_is(file->role, CP_HANDOFF_DERIVED)
                  && (cp_text_is(file->path, CP_HANDOFF_PAGE)
                      || cp_text_is(file->path, CP_HANDOFF_MATRIX)
                      || cp_text_is(file->path, CP_HANDOFF_DRAFT)));
}

/* The review and the list must name the same files. */
static void compare_lists(CpHandoff *h)
{
    for (size_t i = 0U; i < h->files.count; ++i) {
        const CpHandoffFile *file = &h->files.files[i];
        if (cp_handoff_find(&h->list.files, file->path)
            == h->list.files.count) {
            cp_handoff_problem(h, "file_not_listed", file->path);
        }
    }
    for (size_t i = 0U; i < h->list.files.count; ++i) {
        const CpHandoffFile *file = &h->list.files.files[i];
        if (!is_derived_entry(file)
            && cp_handoff_find(&h->files, file->path) == h->files.count) {
            cp_handoff_problem(h, "file_not_in_review", file->path);
        }
    }
}

/* A file of the list, a directory above one, or the history of the decisions. */
static bool entry_known(const CpHandoff *h, const char *path)
{
    char decisions[CP_NAME_CAP];
    if (cp_text_is(path, CP_HANDOFF_LIST)
        || (cp_handoff_decisions(&h->review, decisions)
            && cp_text_is(path, decisions))) {
        return true;
    }
    for (size_t i = 0U; i < h->list.files.count; ++i) {
        const char *listed = h->list.files.files[i].path;
        size_t k = 0U;
        while (path[k] != '\0' && listed[k] == path[k]) {
            k++;
        }
        if (path[k] == '\0' && (listed[k] == '\0' || listed[k] == '/')) {
            return true;
        }
    }
    return false;
}

/* One directory can have each file of the package. More entries are not from
 * Copperline: a decision directory and the files of a person. */
enum { ENTRIES = CP_HANDOFF_MAX_FILES + 128 };

/* The review covers each file of the project except the local files and the
 * history of the KiCad window. So the project needs no second examination.
 * directory is relative, and empty for the package itself. */
static void check_directory(CpHandoff *h, const char *directory)
{
    /* Too large for the stack. The engine has one thread. */
    static char names[ENTRIES][CP_NAME_CAP];
    char path[CP_PATH_CAP];
    char entry[CP_SHEET_FILE_CAP];
    size_t count = 0U;
    const bool found = directory[0] == '\0'
        ? cp_copy(path, sizeof path, h->root)
        : cp_path_join(path, h->root, directory);
    if (!found || cp_platform_is_within(h->review.project, path)
        || cp_platform_entry_kind(path) != CP_ENTRY_DIR) {
        /* The files below it have a problem already. */
        return;
    }
    if (cp_platform_list_names(path, names, (size_t)ENTRIES, &count) != CP_SCAN_OK) {
        cp_handoff_problem(h, "unreadable_directory", directory);
        return;
    }
    for (size_t i = 0U; i < count; ++i) {
        CpText text;
        cp_text_init(&text, entry, sizeof entry);
        cp_text_add(&text, directory);
        cp_text_add(&text, directory[0] == '\0' ? "" : "/");
        cp_text_add(&text, names[i]);
        if (text.failed || !entry_known(h, entry)) {
            cp_handoff_problem(h, "unknown_file", text.failed ? names[i]
                                                              : entry);
        }
    }
}

/* True if an earlier file of the list is in the same directory. */
static bool directory_seen(const CpHandoff *h, size_t index, size_t length) // NOLINT(bugprone-easily-swappable-parameters)
{
    const char *path = h->list.files.files[index].path;
    for (size_t i = 0U; i < index; ++i) {
        const char *other = h->list.files.files[i].path;
        size_t k = 0U;
        while (k < length && other[k] == path[k]) {
            k++;
        }
        if (k == length && other[k] == '/') {
            return true;
        }
    }
    return false;
}

/* Examines each directory of one listed path that no earlier path has. */
static void check_directories(CpHandoff *h, size_t index)
{
    const char *path = h->list.files.files[index].path;
    char directory[CP_SHEET_FILE_CAP];
    for (size_t k = 0U; path[k] != '\0'; ++k) {
        directory[k] = path[k];
        if (path[k] == '/' && !directory_seen(h, index, k)) {
            directory[k] = '\0';
            check_directory(h, directory);
            directory[k] = '/';
        }
    }
}

static void check_entries(CpHandoff *h)
{
    check_directory(h, "");
    for (size_t i = 0U; i < h->list.files.count; ++i) {
        check_directories(h, i);
    }
}

static void check_claims(CpHandoff *h)
{
    if (!cp_text_is(h->list.manifest, h->review.manifest)) {
        cp_handoff_problem(h, "manifest_changed", h->review.name);
    }
    if (!cp_text_is(h->list.project,
                    h->review.inputs[CP_REVIEW_IN_DESIGN].path)) {
        cp_handoff_problem(h, "list_differs", "project");
    }
    if (h->review.log.damaged) {
        cp_handoff_problem(h, "history_damaged", h->review.log.problem);
    }
    if (h->list.complete != h->complete) {
        cp_handoff_problem(h, "list_differs", "complete");
    }
    /* A package without a valid approval never keeps this mark. */
    if (h->list.approved && !h->approved) {
        cp_handoff_problem(h, "approval_not_valid", h->review.name);
    }
}

static bool compare_derived(CpHandoff *h, const char *name, size_t length, // NOLINT(bugprone-easily-swappable-parameters)
                            const char *hash)
{
    char path[CP_PATH_CAP];
    char found[CP_SHA256_CAP];
    (void)length;
    if (!cp_path_join(path, h->root, name)
        || !cp_project_file_hash(h->root, path, found)
        || !cp_text_is(found, hash)) {
        cp_handoff_problem(h, "content_differs", name);
    }
    return true;
}

/* A person reads the page and the matrix, and the digests in the list do not
 * protect them. So make each of them again. A package with another problem is
 * already refused, and its derived files would differ too. */
static bool check_derived(CpHandoff *h)
{
    if (h->problem_count > 0U) {
        return true;
    }
    if (!cp_text_is(h->list.engine, COPPERLINE_VERSION)) {
        cp_handoff_problem(h, "other_version", h->list.engine);
        return true;
    }
    h->mark = h->list.approved;
    return cp_handoff_derive_all(h, compare_derived);
}

static bool check_package(CpHandoff *h, const CpHandoffRequest *request,
                          const CpAuthoritySource *source)
{
    char path[CP_PATH_CAP];
    if (!find_package(h, request->input) || !read_list(h)) {
        return false;
    }
    check_listed(h);
    if (!cp_path_join(path, h->root, h->list.review)) {
        return cp_handoff_refuse(h, CP_STATUS_INPUT, "limit_exceeded",
            "The path of the package is too long.", "Use a shorter path.");
    }
    if (!cp_review_read(path, source, &h->review)) {
        cp_handoff_problem(h, "review_not_valid", h->review.error.reason);
        h->error = h->review.error;
        h->error.status = CP_STATUS_GATE;
        return false;
    }
    if (!cp_handoff_collect(h)) {
        return false;
    }
    compare_lists(h);
    check_entries(h);
    check_claims(h);
    return check_derived(h);
}

CpStatus cp_handoff_check(const CpHandoffRequest *request,
                          const CpAuthoritySource *source, CpHandoff *h)
{
    if (request == NULL || request->input == NULL || h == NULL) {
        return CP_STATUS_INTERNAL;
    }
    cp_handoff_start(h, false);
    if (!check_package(h, request, source)) {
        return h->error.status;
    }
    if (h->problem_count > 0U || !h->complete) {
        (void)cp_handoff_refuse(h, CP_STATUS_GATE, h->problem_count > 0U
                ? "handoff_not_valid" : "incomplete_handoff",
            h->problem_count > 0U
                ? "The package is not the one that Copperline wrote. See 'problems'."
                : "The package is not complete. See 'missing' and 'blocking'.",
            "Do not use this package. Correct the source, and write a new package with 'copperline generate handoff'.");
    } else if (request->require_approved
               && !(h->approved && h->list.approved)) {
        (void)cp_handoff_refuse(h, CP_STATUS_GATE, "not_approved",
            h->approved
                ? "The revision is approved, but this package has the mark of a draft."
                : "This package is a draft. No valid approval of a person covers this exact manifest on this computer.",
            h->approved
                ? "Write a new package from this one with 'copperline generate handoff ... --require approved'."
                : "A person reviews the package and signs the exact manifest. See docs/package.md.");
    }
    return h->error.status;
}
