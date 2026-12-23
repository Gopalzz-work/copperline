#include "preview_files.h"
#include "library_guard.h"
#include "platform/platform.h"
#include "preview_binding.h"
#include "project_files.h"
#include "text.h"

static const char marker_text[] =
    "This directory is a preview that Copperline made. The project in \"project\"\n"
    "opens in KiCad. Changes here do not go to your project. A new preview at\n"
    "this place replaces the directory.\n";

static bool refuse(CpError *error, CpStatus status, const char *reason, // NOLINT(bugprone-easily-swappable-parameters)
                   const char *message, const char *recovery)
{
    cp_error_set(error, status, status == CP_STATUS_INPUT ? "invalid_input"
                                                          : "io_error",
                 reason, message, recovery);
    return false;
}

static bool write_failed(CpError *error)
{
    return refuse(error, CP_STATUS_INTERNAL, "write_failed",
        "A file of the preview cannot be written.",
        "Check the free space and the permissions of the directory of the preview.");
}

/* Place */

bool cp_preview_path(const CpPreviewPlace *place, char out[CP_PATH_CAP],
                     CpError *error)
{
    char parent[CP_PATH_CAP];
    char canonical[CP_PATH_CAP];
    char local[CP_PATH_CAP] = "./";
    char name[CP_NAME_CAP];
    bool good = false;
    if (place == NULL || out == NULL || error == NULL) {
        return false;
    }
    if (place->given == NULL) {
        good = (bool)(cp_copy(out, CP_PATH_CAP, place->project)
                      && cp_append(out, CP_PATH_CAP, place->suffix));
    } else {
        /* A name without a directory is in the working directory. */
        good = (bool)(cp_path_split_parent(parent, name, place->given)
                      || (cp_append(local, sizeof local, place->given)
                          && cp_path_split_parent(parent, name, local)));
        good = (bool)(good && cp_platform_path_ok(place->given)
                      && cp_platform_canonical(canonical, parent)
                      && cp_path_join(out, canonical, name)
                      && !cp_guard_is_inside(place->project, canonical));
    }
    if (!good || cp_platform_is_within(place->project, out)) {
        return refuse(error, CP_STATUS_INPUT, "invalid_preview",
            "The preview must be a directory outside the project, below an existing directory.",
            "Name another directory with --preview.");
    }
    return true;
}

static bool starts_with(const char *text, const char *start) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t i = 0U;
    while (start[i] != '\0' && start[i] == text[i]) {
        i++;
    }
    return (bool)(start[i] == '\0');
}

/* The bytes of the first file prove who made the directory. With partial, a
 * power failure can have cut them. */
static bool has_marker(const char *path, bool partial)
{
    CpPlatformFile file = {-1, NULL, false, {0}};
    char name[CP_PATH_CAP];
    char text[sizeof marker_text + 1U];
    size_t got = 0U;
    size_t used = 0U;
    if (!cp_path_join(name, path, CP_PREVIEW_MARKER)
        || cp_platform_entry_kind(name) != CP_ENTRY_FILE
        || cp_platform_file_open(&file, path, name) != CP_FILE_OK) {
        return false;
    }
    for (size_t i = 0U; i < sizeof text && used < sizeof text - 1U; ++i) {
        if (cp_platform_file_read(&file, &text[used], sizeof text - 1U - used,
                                  &got) != CP_FILE_OK || got == 0U) {
            break;
        }
        used += got;
    }
    text[used] = '\0';
    return (bool)(cp_platform_file_close(&file)
                  && (cp_text_is(text, marker_text)
                      || (partial && starts_with(marker_text, text))));
}

/* Only entries of a preview, and the first file. A stop can come before the
 * first file, so an empty directory is also an earlier preview. */
