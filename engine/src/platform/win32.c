#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "platform.h"
#include "../status.h"
#include "../text.h"

enum {
    WIN_PATH_MAX = CP_PATH_CAP,
    WIN_LIST_MAX = 32,
    WIN_SCAN_MAX = 64,
    WIN_MAX_ARGS = 8,
    WIN_LINE_CAP = 8192
};

static void close_quiet(HANDLE handle)
{
    if (handle != NULL && handle != INVALID_HANDLE_VALUE && CloseHandle(handle) == 0) {
        return;
    }
}

static void terminate_quiet(HANDLE process)
{
    if (process != NULL && TerminateProcess(process, 1U) == 0) {
        return;
    }
}

static char lower_slash(char c)
{
    char value = c == '\\' ? '/' : c;
    return (char)(value >= 'A' && value <= 'Z' ? value + ('a' - 'A') : value);
}

CpFileKind cp_platform_path_kind(const char *path)
{
    if (!cp_printable(path)) {
        return CP_FS_ERROR;
    }
    DWORD attributes = GetFileAttributesA(path);
    if (attributes == INVALID_FILE_ATTRIBUTES) {
        DWORD error = GetLastError();
        return (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND
                || error == ERROR_INVALID_NAME) ? CP_FS_NONE : CP_FS_ERROR;
    }
    if ((attributes & (DWORD)FILE_ATTRIBUTE_DIRECTORY) != 0U) {
        return CP_FS_DIR;
    }
    if ((attributes & (DWORD)FILE_ATTRIBUTE_DEVICE) != 0U) {
        return CP_FS_ERROR;
    }
    return CP_FS_FILE;
}

bool cp_platform_is_absolute(const char *path)
{
    if (!cp_printable(path)) {
        return false;
    }
    if (path[0] == '\\' && path[1] == '\\') {
        return true;
    }
    return (bool)(path[1] == ':' && (path[2] == '/' || path[2] == '\\'));
}

