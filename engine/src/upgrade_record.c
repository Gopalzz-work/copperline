#include "upgrade.h"
#include "json_pull.h"
#include "json_write.h"
#include "text.h"

/* copperline-upgrade.json: where an adopted copy comes from. All paths are
 * relative, so the two directories can move together. */

enum { RECORD_BYTES = 8192 };

static bool is_name_end(char c)
{
    return (bool)(c == '\0' || cp_platform_is_path_separator(c));
}

static bool same_char(char left, char right)
{
    return (bool)(left == right || (cp_platform_is_path_separator(left)
                                    && cp_platform_is_path_separator(right)));
}

/* Add the names of the path from this place, with "/". */
static void add_names(CpText *out, const char *path, size_t at)
{
    for (; path[at] != '\0'; ++at) {
        char next = path[at];
        if (cp_platform_is_path_separator(next)) {
            next = '/';
        }
        cp_text_char(out, next);
    }
}

bool cp_upgrade_relative(const char *from, const char *to,
                         char out[CP_PATH_CAP])
{
    size_t at = 0U;
    size_t common = 0U;
    CpText text;
    if (from == NULL || to == NULL) {
        return false;
    }
    for (; from[at] != '\0' && same_char(from[at], to[at]); ++at) {
        common = cp_platform_is_path_separator(from[at]) ? at + 1U : common;
    }
    if (common == 0U || is_name_end(from[common]) || is_name_end(to[common])) {
        return false;
    }
    cp_text_init(&text, out, CP_PATH_CAP);
    cp_text_add(&text, "../");
    for (size_t i = common; from[i] != '\0'; ++i) {
        cp_text_add(&text, cp_platform_is_path_separator(from[i]) ? "../" : "");
    }
    add_names(&text, to, common);
    return (bool)(!text.failed && cp_upgrade_relative_ok(out));
}

bool cp_upgrade_relative_ok(const char *path)
{
    size_t at = 0U;
    if (path == NULL) {
        return false;
    }
    while (path[at] == '.' && path[at + 1U] == '.' && path[at + 2U] == '/') {
        at += 3U;
    }
    if (at == 0U) {
        return false;
    }
    /* No empty name, no "." and no "..", and no other separator. */
    size_t start = at;
    for (; path[at] != '\0'; ++at) {
        if (path[at] == '\\') {
            return false;
        }
        if (path[at] != '/') {
            continue;
        }
        if (at == start || (path[start] == '.'
                && (at == start + 1U
                    || (at == start + 2U && path[start + 1U] == '.')))) {
            return false;
        }
        start = at + 1U;
    }
    return (bool)(at > start && !cp_text_is(&path[start], ".")
                  && !cp_text_is(&path[start], ".."));
}

void cp_upgrade_digest_without(const CpProjectFiles *files, const char *name,
                               char out[CP_SHA256_CAP])
{
    CpSha256 hash;
    cp_sha256_init(&hash);
    for (size_t i = 0U; i < files->count; ++i) {
        if (!cp_text_is(files->names[i], name)) {
            cp_sha256_line(&hash, files->hashes[i]);
            cp_sha256_line(&hash, files->names[i]);
        }
    }
    cp_sha256_final(&hash, out);
}

/* Write */

static void write_side(CpJsonWriter *w, const char *key, const char *directory, // NOLINT(bugprone-easily-swappable-parameters)
                       const char *digest, const CpPreviewTool *tool)
{
    cp_json_write_object(w, key);
    if (directory != NULL) {
        cp_json_write_text(w, "directory", directory);
    }
    cp_json_write_text(w, "digest", digest);
    cp_json_write_text(w, "version", tool->version);
    cp_json_write_text(w, "commit", tool->commit);
    cp_json_write_text(w, "symbols", tool->symbols);
    cp_json_write_text(w, "footprints", tool->footprints);
    cp_json_write_end(w);
}

bool cp_upgrade_record_write(CpUpgrade *u, const char *directory)
{
    char text[RECORD_BYTES];
    const CpUpgradeRecord *r = &u->record;
    CpSink sink;
    CpJsonWriter w;
    cp_sink_buffer(&sink, text, sizeof text);
    cp_json_write_init_sink(&w, &sink);
    cp_json_write_object(&w, NULL);
    cp_json_write_text(&w, "schema", CP_UPGRADE_RECORD_SCHEMA);
    cp_json_write_text(&w, "project", r->project);
    cp_json_write_text(&w, "preview", r->preview);
    write_side(&w, "source", r->source_directory, r->source_digest,
               &r->source_tool);
    write_side(&w, "target", NULL, r->target_digest, &r->target_tool);
    cp_json_write_bool(&w, "approvals_carried_over", false);
    cp_json_write_end(&w);
    if (!cp_json_write_finish(&w) || cp_sink_overflowed(&sink)) {
        return cp_upgrade_refuse(u, CP_STATUS_INTERNAL, "write_failed",
            "The record of the upgrade cannot be made.",
            "Report this defect with the command that you used.");
    }
    return cp_upgrade_write_file(u, directory, CP_UPGRADE_RECORD, text,
                                 sink.len);
}

