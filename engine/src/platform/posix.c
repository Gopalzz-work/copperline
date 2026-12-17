#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include "platform.h"
#include "../status.h"
#include "../text.h"

/* POSIX owns this declaration. The single-threaded launcher never writes through it. */
extern char **environ; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

enum { POSIX_MAX_ARGS = 8, POSIX_SCAN_MAX = 64 };

CpFileKind cp_platform_path_kind(const char *path)
{
    struct stat info = {0};
    if (!cp_printable(path)) {
        return CP_FS_ERROR;
    }
    if (stat(path, &info) != 0) {
        return (errno == ENOENT || errno == ENOTDIR) ? CP_FS_NONE : CP_FS_ERROR;
    }
    if (S_ISDIR(info.st_mode)) {
        return CP_FS_DIR;
    }
    return S_ISREG(info.st_mode) ? CP_FS_FILE : CP_FS_ERROR;
}

bool cp_platform_is_absolute(const char *path)
{
    return (bool)(path != NULL && path[0] == '/');
}

bool cp_platform_canonical(char out[CP_PATH_CAP], const char *path)
{
    char resolved[4096] = {0};
    if (out == NULL || !cp_printable(path) || realpath(path, resolved) == NULL) {
        return false;
    }
    return (bool)(cp_printable(resolved) && cp_copy(out, CP_PATH_CAP, resolved));
}

