#include <stdio.h>
#include "inspect.h"
#include "json_parse.h"
#include "platform/platform.h"
#include "text.h"

static size_t text_len(const char *text, size_t cap)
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

static void copy_into(char *dst, size_t cap, const char *src)
{
    if (dst == NULL || cap == 0U) {
        return;
    }
    if (!cp_copy(dst, cap, src)) {
        dst[0] = '\0';
    }
}

static void set_input_error(CpError *error, const char *reason,
                            const char *message, const char *recovery)
{
    cp_error_set(error, CP_STATUS_INPUT, "invalid_input", reason, message, recovery);
}

static void fail_input(CpContext *context, const char *reason, const char *message)
{
    set_input_error(&context->error, reason, message,
        "Provide a redistributable KiCad project with valid files inside the project root.");
}

static void set_close_error(CpError *error)
{
    cp_error_set(error, CP_STATUS_INTERNAL, "io_error", "write_failed",
        "A project file handle failed to close.",
        "Check the filesystem and retry with a new destination.");
}

static bool compare_at(const char *text, size_t at, const char *word)
{
    size_t i = 0U;
    while (word[i] != '\0') {
        if (text[at + i] == '\0' || text[at + i] != word[i]) {
            return false;
        }
        i++;
    }
    return true;
}

static bool has_suffix_at(const char *name, size_t name_len, const char *suffix)
{
    size_t suffix_len = text_len(suffix, CP_NAME_CAP);
    if (name_len < suffix_len) {
        return false;
    }
    return compare_at(name, name_len - suffix_len, suffix);
}

static bool stem_copy(char out[CP_NAME_CAP], const char *name, size_t strip)
{
    size_t len = text_len(name, CP_NAME_CAP);
    if (len <= strip || len - strip >= CP_NAME_CAP) {
        return false;
    }
    for (size_t i = 0U; i < len - strip; ++i) {
        out[i] = name[i];
    }
    out[len - strip] = '\0';
    return true;
}

void cp_context_init(CpContext *context)
{
    if (context == NULL) {
        return;
    }
    context->root_dir[0] = '\0';
    context->project_path[0] = '\0';
    context->root_sheet_path[0] = '\0';
    context->project_name[0] = '\0';
    context->project_filename[0] = '\0';
    context->root_file[0] = '\0';
    context->project_version = 0U;
    context->schematic_format = 0U;
    context->toolchain.recorded.present = false;
    context->toolchain.candidate_count = 0U;
    context->toolchain.selected_index = -1;
    context->toolchain.selection_reason[0] = '\0';
    context->toolchain.has_explicit_cli = false;
    context->toolchain.has_explicit_share = false;
    context->toolchain.explicit_missing = false;
    context->toolchain.timeout_ms = CP_DEFAULT_TIMEOUT_MS;
    context->toolchain.limit_exceeded = false;
    context->toolchain.search_failed = false;
    context->sheet_count = 0U;
    context->part_count = 0U;
    context->label_count = 0U;
    context->net_count = 0U;
    context->selection_kind = CP_SELECT_NONE;
    context->selection_query[0] = '\0';
    context->selection_found = false;
    context->selected_part_index = -1;
    context->allowed_root = NULL;
    cp_error_clear(&context->error);
}

CpReadStatus cp_project_read_bounded(const char *root, const char *path,
                                     char *buffer, size_t max_bytes,
                                     size_t *length)
{
    CpPlatformFile file;
    CpFileResult opened = cp_platform_file_open(&file, root, path);
    if (opened == CP_FILE_MISSING) {
        return CP_READ_MISSING;
    }
    if (opened != CP_FILE_OK) {
        return CP_READ_UNREADABLE;
    }
    size_t total = 0U;
    CpReadStatus status = CP_READ_OK;
    for (size_t step = 0U; step <= max_bytes; ++step) {
        size_t got = 0U;
        size_t want = max_bytes + 1U - total;
        if (cp_platform_file_read(&file, buffer + total, want, &got) != CP_FILE_OK) {
            status = CP_READ_UNREADABLE;
            break;
        }
        if (got == 0U) {
            break;
        }
        total += got;
        if (total > max_bytes) {
            status = CP_READ_LIMIT;
            break;
        }
    }
    if (!cp_platform_file_close(&file)) {
        return CP_READ_CLOSE;
    }
    if (status != CP_READ_OK) {
        return status;
    }
    buffer[total] = '\0';
    *length = total;
    return CP_READ_OK;
}

