#include "project_files.h"
#include "platform/platform.h"
#include "text.h"

/* The directories that are still to be read. Too large for the stack. */
typedef struct {
    char dirs[CP_MAX_PROJECT_DIRS + 1][CP_SHEET_FILE_CAP];
    size_t count;
    unsigned long long bytes;
    unsigned long long board_bytes;
    char names[CP_MAX_SCAN_ENTRIES][CP_NAME_CAP];
} Walk;

static bool refuse(CpError *error, const char *reason, const char *message) // NOLINT(bugprone-easily-swappable-parameters)
{
    cp_error_set(error, CP_STATUS_INPUT, "invalid_input", reason, message,
        "Correct the project directory, and run the command again.");
    return false;
}

static size_t length_of(const char *text)
{
    size_t length = 0U;
    while (text[length] != '\0') {
        length++;
    }
    return length;
}

static bool ends_with(const char *text, const char *suffix) // NOLINT(bugprone-easily-swappable-parameters)
{
    const size_t length = length_of(text);
    const size_t tail = length_of(suffix);
    return (bool)(length >= tail && cp_text_is(&text[length - tail], suffix));
}

static const char *base_of(const char *name)
{
    size_t start = 0U;
    for (size_t i = 0U; name[i] != '\0'; ++i) {
        start = name[i] == '/' ? i + 1U : start;
    }
    return &name[start];
}

bool cp_project_file_is_lock(const char *name)
{
    return (bool)(name != NULL && base_of(name)[0] == '~'
                  && ends_with(name, ".lck"));
}

/* KiCad keeps its backups as "<project>-backups/<name>.zip". Each other file
 * there can be a part of the design. */
static bool is_backup(const char *name)
{
    static const char tail[] = "-backups";
    const size_t length = sizeof tail - 1U;
    const size_t end = (size_t)(base_of(name) - name);
    bool good = (bool)(end > length + 1U && ends_with(name, ".zip"));
    for (size_t i = 0U; i < length && good; ++i) {
        good = (bool)(name[end - 1U - length + i] == tail[i]);
    }
    for (size_t i = 0U; i + 1U < end && good; ++i) {
        good = (bool)(name[i] != '/');
    }
    return good;
}

bool cp_project_entry_is_history(const char *name)
{
    return (bool)(name != NULL && (cp_text_is(name, ".history")
                                   || cp_text_is(name, ".git")));
}

bool cp_project_file_is_local(const char *name)
{
    return (bool)(name != NULL
                  && (cp_project_file_is_lock(name)
                      || is_backup(name) || ends_with(name, ".kicad_prl")
                      || cp_text_is(base_of(name), "fp-info-cache")));
}

/* The records of Copperline in a project. KiCad never reads one of them. This is the
 * only list. A new record must be in it, and unit_versions_records finds a new file
 * name in the sources. A pattern has "*" only at the start of a part between two
 * "/": it is one or more characters but not "/". "#" is one digit. A record beside a
 * board can be in each directory, and the others are in that of the project. */
typedef struct {
    const char *pattern;
    bool any_directory;
} Record;

static const Record unread_records[] = {
    {"copperline-schematic.json", false},
    {"copperline-pins.json", false},
    {"copperline-toolchain.json", false},
    {"copperline-upgrade.json", false},
    {"copperline-constraints.json", false},
    {"copperline-review/*.svg", false},
    /* The obligations of a board, their profile, and the requests for a decision.
     * A stopped command leaves the last one of a pair. */
    {"*.obligations.jsonl", true},
    {"*.layout-profile.json", true},
    /* The tracks and vias that the local router made. */
    {"*.routes.json", true},
    {"*.requests/####.json", true},
    {"*.requests/####.new", true},
    /* A review and the history of its decisions, with their signatures. */
    {"*.review.json", true},
    {"*.decisions/####.json", true},
    {"*.decisions/####.json.sig", true},
    {"*.decisions/####.new-#", true},
    /* A stopped copy of a board. */
    {"*.copperline-stage/copy", true}
};

static size_t part_length(const char *text)
{
    size_t length = 0U;
    while (text[length] != '\0' && text[length] != '/') {
        length++;
    }
    return length;
}

/* Compare one part of a name with one part of a pattern. */
static bool same_part(const char *name, size_t length, const char *pattern,
                      size_t wanted)
{
    const bool open = (bool)(pattern[0] == '*');
    const size_t tail = open ? wanted - 1U : wanted;
    if (open ? length <= tail : length != tail) {
        return false;
    }
    for (size_t i = 0U; i < tail; ++i) {
        const char has = name[length - tail + i];
        const char want = pattern[wanted - tail + i];
        if (want == '#' ? has < '0' || has > '9' : has != want) {
            return false;
        }
    }
    return true;
}

