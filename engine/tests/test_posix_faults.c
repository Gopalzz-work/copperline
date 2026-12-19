#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#ifdef COPPERLINE_PLATFORM_LINUX
#include <sys/prctl.h>
#endif
#include <unistd.h>
#include "../src/cp_limits.h"
#include "../src/platform/platform.h"
#include "../src/status.h"
#include "../src/text.h"

void cp_test_reset_faults(void);
void cp_test_set_eintr(unsigned count);
void cp_test_set_write_eintr(unsigned count);
void cp_test_set_short_writes(unsigned count);
unsigned cp_test_capture_events(void);
void cp_test_reset_file_close_count(void);
unsigned cp_test_file_close_count(void);
void cp_test_set_rename_unsupported(bool unavailable);
size_t cp_test_scan_standard(const char *const *paths, size_t path_count,
                             CpDiscoveredCli *out, size_t max);

#ifdef COPPERLINE_PLATFORM_LINUX
int cp_test_group_state(pid_t pgid, const char *proc_root,
                        unsigned scan_cap, unsigned *work);
bool cp_test_wait_group_empty(pid_t pid, const char *proc_root,
                              unsigned scan_cap);
#endif

enum {
    TEST_EV_MKSTEMP_LOW = 1U,
    TEST_EV_DUPFD_FAIL = 2U,
    TEST_EV_UNLINK_OK = 4U
};

static int fail_text(const char *label, const char *what)
{
    if (fputs("FAIL ", stderr) == EOF || fputs(label, stderr) == EOF
        || fputs(": ", stderr) == EOF || fputs(what, stderr) == EOF
        || fputc('\n', stderr) == EOF) {
        return 1;
    }
    return 1;
}

static int close_checked(int fd)
{
    return fd >= 0 && close(fd) != 0 ? 1 : 0;
}

static int cleanup_result(const char *path, bool directory)
{
    int result = directory ? rmdir(path) : unlink(path);
    return result == 0 ? 0 : -1;
}

static void cleanup_quiet(const char *path, bool directory)
{
    int result = cleanup_result(path, directory);
    if (result != 0) {
        return;
    }
}

static int open_guard(void)
{
    int guard = open("/dev/null", O_RDONLY);
    if (guard < 0) {
        return -1;
    }
    if (guard == 3) {
        return guard;
    }
    int moved = dup2(guard, 3);
    if (close_checked(guard) != 0) {
        return -1;
    }
    return moved == 3 ? 3 : -1;
}

static int prepare_fd_trap(struct rlimit *original, int *saved_stdin,
                           const char *label)
{
    int guard = open_guard();
    if (guard < 0) {
        return fail_text(label, "open guard failed");
    }
    *saved_stdin = fcntl(STDIN_FILENO, F_GETFD) >= 0 ? dup(STDIN_FILENO) : -1;
    if (fcntl(STDIN_FILENO, F_GETFD) >= 0 && close(STDIN_FILENO) != 0) {
        return fail_text(label, "close stdin failed");
    }
    if (getrlimit(RLIMIT_NOFILE, original) != 0) {
        return fail_text(label, "getrlimit failed");
    }
    struct rlimit limited = *original;
    limited.rlim_cur = (rlim_t)4;
    if (setrlimit(RLIMIT_NOFILE, &limited) != 0) {
        return fail_text(label, "setrlimit failed");
    }
    return 0;
}

static void close_best_effort(int fd)
{
    if (close(fd) != 0) {
        return;
    }
}

static void restore_stdin_best_effort(int saved_stdin)
{
    if (saved_stdin >= 0 && dup2(saved_stdin, STDIN_FILENO) >= 0) {
        close_best_effort(saved_stdin);
    }
}

static void restore_fd_trap(const struct rlimit *original, int saved_stdin)
{
    int limit_result = setrlimit(RLIMIT_NOFILE, original);
    restore_stdin_best_effort(saved_stdin);
    close_best_effort(3);
    if (limit_result != 0) {
        return;
    }
}

static int count_entries(const char *directory, size_t *count, const char *label)
{
    CpScanStatus status = cp_platform_list_names(directory, NULL, 0U, count);
    if (status != CP_SCAN_ERROR) {
        return fail_text(label, "invalid list call did not fail");
    }
    char names[8][CP_NAME_CAP];
    status = cp_platform_list_names(directory, names, 8U, count);
    if (status != CP_SCAN_OK) {
        return fail_text(label, "list names failed");
    }
    return 0;
}

static int capture_cleanup_body(const char *temp_dir, const char *root_dir) // NOLINT(bugprone-easily-swappable-parameters)
{
    const char *label = "capture cleanup";
    if (setenv("TMPDIR", temp_dir, 1) != 0) { // NOLINT(concurrency-mt-unsafe)
        return fail_text(label, "setenv failed");
    }
    struct rlimit original = {0, 0};
    int saved_stdin = -1;
    if (prepare_fd_trap(&original, &saved_stdin, label) != 0) {
        restore_fd_trap(&original, saved_stdin);
        return 1;
    }
    cp_test_reset_faults();
    const char *argv[] = {"/bin/echo", "capture", NULL};
    char out[16] = {0};
    size_t out_len = 0U;
    int exit_code = -1;
    CpSpawnResult result = cp_platform_spawn_capture(argv, 1000U, root_dir,
                                                     root_dir, out, sizeof out,
                                                     &out_len, &exit_code);
    unsigned events = cp_test_capture_events();
    restore_fd_trap(&original, saved_stdin);
    if (result != CP_SPAWN_FAILED || exit_code != 0 || out_len != 0U
        || out[0] != '\0') {
        return fail_text(label, "spawn capture did not fail as expected");
    }
    if ((events & (TEST_EV_MKSTEMP_LOW | TEST_EV_DUPFD_FAIL | TEST_EV_UNLINK_OK))
        != (TEST_EV_MKSTEMP_LOW | TEST_EV_DUPFD_FAIL | TEST_EV_UNLINK_OK)) {
        return fail_text(label, "mkstemp, F_DUPFD or unlink steps did not run");
    }
    size_t entries = 0U;
    if (count_entries(temp_dir, &entries, label) != 0) {
        return 1;
    }
    if (entries != 0U) {
        return fail_text(label, "capture file remained in TMPDIR");
    }
    return 0;
}

static int run_capture_cleanup_test(void)
{
    const char *label = "capture cleanup";
    char temp_dir[] = "/tmp/copperline-capture-XXXXXX";
    char root_dir[] = "/tmp/copperline-root-XXXXXX";
    if (mkdtemp(temp_dir) == NULL) {
        return fail_text(label, "mkdtemp temp failed");
    }
    if (mkdtemp(root_dir) == NULL) {
        cleanup_quiet(temp_dir, true);
        return fail_text(label, "mkdtemp root failed");
    }
    int failure = capture_cleanup_body(temp_dir, root_dir);
    if (cleanup_result(root_dir, true) != 0 && failure == 0) {
        failure = fail_text(label, "rmdir root failed");
    }
    if (cleanup_result(temp_dir, true) != 0 && failure == 0) {
        failure = fail_text(label, "rmdir temp failed");
    }
    return failure;
}

static int run_eintr_read_test(void)
{
    const char *label = "bounded capture reads";
    char temp_dir[] = "/tmp/copperline-eintr-XXXXXX";
    char root_dir[] = "/tmp/copperline-eintr-root-XXXXXX";
    if (mkdtemp(temp_dir) == NULL) {
        return fail_text(label, "mkdtemp temp failed");
    }
    if (mkdtemp(root_dir) == NULL) {
        cleanup_quiet(temp_dir, true);
        return fail_text(label, "mkdtemp root failed");
    }
    int failure = 0;
    if (setenv("TMPDIR", temp_dir, 1) != 0) { // NOLINT(concurrency-mt-unsafe)
        failure = fail_text(label, "setenv failed");
    }
    const char *argv[] = {"/bin/echo", "capture", NULL};
    char out[32] = {0};
    size_t out_len = 0U;
    int exit_code = -1;
    if (failure == 0) {
        cp_test_reset_faults();
        cp_test_set_eintr(1U);
        CpSpawnResult result = cp_platform_spawn_capture(argv, 1000U, root_dir,
            root_dir, out, sizeof out, &out_len, &exit_code);
        if (result != CP_SPAWN_OK || exit_code != 0
            || out_len != 8U || strcmp(out, "capture\n") != 0) {
            failure = fail_text(label, "single EINTR did not recover");
        }
    }
    if (failure == 0) {
        cp_test_reset_faults();
        cp_test_set_eintr(1000U);
        out_len = 0U;
        out[0] = '\0';
        CpSpawnResult result = cp_platform_spawn_capture(argv, 1000U, root_dir,
            root_dir, out, sizeof out, &out_len, &exit_code);
        if (result != CP_SPAWN_FAILED || out_len != 0U) {
            failure = fail_text(label, "persistent EINTR was not bounded");
        }
    }
    cp_test_reset_faults();
    if (cleanup_result(root_dir, true) != 0 && failure == 0) {
        failure = fail_text(label, "rmdir root failed");
    }
    if (cleanup_result(temp_dir, true) != 0 && failure == 0) {
        failure = fail_text(label, "rmdir temp failed");
    }
    return failure;
}

static int write_test_file(const char *path, const char *text, // NOLINT(bugprone-easily-swappable-parameters)
                           const char *label)
{
    FILE *file = fopen(path, "wb");
    if (file == NULL) {
        return fail_text(label, "create file failed");
    }
    bool ok = (bool)(fputs(text, file) != EOF);
    if (fclose(file) != 0) {
        ok = false;
    }
    return ok ? 0 : fail_text(label, "write file failed");
}

static bool canonicalize_fixture_root(char path[CP_PATH_CAP])
{
    char canonical[CP_PATH_CAP];
    if (!cp_platform_canonical(canonical, path)) {
        return false;
    }
    return cp_copy(path, CP_PATH_CAP, canonical);
}