static bool locate_directory(CpContext *context, const char *canonical,
                             CpError *error)
{
    /* Too large for the stack. The engine has one thread, this function does not
     * call itself, and it reads only the names that this listing wrote. */
    static char names[CP_MAX_SCAN_ENTRIES][CP_NAME_CAP];
    size_t listed = 0U;
    CpScanStatus scan = cp_platform_list_names(canonical, names,
                                               CP_MAX_SCAN_ENTRIES, &listed);
    if (scan == CP_SCAN_ERROR) {
        set_input_error(error, "unreadable_project",
            "The project directory cannot be read.",
            "Check the project directory permissions and retry.");
        return false;
    }
    if (scan == CP_SCAN_TRUNCATED) {
        set_input_error(error, "limit_exceeded",
            "The project directory exceeds the documented entry count or entry name length budget.",
            "Move the project into a directory with at most 128 entries and shorter entry names.");
        return false;
    }
    size_t found = 0U;
    char chosen[CP_NAME_CAP] = {0};
    for (size_t i = 0U; i < listed; ++i) {
        size_t len = text_len(names[i], CP_NAME_CAP);
        if (has_suffix_at(names[i], len, ".kicad_pro")) {
            found++;
            copy_into(chosen, sizeof chosen, names[i]);
        }
        if (found > 1U) {
            break;
        }
    }
    if (found != 1U) {
        set_input_error(error, found == 0U ? "missing_project" : "ambiguous_project",
            found == 0U ? "No .kicad_pro file was found in the project directory."
                        : "Multiple .kicad_pro files are present. Pass one project file path.",
            "Pass the path to one .kicad_pro file or a directory with exactly one project.");
        return false;
    }
    copy_into(context->root_dir, CP_PATH_CAP, canonical);
    copy_into(context->project_filename, CP_NAME_CAP, chosen);
    if (!stem_copy(context->project_name, chosen, 10U)
        || !cp_path_join(context->project_path, canonical, chosen)
        || !cp_copy(context->root_file, CP_SHEET_FILE_CAP, context->project_name)
        || !cp_append(context->root_file, CP_SHEET_FILE_CAP, ".kicad_sch")
        || !cp_path_join(context->root_sheet_path, canonical, context->root_file)) {
        set_input_error(error, "invalid_project_path", "Project path is not usable.",
            "Pass a path to a KiCad project with a valid project file name.");
        return false;
    }
    return true;
}