/* Read */

typedef struct {
    const char *name;
    char *text;
    size_t cap;
} Field;

/* Read the texts of one object. Each one must be there one time. */
static bool read_fields(CpJsonPull *pull, const Field *fields, size_t count)
{
    unsigned seen = 0U;
    if (!cp_json_pull_value(pull) || !cp_json_pull_object(pull)) {
        return false;
    }
    for (size_t n = 0U; n <= count && cp_json_pull_member(pull); ++n) {
        size_t i = 0U;
        while (i < count && !cp_text_is(pull->text, fields[i].name)) {
            i++;
        }
        if (i == count || !cp_json_pull_once(pull, &seen, 1U << (unsigned)i)
            || !cp_json_pull_value(pull) || !cp_json_pull_string(pull)
            || !cp_text_clean(pull->text, fields[i].cap, CP_TEXT_NAME)
            || !cp_copy(fields[i].text, fields[i].cap, pull->text)) {
            return false;
        }
    }
    return (bool)(!pull->failed && seen == (1U << (unsigned)count) - 1U);
}

static bool read_side(CpJsonPull *pull, char *directory, char *digest, // NOLINT(bugprone-easily-swappable-parameters)
                      CpPreviewTool *tool)
{
    const Field fields[6] = {
        {"digest", digest, CP_SHA256_CAP},
        {"version", tool->version, sizeof tool->version},
        {"commit", tool->commit, sizeof tool->commit},
        {"symbols", tool->symbols, sizeof tool->symbols},
        {"footprints", tool->footprints, sizeof tool->footprints},
        {"directory", directory, CP_PATH_CAP}};
    return read_fields(pull, fields, directory == NULL ? 5U : 6U);
}

static bool read_text(CpJsonPull *pull, char *out, size_t cap)
{
    return (bool)(cp_json_pull_value(pull) && cp_json_pull_string(pull)
                  && cp_text_clean(pull->text, cap, CP_TEXT_NAME)
                  && cp_copy(out, cap, pull->text));
}

static bool read_member(CpJsonPull *pull, CpUpgradeRecord *r, unsigned *seen)
{
    static const char *const names[6] = {"schema", "project", "preview",
        "source", "target", "approvals_carried_over"};
    char schema[48];
    bool carried = true;
    unsigned i = 0U;
    while (i < 6U && !cp_text_is(pull->text, names[i])) {
        i++;
    }
    if (i == 6U || !cp_json_pull_once(pull, seen, 1U << i)) {
        return false;
    }
    switch (i) {
    case 0U:
        return (bool)(read_text(pull, schema, sizeof schema)
                      && cp_text_is(schema, CP_UPGRADE_RECORD_SCHEMA));
    case 1U:
        return read_text(pull, r->project, sizeof r->project);
    case 2U:
        return read_text(pull, r->preview, sizeof r->preview);
    case 3U:
        return read_side(pull, r->source_directory, r->source_digest,
                         &r->source_tool);
    case 4U:
        return read_side(pull, NULL, r->target_digest, &r->target_tool);
    default:
        return (bool)(cp_json_pull_value(pull)
                      && cp_json_pull_boolean(pull, &carried) && !carried);
    }
}

static bool parse(const char *text, size_t length, CpUpgradeRecord *r)
{
    /* Too large for the stack. The engine has one thread. */
    static CpJsonPull pull; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    unsigned seen = 0U;
    if (!cp_json_pull_init(&pull, text, length)
        || !cp_json_pull_object(&pull)) {
        return false;
    }
    for (size_t i = 0U; i <= 6U && cp_json_pull_member(&pull); ++i) {
        if (!read_member(&pull, r, &seen)) {
            return false;
        }
    }
    return (bool)(cp_json_pull_finish(&pull) && seen == 0x3fU
                  && cp_sha256_text_ok(r->preview)
                  && cp_sha256_text_ok(r->source_digest)
                  && cp_sha256_text_ok(r->target_digest)
                  && r->target_tool.version[0] != '\0'
                  && cp_upgrade_relative_ok(r->source_directory));
}

bool cp_upgrade_record_read(CpUpgrade *u, const char *directory)
{
    char text[RECORD_BYTES + 1];
    char path[CP_PATH_CAP];
    size_t length = 0U;
    cp_zero_bytes(&u->record, sizeof u->record);
    const bool joined = cp_path_join(path, directory, CP_UPGRADE_RECORD);
    if (!joined || cp_platform_entry_kind(path) == CP_ENTRY_NONE) {
        return cp_upgrade_refuse(u, CP_STATUS_INPUT, "not_upgraded",
            "The project is not a copy that 'copperline upgrade --adopt' made.",
            "Give the directory of the upgraded copy. If a newer KiCad saved this project, add --from with the directory of the last good revision.");
    }
    if (cp_project_read_bounded(directory, path, text, (size_t)RECORD_BYTES,
                                &length) != CP_READ_OK
        || !parse(text, length, &u->record)) {
        return cp_upgrade_refuse(u, CP_STATUS_INPUT, "invalid_record",
            "The file " CP_UPGRADE_RECORD " is not valid.",
            "Open the original project directory with its own KiCad.");
    }
    return true;
}

