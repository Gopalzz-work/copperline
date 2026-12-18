#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>
#include "../src/cp_limits.h"
#include "../src/platform/platform.h"
#include "../src/status.h"
#include "../src/text.h"

void cp_test_reset_faults(void);
void cp_test_set_eintr(unsigned count);
unsigned cp_test_capture_events(void);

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

static int check_open_denied(const char *root, const char *path,
                             CpFileResult expected, const char *label)
{
    CpPlatformFile file;
    CpFileResult result = cp_platform_file_open(&file, root, path);
    if (result != expected) {
        return fail_text(label, "open result differs");
    }
    if (result == CP_FILE_OK && !cp_platform_file_close(&file)) {
        return fail_text(label, "close failed");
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

int main(int argc, char **argv)
{
    if (argc > 1 && strcmp(argv[1], "--args-probe") == 0) {
        return run_args_probe(argc, argv);
    }
    int failures = 0;
    failures += run_capture_cleanup_test();
    failures += run_eintr_read_test();
    failures += run_open_confinement_test();
    failures += run_collector_fault_test();
    failures += run_spawn_args_test(argc > 0 ? argv[0] : NULL);
    if (failures != 0) {
        return 1;
    }
    if (puts("PASS unit_posix_faults") == EOF) {
        return 1;
    }
    return 0;
}