static bool locate_project_file(CpContext *context, const char *canonical,
                                CpError *error)
{
    char base[CP_NAME_CAP];
    CpPathNameResult name_result = cp_path_basename(base, canonical);
    if (name_result == CP_PATH_NAME_LIMIT) {
        set_input_error(error, "limit_exceeded",
            "Project file name exceeds the documented name length budget.",
            "Pass a path with a shorter KiCad project file name.");
        return false;
    }
    if (name_result != CP_PATH_NAME_OK) {
        set_input_error(error, "invalid_project_path", "Project path has no file name.",
            "Pass a path to a KiCad project directory or .kicad_pro file.");
        return false;
    }
    size_t base_len = text_len(base, CP_NAME_CAP);
    bool is_project = has_suffix_at(base, base_len, ".kicad_pro");
    bool is_sheet = has_suffix_at(base, base_len, ".kicad_sch");
    if (!is_project && !is_sheet) {
        set_input_error(error, "invalid_project_path",
            "Project path must be a directory or a .kicad_pro or .kicad_sch file.",
            "Pass the path to a KiCad project directory or file.");
        return false;
    }
    if (!cp_path_dirname(context->root_dir, canonical)
        || !stem_copy(context->project_name, base, 10U)) {
        set_input_error(error, "invalid_project_path", "Project file name is not valid.",
            "Pass a path to a KiCad project directory or file.");
        return false;
    }
    if (is_project) {
        copy_into(context->project_path, CP_PATH_CAP, canonical);
        copy_into(context->project_filename, CP_NAME_CAP, base);
        if (!cp_copy(context->root_file, CP_SHEET_FILE_CAP, context->project_name)
            || !cp_append(context->root_file, CP_SHEET_FILE_CAP, ".kicad_sch")
            || !cp_path_join(context->root_sheet_path, context->root_dir,
                             context->root_file)) {
            set_input_error(error, "invalid_project_path", "Project file name is not valid.",
                "Pass a path to a KiCad project directory or file.");
            return false;
        }
        return true;
    }
    copy_into(context->root_file, CP_SHEET_FILE_CAP, base);
    copy_into(context->root_sheet_path, CP_PATH_CAP, canonical);
    if (!cp_copy(context->project_filename, CP_NAME_CAP, context->project_name)
        || !cp_append(context->project_filename, CP_NAME_CAP, ".kicad_pro")
        || !cp_path_join(context->project_path, context->root_dir,
                         context->project_filename)) {
        set_input_error(error, "invalid_project_path", "Project file name is not valid.",
            "Pass a path to a KiCad project directory or file.");
        return false;
    }
    return true;
}

static bool project_file_ready(CpContext *context, CpError *error)
{
    CpFileKind kind = cp_platform_path_kind(context->project_path);
    if (kind == CP_FS_FILE) {
        return true;
    }
    if (kind == CP_FS_ERROR) {
        set_input_error(error, "invalid_project_path",
            "The project file path contains unsupported characters or is not usable.",
            "Provide a KiCad project directory with one printable .kicad_pro file name.");
        return false;
    }
    set_input_error(error, "missing_project",
        "The project .kicad_pro file is missing.",
        "Provide a KiCad project directory with its .kicad_pro file.");
    return false;
}

bool cp_project_locate(CpContext *context, const char *input, CpError *error)
{
    char canonical[CP_PATH_CAP];
    if (!cp_platform_path_ok(input)) {
        set_input_error(error, "invalid_project_path",
            "The project path is not valid text for this platform.",
            "Pass the path to a local KiCad project directory or .kicad_pro file.");
        return false;
    }
    if (!cp_platform_canonical(canonical, input)) {
        set_input_error(error, "missing_project",
            "Project path does not exist or cannot be resolved.",
            "Pass the path to a local KiCad project directory or .kicad_pro file.");
        return false;
    }
    if (context->allowed_root != NULL
        && !cp_platform_is_within(context->allowed_root, canonical)) {
        set_input_error(error, "path_escape",
            "The project resolves outside the allowed root directory.",
            "Keep the project inside the allowed root directory.");
        return false;
    }
    CpFileKind kind = cp_platform_path_kind(canonical);
    bool located = false;
    if (kind == CP_FS_DIR) {
        located = locate_directory(context, canonical, error);
    } else if (kind == CP_FS_FILE) {
        located = locate_project_file(context, canonical, error);
    } else {
        set_input_error(error, "invalid_project_path",
            "Project path is neither a directory nor a regular file.",
            "Pass the path to a local KiCad project directory or .kicad_pro file.");
        return false;
    }
    if (!located) {
        return false;
    }
    if (!project_file_ready(context, error)) {
        return false;
    }
    char canonical_project[CP_PATH_CAP];
    if (!cp_platform_canonical(canonical_project, context->project_path)
        || !cp_platform_is_within(context->root_dir, canonical_project)) {
        set_input_error(error, "path_escape",
            "The project file resolves outside the project directory.",
            "Keep the project file inside the project directory.");
        return false;
    }
    return true;
}