/* The way back */

/* The original KiCad must be here with the same libraries. */
static bool find_original(CpUpgrade *u)
{
    char message[CP_ERROR_CAP];
    CpText text;
    const CpPreviewTool *tool = &u->source_tool;
    u->source_index = cp_upgrade_find_tool(u, tool);
    if (tool->version[0] == '\0'
        || u->source_index < u->tools.candidate_count) {
        return true;
    }
    const bool other = cp_upgrade_has_build(u, tool);
    cp_text_init(&text, message, sizeof message);
    cp_text_add(&text, u->request->from != NULL ? "The revision" : "The original project");
    cp_text_add(&text, " is complete and unchanged, but its KiCad ");
    cp_text_add(&text, tool->version);
    cp_text_add(&text, " (commit ");
    cp_text_add(&text, tool->commit);
    cp_text_add(&text, other ? ") has other libraries now."
                             : ") is not installed.");
    return cp_upgrade_refuse(u, CP_STATUS_ENV, other
        ? "original_libraries_changed" : "original_not_installed", message,
        "Install this build with its official libraries next to the new one, and run the command again. The newer project stays as it is.");
}

/* Read the original with its own KiCad, and prove that this changed nothing. */
static bool open_original(CpUpgrade *u)
{
    /* Without a recorded KiCad, Copperline only reads the files. */
    if (u->source_index == u->tools.candidate_count) {
        cp_context_init(u->context);
    }
    const bool good = u->source_index < u->tools.candidate_count
        ? cp_upgrade_read_recorded(u, u->output)
        : cp_project_open_files(u->context, u->output,
                                CP_SHEET_FORMATS_UPGRADE, &u->error);
    if (!good || !cp_project_files_read(u->output, &u->files, &u->error)) {
        return false;
    }
    return (bool)(cp_text_is(u->files.digest, u->record.source_digest)
        || cp_upgrade_refuse(u, CP_STATUS_SCOPE, "original_changed",
            "A file of the original project or the revision changed during the command.",
            "Close KiCad and run the command again."));
}

static bool find_directory(CpUpgrade *u)
{
    char path[CP_PATH_CAP];
    if (!cp_path_join(path, u->directory, u->record.source_directory)
        || !cp_platform_canonical(u->output, path)
        || cp_platform_path_kind(u->output) != CP_FS_DIR) {
        char message[CP_ERROR_CAP];
        CpText text;
        cp_text_init(&text, message, sizeof message);
        cp_text_add(&text, "The original project is not at its place: ");
        cp_text_add(&text, u->record.source_directory);
        return cp_upgrade_refuse(u, CP_STATUS_INPUT, "original_missing",
            text.failed ? "The original project is not at its place." : message,
            "Move the original directory back to this place, relative to the upgraded copy.");
    }
    return true;
}

bool cp_upgrade_open_kept(CpUpgrade *u)
{
    return (bool)(cp_upgrade_find_tools(u, u->output) && find_original(u)
                  && open_original(u)
                  && cp_copy(u->state, sizeof u->state, "original_ready"));
}

bool cp_upgrade_original_ready(CpUpgrade *u)
{
    const bool good = (bool)(cp_upgrade_record_read(u, u->directory)
        && find_directory(u)
        && cp_project_files_read(u->output, &u->staged, &u->error)
        && cp_text_is(u->staged.digest, u->record.source_digest));
    u->output[0] = '\0';
    cp_error_clear(&u->error);
    return good;
}

bool cp_upgrade_back(CpUpgrade *u)
{
    char digest[CP_SHA256_CAP];
    if (!cp_upgrade_record_read(u, u->directory) || !find_directory(u)
        || !cp_project_files_read(u->directory, &u->staged, &u->error)) {
        return false;
    }
    cp_upgrade_digest_without(&u->staged, CP_UPGRADE_RECORD, digest);
    u->copy_changed = (bool)!cp_text_is(digest, u->record.target_digest);
    u->source_tool = u->record.source_tool;
    u->target_tool = u->record.target_tool;
    if (!cp_project_files_read(u->output, &u->files, &u->error)) {
        return false;
    }
    if (!cp_text_is(u->files.digest, u->record.source_digest)) {
        return cp_upgrade_refuse(u, CP_STATUS_SCOPE, "original_changed",
            "The original project was changed after the upgrade, so it is not the revision that Copperline kept.",
            "Compare it with your version control. Copperline does not change either project.");
    }
    return cp_upgrade_open_kept(u);
}
