#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef COPPERLINE_TEST_WINDOWS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winioctl.h>
#else
#include <signal.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif
#include "../src/cp_limits.h"
#include "../src/platform/platform.h"
#include "../src/status.h"
#include "../src/text.h"

static bool marker_present(const char *directory, const char *name)
{
    char path[CP_PATH_CAP];
    if (!cp_path_join(path, directory, name)) {
        return false;
    }
    return cp_platform_path_kind(path) == CP_FS_FILE;
}

static bool read_line(const char *path, char out[CP_NAME_CAP])
{
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        return false;
    }
    char *got = fgets(out, (int)CP_NAME_CAP, file);
    bool ok = got != NULL;
    if (fclose(file) != 0) {
        ok = false;
    }
    out[CP_NAME_CAP - 1U] = '\0';
    return ok;
}

static bool sidecar_line(const char *directory, const char *name,
                         char out[CP_NAME_CAP])
{
    char path[CP_PATH_CAP];
    if (!cp_path_join(path, directory, name)) {
        return false;
    }
    return read_line(path, out);
}

static int print_line(const char *text)
{
    if (fputs(text, stdout) == EOF) {
        return 1;
    }
    if (fputc('\n', stdout) == EOF) {
        return 1;
    }
    return 0;
}

static int print_oversize(void)
{
    for (unsigned i = 0U; i < 400U; ++i) {
        if (fputc('A', stdout) == EOF) {
            return 1;
        }
    }
    return fputc('\n', stdout) == EOF ? 1 : 0;
}

static int record_flood(const char *path)
{
    FILE *log = fopen(path, "ab");
    if (log == NULL) {
        return 1;
    }
    bool ok = (bool)(fputc('x', log) != EOF && fputc('\n', log) != EOF);
    if (fclose(log) != 0) {
        ok = false;
    }
    return ok ? 0 : 1;
}

/* Do not end for this time. Each step of 10 ms writes a line to the file of
 * COPPERLINE_TEST_HANG_LOG. The number of lines shows how long this program lived.
 * A slow computer makes this number smaller, never larger. */
static void hang(unsigned milliseconds)
{
    char log_path[CP_PATH_CAP] = {0};
    const bool log_enabled = (bool)(cp_platform_env_get(
        "COPPERLINE_TEST_HANG_LOG", log_path, sizeof log_path) == CP_ENV_OK);
    for (unsigned i = 0U; i < milliseconds / 10U; ++i) {
        cp_platform_sleep_ms(10U);
        if (log_enabled && record_flood(log_path) != 0) {
            return;
        }
    }
}

static int print_flood(void)
{
    static const char chunk[] =
        "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA\n";
    char log_path[CP_PATH_CAP] = {0};
    bool log_enabled = (bool)(cp_platform_env_get("COPPERLINE_TEST_FLOOD_LOG",
        log_path, sizeof log_path) == CP_ENV_OK);
    for (unsigned i = 0U; i < 2000U; ++i) {
        if (fputs(chunk, stdout) == EOF || fflush(stdout) != 0) {
            return 1;
        }
        if (log_enabled && record_flood(log_path) != 0) {
            return 1;
        }
        cp_platform_sleep_ms(5U);
    }
    return 0;
}

static int warn_stderr(void)
{
    for (unsigned i = 0U; i < 400U; ++i) {
        if (fputc('W', stderr) == EOF) {
            return 1;
        }
    }
    if (fputs("\nwarning: stub diagnostic line\n", stderr) == EOF) {
        return 1;
    }
    return 0;
}

static bool basename_is_kicad(const char *argv0)
{
    char base[CP_NAME_CAP] = {0};
    return (bool)(cp_path_basename(base, argv0) == CP_PATH_NAME_OK
                  && (cp_text_is(base, "kicad-cli")
                      || cp_text_is(base, "kicad-cli.exe")));
}

static bool worker_path(char out[CP_PATH_CAP])
{
    out[0] = '\0';
    return (bool)(cp_platform_env_get("COPPERLINE_TEST_WORKER_PID", out,
                                      CP_PATH_CAP) == CP_ENV_OK);
}

static int write_pid_value(const char *path, unsigned long long value)
{
    char digits[32] = {0};
    CpText text;
    cp_text_init(&text, digits, sizeof digits);
    cp_text_uint(&text, value);
    if (text.failed) {
        return 1;
    }
    FILE *file = fopen(path, "wb");
    if (file == NULL) {
        return 1;
    }
    bool ok = (bool)(fputs(digits, file) != EOF && fputc('\n', file) != EOF);
    if (fclose(file) != 0) {
        ok = false;
    }
    return ok ? 0 : 1;
}

#ifndef COPPERLINE_TEST_WINDOWS
static int append_pid_value(const char *path, unsigned long long value)
{
    char digits[32] = {0};
    CpText text;
    cp_text_init(&text, digits, sizeof digits);
    cp_text_uint(&text, value);
    if (text.failed) {
        return 1;
    }
    FILE *file = fopen(path, "ab");
    if (file == NULL) {
        return 1;
    }
    bool ok = (bool)(fputs(digits, file) != EOF && fputc('\n', file) != EOF);
    if (fclose(file) != 0) {
        ok = false;
    }
    return ok ? 0 : 1;
}
#endif

#ifdef COPPERLINE_TEST_WINDOWS
static int run_hang_descendant(const char *argv0)
{
    char pid_path[CP_PATH_CAP] = {0};
    if (!worker_path(pid_path)) {
        return 2;
    }
    char command[CP_PATH_CAP + 32];
    CpText text;
    cp_text_init(&text, command, sizeof command);
    cp_text_char(&text, '"');
    cp_text_add(&text, argv0);
    cp_text_add(&text, "\" worker-sleep");
    if (text.failed) {
        return 1;
    }
    STARTUPINFOA startup = {0};
    startup.cb = (DWORD)sizeof startup;
    PROCESS_INFORMATION info = {0};
    if (CreateProcessA(NULL, command, NULL, NULL, TRUE, CREATE_NO_WINDOW,
                       NULL, NULL, &startup, &info) == 0) {
        return 1;
    }
    bool thread_ok = CloseHandle(info.hThread) != 0;
    int status = write_pid_value(pid_path, (unsigned long long)info.dwProcessId);
    bool process_ok = CloseHandle(info.hProcess) != 0;
    if (!thread_ok || status != 0 || !process_ok) {
        return 1;
    }
    hang(30000U);
    return 2;
}
#else
static int run_hang_descendant_posix(const char *pid_path)
{
    pid_t pid = fork();
    if (pid < 0) {
        return 1;
    }
    if (pid == 0) {
        cp_platform_sleep_ms(30000U);
        _exit(0);
    }
    if (write_pid_value(pid_path, (unsigned long long)(unsigned int)pid) != 0) {
        if (kill(pid, SIGKILL) == 0) {
            return 1;
        }
        return 1;
    }
    hang(30000U);
    return 2;
}