static int check_regular_read(const char *root, const char *path, // NOLINT(bugprone-easily-swappable-parameters)
                              const char *expected, const char *label)
{
    CpPlatformFile file;
    if (cp_platform_file_open(&file, root, path) != CP_FILE_OK) {
        return fail_text(label, "open failed");
    }
    char buffer[16] = {0};
    size_t got = 0U;
    CpFileResult read_result = cp_platform_file_read(&file, buffer,
                                                     sizeof buffer - 1U, &got);
    bool closed = cp_platform_file_close(&file);
    if (read_result != CP_FILE_OK || !closed || got != strlen(expected)
        || strcmp(buffer, expected) != 0) {
        return fail_text(label, "read result differs");
    }
    return 0;
}

static int open_denied_outcome(const char *root, const char *path, // NOLINT(bugprone-easily-swappable-parameters)
                               CpFileResult expected)
{
    CpPlatformFile file;
    CpFileResult result = cp_platform_file_open(&file, root, path);
    bool closed = true;
    if (result == CP_FILE_OK) {
        closed = cp_platform_file_close(&file);
    }
    return (result == expected && closed) ? 0 : 1;
}

static int check_open_denied(const char *root, const char *path, // NOLINT(bugprone-easily-swappable-parameters)
                             CpFileResult expected, const char *label)
{
    if (open_denied_outcome(root, path, expected) != 0) {
        return fail_text(label, "open result differs");
    }
    return 0;
}

typedef struct {
    char root[CP_PATH_CAP];
    char outside[CP_PATH_CAP];
    char inside[CP_PATH_CAP];
    char outside_file[CP_PATH_CAP];
    char link_path[CP_PATH_CAP];
    char sub_path[CP_PATH_CAP];
    char fifo_path[CP_PATH_CAP];
} OpenFixture;

static int build_open_fixture(OpenFixture *fx)
{
    bool ok = (bool)(cp_path_join(fx->inside, fx->root, "inside.txt")
        && cp_path_join(fx->outside_file, fx->outside, "outside.txt")
        && cp_path_join(fx->link_path, fx->root, "link.txt")
        && cp_path_join(fx->sub_path, fx->root, "sub")
        && cp_path_join(fx->fifo_path, fx->root, "pipe"));
    return ok ? 0 : -1;
}

static int cleanup_open_fixture(const OpenFixture *fx)
{
    int checks[] = {
        cleanup_result(fx->fifo_path, false),
        cleanup_result(fx->link_path, false),
        cleanup_result(fx->inside, false),
        cleanup_result(fx->outside_file, false),
        cleanup_result(fx->sub_path, true),
        cleanup_result(fx->root, true),
        cleanup_result(fx->outside, true)
    };
    int result = 0;
    for (size_t i = 0U; i < sizeof checks / sizeof checks[0]; ++i) {
        if (checks[i] != 0) {
            result = -1;
        }
    }
    return result;
}

static int run_open_checks(const OpenFixture *fx, const char *label)
{
    if (mkfifo(fx->fifo_path, S_IRUSR | S_IWUSR) != 0) {
        return fail_text(label, "mkfifo failed");
    }
    char missing[CP_PATH_CAP];
    if (!cp_path_join(missing, fx->root, "missing.txt")) {
        return fail_text(label, "missing path join failed");
    }
    int failures = 0;
    failures += check_regular_read(fx->root, fx->inside, "abc",
                                   "inside regular file");
    failures += check_open_denied(fx->root, fx->link_path, CP_FILE_UNREADABLE,
                                  "symlink outside root");
    failures += check_open_denied(fx->root, fx->sub_path, CP_FILE_UNREADABLE,
                                  "directory open");
    failures += check_open_denied(fx->root, missing, CP_FILE_MISSING,
                                  "missing file");
    failures += check_regular_read(NULL, fx->link_path, "secret",
                                   "unconfined library symlink");
    failures += check_open_denied(fx->root, fx->fifo_path, CP_FILE_UNREADABLE,
                                  "fifo open");
    cp_test_reset_file_close_count();
    if (open_denied_outcome(fx->root, fx->inside, CP_FILE_UNREADABLE) == 0) {
        failures += fail_text("open helper regression",
            "unexpected successful open was accepted as mismatch");
    }
    if (cp_test_file_close_count() != 1U) {
        failures += fail_text("open helper regression",
            "unexpected successful open did not close exactly once");
    }
    return failures;
}

static int run_open_confinement_test(void)
{
    const char *label = "opened file confinement";
    OpenFixture fx = {{0}, {0}, {0}, {0}, {0}, {0}, {0}};
    if (!cp_copy(fx.root, sizeof fx.root, "/tmp/copperline-open-XXXXXX")
        || mkdtemp(fx.root) == NULL) {
        return fail_text(label, "mkdtemp root failed");
    }
    if (!canonicalize_fixture_root(fx.root)) {
        cleanup_quiet(fx.root, true);
        return fail_text(label, "canonical root failed");
    }
    if (!cp_copy(fx.outside, sizeof fx.outside, "/tmp/copperline-outside-XXXXXX")
        || mkdtemp(fx.outside) == NULL) {
        cleanup_quiet(fx.root, true);
        return fail_text(label, "mkdtemp outside failed");
    }
    if (!canonicalize_fixture_root(fx.outside)) {
        cleanup_quiet(fx.outside, true);
        cleanup_quiet(fx.root, true);
        return fail_text(label, "canonical outside failed");
    }
    int failure = build_open_fixture(&fx) == 0 ? 0
        : fail_text(label, "path join failed");
    if (failure == 0) {
        failure = write_test_file(fx.inside, "abc", label);
    }
    if (failure == 0) {
        failure = write_test_file(fx.outside_file, "secret", label);
    }
    if (failure == 0 && symlink(fx.outside_file, fx.link_path) != 0) {
        failure = fail_text(label, "symlink failed");
    }
    if (failure == 0 && mkdir(fx.sub_path, S_IRWXU) != 0) {
        failure = fail_text(label, "mkdir failed");
    }
    if (failure == 0) {
        failure = run_open_checks(&fx, label);
    }
    if (cleanup_open_fixture(&fx) != 0 && failure == 0) {
        failure = fail_text(label, "cleanup failed");
    }
    return failure;
}