bool cp_project_load_profile(CpContext *context, CpError *error)
{
    char profile_path[CP_PATH_CAP];
    if (!cp_path_join(profile_path, context->root_dir, "copperline-toolchain.json")) {
        set_input_error(error, "invalid_profile", "Recorded toolchain path is too long.",
            "Use a shorter project path.");
        return false;
    }
    CpFileKind kind = cp_platform_path_kind(profile_path);
    if (kind == CP_FS_NONE) {
        context->toolchain.recorded.present = false;
        return true;
    }
    if (kind != CP_FS_FILE) {
        set_input_error(error, "invalid_profile",
            "Recorded toolchain profile is not a regular file.",
            "Remove the invalid copperline-toolchain.json entry.");
        return false;
    }
    char canonical_profile[CP_PATH_CAP];
    if (!cp_platform_canonical(canonical_profile, profile_path)
        || !cp_platform_is_within(context->root_dir, canonical_profile)) {
        set_input_error(error, "path_escape",
            "The recorded toolchain profile resolves outside the project root.",
            "Keep copperline-toolchain.json inside the project root.");
        return false;
    }
    size_t len = 0U;
    CpReadStatus status = cp_project_read_bounded(context->root_dir, profile_path,
                                     context->sheet_buffer, CP_MAX_PROFILE_BYTES,
                                     &len);
    if (status != CP_READ_OK) {
        if (status == CP_READ_CLOSE) {
            set_close_error(error);
            return false;
        }
        set_input_error(error, status == CP_READ_LIMIT ? "limit_exceeded" : "invalid_profile",
            "Recorded toolchain profile cannot be read within the documented budget.",
            "Provide a small copperline-toolchain.json matching the documented schema.");
        return false;
    }
    return cp_recorded_profile_parse(context->sheet_buffer, len,
                                     &context->toolchain.recorded, error);
}

bool cp_project_load_meta(CpContext *context, CpError *error)
{
    size_t len = 0U;
    CpReadStatus status = cp_project_read_bounded(context->root_dir, context->project_path,
                                     context->sheet_buffer, CP_MAX_PROJECT_BYTES,
                                     &len);
    if (status != CP_READ_OK) {
        if (status == CP_READ_CLOSE) {
            set_close_error(error);
            return false;
        }
        set_input_error(error, status == CP_READ_LIMIT ? "limit_exceeded" : "malformed_project",
            "The project .kicad_pro file cannot be read within the documented budget.",
            "Provide a valid, small .kicad_pro file.");
        return false;
    }
    JsonFacts facts;
    cp_json_facts_init(&facts);
    if (!cp_json_parse(context->sheet_buffer, len, CP_JSON_PROJECT, &facts)) {
        if (facts.limit_exceeded) {
            set_input_error(error, "limit_exceeded",
                "The project .kicad_pro file exceeds the documented 32-level JSON nesting budget.",
                "Simplify the project file or remove excessive nesting.");
        } else {
            set_input_error(error, "malformed_project",
                "The project .kicad_pro file is malformed or lacks meta.version.",
                "Provide a valid KiCad project JSON file.");
        }
        return false;
    }
    if (!facts.root_object || facts.invalid || facts.duplicate
        || !facts.has_project_version) {
        set_input_error(error, "malformed_project",
            "The project .kicad_pro file is malformed or lacks meta.version.",
            "Provide a valid KiCad project JSON file.");
        return false;
    }
    context->project_version = facts.project_version;
    CpPathNameResult name_result =
        cp_path_basename(context->project_filename, context->project_path);
    if (name_result != CP_PATH_NAME_OK) {
        if (name_result == CP_PATH_NAME_LIMIT) {
            set_input_error(error, "limit_exceeded",
                "Project file name exceeds the documented name length budget.",
                "Provide a valid KiCad project path with a shorter project file name.");
        } else {
            set_input_error(error, "malformed_project", "Project file name is not valid.",
                "Provide a valid KiCad project path.");
        }
        return false;
    }
    return true;
}

