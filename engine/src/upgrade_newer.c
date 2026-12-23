#include "upgrade.h"
#include "command_text.h"
#include "platform/platform.h"
#include "text.h"

/* A project that a newer KiCad saved before Copperline upgraded it. The first
 * lists of each design file have its format and the KiCad that wrote it. The
 * person has two choices: keep the new files, or go back to the last good
 * revision. Nothing here changes a file. */

enum {
    HEAD_BYTES = 1024,
    HEAD_LISTS = 5,
    FORMAT_DIGITS = 8,
    MAX_PARENTS = 64
};

typedef struct {
    const char *suffix;
    const char *root;
    const char *kind;
    /* Copperline works with this format and refuses each newer one. */
    unsigned (*supported)(void);
    /* The other files can be a part that nobody uses. */
    bool design;
} FileKind;

static const FileKind kinds[] = {
    {".kicad_sch", "kicad_sch", "schematic", cp_adapter_schematic_format, true},
    /* KiCad gives one format to boards and footprints. */
    {".kicad_pcb", "kicad_pcb", "board", cp_adapter_footprint_format, true},
    {".kicad_sym", "kicad_symbol_lib", "symbol_library", cp_adapter_symbol_format,
     false},
    {".kicad_mod", "footprint", "footprint", cp_adapter_footprint_format, false}};

typedef struct {
    unsigned format;
    char version[CP_VERSION_CAP];
    char uuid[CP_UUID_CAP];
} Header;

/* The first lists of a file */

static size_t skip_blank(const char *text, size_t at)
{
    while (text[at] == ' ' || text[at] == '\t' || text[at] == '\r'
           || text[at] == '\n') {
        at++;
    }
    return at;
}

/* Read one word or one text in quotes. A longer value is cut, because it is
 * then none of the values that this file compares. */
static bool read_value(const char *text, size_t *at, char *out, size_t cap)
{
    size_t used = 0U;
    size_t i = skip_blank(text, *at);
    const bool quoted = (bool)(text[i] == '"');
    i += quoted ? 1U : 0U;
    const size_t first = i;
    while (text[i] != '\0'
           && (quoted ? text[i] != '"'
                      : (text[i] != '(' && text[i] != ')' && text[i] != ' '
                         && text[i] != '\t' && text[i] != '\r'
                         && text[i] != '\n'))) {
        if (used + 1U < cap) {
            out[used] = text[i];
            used++;
        }
        i++;
    }
    out[used] = '\0';
    const bool good = (bool)(quoted ? text[i] == '"' : i > first);
    *at = i + (quoted && good ? 1U : 0U);
    return good;
}

static bool read_open(const char *text, size_t *at)
{
    *at = skip_blank(text, *at);
    if (text[*at] != '(') {
        return false;
    }
    (*at)++;
    return true;
}

/* 0 for text that is not a format number such as 20260101. */
static unsigned read_format(const char *text)
{
    unsigned value = 0U;
    size_t i = 0U;
    while (i < (size_t)FORMAT_DIGITS && text[i] >= '0' && text[i] <= '9') {
        value = value * 10U + (unsigned)(text[i] - '0');
        i++;
    }
    return i == (size_t)FORMAT_DIGITS && text[i] == '\0' ? value : 0U;
}

static void parse_header(const char *text, const char *root, Header *header) // NOLINT(bugprone-easily-swappable-parameters)
{
    char name[32];
    char value[CP_UUID_CAP];
    size_t at = 0U;
    bool good = (bool)(read_open(text, &at)
                       && read_value(text, &at, name, sizeof name)
                       && cp_text_is(name, root));
    /* The name of a footprint is before its format. */
    if (good && text[skip_blank(text, at)] != '(') {
        good = read_value(text, &at, value, sizeof value);
    }
    for (int i = 0; i < (int)HEAD_LISTS && good; ++i) {
        good = (bool)(read_open(text, &at)
                      && read_value(text, &at, name, sizeof name)
                      && read_value(text, &at, value, sizeof value));
        at = skip_blank(text, at);
        good = (bool)(good && text[at] == ')');
        if (!good) {
            break;
        }
        at++;
        if (cp_text_is(name, "version")) {
            header->format = read_format(value);
        } else if (cp_text_is(name, "generator_version")) {
            (void)cp_copy(header->version, sizeof header->version, value);
        } else if (cp_text_is(name, "uuid")) {
            (void)cp_copy(header->uuid, sizeof header->uuid, value);
        }
    }
    if (!cp_printable(header->version)) {
        header->version[0] = '\0';
    }
}

