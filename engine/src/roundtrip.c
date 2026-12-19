#include <stdint.h>
#include "roundtrip.h"
#include "platform/platform.h"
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
} RoundtripPlan;

typedef struct {
    const ProjectTree *tree;
    CpContext *context;
    const char *source_root;
    char stage_root[CP_PATH_CAP];
    const char *edit_rel;
    const char *edit_value;
    char profile_rel[CP_SHEET_FILE_CAP];
    bool has_profile_rel;
    bool skip_profile;
    CpEditSpan edit_span;
    bool edit_enabled;
    unsigned long long total_bytes;
    size_t file_count;
    uint64_t hashes[CP_MAX_TREE_FILES];
    bool hash_valid[CP_MAX_TREE_FILES];
    bool edit_changed;
} CopyState;

static bool rt_set_input(CpError *error, const char *reason, const char *message)
{
    cp_error_set(error, CP_STATUS_INPUT, "invalid_input", reason, message,
        "Provide a valid KiCad project and a new copy destination outside the original project.");
    return false;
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
        "Keep the original project and retry the copy with a tested KiCad 10.0.8 build.");
    return false;
}

void cp_roundtrip_result_init(CpRoundtripResult *result)
{
    if (result == NULL) {
        return;
    }
    CpRoundtripResult empty = {0};
    *result = empty;
    result->mode = CP_RT_MODE_ROUND_TRIP;
    result->formats_unchanged = true;
    result->libraries_unchanged = true;
    result->semantic_identity_preserved = true;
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
    CpFileKind kind = cp_platform_path_kind(full);
    if (kind != CP_FS_FILE && kind != CP_FS_DIR) {
        return rt_set_input(error, "unreadable_project",
            "A project entry is not a readable regular file or directory.");
    }
    char canonical[CP_PATH_CAP];
    if (!cp_platform_canonical(canonical, full)
        || !cp_platform_is_within(root, canonical)) {
        return rt_set_input(error, "path_escape",
            "A project entry resolves outside the project directory.");
    }
    if (kind == CP_FS_DIR) {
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
    if (size > (unsigned long long)CP_MAX_TREE_FILE_BYTES
        || tree->total_bytes + size > (unsigned long long)CP_MAX_TREE_TOTAL_BYTES) {
        return rt_set_limit(error,
            "The project tree exceeds the documented file size or total byte budget.");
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
    char names[CP_MAX_SCAN_ENTRIES][CP_NAME_CAP];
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

static bool rt_stage_path(char out[CP_PATH_CAP], const char *dest)
{
    CpText text;
    cp_text_init(&text, out, CP_PATH_CAP);
    cp_text_add(&text, dest);
    cp_text_add(&text, ".copperline-stage");
    if (text.failed) {
        return false;
    }
    return true;
}

static bool prepare_destination(const CpContext *context, const char *copy_path,
                                char dest[CP_PATH_CAP], CpError *error)
{
    char raw_parent[CP_PATH_CAP];
    char base[CP_NAME_CAP];
    if (!cp_printable(copy_path) || !rt_split_copy_path(copy_path, raw_parent, base)) {
        return rt_set_input(error, "invalid_destination",
            "The copy destination must name a new directory below an existing parent.");
    }
    char parent[CP_PATH_CAP];
    if (!cp_platform_canonical(parent, raw_parent)
        || cp_platform_path_kind(parent) != CP_FS_DIR) {
        return rt_set_input(error, "invalid_destination",
            "The copy destination parent directory does not exist.");
    }
    if (!cp_path_join(dest, parent, base)) {
        return rt_set_limit(error, "The copy destination path exceeds the documented budget.");
    }
    if (cp_platform_entry_kind(dest) != CP_ENTRY_NONE) {
        return rt_set_input(error, "destination_exists",
            "The copy destination already exists. Copperline never overwrites it.");
    }
    if (cp_platform_is_within(context->root_dir, dest)
        || cp_platform_is_within(dest, context->root_dir)) {
        return rt_set_input(error, "invalid_destination",
            "The copy destination must be outside the original project directory.");
    }
    char staging[CP_PATH_CAP];
    if (!rt_stage_path(staging, dest)) {
        return rt_set_limit(error, "The copy staging path exceeds the documented budget.");
    }
    if (cp_platform_entry_kind(staging) != CP_ENTRY_NONE) {
        return rt_set_input(error, "staging_exists",
            "The copy staging directory already exists. Remove it after checking ownership.");
    }
    return true;
}

static void rt_set_cleanup_failed(CpError *error);

static bool rt_create_stage(const char *dest, char stage_root[CP_PATH_CAP],
                            CpDirIdentity *owned, CpError *error)
{
    char staging[CP_PATH_CAP];
    if (!rt_stage_path(staging, dest)) {
        return rt_set_limit(error, "The copy staging path exceeds the documented budget.");
    }
    CpDirResult made = cp_platform_mkdir(staging);
    if (made == CP_DIR_EXISTS) {
        return rt_set_input(error, "staging_exists",
            "The copy staging directory already exists. Remove it after checking ownership.");
    }
    if (made != CP_DIR_OK) {
        return rt_set_io(error, "write_failed", "Cannot create the copy staging directory.");
    }
#ifdef COPPERLINE_TEST_FAULTS
    if (cp_test_stage_env_identity_fail(staging,
                                        "COPPERLINE_TEST_STAGE_IDENTITY_FAIL")) {
        return rt_set_io(error, "write_failed",
            "Cannot establish the copy staging directory identity.");
    }
#endif
    if (!cp_platform_dir_identity(staging, owned)) {
        return rt_set_io(error, "write_failed",
            "Cannot establish the copy staging directory identity.");
    }
    if (!cp_platform_canonical(stage_root, staging)) {
        if (!cp_platform_remove_owned_tree(staging, owned)) {
            rt_set_cleanup_failed(error);
            return false;
        }
        return rt_set_io(error, "write_failed", "Cannot resolve the copy staging directory.");
    }
#ifdef COPPERLINE_TEST_FAULTS
    cp_test_stage_env_swap(staging, "COPPERLINE_TEST_STAGE_SWAP_AFTER_CREATE");
#endif
    return true;
}

static bool rt_ensure_parent_dirs(const char *stage_root, const char *rel,
                                  CpError *error)
{
    size_t len = rt_text_len(rel, CP_SHEET_FILE_CAP);
    for (size_t i = 0U; i < len; ++i) {
        if (rel[i] != '/') {
            continue;
        }
        char prefix[CP_SHEET_FILE_CAP];
        char dir[CP_PATH_CAP];
        if (!rt_copy_span(prefix, sizeof prefix, rel, 0U, i)
            || !cp_path_join(dir, stage_root, prefix)) {
            return rt_set_limit(error, "A project directory path exceeds the documented budget.");
        }
        CpDirResult made = cp_platform_mkdir(dir);
        if (made == CP_DIR_ERROR) {
            return rt_set_io(error, "write_failed", "Cannot create a staged project directory.");
        }
    }
    return true;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool rt_write_new_file(const char *stage_root, const char *rel,
                              const char *data, size_t len, CpError *error)
{
    if (!rt_ensure_parent_dirs(stage_root, rel, error)) {
        return false;
    }
    char path[CP_PATH_CAP];
    if (!cp_path_join(path, stage_root, rel)) {
        return rt_set_limit(error, "A staged project file path exceeds the documented budget.");
    }
    CpPlatformFile file;
    if (cp_platform_file_create(&file, stage_root, path) != CP_FILE_OK) {
        return rt_set_io(error, "write_failed", "Cannot create a staged project file.");
    }
    CpFileResult wrote = cp_platform_file_write(&file, data, len);
    bool closed = cp_platform_file_close(&file);
    if (wrote != CP_FILE_OK || !closed) {
        return rt_set_io(error, "write_failed", "Cannot write a staged project file.");
    }
    return true;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool rt_stream_copy(CpPlatformFile *src, CpPlatformFile *dst,
                           unsigned long long *total_bytes,
                           unsigned long long total_limit, uint64_t *hash,
                           CpError *error)
{
    char chunk[16384];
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
            return rt_set_limit(error,
                "The project tree exceeds the documented file size or total byte budget.");
        }
        cp_hash_fnv1a_update(hash, (const unsigned char *)chunk, got);
        if (cp_platform_file_write(dst, chunk, got) != CP_FILE_OK) {
            return rt_set_io(error, "write_failed", "Cannot write a staged project file.");
        }
    }
    return rt_set_limit(error,
        "The project tree exceeds the documented file size or total byte budget.");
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
    if (!rt_ensure_parent_dirs(state->stage_root, rel, error)) {
        return false;
    }
    char src_path[CP_PATH_CAP];
    char dst_path[CP_PATH_CAP];
    if (!cp_path_join(src_path, state->source_root, rel)
        || !cp_path_join(dst_path, state->stage_root, rel)) {
        return rt_set_limit(error, "A project file path exceeds the documented budget.");
    }
    CpPlatformFile src = {-1, NULL, false, {0}};
    CpPlatformFile dst = {-1, NULL, false, {0}};
    if (cp_platform_file_open(&src, state->source_root, src_path) != CP_FILE_OK) {
        return rt_set_input(error, "unreadable_project", "A project file cannot be read.");
    }
    if (cp_platform_file_create(&dst, state->stage_root, dst_path) != CP_FILE_OK) {
        if (!cp_platform_file_close(&src)) {
            return rt_set_io(error, "write_failed",
                "Cannot close a project file after staging creation failed.");
        }
        return rt_set_io(error, "write_failed", "Cannot create a staged project file.");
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
            "A schematic sheet exceeds the documented 128 KiB read budget.");
    }
    if (read != CP_READ_OK) {
        return rt_set_input(error, "unreadable_sheet", "The edit sheet cannot be read.");
    }
    uint64_t before_hash = 14695981039346656037ULL;
    cp_hash_fnv1a_update(&before_hash,
        (const unsigned char *)state->context->sheet_buffer, len);
    size_t new_len = 0U;
    CpEditStatus edited = cp_sheet_replace_value(state->context->sheet_buffer,
        CP_MAX_SHEET_BYTES + 1U, len, &state->edit_span, state->edit_value, &new_len);
    if (edited == CP_EDIT_LIMIT) {
        return rt_set_limit(error,
            "The edited schematic exceeds the documented 128 KiB sheet budget.");
    }
    if (edited != CP_EDIT_FOUND) {
        return rt_set_input(error, "invalid_target", "The edit cannot be applied to the target field.");
    }
    uint64_t after_hash = 14695981039346656037ULL;
    cp_hash_fnv1a_update(&after_hash,
        (const unsigned char *)state->context->sheet_buffer, new_len);
    if (state->total_bytes + (unsigned long long)new_len
        > (unsigned long long)CP_MAX_TREE_TOTAL_BYTES) {
        return rt_set_limit(error,
            "The project tree exceeds the documented total byte budget.");
    }
    state->total_bytes += (unsigned long long)new_len;
    if (!rt_write_new_file(state->stage_root, rel, state->context->sheet_buffer,
                           new_len, error)) {
        return false;
    }
    if (before_hash != after_hash) {
        state->edit_changed = true;
    }
    state->hashes[index] = after_hash;
    state->hash_valid[index] = true;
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
                               CpContext *context, const char *stage_root,
                               const CpRoundtripRequest *request,
                               const RoundtripPlan *plan, CpError *error)
{
    CopyState empty = {0};
    *state = empty;
    state->tree = tree;
    state->context = context;
    state->source_root = context->root_dir;
    if (!cp_copy(state->stage_root, CP_PATH_CAP, stage_root)) {
        return false;
    }
    if (plan->edit_has_span) {
        state->edit_enabled = true;
        state->edit_rel = plan->sheet_files[plan->edit_sheet_index];
        state->edit_value = request->edit_value;
        state->edit_span = plan->edit_span;
    }
    if (request->mode == CP_RT_MODE_TOOLCHAIN_ONLY) {
        state->skip_profile = true;
        return rt_resolve_profile_rel(tree, context, state->profile_rel,
                                      &state->has_profile_rel, error);
    }
    return true;
}

static bool rt_cleanup_tree(const char *stage_root, const CpDirIdentity *owned)
{
    return cp_platform_remove_owned_tree(stage_root, owned);
}

static void rt_set_cleanup_failed(CpError *error)
{
    cp_error_set(error, CP_STATUS_INTERNAL, "io_error", "cleanup_failed",
        "The private staging directory could not be fully removed after a failed copy.",
        "Inspect and remove the staging path after checking ownership, then retry with a new destination.");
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
    return hash;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static uint64_t rt_hash_part(const CpContext *context, size_t index, int sheet)
{
    const ParsedPart *part = &context->parts[index];
    uint64_t hash = rt_initial_hash();
    rt_hash_uint(&hash, (unsigned)sheet);
    rt_hash_text(&hash, part->reference);
    rt_hash_text(&hash, part->value);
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

static SemanticDigest rt_compute_digest(const CpContext *context)
{
    SemanticDigest digest = {0U, 0U, 0U, 0U, 0U};
    for (size_t i = 0U; i < context->sheet_count; ++i) {
        rt_digest_add(&digest, rt_hash_sheet(context, i));
        digest.sheet_items++;
    }
    for (size_t i = 0U; i < context->part_count; ++i) {
        rt_digest_add(&digest, rt_hash_part(context, i, context->part_sheet[i]));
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

static bool validate_recorded_compat(const CpRoundtripResult *result, CpError *error)
{
    const CpRoundtripToolchain *tc = &result->toolchain;
    if (!tc->selected_present || !tc->symbols_ok || !tc->footprints_ok) {
        return rt_set_env(error, "unsupported_version",
            "The selected KiCad toolchain is not compatible with profile kicad-10.",
            "Use a tested KiCad 10.0.8 build with the official libraries.");
    }
    if (!tc->recorded_present) {
        return true;
    }
    if (!cp_text_is(tc->recorded_profile_id, cp_adapter_profile_id())) {
        return rt_set_env(error, "unsupported_version",
            "Recorded toolchain profile is not supported by this Copperline adapter.",
            "Use a toolchain profile compatible with the kicad-10 adapter.");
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
    if (result->changed_count >= CP_MAX_SHEETS + 1U) {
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

static bool rt_validate_project_file(const CpContext *context, const char *rel,
                                     CpProjectLibKind kind,
                                     CpRoundtripResult *result, CpError *error)
{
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
    if (version != rt_expected_project_format(kind)) {
        return rt_set_format(error, "unsupported_format",
            "A project-local library or library table uses an unsupported format identifier.",
            "Convert the project with a supported KiCad workflow that includes library formats; Copperline does not rewrite library files.");
    }
    if (kind == CP_PROJECT_LIB_SYMBOLS) {
        result->format_symbol = version;
    } else if (kind == CP_PROJECT_LIB_FOOTPRINTS) {
        result->format_footprint = version;
    } else {
        result->format_table = version;
    }
    return true;
}

static bool rt_validate_project_formats(const CpContext *context,
                                        const ProjectTree *tree,
                                        CpRoundtripResult *result, CpError *error)
{
    for (size_t i = 0U; i < tree->file_count; ++i) {
        CpProjectLibKind kind = CP_PROJECT_LIB_SYMBOLS;
        if (rt_project_lib_kind(tree->files[i], &kind)
            && !rt_validate_project_file(context, tree->files[i], kind,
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
    size_t matches = 0U;
    size_t found = 0U;
    for (size_t i = 0U; i < context->sheet_count; ++i) {
        if (rt_text_is_ci(context->sheets[i].file, sheet, CP_SHEET_FILE_CAP)
            || rt_text_is_ci(plan->sheet_files[i], sheet, CP_SHEET_FILE_CAP)) {
            matches++;
            found = i;
        }
    }
    if (matches != 1U) {
        return false;
    }
    *index = found;
    return true;
}

static bool rt_validate_edit_args(const CpRoundtripRequest *request, CpError *error)
{
    if (request->edit_sheet == NULL || request->edit_reference == NULL
        || request->edit_value == NULL) {
        return rt_set_input(error, "usage",
            "Provide --edit-sheet, --edit-ref and --edit-value together.");
    }
    size_t value_len = rt_text_len(request->edit_value, CP_NAME_CAP);
    if (value_len >= CP_NAME_CAP) {
        return rt_set_limit(error, "The edit value exceeds the documented name budget.");
    }
    if (value_len == 0U || !cp_printable(request->edit_value)) {
        return rt_set_input(error, "invalid_value",
            "The edit value must be nonempty printable ASCII without a double quote.");
    }
    size_t ref_len = rt_text_len(request->edit_reference, CP_NAME_CAP);
    if (ref_len == 0U || ref_len >= CP_NAME_CAP
        || !cp_printable(request->edit_reference)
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
            "A schematic sheet exceeds the documented 128 KiB read budget.");
    }
    if (read != CP_READ_OK) {
        return rt_set_input(error, "unreadable_sheet", "The edit sheet cannot be read.");
    }
    return true;
}

static bool rt_check_edit_span(CpContext *context, const CpRoundtripRequest *request,
                               RoundtripPlan *plan, size_t len, CpError *error)
{
    CpSexprStatus sexpr = CP_SEXPR_OK;
    CpEditStatus found = cp_sheet_find_value(context->sheet_buffer, len,
        context->sheets[plan->edit_sheet_index].path, request->edit_reference,
        &plan->edit_span, &sexpr);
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
            "The reference or its Value field is ambiguous on the edit sheet.");
    }
    if (found == CP_EDIT_MISSING_FIELD) {
        return rt_set_input(error, "invalid_target",
            "The target symbol has no Value property on the edit sheet.");
    }
    size_t new_len = 0U;
    CpEditStatus checked = cp_sheet_replace_value(context->sheet_buffer,
        CP_MAX_SHEET_BYTES + 1U, len, &plan->edit_span, request->edit_value, &new_len);
    if (checked == CP_EDIT_LIMIT) {
        return rt_set_limit(error,
            "The edited schematic exceeds the documented 128 KiB sheet budget.");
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
    plan->edit_sheet_index = sheet_index;
    if (!rt_check_edit_span(context, request, plan, len, error)) {
        return false;
    }
    plan->edit_has_span = true;
    result->edit_present = true;
    if (!cp_copy(result->edit_sheet, CP_SHEET_FILE_CAP, plan->sheet_files[sheet_index])
        || !cp_copy(result->edit_reference, CP_NAME_CAP, request->edit_reference)
        || !cp_copy(result->edit_old_value, CP_NAME_CAP, plan->edit_span.old_value)
        || !cp_copy(result->edit_new_value, CP_NAME_CAP, request->edit_value)) {
        return rt_set_limit(error, "The edit report exceeds the documented name budget.");
    }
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
    if (!rt_validate_project_formats(context, tree, result, error)) {
        return false;
    }
    plan->source_digest = rt_compute_digest(context);
    result->formats_unchanged = (bool)(!has_older);
    result->libraries_unchanged = rt_recorded_libraries_match(result);
    result->patch = rt_compute_patch(result);
    result->conversion_required = has_older;
    if (request->mode == CP_RT_MODE_CONVERT) {
        if (!has_older) {
            return rt_set_scope(error, "conversion_not_required",
                "All schematic sheets already use the profile format identifier.",
                "Use the default round trip or --toolchain-only for an unchanged format.");
        }
        if (tree->board_present) {
            return rt_set_scope(error, "board_incompatible",
                "Phase 1 cannot convert a schematic independently of an existing board file.",
                "Keep the project unchanged and convert it in a supported KiCad workflow with its board.");
        }
        return validate_recorded_compat(result, error);
    }
    if (has_older) {
        return rt_set_format(error, "format_conversion_required",
            "An older schematic format needs an explicit conversion copy.",
            "Use --convert on a separate copy to convert the complete hierarchy with the selected toolchain.");
    }
    if (request->mode == CP_RT_MODE_TOOLCHAIN_ONLY) {
        if (!validate_recorded_compat(result, error)) {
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
    char profile[CP_MAX_PROFILE_BYTES] = {0};
    size_t profile_len = 0U;
    if (!rt_render_profile(result, profile, &profile_len)) {
        return rt_set_io(error, "write_failed",
            "Cannot render the recorded toolchain profile.");
    }
    const char *profile_rel = state->has_profile_rel
        ? state->profile_rel : "copperline-toolchain.json";
    if (state->total_bytes + (unsigned long long)profile_len
        > (unsigned long long)CP_MAX_TREE_TOTAL_BYTES) {
        return rt_set_limit(error,
            "The project tree exceeds the documented total byte budget.");
    }
    state->total_bytes += (unsigned long long)profile_len;
    if (!rt_write_new_file(state->stage_root, profile_rel, profile,
                           profile_len, error)) {
        return false;
    }
    state->file_count++;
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

static bool rt_run_upgrade_sheet(const CpContext *context, const char *stage_root,
                                 const char *sheet_rel, CpError *error)
{
    const CpCandidate *cand = rt_selected(context);
    if (cand == NULL) {
        return rt_set_env(error, "unsupported_version",
            "No selected KiCad toolchain is available for format conversion.",
            "Select a tested KiCad 10.0.8 build with the official libraries.");
    }
    char staged[CP_PATH_CAP];
    if (!cp_path_join(staged, stage_root, sheet_rel)) {
        return rt_set_limit(error, "A sheet path exceeds the documented budget.");
    }
    const char *argv[5] = {NULL, NULL, NULL, NULL, NULL};
    if (!cp_adapter_upgrade_argv(cand->launch_path, staged, argv)) {
        return rt_set_env(error, "unsupported_version",
            "The selected adapter does not define a format upgrade command.",
            "Use a tested KiCad 10.0.8 build with the kicad-10 adapter.");
    }
    char out[256] = {0};
    size_t out_len = 0U;
    int exit_code = 0;
    CpSpawnResult spawn = cp_platform_spawn_capture(argv, context->toolchain.timeout_ms,
        context->root_dir, cand->library_root, out, sizeof out, &out_len, &exit_code);
    if (spawn == CP_SPAWN_TIMEOUT) {
        cp_error_set(error, CP_STATUS_TIMEOUT, "timeout", "timeout",
            "kicad-cli sch upgrade did not answer within the subprocess time budget.",
            "Check the selected kicad-cli executable or increase COPPERLINE_KICAD_TIMEOUT_MS within 100..60000 ms.");
        return false;
    }
    if (spawn != CP_SPAWN_OK) {
        return rt_set_tool(error, "conversion_failed",
            "kicad-cli sch upgrade failed while converting the copy.");
    }
    return true;
}

static bool rt_run_upgrade(CpContext *context, const char *stage_root,
                           const RoundtripPlan *plan, CpError *error)
{
    for (size_t i = 0U; i < plan->sheet_file_count; ++i) {
        if (!rt_run_upgrade_sheet(context, stage_root, plan->sheet_files[i], error)) {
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

static bool rt_recopy_prl(const CpContext *context, const char *stage_root,
                          const char *rel, CpError *error)
{
    char src_path[CP_PATH_CAP];
    char dst_path[CP_PATH_CAP];
    if (!cp_path_join(src_path, context->root_dir, rel)
        || !cp_path_join(dst_path, stage_root, rel)) {
        return rt_set_limit(error, "A project file path exceeds the documented budget.");
    }
    CpPlatformFile src = {-1, NULL, false, {0}};
    CpPlatformFile dst = {-1, NULL, false, {0}};
    if (cp_platform_file_open(&src, context->root_dir, src_path) != CP_FILE_OK) {
        return rt_set_input(error, "unreadable_project", "A project file cannot be read.");
    }
    if (cp_platform_file_create(&dst, stage_root, dst_path) != CP_FILE_OK) {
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
static bool rt_restore_prl(CpContext *context, const char *stage_root,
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
    char staged_canonical[CP_PATH_CAP];
    if (!cp_path_join(staged_canonical, stage_root, canonical)) {
        return rt_set_limit(error, "The project local state path exceeds the documented budget.");
    }
    if (!cp_platform_unlink(staged_canonical)) {
        return rt_set_io(error, "write_failed",
            "Cannot clear generated KiCad local state in the staged copy.");
    }
    if (!present) {
        return true;
    }
    if (!cp_text_is(actual, canonical)) {
        char staged_actual[CP_PATH_CAP];
        if (!cp_path_join(staged_actual, stage_root, actual)) {
            return rt_set_limit(error, "The project local state path exceeds the documented budget.");
        }
        if (!cp_platform_unlink(staged_actual)) {
            return rt_set_io(error, "write_failed",
                "Cannot clear generated KiCad local state in the staged copy.");
        }
    }
    return rt_recopy_prl(context, stage_root, actual, error);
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
        if (context->sheets[i].format_version != expected) {
            return rt_set_tool(error, "conversion_incomplete",
                "The converted copy does not use the profile schematic format identifier.");
        }
    }
    SemanticDigest staged = rt_compute_digest(context);
    if (!rt_digest_equal(&staged, &plan->source_digest)) {
        return rt_set_tool(error, "conversion_mismatch",
            "The converted copy changed sheet, part or label identities or values.");
    }
    return true;
}

static bool rt_hash_staged_sheet(const char *stage_root, const char *rel,
                                 char *buffer, uint64_t *hash, CpError *error)
{
    char path[CP_PATH_CAP];
    if (!cp_path_join(path, stage_root, rel)) {
        return rt_set_limit(error, "A project file path exceeds the documented budget.");
    }
    size_t len = 0U;
    CpReadStatus read = cp_project_read_bounded(stage_root, path, buffer,
                                                CP_MAX_SHEET_BYTES, &len);
    if (read == CP_READ_CLOSE) {
        return rt_set_io(error, "write_failed",
            "Cannot close a converted schematic sheet after reading it back.");
    }
    if (read != CP_READ_OK) {
        return rt_set_tool(error, "conversion_incomplete",
            "A converted schematic sheet cannot be read back.");
    }
    *hash = rt_initial_hash();
    cp_hash_fnv1a_update(hash, (const unsigned char *)buffer, len);
    return true;
}

static bool rt_record_one_converted(const char *stage_root,
                                    const char *rel, bool source_old,
                                    const CopyState *state,
                                    CpRoundtripResult *result, CpError *error)
{
    size_t tree_index = rt_tree_find(state->tree, rel);
    if (tree_index >= state->tree->file_count) {
        return rt_set_tool(error, "conversion_incomplete",
            "A converted schematic sheet is missing from the copy.");
    }
    uint64_t staged_hash = 0ULL;
    if (!rt_hash_staged_sheet(stage_root, rel, state->context->sheet_buffer,
                              &staged_hash, error)) {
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

static bool rt_hash_staged_file(const char *stage_root, const char *rel,
                                uint64_t *hash, CpError *error)
{
    char path[CP_PATH_CAP];
    if (!cp_path_join(path, stage_root, rel)) {
        return rt_set_limit(error, "A project file path exceeds the documented budget.");
    }
    CpPlatformFile file = {-1, NULL, false, {0}};
    if (cp_platform_file_open(&file, stage_root, path) != CP_FILE_OK) {
        return rt_set_tool(error, "conversion_mismatch",
            "A converted project file cannot be read back.");
    }
    char chunk[16384];
    unsigned long long total = 0ULL;
    uint64_t value = rt_initial_hash();
    size_t steps = (size_t)(CP_MAX_TREE_FILE_BYTES / (int)sizeof chunk) + 2U;
    bool ok = false;
    for (size_t step = 0U; step < steps; ++step) {
        size_t got = 0U;
        if (cp_platform_file_read(&file, chunk, sizeof chunk, &got) != CP_FILE_OK) {
            break;
        }
        if (got == 0U) {
            ok = true;
            break;
        }
        total += (unsigned long long)got;
        if (total > (unsigned long long)CP_MAX_TREE_FILE_BYTES) {
            break;
        }
        cp_hash_fnv1a_update(&value, (const unsigned char *)chunk, got);
    }
    bool closed = cp_platform_file_close(&file);
    if (!ok) {
        return rt_set_tool(error, "conversion_mismatch",
            "A converted project file cannot be read back within the documented budget.");
    }
    if (!closed) {
        return rt_set_io(error, "write_failed",
            "Cannot close a converted project file after reading it back.");
    }
    *hash = value;
    return true;
}

typedef struct {
    const char *stage_root;
    const RoundtripPlan *plan;
    const CopyState *state;
    CpError *error;
    char stack[CP_MAX_PROJECT_DIRS + 1U][CP_SHEET_FILE_CAP];
    unsigned stack_count;
    size_t file_count;
    size_t dir_count;
    unsigned long long total_bytes;
} StagedVerify;

static bool rt_staged_file_ok(StagedVerify *verify, const char *rel)
{
    const ProjectTree *source = verify->state->tree;
    size_t source_index = rt_tree_find(source, rel);
    if (source_index >= source->file_count) {
        return rt_set_tool(verify->error, "conversion_mismatch",
            "The converted copy contains unexpected tool files not present in the source.");
    }
    if (verify->file_count >= (size_t)CP_MAX_TREE_FILES) {
        return rt_set_tool(verify->error, "conversion_mismatch",
            "The converted copy exceeds the documented file count budget.");
    }
    char path[CP_PATH_CAP];
    if (!cp_path_join(path, verify->stage_root, rel)) {
        return rt_set_tool(verify->error, "conversion_mismatch",
            "A converted project path exceeds the documented budget.");
    }
    unsigned long long size = 0ULL;
    if (!cp_platform_file_size(path, &size)
        || size > (unsigned long long)CP_MAX_TREE_FILE_BYTES
        || verify->total_bytes + size > (unsigned long long)CP_MAX_TREE_TOTAL_BYTES) {
        return rt_set_tool(verify->error, "conversion_mismatch",
            "A converted project file exceeds the documented size budget.");
    }
    verify->total_bytes += size;
    verify->file_count++;
    if (rt_plan_has_sheet(verify->plan, rel)) {
        return true;
    }
    if (!verify->state->hash_valid[source_index]) {
        return rt_set_tool(verify->error, "conversion_mismatch",
            "The converted copy changed non-sheet project content.");
    }
    uint64_t staged_hash = 0ULL;
    if (!rt_hash_staged_file(verify->stage_root, rel, &staged_hash,
                             verify->error)) {
        return false;
    }
    if (staged_hash != verify->state->hashes[source_index]) {
        return rt_set_tool(verify->error, "conversion_mismatch",
            "The converted copy changed non-sheet project content.");
    }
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

static bool rt_staged_entry(StagedVerify *verify, const char *rel_dir,
                            const char *name)
{
    char rel[CP_SHEET_FILE_CAP];
    char path[CP_PATH_CAP];
    if (!rt_join_rel(rel, rel_dir, name)
        || !cp_path_join(path, verify->stage_root, rel)) {
        return rt_set_tool(verify->error, "conversion_mismatch",
            "A converted project entry path exceeds the documented budget.");
    }
    CpFileKind kind = cp_platform_path_kind(path);
    if (kind != CP_FS_FILE && kind != CP_FS_DIR) {
        return rt_set_tool(verify->error, "conversion_mismatch",
            "The converted copy contains an unexpected tool entry kind.");
    }
    char canonical[CP_PATH_CAP];
    if (!cp_platform_canonical(canonical, path)
        || !cp_platform_is_within(verify->stage_root, canonical)) {
        return rt_set_tool(verify->error, "conversion_mismatch",
            "A converted project entry resolves outside the staging root.");
    }
    if (kind == CP_FS_DIR) {
        return rt_staged_add_dir(verify, rel);
    }
    return rt_staged_file_ok(verify, rel);
}

static bool rt_staged_dir_path(StagedVerify *verify, const char *rel_dir,
                               char dir_path[CP_PATH_CAP])
{
    if (rel_dir[0] == '\0') {
        if (cp_copy(dir_path, CP_PATH_CAP, verify->stage_root)) {
            return true;
        }
    } else if (cp_path_join(dir_path, verify->stage_root, rel_dir)) {
        return true;
    }
    return rt_set_tool(verify->error, "conversion_mismatch",
        "A converted project directory path exceeds the documented budget.");
}

static bool rt_staged_list_dir(StagedVerify *verify, const char *rel_dir)
{
    char dir_path[CP_PATH_CAP];
    if (!rt_staged_dir_path(verify, rel_dir, dir_path)) {
        return false;
    }
    char names[CP_MAX_SCAN_ENTRIES][CP_NAME_CAP];
    size_t listed = 0U;
    CpScanStatus scan = cp_platform_list_names(dir_path, names,
                                               CP_MAX_SCAN_ENTRIES, &listed);
    if (scan != CP_SCAN_OK) {
        return rt_set_tool(verify->error, "conversion_mismatch",
            "The converted copy contains unexpected tool entries that cannot be verified.");
    }
    for (size_t i = 0U; i < listed; ++i) {
        if (!rt_staged_entry(verify, rel_dir, names[i])) {
            return false;
        }
    }
    return true;
}

static bool rt_verify_staged_inventory(const char *stage_root,
                                       const RoundtripPlan *plan,
                                       const CopyState *state,
                                       CpRoundtripResult *result,
                                       CpError *error)
{
    StagedVerify verify = {stage_root, plan, state, error, {{0}}, 1U, 0U, 1U, 0ULL};
    verify.stack[0][0] = '\0';
    while (verify.stack_count > 0U) {
        char current[CP_SHEET_FILE_CAP];
        verify.stack_count--;
        if (!cp_copy(current, sizeof current, verify.stack[verify.stack_count])
            || !rt_staged_list_dir(&verify, current)) {
            return false;
        }
    }
    const ProjectTree *source = state->tree;
    if (verify.file_count != source->file_count
        || verify.dir_count != source->dir_count) {
        return rt_set_tool(error, "conversion_mismatch",
            "The converted copy file inventory differs from the source project.");
    }
    result->file_count = verify.file_count;
    return true;
}

static bool rt_record_converted(const char *stage_root, const RoundtripPlan *plan,
                                const CopyState *state, CpRoundtripResult *result,
                                CpError *error)
{
    unsigned expected = cp_adapter_schematic_format();
    for (size_t i = 0U; i < plan->sheet_file_count; ++i) {
        bool source_old = (bool)(plan->sheet_formats[i] != expected);
        if (!rt_record_one_converted(stage_root, plan->sheet_files[i], source_old,
                                     state, result, error)) {
            return false;
        }
    }
    return true;
}

static bool rt_verify_conversion(CpContext *context, const char *stage_root,
                                 RoundtripPlan *plan, const CopyState *state,
                                 CpRoundtripResult *result, CpError *error)
{
    char project_filename[CP_NAME_CAP];
    char staged_project[CP_PATH_CAP];
    if (!cp_copy(project_filename, sizeof project_filename,
                 context->project_filename)) {
        return rt_set_limit(error, "The project file name exceeds the documented budget.");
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
    if (!rt_verify_loaded_copy(context, plan, error)) {
        return false;
    }
    if (!rt_verify_staged_inventory(stage_root, plan, state, result, error)) {
        return false;
    }
    if (!rt_record_converted(stage_root, plan, state, result, error)) {
        return false;
    }
    result->conversion_performed = true;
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
    if (text.failed) {
        result->summary[0] = '\0';
    }
}

static bool rt_finish_mode(CpContext *context, const CpRoundtripRequest *request,
                           CpRoundtripResult *result, RoundtripPlan *plan,
                           const ProjectTree *tree, const char *stage_root,
                           CopyState *state, CpError *error)
{
    if (request->mode == CP_RT_MODE_CONVERT) {
        if (!rt_run_upgrade(context, stage_root, plan, error)
            || !rt_restore_prl(context, stage_root, result->project_name, tree, error)
            || !rt_verify_conversion(context, stage_root, plan, state, result, error)) {
            return false;
        }
        return true;
    }
    if (request->mode == CP_RT_MODE_TOOLCHAIN_ONLY) {
        return rt_write_toolchain_copy(state, result, error);
    }
    if (plan->edit_has_span && state->edit_changed) {
        return rt_add_changed(result, result->edit_sheet, error);
    }
    return true;
}

static bool rt_create_source_dirs(CopyState *state, CpError *error)
{
    for (size_t i = 1U; i < state->tree->dir_count; ++i) {
        char dir[CP_PATH_CAP];
        if (!cp_path_join(dir, state->stage_root, state->tree->dirs[i])) {
            return rt_set_limit(error, "A project directory path exceeds the documented budget.");
        }
        CpDirResult made = cp_platform_mkdir(dir);
        if (made == CP_DIR_ERROR) {
            return rt_set_io(error, "write_failed",
                "Cannot create a staged project directory.");
        }
    }
    return true;
}

static bool rt_execute_copy(CpContext *context, const CpRoundtripRequest *request,
                            CpRoundtripResult *result, RoundtripPlan *plan,
                            const ProjectTree *tree, const char *stage_root,
                            CpError *error)
{
    CopyState state;
    if (!rt_init_copy_state(&state, tree, context, stage_root, request, plan,
                            error)) {
        if (error->reason[0] == '\0') {
            return rt_set_limit(error, "The staging path exceeds the documented budget.");
        }
        return false;
    }
    if (!rt_create_source_dirs(&state, error)) {
        return false;
    }
    if (!rt_copy_tree(&state, error)) {
        return false;
    }
    if (!rt_finish_mode(context, request, result, plan, tree, stage_root, &state,
                        error)) {
        return false;
    }
    result->file_count = state.file_count;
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

bool cp_roundtrip_run(CpContext *context, const CpRoundtripRequest *request,
                      CpRoundtripResult *result)
{
    if (context == NULL || request == NULL || result == NULL
        || request->project_path == NULL || request->copy_path == NULL) {
        return false;
    }
    cp_roundtrip_result_init(result);
    result->mode = request->mode;
    ProjectTree tree = {.files = {{0}}, .file_count = 0U, .dirs = {{0}},
                        .dir_count = 0U, .total_bytes = 0ULL,
                        .board_present = false};
    RoundtripPlan plan = {.sheet_files = {{0}}, .sheet_file_count = 0U,
        .sheet_formats = {0},
        .source_digest = {0U, 0U, 0U, 0U, 0U}, .edit_sheet_index = 0U,
        .edit_span = {0U, 0U, {0}}, .edit_has_span = false};
    if (!cp_project_open(context, request->project_path, CP_SHEET_FORMATS_UPGRADE,
                         &context->error)) {
        return false;
    }
    rt_fill_source(context, result);
    if (!rt_plan_mode(context, request, result, &plan, &tree, &context->error)) {
        return false;
    }
    char dest[CP_PATH_CAP];
    if (!prepare_destination(context, request->copy_path, dest, &context->error)) {
        return false;
    }
    rt_copy_field(result->copy_directory, CP_PATH_CAP, dest);
    char stage_root[CP_PATH_CAP];
    CpDirIdentity stage_identity = {0U, 0U};
    if (!rt_create_stage(dest, stage_root, &stage_identity, &context->error)) {
        return false;
    }
    bool ok = rt_execute_copy(context, request, result, &plan, &tree, stage_root,
                              &context->error);
    if (!ok) {
        if (!rt_cleanup_tree(stage_root, &stage_identity)) {
            rt_set_cleanup_failed(&context->error);
        }
        return false;
    }
#ifdef COPPERLINE_TEST_FAULTS
    cp_test_stage_env_swap(stage_root, "COPPERLINE_TEST_STAGE_SWAP_BEFORE_PUBLISH");
#endif
    if (!cp_platform_rename(stage_root, dest)) {
        if (!rt_cleanup_tree(stage_root, &stage_identity)) {
            rt_set_cleanup_failed(&context->error);
            return false;
        }
        return rt_set_io(&context->error, "publish_failed",
            "Cannot publish the complete copy to its destination.");
    }
    rt_sort_changed(result);
    rt_build_summary(result);
    return true;
}