static void map_sexpr_error(CpContext *context, CpSexprStatus status)
{
    if (status == CP_SEXPR_DEPTH || status == CP_SEXPR_TOKENS
        || status == CP_SEXPR_LIMIT) {
        fail_input(context, "limit_exceeded",
            "Schematic nesting, token count, field length or inventory exceeds the documented budgets.");
        return;
    }
    fail_input(context, "malformed_sheet",
        "A schematic sheet is malformed or lacks required fields.");
}

static void set_format_error(CpContext *context, unsigned found)
{
    char message[CP_ERROR_CAP];
    CpText text;
    cp_text_init(&text, message, sizeof message);
    cp_text_add(&text, "Schematic format ");
    cp_text_uint(&text, (unsigned long long)found);
    cp_text_add(&text, " is not supported by profile kicad-10 (tested format ");
    cp_text_uint(&text, (unsigned long long)cp_adapter_schematic_format());
    cp_text_add(&text, ").");
    if (text.failed) {
        message[0] = '\0';
    }
    cp_error_set(&context->error, CP_STATUS_SCOPE, "unsupported_format",
        "unsupported_format", message, found > cp_adapter_schematic_format()
            ? "A newer KiCad saved this file. 'copperline upgrade <project>' explains the state and the two choices. The original files were not changed."
            : "Open the project with a qualified Copperline profile or a tested KiCad build. The original files were not changed.");
}

static bool read_sheet_relative(CpContext *context, const char *relative, size_t *len)
{
    if (!cp_is_relative_name(relative)) {
        set_input_error(&context->error, "path_escape",
            "A sheet reference is not a relative path inside the project root.",
            "Use a project-local sheet file without .., absolute paths or links outside the project.");
        return false;
    }
    char joined[CP_PATH_CAP];
    if (!cp_path_join(joined, context->root_dir, relative)) {
        set_input_error(&context->error, "invalid_project_path",
            "Project path is too long for a sheet reference.",
            "Use shorter project-relative sheet paths.");
        return false;
    }
    char canonical[CP_PATH_CAP];
    if (!cp_platform_canonical(canonical, joined)) {
        set_input_error(&context->error, "missing_sheet",
            "A referenced schematic sheet file is missing.",
            "Restore the sheet file inside the project root.");
        return false;
    }
    if (!cp_platform_is_within(context->root_dir, canonical)) {
        set_input_error(&context->error, "path_escape",
            "A sheet reference resolves outside the project root.",
            "Keep every sheet inside the project root and avoid links that escape it.");
        return false;
    }
    CpReadStatus status = cp_project_read_bounded(context->root_dir, canonical,
                                     context->sheet_buffer, CP_MAX_SHEET_BYTES,
                                     len);
    if (status != CP_READ_OK) {
        if (status == CP_READ_CLOSE) {
            set_close_error(&context->error);
        } else if (status == CP_READ_LIMIT) {
            fail_input(context, "limit_exceeded",
                "A schematic sheet exceeds the documented 16 MiB read budget.");
        } else {
            fail_input(context, status == CP_READ_MISSING ? "missing_sheet"
                                                           : "unreadable_sheet",
                "A referenced schematic sheet is missing or unreadable.");
        }
        return false;
    }
    return true;
}