static int run_leave_worker(const char *directory, // NOLINT(bugprone-easily-swappable-parameters)
                            const char *pid_path, bool commit)
{
    pid_t pid = fork();
    if (pid < 0) {
        return 1;
    }
    if (pid == 0) {
        cp_platform_sleep_ms(30000U);
        _exit(0);
    }
    if (append_pid_value(pid_path, (unsigned long long)(unsigned int)pid) != 0) {
        if (kill(pid, SIGKILL) == 0) {
            return 1;
        }
        return 1;
    }
    char value[CP_NAME_CAP] = {0};
    const char *sidecar = commit ? "stub-commit.txt" : "stub-version.txt";
    if (!sidecar_line(directory, sidecar, value)) {
        return 2;
    }
    return print_line(value);
}
#endif

static bool run_control_modes(const char *directory, const char *argv0,
                              int argc, char **argv, int *status)
{
    if (marker_present(directory, "stub-multicall") && !basename_is_kicad(argv0)) {
        *status = 3;
        return true;
    }
#ifdef COPPERLINE_TEST_WINDOWS
    (void)argc;
    (void)argv;
    if (marker_present(directory, "stub-hang-descendant")) {
        *status = run_hang_descendant(argv0);
        return true;
    }
#else
    char pid_path[CP_PATH_CAP] = {0};
    bool hang = marker_present(directory, "stub-hang-descendant");
    bool leave = marker_present(directory, "stub-leave-worker");
    if (!hang && !leave) {
        return false;
    }
    if (!worker_path(pid_path)) {
        *status = 2;
        return true;
    }
    if (hang) {
        *status = run_hang_descendant_posix(pid_path);
    } else {
        bool commit = (bool)(argc == 4 && cp_text_is(argv[2], "--format")
                             && cp_text_is(argv[3], "commit"));
        *status = run_leave_worker(directory, pid_path, commit);
    }
    return true;
#endif
    return false;
}

static bool run_simple_modes(const char *directory, int *status)
{
    if (marker_present(directory, "stub-hang")) {
        hang(30000U);
        *status = 2;
        return true;
    }
    if (marker_present(directory, "stub-fail")) {
        *status = fputs("Stub failure requested.\n", stderr) == EOF ? 1 : 3;
        return true;
    }
    if (marker_present(directory, "stub-garbage")) {
        *status = print_line("not-a-version");
        return true;
    }
    if (marker_present(directory, "stub-oversize")) {
        *status = print_oversize();
        return true;
    }
    if (marker_present(directory, "stub-flood")) {
        *status = print_flood();
        return true;
    }
    if (marker_present(directory, "stub-warn") && warn_stderr() != 0) {
        *status = 1;
        return true;
    }
    return false;
}

static const char *find_text(const char *text, const char *needle)
{
    for (size_t i = 0U; text[i] != '\0'; ++i) {
        size_t j = 0U;
        while (needle[j] != '\0' && text[i + j] == needle[j]) {
            j++;
        }
        if (needle[j] == '\0') {
            return text + i;
        }
    }
    return NULL;
}

