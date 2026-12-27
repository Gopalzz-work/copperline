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
    /* The first word of the same file from a newer KiCad, or NULL. */
    const char *new_root;
    const char *kind;
    /* Copperline works with this format and refuses each newer one. */
    unsigned (*supported)(void);
} FileKind;

static const FileKind kinds[] = {
    {".kicad_sch", "kicad_sch", NULL, "schematic", cp_adapter_schematic_format},
    /* The supported KiCad gives one format to boards and footprints. */
    {".kicad_pcb", "kicad_pcb", NULL, "board", cp_adapter_footprint_format},
    {".kicad_sym", "kicad_symbol_lib", NULL, "symbol_library", cp_adapter_symbol_format},
    {".kicad_mod", "footprint", "kicad_footprint_lib", "footprint",
     cp_adapter_footprint_format}};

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

/* KiCad keeps the comment lines at the start of a file. */
static size_t skip_comments(const char *text)
{
    size_t at = skip_blank(text, 0U);
    while (text[at] == '#') {
        while (text[at] != '\0' && text[at] != '\n') {
            at++;
        }
        at = skip_blank(text, at);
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
        if (quoted && text[i] == '\\' && text[i + 1U] != '\0') {
            i++;
        }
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

static void parse_header(const char *text, const FileKind *kind, Header *header)
{
    char name[32];
    char value[CP_UUID_CAP];
    size_t at = skip_comments(text);
    bool good = (bool)(read_open(text, &at)
                       && read_value(text, &at, name, sizeof name)
                       && (cp_text_is(name, kind->root)
                           || (kind->new_root != NULL
                               && cp_text_is(name, kind->new_root))));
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
    parse_header(text, kind, header);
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

static void add_file(CpUpgradeNewer *newer, const char *name, // NOLINT(bugprone-easily-swappable-parameters)
                     const FileKind *kind, const Header *header)
{
    if (newer->total < (size_t)CP_UPGRADE_NEWER_SHOWN) {
        CpUpgradeNewerFile *file = &newer->files[newer->total];
        (void)cp_copy(file->name, sizeof file->name, name);
        (void)cp_copy(file->version, sizeof file->version, header->version);
        file->kind = kind->kind;
        file->format = header->format;
        file->supported = kind->supported();
    }
    /* The text names the newest KiCad and one file that it saved. */
    if (newer->total == 0U
        || cp_adapter_version_compare(header->version, newer->version) > 0) {
        (void)cp_copy(newer->version, sizeof newer->version, header->version);
        (void)cp_copy(newer->example, sizeof newer->example, name);
    }
    newer->sheets += cp_text_is(kind->kind, "schematic") ? 1U : 0U;
    newer->boards += cp_text_is(kind->kind, "board") ? 1U : 0U;
    newer->total++;
    newer->libraries = newer->total - newer->sheets - newer->boards;
}

/* List each file of the project in u->directory with a newer format. */
static void scan(CpUpgrade *u, const CpProjectFiles *files)
{
    char board[CP_NAME_CAP + 16];
    CpUpgradeNewer *newer = &u->newer;
    Header header;
    cp_zero_bytes(newer, sizeof *newer);
    const bool named = (bool)(cp_copy(board, sizeof board, u->project)
                              && cp_append(board, sizeof board, ".kicad_pcb"));
    for (size_t i = 0U; i < files->count; ++i) {
        const FileKind *kind = find_kind(files->names[i]);
        if (kind == NULL) {
            continue;
        }
        read_header(u->directory, files->names[i], kind, &header);
        if (header.format > kind->supported()) {
            add_file(newer, files->names[i], kind, &header);
            newer->own_board = (bool)(newer->own_board
                || (named && cp_text_is(files->names[i], board)));
        }
    }
}

/* True when a sheet of the design or the board of the project is newer. Each
 * other newer file can be one that the project does not use. path is the project in u->directory. */
static bool is_newer(CpUpgrade *u, const char *path, const CpProjectFiles *files)
{
    /* Too large for the stack. The engine has one thread. */
    static CpError error; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    scan(u, files);
    if (u->newer.own_board || u->newer.sheets == 0U) {
        return u->newer.own_board;
    }
    cp_error_clear(&error);
    cp_context_init(u->context);
    return (bool)(!cp_project_open_files(u->context, path,
                                         CP_SHEET_FORMATS_UPGRADE, &error)
                  && cp_text_is(error.reason, "unsupported_format"));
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
    cp_text_add(out, newer->example);
    if (newer->total > 1U) {
        cp_text_add(out, ", and ");
        cp_text_uint(out, (unsigned long long)newer->total);
        cp_text_add(out, " files of this project have a newer format");
    }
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

/* A copy of an upgrade knows its original. */
static bool has_record(const CpUpgrade *u)
{
    char path[CP_PATH_CAP];
    return (bool)(cp_path_join(path, u->directory, CP_UPGRADE_RECORD)
                  && cp_platform_entry_kind(path) == CP_ENTRY_FILE);
}

bool cp_upgrade_check_board(CpUpgrade *u)
{
    scan(u, &u->files);
    if (u->newer.own_board) {
        return refuse_newer(u, "saved_by_newer_kicad", "Run the command again.");
    }
    /* The report does not name a file that the project does not use. */
    cp_zero_bytes(&u->newer, sizeof u->newer);
    return true;
}

/* The upgrade names the first board that it cannot take. */
static bool refused_newer_board(const CpUpgrade *u)
{
    for (size_t i = 0U; i < u->files.count; ++i) {
        const FileKind *kind = find_kind(u->files.names[i]);
        if (kind == NULL || !cp_text_is(kind->kind, "board")) {
            continue;
        }
        const unsigned format = cp_upgrade_format(u->directory, u->files.names[i]);
        if (u->conversion || format != kind->supported()) {
            return (bool)(format > kind->supported());
        }
    }
    return false;
}

/* An upgrade copies the project with all its boards and libraries, so a newer
 * one stops it, also when the design does not use it. The first word of a newer
 * footprint can be new, and it is then a malformed library for the copy. The
 * error of a library has no name, so a newer library comes before other ones. */
static bool stopped_by_other(const CpUpgrade *u, bool board, bool library)
{
    return (bool)((board && refused_newer_board(u))
                  || (library && u->newer.libraries > 0U));
}

bool cp_upgrade_explain_newer(CpUpgrade *u)
{
    static CpError ignored; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    static CpError earlier; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    const bool board = cp_text_is(u->error.reason, "board_incompatible");
    const bool malformed = cp_text_is(u->error.reason, "malformed_library");
    const bool library = (bool)(malformed
        || cp_text_is(u->error.reason, "unsupported_format"));
    cp_error_clear(&ignored);
    if ((u->error.status != CP_STATUS_SCOPE && u->error.status != CP_STATUS_ENV
         && !malformed)
        || !cp_project_files_read(u->directory, &u->files, &ignored)) {
        return false;
    }
    const bool design = is_newer(u, u->request->project, &u->files);
    if (!design && !stopped_by_other(u, board, library)) {
        cp_zero_bytes(&u->newer, sizeof u->newer);
        return false;
    }
    earlier = u->error;
    cp_error_clear(&u->error);
    u->source_index = u->recorded.present
        ? cp_upgrade_find_tool(u, &u->source_tool) : u->tools.candidate_count;
    u->newer.copy = has_record(u);
    u->newer.original = (bool)(u->newer.copy && cp_upgrade_original_ready(u));
    (void)cp_copy(u->state, sizeof u->state, "newer_project");
    (void)refuse_newer(u, "saved_by_newer_kicad", !design
        ? "Nothing was changed. The sheets of the design are not newer. If the design does not use the newer files, remove them from a copy of the project and upgrade that copy. 'choices' in the report has the other ways."
        : "Nothing was changed. Keep the new files and wait for a Copperline release that supports this KiCad, or go back to the last good revision with --back --from. 'choices' in the report has both.");
    /* The preview can stay after the first error. */
    cp_error_keep_directories(&u->error, earlier.recovery);
    return false;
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
    /* A KiCad reads the libraries of the project only when it needs them, so
     * the next step can miss a newer one. */
    if (is_newer(u, u->request->from, &u->files) || u->newer.libraries > 0U) {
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
    /* The way back changes nothing, so each newer file permits it. */
    scan(u, &u->staged);
    if (u->newer.total == 0U) {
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
    if (u->newer.original) {
        cp_text_add(out, " This project is a copy of an upgrade. Its original has none of the work since that upgrade, so use it only if there is no later revision.");
    }
}

void cp_upgrade_newer_command(const CpUpgrade *u, CpText *out)
{
    cp_text_add(out, "copperline upgrade");
    cp_command_argument(out, u->request->project);
    cp_text_add(out, " --back --from <directory of the last good revision>");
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

/* The third choice of a copy that --adopt made. */
static void write_original(CpJsonWriter *w, const CpUpgrade *u)
{
    char command[CP_UPGRADE_COMMAND_CAP];
    CpText text;
    if (!u->newer.copy) {
        return;
    }
    cp_text_init(&text, command, sizeof command);
    cp_text_add(&text, "copperline upgrade");
    cp_command_argument(&text, u->request->project);
    cp_text_add(&text, " --back");
    write_choice(w, "upgrade_original", u->newer.original, u->newer.original
        ? "Open the project from before the upgrade. It has none of the work since that upgrade, also not the work from before the newer KiCad. Use a later revision if there is one."
        : "The original of the upgrade is not at its place, or it changed after the upgrade.",
        u->newer.original && !text.failed ? command : "");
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
        cp_json_write_text(w, "still_works", newer->boards > 0U
            ? "'copperline inspect <board.kicad_pcb>' tells if this release can read and copy the board. No command can edit, check or calculate the newer files."
            : "No command can read, edit or check the newer files.");
        cp_json_write_array(w, "choices");
        write_choice(w, "keep_new_files", false,
            "Not possible yet: this Copperline release cannot check these files. Keep the project as it is. A release that supports this KiCad does the same checks as an upgrade.",
            "");
        write_choice(w, "last_good_revision", true,
            "Copperline examines the last good revision and opens it with its own KiCad. It changes neither directory. Work that was done in the newer KiCad is only in the new files.",
            u->back);
        write_original(w, u);
        cp_json_write_end(w);
        write_sources(w, u);
    }
    cp_json_write_end(w);
}