bool cp_platform_paths_equal(const char *left, const char *right)
{
    if (left == NULL || right == NULL || left[0] == '\0' || right[0] == '\0') {
        return false;
    }
    for (size_t i = 0U; i < CP_PATH_CAP; ++i) {
        if (left[i] != right[i]) {
            return false;
        }
        if (left[i] == '\0') {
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
        if (path[i] != root[i]) {
            return false;
        }
    }
    return (bool)(path[i] == '\0' || path[i] == '/' || root[i - 1U] == '/');
}

bool cp_platform_env_get(const char *key, char *out, size_t cap)
{
    if (key == NULL || out == NULL || cap == 0U) {
        return false;
    }
    const char *value = getenv(key); // NOLINT(concurrency-mt-unsafe)
    if (value == NULL || value[0] == '\0') {
        out[0] = '\0';
        return false;
    }
    if (!cp_copy(out, cap, value)) {
        out[0] = '\0';
        return false;
    }
    return true;
}

bool cp_platform_clock_ms(uint64_t *now)
{
    struct timespec value = {0};
    if (now == NULL || clock_gettime(CLOCK_MONOTONIC, &value) != 0
        || value.tv_sec < 0 || value.tv_nsec < 0 || value.tv_nsec >= 1000000000L) {
        return false;
    }
    uint64_t seconds = (uint64_t)value.tv_sec;
    if (seconds > (UINT64_MAX - 999U) / 1000U) {
        return false;
    }
    *now = seconds * 1000U + (uint64_t)value.tv_nsec / 1000000U;
    return true;
}

void cp_platform_sleep_ms(unsigned ms)
{
    struct timespec request = {0, 0};
    request.tv_sec = (time_t)(ms / 1000U);
    request.tv_nsec = (long)(ms % 1000U) * 1000000L;
    for (unsigned i = 0U; i < 16U; ++i) {
        if (nanosleep(&request, &request) == 0 || errno != EINTR) {
            return;
        }
    }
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

static void scan_standard(CpDiscoveredCli *out, size_t max, size_t *count)
{
    static const char *const paths[] = {
        "/usr/bin/kicad-cli",
        "/usr/local/bin/kicad-cli",
        "/opt/kicad/bin/kicad-cli",
        "/snap/bin/kicad-cli",
        "/Applications/KiCad/KiCad.app/Contents/MacOS/kicad-cli"
    };
    for (size_t i = 0U; i < sizeof paths / sizeof paths[0]; ++i) {
        if (cp_platform_path_kind(paths[i]) == CP_FS_FILE) {
            add_found(out, max, count, paths[i], true);
        }
    }
}

static void try_path_entry(CpDiscoveredCli *out, size_t max, size_t *count,
                           const char *value, size_t start, size_t end)
{
    char dir[CP_PATH_CAP];
    char candidate[CP_PATH_CAP];
    if (end <= start || end - start >= CP_PATH_CAP) {
        return;
    }
    for (size_t i = 0U; i < end - start; ++i) {
        dir[i] = value[start + i];
    }
    dir[end - start] = '\0';
    if (cp_platform_is_absolute(dir) && cp_printable(dir)
        && cp_path_join(candidate, dir, "kicad-cli")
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
    for (size_t i = 0U; i < CP_ENV_CAP && scanned < POSIX_SCAN_MAX; ++i) {
        char c = value[i];
        if (c != ':' && c != '\0') {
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

size_t cp_platform_discover_kicad(CpDiscoveredCli *out, size_t max)
{
    size_t count = 0U;
    if (out == NULL || max == 0U) {
        return 0U;
    }
    scan_standard(out, max, &count);
    scan_path(out, max, &count);
    return count;
}

static void insert_list_name(char names[][CP_NAME_CAP], size_t index)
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

size_t cp_platform_list_names(const char *directory,
                              char names[][CP_NAME_CAP], size_t max)
{
    if (directory == NULL || names == NULL || max == 0U || !cp_printable(directory)) {
        return 0U;
    }
    DIR *dir = opendir(directory);
    if (dir == NULL) {
        return 0U;
    }
    size_t count = 0U;
    struct dirent *entry = NULL;
    /* The single-threaded launcher does not share the directory stream. */
    while (count < max && (entry = readdir(dir)) != NULL) { // NOLINT(concurrency-mt-unsafe)
        if (cp_text_is(entry->d_name, ".") || cp_text_is(entry->d_name, "..")) {
            continue;
        }
        if (cp_copy(names[count], CP_NAME_CAP, entry->d_name)) {
            count++;
        }
    }
    if (closedir(dir) != 0) {
        return 0U;
    }
    for (size_t i = 1U; i < count; ++i) {
        insert_list_name(names, i);
    }
    return count;
}

static void close_quiet(int fd)
{
    if (fd >= 0 && close(fd) == 0) {
        return;
    }
}

static int create_capture_fd(void)
{
    char directory[CP_ENV_CAP];
    char pattern[CP_PATH_CAP];
    const char *base = "/tmp";
    if (cp_platform_env_get("TMPDIR", directory, sizeof directory)
        && cp_platform_is_absolute(directory)) {
        base = directory;
    }
    if (!cp_path_join(pattern, base, "copperline-out-XXXXXX")) {
        return -1;
    }
    int fd = mkstemp(pattern);
    if (fd < 0) {
        return -1;
    }
    if (unlink(pattern) != 0) {
        close_quiet(fd);
        return -1;
    }
    return fd;
}

static bool spawn_child(char *const *args, int output_fd, pid_t *pid_out)
{
    posix_spawn_file_actions_t actions;
    posix_spawnattr_t attributes;
    if (posix_spawn_file_actions_init(&actions) != 0) {
        return false;
    }
    bool ready = posix_spawnattr_init(&attributes) == 0;
    bool ok = (bool)(ready
        && posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETPGROUP) == 0
        && posix_spawnattr_setpgroup(&attributes, 0) == 0
        && posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null",
                                            O_RDONLY, 0) == 0
        && posix_spawn_file_actions_adddup2(&actions, output_fd, STDOUT_FILENO) == 0
        && posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, "/dev/null",
                                            O_WRONLY, 0) == 0);
    pid_t pid = 0;
    int spawned = -1;
    if (ok) {
        spawned = posix_spawn(&pid, args[0], &actions, &attributes, args, environ);
    }
    bool clean = !ready || posix_spawnattr_destroy(&attributes) == 0;
    if (posix_spawn_file_actions_destroy(&actions) != 0) {
        clean = false;
    }
    if (spawned == 0 && clean) {
        *pid_out = pid;
        return true;
    }
    return false;
}

static void kill_group(pid_t pid)
{
    if (kill(-pid, SIGKILL) != 0 && errno != ESRCH) {
        return;
    }
}

static bool reap_bounded(pid_t pid, int *status)
{
    for (unsigned i = 0U; i < 200U; ++i) {
        pid_t result = waitpid(pid, status, WNOHANG);
        if (result == pid) {
            return true;
        }
        if (result < 0 && errno != EINTR) {
            return false;
        }
        cp_platform_sleep_ms(2U);
    }
    return false;
}

typedef struct {
    pid_t pid;
    unsigned timeout_ms;
    uint64_t start;
    int exit_code;
} WaitState;

static int wait_tick(WaitState *wait, int *status)
{
    pid_t result = waitpid(wait->pid, status, WNOHANG);
    if (result == wait->pid) {
        return 1;
    }
    if (result < 0 && errno != EINTR) {
        return -1;
    }
    uint64_t now = 0U;
    if (!cp_platform_clock_ms(&now) || now < wait->start) {
        return -1;
    }
    if (now - wait->start >= (uint64_t)wait->timeout_ms) {
        return 0;
    }
    cp_platform_sleep_ms(5U);
    return 2;
}

static int wait_loop(WaitState *wait, int *status)
{
    unsigned ticks = wait->timeout_ms / 5U + 4U;
    for (unsigned tick = 0U; tick < ticks; ++tick) {
        int step = wait_tick(wait, status);
        if (step != 2) {
            return step;
        }
    }
    return 0;
}

static CpSpawnResult wait_result(WaitState *wait, int status)
{
    if (WIFEXITED(status)) {
        wait->exit_code = WEXITSTATUS(status);
        return wait->exit_code == 0 ? CP_SPAWN_OK : CP_SPAWN_EXIT;
    }
    if (WIFSIGNALED(status)) {
        wait->exit_code = 128 + WTERMSIG(status);
        return CP_SPAWN_EXIT;
    }
    return CP_SPAWN_FAILED;
}

static CpSpawnResult wait_child(pid_t pid, WaitState *wait)
{
    int status = 0;
    int outcome = wait_loop(wait, &status);
    if (outcome == 1) {
        return wait_result(wait, status);
    }
    kill_group(pid);
    bool reaped = reap_bounded(pid, &status);
    return (bool)(outcome == 0 && reaped) ? CP_SPAWN_TIMEOUT : CP_SPAWN_FAILED;
}

static CpSpawnResult read_capture(int fd, char *out, size_t cap, size_t *out_len)
{
    struct stat info = {0};
    if (fstat(fd, &info) != 0 || !S_ISREG(info.st_mode) || info.st_size < 0) {
        return CP_SPAWN_FAILED;
    }
    if ((unsigned long long)info.st_size >= (unsigned long long)cap) {
        return CP_SPAWN_TOO_LARGE;
    }
    if (lseek(fd, 0, SEEK_SET) < 0) {
        return CP_SPAWN_FAILED;
    }
    size_t used = 0U;
    while (used < (size_t)info.st_size) {
        ssize_t got = read(fd, out + used, (size_t)info.st_size - used);
        if (got < 0 && errno == EINTR) {
            continue;
        }
        if (got <= 0) {
            return CP_SPAWN_FAILED;
        }
        used += (size_t)got;
    }
    out[used] = '\0';
    *out_len = used;
    return CP_SPAWN_OK;
}

static bool copy_args(char storage[POSIX_MAX_ARGS][CP_PATH_CAP],
                      char *args[POSIX_MAX_ARGS + 1], const char *const *argv)
{
    if (argv == NULL || argv[0] == NULL) {
        return false;
    }
    size_t count = 0U;
    while (argv[count] != NULL) {
        if (count >= POSIX_MAX_ARGS || !cp_copy(storage[count], CP_PATH_CAP, argv[count])) {
            return false;
        }
        args[count] = storage[count];
        count++;
    }
    args[count] = NULL;
    return count > 0U;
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
    char storage[POSIX_MAX_ARGS][CP_PATH_CAP];
    char *args[POSIX_MAX_ARGS + 1];
    if (!copy_args(storage, args, argv)) {
        return CP_SPAWN_FAILED;
    }
    int fd = create_capture_fd();
    if (fd < 0) {
        return CP_SPAWN_FAILED;
    }
    pid_t pid = 0;
    if (!spawn_child(args, fd, &pid)) {
        close_quiet(fd);
        return CP_SPAWN_FAILED;
    }
    WaitState wait = {pid, timeout_ms, 0U, 0};
    if (!cp_platform_clock_ms(&wait.start)) {
        wait.start = UINT64_MAX;
    }
    CpSpawnResult result = wait_child(pid, &wait);
    if (result == CP_SPAWN_OK || result == CP_SPAWN_EXIT) {
        CpSpawnResult read_res = read_capture(fd, out, out_cap, out_len);
        if (read_res != CP_SPAWN_OK) {
            result = read_res;
        }
    }
    close_quiet(fd);
    *exit_code = wait.exit_code;
    return result;
}