static size_t bounded_len(const char *text, size_t cap)
{
    size_t len = 0U;
    while (len < cap && text[len] != '\0') {
        len++;
    }
    return len;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool replace_text_at(char *line, size_t cap, size_t at,
                            size_t from_len, const char *to)
{
    char copy[2048];
    size_t to_len = bounded_len(to, sizeof copy);
    size_t rest_len = bounded_len(line + at + from_len, sizeof copy);
    if (to_len >= sizeof copy || at + to_len + rest_len >= sizeof copy) {
        return false;
    }
    for (size_t i = 0U; i < at; ++i) {
        copy[i] = line[i];
    }
    for (size_t i = 0U; i < to_len; ++i) {
        copy[at + i] = to[i];
    }
    for (size_t i = 0U; i <= rest_len; ++i) {
        copy[at + to_len + i] = line[at + from_len + i];
    }
    return cp_copy(line, cap, copy);
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool replace_text(char *line, size_t cap, const char *from, const char *to)
{
    const char *hit = find_text(line, from);
    if (hit == NULL) {
        return true;
    }
    return replace_text_at(line, cap, (size_t)(hit - line),
                           bounded_len(from, 2048U), to);
}

/* The new format of a symbol library, with one change that a test asks for. */
static bool upgrade_library_line(char *line, size_t cap, bool corrupt)
{
    if (!replace_text(line, cap, "(version 20231120)", "(version 20251024)")
        || !replace_text(line, cap, "(version 20241209)", "(version 20251024)")) {
        return false;
    }
    return (bool)(!corrupt
                  || replace_text(line, cap, "(number \"1\"", "(number \"9\""));
}

static bool upgrade_line(char *line, size_t cap, bool library, bool corrupt) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (library) {
        return upgrade_library_line(line, cap, corrupt);
    }
    if (!replace_text(line, cap, "(version 20231120)", "(version 20260306)")) {
        return false;
    }
    return (bool)(!corrupt || replace_text(line, cap, "\"4k7\"", "\"9k9\""));
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool copy_upgrade_lines(FILE *in, FILE *out, bool library, bool corrupt)
{
    char line[2048];
    for (unsigned i = 0U; i < 4096U; ++i) {
        if (fgets(line, (int)sizeof line, in) == NULL) {
            return true;
        }
        if (find_text(line, "\n") == NULL && feof(in) == 0) {
            return false;
        }
        if (!upgrade_line(line, sizeof line, library, corrupt) || fputs(line, out) == EOF) {
            return false;
        }
    }
    return false;
}

typedef struct {
    FILE *in;
    FILE *out;
    char temp[CP_PATH_CAP + 16];
} UpgradeFiles;

static int open_upgrade(UpgradeFiles *files, const char *path)
{
    CpText text;
    cp_text_init(&text, files->temp, sizeof files->temp);
    cp_text_add(&text, path);
    cp_text_add(&text, ".stubtmp");
    files->in = fopen(path, "rb");
    files->out = text.failed ? NULL : fopen(files->temp, "wb");
    if (files->in != NULL && files->out != NULL) {
        return 0;
    }
    if (files->in != NULL && fclose(files->in) != 0) {
        return 2;
    }
    files->in = NULL;
    if (files->out != NULL && fclose(files->out) != 0) {
        return 2;
    }
    files->out = NULL;
    return 2;
}

static int rewrite_upgrade_file(const char *path, bool library, bool corrupt) // NOLINT(bugprone-easily-swappable-parameters)
{
    UpgradeFiles files = {NULL, NULL, {0}};
    int status = open_upgrade(&files, path);
    if (status == 0) {
        bool copied = copy_upgrade_lines(files.in, files.out, library, corrupt);
        bool in_ok = fclose(files.in) == 0;
        bool out_ok = fclose(files.out) == 0;
        if (!copied || !in_ok || !out_ok) {
            status = 2;
        }
    }
    if (status == 0 && (remove(path) != 0 || rename(files.temp, path) != 0)) {
        status = 2;
    }
    if (status != 0) {
        if (remove(files.temp) == 0) {
            return 2;
        }
    }
    return status;
}

static int create_upgrade_destination(const char *sheet_path)
{
    const char *marker = find_text(sheet_path, ".copperline-stage/");
    if (marker == NULL) {
        return 1;
    }
    char destination[CP_PATH_CAP] = {0};
    size_t length = (size_t)(marker - sheet_path);
    if (length == 0U || length >= sizeof destination) {
        return 1;
    }
    for (size_t i = 0U; i < length; ++i) {
        destination[i] = sheet_path[i];
    }
    destination[length] = '\0';
    CpDirResult made = cp_platform_mkdir(destination);
    return (made == CP_DIR_OK || made == CP_DIR_EXISTS) ? 0 : 1;
}

static bool stage_root_for_sheet(const char *sheet_path, char out[CP_PATH_CAP])
{
    const char *marker = find_text(sheet_path, ".copperline-stage/");
    if (marker == NULL) {
        return false;
    }
    size_t prefix = (size_t)(marker - sheet_path);
    size_t suffix = 17U;
    if (prefix + suffix >= CP_PATH_CAP) {
        return false;
    }
    for (size_t i = 0U; i < prefix + suffix; ++i) {
        out[i] = sheet_path[i];
    }
    out[prefix + suffix] = '\0';
    return true;
}

static int write_stub_text(const char *path, const char *text) // NOLINT(bugprone-easily-swappable-parameters)
{
    FILE *file = fopen(path, "wb");
    if (file == NULL) {
        return 1;
    }
    bool ok = (bool)(fputs(text, file) != EOF);
    if (fclose(file) != 0) {
        ok = false;
    }
    return ok ? 0 : 1;
}

#ifdef COPPERLINE_TEST_WINDOWS
typedef struct {
    ULONG tag;
    USHORT data_length;
    USHORT reserved;
    USHORT substitute_offset;
    USHORT substitute_length;
    USHORT print_offset;
    USHORT print_length;
    wchar_t path[CP_PATH_CAP + 16U];
} StubMountPoint;

static bool stub_junction(const char *link_path, const char *target_path)
{
    wchar_t link_wide[CP_PATH_CAP] = {0};
    wchar_t target_wide[CP_PATH_CAP] = {0};
    wchar_t substitute[CP_PATH_CAP + 8U] = {0};
    int link_count = MultiByteToWideChar(CP_ACP, 0U, link_path, -1,
                                         link_wide, (int)CP_PATH_CAP);
    int target_count = MultiByteToWideChar(CP_ACP, 0U, target_path, -1,
                                           target_wide, (int)CP_PATH_CAP);
    if (link_count <= 0 || target_count <= 0) {
        return false;
    }
    size_t target_len = wcslen(target_wide);
    if (target_len + 5U > CP_PATH_CAP + 8U) {
        return false;
    }
    substitute[0] = L'\\';
    substitute[1] = L'?';
    substitute[2] = L'?';
    substitute[3] = L'\\';
    for (size_t i = 0U; i < target_len; ++i) {
        substitute[4U + i] = target_wide[i];
    }
    StubMountPoint buffer = {0};
    size_t sub_len = (target_len + 4U) * sizeof(wchar_t);
    size_t print_len = target_len * sizeof(wchar_t);
    size_t path_offset = sub_len + sizeof(wchar_t);
    if (sub_len > 0xFFFFU || print_len > 0xFFF0U
        || path_offset + print_len + sizeof(wchar_t) > sizeof buffer.path) {
        return false;
    }
    buffer.tag = IO_REPARSE_TAG_MOUNT_POINT;
    buffer.substitute_offset = 0U;
    buffer.substitute_length = (USHORT)sub_len;
    buffer.print_offset = (USHORT)path_offset;
    buffer.print_length = (USHORT)print_len;
    buffer.data_length = (USHORT)(8U + path_offset + print_len + sizeof(wchar_t));
    for (size_t i = 0U; i < target_len + 4U; ++i) {
        buffer.path[i] = substitute[i];
    }
    for (size_t i = 0U; i < target_len; ++i) {
        buffer.path[(path_offset / sizeof(wchar_t)) + i] = target_wide[i];
    }
    HANDLE handle = CreateFileW(link_wide, GENERIC_WRITE, 0U, NULL, OPEN_EXISTING,
        FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (handle == INVALID_HANDLE_VALUE) {
        return false;
    }
    DWORD returned = 0U;
    BOOL ok = DeviceIoControl(handle, FSCTL_SET_REPARSE_POINT, &buffer,
        (DWORD)(8U + (size_t)buffer.data_length), NULL, 0U, &returned, NULL);
    if (CloseHandle(handle) == 0) {
        ok = FALSE;
    }
    return ok != 0;
}
#endif

static int create_unowned_link(const char *root)
{
    char target[CP_PATH_CAP] = {0};
    if (cp_platform_env_get("COPPERLINE_TEST_UNOWNED", target,
                            sizeof target) != CP_ENV_OK) {
        return 0;
    }
    char link[CP_PATH_CAP];
    if (!cp_path_join(link, root, "unowned-link")) {
        return 1;
    }
#ifdef COPPERLINE_TEST_WINDOWS
    char native[CP_PATH_CAP] = {0};
    for (size_t i = 0U; i < sizeof native && target[i] != '\0'; ++i) {
        native[i] = target[i] == '/' ? '\\' : target[i];
    }
    if (cp_platform_mkdir(link) != CP_DIR_OK || !stub_junction(link, native)) {
        return 1;
    }
#else
    if (symlink(target, link) != 0) {
        return 1;
    }
#endif
    char marker[CP_PATH_CAP];
    return (bool)(cp_path_join(marker, link, "stub-link.txt")
                  && write_stub_text(marker, "ok\n") == 0) ? 0 : 1;
}

static int create_stage_extras(const char *sheet_path)
{
    char root[CP_PATH_CAP];
    char extra[CP_PATH_CAP];
    char extra_dir[CP_PATH_CAP];
    char nested[CP_PATH_CAP];
    char sheet_tmp[CP_PATH_CAP];
    if (!stage_root_for_sheet(sheet_path, root)
        || !cp_path_join(extra, root, "unexpected.tmp")
        || write_stub_text(extra, "tmp\n") != 0
        || !cp_path_join(extra_dir, root, "extra-dir")) {
        return 1;
    }
    CpDirResult made = cp_platform_mkdir(extra_dir);
    if (made != CP_DIR_OK && made != CP_DIR_EXISTS) {
        return 1;
    }
    if (!cp_path_join(nested, extra_dir, "nested.tmp")
        || write_stub_text(nested, "nested\n") != 0
        || !cp_copy(sheet_tmp, sizeof sheet_tmp, sheet_path)
        || !cp_append(sheet_tmp, sizeof sheet_tmp, ".tmp")
        || write_stub_text(sheet_tmp, "sibling\n") != 0) {
        return 1;
    }
    return create_unowned_link(root);
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static int stage_file_path(const char *sheet_path, const char *relative,
                           char out[CP_PATH_CAP])
{
    char root[CP_PATH_CAP];
    if (!stage_root_for_sheet(sheet_path, root)) {
        return 1;
    }
    return cp_path_join(out, root, relative) ? 0 : 1;
}

static int modify_stage_nonsheet(const char *sheet_path)
{
    char path[CP_PATH_CAP];
    if (stage_file_path(sheet_path, "roundtrip-mini.kicad_dru", path) != 0) {
        return 1;
    }
    FILE *file = fopen(path, "ab");
    if (file == NULL) {
        return 1;
    }
    bool ok = fputs("modified\n", file) != EOF;
    if (fclose(file) != 0) {
        ok = false;
    }
    return ok ? 0 : 1;
}

static int delete_stage_nonsheet(const char *sheet_path)
{
    char path[CP_PATH_CAP];
    if (stage_file_path(sheet_path, "roundtrip-mini.kicad_dru", path) != 0) {
        return 1;
    }
    return cp_platform_unlink(path) ? 0 : 1;
}

#ifndef COPPERLINE_TEST_WINDOWS
static int link_stage_internal_file(const char *sheet_path)
{
    char path[CP_PATH_CAP];
    if (stage_file_path(sheet_path, "a.dat", path) != 0) {
        return 1;
    }
    CpEntryKind kind = cp_platform_entry_kind(path);
    if (kind == CP_ENTRY_LINK) {
        return 0;
    }
    if (kind != CP_ENTRY_FILE || !cp_platform_unlink(path)) {
        return 1;
    }
    return symlink("b.dat", path) == 0 ? 0 : 1;
}

static int replace_stage_file_with_fifo(const char *sheet_path)
{
    char path[CP_PATH_CAP];
    if (stage_file_path(sheet_path, "a.dat", path) != 0) {
        return 1;
    }
    CpEntryKind kind = cp_platform_entry_kind(path);
    if (kind == CP_ENTRY_OTHER) {
        return 0;
    }
    if (kind != CP_ENTRY_FILE || !cp_platform_unlink(path)) {
        return 1;
    }
    return mkfifo(path, S_IRUSR | S_IWUSR) == 0 ? 0 : 1;
}
#endif

static int link_stage_internal_dir(const char *sheet_path)
{
    char dir_a[CP_PATH_CAP];
    char file_a[CP_PATH_CAP];
    if (stage_file_path(sheet_path, "a", dir_a) != 0
        || stage_file_path(sheet_path, "a/data.bin", file_a) != 0) {
        return 1;
    }
    CpEntryKind kind = cp_platform_entry_kind(dir_a);
    if (kind == CP_ENTRY_LINK) {
        return 0;
    }
    if (kind != CP_ENTRY_DIR || !cp_platform_unlink(file_a)
        || !cp_platform_rmdir(dir_a)) {
        return 1;
    }
#ifdef COPPERLINE_TEST_WINDOWS
    if (cp_platform_mkdir(dir_a) != CP_DIR_OK) {
        return 1;
    }
    char target[CP_PATH_CAP];
    char native[CP_PATH_CAP] = {0};
    if (stage_file_path(sheet_path, "b", target) != 0) {
        return 1;
    }
    for (size_t i = 0U; i < sizeof native && target[i] != '\0'; ++i) {
        native[i] = target[i] == '/' ? '\\' : target[i];
    }
    if (!stub_junction(dir_a, native)) {
        return 1;
    }
#else
    if (symlink("b", dir_a) != 0) {
        return 1;
    }
#endif
    return 0;
}

static int create_deep_extra(const char *sheet_path)
{
    char current[CP_PATH_CAP];
    if (!stage_root_for_sheet(sheet_path, current)) {
        return 1;
    }
    for (unsigned depth = 1U; depth <= 12U; ++depth) {
        char name[CP_NAME_CAP] = {0};
        char next[CP_PATH_CAP];
        CpText label;
        cp_text_init(&label, name, sizeof name);
        cp_text_add(&label, "d");
        cp_text_uint(&label, (unsigned long long)depth);
        if (label.failed || !cp_path_join(next, current, name)
            || cp_platform_mkdir(next) != CP_DIR_OK) {
            return 1;
        }
        if (!cp_copy(current, sizeof current, next)) {
            return 1;
        }
    }
    char leaf[CP_PATH_CAP];
    if (!cp_path_join(leaf, current, "deep.tmp")
        || write_stub_text(leaf, "deep\n") != 0) {
        return 1;
    }
    return 0;
}

#ifndef COPPERLINE_TEST_WINDOWS
static int chmod_stage_target(const char *sheet_path, const char *relative,
                              mode_t mode)
{
    char path[CP_PATH_CAP];
    if (stage_file_path(sheet_path, relative, path) != 0) {
        return 1;
    }
    return chmod(path, mode) == 0 ? 0 : 1;
}

static int chmod_stage_root(const char *sheet_path, mode_t mode)
{
    char root[CP_PATH_CAP];
    if (!stage_root_for_sheet(sheet_path, root)) {
        return 1;
    }
    return chmod(root, mode) == 0 ? 0 : 1;
}

static int chmod_stage_parent(const char *sheet_path, mode_t mode)
{
    char root[CP_PATH_CAP];
    char parent[CP_PATH_CAP];
    if (!stage_root_for_sheet(sheet_path, root) || !cp_path_dirname(parent, root)) {
        return 1;
    }
    return chmod(parent, mode) == 0 ? 0 : 1;
}

static int create_named_stage_file(const char *sheet_path, const char *name)
{
    char root[CP_PATH_CAP];
    char path[CP_PATH_CAP];
    if (!stage_root_for_sheet(sheet_path, root)) {
        return 1;
    }
    CpText text;
    cp_text_init(&text, path, sizeof path);
    cp_text_add(&text, root);
    cp_text_add(&text, "/");
    cp_text_add(&text, name);
    if (text.failed) {
        return 1;
    }
    FILE *file = fopen(path, "wb");
    if (file == NULL) {
        return 1;
    }
    bool wrote = fputs("x\n", file) != EOF;
    return (bool)(wrote && fclose(file) == 0) ? 0 : 1;
}

static int create_many_stage_files(const char *sheet_path)
{
    for (unsigned i = 0U; i < 4098U; ++i) {
        char name[64] = {0};
        CpText label;
        cp_text_init(&label, name, sizeof name);
        cp_text_add(&label, "many-");
        cp_text_uint(&label, (unsigned long long)i);
        cp_text_add(&label, ".tmp");
        if (label.failed || create_named_stage_file(sheet_path, name) != 0) {
            return 1;
        }
    }
    return 0;
}

static int apply_upgrade_stage_modes(const char *directory,
                                     const char *sheet_path)
{
    if (marker_present(directory, "stub-upgrade-chmod-file")
        && chmod_stage_target(sheet_path, "roundtrip-mini.kicad_dru", 0) != 0) {
        return 1;
    }
    if (find_text(sheet_path, "nested/leaf.kicad_sch") == NULL) {
        return 0;
    }
    if (marker_present(directory, "stub-upgrade-newline-entry")) {
        char bad_name[] = "bad\nfile.tmp";
        if (create_named_stage_file(sheet_path, bad_name) != 0) {
            return 1;
        }
    }
    if (marker_present(directory, "stub-upgrade-long-entry")) {
        char long_name[CP_NAME_CAP + 8] = {0};
        for (size_t i = 0U; i < 130U; ++i) {
            long_name[i] = 'n';
        }
        if (create_named_stage_file(sheet_path, long_name) != 0) {
            return 1;
        }
    }
    if (marker_present(directory, "stub-upgrade-many-entries")
        && create_many_stage_files(sheet_path) != 0) {
        return 1;
    }
    if (marker_present(directory, "stub-upgrade-chmod-parent")
        && chmod_stage_parent(sheet_path,
            (mode_t)(S_IRUSR | S_IRGRP | S_IROTH
                     | S_IXUSR | S_IXGRP | S_IXOTH)) != 0) {
        return 1;
    }
    if (marker_present(directory, "stub-upgrade-chmod-root")
        && chmod_stage_root(sheet_path, 0) != 0) {
        return 1;
    }
    if (marker_present(directory, "stub-upgrade-chmod-subdir")
        && chmod_stage_target(sheet_path, "nested", 0) != 0) {
        return 1;
    }
    if (marker_present(directory, "stub-upgrade-chmod-sheet")
        && chmod(sheet_path, 0) != 0) {
        return 1;
    }
    return 0;
}
#endif

static int run_upgrade_stub(const char *directory, int argc, char **argv)
{
    bool library = (bool)(argc == 4 && cp_text_is(argv[1], "sym"));
    if (argc != 4 || (!library && !cp_text_is(argv[1], "sch"))
        || !cp_text_is(argv[2], "upgrade")) {
        return 2;
    }
    if (marker_present(directory, "stub-create-destination")
        && create_upgrade_destination(argv[3]) != 0) {
        return 2;
    }
    if (marker_present(directory, "stub-upgrade-extra")
        && create_stage_extras(argv[3]) != 0) {
        return 2;
    }
    if (marker_present(directory, "stub-upgrade-deep")
        && create_deep_extra(argv[3]) != 0) {
        return 2;
    }
    if (marker_present(directory, "stub-upgrade-modify")
        && modify_stage_nonsheet(argv[3]) != 0) {
        return 2;
    }
    if (marker_present(directory, "stub-upgrade-delete")
        && delete_stage_nonsheet(argv[3]) != 0) {
        return 2;
    }
    if (marker_present(directory, "stub-upgrade-link-dir")
        && link_stage_internal_dir(argv[3]) != 0) {
        return 2;
    }
#ifndef COPPERLINE_TEST_WINDOWS
    if (marker_present(directory, "stub-upgrade-link-file")
        && link_stage_internal_file(argv[3]) != 0) {
        return 2;
    }
    if (marker_present(directory, "stub-upgrade-fifo")
        && replace_stage_file_with_fifo(argv[3]) != 0) {
        return 2;
    }
#endif
    if (marker_present(directory, "stub-upgrade-fail")) {
        return 3;
    }
    if (marker_present(directory, "stub-upgrade-sleep")) {
        cp_platform_sleep_ms(3000U);
        return 2;
    }
    if (marker_present(directory, "stub-upgrade-noop")) {
        return print_line("Schematic file was not updated");
    }
    bool corrupt = marker_present(directory, library
        ? "stub-upgrade-corrupt-library" : "stub-upgrade-corrupt");
    if (rewrite_upgrade_file(argv[3], library, corrupt) != 0) {
        return 2;
    }
    return print_line("Successfully saved schematic file using the latest format");
}

static int run_version_probe(const char *directory, int argc, char **argv)
{
    if (argc != 4 || !cp_text_is(argv[1], "version")
        || !cp_text_is(argv[2], "--format")) {
        return 2;
    }
    char value[CP_NAME_CAP] = {0};
    if (cp_text_is(argv[3], "plain")) {
        if (!sidecar_line(directory, "stub-version.txt", value)) {
            return 2;
        }
        return print_line(value);
    }
    if (cp_text_is(argv[3], "commit")) {
        if (!sidecar_line(directory, "stub-commit.txt", value)) {
            return 2;
        }
        return print_line(value);
    }
    return 2;
}

#ifndef COPPERLINE_TEST_WINDOWS
/* Record the SIGPIPE disposition that the engine passed to this child. */
static bool record_sigpipe(void)
{
    char path[CP_PATH_CAP] = {0};
    if (cp_platform_env_get("COPPERLINE_TEST_SIGPIPE_LOG", path,
                            sizeof path) != CP_ENV_OK) {
        return true;
    }
    struct sigaction action;
    if (sigaction(SIGPIPE, NULL, &action) != 0) {
        return false;
    }
    FILE *file = fopen(path, "ab");
    if (file == NULL) {
        return false;
    }
    bool ok = fputs(action.sa_handler == SIG_IGN ? "ignored\n" : "default\n",
                    file) != EOF;
    if (fclose(file) != 0) {
        ok = false;
    }
    return ok;
}

static void exec_readerless(int writer, bool ignore, char **command)
{
    struct sigaction action = {0};
    sigset_t pipe_set;
    action.sa_handler = ignore ? SIG_IGN : SIG_DFL;
    if (sigaction(SIGPIPE, &action, NULL) == 0 && sigemptyset(&pipe_set) == 0
        && sigaddset(&pipe_set, SIGPIPE) == 0
        && sigprocmask(SIG_UNBLOCK, &pipe_set, NULL) == 0 // NOLINT(concurrency-mt-unsafe)
        && dup2(writer, STDOUT_FILENO) == STDOUT_FILENO
        && close(writer) == 0 && execv(command[0], command) != 0) {
        _exit(126);
    }
    _exit(125);
}

/* Run a command whose stdout is a pipe that has no reader. Set the inherited
 * SIGPIPE disposition so that the result does not depend on the CI host.
 * Close the read end before the fork. Then the command cannot write while the
 * parent still holds a reader. Report how the command ended as "exit N" or
 * "signal N". */
static int run_readerless(const char *disposition, char **command)
{
    bool ignore = cp_text_is(disposition, "ignore");
    int ends[2] = {-1, -1};
    if ((!ignore && !cp_text_is(disposition, "default")) || pipe(ends) != 0) {
        return 2;
    }
    if (close(ends[0]) != 0) {
        (void)close(ends[1]);
        return 2;
    }
    pid_t pid = fork();
    if (pid == 0) {
        exec_readerless(ends[1], ignore, command);
    }
    bool closed = (bool)(close(ends[1]) == 0);
    int status = 0;
    if (pid < 0 || waitpid(pid, &status, 0) != pid || !closed) {
        return 2;
    }
    char line[32] = {0};
    CpText text;
    cp_text_init(&text, line, sizeof line);
    cp_text_add(&text, WIFEXITED(status) ? "exit " : "signal ");
    cp_text_uint(&text, (unsigned long long)(unsigned int)(WIFEXITED(status)
        ? WEXITSTATUS(status) : WTERMSIG(status)));
    return (bool)(!text.failed && print_line(line) == 0) ? 0 : 2;
}
#endif

/* The commands of a schematic check. The directory "answers" next to the stub
 * has the files that KiCad would write. A marker with the name of the command
 * selects a failure. */
static bool copy_answer(const char *from, const char *to, const char *source)
{
    char line[4096];
    FILE *in = fopen(from, "rb");
    FILE *out = in == NULL ? NULL : fopen(to, "wb");
    bool good = (bool)(out != NULL);
    while (good && fgets(line, (int)sizeof line, in) != NULL) {
        good = (bool)(replace_text(line, sizeof line, "@SOURCE@", source)
                      && fputs(line, out) != EOF);
    }
    if (in != NULL && fclose(in) != 0) {
        good = false;
    }
    if (out != NULL && fclose(out) != 0) {
        good = false;
    }
    return good;
}

/* The answer for this output name, or the one for each output. */
static bool answer_path(const char *directory, const char *output, // NOLINT(bugprone-easily-swappable-parameters)
                        const char *other, char out[CP_PATH_CAP])
{
    char folder[CP_PATH_CAP];
    char name[CP_NAME_CAP];
    if (!cp_path_join(folder, directory, "answers")
        || cp_path_basename(name, output) != CP_PATH_NAME_OK
        || !cp_path_join(out, folder, name)) {
        return false;
    }
    if (cp_platform_path_kind(out) == CP_FS_FILE) {
        return true;
    }
    return (bool)(cp_path_join(out, folder, other)
                  && cp_platform_path_kind(out) == CP_FS_FILE);
}

static bool answer_failure(const char *directory, const char *command, // NOLINT(bugprone-easily-swappable-parameters)
                           int *status)
{
    static const char *const modes[] = {"-fail", "-sleep", "-crash", "-flood",
                                        "-silent"};
    for (size_t i = 0U; i < sizeof modes / sizeof modes[0]; ++i) {
        char marker[CP_NAME_CAP] = "stub-";
        if (!cp_append(marker, sizeof marker, command)
            || !cp_append(marker, sizeof marker, modes[i])
            || !marker_present(directory, marker)) {
            continue;
        }
        *status = i == 0U ? 5 : 0;
        if (i == 1U) {
            cp_platform_sleep_ms(30000U);
        }
        if (i == 2U) {
            abort();
        }
        if (i == 3U) {
            for (unsigned k = 0U; k < 200000U; ++k) {
                if (fputs("0123456789012345678901234567890123456789\n",
                          stdout) == EOF) {
                    return true;
                }
            }
        }
        return true;
    }
    return false;
}

static int answer_drawings(const char *directory, const char *output) // NOLINT(bugprone-easily-swappable-parameters)
{
    char list[CP_PATH_CAP];
    char line[CP_NAME_CAP];
    if (!answer_path(directory, output, "drawings.txt", list)) {
        return 2;
    }
    FILE *in = fopen(list, "rb");
    if (in == NULL) {
        return 2;
    }
    int status = 0;
    while (status == 0 && fgets(line, (int)sizeof line, in) != NULL) {
        char path[CP_PATH_CAP];
        if (!replace_text(line, sizeof line, "\n", "")
            || !replace_text(line, sizeof line, "\r", "")
            || !cp_path_join(path, output, line)) {
            status = 2;
            continue;
        }
        status = write_stub_text(path, marker_present(directory,
                                                      "stub-svg-partial")
            ? "<svg>\n<title>a date 2026-01-01</title>\n"
            : "<svg>\n<title>a date 2026-01-01</title>\n</svg>\n");
    }
    return fclose(in) == 0 ? status : 2;
}

/* The sheet that this command gets, for one test. */
static bool record_input(const char *directory, const char *command, // NOLINT(bugprone-easily-swappable-parameters)
                         const char *sheet)
{
    char name[CP_NAME_CAP] = "input-";
    char path[CP_PATH_CAP];
    return (bool)(!marker_present(directory, "stub-input")
                  || (cp_append(name, sizeof name, command)
                      && cp_append(name, sizeof name, ".kicad_sch")
                      && cp_path_join(path, directory, name)
                      && copy_answer(sheet, path, "@SOURCE@")));
}

/* The settings that KiCad gets, for one test. */
static bool record_settings(const char *directory)
{
    static const char *const names[] = {"LC_ALL", "LANGUAGE",
        "KICAD10_SYMBOL_DIR", "TMPDIR", "TMP", "TEMP"};
    char path[CP_PATH_CAP];
    if (!marker_present(directory, "stub-settings")
        || !cp_path_join(path, directory, "settings.txt")) {
        return true;
    }
    FILE *out = fopen(path, "wb");
    if (out == NULL) {
        return false;
    }
    bool good = true;
    for (size_t i = 0U; i < sizeof names / sizeof names[0]; ++i) {
        char value[CP_PATH_CAP] = "";
        (void)cp_platform_env_get(names[i], value, sizeof value);
        good = (bool)(fprintf(out, "%s=%s\n", names[i], value) > 0 && good);
    }
    return (bool)(fclose(out) == 0 && good);
}

/* Move the private directory of Copperline to that of the stub. The board is in
 * <private>/<state>/<run>. */
static bool move_private(const char *directory, const char *board) // NOLINT(bugprone-easily-swappable-parameters)
{
    char run[CP_PATH_CAP];
    char state[CP_PATH_CAP];
    char stage[CP_PATH_CAP];
    char moved[CP_PATH_CAP];
    return (bool)(cp_path_dirname(run, board) && cp_path_dirname(state, run)
                  && cp_path_dirname(stage, state)
                  && cp_path_join(moved, directory, "moved")
                  && rename(stage, moved) == 0);
}

/* pcb drc OPTIONS -o FILE BOARD OPTIONS, with a report that KiCad wrote before. */
static bool run_board_command(const char *directory, int argc, char **argv,
                              int *status)
{
    char answer[CP_PATH_CAP];
    if (argc < 6 || !cp_text_is(argv[1], "pcb") || !cp_text_is(argv[2], "drc")
        || !marker_present(directory, "stub-answers")) {
        return false;
    }
    if (!answer_failure(directory, "drc", status)) {
        int at = 3;
        while (at + 2 < argc && !cp_text_is(argv[at], "-o")) {
            at++;
        }
        if (at + 2 < argc && marker_present(directory, "stub-drc-move")) {
            *status = move_private(directory, argv[at + 2]) ? 4 : 2;
            return true;
        }
        *status = at + 2 < argc
            && answer_path(directory, argv[at + 1], "board.json", answer)
            && copy_answer(answer, argv[at + 1], argv[at + 2]) ? 0 : 2;
        /* A board that KiCad did not save completely. */
        if (*status == 0 && marker_present(directory, "stub-drc-damage")) {
            *status = write_stub_text(argv[at + 2], "(kicad_pcb\n");
        }
    }
    return true;
}

/* sch export netlist FORMAT -o FILE SHEET, sch erc SEVERITY FORMAT -o FILE
 * SHEET, sch export svg -o DIRECTORY SHEET, and sch upgrade --force SHEET. */
static bool run_check_command(const char *directory, int argc, char **argv,
                              int *status)
{
    char answer[CP_PATH_CAP];
    if (argc < 5 || !cp_text_is(argv[1], "sch")
        || !marker_present(directory, "stub-answers")) {
        return false;
    }
    const bool export_file = cp_text_is(argv[2], "export");
    const char *command = export_file ? argv[3] : argv[2];
    const char *file = argv[argc - 1];
    if (!record_input(directory, command, file)) {
        *status = 2;
        return true;
    }
    if (answer_failure(directory, command, status)) {
        return true;
    }
    *status = record_settings(directory) ? 0 : 2;
    if (cp_text_is(command, "upgrade")) {
        if (answer_path(directory, file, "no-file", answer)) {
            *status = copy_answer(answer, file, file) ? *status : 2;
        } else if (marker_present(directory, "stub-upgrade")
                   && rewrite_upgrade_file(file, false, false) != 0) {
            *status = 2;
        }
        return true;
    }
    if (cp_text_is(command, "svg")) {
        static const char option[] = "--output=";
        const char *folder = argv[argc - 2];
        if (strncmp(folder, option, sizeof option - 1U) == 0) {
            folder = &folder[sizeof option - 1U];
        }
        *status = answer_drawings(directory, folder);
        return true;
    }
    const char *output = argv[argc - 2];
    if (!answer_path(directory, output, export_file ? "netlist.xml"
                                                    : "rules.json", answer)
        || !copy_answer(answer, output, file)) {
        *status = 2;
    }
    return true;
}

static int run_stub(const char *directory, int argc, char **argv)
{
    int status = 0;
#ifndef COPPERLINE_TEST_WINDOWS
    if (!record_sigpipe()) {
        return 2;
    }
#endif
    if (run_control_modes(directory, argv[0], argc, argv, &status)) {
        return status;
    }
    if (run_simple_modes(directory, &status)) {
        return status;
    }
    if (run_check_command(directory, argc, argv, &status)
        || run_board_command(directory, argc, argv, &status)) {
        return status;
    }
    if (marker_present(directory, "stub-upgrade") && argc >= 2
        && (cp_text_is(argv[1], "sch") || (cp_text_is(argv[1], "sym")
            && argc >= 3 && cp_text_is(argv[2], "upgrade")))) {
        int upgrade_status = run_upgrade_stub(directory, argc, argv);
#ifndef COPPERLINE_TEST_WINDOWS
        if (upgrade_status == 0 && argc == 4
            && apply_upgrade_stage_modes(directory, argv[3]) != 0) {
            return 2;
        }
#endif
        return upgrade_status;
    }
    return run_version_probe(directory, argc, argv);
}

/* kicad-cli sym export svg --output=DIRECTORY --symbol=NAME LIBRARY. Without a
 * marker file the command is not available. */
static int export_svg(const char *directory, char **argv)
{
    static const char output[] = "--output=";
    static const char symbol[] = "--symbol=";
    char name[CP_NAME_CAP];
    char path[CP_PATH_CAP];
    if (marker_present(directory, "stub-svg-empty")) {
        return 0;
    }
    if (!marker_present(directory, "stub-svg")
        || find_text(argv[4], output) != argv[4]
        || find_text(argv[5], symbol) != argv[5]
        || cp_platform_path_kind(argv[6]) != CP_FS_FILE) {
        return 2;
    }
    CpText text;
    cp_text_init(&text, name, sizeof name);
    cp_text_add(&text, argv[5] + sizeof symbol - 1U);
    cp_text_add(&text, "_unit1.svg");
    if (text.failed
        || !cp_path_join(path, argv[4] + sizeof output - 1U, name)) {
        return 2;
    }
    /* KiCad writes the time here. The path is different in each run too. */
    char drawing[CP_PATH_CAP + 64];
    cp_text_init(&text, drawing, sizeof drawing);
    cp_text_add(&text, "<svg>\n<title>SVG Image date ");
    cp_text_add(&text, path);
    cp_text_add(&text, " </title>\n</svg>\n");
    return text.failed ? 2 : write_stub_text(path, drawing);
}

#ifdef COPPERLINE_TEST_WINDOWS
/* The PATH of the program in argv[4] has argv[3] and then text up to the length
 * in argv[2]. Only an own environment block can have more than a variable. */
static int run_with_path(int argc, char **argv)
{
    static wchar_t block[262144];
    static wchar_t line[32768];
    const size_t most = sizeof block / sizeof block[0];
    const size_t length = (size_t)strtoul(argv[2], NULL, 10);
    const size_t first = strlen(argv[3]);
    wchar_t *old = GetEnvironmentStringsW();
    size_t used = 0U;
    if (old == NULL || length < first || length > 131072U) {
        return 2;
    }
    for (const wchar_t *item = old; *item != L'\0'; item += wcslen(item) + 1U) {
        const size_t size = wcslen(item) + 1U;
        if (_wcsnicmp(item, L"PATH=", 5U) == 0) {
            continue;
        }
        if (used + size + length + 8U > most) {
            return 2;
        }
        (void)memcpy(block + used, item, size * sizeof *item);
        used += size;
    }
    (void)FreeEnvironmentStringsW(old);
    (void)memcpy(block + used, L"PATH=", 5U * sizeof *block);
    used += 5U;
    for (size_t i = 0U; i < length; ++i) {
        const bool end = (bool)((i - first) % 500U == 0U);
        block[used + i] = i < first ? (wchar_t)argv[3][i] : end ? L';' : L'p';
    }
    block[used + length] = L'\0';
    block[used + length + 1U] = L'\0';
    used = 0U;
    for (int i = 4; i < argc; ++i) {
        const int wrote = swprintf(line + used, 32768U - used, L"\"%hs\" ",
                                   argv[i]);
        if (wrote < 0) {
            return 2;
        }
        used += (size_t)wrote;
    }
    STARTUPINFOW start = {0};
    PROCESS_INFORMATION child = {0};
    DWORD status = 2U;
    start.cb = (DWORD)sizeof start;
    if (CreateProcessW(NULL, line, NULL, NULL, TRUE, CREATE_UNICODE_ENVIRONMENT,
                       block, NULL, &start, &child) == 0) {
        return 2;
    }
    if (WaitForSingleObject(child.hProcess, 60000U) != WAIT_OBJECT_0
        || GetExitCodeProcess(child.hProcess, &status) == 0) {
        status = 2U;
    }
    (void)CloseHandle(child.hThread);
    (void)CloseHandle(child.hProcess);
    return (int)status;
}
#endif

int main(int argc, char **argv)
{
    if (argc < 1 || argv == NULL || argv[0] == NULL) {
        return 2;
    }
    if (argc == 3 && cp_text_is(argv[1], "--remove-link")) {
        return cp_platform_remove_link(argv[2]) ? 0 : 1;
    }
    if (argc == 2 && cp_text_is(argv[1], "worker-sleep")) {
        cp_platform_sleep_ms(30000U);
        return 0;
    }
#ifdef COPPERLINE_TEST_WINDOWS
    if (argc >= 5 && cp_text_is(argv[1], "--with-path")) {
        return run_with_path(argc, argv);
    }
#else
    if (argc >= 4 && cp_text_is(argv[1], "--readerless-pipe")) {
        return run_readerless(argv[2], argv + 3);
    }
#endif
    char directory[CP_PATH_CAP];
    if (!cp_path_dirname(directory, argv[0])) {
        if (fputs("Stub cannot resolve its directory.\n", stderr) == EOF) {
            return 1;
        }
        return 2;
    }
    if (argc == 7 && cp_text_is(argv[1], "sym")
        && cp_text_is(argv[3], "svg")) {
        return export_svg(directory, argv);
    }
    return run_stub(directory, argc, argv);
}