bool cp_platform_canonical(char out[CP_PATH_CAP], const char *path)
{
    if (out == NULL || !cp_printable(path)) {
        return false;
    }
    HANDLE handle = CreateFileA(path, 0U,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
        OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (handle == INVALID_HANDLE_VALUE) {
        return false;
    }
    wchar_t full[WIN_PATH_MAX];
    DWORD count = GetFinalPathNameByHandleW(handle, full, WIN_PATH_MAX,
                                            FILE_NAME_NORMALIZED);
    bool closed = CloseHandle(handle) != 0;
    if (!closed || count < 7U || count >= WIN_PATH_MAX || full[5] != L':') {
        return false;
    }
    for (DWORD i = 4U; i < count; ++i) {
        wchar_t wide = full[i];
        if (wide < 32 || wide > 126 || wide == L'"') {
            return false;
        }
        out[i - 4U] = wide == L'\\' ? '/' : (char)wide;
    }
    out[count - 4U] = '\0';
    return cp_platform_is_absolute(out);
}

bool cp_platform_paths_equal(const char *left, const char *right)
{
    if (left == NULL || right == NULL || left[0] == '\0' || right[0] == '\0') {
        return false;
    }
    for (size_t i = 0U; i < CP_PATH_CAP; ++i) {
        char a = lower_slash(left[i]);
        char b = lower_slash(right[i]);
        if (a != b) {
            return false;
        }
        if (a == '\0') {
            return true;
        }
    }
    return false;
}

bool cp_platform_is_within(const char *root, const char *path)
{
    if (root == NULL || path == NULL || root[0] == '\0') {
        return false;
    }
    size_t i = 0U;
    for (; root[i] != '\0'; ++i) {
        if (path[i] == '\0' || lower_slash(root[i]) != lower_slash(path[i])) {
            return false;
        }
    }
    char next = path[i];
    return (bool)(next == '\0' || next == '/' || next == '\\'
                  || root[i - 1U] == '/' || root[i - 1U] == '\\');
}

bool cp_platform_env_get(const char *key, char *out, size_t cap)
{
    if (key == NULL || out == NULL || cap == 0U || cap > 65535U) {
        return false;
    }
    DWORD count = GetEnvironmentVariableA(key, out, (DWORD)cap);
    if (count == 0U || count >= (DWORD)cap) {
        out[0] = '\0';
        return false;
    }
    return out[0] != '\0';
}

bool cp_platform_clock_ms(uint64_t *now)
{
    if (now == NULL) {
        return false;
    }
    *now = (uint64_t)GetTickCount64();
    return true;
}

void cp_platform_sleep_ms(unsigned ms)
{
    Sleep((DWORD)ms);
}

static void add_found(CpDiscoveredCli *out, size_t max, size_t *count,
                      const char *path, bool standard_root)
{
    char canonical_path[CP_PATH_CAP];
    const char *source = standard_root ? "standard_root" : "path";
    if (out == NULL || count == NULL || *count >= max || path == NULL
        || !cp_platform_canonical(canonical_path, path)) {
        return;
    }
    for (size_t i = 0U; i < *count; ++i) {
        if (cp_platform_paths_equal(out[i].path, canonical_path)) {
            return;
        }
    }
    if (!cp_copy(out[*count].path, CP_PATH_CAP, canonical_path)) {
        return;
    }
    if (!cp_copy(out[*count].source, sizeof out[*count].source, source)) {
        return;
    }
    (*count)++;
}

static bool trim_entry(char out[CP_PATH_CAP], const char *start, size_t len)
{
    size_t first = 0U;
    size_t last = len;
    while (first < last && (start[first] == ' ' || start[first] == '"')) {
        first++;
    }
    while (last > first && (start[last - 1U] == ' ' || start[last - 1U] == '"')) {
        last--;
    }
    if (first >= last || last - first >= CP_PATH_CAP) {
        return false;
    }
    for (size_t i = first; i < last; ++i) {
        out[i - first] = start[i];
    }
    out[last - first] = '\0';
    return cp_printable(out);
}

static void try_path_entry(CpDiscoveredCli *out, size_t max, size_t *count,
                           const char *value, size_t start, size_t end)
{
    char dir[CP_PATH_CAP];
    char candidate[CP_PATH_CAP];
    if (end > start && trim_entry(dir, value + start, end - start)
        && cp_platform_is_absolute(dir)
        && cp_path_join(candidate, dir, "kicad-cli.exe")
        && cp_platform_path_kind(candidate) == CP_FS_FILE) {
        add_found(out, max, count, candidate, false);
    }
}

static void scan_path(CpDiscoveredCli *out, size_t max, size_t *count)
{
    char value[CP_ENV_CAP];
    if (!cp_platform_env_get("PATH", value, sizeof value)) {
        return;
    }
    size_t start = 0U;
    size_t scanned = 0U;
    for (size_t i = 0U; i < CP_ENV_CAP && scanned < WIN_SCAN_MAX; ++i) {
        char c = value[i];
        if (c != ';' && c != '\0') {
            continue;
        }
        if (i > start) {
            try_path_entry(out, max, count, value, start, i);
            scanned++;
        }
        if (c == '\0') {
            return;
        }
        start = i + 1U;
    }
}

static bool add_entry_name(const WIN32_FIND_DATAA *entry,
                           char names[][CP_NAME_CAP], size_t *count)
{
    if (entry->cFileName[0] == '.') {
        return false;
    }
    return cp_copy(names[*count], CP_NAME_CAP, entry->cFileName);
}

static size_t collect_names(HANDLE find, WIN32_FIND_DATAA *entry,
                            char names[][CP_NAME_CAP], size_t max)
{
    size_t count = 0U;
    bool more = true;
    while (more && count < max) {
        if (add_entry_name(entry, names, &count)) {
            count++;
        }
        more = FindNextFileA(find, entry) != 0;
    }
    return count;
}

static void insert_name(char names[][CP_NAME_CAP], size_t index)
{
    char held[CP_NAME_CAP];
    if (!cp_copy(held, sizeof held, names[index])) {
        return;
    }
    size_t pos = index;
    while (pos > 0U && cp_string_compare(names[pos - 1U], held) > 0) {
        if (!cp_copy(names[pos], CP_NAME_CAP, names[pos - 1U])) {
            return;
        }
        pos--;
    }
    if (!cp_copy(names[pos], CP_NAME_CAP, held)) {
        return;
    }
}

static void sort_names(char names[][CP_NAME_CAP], size_t count)
{
    for (size_t i = 1U; i < count; ++i) {
        insert_name(names, i);
    }
}

size_t cp_platform_list_names(const char *directory,
                              char names[][CP_NAME_CAP], size_t max)
{
    char pattern[CP_PATH_CAP];
    if (!cp_path_join(pattern, directory, "*")) {
        return 0U;
    }
    WIN32_FIND_DATAA entry;
    HANDLE find = FindFirstFileA(pattern, &entry);
    if (find == INVALID_HANDLE_VALUE) {
        return 0U;
    }
    size_t count = collect_names(find, &entry, names, max);
    if (!FindClose(find)) {
        return 0U;
    }
    sort_names(names, count);
    return count;
}

static void scan_program_files(CpDiscoveredCli *out, size_t max, size_t *count)
{
    char base[CP_ENV_CAP];
    char root[CP_PATH_CAP];
    char candidate[CP_PATH_CAP];
    if (!cp_platform_env_get("ProgramFiles", base, sizeof base)
        || !cp_platform_is_absolute(base) || !cp_path_join(root, base, "KiCad")) {
        return;
    }
    if (cp_path_join(candidate, root, "bin/kicad-cli.exe")
        && cp_platform_path_kind(candidate) == CP_FS_FILE) {
        add_found(out, max, count, candidate, true);
    }
    char names[WIN_LIST_MAX][CP_NAME_CAP];
    size_t listed = cp_platform_list_names(root, names, WIN_LIST_MAX);
    for (size_t i = 0U; i < listed; ++i) {
        char directory[CP_PATH_CAP];
        if (cp_path_join(directory, root, names[i])
            && cp_path_join(candidate, directory, "bin/kicad-cli.exe")
            && cp_platform_path_kind(candidate) == CP_FS_FILE) {
            add_found(out, max, count, candidate, true);
        }
    }
}

size_t cp_platform_discover_kicad(CpDiscoveredCli *out, size_t max)
{
    size_t count = 0U;
    if (out == NULL || max == 0U) {
        return 0U;
    }
    scan_path(out, max, &count);
    scan_program_files(out, max, &count);
    return count;
}

static bool arg_safe(const char *arg)
{
    if (arg == NULL || !cp_printable(arg)) {
        return false;
    }
    size_t len = 0U;
    while (len < WIN_LINE_CAP && arg[len] != '\0') {
        len++;
    }
    return (bool)(len > 0U && len < WIN_LINE_CAP && arg[len - 1U] != '\\');
}

static void append_quoted(CpText *line, const char *arg)
{
    cp_text_char(line, '"');
    cp_text_add(line, arg);
    cp_text_char(line, '"');
}

static bool append_arg(CpText *line, const char *arg, size_t index)
{
    if (!arg_safe(arg)) {
        return false;
    }
    if (index > 0U) {
        cp_text_char(line, ' ');
    }
    append_quoted(line, arg);
    return true;
}

static bool line_complete(const CpText *line)
{
    if (line == NULL || line->failed) {
        return false;
    }
    return true;
}

static bool build_line(char *buffer, size_t cap, const char *const *argv)
{
    CpText line;
    cp_text_init(&line, buffer, cap);
    for (size_t i = 0U; i < WIN_MAX_ARGS; ++i) {
        if (argv[i] == NULL) {
            return line_complete(&line);
        }
        if (!append_arg(&line, argv[i], i)) {
            return false;
        }
    }
    return false;
}

static HANDLE open_capture_file(void)
{
    char temporary[WIN_PATH_MAX];
    char name[WIN_PATH_MAX];
    DWORD length = GetTempPathA(WIN_PATH_MAX, temporary);
    if (length == 0U || length >= WIN_PATH_MAX || !cp_printable(temporary)) {
        return INVALID_HANDLE_VALUE;
    }
    if (GetTempFileNameA(temporary, "cpl", 0U, name) == 0U) {
        return INVALID_HANDLE_VALUE;
    }
    SECURITY_ATTRIBUTES security = {sizeof security, NULL, TRUE};
    HANDLE handle = CreateFileA(name, GENERIC_READ | GENERIC_WRITE | DELETE,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, &security,
        OPEN_EXISTING, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    if (handle == INVALID_HANDLE_VALUE && DeleteFileA(name) == 0) {
        return INVALID_HANDLE_VALUE;
    }
    return handle;
}

static HANDLE open_nul(void)
{
    SECURITY_ATTRIBUTES security = {sizeof security, NULL, TRUE};
    return CreateFileA("NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                       &security, OPEN_EXISTING, 0U, NULL);
}

static bool start_process(const char *exe, char *line, HANDLE output,
                          HANDLE *job_out, PROCESS_INFORMATION *info)
{
    HANDLE job = CreateJobObjectW(NULL, NULL);
    HANDLE input = open_nul();
    if (job == NULL || input == INVALID_HANDLE_VALUE) {
        close_quiet(job);
        close_quiet(input);
        return false;
    }
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits = {0};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    STARTUPINFOA startup = {0};
    startup.cb = (DWORD)sizeof startup;
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = input;
    startup.hStdOutput = output;
    startup.hStdError = output;
    bool ok = SetInformationJobObject(job, JobObjectExtendedLimitInformation,
        &limits, (DWORD)sizeof limits) != 0;
    if (ok) {
        ok = CreateProcessA(exe, line, NULL, NULL, TRUE,
            CREATE_SUSPENDED | CREATE_NO_WINDOW, NULL, NULL, &startup, info) != 0;
    }
    close_quiet(input);
    if (ok) {
        ok = AssignProcessToJobObject(job, info->hProcess) != 0;
    }
    if (ok) {
        ok = ResumeThread(info->hThread) != (DWORD)-1;
    }
    if (!ok) {
        terminate_quiet(info->hProcess);
        close_quiet(info->hThread);
        close_quiet(info->hProcess);
        close_quiet(job);
        return false;
    }
    *job_out = job;
    return true;
}

static CpSpawnResult wait_process(HANDLE job, PROCESS_INFORMATION *info,
                                  unsigned timeout_ms, int *exit_code)
{
    DWORD waited = WaitForSingleObject(info->hProcess, timeout_ms);
    CpSpawnResult result = CP_SPAWN_OK;
    if (waited == WAIT_TIMEOUT) {
        terminate_quiet(info->hProcess);
        waited = WaitForSingleObject(info->hProcess, 5000U);
        result = waited == WAIT_OBJECT_0 ? CP_SPAWN_TIMEOUT : CP_SPAWN_FAILED;
    } else if (waited != WAIT_OBJECT_0) {
        terminate_quiet(info->hProcess);
        result = CP_SPAWN_FAILED;
    }
    DWORD code = 1U;
    bool got_code = GetExitCodeProcess(info->hProcess, &code) != 0;
    close_quiet(info->hThread);
    close_quiet(info->hProcess);
    close_quiet(job);
    if (!got_code) {
        return CP_SPAWN_FAILED;
    }
    if (result == CP_SPAWN_OK) {
        *exit_code = (int)code;
        if (code != 0U) {
            result = CP_SPAWN_EXIT;
        }
    }
    return result;
}

static CpSpawnResult read_capture(HANDLE handle, char *out, size_t cap,
                                  size_t *out_len, bool *read_ok)
{
    LARGE_INTEGER size = {0};
    LARGE_INTEGER zero = {0};
    if (GetFileSizeEx(handle, &size) == 0 || size.QuadPart < 0) {
        *read_ok = false;
        return CP_SPAWN_FAILED;
    }
    if ((unsigned long long)size.QuadPart >= (unsigned long long)cap) {
        return CP_SPAWN_TOO_LARGE;
    }
    if (SetFilePointerEx(handle, zero, NULL, FILE_BEGIN) == 0) {
        *read_ok = false;
        return CP_SPAWN_FAILED;
    }
    out[0] = '\0';
    *out_len = 0U;
    if (size.QuadPart == 0) {
        return CP_SPAWN_OK;
    }
    DWORD got = 0U;
    if (ReadFile(handle, out, (DWORD)size.QuadPart, &got, NULL) == 0
        || got != (DWORD)size.QuadPart) {
        *read_ok = false;
        return CP_SPAWN_FAILED;
    }
    out[got] = '\0';
    *out_len = (size_t)got;
    return CP_SPAWN_OK;
}

CpSpawnResult cp_platform_spawn_capture(const char *const *argv, unsigned timeout_ms,
    char *out, size_t out_cap, size_t *out_len, int *exit_code)
{
    if (argv == NULL || argv[0] == NULL || out == NULL || out_len == NULL
        || exit_code == NULL || out_cap == 0U || timeout_ms < CP_MIN_TIMEOUT_MS
        || timeout_ms > CP_MAX_TIMEOUT_MS || !cp_platform_is_absolute(argv[0])) {
        return CP_SPAWN_FAILED;
    }
    out_len[0] = 0U;
    out[0] = '\0';
    exit_code[0] = 0;
    char line[WIN_LINE_CAP];
    if (!build_line(line, sizeof line, argv)) {
        return CP_SPAWN_FAILED;
    }
    HANDLE output = open_capture_file();
    if (output == INVALID_HANDLE_VALUE) {
        return CP_SPAWN_FAILED;
    }
    PROCESS_INFORMATION info = {0};
    HANDLE job = NULL;
    if (!start_process(argv[0], line, output, &job, &info)) {
        close_quiet(output);
        return CP_SPAWN_FAILED;
    }
    CpSpawnResult result = wait_process(job, &info, timeout_ms, exit_code);
    if (result == CP_SPAWN_OK || result == CP_SPAWN_EXIT) {
        bool read_ok = true;
        CpSpawnResult read_res = read_capture(output, out, out_cap, out_len, &read_ok);
        if (!read_ok || read_res != CP_SPAWN_OK) {
            result = read_res;
        }
    }
    close_quiet(output);
    return result;
}
