#include <stdint.h>
#include "roundtrip.h"
#include "library_convert.h"
#include "library_guard.h"
#include "platform/platform.h"
#include "project_files.h"
#include "sexpr.h"
#include "text.h"

typedef struct {
    char files[CP_MAX_TREE_FILES][CP_SHEET_FILE_CAP];
    size_t file_count;
    char dirs[CP_MAX_PROJECT_DIRS + 1U][CP_SHEET_FILE_CAP];
    size_t dir_count;
    unsigned long long total_bytes;
    bool board_present;
} ProjectTree;

typedef struct {
    uint64_t xor_hash;
    uint64_t sum_hash;
    uint64_t sheet_items;
    uint64_t part_items;
    uint64_t label_items;
} SemanticDigest;

typedef struct {
    char sheet_files[CP_MAX_SHEETS][CP_SHEET_FILE_CAP];
    size_t sheet_file_count;
    unsigned sheet_formats[CP_MAX_SHEETS];
    SemanticDigest source_digest;
    size_t edit_sheet_index;
    CpEditSpan edit_span;
    bool edit_has_span;
    size_t edit_source_len;
    /* The local symbol libraries in an older format: their place in the tree. */
    size_t libraries[CP_CONVERT_MAX_LIBRARIES];
    size_t library_count;
    bool keep_formats;
} RoundtripPlan;

/* The bytes of the edit sheet at planning time. All offsets of the edit refer
 * to these bytes. Too large for the stack. The engine has one thread, and each
 * run with an edit writes this buffer before it reads it. */
static char rt_planned_sheet[CP_MAX_SHEET_BYTES + 1]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

/* One local symbol library before and after its conversion. */
typedef struct {
    char before[CP_CONVERT_MAX_BYTES + 1];
    char after[CP_CONVERT_MAX_BYTES + 1];
    size_t before_length;
    size_t after_length;
    CpConvertWork work;
} RtLibraryWork;

static RtLibraryWork rt_library; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

typedef struct {
    const ProjectTree *tree;
    CpContext *context;
    const char *source_root;
    CpDirRef *stage_dir;
    const char *edit_rel;
    const char *edit_value;
    char profile_rel[CP_SHEET_FILE_CAP];
    bool has_profile_rel;
    bool skip_profile;
    CpEditSpan edit_span;
    size_t edit_source_len;
    bool edit_enabled;
    unsigned long long total_bytes;
    size_t file_count;
    uint64_t hashes[CP_MAX_TREE_FILES];
    bool hash_valid[CP_MAX_TREE_FILES];
    /* The profile is a new file: it is in the copy but not in the source. */
    bool profile_added;
    uint64_t profile_hash;
} CopyState;

static bool rt_set_input(CpError *error, const char *reason, const char *message)
{
    cp_error_set(error, CP_STATUS_INPUT, "invalid_input", reason, message,
        "Provide a valid KiCad project and a new copy destination outside the original project.");
    return false;
}

/* A stopped copy leaves this directory. Only a person knows if it still runs. */
static void rt_set_staging_exists(CpError *error, const char *staging)
{
    char recovery[CP_ERROR_CAP];
    CpText text;
    cp_text_init(&text, recovery, sizeof recovery);
    cp_text_add(&text, "If no other Copperline command runs, delete the directory '");
    cp_text_add(&text, staging);
    cp_text_add(&text, "'. Then run the command again.");
    cp_error_set(error, CP_STATUS_INPUT, "invalid_input", "staging_exists",
        "The copy staging directory already exists. A stopped command can leave it.",
        text.failed ? "Delete the directory '<output>.copperline-stage' if no other Copperline command runs. Then run the command again."
                    : recovery);
}

static bool rt_set_limit(CpError *error, const char *message)
{
    cp_error_set(error, CP_STATUS_INPUT, "invalid_input", "limit_exceeded", message,
        "Reduce project file sizes, counts or nesting to the documented round-trip budgets.");
    return false;
}

static bool rt_set_io(CpError *error, const char *reason, const char *message)
{
    cp_error_set(error, CP_STATUS_INTERNAL, "io_error", reason, message,
        "Check the destination parent permissions and free space, then retry with a new destination.");
    return false;
}

static bool rt_set_scope(CpError *error, const char *reason, const char *message,
                         const char *recovery)
{
    cp_error_set(error, CP_STATUS_SCOPE, "unsupported_scope", reason, message, recovery);
    return false;
}

static bool rt_set_format(CpError *error, const char *reason, const char *message,
                          const char *recovery)
{
    cp_error_set(error, CP_STATUS_SCOPE, "unsupported_format", reason, message, recovery);
    return false;
}

static bool rt_set_env(CpError *error, const char *reason, const char *message,
                       const char *recovery)
{
    cp_error_set(error, CP_STATUS_ENV, "environment", reason, message, recovery);
    return false;
}

static bool rt_set_tool(CpError *error, const char *reason, const char *message)
{
    cp_error_set(error, CP_STATUS_TOOL, "external_tool_failure", reason, message,
        "Keep the original project and retry the copy with a tested KiCad 10 build.");
    return false;
}

void cp_roundtrip_result_init(CpRoundtripResult *result)
{
    if (result == NULL) {
        return;
    }
    cp_zero_bytes(result, sizeof *result);
    result->mode = CP_RT_MODE_ROUND_TRIP;
    result->formats_unchanged = true;
    result->libraries_unchanged = true;
    result->semantic_identity_preserved = false;
    result->format_schematic = cp_adapter_schematic_format();
    result->format_symbol = cp_adapter_symbol_format();
    result->format_footprint = cp_adapter_footprint_format();
    result->format_table = cp_adapter_table_format();
}

const char *cp_roundtrip_mode_name(CpRoundtripMode mode)
{
    if (mode == CP_RT_MODE_TOOLCHAIN_ONLY) {
        return "toolchain_only";
    }
    if (mode == CP_RT_MODE_CONVERT) {
        return "format_conversion";
    }
    return "round_trip";
}

static size_t rt_text_len(const char *text, size_t cap)
{
    size_t len = 0U;
    if (text == NULL) {
        return 0U;
    }
    while (len < cap && text[len] != '\0') {
        len++;
    }
    return len;
}

static char rt_ascii_lower(char c)
{
    return (char)(c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c);
}

static bool rt_ends_with_ci(const char *text, const char *suffix)
{
    size_t text_len = rt_text_len(text, CP_SHEET_FILE_CAP);
    size_t suffix_len = rt_text_len(suffix, CP_NAME_CAP);
    if (text_len < suffix_len) {
        return false;
    }
    for (size_t i = 0U; i < suffix_len; ++i) {
        if (rt_ascii_lower(text[text_len - suffix_len + i])
            != rt_ascii_lower(suffix[i])) {
            return false;
        }
    }
    return true;
}