static bool matches(const char *name, const char *pattern)
{
    size_t n = 0U;
    size_t p = 0U;
    for (;;) {
        const size_t length = part_length(&name[n]);
        const size_t wanted = part_length(&pattern[p]);
        if (!same_part(&name[n], length, &pattern[p], wanted)) {
            return false;
        }
        n += length;
        p += wanted;
        if (name[n] == '\0' || pattern[p] == '\0') {
            return (bool)(name[n] == pattern[p]);
        }
        n++;
        p++;
    }
}

static bool is_record(const char *name, const Record *record)
{
    bool found = matches(name, record->pattern);
    for (size_t i = 0U; name[i] != '\0' && !found && record->any_directory; ++i) {
        found = (bool)(name[i] == '/' && matches(&name[i + 1U], record->pattern));
    }
    return found;
}

bool cp_project_file_is_unread(const char *name)
{
    if (name == NULL) {
        return false;
    }
    for (size_t i = 0U; i < sizeof unread_records / sizeof unread_records[0]; ++i) {
        if (is_record(name, &unread_records[i])) {
            return true;
        }
    }
    return cp_project_file_is_local(name);
}

static bool is_board(const char *name)
{
    return ends_with(name, ".kicad_pcb");
}

size_t cp_project_file_limit(const char *name)
{
    return name != NULL && is_board(name) ? (size_t)CP_MAX_TREE_BOARD_BYTES
                                          : (size_t)CP_MAX_TREE_FILE_BYTES;
}

bool cp_project_file_hash(const char *root, const char *path,
                          char out[CP_SHA256_CAP])
{
    /* Too large for the stack. The engine has one thread. */
    static char chunk[16384];
    CpPlatformFile file = {-1, NULL, false, {0}};
    CpSha256 hash;
    bool complete = false;
    if (root == NULL || path == NULL || out == NULL
        || cp_platform_file_open(&file, root, path) != CP_FILE_OK) {
        return false;
    }
    const size_t steps = cp_project_file_limit(path) / sizeof chunk + 2U;
    cp_sha256_init(&hash);
    for (size_t i = 0U; i < steps && !complete; ++i) {
        size_t got = 0U;
        if (cp_platform_file_read(&file, chunk, sizeof chunk, &got)
            != CP_FILE_OK) {
            break;
        }
        complete = (bool)(got == 0U);
        cp_sha256_update(&hash, chunk, got);
    }
    const bool closed = cp_platform_file_close(&file);
    if (complete && closed) {
        cp_sha256_final(&hash, out);
    }
    return (bool)(complete && closed);
}

static bool join(char out[CP_SHEET_FILE_CAP], const char *dir, // NOLINT(bugprone-easily-swappable-parameters)
                 const char *name)
{
    CpText text;
    cp_text_init(&text, out, CP_SHEET_FILE_CAP);
    cp_text_add(&text, dir);
    cp_text_add(&text, dir[0] == '\0' ? "" : "/");
    cp_text_add(&text, name);
    return (bool)!text.failed;
}

static bool add_directory(Walk *walk, const char *name, CpError *error)
{
    size_t depth = 1U;
    for (size_t i = 0U; name[i] != '\0'; ++i) {
        depth += name[i] == '/' ? 1U : 0U;
    }
    if (depth > (size_t)CP_MAX_TREE_DEPTH
        || walk->count > (size_t)CP_MAX_PROJECT_DIRS
        || !cp_copy(walk->dirs[walk->count], sizeof walk->dirs[0], name)) {
        return refuse(error, "limit_exceeded",
            "The project directory has too many levels or directories.");
    }
    walk->count++;
    return true;
}

/* A board can be larger than the other files. */
static bool add_size(Walk *walk, bool board, unsigned long long size)
{
    if (board) {
        walk->board_bytes += size;
        return (bool)(walk->board_bytes <= (unsigned long long)CP_MAX_TREE_BOARD_BYTES);
    }
    walk->bytes += size;
    return (bool)(size <= (unsigned long long)CP_MAX_TREE_FILE_BYTES
                  && walk->bytes <= (unsigned long long)CP_MAX_TREE_TOTAL_BYTES);
}

static bool add_file(Walk *walk, CpProjectFiles *files, const char *root, // NOLINT(bugprone-easily-swappable-parameters)
                     const char *name, const char *path, CpError *error)
{
    unsigned long long size = 0ULL;
    if (cp_project_file_is_lock(name) && files->lock[0] == '\0') {
        (void)cp_copy(files->lock, sizeof files->lock, name);
    }
    if (cp_project_file_is_local(name)) {
        return true;
    }
    if (!cp_platform_file_size(path, &size)) {
        return refuse(error, "unreadable_project",
                      "A file of the project cannot be read.");
    }
    if (files->count >= (size_t)CP_MAX_TREE_FILES
        || !add_size(walk, is_board(name), size)
        || !cp_copy(files->names[files->count], sizeof files->names[0],
                    name)) {
        return refuse(error, "limit_exceeded",
            "The project has too many files or bytes.");
    }
    if (!cp_project_file_hash(root, path, files->hashes[files->count])) {
        return refuse(error, "unreadable_project",
                      "A file of the project cannot be read.");
    }
    files->board_present = (bool)(files->board_present
                                  || is_board(name));
    files->count++;
    return true;
}