static int run_collector_fault_test(void)
{
    const char *label = "directory scan status";
    char names[4][CP_NAME_CAP];
    CpNameScan scan;
    cp_name_scan_init(&scan);
    if (!cp_name_scan_add(&scan, "a.kicad_pro", names, 4U)
        || cp_name_scan_status(&scan) != CP_SCAN_OK || scan.count != 1U) {
        return fail_text(label, "normal end did not complete");
    }
    cp_name_scan_init(&scan);
    if (!cp_name_scan_add(&scan, "a.kicad_pro", names, 4U)) {
        return fail_text(label, "fault prefix add failed");
    }
    cp_name_scan_fail(&scan);
    if (cp_name_scan_status(&scan) != CP_SCAN_ERROR) {
        return fail_text(label, "read error was not reported");
    }
    cp_name_scan_init(&scan);
    if (!cp_name_scan_add(&scan, "a.kicad_pro", names, 1U)
        || cp_name_scan_add(&scan, "b.kicad_pro", names, 1U)
        || cp_name_scan_status(&scan) != CP_SCAN_TRUNCATED) {
        return fail_text(label, "truncation was not distinct");
    }
    return 0;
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

static int setup_spawn_fixture(SpawnArgsFixture *fx,
                               const char *label, // NOLINT(bugprone-easily-swappable-parameters)
                               const char *argv0)
{
    if (argv0 == NULL || !cp_platform_canonical(fx->self, argv0)
        || !cp_copy(fx->temp, sizeof fx->temp, "/tmp/copperline-args-XXXXXX")
        || mkdtemp(fx->temp) == NULL) {
        return fail_text(label, "fixture setup failed");
    }
    if (!canonicalize_fixture_root(fx->temp)
        || !cp_path_join(fx->root, fx->temp, "root")
        || mkdir(fx->root, S_IRWXU) != 0) {
        cleanup_quiet(fx->temp, true);
        return fail_text(label, "root setup failed");
    }
    if (setenv("TMPDIR", fx->temp, 1) != 0) { // NOLINT(concurrency-mt-unsafe)
        cleanup_quiet(fx->root, true);
        cleanup_quiet(fx->temp, true);
        return fail_text(label, "setenv failed");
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
    cp_test_reset_faults();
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
    const char *relative[2] = {"relative-kicad-cli", NULL};
    char oversized[CP_PATH_CAP + 1] = {0};
    for (size_t i = 0U; i < CP_PATH_CAP; ++i) {
        oversized[i] = 'a';
    }
    const char *long_arg[3] = {fx->self, oversized, NULL};
    int failures = 0;
    failures += spawn_reject_case(fx, NULL, label, "NULL argv accepted");
    failures += spawn_reject_case(fx, empty, label, "empty argv accepted");
    failures += spawn_reject_case(fx, relative, label,
                                  "relative executable accepted");
    failures += spawn_reject_case(fx, long_arg, label,
                                  "oversized argument accepted");
    return failures;
}

static int run_spawn_args_test(const char *argv0)
{
    const char *label = "subprocess argument boundary";
    SpawnArgsFixture fx = {{0}, {0}, {0}};
    int failure = setup_spawn_fixture(&fx, label, argv0);
    if (failure != 0) {
        return failure;
    }
    char marker7[CP_PATH_CAP];
    char marker8[CP_PATH_CAP];
    char marker9[CP_PATH_CAP];
    if (!cp_path_join(marker7, fx.temp, "args7.marker")
        || !cp_path_join(marker8, fx.temp, "args8.marker")
        || !cp_path_join(marker9, fx.temp, "args9.marker")) {
        cleanup_quiet(fx.root, true);
        cleanup_quiet(fx.temp, true);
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
    cleanup_quiet(marker7, false);
    cleanup_quiet(marker8, false);
    cleanup_quiet(marker9, false);
    if (cleanup_result(fx.root, true) != 0
        || cleanup_result(fx.temp, true) != 0) {
        if (failure == 0) {
            failure = fail_text(label, "fixture cleanup failed");
        }
    }
    return failure;
}

static int run_standard_discovery_test(void)
{
    const char *label = "standard discovery acceptance";
    char temp[] = "/tmp/copperline-std-XXXXXX";
    if (mkdtemp(temp) == NULL) {
        return fail_text(label, "mkdtemp failed");
    }
    char work_root[CP_PATH_CAP];
    if (!cp_copy(work_root, sizeof work_root, temp)
        || !canonicalize_fixture_root(work_root)) {
        cleanup_quiet(temp, true);
        return fail_text(label, "canonical fixture failed");
    }
    char target_dir[CP_PATH_CAP];
    char bin_dir[CP_PATH_CAP];
    char bad_dir[CP_PATH_CAP];
    char target_cli[CP_PATH_CAP];
    char bad_cli[CP_PATH_CAP];
    char link_a[CP_PATH_CAP];
    char link_b[CP_PATH_CAP];
    char link_bad[CP_PATH_CAP];
    bool paths_ok = (bool)(cp_path_join(target_dir, work_root, "target")
        && cp_path_join(bin_dir, target_dir, "bin")
        && cp_path_join(bad_dir, work_root, "bad\xC3\xA9")
        && cp_path_join(target_cli, bin_dir, "kicad-cli")
        && cp_path_join(bad_cli, bad_dir, "kicad-cli")
        && cp_path_join(link_a, work_root, "standard-a")
        && cp_path_join(link_b, work_root, "standard-b")
        && cp_path_join(link_bad, work_root, "standard-bad"));
    int failure = 0;
    if (!paths_ok) {
        failure = fail_text(label, "fixture paths failed");
    } else if (mkdir(target_dir, S_IRWXU) != 0
        || mkdir(bin_dir, S_IRWXU) != 0
        || mkdir(bad_dir, S_IRWXU) != 0) {
        failure = fail_text(label, "fixture directories failed");
    }
    if (failure == 0) {
        failure = write_test_file(target_cli, "x", label);
    }
    if (failure == 0) {
        failure = write_test_file(bad_cli, "x", label);
    }
    if (failure == 0 && symlink(target_cli, link_a) != 0) {
        failure = fail_text(label, "first symlink failed");
    }
    if (failure == 0 && symlink(target_cli, link_b) != 0) {
        failure = fail_text(label, "second symlink failed");
    }
    if (failure == 0 && symlink(bad_cli, link_bad) != 0) {
        failure = fail_text(label, "rejected symlink failed");
    }
    if (failure == 0) {
        const char *paths[3] = {link_a, link_b, link_bad};
        CpDiscoveredCli found[4];
        size_t count = cp_test_scan_standard(paths, 3U, found, 4U);
        char expected[CP_PATH_CAP];
        if (!cp_platform_canonical(expected, target_cli)) {
            failure = fail_text(label, "canonical target failed");
        } else if (count != 1U
            || !cp_text_is(found[0].path, expected)
            || !cp_text_is(found[0].source, "standard_root")) {
            failure = fail_text(label,
                "duplicate aliases or rejected canonical path counted wrong");
        }
        const char *four[4] = {link_a, link_b, target_cli, link_bad};
        count = cp_test_scan_standard(four, 4U, found, 4U);
        if (failure == 0 && (count != 1U
            || !cp_text_is(found[0].path, expected))) {
            failure = fail_text(label,
                "direct and alias paths were not deduplicated");
        }
    }
    int cleanup_failure = 0;
    if (paths_ok) {
        cleanup_failure |= cleanup_result(link_a, false);
        cleanup_failure |= cleanup_result(link_b, false);
        cleanup_failure |= cleanup_result(link_bad, false);
        cleanup_failure |= cleanup_result(target_cli, false);
        cleanup_failure |= cleanup_result(bad_cli, false);
        cleanup_failure |= cleanup_result(bin_dir, true);
        cleanup_failure |= cleanup_result(target_dir, true);
        cleanup_failure |= cleanup_result(bad_dir, true);
    }
    cleanup_failure |= cleanup_result(work_root, true);
    if (!cp_text_is(work_root, temp)) {
        cleanup_quiet(temp, true);
    }
    if (cleanup_failure != 0 && failure == 0) {
        failure = fail_text(label, "fixture cleanup failed");
    }
    return failure;
}

#ifdef COPPERLINE_PLATFORM_LINUX
static int append_pid_value(const char *path, pid_t pid)
{
    FILE *file = fopen(path, "ab");
    if (file == NULL) {
        return 1;
    }
    bool ok = fprintf(file, "%ld\n", (long)pid) > 0;
    if (fclose(file) != 0) {
        ok = false;
    }
    return ok ? 0 : 1;
}

static int run_subreaper_mode(const char *mode, const char *pid_path)
{
    bool hang = strcmp(mode, "--subreaper-hang") == 0;
    bool leave = strcmp(mode, "--subreaper-leave") == 0;
    if (!hang && !leave) {
        return 1;
    }
    pid_t worker = fork();
    if (worker < 0) {
        return 1;
    }
    if (worker == 0) {
        cp_platform_sleep_ms(30000U);
        _exit(0);
    }
    if (append_pid_value(pid_path, worker) != 0) {
        int status = 0;
        if (kill(worker, SIGKILL) != 0 || waitpid(worker, &status, 0) != worker) {
            return 1;
        }
        return 1;
    }
    if (leave) {
        if (fputs("ok\n", stdout) == EOF || fflush(stdout) != 0) {
            return 1;
        }
        return 0;
    }
    cp_platform_sleep_ms(30000U);
    return 2;
}

static int read_pid_value(const char *path, pid_t *pid)
{
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        return 1;
    }
    long value = -1;
    int got = fscanf(file, "%ld", &value);
    if (fclose(file) != 0) {
        got = 0;
    }
    if (got != 1 || value <= 0) {
        return 1;
    }
    *pid = (pid_t)value;
    return 0;
}

static int proc_pid_state(pid_t pid, char *state)
{
    char path[64];
    CpText text;
    cp_text_init(&text, path, sizeof path);
    cp_text_add(&text, "/proc/");
    cp_text_uint(&text, (unsigned long long)(unsigned int)pid);
    cp_text_add(&text, "/stat");
    if (text.failed) {
        return 1;
    }
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        return 1;
    }
    char buf[256];
    ssize_t got = read(fd, buf, sizeof buf - 1U);
    close_best_effort(fd);
    if (got <= 0) {
        return 1;
    }
    size_t len = (size_t)got;
    buf[len] = '\0';
    size_t close_at = 0U;
    bool found = false;
    for (size_t i = 0U; i < len; ++i) {
        if (buf[i] == ')') {
            close_at = i;
            found = true;
        }
    }
    if (!found || close_at + 2U >= len) {
        return 1;
    }
    *state = buf[close_at + 2U];
    return 0;
}

static int wait_pid_not_live(pid_t pid, char *state_out)
{
    for (unsigned i = 0U; i < 100U; ++i) {
        char state = 0;
        if (proc_pid_state(pid, &state) != 0) {
            *state_out = '\0';
            return 0;
        }
        if (state == 'Z' || state == 'X' || state == 'x') {
            *state_out = state;
            return 0;
        }
        cp_platform_sleep_ms(2U);
    }
    char state = 0;
    if (proc_pid_state(pid, &state) == 0) {
        *state_out = state;
        return 1;
    }
    *state_out = '\0';
    return 0;
}

static bool reap_pid_bounded(pid_t pid)
{
    for (unsigned i = 0U; i < 200U; ++i) {
        int status = 0;
        pid_t result = waitpid(pid, &status, WNOHANG);
        if (result == pid || (result < 0 && errno == ECHILD)) {
            return true;
        }
        if (result < 0 && errno != EINTR) {
            return false;
        }
        cp_platform_sleep_ms(2U);
    }
    return false;
}

static void cleanup_worker(pid_t pid)
{
    if (pid <= 0) {
        return;
    }
    char state = 0;
    if (proc_pid_state(pid, &state) == 0
        && state != 'Z' && state != 'X' && state != 'x') {
        (void)kill(pid, SIGKILL);
    }
    (void)reap_pid_bounded(pid);
}

enum { PROC_STATE_EMPTY = 0, PROC_STATE_LIVE = 1, PROC_STATE_UNKNOWN = 2,
       PROC_TARGET_PID = 4242, PROC_WAIT_ELAPSED_MAX_MS = 2000 };

static int proc_make_dir(char dir[CP_PATH_CAP], const char *label)
{
    if (!cp_copy(dir, CP_PATH_CAP, "/tmp/copperline-proc-XXXXXX")
        || mkdtemp(dir) == NULL) {
        return fail_text(label, "mkdtemp failed");
    }
    return 0;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static int proc_write_entry(const char *dir, const char *name,
                            const char *content, const char *label)
{
    char entry[CP_PATH_CAP];
    char path[CP_PATH_CAP];
    if (!cp_path_join(entry, dir, name)) {
        return fail_text(label, "entry path join failed");
    }
    if (mkdir(entry, S_IRWXU) != 0) {
        return fail_text(label, "entry mkdir failed");
    }
    if (!cp_path_join(path, entry, "stat")) {
        return fail_text(label, "stat path join failed");
    }
    return write_test_file(path, content, label);
}

static void proc_remove_entry(const char *dir, const char *name)
{
    char entry[CP_PATH_CAP];
    char stat_path[CP_PATH_CAP];
    if (!cp_path_join(entry, dir, name)) {
        return;
    }
    if (cp_path_join(stat_path, entry, "stat")) {
        if (rmdir(stat_path) != 0) {
            cleanup_quiet(stat_path, false);
        }
    }
    cleanup_quiet(entry, true);
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static int proc_remove_dir(const char *dir, const char *label, int failure)
{
    if (rmdir(dir) != 0 && failure == 0) {
        return fail_text(label, "fixture rmdir failed");
    }
    return failure;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool proc_build_content(char out[96], pid_t pgrp, char state,
                               const char *pgrp_tail)
{
    CpText text;
    cp_text_init(&text, out, 96U);
    cp_text_add(&text, "110 (worker) ");
    cp_text_char(&text, state);
    cp_text_add(&text, " 1 ");
    cp_text_uint(&text, (unsigned long long)(unsigned int)pgrp);
    cp_text_add(&text, pgrp_tail);
    cp_text_add(&text, " 0 0\n");
    return !text.failed;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static int proc_single_state_case(const char *label, const char *name,
                                  const char *content, unsigned cap, // NOLINT(bugprone-easily-swappable-parameters)
                                  unsigned work_init, int expected)
{
    char dir[CP_PATH_CAP];
    int failure = proc_make_dir(dir, label);
    if (failure == 0) {
        failure = proc_write_entry(dir, name, content, label);
    }
    if (failure == 0) {
        unsigned work = work_init;
        int state = cp_test_group_state((pid_t)PROC_TARGET_PID, dir, cap,
                                        &work);
        if (state != expected || (work_init == 1U && work != 0U)) {
            failure = fail_text(label, "group scan state mismatch");
        }
    }
    proc_remove_entry(dir, name);
    return proc_remove_dir(dir, label, failure);
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static int proc_special_entry(const char *dir, const char *label,
                              bool symlink_entry)
{
    char entry[CP_PATH_CAP];
    char stat_path[CP_PATH_CAP];
    if (!cp_path_join(entry, dir, "107")) {
        return fail_text(label, "special entry join failed");
    }
    if (mkdir(entry, S_IRWXU) != 0) {
        return fail_text(label, "special entry mkdir failed");
    }
    if (!cp_path_join(stat_path, entry, "stat")) {
        return fail_text(label, "special stat join failed");
    }
    int made = symlink_entry ? symlink("absent-stat", stat_path)
                             : mkdir(stat_path, S_IRWXU);
    return made == 0 ? 0 : fail_text(label, "special stat create failed");
}

static int proc_special_state_case(const char *label, bool symlink_entry,
                                   int expected)
{
    char dir[CP_PATH_CAP];
    int failure = proc_make_dir(dir, label);
    if (failure == 0) {
        failure = proc_special_entry(dir, label, symlink_entry);
    }
    if (failure == 0) {
        unsigned work = 64U;
        int state = cp_test_group_state((pid_t)PROC_TARGET_PID, dir, 32U,
                                        &work);
        if (state != expected) {
            failure = fail_text(label, "special scan state mismatch");
        }
    }
    proc_remove_entry(dir, "107");
    return proc_remove_dir(dir, label, failure);
}

static int proc_exhaustion_case(const char *label, bool (*check)(const char *,
                                  const char *))
{
    char dir[CP_PATH_CAP];
    int failure = proc_make_dir(dir, label);
    for (int i = 0; failure == 0 && i < 3; ++i) {
        char name[8] = {0};
        CpText text;
        cp_text_init(&text, name, sizeof name);
        cp_text_uint(&text, 200ULL + (unsigned long long)(unsigned int)i);
        if (text.failed) {
            failure = fail_text(label, "entry name build failed");
        } else {
            failure = proc_write_entry(dir, name,
                "201 (worker) Z 1 999 0 0\n", label);
        }
    }
    if (failure == 0 && !check(label, dir)) {
        failure = fail_text(label, "exhaustion outcome mismatch");
    }
    for (int i = 0; i < 3; ++i) {
        char name[8] = {0};
        CpText text;
        cp_text_init(&text, name, sizeof name);
        cp_text_uint(&text, 200ULL + (unsigned long long)(unsigned int)i);
        if (!text.failed) {
            proc_remove_entry(dir, name);
        }
    }
    return proc_remove_dir(dir, label, failure);
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool proc_check_scan_exhaustion(const char *label, const char *dir)
{
    unsigned work = 1024U;
    (void)label;
    return (bool)(cp_test_group_state((pid_t)PROC_TARGET_PID, dir, 2U, &work)
                  == PROC_STATE_UNKNOWN);
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool proc_check_wait_exhaustion(const char *label, const char *dir)
{
    uint64_t start = 0U;
    bool clock_ok = cp_platform_clock_ms(&start);
    bool settled = cp_test_wait_group_empty(getpgrp(), dir, 2U);
    uint64_t stop = 0U;
    (void)label;
    if (settled || !clock_ok || !cp_platform_clock_ms(&stop)
        || stop < start) {
        return false;
    }
    return (bool)(stop - start < PROC_WAIT_ELAPSED_MAX_MS);
}

static int proc_wait_state_case(const char *label, const char *name,
                                const char *content, unsigned cap,
                                bool expected)
{
    char dir[CP_PATH_CAP];
    int failure = proc_make_dir(dir, label);
    if (failure == 0) {
        failure = proc_write_entry(dir, name, content, label);
    }
    if (failure == 0) {
        uint64_t start = 0U;
        bool clock_ok = cp_platform_clock_ms(&start);
        bool settled = cp_test_wait_group_empty(getpgrp(), dir, cap);
        uint64_t stop = 0U;
        if (settled != expected) {
            failure = fail_text(label, "wait group outcome mismatch");
        } else if (!clock_ok || !cp_platform_clock_ms(&stop)
                   || stop < start
                   || stop - start >= PROC_WAIT_ELAPSED_MAX_MS) {
            failure = fail_text(label, "wait group retry not bounded");
        }
    }
    proc_remove_entry(dir, name);
    return proc_remove_dir(dir, label, failure);
}

static int proc_wait_special_case(const char *label, bool symlink_entry)
{
    char dir[CP_PATH_CAP];
    int failure = proc_make_dir(dir, label);
    if (failure == 0) {
        failure = proc_special_entry(dir, label, symlink_entry);
    }
    if (failure == 0) {
        uint64_t start = 0U;
        bool clock_ok = cp_platform_clock_ms(&start);
        bool settled = cp_test_wait_group_empty(getpgrp(), dir, 32U);
        uint64_t stop = 0U;
        if (settled) {
            failure = fail_text(label, "unreadable stat settled as empty");
        } else if (!clock_ok || !cp_platform_clock_ms(&stop)
                   || stop < start
                   || stop - start >= PROC_WAIT_ELAPSED_MAX_MS) {
            failure = fail_text(label, "wait group retry not bounded");
        }
    }
    proc_remove_entry(dir, "107");
    return proc_remove_dir(dir, label, failure);
}

static int run_proc_group_scan_test(void)
{
    int failures = 0;
    char zombie[96] = {0};
    char live[96] = {0};
    if (!proc_build_content(zombie, getpgrp(), 'Z', "")
        || !proc_build_content(live, getpgrp(), 'R', "")) {
        return fail_text("proc group scan", "content build failed");
    }
    failures += proc_single_state_case("live proc control", "101",
        "101 (worker) R 1 4242 0 0\n", 32U, 64U, PROC_STATE_LIVE);
    failures += proc_single_state_case("zombie-only proc control", "102",
        "102 (worker) Z 1 4242 0 0\n", 32U, 64U, PROC_STATE_EMPTY);
    failures += proc_single_state_case("other group proc control", "103",
        "103 (other) R 1 999 0 0\n", 32U, 64U, PROC_STATE_EMPTY);
    failures += proc_single_state_case("malformed pgrp token", "104",
        "104 (worker) R 1 4242x 0 0\n", 32U, 64U, PROC_STATE_UNKNOWN);
    failures += proc_single_state_case("incomplete pgrp token", "105",
        "105 (worker) R 1 4242", 32U, 64U, PROC_STATE_UNKNOWN);
    failures += proc_single_state_case("work budget exhaustion", "106",
        "106 (worker) Z 1 999 0 0\n", 32U, 1U, PROC_STATE_UNKNOWN);
    failures += proc_special_state_case("unreadable stat directory", false,
                                        PROC_STATE_UNKNOWN);
    failures += proc_special_state_case("dangling stat symlink", true,
                                        PROC_STATE_UNKNOWN);
    failures += proc_exhaustion_case("proc scan exhaustion",
                                     proc_check_scan_exhaustion);
    failures += proc_exhaustion_case("wait scan exhaustion",
                                     proc_check_wait_exhaustion);
    failures += proc_wait_state_case("wait zombie-only control", "110",
        zombie, 32U, true);
    failures += proc_wait_state_case("wait live control", "111",
        live, 32U, false);
    failures += proc_wait_state_case("wait malformed stat", "112",
        "112 (worker) R 1 999x 0 0\n", 32U, false);
    failures += proc_wait_special_case("wait unreadable stat", false);
    return failures;
}

static int run_subreaper_zombie_test(const char *argv0)
{
    const char *label = "subreaper zombie settlement";
    char self[CP_PATH_CAP];
    if (argv0 == NULL || !cp_platform_canonical(self, argv0)) {
        return fail_text(label, "self path failed");
    }
    char temp[] = "/tmp/copperline-sub-XXXXXX";
    if (mkdtemp(temp) == NULL) {
        return fail_text(label, "mkdtemp failed");
    }
    char work_root[CP_PATH_CAP];
    if (!cp_copy(work_root, sizeof work_root, temp)
        || !canonicalize_fixture_root(work_root)) {
        cleanup_quiet(temp, true);
        return fail_text(label, "canonical fixture failed");
    }
    char root[CP_PATH_CAP];
    char leave_pid_path[CP_PATH_CAP];
    char hang_pid_path[CP_PATH_CAP];
    if (!cp_path_join(root, work_root, "root")
        || !cp_path_join(leave_pid_path, work_root, "leave.pid")
        || !cp_path_join(hang_pid_path, work_root, "hang.pid")
        || mkdir(root, S_IRWXU) != 0) {
        cleanup_quiet(work_root, true);
        if (!cp_text_is(work_root, temp)) {
            cleanup_quiet(temp, true);
        }
        return fail_text(label, "fixture setup failed");
    }
    char saved_tmp[CP_ENV_CAP];
    CpEnvResult saved_env = cp_platform_env_get("TMPDIR", saved_tmp,
                                                sizeof saved_tmp);
    int failure = 0;
    if (setenv("TMPDIR", work_root, 1) != 0) { // NOLINT(concurrency-mt-unsafe)
        failure = fail_text(label, "setenv failed");
    }
    int previous = 0;
    if (failure == 0
        && (prctl(PR_GET_CHILD_SUBREAPER, &previous, 0, 0, 0) != 0
            || prctl(PR_SET_CHILD_SUBREAPER, 1, 0, 0, 0) != 0)) {
        failure = fail_text(label, "subreaper setup failed");
    }
    pid_t worker = -1;
    if (failure == 0) {
        const char *leave_argv[] = {self, "--subreaper-leave",
                                    leave_pid_path, NULL};
        char out[32] = {0};
        size_t out_len = 0U;
        int exit_code = -1;
        CpSpawnResult result = cp_platform_spawn_capture(leave_argv, 1000U,
            root, root, out, sizeof out, &out_len, &exit_code);
        if (result != CP_SPAWN_OK || exit_code != 0 || out_len != 3U
            || strcmp(out, "ok\n") != 0) {
            failure = fail_text(label,
                "valid probe with delayed-reap worker failed");
        }
        if (read_pid_value(leave_pid_path, &worker) != 0) {
            if (failure == 0) {
                failure = fail_text(label, "leave worker pid missing");
            }
        } else {
            char state = 0;
            if (wait_pid_not_live(worker, &state) != 0) {
                if (failure == 0) {
                    failure = fail_text(label, "leave worker stayed live");
                }
            } else if (state != 'Z' && failure == 0) {
                failure = fail_text(label,
                    "leave worker was not held as a zombie");
            }
            if (!reap_pid_bounded(worker) && failure == 0) {
                failure = fail_text(label, "leave worker reap failed");
            }
            worker = -1;
        }
        cleanup_worker(worker);
        worker = -1;
    }
    if (failure == 0) {
        const char *hang_argv[] = {self, "--subreaper-hang",
                                   hang_pid_path, NULL};
        char out[32] = {0};
        size_t out_len = 0U;
        int exit_code = -1;
        CpSpawnResult result = cp_platform_spawn_capture(hang_argv, 200U,
            root, root, out, sizeof out, &out_len, &exit_code);
        if (result != CP_SPAWN_TIMEOUT) {
            failure = fail_text(label,
                "timeout with delayed-reap worker did not report timeout");
        }
        if (read_pid_value(hang_pid_path, &worker) != 0) {
            if (failure == 0) {
                failure = fail_text(label, "hang worker pid missing");
            }
        } else {
            char state = 0;
            if (wait_pid_not_live(worker, &state) != 0 && failure == 0) {
                failure = fail_text(label, "timeout worker stayed live");
            }
        }
    }
    cleanup_worker(worker);
    if (failure == 0 && prctl(PR_SET_CHILD_SUBREAPER, previous, 0, 0, 0) != 0) {
        failure = fail_text(label, "subreaper restore failed");
    }
    if (saved_env == CP_ENV_OK) {
        if (setenv("TMPDIR", saved_tmp, 1) != 0 && failure == 0) { // NOLINT(concurrency-mt-unsafe)
            failure = fail_text(label, "TMPDIR restore failed");
        }
    } else if (unsetenv("TMPDIR") != 0 && failure == 0) {
        failure = fail_text(label, "TMPDIR unset failed");
    }
    cleanup_quiet(leave_pid_path, false);
    cleanup_quiet(hang_pid_path, false);
    cleanup_quiet(root, true);
    cleanup_quiet(work_root, true);
    if (!cp_text_is(work_root, temp)) {
        cleanup_quiet(temp, true);
    }
    return failure;
}
#endif

static bool file_text_is(const char *path, const char *expected) // NOLINT(bugprone-easily-swappable-parameters)
{
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        return false;
    }
    char buffer[64] = {0};
    size_t got = fread(buffer, 1U, sizeof buffer - 1U, file);
    if (fclose(file) != 0 || got >= sizeof buffer) {
        return false;
    }
    buffer[got] = '\0';
    return strcmp(buffer, expected) == 0;
}

static int run_rename_no_replace_test(void) // NOLINT(readability-function-size)
{
    const char *label = "rename no replace";
    char root[CP_PATH_CAP] = {0};
    if (!cp_copy(root, sizeof root, "/tmp/copperline-rename-XXXXXX")
        || mkdtemp(root) == NULL) {
        return fail_text(label, "mkdtemp failed");
    }
    int failures = 0;
    char from[CP_PATH_CAP];
    char from2[CP_PATH_CAP];
    char target[CP_PATH_CAP];
    char renamed[CP_PATH_CAP];
    char empty_dir[CP_PATH_CAP];
    char dangling[CP_PATH_CAP];
    if (!canonicalize_fixture_root(root)
        || !cp_path_join(from, root, "from.txt")
        || !cp_path_join(from2, root, "from2.txt")
        || !cp_path_join(target, root, "target.txt")
        || !cp_path_join(renamed, root, "renamed.txt")
        || !cp_path_join(empty_dir, root, "empty-dir")
        || !cp_path_join(dangling, root, "dangling-link")) {
        cleanup_quiet(root, true);
        return fail_text(label, "fixture paths failed");
    }
    if (write_test_file(from, "source", label) != 0
        || write_test_file(from2, "source-two", label) != 0
        || write_test_file(target, "keep", label) != 0) {
        failures = 1;
    }
    if (failures == 0 && cp_platform_rename(from, target)) {
        failures += fail_text(label, "rename replaced an existing file");
    }
    if (failures == 0 && (!file_text_is(target, "keep")
                          || !file_text_is(from, "source"))) {
        failures = fail_text(label, "existing file was modified on refusal");
    }
    if (failures == 0 && mkdir(empty_dir, S_IRWXU) != 0) {
        failures = fail_text(label, "mkdir empty destination failed");
    }
    if (failures == 0 && cp_platform_rename(from, empty_dir)) {
        failures += fail_text(label, "rename replaced an empty directory");
    }
    if (failures == 0 && cp_platform_path_kind(empty_dir) != CP_FS_DIR) {
        failures = fail_text(label, "empty directory did not survive");
    }
    if (failures == 0 && symlink("missing-target", dangling) != 0) {
        failures = fail_text(label, "dangling symlink setup failed");
    }
    if (failures == 0 && cp_platform_rename(from, dangling)) {
        failures += fail_text(label, "rename replaced a dangling link");
    }
    if (failures == 0) {
        char link_target[64] = {0};
        ssize_t got = readlink(dangling, link_target, sizeof link_target - 1U);
        if (got <= 0 || strcmp(link_target, "missing-target") != 0) {
            failures = fail_text(label, "dangling link did not survive");
        }
    }
    if (failures == 0 && !cp_platform_rename(from2, renamed)) {
        failures = fail_text(label, "normal rename failed");
    }
    if (failures == 0 && (!file_text_is(renamed, "source-two")
                          || cp_platform_path_kind(from2) != CP_FS_NONE)) {
        failures = fail_text(label, "normal rename result differs");
    }
    cleanup_quiet(dangling, false);
    cleanup_quiet(empty_dir, true);
    cleanup_quiet(target, false);
    cleanup_quiet(from, false);
    cleanup_quiet(from2, false);
    cleanup_quiet(renamed, false);
    cleanup_quiet(root, true);
    return failures;
}

static bool join_to(char out[CP_PATH_CAP], const char *base, const char *name)
{
    return cp_path_join(out, base, name);
}

static int run_rename_fail_closed_test(void)
{
    const char *label = "rename unsupported fail closed";
    char root[CP_PATH_CAP] = {0};
    if (!cp_copy(root, sizeof root, "/tmp/copperline-rename-closed-XXXXXX")
        || mkdtemp(root) == NULL) {
        return fail_text(label, "mkdtemp failed");
    }
    int failures = 0;
    char from[CP_PATH_CAP];
    char target[CP_PATH_CAP];
    if (!canonicalize_fixture_root(root)
        || !cp_path_join(from, root, "from.txt")
        || !cp_path_join(target, root, "target.txt")) {
        cleanup_quiet(root, true);
        return fail_text(label, "fixture paths failed");
    }
    if (write_test_file(from, "keep-source", label) != 0) {
        failures = 1;
    }
    cp_test_reset_faults();
    cp_test_set_rename_unsupported(true);
    bool renamed = failures == 0 ? cp_platform_rename(from, target) : false;
    cp_test_reset_faults();
    if (failures == 0 && renamed) {
        failures = fail_text(label, "plain rename fallback ran when unsupported");
    }
    if (failures == 0 && !file_text_is(from, "keep-source")) {
        failures = fail_text(label, "source changed on fail closed rename");
    }
    if (failures == 0 && cp_platform_entry_kind(target) != CP_ENTRY_NONE) {
        failures = fail_text(label, "target appeared on fail closed rename");
    }
    if (failures == 0 && !cp_platform_rename(from, target)) {
        failures = fail_text(label, "supported rename control failed");
    }
    if (failures == 0 && (!file_text_is(target, "keep-source")
                          || cp_platform_entry_kind(from) != CP_ENTRY_NONE)) {
        failures = fail_text(label, "supported rename control result differs");
    }
    cleanup_quiet(target, false);
    cleanup_quiet(from, false);
    cleanup_quiet(root, true);
    return failures;
}

static char g_create_swap_path[CP_PATH_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char g_create_swap_aside[CP_PATH_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static bool g_create_swap_done; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static void create_swap_hook(int event)
{
    if (event != CP_TEST_FS_CREATE_DISPOSE || g_create_swap_done) {
        return;
    }
    g_create_swap_done = true;
    if (rename(g_create_swap_path, g_create_swap_aside) != 0) {
        return;
    }
    FILE *file = fopen(g_create_swap_path, "wb");
    if (file == NULL) {
        return;
    }
    if (fputs("victim\n", file) == EOF || fclose(file) != 0) {
        return;
    }
}

static int run_create_swap_disposal_test(void)
{
    const char *label = "create disposal path swap";
    char root[CP_PATH_CAP] = {0};
    char outside[CP_PATH_CAP] = {0};
    if (!cp_copy(root, sizeof root, "/tmp/copperline-cswap-XXXXXX")
        || mkdtemp(root) == NULL
        || !cp_copy(outside, sizeof outside, "/tmp/copperline-cswap-out-XXXXXX")
        || mkdtemp(outside) == NULL
        || !canonicalize_fixture_root(root)
        || !canonicalize_fixture_root(outside)) {
        cleanup_quiet(root, true);
        cleanup_quiet(outside, true);
        return fail_text(label, "fixture setup failed");
    }
    char escape[CP_PATH_CAP];
    char nested[CP_PATH_CAP];
    char aside[CP_PATH_CAP];
    int failures = 0;
    if (!cp_path_join(escape, root, "escape")
        || !cp_path_join(nested, escape, "created.tmp")
        || !cp_path_join(aside, outside, "aside.tmp")
        || symlink(outside, escape) != 0) {
        failures = fail_text(label, "symlink fixture setup failed");
    }
    if (failures == 0) {
        if (!cp_copy(g_create_swap_path, sizeof g_create_swap_path, nested)
            || !cp_copy(g_create_swap_aside, sizeof g_create_swap_aside, aside)) {
            failures = fail_text(label, "hook path copy failed");
        }
    }
    CpPlatformFile file;
    g_create_swap_done = false;
    cp_test_set_fs_hook(create_swap_hook);
    if (failures == 0
        && cp_platform_file_create(&file, root, nested) != CP_FILE_UNREADABLE) {
        failures = fail_text(label, "swapped create was not rejected");
    }
    cp_test_set_fs_hook(NULL);
    if (failures == 0 && !file_text_is(nested, "victim\n")) {
        failures = fail_text(label, "disposal deleted the replacement file");
    }
    cleanup_quiet(nested, false);
    cleanup_quiet(aside, false);
    cleanup_quiet(escape, false);
    cleanup_quiet(root, true);
    cleanup_quiet(outside, true);
    return failures;
}

static char g_cleanup_child_path[CP_PATH_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char g_cleanup_child_aside[CP_PATH_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char g_cleanup_child_target[CP_PATH_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static bool g_cleanup_swap_done; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static void cleanup_child_swap_hook(int event)
{
    if (event != CP_TEST_FS_CLEANUP_CHILD || g_cleanup_swap_done) {
        return;
    }
    g_cleanup_swap_done = true;
    if (rename(g_cleanup_child_path, g_cleanup_child_aside) != 0) {
        return;
    }
    if (symlink(g_cleanup_child_target, g_cleanup_child_path) != 0) {
        return;
    }
}

static int run_cleanup_dir_swap_test(void)
{
    const char *label = "cleanup directory swap";
    char root[CP_PATH_CAP] = {0};
    char target[CP_PATH_CAP] = {0};
    char aside_parent[CP_PATH_CAP] = {0};
    if (!cp_copy(root, sizeof root, "/tmp/copperline-clean-XXXXXX")
        || mkdtemp(root) == NULL
        || !cp_copy(target, sizeof target, "/tmp/copperline-clean-target-XXXXXX")
        || mkdtemp(target) == NULL
        || !cp_copy(aside_parent, sizeof aside_parent, "/tmp/copperline-clean-aside-XXXXXX")
        || mkdtemp(aside_parent) == NULL
        || !canonicalize_fixture_root(root)
        || !canonicalize_fixture_root(target)
        || !canonicalize_fixture_root(aside_parent)) {
        cleanup_quiet(root, true);
        cleanup_quiet(target, true);
        cleanup_quiet(aside_parent, true);
        return fail_text(label, "fixture setup failed");
    }
    char child[CP_PATH_CAP];
    char owned[CP_PATH_CAP];
    char keep[CP_PATH_CAP];
    char aside[CP_PATH_CAP];
    int failures = 0;
    if (!cp_path_join(child, root, "sub")
        || !cp_path_join(owned, child, "owned.txt")
        || !cp_path_join(keep, target, "keep.txt")
        || !cp_path_join(aside, aside_parent, "moved")
        || mkdir(child, S_IRWXU) != 0) {
        failures = fail_text(label, "fixture paths failed");
    }
    if (failures == 0 && write_test_file(owned, "owned\n", label) != 0) {
        failures = 1;
    }
    if (failures == 0 && write_test_file(keep, "keep\n", label) != 0) {
        failures = 1;
    }
    CpDirIdentity id = {0U, 0U};
    if (failures == 0 && !cp_platform_dir_identity(root, &id)) {
        failures = fail_text(label, "root identity failed");
    }
    if (failures == 0) {
        if (!cp_copy(g_cleanup_child_path, sizeof g_cleanup_child_path, child)
            || !cp_copy(g_cleanup_child_aside, sizeof g_cleanup_child_aside, aside)
            || !cp_copy(g_cleanup_child_target, sizeof g_cleanup_child_target, keep)) {
            failures = fail_text(label, "hook path copy failed");
        }
    }
    if (failures == 0) {
        g_cleanup_swap_done = false;
        cp_test_set_fs_hook(cleanup_child_swap_hook);
        bool removed = cp_platform_remove_owned_tree(root, &id);
        cp_test_set_fs_hook(NULL);
        if (removed) {
            failures = fail_text(label, "swapped directory cleanup succeeded");
        }
    }
    if (failures == 0 && !file_text_is(keep, "keep\n")) {
        failures = fail_text(label, "cleanup deleted the unowned target");
    }
    cleanup_quiet(child, false);
    cleanup_quiet(owned, false);
    cleanup_quiet(aside, true);
    cleanup_quiet(root, true);
    cleanup_quiet(keep, false);
    cleanup_quiet(target, true);
    cleanup_quiet(aside_parent, true);
    return failures;
}

static int run_cleanup_missing_root_test(void)
{
    const char *label = "cleanup missing root";
    char root[CP_PATH_CAP] = {0};
    char aside[CP_PATH_CAP] = {0};
    if (!cp_copy(root, sizeof root, "/tmp/copperline-clean-miss-XXXXXX")
        || mkdtemp(root) == NULL || !canonicalize_fixture_root(root)
        || !cp_copy(aside, sizeof aside, root)
        || !cp_append(aside, sizeof aside, "-aside")) {
        cleanup_quiet(root, true);
        return fail_text(label, "fixture setup failed");
    }
    char inside[CP_PATH_CAP];
    if (!cp_path_join(inside, root, "keep.txt")
        || write_test_file(inside, "keep\n", label) != 0) {
        cleanup_quiet(inside, false);
        cleanup_quiet(root, true);
        return 1;
    }
    CpDirIdentity id = {0U, 0U};
    int failures = 0;
    if (!cp_platform_dir_identity(root, &id)) {
        failures = fail_text(label, "root identity failed");
    }
    if (failures == 0 && rename(root, aside) != 0) {
        failures = fail_text(label, "rename aside failed");
    }
    if (failures == 0 && cp_platform_remove_owned_tree(root, &id)) {
        failures = fail_text(label, "missing root cleanup claimed success");
    }
    if (failures == 0) {
        char kept[CP_PATH_CAP];
        if (!cp_path_join(kept, aside, "keep.txt")
            || !file_text_is(kept, "keep\n")) {
            failures = fail_text(label, "aside owned tree was changed");
        }
    }
    char aside_keep[CP_PATH_CAP];
    if (cp_path_join(aside_keep, aside, "keep.txt")) {
        cleanup_quiet(aside_keep, false);
    }
    cleanup_quiet(aside, true);
    cleanup_quiet(root, true);
    return failures;
}

static char g_cleanup_final_root[CP_PATH_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char g_cleanup_final_aside[CP_PATH_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static bool g_cleanup_final_done; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static void cleanup_final_swap_hook(int event)
{
    if (event != CP_TEST_FS_CLEANUP_FINAL || g_cleanup_final_done) {
        return;
    }
    g_cleanup_final_done = true;
    if (rename(g_cleanup_final_root, g_cleanup_final_aside) != 0) {
        return;
    }
    if (mkdir(g_cleanup_final_root, S_IRWXU) != 0) {
        return;
    }
}

static int run_cleanup_final_swap_test(void)
{
    const char *label = "cleanup final root swap";
    char root[CP_PATH_CAP] = {0};
    char aside[CP_PATH_CAP] = {0};
    if (!cp_copy(root, sizeof root, "/tmp/copperline-clean-final-XXXXXX")
        || mkdtemp(root) == NULL || !canonicalize_fixture_root(root)
        || !cp_copy(aside, sizeof aside, root)
        || !cp_append(aside, sizeof aside, "-aside")) {
        cleanup_quiet(root, true);
        return fail_text(label, "fixture setup failed");
    }
    CpDirIdentity id = {0U, 0U};
    int failures = 0;
    if (!cp_platform_dir_identity(root, &id)
        || !cp_copy(g_cleanup_final_root, sizeof g_cleanup_final_root, root)
        || !cp_copy(g_cleanup_final_aside, sizeof g_cleanup_final_aside, aside)) {
        failures = fail_text(label, "root identity failed");
    }
    if (failures == 0) {
        g_cleanup_final_done = false;
        cp_test_set_fs_hook(cleanup_final_swap_hook);
        bool removed = cp_platform_remove_owned_tree(root, &id);
        cp_test_set_fs_hook(NULL);
        if (removed) {
            failures = fail_text(label, "final root swap cleanup succeeded");
        } else if (!g_cleanup_final_done) {
            failures = fail_text(label, "final root swap hook did not run");
        }
    }
    if (failures == 0 && cp_platform_path_kind(root) != CP_FS_DIR) {
        failures = fail_text(label, "unowned final replacement was removed");
    }
    cleanup_quiet(aside, true);
    cleanup_quiet(root, true);
    return failures;
}

static int run_stage_handle_isolation_test(void)
{
    const char *label = "stage handle isolation";
    char parent_path[CP_PATH_CAP] = {0};
    if (!cp_copy(parent_path, sizeof parent_path, "/tmp/copperline-stage-ref-XXXXXX")
        || mkdtemp(parent_path) == NULL
        || !canonicalize_fixture_root(parent_path)) {
        cleanup_quiet(parent_path, true);
        return fail_text(label, "fixture setup failed");
    }
    char stage_path[CP_PATH_CAP];
    char aside_path[CP_PATH_CAP];
    char target_path[CP_PATH_CAP];
    char published_path[CP_PATH_CAP];
    char aside_pinned[CP_PATH_CAP];
    char target_pinned[CP_PATH_CAP];
    int failures = 0;
    if (!cp_path_join(stage_path, parent_path, "stage")
        || !cp_path_join(aside_path, parent_path, "aside")
        || !cp_path_join(target_path, parent_path, "target")
        || !cp_path_join(published_path, parent_path, "published")
        || !cp_path_join(aside_pinned, aside_path, "pinned.txt")
        || !cp_path_join(target_pinned, target_path, "pinned.txt")
        || mkdir(target_path, S_IRWXU) != 0) {
        failures = fail_text(label, "fixture paths failed");
    }
    CpDirRef parent;
    CpDirRef stage;
    cp_platform_dir_init(&parent);
    cp_platform_dir_init(&stage);
    CpDirIdentity owned = {0U, 0U};
    if (failures == 0 && !cp_platform_dir_open(&parent, parent_path)) {
        failures = fail_text(label, "parent open failed");
    }
    if (failures == 0 && cp_platform_stage_create(&parent, "stage", stage_path,
                                                  &stage, &owned) != CP_DIR_OK) {
        failures = fail_text(label, "stage create failed");
    }
    CpPlatformFile file = {-1, NULL, false, {0}};
    if (failures == 0 && (cp_platform_file_create_at(&file, &stage, "leaf.txt") != CP_FILE_OK
        || cp_platform_file_write(&file, "leaf\n", 5U) != CP_FILE_OK
        || !cp_platform_file_close(&file))) {
        failures = fail_text(label, "initial file write failed");
    }
    if (failures == 0 && (rename(stage_path, aside_path) != 0
        || symlink(target_path, stage_path) != 0)) {
        failures = fail_text(label, "stage replacement failed");
    }
    if (failures == 0 && cp_platform_entry_kind_at(&parent, "stage") != CP_ENTRY_LINK) {
        failures = fail_text(label, "replacement link was not classified as a link");
    }
    if (failures == 0 && (cp_platform_file_create_at(&file, &stage, "pinned.txt") != CP_FILE_OK
        || cp_platform_file_write(&file, "pin\n", 4U) != CP_FILE_OK
        || !cp_platform_file_close(&file))) {
        failures = fail_text(label, "pinned write failed");
    }
    if (failures == 0 && !file_text_is(aside_pinned, "pin\n")) {
        failures = fail_text(label, "pinned write left the owned tree");
    }
    if (failures == 0 && cp_platform_entry_kind(target_pinned) != CP_ENTRY_NONE) {
        failures = fail_text(label, "pinned write reached the unowned target");
    }
    if (failures == 0 && cp_platform_publish(&parent, "stage", &stage, &owned,
                                             "published")) {
        failures = fail_text(label, "publish accepted a replacement root");
    }
    if (failures == 0 && cp_platform_entry_kind(published_path) != CP_ENTRY_NONE) {
        failures = fail_text(label, "replacement root was published");
    }
    if (failures == 0 && cp_platform_remove_owned_at(&parent, "stage", stage_path,
                                                     &stage, &owned)) {
        failures = fail_text(label, "cleanup accepted a replacement root");
    }
    if (failures == 0 && (cp_platform_path_kind(target_path) != CP_FS_DIR
                          || cp_platform_entry_kind_at(&parent, "stage") != CP_ENTRY_LINK)) {
        failures = fail_text(label, "cleanup removed the unowned replacement");
    }
    bool stage_closed = cp_platform_dir_close(&stage);
    bool parent_closed = cp_platform_dir_close(&parent);
    if ((!stage_closed || !parent_closed) && failures == 0) {
        failures = fail_text(label, "directory close failed");
    }
    cleanup_quiet(stage_path, false);
    char aside_leaf[CP_PATH_CAP];
    if (cp_path_join(aside_leaf, aside_path, "leaf.txt")) {
        cleanup_quiet(aside_leaf, false);
    }
    cleanup_quiet(aside_pinned, false);
    cleanup_quiet(aside_path, true);
    cleanup_quiet(target_path, true);
    cleanup_quiet(parent_path, true);
    return failures;
}

static int run_stage_publish_ref_test(void)
{
    const char *label = "stage publish reference";
    char parent_path[CP_PATH_CAP] = {0};
    if (!cp_copy(parent_path, sizeof parent_path, "/tmp/copperline-stage-pub-XXXXXX")
        || mkdtemp(parent_path) == NULL
        || !canonicalize_fixture_root(parent_path)) {
        cleanup_quiet(parent_path, true);
        return fail_text(label, "fixture setup failed");
    }
    char stage_path[CP_PATH_CAP];
    char dest_path[CP_PATH_CAP];
    char dest_file[CP_PATH_CAP];
    int failures = 0;
    if (!cp_path_join(stage_path, parent_path, "stage")
        || !cp_path_join(dest_path, parent_path, "dest")
        || !cp_path_join(dest_file, dest_path, "file.txt")) {
        failures = fail_text(label, "fixture paths failed");
    }
    CpDirRef parent;
    CpDirRef stage;
    cp_platform_dir_init(&parent);
    cp_platform_dir_init(&stage);
    CpDirIdentity owned = {0U, 0U};
    if (failures == 0 && !cp_platform_dir_open(&parent, parent_path)) {
        failures = fail_text(label, "parent open failed");
    }
    CpPlatformFile file = {-1, NULL, false, {0}};
    if (failures == 0 && cp_platform_stage_create(&parent, "stage", stage_path,
                                                  &stage, &owned) != CP_DIR_OK) {
        failures = fail_text(label, "stage create failed");
    }
    if (failures == 0 && (cp_platform_file_create_at(&file, &stage, "file.txt") != CP_FILE_OK
        || cp_platform_file_write(&file, "data\n", 5U) != CP_FILE_OK
        || !cp_platform_file_close(&file))) {
        failures = fail_text(label, "file write failed");
    }
    if (failures == 0 && !cp_platform_publish(&parent, "stage", &stage, &owned, "dest")) {
        failures = fail_text(label, "publish failed");
    }
    if (failures == 0 && (!file_text_is(dest_file, "data\n")
                          || cp_platform_entry_kind(stage_path) != CP_ENTRY_NONE)) {
        failures = fail_text(label, "publish result differs");
    }
    bool stage_closed = cp_platform_dir_close(&stage);
    if (failures == 0 && !stage_closed) {
        failures = fail_text(label, "stage close failed");
    }
    if (failures == 0 && cp_platform_stage_create(&parent, "stage", stage_path,
                                                  &stage, &owned) != CP_DIR_OK) {
        failures = fail_text(label, "second stage create failed");
    }
    if (failures == 0 && cp_platform_publish(&parent, "stage", &stage, &owned, "dest")) {
        failures = fail_text(label, "publish replaced an existing destination");
    }
    if (failures == 0 && !cp_platform_remove_owned_at(&parent, "stage", stage_path,
                                                      &stage, &owned)) {
        failures = fail_text(label, "cleanup of unused stage failed");
    }
    bool stage_closed2 = cp_platform_dir_close(&stage);
    bool parent_closed = cp_platform_dir_close(&parent);
    if ((!stage_closed2 || !parent_closed) && failures == 0) {
        failures = fail_text(label, "close failed");
    }
    cleanup_quiet(dest_file, false);
    cleanup_quiet(dest_path, true);
    cleanup_quiet(stage_path, false);
    cleanup_quiet(parent_path, true);
    return failures;
}

static int run_write_create_checks(const char *root, const char *outside, // NOLINT(readability-function-size,bugprone-easily-swappable-parameters)
                                   const char *label)
{
    char dir[CP_PATH_CAP];
    char missing_dir[CP_PATH_CAP];
    char file[CP_PATH_CAP];
    char short_file[CP_PATH_CAP];
    char eintr_file[CP_PATH_CAP];
    char fail_file[CP_PATH_CAP];
    char escape[CP_PATH_CAP];
    char nested[CP_PATH_CAP];
    char outside_created[CP_PATH_CAP];
    if (!join_to(dir, root, "created-dir")
        || !join_to(missing_dir, root, "missing-parent/child")
        || !join_to(file, root, "file.txt")
        || !join_to(short_file, root, "short.txt")
        || !join_to(eintr_file, root, "eintr.txt")
        || !join_to(fail_file, root, "fail.txt")
        || !join_to(escape, root, "escape")
        || !join_to(nested, escape, "created.tmp")
        || !join_to(outside_created, outside, "created.tmp")) {
        return fail_text(label, "path join failed");
    }
    int failures = 0;
    if (cp_platform_mkdir(dir) != CP_DIR_OK
        || cp_platform_mkdir(dir) != CP_DIR_EXISTS
        || cp_platform_mkdir(missing_dir) != CP_DIR_ERROR) {
        failures = fail_text(label, "mkdir semantics differ");
    }
    CpPlatformFile file_handle;
    CpFileResult created = cp_platform_file_create(&file_handle, root, file);
    if (failures == 0 && (created != CP_FILE_OK
        || cp_platform_file_write(&file_handle, "one", 3U) != CP_FILE_OK
        || !cp_platform_file_close(&file_handle)
        || cp_platform_entry_kind(file) != CP_ENTRY_FILE)) {
        failures = fail_text(label, "file create or write failed");
    }
    if (failures == 0 && check_regular_read(root, file, "one", label) != 0) {
        failures = fail_text(label, "file content differs");
    }
    if (failures == 0
        && cp_platform_file_create(&file_handle, root, file) != CP_FILE_UNREADABLE) {
        failures = fail_text(label, "exclusive create accepted existing file");
    }
    if (failures == 0 && check_regular_read(root, file, "one", label) != 0) {
        failures = fail_text(label, "exclusive create changed existing file");
    }
    unsigned long long size = 0ULL;
    if (failures == 0 && (!cp_platform_file_size(file, &size) || size != 3ULL)) {
        failures = fail_text(label, "file size differs");
    }
    if (failures == 0) {
        cp_test_reset_faults();
        cp_test_set_short_writes(2U);
        created = cp_platform_file_create(&file_handle, root, short_file);
        bool ok = (bool)(created == CP_FILE_OK
            && cp_platform_file_write(&file_handle, "abcdefgh", 8U) == CP_FILE_OK
            && cp_platform_file_close(&file_handle));
        cp_test_reset_faults();
        if (!ok || check_regular_read(root, short_file, "abcdefgh", label) != 0) {
            failures = fail_text(label, "short write retry failed");
        }
    }
    if (failures == 0) {
        cp_test_reset_faults();
        cp_test_set_write_eintr(1U);
        created = cp_platform_file_create(&file_handle, root, eintr_file);
        bool ok = (bool)(created == CP_FILE_OK
            && cp_platform_file_write(&file_handle, "xyz", 3U) == CP_FILE_OK
            && cp_platform_file_close(&file_handle));
        cp_test_reset_faults();
        if (!ok || check_regular_read(root, eintr_file, "xyz", label) != 0) {
            failures = fail_text(label, "one write EINTR did not recover");
        }
    }
    if (failures == 0) {
        cp_test_reset_faults();
        cp_test_set_write_eintr(1000U);
        created = cp_platform_file_create(&file_handle, root, fail_file);
        bool ok = (bool)(created == CP_FILE_OK);
        CpFileResult wrote = ok ? cp_platform_file_write(&file_handle, "no", 2U)
                                : CP_FILE_UNREADABLE;
        bool closed = true;
        if (ok && !cp_platform_file_close(&file_handle)) {
            closed = false;
        }
        cp_test_reset_faults();
        if (!ok || wrote != CP_FILE_UNREADABLE || !closed
            || !cp_platform_file_size(fail_file, &size) || size != 0ULL) {
            failures = fail_text(label, "persistent write EINTR was not bounded");
        }
    }
    if (failures == 0) {
        CpFileResult opened = cp_platform_file_open(&file_handle, root, file);
        CpFileResult wrote = opened == CP_FILE_OK
            ? cp_platform_file_write(&file_handle, "x", 1U) : CP_FILE_OK;
        bool closed = true;
        if (opened == CP_FILE_OK && !cp_platform_file_close(&file_handle)) {
            closed = false;
        }
        if (opened != CP_FILE_OK || wrote != CP_FILE_UNREADABLE || !closed) {
            failures = fail_text(label, "read-only write failure differs");
        }
    }
    if (failures == 0) {
        if (symlink(outside, escape) != 0) {
            failures = fail_text(label, "confinement symlink setup failed");
        } else if (cp_platform_file_create(&file_handle, root, nested)
                       != CP_FILE_UNREADABLE
                   || cp_platform_entry_kind(outside_created) != CP_ENTRY_NONE) {
            failures = fail_text(label, "confined create denial failed");
        }
    }
    if (failures == 0
        && cp_platform_file_create(&file_handle, root, dir) != CP_FILE_UNREADABLE) {
        failures = fail_text(label, "directory create was accepted");
    }
    if (failures == 0 && cp_platform_entry_kind(dir) != CP_ENTRY_DIR) {
        failures = fail_text(label, "directory disappeared after create refusal");
    }
    cleanup_quiet(nested, false);
    cleanup_quiet(outside_created, false);
    cleanup_quiet(file, false);
    cleanup_quiet(short_file, false);
    cleanup_quiet(eintr_file, false);
    cleanup_quiet(fail_file, false);
    cleanup_quiet(escape, false);
    cleanup_quiet(dir, true);
    return failures;
}

static int run_fs_ops_checks(const char *root, const char *outside, // NOLINT(readability-function-size,bugprone-easily-swappable-parameters)
                             const char *label)
{
    char file[CP_PATH_CAP];
    char empty_dir[CP_PATH_CAP];
    char full_dir[CP_PATH_CAP];
    char inside[CP_PATH_CAP];
    char link_path[CP_PATH_CAP];
    char keep[CP_PATH_CAP];
    char missing[CP_PATH_CAP];
    if (!join_to(file, root, "ops.txt")
        || !join_to(empty_dir, root, "empty-dir")
        || !join_to(full_dir, root, "full-dir")
        || !join_to(inside, full_dir, "keep.txt")
        || !join_to(link_path, root, "link-out")
        || !join_to(keep, outside, "keep.txt")
        || !join_to(missing, root, "missing.txt")) {
        return fail_text(label, "ops path join failed");
    }
    int failures = write_test_file(file, "12345", label);
    if (failures == 0 && cp_platform_mkdir(empty_dir) != CP_DIR_OK) {
        failures = fail_text(label, "empty dir setup failed");
    }
    if (failures == 0 && cp_platform_mkdir(full_dir) != CP_DIR_OK) {
        failures = fail_text(label, "full dir setup failed");
    }
    if (failures == 0 && write_test_file(inside, "five", label) != 0) {
        failures = fail_text(label, "nested file setup failed");
    }
    if (failures == 0 && write_test_file(keep, "keep", label) != 0) {
        failures = fail_text(label, "outside keep setup failed");
    }
    if (failures == 0 && symlink(outside, link_path) != 0) {
        failures = fail_text(label, "link setup failed");
    }
    unsigned long long size = 0ULL;
    if (failures == 0
        && (!cp_platform_file_size(file, &size) || size != 5ULL
            || cp_platform_file_size(empty_dir, &size)
            || cp_platform_file_size(missing, &size))) {
        failures = fail_text(label, "file size boundaries differ");
    }
    if (failures == 0
        && (cp_platform_entry_kind(file) != CP_ENTRY_FILE
            || cp_platform_entry_kind(empty_dir) != CP_ENTRY_DIR
            || cp_platform_entry_kind(link_path) != CP_ENTRY_LINK
            || cp_platform_entry_kind(missing) != CP_ENTRY_NONE)) {
        failures = fail_text(label, "entry kinds differ");
    }
    if (failures == 0 && !cp_platform_remove_link(link_path)) {
        failures = fail_text(label, "remove link failed");
    }
    if (failures == 0 && (cp_platform_entry_kind(link_path) != CP_ENTRY_NONE
                          || !file_text_is(keep, "keep"))) {
        failures = fail_text(label, "remove link followed or kept link");
    }
    if (failures == 0 && (!cp_platform_rmdir(empty_dir)
                          || !cp_platform_rmdir(empty_dir)
                          || cp_platform_rmdir(full_dir)
                          || cp_platform_entry_kind(full_dir) != CP_ENTRY_DIR)) {
        failures = fail_text(label, "rmdir semantics differ");
    }
    if (failures == 0 && (!cp_platform_unlink(file)
                          || !cp_platform_unlink(file)
                          || cp_platform_unlink(full_dir))) {
        failures = fail_text(label, "unlink semantics differ");
    }
    cleanup_quiet(link_path, false);
    cleanup_quiet(keep, false);
    cleanup_quiet(inside, false);
    cleanup_quiet(file, false);
    cleanup_quiet(inside, false);
    cleanup_quiet(empty_dir, true);
    cleanup_quiet(full_dir, true);
    return failures;
}

static int run_write_adapter_tests(void)
{
    const char *label = "write adapters";
    char root[CP_PATH_CAP] = {0};
    char outside[CP_PATH_CAP] = {0};
    if (!cp_copy(root, sizeof root, "/tmp/copperline-write-XXXXXX")
        || mkdtemp(root) == NULL
        || !canonicalize_fixture_root(root)
        || !cp_copy(outside, sizeof outside, "/tmp/copperline-write-out-XXXXXX")
        || mkdtemp(outside) == NULL
        || !canonicalize_fixture_root(outside)) {
        cleanup_quiet(root, true);
        cleanup_quiet(outside, true);
        return fail_text(label, "fixture setup failed");
    }
    int failures = run_write_create_checks(root, outside, label);
    if (failures == 0) {
        failures = run_fs_ops_checks(root, outside, label);
    }
    cleanup_quiet(root, true);
    cleanup_quiet(outside, true);
    return failures;
}

int main(int argc, char **argv)
{
#ifdef COPPERLINE_PLATFORM_LINUX
    if (argc == 3
        && (strcmp(argv[1], "--subreaper-leave") == 0
            || strcmp(argv[1], "--subreaper-hang") == 0)) {
        return run_subreaper_mode(argv[1], argv[2]);
    }
#endif
    if (argc > 1 && strcmp(argv[1], "--args-probe") == 0) {
        return run_args_probe(argc, argv);
    }
    int failures = 0;
    failures += run_capture_cleanup_test();
    failures += run_eintr_read_test();
    failures += run_open_confinement_test();
    failures += run_rename_no_replace_test();
    failures += run_rename_fail_closed_test();
    failures += run_write_adapter_tests();
    failures += run_create_swap_disposal_test();
    failures += run_cleanup_dir_swap_test();
    failures += run_cleanup_missing_root_test();
    failures += run_cleanup_final_swap_test();
    failures += run_stage_handle_isolation_test();
    failures += run_stage_publish_ref_test();
    failures += run_collector_fault_test();
    failures += run_standard_discovery_test();
    failures += run_spawn_args_test(argc > 0 ? argv[0] : NULL);
#ifdef COPPERLINE_PLATFORM_LINUX
    failures += run_proc_group_scan_test();
    failures += run_subreaper_zombie_test(argc > 0 ? argv[0] : NULL);
#endif
    if (failures != 0) {
        return 1;
    }
    if (puts("PASS unit_posix_faults") == EOF) {
        return 1;
    }
    return 0;
}