static bool rt_text_is_ci(const char *left, const char *right, size_t cap)
{
    if (left == NULL || right == NULL) {
        return false;
    }
    for (size_t i = 0U; i < cap; ++i) {
        char a = rt_ascii_lower(left[i]);
        char b = rt_ascii_lower(right[i]);
        if (a != b) {
            return false;
        }
        if (a == '\0') {
            return true;
        }
    }
    return false;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool rt_copy_span(char *out, size_t cap, const char *text, size_t start,
                         size_t count)
{
    if (out == NULL || cap == 0U || count + 1U > cap) {
        return false;
    }
    for (size_t i = 0U; i < count; ++i) {
        out[i] = text[start + i];
    }
    out[count] = '\0';
    return true;
}

static bool rt_join_rel(char out[CP_SHEET_FILE_CAP], const char *dir,
                        const char *name)
{
    if (dir == NULL || dir[0] == '\0') {
        return cp_copy(out, CP_SHEET_FILE_CAP, name);
    }
    CpText text;
    cp_text_init(&text, out, CP_SHEET_FILE_CAP);
    cp_text_add(&text, dir);
    cp_text_char(&text, '/');
    cp_text_add(&text, name);
    if (text.failed) {
        return false;
    }
    return true;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool rt_component_at(const char *rel, size_t pos, size_t limit,
                            char comp[CP_NAME_CAP], size_t *end_out)
{
    size_t end = pos;
    while (end < limit && rel[end] != '/') {
        end++;
    }
    if (end <= pos || end - pos >= CP_NAME_CAP || end_out == NULL
        || !rt_copy_span(comp, CP_NAME_CAP, rel, pos, end - pos)) {
        return false;
    }
    *end_out = end;
    return true;
}

static bool rt_walk_abort(CpDirRef *current, bool have)
{
    if (!have) {
        return false;
    }
    if (!cp_platform_dir_close(current)) {
        return false;
    }
    return false;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool rt_walk_step(CpDirRef *current, bool *have, const CpDirRef **from,
                         const char *rel, size_t pos, size_t last,
                         size_t *next_pos)
{
    char comp[CP_NAME_CAP];
    size_t end = 0U;
    if (next_pos == NULL || !rt_component_at(rel, pos, last, comp, &end)) {
        return rt_walk_abort(current, *have);
    }
    CpDirRef next;
    cp_platform_dir_init(&next);
    if (!cp_platform_dir_open_at(*from, comp, &next)) {
        return rt_walk_abort(current, *have);
    }
    if (*have && !cp_platform_dir_close(current)) {
        if (!cp_platform_dir_close(&next)) {
            return false;
        }
        return false;
    }
    *current = next;
    *have = true;
    *from = current;
    *next_pos = end >= last ? last : end + 1U;
    return true;
}

static bool rt_walk_parent_raw(CpDirRef *root, const char *rel,
                               CpDirRef *parent_storage, bool *use_root,
                               char base[CP_NAME_CAP])
{
    size_t last = 0U;
    bool has_slash = false;
    if (root == NULL || rel == NULL || parent_storage == NULL
        || use_root == NULL || rel[0] == '\0') {
        return false;
    }
    for (size_t i = 0U; i < CP_SHEET_FILE_CAP && rel[i] != '\0'; ++i) {
        if (rel[i] == '/') {
            last = i;
            has_slash = true;
        }
    }
    if (!has_slash) {
        if (!cp_copy(base, CP_NAME_CAP, rel)) {
            return false;
        }
        *use_root = true;
        return true;
    }
    if (last + 1U >= CP_SHEET_FILE_CAP
        || !cp_copy(base, CP_NAME_CAP, rel + last + 1U) || base[0] == '\0') {
        return false;
    }
    cp_platform_dir_init(parent_storage);
    bool have = false;
    const CpDirRef *from = root;
    size_t pos = 0U;
    while (pos < last) {
        size_t next_pos = 0U;
        if (!rt_walk_step(parent_storage, &have, &from, rel, pos, last,
                          &next_pos) || next_pos <= pos) {
            return false;
        }
        pos = next_pos;
    }
    if (!have) {
        return false;
    }
    *use_root = false;
    return true;
}

static bool rt_open_dir_raw(CpDirRef *root, const char *rel, CpDirRef *dir_out,
                            bool *is_root)
{
    if (root == NULL || rel == NULL || dir_out == NULL || is_root == NULL) {
        return false;
    }
    if (rel[0] == '\0') {
        *is_root = true;
        return true;
    }
    CpDirRef parent;
    bool use_root = false;
    char base[CP_NAME_CAP];
    if (!rt_walk_parent_raw(root, rel, &parent, &use_root, base)) {
        return false;
    }
    const CpDirRef *dir = use_root ? root : &parent;
    CpDirRef child;
    cp_platform_dir_init(&child);
    bool opened = cp_platform_dir_open_at(dir, base, &child);
    bool closed = true;
    if (!use_root) {
        closed = cp_platform_dir_close(&parent);
    }
    if (!opened || !closed) {
        if (opened && !cp_platform_dir_close(&child)) {
            return false;
        }
        return false;
    }
    *dir_out = child;
    *is_root = false;
    return true;
}

static CpFileResult rt_open_file_under_raw(CpDirRef *root, const char *rel,
                                           CpPlatformFile *file)
{
    CpDirRef parent;
    bool use_root = false;
    char base[CP_NAME_CAP];
    if (!rt_walk_parent_raw(root, rel, &parent, &use_root, base)) {
        return CP_FILE_UNREADABLE;
    }
    const CpDirRef *dir = use_root ? root : &parent;
    CpFileResult opened = cp_platform_file_open_at(file, dir, base);
    bool closed = true;
    if (!use_root) {
        closed = cp_platform_dir_close(&parent);
    }
    if (!closed) {
        if (opened == CP_FILE_OK && !cp_platform_file_close(file)) {
            return CP_FILE_UNREADABLE;
        }
        return CP_FILE_UNREADABLE;
    }
    return opened;
}

static size_t rt_rel_depth(const char *rel)
{
    size_t depth = 0U;
    for (size_t i = 0U; i < CP_SHEET_FILE_CAP && rel[i] != '\0'; ++i) {
        if (rel[i] == '/') {
            depth++;
        }
    }
    return depth;
}

bool cp_project_copy_permits(const char *name, unsigned long long size, // NOLINT(bugprone-easily-swappable-parameters)
                             unsigned long long total, CpError *error)
{
    char message[CP_ERROR_CAP];
    CpText text;
    const bool one = (bool)(size > (unsigned long long)CP_MAX_TREE_FILE_BYTES);
    if (!one && total <= (unsigned long long)CP_MAX_TREE_TOTAL_BYTES) {
        return true;
    }
    cp_text_init(&text, message, sizeof message);
    cp_text_add(&text, one ? "The file '"
        : "The files of the project have more than 67108864 bytes (64 MiB) together, and this command permits no more. The first file above this limit is '");
    cp_text_add(&text, name);
    cp_text_add(&text, one ? "' has " : "' with ");
    cp_text_uint(&text, size);
    cp_text_add(&text, one
        ? " bytes. This command permits 16777216 bytes (16 MiB) for each file, also for a board."
        : " bytes.");
    cp_error_set(error, CP_STATUS_INPUT, "invalid_input", "limit_exceeded", message,
        "Make the file smaller or move it out of the project, and run the command again.");
    return false;
}

bool cp_project_files_copy_permits(const char *directory,
                                   const CpProjectFiles *files, CpError *error)
{
    char path[CP_PATH_CAP];
    for (size_t i = 0U; i < files->count; ++i) {
        unsigned long long size = 0ULL;
        if (!cp_path_join(path, directory, files->names[i])
            || !cp_platform_file_size(path, &size)) {
            return rt_set_input(error, "unreadable_project",
                "A project file is not a readable regular file.");
        }
        if (!cp_project_copy_permits(files->names[i], size, 0ULL, error)) {
            return false;
        }
    }
    return true;
}

static size_t rt_tree_find(const ProjectTree *tree, const char *rel)
{
    for (size_t i = 0U; i < tree->file_count; ++i) {
        if (cp_text_is(tree->files[i], rel)) {
            return i;
        }
    }
    return tree->file_count;
}

static bool rt_tree_push_dir(ProjectTree *tree, const char *rel, CpError *error)
{
    size_t depth = rt_rel_depth(rel) + 1U;
    if (depth > CP_MAX_TREE_DEPTH || tree->dir_count > CP_MAX_PROJECT_DIRS) {
        return rt_set_limit(error,
            "The project directory tree exceeds the documented depth or directory count budget.");
    }
    if (!cp_copy(tree->dirs[tree->dir_count], CP_SHEET_FILE_CAP, rel)) {
        return rt_set_limit(error, "A project directory path exceeds the documented budget.");
    }
    tree->dir_count++;
    return true;
}

static bool rt_tree_add_entry(ProjectTree *tree, const char *root,
                              const char *rel_dir, const char *name, CpError *error)
{
    char rel[CP_SHEET_FILE_CAP];
    char full[CP_PATH_CAP];
    if (!rt_join_rel(rel, rel_dir, name) || !cp_path_join(full, root, rel)) {
        return rt_set_limit(error, "A project entry path exceeds the documented budget.");
    }
    if (cp_project_entry_is_history(rel)) {
        return true;
    }
    CpEntryKind entry_kind = cp_platform_entry_kind(full);
    if (entry_kind == CP_ENTRY_LINK) {
        return rt_set_input(error, "path_escape",
            "A project entry is a link or reparse point.");
    }
    if (entry_kind != CP_ENTRY_FILE && entry_kind != CP_ENTRY_DIR) {
        return rt_set_input(error, "unreadable_project",
            "A project entry is not a readable regular file or directory.");
    }
    char canonical[CP_PATH_CAP];
    if (!cp_platform_canonical(canonical, full)
        || !cp_platform_is_within(root, canonical)) {
        return rt_set_input(error, "path_escape",
            "A project entry resolves outside the project directory.");
    }
    if (entry_kind == CP_ENTRY_DIR) {
        return rt_tree_push_dir(tree, rel, error);
    }
    if (tree->file_count >= CP_MAX_TREE_FILES) {
        return rt_set_limit(error, "The project exceeds the documented file count budget.");
    }
    unsigned long long size = 0ULL;
    if (!cp_platform_file_size(full, &size)) {
        return rt_set_input(error, "unreadable_project",
            "A project file is not a readable regular file.");
    }
    if (!cp_project_copy_permits(rel, size, tree->total_bytes + size, error)) {
        return false;
    }
    tree->total_bytes += size;
    if (!cp_copy(tree->files[tree->file_count], CP_SHEET_FILE_CAP, rel)) {
        return rt_set_limit(error, "A project file path exceeds the documented budget.");
    }
    tree->file_count++;
    if (rt_ends_with_ci(rel, ".kicad_pcb")) {
        tree->board_present = true;
    }
    return true;
}

static bool rt_tree_scan_dir(ProjectTree *tree, const char *root,
                             const char *rel_dir, CpError *error)
{
    char dir_path[CP_PATH_CAP];
    if (rel_dir[0] == '\0') {
        if (!cp_copy(dir_path, CP_PATH_CAP, root)) {
            return rt_set_limit(error, "A project directory path exceeds the documented budget.");
        }
    } else if (!cp_path_join(dir_path, root, rel_dir)) {
        return rt_set_limit(error, "A project directory path exceeds the documented budget.");
    }
    /* Too large for the stack. The engine has one thread. */
    static char names[CP_MAX_SCAN_ENTRIES][CP_NAME_CAP];
    size_t listed = 0U;
    CpScanStatus scan = cp_platform_list_names(dir_path, names,
                                               CP_MAX_SCAN_ENTRIES, &listed);
    if (scan == CP_SCAN_ERROR) {
        return rt_set_input(error, "unreadable_project",
            "The project directory cannot be read.");
    }
    if (scan == CP_SCAN_TRUNCATED) {
        return rt_set_limit(error,
            "The project directory exceeds the documented entry count or name length budget.");
    }
    cp_name_sort(names, listed);
    for (size_t i = 0U; i < listed; ++i) {
        if (!rt_tree_add_entry(tree, root, rel_dir, names[i], error)) {
            return false;
        }
    }
    return true;
}

static bool scan_project_tree(const char *root, ProjectTree *tree, CpError *error)
{
    tree->file_count = 0U;
    tree->dir_count = 1U;
    tree->total_bytes = 0ULL;
    tree->board_present = false;
    tree->dirs[0][0] = '\0';
    for (size_t index = 0U; index < tree->dir_count; ++index) {
        if (!rt_tree_scan_dir(tree, root, tree->dirs[index], error)) {
            return false;
        }
    }
    return true;
}

static bool rt_split_copy_path(const char *path, char parent[CP_PATH_CAP],
                               char base[CP_NAME_CAP])
{
    return cp_path_split_parent(parent, base, path);
}

static bool rt_build_stage_name(const char *base, char out[CP_NAME_CAP])
{
    CpText text;
    cp_text_init(&text, out, CP_NAME_CAP);
    cp_text_add(&text, base);
    cp_text_add(&text, ".copperline-stage");
    return (bool)(!text.failed);
}

/* The staged copy is read again by path: its sheets and the project file, which
 * has a name as long as the root sheet. The staging path is longer than the
 * destination. */
static bool rt_staging_paths_fit(const RoundtripPlan *plan, const char *staging)
{
    char path[CP_PATH_CAP];
    bool fit = true;
    for (size_t i = 0U; fit && i < plan->sheet_file_count; ++i) {
        fit = cp_path_join(path, staging, plan->sheet_files[i]);
    }
    return fit;
}

static bool prepare_destination(const CpContext *context,
                                const RoundtripPlan *plan, const char *copy_path,
                                CpDirRef *parent_dir,
                                char parent_path[CP_PATH_CAP],
                                char dest_base[CP_NAME_CAP],
                                char stage_name[CP_NAME_CAP],
                                char dest[CP_PATH_CAP], CpError *error)
{
    char raw_parent[CP_PATH_CAP];
    if (!cp_platform_path_ok(copy_path)
        || !rt_split_copy_path(copy_path, raw_parent, dest_base)) {
        return rt_set_input(error, "invalid_destination",
            "The copy destination must name a new directory below an existing parent.");
    }
    if (!rt_build_stage_name(dest_base, stage_name)) {
        return rt_set_limit(error, "The copy staging path exceeds the documented budget.");
    }
    if (!cp_platform_canonical(parent_path, raw_parent)) {
        return rt_set_input(error, "invalid_destination",
            "The copy destination parent directory does not exist.");
    }
    char staging[CP_PATH_CAP];
    if (!cp_path_join(dest, parent_path, dest_base)
        || !cp_path_join(staging, parent_path, stage_name)
        || !rt_staging_paths_fit(plan, staging)) {
        return rt_set_limit(error, "The path of a file in the copy, with the staging suffix, exceeds the documented budget.");
    }
    if (cp_platform_entry_kind(dest) != CP_ENTRY_NONE) {
        return rt_set_input(error, "destination_exists",
            "The copy destination already exists. Copperline never overwrites it.");
    }
    if (cp_guard_is_inside(context->root_dir, parent_path)
        || cp_platform_is_within(dest, context->root_dir)) {
        return rt_set_input(error, "invalid_destination",
            "The copy destination must be outside the original project directory.");
    }
    /* cp_guard_opened needs the check of the parent, so this one is first. */
    if (!cp_guard_temporary(&context->toolchain, error)) {
        return false;
    }
    if (cp_guard_in_libraries(&context->toolchain, parent_path)) {
        return rt_set_input(error, "invalid_destination",
            "The copy destination must be outside the installed KiCad libraries. A library directory that cannot be examined gives the same result.");
    }
    if (cp_platform_entry_kind(staging) != CP_ENTRY_NONE) {
        rt_set_staging_exists(error, staging);
        return false;
    }
    cp_platform_dir_init(parent_dir);
#ifdef COPPERLINE_TEST_FAULTS
    cp_test_stage_env_swap(parent_path, "COPPERLINE_TEST_PARENT_SWAP");
#endif
    if (!cp_platform_dir_open(parent_dir, parent_path)) {
        return rt_set_input(error, "invalid_destination",
            "The copy destination parent directory does not exist.");
    }
    if (!cp_guard_opened(parent_dir)) {
        (void)cp_platform_dir_close(parent_dir);
        return rt_set_io(error, "write_failed",
            "The parent directory of the copy changed after the check of the destination.");
    }
    return true;
}

static void rt_set_cleanup_failed(CpError *error, const char *staging);

static bool rt_create_stage(const char *parent_path, const char *stage_name,
                            CpDirRef *parent_dir,
                            char stage_root[CP_PATH_CAP], CpDirRef *stage_dir,
                            CpDirIdentity *owned, CpError *error)
{
    char staging[CP_PATH_CAP];
    if (!cp_path_join(staging, parent_path, stage_name)) {
        return rt_set_limit(error, "The copy staging path exceeds the documented budget.");
    }
    CpDirResult made = cp_platform_stage_create(parent_dir, stage_name, staging,
                                                stage_dir, owned);
    if (made == CP_DIR_EXISTS) {
        rt_set_staging_exists(error, staging);
        return false;
    }
    if (made == CP_DIR_UNCERTAIN) {
        rt_set_cleanup_failed(error, staging);
        return false;
    }
    if (made != CP_DIR_OK) {
        return rt_set_io(error, "write_failed", "Cannot create the copy staging directory.");
    }
    if (!cp_copy(stage_root, CP_PATH_CAP, staging)) {
        return rt_set_limit(error, "The copy staging path exceeds the documented budget.");
    }
#ifdef COPPERLINE_TEST_FAULTS
    cp_test_stage_env_swap(staging, "COPPERLINE_TEST_STAGE_SWAP_AFTER_CREATE");
#endif
    return true;
}

static bool rt_create_file_under(CpDirRef *root, const char *rel,
                                 CpPlatformFile *file, CpError *error)
{
    CpDirRef parent;
    bool use_root = false;
    char base[CP_NAME_CAP];
    if (!rt_walk_parent_raw(root, rel, &parent, &use_root, base)) {
        return rt_set_io(error, "write_failed",
            "A staged project directory cannot be prepared for writing.");
    }
    const CpDirRef *dir = use_root ? root : &parent;
    CpFileResult created = cp_platform_file_create_at(file, dir, base);
    bool closed = true;
    if (!use_root) {
        closed = cp_platform_dir_close(&parent);
    }
    if (created != CP_FILE_OK) {
        return rt_set_io(error, "write_failed", "Cannot create a staged project file.");
    }
    if (!closed) {
        if (!cp_platform_file_close(file)) {
            return rt_set_io(error, "write_failed",
                "Cannot close a staged project directory or file.");
        }
        return rt_set_io(error, "write_failed", "Cannot close a staged project directory.");
    }
    return true;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool rt_write_new_file(CpDirRef *root, const char *rel, const char *data,
                              size_t len, CpError *error)
{
    CpPlatformFile file = {-1, NULL, false, {0}};
    if (!rt_create_file_under(root, rel, &file, error)) {
        return false;
    }
    CpFileResult wrote = cp_platform_file_write(&file, data, len);
    bool closed = cp_platform_file_close(&file);
    if (wrote != CP_FILE_OK || !closed) {
        return rt_set_io(error, "write_failed", "Cannot write a staged project file.");
    }
    return true;
}

static bool rt_unlink_under(CpDirRef *root, const char *rel, CpError *error)
{
    CpDirRef parent;
    bool use_root = false;
    char base[CP_NAME_CAP];
    if (!rt_walk_parent_raw(root, rel, &parent, &use_root, base)) {
        return rt_set_io(error, "write_failed",
            "A staged project path cannot be cleared during restore.");
    }
    const CpDirRef *dir = use_root ? root : &parent;
    bool unlinked = cp_platform_unlink_at(dir, base);
    bool closed = true;
    if (!use_root) {
        closed = cp_platform_dir_close(&parent);
    }
    if (!unlinked || !closed) {
        return rt_set_io(error, "write_failed",
            "Cannot clear generated KiCad local state in the staged copy.");
    }
    return true;
}

static bool rt_create_dir_under(CpDirRef *root, const char *rel, CpError *error)
{
    CpDirRef parent;
    bool use_root = false;
    char base[CP_NAME_CAP];
    if (!rt_walk_parent_raw(root, rel, &parent, &use_root, base)) {
        return rt_set_io(error, "write_failed",
            "A staged project directory cannot be prepared.");
    }
    const CpDirRef *dir = use_root ? root : &parent;
    CpDirResult made = cp_platform_dir_make_at(dir, base);
    bool verified = (bool)(made == CP_DIR_OK || made == CP_DIR_EXISTS);
    if (verified) {
        CpDirRef check;
        cp_platform_dir_init(&check);
        verified = cp_platform_dir_open_at(dir, base, &check);
        bool check_closed = cp_platform_dir_close(&check);
        if (!check_closed) {
            verified = false;
        }
    }
    bool closed = true;
    if (!use_root) {
        closed = cp_platform_dir_close(&parent);
    }
    if (!verified || !closed) {
        return rt_set_io(error, "write_failed",
            "Cannot create a staged project directory.");
    }
    return true;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool rt_stream_copy(CpPlatformFile *src, CpPlatformFile *dst,
                           unsigned long long *total_bytes,
                           unsigned long long total_limit, uint64_t *hash,
                           CpError *error)
{
    /* The sizes were good before the copy. */
    static const char grown[] = "A file of the project became larger during the copy. The limits are 16777216 bytes (16 MiB) for each file and 67108864 bytes (64 MiB) for all files.";
    /* Too large for the stack. The engine has one thread. */
    static char chunk[16384];
    unsigned long long file_bytes = 0ULL;
    size_t steps = (size_t)(CP_MAX_TREE_FILE_BYTES / (int)sizeof chunk) + 2U;
    for (size_t step = 0U; step < steps; ++step) {
        size_t got = 0U;
        if (cp_platform_file_read(src, chunk, sizeof chunk, &got) != CP_FILE_OK) {
            return rt_set_input(error, "unreadable_project", "A project file cannot be read.");
        }
        if (got == 0U) {
            return true;
        }
        file_bytes += (unsigned long long)got;
        *total_bytes += (unsigned long long)got;
        if (file_bytes > (unsigned long long)CP_MAX_TREE_FILE_BYTES
            || *total_bytes > total_limit) {
            return rt_set_limit(error, grown);
        }
        cp_hash_fnv1a_update(hash, (const unsigned char *)chunk, got);
        if (cp_platform_file_write(dst, chunk, got) != CP_FILE_OK) {
            return rt_set_io(error, "write_failed", "Cannot write a staged project file.");
        }
    }
    return rt_set_limit(error, grown);
}

static bool rt_close_pair(CpPlatformFile *src, CpPlatformFile *dst)
{
    bool src_closed = cp_platform_file_close(src);
    bool dst_closed = cp_platform_file_close(dst);
    return (bool)(src_closed && dst_closed);
}

static bool rt_copy_regular(CopyState *state, size_t index, CpError *error)
{
    const char *rel = state->tree->files[index];
    char src_path[CP_PATH_CAP];
    if (!cp_path_join(src_path, state->source_root, rel)) {
        return rt_set_limit(error, "A project file path exceeds the documented budget.");
    }
    CpPlatformFile src = {-1, NULL, false, {0}};
    CpPlatformFile dst = {-1, NULL, false, {0}};
    if (cp_platform_file_open(&src, state->source_root, src_path) != CP_FILE_OK) {
        return rt_set_input(error, "unreadable_project", "A project file cannot be read.");
    }
    if (!rt_create_file_under(state->stage_dir, rel, &dst, error)) {
        if (!cp_platform_file_close(&src)) {
            return rt_set_io(error, "write_failed",
                "Cannot close a project file after staging creation failed.");
        }
        return false;
    }
    uint64_t hash = 14695981039346656037ULL;
    bool copied = rt_stream_copy(&src, &dst, &state->total_bytes,
                                 (unsigned long long)CP_MAX_TREE_TOTAL_BYTES,
                                 &hash, error);
    bool closed = rt_close_pair(&src, &dst);
    if (!copied) {
        return false;
    }
    if (!closed) {
        return rt_set_io(error, "write_failed",
            "Cannot close a copied project file or its staged copy.");
    }
    state->hashes[index] = hash;
    state->hash_valid[index] = true;
    state->file_count++;
    return true;
}

static bool rt_bytes_equal(const char *left, size_t left_len,
                           const char *right, size_t right_len)
{
    if (left_len != right_len) {
        return false;
    }
    for (size_t i = 0U; i < left_len; ++i) {
        if (left[i] != right[i]) {
            return false;
        }
    }
    return true;
}

static bool rt_copy_edited(CopyState *state, size_t index, CpError *error)
{
    const char *rel = state->tree->files[index];
    char src_path[CP_PATH_CAP];
    if (!cp_path_join(src_path, state->source_root, rel)) {
        return rt_set_limit(error, "A project file path exceeds the documented budget.");
    }
    size_t len = 0U;
    CpReadStatus read = cp_project_read_bounded(state->source_root, src_path,
        state->context->sheet_buffer, CP_MAX_SHEET_BYTES, &len);
    if (read == CP_READ_CLOSE) {
        return rt_set_io(error, "write_failed", "Cannot close the edit sheet source file.");
    }
    if (read == CP_READ_LIMIT) {
        return rt_set_limit(error,
            "A schematic sheet exceeds the documented 16 MiB read budget.");
    }
    if (read != CP_READ_OK) {
        return rt_set_input(error, "unreadable_sheet", "The edit sheet cannot be read.");
    }
    if (!rt_bytes_equal(state->context->sheet_buffer, len, rt_planned_sheet,
                        state->edit_source_len)) {
        cp_error_set(error, CP_STATUS_INPUT, "invalid_input", "source_changed",
            "The edit sheet changed after the edit was planned. No copy was made.",
            "Finish the save in the other program, inspect the project again and repeat the edit.");
        return false;
    }
    size_t new_len = 0U;
    CpEditStatus edited = cp_sheet_replace_value(state->context->sheet_buffer,
        CP_MAX_SHEET_BYTES + 1U, len, &state->edit_span, state->edit_value, &new_len);
    if (edited == CP_EDIT_LIMIT) {
        return rt_set_limit(error,
            "The edited schematic exceeds the documented 16 MiB sheet budget.");
    }
    if (edited != CP_EDIT_FOUND) {
        return rt_set_input(error, "invalid_target", "The edit cannot be applied to the target field.");
    }
    if (state->total_bytes + (unsigned long long)new_len
        > (unsigned long long)CP_MAX_TREE_TOTAL_BYTES) {
        return rt_set_limit(error,
            "With the edited sheet, the files of the project have more than 67108864 bytes (64 MiB) together.");
    }
    state->total_bytes += (unsigned long long)new_len;
    if (!rt_write_new_file(state->stage_dir, rel, state->context->sheet_buffer,
                           new_len, error)) {
        return false;
    }
    state->file_count++;
    return true;
}

static bool rt_copy_entry(CopyState *state, size_t index, CpError *error)
{
    const char *rel = state->tree->files[index];
    if (state->skip_profile && state->has_profile_rel
        && cp_text_is(rel, state->profile_rel)) {
        return true;
    }
    if (state->edit_enabled && cp_text_is(rel, state->edit_rel)) {
        return rt_copy_edited(state, index, error);
    }
    return rt_copy_regular(state, index, error);
}

static bool rt_copy_tree(CopyState *state, CpError *error)
{
    for (size_t i = 0U; i < state->tree->file_count; ++i) {
        if (!rt_copy_entry(state, i, error)) {
            return false;
        }
    }
    return true;
}

static bool rt_resolve_profile_rel(const ProjectTree *tree,
                                   const CpContext *context,
                                   char out[CP_SHEET_FILE_CAP],
                                   bool *found, CpError *error)
{
    char canonical[CP_SHEET_FILE_CAP];
    *found = false;
    if (!cp_copy(canonical, sizeof canonical, "copperline-toolchain.json")) {
        return rt_set_limit(error, "The recorded toolchain profile path exceeds the documented budget.");
    }
    size_t exact = rt_tree_find(tree, canonical);
    if (exact < tree->file_count) {
        *found = true;
        return cp_copy(out, CP_SHEET_FILE_CAP, tree->files[exact]);
    }
    size_t matches = 0U;
    size_t found_index = 0U;
    for (size_t i = 0U; i < tree->file_count; ++i) {
        if (rt_text_is_ci(tree->files[i], canonical, CP_SHEET_FILE_CAP)) {
            matches++;
            found_index = i;
        }
    }
    if (!context->toolchain.recorded.present) {
        return true;
    }
    if (matches != 1U) {
        return rt_set_input(error, "unreadable_project",
            "The recorded toolchain profile has no unambiguous on-disk identity.");
    }
    *found = true;
    return cp_copy(out, CP_SHEET_FILE_CAP, tree->files[found_index]);
}

static bool rt_init_copy_state(CopyState *state, const ProjectTree *tree,
                               CpContext *context, CpDirRef *stage_dir,
                               const CpRoundtripRequest *request,
                               const RoundtripPlan *plan, CpError *error)
{
    CopyState empty = {0};
    *state = empty;
    state->tree = tree;
    state->context = context;
    state->source_root = context->root_dir;
    state->stage_dir = stage_dir;
    if (plan->edit_has_span) {
        state->edit_enabled = true;
        state->edit_rel = plan->sheet_files[plan->edit_sheet_index];
        state->edit_value = request->edit_value;
        state->edit_span = plan->edit_span;
        state->edit_source_len = plan->edit_source_len;
    }
    if (request->mode == CP_RT_MODE_TOOLCHAIN_ONLY) {
        state->skip_profile = true;
        return rt_resolve_profile_rel(tree, context, state->profile_rel,
                                      &state->has_profile_rel, error);
    }
    return true;
}

static bool rt_cleanup_tree(CpDirRef *parent_dir, const char *stage_name,
                            const char *stage_root, CpDirRef *stage_dir,
                            const CpDirIdentity *owned)
{
    return cp_platform_remove_owned_at(parent_dir, stage_name, stage_root,
                                       stage_dir, owned);
}

static void rt_set_cleanup_failed(CpError *error, const char *staging)
{
    cp_error_cleanup(error, "io_error",
        "The private staging directory could not be fully removed after a failed copy.",
        staging, " Then retry with a new destination.");
}

static void rt_hash_text(uint64_t *hash, const char *text)
{
    static const unsigned char separator = 0U;
    cp_hash_fnv1a_text(hash, text);
    cp_hash_fnv1a_update(hash, &separator, 1U);
}

static void rt_hash_uint(uint64_t *hash, unsigned value)
{
    unsigned char bytes[4];
    bytes[0] = (unsigned char)(value & 0xFFU);
    bytes[1] = (unsigned char)((value >> 8U) & 0xFFU);
    bytes[2] = (unsigned char)((value >> 16U) & 0xFFU);
    bytes[3] = (unsigned char)((value >> 24U) & 0xFFU);
    cp_hash_fnv1a_update(hash, bytes, sizeof bytes);
}

static void rt_hash_u64(uint64_t *hash, uint64_t value)
{
    rt_hash_uint(hash, (unsigned)(value & 0xFFFFFFFFU));
    rt_hash_uint(hash, (unsigned)(value >> 32U));
}

static uint64_t rt_initial_hash(void)
{
    return 14695981039346656037ULL;
}

static uint64_t rt_hash_sheet(const CpContext *context, size_t index)
{
    const CpSheetRecord *sheet = &context->sheets[index];
    uint64_t hash = rt_initial_hash();
    rt_hash_text(&hash, sheet->name);
    rt_hash_text(&hash, sheet->file);
    rt_hash_text(&hash, sheet->uuid);
    rt_hash_text(&hash, sheet->file_uuid);
    rt_hash_text(&hash, sheet->page);
    rt_hash_text(&hash, sheet->path);
    rt_hash_u64(&hash, sheet->connection_hash);
    rt_hash_u64(&hash, (uint64_t)sheet->connection_count);
    return hash;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static uint64_t rt_hash_part(const CpContext *context, size_t index, int sheet,
                             const char *value)
{
    const ParsedPart *part = &context->parts[index];
    uint64_t hash = rt_initial_hash();
    rt_hash_uint(&hash, (unsigned)sheet);
    rt_hash_text(&hash, part->reference);
    rt_hash_text(&hash, value);
    rt_hash_text(&hash, part->library_id);
    rt_hash_text(&hash, part->footprint);
    rt_hash_text(&hash, part->uuid);
    rt_hash_uint(&hash, part->unit);
    return hash;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static uint64_t rt_hash_label(const CpContext *context, size_t index, int sheet)
{
    const ParsedLabel *label = &context->labels[index];
    uint64_t hash = rt_initial_hash();
    rt_hash_uint(&hash, (unsigned)sheet);
    rt_hash_uint(&hash, (unsigned)label->kind);
    rt_hash_text(&hash, label->name);
    return hash;
}

static void rt_digest_add(SemanticDigest *digest, uint64_t hash)
{
    digest->xor_hash ^= hash;
    digest->sum_hash += hash;
}

/* The edited symbol is the one part that has the reported reference of an
 * edited sheet instance. Return the instance, or the count for another part. */
static size_t rt_edit_instance_of(const CpContext *context,
                                  const CpRoundtripResult *result, size_t part)
{
    for (size_t i = 0U; i < result->edit_instance_count; ++i) {
        if (context->part_sheet[part] == (int)result->edit_instance_sheets[i]
            && cp_text_is(context->parts[part].reference,
                          result->edit_instance_references[i])
            && cp_text_is(context->parts[part].uuid, result->edit_uuid)) {
            return i;
        }
    }
    return result->edit_instance_count;
}

/* Hash the inventory. edit is NULL, or a planned edit: then the edited symbol
 * counts with its new Value. */
static SemanticDigest rt_compute_digest(const CpContext *context,
                                        const CpRoundtripResult *edit)
{
    SemanticDigest digest = {0U, 0U, 0U, 0U, 0U};
    for (size_t i = 0U; i < context->sheet_count; ++i) {
        rt_digest_add(&digest, rt_hash_sheet(context, i));
        digest.sheet_items++;
    }
    for (size_t i = 0U; i < context->part_count; ++i) {
        const char *value = context->parts[i].value;
        if (edit != NULL && rt_edit_instance_of(context, edit, i)
                < edit->edit_instance_count) {
            value = edit->edit_new_value;
        }
        rt_digest_add(&digest, rt_hash_part(context, i, context->part_sheet[i],
                                            value));
        digest.part_items++;
    }
    for (size_t i = 0U; i < context->label_count; ++i) {
        rt_digest_add(&digest, rt_hash_label(context, i, context->label_sheet[i]));
        digest.label_items++;
    }
    return digest;
}

static bool rt_digest_equal(const SemanticDigest *left, const SemanticDigest *right)
{
    return (bool)(left->xor_hash == right->xor_hash
        && left->sum_hash == right->sum_hash
        && left->sheet_items == right->sheet_items
        && left->part_items == right->part_items
        && left->label_items == right->label_items);
}

static const CpCandidate *rt_selected(const CpContext *context)
{
    const CpToolchain *tc = &context->toolchain;
    if (tc->selected_index < 0 || (size_t)tc->selected_index >= tc->candidate_count) {
        return NULL;
    }
    return &tc->candidates[(size_t)tc->selected_index];
}

static void rt_copy_field(char *dst, size_t cap, const char *src)
{
    if (!cp_copy(dst, cap, src)) {
        dst[0] = '\0';
    }
}

static void rt_fill_toolchain(CpContext *context, CpRoundtripToolchain *tc)
{
    const RecordedProfile *recorded = &context->toolchain.recorded;
    if (recorded->present) {
        tc->recorded_present = true;
        rt_copy_field(tc->recorded_schema, sizeof tc->recorded_schema, recorded->schema);
        rt_copy_field(tc->recorded_adapter, sizeof tc->recorded_adapter, recorded->adapter);
        rt_copy_field(tc->recorded_profile_id, sizeof tc->recorded_profile_id,
                      recorded->profile_id);
        rt_copy_field(tc->recorded_build_version, sizeof tc->recorded_build_version,
                      recorded->build_version);
        rt_copy_field(tc->recorded_build_commit, sizeof tc->recorded_build_commit,
                      recorded->build_commit);
        rt_copy_field(tc->recorded_symbols_fp, sizeof tc->recorded_symbols_fp,
                      recorded->symbols_fingerprint);
        rt_copy_field(tc->recorded_footprints_fp, sizeof tc->recorded_footprints_fp,
                      recorded->footprints_fingerprint);
    }
    const CpCandidate *cand = rt_selected(context);
    if (cand == NULL) {
        return;
    }
    tc->selected_present = true;
    rt_copy_field(tc->selected_cli, sizeof tc->selected_cli, cand->path);
    rt_copy_field(tc->selected_library_root, sizeof tc->selected_library_root,
                  cand->library_root);
    rt_copy_field(tc->selected_source, sizeof tc->selected_source, cand->source);
    rt_copy_field(tc->selected_version, sizeof tc->selected_version, cand->version);
    rt_copy_field(tc->selected_commit, sizeof tc->selected_commit, cand->commit);
    rt_copy_field(tc->selected_exact_build, sizeof tc->selected_exact_build,
                  cand->exact_build);
    rt_copy_field(tc->selected_compatibility, sizeof tc->selected_compatibility,
                  cand->compatibility);
    rt_copy_field(tc->selection_reason, sizeof tc->selection_reason,
                  context->toolchain.selection_reason);
    tc->symbols_ok = (bool)(cand->symbols.status == CP_LIB_OK
                            && cand->symbols.fingerprint_valid);
    tc->footprints_ok = (bool)(cand->footprints.status == CP_LIB_OK
                               && cand->footprints.fingerprint_valid);
    rt_copy_field(tc->symbols_fp, sizeof tc->symbols_fp, cand->symbols.fingerprint);
    rt_copy_field(tc->footprints_fp, sizeof tc->footprints_fp,
                  cand->footprints.fingerprint);
    tc->symbols_table_format = cand->symbols.table_format;
    tc->symbols_sample_format = cand->symbols.sample_format;
    tc->footprints_table_format = cand->footprints.table_format;
    tc->footprints_sample_format = cand->footprints.sample_format;
}

static bool rt_recorded_libraries_match(const CpRoundtripResult *result)
{
    const CpRoundtripToolchain *tc = &result->toolchain;
    if (!tc->recorded_present) {
        return true;
    }
    if (!tc->selected_present) {
        return false;
    }
    return (bool)(cp_text_is(tc->recorded_symbols_fp, tc->symbols_fp)
                  && cp_text_is(tc->recorded_footprints_fp, tc->footprints_fp));
}

static bool rt_compute_patch(const CpRoundtripResult *result)
{
    const CpRoundtripToolchain *tc = &result->toolchain;
    if (!tc->recorded_present || !tc->selected_present) {
        return false;
    }
    if (!cp_text_is(tc->recorded_build_version, tc->selected_version)) {
        return false;
    }
    if (cp_hex_equals_ci(tc->recorded_build_commit, tc->selected_commit)) {
        return false;
    }
    return rt_recorded_libraries_match(result);
}

static bool validate_recorded_compat(const CpRoundtripRequest *request,
                                     const CpRoundtripResult *result,
                                     CpError *error)
{
    const CpRoundtripToolchain *tc = &result->toolchain;
    if (!tc->selected_present || !tc->symbols_ok || !tc->footprints_ok) {
        return rt_set_env(error, "unsupported_version",
            "The selected KiCad toolchain is not compatible with profile kicad-10.",
            "Use a tested KiCad 10 build with the official libraries.");
    }
    if (!tc->recorded_present) {
        return true;
    }
    if (!cp_text_is(tc->recorded_profile_id, cp_adapter_profile_id())) {
        return rt_set_env(error, "unsupported_version",
            "Recorded toolchain profile is not supported by this Copperline adapter.",
            "Use a toolchain profile compatible with the kicad-10 adapter.");
    }
    if (request->other_release) {
        return true;
    }
    if (!cp_text_is(tc->recorded_build_version, tc->selected_version)) {
        return rt_set_scope(error, "not_toolchain_patch",
            "Recorded KiCad release differs from the selected build; this is not a verified patch.",
            "Use the recorded release or perform a reviewed upgrade on a separate copy.");
    }
    if (!rt_recorded_libraries_match(result)) {
        return rt_set_env(error, "library_mismatch",
            "Recorded library fingerprints differ from the selected installation.",
            "Restore the recorded libraries. Copperline does not rewrite schematic or library bytes for a library change.");
    }
    return true;
}

static bool rt_add_changed(CpRoundtripResult *result, const char *rel, CpError *error)
{
    if (result->changed_count >= CP_RT_MAX_CHANGED) {
        return rt_set_limit(error, "The changed-file report exceeds the documented budget.");
    }
    if (!cp_copy(result->changed_files[result->changed_count], CP_SHEET_FILE_CAP, rel)) {
        return rt_set_limit(error, "A changed-file path exceeds the documented budget.");
    }
    result->changed_count++;
    return true;
}

static bool rt_add_converted(CpRoundtripResult *result, const char *rel, CpError *error)
{
    if (result->converted_sheet_count >= CP_MAX_SHEETS) {
        return rt_set_limit(error, "The converted-sheet report exceeds the documented budget.");
    }
    if (!cp_copy(result->converted_sheets[result->converted_sheet_count],
                 CP_SHEET_FILE_CAP, rel)) {
        return rt_set_limit(error, "A converted-sheet path exceeds the documented budget.");
    }
    result->converted_sheet_count++;
    return true;
}

static bool rt_add_symbol_format(CpRoundtripResult *result, unsigned version)
{
    for (size_t i = 0U; i < result->source_symbol_format_count; ++i) {
        if (result->source_symbol_formats[i] == version) {
            return true;
        }
    }
    if (result->source_symbol_format_count >= CP_CONVERT_MAX_LIBRARIES) {
        return false;
    }
    result->source_symbol_formats[result->source_symbol_format_count] = version;
    result->source_symbol_format_count++;
    return true;
}

/* Plan the conversion of one local symbol library in an older format. */
static bool rt_plan_library(RoundtripPlan *plan, size_t index, // NOLINT(bugprone-easily-swappable-parameters)
                            unsigned version, CpRoundtripResult *result,
                            CpError *error)
{
    if (plan->library_count >= CP_CONVERT_MAX_LIBRARIES
        || !rt_add_symbol_format(result, version)) {
        return rt_set_limit(error,
            "The project has more than 16 local symbol libraries in an older format.");
    }
    plan->libraries[plan->library_count] = index;
    plan->library_count++;
    return true;
}

static bool rt_add_source_format(CpRoundtripResult *result, unsigned version)
{
    for (size_t j = 0U; j < result->source_format_count; ++j) {
        if (result->source_formats[j] == version) {
            return true;
        }
    }
    if (result->source_format_count >= CP_MAX_SHEETS) {
        return false;
    }
    result->source_formats[result->source_format_count] = version;
    result->source_format_count++;
    return true;
}

static bool rt_resolve_sheet_path(const ProjectTree *tree, const char *rel,
                                  char out[CP_SHEET_FILE_CAP])
{
    size_t exact = rt_tree_find(tree, rel);
    if (exact < tree->file_count) {
        return cp_copy(out, CP_SHEET_FILE_CAP, tree->files[exact]);
    }
    size_t matches = 0U;
    size_t found = 0U;
    for (size_t i = 0U; i < tree->file_count; ++i) {
        if (rt_text_is_ci(tree->files[i], rel, CP_SHEET_FILE_CAP)) {
            matches++;
            found = i;
        }
    }
    if (matches != 1U) {
        return false;
    }
    return cp_copy(out, CP_SHEET_FILE_CAP, tree->files[found]);
}

static bool rt_basename_is_ci(const char *rel, const char *name)
{
    size_t start = 0U;
    for (size_t i = 0U; i < CP_SHEET_FILE_CAP && rel[i] != '\0'; ++i) {
        if (rel[i] == '/') {
            start = i + 1U;
        }
    }
    return rt_text_is_ci(rel + start, name, CP_NAME_CAP);
}

static bool rt_project_lib_kind(const char *rel, CpProjectLibKind *kind)
{
    if (rt_ends_with_ci(rel, ".kicad_sym")) {
        *kind = CP_PROJECT_LIB_SYMBOLS;
        return true;
    }
    if (rt_ends_with_ci(rel, ".kicad_mod")) {
        *kind = CP_PROJECT_LIB_FOOTPRINTS;
        return true;
    }
    if (rt_basename_is_ci(rel, "sym-lib-table")) {
        *kind = CP_PROJECT_LIB_TABLE_SYMBOLS;
        return true;
    }
    if (rt_basename_is_ci(rel, "fp-lib-table")) {
        *kind = CP_PROJECT_LIB_TABLE_FOOTPRINTS;
        return true;
    }
    return false;
}

static unsigned rt_expected_project_format(CpProjectLibKind kind)
{
    if (kind == CP_PROJECT_LIB_SYMBOLS) {
        return cp_adapter_symbol_format();
    }
    if (kind == CP_PROJECT_LIB_FOOTPRINTS) {
        return cp_adapter_footprint_format();
    }
    return cp_adapter_table_format();
}

static bool rt_validate_project_file(const CpContext *context,
                                     const ProjectTree *tree, size_t index, // NOLINT(bugprone-easily-swappable-parameters)
                                     CpProjectLibKind kind, RoundtripPlan *plan,
                                     CpRoundtripResult *result, CpError *error)
{
    const char *rel = tree->files[index];
    char path[CP_PATH_CAP];
    unsigned version = 0U;
    if (!cp_path_join(path, context->root_dir, rel)) {
        return rt_set_limit(error, "A project library path exceeds the documented budget.");
    }
    CpLibStatus status = cp_adapter_project_format(context->root_dir, path, kind,
                                                   &version);
    if (status == CP_LIB_UNREADABLE || status == CP_LIB_MISSING) {
        return rt_set_input(error, "unreadable_project",
            "A project-local library or library table cannot be read.");
    }
    if (status == CP_LIB_LIMIT) {
        return rt_set_limit(error,
            "A project-local library or library table exceeds the documented read budget.");
    }
    if (status != CP_LIB_OK) {
        return rt_set_input(error, "malformed_library",
            "A project-local library or library table is malformed or lacks a format identifier.");
    }
    unsigned expected = rt_expected_project_format(kind);
    bool older = (bool)(kind == CP_PROJECT_LIB_SYMBOLS && version > 0U
                        && version < expected);
    if (version != expected && !older) {
        return rt_set_format(error, "unsupported_format",
            "A project-local library or library table uses an unsupported format identifier.",
            "Copperline converts sheets and local symbol libraries only. Save this footprint or table in KiCad 10 on a separate copy, or use the KiCad version that wrote it.");
    }
    if (older && !rt_plan_library(plan, index, version, result, error)) {
        return false;
    }
    if (kind == CP_PROJECT_LIB_SYMBOLS) {
        result->format_symbol = expected;
    } else if (kind == CP_PROJECT_LIB_FOOTPRINTS) {
        result->format_footprint = version;
    } else {
        result->format_table = version;
    }
    return true;
}

static bool rt_validate_project_formats(const CpContext *context,
                                        const ProjectTree *tree,
                                        RoundtripPlan *plan,
                                        CpRoundtripResult *result, CpError *error)
{
    plan->library_count = 0U;
    result->source_symbol_format_count = 0U;
    result->converted_library_count = 0U;
    for (size_t i = 0U; i < tree->file_count; ++i) {
        CpProjectLibKind kind = CP_PROJECT_LIB_SYMBOLS;
        if (rt_project_lib_kind(tree->files[i], &kind)
            && !rt_validate_project_file(context, tree, i, kind, plan,
                                         result, error)) {
            return false;
        }
    }
    return true;
}

static bool rt_collect_formats(CpContext *context, const ProjectTree *tree,
                               CpRoundtripResult *result, RoundtripPlan *plan,
                               bool *has_older, CpError *error)
{
    unsigned expected = cp_adapter_schematic_format();
    *has_older = false;
    result->source_format_count = 0U;
    plan->sheet_file_count = 0U;
    for (size_t i = 0U; i < context->sheet_count; ++i) {
        unsigned version = context->sheets[i].format_version;
        if (!rt_resolve_sheet_path(tree, context->sheets[i].file,
                                   plan->sheet_files[i])) {
            return rt_set_input(error, "malformed_sheet",
                "A schematic sheet file has no unambiguous on-disk identity.");
        }
        plan->sheet_formats[i] = version;
        plan->sheet_file_count++;
        if (version != expected) {
            *has_older = true;
        }
        if (!rt_add_source_format(result, version)) {
            return false;
        }
    }
    return true;
}

/* Accept one sheet file that matches without regard to letter case. Several
 * instances of the same file are one match. */
static bool rt_sheet_lookup_ci(const CpContext *context, const RoundtripPlan *plan,
                               const char *sheet, size_t *index)
{
    bool have = false;
    for (size_t i = 0U; i < context->sheet_count; ++i) {
        if (!rt_text_is_ci(context->sheets[i].file, sheet, CP_SHEET_FILE_CAP)
            && !rt_text_is_ci(plan->sheet_files[i], sheet, CP_SHEET_FILE_CAP)) {
            continue;
        }
        if (have && !cp_text_is(plan->sheet_files[i], plan->sheet_files[*index])) {
            return false;
        }
        *index = i;
        have = true;
    }
    return have;
}

static bool rt_sheet_lookup(const CpContext *context, const RoundtripPlan *plan,
                            const char *sheet, size_t *index)
{
    for (size_t i = 0U; i < context->sheet_count; ++i) {
        if (cp_text_is(context->sheets[i].file, sheet)
            || cp_text_is(plan->sheet_files[i], sheet)) {
            *index = i;
            return true;
        }
    }
    return rt_sheet_lookup_ci(context, plan, sheet, index);
}

static bool rt_validate_edit_args(const CpRoundtripRequest *request, CpError *error)
{
    if (request->edit_sheet == NULL || request->edit_reference == NULL
        || request->edit_value == NULL) {
        return rt_set_input(error, "usage",
            "Provide --edit-sheet, --edit-ref and --edit-value together.");
    }
    size_t value_len = rt_text_len(request->edit_value, CP_TEXT_CAP);
    if (value_len >= CP_TEXT_CAP) {
        return rt_set_limit(error, "The edit value exceeds the documented text budget.");
    }
    if (value_len == 0U
        || !cp_text_clean(request->edit_value, CP_TEXT_CAP, CP_TEXT_FIELD)) {
        return rt_set_input(error, "invalid_value",
            "The edit value must be nonempty valid UTF-8. A tab and a line break are the only control characters that it can have.");
    }
    size_t ref_len = rt_text_len(request->edit_reference, CP_TEXT_CAP);
    if (ref_len == 0U || ref_len >= CP_TEXT_CAP
        || !cp_text_is_name(request->edit_reference)
        || !cp_is_relative_name(request->edit_sheet)) {
        return rt_set_input(error, "invalid_target",
            "The edit sheet or reference is not a valid project-relative target.");
    }
    return true;
}

static bool rt_read_edit_sheet(CpContext *context, const char *sheet_file,
                               size_t *len, CpError *error)
{
    char path[CP_PATH_CAP];
    if (!cp_path_join(path, context->root_dir, sheet_file)) {
        return rt_set_limit(error, "The edit sheet path exceeds the documented budget.");
    }
    CpReadStatus read = cp_project_read_bounded(context->root_dir, path,
        context->sheet_buffer, CP_MAX_SHEET_BYTES, len);
    if (read == CP_READ_CLOSE) {
        return rt_set_io(error, "write_failed", "Cannot close the edit sheet source file.");
    }
    if (read == CP_READ_LIMIT) {
        return rt_set_limit(error,
            "A schematic sheet exceeds the documented 16 MiB read budget.");
    }
    if (read != CP_READ_OK) {
        return rt_set_input(error, "unreadable_sheet", "The edit sheet cannot be read.");
    }
    return true;
}

static bool rt_set_edit_error(CpEditStatus found, CpSexprStatus sexpr,
                              CpError *error)
{
    if (found == CP_EDIT_LIMIT) {
        return rt_set_limit(error, "The edit target exceeds the documented field budget.");
    }
    if (found == CP_EDIT_ERROR) {
        if (sexpr == CP_SEXPR_DEPTH || sexpr == CP_SEXPR_TOKENS
            || sexpr == CP_SEXPR_LIMIT) {
            return rt_set_limit(error,
                "The edit target exceeds the documented parser budget.");
        }
        return rt_set_input(error, "malformed_sheet", "The edit sheet is malformed.");
    }
    if (found == CP_EDIT_NOT_FOUND) {
        return rt_set_input(error, "invalid_target",
            "The reference was not found on the edit sheet.");
    }
    if (found == CP_EDIT_AMBIGUOUS) {
        return rt_set_input(error, "invalid_target",
            "The edit sheet has more than one symbol or unit with this reference, or the symbol has more than one Value field.");
    }
    return rt_set_input(error, "invalid_target",
        "The target symbol has no Value property on the edit sheet.");
}

static bool rt_is_edit_file(const RoundtripPlan *plan, size_t index)
{
    return cp_text_is(plan->sheet_files[index],
                      plan->sheet_files[plan->edit_sheet_index]);
}

/* A sheet file can have several instances with different references. Find the
 * symbol from every instance and refuse a reference that names two symbols. */
static bool rt_find_edit_span(const CpContext *context,
                              const CpRoundtripRequest *request,
                              RoundtripPlan *plan, size_t len, CpError *error)
{
    bool have = false;
    for (size_t i = 0U; i < context->sheet_count; ++i) {
        if (!rt_is_edit_file(plan, i)) {
            continue;
        }
        CpEditSpan span = {0U, 0U, {0}};
        CpSexprStatus sexpr = CP_SEXPR_OK;
        CpEditStatus found = cp_sheet_find_value(context->sheet_buffer, len,
            context->sheets[i].path, request->edit_reference, &span, &sexpr);
        if (found == CP_EDIT_NOT_FOUND) {
            continue;
        }
        if (found != CP_EDIT_FOUND) {
            return rt_set_edit_error(found, sexpr, error);
        }
        if (have && span.content_start != plan->edit_span.content_start) {
            return rt_set_input(error, "invalid_target",
                "The reference names different symbols in different instances of the edit sheet.");
        }
        plan->edit_span = span;
        have = true;
    }
    return have ? true : rt_set_edit_error(CP_EDIT_NOT_FOUND, CP_SEXPR_OK, error);
}

/* Record every sheet instance that shows the edited symbol. */
static bool rt_list_edit_instances(const CpContext *context,
                                   const RoundtripPlan *plan, size_t len,
                                   CpRoundtripResult *result, CpError *error)
{
    result->edit_instance_count = 0U;
    for (size_t i = 0U; i < context->sheet_count; ++i) {
        if (!rt_is_edit_file(plan, i)) {
            continue;
        }
        size_t slot = result->edit_instance_count;
        CpSexprStatus sexpr = CP_SEXPR_OK;
        CpEditStatus found = cp_sheet_value_reference(context->sheet_buffer, len,
            context->sheets[i].path, plan->edit_span.content_start,
            result->edit_instance_references[slot], &sexpr);
        if (found != CP_EDIT_FOUND) {
            return rt_set_edit_error(found, sexpr, error);
        }
        result->edit_instance_sheets[slot] = i;
        result->edit_instance_count++;
    }
    return true;
}

/* The reference of the request is unique in its instance of the edit sheet, so
 * it gives the identity of the edited symbol. In another instance the symbol
 * can have the same reference as a different symbol. */
static void rt_set_edit_uuid(const CpContext *context,
                             const CpRoundtripRequest *request,
                             const RoundtripPlan *plan,
                             CpRoundtripResult *result)
{
    for (size_t i = 0U; i < context->part_count; ++i) {
        if (rt_is_edit_file(plan, (size_t)context->part_sheet[i])
            && cp_text_is(context->parts[i].reference,
                          request->edit_reference)) {
            rt_copy_field(result->edit_uuid, CP_UUID_CAP,
                          context->parts[i].uuid);
            return;
        }
    }
}

/* The inventory of parts has no power symbols. The Value of a power symbol is
 * the name of a net. KiCad starts the reference of each power symbol with '#',
 * also if its library definition is changed. */
static bool rt_refuse_power_symbol(const CpContext *context,
                                   const CpRoundtripResult *result,
                                   CpError *error)
{
    size_t parts = 0U;
    bool marked = false;
    for (size_t i = 0U; i < context->part_count; ++i) {
        if (rt_edit_instance_of(context, result, i)
            < result->edit_instance_count) {
            parts++;
        }
    }
    for (size_t i = 0U; i < result->edit_instance_count; ++i) {
        marked = (bool)(marked || result->edit_instance_references[i][0] == '#');
    }
    if (!marked && parts >= result->edit_instance_count) {
        return true;
    }
    cp_error_set(error, CP_STATUS_INPUT, "invalid_input", "power_symbol",
        "The reference names a power symbol. Its Value is the name of a net, so this edit would change connections.",
        "Change a power net in KiCad, or select a part. This command changes the Value of parts only.");
    return false;
}

static bool rt_is_edit_reference(const CpRoundtripResult *result,
                                 const char *reference)
{
    for (size_t i = 0U; i < result->edit_instance_count; ++i) {
        if (cp_text_is(result->edit_instance_references[i], reference)) {
            return true;
        }
    }
    return false;
}

/* KiCad ends the reference of a symbol without annotation with '?'. Such a
 * reference names no part, so equal ones do not show that symbols are one part. */
static bool rt_is_unannotated(const char *reference)
{
    size_t len = rt_text_len(reference, CP_NAME_CAP);
    return (bool)(len > 0U && len < CP_NAME_CAP && reference[len - 1U] == '?');
}

/* edited counts the parts that are the edited symbol: one for each instance.
 * One more is a different symbol with the same identity and reference. A
 * reference without annotation counts only if the request selects by it. */
static bool rt_part_conflicts(const CpContext *context,
                              const CpRoundtripRequest *request,
                              const CpRoundtripResult *result, size_t part,
                              size_t *edited)
{
    const char *reference = context->parts[part].reference;
    if (rt_edit_instance_of(context, result, part)
        < result->edit_instance_count) {
        *edited += 1U;
        return (bool)(*edited > result->edit_instance_count);
    }
    return (bool)(rt_is_edit_reference(result, reference)
        && (!rt_is_unannotated(reference)
            || cp_text_is(reference, request->edit_reference)));
}

/* The units of one part, and duplicate references, can be on several sheets.
 * One edit changes one symbol, so the others would keep the old Value. */
static bool rt_refuse_shared_reference(const CpContext *context,
                                       const CpRoundtripRequest *request,
                                       const RoundtripPlan *plan,
                                       const CpRoundtripResult *result,
                                       CpError *error)
{
    size_t edited = 0U;
    for (size_t i = 0U; i < context->part_count; ++i) {
        if (!rt_part_conflicts(context, request, result, i, &edited)) {
            continue;
        }
        bool same_file = rt_is_edit_file(plan, (size_t)context->part_sheet[i]);
        cp_error_set(error, CP_STATUS_INPUT, "invalid_input",
            "reference_not_unique",
            same_file
                ? "Another symbol in another instance of the edit sheet has the same reference as the edited symbol. The edit would give one reference two Values."
                : "A symbol or unit in another sheet file has the same reference as the edited symbol. The edit would give one reference two Values.",
            "Change the Value of all units in KiCad, or give each part its own reference, then repeat the edit.");
        return false;
    }
    return true;
}

static bool rt_check_edit_size(CpContext *context, const CpRoundtripRequest *request,
                               const RoundtripPlan *plan, size_t len, CpError *error)
{
    size_t new_len = 0U;
    CpEditStatus checked = cp_sheet_replace_value(context->sheet_buffer,
        CP_MAX_SHEET_BYTES + 1U, len, &plan->edit_span, request->edit_value, &new_len);
    if (checked == CP_EDIT_LIMIT) {
        return rt_set_limit(error,
            "The edited schematic exceeds the documented 16 MiB sheet budget.");
    }
    if (checked != CP_EDIT_FOUND) {
        return rt_set_input(error, "invalid_target",
            "The edit cannot be applied to the target field.");
    }
    return true;
}

static bool rt_prepare_edit(CpContext *context, const CpRoundtripRequest *request,
                            CpRoundtripResult *result, RoundtripPlan *plan,
                            CpError *error)
{
    if (!request->edit_requested) {
        return true;
    }
    if (!rt_validate_edit_args(request, error)) {
        return false;
    }
    size_t sheet_index = 0U;
    if (!rt_sheet_lookup(context, plan, request->edit_sheet, &sheet_index)) {
        return rt_set_input(error, "invalid_target",
            "The edit sheet is not an unambiguous part of the project hierarchy.");
    }
    size_t len = 0U;
    if (!rt_read_edit_sheet(context, plan->sheet_files[sheet_index], &len, error)) {
        return false;
    }
    for (size_t i = 0U; i < len; ++i) {
        rt_planned_sheet[i] = context->sheet_buffer[i];
    }
    plan->edit_source_len = len;
    plan->edit_sheet_index = sheet_index;
    if (!rt_find_edit_span(context, request, plan, len, error)
        || !rt_list_edit_instances(context, plan, len, result, error)) {
        return false;
    }
    rt_set_edit_uuid(context, request, plan, result);
    if (!rt_refuse_power_symbol(context, result, error)
        || !rt_refuse_shared_reference(context, request, plan, result, error)
        || !rt_check_edit_size(context, request, plan, len, error)) {
        return false;
    }
    plan->edit_has_span = true;
    result->edit_present = true;
    if (!cp_copy(result->edit_sheet, CP_SHEET_FILE_CAP, plan->sheet_files[sheet_index])
        || !cp_copy(result->edit_reference, CP_TEXT_CAP, request->edit_reference)
        || !cp_copy(result->edit_old_value, CP_TEXT_CAP, plan->edit_span.old_value)
        || !cp_copy(result->edit_new_value, CP_TEXT_CAP, request->edit_value)) {
        return rt_set_limit(error, "The edit report exceeds the documented name budget.");
    }
    plan->source_digest = rt_compute_digest(context, result);
    return true;
}

static bool rt_plan_mode(CpContext *context, const CpRoundtripRequest *request,
                         CpRoundtripResult *result, RoundtripPlan *plan,
                         ProjectTree *tree, CpError *error)
{
    if (!scan_project_tree(context->root_dir, tree, error)) {
        return false;
    }
    bool has_older = false;
    if (!rt_collect_formats(context, tree, result, plan, &has_older, error)) {
        return false;
    }
    if (!rt_validate_project_formats(context, tree, plan, result, error)) {
        return false;
    }
    has_older = (bool)(has_older || plan->library_count > 0U);
    plan->source_digest = rt_compute_digest(context, NULL);
    result->formats_unchanged = (bool)(!has_older);
    result->libraries_unchanged = rt_recorded_libraries_match(result);
    result->patch = rt_compute_patch(result);
    result->conversion_required = has_older;
    if (request->mode == CP_RT_MODE_CONVERT) {
        if (!has_older) {
            return rt_set_scope(error, "conversion_not_required",
                "All schematic sheets and local symbol libraries already use the profile format identifiers.",
                "Use the default round trip or --toolchain-only for an unchanged format.");
        }
        if (tree->board_present) {
            return rt_set_scope(error, "board_incompatible",
                "Phase 1 cannot convert a schematic independently of an existing board file.",
                "Keep the project unchanged and convert it in a supported KiCad workflow with its board.");
        }
        return validate_recorded_compat(request, result, error);
    }
    plan->keep_formats = (bool)(request->keep_formats
                                && request->mode == CP_RT_MODE_ROUND_TRIP);
    if (has_older && !plan->keep_formats) {
        return rt_set_format(error, "format_conversion_required",
            "An older schematic or symbol library format needs an explicit conversion copy.",
            "Use --convert on a separate copy to convert the complete hierarchy and the local symbol libraries with the selected toolchain.");
    }
    if (request->mode == CP_RT_MODE_TOOLCHAIN_ONLY) {
        if (!validate_recorded_compat(request, result, error)) {
            return false;
        }
        return true;
    }
    return rt_prepare_edit(context, request, result, plan, error);
}

static bool rt_render_profile(const CpRoundtripResult *result,
                              char profile[CP_MAX_PROFILE_BYTES], size_t *len)
{
    CpText text;
    cp_text_init(&text, profile, CP_MAX_PROFILE_BYTES);
    cp_text_add(&text, "{\n  \"schema\": \"copperline.toolchain.v1\",\n");
    cp_text_add(&text, "  \"adapter\": \"kicad\",\n  \"profile_id\": \"");
    cp_text_add(&text, cp_adapter_profile_id());
    cp_text_add(&text, "\",\n  \"build\": {\n    \"version\": \"");
    cp_text_add(&text, result->toolchain.selected_version);
    cp_text_add(&text, "\",\n    \"commit\": \"");
    cp_text_add(&text, result->toolchain.selected_commit);
    cp_text_add(&text, "\"\n  },\n  \"libraries\": {\n    \"symbols\": {\n      \"fingerprint\": \"");
    cp_text_add(&text, result->toolchain.symbols_fp);
    cp_text_add(&text, "\"\n    },\n    \"footprints\": {\n      \"fingerprint\": \"");
    cp_text_add(&text, result->toolchain.footprints_fp);
    cp_text_add(&text, "\"\n    }\n  }\n}\n");
    if (text.failed) {
        return false;
    }
    *len = text.len;
    return true;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static CpReadStatus rt_profile_unchanged(CopyState *state, const char *profile_rel,
                                         const char *profile, size_t profile_len)
{
    char source_path[CP_PATH_CAP];
    if (!cp_path_join(source_path, state->source_root, profile_rel)) {
        return CP_READ_MISSING;
    }
    size_t existing_len = 0U;
    CpReadStatus existing = cp_project_read_bounded(state->source_root, source_path,
        state->context->sheet_buffer, CP_MAX_PROFILE_BYTES, &existing_len);
    if (existing != CP_READ_OK) {
        return existing;
    }
    return rt_bytes_equal(state->context->sheet_buffer, existing_len,
                          profile, profile_len) ? CP_READ_OK : CP_READ_UNREADABLE;
}

static bool rt_write_toolchain_copy(CopyState *state, CpRoundtripResult *result,
                                    CpError *error)
{
    /* Too large for the stack. The engine has one thread. */
    static char profile[CP_MAX_PROFILE_BYTES];
    size_t profile_len = 0U;
    cp_zero_bytes(profile, sizeof profile);
    if (!rt_render_profile(result, profile, &profile_len)) {
        return rt_set_io(error, "write_failed",
            "Cannot render the recorded toolchain profile.");
    }
    const char *profile_rel = state->has_profile_rel
        ? state->profile_rel : "copperline-toolchain.json";
    if (state->total_bytes + (unsigned long long)profile_len
        > (unsigned long long)CP_MAX_TREE_TOTAL_BYTES) {
        return rt_set_limit(error,
            "With the recorded toolchain profile, the files of the project have more than 67108864 bytes (64 MiB) together.");
    }
    state->total_bytes += (unsigned long long)profile_len;
    if (!rt_write_new_file(state->stage_dir, profile_rel, profile,
                           profile_len, error)) {
        return false;
    }
    state->file_count++;
    uint64_t written = 14695981039346656037ULL;
    cp_hash_fnv1a_update(&written, (const unsigned char *)profile, profile_len);
    size_t profile_index = rt_tree_find(state->tree, profile_rel);
    if (profile_index < state->tree->file_count) {
        state->hashes[profile_index] = written;
        state->hash_valid[profile_index] = true;
    } else {
        state->profile_added = true;
        state->profile_hash = written;
    }
    CpReadStatus existing = rt_profile_unchanged(state, profile_rel, profile,
                                                 profile_len);
    if (existing == CP_READ_CLOSE) {
        return rt_set_io(error, "write_failed",
            "Cannot close the recorded toolchain profile source file.");
    }
    if (existing == CP_READ_OK) {
        return true;
    }
    return rt_add_changed(result, profile_rel, error);
}

static bool rt_run_upgrade_file(const CpContext *context, const char *stage_root,
                                const char *rel, // NOLINT(bugprone-easily-swappable-parameters)
                                bool library, CpError *error)
{
    const CpCandidate *cand = rt_selected(context);
    if (cand == NULL) {
        return rt_set_env(error, "unsupported_version",
            "No selected KiCad toolchain is available for format conversion.",
            "Select a tested KiCad 10 build with the official libraries.");
    }
    char staged[CP_PATH_CAP];
    if (!cp_path_join(staged, stage_root, rel)) {
        return rt_set_limit(error, "A sheet or library path exceeds the documented budget.");
    }
    const char *argv[5] = {NULL, NULL, NULL, NULL, NULL};
    if (!cp_adapter_upgrade_argv(cand->launch_path, staged, library, argv)) {
        return rt_set_env(error, "unsupported_version",
            "The selected adapter does not define a format upgrade command.",
            "Use a tested KiCad 10 build with the kicad-10 adapter.");
    }
    char out[256] = {0};
    size_t out_len = 0U;
    int exit_code = 0;
    CpSpawnResult spawn = cp_platform_spawn_capture(argv, context->toolchain.timeout_ms,
        context->root_dir, cand->library_root, out, sizeof out, &out_len, &exit_code);
    if (spawn == CP_SPAWN_TIMEOUT) {
        cp_error_set(error, CP_STATUS_TIMEOUT, "timeout", "timeout",
            "The kicad-cli upgrade command did not answer within the subprocess time budget.",
            "Check the selected kicad-cli executable or increase COPPERLINE_KICAD_TIMEOUT_MS within 100..60000 ms.");
        return false;
    }
    if (spawn != CP_SPAWN_OK) {
        return rt_set_tool(error, "conversion_failed",
            library ? "kicad-cli sym upgrade failed while converting the copy."
                    : "kicad-cli sch upgrade failed while converting the copy.");
    }
    return true;
}

static bool rt_run_upgrade(CpContext *context, const char *stage_root,
                           const RoundtripPlan *plan, CpError *error)
{
    for (size_t i = 0U; i < plan->sheet_file_count; ++i) {
        if (!rt_run_upgrade_file(context, stage_root, plan->sheet_files[i],
                                 false, error)) {
            return false;
        }
    }
    return true;
}

static bool rt_build_prl_rel(const char *project_name,
                             char out[CP_SHEET_FILE_CAP])
{
    CpText text;
    cp_text_init(&text, out, CP_SHEET_FILE_CAP);
    cp_text_add(&text, project_name);
    cp_text_add(&text, ".kicad_prl");
    return (bool)(!text.failed);
}

static bool rt_recopy_prl(const CpContext *context, CpDirRef *stage_dir,
                          const char *rel, CpError *error)
{
    char src_path[CP_PATH_CAP];
    if (!cp_path_join(src_path, context->root_dir, rel)) {
        return rt_set_limit(error, "A project file path exceeds the documented budget.");
    }
    CpPlatformFile src = {-1, NULL, false, {0}};
    CpPlatformFile dst = {-1, NULL, false, {0}};
    if (cp_platform_file_open(&src, context->root_dir, src_path) != CP_FILE_OK) {
        return rt_set_input(error, "unreadable_project", "A project file cannot be read.");
    }
    if (!rt_create_file_under(stage_dir, rel, &dst, error)) {
        if (!cp_platform_file_close(&src)) {
            return rt_set_io(error, "write_failed",
                "Cannot close project local state after staging creation failed.");
        }
        return rt_set_io(error, "write_failed", "Cannot restore staged project local state.");
    }
    unsigned long long total = 0ULL;
    uint64_t hash = rt_initial_hash();
    bool copied = rt_stream_copy(&src, &dst, &total,
                                 (unsigned long long)CP_MAX_TREE_TOTAL_BYTES,
                                 &hash, error);
    bool closed = rt_close_pair(&src, &dst);
    if (!copied) {
        return false;
    }
    if (!closed) {
        return rt_set_io(error, "write_failed",
            "Cannot close project local state or its staged copy.");
    }
    return true;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool rt_resolve_prl_rel(const ProjectTree *tree, const char *project_name,
                               char out[CP_SHEET_FILE_CAP], bool *present,
                               CpError *error)
{
    char canonical[CP_SHEET_FILE_CAP];
    *present = false;
    if (!rt_build_prl_rel(project_name, canonical)) {
        return rt_set_limit(error, "The project local state path exceeds the documented budget.");
    }
    size_t exact = rt_tree_find(tree, canonical);
    if (exact < tree->file_count) {
        *present = true;
        return cp_copy(out, CP_SHEET_FILE_CAP, tree->files[exact]);
    }
    size_t matches = 0U;
    size_t found = 0U;
    for (size_t i = 0U; i < tree->file_count; ++i) {
        if (rt_text_is_ci(tree->files[i], canonical, CP_SHEET_FILE_CAP)) {
            matches++;
            found = i;
        }
    }
    if (matches != 1U) {
        return true;
    }
    *present = true;
    return cp_copy(out, CP_SHEET_FILE_CAP, tree->files[found]);
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool rt_restore_prl(CpContext *context, CpDirRef *stage_dir,
                           const char *project_name, const ProjectTree *tree,
                           CpError *error)
{
    char canonical[CP_SHEET_FILE_CAP];
    if (!rt_build_prl_rel(project_name, canonical)) {
        return rt_set_limit(error, "The project local state path exceeds the documented budget.");
    }
    char actual[CP_SHEET_FILE_CAP];
    bool present = false;
    if (!rt_resolve_prl_rel(tree, project_name, actual, &present, error)) {
        return false;
    }
    if (!rt_unlink_under(stage_dir, canonical, error)) {
        return false;
    }
    if (!present) {
        return true;
    }
    if (!cp_text_is(actual, canonical)) {
        if (!rt_unlink_under(stage_dir, actual, error)) {
            return false;
        }
    }
    return rt_recopy_prl(context, stage_dir, actual, error);
}

static bool rt_verify_loaded_copy(CpContext *context, const RoundtripPlan *plan,
                                  CpError *error)
{
    if (context->sheet_count != plan->sheet_file_count) {
        return rt_set_tool(error, "conversion_incomplete",
            "The converted copy hierarchy differs from the source project.");
    }
    unsigned expected = cp_adapter_schematic_format();
    for (size_t i = 0U; i < context->sheet_count; ++i) {
        if (context->sheets[i].format_version != expected
            && !plan->keep_formats) {
            return rt_set_tool(error, "conversion_incomplete",
                "The converted copy does not use the profile schematic format identifier.");
        }
    }
    SemanticDigest staged = rt_compute_digest(context, NULL);
    if (!rt_digest_equal(&staged, &plan->source_digest)) {
        return rt_set_tool(error, "conversion_mismatch",
            "The converted copy changed sheet, part or label identities or values.");
    }
    return true;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool rt_hash_open_file(CpPlatformFile *file, unsigned long long *size,
                              uint64_t *hash, const char *read_reason,
                              CpError *error)
{
    /* Too large for the stack. The engine has one thread. */
    static char chunk[16384];
    unsigned long long total = 0ULL;
    uint64_t value = rt_initial_hash();
    size_t steps = (size_t)(CP_MAX_TREE_FILE_BYTES / (int)sizeof chunk) + 2U;
    bool complete = false;
    for (size_t step = 0U; step < steps; ++step) {
        size_t got = 0U;
        if (cp_platform_file_read(file, chunk, sizeof chunk, &got) != CP_FILE_OK) {
            break;
        }
        if (got == 0U) {
            complete = true;
            break;
        }
        total += (unsigned long long)got;
        if (total > (unsigned long long)CP_MAX_TREE_FILE_BYTES) {
            break;
        }
        cp_hash_fnv1a_update(&value, (const unsigned char *)chunk, got);
    }
    bool closed = cp_platform_file_close(file);
    if (!complete) {
        if (cp_text_is(read_reason, "conversion_incomplete")) {
            return rt_set_tool(error, "conversion_incomplete",
                "A converted schematic sheet cannot be read back.");
        }
        return rt_set_tool(error, "conversion_mismatch",
            "A converted project file cannot be read back within the documented budget.");
    }
    if (!closed) {
        return rt_set_io(error, "write_failed",
            "Cannot close a converted project file after reading it back.");
    }
    *size = total;
    *hash = value;
    return true;
}

static bool rt_hash_staged_sheet(CpDirRef *stage_dir, const char *rel,
                                 uint64_t *hash, CpError *error)
{
    CpPlatformFile file = {-1, NULL, false, {0}};
    if (rt_open_file_under_raw(stage_dir, rel, &file) != CP_FILE_OK) {
        return rt_set_tool(error, "conversion_incomplete",
            "A converted schematic sheet cannot be read back.");
    }
    unsigned long long size = 0ULL;
    return rt_hash_open_file(&file, &size, hash, "conversion_incomplete", error);
}

static bool rt_record_one_converted(CpDirRef *stage_dir, const char *rel,
                                    bool source_old, const CopyState *state,
                                    CpRoundtripResult *result, CpError *error)
{
    size_t tree_index = rt_tree_find(state->tree, rel);
    if (tree_index >= state->tree->file_count) {
        return rt_set_tool(error, "conversion_incomplete",
            "A converted schematic sheet is missing from the copy.");
    }
    uint64_t staged_hash = 0ULL;
    if (!rt_hash_staged_sheet(stage_dir, rel, &staged_hash, error)) {
        return false;
    }
    bool changed = (bool)(!state->hash_valid[tree_index]
        || staged_hash != state->hashes[tree_index] || source_old);
    if (!changed) {
        return true;
    }
    if (!rt_add_converted(result, rel, error)) {
        return false;
    }
    return rt_add_changed(result, rel, error);
}

static bool rt_tree_has_dir(const ProjectTree *tree, const char *rel)
{
    for (size_t i = 1U; i < tree->dir_count; ++i) {
        if (cp_text_is(tree->dirs[i], rel)) {
            return true;
        }
    }
    return false;
}

static bool rt_plan_has_sheet(const RoundtripPlan *plan, const char *rel)
{
    for (size_t i = 0U; i < plan->sheet_file_count; ++i) {
        if (cp_text_is(plan->sheet_files[i], rel)) {
            return true;
        }
    }
    return false;
}

typedef struct {
    const CpDirRef *stage_root;
    const RoundtripPlan *plan;
    const CopyState *state;
    CpError *error;
    char stack[CP_MAX_PROJECT_DIRS + 1U][CP_SHEET_FILE_CAP];
    unsigned stack_count;
    size_t file_count;
    size_t dir_count;
    unsigned long long total_bytes;
    /* True after KiCad converted the sheets. Else each file has known bytes. */
    bool converted;
    bool edit_changed;
} StagedVerify;

/* Compare the text of a sheet with the escaped form of a value. */
static bool rt_escaped_is(const char *text, size_t len, const char *value)
{
    size_t used = 0U;
    for (size_t i = 0U; i < CP_TEXT_CAP && value[i] != '\0'; ++i) {
        char escaped[3];
        size_t width = cp_sheet_escape_char(value[i], escaped) ? 2U : 1U;
        if (len - used < width || !rt_bytes_equal(&text[used], width, escaped, width)) {
            return false;
        }
        used += width;
    }
    return (bool)(used == len);
}

/* The sheet must be the planned bytes with only the new Value in the span. */
static bool rt_is_planned_edit(const CopyState *state, const char *text,
                               size_t len)
{
    size_t start = state->edit_span.content_start;
    size_t end = state->edit_span.content_end;
    if (start > end || end > state->edit_source_len) {
        return false;
    }
    size_t tail = state->edit_source_len - end;
    if (len < start || len - start < tail) {
        return false;
    }
    return (bool)(rt_bytes_equal(text, start, rt_planned_sheet, start)
        && rt_escaped_is(&text[start], len - start - tail, state->edit_value)
        && rt_bytes_equal(&text[len - tail], tail, &rt_planned_sheet[end], tail));
}

static bool rt_read_open_file(CpPlatformFile *file, char *buffer, size_t cap,
                              size_t *len)
{
    size_t used = 0U;
    bool complete = false;
    for (size_t step = 0U; step <= cap && used < cap && !complete; ++step) {
        size_t got = 0U;
        if (cp_platform_file_read(file, &buffer[used], cap - used, &got)
            != CP_FILE_OK) {
            break;
        }
        used += got;
        complete = (bool)(got == 0U);
    }
    *len = used;
    return complete;
}

static bool rt_staged_edit_ok(StagedVerify *verify, CpPlatformFile *file)
{
    char *buffer = verify->state->context->sheet_buffer;
    size_t len = 0U;
    bool complete = rt_read_open_file(file, buffer, CP_MAX_SHEET_BYTES + 1U,
                                      &len);
    if (!cp_platform_file_close(file)) {
        return rt_set_io(verify->error, "write_failed",
            "Cannot close the edited sheet after reading it back.");
    }
    if (!complete || !rt_is_planned_edit(verify->state, buffer, len)) {
        return rt_set_tool(verify->error, "conversion_mismatch",
            "The edited sheet in the copy differs from the planned edit.");
    }
    verify->edit_changed = (bool)!rt_bytes_equal(buffer, len, rt_planned_sheet,
                                                 verify->state->edit_source_len);
    return true;
}

static bool rt_read_library(CpDirRef *stage_dir, const char *rel, char *buffer,
                            size_t *length, CpError *error)
{
    CpPlatformFile file = {-1, NULL, false, {0}};
    if (rt_open_file_under_raw(stage_dir, rel, &file) != CP_FILE_OK) {
        return rt_set_tool(error, "conversion_incomplete",
            "A local symbol library in the copy cannot be read.");
    }
    bool complete = rt_read_open_file(&file, buffer,
                                      (size_t)CP_CONVERT_MAX_BYTES + 1U, length);
    if (!cp_platform_file_close(&file)) {
        return rt_set_io(error, "write_failed",
            "Cannot close a local symbol library after reading it back.");
    }
    if (!complete) {
        return rt_set_limit(error,
            "A local symbol library is larger than the 4 MiB conversion budget.");
    }
    return true;
}

static uint64_t rt_hash_bytes(const char *text, size_t length)
{
    uint64_t hash = rt_initial_hash();
    cp_hash_fnv1a_update(&hash, (const unsigned char *)text, length);
    return hash;
}

static bool rt_library_error(CpError *error, const char *reason, // NOLINT(bugprone-easily-swappable-parameters)
                             const char *before, const char *rel)
{
    char message[sizeof error->message];
    CpText text;
    cp_text_init(&text, message, sizeof message);
    cp_text_add(&text, before);
    cp_text_add(&text, rel);
    if (rt_library.work.symbol_name[0] != '\0') {
        cp_text_add(&text, ", symbol ");
        cp_text_add(&text, rt_library.work.symbol_name);
    }
    cp_text_add(&text, ".");
    return rt_set_tool(error, reason, text.failed
        ? "The conversion of a local symbol library failed." : message);
}

/* Compare the library that KiCad wrote with the library of the source. */
static bool rt_check_library(const char *rel, CpError *error)
{
    CpKlibReader *reader = &rt_library.work.reader;
    bool same = cp_library_same(rt_library.before, rt_library.before_length,
                                rt_library.after, rt_library.after_length,
                                &rt_library.work);
    if (!same) {
        return rt_library_error(error, "conversion_mismatch",
            "The conversion changed, or Copperline cannot compare, the local symbol library ",
            rel);
    }
    if (reader->version != cp_adapter_symbol_format()) {
        return rt_library_error(error, "conversion_incomplete",
            "KiCad did not write the profile format of the local symbol library ",
            rel);
    }
    return true;
}

/* Convert one local symbol library in the copy, and read it back. From here on
 * the copy must have the converted bytes. */
static bool rt_convert_library(const CpContext *context, const char *stage_root,
                               size_t index, CopyState *state,
                               CpRoundtripResult *result, CpError *error)
{
    const char *rel = state->tree->files[index];
    rt_library.work.symbol_name[0] = '\0';
    if (!rt_read_library(state->stage_dir, rel, rt_library.before,
                         &rt_library.before_length, error)) {
        return false;
    }
    if (!state->hash_valid[index]
        || rt_hash_bytes(rt_library.before, rt_library.before_length)
            != state->hashes[index]) {
        return rt_library_error(error, "conversion_mismatch",
            "A tool changed the copy of the local symbol library ", rel);
    }
    if (!rt_run_upgrade_file(context, stage_root, rel, true, error)
        || !rt_read_library(state->stage_dir, rel, rt_library.after,
                            &rt_library.after_length, error)
        || !rt_check_library(rel, error)) {
        return false;
    }
    state->hashes[index] = rt_hash_bytes(rt_library.after,
                                         rt_library.after_length);
    if (result->converted_library_count >= CP_CONVERT_MAX_LIBRARIES
        || !cp_copy(result->converted_libraries[result->converted_library_count],
                    CP_SHEET_FILE_CAP, rel)) {
        return rt_set_limit(error,
            "The converted-library report exceeds the documented budget.");
    }
    result->converted_library_count++;
    return rt_add_changed(result, rel, error);
}

static bool rt_convert_libraries(const CpContext *context, const char *stage_root,
                                 const RoundtripPlan *plan, CopyState *state,
                                 CpRoundtripResult *result, CpError *error)
{
    for (size_t i = 0U; i < plan->library_count; ++i) {
        if (!rt_convert_library(context, stage_root, plan->libraries[i], state,
                                result, error)) {
            return false;
        }
    }
    return true;
}

/* Find the hash of the bytes that were written for this file. */
static bool rt_written_hash(const CopyState *state, const char *rel,
                            uint64_t *hash)
{
    size_t index = rt_tree_find(state->tree, rel);
    if (index < state->tree->file_count) {
        *hash = state->hashes[index];
        return state->hash_valid[index];
    }
    *hash = state->profile_hash;
    return (bool)(state->profile_added
                  && cp_text_is(rel, "copperline-toolchain.json"));
}

static bool rt_staged_size_ok(StagedVerify *verify, CpPlatformFile *file,
                              unsigned long long *size)
{
    if (cp_platform_file_size_handle(file, size)
        && *size <= (unsigned long long)CP_MAX_TREE_FILE_BYTES
        && verify->total_bytes + *size
            <= (unsigned long long)CP_MAX_TREE_TOTAL_BYTES) {
        return true;
    }
    if (!cp_platform_file_close(file)) {
        return rt_set_io(verify->error, "write_failed",
            "Cannot close a converted project file after checking its size.");
    }
    return rt_set_tool(verify->error, "conversion_mismatch",
        "A converted project file exceeds the documented size budget.");
}

/* Check the content through the open handle, and close it. */
static bool rt_staged_content_ok(StagedVerify *verify, CpPlatformFile *file,
                                 const char *rel)
{
    const CopyState *state = verify->state;
    if (verify->converted && rt_plan_has_sheet(verify->plan, rel)) {
        if (!cp_platform_file_close(file)) {
            return rt_set_io(verify->error, "write_failed",
                "Cannot close a converted schematic sheet after checking its size.");
        }
        return true;
    }
    if (state->edit_enabled && cp_text_is(rel, state->edit_rel)) {
        return rt_staged_edit_ok(verify, file);
    }
    uint64_t written = 0ULL;
    uint64_t staged = 0ULL;
    unsigned long long hashed = 0ULL;
    bool known = rt_written_hash(state, rel, &written);
    if (!rt_hash_open_file(file, &hashed, &staged, "conversion_mismatch",
                           verify->error)) {
        return false;
    }
    if (!known || staged != written) {
        return rt_set_tool(verify->error, "conversion_mismatch",
            "The converted copy changed non-sheet project content.");
    }
    return true;
}

static bool rt_staged_file_ok(StagedVerify *verify, const CpDirRef *dir,
                              const char *name, // NOLINT(bugprone-easily-swappable-parameters)
                              const char *rel)
{
    const ProjectTree *source = verify->state->tree;
    uint64_t ignored = 0ULL;
    if (rt_tree_find(source, rel) >= source->file_count
        && !rt_written_hash(verify->state, rel, &ignored)) {
        return rt_set_tool(verify->error, "conversion_mismatch",
            "The converted copy contains unexpected tool files not present in the source.");
    }
    if (verify->file_count >= verify->state->file_count) {
        return rt_set_tool(verify->error, "conversion_mismatch",
            "The converted copy has more files than were written.");
    }
    CpPlatformFile file = {-1, NULL, false, {0}};
    if (cp_platform_file_open_at(&file, dir, name) != CP_FILE_OK) {
        return rt_set_tool(verify->error, "conversion_mismatch",
            "A converted project entry is not a readable regular file.");
    }
    unsigned long long size = 0ULL;
    if (!rt_staged_size_ok(verify, &file, &size)
        || !rt_staged_content_ok(verify, &file, rel)) {
        return false;
    }
    verify->total_bytes += size;
    verify->file_count++;
    return true;
}

static bool rt_staged_add_dir(StagedVerify *verify, const char *rel)
{
    if (rt_rel_depth(rel) + 1U > CP_MAX_TREE_DEPTH
        || !rt_tree_has_dir(verify->state->tree, rel)) {
        return rt_set_tool(verify->error, "conversion_mismatch",
            "The converted copy contains unexpected tool directories.");
    }
    if (verify->stack_count >= (CP_MAX_PROJECT_DIRS + 1U)
        || verify->dir_count > (size_t)CP_MAX_PROJECT_DIRS
        || !cp_copy(verify->stack[verify->stack_count], CP_SHEET_FILE_CAP, rel)) {
        return rt_set_tool(verify->error, "conversion_mismatch",
            "The converted copy exceeds the documented directory budget.");
    }
    verify->stack_count++;
    verify->dir_count++;
    return true;
}

static bool rt_staged_entry(StagedVerify *verify, const CpDirRef *dir,
                            const char *rel_dir, const char *name)
{
    char rel[CP_SHEET_FILE_CAP];
    if (!rt_join_rel(rel, rel_dir, name)) {
        return rt_set_tool(verify->error, "conversion_mismatch",
            "A converted project entry path exceeds the documented budget.");
    }
    CpEntryKind kind = cp_platform_entry_kind_at(dir, name);
    if (kind == CP_ENTRY_DIR) {
        return rt_staged_add_dir(verify, rel);
    }
    if (kind != CP_ENTRY_FILE) {
        return rt_set_tool(verify->error, "conversion_mismatch",
            "The converted copy contains an unexpected tool entry kind.");
    }
    return rt_staged_file_ok(verify, dir, name, rel);
}

static bool rt_staged_entries_ok(StagedVerify *verify, const CpDirRef *dir,
                                 const char *rel_dir,
                                 char names[][CP_NAME_CAP], size_t listed)
{
    for (size_t i = 0U; i < listed; ++i) {
        if (!rt_staged_entry(verify, dir, rel_dir, names[i])) {
            return false;
        }
    }
    return true;
}

static bool rt_staged_list_dir(StagedVerify *verify, const char *rel_dir)
{
    CpDirRef opened;
    bool is_root = false;
    if (!rt_open_dir_raw((CpDirRef *)verify->stage_root, rel_dir, &opened,
                         &is_root)) {
        return rt_set_tool(verify->error, "conversion_mismatch",
            "A converted project directory cannot be verified.");
    }
    const CpDirRef *dir = is_root ? verify->stage_root : &opened;
    /* Too large for the stack. The engine has one thread. */
    static char names[CP_MAX_SCAN_ENTRIES][CP_NAME_CAP];
    size_t listed = 0U;
    CpScanStatus scan = cp_platform_list_names_at(dir, names,
                                                  CP_MAX_SCAN_ENTRIES, &listed);
    bool ok = (bool)(scan == CP_SCAN_OK);
    if (ok) {
        ok = rt_staged_entries_ok(verify, dir, rel_dir, names, listed);
    }
    bool closed = true;
    if (!is_root) {
        closed = cp_platform_dir_close(&opened);
    }
    if (!closed) {
        return rt_set_io(verify->error, "write_failed",
            "Cannot close a converted project directory after verification.");
    }
    if (!ok && scan != CP_SCAN_OK) {
        return rt_set_tool(verify->error, "conversion_mismatch",
            "The converted copy contains unexpected tool entries that cannot be verified.");
    }
    return ok;
}

static bool rt_verify_staged_inventory(const CpDirRef *stage_root,
                                       const RoundtripPlan *plan,
                                       const CopyState *state,
                                       CpRoundtripResult *result,
                                       CpError *error)
{
    /* Too large for the stack. The engine has one thread, and each run clears
     * it first. */
    static StagedVerify verify;
    cp_zero_bytes(&verify, sizeof verify);
    verify.stage_root = stage_root;
    verify.plan = plan;
    verify.state = state;
    verify.error = error;
    verify.stack_count = 1U;
    verify.dir_count = 1U;
    verify.converted = (bool)(result->mode == CP_RT_MODE_CONVERT);
    verify.stack[0][0] = '\0';
    while (verify.stack_count > 0U) {
        char current[CP_SHEET_FILE_CAP];
        verify.stack_count--;
        if (!cp_copy(current, sizeof current, verify.stack[verify.stack_count])
            || !rt_staged_list_dir(&verify, current)) {
            return false;
        }
    }
    if (verify.file_count != state->file_count
        || verify.dir_count != state->tree->dir_count) {
        return rt_set_tool(error, "conversion_mismatch",
            "The converted copy file inventory differs from the source project.");
    }
    result->file_count = verify.file_count;
    return verify.edit_changed ? rt_add_changed(result, state->edit_rel, error)
                               : true;
}

static bool rt_record_converted(CpDirRef *stage_dir, const RoundtripPlan *plan,
                                const CopyState *state, CpRoundtripResult *result,
                                CpError *error)
{
    unsigned expected = cp_adapter_schematic_format();
    for (size_t i = 0U; i < plan->sheet_file_count; ++i) {
        bool source_old = (bool)(plan->sheet_formats[i] != expected);
        if (!rt_record_one_converted(stage_dir, plan->sheet_files[i], source_old,
                                     state, result, error)) {
            return false;
        }
    }
    return true;
}

static bool rt_stage_anchor_ok(const CpDirRef *parent_dir,
                               const char *stage_name,
                               const CpDirRef *stage_dir,
                               const CpDirIdentity *owned)
{
    if (parent_dir == NULL || stage_name == NULL || stage_dir == NULL
        || owned == NULL) {
        return false;
    }
    CpDirIdentity id = {0U, 0U};
    return (bool)(cp_platform_dir_identity_ref(stage_dir, &id)
        && id.part1 == owned->part1 && id.part2 == owned->part2
        && cp_platform_dir_matches_at(parent_dir, stage_name, owned));
}

#ifdef COPPERLINE_TEST_FAULTS
/* Replace one file during a test. The variable has the form
 * "<relative file>|<file with the new bytes>". */
static void rt_test_replace(CpDirRef *root, const char *variable)
{
    static char data[CP_MAX_SHEET_BYTES + 1];
    char spec[CP_ENV_CAP] = {0};
    char rel[CP_SHEET_FILE_CAP] = {0};
    CpPlatformFile file = {-1, NULL, false, {0}};
    CpError ignored = {0};
    size_t bar = 0U;
    size_t len = 0U;
    if (cp_platform_env_get(variable, spec, sizeof spec) != CP_ENV_OK) {
        return;
    }
    while (bar < sizeof spec - 1U && spec[bar] != '\0' && spec[bar] != '|') {
        bar++;
    }
    if (spec[bar] != '|' || !rt_copy_span(rel, sizeof rel, spec, 0U, bar)
        || cp_platform_file_open(&file, NULL, &spec[bar + 1U]) != CP_FILE_OK) {
        return;
    }
    for (size_t step = 0U; step < sizeof data && len < sizeof data; ++step) {
        size_t got = 0U;
        if (cp_platform_file_read(&file, &data[len], sizeof data - len, &got)
                != CP_FILE_OK || got == 0U) {
            break;
        }
        len += got;
    }
    if (cp_platform_file_close(&file)
        && rt_unlink_under(root, rel, &ignored)) {
        (void)rt_write_new_file(root, rel, data, len, &ignored);
    }
}

static void rt_test_replace_source(const char *source_root)
{
    CpDirRef root;
    cp_platform_dir_init(&root);
    if (cp_platform_dir_open(&root, source_root)) {
        rt_test_replace(&root, "COPPERLINE_TEST_REPLACE_BEFORE_COPY");
        (void)cp_platform_dir_close(&root);
    }
}
#endif

/* Read the complete staged copy back: first the bytes of each file through the
 * pinned handle, then the inventory with the project reader. */
static bool rt_check_staged(CpContext *context, const CpDirRef *parent_dir,
                            const char *stage_name, // NOLINT(bugprone-easily-swappable-parameters)
                            const char *stage_root,
                            const CpDirIdentity *owned,
                            const RoundtripPlan *plan, const CopyState *state,
                            CpRoundtripResult *result, CpError *error)
{
    char project_filename[CP_NAME_CAP];
    char staged_project[CP_PATH_CAP];
    if (!cp_copy(project_filename, sizeof project_filename,
                 context->project_filename)) {
        return rt_set_limit(error, "The project file name exceeds the documented budget.");
    }
    if (!rt_stage_anchor_ok(parent_dir, stage_name, state->stage_dir, owned)) {
        return rt_set_io(error, "write_failed",
            "The staging directory identity changed before verification.");
    }
    if (!rt_verify_staged_inventory(state->stage_dir, plan, state, result, error)) {
        return false;
    }
    if (!rt_stage_anchor_ok(parent_dir, stage_name, state->stage_dir, owned)) {
        return rt_set_io(error, "write_failed",
            "The staging directory identity changed before loading the copy.");
    }
    cp_context_init(context);
    if (!cp_path_join(staged_project, stage_root, project_filename)
        || !cp_project_locate(context, staged_project, &context->error)
        || !cp_project_load_meta(context, &context->error)
        || !cp_project_scan_sheets(context, CP_SHEET_FORMATS_UPGRADE,
                                   &context->error)) {
        return rt_set_tool(error, "conversion_incomplete",
            "The converted copy is not readable by profile kicad-10.");
    }
    return rt_verify_loaded_copy(context, plan, error);
}

static bool rt_verify_staged(CpContext *context, const CpDirRef *parent_dir,
                             const char *stage_name, // NOLINT(bugprone-easily-swappable-parameters)
                             const char *stage_root,
                             const CpDirIdentity *owned,
                             const RoundtripPlan *plan, const CopyState *state,
                             CpRoundtripResult *result, CpError *error)
{
    bool converted = (bool)(result->mode == CP_RT_MODE_CONVERT);
#ifdef COPPERLINE_TEST_FAULTS
    rt_test_replace(state->stage_dir, "COPPERLINE_TEST_REPLACE_BEFORE_CHECK");
#endif
    bool ok = rt_check_staged(context, parent_dir, stage_name, stage_root,
                              owned, plan, state, result, error);
    if (!ok && !converted && error->status == CP_STATUS_TOOL) {
        /* No tool runs in this mode, so the difference is a failed write. */
        return rt_set_io(error, "copy_mismatch",
            "The staged copy differs from the planned copy, or a source file changed during the copy.");
    }
    if (!ok) {
        return false;
    }
    if (converted
        && !rt_record_converted(state->stage_dir, plan, state, result, error)) {
        return false;
    }
    result->conversion_performed = converted;
    result->semantic_identity_preserved = true;
    return true;
}

static void rt_swap_names(char left[CP_SHEET_FILE_CAP],
                          char right[CP_SHEET_FILE_CAP])
{
    char temp[CP_SHEET_FILE_CAP];
    bool ok = (bool)(cp_copy(temp, sizeof temp, left)
        && cp_copy(left, CP_SHEET_FILE_CAP, right)
        && cp_copy(right, CP_SHEET_FILE_CAP, temp));
    if (!ok) {
        return;
    }
}

static void rt_sort_changed(CpRoundtripResult *result)
{
    for (size_t i = 1U; i < result->changed_count; ++i) {
        size_t pos = i;
        while (pos > 0U
               && cp_string_compare(result->changed_files[pos - 1U],
                                    result->changed_files[pos]) > 0) {
            rt_swap_names(result->changed_files[pos - 1U],
                          result->changed_files[pos]);
            pos--;
        }
    }
}

static void rt_build_summary(CpRoundtripResult *result)
{
    CpText text;
    cp_text_init(&text, result->summary, sizeof result->summary);
    cp_text_add(&text, "Round trip ");
    cp_text_add(&text, cp_roundtrip_mode_name(result->mode));
    cp_text_add(&text, " ");
    cp_text_add(&text, result->project_name);
    cp_text_add(&text, ": ");
    cp_text_uint(&text, (unsigned long long)result->file_count);
    cp_text_add(&text, " files, ");
    cp_text_uint(&text, (unsigned long long)result->changed_count);
    cp_text_add(&text, " changed.");
    if (result->edit_present && result->edit_instance_count > 1U) {
        cp_text_add(&text, " The edited Value is shared by ");
        cp_text_uint(&text, (unsigned long long)result->edit_instance_count);
        cp_text_add(&text, " instances of the sheet file.");
    }
    if (text.failed) {
        result->summary[0] = '\0';
    }
}

static bool rt_finish_mode(CpContext *context, const CpRoundtripRequest *request,
                           CpRoundtripResult *result, RoundtripPlan *plan,
                           const ProjectTree *tree, // NOLINT(bugprone-easily-swappable-parameters)
                           const char *stage_root, // NOLINT(bugprone-easily-swappable-parameters)
                           const char *stage_name, const CpDirRef *parent_dir,
                           const CpDirIdentity *owned, CopyState *state,
                           CpError *error)
{
    if (request->mode == CP_RT_MODE_CONVERT) {
        if (!rt_stage_anchor_ok(parent_dir, stage_name, state->stage_dir,
                                owned)) {
            return rt_set_io(error, "write_failed",
                "The staging directory identity changed before tool invocation.");
        }
        if (!rt_convert_libraries(context, stage_root, plan, state, result, error)
            || !rt_run_upgrade(context, stage_root, plan, error)) {
            return false;
        }
        if (!rt_stage_anchor_ok(parent_dir, stage_name, state->stage_dir,
                                owned)) {
            return rt_set_io(error, "write_failed",
                "The staging directory identity changed after tool invocation.");
        }
        if (!rt_restore_prl(context, state->stage_dir, result->project_name,
                            tree, error)) {
            return false;
        }
    }
    if (request->mode == CP_RT_MODE_TOOLCHAIN_ONLY
        && !rt_write_toolchain_copy(state, result, error)) {
        return false;
    }
    return rt_verify_staged(context, parent_dir, stage_name, stage_root, owned,
                            plan, state, result, error);
}

/* The hashes are those of the bytes that went into the copy. */
static bool rt_list_copied(const CopyState *state, CpCopyList *list,
                           CpError *error)
{
    if (list == NULL) {
        return true;
    }
    list->count = state->tree->file_count;
    list->board_present = state->tree->board_present;
    for (size_t i = 0U; i < list->count; ++i) {
        list->hashes[i] = state->hashes[i];
        if (!state->hash_valid[i]
            || !cp_copy(list->names[i], CP_SHEET_FILE_CAP,
                        state->tree->files[i])) {
            return rt_set_limit(error,
                "The list of the copied files is not complete.");
        }
    }
    return true;
}

static bool rt_create_source_dirs(CopyState *state, CpError *error)
{
    for (size_t i = 1U; i < state->tree->dir_count; ++i) {
        if (!rt_create_dir_under(state->stage_dir, state->tree->dirs[i], error)) {
            return false;
        }
    }
    return true;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool rt_execute_copy(CpContext *context, const CpRoundtripRequest *request,
                            CpRoundtripResult *result, RoundtripPlan *plan,
                            const ProjectTree *tree, const char *stage_root,
                            const char *stage_name, const CpDirRef *parent_dir,
                            const CpDirIdentity *owned, CpDirRef *stage_dir,
                            CpError *error)
{
    CopyState state;
    if (!rt_init_copy_state(&state, tree, context, stage_dir, request, plan,
                            error)) {
        if (error->reason[0] == '\0') {
            return rt_set_limit(error, "The staging path exceeds the documented budget.");
        }
        return false;
    }
    if (!rt_create_source_dirs(&state, error)) {
        return false;
    }
#ifdef COPPERLINE_TEST_FAULTS
    rt_test_replace_source(state.source_root);
#endif
    if (!rt_copy_tree(&state, error)
        || !rt_list_copied(&state, request->copied, error)) {
        return false;
    }
    if (!rt_finish_mode(context, request, result, plan, tree, stage_root,
                        stage_name, parent_dir, owned, &state, error)) {
        return false;
    }
    return true;
}

static void rt_fill_source(CpContext *context, CpRoundtripResult *result)
{
    rt_copy_field(result->source_directory, CP_PATH_CAP, context->root_dir);
    rt_copy_field(result->project_name, CP_NAME_CAP, context->project_name);
    result->project_version = context->project_version;
    result->root_format = context->schematic_format;
    result->sheet_count = context->sheet_count;
    result->parts_count = context->part_count;
    result->nets_count = context->net_count;
    rt_fill_toolchain(context, &result->toolchain);
}

static bool rt_close_stage_handles(CpDirRef *stage_dir, CpDirRef *parent_dir)
{
    bool stage_closed = cp_platform_dir_close(stage_dir);
    bool parent_closed = cp_platform_dir_close(parent_dir);
    return (bool)(stage_closed && parent_closed);
}

static bool rt_close_after_create_fail(CpDirRef *parent_dir, CpDirRef *stage_dir,
                                       CpError *error)
{
    bool parent_closed = cp_platform_dir_close(parent_dir);
    bool stage_closed = cp_platform_dir_close(stage_dir);
    if (!parent_closed || !stage_closed) {
        if (!cp_text_is(error->reason, "cleanup_failed")) {
            return rt_set_io(error, "write_failed",
                "Cannot close the destination parent or staging directory handle.");
        }
    }
    return false;
}

static bool rt_fail_cleanup(CpDirRef *stage_dir, CpDirRef *parent_dir,
                            const char *stage_root, CpError *error)
{
    rt_set_cleanup_failed(error, stage_root);
    bool closed = rt_close_stage_handles(stage_dir, parent_dir);
    if (!closed) {
        return false;
    }
    return false;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool rt_fail_after_copy(CpDirRef *parent_dir, const char *stage_name,
                               const char *stage_root, CpDirRef *stage_dir,
                               const CpDirIdentity *owned, CpError *error)
{
    if (!rt_cleanup_tree(parent_dir, stage_name, stage_root, stage_dir, owned)) {
        return rt_fail_cleanup(stage_dir, parent_dir, stage_root, error);
    }
    if (!rt_close_stage_handles(stage_dir, parent_dir)) {
        return rt_set_io(error, "write_failed",
            "Cannot close staging directory handles after cleanup.");
    }
    return false;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool rt_fail_after_publish(CpDirRef *parent_dir, const char *stage_name,
                                  const char *stage_root, CpDirRef *stage_dir,
                                  const CpDirIdentity *owned, CpError *error)
{
    if (!rt_cleanup_tree(parent_dir, stage_name, stage_root, stage_dir, owned)) {
        return rt_fail_cleanup(stage_dir, parent_dir, stage_root, error);
    }
    if (!rt_close_stage_handles(stage_dir, parent_dir)) {
        return rt_set_io(error, "publish_failed",
            "Cannot close staging directory handles after publication failed.");
    }
    return rt_set_io(error, "publish_failed",
        "Cannot publish the complete copy to its destination.");
}

static bool rt_run_copy_stage(CpContext *context,
                              const CpRoundtripRequest *request,
                              CpRoundtripResult *result, RoundtripPlan *plan,
                              const ProjectTree *tree, CpError *error)
{
    char dest[CP_PATH_CAP];
    char parent_path[CP_PATH_CAP];
    char dest_base[CP_NAME_CAP];
    char stage_name[CP_NAME_CAP];
    CpDirRef parent_dir;
    cp_platform_dir_init(&parent_dir);
    if (!prepare_destination(context, plan, request->copy_path, &parent_dir,
                             parent_path, dest_base, stage_name, dest, error)) {
        return false;
    }
    rt_copy_field(result->copy_directory, CP_PATH_CAP, dest);
    char stage_root[CP_PATH_CAP];
    CpDirRef stage_dir;
    cp_platform_dir_init(&stage_dir);
    CpDirIdentity stage_identity = {0U, 0U};
    if (!rt_create_stage(parent_path, stage_name, &parent_dir, stage_root,
                         &stage_dir, &stage_identity, error)) {
        return rt_close_after_create_fail(&parent_dir, &stage_dir, error);
    }
    if (!rt_execute_copy(context, request, result, plan, tree, stage_root,
                         stage_name, &parent_dir, &stage_identity, &stage_dir,
                         error)) {
        return rt_fail_after_copy(&parent_dir, stage_name, stage_root, &stage_dir,
                                  &stage_identity, error);
    }
#ifdef COPPERLINE_TEST_FAULTS
    cp_test_stage_env_swap(stage_root, "COPPERLINE_TEST_STAGE_SWAP_BEFORE_PUBLISH");
#endif
    if (!cp_platform_publish(&parent_dir, stage_name, &stage_dir, &stage_identity,
                             dest_base)) {
        return rt_fail_after_publish(&parent_dir, stage_name, stage_root,
                                     &stage_dir, &stage_identity, error);
    }
    if (!rt_close_stage_handles(&stage_dir, &parent_dir)) {
        return rt_set_io(error, "write_failed",
            "Cannot close staging directory handles after publication.");
    }
    return true;
}

bool cp_roundtrip_permits(const char *directory, CpError *error)
{
    static ProjectTree tree;
    return (bool)(directory != NULL && error != NULL
                  && scan_project_tree(directory, &tree, error));
}

bool cp_roundtrip_run(CpContext *context, const CpRoundtripRequest *request,
                      CpRoundtripResult *result)
{
    if (context == NULL || request == NULL || result == NULL
        || request->project_path == NULL || request->copy_path == NULL) {
        return false;
    }
    cp_roundtrip_result_init(result);
    result->mode = request->mode;
    /* Too large for the stack. The engine has one thread, and each run clears
     * them first. */
    static ProjectTree tree;
    static RoundtripPlan plan;
    cp_zero_bytes(&tree, sizeof tree);
    cp_zero_bytes(&plan, sizeof plan);
    if (!cp_project_open(context, request->project_path, CP_SHEET_FORMATS_UPGRADE,
                         &context->error)) {
        return false;
    }
    rt_fill_source(context, result);
    if (!rt_plan_mode(context, request, result, &plan, &tree, &context->error)) {
        return false;
    }
    if (!rt_run_copy_stage(context, request, result, &plan, &tree,
                           &context->error)) {
        return false;
    }
    rt_sort_changed(result);
    rt_build_summary(result);
    return true;
}
