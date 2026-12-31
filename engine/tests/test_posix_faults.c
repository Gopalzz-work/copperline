#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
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
#include "../src/circuit_inspect.h"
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
void cp_test_fail_next_file_read(void);
void cp_test_fail_next_file_close(void);
void cp_test_miss_group_kills(unsigned count);
void cp_test_delay_end(unsigned late_ms, unsigned check_ms);
void cp_test_fail_limits(unsigned count);

static CpCircuitInspect g_circuit_inspect; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static const char CIRCUIT_FILE_JSON[] =
    "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
    "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1}]";
size_t cp_test_scan_standard(const char *const *paths, size_t path_count,
                             CpDiscoveredCli *out, size_t max);

static int check_bool(bool condition, const char *label, const char *what);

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

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static int expect_circuit_inspect_ok(const char *path, const char *label)
{
    CpCircuitInspectRequest request;
    request.path = path;
    request.root = NULL;
    if (!cp_circuit_inspect_file(&request, &g_circuit_inspect)
        || g_circuit_inspect.error.status != CP_STATUS_OK
        || g_circuit_inspect.graph.component_count != 1U
        || g_circuit_inspect.graph.pin_count != 1U) {
        return fail_text(label, "control inspection failed");
    }
    return 0;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static int expect_circuit_inspect_file_error(const char *path, const char *root,
                                             const char *reason, const char *label)
{
    CpCircuitInspectRequest request;
    request.path = path;
    request.root = root;
    if (cp_circuit_inspect_file(&request, &g_circuit_inspect)
        || g_circuit_inspect.error.status != CP_STATUS_INPUT
        || strcmp(g_circuit_inspect.error.category, "invalid_input") != 0
        || strcmp(g_circuit_inspect.error.reason, reason) != 0
        || g_circuit_inspect.error.message[0] == '\0'
        || g_circuit_inspect.error.recovery[0] == '\0'
        || g_circuit_inspect.graph.component_count != 0U
        || g_circuit_inspect.graph.pin_count != 0U
        || g_circuit_inspect.graph.net_count != 0U
        || g_circuit_inspect.graph.net_pin_count != 0U) {
        return fail_text(label, "unexpected failure state or partial graph");
    }
    return 0;
}

static int expect_circuit_close_count(unsigned expected, const char *label)
{
    if (cp_test_file_close_count() != expected) {
        return fail_text(label, "unexpected file close count");
    }
    return 0;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static int circuit_inspect_root_case(const char *dir, const char *path,
                                     const char *label)
{
    if (geteuid() == 0) {
        return 0;
    }
    if (chmod(dir, 0) != 0) {
        return fail_text(label, "chmod 000 failed");
    }
    int failure = expect_circuit_inspect_file_error(path, dir, "invalid_path",
                                                    label);
    if (chmod(dir, S_IRWXU) != 0) {
        failure += fail_text(label, "chmod restore failed");
    }
    return failure;
}

static int write_circuit_sized_file(const char *path, size_t total,
                                    const char *label)
{
    char block[1024];
    for (size_t i = 0U; i < sizeof block; ++i) {
        block[i] = ' ';
    }
    size_t used = strlen(CIRCUIT_FILE_JSON);
    if (total < used) {
        return fail_text(label, "sized fixture too small");
    }
    FILE *file = fopen(path, "wb");
    if (file == NULL) {
        return fail_text(label, "sized fixture open failed");
    }
    bool ok = fwrite(CIRCUIT_FILE_JSON, 1U, used, file) == used;
    for (size_t step = 0U; ok && used < total
         && step <= (size_t)CP_CIRCUIT_MAX_BYTES / sizeof block + 1U; ++step) {
        size_t chunk = total - used < sizeof block ? total - used : sizeof block;
        ok = fwrite(block, 1U, chunk, file) == chunk;
        used += chunk;
    }
    ok = (bool)(fclose(file) == 0 && ok && used == total);
    return ok ? 0 : fail_text(label, "sized fixture write failed");
}

/* The first failure wins: an over-budget read stays limit_exceeded when the
 * single close attempt fails too. */
static int run_circuit_limit_close_test(const char *path)
{
    static const struct {
        const char *label;
        const char *reason;
        size_t extra;
        bool fail_close;
    } cases[] = {
        {"circuit at budget, clean close", NULL, 0U, false},
        {"circuit at budget, failed close", "unreadable_input", 0U, true},
        {"circuit over budget, clean close", "limit_exceeded", 1U, false},
        {"circuit over budget, failed close", "limit_exceeded", 1U, true}
    };
    int failure = 0;
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        const char *label = cases[i].label;
        if (write_circuit_sized_file(path,
                (size_t)CP_CIRCUIT_MAX_BYTES + cases[i].extra, label) != 0) {
            return failure + 1;
        }
        cp_test_reset_faults();
        if (cases[i].fail_close) {
            cp_test_fail_next_file_close();
        }
        failure += cases[i].reason == NULL
            ? expect_circuit_inspect_ok(path, label)
            : expect_circuit_inspect_file_error(path, NULL, cases[i].reason, label);
        failure += expect_circuit_close_count(1U, label);
    }
    cp_test_reset_faults();
    return failure;
}

static int run_circuit_file_fault_test(void)
{
    const char *label = "circuit inspect file failures";
    char dir[] = "/tmp/copperline-circuit-fault-XXXXXX";
    char path[CP_PATH_CAP] = {0};
    if (mkdtemp(dir) == NULL) {
        return fail_text(label, "mkdtemp failed");
    }
    int failure = 0;
    if (!cp_path_join(path, dir, "circuit.json")
        || write_test_file(path, CIRCUIT_FILE_JSON, label) != 0) {
        cleanup_quiet(dir, true);
        return fail_text(label, "fixture write failed");
    }
    cp_test_reset_faults();
    failure += expect_circuit_inspect_ok(path, label);
    failure += expect_circuit_close_count(1U, "circuit inspect control");
    cp_test_reset_faults();
    cp_test_fail_next_file_read();
    failure += expect_circuit_inspect_file_error(path, NULL, "unreadable_input",
                                                 label);
    failure += expect_circuit_close_count(1U, "circuit inspect read failure");
    cp_test_reset_faults();
    failure += expect_circuit_inspect_ok(path, label);
    failure += expect_circuit_close_count(1U, "circuit inspect read control");
    cp_test_reset_faults();
    cp_test_fail_next_file_close();
    failure += expect_circuit_inspect_file_error(path, NULL, "unreadable_input",
                                                 label);
    failure += expect_circuit_close_count(1U, "circuit inspect close failure");
    cp_test_reset_faults();
    failure += expect_circuit_inspect_ok(path, label);
    failure += expect_circuit_close_count(1U, "circuit inspect close control");
    cp_test_reset_faults();
    failure += circuit_inspect_root_case(dir, path, label);
    failure += run_circuit_limit_close_test(path);
    if (unlink(path) != 0) {
        failure += fail_text(label, "unlink failed");
    }
    if (cleanup_result(dir, true) != 0) {
        failure += fail_text(label, "rmdir failed");
    }
    return failure;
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
    /* Names with another ending do not count, but the search has an end. */
    cp_name_scan_init(&scan);
    scan.suffix = ".b";
    size_t visited = 0U;
    while (visited < (size_t)CP_MAX_MATCH_ENTRIES
           && cp_name_scan_add(&scan, visited == 7U ? "x.b" : "x.c", names, 1U)) {
        visited++;
    }
    if (visited != (size_t)CP_MAX_MATCH_ENTRIES || scan.count != 1U
        || cp_name_scan_status(&scan) != CP_SCAN_OK
        || cp_name_scan_add(&scan, "x.c", names, 1U)
        || cp_name_scan_status(&scan) != CP_SCAN_TRUNCATED) {
        return fail_text(label, "an ending with a limit");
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
    if (argc > CP_CHILD_MAX_ARGS) {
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
    if (extra_count > (size_t)CP_CHILD_MAX_ARGS - 3U) {
        return fail_text(label, "probe vector too long");
    }
    const char *argv[CP_CHILD_MAX_ARGS + 1];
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
    const char *argv[CP_CHILD_MAX_ARGS + 2] = {fx->self, "--args-probe", marker, "a", "b", "c",
                            "d", "e", "f", "g", "h", "i", "j", "k", "l", "m",
                            "n", NULL};
    char out[16] = "unchanged";
    size_t out_len = 1U;
    int exit_code = -1;
    CpSpawnResult result = cp_platform_spawn_capture(argv, 1000U, fx->root,
        fx->root, out, sizeof out, &out_len, &exit_code);
    if (result != CP_SPAWN_FAILED || exit_code != 0 || out_len != 0U
        || out[0] != '\0' || cp_platform_path_kind(marker) != CP_FS_NONE) {
        return fail_text(label, "17 arguments was not rejected before launch");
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

static int run_spawn_validation_cases(const SpawnArgsFixture *fx,
                                      const char *label)
{
    const char *echo_argv[] = {"/bin/echo", "ok", NULL};
    char out[16] = {0};
    size_t out_len = 0U;
    int exit_code = -1;
    int failures = 0;
    failures += check_bool(cp_platform_spawn_capture(echo_argv, 1000U, fx->root,
                                                     fx->root, NULL, sizeof out,
                                                     &out_len, &exit_code)
                               == CP_SPAWN_FAILED, label,
                           "NULL spawn output accepted");
    failures += check_bool(cp_platform_spawn_capture(echo_argv, 1000U, fx->root,
                                                     fx->root, out, sizeof out,
                                                     NULL, &exit_code)
                               == CP_SPAWN_FAILED, label,
                           "NULL spawn length accepted");
    failures += check_bool(cp_platform_spawn_capture(echo_argv, 1000U, fx->root,
                                                     fx->root, out, sizeof out,
                                                     &out_len, NULL)
                               == CP_SPAWN_FAILED, label,
                           "NULL spawn exit code accepted");
    failures += check_bool(cp_platform_spawn_capture(echo_argv, 1000U, fx->root,
                                                     fx->root, out, 0U,
                                                     &out_len, &exit_code)
                               == CP_SPAWN_FAILED, label,
                           "zero spawn capacity accepted");
    failures += check_bool(cp_platform_spawn_capture(echo_argv, 99U, fx->root,
                                                     fx->root, out, sizeof out,
                                                     &out_len, &exit_code)
                               == CP_SPAWN_FAILED, label,
                           "below-minimum timeout accepted");
    failures += check_bool(cp_platform_spawn_capture(echo_argv,
                                                     (unsigned)CP_CHILD_MAX_TIMEOUT_MS + 1U,
                                                     fx->root, fx->root, out,
                                                     sizeof out, &out_len,
                                                     &exit_code)
                               == CP_SPAWN_FAILED, label,
                           "above-maximum timeout accepted");
    out[0] = '\0';
    out_len = 0U;
    exit_code = -1;
    /* This program has more time than kicad-cli has for a small command. */
    CpSpawnResult result = cp_platform_spawn_capture(echo_argv,
                                                     (unsigned)CP_CHILD_MAX_TIMEOUT_MS,
                                                     NULL, NULL, out, sizeof out,
                                                     &out_len, &exit_code);
    failures += check_bool(result == CP_SPAWN_OK && exit_code == 0
                               && out_len == 3U
                               && strcmp(out, "ok\n") == 0, label,
                           "unconfined spawn with NULL roots failed");
    out[0] = '\0';
    out_len = 0U;
    exit_code = -1;
    result = cp_platform_spawn_capture(echo_argv, 1000U, "", "", out,
                                       sizeof out, &out_len, &exit_code);
    failures += check_bool(result == CP_SPAWN_OK && exit_code == 0
                               && out_len == 3U
                               && strcmp(out, "ok\n") == 0, label,
                           "unconfined spawn with empty roots failed");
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
    char marker16[CP_PATH_CAP];
    char marker17[CP_PATH_CAP];
    if (!cp_path_join(marker7, fx.temp, "args7.marker")
        || !cp_path_join(marker16, fx.temp, "args16.marker")
        || !cp_path_join(marker17, fx.temp, "args17.marker")) {
        cleanup_quiet(fx.root, true);
        cleanup_quiet(fx.temp, true);
        return fail_text(label, "marker path join failed");
    }
    const char *four[4] = {"a", "b", "c", "d"};
    failure = spawn_ok_case(&fx, marker7, four, 4U, "a,b,c,d", label,
                            "7 arguments did not run as expected");
    if (failure == 0) {
        const char *most[CP_CHILD_MAX_ARGS - 3] = {"a", "b", "c", "d", "e", "f", "g", "h",
                                                   "i", "j", "k", "l", "m"};
        failure = spawn_ok_case(&fx, marker16, most, CP_CHILD_MAX_ARGS - 3U,
                                "a,b,c,d,e,f,g,h,i,j,k,l,m",
                                label, "16 arguments did not run as expected");
    }
    if (failure == 0) {
        failure = spawn_too_many_case(&fx, marker17, label);
    }
    if (failure == 0) {
        failure = run_spawn_malformed_cases(&fx, label);
    }
    if (failure == 0) {
        failure = run_spawn_validation_cases(&fx, label);
    }
    cleanup_quiet(marker7, false);
    cleanup_quiet(marker16, false);
    cleanup_quiet(marker17, false);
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
        && cp_path_join(bad_dir, work_root, "bad\xC2\x85")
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

static int check_bool(bool condition, const char *label, const char *what)
{
    if (condition) {
        return 0;
    }
    return fail_text(label, what);
}

static int run_path_boundary_tests(void)
{
    const char *label = "platform path boundaries";
    char root[CP_PATH_CAP] = {0};
    if (!cp_copy(root, sizeof root, "/tmp/copperline-path-XXXXXX")
        || mkdtemp(root) == NULL || !canonicalize_fixture_root(root)) {
        cleanup_quiet(root, true);
        return fail_text(label, "fixture setup failed");
    }
    char file[CP_PATH_CAP];
    char dir[CP_PATH_CAP];
    char missing[CP_PATH_CAP];
    char fifo[CP_PATH_CAP];
    char loop_a[CP_PATH_CAP];
    char loop_b[CP_PATH_CAP];
    char loop_child[CP_PATH_CAP];
    char under_file[CP_PATH_CAP];
    char sibling[CP_PATH_CAP];
    char slash_root[CP_PATH_CAP];
    int failures = 0;
    if (!join_to(file, root, "file.txt")
        || !join_to(dir, root, "sub")
        || !join_to(missing, root, "missing")
        || !join_to(fifo, root, "pipe")
        || !join_to(loop_a, root, "loop-a")
        || !join_to(loop_b, root, "loop-b")
        || !join_to(loop_child, loop_a, "child")
        || !join_to(under_file, file, "child")
        || !cp_copy(sibling, sizeof sibling, root)
        || !cp_append(sibling, sizeof sibling, "x")
        || !cp_copy(slash_root, sizeof slash_root, root)
        || !cp_append(slash_root, sizeof slash_root, "/")) {
        failures = fail_text(label, "fixture paths failed");
    }
    if (failures == 0 && (write_test_file(file, "abc", label) != 0
        || mkdir(dir, S_IRWXU) != 0
        || mkfifo(fifo, S_IRUSR | S_IWUSR) != 0
        || symlink("loop-b", loop_a) != 0
        || symlink("loop-a", loop_b) != 0)) {
        failures = fail_text(label, "fixture setup failed");
    }
    if (failures == 0) {
        failures += check_bool(cp_platform_is_path_separator('/'), label,
                               "slash separator rejected");
        failures += check_bool(!cp_platform_is_path_separator('\\'), label,
                               "backslash separator accepted");
        failures += check_bool(!cp_platform_is_path_separator('\0'), label,
                               "NUL separator accepted");
        failures += check_bool(!cp_platform_is_path_separator('a'), label,
                               "letter separator accepted");
        failures += check_bool(!cp_platform_is_absolute(NULL), label,
                               "NULL path absolute");
        failures += check_bool(!cp_platform_is_absolute(""), label,
                               "empty path absolute");
        failures += check_bool(cp_platform_is_absolute("/tmp"), label,
                               "absolute path rejected");
        failures += check_bool(!cp_platform_is_absolute("tmp"), label,
                               "relative path accepted");
        failures += check_bool(cp_platform_path_kind(NULL) == CP_FS_ERROR,
                               label, "NULL path kind");
        failures += check_bool(cp_platform_path_kind("") == CP_FS_ERROR,
                               label, "empty path kind");
        failures += check_bool(cp_platform_path_kind("\x01") == CP_FS_ERROR,
                               label, "control path kind");
        failures += check_bool(cp_platform_path_kind(file) == CP_FS_FILE,
                               label, "file kind");
        failures += check_bool(cp_platform_path_kind(dir) == CP_FS_DIR,
                               label, "directory kind");
        failures += check_bool(cp_platform_path_kind(missing) == CP_FS_NONE,
                               label, "missing kind");
        failures += check_bool(cp_platform_path_kind(under_file) == CP_FS_NONE,
                               label, "ENOTDIR kind");
        failures += check_bool(cp_platform_path_kind(fifo) == CP_FS_ERROR,
                               label, "fifo kind");
        failures += check_bool(cp_platform_path_kind(loop_child) == CP_FS_ERROR,
                               label, "loop kind");
    }
    if (failures == 0) {
        char out[CP_PATH_CAP] = {0};
        failures += check_bool(!cp_platform_canonical(NULL, root), label,
                               "NULL canonical output accepted");
        failures += check_bool(!cp_platform_canonical(out, NULL), label,
                               "NULL canonical path accepted");
        failures += check_bool(!cp_platform_canonical(out, ""), label,
                               "empty canonical path accepted");
        failures += check_bool(!cp_platform_canonical(out, missing), label,
                               "missing canonical path accepted");
        failures += check_bool(!cp_platform_canonical(out, loop_a), label,
                               "loop canonical path accepted");
        failures += check_bool(cp_platform_canonical(out, root)
                                   && cp_platform_paths_equal(out, root),
                               label, "canonical root differs");
    }
    if (failures == 0) {
        char over_a[CP_PATH_CAP];
        char over_b[CP_PATH_CAP];
        (void)memset(over_a, 'q', sizeof over_a);
        (void)memset(over_b, 'q', sizeof over_b);
        failures += check_bool(!cp_platform_paths_equal(NULL, root), label,
                               "NULL left path equal");
        failures += check_bool(!cp_platform_paths_equal(root, NULL), label,
                               "NULL right path equal");
        failures += check_bool(!cp_platform_paths_equal("", root), label,
                               "empty left path equal");
        failures += check_bool(!cp_platform_paths_equal(root, ""), label,
                               "empty right path equal");
        failures += check_bool(cp_platform_paths_equal("abc", "abc"), label,
                               "identical paths differ");
        failures += check_bool(!cp_platform_paths_equal("abc", "abcd"), label,
                               "prefix paths equal");
        failures += check_bool(!cp_platform_paths_equal("abcd", "abce"), label,
                               "different paths equal");
        failures += check_bool(!cp_platform_paths_equal(over_a, over_b), label,
                               "unterminated paths equal");
    }
    if (failures == 0) {
        failures += check_bool(!cp_platform_is_within(NULL, root), label,
                               "NULL root within");
        failures += check_bool(!cp_platform_is_within(root, NULL), label,
                               "NULL path within");
        failures += check_bool(!cp_platform_is_within("", root), label,
                               "empty root within");
        failures += check_bool(cp_platform_is_within(root, root), label,
                               "root not within itself");
        failures += check_bool(cp_platform_is_within(root, file), label,
                               "child not within root");
        failures += check_bool(!cp_platform_is_within(root, sibling), label,
                               "sibling prefix within root");
        failures += check_bool(cp_platform_is_within(slash_root, file), label,
                               "trailing slash root rejected child");
        failures += check_bool(cp_platform_is_within("/", "/tmp"), label,
                               "filesystem root rejected child");
    }
    if (failures == 0) {
        const char *env_name = "COPPERLINE_C1_POSIX_ENV";
        char env_out[16] = {0};
        if (unsetenv(env_name) != 0) {
            failures += fail_text(label, "environment unset failed");
        }
        failures += check_bool(cp_platform_env_get(NULL, env_out,
                                                    sizeof env_out)
                                   == CP_ENV_ABSENT, label, "NULL key accepted");
        failures += check_bool(cp_platform_env_get(env_name, NULL,
                                                    sizeof env_out)
                                   == CP_ENV_ABSENT, label, "NULL output accepted");
        failures += check_bool(cp_platform_env_get(env_name, env_out, 0U)
                                   == CP_ENV_ABSENT, label, "zero cap accepted");
        failures += check_bool(cp_platform_env_get(env_name, env_out,
                                                    sizeof env_out)
                                   == CP_ENV_ABSENT && env_out[0] == '\0',
                               label, "absent env differed");
        if (failures == 0 && setenv(env_name, "", 1) != 0) { // NOLINT(concurrency-mt-unsafe)
            failures += fail_text(label, "environment empty set failed");
        }
        if (failures == 0) {
            failures += check_bool(cp_platform_env_get(env_name, env_out,
                                                        sizeof env_out)
                                       == CP_ENV_ABSENT && env_out[0] == '\0',
                                   label, "empty env differed");
            failures += check_bool(cp_platform_env_exists(env_name)
                                       && !cp_platform_env_exists("COPPERLINE_NO_ENV")
                                       && !cp_platform_env_exists(NULL),
                                   label, "existing env differed");
        }
        if (failures == 0 && setenv(env_name, "value", 1) != 0) { // NOLINT(concurrency-mt-unsafe)
            failures += fail_text(label, "environment set failed");
        }
        if (failures == 0) {
            env_out[0] = 'x';
            failures += check_bool(cp_platform_env_get(env_name, env_out, 6U)
                                       == CP_ENV_OK
                                       && strcmp(env_out, "value") == 0,
                                   label, "valid env differed");
            env_out[0] = 'x';
            failures += check_bool(cp_platform_env_get(env_name, env_out, 5U)
                                       == CP_ENV_OVER_LIMIT
                                       && env_out[0] == '\0',
                                   label, "over-limit env accepted");
        }
        (void)unsetenv(env_name);
    }
    if (failures == 0) {
        uint64_t first = 0U;
        uint64_t second = 0U;
        failures += check_bool(!cp_platform_clock_ms(NULL), label,
                               "NULL clock accepted");
        failures += check_bool(cp_platform_clock_ms(&first)
                                   && cp_platform_clock_ms(&second)
                                   && second >= first,
                               label, "monotonic clock failed");
        cp_platform_sleep_ms(0U);
    }
    if (failures == 0) {
        char names[16][CP_NAME_CAP];
        size_t count = 99U;
        failures += check_bool(cp_platform_list_names(NULL, names, 16U, &count)
                                   == CP_SCAN_ERROR && count == 0U,
                               label, "NULL list directory accepted");
        failures += check_bool(cp_platform_list_names(root, NULL, 16U, &count)
                                   == CP_SCAN_ERROR, label,
                               "NULL list buffer accepted");
        failures += check_bool(cp_platform_list_names(root, names, 0U, &count)
                                   == CP_SCAN_ERROR, label,
                               "zero list capacity accepted");
        failures += check_bool(cp_platform_list_names(missing, names, 16U,
                                                       &count)
                                   == CP_SCAN_ERROR, label,
                               "missing list directory accepted");
        failures += check_bool(cp_platform_list_names(file, names, 16U, &count)
                                   == CP_SCAN_ERROR, label,
                               "file list directory accepted");
        failures += check_bool(cp_platform_list_names(loop_a, names, 16U,
                                                       &count)
                                   == CP_SCAN_ERROR, label,
                               "link list directory accepted");
        failures += check_bool(cp_platform_list_names(root, names, 16U, &count)
                                   == CP_SCAN_OK && count == 5U,
                               label, "complete list count differed");
        failures += check_bool(cp_platform_list_names(root, names, 1U, &count)
                                   == CP_SCAN_TRUNCATED && count == 0U,
                               label, "truncated list status differed");
        failures += check_bool(cp_platform_list_names(root, names, 16U, NULL)
                                   == CP_SCAN_OK, label,
                               "list without count failed");
    }
    if (failures == 0) {
        static CpDiscoveryWork work; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
        CpDiscoveredCli found[1] = {0};
        bool limit = true;
        bool scan_error = true;
        failures += check_bool(cp_platform_discover_kicad(&work, NULL, 1U,
                                                          &limit, &scan_error) == 0U
                                   && !limit && !scan_error, label,
                               "NULL discovery output accepted");
        failures += check_bool(cp_platform_discover_kicad(NULL, found, 1U, NULL,
                                                          NULL) == 0U, label,
                               "NULL discovery storage accepted");
        failures += check_bool(cp_platform_discover_kicad(&work, found, 0U,
                                                          NULL, NULL)
                                   == 0U, label, "zero discovery capacity differed");
        size_t found_count = cp_platform_discover_kicad(&work, found, 1U,
                                                        NULL, NULL);
        failures += check_bool(found_count <= 1U, label,
                               "discovery count exceeded capacity");
    }
    cleanup_quiet(loop_a, false);
    cleanup_quiet(loop_b, false);
    cleanup_quiet(fifo, false);
    cleanup_quiet(file, false);
    cleanup_quiet(dir, true);
    if (cleanup_result(root, true) != 0 && failures == 0) {
        failures = fail_text(label, "fixture cleanup failed");
    }
    return failures;
}

static int run_file_boundary_tests(void)
{
    const char *label = "platform file boundaries";
    char root[CP_PATH_CAP] = {0};
    char outside[CP_PATH_CAP] = {0};
    if (!cp_copy(root, sizeof root, "/tmp/copperline-file-XXXXXX")
        || mkdtemp(root) == NULL || !canonicalize_fixture_root(root)
        || !cp_copy(outside, sizeof outside, "/tmp/copperline-file-out-XXXXXX")
        || mkdtemp(outside) == NULL || !canonicalize_fixture_root(outside)) {
        cleanup_quiet(root, true);
        cleanup_quiet(outside, true);
        return fail_text(label, "fixture setup failed");
    }
    char data[CP_PATH_CAP];
    char empty[CP_PATH_CAP];
    char sub[CP_PATH_CAP];
    char pipe_path[CP_PATH_CAP];
    char link_in[CP_PATH_CAP];
    char link_out[CP_PATH_CAP];
    char outside_file[CP_PATH_CAP];
    char under_data[CP_PATH_CAP];
    char missing[CP_PATH_CAP];
    char loop_a[CP_PATH_CAP];
    char loop_b[CP_PATH_CAP];
    char loop_child[CP_PATH_CAP];
    char no_parent[CP_PATH_CAP];
    char created[CP_PATH_CAP];
    char unconfined_null[CP_PATH_CAP];
    char unconfined_empty[CP_PATH_CAP];
    char big_path[CP_PATH_CAP];
    char del_file[CP_PATH_CAP];
    char del_link[CP_PATH_CAP];
    char del_dir[CP_PATH_CAP];
    char nonempty[CP_PATH_CAP];
    char nonempty_child[CP_PATH_CAP];
    char newdir[CP_PATH_CAP];
    char rename_target[CP_PATH_CAP];
    int failures = 0;
    if (!join_to(data, root, "data.txt")
        || !join_to(empty, root, "empty.txt")
        || !join_to(sub, root, "sub")
        || !join_to(pipe_path, root, "pipe")
        || !join_to(link_in, root, "link-in")
        || !join_to(link_out, root, "link-out")
        || !join_to(outside_file, outside, "outside.txt")
        || !join_to(under_data, data, "child")
        || !join_to(missing, root, "missing.txt")
        || !join_to(loop_a, root, "loop-a")
        || !join_to(loop_b, root, "loop-b")
        || !join_to(loop_child, loop_a, "child")
        || !join_to(no_parent, root, "missing-dir/file.txt")
        || !join_to(created, root, "created.txt")
        || !join_to(unconfined_null, root, "unconfined-null.txt")
        || !join_to(unconfined_empty, root, "unconfined-empty.txt")
        || !join_to(big_path, root, "big.bin")
        || !join_to(del_file, root, "del-file.txt")
        || !join_to(del_link, root, "del-link")
        || !join_to(del_dir, root, "del-dir")
        || !join_to(nonempty, root, "nonempty")
        || !join_to(nonempty_child, nonempty, "child.txt")
        || !join_to(newdir, root, "newdir")
        || !join_to(rename_target, root, "rename-target.txt")) {
        failures = fail_text(label, "fixture paths failed");
    }
    if (failures == 0) {
        if (write_test_file(data, "abc", label) != 0
            || write_test_file(empty, "", label) != 0
            || write_test_file(outside_file, "secret", label) != 0
            || mkdir(sub, S_IRWXU) != 0
            || mkfifo(pipe_path, S_IRUSR | S_IWUSR) != 0
            || symlink("data.txt", link_in) != 0
            || symlink(outside_file, link_out) != 0
            || symlink("loop-b", loop_a) != 0
            || symlink("loop-a", loop_b) != 0
            || mkdir(nonempty, S_IRWXU) != 0) {
            failures = fail_text(label, "fixture setup failed");
        }
    }
    if (failures == 0) {
        CpPlatformFile file;
        CpPlatformFile closed = {-1, NULL, false, {0}};
        char buf[8] = {0};
        size_t got = 7U;
        failures += check_bool(cp_platform_file_open(NULL, root, data)
                                   == CP_FILE_UNREADABLE, label,
                               "NULL file accepted");
        failures += check_bool(cp_platform_file_open(&file, root, NULL)
                                   == CP_FILE_UNREADABLE, label,
                               "NULL open path accepted");
        failures += check_bool(cp_platform_file_open(&file, root, "")
                                   == CP_FILE_UNREADABLE, label,
                               "empty open path accepted");
        failures += check_bool(cp_platform_file_open(&file, root, "\x01")
                                   == CP_FILE_UNREADABLE, label,
                               "control open path accepted");
        failures += check_bool(cp_platform_file_open(&file, root, missing)
                                   == CP_FILE_MISSING, label,
                               "missing open result differed");
        failures += check_bool(cp_platform_file_open(&file, root, under_data)
                                   == CP_FILE_MISSING, label,
                               "ENOTDIR open result differed");
        failures += check_bool(cp_platform_file_open(&file, root, sub)
                                   == CP_FILE_UNREADABLE, label,
                               "directory open accepted");
        failures += check_bool(cp_platform_file_open(&file, root, pipe_path)
                                   == CP_FILE_UNREADABLE, label,
                               "fifo open accepted");
        failures += check_bool(cp_platform_file_open(&file, root, link_out)
                                   == CP_FILE_UNREADABLE, label,
                               "escaping link open accepted");
        failures += check_bool(cp_platform_file_open(&file, root, link_in)
                                   == CP_FILE_OK
                                   && cp_platform_file_close(&file), label,
                               "internal link open failed");
        failures += check_bool(cp_platform_file_open(&file, NULL, data)
                                   == CP_FILE_OK
                                   && cp_platform_file_close(&file), label,
                               "unconfined open failed");
        failures += check_bool(cp_platform_file_open(&file, "", data)
                                   == CP_FILE_OK
                                   && cp_platform_file_close(&file), label,
                               "empty-root open failed");
        if (failures == 0
            && cp_platform_file_open(&file, root, data) != CP_FILE_OK) {
            failures = fail_text(label, "data open failed");
        }
        if (failures == 0) {
            got = 7U;
            failures += check_bool(cp_platform_file_read(NULL, buf, sizeof buf,
                                                         &got)
                                       == CP_FILE_UNREADABLE && got == 0U,
                                   label, "NULL file read accepted");
            failures += check_bool(cp_platform_file_read(&file, NULL,
                                                         sizeof buf, &got)
                                       == CP_FILE_UNREADABLE, label,
                                   "NULL read buffer accepted");
            failures += check_bool(cp_platform_file_read(&file, buf, 0U, &got)
                                       == CP_FILE_UNREADABLE, label,
                                   "zero read cap accepted");
            failures += check_bool(cp_platform_file_read(&file, buf,
                                                         sizeof buf, NULL)
                                       == CP_FILE_UNREADABLE, label,
                                   "NULL read count accepted");
            failures += check_bool(cp_platform_file_read(&file, buf, 2U, &got)
                                       == CP_FILE_OK && got == 2U
                                       && buf[0] == 'a' && buf[1] == 'b',
                                   label, "partial read differed");
            buf[0] = '\0';
            failures += check_bool(cp_platform_file_read(&file, buf,
                                                         sizeof buf, &got)
                                       == CP_FILE_OK && got == 1U
                                       && buf[0] == 'c',
                                   label, "second read differed");
            failures += check_bool(cp_platform_file_read(&file, buf,
                                                         sizeof buf, &got)
                                       == CP_FILE_OK && got == 0U, label,
                                   "EOF read differed");
            failures += check_bool(cp_platform_file_close(&file), label,
                                   "data close failed");
            failures += check_bool(!cp_platform_file_close(&file), label,
                                   "double close accepted");
            failures += check_bool(cp_platform_file_read(&file, buf,
                                                         sizeof buf, &got)
                                       == CP_FILE_UNREADABLE, label,
                                   "closed file read accepted");
            failures += check_bool(!cp_platform_file_close(NULL), label,
                                   "NULL close accepted");
            failures += check_bool(cp_platform_file_read(&closed, buf,
                                                         sizeof buf, &got)
                                       == CP_FILE_UNREADABLE, label,
                                   "unopened file read accepted");
            failures += check_bool(!cp_platform_file_close(&closed), label,
                                   "unopened close accepted");
            failures += check_bool(cp_platform_file_write(&closed, "x", 1U)
                                       == CP_FILE_UNREADABLE, label,
                                   "unopened write accepted");
        }
        if (failures == 0
            && cp_platform_file_open(&file, root, empty) != CP_FILE_OK) {
            failures = fail_text(label, "empty open failed");
        }
        if (failures == 0) {
            failures += check_bool(cp_platform_file_read(&file, buf,
                                                         sizeof buf, &got)
                                       == CP_FILE_OK && got == 0U, label,
                                   "empty file read differed");
            failures += check_bool(cp_platform_file_close(&file), label,
                                   "empty file close failed");
        }
        failures += check_bool(cp_platform_file_create(NULL, root, created)
                                   == CP_FILE_UNREADABLE, label,
                               "NULL create handle accepted");
        failures += check_bool(cp_platform_file_create(&file, root, NULL)
                                   == CP_FILE_UNREADABLE, label,
                               "NULL create path accepted");
        failures += check_bool(cp_platform_file_create(&file, root, "")
                                   == CP_FILE_UNREADABLE, label,
                               "empty create path accepted");
        failures += check_bool(cp_platform_file_create(&file, root, "\x01")
                                   == CP_FILE_UNREADABLE, label,
                               "control create path accepted");
        failures += check_bool(cp_platform_file_create(&file, root, "/")
                                   == CP_FILE_UNREADABLE, label,
                               "root create path accepted");
        failures += check_bool(cp_platform_file_create(&file, root, no_parent)
                                   == CP_FILE_UNREADABLE, label,
                               "missing-parent create accepted");
        failures += check_bool(cp_platform_file_create(&file, root, sub)
                                   == CP_FILE_UNREADABLE, label,
                               "directory create accepted");
        failures += check_bool(cp_platform_file_create(&file, root, link_out)
                                   == CP_FILE_UNREADABLE, label,
                               "escaping create accepted");
        failures += check_bool(cp_platform_file_create(&file, root, link_in)
                                   == CP_FILE_UNREADABLE, label,
                               "existing link create accepted");
        if (failures == 0
            && cp_platform_file_create(&file, root, created) != CP_FILE_OK) {
            failures = fail_text(label, "create failed");
        }
        if (failures == 0) {
            failures += check_bool(cp_platform_file_read(&file, buf,
                                                         sizeof buf, &got)
                                       == CP_FILE_UNREADABLE, label,
                                   "write-only read accepted");
            failures += check_bool(cp_platform_file_write(NULL, "x", 1U)
                                       == CP_FILE_UNREADABLE, label,
                                   "NULL write handle accepted");
            failures += check_bool(cp_platform_file_write(&file, NULL, 1U)
                                       == CP_FILE_UNREADABLE, label,
                                   "NULL write data accepted");
            failures += check_bool(cp_platform_file_write(&file, NULL, 0U)
                                       == CP_FILE_OK, label,
                                   "zero-length NULL write failed");
            failures += check_bool(cp_platform_file_write(&file, "abc", 3U)
                                       == CP_FILE_OK, label, "write failed");
            unsigned long long size = 0ULL;
            failures += check_bool(cp_platform_file_size_handle(&file, &size)
                                       && size == 3ULL, label,
                                   "handle size differed");
            failures += check_bool(cp_platform_file_close(&file), label,
                                   "created close failed");
            failures += check_bool(cp_platform_file_create(&file, root,
                                                           created)
                                       == CP_FILE_UNREADABLE, label,
                                   "existing create accepted");
        }
        if (failures == 0
            && cp_platform_file_open(&file, root, created) != CP_FILE_OK) {
            failures = fail_text(label, "created reopen failed");
        }
        if (failures == 0) {
            failures += check_bool(cp_platform_file_read(&file, buf,
                                                         sizeof buf, &got)
                                       == CP_FILE_OK && got == 3U
                                       && strcmp(buf, "abc") == 0, label,
                                   "created content differed");
            failures += check_bool(cp_platform_file_close(&file), label,
                                   "reopened close failed");
        }
        if (failures == 0
            && cp_platform_file_create(&file, NULL, unconfined_null)
                   != CP_FILE_OK) {
            failures = fail_text(label, "NULL-root create failed");
        }
        if (failures == 0) {
            failures += check_bool(cp_platform_file_write(&file, "free", 4U)
                                       == CP_FILE_OK
                                       && cp_platform_file_close(&file), label,
                                   "NULL-root write failed");
        }
        if (failures == 0
            && cp_platform_file_create(&file, "", unconfined_empty)
                   != CP_FILE_OK) {
            failures = fail_text(label, "empty-root create failed");
        }
        if (failures == 0) {
            failures += check_bool(cp_platform_file_write(&file, "free2", 5U)
                                       == CP_FILE_OK
                                       && cp_platform_file_close(&file), label,
                                   "empty-root write failed");
        }
    }
    if (failures == 0) {
        static char big_data[65537];
        (void)memset(big_data, 'z', sizeof big_data);
        CpPlatformFile file;
        char buf[4] = {0};
        size_t got = 0U;
        if (cp_platform_file_create(&file, root, big_path) != CP_FILE_OK) {
            failures = fail_text(label, "big create failed");
        }
        if (failures == 0) {
            failures += check_bool(cp_platform_file_write(&file, big_data,
                                                           sizeof big_data)
                                       == CP_FILE_OK, label,
                                   "large write failed");
            unsigned long long size = 0ULL;
            failures += check_bool(cp_platform_file_size_handle(&file, &size)
                                       && size == 65537ULL, label,
                                   "large write size differed");
            failures += check_bool(cp_platform_file_close(&file), label,
                                   "big close failed");
        }
        if (failures == 0
            && cp_platform_file_open(&file, root, big_path) != CP_FILE_OK) {
            failures = fail_text(label, "big open failed");
        }
        if (failures == 0) {
            failures += check_bool(cp_platform_file_read(&file, buf,
                                                         sizeof buf, &got)
                                       == CP_FILE_OK && got == 4U
                                       && memcmp(buf, "zzzz", 4U) == 0,
                                   label, "large write content differed");
            failures += check_bool(cp_platform_file_close(&file), label,
                                   "big read close failed");
        }
    }
    if (failures == 0) {
        unsigned long long size = 0ULL;
        CpDirIdentity id = {0U, 0U};
        CpPlatformFile file;
        failures += check_bool(!cp_platform_file_size(NULL, &size), label,
                               "NULL size path accepted");
        failures += check_bool(!cp_platform_file_size(data, NULL), label,
                               "NULL size output accepted");
        failures += check_bool(!cp_platform_file_size("", &size), label,
                               "empty size path accepted");
        failures += check_bool(!cp_platform_file_size("\x01", &size), label,
                               "control size path accepted");
        failures += check_bool(!cp_platform_file_size(missing, &size), label,
                               "missing size path accepted");
        failures += check_bool(!cp_platform_file_size(sub, &size), label,
                               "directory size accepted");
        failures += check_bool(!cp_platform_file_size(pipe_path, &size), label,
                               "fifo size accepted");
        failures += check_bool(cp_platform_file_size(data, &size) && size == 3ULL,
                               label, "file size differed");
        failures += check_bool(cp_platform_entry_kind(NULL) == CP_ENTRY_ERROR,
                               label, "NULL entry kind");
        failures += check_bool(cp_platform_entry_kind("") == CP_ENTRY_ERROR,
                               label, "empty entry kind");
        failures += check_bool(cp_platform_entry_kind("\x01") == CP_ENTRY_ERROR,
                               label, "control entry kind");
        failures += check_bool(cp_platform_entry_kind(missing) == CP_ENTRY_NONE,
                               label, "missing entry kind");
        failures += check_bool(cp_platform_entry_kind(under_data) == CP_ENTRY_NONE,
                               label, "ENOTDIR entry kind");
        failures += check_bool(cp_platform_entry_kind(data) == CP_ENTRY_FILE,
                               label, "file entry kind");
        failures += check_bool(cp_platform_entry_kind(sub) == CP_ENTRY_DIR,
                               label, "dir entry kind");
        failures += check_bool(cp_platform_entry_kind(link_in) == CP_ENTRY_LINK,
                               label, "link entry kind");
        failures += check_bool(cp_platform_entry_kind(pipe_path) == CP_ENTRY_OTHER,
                               label, "fifo entry kind");
        failures += check_bool(cp_platform_entry_kind(loop_child) == CP_ENTRY_ERROR,
                               label, "loop entry kind");
        failures += check_bool(cp_platform_mkdir(NULL) == CP_DIR_ERROR, label,
                               "NULL mkdir accepted");
        failures += check_bool(cp_platform_mkdir("") == CP_DIR_ERROR, label,
                               "empty mkdir accepted");
        failures += check_bool(cp_platform_mkdir("\x01") == CP_DIR_ERROR, label,
                               "control mkdir accepted");
        failures += check_bool(cp_platform_mkdir(newdir) == CP_DIR_OK, label,
                               "new mkdir failed");
        failures += check_bool(cp_platform_mkdir(newdir) == CP_DIR_EXISTS,
                               label, "existing mkdir differed");
        failures += check_bool(cp_platform_mkdir(no_parent) == CP_DIR_ERROR,
                               label, "missing-parent mkdir differed");
        failures += check_bool(!cp_platform_dir_identity(NULL, &id), label,
                               "NULL identity path accepted");
        failures += check_bool(!cp_platform_dir_identity(sub, NULL), label,
                               "NULL identity output accepted");
        failures += check_bool(!cp_platform_dir_identity("", &id), label,
                               "empty identity path accepted");
        failures += check_bool(!cp_platform_dir_identity("\x01", &id), label,
                               "control identity path accepted");
        failures += check_bool(!cp_platform_dir_identity(missing, &id), label,
                               "missing identity accepted");
        failures += check_bool(!cp_platform_dir_identity(data, &id), label,
                               "file identity accepted");
        failures += check_bool(cp_platform_dir_identity(sub, &id), label,
                               "directory identity failed");
        failures += check_bool(!cp_platform_file_size_handle(NULL, &size),
                               label, "NULL handle size accepted");
        if (cp_platform_file_open(&file, root, data) != CP_FILE_OK) {
            failures += fail_text(label, "size handle open failed");
        } else {
            unsigned long long handle_size = 0ULL;
            failures += check_bool(cp_platform_file_size_handle(&file,
                                                                 &handle_size)
                                       && handle_size == 3ULL, label,
                                   "opened handle size differed");
            failures += check_bool(!cp_platform_file_size_handle(&file, NULL),
                                   label, "NULL handle size output accepted");
            failures += check_bool(cp_platform_file_close(&file), label,
                                   "size handle close failed");
        }
        if (failures == 0 && write_test_file(del_file, "del", label) != 0) {
            failures = fail_text(label, "delete file setup failed");
        }
        if (failures == 0) {
            failures += check_bool(!cp_platform_remove_link(NULL), label,
                                   "NULL remove link accepted");
            failures += check_bool(!cp_platform_remove_link(""), label,
                                   "empty remove link accepted");
            failures += check_bool(!cp_platform_remove_link("\x01"), label,
                                   "control remove link accepted");
            failures += check_bool(cp_platform_remove_link(missing), label,
                                   "missing remove link failed");
            failures += check_bool(!cp_platform_remove_link(sub), label,
                                   "directory remove link accepted");
            failures += check_bool(!cp_platform_unlink(NULL), label,
                                   "NULL unlink accepted");
            failures += check_bool(!cp_platform_unlink(""), label,
                                   "empty unlink accepted");
            failures += check_bool(!cp_platform_unlink("\x01"), label,
                                   "control unlink accepted");
            failures += check_bool(cp_platform_unlink(missing), label,
                                   "missing unlink failed");
            failures += check_bool(!cp_platform_unlink(sub), label,
                                   "directory unlink accepted");
            failures += check_bool(!cp_platform_rmdir(NULL), label,
                                   "NULL rmdir accepted");
            failures += check_bool(!cp_platform_rmdir(""), label,
                                   "empty rmdir accepted");
            failures += check_bool(!cp_platform_rmdir("\x01"), label,
                                   "control rmdir accepted");
            failures += check_bool(cp_platform_rmdir(missing), label,
                                   "missing rmdir failed");
            failures += check_bool(!cp_platform_rmdir(data), label,
                                   "file rmdir accepted");
            failures += check_bool(cp_platform_remove_link(del_file), label,
                                   "delete remove link failed");
            failures += check_bool(cp_platform_entry_kind(del_file)
                                       == CP_ENTRY_NONE, label,
                                   "removed file remained");
            if (write_test_file(del_file, "del2", label) != 0
                || symlink("data.txt", del_link) != 0
                || mkdir(del_dir, S_IRWXU) != 0
                || write_test_file(nonempty_child, "child", label) != 0) {
                failures += fail_text(label, "delete fixture setup failed");
            }
            failures += check_bool(cp_platform_unlink(del_file), label,
                                   "unlink file failed");
            failures += check_bool(cp_platform_unlink(del_file), label,
                                   "second unlink failed");
            failures += check_bool(cp_platform_remove_link(del_link), label,
                                   "remove link file failed");
            failures += check_bool(cp_platform_entry_kind(del_link)
                                       == CP_ENTRY_NONE && file_text_is(data, "abc"),
                                   label, "remove link result differed");
            failures += check_bool(cp_platform_rmdir(del_dir), label,
                                   "empty rmdir failed");
            failures += check_bool(cp_platform_rmdir(del_dir), label,
                                   "second rmdir failed");
            failures += check_bool(!cp_platform_rmdir(nonempty), label,
                                   "nonempty rmdir accepted");
            failures += check_bool(cp_platform_entry_kind(nonempty)
                                       == CP_ENTRY_DIR, label,
                                   "nonempty dir disappeared");
            failures += check_bool(!cp_platform_rename(NULL, NULL), label,
                                   "NULL rename accepted");
            failures += check_bool(!cp_platform_rename(data, NULL), label,
                                   "NULL rename target accepted");
            failures += check_bool(!cp_platform_rename(NULL, data), label,
                                   "NULL rename source accepted");
            failures += check_bool(!cp_platform_rename("", data), label,
                                   "empty rename source accepted");
            failures += check_bool(!cp_platform_rename(data, ""), label,
                                   "empty rename target accepted");
            failures += check_bool(!cp_platform_rename("\x01", data), label,
                                   "control rename source accepted");
            failures += check_bool(!cp_platform_rename(data, "\x01"), label,
                                   "control rename target accepted");
            failures += check_bool(!cp_platform_rename(data, no_parent), label,
                                   "missing-parent rename accepted");
            failures += check_bool(!cp_platform_rename(missing, rename_target),
                                   label, "missing-source rename accepted");
            failures += check_bool(file_text_is(data, "abc"), label,
                                   "rename refusal changed source");
        }
        CpPlatformFile raw = {-1, NULL, false, {0}};
        raw.fd = open(sub, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (raw.fd < 0) {
            failures += fail_text(label, "directory handle open failed");
        } else {
            unsigned long long raw_size = 0ULL;
            failures += check_bool(!cp_platform_file_size_handle(&raw, &raw_size),
                                   label, "directory handle size accepted");
            if (close(raw.fd) != 0) {
                failures += fail_text(label, "directory handle close failed");
            }
        }
    }
    cleanup_quiet(loop_a, false);
    cleanup_quiet(loop_b, false);
    cleanup_quiet(link_out, false);
    cleanup_quiet(link_in, false);
    cleanup_quiet(pipe_path, false);
    cleanup_quiet(del_link, false);
    cleanup_quiet(big_path, false);
    cleanup_quiet(created, false);
    cleanup_quiet(unconfined_null, false);
    cleanup_quiet(unconfined_empty, false);
    cleanup_quiet(del_file, false);
    cleanup_quiet(nonempty_child, false);
    cleanup_quiet(empty, false);
    cleanup_quiet(data, false);
    cleanup_quiet(outside_file, false);
    cleanup_quiet(nonempty, true);
    cleanup_quiet(newdir, true);
    cleanup_quiet(del_dir, true);
    cleanup_quiet(sub, true);
    cleanup_quiet(outside, true);
    if (cleanup_result(root, true) != 0 && failures == 0) {
        failures = fail_text(label, "fixture cleanup failed");
    }
    return failures;
}

static int run_dir_ref_boundary_tests(void)
{
    const char *label = "platform directory handles";
    char root[CP_PATH_CAP] = {0};
    if (!cp_copy(root, sizeof root, "/tmp/copperline-dir-XXXXXX")
        || mkdtemp(root) == NULL || !canonicalize_fixture_root(root)) {
        cleanup_quiet(root, true);
        return fail_text(label, "fixture setup failed");
    }
    char child[CP_PATH_CAP] = {0};
    char target[CP_PATH_CAP] = {0};
    char inner[CP_PATH_CAP] = {0};
    char file[CP_PATH_CAP] = {0};
    char pipe_path[CP_PATH_CAP] = {0};
    char link_dir[CP_PATH_CAP] = {0};
    char link_file[CP_PATH_CAP] = {0};
    char dangle[CP_PATH_CAP] = {0};
    char droplink[CP_PATH_CAP] = {0};
    char missing[CP_PATH_CAP] = {0};
    char newdir[CP_PATH_CAP] = {0};
    char newat[CP_PATH_CAP] = {0};
    char unlinkme[CP_PATH_CAP] = {0};
    char bad_names[CP_NAME_CAP + 1];
    (void)memset(bad_names, 'n', CP_NAME_CAP);
    bad_names[CP_NAME_CAP] = '\0';
    const char *const invalid_names[] = {
        NULL, "", "/", ".", "..", "a/b", "\x01"
    };
    int failures = 0;
    if (!join_to(child, root, "child")
        || !join_to(target, root, "target")
        || !join_to(inner, child, "inner.txt")
        || !join_to(file, root, "file.txt")
        || !join_to(pipe_path, root, "pipe")
        || !join_to(link_dir, root, "link-dir")
        || !join_to(link_file, root, "link-file")
        || !join_to(dangle, root, "dangle")
        || !join_to(droplink, root, "droplink")
        || !join_to(missing, root, "missing")
        || !join_to(newdir, root, "newdir")
        || !join_to(newat, root, "newat.txt")
        || !join_to(unlinkme, root, "unlinkme.txt")) {
        failures = fail_text(label, "fixture paths failed");
    }
    if (failures == 0) {
        if (mkdir(child, S_IRWXU) != 0 || mkdir(target, S_IRWXU) != 0
            || write_test_file(inner, "in", label) != 0
            || write_test_file(file, "text", label) != 0
            || mkfifo(pipe_path, S_IRUSR | S_IWUSR) != 0
            || symlink("child", link_dir) != 0
            || symlink("file.txt", link_file) != 0
            || symlink("absent", dangle) != 0
            || symlink("file.txt", droplink) != 0) {
            failures = fail_text(label, "fixture setup failed");
        }
    }
    CpDirRef parent;
    CpDirRef closed;
    CpDirIdentity root_id = {0U, 0U};
    cp_platform_dir_init(&parent);
    cp_platform_dir_init(&closed);
    if (failures == 0 && !cp_platform_dir_open(&parent, root)) {
        failures = fail_text(label, "parent open failed");
    }
    if (failures == 0) {
        cp_platform_dir_init(NULL);
        failures += check_bool(!cp_platform_dir_close(NULL), label,
                               "NULL dir close accepted");
        failures += check_bool(cp_platform_dir_close(&closed), label,
                               "closed dir close failed");
        failures += check_bool(cp_platform_dir_close(&closed), label,
                               "double closed dir close failed");
        CpDirRef opened;
        cp_platform_dir_init(&opened);
        failures += check_bool(!cp_platform_dir_open(NULL, root), label,
                               "NULL dir open accepted");
        failures += check_bool(!cp_platform_dir_open(&opened, NULL), label,
                               "NULL dir path accepted");
        failures += check_bool(!cp_platform_dir_open(&opened, ""), label,
                               "empty dir path accepted");
        failures += check_bool(!cp_platform_dir_open(&opened, "\x01"), label,
                               "control dir path accepted");
        failures += check_bool(!cp_platform_dir_open(&opened, missing), label,
                               "missing dir path accepted");
        failures += check_bool(!cp_platform_dir_open(&opened, file), label,
                               "file dir path accepted");
        failures += check_bool(!cp_platform_dir_open(&opened, pipe_path), label,
                               "fifo dir path accepted");
        failures += check_bool(!cp_platform_dir_open(&opened, link_dir), label,
                               "link dir path accepted");
        failures += check_bool(cp_platform_dir_open(&opened, child)
                                   && cp_platform_dir_close(&opened),
                               label, "child dir open failed");
    }
    if (failures == 0) {
        CpDirRef dup;
        cp_platform_dir_init(&dup);
        if (!cp_platform_dir_open(&dup, root)) {
            failures = fail_text(label, "stale handle open failed");
        } else {
            CpDirRef stale = dup;
            if (!cp_platform_dir_close(&dup)) {
                failures = fail_text(label, "stale source close failed");
            }
            failures += check_bool(cp_platform_dir_make_at(&stale, "stale")
                                       == CP_DIR_ERROR, label,
                                   "stale mkdir accepted");
            failures += check_bool(cp_platform_entry_kind_at(&stale, "file.txt")
                                       == CP_ENTRY_ERROR, label,
                                   "stale entry kind differed");
            char names[4][CP_NAME_CAP];
            size_t count = 0U;
            failures += check_bool(cp_platform_list_names_at(&stale, names, 4U,
                                                              &count)
                                       == CP_SCAN_ERROR, label,
                                   "stale list accepted");
            CpPlatformFile stale_file;
            failures += check_bool(cp_platform_file_open_at(&stale_file,
                                                             &stale, "file.txt")
                                       == CP_FILE_UNREADABLE, label,
                                   "stale open accepted");
            failures += check_bool(cp_platform_file_create_at(&stale_file,
                                                               &stale, "x")
                                       == CP_FILE_UNREADABLE, label,
                                   "stale create accepted");
            failures += check_bool(!cp_platform_unlink_at(&stale, "file.txt"),
                                   label, "stale unlink accepted");
            failures += check_bool(!cp_platform_dir_identity_ref(&stale,
                                                                  &root_id),
                                   label, "stale identity accepted");
            failures += check_bool(!cp_platform_dir_matches_at(&stale, "child",
                                                                &root_id),
                                   label, "stale match accepted");
            stale.fd = -1;
        }
    }
    if (failures == 0) {
        CpDirRef opened;
        cp_platform_dir_init(&opened);
        failures += check_bool(!cp_platform_dir_open_at(NULL, "child", &opened),
                               label, "NULL open_at parent accepted");
        failures += check_bool(!cp_platform_dir_open_at(&closed, "child",
                                                         &opened),
                               label, "closed open_at parent accepted");
        failures += check_bool(!cp_platform_dir_open_at(&parent, "child", NULL),
                               label, "NULL open_at child accepted");
        for (size_t i = 0U; i < sizeof invalid_names / sizeof invalid_names[0]; ++i) {
            failures += check_bool(!cp_platform_dir_open_at(&parent,
                                                             invalid_names[i],
                                                             &opened),
                                   label, "invalid open_at name accepted");
        }
        failures += check_bool(!cp_platform_dir_open_at(&parent, bad_names,
                                                         &opened),
                               label, "long open_at name accepted");
        failures += check_bool(!cp_platform_dir_open_at(&parent, "missing",
                                                         &opened),
                               label, "missing open_at name accepted");
        failures += check_bool(!cp_platform_dir_open_at(&parent, "file.txt",
                                                         &opened),
                               label, "file open_at accepted");
        failures += check_bool(!cp_platform_dir_open_at(&parent, "pipe",
                                                         &opened),
                               label, "fifo open_at accepted");
        failures += check_bool(!cp_platform_dir_open_at(&parent, "link-dir",
                                                         &opened),
                               label, "link open_at accepted");
        failures += check_bool(!cp_platform_dir_open_at(&parent, "dangle",
                                                         &opened),
                               label, "dangling link open_at accepted");
        failures += check_bool(cp_platform_dir_open_at(&parent, "child",
                                                        &opened)
                                   && cp_platform_dir_close(&opened),
                               label, "child open_at failed");
    }
    if (failures == 0) {
        failures += check_bool(cp_platform_dir_make_at(NULL, "x")
                                   == CP_DIR_ERROR, label,
                               "NULL mkdir_at parent accepted");
        failures += check_bool(cp_platform_dir_make_at(&closed, "x")
                                   == CP_DIR_ERROR, label,
                               "closed mkdir_at parent accepted");
        for (size_t i = 0U; i < sizeof invalid_names / sizeof invalid_names[0]; ++i) {
            failures += check_bool(cp_platform_dir_make_at(&parent,
                                                            invalid_names[i])
                                       == CP_DIR_ERROR, label,
                                   "invalid mkdir_at name accepted");
        }
        failures += check_bool(cp_platform_dir_make_at(&parent, bad_names)
                                   == CP_DIR_ERROR, label,
                               "long mkdir_at name accepted");
        failures += check_bool(cp_platform_dir_make_at(&parent, "child")
                                   == CP_DIR_EXISTS, label,
                               "existing dir mkdir_at differed");
        failures += check_bool(cp_platform_dir_make_at(&parent, "file.txt")
                                   == CP_DIR_EXISTS, label,
                               "existing file mkdir_at differed");
        failures += check_bool(cp_platform_dir_make_at(&parent, "newdir")
                                   == CP_DIR_OK, label,
                               "new mkdir_at failed");
        failures += check_bool(cp_platform_dir_make_at(&parent, "newdir")
                                   == CP_DIR_EXISTS, label,
                               "second mkdir_at differed");
    }
    if (failures == 0) {
        failures += check_bool(cp_platform_entry_kind_at(NULL, "child")
                                   == CP_ENTRY_ERROR, label,
                               "NULL entry_kind_at parent accepted");
        failures += check_bool(cp_platform_entry_kind_at(&closed, "child")
                                   == CP_ENTRY_ERROR, label,
                               "closed entry_kind_at parent accepted");
        for (size_t i = 0U; i < sizeof invalid_names / sizeof invalid_names[0]; ++i) {
            failures += check_bool(cp_platform_entry_kind_at(&parent,
                                                              invalid_names[i])
                                       == CP_ENTRY_ERROR, label,
                                   "invalid entry_kind_at name accepted");
        }
        failures += check_bool(cp_platform_entry_kind_at(&parent, bad_names)
                                   == CP_ENTRY_ERROR, label,
                               "long entry_kind_at name accepted");
        failures += check_bool(cp_platform_entry_kind_at(&parent, "missing")
                                   == CP_ENTRY_NONE, label,
                               "missing entry_kind_at differed");
        failures += check_bool(cp_platform_entry_kind_at(&parent, "file.txt")
                                   == CP_ENTRY_FILE, label,
                               "file entry_kind_at differed");
        failures += check_bool(cp_platform_entry_kind_at(&parent, "child")
                                   == CP_ENTRY_DIR, label,
                               "dir entry_kind_at differed");
        failures += check_bool(cp_platform_entry_kind_at(&parent, "link-file")
                                   == CP_ENTRY_LINK, label,
                               "link entry_kind_at differed");
        failures += check_bool(cp_platform_entry_kind_at(&parent, "pipe")
                                   == CP_ENTRY_OTHER, label,
                               "fifo entry_kind_at differed");
        failures += check_bool(cp_platform_entry_kind_at(&parent, "dangle")
                                   == CP_ENTRY_LINK, label,
                               "dangling link entry_kind_at differed");
    }
    if (failures == 0) {
        char names[16][CP_NAME_CAP];
        size_t count = 0U;
        failures += check_bool(cp_platform_list_names_at(NULL, names, 16U,
                                                          &count)
                                   == CP_SCAN_ERROR, label,
                               "NULL list_at parent accepted");
        failures += check_bool(cp_platform_list_names_at(&closed, names, 16U,
                                                          &count)
                                   == CP_SCAN_ERROR, label,
                               "closed list_at parent accepted");
        failures += check_bool(cp_platform_list_names_at(&parent, NULL, 16U,
                                                          &count)
                                   == CP_SCAN_ERROR, label,
                               "NULL list_at buffer accepted");
        failures += check_bool(cp_platform_list_names_at(&parent, names, 0U,
                                                          &count)
                                   == CP_SCAN_ERROR, label,
                               "zero list_at capacity accepted");
        failures += check_bool(cp_platform_list_names_at(&parent, names, 16U,
                                                          NULL)
                                   == CP_SCAN_OK, label,
                               "list_at without count failed");
        CpScanStatus status = cp_platform_list_names_at(&parent, names, 16U,
                                                        &count);
        failures += check_bool(status == CP_SCAN_OK && count >= 7U
                                   && count <= 16U, label,
                               "list_at valid result differed");
        bool sorted = true;
        for (size_t i = 1U; i < count && sorted; ++i) {
            if (cp_string_compare(names[i - 1U], names[i]) > 0) {
                sorted = false;
            }
        }
        failures += check_bool(sorted, label, "list_at names unsorted");
        failures += check_bool(cp_platform_list_names_at(&parent, names, 1U,
                                                          &count)
                                   == CP_SCAN_TRUNCATED, label,
                               "list_at truncation differed");
    }
    if (failures == 0) {
        CpPlatformFile file_handle = {-1, NULL, false, {0}};
        char buf[8] = {0};
        size_t got = 0U;
        failures += check_bool(cp_platform_file_open_at(NULL, &parent, "file.txt")
                                   == CP_FILE_UNREADABLE, label,
                               "NULL open_at file accepted");
        failures += check_bool(cp_platform_file_open_at(&file_handle, NULL,
                                                         "file.txt")
                                   == CP_FILE_UNREADABLE, label,
                               "NULL open_at parent accepted");
        failures += check_bool(cp_platform_file_open_at(&file_handle, &closed,
                                                         "file.txt")
                                   == CP_FILE_UNREADABLE, label,
                               "closed open_at parent accepted");
        for (size_t i = 0U; i < sizeof invalid_names / sizeof invalid_names[0]; ++i) {
            failures += check_bool(cp_platform_file_open_at(&file_handle,
                                                             &parent,
                                                             invalid_names[i])
                                       == CP_FILE_UNREADABLE, label,
                                   "invalid open_at file name accepted");
        }
        failures += check_bool(cp_platform_file_open_at(&file_handle, &parent,
                                                         bad_names)
                                   == CP_FILE_UNREADABLE, label,
                               "long open_at file name accepted");
        failures += check_bool(cp_platform_file_open_at(&file_handle, &parent,
                                                         "missing")
                                   == CP_FILE_MISSING, label,
                               "missing open_at result differed");
        failures += check_bool(cp_platform_file_open_at(&file_handle, &parent,
                                                         "child")
                                   == CP_FILE_UNREADABLE, label,
                               "directory open_at accepted");
        failures += check_bool(cp_platform_file_open_at(&file_handle, &parent,
                                                         "pipe")
                                   == CP_FILE_UNREADABLE, label,
                               "fifo open_at accepted");
        failures += check_bool(cp_platform_file_open_at(&file_handle, &parent,
                                                         "link-file")
                                   == CP_FILE_UNREADABLE, label,
                               "link open_at accepted");
        failures += check_bool(cp_platform_file_open_at(&file_handle, &parent,
                                                         "dangle")
                                   != CP_FILE_OK, label,
                               "dangling link open_at accepted");
        if (cp_platform_file_open_at(&file_handle, &parent, "file.txt")
            != CP_FILE_OK) {
            failures += fail_text(label, "file open_at failed");
        } else {
            failures += check_bool(strcmp(file_handle.name, "file.txt") == 0,
                                   label, "open_at file name differed");
            failures += check_bool(cp_platform_file_read(&file_handle, buf,
                                                         sizeof buf, &got)
                                       == CP_FILE_OK && got == 4U
                                       && strcmp(buf, "text") == 0, label,
                                   "open_at read differed");
            failures += check_bool(cp_platform_file_close(&file_handle), label,
                                   "open_at close failed");
        }
    }
    if (failures == 0) {
        CpPlatformFile file_handle = {-1, NULL, false, {0}};
        failures += check_bool(cp_platform_file_create_at(NULL, &parent,
                                                           "x")
                                   == CP_FILE_UNREADABLE, label,
                               "NULL create_at file accepted");
        failures += check_bool(cp_platform_file_create_at(&file_handle, NULL,
                                                           "x")
                                   == CP_FILE_UNREADABLE, label,
                               "NULL create_at parent accepted");
        failures += check_bool(cp_platform_file_create_at(&file_handle, &closed,
                                                           "x")
                                   == CP_FILE_UNREADABLE, label,
                               "closed create_at parent accepted");
        for (size_t i = 0U; i < sizeof invalid_names / sizeof invalid_names[0]; ++i) {
            failures += check_bool(cp_platform_file_create_at(&file_handle,
                                                               &parent,
                                                               invalid_names[i])
                                       == CP_FILE_UNREADABLE, label,
                                   "invalid create_at name accepted");
        }
        failures += check_bool(cp_platform_file_create_at(&file_handle, &parent,
                                                           bad_names)
                                   == CP_FILE_UNREADABLE, label,
                               "long create_at name accepted");
        failures += check_bool(cp_platform_file_create_at(&file_handle, &parent,
                                                           "file.txt")
                                   == CP_FILE_UNREADABLE, label,
                               "existing create_at accepted");
        failures += check_bool(cp_platform_file_create_at(&file_handle, &parent,
                                                           "child")
                                   == CP_FILE_UNREADABLE, label,
                               "directory create_at accepted");
        failures += check_bool(cp_platform_file_create_at(&file_handle, &parent,
                                                           "link-file")
                                   == CP_FILE_UNREADABLE, label,
                               "link create_at accepted");
        failures += check_bool(cp_platform_file_create_at(&file_handle, &parent,
                                                           "newat.txt")
                                   == CP_FILE_OK, label,
                               "new create_at failed");
        if (failures == 0) {
            unsigned long long size = 0ULL;
            failures += check_bool(strcmp(file_handle.name, "newat.txt") == 0,
                                   label, "create_at file name differed");
            failures += check_bool(cp_platform_file_write(&file_handle,
                                                           "at-n", 4U)
                                       == CP_FILE_OK, label,
                                   "create_at write failed");
            failures += check_bool(cp_platform_file_size_handle(&file_handle,
                                                                 &size)
                                       && size == 4ULL, label,
                                   "create_at handle size differed");
            failures += check_bool(cp_platform_file_close(&file_handle), label,
                                   "create_at close failed");
            failures += check_bool(file_text_is(newat, "at-n"), label,
                                   "create_at content differed");
            failures += check_bool(cp_platform_file_create_at(&file_handle,
                                                               &parent,
                                                               "newat.txt")
                                       == CP_FILE_UNREADABLE, label,
                                   "duplicate create_at accepted");
        }
    }
    if (failures == 0) {
        failures += check_bool(!cp_platform_unlink_at(NULL, "x"), label,
                               "NULL unlink_at parent accepted");
        failures += check_bool(!cp_platform_unlink_at(&closed, "x"), label,
                               "closed unlink_at parent accepted");
        for (size_t i = 0U; i < sizeof invalid_names / sizeof invalid_names[0]; ++i) {
            failures += check_bool(!cp_platform_unlink_at(&parent,
                                                           invalid_names[i]),
                                   label, "invalid unlink_at name accepted");
        }
        failures += check_bool(!cp_platform_unlink_at(&parent, bad_names), label,
                               "long unlink_at name accepted");
        failures += check_bool(cp_platform_unlink_at(&parent, "missing"), label,
                               "missing unlink_at failed");
        CpPlatformFile file_handle = {-1, NULL, false, {0}};
        if (cp_platform_file_create_at(&file_handle, &parent, "unlinkme.txt")
            == CP_FILE_OK && cp_platform_file_close(&file_handle)) {
            failures += check_bool(cp_platform_unlink_at(&parent, "unlinkme.txt"),
                                   label, "unlink_at file failed");
            failures += check_bool(cp_platform_entry_kind_at(&parent,
                                                              "unlinkme.txt")
                                       == CP_ENTRY_NONE, label,
                                   "unlink_at file remained");
            failures += check_bool(cp_platform_unlink_at(&parent, "unlinkme.txt"),
                                   label, "second unlink_at failed");
        } else {
            failures += fail_text(label, "unlink_at fixture create failed");
        }
        failures += check_bool(!cp_platform_unlink_at(&parent, "child"), label,
                               "directory unlink_at accepted");
        failures += check_bool(cp_platform_unlink_at(&parent, "droplink"), label,
                               "link unlink_at failed");
        failures += check_bool(cp_platform_entry_kind_at(&parent, "droplink")
                                   == CP_ENTRY_NONE, label,
                               "unlink_at link remained");
    }
    if (failures == 0) {
        CpDirRef child_handle;
        CpDirIdentity child_id = {0U, 0U};
        cp_platform_dir_init(&child_handle);
        failures += check_bool(!cp_platform_dir_identity_ref(NULL, &root_id),
                               label, "NULL identity_ref dir accepted");
        failures += check_bool(!cp_platform_dir_identity_ref(&closed,
                                                              &root_id),
                               label, "closed identity_ref accepted");
        failures += check_bool(!cp_platform_dir_identity_ref(&parent, NULL),
                               label, "NULL identity_ref output accepted");
        failures += check_bool(cp_platform_dir_identity_ref(&parent, &root_id),
                               label, "parent identity_ref failed");
        CpDirIdentity path_id = {0U, 0U};
        failures += check_bool(cp_platform_dir_identity(root, &path_id)
                                   && path_id.part1 == root_id.part1
                                   && path_id.part2 == root_id.part2, label,
                               "identity_ref differed from path identity");
        if (!cp_platform_dir_open(&child_handle, child)
            || !cp_platform_dir_identity_ref(&child_handle, &child_id)
            || !cp_platform_dir_close(&child_handle)) {
            failures += fail_text(label, "child identity setup failed");
        }
        failures += check_bool(!cp_platform_dir_matches_at(NULL, "child",
                                                           &child_id),
                               label, "NULL matches_at parent accepted");
        failures += check_bool(!cp_platform_dir_matches_at(&closed, "child",
                                                           &child_id),
                               label, "closed matches_at parent accepted");
        failures += check_bool(!cp_platform_dir_matches_at(&parent, "child",
                                                           NULL),
                               label, "NULL matches_at owned accepted");
        for (size_t i = 0U; i < sizeof invalid_names / sizeof invalid_names[0]; ++i) {
            failures += check_bool(!cp_platform_dir_matches_at(&parent,
                                                                invalid_names[i],
                                                                &child_id),
                                   label, "invalid matches_at name accepted");
        }
        failures += check_bool(!cp_platform_dir_matches_at(&parent, bad_names,
                                                            &child_id),
                               label, "long matches_at name accepted");
        failures += check_bool(!cp_platform_dir_matches_at(&parent, "missing",
                                                            &child_id),
                               label, "missing matches_at accepted");
        failures += check_bool(!cp_platform_dir_matches_at(&parent, "file.txt",
                                                            &child_id),
                               label, "file matches_at accepted");
        failures += check_bool(!cp_platform_dir_matches_at(&parent, "link-dir",
                                                            &child_id),
                               label, "link matches_at accepted");
        failures += check_bool(cp_platform_dir_matches_at(&parent, "child",
                                                           &child_id), label,
                               "child matches_at failed");
        CpDirIdentity wrong = child_id;
        wrong.part1 ^= 1ULL;
        failures += check_bool(!cp_platform_dir_matches_at(&parent, "child",
                                                            &wrong), label,
                               "wrong part1 match accepted");
        wrong = child_id;
        wrong.part2 ^= 1ULL;
        failures += check_bool(!cp_platform_dir_matches_at(&parent, "child",
                                                            &wrong), label,
                               "wrong part2 match accepted");
    }
    failures += check_bool(cp_platform_dir_close(&parent), label,
                           "parent close failed");
    failures += check_bool(cp_platform_dir_close(&parent), label,
                           "second parent close failed");
    cleanup_quiet(droplink, false);
    cleanup_quiet(dangle, false);
    cleanup_quiet(link_file, false);
    cleanup_quiet(link_dir, false);
    cleanup_quiet(pipe_path, false);
    cleanup_quiet(newat, false);
    cleanup_quiet(unlinkme, false);
    cleanup_quiet(inner, false);
    cleanup_quiet(file, false);
    cleanup_quiet(newdir, true);
    cleanup_quiet(target, true);
    cleanup_quiet(child, true);
    if (cleanup_result(root, true) != 0 && failures == 0) {
        failures = fail_text(label, "fixture cleanup failed");
    }
    return failures;
}

static int run_stage_boundary_tests(void)
{
    const char *label = "platform staging boundaries";
    char parent_path[CP_PATH_CAP] = {0};
    if (!cp_copy(parent_path, sizeof parent_path,
                 "/tmp/copperline-stage-bound-XXXXXX")
        || mkdtemp(parent_path) == NULL
        || !canonicalize_fixture_root(parent_path)) {
        cleanup_quiet(parent_path, true);
        return fail_text(label, "fixture setup failed");
    }
    char stage_path[CP_PATH_CAP] = {0};
    char stage2_path[CP_PATH_CAP] = {0};
    char inner2[CP_PATH_CAP] = {0};
    char stage3_path[CP_PATH_CAP] = {0};
    char inner3[CP_PATH_CAP] = {0};
    char hook_path[CP_PATH_CAP] = {0};
    char published[CP_PATH_CAP] = {0};
    char target_dir[CP_PATH_CAP] = {0};
    char notdir[CP_PATH_CAP] = {0};
    char dest_path[CP_PATH_CAP] = {0};
    char missing_parent[CP_PATH_CAP] = {0};
    char bad_names[CP_NAME_CAP + 1];
    (void)memset(bad_names, 'n', CP_NAME_CAP);
    bad_names[CP_NAME_CAP] = '\0';
    const char *const invalid_names[] = {
        NULL, "", "/", ".", "..", "a/b", "\x01"
    };
    int failures = 0;
    if (!join_to(stage_path, parent_path, "stage")
        || !join_to(stage2_path, parent_path, "stage2")
        || !join_to(inner2, stage2_path, "inner.txt")
        || !join_to(stage3_path, parent_path, "stage3")
        || !join_to(inner3, stage3_path, "inner.txt")
        || !join_to(hook_path, parent_path, "stage-hook")
        || !join_to(published, parent_path, "published")
        || !join_to(target_dir, parent_path, "target")
        || !join_to(notdir, parent_path, "notdir")
        || !join_to(dest_path, parent_path, "dest")
        || !join_to(missing_parent, parent_path, "no-dir/child")) {
        failures = fail_text(label, "fixture paths failed");
    }
    if (failures == 0) {
        if (mkdir(target_dir, S_IRWXU) != 0
            || write_test_file(notdir, "keep", label) != 0) {
            failures = fail_text(label, "fixture setup failed");
        }
    }
    CpDirRef parent;
    CpDirRef closed;
    CpDirIdentity owned = {0U, 0U};
    cp_platform_dir_init(&parent);
    cp_platform_dir_init(&closed);
    if (failures == 0 && !cp_platform_dir_open(&parent, parent_path)) {
        failures = fail_text(label, "parent open failed");
    }
    if (failures == 0) {
        CpDirRef root;
        cp_platform_dir_init(&root);
        failures += check_bool(cp_platform_stage_create(NULL, "st", stage_path,
                                                         &root, &owned)
                                   == CP_DIR_ERROR && root.fd == -1, label,
                               "NULL stage parent accepted");
        failures += check_bool(cp_platform_stage_create(&closed, "st",
                                                         stage_path, &root,
                                                         &owned)
                                   == CP_DIR_ERROR, label,
                               "closed stage parent accepted");
        for (size_t i = 0U; i < sizeof invalid_names / sizeof invalid_names[0]; ++i) {
            failures += check_bool(cp_platform_stage_create(&parent,
                                                             invalid_names[i],
                                                             stage_path, &root,
                                                             &owned)
                                       == CP_DIR_ERROR, label,
                                   "invalid stage name accepted");
        }
        failures += check_bool(cp_platform_stage_create(&parent, bad_names,
                                                         stage_path, &root,
                                                         &owned)
                                   == CP_DIR_ERROR, label,
                               "long stage name accepted");
        failures += check_bool(cp_platform_stage_create(&parent, "st", NULL,
                                                         &root, &owned)
                                   == CP_DIR_ERROR, label,
                               "NULL stage path accepted");
        failures += check_bool(cp_platform_stage_create(&parent, "st",
                                                         stage_path, NULL,
                                                         &owned)
                                   == CP_DIR_ERROR, label,
                               "NULL stage root accepted");
        failures += check_bool(cp_platform_stage_create(&parent, "st",
                                                         stage_path, &root,
                                                         NULL)
                                   == CP_DIR_ERROR, label,
                               "NULL stage owned accepted");
        failures += check_bool(cp_platform_path_kind(stage_path) == CP_FS_NONE,
                               label, "invalid stage created path");
    }
    CpDirRef stage;
    cp_platform_dir_init(&stage);
    if (failures == 0
        && cp_platform_stage_create(&parent, "stage", stage_path, &stage,
                                     &owned) != CP_DIR_OK) {
        failures = fail_text(label, "stage create failed");
    }
    if (failures == 0) {
        CpDirRef dup_root;
        CpDirIdentity dup_owned = {0U, 0U};
        cp_platform_dir_init(&dup_root);
        failures += check_bool(cp_platform_path_kind(stage_path) == CP_FS_DIR,
                               label, "stage path missing");
        failures += check_bool(cp_platform_dir_matches_at(&parent, "stage",
                                                           &owned), label,
                               "stage identity mismatch");
        failures += check_bool(cp_platform_stage_create(&parent, "stage",
                                                         stage_path, &dup_root,
                                                         &dup_owned)
                                   == CP_DIR_EXISTS && dup_root.fd == -1, label,
                               "duplicate stage create differed");
        failures += check_bool(!cp_platform_publish(NULL, "stage", &stage,
                                                     &owned, "dest"), label,
                               "NULL publish parent accepted");
        failures += check_bool(!cp_platform_publish(&closed, "stage", &stage,
                                                     &owned, "dest"), label,
                               "closed publish parent accepted");
        failures += check_bool(!cp_platform_publish(&parent, "stage", NULL,
                                                     &owned, "dest"), label,
                               "NULL publish root accepted");
        failures += check_bool(!cp_platform_publish(&parent, "stage", &closed,
                                                     &owned, "dest"), label,
                               "closed publish root accepted");
        failures += check_bool(!cp_platform_publish(&parent, "stage", &stage,
                                                     NULL, "dest"), label,
                               "NULL publish owned accepted");
        for (size_t i = 0U; i < sizeof invalid_names / sizeof invalid_names[0]; ++i) {
            failures += check_bool(!cp_platform_publish(&parent,
                                                         invalid_names[i],
                                                         &stage, &owned, "dest"),
                                   label, "invalid publish stage name accepted");
            failures += check_bool(!cp_platform_publish(&parent, "stage",
                                                         &stage, &owned,
                                                         invalid_names[i]),
                                   label, "invalid publish dest name accepted");
        }
        failures += check_bool(!cp_platform_publish(&parent, "stage", &stage,
                                                     &owned, bad_names), label,
                               "long publish dest accepted");
        CpDirIdentity wrong = owned;
        wrong.part1 ^= 1ULL;
        failures += check_bool(!cp_platform_publish(&parent, "stage", &stage,
                                                     &wrong, "dest"), label,
                               "wrong part1 publish accepted");
        wrong = owned;
        wrong.part2 ^= 1ULL;
        failures += check_bool(!cp_platform_publish(&parent, "stage", &stage,
                                                     &wrong, "dest"), label,
                               "wrong part2 publish accepted");
        CpDirRef other_root;
        cp_platform_dir_init(&other_root);
        if (!cp_platform_dir_open(&other_root, target_dir)) {
            failures += fail_text(label, "other root open failed");
        } else {
            failures += check_bool(!cp_platform_publish(&parent, "stage",
                                                         &other_root, &owned,
                                                         "dest"), label,
                                   "wrong root publish accepted");
            failures += check_bool(cp_platform_dir_close(&other_root), label,
                                   "other root close failed");
        }
        failures += check_bool(!cp_platform_publish(&parent, "absent",
                                                     &stage, &owned, "dest"),
                               label, "missing stage publish accepted");
        if (write_test_file(dest_path, "keep", label) != 0) {
            failures += fail_text(label, "destination file setup failed");
        }
        failures += check_bool(!cp_platform_publish(&parent, "stage", &stage,
                                                     &owned, "dest"), label,
                               "existing destination publish accepted");
        failures += check_bool(file_text_is(dest_path, "keep"), label,
                               "existing destination changed");
        failures += check_bool(cp_platform_path_kind(stage_path) == CP_FS_DIR,
                               label, "rejected publish removed stage");
        failures += check_bool(cp_platform_publish(&parent, "stage", &stage,
                                                    &owned, "published"), label,
                               "publish failed");
        failures += check_bool(cp_platform_path_kind(stage_path) == CP_FS_NONE
                                   && cp_platform_path_kind(published)
                                          == CP_FS_DIR, label,
                               "publish result differed");
        failures += check_bool(cp_platform_dir_close(&stage), label,
                               "published root close failed");
    }
    CpDirRef stage2;
    CpDirIdentity owned2 = {0U, 0U};
    cp_platform_dir_init(&stage2);
    if (failures == 0
        && cp_platform_stage_create(&parent, "stage2", stage2_path, &stage2,
                                     &owned2) != CP_DIR_OK) {
        failures = fail_text(label, "second stage create failed");
    }
    if (failures == 0) {
        CpPlatformFile file_handle = {-1, NULL, false, {0}};
        if (cp_platform_file_create_at(&file_handle, &stage2, "inner.txt")
                != CP_FILE_OK
            || cp_platform_file_write(&file_handle, "in", 2U) != CP_FILE_OK
            || !cp_platform_file_close(&file_handle)) {
            failures += fail_text(label, "stage2 inner file failed");
        }
        failures += check_bool(!cp_platform_remove_owned_at(NULL, "stage2",
                                                             stage2_path, &stage2,
                                                             &owned2), label,
                               "NULL remove parent accepted");
        failures += check_bool(!cp_platform_remove_owned_at(&closed, "stage2",
                                                             stage2_path, &stage2,
                                                             &owned2), label,
                               "closed remove parent accepted");
        failures += check_bool(!cp_platform_remove_owned_at(&parent, "stage2",
                                                             NULL, &stage2,
                                                             &owned2), label,
                               "NULL remove path accepted");
        failures += check_bool(!cp_platform_remove_owned_at(&parent, "stage2",
                                                             stage2_path, NULL,
                                                             &owned2), label,
                               "NULL remove root accepted");
        failures += check_bool(!cp_platform_remove_owned_at(&parent, "stage2",
                                                             stage2_path, &closed,
                                                             &owned2), label,
                               "closed remove root accepted");
        failures += check_bool(!cp_platform_remove_owned_at(&parent, "stage2",
                                                             stage2_path, &stage2,
                                                             NULL), label,
                               "NULL remove owned accepted");
        failures += check_bool(!cp_platform_remove_owned_at(&parent, NULL,
                                                             stage2_path, &stage2,
                                                             &owned2), label,
                               "NULL remove name accepted");
        for (size_t i = 0U; i < sizeof invalid_names / sizeof invalid_names[0]; ++i) {
            failures += check_bool(!cp_platform_remove_owned_at(&parent,
                                                                 invalid_names[i],
                                                                 stage2_path,
                                                                 &stage2, &owned2),
                                   label, "invalid remove name accepted");
        }
        failures += check_bool(!cp_platform_remove_owned_at(&parent, bad_names,
                                                             stage2_path, &stage2,
                                                             &owned2), label,
                               "long remove name accepted");
        failures += check_bool(!cp_platform_remove_owned_at(&parent, "absent",
                                                             stage2_path, &stage2,
                                                             &owned2), label,
                               "missing remove name accepted");
        CpDirIdentity wrong = owned2;
        wrong.part1 ^= 1ULL;
        failures += check_bool(!cp_platform_remove_owned_at(&parent, "stage2",
                                                             stage2_path, &stage2,
                                                             &wrong), label,
                               "wrong part1 remove accepted");
        wrong = owned2;
        wrong.part2 ^= 1ULL;
        failures += check_bool(!cp_platform_remove_owned_at(&parent, "stage2",
                                                             stage2_path, &stage2,
                                                             &wrong), label,
                               "wrong part2 remove accepted");
        failures += check_bool(file_text_is(inner2, "in"), label,
                               "rejected remove changed inner file");
        failures += check_bool(cp_platform_remove_owned_at(&parent, "stage2",
                                                            stage2_path, &stage2,
                                                            &owned2), label,
                               "stage2 remove failed");
        failures += check_bool(cp_platform_path_kind(stage2_path)
                                       == CP_FS_NONE
                                   && cp_platform_path_kind(inner2)
                                          == CP_FS_NONE, label,
                               "stage2 remove left paths");
        failures += check_bool(cp_platform_dir_close(&stage2), label,
                               "stage2 close failed");
    }
    if (failures == 0) {
        failures += check_bool(!cp_platform_remove_owned_tree(NULL, &owned),
                               label, "NULL tree root accepted");
        failures += check_bool(!cp_platform_remove_owned_tree("", &owned),
                               label, "empty tree root accepted");
        failures += check_bool(!cp_platform_remove_owned_tree("\x01", &owned),
                               label, "control tree root accepted");
        failures += check_bool(!cp_platform_remove_owned_tree(stage_path, NULL),
                               label, "NULL tree owned accepted");
        failures += check_bool(!cp_platform_remove_owned_tree("/", &owned), label,
                               "filesystem root remove accepted");
        failures += check_bool(!cp_platform_remove_owned_tree("relative", &owned),
                               label, "relative tree root accepted");
        failures += check_bool(!cp_platform_remove_owned_tree(missing_parent,
                                                               &owned), label,
                               "missing parent tree root accepted");
        failures += check_bool(!cp_platform_remove_owned_tree(notdir, &owned),
                               label, "file tree root accepted");
        failures += check_bool(file_text_is(notdir, "keep"), label,
                               "file tree root changed");
        CpDirRef stage3;
        CpDirIdentity owned3 = {0U, 0U};
        cp_platform_dir_init(&stage3);
        if (cp_platform_stage_create(&parent, "stage3", stage3_path, &stage3,
                                     &owned3) != CP_DIR_OK) {
            failures += fail_text(label, "stage3 create failed");
        } else {
            CpPlatformFile file_handle = {-1, NULL, false, {0}};
            if (cp_platform_file_create_at(&file_handle, &stage3, "inner.txt")
                    != CP_FILE_OK
                || cp_platform_file_write(&file_handle, "three", 5U)
                       != CP_FILE_OK
                || !cp_platform_file_close(&file_handle)
                || !cp_platform_dir_close(&stage3)) {
                failures += fail_text(label, "stage3 inner setup failed");
            }
            CpDirIdentity wrong = owned3;
            wrong.part1 ^= 1ULL;
            failures += check_bool(!cp_platform_remove_owned_tree(stage3_path,
                                                                  &wrong),
                                   label, "wrong tree identity accepted");
            failures += check_bool(file_text_is(inner3, "three"), label,
                                   "wrong tree identity changed content");
            failures += check_bool(cp_platform_remove_owned_tree(stage3_path,
                                                                  &owned3),
                                   label, "owned tree remove failed");
            failures += check_bool(cp_platform_path_kind(stage3_path)
                                           == CP_FS_NONE
                                       && cp_platform_path_kind(inner3)
                                              == CP_FS_NONE, label,
                                   "owned tree remove left paths");
        }
    }
    if (failures == 0) {
        if (setenv("COPPERLINE_TEST_STAGE_IDENTITY_FAIL", "1", 1) != 0) { // NOLINT(concurrency-mt-unsafe)
            failures = fail_text(label, "identity hook env failed");
        } else {
            CpDirRef hook_root;
            CpDirIdentity hook_owned = {0U, 0U};
            cp_platform_dir_init(&hook_root);
            failures += check_bool(cp_platform_stage_create(&parent,
                                                             "stage-hook",
                                                             hook_path,
                                                             &hook_root,
                                                             &hook_owned)
                                       == CP_DIR_UNCERTAIN
                                       && hook_root.fd == -1, label,
                                   "identity failure hook differed");
            failures += check_bool(cp_platform_path_kind(hook_path)
                                       == CP_FS_DIR, label,
                                   "identity failure removed created path");
            (void)unsetenv("COPPERLINE_TEST_STAGE_IDENTITY_FAIL");
        }
    }
    failures += check_bool(cp_platform_dir_close(&parent), label,
                           "parent close failed");
    cleanup_quiet(dest_path, false);
    cleanup_quiet(notdir, false);
    cleanup_quiet(inner2, false);
    cleanup_quiet(inner3, false);
    cleanup_quiet(stage2_path, true);
    cleanup_quiet(stage3_path, true);
    cleanup_quiet(stage_path, true);
    cleanup_quiet(hook_path, true);
    cleanup_quiet(published, true);
    cleanup_quiet(target_dir, true);
    if (cleanup_result(parent_path, true) != 0 && failures == 0) {
        failures = fail_text(label, "fixture cleanup failed");
    }
    return failures;
}

/* Replace a standard stream with one end of a pipe. */
typedef struct {
    int saved;
    int other;
} StreamSwap;

static bool stream_swap(StreamSwap *swap, int target)
{
    int ends[2] = {-1, -1};
    swap->saved = dup(target);
    if (pipe(ends) != 0) {
        return false;
    }
    int own = target == STDIN_FILENO ? ends[0] : ends[1];
    swap->other = target == STDIN_FILENO ? ends[1] : ends[0];
    return (bool)(swap->saved >= 0 && dup2(own, target) == target
                  && close(own) == 0);
}

static bool stream_restore(const StreamSwap *swap, int target)
{
    return (bool)(dup2(swap->saved, target) == target
                  && close(swap->saved) == 0);
}

static int run_stdin_stream_test(void)
{
    const char *label = "stdin stream";
    char buffer[16] = {0};
    size_t got = 9U;
    StreamSwap swap = {-1, -1};
    int failures = check_bool(stream_swap(&swap, STDIN_FILENO), label, "pipe");
    failures += check_bool(cp_platform_stdin_open(), label, "open");
    failures += check_bool(cp_platform_stdin_read(buffer, sizeof buffer, false,
        &got) == CP_STREAM_EMPTY && got == 0U, label, "empty without wait");
    failures += check_bool(write(swap.other, "a\r\nb", 4U) == 4, label, "write");
    cp_test_set_eintr(3U);
    failures += check_bool(cp_platform_stdin_read(buffer, sizeof buffer, true,
        &got) == CP_STREAM_DATA && got == 4U
        && memcmp(buffer, "a\r\nb", 4U) == 0, label, "bytes after EINTR");
    failures += check_bool(write(swap.other, "xyz", 3U) == 3, label, "write");
    failures += check_bool(cp_platform_stdin_read(buffer, 2U, false, &got)
        == CP_STREAM_DATA && got == 2U, label, "capacity");
    failures += check_bool(close(swap.other) == 0, label, "close");
    failures += check_bool(cp_platform_stdin_read(buffer, sizeof buffer, false,
        &got) == CP_STREAM_DATA && got == 1U, label, "rest after close");
    failures += check_bool(cp_platform_stdin_read(buffer, sizeof buffer, false,
        &got) == CP_STREAM_END && got == 0U, label, "end");
    failures += check_bool(close(STDIN_FILENO) == 0
        && !cp_platform_stdin_open()
        && cp_platform_stdin_read(buffer, sizeof buffer, false, &got)
        == CP_STREAM_ERROR, label, "closed descriptor");
    failures += check_bool(cp_platform_stdin_read(NULL, 1U, false, &got)
        == CP_STREAM_ERROR, label, "no buffer");
    failures += check_bool(stream_restore(&swap, STDIN_FILENO), label, "restore");
    return failures;
}

/* Read len bytes and compare them. The alarm ends a reader that waits for data
 * that does not come. */
static bool read_exactly(int fd, const char *expected, size_t len)
{
    char part[1024];
    size_t used = 0U;
    (void)alarm(30U);
    while (used < len) {
        size_t want = len - used < sizeof part ? len - used : sizeof part;
        ssize_t got = read(fd, part, want);
        if (got <= 0 || memcmp(part, expected + used, (size_t)got) != 0) {
            return false;
        }
        used += (size_t)got;
    }
    return true;
}

static int run_stdout_stream_test(void)
{
    const char *label = "stdout stream";
    static char data[20000]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    for (size_t i = 0U; i < sizeof data; ++i) {
        data[i] = (char)('a' + (int)(i % 26U));
    }
    StreamSwap swap = {-1, -1};
    int swapped = check_bool(stream_swap(&swap, STDOUT_FILENO), label, "pipe");
    /* A pipe can hold less than the data, for example 16384 bytes on macOS, so
     * another process reads while this one writes. */
    pid_t reader = fork();
    if (reader == 0) {
        _exit(read_exactly(swap.other, data, sizeof data) ? 0 : 1);
    }
    cp_test_set_short_writes(7U);
    cp_test_set_write_eintr(3U);
    bool wrote = (bool)(reader > 0
                        && cp_platform_stdout_write(data, sizeof data));
    int status = -1;
    bool same = (bool)(reader > 0 && waitpid(reader, &status, 0) == reader
                       && WIFEXITED(status) && WEXITSTATUS(status) == 0);
    /* Fill the pipe and never read it. */
    int flags = fcntl(STDOUT_FILENO, F_GETFL);
    bool nonblocking = (bool)(fcntl(STDOUT_FILENO, F_SETFL, flags | O_NONBLOCK)
                              == 0);
    bool filled = true;
    for (unsigned i = 0U; i < 1000U && filled; ++i) {
        filled = (bool)(write(STDOUT_FILENO, data, 4096U) > 0);
    }
    bool stalled = !cp_platform_stdout_write(data, 5000U);
    bool closed = (bool)(close(swap.other) == 0);
    bool gone = !cp_platform_stdout_write("x", 1U);
    bool shut = (bool)(close(STDOUT_FILENO) == 0
                       && !cp_platform_stdout_open()
                       && !cp_platform_stdout_write("x", 1U));
    int failures = swapped + check_bool(stream_restore(&swap, STDOUT_FILENO),
                                        label, "restore");
    failures += check_bool(wrote && same, label, "partial writes");
    failures += check_bool(nonblocking && !filled && stalled, label,
                           "a stalled reader ends the write");
    failures += check_bool(closed && gone, label, "no reader");
    failures += check_bool(shut, label, "closed descriptor");
    failures += check_bool(!cp_platform_stdout_write(NULL, 1U), label, "no data");
    failures += check_bool(cp_platform_stdout_open(), label, "open");
    return failures;
}

enum { SIGNAL_MARK = 9 };

/* The child writes its process ID, which is also the number of its group, to
 * the descriptor SIGNAL_MARK. Each process of the group holds that descriptor,
 * so the end of the pipe shows that no process is left. */
typedef struct {
    const char *label;
    const char *script;
    unsigned delay_ms;
    /* The number of group signals that reach only the leader, as if the other
     * processes were still in the fork call that made them. */
    unsigned missed;
} SignalCase;

#define FORK_LOOP "i=0; while [ $i -lt 40 ]; do sleep 30 & i=$((i+1)); done; wait"

/* One byte for each call. The test counts them. */
static void mark_cleanup(void *context)
{
    const int *fd = (const int *)context;
    if (write(*fd, "c", 1U) != 1) {
        _exit(4);
    }
}

static void signal_runner(const SignalCase *item, unsigned timeout_ms,
                          const char *root)
{
    const char *const argv[] = {"/bin/sh", "-c", item->script, NULL};
    char text[16] = {0};
    size_t length = 0U;
    int code = 0;
    int mark = SIGNAL_MARK;
    cp_test_miss_group_kills(item->missed);
    cp_platform_set_cleanup(mark_cleanup, &mark);
    CpSpawnResult result = cp_platform_spawn_capture(argv, timeout_ms, root,
        root, text, sizeof text, &length, &code);
    _exit(result == CP_SPAWN_OK ? 0 : result == CP_SPAWN_TIMEOUT ? 3 : 1);
}

static bool read_group(int fd, long *group)
{
    char byte = 0;
    *group = 0L;
    while (read(fd, &byte, 1U) == 1) {
        if (byte == '\n') {
            return *group > 1L;
        }
        if (byte < '0' || byte > '9' || *group > 99999999L) {
            return false;
        }
        *group = *group * 10L + (byte - '0');
    }
    return false;
}

/* Read to the end without poll, so that a defect of poll cannot look like a
 * process that is left. */
static bool pipe_ends(int fd, unsigned *cleanups)
{
    *cleanups = 0U;
    char part[64];
    int flags = fcntl(fd, F_GETFL);
    if (flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) != 0) {
        return false;
    }
    for (unsigned i = 0U; i < 2500U; ++i) {
        ssize_t got = read(fd, part, sizeof part);
        if (got == 0) {
            return true;
        }
        for (ssize_t k = 0; k < got; ++k) {
            *cleanups += part[k] == 'c' ? 1U : 0U;
        }
        if (got < 0) {
            cp_platform_sleep_ms(2U);
        }
    }
    return false;
}

/* Name each process that is left, so that the log of a hosted job is a proof. */
static void show_survivors(int fd, long group)
{
    char command[256];
    struct pollfd item = {fd, POLLIN, 0};
    int ready = poll(&item, 1U, 0);
    int alive = kill((pid_t)-group, 0);
    int reason = errno;
    if (fprintf(stderr, "group %ld: poll %d events %d, kill 0 gives %d errno %d\n"
                "PID PPID PGID STAT COMMAND\n", group, ready,
                (int)item.revents, alive, alive == 0 ? 0 : reason) < 0
        || snprintf(command, sizeof command,
            "ps -A -o pid= -o ppid= -o pgid= -o stat= -o command= "
            "| awk '$3 == %ld || /[s]leep 30/' >&2", group) <= 0) {
        return;
    }
    pid_t shell = fork();
    if (shell == 0) {
        (void)execl("/bin/sh", "sh", "-c", command, (char *)NULL);
        _exit(1);
    }
    int status = 0;
    if (shell < 0 || waitpid(shell, &status, 0) != shell) {
        return;
    }
    (void)kill((pid_t)-group, SIGKILL);
}

/* Run a child and send one signal, or none for number 0. expected is the
 * exit status of a runner that does not end by the signal. */
static int signal_case(const SignalCase *item, int number, bool ignored, // NOLINT(bugprone-easily-swappable-parameters)
                       int expected)
{
    const char *label = item->label;
    int ends[2] = {-1, -1};
    if (pipe(ends) != 0) {
        return fail_text(label, "pipe");
    }
    pid_t runner = fork();
    if (runner == 0) {
        const struct rlimit none = {0U, 0U};
        (void)close(ends[0]);
        bool ready = (bool)(setrlimit(RLIMIT_CORE, &none) == 0
                            && (number == 0
                                || signal(number, ignored ? SIG_IGN : SIG_DFL)
                                   != SIG_ERR)
                            && dup2(ends[1], SIGNAL_MARK) == SIGNAL_MARK
                            && (ends[1] == SIGNAL_MARK || close(ends[1]) == 0));
        if (ready) {
            signal_runner(item, expected == 3 ? 200U : 20000U, "/usr");
        }
        _exit(2);
    }
    long group = 0L;
    int status = 0;
    bool started = (bool)(close(ends[1]) == 0 && runner > 0
                          && read_group(ends[0], &group));
    if (item->delay_ms > 0U) {
        cp_platform_sleep_ms(item->delay_ms);
    }
    bool sent = (bool)(started && (number == 0 || kill(runner, number) == 0));
    bool waited = (bool)(runner > 0 && waitpid(runner, &status, 0) == runner);
    int failures = check_bool(started && sent && waited, label, "started");
    failures += check_bool(number == 0 || ignored
        ? (bool)(WIFEXITED(status) && WEXITSTATUS(status) == expected)
        : (bool)(WIFSIGNALED(status) && WTERMSIG(status) == number), label,
        "status of the process");
    unsigned cleanups = 0U;
    if (!pipe_ends(ends[0], &cleanups)) {
        failures += fail_text(label, "no process is left");
        show_survivors(ends[0], group);
    }
    failures += check_bool(cleanups == (number == 0 || ignored ? 0U : 1U),
                           label, "one cleanup before the end by a signal");
    return failures + check_bool(close(ends[0]) == 0, label, "close");
}

/* The signal arrives before, during and after the child starts processes. */
static int run_signal_moments(int number)
{
    static const SignalCase cases[] = {
        {"signal before a fork",
         "echo $$ >&9; i=0; while [ $i -lt 9000 ]; do i=$((i+1)); done; sleep 30 & wait",
         0U, 0U},
        {"signal at a fork", "echo $$ >&9; sleep 30 & wait", 0U, 0U},
        {"signal during forks", "echo $$ >&9; " FORK_LOOP, 0U, 0U},
        {"signal later during forks", "echo $$ >&9; " FORK_LOOP, 3U, 0U},
        {"signal during nested forks",
         "echo $$ >&9; (" FORK_LOOP ") & " FORK_LOOP, 2U, 0U},
        {"signal after a fork", "sleep 30 & echo $$ >&9; wait", 0U, 0U},
        {"signal and one missed kill", "sleep 30 & echo $$ >&9; wait", 0U, 1U},
        {"signal and more missed kills", "sleep 30 & echo $$ >&9; wait", 0U, 7U}
    };
    static const SignalCase ignored = {"ignored signal",
        "echo $$ >&9; sleep 0.2", 0U, 0U};
    int failures = signal_case(&ignored, number, true, 0);
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        failures += signal_case(&cases[i], number, false, 0);
    }
    return failures;
}

/* The same settlement stops the group after a timeout and after a leader that
 * leaves a process. */
static int run_settlement_test(void)
{
    static const SignalCase left = {"leader leaves a process",
        "sleep 30 & echo $$ >&9", 0U, 3U};
    static const SignalCase late = {"timeout", "sleep 30 & echo $$ >&9; wait",
        0U, 3U};
    return signal_case(&left, 0, false, 0) + signal_case(&late, 0, false, 3);
}

#ifdef COPPERLINE_PLATFORM_LINUX
/* The limits apply to a child that runs already, so it waits first. */
static CpSpawnResult read_limits(char *text, size_t cap)
{
    const char *const argv[] = {"/bin/sh", "-c",
        "sleep 0.3; grep 'Max file size' /proc/self/limits", NULL};
    size_t length = 0U;
    int code = 0;
    return cp_platform_spawn_capture(argv, 10000U, "/usr", "/usr", text, cap,
                                     &length, &code);
}

static int run_limit_test(void)
{
    const char *label = "limits of a child";
    char text[256] = {0};
    int failures = check_bool(read_limits(text, sizeof text) == CP_SPAWN_OK
        && strstr(text, " 268435456 ") != NULL, label, "the documented limit");
    cp_test_fail_limits(1U);
    failures += check_bool(read_limits(text, sizeof text) == CP_SPAWN_FAILED,
                           label, "no child runs without its limit");
    cp_test_fail_limits(0U);
    errno = 0;
    failures += check_bool(waitpid(-1, NULL, WNOHANG) == -1 && errno == ECHILD,
                           label, "the child is reaped");
    pid_t runner = fork();
    if (runner == 0) {
        const struct rlimit lower = {1000000U, 2000000U};
        const bool good = (bool)(setrlimit(RLIMIT_FSIZE, &lower) == 0
            && read_limits(text, sizeof text) == CP_SPAWN_OK
            && strstr(text, " 1000000 ") != NULL
            && strstr(text, " 2000000 ") != NULL);
        _exit(good ? 0 : 1);
    }
    int status = -1;
    return failures + check_bool(runner > 0
        && waitpid(runner, &status, 0) == runner && WIFEXITED(status)
        && WEXITSTATUS(status) == 0, label, "a lower limit stays");
}
#endif

static void count_cleanup(void *context)
{
    unsigned *calls = (unsigned *)context;
    (*calls)++;
}

static int run_cleanup_test(void)
{
    const char *label = "cleanup before the end";
    unsigned calls = 0U;
    cp_platform_set_cleanup(count_cleanup, &calls);
    cp_platform_run_cleanup();
    cp_platform_run_cleanup();
    int failures = check_bool(calls == 1U, label, "one call");
    cp_platform_set_cleanup(count_cleanup, &calls);
    cp_platform_set_cleanup(NULL, NULL);
    cp_platform_run_cleanup();
    return failures + check_bool(calls == 1U, label, "removed");
}

static int run_signal_test(void)
{
    static const int numbers[] = {SIGHUP, SIGINT, SIGQUIT, SIGTERM};
    const char *label = "signal state";
    int failures = run_settlement_test();
    for (size_t i = 0U; i < sizeof numbers / sizeof numbers[0]; ++i) {
        failures += run_signal_moments(numbers[i]);
    }
    const char *const argv[] = {"/bin/echo", "ok", NULL};
    char text[16] = {0};
    size_t length = 0U;
    int code = 0;
    struct sigaction before[4];
    for (size_t i = 0U; i < sizeof numbers / sizeof numbers[0]; ++i) {
        failures += check_bool(sigaction(numbers[i], NULL, &before[i]) == 0,
                               label, "before");
    }
    failures += check_bool(cp_platform_spawn_capture(argv, 5000U, "/usr",
        "/usr", text, sizeof text, &length, &code) == CP_SPAWN_OK, label,
        "child");
    sigset_t mask;
    bool masked = (bool)(sigprocmask(SIG_SETMASK, NULL, &mask) != 0);
    for (size_t i = 0U; i < sizeof numbers / sizeof numbers[0]; ++i) {
        struct sigaction action;
        failures += check_bool(!masked && sigismember(&mask, numbers[i]) == 0
            && sigaction(numbers[i], NULL, &action) == 0
            && action.sa_handler == before[i].sa_handler, label,
            "the caller keeps its signal state");
    }
    return failures;
}

static bool interrupt_after(void *context)
{
    unsigned *left = (unsigned *)context;
    if (*left == 0U) {
        return true;
    }
    (*left)--;
    return false;
}

static int run_interrupt_test(void)
{
    const char *label = "interrupt";
    CpPlatformFile file;
    char buffer[64] = {0};
    size_t got = 0U;
    int code = 0;
    unsigned left = 1U;
    uint64_t start = 0U;
    uint64_t stop = 0U;
    cp_platform_set_interrupt(interrupt_after, &left);
    int failures = check_bool(cp_platform_file_open(&file, NULL,
        "/etc/passwd") == CP_FILE_OK, label, "open");
    failures += check_bool(cp_platform_file_read(&file, buffer, sizeof buffer,
        &got) == CP_FILE_UNREADABLE && got == 0U, label, "read stops");
    failures += check_bool(cp_platform_file_close(&file), label, "close");
    left = 9U;
    failures += check_bool(cp_platform_file_open(&file, NULL, "/etc/passwd")
        == CP_FILE_UNREADABLE && cp_platform_interrupted(), label,
        "the stop stays");
    left = 5U;
    cp_platform_set_interrupt(interrupt_after, &left);
    const char *const arguments[] = {"/bin/sleep", "20", NULL};
    failures += check_bool(cp_platform_clock_ms(&start), label, "clock");
    failures += check_bool(cp_platform_spawn_capture(arguments, 15000U, "/etc",
        "/etc", buffer, sizeof buffer, &got, &code) == CP_SPAWN_TIMEOUT, label,
        "the child stops");
    failures += check_bool(cp_platform_clock_ms(&stop) && stop - start < 5000U,
                           label, "the stop is early");
    cp_platform_set_interrupt(NULL, NULL);
    failures += check_bool(!cp_platform_interrupted()
        && cp_platform_file_open(&file, NULL, "/etc/passwd") == CP_FILE_OK
        && cp_platform_file_close(&file), label, "no check");
    return failures;
}

/* The moves of a transaction. No call replaces a file or follows a link. */
static int check_moves(const CpDirRef *left, const CpDirRef *right,
                       const char *root)
{
    const char *label = "transaction moves";
    char path[CP_PATH_CAP];
    int failures = 0;
    failures += check_bool(cp_platform_file_move_at(left, "a", right, "b"),
                           label, "move failed");
    failures += check_bool((bool)(cp_platform_entry_kind_at(left, "a")
                                  == CP_ENTRY_NONE
        && cp_path_join(path, root, "right/b") && file_text_is(path, "text")),
        label, "moved file differs");
    failures += check_bool((bool)!cp_platform_file_move_at(left, "keep", right,
                                                           "b"),
                           label, "move replaced a file");
    failures += check_bool(file_text_is(path, "text"), label,
                           "destination changed");
    failures += check_bool((bool)!cp_platform_file_move_at(left, "a", right,
                                                           "c"),
                           label, "missing file moved");
    failures += check_bool((bool)!cp_platform_file_move_at(left, "link", right,
                                                           "c"),
                           label, "link moved");
    failures += check_bool((bool)!cp_platform_file_move_at(left, "dir", right,
                                                           "c"),
                           label, "directory moved");
    failures += check_bool((bool)!cp_platform_file_move_at(left, "keep", right,
                                                           "../c"),
                           label, "path accepted");
    failures += check_bool((bool)!cp_platform_file_move_at(left, "keep", NULL,
                                                           "c"),
                           label, "missing directory accepted");
    cp_test_set_rename_unsupported(true);
    failures += check_bool((bool)!cp_platform_file_move_at(left, "keep", right,
                                                           "c"),
                           label, "plain rename ran");
    cp_test_reset_faults();
    failures += check_bool((bool)!cp_platform_rmdir_at(left, "keep"), label,
                           "rmdir removed a file");
    failures += check_bool((bool)!cp_platform_rmdir_at(left, "link"), label,
                           "rmdir removed a link");
    failures += check_bool((bool)!cp_platform_rmdir_at(left, "none"), label,
                           "rmdir of a missing directory");
    failures += check_bool(cp_platform_rmdir_at(left, "dir"), label, "rmdir");
    return failures;
}

static int check_modes(const CpDirRef *left, const char *root)
{
    const char *label = "transaction modes";
    char path[CP_PATH_CAP];
    struct stat info = {0};
    CpPlatformFile from = {-1, NULL, false, {0}};
    CpPlatformFile to = {-1, NULL, false, {0}};
    int failures = 0;
    failures += check_bool((bool)(cp_path_join(path, root, "left/keep")
        && chmod(path, S_IRUSR | S_IWUSR | S_IXUSR | S_IRGRP) == 0
        && cp_platform_file_open_at(&from, left, "keep") == CP_FILE_OK
        && cp_platform_file_create_at(&to, left, "copy") == CP_FILE_OK
        && cp_platform_file_mode_copy(&from, &to)
        && cp_platform_file_flush(&to)), label, "copy failed");
    cp_test_fail_next_flush();
    failures += check_bool((bool)!cp_platform_file_flush(&to), label,
                           "flush fault");
    cp_test_fail_next_flush();
    failures += check_bool((bool)!cp_platform_dir_flush(left), label,
                           "directory flush fault");
    failures += check_bool(cp_platform_dir_flush(left), label,
                           "directory flush");
    failures += check_bool((bool)(cp_platform_file_close(&from)
                                  && cp_platform_file_close(&to)),
                           label, "close");
    failures += check_bool((bool)(!cp_platform_file_flush(&to)
        && !cp_platform_file_mode_copy(&from, &to)
        && !cp_platform_dir_flush(NULL)), label, "closed file accepted");
    failures += check_bool((bool)(cp_path_join(path, root, "left/copy")
        && stat(path, &info) == 0
        && (info.st_mode & (mode_t)(S_IRWXU | S_IRWXG | S_IRWXO))
           == (mode_t)(S_IRUSR | S_IWUSR | S_IXUSR | S_IRGRP)),
        label, "mode differs");
    failures += check_bool(cp_platform_file_writable_at(left, "copy"), label,
                           "writable file");
    failures += check_bool((bool)(chmod(path, S_IRUSR | S_IRGRP) == 0
        && !cp_platform_file_writable_at(left, "copy")), label,
        "read-only file");
    failures += check_bool((bool)(!cp_platform_file_writable_at(left, "link")
        && !cp_platform_file_writable_at(left, "none")), label,
        "link is writable");
    cleanup_quiet(path, false);
    return failures;
}

/* Another process gets the lock only after this one closed it. */
static CpDirResult lock_in_child(const CpDirRef *dir)
{
    int status = 0;
    const pid_t child = fork();
    if (child == 0) {
        CpPlatformFile lock = {-1, NULL, false, {0}};
        _exit((int)cp_platform_lock_at(dir, "lock", &lock));
    }
    return child > 0 && waitpid(child, &status, 0) == child
        && WIFEXITED(status) ? (CpDirResult)WEXITSTATUS(status)
                             : CP_DIR_UNCERTAIN;
}

/* Each list of one handle has all names, also after a change of the directory.
 * A file has one owner at a time, and a link is no lock. */
static int check_list_and_lock(const CpDirRef *dir)
{
    const char *label = "list and lock";
    static char names[2][8][CP_NAME_CAP];
    size_t counts[2] = {0U, 0U};
    CpPlatformFile lock = {-1, NULL, false, {0}};
    int failures = 0;
    failures += check_bool((bool)(cp_platform_list_names_at(dir, names[0], 8U,
            &counts[0]) == CP_SCAN_OK
        && lock_in_child(dir) == CP_DIR_OK
        && cp_platform_lock_at(dir, "lock", &lock) == CP_DIR_OK
        && cp_platform_list_names_at(dir, names[1], 8U, &counts[1])
           == CP_SCAN_OK
        && counts[0] == 4U && counts[1] == 5U), label, "second list");
    failures += check_bool((bool)(lock_in_child(dir) == CP_DIR_EXISTS), label,
                           "locked by this process");
    failures += check_bool((bool)(cp_platform_file_close(&lock)
        && lock_in_child(dir) == CP_DIR_OK), label, "free again");
    failures += check_bool((bool)(
        cp_platform_lock_at(dir, "link", &lock) == CP_DIR_ERROR
        && cp_platform_lock_at(dir, "dir", &lock) == CP_DIR_ERROR
        && cp_platform_lock_at(dir, "../lock", &lock) == CP_DIR_ERROR
        && cp_platform_lock_at(NULL, "lock", &lock) == CP_DIR_ERROR
        && cp_platform_unlink_at(dir, "lock")), label, "bad name");
    return failures;
}

static int run_transaction_files_test(void)
{
    const char *label = "transaction files";
    static const char *const names[] = {"left/a", "left/keep", "left/link",
        "right/b", "right/c", "left/dir", "left", "right"};
    char root[CP_PATH_CAP] = "/tmp/copperline-move-XXXXXX";
    char paths[8][CP_PATH_CAP];
    CpDirRef left;
    CpDirRef right;
    int failures = 0;
    if (mkdtemp(root) == NULL || !canonicalize_fixture_root(root)) {
        return fail_text(label, "mkdtemp failed");
    }
    for (size_t i = 0U; i < 8U; ++i) {
        failures += check_bool(cp_path_join(paths[i], root, names[i]), label,
                               "path");
    }
    cp_platform_dir_init(&left);
    cp_platform_dir_init(&right);
    failures += check_bool((bool)(mkdir(paths[6], S_IRWXU) == 0
        && mkdir(paths[7], S_IRWXU) == 0 && mkdir(paths[5], S_IRWXU) == 0
        && write_test_file(paths[0], "text", label) == 0
        && write_test_file(paths[1], "keep", label) == 0
        && symlink("keep", paths[2]) == 0
        && cp_platform_dir_open(&left, paths[6])
        && cp_platform_dir_open(&right, paths[7])), label, "setup");
    if (failures == 0) {
        failures += check_list_and_lock(&left);
        failures += check_moves(&left, &right, root);
        failures += check_modes(&left, root);
    }
    failures += check_bool((bool)(cp_platform_dir_close(&left)
                                  && cp_platform_dir_close(&right)),
                           label, "close");
    for (size_t i = 0U; i < 8U; ++i) {
        cleanup_quiet(paths[i], (bool)(i >= 5U));
    }
    cleanup_quiet(root, true);
    return failures;
}

/* A program that is stopped at its time limit gives a timeout, also if the
 * machine needs about two seconds to end it. The clock limits the wait: with
 * slow checks, the number of checks alone gives 30 seconds. */
static int run_late_end_test(void)
{
    static const struct {
        unsigned late_ms;
        unsigned check_ms;
        CpSpawnResult result;
    } cases[] = {{200U, 0U, CP_SPAWN_TIMEOUT}, {2100U, 0U, CP_SPAWN_TIMEOUT},
                 {60000U, 10U, CP_SPAWN_FAILED}};
    const char *const argv[] = {"/bin/sh", "-c", "sleep 30", NULL};
    int failures = 0;
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        char text[16] = {0};
        size_t length = 0U;
        int code = 0;
        uint64_t start = 0U;
        uint64_t end = 0U;
        failures += check_bool(cp_platform_clock_ms(&start), "late end", "start");
        cp_test_delay_end(cases[i].late_ms, cases[i].check_ms);
        const CpSpawnResult result = cp_platform_spawn_capture(argv, 100U, NULL,
            NULL, text, sizeof text, &length, &code);
        cp_test_delay_end(0U, 0U);
        failures += check_bool(result == cases[i].result, "late end", "result");
        failures += check_bool(cp_platform_clock_ms(&end)
            && end - start < 15000U, "late end", "time");
    }
    /* The last program ended, but nobody reaped it. */
    failures += check_bool(waitpid(-1, NULL, 0) > 0, "late end", "reap");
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
    failures += run_interrupt_test();
    failures += run_signal_test();
    failures += run_late_end_test();
    failures += run_cleanup_test();
#ifdef COPPERLINE_PLATFORM_LINUX
    failures += run_limit_test();
#endif
    failures += run_capture_cleanup_test();
    failures += run_eintr_read_test();
    failures += run_open_confinement_test();
    failures += run_circuit_file_fault_test();
    failures += run_rename_no_replace_test();
    failures += run_rename_fail_closed_test();
    failures += run_write_adapter_tests();
    failures += run_path_boundary_tests();
    failures += run_file_boundary_tests();
    failures += run_dir_ref_boundary_tests();
    failures += run_stage_boundary_tests();
    failures += run_create_swap_disposal_test();
    failures += run_cleanup_dir_swap_test();
    failures += run_cleanup_missing_root_test();
    failures += run_cleanup_final_swap_test();
    failures += run_stage_handle_isolation_test();
    failures += run_stage_publish_ref_test();
    failures += run_transaction_files_test();
    failures += run_collector_fault_test();
    failures += run_standard_discovery_test();
    failures += run_spawn_args_test(argc > 0 ? argv[0] : NULL);
    failures += check_bool(cp_platform_output_init(), "output", "init");
    failures += run_stdin_stream_test();
    failures += run_stdout_stream_test();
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