/* A file that is not readable has no header. The other steps refuse it. */
static void read_header(const char *directory, const char *name, // NOLINT(bugprone-easily-swappable-parameters)
                        const FileKind *kind, Header *header)
{
    char path[CP_PATH_CAP];
    char text[HEAD_BYTES + 1];
    size_t length = 0U;
    CpPlatformFile file = {-1, NULL, false, {0}};
    cp_zero_bytes(header, sizeof *header);
    if (!cp_path_join(path, directory, name)
        || cp_platform_file_open(&file, directory, path) != CP_FILE_OK) {
        return;
    }
    const CpFileResult read = cp_platform_file_read(&file, text,
                                                    (size_t)HEAD_BYTES, &length);
    if (!cp_platform_file_close(&file) || read != CP_FILE_OK
        || length > (size_t)HEAD_BYTES) {
        return;
    }
    text[length] = '\0';
    parse_header(text, kind->root, header);
}

/* The newer files of a project */

static const FileKind *find_kind(const char *name)
{
    size_t length = 0U;
    while (name[length] != '\0') {
        length++;
    }
    for (size_t i = 0U; i < sizeof kinds / sizeof kinds[0]; ++i) {
        /* Each suffix has the same length. */
        const size_t tail = sizeof ".kicad_sch" - 1U;
        if (length > tail && cp_text_is(&name[length - tail], kinds[i].suffix)) {
            return &kinds[i];
        }
    }
    return NULL;
}

unsigned cp_upgrade_format(const char *directory, const char *name) // NOLINT(bugprone-easily-swappable-parameters)
{
    Header header;
    const FileKind *kind = find_kind(name);
    if (kind == NULL) {
        return 0U;
    }
    read_header(directory, name, kind, &header);
    return header.format;
}

/* True when a schematic or a board has a newer format. A library file alone
 * can be one that the project does not use. */
static bool scan(const char *directory, const CpProjectFiles *files,
                 CpUpgradeNewer *newer)
{
    bool design = false;
    Header header;
    cp_zero_bytes(newer, sizeof *newer);
    for (size_t i = 0U; i < files->count; ++i) {
        const FileKind *kind = find_kind(files->names[i]);
        if (kind == NULL) {
            continue;
        }
        read_header(directory, files->names[i], kind, &header);
        const unsigned supported = kind->supported();
        if (header.format <= supported) {
            continue;
        }
        design = (bool)(design || kind->design);
        newer->board = (bool)(newer->board || cp_text_is(kind->kind, "board"));
        if (newer->total < (size_t)CP_UPGRADE_NEWER_SHOWN) {
            CpUpgradeNewerFile *file = &newer->files[newer->total];
            (void)cp_copy(file->name, sizeof file->name, files->names[i]);
            (void)cp_copy(file->version, sizeof file->version, header.version);
            file->kind = kind->kind;
            file->format = header.format;
            file->supported = supported;
        }
        newer->total++;
        if (cp_adapter_version_compare(header.version, newer->version) > 0) {
            (void)cp_copy(newer->version, sizeof newer->version,
                          header.version);
        }
    }
    return design;
}

static void add_newer_name(const CpUpgradeNewer *newer, CpText *out)
{
    if (newer->version[0] == '\0') {
        cp_text_add(out, "A newer KiCad");
    } else {
        cp_text_add(out, "KiCad ");
        cp_text_add(out, newer->version);
    }
}

static void add_files(const CpUpgradeNewer *newer, CpText *out)
{
    add_newer_name(newer, out);
    cp_text_add(out, " saved ");
    if (newer->total != 1U) {
        cp_text_uint(out, (unsigned long long)newer->total);
        cp_text_add(out, " files of this project, for example ");
    }
    cp_text_add(out, newer->files[0].name);
    cp_text_add(out, ". This Copperline release supports files up to KiCad ");
    cp_text_add(out, cp_adapter_tested_version());
    cp_text_char(out, '.');
}

static bool refuse_newer(CpUpgrade *u, const char *reason, const char *recovery) // NOLINT(bugprone-easily-swappable-parameters)
{
    char message[CP_ERROR_CAP];
    CpText text;
    cp_text_init(&text, message, sizeof message);
    add_files(&u->newer, &text);
    return cp_upgrade_refuse(u, CP_STATUS_SCOPE, reason,
        text.failed ? "A newer KiCad saved files of this project." : message,
        recovery);
}

bool cp_upgrade_check_newer(CpUpgrade *u)
{
    if (!scan(u->directory, &u->files, &u->newer)) {
        return true;
    }
    (void)cp_copy(u->state, sizeof u->state, "newer_project");
    return refuse_newer(u, "saved_by_newer_kicad",
        "Nothing was changed. Keep the new files and wait for a Copperline release that supports this KiCad, or go back to the last good revision with --back. 'choices' in the report has both.");
}