static bool is_ours(const char *path)
{
    static const char *const known[] = {CP_PREVIEW_MARKER, CP_PREVIEW_FILE,
        CP_PREVIEW_REPORT, CP_PREVIEW_PROJECT,
        "project.copperline-stage", "evidence.json", "converted",
        "converted.copperline-stage"};
    enum { KNOWN = sizeof known / sizeof known[0] };
    char names[KNOWN + 1][CP_NAME_CAP];
    size_t count = 0U;
    if (cp_platform_list_names(path, names, (size_t)KNOWN + 1U, &count)
        != CP_SCAN_OK) {
        return false;
    }
    for (size_t i = 0U; i < count; ++i) {
        size_t k = 0U;
        while (k < (size_t)KNOWN && !cp_text_is(names[i], known[k])) {
            k++;
        }
        if (k == (size_t)KNOWN) {
            return false;
        }
    }
    return (bool)(count == 0U || has_marker(path, (bool)(count == 1U)));
}

/* A preview without a binding is one that an interruption left. */
static bool is_unchanged(const char *path)
{
    static CpProjectFiles files; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    CpPreviewBinding binding;
    CpError ignored;
    char project[CP_PATH_CAP];
    char name[CP_PATH_CAP];
    if (!cp_path_join(name, path, CP_PREVIEW_FILE)
        || !cp_path_join(project, path, CP_PREVIEW_PROJECT)) {
        return false;
    }
    cp_error_clear(&ignored);
    if (cp_platform_entry_kind(name) == CP_ENTRY_NONE) {
        return (bool)(cp_platform_entry_kind(project) == CP_ENTRY_NONE
                      || (cp_project_files_read(project, &files, &ignored)
                          && files.lock[0] == '\0'));
    }
    return (bool)(cp_preview_load(path, &binding, &ignored)
                  && cp_project_files_read(project, &files, &ignored)
                  && files.lock[0] == '\0'
                  && cp_text_is(files.digest, binding.output));
}

static bool remove_earlier(const char *path, bool by_default, CpError *error)
{
    CpDirIdentity identity = {0U, 0U};
    const CpEntryKind kind = cp_platform_entry_kind(path);
    if (kind == CP_ENTRY_NONE) {
        return true;
    }
    if (!by_default || kind != CP_ENTRY_DIR
        || !cp_platform_dir_identity(path, &identity) || !is_ours(path)) {
        return refuse(error, CP_STATUS_INPUT, "preview_exists",
            "The place of the preview is in use. Copperline replaces only its own earlier preview at the default place.",
            "Name a new directory with --preview, or move the existing one away.");
    }
    if (!is_unchanged(path)) {
        return refuse(error, CP_STATUS_INPUT, "preview_in_use",
            "The earlier preview was changed or is damaged, or KiCad has it open.",
            "Close KiCad and save the changes elsewhere. Then remove the directory of the preview, or name another one with --preview.");
    }
    return (bool)(cp_platform_remove_owned_tree(path, &identity)
        || refuse(error, CP_STATUS_INTERNAL, "cleanup_failed",
            "The earlier preview cannot be removed.",
            "Remove the directory of the preview, and run the command again."));
}

bool cp_preview_create(const CpPreviewPlace *place, char path[CP_PATH_CAP],
                       CpError *error)
{
    char canonical[CP_PATH_CAP];
    if (!cp_preview_path(place, path, error)
        || !remove_earlier(path, (bool)(place->given == NULL), error)) {
        return false;
    }
    if (cp_platform_mkdir(path) != CP_DIR_OK
        || !cp_platform_canonical(canonical, path)
        || !cp_copy(path, CP_PATH_CAP, canonical)) {
        return refuse(error, CP_STATUS_INTERNAL, "write_failed",
            "The directory of the preview cannot be made.",
            "Name a directory that you can write with --preview.");
    }
    return cp_preview_put(path, CP_PREVIEW_MARKER, marker_text,
                          sizeof marker_text - 1U, error);
}

bool cp_preview_discard(const char *path, CpError *error)
{
    CpDirIdentity identity = {0U, 0U};
    const bool good = (bool)(cp_platform_dir_identity(path, &identity)
        && has_marker(path, false)
        && cp_platform_remove_owned_tree(path, &identity));
    return (bool)(good || refuse(error, CP_STATUS_INTERNAL, "cleanup_failed",
        "The incomplete preview cannot be removed.",
        "Remove the directory of the preview, and run the command again."));
}