static bool add_net_name(CpContext *context, const char *name)
{
    for (size_t i = 0U; i < context->net_count; ++i) {
        if (cp_text_is(context->net_names[i], name)) {
            return true;
        }
    }
    if (context->net_count >= CP_MAX_NETS) {
        fail_input(context, "limit_exceeded",
            "The project exceeds the documented 1,024 unique net budget.");
        return false;
    }
    if (!cp_copy(context->net_names[context->net_count], CP_TEXT_CAP, name)) {
        fail_input(context, "limit_exceeded", "A net name exceeds the name budget.");
        return false;
    }
    context->net_count++;
    return true;
}

static bool register_sheet_nets(CpContext *context, size_t start, size_t end)
{
    if (start > end || end > CP_MAX_LABELS) {
        return false;
    }
    for (size_t i = start; i < end && i < CP_MAX_LABELS; ++i) {
        if (!add_net_name(context, context->labels[i].name)) {
            return false;
        }
    }
    return true;
}

static bool relative_parent_dir(char out[CP_SHEET_FILE_CAP], const char *file)
{
    size_t last = 0U;
    bool found = false;
    for (size_t i = 0U; i < CP_SHEET_FILE_CAP && file[i] != '\0'; ++i) {
        if (file[i] == '/') {
            last = i;
            found = true;
        }
    }
    if (!found) {
        out[0] = '\0';
        return true;
    }
    if (last == 0U || last >= CP_SHEET_FILE_CAP) {
        return false;
    }
    for (size_t i = 0U; i < last; ++i) {
        out[i] = file[i];
    }
    out[last] = '\0';
    return true;
}

static bool resolve_child_file(CpContext *context, size_t parent, const char *raw,
                               char out[CP_SHEET_FILE_CAP])
{
    if (!cp_is_relative_name(raw)) {
        set_input_error(&context->error, "path_escape",
            "A sheet reference is not a relative path inside the project root.",
            "Use a project-local sheet file without .., absolute paths or links outside the project.");
        return false;
    }
    char parent_dir[CP_SHEET_FILE_CAP];
    if (!relative_parent_dir(parent_dir, context->sheets[parent].file)) {
        fail_input(context, "limit_exceeded",
            "The sheet path exceeds the documented budget.");
        return false;
    }
    CpText text;
    cp_text_init(&text, out, CP_SHEET_FILE_CAP);
    if (parent_dir[0] != '\0') {
        cp_text_add(&text, parent_dir);
        cp_text_char(&text, '/');
    }
    cp_text_add(&text, raw);
    if (text.failed) {
        fail_input(context, "limit_exceeded",
            "The sheet path exceeds the documented budget.");
        return false;
    }
    return true;
}

static bool append_child_sheet(CpContext *context, size_t parent,
                               const ParsedChildSheet *child)
{
    char resolved[CP_SHEET_FILE_CAP];
    if (!resolve_child_file(context, parent, child->file, resolved)) {
        return false;
    }
    CpSheetRecord *record = &context->sheets[context->sheet_count];
    copy_into(record->name, CP_TEXT_CAP, child->name);
    copy_into(record->file, CP_SHEET_FILE_CAP, resolved);
    copy_into(record->uuid, CP_UUID_CAP, child->uuid);
    record->file_uuid[0] = '\0';
    copy_into(record->page, sizeof record->page,
              child->page[0] != '\0' ? child->page : "?");
    record->parent_index = (int)parent;
    record->format_version = 0U;
    CpText path;
    cp_text_init(&path, record->path, CP_INSTANCE_CAP);
    cp_text_add(&path, context->sheets[parent].path);
    cp_text_char(&path, '/');
    cp_text_add(&path, child->uuid);
    if (path.failed) {
        fail_input(context, "limit_exceeded",
            "The sheet instance path exceeds the documented budget.");
        return false;
    }
    context->sheet_count++;
    return true;
}

static bool append_children(CpContext *context, size_t index,
                            const SheetParseResult *parsed,
                            const ParsedChildSheet *children)
{
    if (context->sheet_count + parsed->child_count > CP_MAX_SHEETS) {
        fail_input(context, "limit_exceeded",
            "The project exceeds the documented 256 sheet budget.");
        return false;
    }
    for (size_t i = 0U; i < parsed->child_count; ++i) {
        if (!append_child_sheet(context, index, &children[i])) {
            return false;
        }
    }
    return true;
}

