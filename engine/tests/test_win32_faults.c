#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winioctl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "../src/cp_limits.h"
#include "../src/platform/platform.h"
#include "../src/text.h"

enum {
    TEST_GUARD_BYTES = 64,
    TEST_AFTER_GUARD_BYTES = 256,
    TEST_MAX_OUTPUT = 1100
};

bool cp_test_normalize_final_path(const wchar_t *full, size_t count,
                                  char out[CP_PATH_CAP]);

static int fail_text(const char *label, const char *what)
{
    if (fputs("FAIL ", stderr) == EOF || fputs(label, stderr) == EOF
        || fputs(": ", stderr) == EOF || fputs(what, stderr) == EOF
        || fputc('\n', stderr) == EOF) {
        return 1;
    }
    return 1;
}

typedef struct {
    unsigned char before[TEST_GUARD_BYTES];
    char out[CP_PATH_CAP];
    unsigned char after[TEST_AFTER_GUARD_BYTES];
} GuardedOut;

static void guard_fill(GuardedOut *guarded)
{
    unsigned char *bytes = (unsigned char *)guarded;
    for (size_t i = 0U; i < sizeof *guarded; ++i) {
        bytes[i] = 0xA5U;
    }
}

static bool guards_intact(const GuardedOut *guarded)
{
    for (size_t i = 0U; i < sizeof guarded->before; ++i) {
        if (guarded->before[i] != 0xA5U) {
            return false;
        }
    }
    for (size_t i = 0U; i < sizeof guarded->after; ++i) {
        if (guarded->after[i] != 0xA5U) {
            return false;
        }
    }
    return true;
}

static bool output_untouched(const GuardedOut *guarded)
{
    for (size_t i = 0U; i < sizeof guarded->out; ++i) {
        if ((unsigned char)guarded->out[i] != 0xA5U) {
            return false;
        }
    }
    return true;
}

static size_t build_drive_path(wchar_t *full, size_t cap, size_t output_len)
{
    const wchar_t prefix[7] = {L'\\', L'\\', L'?', L'\\', L'C', L':', L'\\'};
    if (output_len < 3U || output_len + 5U > cap) {
        return 0U;
    }
    for (size_t i = 0U; i < 7U; ++i) {
        full[i] = prefix[i];
    }
    for (size_t i = 7U; i < output_len + 4U; ++i) {
        full[i] = L'a';
    }
    full[output_len + 4U] = L'\0';
    return output_len + 4U;
}

static int check_rejected(const wchar_t *full, size_t count, // NOLINT(bugprone-easily-swappable-parameters)
                          const char *label, const char *what)
{
    GuardedOut guarded;
    guard_fill(&guarded);
    bool ok = cp_test_normalize_final_path(full, count, guarded.out);
    if (ok || !guards_intact(&guarded) || !output_untouched(&guarded)) {
        return fail_text(label, what);
    }
    return 0;
}

static int run_long_path_test(void)
{
    const char *label = "final path capacity";
    wchar_t full[4096];
    GuardedOut guarded;
    const wchar_t short_path[] = L"\\\\?\\c:\\temp\\inside.txt";
    guard_fill(&guarded);
    bool ok = cp_test_normalize_final_path(short_path, wcslen(short_path),
                                           guarded.out);
    if (!ok || !guards_intact(&guarded)
        || strcmp(guarded.out, "c:/temp/inside.txt") != 0) {
        return fail_text(label, "short drive path");
    }
    size_t count = build_drive_path(full, 4096U, 1023U);
    guard_fill(&guarded);
    ok = cp_test_normalize_final_path(full, count, guarded.out);
    if (!ok || !guards_intact(&guarded) || strlen(guarded.out) != 1023U
        || guarded.out[1023] != '\0') {
        return fail_text(label, "maximum drive path rejected or overrun");
    }
    count = build_drive_path(full, 4096U, 1024U);
    int failures = check_rejected(full, count, label,
        "1024-character drive path was not rejected cleanly");
    count = build_drive_path(full, 4096U, TEST_MAX_OUTPUT);
    failures += check_rejected(full, count, label,
        "over-limit drive path was not rejected cleanly");
    return failures;
}

