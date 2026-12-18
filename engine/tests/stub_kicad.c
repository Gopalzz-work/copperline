#include <stdio.h>
#ifdef COPPERLINE_TEST_WINDOWS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <signal.h>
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
    cp_platform_sleep_ms(30000U);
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
    cp_platform_sleep_ms(30000U);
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
        cp_platform_sleep_ms(10000U);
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

static int run_stub(const char *directory, int argc, char **argv)
{
    int status = 0;
    if (run_control_modes(directory, argv[0], argc, argv, &status)) {
        return status;
    }
    if (run_simple_modes(directory, &status)) {
        return status;
    }
    return run_version_probe(directory, argc, argv);
}

int main(int argc, char **argv)
{
    if (argc < 1 || argv == NULL || argv[0] == NULL) {
        return 2;
    }
    if (argc == 2 && cp_text_is(argv[1], "worker-sleep")) {
        cp_platform_sleep_ms(30000U);
        return 0;
    }
    char directory[CP_PATH_CAP];
    if (!cp_path_dirname(directory, argv[0])) {
        if (fputs("Stub cannot resolve its directory.\n", stderr) == EOF) {
            return 1;
        }
        return 2;
    }
    return run_stub(directory, argc, argv);
}