/* Files */

/* Make each directory of the name that does not exist. */
static bool make_parents(const char *root, const char *name) // NOLINT(bugprone-easily-swappable-parameters)
{
    char part[CP_SHEET_FILE_CAP];
    char path[CP_PATH_CAP];
    for (size_t i = 0U; name[i] != '\0' && i + 1U < sizeof part; ++i) {
        part[i] = name[i];
        if (name[i] != '/') {
            continue;
        }
        part[i] = '\0';
        if (!cp_path_join(path, root, part)
            || (cp_platform_entry_kind(path) != CP_ENTRY_DIR
                && cp_platform_mkdir(path) != CP_DIR_OK)) {
            return false;
        }
        part[i] = '/';
    }
    return true;
}

bool cp_preview_put(const char *root, const char *name, const char *text,
                    size_t length, CpError *error)
{
    char path[CP_PATH_CAP];
    CpPlatformFile file = {-1, NULL, false, {0}};
    if (root == NULL || !cp_is_relative_name(name) || text == NULL
        || error == NULL) {
        return false;
    }
    if (!cp_path_join(path, root, name) || !make_parents(root, name)
        || (cp_platform_entry_kind(path) == CP_ENTRY_FILE
            && !cp_platform_unlink(path))
        || cp_platform_file_create(&file, root, path) != CP_FILE_OK) {
        return write_failed(error);
    }
    const CpFileResult wrote = cp_platform_file_write(&file, text, length);
    return (bool)((cp_platform_file_close(&file) && wrote == CP_FILE_OK)
                  || write_failed(error));
}

bool cp_preview_take(const char *root, const char *name, CpError *error)
{
    char path[CP_PATH_CAP];
    return (bool)((cp_is_relative_name(name)
                   && cp_path_join(path, root, name)
                   && cp_platform_entry_kind(path) == CP_ENTRY_FILE
                   && cp_platform_unlink(path))
                  || write_failed(error));
}

bool cp_preview_unlock(const char *root, CpError *error)
{
    static CpProjectFiles files; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    for (size_t i = 0U; i <= (size_t)CP_MAX_TREE_FILES; ++i) {
        if (!cp_project_files_read(root, &files, error)) {
            return false;
        }
        if (files.lock[0] == '\0') {
            return true;
        }
        if (!cp_preview_take(root, files.lock, error)) {
            return false;
        }
    }
    return write_failed(error);
}

/* Report */

typedef struct {
    CpPlatformFile file;
    CpSha256 hash;
} Output;

static bool emit(void *context, const char *data, size_t length)
{
    Output *output = context;
    cp_sha256_update(&output->hash, data, length);
    return (bool)(cp_platform_file_write(&output->file, data, length)
                  == CP_FILE_OK);
}

bool cp_preview_report(const char *directory, CpPreviewWrite write,
                       const void *context, char hash[CP_SHA256_CAP],
                       CpError *error)
{
    char path[CP_PATH_CAP];
    char block[4096];
    CpSink sink;
    Output output = {{-1, NULL, false, {0}}, {{0U}, {0U}, 0U, 0U}};
    if (directory == NULL || write == NULL || hash == NULL || error == NULL) {
        return false;
    }
    cp_sha256_init(&output.hash);
    if (!cp_path_join(path, directory, CP_PREVIEW_REPORT)
        || cp_platform_file_create(&output.file, directory, path)
            != CP_FILE_OK) {
        return write_failed(error);
    }
    cp_sink_blocks(&sink, block, sizeof block, emit, &output);
    const bool good = (bool)(write(context, &sink) && cp_sink_flush(&sink));
    if (!cp_platform_file_close(&output.file) || !good) {
        return write_failed(error);
    }
    cp_sha256_final(&output.hash, hash);
    return true;
}