static bool add_entry(Walk *walk, CpProjectFiles *files, const char *root, // NOLINT(bugprone-easily-swappable-parameters)
                      const char *dir, const char *entry, CpError *error)
{
    char name[CP_SHEET_FILE_CAP];
    char path[CP_PATH_CAP];
    if (!join(name, dir, entry) || !cp_path_join(path, root, name)) {
        return refuse(error, "limit_exceeded",
                      "A path of the project is too long.");
    }
    if (cp_project_entry_is_history(name)) {
        return true;
    }
    const CpEntryKind kind = cp_platform_entry_kind(path);
    if (kind == CP_ENTRY_LINK) {
        return refuse(error, "path_escape",
                      "An entry of the project is a link or reparse point.");
    }
    if (kind == CP_ENTRY_DIR) {
        return add_directory(walk, name, error);
    }
    return kind == CP_ENTRY_FILE
        ? add_file(walk, files, root, name, path, error)
        : refuse(error, "unreadable_project",
                 "An entry of the project is not a file or a directory.");
}

static bool read_directory(Walk *walk, CpProjectFiles *files, const char *root, // NOLINT(bugprone-easily-swappable-parameters)
                           const char *dir, CpError *error)
{
    char path[CP_PATH_CAP];
    size_t count = 0U;
    if (!(dir[0] == '\0' ? cp_copy(path, sizeof path, root)
                         : cp_path_join(path, root, dir))) {
        return refuse(error, "limit_exceeded",
                      "A path of the project is too long.");
    }
    const CpScanStatus status = cp_platform_list_names(path, walk->names,
        (size_t)CP_MAX_SCAN_ENTRIES, &count);
    if (status != CP_SCAN_OK) {
        return refuse(error, status == CP_SCAN_TRUNCATED ? "limit_exceeded"
                                                         : "unreadable_project",
            "A directory of the project cannot be read, or it has too many entries.");
    }
    for (size_t i = 0U; i < count; ++i) {
        if (!add_entry(walk, files, root, dir, walk->names[i], error)) {
            return false;
        }
    }
    return true;
}

static void swap_text(char *left, char *right, size_t cap)
{
    for (size_t i = 0U; i < cap; ++i) {
        const char keep = left[i];
        left[i] = right[i];
        right[i] = keep;
    }
}

static void sort_files(CpProjectFiles *files)
{
    for (size_t i = 1U; i < files->count; ++i) {
        for (size_t k = i; k > 0U
             && cp_string_compare(files->names[k - 1U], files->names[k]) > 0;
             --k) {
            swap_text(files->names[k - 1U], files->names[k],
                      sizeof files->names[0]);
            swap_text(files->hashes[k - 1U], files->hashes[k],
                      sizeof files->hashes[0]);
        }
    }
}

static int lower(char c)
{
    return c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c;
}

/* A file system can ignore the case of letters. */
static bool same_file(const char *left, const char *right)
{
    size_t i = 0U;
    while (left[i] != '\0' && lower(left[i]) == lower(right[i])) {
        i++;
    }
    return (bool)(lower(left[i]) == lower(right[i]));
}

bool cp_project_files_have_sheets(const CpProjectFiles *files,
                                  const CpContext *context, CpError *error)
{
    for (size_t i = 0U; i < context->sheet_count; ++i) {
        size_t k = 0U;
        while (k < files->count
               && !same_file(files->names[k], context->sheets[i].file)) {
            k++;
        }
        if (k == files->count) {
            return refuse(error, "unsupported_sheet_name",
                "A sheet of the project has the name of a local file of the KiCad window, so its content cannot be checked.");
        }
    }
    return true;
}

static void make_digest(CpProjectFiles *files)
{
    CpSha256 hash;
    cp_sha256_init(&hash);
    for (size_t i = 0U; i < files->count; ++i) {
        cp_sha256_line(&hash, files->hashes[i]);
        cp_sha256_line(&hash, files->names[i]);
    }
    cp_sha256_final(&hash, files->digest);
}

bool cp_project_files_read(const char *directory, CpProjectFiles *files,
                           CpError *error)
{
    static Walk walk; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    if (directory == NULL || files == NULL || error == NULL) {
        return false;
    }
    cp_zero_bytes(files, sizeof *files);
    walk.count = 1U;
    walk.bytes = 0ULL;
    walk.board_bytes = 0ULL;
    walk.dirs[0][0] = '\0';
    for (size_t i = 0U; i < walk.count; ++i) {
        if (!read_directory(&walk, files, directory, walk.dirs[i], error)) {
            return false;
        }
    }
    sort_files(files);
    make_digest(files);
    return true;
}

size_t cp_project_files_find(const CpProjectFiles *files, const char *name)
{
    size_t i = 0U;
    while (i < files->count && !cp_text_is(files->names[i], name)) {
        i++;
    }
    return i;
}
