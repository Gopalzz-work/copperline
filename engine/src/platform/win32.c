#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winternl.h>
#include <aclapi.h>
#include <wchar.h>
#ifdef COPPERLINE_TEST_FAULTS
#include <winioctl.h>
#endif
#include "platform.h"
#include "../status.h"
#include "../text.h"

#ifdef COPPERLINE_COMPILER_MSVC
/* The Windows SDK winternl.h omits this ntdll routine and its information
 * class enumerator. Declare the documented ABI used by the handle-rooted
 * rename with replace-if-exists disabled. */
NTSTATUS NTAPI NtSetInformationFile(HANDLE file_handle,
    PIO_STATUS_BLOCK io_status, PVOID file_information, ULONG length,
    ULONG information_class);
enum { WIN_FILE_RENAME_INFORMATION = 10 };
#endif

enum {
    WIN_PATH_MAX = CP_PATH_CAP,
    /* Maximum NULL-terminated vector entries including argv[0]. */
    WIN_MAX_ARGS = CP_CHILD_MAX_ARGS,
    WIN_LINE_CAP = 8192,
    WIN_FINAL_CAP = 4096
};

typedef struct {
    DWORD volume;
    DWORD high;
    DWORD low;
} WinFileId;

static void close_quiet(HANDLE handle);
static bool path_file_id(const char *path, WinFileId *id);
static bool ids_equal(const WinFileId *left, const WinFileId *right);
static bool ancestor_matches(const char *resolved, const WinFileId *root_id);
static bool win_identity_from_handle(HANDLE handle, CpDirIdentity *id,
                                     bool require_real_dir);
static bool dir_identity_equal(const CpDirIdentity *left,
                               const CpDirIdentity *right);
static bool win_open_owned_at(HANDLE parent, const wchar_t *name,
                              const CpDirIdentity *owned, HANDLE *out);
static bool win_name_absent_at(HANDLE parent, const wchar_t *name);

#ifdef COPPERLINE_TEST_WINDOWS
static unsigned cp_test_file_closes; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static unsigned cp_test_file_read_failures; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static unsigned cp_test_file_close_failures; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static void (*cp_test_capture_hook)(void); // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

void cp_test_reset_file_close_count(void);
unsigned cp_test_file_close_count(void);
void cp_test_fail_next_file_read(void);
void cp_test_fail_next_file_close(void);
void cp_test_set_capture_hook(void (*hook)(void));

void cp_test_reset_file_close_count(void)
{
    cp_test_file_closes = 0U;
    cp_test_file_read_failures = 0U;
    cp_test_file_close_failures = 0U;
}

void cp_test_fail_next_file_read(void)
{
    cp_test_file_read_failures = 1U;
}

void cp_test_fail_next_file_close(void)
{
    cp_test_file_close_failures = 1U;
}

unsigned cp_test_file_close_count(void)
{
    return cp_test_file_closes;
}

void cp_test_set_capture_hook(void (*hook)(void))
{
    cp_test_capture_hook = hook;
}

static void run_capture_hook(void)
{
    if (cp_test_capture_hook != NULL) {
        cp_test_capture_hook();
    }
}
#else
static void run_capture_hook(void)
{
}
#endif

#ifdef COPPERLINE_TEST_FAULTS
enum { CP_TEST_CLOSE_SPEC_CAP = 192U };
static unsigned cp_test_close_matches; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static void (*cp_test_fs_hook)(int event); // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static unsigned cp_test_flush_failures; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

void cp_test_fail_next_flush(void)
{
    cp_test_flush_failures = 1U;
}

void cp_test_set_fs_hook(void (*hook)(int event))
{
    cp_test_fs_hook = hook;
}

static void run_fs_hook(int event)
{
    if (cp_test_fs_hook != NULL) {
        cp_test_fs_hook(event);
    }
}

static bool win_text_ends_with(const char *text, const char *suffix)
{
    size_t text_len = 0U;
    size_t suffix_len = 0U;
    while (text[text_len] != '\0') {
        text_len++;
    }
    while (suffix[suffix_len] != '\0') {
        suffix_len++;
    }
    if (text_len < suffix_len) {
        return false;
    }
    for (size_t i = 0U; i < suffix_len; ++i) {
        if (text[text_len - suffix_len + i] != suffix[i]) {
            return false;
        }
    }
    return true;
}

typedef struct {
    ULONG tag;
    USHORT data_length;
    USHORT reserved;
    USHORT substitute_offset;
    USHORT substitute_length;
    USHORT print_offset;
    USHORT print_length;
    wchar_t path[CP_PATH_CAP + 16U];
} WinTestMountPoint;

static bool test_wide_copy(const char *text, wchar_t out[CP_PATH_CAP])
{
    if (text == NULL) {
        return false;
    }
    size_t i = 0U;
    for (; i + 1U < CP_PATH_CAP && text[i] != '\0'; ++i) {
        char c = text[i] == '/' ? '\\' : text[i];
        out[i] = (wchar_t)(unsigned char)c;
    }
    out[i] = L'\0';
    return (bool)(text[i] == '\0');
}

static bool test_fill_mount_data(WinTestMountPoint *buffer,
                                 const wchar_t *substitute,
                                 const wchar_t *target)
{
    size_t sub_chars = wcslen(substitute);
    size_t print_chars = wcslen(target);
    size_t sub_len = sub_chars * sizeof(wchar_t);
    size_t print_len = print_chars * sizeof(wchar_t);
    size_t path_offset = sub_len + sizeof(wchar_t);
    size_t offset_chars = sub_chars + 1U;
    if (path_offset + print_len + sizeof(wchar_t) > sizeof buffer->path
        || sub_len > 0xFFFFU || print_len > 0xFFF0U) {
        return false;
    }
    buffer->tag = IO_REPARSE_TAG_MOUNT_POINT;
    buffer->substitute_offset = 0U;
    buffer->substitute_length = (USHORT)sub_len;
    buffer->print_offset = (USHORT)path_offset;
    buffer->print_length = (USHORT)print_len;
    buffer->data_length = (USHORT)(8U + path_offset + print_len
                                   + sizeof(wchar_t));
    for (size_t i = 0U; i < sub_chars; ++i) {
        buffer->path[i] = substitute[i];
    }
    for (size_t i = 0U; i < print_chars; ++i) {
        buffer->path[offset_chars + i] = target[i];
    }
    return true;
}