static bool sheet_format_ok(CpContext *context, unsigned version,
                            CpSheetFormatMode mode)
{
    unsigned expected = cp_adapter_schematic_format();
    if (version == expected) {
        return true;
    }
    if (mode == CP_SHEET_FORMATS_UPGRADE && version < expected) {
        return true;
    }
    set_format_error(context, version);
    return false;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool process_sheet(CpContext *context, size_t index, CpSheetFormatMode mode)
{
    size_t len = 0U;
    if (!read_sheet_relative(context, context->sheets[index].file, &len)) {
        return false;
    }
    ParsedChildSheet *children = context->children;
    size_t part_start = context->part_count;
    size_t label_start = context->label_count;
    ParsedPart *parts = part_start < CP_MAX_PARTS
        ? &context->parts[part_start] : context->parts;
    ParsedLabel *labels = label_start < CP_MAX_LABELS
        ? &context->labels[label_start] : context->labels;
    SheetParseResult parsed = {.version = 0U, .uuid = {0}, .children = children,
        .child_count = 0U, .child_cap = CP_MAX_SHEETS,
        .parts = parts, .part_count = 0U, .part_cap = CP_MAX_PARTS - part_start,
        .labels = labels, .label_count = 0U, .label_cap = CP_MAX_LABELS - label_start,
        .connection_hash = 0U, .connection_count = 0U};
    CpSexprStatus status = cp_sheet_parse(context->sheet_buffer, len,
                                          context->sheets[index].path, &parsed);
    if (status != CP_SEXPR_OK) {
        map_sexpr_error(context, status);
        return false;
    }
    if (!sheet_format_ok(context, parsed.version, mode)) {
        return false;
    }
    if (parsed.part_count > CP_MAX_PARTS - part_start
        || parsed.label_count > CP_MAX_LABELS - label_start) {
        fail_input(context, "limit_exceeded",
            "The project exceeds the documented parts or net label budget.");
        return false;
    }
    copy_into(context->sheets[index].file_uuid, CP_UUID_CAP, parsed.uuid);
    context->sheets[index].format_version = parsed.version;
    context->sheets[index].connection_hash = parsed.connection_hash;
    context->sheets[index].connection_count = parsed.connection_count;
    size_t new_part_count = part_start + parsed.part_count;
    size_t new_label_count = label_start + parsed.label_count;
    for (size_t i = part_start; i < new_part_count && i < CP_MAX_PARTS; ++i) {
        context->part_sheet[i] = (int)index;
    }
    for (size_t i = label_start; i < new_label_count && i < CP_MAX_LABELS; ++i) {
        context->label_sheet[i] = (int)index;
    }
    context->part_count = new_part_count;
    context->label_count = new_label_count;
    if (!register_sheet_nets(context, label_start, context->label_count)) {
        return false;
    }
    return append_children(context, index, &parsed, children);
}

static bool inspect_sheets(CpContext *context, CpSheetFormatMode mode)
{
    context->sheet_count = 0U;
    context->part_count = 0U;
    context->label_count = 0U;
    context->net_count = 0U;
    CpSheetRecord *root = &context->sheets[0];
    copy_into(root->name, CP_TEXT_CAP, context->project_name);
    copy_into(root->file, CP_SHEET_FILE_CAP, context->root_file);
    copy_into(root->page, sizeof root->page, "1");
    root->parent_index = -1;
    root->format_version = 0U;
    size_t len = 0U;
    if (!read_sheet_relative(context, context->root_file, &len)) {
        return false;
    }
    unsigned version = 0U;
    char uuid[CP_UUID_CAP] = {0};
    CpSexprStatus status = cp_sheet_header(context->sheet_buffer, len, &version, uuid);
    if (status != CP_SEXPR_OK) {
        map_sexpr_error(context, status);
        return false;
    }
    if (!sheet_format_ok(context, version, mode)) {
        return false;
    }
    copy_into(root->uuid, CP_UUID_CAP, uuid);
    copy_into(root->file_uuid, CP_UUID_CAP, uuid);
    root->format_version = version;
    context->schematic_format = version;
    CpText path;
    cp_text_init(&path, root->path, CP_INSTANCE_CAP);
    cp_text_char(&path, '/');
    cp_text_add(&path, uuid);
    if (path.failed) {
        fail_input(context, "limit_exceeded",
            "The root sheet path exceeds the documented budget.");
        return false;
    }
    context->sheet_count = 1U;
    for (size_t index = 0U; index < context->sheet_count; ++index) {
        if (!process_sheet(context, index, mode)) {
            return false;
        }
    }
    return true;
}

bool cp_project_scan_sheets(CpContext *context, CpSheetFormatMode mode,
                            CpError *error)
{
    if (context == NULL || error == NULL) {
        return false;
    }
    bool ok = inspect_sheets(context, mode);
    if (!ok && error != &context->error) {
        *error = context->error;
    }
    return ok;
}

bool cp_project_open(CpContext *context, const char *input,
                     CpSheetFormatMode mode, CpError *error)
{
    if (context == NULL || error == NULL) {
        return false;
    }
    if (!cp_project_locate(context, input, error)
        || !cp_project_load_profile(context, error)
        || !cp_toolchain_resolve(&context->toolchain, context->root_dir, error)
        || !cp_project_load_meta(context, error)) {
        return false;
    }
    return cp_project_scan_sheets(context, mode, error);
}

bool cp_project_open_files(CpContext *context, const char *input,
                           CpSheetFormatMode mode, CpError *error)
{
    if (context == NULL || error == NULL) {
        return false;
    }
    return (bool)(cp_project_locate(context, input, error)
                  && cp_project_load_meta(context, error)
                  && cp_project_scan_sheets(context, mode, error));
}

static void select_part(CpContext *context)
{
    context->selection_found = false;
    context->selected_part_index = -1;
    if (context->selection_kind != CP_SELECT_PART) {
        return;
    }
    for (size_t i = 0U; i < context->part_count; ++i) {
        if (cp_text_is(context->parts[i].reference, context->selection_query)) {
            context->selection_found = true;
            context->selected_part_index = (int)i;
            return;
        }
    }
}

static void select_net(CpContext *context)
{
    if (context->selection_kind != CP_SELECT_NET) {
        return;
    }
    context->selection_found = false;
    for (size_t i = 0U; i < context->label_count; ++i) {
        if (cp_text_is(context->labels[i].name, context->selection_query)) {
            context->selection_found = true;
            return;
        }
    }
}

int cp_inspect_run(CpContext *context, const CpInspectRequest *request)
{
    if (context == NULL || request == NULL || request->project_path == NULL) {
        return (int)CP_STATUS_INPUT;
    }
    cp_error_clear(&context->error);
    context->selection_kind = CP_SELECT_NONE;
    context->selection_query[0] = '\0';
    context->selection_found = false;
    context->selected_part_index = -1;
    context->allowed_root = request->allowed_root;
    if (request->part_query != NULL) {
        context->selection_kind = CP_SELECT_PART;
        copy_into(context->selection_query, CP_TEXT_CAP, request->part_query);
    } else if (request->net_query != NULL) {
        context->selection_kind = CP_SELECT_NET;
        copy_into(context->selection_query, CP_TEXT_CAP, request->net_query);
    }
    if (!cp_project_open(context, request->project_path,
                         CP_SHEET_FORMATS_EXACT, &context->error)) {
        return (int)context->error.status;
    }
    select_part(context);
    select_net(context);
    return 0;
}