static bool copy_in_place(char path[CP_PATH_CAP])
{
    char canonical[CP_PATH_CAP];
    if (!cp_platform_canonical(canonical, path)) {
        return false;
    }
    return cp_copy(path, CP_PATH_CAP, canonical);
}

static bool make_temp_dir(char out[CP_PATH_CAP])
{
    char base[CP_PATH_CAP];
    DWORD length = GetTempPathA((DWORD)sizeof base, base);
    if (length == 0U || length >= (DWORD)sizeof base) {
        return false;
    }
    if (GetTempFileNameA(base, "cpl", 0U, out) == 0U) {
        return false;
    }
    if (DeleteFileA(out) == 0) {
        return false;
    }
    return CreateDirectoryA(out, NULL) != 0;
}

static bool write_file(const char *path, const char *text) // NOLINT(bugprone-easily-swappable-parameters)
{
    FILE *file = fopen(path, "wb");
    if (file == NULL) {
        return false;
    }
    bool ok = fputs(text, file) != EOF;
    if (fclose(file) != 0) {
        ok = false;
    }
    return ok;
}

static bool to_wide(wchar_t out[CP_PATH_CAP], const char *text)
{
    int written = MultiByteToWideChar(CP_ACP, 0U, text, -1, out,
                                      (int)CP_PATH_CAP);
    return written > 0;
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
} ReparseMountPoint;

static bool fill_mount_data(ReparseMountPoint *buffer, // NOLINT(bugprone-easily-swappable-parameters)
                            const wchar_t *substitute, const wchar_t *target)
{
    size_t sub_chars = wcslen(substitute);
    size_t print_chars = wcslen(target);
    size_t sub_len = sub_chars * sizeof(wchar_t);
    size_t print_len = print_chars * sizeof(wchar_t);
    size_t path_offset = sub_len + sizeof(wchar_t);
    size_t path_offset_chars = sub_chars + 1U;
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
        buffer->path[path_offset_chars + i] = target[i];
    }
    return true;
}