static bool test_create_junction(const char *link_path, const char *target_path)
{
    wchar_t link_wide[CP_PATH_CAP] = {0};
    wchar_t target_wide[CP_PATH_CAP] = {0};
    wchar_t substitute[CP_PATH_CAP + 8U] = {0};
    if (!test_wide_copy(link_path, link_wide)
        || !test_wide_copy(target_path, target_wide)) {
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
    WinTestMountPoint buffer = {0};
    if (!test_fill_mount_data(&buffer, substitute, target_wide)) {
        return false;
    }
    HANDLE handle = CreateFileW(link_wide, GENERIC_WRITE, 0U, NULL,
        OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS,
        NULL);
    if (handle == INVALID_HANDLE_VALUE) {
        return false;
    }
    DWORD returned = 0U;
    BOOL ok = DeviceIoControl(handle, FSCTL_SET_REPARSE_POINT, &buffer,
        (DWORD)(8U + (size_t)buffer.data_length), NULL, 0U, &returned, NULL);
    bool closed = CloseHandle(handle) != 0;
    return (bool)(ok != 0 && closed);
}

static void test_maybe_swap_root(const char *directory)
{
    char aside[CP_PATH_CAP];
    if (directory == NULL || !win_text_ends_with(directory, ".copperline-stage")) {
        return;
    }
    if (cp_platform_env_get("COPPERLINE_TEST_CLEANUP_RENAME_ROOT", aside,
                            sizeof aside) == CP_ENV_OK
        && cp_platform_path_kind(aside) == CP_FS_NONE) {
        if (MoveFileExA(directory, aside, 0U) != 0) {
            return;
        }
    }
    if (cp_platform_env_get("COPPERLINE_TEST_CLEANUP_SWAP_ROOT", aside,
                            sizeof aside) != CP_ENV_OK
        || cp_platform_path_kind(aside) != CP_FS_NONE) {
        return;
    }
    if (MoveFileExA(directory, aside, 0U) == 0
        || CreateDirectoryA(directory, NULL) == 0) {
        return;
    }
    char keep[CP_PATH_CAP];
    if (!cp_path_join(keep, directory, "keep.txt")) {
        return;
    }
    HANDLE handle = CreateFileA(keep, GENERIC_WRITE, 0U, NULL, CREATE_ALWAYS,
                                FILE_ATTRIBUTE_NORMAL, NULL);
    if (handle == INVALID_HANDLE_VALUE) {
        return;
    }
    DWORD wrote = 0U;
    if (WriteFile(handle, "keep\n", 5U, &wrote, NULL) == 0 || wrote != 5U) {
        close_quiet(handle);
        return;
    }
    if (CloseHandle(handle) == 0) {
        return;
    }
}

void cp_test_stage_env_swap(const char *stage_path, const char *swap_var)
{
    char aside[CP_PATH_CAP] = {0};
    char target[CP_PATH_CAP] = {0};
    if (stage_path == NULL || swap_var == NULL
        || cp_platform_env_get(swap_var, aside, sizeof aside) != CP_ENV_OK
        || cp_platform_entry_kind(aside) != CP_ENTRY_NONE) {
        return;
    }
    if (MoveFileExA(stage_path, aside, 0U) == 0
        || CreateDirectoryA(stage_path, NULL) == 0) {
        return;
    }
    if (cp_platform_env_get("COPPERLINE_TEST_STAGE_SWAP_TARGET", target,
                            sizeof target) == CP_ENV_OK) {
        if (!test_create_junction(stage_path, target)) {
            return;
        }
    }
}

bool cp_test_stage_env_identity_fail(const char *stage_path,
                                     const char *fail_var)
{
    char aside[CP_PATH_CAP] = {0};
    if (stage_path == NULL || fail_var == NULL
        || cp_platform_env_get(fail_var, aside, sizeof aside) != CP_ENV_OK) {
        return false;
    }
    if (!cp_text_is(aside, "1") && cp_platform_entry_kind(aside) == CP_ENTRY_NONE) {
        if (MoveFileExA(stage_path, aside, 0U) != 0
            && CreateDirectoryA(stage_path, NULL) == 0) {
            return true;
        }
    }
    return true;
}

static bool close_spec_prefix(const char *spec, const char *role, size_t len)
{
    for (size_t i = 0U; i < len; ++i) {
        if (spec[i] != role[i]) {
            return false;
        }
    }
    return (bool)(spec[len] == '\0' || spec[len] == ':');
}

static bool close_spec_count(const char *text, unsigned *count)
{
    unsigned value = 0U;
    size_t digits = 0U;
    for (; text[digits] >= '0' && text[digits] <= '9'; ++digits) {
        value = value * 10U + (unsigned)(text[digits] - '0');
        if (value > 10000U) {
            return false;
        }
    }
    if (digits == 0U || text[digits] != '\0' || value == 0U) {
        return false;
    }
    *count = value;
    return true;
}

static bool close_spec_name(const char *src, char name[CP_NAME_CAP], size_t *pos)
{
    size_t at = *pos;
    size_t len = 0U;
    while (src[at] != '\0' && src[at] != ':') {
        if (len + 1U >= CP_NAME_CAP) {
            return false;
        }
        name[len] = src[at];
        len++;
        at++;
    }
    name[len] = '\0';
    *pos = at;
    return true;
}

static bool close_spec_role(const char *spec, const CpPlatformFile *file,
                            size_t *pos)
{
    const char *role = file->writable ? "destination" : "source";
    size_t role_len = file->writable ? 11U : 6U;
    if (!close_spec_prefix(spec, role, role_len)) {
        return false;
    }
    *pos = role_len;
    return true;
}

static bool close_spec_parse(const char *spec, size_t pos,
                             const CpPlatformFile *file, unsigned *wanted)
{
    *wanted = 1U;
    if (spec[pos] == '\0') {
        return true;
    }
    if (spec[pos] != ':') {
        return false;
    }
    pos++;
    char name[CP_NAME_CAP] = {0};
    if (!close_spec_name(spec, name, &pos)) {
        return false;
    }
    if (spec[pos] == ':') {
        pos++;
        if (!close_spec_count(&spec[pos], wanted)) {
            return false;
        }
    } else if (spec[pos] != '\0') {
        return false;
    }
    return (bool)(name[0] == '\0' || cp_text_is(file->name, name));
}

static bool close_fault(const CpPlatformFile *file)
{
    char spec[CP_TEST_CLOSE_SPEC_CAP] = {0};
    if (file == NULL || cp_platform_env_get("COPPERLINE_TEST_FAIL_CLOSE", spec,
                                            sizeof spec) != CP_ENV_OK) {
        return false;
    }
    size_t pos = 0U;
    unsigned wanted = 1U;
    if (!close_spec_role(spec, file, &pos)
        || !close_spec_parse(spec, pos, file, &wanted)) {
        return false;
    }
    cp_test_close_matches++;
    return cp_test_close_matches == wanted;
}
#endif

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

static char slash_char(char c)
{
    return c == '\\' ? '/' : c;
}

static char lower_slash(char c)
{
    char value = slash_char(c);
    return (char)(value >= 'A' && value <= 'Z' ? value + ('a' - 'A') : value);
}

static wchar_t wide_lower(wchar_t c)
{
    return (wchar_t)(c >= L'A' && c <= L'Z' ? c + (L'a' - L'A') : c);
}

static bool wide_prefix_unc(const wchar_t *full)
{
    static const wchar_t expected[4] = {L'U', L'N', L'C', L'\\'};
    for (size_t i = 0U; i < 4U; ++i) {
        if (wide_lower(full[4U + i]) != wide_lower(expected[i])) {
            return false;
        }
    }
    return true;
}

static bool normalize_final_unc(const wchar_t *full, DWORD count,
                                char out[CP_PATH_CAP])
{
    size_t pos = 2U;
    if (count <= 8U || pos >= CP_PATH_CAP) {
        return false;
    }
    out[0] = '/';
    out[1] = '/';
    for (DWORD i = 8U; i < count; ++i) {
        wchar_t wide = full[i];
        if (wide < 32 || wide > 126 || wide == L'"') {
            return false;
        }
        if (pos + 1U >= CP_PATH_CAP) {
            return false;
        }
        out[pos] = wide == L'\\' ? '/' : (char)wide;
        pos++;
    }
    out[pos] = '\0';
    return cp_platform_is_absolute(out);
}

static bool normalize_final_path(const wchar_t *full, DWORD count,
                                 char out[CP_PATH_CAP])
{
    if (full == NULL || out == NULL || count < 7U || count >= WIN_FINAL_CAP
        || full[0] != L'\\' || full[1] != L'\\' || full[2] != L'?'
        || full[3] != L'\\') {
        return false;
    }
    if (count > 7U && wide_prefix_unc(full)) {
        return normalize_final_unc(full, count, out);
    }
    if (full[5] != L':' || full[4] < 32 || full[4] > 126 || full[4] == L'"'
        || (size_t)(count - 4U) >= CP_PATH_CAP) {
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

#ifdef COPPERLINE_TEST_WINDOWS
bool cp_test_normalize_final_path(const wchar_t *full, size_t count,
                                  char out[CP_PATH_CAP]);
bool cp_test_normalize_final_path(const wchar_t *full, size_t count,
                                  char out[CP_PATH_CAP])
{
    if (full == NULL || out == NULL || count > (size_t)0xFFFFFFFFU) {
        return false;
    }
    return normalize_final_path(full, (DWORD)count, out);
}
#endif

bool cp_platform_path_ok(const char *path)
{
    return cp_printable(path);
}

bool cp_platform_arguments_ok(void)
{
    enum { MAX_COMMAND_LINE = 32768 };
    const wchar_t *line = GetCommandLineW();
    if (line == NULL) {
        return false;
    }
    /* Skip the program name: its directory can have any name. */
    bool quoted = false;
    size_t at = 0U;
    while (at < (size_t)MAX_COMMAND_LINE && line[at] != L'\0'
           && (quoted || (line[at] != L' ' && line[at] != L'\t'))) {
        quoted = (bool)(quoted != (line[at] == L'"'));
        at++;
    }
    while (at < (size_t)MAX_COMMAND_LINE && line[at] != L'\0') {
        if (line[at] > (wchar_t)126) {
            return false;
        }
        at++;
    }
    return (bool)(at < (size_t)MAX_COMMAND_LINE);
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

bool cp_platform_is_path_separator(char c)
{
    return (bool)(c == '/' || c == '\\');
}

bool cp_platform_is_absolute(const char *path)
{
    if (!cp_printable(path)) {
        return false;
    }
    if ((path[0] == '\\' || path[0] == '/') && (path[1] == '\\' || path[1] == '/')) {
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
    wchar_t full[WIN_FINAL_CAP];
    DWORD count = GetFinalPathNameByHandleW(handle, full, WIN_FINAL_CAP,
                                            FILE_NAME_NORMALIZED);
    bool closed = CloseHandle(handle) != 0;
    if (!closed || count == 0U || count >= WIN_FINAL_CAP) {
        return false;
    }
    return normalize_final_path(full, count, out);
}

static bool same_path_text(const char *left, const char *right, bool fold) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (left == NULL || right == NULL || left[0] == '\0' || right[0] == '\0') {
        return false;
    }
    for (size_t i = 0U; i < CP_PATH_CAP; ++i) {
        char a = fold ? lower_slash(left[i]) : slash_char(left[i]);
        char b = fold ? lower_slash(right[i]) : slash_char(right[i]);
        if (a != b) {
            return false;
        }
        if (a == '\0') {
            return true;
        }
    }
    return false;
}

bool cp_platform_paths_equal(const char *left, const char *right)
{
    if (same_path_text(left, right, false)) {
        return true;
    }
    if (!same_path_text(left, right, true)) {
        return false;
    }
    WinFileId left_id;
    WinFileId right_id;
    return (bool)(path_file_id(left, &left_id) && path_file_id(right, &right_id)
                  && ids_equal(&left_id, &right_id));
}

static bool path_prefix_within(const char *root, const char *path, bool fold) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t i = 0U;
    for (; root[i] != '\0'; ++i) {
        if (path[i] == '\0') {
            return false;
        }
        char rc = fold ? lower_slash(root[i]) : slash_char(root[i]);
        char pc = fold ? lower_slash(path[i]) : slash_char(path[i]);
        if (rc != pc) {
            return false;
        }
    }
    char next = fold ? lower_slash(path[i]) : slash_char(path[i]);
    char prev = fold ? lower_slash(root[i - 1U]) : slash_char(root[i - 1U]);
    return (bool)(next == '\0' || next == '/' || prev == '/');
}

bool cp_platform_is_within(const char *root, const char *path)
{
    if (root == NULL || path == NULL || root[0] == '\0') {
        return false;
    }
    if (path_prefix_within(root, path, false)) {
        return true;
    }
    if (!path_prefix_within(root, path, true)) {
        return false;
    }
    WinFileId root_id;
    return (bool)(path_file_id(root, &root_id)
                  && ancestor_matches(path, &root_id));
}

CpEnvResult cp_platform_env_get(const char *key, char *out, size_t cap)
{
    if (key == NULL || out == NULL || cap == 0U || cap > 65535U) {
        return CP_ENV_ABSENT;
    }
    SetLastError(ERROR_SUCCESS);
    DWORD count = GetEnvironmentVariableA(key, out, (DWORD)cap);
    if (count == 0U) {
        const DWORD error = GetLastError();
        out[0] = '\0';
        /* An empty value has no error. Windows cannot read a value of 32767 or
         * more characters, and it then gives another error. */
        return error == ERROR_SUCCESS || error == ERROR_ENVVAR_NOT_FOUND
            ? CP_ENV_ABSENT : CP_ENV_OVER_LIMIT;
    }
    if (count >= (DWORD)cap) {
        out[0] = '\0';
        return CP_ENV_OVER_LIMIT;
    }
    return out[0] != '\0' ? CP_ENV_OK : CP_ENV_ABSENT;
}

bool cp_platform_env_exists(const char *key)
{
    return (bool)(key != NULL && GetEnvironmentVariableA(key, NULL, 0U) != 0U);
}

const char *cp_platform_utf8_locale(void)
{
    return "C.UTF-8";
}

bool cp_platform_env_set(const char *key, const char *value) // NOLINT(bugprone-easily-swappable-parameters)
{
    return (bool)(key != NULL && key[0] != '\0'
                  && (SetEnvironmentVariableA(key, value) != 0
                      || (value == NULL
                          && GetLastError() == ERROR_ENVVAR_NOT_FOUND)));
}

bool cp_platform_temp_directory(char out[CP_PATH_CAP])
{
    char temporary[MAX_PATH + 1] = {0};
    DWORD length = GetTempPathA((DWORD)sizeof temporary, temporary);
    return (bool)(length > 0U && length < (DWORD)sizeof temporary
                  && cp_printable(temporary)
                  && cp_platform_canonical(out, temporary));
}

bool cp_platform_clock_ms(uint64_t *now)
{
    if (now == NULL) {
        return false;
    }
    *now = (uint64_t)GetTickCount64();
    return true;
}

/* Windows has no SIGPIPE. A write to a closed pipe already returns an error. */
bool cp_platform_output_init(void)
{
    return true;
}

static bool stream_open(DWORD name)
{
    HANDLE handle = GetStdHandle(name);
    return (bool)(handle != NULL && handle != INVALID_HANDLE_VALUE);
}

bool cp_platform_stdin_open(void)
{
    return stream_open(STD_INPUT_HANDLE);
}

bool cp_platform_stdout_open(void)
{
    return stream_open(STD_OUTPUT_HANDLE);
}

/* True when a read cannot block, or when the pipe has ended. */
static bool stdin_ready(HANDLE handle, DWORD type)
{
    if (type == FILE_TYPE_DISK) {
        return true;
    }
    if (type != FILE_TYPE_PIPE) {
        return false;
    }
    DWORD available = 0U;
    if (PeekNamedPipe(handle, NULL, 0U, NULL, &available, NULL) == 0) {
        return true;
    }
    return (bool)(available > 0U);
}

/* ReadFile and WriteFile do not change line ends, so the streams are binary. */
CpStreamStatus cp_platform_stdin_read(char *buffer, size_t cap, bool wait,
                                      size_t *got)
{
    if (buffer == NULL || cap == 0U || cap > (size_t)0x7FFFFFFFU
        || got == NULL) {
        return CP_STREAM_ERROR;
    }
    *got = 0U;
    HANDLE handle = GetStdHandle(STD_INPUT_HANDLE);
    if (handle == NULL || handle == INVALID_HANDLE_VALUE) {
        return CP_STREAM_ERROR;
    }
    DWORD type = GetFileType(handle);
    if (!wait && !stdin_ready(handle, type)) {
        return CP_STREAM_EMPTY;
    }
    DWORD count = 0U;
    if (ReadFile(handle, buffer, (DWORD)cap, &count, NULL) == 0) {
        DWORD error = GetLastError();
        if (error == ERROR_NO_DATA) {
            Sleep(1U);
            return CP_STREAM_EMPTY;
        }
        return (error == ERROR_BROKEN_PIPE || error == ERROR_HANDLE_EOF)
            ? CP_STREAM_END : CP_STREAM_ERROR;
    }
    if (count == 0U) {
        return type == FILE_TYPE_PIPE ? CP_STREAM_EMPTY : CP_STREAM_END;
    }
    *got = (size_t)count;
    return CP_STREAM_DATA;
}

bool cp_platform_stdout_write(const char *data, size_t len)
{
    HANDLE handle = GetStdHandle(STD_OUTPUT_HANDLE);
    if ((data == NULL && len != 0U) || handle == NULL
        || handle == INVALID_HANDLE_VALUE) {
        return false;
    }
    size_t offset = 0U;
    unsigned stalled = 0U;
    while (offset < len) {
        size_t rest = len - offset;
        DWORD part = 0U;
        if (WriteFile(handle, data + offset,
                      (DWORD)(rest > 4096U ? 4096U : rest), &part, NULL) == 0) {
            return false;
        }
        if (part > 0U) {
            offset += (size_t)part;
            stalled = 0U;
            continue;
        }
        stalled++;
        if (stalled >= (unsigned)CP_STREAM_STALL_MS) {
            return false;
        }
        Sleep(1U);
    }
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
        || !cp_printable(path) || !cp_platform_is_absolute(path)
        || !cp_platform_canonical(canonical_path, path)) {
        return;
    }
    for (size_t i = 0U; i < *count; ++i) {
        if (cp_platform_paths_equal(out[i].path, canonical_path)) {
            return;
        }
    }
    if (!cp_copy(out[*count].path, CP_PATH_CAP, canonical_path)
        || !cp_copy(out[*count].invoke_path, CP_PATH_CAP, path)
        || !cp_copy(out[*count].source, sizeof out[*count].source, source)) {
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

static void mark_limit(bool *flag)
{
    if (flag != NULL) {
        *flag = true;
    }
}

static bool path_scan_step(CpDiscoveredCli *out, size_t max, size_t *count,
                           const char *value, size_t start, size_t end,
                           size_t *scanned, bool *limit_exceeded)
{
    if (end <= start) {
        return false;
    }
    if (*scanned >= (size_t)CP_MAX_PATH_ENTRIES) {
        mark_limit(limit_exceeded);
        return true;
    }
    try_path_entry(out, max, count, value, start, end);
    (*scanned)++;
    return false;
}

static void scan_path(char value[CP_PATH_LIST_CAP], CpDiscoveredCli *out,
                      size_t max, size_t *count, bool *limit_exceeded)
{
    CpEnvResult env = cp_platform_env_get("PATH", value,
                                          (size_t)CP_PATH_LIST_CAP);
    if (env == CP_ENV_OVER_LIMIT) {
        mark_limit(limit_exceeded);
        return;
    }
    if (env != CP_ENV_OK) {
        return;
    }
    size_t start = 0U;
    size_t scanned = 0U;
    for (size_t i = 0U; i < (size_t)CP_PATH_LIST_CAP; ++i) {
        char c = value[i];
        if (c != ';' && c != '\0') {
            continue;
        }
        if (path_scan_step(out, max, count, value, start, i, &scanned,
                           limit_exceeded)) {
            return;
        }
        if (c == '\0') {
            return;
        }
        start = i + 1U;
    }
}

static bool find_next_ok(HANDLE find, WIN32_FIND_DATAA *entry,
                         CpNameScan *scan)
{
    if (FindNextFileA(find, entry) != 0) {
        return true;
    }
    if (GetLastError() != ERROR_NO_MORE_FILES) {
        cp_name_scan_fail(scan);
    }
    return false;
}

static void collect_find_names(HANDLE find, WIN32_FIND_DATAA *entry,
                               char names[][CP_NAME_CAP], size_t max,
                               CpNameScan *scan)
{
    while (cp_name_scan_add(scan, entry->cFileName, names, max)) {
        if (!find_next_ok(find, entry, scan)) {
            break;
        }
    }
}

CpScanStatus cp_platform_list_matching(const char *directory, const char *suffix, // NOLINT(bugprone-easily-swappable-parameters)
                                       char names[][CP_NAME_CAP], size_t max,
                                       size_t *count)
{
    char pattern[CP_PATH_CAP];
    if (count != NULL) {
        *count = 0U;
    }
    if (directory == NULL || names == NULL || max == 0U
        || !cp_path_join(pattern, directory, "*")) {
        return CP_SCAN_ERROR;
    }
    WIN32_FIND_DATAA entry;
    HANDLE find = FindFirstFileA(pattern, &entry);
    if (find == INVALID_HANDLE_VALUE) {
        DWORD error = GetLastError();
        return (error == ERROR_FILE_NOT_FOUND || error == ERROR_NO_MORE_FILES)
            ? CP_SCAN_OK : CP_SCAN_ERROR;
    }
    CpNameScan scan;
    cp_name_scan_init(&scan);
    scan.suffix = suffix;
    collect_find_names(find, &entry, names, max, &scan);
    if (!FindClose(find)) {
        cp_name_scan_fail(&scan);
    }
    CpScanStatus status = cp_name_scan_status(&scan);
    if (status == CP_SCAN_OK) {
        cp_name_sort(names, scan.count);
        if (count != NULL) {
            *count = scan.count;
        }
    }
    return status;
}

CpScanStatus cp_platform_list_names(const char *directory,
                                    char names[][CP_NAME_CAP], size_t max,
                                    size_t *count)
{
    return cp_platform_list_matching(directory, NULL, names, max, count);
}

static void scan_program_files(CpDiscoveryWork *work, CpDiscoveredCli *out,
                               size_t max, size_t *count,
                               bool *limit_exceeded, bool *scan_error) // NOLINT(bugprone-easily-swappable-parameters)
{
    char *base = work->text;
    char root[CP_PATH_CAP];
    char candidate[CP_PATH_CAP];
    CpEnvResult env = cp_platform_env_get("ProgramFiles", base,
                                          (size_t)CP_ENV_CAP);
    if (env == CP_ENV_OVER_LIMIT) {
        mark_limit(limit_exceeded);
        return;
    }
    if (env != CP_ENV_OK || !cp_platform_is_absolute(base)
        || !cp_path_join(root, base, "KiCad")) {
        return;
    }
    if (cp_path_join(candidate, root, "bin/kicad-cli.exe")
        && cp_platform_path_kind(candidate) == CP_FS_FILE) {
        add_found(out, max, count, candidate, true);
    }
    if (cp_platform_path_kind(root) != CP_FS_DIR) {
        return;
    }
    size_t listed = 0U;
    CpScanStatus status = cp_platform_list_names(root, work->names,
                                                 CP_MAX_SCAN_ENTRIES, &listed);
    if (status == CP_SCAN_TRUNCATED) {
        mark_limit(limit_exceeded);
        return;
    }
    if (status == CP_SCAN_ERROR) {
        if (scan_error != NULL) {
            *scan_error = true;
        }
        return;
    }
    for (size_t i = 0U; i < listed; ++i) {
        char directory[CP_PATH_CAP];
        if (cp_path_join(directory, root, work->names[i])
            && cp_path_join(candidate, directory, "bin/kicad-cli.exe")
            && cp_platform_path_kind(candidate) == CP_FS_FILE) {
            add_found(out, max, count, candidate, true);
        }
    }
}

size_t cp_platform_discover_kicad(CpDiscoveryWork *work, CpDiscoveredCli *out,
                                  size_t max,
                                  bool *limit_exceeded, bool *scan_error)
{
    size_t count = 0U;
    if (limit_exceeded != NULL) {
        *limit_exceeded = false;
    }
    if (scan_error != NULL) {
        *scan_error = false;
    }
    if (work == NULL || out == NULL || max == 0U) {
        return 0U;
    }
    scan_path(work->text, out, max, &count, limit_exceeded);
    if (limit_exceeded != NULL && *limit_exceeded) {
        return count;
    }
    scan_program_files(work, out, max, &count, limit_exceeded, scan_error);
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
    for (size_t i = 0U; i <= WIN_MAX_ARGS; ++i) {
        if (argv[i] == NULL) {
            return (bool)(i > 0U && line_complete(&line));
        }
        if (i == WIN_MAX_ARGS || !append_arg(&line, argv[i], i)) {
            return false;
        }
    }
    return false;
}

static void to_win_path(char out[CP_PATH_CAP], const char *path)
{
    size_t i = 0U;
    for (; i + 1U < CP_PATH_CAP && path[i] != '\0'; ++i) {
        out[i] = path[i] == '/' ? '\\' : path[i];
    }
    out[i] = '\0';
}

static bool path_file_id(const char *path, WinFileId *id)
{
    char win[CP_PATH_CAP];
    to_win_path(win, path);
    HANDLE handle = CreateFileA(win, 0U,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
        OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (handle == INVALID_HANDLE_VALUE) {
        return false;
    }
    BY_HANDLE_FILE_INFORMATION info;
    bool ok = GetFileInformationByHandle(handle, &info) != 0;
    if (CloseHandle(handle) == 0) {
        ok = false;
    }
    if (!ok) {
        return false;
    }
    id->volume = info.dwVolumeSerialNumber;
    id->high = info.nFileIndexHigh;
    id->low = info.nFileIndexLow;
    return true;
}

static bool ids_equal(const WinFileId *left, const WinFileId *right)
{
    return (bool)(left->volume == right->volume && left->high == right->high
                  && left->low == right->low);
}

static bool ancestor_matches(const char *resolved, const WinFileId *root_id)
{
    char current[CP_PATH_CAP];
    if (!cp_copy(current, sizeof current, resolved)) {
        return false;
    }
    for (unsigned step = 0U; step < CP_PATH_CAP; ++step) {
        WinFileId id;
        if (path_file_id(current, &id) && ids_equal(&id, root_id)) {
            return true;
        }
        size_t len = 0U;
        while (current[len] != '\0' && len < CP_PATH_CAP) {
            len++;
        }
        size_t cut = len;
        while (cut > 0U && current[cut - 1U] != '/') {
            cut--;
        }
        if (cut == 0U) {
            return false;
        }
        size_t slash = cut - 1U;
        if (slash == 0U || (slash == 2U && current[1] == ':')) {
            return false;
        }
        current[slash] = '\0';
    }
    return false;
}

static bool path_in_forbidden(const char *forbidden, const char *resolved)
{
    if (forbidden == NULL || forbidden[0] == '\0' || resolved == NULL) {
        return false;
    }
    if (cp_platform_path_kind(forbidden) != CP_FS_DIR) {
        return false;
    }
    char canonical[CP_PATH_CAP];
    if (!cp_platform_canonical(canonical, forbidden)) {
        return true;
    }
    if (cp_platform_is_within(canonical, resolved)) {
        return true;
    }
    WinFileId root_id;
    if (!path_file_id(canonical, &root_id)) {
        return true;
    }
    return ancestor_matches(resolved, &root_id);
}

static HANDLE open_temp_directory(const char *temporary)
{
    return CreateFileA(temporary,
        FILE_LIST_DIRECTORY | FILE_ADD_FILE | FILE_TRAVERSE
            | FILE_READ_ATTRIBUTES | SYNCHRONIZE,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
        OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
}

static bool temp_directory_safe(HANDLE dir, const char *project_root,
                                const char *library_root) // NOLINT(bugprone-easily-swappable-parameters)
{
    BY_HANDLE_FILE_INFORMATION info;
    if (GetFileInformationByHandle(dir, &info) == 0
        || (info.dwFileAttributes & (DWORD)FILE_ATTRIBUTE_DIRECTORY) == 0U) {
        return false;
    }
    wchar_t full[WIN_FINAL_CAP];
    DWORD count = GetFinalPathNameByHandleW(dir, full, WIN_FINAL_CAP,
                                            FILE_NAME_NORMALIZED);
    char resolved[CP_PATH_CAP];
    if (count == 0U || count >= WIN_FINAL_CAP
        || !normalize_final_path(full, count, resolved)) {
        return false;
    }
    return (bool)(!path_in_forbidden(project_root, resolved)
                  && !path_in_forbidden(library_root, resolved));
}

static USHORT capture_name_for(unsigned attempt, wchar_t out[32])
{
    static const wchar_t hex[] = L"0123456789abcdef";
    unsigned long long value = (unsigned long long)GetCurrentProcessId();
    value ^= GetTickCount64() * 1099511628211ULL;
    value += (unsigned long long)attempt * 2654435761ULL;
    size_t pos = 0U;
    out[pos++] = L'c';
    out[pos++] = L'p';
    out[pos++] = L'l';
    for (unsigned i = 0U; i < 16U; ++i) {
        unsigned shift = (15U - i) * 4U;
        size_t index = (size_t)((value >> shift) & 0xFULL);
        out[pos++] = hex[index];
    }
    out[pos] = L'\0';
    return (USHORT)(pos * sizeof(wchar_t));
}

static HANDLE create_relative_capture(HANDLE dir, ULONG share)
{
    for (unsigned attempt = 0U; attempt < 32U; ++attempt) {
        wchar_t name[32];
        USHORT byte_len = capture_name_for(attempt, name);
        UNICODE_STRING relative;
        relative.Length = byte_len;
        relative.MaximumLength = (USHORT)(byte_len + sizeof(wchar_t));
        relative.Buffer = name;
        OBJECT_ATTRIBUTES attributes;
        InitializeObjectAttributes(&attributes, &relative,
                                   OBJ_INHERIT | OBJ_CASE_INSENSITIVE, dir, NULL);
        IO_STATUS_BLOCK iosb = {0};
        HANDLE handle = INVALID_HANDLE_VALUE;
        NTSTATUS status = NtCreateFile(&handle,
            (ACCESS_MASK)(GENERIC_READ | GENERIC_WRITE | DELETE | SYNCHRONIZE
                          | FILE_READ_ATTRIBUTES),
            &attributes, &iosb, NULL, (ULONG)FILE_ATTRIBUTE_TEMPORARY,
            share, (ULONG)FILE_CREATE,
            (ULONG)(FILE_NON_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT
                    | FILE_DELETE_ON_CLOSE),
            NULL, 0U);
        if (NT_SUCCESS(status) && handle != NULL && handle != INVALID_HANDLE_VALUE) {
            return handle;
        }
    }
    return INVALID_HANDLE_VALUE;
}

/* share is 0 when no other program can open the file. */
static HANDLE open_capture_file(const char *project_root,
                                const char *library_root, ULONG share)
{
    char temporary[WIN_PATH_MAX];
    DWORD length = GetTempPathA(WIN_PATH_MAX, temporary);
    if (length == 0U || length >= WIN_PATH_MAX || !cp_printable(temporary)) {
        return INVALID_HANDLE_VALUE;
    }
    HANDLE dir = open_temp_directory(temporary);
    if (dir == NULL || dir == INVALID_HANDLE_VALUE) {
        return INVALID_HANDLE_VALUE;
    }
    if (!temp_directory_safe(dir, project_root, library_root)) {
        close_quiet(dir);
        return INVALID_HANDLE_VALUE;
    }
    run_capture_hook();
    HANDLE handle = create_relative_capture(dir, share);
    if (CloseHandle(dir) == 0) {
        close_quiet(handle);
        return INVALID_HANDLE_VALUE;
    }
    return handle;
}

static bool handle_within_root(HANDLE handle, const char *root)
{
    if (root == NULL || root[0] == '\0') {
        return true;
    }
    wchar_t full[WIN_FINAL_CAP];
    DWORD count = GetFinalPathNameByHandleW(handle, full, WIN_FINAL_CAP,
                                            FILE_NAME_NORMALIZED);
    char resolved[CP_PATH_CAP];
    return (bool)(count > 0U && count < WIN_FINAL_CAP
                  && normalize_final_path(full, count, resolved)
                  && cp_platform_is_within(root, resolved));
}

CpFileResult cp_platform_file_open(CpPlatformFile *file, const char *root, // NOLINT(bugprone-easily-swappable-parameters)
                                   const char *path)
{
    if (file == NULL) {
        return CP_FILE_UNREADABLE;
    }
    file->fd = -1;
    file->handle = NULL;
    file->writable = false;
    file->name[0] = '\0';
    if (!cp_printable(path) || cp_platform_interrupted()) {
        return CP_FILE_UNREADABLE;
    }
    if (cp_path_basename(file->name, path) != CP_PATH_NAME_OK) {
        file->name[0] = '\0';
    }
    HANDLE handle = CreateFileA(path, GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    if (handle == INVALID_HANDLE_VALUE) {
        DWORD error = GetLastError();
        return (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND
                || error == ERROR_INVALID_NAME) ? CP_FILE_MISSING
                                                : CP_FILE_UNREADABLE;
    }
    BY_HANDLE_FILE_INFORMATION info;
    bool regular = (bool)(GetFileType(handle) == FILE_TYPE_DISK
        && GetFileInformationByHandle(handle, &info) != 0
        && (info.dwFileAttributes & (DWORD)(FILE_ATTRIBUTE_DIRECTORY
                                            | FILE_ATTRIBUTE_DEVICE)) == 0U);
    if (!regular) {
        close_quiet(handle);
        return CP_FILE_UNREADABLE;
    }
    if (!handle_within_root(handle, root)) {
        close_quiet(handle);
        return CP_FILE_UNREADABLE;
    }
    file->handle = handle;
    return CP_FILE_OK;
}

CpFileResult cp_platform_file_read(CpPlatformFile *file, char *buffer,
                                   size_t cap, size_t *got)
{
    if (got != NULL) {
        *got = 0U;
    }
    if (file == NULL || file->handle == NULL || buffer == NULL || cap == 0U
        || got == NULL || cap > (size_t)0xFFFFFFFFU) {
        return CP_FILE_UNREADABLE;
    }
#ifdef COPPERLINE_TEST_WINDOWS
    if (cp_test_file_read_failures > 0U) {
        cp_test_file_read_failures--;
        return CP_FILE_UNREADABLE;
    }
#endif
    if (cp_platform_interrupted()) {
        return CP_FILE_UNREADABLE;
    }
    DWORD read_count = 0U;
    if (ReadFile(file->handle, buffer, (DWORD)cap, &read_count, NULL) == 0) {
        return CP_FILE_UNREADABLE;
    }
    *got = (size_t)read_count;
    return CP_FILE_OK;
}

bool cp_platform_file_close(CpPlatformFile *file)
{
    if (file == NULL || file->handle == NULL) {
        return false;
    }
#ifdef COPPERLINE_TEST_WINDOWS
    cp_test_file_closes++;
#endif
    bool closed = CloseHandle(file->handle) != 0;
    file->handle = NULL;
#ifdef COPPERLINE_TEST_WINDOWS
    if (cp_test_file_close_failures > 0U) {
        cp_test_file_close_failures--;
        closed = false;
    }
#endif
#ifdef COPPERLINE_TEST_FAULTS
    bool fault = close_fault(file);
    return (bool)(closed && !fault);
#else
    return closed;
#endif
}

CpDirResult cp_platform_mkdir(const char *path)
{
    if (!cp_printable(path)) {
        return CP_DIR_ERROR;
    }
    if (CreateDirectoryA(path, NULL) != 0) {
        return CP_DIR_OK;
    }
    return GetLastError() == ERROR_ALREADY_EXISTS ? CP_DIR_EXISTS : CP_DIR_ERROR;
}

static void dispose_new_handle(HANDLE handle)
{
    FILE_DISPOSITION_INFO disposition = {0};
    disposition.DeleteFile = TRUE;
    if (SetFileInformationByHandle(handle, FileDispositionInfo, &disposition,
                                   (DWORD)sizeof disposition) == 0) {
        close_quiet(handle);
        return;
    }
    close_quiet(handle);
}

CpFileResult cp_platform_file_create(CpPlatformFile *file, const char *root, // NOLINT(bugprone-easily-swappable-parameters)
                                     const char *path)
{
    if (file == NULL) {
        return CP_FILE_UNREADABLE;
    }
    file->fd = -1;
    file->handle = NULL;
    file->writable = true;
    file->name[0] = '\0';
    if (!cp_printable(path)) {
        return CP_FILE_UNREADABLE;
    }
    if (cp_path_basename(file->name, path) != CP_PATH_NAME_OK) {
        file->name[0] = '\0';
    }
    HANDLE handle = CreateFileA(path, GENERIC_WRITE | DELETE, 0U, NULL, CREATE_NEW,
                                FILE_ATTRIBUTE_NORMAL, NULL);
    if (handle == INVALID_HANDLE_VALUE) {
        return CP_FILE_UNREADABLE;
    }
    BY_HANDLE_FILE_INFORMATION info;
    bool regular = (bool)(GetFileType(handle) == FILE_TYPE_DISK
        && GetFileInformationByHandle(handle, &info) != 0
        && (info.dwFileAttributes & (DWORD)(FILE_ATTRIBUTE_DIRECTORY
                                            | FILE_ATTRIBUTE_DEVICE)) == 0U);
    if (!regular || !handle_within_root(handle, root)) {
#ifdef COPPERLINE_TEST_FAULTS
        run_fs_hook(CP_TEST_FS_CREATE_DISPOSE);
#endif
        dispose_new_handle(handle);
        return CP_FILE_UNREADABLE;
    }
    file->handle = handle;
    return CP_FILE_OK;
}

CpFileResult cp_platform_file_write(CpPlatformFile *file, const char *data,
                                    size_t len)
{
    if (file == NULL || file->handle == NULL || (data == NULL && len != 0U)) {
        return CP_FILE_UNREADABLE;
    }
    size_t offset = 0U;
    while (offset < len) {
        size_t remaining = len - offset;
        DWORD chunk = remaining > (size_t)0xFFFFFFFFU ? 0xFFFFFFFFU : (DWORD)remaining;
        DWORD wrote = 0U;
        if (WriteFile(file->handle, data + offset, chunk, &wrote, NULL) == 0
            || wrote == 0U) {
            return CP_FILE_UNREADABLE;
        }
        offset += (size_t)wrote;
    }
    return CP_FILE_OK;
}

CpEntryKind cp_platform_entry_kind(const char *path)
{
    if (!cp_printable(path)) {
        return CP_ENTRY_ERROR;
    }
    DWORD attributes = GetFileAttributesA(path);
    if (attributes == INVALID_FILE_ATTRIBUTES) {
        DWORD error = GetLastError();
        return (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND
                || error == ERROR_INVALID_NAME) ? CP_ENTRY_NONE : CP_ENTRY_ERROR;
    }
    if ((attributes & (DWORD)FILE_ATTRIBUTE_REPARSE_POINT) != 0U) {
        return CP_ENTRY_LINK;
    }
    if ((attributes & (DWORD)FILE_ATTRIBUTE_DIRECTORY) != 0U) {
        return CP_ENTRY_DIR;
    }
    if ((attributes & (DWORD)FILE_ATTRIBUTE_DEVICE) != 0U) {
        return CP_ENTRY_OTHER;
    }
    return CP_ENTRY_FILE;
}

bool cp_platform_remove_link(const char *path)
{
    if (!cp_printable(path)) {
        return false;
    }
    if (DeleteFileA(path) != 0) {
        return true;
    }
    DWORD error = GetLastError();
    if (error == ERROR_FILE_NOT_FOUND) {
        return true;
    }
    if (RemoveDirectoryA(path) != 0) {
        return true;
    }
    error = GetLastError();
    return (bool)(error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND);
}

bool cp_platform_file_size(const char *path, unsigned long long *size)
{
    if (size == NULL || !cp_printable(path)) {
        return false;
    }
    WIN32_FILE_ATTRIBUTE_DATA data;
    if (GetFileAttributesExA(path, GetFileExInfoStandard, &data) == 0) {
        return false;
    }
    if ((data.dwFileAttributes & (DWORD)(FILE_ATTRIBUTE_DIRECTORY
                                         | FILE_ATTRIBUTE_DEVICE)) != 0U) {
        return false;
    }
    ULARGE_INTEGER combined;
    combined.HighPart = data.nFileSizeHigh;
    combined.LowPart = data.nFileSizeLow;
    *size = (unsigned long long)combined.QuadPart;
    return true;
}

static bool win_identity_from_handle(HANDLE handle, CpDirIdentity *id,
                                     bool require_real_dir)
{
    BY_HANDLE_FILE_INFORMATION info;
    if (handle == NULL || handle == INVALID_HANDLE_VALUE || id == NULL
        || GetFileInformationByHandle(handle, &info) == 0) {
        return false;
    }
    if (require_real_dir) {
        if ((info.dwFileAttributes & (DWORD)FILE_ATTRIBUTE_DIRECTORY) == 0U
            || (info.dwFileAttributes & (DWORD)FILE_ATTRIBUTE_REPARSE_POINT) != 0U) {
            return false;
        }
    }
    id->part1 = (uint64_t)info.dwVolumeSerialNumber;
    id->part2 = ((uint64_t)info.nFileIndexHigh << 32U)
        | (uint64_t)info.nFileIndexLow;
    return true;
}

static bool dir_identity_equal(const CpDirIdentity *left,
                               const CpDirIdentity *right)
{
    return (bool)(left != NULL && right != NULL
        && left->part1 == right->part1 && left->part2 == right->part2);
}

bool cp_platform_dir_identity(const char *path, CpDirIdentity *identity)
{
    if (identity == NULL || !cp_printable(path)) {
        return false;
    }
    char win[CP_PATH_CAP];
    to_win_path(win, path);
    HANDLE handle = CreateFileA(win,
        FILE_LIST_DIRECTORY | FILE_READ_ATTRIBUTES | SYNCHRONIZE,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
        OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT,
        NULL);
    if (handle == INVALID_HANDLE_VALUE) {
        return false;
    }
    CpDirIdentity found = {0U, 0U};
    bool ok = win_identity_from_handle(handle, &found, true);
    if (CloseHandle(handle) == 0) {
        ok = false;
    }
    if (!ok) {
        return false;
    }
    *identity = found;
    return true;
}

bool cp_platform_path_identity(const char *path, CpDirIdentity *identity)
{
    WinFileId id = {0};
    if (identity == NULL || !cp_printable(path) || !path_file_id(path, &id)) {
        return false;
    }
    identity->part1 = (uint64_t)id.volume;
    identity->part2 = ((uint64_t)id.high << 32U) | (uint64_t)id.low;
    return true;
}

static const NTSTATUS WinStatusCollision = (NTSTATUS)0xC0000035L;
static const NTSTATUS WinStatusNameNotFound = (NTSTATUS)0xC0000034L;
static const NTSTATUS WinStatusPathNotFound = (NTSTATUS)0xC000003AL;
static const NTSTATUS WinStatusNameInvalid = (NTSTATUS)0xC0000033L;
static const NTSTATUS WinStatusSharingViolation = (NTSTATUS)0xC0000043L;
static const NTSTATUS WinStatusAccessDenied = (NTSTATUS)0xC0000022L;
static const NTSTATUS WinStatusDeletePending = (NTSTATUS)0xC0000056L;

/* A program that only reads a directory can stop its use for a short time, for
 * example a virus scanner or 'cmake'. All opens of one operation share these
 * waits. So a program that keeps a directory cannot delay a command that opens
 * it many times, such as the rollback of a transaction, for more than a second. */
enum { WIN_OPEN_WAITS = 20, WIN_OPEN_WAIT_MS = 50 };

/* One process runs one operation at a time, in one thread. */
static unsigned win_open_waits;
static unsigned win_remove_waits;
static unsigned win_rename_waits;

void cp_platform_operation_begin(void)
{
    win_open_waits = 0U;
    win_remove_waits = 0U;
    win_rename_waits = 0U;
}

/* Wait before the next try to open a directory. The result is false if the
 * operation has no more waits, or if the caller stopped it. */
static bool win_wait_to_open(void)
{
    if (win_open_waits >= (unsigned)WIN_OPEN_WAITS || cp_platform_interrupted()) {
        return false;
    }
    win_open_waits++;
    cp_platform_sleep_ms(WIN_OPEN_WAIT_MS);
    return true;
}

/* Such a program also stops the removal of a file. All removals of one operation
 * share two seconds. This is longer than for an open, because a private directory
 * that stays can have data of the project. A stopped operation also cleans up, so
 * a stop does not end these waits. */
enum { WIN_REMOVE_WAITS = 40, WIN_REMOVE_WAIT_MS = 50 };

static bool win_wait_to_remove(void)
{
    if (win_remove_waits >= (unsigned)WIN_REMOVE_WAITS) {
        return false;
    }
    win_remove_waits++;
#ifdef COPPERLINE_TEST_FAULTS
    run_fs_hook(CP_TEST_FS_WAIT);
#endif
    cp_platform_sleep_ms(WIN_REMOVE_WAIT_MS);
    return true;
}

/* A program that only reads a file of a directory stops its rename for a short
 * time, for example a virus scanner or 'copperline tx'. One rename waits for at
 * most one second, and all renames of one operation for three. So a rename that
 * fails leaves waits for the rollback of its transaction. */
enum {
    WIN_RENAME_RETRIES = 20,
    WIN_RENAME_WAITS = 60,
    WIN_RENAME_WAIT_MS = 50
};

static bool win_wait_to_rename(unsigned *tries)
{
    if (*tries >= (unsigned)WIN_RENAME_RETRIES
        || win_rename_waits >= (unsigned)WIN_RENAME_WAITS) {
        return false;
    }
    (*tries)++;
    win_rename_waits++;
#ifdef COPPERLINE_TEST_FAULTS
    run_fs_hook(CP_TEST_FS_WAIT);
#endif
    cp_platform_sleep_ms(WIN_RENAME_WAIT_MS);
    return true;
}

static bool win_name_ok(const char *name)
{
    if (name == NULL || name[0] == '\0' || !cp_printable(name)
        || cp_text_is(name, ".") || cp_text_is(name, "..")) {
        return false;
    }
    for (size_t i = 0U; i < CP_NAME_CAP; ++i) {
        if (name[i] == '\0') {
            return i > 0U;
        }
        if (name[i] == '/' || name[i] == '\\') {
            return false;
        }
    }
    return false;
}

static bool win_wide_name(const char *name, wchar_t out[CP_NAME_CAP])
{
    if (!win_name_ok(name)) {
        return false;
    }
    int written = MultiByteToWideChar(CP_ACP, 0U, name, -1, out,
                                      (int)CP_NAME_CAP);
    return (bool)(written > 0);
}

static NTSTATUS win_relative_open_ex(HANDLE parent, const wchar_t *name,
                                     ACCESS_MASK access,
                                     ULONG file_attributes, ULONG share,
                                     ULONG disposition, ULONG options,
                                     HANDLE *out)
{
    if (out == NULL) {
        return (NTSTATUS)0xC000000DL;
    }
    *out = INVALID_HANDLE_VALUE;
    size_t len = 0U;
    while (len < CP_NAME_CAP && name[len] != L'\0') {
        len++;
    }
    if (len == 0U || len >= CP_NAME_CAP) {
        return WinStatusNameInvalid;
    }
    UNICODE_STRING relative;
    relative.Length = (USHORT)(len * sizeof(wchar_t));
    relative.MaximumLength = relative.Length;
    relative.Buffer = (PWSTR)(void *)name;
    OBJECT_ATTRIBUTES oa;
    InitializeObjectAttributes(&oa, &relative, OBJ_CASE_INSENSITIVE, parent, NULL);
    IO_STATUS_BLOCK iosb = {0};
    return NtCreateFile(out, access, &oa, &iosb, NULL, file_attributes,
        share, disposition, options, NULL, 0U);
}

static bool win_set_private_dacl(HANDLE handle)
{
    HANDLE token = NULL;
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token) == 0) {
        return false;
    }
    union {
        TOKEN_USER user;
        BYTE bytes[256];
    } token_buffer;
    DWORD needed = 0U;
    bool got = (bool)(GetTokenInformation(token, TokenUser, &token_buffer.user,
        sizeof token_buffer.bytes, &needed) != 0);
    bool token_closed = (bool)(CloseHandle(token) != 0);
    if (!got || !token_closed || needed > sizeof token_buffer.bytes) {
        return false;
    }
    PSID sid = token_buffer.user.User.Sid;
    if (sid == NULL || GetLengthSid(sid) > 64U) {
        return false;
    }
    union {
        ACL acl;
        BYTE bytes[sizeof(ACL) + sizeof(ACCESS_ALLOWED_ACE) + 64U];
    } acl_buffer = {0};
    if (InitializeAcl(&acl_buffer.acl, (DWORD)sizeof acl_buffer.bytes,
                      ACL_REVISION) == 0) {
        return false;
    }
    if (AddAccessAllowedAceEx(&acl_buffer.acl, ACL_REVISION,
            (DWORD)(OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE),
            GENERIC_ALL, sid) == 0) {
        return false;
    }
    DWORD result = SetSecurityInfo(handle, SE_FILE_OBJECT,
        (SECURITY_INFORMATION)(DACL_SECURITY_INFORMATION
            | PROTECTED_DACL_SECURITY_INFORMATION),
        NULL, NULL, &acl_buffer.acl, NULL);
    return (bool)(result == ERROR_SUCCESS);
}

void cp_platform_dir_init(CpDirRef *dir)
{
    if (dir == NULL) {
        return;
    }
    dir->fd = -1;
    dir->handle = NULL;
}

bool cp_platform_dir_close(CpDirRef *dir)
{
    if (dir == NULL) {
        return false;
    }
    dir->fd = -1;
    if (dir->handle == NULL || dir->handle == INVALID_HANDLE_VALUE) {
        dir->handle = NULL;
        return true;
    }
    HANDLE handle = dir->handle;
    dir->handle = NULL;
    const bool closed = (bool)(CloseHandle(handle) != 0);
#ifdef COPPERLINE_TEST_FAULTS
    return (bool)(closed && !cp_platform_env_exists("COPPERLINE_TEST_FAIL_DIR_CLOSE"));
#else
    return closed;
#endif
}

static HANDLE win_open_directory_path(const char *win)
{
    return CreateFileA(win,
        SYNCHRONIZE | FILE_LIST_DIRECTORY | FILE_ADD_SUBDIRECTORY
            | FILE_TRAVERSE | FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
        OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT,
        NULL);
}

bool cp_platform_dir_open(CpDirRef *dir, const char *path)
{
    if (dir == NULL || !cp_printable(path)) {
        return false;
    }
    cp_platform_dir_init(dir);
    char win[CP_PATH_CAP];
    to_win_path(win, path);
    HANDLE handle = win_open_directory_path(win);
    while (handle == INVALID_HANDLE_VALUE
           && GetLastError() == ERROR_SHARING_VIOLATION
           && win_wait_to_open()) {
        handle = win_open_directory_path(win);
    }
    if (handle == INVALID_HANDLE_VALUE) {
        return false;
    }
    CpDirIdentity id = {0U, 0U};
    if (!win_identity_from_handle(handle, &id, true)) {
        close_quiet(handle);
        return false;
    }
    dir->handle = handle;
    return true;
}

static NTSTATUS win_open_directory(HANDLE parent, const wchar_t *name,
                                   ACCESS_MASK removal, HANDLE *handle)
{
    return win_relative_open_ex(parent, name,
        GENERIC_READ | GENERIC_WRITE | removal | SYNCHRONIZE
            | FILE_LIST_DIRECTORY | FILE_ADD_FILE | FILE_ADD_SUBDIRECTORY
            | FILE_TRAVERSE | FILE_READ_ATTRIBUTES,
        FILE_ATTRIBUTE_NORMAL,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, FILE_OPEN,
        FILE_OPEN_REPARSE_POINT | FILE_DIRECTORY_FILE
            | FILE_SYNCHRONOUS_IO_NONALERT, handle);
}

static NTSTATUS win_open_directory_or_current(HANDLE parent,
                                              const wchar_t *name,
                                              HANDLE *handle)
{
    NTSTATUS status = win_open_directory(parent, name, DELETE, handle);
    if (status == WinStatusSharingViolation) {
        /* The current directory of a process refuses only its removal. */
        status = win_open_directory(parent, name, 0U, handle);
    }
    return status;
}

bool cp_platform_dir_open_at(const CpDirRef *parent, const char *name,
                             CpDirRef *child)
{
    wchar_t wname[CP_NAME_CAP];
    if (parent == NULL || parent->handle == NULL || child == NULL
        || !win_wide_name(name, wname)) {
        return false;
    }
    cp_platform_dir_init(child);
    HANDLE handle = INVALID_HANDLE_VALUE;
    NTSTATUS status = win_open_directory_or_current(parent->handle, wname, &handle);
    while (status == WinStatusSharingViolation && win_wait_to_open()) {
        status = win_open_directory_or_current(parent->handle, wname, &handle);
    }
    if (!NT_SUCCESS(status)) {
        return false;
    }
    CpDirIdentity id = {0U, 0U};
    if (!win_identity_from_handle(handle, &id, true)) {
        close_quiet(handle);
        return false;
    }
    child->handle = handle;
    return true;
}

CpDirResult cp_platform_dir_make_at(const CpDirRef *parent, const char *name)
{
    wchar_t wname[CP_NAME_CAP];
    if (parent == NULL || parent->handle == NULL
        || !win_wide_name(name, wname)) {
        return CP_DIR_ERROR;
    }
    HANDLE handle = INVALID_HANDLE_VALUE;
    NTSTATUS status = win_relative_open_ex(parent->handle, wname,
        GENERIC_READ | GENERIC_WRITE | DELETE | SYNCHRONIZE
            | FILE_LIST_DIRECTORY | FILE_ADD_FILE | FILE_ADD_SUBDIRECTORY
            | FILE_TRAVERSE | FILE_READ_ATTRIBUTES,
        FILE_ATTRIBUTE_DIRECTORY,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, FILE_CREATE,
        FILE_OPEN_REPARSE_POINT | FILE_DIRECTORY_FILE
            | FILE_SYNCHRONOUS_IO_NONALERT, &handle);
    if (status == WinStatusCollision) {
        return CP_DIR_EXISTS;
    }
    if (!NT_SUCCESS(status)) {
        return CP_DIR_ERROR;
    }
    bool closed = (bool)(CloseHandle(handle) != 0);
    return closed ? CP_DIR_OK : CP_DIR_ERROR;
}

static NTSTATUS win_try_open_entry(HANDLE parent, const wchar_t *name,
                                   ACCESS_MASK access, HANDLE *out)
{
    ULONG base = FILE_OPEN_REPARSE_POINT | FILE_SYNCHRONOUS_IO_NONALERT;
    NTSTATUS status = win_relative_open_ex(parent, name, access, 0U,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, FILE_OPEN,
        base | FILE_DIRECTORY_FILE, out);
    if (NT_SUCCESS(status) || status == WinStatusNameNotFound
        || status == WinStatusPathNotFound || status == WinStatusNameInvalid) {
        return status;
    }
    return win_relative_open_ex(parent, name, access, 0U,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, FILE_OPEN,
        base | FILE_NON_DIRECTORY_FILE, out);
}

CpEntryKind cp_platform_entry_kind_at(const CpDirRef *parent, const char *name)
{
    wchar_t wname[CP_NAME_CAP];
    if (parent == NULL || parent->handle == NULL
        || !win_wide_name(name, wname)) {
        return CP_ENTRY_ERROR;
    }
    HANDLE handle = INVALID_HANDLE_VALUE;
    NTSTATUS status = win_try_open_entry(parent->handle, wname,
        FILE_READ_ATTRIBUTES | SYNCHRONIZE, &handle);
    if (status == WinStatusNameNotFound || status == WinStatusPathNotFound) {
        return CP_ENTRY_NONE;
    }
    if (!NT_SUCCESS(status)) {
        return CP_ENTRY_ERROR;
    }
    BY_HANDLE_FILE_INFORMATION info;
    bool got = (bool)(GetFileInformationByHandle(handle, &info) != 0);
    bool closed = (bool)(CloseHandle(handle) != 0);
    if (!got || !closed) {
        return CP_ENTRY_ERROR;
    }
    DWORD attrs = info.dwFileAttributes;
    if ((attrs & (DWORD)FILE_ATTRIBUTE_REPARSE_POINT) != 0U) {
        return CP_ENTRY_LINK;
    }
    if ((attrs & (DWORD)FILE_ATTRIBUTE_DIRECTORY) != 0U) {
        return CP_ENTRY_DIR;
    }
    if ((attrs & (DWORD)FILE_ATTRIBUTE_DEVICE) != 0U) {
        return CP_ENTRY_OTHER;
    }
    return CP_ENTRY_FILE;
}

enum { WIN_LIST_BUF = 2048 };

typedef union {
    FILE_ID_BOTH_DIR_INFO info;
    BYTE bytes[WIN_LIST_BUF];
} WinListBuffer;

/* The position of a list stays in the handle, so the first call starts the list
 * again. Without this, a second list of one handle has no entry. */
static int win_list_fetch(HANDLE dir, WinListBuffer *buffer, bool first)
{
    if (GetFileInformationByHandleEx(dir,
            first ? FileIdBothDirectoryRestartInfo : FileIdBothDirectoryInfo,
            buffer->bytes, (DWORD)sizeof buffer->bytes) != 0) {
        return 1;
    }
    return GetLastError() == ERROR_NO_MORE_FILES ? 0 : -1;
}

static bool win_entry_to_name(const FILE_ID_BOTH_DIR_INFO *entry,
                              char out[CP_PATH_CAP])
{
    if ((entry->FileNameLength % sizeof(wchar_t)) != 0U) {
        return false;
    }
    size_t chars = (size_t)entry->FileNameLength / sizeof(wchar_t);
    if (chars == 0U || chars >= CP_PATH_CAP) {
        return false;
    }
    int written = WideCharToMultiByte(CP_ACP, 0U, entry->FileName,
        (int)chars, out, (int)CP_PATH_CAP, NULL, NULL);
    if (written <= 0 || (size_t)written >= CP_PATH_CAP) {
        return false;
    }
    out[written] = '\0';
    return true;
}

static int win_scan_list_batch(WinListBuffer *buffer,
                               char names[][CP_NAME_CAP], size_t max,
                               CpNameScan *scan)
{
    DWORD offset = 0U;
    for (unsigned step = 0U; step < (unsigned)CP_MAX_SCAN_ENTRIES + 2U;
         ++step) {
        const FILE_ID_BOTH_DIR_INFO *entry =
            (const FILE_ID_BOTH_DIR_INFO *)(const void *)(buffer->bytes + offset);
        char converted[CP_PATH_CAP] = {0};
        if (!win_entry_to_name(entry, converted)) {
            cp_name_scan_fail(scan);
            return -1;
        }
        if (!cp_name_scan_add(scan, converted, names, max)) {
            return 1;
        }
        DWORD next = entry->NextEntryOffset;
        if (next == 0U) {
            return 0;
        }
        if (next >= (DWORD)sizeof buffer->bytes
            || offset > (DWORD)sizeof buffer->bytes - next) {
            cp_name_scan_fail(scan);
            return -1;
        }
        offset += next;
    }
    cp_name_scan_fail(scan);
    return -1;
}

static CpScanStatus win_collect_names_at(HANDLE dir,
                                          char names[][CP_NAME_CAP],
                                          size_t max, CpNameScan *scan)
{
    WinListBuffer buffer;
    for (unsigned batch = 0U; batch < (unsigned)CP_MAX_SCAN_ENTRIES + 2U;
         ++batch) {
        int fetched = win_list_fetch(dir, &buffer, (bool)(batch == 0U));
        if (fetched < 0) {
            cp_name_scan_fail(scan);
            return CP_SCAN_ERROR;
        }
        if (fetched == 0) {
            return cp_name_scan_status(scan);
        }
        int scanned = win_scan_list_batch(&buffer, names, max, scan);
        if (scanned < 0) {
            return CP_SCAN_ERROR;
        }
        if (scanned > 0) {
            return CP_SCAN_TRUNCATED;
        }
    }
    cp_name_scan_fail(scan);
    return CP_SCAN_ERROR;
}

CpScanStatus cp_platform_list_names_at(const CpDirRef *parent,
                                       char names[][CP_NAME_CAP], size_t max,
                                       size_t *count)
{
    if (count != NULL) {
        *count = 0U;
    }
    if (parent == NULL || parent->handle == NULL || names == NULL || max == 0U) {
        return CP_SCAN_ERROR;
    }
    CpNameScan scan;
    cp_name_scan_init(&scan);
    CpScanStatus status = win_collect_names_at(parent->handle, names, max,
                                                &scan);
    if (status == CP_SCAN_OK) {
        cp_name_sort(names, scan.count);
        if (count != NULL) {
            *count = scan.count;
        }
    }
    return status;
}

CpFileResult cp_platform_file_open_at(CpPlatformFile *file,
                                      const CpDirRef *parent, const char *name)
{
    if (file == NULL) {
        return CP_FILE_UNREADABLE;
    }
    file->fd = -1;
    file->handle = NULL;
    file->writable = false;
    file->name[0] = '\0';
    wchar_t wname[CP_NAME_CAP];
    if (parent == NULL || parent->handle == NULL
        || !win_wide_name(name, wname)) {
        return CP_FILE_UNREADABLE;
    }
    if (!cp_copy(file->name, CP_NAME_CAP, name)) {
        file->name[0] = '\0';
    }
    HANDLE handle = INVALID_HANDLE_VALUE;
    NTSTATUS status = win_relative_open_ex(parent->handle, wname,
        GENERIC_READ | FILE_READ_ATTRIBUTES | SYNCHRONIZE, 0U,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, FILE_OPEN,
        FILE_OPEN_REPARSE_POINT | FILE_NON_DIRECTORY_FILE
            | FILE_SYNCHRONOUS_IO_NONALERT, &handle);
    if (status == WinStatusNameNotFound || status == WinStatusPathNotFound) {
        return CP_FILE_MISSING;
    }
    if (!NT_SUCCESS(status)) {
        return CP_FILE_UNREADABLE;
    }
    BY_HANDLE_FILE_INFORMATION info;
    bool regular = (bool)(GetFileType(handle) == FILE_TYPE_DISK
        && GetFileInformationByHandle(handle, &info) != 0
        && (info.dwFileAttributes & (DWORD)(FILE_ATTRIBUTE_DIRECTORY
            | FILE_ATTRIBUTE_DEVICE | FILE_ATTRIBUTE_REPARSE_POINT)) == 0U);
    if (!regular) {
        close_quiet(handle);
        return CP_FILE_UNREADABLE;
    }
    file->handle = handle;
    return CP_FILE_OK;
}

CpFileResult cp_platform_file_create_at(CpPlatformFile *file,
                                        const CpDirRef *parent,
                                        const char *name)
{
    if (file == NULL) {
        return CP_FILE_UNREADABLE;
    }
    file->fd = -1;
    file->handle = NULL;
    file->writable = true;
    file->name[0] = '\0';
    wchar_t wname[CP_NAME_CAP];
    if (parent == NULL || parent->handle == NULL
        || !win_wide_name(name, wname)) {
        return CP_FILE_UNREADABLE;
    }
    if (!cp_copy(file->name, CP_NAME_CAP, name)) {
        file->name[0] = '\0';
    }
    HANDLE handle = INVALID_HANDLE_VALUE;
    NTSTATUS status = win_relative_open_ex(parent->handle, wname,
        GENERIC_WRITE | DELETE | FILE_READ_ATTRIBUTES | SYNCHRONIZE,
        FILE_ATTRIBUTE_NORMAL, 0U, FILE_CREATE,
        FILE_NON_DIRECTORY_FILE | FILE_OPEN_REPARSE_POINT
            | FILE_SYNCHRONOUS_IO_NONALERT, &handle);
    if (!NT_SUCCESS(status)) {
        return CP_FILE_UNREADABLE;
    }
    BY_HANDLE_FILE_INFORMATION info;
    bool regular = (bool)(GetFileType(handle) == FILE_TYPE_DISK
        && GetFileInformationByHandle(handle, &info) != 0
        && (info.dwFileAttributes & (DWORD)(FILE_ATTRIBUTE_DIRECTORY
            | FILE_ATTRIBUTE_DEVICE | FILE_ATTRIBUTE_REPARSE_POINT)) == 0U);
    if (!regular) {
#ifdef COPPERLINE_TEST_FAULTS
        run_fs_hook(CP_TEST_FS_CREATE_DISPOSE);
#endif
        dispose_new_handle(handle);
        return CP_FILE_UNREADABLE;
    }
    file->handle = handle;
    return CP_FILE_OK;
}

bool cp_platform_file_size_handle(const CpPlatformFile *file,
                                  unsigned long long *size)
{
    BY_HANDLE_FILE_INFORMATION info;
    if (file == NULL || file->handle == NULL || size == NULL
        || GetFileInformationByHandle(file->handle, &info) == 0
        || (info.dwFileAttributes & (DWORD)(FILE_ATTRIBUTE_DIRECTORY
            | FILE_ATTRIBUTE_DEVICE | FILE_ATTRIBUTE_REPARSE_POINT)) != 0U) {
        return false;
    }
    *size = ((unsigned long long)info.nFileSizeHigh << 32U)
        | (unsigned long long)info.nFileSizeLow;
    return true;
}

/* One file or directory: its path, or its name in an open directory. */
typedef struct {
    const char *path;
    HANDLE parent;
    const wchar_t *name;
} WinPlace;

/* Open the object itself and not the target of a link. */
static NTSTATUS win_open_place(const WinPlace *place, ACCESS_MASK access,
                               HANDLE *out)
{
    const ULONG share = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;
    access |= FILE_READ_ATTRIBUTES | SYNCHRONIZE;
    if (place->path == NULL) {
        return win_relative_open_ex(place->parent, place->name, access, 0U, share,
            FILE_OPEN, FILE_OPEN_REPARSE_POINT | FILE_SYNCHRONOUS_IO_NONALERT, out);
    }
    *out = CreateFileA(place->path, access, share, NULL, OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (*out != INVALID_HANDLE_VALUE) {
        return 0;
    }
    switch (GetLastError()) {
    case ERROR_SHARING_VIOLATION:
        return WinStatusSharingViolation;
    case ERROR_FILE_NOT_FOUND:
        return WinStatusNameNotFound;
    case ERROR_PATH_NOT_FOUND:
        return WinStatusPathNotFound;
    default:
        return WinStatusAccessDenied;
    }
}

/* Open an object of a private directory to remove it. The caller compares its
 * identity after each open. */
static NTSTATUS win_open_to_remove(HANDLE parent, const wchar_t *name,
                                   ACCESS_MASK access, HANDLE *out)
{
    const WinPlace place = {NULL, parent, name};
    NTSTATUS status = WinStatusSharingViolation;
    do {
        status = win_open_place(&place, access, out);
    } while (status == WinStatusSharingViolation && win_wait_to_remove());
    return status;
}

/* Open a single object to remove or to move it. Another program can give its name
 * to a new object during the waits. So the identity is read first, which works
 * also if the other program permits no sharing, and only this object is opened.
 * An object that is not there at the first look gives a "not found" status, and
 * one that is gone or replaced later gives another error. */
static NTSTATUS win_open_same(const WinPlace *place, ACCESS_MASK access,
                              bool move, HANDLE *out)
{
    CpDirIdentity first = {0U, 0U};
    CpDirIdentity found = {0U, 0U};
    HANDLE look = INVALID_HANDLE_VALUE;
    unsigned tries = 0U;
    NTSTATUS status = win_open_place(place, 0U, &look);
    if (!NT_SUCCESS(status)) {
        return status;
    }
    const bool known = win_identity_from_handle(look, &first, false);
    if (CloseHandle(look) == 0 || !known) {
        return WinStatusAccessDenied;
    }
    do {
        status = win_open_place(place, access, out);
    } while (status == WinStatusSharingViolation
             && (move ? win_wait_to_rename(&tries) : win_wait_to_remove()));
    if (!NT_SUCCESS(status)) {
        return WinStatusAccessDenied;
    }
    if (!win_identity_from_handle(*out, &found, false)
        || !dir_identity_equal(&found, &first)) {
        close_quiet(*out);
        *out = INVALID_HANDLE_VALUE;
        return WinStatusAccessDenied;
    }
    return status;
}

/* The file of a program stays in use for a short time after the program ended. A
 * read-only file gives the same error, and no wait changes that. */
static bool win_program_in_use(HANDLE handle, DWORD error)
{
    BY_HANDLE_FILE_INFORMATION info;
    return (bool)(error == ERROR_ACCESS_DENIED
        && GetFileInformationByHandle(handle, &info) != 0
        && (info.dwFileAttributes & (DWORD)FILE_ATTRIBUTE_READONLY) == 0U);
}

/* In a tree that Copperline removes, a directory is not empty while another
 * program has a removed file of it open. */
static bool win_mark_removed(HANDLE handle, bool tree)
{
    FILE_DISPOSITION_INFO disposition = {0};
    disposition.DeleteFile = TRUE;
    BOOL marked = FALSE;
    bool again = false;
    do {
        marked = SetFileInformationByHandle(handle, FileDispositionInfo,
            &disposition, (DWORD)sizeof disposition);
        const DWORD error = marked != 0 ? ERROR_SUCCESS : GetLastError();
        again = (bool)((tree && error == ERROR_DIR_NOT_EMPTY)
                       || win_program_in_use(handle, error));
    } while (again && win_wait_to_remove());
    return marked != 0;
}

/* As DeleteFileA does: the name is free also while another program has the object
 * open. A FAT volume or an old Windows has only the other method. */
static bool win_mark_name_removed(HANDLE handle)
{
    FILE_DISPOSITION_INFO_EX disposition = {0};
    disposition.Flags = FILE_DISPOSITION_FLAG_DELETE
        | FILE_DISPOSITION_FLAG_POSIX_SEMANTICS;
    return (bool)(SetFileInformationByHandle(handle, FileDispositionInfoEx,
                      &disposition, (DWORD)sizeof disposition) != 0
                  || win_mark_removed(handle, false));
}

typedef enum {
    WIN_KIND_FILE,
    WIN_KIND_FILE_OR_LINK,
    WIN_KIND_DIRECTORY,
    WIN_KIND_REAL_DIRECTORY
} WinKind;

static bool win_kind_ok(HANDLE handle, WinKind kind)
{
    BY_HANDLE_FILE_INFORMATION info;
    if (GetFileInformationByHandle(handle, &info) == 0) {
        return false;
    }
    const bool dir = (bool)((info.dwFileAttributes
                             & (DWORD)FILE_ATTRIBUTE_DIRECTORY) != 0U);
    const bool link = (bool)((info.dwFileAttributes
                              & (DWORD)FILE_ATTRIBUTE_REPARSE_POINT) != 0U);
    switch (kind) {
    case WIN_KIND_FILE:
        return (bool)!dir;
    case WIN_KIND_FILE_OR_LINK:
        return (bool)(!dir || link);
    case WIN_KIND_DIRECTORY:
        return dir;
    case WIN_KIND_REAL_DIRECTORY:
    default:
        return (bool)(dir && !link);
    }
}

/* A directory with a file of a person is not empty, so that does not wait. */
static NTSTATUS win_remove_place(const WinPlace *place, WinKind kind)
{
    HANDLE handle = INVALID_HANDLE_VALUE;
    const NTSTATUS status = win_open_same(place, DELETE, false, &handle);
    if (!NT_SUCCESS(status)) {
        return status;
    }
    const bool marked = (bool)(win_kind_ok(handle, kind)
        && (place->path != NULL ? win_mark_name_removed(handle)
                                : win_mark_removed(handle, false)));
    const bool closed = (bool)(CloseHandle(handle) != 0);
    if (marked && place->path == NULL) {
        /* The caller can make a new object with this name. */
        (void)win_name_absent_at(place->parent, place->name);
    }
    return marked && closed ? status : WinStatusAccessDenied;
}

bool cp_platform_unlink(const char *path)
{
    const WinPlace place = {path, NULL, NULL};
    if (!cp_printable(path)) {
        return false;
    }
    const NTSTATUS status = win_remove_place(&place, WIN_KIND_FILE);
    return (bool)(NT_SUCCESS(status) || status == WinStatusNameNotFound);
}

bool cp_platform_rmdir(const char *path)
{
    const WinPlace place = {path, NULL, NULL};
    if (!cp_printable(path)) {
        return false;
    }
    const NTSTATUS status = win_remove_place(&place, WIN_KIND_DIRECTORY);
    return (bool)(NT_SUCCESS(status) || status == WinStatusNameNotFound
                  || status == WinStatusPathNotFound);
}

/* The rename of the open object never replaces an existing one. */
bool cp_platform_rename(const char *from, const char *to)
{
    const WinPlace place = {from, NULL, NULL};
    HANDLE handle = INVALID_HANDLE_VALUE;
    wchar_t wide[CP_PATH_CAP];
    union {
        FILE_RENAME_INFO info;
        BYTE bytes[sizeof(FILE_RENAME_INFO) + CP_PATH_CAP * sizeof(wchar_t)];
    } target = {0};
    if (!cp_printable(from) || !cp_printable(to)
        || MultiByteToWideChar(CP_ACP, 0U, to, -1, wide, (int)CP_PATH_CAP) <= 0) {
        return false;
    }
    const DWORD length = GetFullPathNameW(wide, (DWORD)CP_PATH_CAP,
                                          target.info.FileName, NULL);
    if (length == 0U || length >= (DWORD)CP_PATH_CAP
        || !NT_SUCCESS(win_open_same(&place, DELETE, true, &handle))) {
        return false;
    }
    target.info.ReplaceIfExists = FALSE;
    target.info.FileNameLength = length * (DWORD)sizeof(wchar_t);
    const bool moved = (bool)(SetFileInformationByHandle(handle, FileRenameInfo,
        &target, (DWORD)sizeof target) != 0);
    const bool closed = (bool)(CloseHandle(handle) != 0);
    return (bool)(moved && closed);
}

bool cp_platform_unlink_at(const CpDirRef *parent, const char *name)
{
    wchar_t wname[CP_NAME_CAP];
    if (parent == NULL || parent->handle == NULL
        || !win_wide_name(name, wname)) {
        return false;
    }
    const WinPlace place = {NULL, parent->handle, wname};
    const NTSTATUS status = win_remove_place(&place, WIN_KIND_FILE_OR_LINK);
    return (bool)(NT_SUCCESS(status) || status == WinStatusNameNotFound
                  || status == WinStatusPathNotFound);
}

bool cp_platform_dir_identity_ref(const CpDirRef *dir, CpDirIdentity *identity)
{
    if (dir == NULL || dir->handle == NULL || identity == NULL) {
        return false;
    }
    return win_identity_from_handle(dir->handle, identity, true);
}

bool cp_platform_dir_matches_at(const CpDirRef *parent, const char *name,
                                const CpDirIdentity *owned)
{
    wchar_t wname[CP_NAME_CAP];
    if (parent == NULL || parent->handle == NULL || owned == NULL
        || !win_wide_name(name, wname)) {
        return false;
    }
    HANDLE check = INVALID_HANDLE_VALUE;
    if (!win_open_owned_at(parent->handle, wname, owned, &check)) {
        return false;
    }
    bool closed = (bool)(CloseHandle(check) != 0);
    return closed;
}

/* The name of a removed object stays while another program has it open. */
static bool win_name_absent_at(HANDLE parent, const wchar_t *name)
{
    HANDLE handle = INVALID_HANDLE_VALUE;
    NTSTATUS status = win_open_to_remove(parent, name, 0U, &handle);
    while (status == WinStatusDeletePending && win_wait_to_remove()) {
        status = win_open_to_remove(parent, name, 0U, &handle);
    }
    if (NT_SUCCESS(status)) {
        close_quiet(handle);
        return false;
    }
    return (bool)(status == WinStatusNameNotFound
                  || status == WinStatusPathNotFound);
}

static bool win_open_owned_at(HANDLE parent, const wchar_t *name,
                              const CpDirIdentity *owned, HANDLE *out)
{
    if (out == NULL) {
        return false;
    }
    *out = INVALID_HANDLE_VALUE;
    HANDLE handle = INVALID_HANDLE_VALUE;
    NTSTATUS status = win_open_directory(parent, name, DELETE, &handle);
    while (status == WinStatusSharingViolation && win_wait_to_open()) {
        status = win_open_directory(parent, name, DELETE, &handle);
    }
    if (!NT_SUCCESS(status)) {
        return false;
    }
    CpDirIdentity id = {0U, 0U};
    if (!win_identity_from_handle(handle, &id, true)
        || !dir_identity_equal(&id, owned)) {
        close_quiet(handle);
        return false;
    }
    *out = handle;
    return true;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
CpDirResult cp_platform_stage_create(const CpDirRef *parent, const char *name,
                                     const char *path, CpDirRef *root,
                                     CpDirIdentity *owned)
{
    if (root != NULL) {
        cp_platform_dir_init(root);
    }
    wchar_t wname[CP_NAME_CAP];
    if (parent == NULL || parent->handle == NULL || path == NULL
        || root == NULL || owned == NULL || !win_wide_name(name, wname)) {
        return CP_DIR_ERROR;
    }
    HANDLE handle = INVALID_HANDLE_VALUE;
    NTSTATUS status = win_relative_open_ex(parent->handle, wname,
        GENERIC_READ | GENERIC_WRITE | DELETE | SYNCHRONIZE | WRITE_DAC
            | READ_CONTROL | FILE_LIST_DIRECTORY | FILE_ADD_FILE
            | FILE_ADD_SUBDIRECTORY | FILE_TRAVERSE | FILE_READ_ATTRIBUTES,
        FILE_ATTRIBUTE_DIRECTORY,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, FILE_CREATE,
        FILE_OPEN_REPARSE_POINT | FILE_DIRECTORY_FILE
            | FILE_SYNCHRONOUS_IO_NONALERT, &handle);
    if (status == WinStatusCollision) {
        return CP_DIR_EXISTS;
    }
    if (!NT_SUCCESS(status)) {
        return CP_DIR_ERROR;
    }
    if (!win_set_private_dacl(handle)) {
        close_quiet(handle);
        return CP_DIR_UNCERTAIN;
    }
#ifdef COPPERLINE_TEST_FAULTS
    if (cp_test_stage_env_identity_fail(path,
                                        "COPPERLINE_TEST_STAGE_IDENTITY_FAIL")) {
        close_quiet(handle);
        return CP_DIR_UNCERTAIN;
    }
#endif
    CpDirIdentity id = {0U, 0U};
    if (!win_identity_from_handle(handle, &id, true)) {
        close_quiet(handle);
        return CP_DIR_UNCERTAIN;
    }
    root->handle = handle;
    *owned = id;
    return CP_DIR_OK;
}

static NTSTATUS win_rename_once(HANDLE source, void *block, ULONG size)
{
    IO_STATUS_BLOCK iosb = {0};
#ifdef COPPERLINE_COMPILER_MSVC
    return NtSetInformationFile(source, &iosb, block, size,
                                (ULONG)WIN_FILE_RENAME_INFORMATION);
#else
    return NtSetInformationFile(source, &iosb, block, size,
                                FileRenameInformation);
#endif
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool win_rename_handle_exclusive(HANDLE source, HANDLE parent,
                                        const char *dest_name)
{
    wchar_t wdest[CP_NAME_CAP];
    if (!win_wide_name(dest_name, wdest)) {
        return false;
    }
    size_t len = 0U;
    while (len < CP_NAME_CAP && wdest[len] != L'\0') {
        len++;
    }
    if (len == 0U || len >= CP_NAME_CAP) {
        return false;
    }
    union {
        FILE_RENAME_INFO info;
        BYTE bytes[sizeof(FILE_RENAME_INFO)
                    + CP_NAME_CAP * sizeof(wchar_t)];
    } buffer = {0};
    buffer.info.ReplaceIfExists = FALSE;
    buffer.info.RootDirectory = parent;
    buffer.info.FileNameLength = (DWORD)(len * sizeof(wchar_t));
    for (size_t i = 0U; i <= len; ++i) {
        buffer.info.FileName[i] = wdest[i];
    }
    ULONG block_size = (ULONG)(offsetof(FILE_RENAME_INFO, FileName)
        + len * sizeof(wchar_t));
    /* Windows refuses a block that is smaller than the structure, which has space
     * for more than one character. */
    if (block_size < (ULONG)sizeof(FILE_RENAME_INFO)) {
        block_size = (ULONG)sizeof(FILE_RENAME_INFO);
    }
    NTSTATUS status = win_rename_once(source, &buffer, block_size);
    unsigned tries = 0U;
    while ((status == WinStatusSharingViolation || status == WinStatusAccessDenied)
           && win_wait_to_rename(&tries)) {
        status = win_rename_once(source, &buffer, block_size);
    }
    return NT_SUCCESS(status);
}

static bool flush_fault(void)
{
#ifdef COPPERLINE_TEST_FAULTS
    if (cp_test_flush_failures > 0U) {
        cp_test_flush_failures--;
        return true;
    }
#endif
    return false;
}

bool cp_platform_file_flush(CpPlatformFile *file)
{
    return (bool)(file != NULL && file->handle != NULL && !flush_fault()
                  && FlushFileBuffers(file->handle) != 0);
}

bool cp_platform_dir_flush(const CpDirRef *dir)
{
    return (bool)(dir != NULL && dir->handle != NULL && !flush_fault());
}

/* Open one regular file itself, not the target of a reparse point, to move it or
 * to see if a move is possible. */
static HANDLE win_open_plain(const CpDirRef *parent, const char *name,
                             ACCESS_MASK access)
{
    wchar_t wname[CP_NAME_CAP];
    HANDLE handle = INVALID_HANDLE_VALUE;
    if (parent == NULL || parent->handle == NULL
        || !win_wide_name(name, wname)) {
        return INVALID_HANDLE_VALUE;
    }
    const WinPlace place = {NULL, parent->handle, wname};
    if (!NT_SUCCESS(win_open_same(&place, access, true, &handle))) {
        return INVALID_HANDLE_VALUE;
    }
    BY_HANDLE_FILE_INFORMATION info;
    if (GetFileType(handle) != FILE_TYPE_DISK
        || GetFileInformationByHandle(handle, &info) == 0
        || (info.dwFileAttributes & (DWORD)(FILE_ATTRIBUTE_DIRECTORY
            | FILE_ATTRIBUTE_DEVICE | FILE_ATTRIBUTE_REPARSE_POINT)) != 0U) {
        close_quiet(handle);
        return INVALID_HANDLE_VALUE;
    }
    return handle;
}

bool cp_platform_file_move_at(const CpDirRef *from, const char *from_name,
                              const CpDirRef *to, const char *to_name)
{
    if (to == NULL || to->handle == NULL) {
        return false;
    }
    HANDLE handle = win_open_plain(from, from_name, DELETE);
    if (handle == INVALID_HANDLE_VALUE) {
        return false;
    }
    const bool moved = win_rename_handle_exclusive(handle, to->handle, to_name);
    const bool closed = (bool)(CloseHandle(handle) != 0);
    return (bool)(moved && closed);
}

bool cp_platform_file_mode_copy(const CpPlatformFile *from, CpPlatformFile *to)
{
    return (bool)(from != NULL && from->handle != NULL && to != NULL
                  && to->handle != NULL);
}

bool cp_platform_dir_mode_copy(const CpDirRef *from, const CpDirRef *to)
{
    return (bool)(from != NULL && from->handle != NULL && to != NULL
                  && to->handle != NULL);
}

/* A read-only file refuses the write access, and a file that another program
 * keeps for itself gives a sharing violation. */
bool cp_platform_file_writable_at(const CpDirRef *parent, const char *name)
{
    HANDLE handle = win_open_plain(parent, name, GENERIC_WRITE | DELETE);
    if (handle == INVALID_HANDLE_VALUE) {
        return false;
    }
    return (bool)(CloseHandle(handle) != 0);
}

/* No other process can open the file while this handle is open. */
CpDirResult cp_platform_lock_at(const CpDirRef *dir, const char *name,
                                CpPlatformFile *lock)
{
    wchar_t wname[CP_NAME_CAP];
    HANDLE handle = INVALID_HANDLE_VALUE;
    if (dir == NULL || dir->handle == NULL || lock == NULL
        || !win_wide_name(name, wname)) {
        return CP_DIR_ERROR;
    }
    const NTSTATUS status = win_relative_open_ex(dir->handle, wname,
        FILE_WRITE_DATA | FILE_READ_ATTRIBUTES | SYNCHRONIZE,
        (ULONG)FILE_ATTRIBUTE_NORMAL, 0U, FILE_OPEN_IF,
        FILE_OPEN_REPARSE_POINT | FILE_NON_DIRECTORY_FILE
            | FILE_SYNCHRONOUS_IO_NONALERT, &handle);
    if (!NT_SUCCESS(status)) {
        return status == WinStatusSharingViolation ? CP_DIR_EXISTS
                                                   : CP_DIR_ERROR;
    }
    *lock = (CpPlatformFile){-1, handle, false, {0}};
    return CP_DIR_OK;
}

bool cp_platform_rmdir_at(const CpDirRef *parent, const char *name)
{
    wchar_t wname[CP_NAME_CAP];
    if (parent == NULL || parent->handle == NULL
        || !win_wide_name(name, wname)) {
        return false;
    }
    const WinPlace place = {NULL, parent->handle, wname};
    return NT_SUCCESS(win_remove_place(&place, WIN_KIND_REAL_DIRECTORY));
}

bool cp_platform_publish(const CpDirRef *parent, const char *stage_name,
                         const CpDirRef *root, const CpDirIdentity *owned,
                         const char *dest_name)
{
    wchar_t wstage[CP_NAME_CAP];
    if (parent == NULL || parent->handle == NULL || root == NULL
        || root->handle == NULL || root->handle == INVALID_HANDLE_VALUE
        || owned == NULL || !win_wide_name(stage_name, wstage)
        || !win_name_ok(dest_name)) {
        return false;
    }
    CpDirIdentity root_id = {0U, 0U};
    if (!win_identity_from_handle(root->handle, &root_id, true)
        || !dir_identity_equal(&root_id, owned)) {
        return false;
    }
    HANDLE check = INVALID_HANDLE_VALUE;
    if (!win_open_owned_at(parent->handle, wstage, owned, &check)) {
        return false;
    }
    bool check_closed = (bool)(CloseHandle(check) != 0);
    if (!check_closed) {
        return false;
    }
    return win_rename_handle_exclusive(root->handle, parent->handle,
                                       dest_name);
}

enum { WIN_CLEAN_BUF = 2048 };

typedef union {
    FILE_ID_BOTH_DIR_INFO info;
    BYTE bytes[WIN_CLEAN_BUF];
} WinCleanBuffer;

typedef struct {
    HANDLE dir;
    WinCleanBuffer buffer;
    DWORD offset;
    bool need_fetch;
    wchar_t name[CP_NAME_CAP];
    CpDirIdentity id;
} WinCleanLevel;

static bool win_entry_name(const FILE_ID_BOTH_DIR_INFO *entry,
                           wchar_t out[CP_NAME_CAP])
{
    if ((entry->FileNameLength % sizeof(wchar_t)) != 0U) {
        return false;
    }
    size_t chars = (size_t)entry->FileNameLength / sizeof(wchar_t);
    if (chars == 0U || chars >= CP_NAME_CAP) {
        return false;
    }
    for (size_t i = 0U; i < chars; ++i) {
        out[i] = entry->FileName[i];
    }
    out[chars] = L'\0';
    return true;
}

static bool win_is_dot_name(const wchar_t *name)
{
    if (name[0] != L'.') {
        return false;
    }
    return (bool)(name[1] == L'\0'
        || (name[1] == L'.' && name[2] == L'\0'));
}

static const FILE_ID_BOTH_DIR_INFO *win_entry_at(const WinCleanLevel *level,
                                                 DWORD offset)
{
    return (const FILE_ID_BOTH_DIR_INFO *)(const void *)(level->buffer.bytes
                                                          + offset);
}

static int win_fetch_batch(WinCleanLevel *level)
{
    if (GetFileInformationByHandleEx(level->dir, FileIdBothDirectoryInfo,
            level->buffer.bytes, (DWORD)WIN_CLEAN_BUF) != 0) {
        level->offset = 0U;
        level->need_fetch = false;
        return 1;
    }
    return GetLastError() == ERROR_NO_MORE_FILES ? 0 : -1;
}

static bool win_advance_entry(WinCleanLevel *level)
{
    const FILE_ID_BOTH_DIR_INFO *entry = win_entry_at(level, level->offset);
    DWORD next = entry->NextEntryOffset;
    if (next == 0U) {
        level->need_fetch = true;
        return true;
    }
    if (next >= (DWORD)WIN_CLEAN_BUF || level->offset > (DWORD)WIN_CLEAN_BUF - next) {
        return false;
    }
    level->offset += next;
    return true;
}

/* An entry of the list can be a removed file that another program had open. Its
 * directory is empty only when it is gone, so there is nothing more to do here.
 * A file that another program moved out of the tree looks the same. */
static bool win_entry_removed(NTSTATUS status)
{
    return (bool)(status == WinStatusDeletePending
                  || status == WinStatusNameNotFound);
}

static bool win_dispose_relative(HANDLE parent, const wchar_t *name,
                                 const CpDirIdentity *expected)
{
    HANDLE handle = INVALID_HANDLE_VALUE;
    const NTSTATUS status = win_open_to_remove(parent, name, DELETE, &handle);
    if (!NT_SUCCESS(status)) {
        return win_entry_removed(status);
    }
    CpDirIdentity found = {0U, 0U};
    const bool marked = (bool)(win_identity_from_handle(handle, &found, false)
        && dir_identity_equal(&found, expected)
        && win_mark_removed(handle, true));
    bool closed = CloseHandle(handle) != 0;
    return (bool)(marked && closed);
}

static int win_cleanup_push_child(WinCleanLevel *levels, unsigned *top,
                                  HANDLE parent, const wchar_t *name,
                                  const CpDirIdentity *expected)
{
    if (*top + 1U >= (unsigned)(CP_MAX_TREE_DEPTH + 2)) {
        return -1;
    }
    HANDLE child = INVALID_HANDLE_VALUE;
    const NTSTATUS status = win_open_to_remove(parent, name,
                                               FILE_LIST_DIRECTORY, &child);
    if (!NT_SUCCESS(status)) {
        return win_entry_removed(status) ? 0 : -1;
    }
    CpDirIdentity found = {0U, 0U};
    if (!win_identity_from_handle(child, &found, true)
        || !dir_identity_equal(&found, expected)) {
        close_quiet(child);
        return -1;
    }
    size_t len = 0U;
    while (len + 1U < CP_NAME_CAP && name[len] != L'\0') {
        levels[*top + 1U].name[len] = name[len];
        len++;
    }
    if (name[len] != L'\0') {
        close_quiet(child);
        return -1;
    }
    levels[*top + 1U].name[len] = L'\0';
    (*top)++;
    levels[*top].dir = child;
    levels[*top].offset = 0U;
    levels[*top].need_fetch = true;
    levels[*top].id = found;
    return 0;
}

static bool win_cleanup_finish_child(WinCleanLevel *levels, unsigned *top)
{
    WinCleanLevel *child = &levels[*top];
    HANDLE parent = levels[*top - 1U].dir;
    bool disposed = win_dispose_relative(parent, child->name, &child->id);
    if (!disposed) {
        return false;
    }
    bool closed = CloseHandle(child->dir) != 0;
    child->dir = NULL;
    if (!closed) {
        return false;
    }
    (*top)--;
    return true;
}

static void win_close_levels(WinCleanLevel *levels, unsigned top)
{
    for (unsigned i = 0U; i <= top && i < (unsigned)(CP_MAX_TREE_DEPTH + 2); ++i) {
        if (levels[i].dir != NULL && levels[i].dir != INVALID_HANDLE_VALUE) {
            close_quiet(levels[i].dir);
            levels[i].dir = NULL;
        }
    }
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool win_process_entry(WinCleanLevel *levels, unsigned *top,
                              unsigned *work)
{
    WinCleanLevel *cur = &levels[*top];
    const FILE_ID_BOTH_DIR_INFO *entry = win_entry_at(cur, cur->offset);
    wchar_t name[CP_NAME_CAP] = {0};
    if (!win_entry_name(entry, name)) {
        return false;
    }
    CpDirIdentity entry_id;
    entry_id.part1 = levels[0].id.part1;
    entry_id.part2 = (uint64_t)entry->FileId.QuadPart;
    bool is_dir = (entry->FileAttributes
                   & (DWORD)FILE_ATTRIBUTE_DIRECTORY) != 0U;
    bool is_reparse = (entry->FileAttributes
                       & (DWORD)FILE_ATTRIBUTE_REPARSE_POINT) != 0U;
    if (!win_advance_entry(cur)) {
        return false;
    }
    if (win_is_dot_name(name)) {
        return true;
    }
    (*work)++;
    if (*work > 4096U) {
        return false;
    }
    if (is_dir && !is_reparse) {
        if (win_cleanup_push_child(levels, top, cur->dir, name,
                                   &entry_id) != 0) {
            return false;
        }
#ifdef COPPERLINE_TEST_FAULTS
        run_fs_hook(CP_TEST_FS_CLEANUP_CHILD);
#endif
        return true;
    }
    return win_dispose_relative(cur->dir, name, &entry_id);
}

static bool win_finish_removed_root(HANDLE root_handle)
{
    const bool marked = win_mark_removed(root_handle, true);
    bool closed = (bool)(CloseHandle(root_handle) != 0);
    return (bool)(marked && closed);
}

static bool win_open_root_to_remove(HANDLE parent, const wchar_t *name,
                                    const CpDirIdentity *owned, HANDLE *out)
{
    CpDirIdentity id = {0U, 0U};
    if (!NT_SUCCESS(win_open_to_remove(parent, name,
                                       DELETE | FILE_LIST_DIRECTORY, out))) {
        return false;
    }
    if (!win_identity_from_handle(*out, &id, true)
        || !dir_identity_equal(&id, owned)) {
        close_quiet(*out);
        *out = INVALID_HANDLE_VALUE;
        return false;
    }
    return true;
}

static bool win_cleanup_traverse(WinCleanLevel *levels)
{
    unsigned top = 0U;
    unsigned work = 0U;
    bool ok = true;
    while (ok) {
        if (!levels[top].need_fetch) {
            ok = win_process_entry(levels, &top, &work);
            continue;
        }
        int fetched = win_fetch_batch(&levels[top]);
        if (fetched > 0) {
            ok = win_process_entry(levels, &top, &work);
        } else if (fetched < 0) {
            ok = false;
        } else if (top == 0U) {
            break;
        } else {
            ok = win_cleanup_finish_child(levels, &top);
        }
    }
    return ok;
}

bool cp_platform_remove_owned_at(const CpDirRef *parent, const char *name,
                                 const char *path, CpDirRef *root,
                                 const CpDirIdentity *owned)
{
    wchar_t wname[CP_NAME_CAP];
    if (parent == NULL || parent->handle == NULL || path == NULL
        || root == NULL || root->handle == NULL || owned == NULL
        || !win_wide_name(name, wname)) {
        return false;
    }
#ifdef COPPERLINE_TEST_FAULTS
    test_maybe_swap_root(path);
    run_fs_hook(CP_TEST_FS_CLEANUP_ROOT);
#endif
    CpDirIdentity root_id = {0U, 0U};
    if (!win_identity_from_handle(root->handle, &root_id, true)
        || !dir_identity_equal(&root_id, owned)) {
        return false;
    }
    bool root_closed = (bool)(CloseHandle(root->handle) != 0);
    root->handle = NULL;
    if (!root_closed) {
        return false;
    }
    HANDLE fresh = INVALID_HANDLE_VALUE;
    if (!win_open_root_to_remove(parent->handle, wname, owned, &fresh)) {
        return false;
    }
    WinCleanLevel levels[CP_MAX_TREE_DEPTH + 2U] = {{0}};
    levels[0].dir = fresh;
    levels[0].need_fetch = true;
    levels[0].id.part1 = owned->part1;
    levels[0].id.part2 = owned->part2;
    if (!win_cleanup_traverse(levels)) {
        win_close_levels(levels, (unsigned)(CP_MAX_TREE_DEPTH + 1U));
        return false;
    }
#ifdef COPPERLINE_TEST_FAULTS
    run_fs_hook(CP_TEST_FS_CLEANUP_FINAL);
#endif
    HANDLE final_check = INVALID_HANDLE_VALUE;
    if (!win_open_root_to_remove(parent->handle, wname, owned, &final_check)) {
        close_quiet(fresh);
        return false;
    }
    bool check_closed = (bool)(CloseHandle(final_check) != 0);
    if (!check_closed) {
        close_quiet(fresh);
        return false;
    }
    levels[0].dir = NULL;
    if (!win_finish_removed_root(fresh)) {
        return false;
    }
    return win_name_absent_at(parent->handle, wname);
}

/* Open the directory above a tree only to find the tree. This needs no sharing. */
static HANDLE win_open_above(const char *path)
{
    char win[CP_PATH_CAP];
    CpDirIdentity id = {0U, 0U};
    to_win_path(win, path);
    HANDLE handle = CreateFileA(win, FILE_READ_ATTRIBUTES | SYNCHRONIZE,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
        OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT,
        NULL);
    if (handle != INVALID_HANDLE_VALUE
        && !win_identity_from_handle(handle, &id, true)) {
        close_quiet(handle);
        return INVALID_HANDLE_VALUE;
    }
    return handle;
}

/* All waits here are those of a removal, so a stop does not end them. */
bool cp_platform_remove_owned_tree(const char *root, const CpDirIdentity *owned)
{
    if (!cp_printable(root) || owned == NULL) {
        return false;
    }
    char parent_path[CP_PATH_CAP];
    char base[CP_NAME_CAP];
    wchar_t wbase[CP_NAME_CAP];
    if (!cp_path_split_parent(parent_path, base, root)
        || !win_wide_name(base, wbase)) {
        return false;
    }
    CpDirRef parent;
    cp_platform_dir_init(&parent);
    HANDLE above = win_open_above(parent_path);
    if (above == INVALID_HANDLE_VALUE) {
        return false;
    }
    parent.handle = above;
    CpDirRef child;
    cp_platform_dir_init(&child);
    HANDLE top = INVALID_HANDLE_VALUE;
    bool removed = false;
    if (win_open_root_to_remove(above, wbase, owned, &top)) {
        child.handle = top;
        removed = cp_platform_remove_owned_at(&parent, base, root, &child,
                                              owned);
    }
    bool child_closed = cp_platform_dir_close(&child);
    bool parent_closed = cp_platform_dir_close(&parent);
    return (bool)(removed && child_closed && parent_closed);
}

static HANDLE open_nul(DWORD access)
{
    SECURITY_ATTRIBUTES security = {sizeof security, NULL, TRUE};
    return CreateFileA("NUL", access, FILE_SHARE_READ | FILE_SHARE_WRITE,
                       &security, OPEN_EXISTING, 0U, NULL);
}

/* The console of this process: "CONIN$" or "CONOUT$". */
static HANDLE open_console(const char *name)
{
    SECURITY_ATTRIBUTES security = {sizeof security, NULL, TRUE};
    return CreateFileA(name, GENERIC_READ | GENERIC_WRITE,
                       FILE_SHARE_READ | FILE_SHARE_WRITE, &security,
                       OPEN_EXISTING, 0U, NULL);
}

/* input is NULL for an empty input. With terminal, the child uses the console
 * of this process. */
typedef struct {
    HANDLE input;
    HANDLE output;
    bool terminal;
} ChildFiles;

static bool start_process(const char *exe, char *line, const ChildFiles *files,
                          HANDLE *job_out, PROCESS_INFORMATION *info)
{
    HANDLE job = CreateJobObjectW(NULL, NULL);
    HANDLE empty = open_nul(GENERIC_READ);
    HANDLE error_sink = files->terminal ? open_console("CONOUT$")
                                        : open_nul(GENERIC_WRITE);
    if (job == NULL || empty == INVALID_HANDLE_VALUE
        || error_sink == INVALID_HANDLE_VALUE) {
        close_quiet(job);
        close_quiet(empty);
        close_quiet(error_sink);
        return false;
    }
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits = {0};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE
        | JOB_OBJECT_LIMIT_JOB_MEMORY;
    limits.JobMemoryLimit = (SIZE_T)CP_CHILD_MAX_MEMORY_MIB
        * (SIZE_T)1048576U;
    STARTUPINFOA startup = {0};
    startup.cb = (DWORD)sizeof startup;
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = files->input == NULL ? empty : files->input;
    startup.hStdOutput = files->output;
    startup.hStdError = error_sink;
    bool ok = SetInformationJobObject(job, JobObjectExtendedLimitInformation,
        &limits, (DWORD)sizeof limits) != 0;
    if (ok) {
        ok = CreateProcessA(exe, line, NULL, NULL, TRUE,
            files->terminal ? CREATE_SUSPENDED
                            : CREATE_SUSPENDED | CREATE_NO_WINDOW,
            NULL, NULL, &startup, info) != 0;
    }
    close_quiet(empty);
    close_quiet(error_sink);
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

typedef enum {
    WAIT_STEP_RUNNING = 0,
    WAIT_STEP_EXITED = 1,
    WAIT_STEP_TIMEOUT = 2,
    WAIT_STEP_TOO_LARGE = 3,
    WAIT_STEP_FAILED = 4
} WaitStep;

typedef struct {
    HANDLE process;
    HANDLE output;
    size_t out_cap;
    uint64_t start;
    unsigned timeout_ms;
} WaitState;

static WaitStep wait_step(const WaitState *wait)
{
    LARGE_INTEGER size = {0};
    if (GetFileSizeEx(wait->output, &size) == 0 || size.QuadPart < 0) {
        return WAIT_STEP_FAILED;
    }
    if ((unsigned long long)size.QuadPart >= (unsigned long long)wait->out_cap) {
        return WAIT_STEP_TOO_LARGE;
    }
    uint64_t now = 0U;
    if (!cp_platform_clock_ms(&now) || now < wait->start) {
        return WAIT_STEP_FAILED;
    }
    if (now - wait->start >= (uint64_t)wait->timeout_ms
        || cp_platform_interrupted()) {
        return WAIT_STEP_TIMEOUT;
    }
    uint64_t remaining = (uint64_t)wait->timeout_ms - (now - wait->start);
    DWORD slice = remaining > 2U ? 2U : (DWORD)remaining;
    DWORD waited = WaitForSingleObject(wait->process, slice);
    if (waited == WAIT_OBJECT_0) {
        return WAIT_STEP_EXITED;
    }
    return waited == WAIT_TIMEOUT ? WAIT_STEP_RUNNING : WAIT_STEP_FAILED;
}

static CpSpawnResult wait_outcome(WaitStep step, HANDLE process)
{
    CpSpawnResult result = CP_SPAWN_OK;
    if (step == WAIT_STEP_TIMEOUT) {
        result = CP_SPAWN_TIMEOUT;
    } else if (step == WAIT_STEP_TOO_LARGE) {
        result = CP_SPAWN_TOO_LARGE;
    } else if (step == WAIT_STEP_FAILED) {
        result = CP_SPAWN_FAILED;
    }
    if (step != WAIT_STEP_EXITED) {
        terminate_quiet(process);
        if (WaitForSingleObject(process, 5000U) != WAIT_OBJECT_0) {
            result = CP_SPAWN_FAILED;
        }
    }
    return result;
}

static CpSpawnResult wait_process(HANDLE job, PROCESS_INFORMATION *info,
                                  unsigned timeout_ms, HANDLE output,
                                  size_t out_cap, int *exit_code)
{
    WaitState wait = {info->hProcess, output, out_cap, 0U, timeout_ms};
    WaitStep step = WAIT_STEP_RUNNING;
    if (!cp_platform_clock_ms(&wait.start)) {
        step = WAIT_STEP_FAILED;
    }
    unsigned ticks = timeout_ms / 2U + 4U;
    for (unsigned tick = 0U; tick < ticks && step == WAIT_STEP_RUNNING; ++tick) {
        step = wait_step(&wait);
    }
    if (step == WAIT_STEP_RUNNING) {
        step = WAIT_STEP_TIMEOUT;
    }
    CpSpawnResult result = wait_outcome(step, info->hProcess);
    DWORD code = 1U;
    bool got_code = GetExitCodeProcess(info->hProcess, &code) != 0;
    close_quiet(info->hThread);
    close_quiet(info->hProcess);
    close_quiet(job);
    if (result != CP_SPAWN_OK) {
        return result;
    }
    if (!got_code) {
        return CP_SPAWN_FAILED;
    }
    *exit_code = (int)code;
    return code != 0U ? CP_SPAWN_EXIT : CP_SPAWN_OK;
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

/* What a caller asks for, and where the result goes. */
typedef struct {
    const char *const *argv;
    unsigned timeout_ms;
    char *out;
    size_t out_cap;
    size_t *out_len;
    int *exit_code;
} SpawnRequest;

static bool request_ok(const SpawnRequest *r, unsigned longest_ms)
{
    if (r->argv == NULL || r->argv[0] == NULL || r->out == NULL
        || r->out_len == NULL || r->exit_code == NULL || r->out_cap == 0U
        || r->timeout_ms < CP_MIN_TIMEOUT_MS || r->timeout_ms > longest_ms
        || !cp_platform_is_absolute(r->argv[0])) {
        return false;
    }
    r->out_len[0] = 0U;
    r->out[0] = '\0';
    r->exit_code[0] = 0;
    return true;
}

/* Run the child to its end. This does not close the files. */
static CpSpawnResult run_child(const SpawnRequest *r, const ChildFiles *files)
{
    char line[WIN_LINE_CAP];
    PROCESS_INFORMATION info = {0};
    HANDLE job = NULL;
    cp_platform_process_add();
    if (!build_line(line, sizeof line, r->argv)
        || !start_process(r->argv[0], line, files, &job, &info)) {
        return CP_SPAWN_FAILED;
    }
    CpSpawnResult result = wait_process(job, &info, r->timeout_ms,
                                        files->output, r->out_cap,
                                        r->exit_code);
    if (result == CP_SPAWN_OK || result == CP_SPAWN_EXIT) {
        bool read_ok = true;
        CpSpawnResult read_res = read_capture(files->output, r->out,
                                              r->out_cap, r->out_len, &read_ok);
        if (!read_ok || read_res != CP_SPAWN_OK) {
            result = read_res;
        }
    }
    return result;
}

enum { WIN_SHARE_ALL = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE };

CpSpawnResult cp_platform_spawn_capture(const char *const *argv, unsigned timeout_ms,
    const char *project_root, const char *library_root,
    char *out, size_t out_cap, size_t *out_len, int *exit_code)
{
    const SpawnRequest request = {argv, timeout_ms, out, out_cap, out_len,
                                  exit_code};
    if (!request_ok(&request, CP_CHILD_MAX_TIMEOUT_MS)) {
        return CP_SPAWN_FAILED;
    }
    ChildFiles files = {NULL, NULL, false};
    files.output = open_capture_file(project_root, library_root,
                                     (ULONG)WIN_SHARE_ALL);
    if (files.output == INVALID_HANDLE_VALUE) {
        return CP_SPAWN_FAILED;
    }
    CpSpawnResult result = run_child(&request, &files);
    close_quiet(files.output);
    return result;
}

/* A temporary file that has the bytes, at its start. */
static HANDLE create_input_file(const char *input, size_t length)
{
    LARGE_INTEGER zero = {0};
    DWORD wrote = 0U;
    if (length > (size_t)0x7FFFFFFFU) {
        return INVALID_HANDLE_VALUE;
    }
    HANDLE file = open_capture_file(NULL, NULL, 0U);
    if (file != INVALID_HANDLE_VALUE
        && (WriteFile(file, input, (DWORD)length, &wrote, NULL) == 0
            || wrote != (DWORD)length
            || SetFilePointerEx(file, zero, NULL, FILE_BEGIN) == 0)) {
        close_quiet(file);
        return INVALID_HANDLE_VALUE;
    }
    return file;
}

static CpSpawnResult run_with_input(const SpawnRequest *r, const char *input,
                                    size_t length, bool terminal)
{
    if (input == NULL) {
        return CP_SPAWN_FAILED;
    }
    CpSpawnResult result = CP_SPAWN_FAILED;
    ChildFiles files = {NULL, INVALID_HANDLE_VALUE, terminal};
    files.input = create_input_file(input, length);
    if (files.input != INVALID_HANDLE_VALUE) {
        files.output = open_capture_file(NULL, NULL, (ULONG)WIN_SHARE_ALL);
        if (files.output != INVALID_HANDLE_VALUE) {
            result = run_child(r, &files);
        }
    }
    close_quiet(files.input);
    close_quiet(files.output);
    return result;
}

CpSpawnResult cp_platform_spawn_input(const char *const *argv, unsigned timeout_ms,
    const char *input, size_t input_len,
    char *out, size_t out_cap, size_t *out_len, int *exit_code)
{
    const SpawnRequest request = {argv, timeout_ms, out, out_cap, out_len,
                                  exit_code};
    return request_ok(&request, CP_MAX_TIMEOUT_MS)
        ? run_with_input(&request, input, input_len, false) : CP_SPAWN_FAILED;
}

bool cp_platform_has_terminal(void)
{
    DWORD mode = 0U;
    HANDLE console = open_console("CONIN$");
    const bool ready = (bool)(console != INVALID_HANDLE_VALUE
                              && GetConsoleMode(console, &mode) != 0);
    close_quiet(console);
    return ready;
}

/* A write to a console waits while a person holds its output. */
bool cp_platform_terminal_write(const char *data, size_t len)
{
    enum { CONSOLE_CHUNK = 4096 };
    DWORD mode = 0U;
    size_t offset = 0U;
    if (data == NULL || !cp_platform_has_terminal()) {
        return false;
    }
    HANDLE console = open_console("CONOUT$");
    bool good = (bool)(console != INVALID_HANDLE_VALUE
                       && GetConsoleMode(console, &mode) != 0);
    while (good && offset < len) {
        const size_t rest = len - offset;
        DWORD part = 0U;
        good = (bool)(WriteFile(console, data + offset,
                          (DWORD)(rest > (size_t)CONSOLE_CHUNK
                                      ? (size_t)CONSOLE_CHUNK : rest),
                          &part, NULL) != 0 && part > 0U);
        offset += (size_t)part;
    }
    close_quiet(console);
    return good;
}

CpSpawnResult cp_platform_spawn_terminal(const char *const *argv, unsigned timeout_ms,
    const char *input, size_t input_len,
    char *out, size_t out_cap, size_t *out_len, int *exit_code)
{
    const SpawnRequest request = {argv, timeout_ms, out, out_cap, out_len,
                                  exit_code};
    DWORD mode = 0U;
    if (!request_ok(&request, CP_TERMINAL_TIMEOUT_MS)) {
        return CP_SPAWN_FAILED;
    }
    HANDLE console = open_console("CONIN$");
    const bool known = (bool)(console != INVALID_HANDLE_VALUE
                              && GetConsoleMode(console, &mode) != 0);
    CpSpawnResult result = known
        ? run_with_input(&request, input, input_len, true) : CP_SPAWN_FAILED;
    /* A child that was stopped can leave the echo of the console off. */
    if (known && SetConsoleMode(console, mode) == 0) {
        result = CP_SPAWN_FAILED;
    }
    close_quiet(console);
    return result;
}

/* The files that only an administrator can change */

bool cp_platform_ssh_keygen(char out[CP_PATH_CAP])
{
    char system[CP_PATH_CAP];
    const UINT length = GetSystemDirectoryA(system, (UINT)sizeof system);
    return (bool)(length > 0U && length < (UINT)sizeof system
                  && cp_platform_is_absolute(system)
                  && cp_path_join(out, system, "OpenSSH/ssh-keygen.exe"));
}

/* The variable ProgramFiles belongs to the caller. Only an administrator can
 * change this value of the registry. A value that has the name of a variable
 * has another type, and it is refused. */
bool cp_platform_approvers(char out[CP_PATH_CAP])
{
    char directory[CP_PATH_CAP] = {0};
    HKEY key = NULL;
    DWORD type = 0U;
    /* The value can have no null character at its end. */
    DWORD size = (DWORD)sizeof directory - 1U;
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE,
            "SOFTWARE\\Microsoft\\Windows\\CurrentVersion", 0U,
            KEY_QUERY_VALUE | KEY_WOW64_64KEY, &key) != ERROR_SUCCESS) {
        return false;
    }
    const LSTATUS status = RegQueryValueExA(key, "ProgramFilesDir", NULL, &type,
                                            (BYTE *)directory, &size);
    const bool closed = (bool)(RegCloseKey(key) == ERROR_SUCCESS);
    return (bool)(status == ERROR_SUCCESS && closed && type == REG_SZ
                  && cp_platform_is_absolute(directory)
                  && cp_path_join(out, directory, "copperline/approvers"));
}

enum {
    /* A right in this list lets a user change the object itself. */
    WIN_CHANGE_OBJECT = DELETE | WRITE_DAC | WRITE_OWNER,
    WIN_CHANGE_FILE = WIN_CHANGE_OBJECT | FILE_WRITE_DATA | FILE_APPEND_DATA
        | FILE_WRITE_EA | FILE_WRITE_ATTRIBUTES,
    /* The directory of the list. */
    WIN_CHANGE_DIRECTORY = WIN_CHANGE_FILE | FILE_DELETE_CHILD,
    /* A directory above it. A new entry there does no harm: standard users can
     * add a directory to the root of the system volume. */
    WIN_CHANGE_PARENT = WIN_CHANGE_OBJECT | FILE_DELETE_CHILD,
    /* DELETE has no effect on the root of a volume. */
    WIN_CHANGE_ROOT = WRITE_DAC | WRITE_OWNER | FILE_DELETE_CHILD,
    WIN_SECURITY_CAP = 16384
};

/* A token for AccessCheck, or NULL. An administrator with full rights can
 * change each file, so there is no token then. */
static HANDLE open_check_token(void)
{
    HANDLE token = NULL;
    HANDLE copy = NULL;
    TOKEN_ELEVATION elevation = {0};
    DWORD size = 0U;
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY | TOKEN_DUPLICATE,
                         &token) == 0) {
        return NULL;
    }
    if (GetTokenInformation(token, TokenElevation, &elevation,
                            (DWORD)sizeof elevation, &size) == 0
        || elevation.TokenIsElevated != 0U
        || DuplicateToken(token, SecurityIdentification, &copy) == 0) {
        copy = NULL;
    }
    close_quiet(token);
    return copy;
}

/* The object is not a link, and the user has none of the rights. */
static bool entry_protected(const char *path, HANDLE token, DWORD rights,
                            bool directory)
{
    /* Too large for the stack. The engine has one thread. */
    static union {
        SECURITY_DESCRIPTOR align;
        BYTE bytes[WIN_SECURITY_CAP];
    } security; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    GENERIC_MAPPING mapping = {FILE_GENERIC_READ, FILE_GENERIC_WRITE,
                               FILE_GENERIC_EXECUTE, FILE_ALL_ACCESS};
    PRIVILEGE_SET privileges = {0};
    DWORD privileges_size = (DWORD)sizeof privileges;
    DWORD needed = 0U;
    DWORD granted = 0U;
    BOOL allowed = FALSE;
    BY_HANDLE_FILE_INFORMATION info;
    HANDLE handle = CreateFileA(path, READ_CONTROL | FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
        OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT,
        NULL);
    if (handle == INVALID_HANDLE_VALUE) {
        return false;
    }
    const DWORD kind = (DWORD)(FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_DEVICE
                               | FILE_ATTRIBUTE_REPARSE_POINT);
    const DWORD expected = directory ? (DWORD)FILE_ATTRIBUTE_DIRECTORY : 0U;
    const bool known = (bool)(GetFileType(handle) == FILE_TYPE_DISK
        && GetFileInformationByHandle(handle, &info) != 0
        && (info.dwFileAttributes & kind) == expected
        && GetKernelObjectSecurity(handle, OWNER_SECURITY_INFORMATION
               | GROUP_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION,
               security.bytes, (DWORD)sizeof security.bytes, &needed) != 0);
    /* The check fails without an error if the user has no right at all. */
    const bool checked = (bool)(known
        && AccessCheck(security.bytes, token, MAXIMUM_ALLOWED, &mapping,
                       &privileges, &privileges_size, &granted, &allowed) != 0);
    const bool closed = (bool)(CloseHandle(handle) != 0);
    return (bool)(checked && closed && (allowed == 0 || (granted & rights) == 0U));
}

/* Check the file, and then each directory up to the root of the volume. The
 * check also ends at base, which a test trusts. base is NULL in the product. */
static bool path_protected(const char *path, const char *base, HANDLE token) // NOLINT(bugprone-easily-swappable-parameters)
{
    enum { MAX_LEVELS = 32 };
    char part[CP_PATH_CAP];
    char name[CP_NAME_CAP];
    char above[CP_PATH_CAP];
    to_win_path(part, path);
    bool good = entry_protected(part, token, (DWORD)WIN_CHANGE_FILE, false);
    bool root = false;
    bool trusted = false;
    for (unsigned level = 0U; level < (unsigned)MAX_LEVELS && good && !root
                              && !trusted; ++level) {
        good = cp_path_split_parent(above, name, part);
        good = (bool)(good && cp_copy(part, sizeof part, above));
        /* "C:\", because the root of a volume keeps its separator. */
        root = (bool)(good && part[3] == '\0');
        trusted = (bool)(good && base != NULL && cp_text_is(part, base));
        const int rights = root ? WIN_CHANGE_ROOT
            : (level == 0U ? WIN_CHANGE_DIRECTORY : WIN_CHANGE_PARENT);
        good = (bool)(good && (trusted
            || entry_protected(part, token, (DWORD)rights, true)));
    }
    return (bool)(good && (root || trusted));
}

bool cp_platform_protected(const char *path)
{
    if (path == NULL || !cp_platform_is_absolute(path) || path[1] != ':') {
        return false;
    }
    HANDLE token = open_check_token();
    if (token == NULL) {
        return false;
    }
    const bool good = path_protected(path, NULL, token);
    close_quiet(token);
    return good;
}

#ifdef COPPERLINE_TEST_FAULTS
bool cp_test_path_protected(const char *base, const char *path, HANDLE token);
bool cp_test_create_junction(const char *link_path, const char *target_path);

bool cp_test_create_junction(const char *link_path, const char *target_path)
{
    return test_create_junction(link_path, target_path);
}

/* The rules for another token. With base, only below this directory. */
bool cp_test_path_protected(const char *base, const char *path, HANDLE token)
{
    char trusted[CP_PATH_CAP];
    if (base != NULL) {
        to_win_path(trusted, base);
    }
    return path_protected(path, base == NULL ? NULL : trusted, token);
}
#endif