/* The way back to a revision that the person gives */

static bool same_project(CpUpgrade *u, const char *project, const char *name) // NOLINT(bugprone-easily-swappable-parameters)
{
    char sheet[CP_NAME_CAP + 16];
    Header left;
    Header right;
    const bool named = (bool)(cp_copy(sheet, sizeof sheet, u->project)
                              && cp_append(sheet, sizeof sheet, ".kicad_sch"));
    read_header(project, sheet, &kinds[0], &left);
    read_header(u->directory, sheet, &kinds[0], &right);
    return (bool)((named && cp_text_is(name, u->project)
                   && left.uuid[0] != '\0' && cp_text_is(left.uuid, right.uuid))
        || cp_upgrade_refuse(u, CP_STATUS_INPUT, "other_project",
            "The directory of --from is not a revision of this project: the name of the project or the UUID of its first sheet is different.",
            "Give the directory of an earlier revision of the same project."));
}

/* u->directory is the revision during this step. */
static bool open_revision(CpUpgrade *u, const char *project, const char *name) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (cp_platform_paths_equal(u->directory, project)) {
        return cp_upgrade_refuse(u, CP_STATUS_INPUT, "same_directory",
            "The directory of --from is the project itself.",
            "Get the last good revision in its own directory, for example from Git or from a backup of KiCad, and give that directory.");
    }
    if (!same_project(u, project, name)
        || !cp_project_files_read(u->directory, &u->files, &u->error)
        || !cp_upgrade_check_lock(u, &u->files) || !cp_upgrade_is_settled(u)) {
        return false;
    }
    if (scan(u->directory, &u->files, &u->newer)) {
        return refuse_newer(u, "newer_revision",
            "The directory of --from also has files of the newer KiCad. Give an earlier revision.");
    }
    (void)cp_copy(u->record.source_digest, sizeof u->record.source_digest,
                  u->files.digest);
    return (bool)(cp_copy(u->output, sizeof u->output, u->directory)
                  && cp_upgrade_open_kept(u));
}

bool cp_upgrade_return(CpUpgrade *u)
{
    char project[CP_PATH_CAP];
    char name[CP_NAME_CAP];
    if (!cp_project_files_read(u->directory, &u->staged, &u->error)) {
        return false;
    }
    if (!scan(u->directory, &u->staged, &u->newer)) {
        return cp_upgrade_refuse(u, CP_STATUS_INPUT, "not_newer",
            "No newer KiCad saved this project, so --from has no use here.",
            "Use --back without --from for a copy of 'copperline upgrade --adopt', and 'copperline tx' to undo a change of Copperline.");
    }
    /* A second scan reads the revision. The report shows the project. */
    static CpUpgradeNewer kept; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    kept = u->newer;
    (void)cp_copy(project, sizeof project, u->directory);
    (void)cp_copy(name, sizeof name, u->project);
    cp_zero_bytes(&u->source_tool, sizeof u->source_tool);
    const bool good = (bool)(cp_upgrade_locate(u, u->request->from)
                             && open_revision(u, project, name));
    u->newer = kept;
    (void)cp_copy(u->directory, sizeof u->directory, project);
    (void)cp_copy(u->project, sizeof u->project, name);
    return good;
}

/* Report */

/* A copy of an upgrade knows its original. */
static bool has_original(const CpUpgrade *u)
{
    char path[CP_PATH_CAP];
    return (bool)(cp_path_join(path, u->directory, CP_UPGRADE_RECORD)
                  && cp_platform_entry_kind(path) == CP_ENTRY_FILE);
}

void cp_upgrade_newer_summary(const CpUpgrade *u, CpText *out)
{
    add_files(&u->newer, out);
    cp_text_add(out, " Copperline changed nothing. There are two choices. Keep the new files: use them with ");
    if (u->newer.version[0] == '\0') {
        cp_text_add(out, "the newer KiCad");
    } else {
        add_newer_name(&u->newer, out);
    }
    cp_text_add(out, " until a Copperline release supports it, and then run this command again for the checks. Or go back to the last good revision with the command in 'back'. The new files stay in both cases.");
}

void cp_upgrade_newer_command(const CpUpgrade *u, CpText *out)
{
    cp_text_add(out, "copperline upgrade");
    cp_command_argument(out, u->request->project);
    cp_text_add(out, has_original(u)
        ? " --back" : " --back --from <directory of the last good revision>");
}