static bool create_junction(const char *link_path, const char *target_path) // NOLINT(bugprone-easily-swappable-parameters)
{
    wchar_t link_wide[CP_PATH_CAP];
    wchar_t target_wide[CP_PATH_CAP];
    wchar_t substitute[CP_PATH_CAP + 8U] = {0};
    if (!to_wide(link_wide, link_path) || !to_wide(target_wide, target_path)) {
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
    ReparseMountPoint buffer = {0};
    if (!fill_mount_data(&buffer, substitute, target_wide)) {
        return false;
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

static bool read_file(const char *root, const char *path, // NOLINT(bugprone-easily-swappable-parameters)
                      const char *expected)
{
    CpPlatformFile file;
    if (cp_platform_file_open(&file, root, path) != CP_FILE_OK) {
        return false;
    }
    char buffer[32] = {0};
    size_t got = 0U;
    CpFileResult read_result = cp_platform_file_read(&file, buffer,
                                                     sizeof buffer - 1U, &got);
    bool closed = cp_platform_file_close(&file);
    if (read_result != CP_FILE_OK || !closed || got != strlen(expected)
        || strcmp(buffer, expected) != 0) {
        return false;
    }
    return true;
}

static bool open_denied(const char *root, const char *path, CpFileResult expected)
{
    CpPlatformFile file;
    CpFileResult result = cp_platform_file_open(&file, root, path);
    if (result != expected) {
        return false;
    }
    if (result != CP_FILE_OK) {
        return true;
    }
    return cp_platform_file_close(&file);
}

typedef struct {
    char root[CP_PATH_CAP];
    char outside[CP_PATH_CAP];
    char inside[CP_PATH_CAP];
    char sub[CP_PATH_CAP];
    char link[CP_PATH_CAP];
    char escape[CP_PATH_CAP];
    char secret[CP_PATH_CAP];
} WinOpenFixture;

static bool build_open_fixture(WinOpenFixture *fx)
{
    if (!make_temp_dir(fx->root) || !copy_in_place(fx->root)
        || !make_temp_dir(fx->outside)) {
        return false;
    }
    if (!cp_path_join(fx->inside, fx->root, "inside.txt")
        || !cp_path_join(fx->sub, fx->root, "sub")
        || !cp_path_join(fx->link, fx->root, "link")
        || !cp_path_join(fx->escape, fx->link, "secret.txt")
        || !cp_path_join(fx->secret, fx->outside, "secret.txt")) {
        return false;
    }
    return true;
}

static bool remove_if_present(const char *path, bool directory)
{
    if (path == NULL || path[0] == '\0'
        || GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES) {
        return true;
    }
    if (directory) {
        return RemoveDirectoryA(path) != 0;
    }
    return DeleteFileA(path) != 0;
}

static bool cleanup_open_fixture(const WinOpenFixture *fx)
{
    bool ok = remove_if_present(fx->link, true);
    if (!remove_if_present(fx->sub, true)) {
        ok = false;
    }
    if (!remove_if_present(fx->inside, false)) {
        ok = false;
    }
    if (!remove_if_present(fx->secret, false)) {
        ok = false;
    }
    if (!remove_if_present(fx->outside, true)) {
        ok = false;
    }
    if (!remove_if_present(fx->root, true)) {
        ok = false;
    }
    return ok;
}

static int check_open_case(const char *label, const char *what, bool ok)
{
    return ok ? 0 : fail_text(label, what);
}

static int run_open_checks(const WinOpenFixture *fx, const char *label)
{
    char missing[CP_PATH_CAP];
    if (!cp_path_join(missing, fx->root, "missing.txt")) {
        return fail_text(label, "missing path join failed");
    }
    int failures = 0;
    failures += check_open_case(label, "inside regular file",
        read_file(fx->root, fx->inside, "abc"));
    failures += check_open_case(label, "escaping junction",
        open_denied(fx->root, fx->escape, CP_FILE_UNREADABLE));
    failures += check_open_case(label, "unconfined junction target",
        read_file(NULL, fx->escape, "secret"));
    failures += check_open_case(label, "directory open",
        open_denied(fx->root, fx->sub, CP_FILE_UNREADABLE));
    failures += check_open_case(label, "device open",
        open_denied(fx->root, "NUL", CP_FILE_UNREADABLE));
    failures += check_open_case(label, "missing file",
        open_denied(fx->root, missing, CP_FILE_MISSING));
    return failures;
}

static int prepare_open_fixture(const WinOpenFixture *fx, const char *label)
{
    if (!write_file(fx->inside, "abc")) {
        return fail_text(label, "write inside failed");
    }
    if (!write_file(fx->secret, "secret")) {
        return fail_text(label, "write secret failed");
    }
    if (CreateDirectoryA(fx->sub, NULL) == 0) {
        return fail_text(label, "create subdirectory failed");
    }
    if (CreateDirectoryA(fx->link, NULL) == 0) {
        return fail_text(label, "create junction directory failed");
    }
    if (!create_junction(fx->link, fx->outside)) {
        return fail_text(label, "create junction failed");
    }
    return 0;
}

static int run_open_confinement_test(void)
{
    const char *label = "windows opened file confinement";
    WinOpenFixture fx = {{0}, {0}, {0}, {0}, {0}, {0}, {0}};
    int failure = 0;
    if (!build_open_fixture(&fx)) {
        failure = fail_text(label, "fixture setup failed");
    } else {
        failure = prepare_open_fixture(&fx, label);
    }
    if (failure == 0) {
        failure = run_open_checks(&fx, label);
    }
    if (!cleanup_open_fixture(&fx) && failure == 0) {
        failure = fail_text(label, "fixture cleanup failed");
    }
    return failure;
}

typedef struct {
    char self[CP_PATH_CAP];
    char temp[CP_PATH_CAP];
    char root[CP_PATH_CAP];
} SpawnArgsFixture;

static int write_probe_marker(const char *path)
{
    FILE *file = fopen(path, "wb");
    if (file == NULL) {
        return 4;
    }
    bool ok = fputs("ran\n", file) != EOF;
    if (fclose(file) != 0) {
        ok = false;
    }
    return ok ? 0 : 5;
}

static int run_args_probe(int argc, char **argv)
{
    if (argc < 3 || strcmp(argv[1], "--args-probe") != 0) {
        return 3;
    }
    int wrote = write_probe_marker(argv[2]);
    if (wrote != 0) {
        return wrote;
    }
    if (argc > 8) {
        return 3;
    }
    for (int i = 3; i < argc; ++i) {
        if (i > 3 && fputc(',', stdout) == EOF) {
            return 6;
        }
        if (fputs(argv[i], stdout) == EOF) {
            return 6;
        }
    }
    return fflush(stdout) == 0 ? 0 : 6;
}

static int setup_spawn_fixture(SpawnArgsFixture *fx, const char *label)
{
    DWORD length = GetModuleFileNameA(NULL, fx->self, (DWORD)sizeof fx->self);
    if (length == 0U || length >= (DWORD)sizeof fx->self
        || !make_temp_dir(fx->temp)) {
        return fail_text(label, "fixture setup failed");
    }
    if (!copy_in_place(fx->temp) || !cp_path_join(fx->root, fx->temp, "root")
        || CreateDirectoryA(fx->root, NULL) == 0) {
        bool removed = remove_if_present(fx->temp, true);
        if (!removed) {
            return fail_text(label, "fixture cleanup failed");
        }
        return fail_text(label, "root setup failed");
    }
    return 0;
}

static int spawn_ok_case(const SpawnArgsFixture *fx, const char *marker,
                         const char *const *extra, size_t extra_count,
                         const char *expected, // NOLINT(bugprone-easily-swappable-parameters)
                         const char *label, // NOLINT(bugprone-easily-swappable-parameters)
                         const char *what)
{
    if (extra_count > 5U) {
        return fail_text(label, "probe vector too long");
    }
    const char *argv[9];
    argv[0] = fx->self;
    argv[1] = "--args-probe";
    argv[2] = marker;
    for (size_t i = 0U; i < extra_count; ++i) {
        argv[3U + i] = extra[i];
    }
    argv[3U + extra_count] = NULL;
    char out[64] = {0};
    size_t out_len = 0U;
    int exit_code = -1;
    CpSpawnResult result = cp_platform_spawn_capture(argv, 1000U, fx->root,
        fx->root, out, sizeof out, &out_len, &exit_code);
    if (result != CP_SPAWN_OK || exit_code != 0 || out_len != strlen(expected)
        || strcmp(out, expected) != 0
        || cp_platform_path_kind(marker) != CP_FS_FILE) {
        return fail_text(label, what);
    }
    return 0;
}

static int spawn_too_many_case(const SpawnArgsFixture *fx,
                               const char *marker, // NOLINT(bugprone-easily-swappable-parameters)
                               const char *label) // NOLINT(bugprone-easily-swappable-parameters)
{
    const char *argv[10] = {fx->self, "--args-probe", marker,
                            "a", "b", "c", "d", "e", "f", NULL};
    char out[16] = "unchanged";
    size_t out_len = 1U;
    int exit_code = -1;
    CpSpawnResult result = cp_platform_spawn_capture(argv, 1000U, fx->root,
        fx->root, out, sizeof out, &out_len, &exit_code);
    if (result != CP_SPAWN_FAILED || exit_code != 0 || out_len != 0U
        || out[0] != '\0' || cp_platform_path_kind(marker) != CP_FS_NONE) {
        return fail_text(label, "9 arguments was not rejected before launch");
    }
    return 0;
}

static int spawn_reject_case(const SpawnArgsFixture *fx,
                             const char *const *argv,
                             const char *label, // NOLINT(bugprone-easily-swappable-parameters)
                             const char *what) // NOLINT(bugprone-easily-swappable-parameters)
{
    char out[16] = {0};
    size_t out_len = 0U;
    int exit_code = 0;
    CpSpawnResult result = cp_platform_spawn_capture(argv, 1000U, fx->root,
        fx->root, out, sizeof out, &out_len, &exit_code);
    if (result != CP_SPAWN_FAILED) {
        return fail_text(label, what);
    }
    return 0;
}

static int run_spawn_malformed_cases(const SpawnArgsFixture *fx,
                                     const char *label)
{
    const char *empty[1] = {NULL};
    const char *relative[2] = {"relative-kicad-cli.exe", NULL};
    const char *empty_arg[3] = {fx->self, "", NULL};
    const char *slash_arg[3] = {fx->self, "trail\\", NULL};
    const char *quote_arg[3] = {fx->self, "bad\"quote", NULL};
    int failures = 0;
    failures += spawn_reject_case(fx, NULL, label, "NULL argv accepted");
    failures += spawn_reject_case(fx, empty, label, "empty argv accepted");
    failures += spawn_reject_case(fx, relative, label,
                                  "relative executable accepted");
    failures += spawn_reject_case(fx, empty_arg, label,
                                  "empty argument accepted");
    failures += spawn_reject_case(fx, slash_arg, label,
                                  "trailing backslash accepted");
    failures += spawn_reject_case(fx, quote_arg, label,
                                  "quoted argument accepted");
    return failures;
}

static int run_spawn_args_test(void)
{
    const char *label = "subprocess argument boundary";
    SpawnArgsFixture fx = {{0}, {0}, {0}};
    int failure = setup_spawn_fixture(&fx, label);
    if (failure != 0) {
        return failure;
    }
    char marker7[CP_PATH_CAP];
    char marker8[CP_PATH_CAP];
    char marker9[CP_PATH_CAP];
    if (!cp_path_join(marker7, fx.temp, "args7.marker")
        || !cp_path_join(marker8, fx.temp, "args8.marker")
        || !cp_path_join(marker9, fx.temp, "args9.marker")) {
        bool removed = remove_if_present(fx.root, true);
        if (!remove_if_present(fx.temp, true) || !removed) {
            return fail_text(label, "fixture cleanup failed");
        }
        return fail_text(label, "marker path join failed");
    }
    const char *four[4] = {"a", "b", "c", "d"};
    failure = spawn_ok_case(&fx, marker7, four, 4U, "a,b,c,d", label,
                            "7 arguments did not run as expected");
    if (failure == 0) {
        const char *five[5] = {"a", "b", "c", "d", "e"};
        failure = spawn_ok_case(&fx, marker8, five, 5U, "a,b,c,d,e", label,
                                "8 arguments did not run as expected");
    }
    if (failure == 0) {
        failure = spawn_too_many_case(&fx, marker9, label);
    }
    if (failure == 0) {
        failure = run_spawn_malformed_cases(&fx, label);
    }
    bool cleaned = remove_if_present(marker7, false);
    if (!remove_if_present(marker8, false)) {
        cleaned = false;
    }
    if (!remove_if_present(marker9, false)) {
        cleaned = false;
    }
    if (!remove_if_present(fx.root, true)) {
        cleaned = false;
    }
    if (!remove_if_present(fx.temp, true)) {
        cleaned = false;
    }
    if (!cleaned && failure == 0) {
        failure = fail_text(label, "fixture cleanup failed");
    }
    return failure;
}

int main(int argc, char **argv)
{
    if (argc > 1 && strcmp(argv[1], "--args-probe") == 0) {
        return run_args_probe(argc, argv);
    }
    int failures = 0;
    failures += run_long_path_test();
    failures += run_open_confinement_test();
    failures += run_spawn_args_test();
    if (failures != 0) {
        return 1;
    }
    if (puts("PASS unit_win32_faults") == EOF) {
        return 1;
    }
    return 0;
}