static void write_file(CpJsonWriter *w, const CpUpgradeNewerFile *file)
{
    cp_json_write_object(w, NULL);
    cp_json_write_text(w, "file", file->name);
    cp_json_write_text(w, "kind", file->kind);
    cp_json_write_uint(w, "format", file->format);
    cp_json_write_uint(w, "supported_format", file->supported);
    cp_json_write_optional(w, "kicad", file->version);
    cp_json_write_end(w);
}

static void write_source(CpJsonWriter *w, const char *kind, const char *path, // NOLINT(bugprone-easily-swappable-parameters)
                         const char *message)
{
    cp_json_write_object(w, NULL);
    cp_json_write_text(w, "kind", kind);
    cp_json_write_text(w, "path", path);
    cp_json_write_text(w, "message", message);
    cp_json_write_end(w);
}

/* The repository can be in a directory above the project. */
static bool find_git(const CpUpgrade *u, char path[CP_PATH_CAP])
{
    char directory[CP_PATH_CAP];
    char parent[CP_PATH_CAP];
    bool more = cp_copy(directory, sizeof directory, u->directory);
    for (int i = 0; i < (int)MAX_PARENTS && more; ++i) {
        if (cp_path_join(path, directory, ".git")
            && cp_platform_entry_kind(path) != CP_ENTRY_NONE) {
            return true;
        }
        more = (bool)(cp_path_dirname(parent, directory)
                      && !cp_text_is(parent, directory)
                      && cp_copy(directory, sizeof directory, parent));
    }
    return false;
}

/* Places that can have an earlier revision. Copperline does not read them. */
static void write_sources(CpJsonWriter *w, const CpUpgrade *u)
{
    char path[CP_PATH_CAP];
    char name[CP_NAME_CAP + 16];
    cp_json_write_array(w, "earlier_revisions");
    if (has_original(u)) {
        write_source(w, "upgrade_original", CP_UPGRADE_RECORD,
            "This project is a copy of an upgrade. --back opens its original.");
    }
    if (find_git(u, path)) {
        write_source(w, "git", path,
            "Get the last good commit in a new directory, for example with 'git worktree add'.");
    }
    if (cp_copy(name, sizeof name, u->project)
        && cp_append(name, sizeof name, "-backups")
        && cp_path_join(path, u->directory, name)
        && cp_platform_entry_kind(path) == CP_ENTRY_DIR) {
        write_source(w, "kicad_backup", path,
            "Unpack the last archive from before the newer KiCad in a new directory.");
    }
    if (cp_path_join(path, u->directory, ".history")
        && cp_platform_entry_kind(path) == CP_ENTRY_DIR) {
        write_source(w, "kicad_history", path,
            "KiCad can restore an earlier state from its local history. Do this on a copy of the project.");
    }
    cp_json_write_end(w);
}

static void write_choice(CpJsonWriter *w, const char *name, bool available,
                         const char *message, const char *command) // NOLINT(bugprone-easily-swappable-parameters)
{
    cp_json_write_object(w, NULL);
    cp_json_write_text(w, "choice", name);
    cp_json_write_bool(w, "available", available);
    cp_json_write_text(w, "message", message);
    cp_json_write_optional(w, "command", command);
    cp_json_write_end(w);
}

void cp_upgrade_newer_write(const CpUpgrade *u, CpJsonWriter *w)
{
    const CpUpgradeNewer *newer = &u->newer;
    if (newer->total == 0U) {
        return;
    }
    cp_json_write_object(w, "saved_by_newer_kicad");
    cp_json_write_optional(w, "kicad", newer->version);
    cp_json_write_text(w, "supported_kicad", cp_adapter_tested_version());
    cp_json_write_uint(w, "total", newer->total);
    cp_json_write_array(w, "files");
    for (size_t i = 0U; i < newer->total
         && i < (size_t)CP_UPGRADE_NEWER_SHOWN; ++i) {
        write_file(w, &newer->files[i]);
    }
    cp_json_write_end(w);
    if (cp_text_is(u->state, "newer_project")) {
        cp_json_write_text(w, "still_works", newer->board
            ? "'copperline inspect <board.kicad_pcb>' tells if this release can read and copy the board. No command can edit, check or calculate the newer files."
            : "No command can read, edit or check the newer files.");
        cp_json_write_array(w, "choices");
        write_choice(w, "keep_new_files", false,
            "Not possible yet: this Copperline release cannot check these files. Keep the project as it is. A release that supports this KiCad does the same checks as an upgrade.",
            "");
        write_choice(w, "last_good_revision", true,
            "Copperline examines the last good revision and opens it with its own KiCad. It changes neither directory. Work that was done in the newer KiCad is only in the new files.",
            u->back);
        cp_json_write_end(w);
        write_sources(w, u);
    }
    cp_json_write_end(w);
}
