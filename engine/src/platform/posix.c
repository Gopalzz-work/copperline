#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef COPPERLINE_PLATFORM_LINUX
#include <sys/mman.h>
#include <sys/resource.h>
#endif
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>
#include "platform.h"
#include "../status.h"
#include "../text.h"

/* POSIX owns this declaration. The single-threaded launcher never writes through it. */
extern char **environ; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

/* POSIX subprocess and process-group settlement budgets. */
enum { POSIX_MAX_ARGS = CP_CHILD_MAX_ARGS, POSIX_READ_EINTR_MAX = 16,
       POSIX_PROC_SCAN_MAX = 8192, POSIX_GROUP_WORK_MAX = 65536,
       POSIX_GROUP_RETRY_MAX = 100, POSIX_GROUP_RETRY_MS = 500,
       POSIX_SETTLE_MAX = 250, POSIX_UNKNOWN_MAX = 8,
       POSIX_SETTLE_GROUP_MAX = 2500, POSIX_SETTLE_WORK_MAX = 1048576,
       POSIX_SETTLE_GROUP_MS = 5000,
       POSIX_FEED_MAX = 256, POSIX_COMPARE_MAX = 4096 };

/* Linux gives a child its input in sealed memory. Each other system uses a
 * pipe. The tests on Linux can also select the pipe. */
#if !defined(COPPERLINE_PLATFORM_LINUX) || defined(COPPERLINE_TEST_FAULTS)
#define POSIX_INPUT_PIPE 1
#endif

#ifdef COPPERLINE_TEST_FAULTS
enum { CP_TEST_EV_MKSTEMP_LOW = 1U, CP_TEST_EV_DUPFD_FAIL = 2U,
       CP_TEST_EV_UNLINK_OK = 4U, CP_TEST_CLOSE_SPEC_CAP = 192U };
static unsigned cp_test_events; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static unsigned cp_test_eintr_remaining; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static unsigned cp_test_file_closes; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static unsigned cp_test_close_matches; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static unsigned cp_test_write_eintr_remaining; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static unsigned cp_test_short_writes; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static bool cp_test_rename_unavailable; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static void (*cp_test_fs_hook)(int event); // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static unsigned cp_test_file_read_failures; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static unsigned cp_test_flush_failures; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static unsigned cp_test_missed_group_kills; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static unsigned cp_test_late_end_ms; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static uint64_t cp_test_late_until; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static unsigned cp_test_failed_limits; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static unsigned cp_test_file_close_failures; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
#ifdef COPPERLINE_PLATFORM_LINUX
static bool cp_test_input_pipe; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
void cp_test_use_input_pipe(bool use);

void cp_test_use_input_pipe(bool use)
{
    cp_test_input_pipe = use;
}
#endif

void cp_test_reset_faults(void);
void cp_test_set_eintr(unsigned count);
void cp_test_set_write_eintr(unsigned count);
void cp_test_set_short_writes(unsigned count);
unsigned cp_test_capture_events(void);
void cp_test_reset_file_close_count(void);
unsigned cp_test_file_close_count(void);
bool cp_test_close_fault(const CpPlatformFile *file);
void cp_test_set_rename_unsupported(bool unavailable);
void cp_test_fail_next_file_read(void);
void cp_test_fail_next_file_close(void);
void cp_test_fail_limits(unsigned count);
void cp_test_miss_group_kills(unsigned count);
void cp_test_delay_end(unsigned late_ms, unsigned check_ms);

/* For late_ms, each check finds that the child still runs, as on a machine that
 * stalls, and needs check_ms more. 0 is no delay. */
void cp_test_delay_end(unsigned late_ms, unsigned check_ms) // NOLINT(bugprone-easily-swappable-parameters)
{
    cp_test_late_end_ms = check_ms;
    uint64_t now = 0U;
    cp_test_late_until = late_ms > 0U && cp_platform_clock_ms(&now)
        ? now + (uint64_t)late_ms : 0U;
}

void cp_test_fail_limits(unsigned count)
{
    cp_test_failed_limits = count;
}

void cp_test_miss_group_kills(unsigned count)
{
    cp_test_missed_group_kills = count;
}

void cp_test_set_rename_unsupported(bool unavailable)
{
    cp_test_rename_unavailable = unavailable;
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

static bool text_ends_with(const char *text, const char *suffix)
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

static void test_maybe_swap_root(const char *directory)
{
    char aside[CP_PATH_CAP];
    if (directory == NULL || !text_ends_with(directory, ".copperline-stage")) {
        return;
    }
    if (cp_platform_env_get("COPPERLINE_TEST_CLEANUP_RENAME_ROOT", aside,
                            sizeof aside) == CP_ENV_OK
        && cp_platform_path_kind(aside) == CP_FS_NONE) {
        if (rename(directory, aside) == 0) {
            return;
        }
    }
    if (cp_platform_env_get("COPPERLINE_TEST_CLEANUP_SWAP_ROOT", aside,
                            sizeof aside) != CP_ENV_OK
        || cp_platform_path_kind(aside) != CP_FS_NONE) {
        return;
    }
    if (rename(directory, aside) != 0 || mkdir(directory, 0755) != 0) {
        return;
    }
    char keep[CP_PATH_CAP];
    if (!cp_path_join(keep, directory, "keep.txt")) {
        return;
    }
    FILE *file = fopen(keep, "wb");
    if (file == NULL) {
        return;
    }
    if (fputs("keep\n", file) == EOF || fclose(file) != 0) {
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
    if (rename(stage_path, aside) != 0) {
        return;
    }
    if (cp_platform_env_get("COPPERLINE_TEST_STAGE_SWAP_TARGET", target,
                            sizeof target) == CP_ENV_OK) {
        if (symlink(target, stage_path) != 0) {
            return;
        }
        return;
    }
    if (mkdir(stage_path, S_IRWXU | S_IRGRP | S_IXGRP | S_IROTH | S_IXOTH) != 0) {
        return;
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
    if (!cp_text_is(aside, "1") && cp_platform_entry_kind(aside) == CP_ENTRY_NONE
        && rename(stage_path, aside) == 0
        && mkdir(stage_path, S_IRWXU | S_IRGRP | S_IXGRP | S_IROTH | S_IXOTH) != 0) {
        return true;
    }
    return true;
}

void cp_test_reset_faults(void)
{
    cp_test_events = 0U;
    cp_test_eintr_remaining = 0U;
    cp_test_file_closes = 0U;
    cp_test_close_matches = 0U;
    cp_test_write_eintr_remaining = 0U;
    cp_test_short_writes = 0U;
    cp_test_rename_unavailable = false;
    cp_test_file_read_failures = 0U;
    cp_test_file_close_failures = 0U;
    cp_test_missed_group_kills = 0U;
    cp_test_flush_failures = 0U;
    cp_test_failed_limits = 0U;
    cp_test_late_until = 0U;
}

void cp_test_fail_next_flush(void)
{
    cp_test_flush_failures = 1U;
}

void cp_test_fail_next_file_read(void)
{
    cp_test_file_read_failures = 1U;
}

void cp_test_fail_next_file_close(void)
{
    cp_test_file_close_failures = 1U;
}

void cp_test_set_eintr(unsigned count)
{
    cp_test_eintr_remaining = count;
}

void cp_test_set_write_eintr(unsigned count)
{
    cp_test_write_eintr_remaining = count;
}

void cp_test_set_short_writes(unsigned count)
{
    cp_test_short_writes = count;
}

unsigned cp_test_capture_events(void)
{
    return cp_test_events;
}

void cp_test_reset_file_close_count(void)
{
    cp_test_file_closes = 0U;
}

unsigned cp_test_file_close_count(void)
{
    return cp_test_file_closes;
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

bool cp_test_close_fault(const CpPlatformFile *file)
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

static bool posix_name_ok(const char *name)
{
    if (name == NULL || name[0] == '\0' || name[0] == '/'
        || cp_text_is(name, ".") || cp_text_is(name, "..")
        || !cp_text_is_path(name)) {
        return false;
    }
    for (size_t i = 0U; i < CP_NAME_CAP; ++i) {
        if (name[i] == '\0') {
            return i > 0U;
        }
        if (name[i] == '/') {
            return false;
        }
    }
    return false;
}

static void close_quiet(int fd)
{
    if (fd >= 0 && close(fd) == 0) {
        return;
    }
}

bool cp_platform_path_ok(const char *path)
{
    return cp_text_is_path(path);
}

bool cp_platform_arguments_ok(void)
{
    return true;
}

CpFileKind cp_platform_path_kind(const char *path)
{
    struct stat info = {0};
    if (!cp_text_is_path(path)) {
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

bool cp_platform_is_path_separator(char c)
{
    return c == '/';
}

bool cp_platform_is_absolute(const char *path)
{
    return (bool)(path != NULL && path[0] == '/');
}

bool cp_platform_canonical(char out[CP_PATH_CAP], const char *path)
{
    char resolved[4096] = {0};
    if (out == NULL || !cp_text_is_path(path) || realpath(path, resolved) == NULL) {
        return false;
    }
    return (bool)(cp_text_is_path(resolved) && cp_copy(out, CP_PATH_CAP, resolved));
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
        if (path[i] == '\0' || path[i] != root[i]) {
            return false;
        }
    }
    return (bool)(path[i] == '\0' || path[i] == '/' || root[i - 1U] == '/');
}

CpEnvResult cp_platform_env_get(const char *key, char *out, size_t cap)
{
    if (key == NULL || out == NULL || cap == 0U) {
        return CP_ENV_ABSENT;
    }
    const char *value = getenv(key); // NOLINT(concurrency-mt-unsafe)
    if (value == NULL || value[0] == '\0') {
        out[0] = '\0';
        return CP_ENV_ABSENT;
    }
    size_t length = 0U;
    while (length < cap && value[length] != '\0') {
        length++;
    }
    if (length >= cap) {
        out[0] = '\0';
        return CP_ENV_OVER_LIMIT;
    }
    for (size_t i = 0U; i <= length; ++i) {
        out[i] = value[i];
    }
    return CP_ENV_OK;
}

bool cp_platform_env_exists(const char *key)
{
    return (bool)(key != NULL && getenv(key) != NULL); // NOLINT(concurrency-mt-unsafe)
}

bool cp_platform_env_set(const char *key, const char *value) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (key == NULL || key[0] == '\0') {
        return false;
    }
    return value == NULL ? unsetenv(key) == 0 // NOLINT(concurrency-mt-unsafe)
                         : setenv(key, value, 1) == 0; // NOLINT(concurrency-mt-unsafe)
}

const char *cp_platform_utf8_locale(void)
{
#ifdef __APPLE__
    return "en_US.UTF-8";
#else
    return "C.UTF-8";
#endif
}

bool cp_platform_temp_directory(char out[CP_PATH_CAP])
{
    char directory[CP_PATH_CAP];
    const char *base = "/tmp";
    CpEnvResult env = cp_platform_env_get("TMPDIR", directory,
                                          sizeof directory);
    if (env == CP_ENV_OVER_LIMIT) {
        return false;
    }
    if (env == CP_ENV_OK && cp_platform_is_absolute(directory)) {
        base = directory;
    }
    return cp_platform_canonical(out, base);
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

static void broken_pipe_caught(int signal_number)
{
    (void)signal_number;
}

/* Catch SIGPIPE instead of ignoring it. An ignored signal stays ignored after
 * exec, so kicad-cli would inherit it. A caught signal returns to its default
 * action. A SIGPIPE that the caller already ignores stays ignored. */
bool cp_platform_output_init(void)
{
    struct sigaction action;
    if (sigaction(SIGPIPE, NULL, &action) != 0) {
        return false;
    }
    if (action.sa_handler == SIG_IGN) {
        return true;
    }
    action.sa_handler = broken_pipe_caught;
    action.sa_flags = SA_RESTART;
    return (bool)(sigemptyset(&action.sa_mask) == 0
                  && sigaction(SIGPIPE, &action, NULL) == 0);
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

/* POSIX has no sharing violation. It opens, removes and renames a file that
 * another program has open, so no call waits. */
void cp_platform_operation_begin(void)
{
}

static void add_found(CpDiscoveredCli *out, size_t max, size_t *count,
                      const char *path, bool standard_root)
{
    char canonical_path[CP_PATH_CAP];
    const char *source = standard_root ? "standard_root" : "path";
    if (out == NULL || count == NULL || *count >= max || path == NULL
        || !cp_text_is_path(path) || !cp_platform_is_absolute(path)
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

static void scan_standard_paths(CpDiscoveredCli *out, size_t max, size_t *count,
                                const char *const *paths, size_t path_count)
{
    for (size_t i = 0U; i < path_count; ++i) {
        if (cp_platform_path_kind(paths[i]) == CP_FS_FILE) {
            add_found(out, max, count, paths[i], true);
        }
    }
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
    scan_standard_paths(out, max, count, paths, sizeof paths / sizeof paths[0]);
}

#ifdef COPPERLINE_TEST_FAULTS
size_t cp_test_scan_standard(const char *const *paths, size_t path_count,
                             CpDiscoveredCli *out, size_t max);
size_t cp_test_scan_standard(const char *const *paths, size_t path_count,
                             CpDiscoveredCli *out, size_t max)
{
    size_t count = 0U;
    if (paths == NULL || path_count == 0U || out == NULL || max == 0U) {
        return 0U;
    }
    scan_standard_paths(out, max, &count, paths, path_count);
    return count;
}
#endif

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
    if (cp_platform_is_absolute(dir) && cp_text_is_path(dir)
        && cp_path_join(candidate, dir, "kicad-cli")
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
        if (c != ':' && c != '\0') {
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

size_t cp_platform_discover_kicad(CpDiscoveryWork *work, CpDiscoveredCli *out,
                                  size_t max,
                                  bool *limit_exceeded, bool *scan_error) // NOLINT(bugprone-easily-swappable-parameters)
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
    scan_standard(out, max, &count);
    scan_path(work->text, out, max, &count, limit_exceeded);
    return count;
}

static bool dir_step(DIR *dir, char names[][CP_NAME_CAP], size_t max,
                     CpNameScan *scan)
{
    /* The single-threaded launcher does not share the directory stream. */
    errno = 0;
    struct dirent *entry = readdir(dir); // NOLINT(concurrency-mt-unsafe)
    if (entry == NULL) {
        if (errno != 0) {
            cp_name_scan_fail(scan);
        }
        return false;
    }
    return cp_name_scan_add(scan, entry->d_name, names, max);
}

CpScanStatus cp_platform_list_matching(const char *directory, const char *suffix, // NOLINT(bugprone-easily-swappable-parameters)
                                       char names[][CP_NAME_CAP], size_t max,
                                       size_t *count)
{
    if (count != NULL) {
        *count = 0U;
    }
    if (directory == NULL || names == NULL || max == 0U || !cp_text_is_path(directory)) {
        return CP_SCAN_ERROR;
    }
    int dir_fd = open(directory, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (dir_fd < 0) {
        return CP_SCAN_ERROR;
    }
    DIR *dir = fdopendir(dir_fd);
    if (dir == NULL) {
        close_quiet(dir_fd);
        return CP_SCAN_ERROR;
    }
    CpNameScan scan;
    cp_name_scan_init(&scan);
    scan.suffix = suffix;
    while (dir_step(dir, names, max, &scan)) {
        continue;
    }
    if (closedir(dir) != 0) {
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

static bool fd_path_within(int fd, const char *root)
{
    char resolved[4096] = {0};
#ifdef __APPLE__
    if (fcntl(fd, F_GETPATH, resolved) != 0) {
        return false;
    }
#else
    char proc[64] = {0};
    CpText text;
    cp_text_init(&text, proc, sizeof proc);
    cp_text_add(&text, "/proc/self/fd/");
    cp_text_uint(&text, (unsigned long long)(unsigned int)fd);
    if (text.failed) {
        return false;
    }
    ssize_t length = readlink(proc, resolved, sizeof resolved - 1U);
    if (length <= 0 || (size_t)length >= sizeof resolved - 1U) {
        return false;
    }
    resolved[length] = '\0';
#endif
    if (!cp_platform_is_absolute(resolved)) {
        return false;
    }
    return cp_platform_is_within(root, resolved);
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
    if (!cp_text_is_path(path) || cp_platform_interrupted()) {
        return CP_FILE_UNREADABLE;
    }
    if (cp_path_basename(file->name, path) != CP_PATH_NAME_OK) {
        file->name[0] = '\0';
    }
    int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) {
        return (errno == ENOENT || errno == ENOTDIR) ? CP_FILE_MISSING
                                                     : CP_FILE_UNREADABLE;
    }
    struct stat info = {0};
    if (fstat(fd, &info) != 0 || !S_ISREG(info.st_mode)) {
        close_quiet(fd);
        return CP_FILE_UNREADABLE;
    }
    if (root != NULL && root[0] != '\0' && !fd_path_within(fd, root)) {
        close_quiet(fd);
        return CP_FILE_UNREADABLE;
    }
    file->fd = fd;
    return CP_FILE_OK;
}

static ssize_t read_bounded_retry(int fd, char *buffer, size_t cap)
{
    for (unsigned attempt = 0U; attempt < POSIX_READ_EINTR_MAX; ++attempt) {
#ifdef COPPERLINE_TEST_FAULTS
        if (cp_test_eintr_remaining > 0U) {
            cp_test_eintr_remaining--;
            errno = EINTR;
            continue;
        }
#endif
        ssize_t got = read(fd, buffer, cap);
        if (got >= 0) {
            return got;
        }
        if (errno != EINTR) {
            return -1;
        }
    }
    errno = EINTR;
    return -1;
}

CpFileResult cp_platform_file_read(CpPlatformFile *file, char *buffer,
                                   size_t cap, size_t *got)
{
    if (got != NULL) {
        *got = 0U;
    }
    if (file == NULL || file->fd < 0 || buffer == NULL || cap == 0U || got == NULL) {
        return CP_FILE_UNREADABLE;
    }
#ifdef COPPERLINE_TEST_FAULTS
    if (cp_test_file_read_failures > 0U) {
        cp_test_file_read_failures--;
        return CP_FILE_UNREADABLE;
    }
#endif
    if (cp_platform_interrupted()) {
        return CP_FILE_UNREADABLE;
    }
    ssize_t result = read_bounded_retry(file->fd, buffer, cap);
    if (result < 0) {
        return CP_FILE_UNREADABLE;
    }
    *got = (size_t)result;
    return CP_FILE_OK;
}

bool cp_platform_file_close(CpPlatformFile *file)
{
    if (file == NULL || file->fd < 0) {
        return false;
    }
#ifdef COPPERLINE_TEST_FAULTS
    cp_test_file_closes++;
#endif
    int result = close(file->fd);
    file->fd = -1;
#ifdef COPPERLINE_TEST_FAULTS
    bool fault = cp_test_close_fault(file);
    if (cp_test_file_close_failures > 0U) {
        cp_test_file_close_failures--;
        fault = true;
    }
    return (bool)(result == 0 && !fault);
#else
    return result == 0;
#endif
}

CpDirResult cp_platform_mkdir(const char *path)
{
    if (!cp_text_is_path(path)) {
        return CP_DIR_ERROR;
    }
    if (mkdir(path, 0755) == 0) {
        return CP_DIR_OK;
    }
    return errno == EEXIST ? CP_DIR_EXISTS : CP_DIR_ERROR;
}

static bool posix_dev_ino_match(const struct stat *left, const struct stat *right)
{
    return (bool)(left->st_dev == right->st_dev && left->st_ino == right->st_ino);
}

static void posix_unlink_identity(int parent_fd, const char *base,
                                  const struct stat *created)
{
    struct stat st = {0};
    if (fstatat(parent_fd, base, &st, AT_SYMLINK_NOFOLLOW) != 0
        || !posix_dev_ino_match(&st, created)) {
        return;
    }
    if (unlinkat(parent_fd, base, 0) != 0) {
        return;
    }
}

static void posix_dispose_created(int fd, const char *path,
                                  const struct stat *created)
{
    char parent[CP_PATH_CAP];
    char base[CP_NAME_CAP];
    bool split = (bool)(cp_path_dirname(parent, path)
        && cp_path_basename(base, path) == CP_PATH_NAME_OK);
    if (!split) {
        close_quiet(fd);
        return;
    }
    int parent_fd = open(parent, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (parent_fd < 0) {
        close_quiet(fd);
        return;
    }
    posix_unlink_identity(parent_fd, base, created);
    if (close(parent_fd) != 0) {
        close_quiet(fd);
        return;
    }
    close_quiet(fd);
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
    if (!cp_text_is_path(path)) {
        return CP_FILE_UNREADABLE;
    }
    if (cp_path_basename(file->name, path) != CP_PATH_NAME_OK) {
        file->name[0] = '\0';
    }
    int fd = open(path, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0644);
    if (fd < 0) {
        return CP_FILE_UNREADABLE;
    }
    struct stat info = {0};
    bool stat_ok = fstat(fd, &info) == 0;
    bool regular = (bool)(stat_ok && S_ISREG(info.st_mode));
    bool confined = (bool)(root == NULL || root[0] == '\0' || fd_path_within(fd, root));
    if (!regular || !confined) {
#ifdef COPPERLINE_TEST_FAULTS
        run_fs_hook(CP_TEST_FS_CREATE_DISPOSE);
#endif
        if (stat_ok) {
            posix_dispose_created(fd, path, &info);
        } else {
            close_quiet(fd);
        }
        return CP_FILE_UNREADABLE;
    }
    file->fd = fd;
    return CP_FILE_OK;
}

static ssize_t write_chunk_retry(int fd, const char *data, size_t len)
{
    ssize_t part = -1;
    for (unsigned attempt = 0U; attempt < POSIX_READ_EINTR_MAX; ++attempt) {
#ifdef COPPERLINE_TEST_FAULTS
        if (cp_test_write_eintr_remaining > 0U) {
            cp_test_write_eintr_remaining--;
            errno = EINTR;
            continue;
        }
#endif
        size_t want = len;
#ifdef COPPERLINE_TEST_FAULTS
        if (cp_test_short_writes > 0U && want > 1U) {
            cp_test_short_writes--;
            want = want / 2U;
        }
#endif
        part = write(fd, data, want);
        if (part >= 0 || errno != EINTR) {
            break;
        }
    }
    return part;
}

CpFileResult cp_platform_file_write(CpPlatformFile *file, const char *data,
                                    size_t len)
{
    if (file == NULL || file->fd < 0 || (data == NULL && len != 0U)) {
        return CP_FILE_UNREADABLE;
    }
    size_t offset = 0U;
    while (offset < len) {
        size_t chunk = len - offset;
        if (chunk > 65536U) {
            chunk = 65536U;
        }
        ssize_t part = write_chunk_retry(file->fd, data + offset, chunk);
        if (part <= 0) {
            return CP_FILE_UNREADABLE;
        }
        offset += (size_t)part;
    }
    return CP_FILE_OK;
}

/* A shorter limit keeps the test of a stalled reader fast. */
#ifdef COPPERLINE_TEST_FAULTS
enum { POSIX_STALL_MS = 2 * CP_STREAM_WAIT_MS };
#else
enum { POSIX_STALL_MS = CP_STREAM_STALL_MS };
#endif

/* A pipe that is ready takes at least PIPE_BUF bytes without a block. */
#ifdef PIPE_BUF
enum { POSIX_PIPE_CHUNK = PIPE_BUF };
#else
enum { POSIX_PIPE_CHUNK = 512 };
#endif

bool cp_platform_stdin_open(void)
{
    return (bool)(fcntl(STDIN_FILENO, F_GETFD) != -1);
}

bool cp_platform_stdout_open(void)
{
    return (bool)(fcntl(STDOUT_FILENO, F_GETFD) != -1);
}

/* Return 1 when fd is ready, 0 when it is not and -1 on an error. */
static int stream_ready(int fd, short event, int timeout_ms) // NOLINT(bugprone-easily-swappable-parameters)
{
    struct pollfd item = {fd, event, 0};
    int ready = poll(&item, 1U, timeout_ms);
    if (ready < 0) {
        return errno == EINTR ? 0 : -1;
    }
    if (ready == 0) {
        return 0;
    }
    return (item.revents & POLLNVAL) != 0 ? -1 : 1;
}

CpStreamStatus cp_platform_stdin_read(char *buffer, size_t cap, bool wait,
                                      size_t *got)
{
    if (buffer == NULL || cap == 0U || got == NULL) {
        return CP_STREAM_ERROR;
    }
    *got = 0U;
    int ready = stream_ready(STDIN_FILENO, POLLIN,
                             wait ? (int)CP_STREAM_WAIT_MS : 0);
    if (ready <= 0) {
        return ready == 0 ? CP_STREAM_EMPTY : CP_STREAM_ERROR;
    }
    ssize_t count = read_bounded_retry(STDIN_FILENO, buffer, cap);
    if (count > 0) {
        *got = (size_t)count;
        return CP_STREAM_DATA;
    }
    if (count == 0) {
        return CP_STREAM_END;
    }
    return errno == EAGAIN || errno == EINTR ? CP_STREAM_EMPTY
                                             : CP_STREAM_ERROR;
}

bool cp_platform_stdout_write(const char *data, size_t len)
{
    if (data == NULL && len != 0U) {
        return false;
    }
    size_t offset = 0U;
    unsigned stalled = 0U;
    while (offset < len) {
        int ready = stream_ready(STDOUT_FILENO, POLLOUT, CP_STREAM_WAIT_MS);
        if (ready < 0) {
            return false;
        }
        ssize_t part = 0;
        if (ready > 0) {
            size_t rest = len - offset;
            part = write_chunk_retry(STDOUT_FILENO, data + offset,
                rest > (size_t)POSIX_PIPE_CHUNK ? (size_t)POSIX_PIPE_CHUNK
                                                : rest);
        }
        if (part < 0 && errno != EAGAIN) {
            return false;
        }
        if (part > 0) {
            offset += (size_t)part;
            stalled = 0U;
            continue;
        }
        stalled++;
        if (stalled * (unsigned)CP_STREAM_WAIT_MS
            >= (unsigned)POSIX_STALL_MS) {
            return false;
        }
    }
    return true;
}

CpEntryKind cp_platform_entry_kind(const char *path)
{
    struct stat info = {0};
    if (!cp_text_is_path(path)) {
        return CP_ENTRY_ERROR;
    }
    if (lstat(path, &info) != 0) {
        return (errno == ENOENT || errno == ENOTDIR) ? CP_ENTRY_NONE
                                                     : CP_ENTRY_ERROR;
    }
    if (S_ISLNK(info.st_mode)) {
        return CP_ENTRY_LINK;
    }
    if (S_ISDIR(info.st_mode)) {
        return CP_ENTRY_DIR;
    }
    return S_ISREG(info.st_mode) ? CP_ENTRY_FILE : CP_ENTRY_OTHER;
}

bool cp_platform_remove_link(const char *path)
{
    if (!cp_text_is_path(path)) {
        return false;
    }
    if (unlink(path) == 0) {
        return true;
    }
    return errno == ENOENT;
}

bool cp_platform_unlink(const char *path)
{
    if (!cp_text_is_path(path)) {
        return false;
    }
    if (unlink(path) == 0) {
        return true;
    }
    return errno == ENOENT;
}

bool cp_platform_rmdir(const char *path)
{
    if (!cp_text_is_path(path)) {
        return false;
    }
    if (rmdir(path) == 0) {
        return true;
    }
    return errno == ENOENT;
}

bool cp_platform_rename(const char *from, const char *to)
{
    if (!cp_text_is_path(from) || !cp_text_is_path(to)) {
        return false;
    }
#ifdef COPPERLINE_TEST_FAULTS
    if (cp_test_rename_unavailable) {
        return false;
    }
#endif
#if defined(COPPERLINE_PLATFORM_LINUX)
    return renameat2(AT_FDCWD, from, AT_FDCWD, to, RENAME_NOREPLACE) == 0;
#elif defined(__APPLE__)
    return renamex_np(from, to, RENAME_EXCL) == 0;
#else
    /* No atomic no-replace primitive on this POSIX target: fail closed. */
    return false;
#endif
}

bool cp_platform_file_size(const char *path, unsigned long long *size)
{
    struct stat info = {0};
    if (size == NULL || !cp_text_is_path(path) || stat(path, &info) != 0
        || !S_ISREG(info.st_mode) || info.st_size < 0) {
        return false;
    }
    *size = (unsigned long long)info.st_size;
    return true;
}

bool cp_platform_dir_identity(const char *path, CpDirIdentity *identity)
{
    if (identity == NULL || !cp_text_is_path(path)) {
        return false;
    }
    int fd = open(path, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) {
        return false;
    }
    struct stat info = {0};
    bool ok = (bool)(fstat(fd, &info) == 0 && S_ISDIR(info.st_mode));
    if (close(fd) != 0) {
        ok = false;
    }
    if (!ok) {
        return false;
    }
    identity->part1 = (uint64_t)info.st_dev;
    identity->part2 = (uint64_t)info.st_ino;
    return true;
}

bool cp_platform_path_identity(const char *path, CpDirIdentity *identity)
{
    struct stat info = {0};
    if (identity == NULL || !cp_text_is_path(path) || stat(path, &info) != 0) {
        return false;
    }
    identity->part1 = (uint64_t)info.st_dev;
    identity->part2 = (uint64_t)info.st_ino;
    return true;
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
    if (dir->fd < 0) {
        dir->fd = -1;
        return true;
    }
    int fd = dir->fd;
    dir->fd = -1;
    const bool closed = close(fd) == 0;
#ifdef COPPERLINE_TEST_FAULTS
    return (bool)(closed && !cp_platform_env_exists("COPPERLINE_TEST_FAIL_DIR_CLOSE"));
#else
    return closed;
#endif
}

bool cp_platform_dir_open(CpDirRef *dir, const char *path)
{
    if (dir == NULL || !cp_text_is_path(path)) {
        return false;
    }
    cp_platform_dir_init(dir);
    int fd = open(path, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) {
        return false;
    }
    struct stat info = {0};
    if (fstat(fd, &info) != 0 || !S_ISDIR(info.st_mode)) {
        close_quiet(fd);
        return false;
    }
    dir->fd = fd;
    return true;
}

bool cp_platform_dir_open_at(const CpDirRef *parent, const char *name,
                             CpDirRef *child)
{
    if (parent == NULL || parent->fd < 0 || child == NULL
        || !posix_name_ok(name)) {
        return false;
    }
    cp_platform_dir_init(child);
    int fd = openat(parent->fd, name,
        O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) {
        return false;
    }
    struct stat info = {0};
    if (fstat(fd, &info) != 0 || !S_ISDIR(info.st_mode)) {
        close_quiet(fd);
        return false;
    }
    child->fd = fd;
    return true;
}

CpDirResult cp_platform_dir_make_at(const CpDirRef *parent, const char *name)
{
    if (parent == NULL || parent->fd < 0 || !posix_name_ok(name)) {
        return CP_DIR_ERROR;
    }
    if (mkdirat(parent->fd, name, S_IRWXU) != 0) {
        return errno == EEXIST ? CP_DIR_EXISTS : CP_DIR_ERROR;
    }
    return CP_DIR_OK;
}

CpEntryKind cp_platform_entry_kind_at(const CpDirRef *parent, const char *name)
{
    struct stat info = {0};
    if (parent == NULL || parent->fd < 0 || !posix_name_ok(name)) {
        return CP_ENTRY_ERROR;
    }
    if (fstatat(parent->fd, name, &info, AT_SYMLINK_NOFOLLOW) != 0) {
        return (errno == ENOENT || errno == ENOTDIR) ? CP_ENTRY_NONE
                                                     : CP_ENTRY_ERROR;
    }
    if (S_ISLNK(info.st_mode)) {
        return CP_ENTRY_LINK;
    }
    if (S_ISDIR(info.st_mode)) {
        return CP_ENTRY_DIR;
    }
    return S_ISREG(info.st_mode) ? CP_ENTRY_FILE : CP_ENTRY_OTHER;
}

CpScanStatus cp_platform_list_names_at(const CpDirRef *parent,
                                       char names[][CP_NAME_CAP], size_t max,
                                       size_t *count)
{
    if (count != NULL) {
        *count = 0U;
    }
    if (parent == NULL || parent->fd < 0 || names == NULL || max == 0U) {
        return CP_SCAN_ERROR;
    }
    int dir_fd = openat(parent->fd, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (dir_fd < 0) {
        return CP_SCAN_ERROR;
    }
    DIR *dir = fdopendir(dir_fd);
    if (dir == NULL) {
        close_quiet(dir_fd);
        return CP_SCAN_ERROR;
    }
    CpNameScan scan;
    cp_name_scan_init(&scan);
    while (dir_step(dir, names, max, &scan)) {
        continue;
    }
    if (closedir(dir) != 0) {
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
    if (parent == NULL || parent->fd < 0 || !posix_name_ok(name)) {
        return CP_FILE_UNREADABLE;
    }
    if (!cp_copy(file->name, CP_NAME_CAP, name)) {
        file->name[0] = '\0';
    }
    int fd = openat(parent->fd, name,
        O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) {
        return (errno == ENOENT || errno == ENOTDIR) ? CP_FILE_MISSING
                                                     : CP_FILE_UNREADABLE;
    }
    struct stat info = {0};
    if (fstat(fd, &info) != 0 || !S_ISREG(info.st_mode)) {
        close_quiet(fd);
        return CP_FILE_UNREADABLE;
    }
    file->fd = fd;
    return CP_FILE_OK;
}

static void posix_unlink_identity_at(int parent_fd, const char *name,
                                     const struct stat *created)
{
    struct stat st = {0};
    if (fstatat(parent_fd, name, &st, AT_SYMLINK_NOFOLLOW) == 0
        && posix_dev_ino_match(&st, created)) {
        if (unlinkat(parent_fd, name, 0) != 0) {
            return;
        }
    }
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
    if (parent == NULL || parent->fd < 0 || !posix_name_ok(name)) {
        return CP_FILE_UNREADABLE;
    }
    if (!cp_copy(file->name, CP_NAME_CAP, name)) {
        file->name[0] = '\0';
    }
    int fd = openat(parent->fd, name,
        O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC,
        S_IRUSR | S_IWUSR | S_IRGRP | S_IROTH);
    if (fd < 0) {
        return CP_FILE_UNREADABLE;
    }
    struct stat info = {0};
    bool stat_ok = (bool)(fstat(fd, &info) == 0);
    bool regular = (bool)(stat_ok && S_ISREG(info.st_mode));
    if (!regular) {
#ifdef COPPERLINE_TEST_FAULTS
        run_fs_hook(CP_TEST_FS_CREATE_DISPOSE);
#endif
        if (stat_ok) {
            posix_unlink_identity_at(parent->fd, name, &info);
        }
        close_quiet(fd);
        return CP_FILE_UNREADABLE;
    }
    file->fd = fd;
    return CP_FILE_OK;
}

bool cp_platform_file_size_handle(const CpPlatformFile *file,
                                  unsigned long long *size)
{
    struct stat info = {0};
    if (file == NULL || file->fd < 0 || size == NULL || fstat(file->fd, &info) != 0
        || !S_ISREG(info.st_mode) || info.st_size < 0) {
        return false;
    }
    *size = (unsigned long long)info.st_size;
    return true;
}

bool cp_platform_unlink_at(const CpDirRef *parent, const char *name)
{
    if (parent == NULL || parent->fd < 0 || !posix_name_ok(name)) {
        return false;
    }
    if (unlinkat(parent->fd, name, 0) == 0) {
        return true;
    }
    return errno == ENOENT;
}

/* Some file systems have no flush for a directory and report EINVAL. */
static bool flush_descriptor(int fd, bool directory)
{
#ifdef COPPERLINE_TEST_FAULTS
    if (cp_test_flush_failures > 0U) {
        cp_test_flush_failures--;
        return false;
    }
#endif
    for (unsigned i = 0U; i < (unsigned)POSIX_READ_EINTR_MAX; ++i) {
#ifdef __APPLE__
        /* fsync on macOS does not reach the storage device. */
        if (!directory && fcntl(fd, F_FULLFSYNC) == 0) {
            return true;
        }
#endif
        if (fsync(fd) == 0) {
            return true;
        }
        if (errno != EINTR) {
            return (bool)(directory && errno == EINVAL);
        }
    }
    return false;
}

bool cp_platform_file_flush(CpPlatformFile *file)
{
    return (bool)(file != NULL && file->fd >= 0
                  && flush_descriptor(file->fd, false));
}

bool cp_platform_dir_flush(const CpDirRef *dir)
{
    return (bool)(dir != NULL && dir->fd >= 0
                  && flush_descriptor(dir->fd, true));
}

bool cp_platform_file_move_at(const CpDirRef *from, const char *from_name,
                              const CpDirRef *to, const char *to_name)
{
    if (to == NULL || to->fd < 0 || !posix_name_ok(to_name)
        || cp_platform_entry_kind_at(from, from_name) != CP_ENTRY_FILE) {
        return false;
    }
#ifdef COPPERLINE_TEST_FAULTS
    if (cp_test_rename_unavailable) {
        return false;
    }
#endif
#if defined(COPPERLINE_PLATFORM_LINUX)
    return (bool)(renameat2(from->fd, from_name, to->fd, to_name,
                            RENAME_NOREPLACE) == 0);
#elif defined(__APPLE__)
    return (bool)(renameatx_np(from->fd, from_name, to->fd, to_name,
                               RENAME_EXCL) == 0);
#else
    /* No atomic no-replace primitive on this POSIX target: fail closed. */
    return false;
#endif
}

static bool mode_copy(int from, int to) // NOLINT(bugprone-easily-swappable-parameters)
{
    struct stat info = {0};
    return (bool)(from >= 0 && to >= 0 && fstat(from, &info) == 0
        && fchmod(to, info.st_mode
                  & (mode_t)(S_IRWXU | S_IRWXG | S_IRWXO)) == 0);
}

bool cp_platform_file_mode_copy(const CpPlatformFile *from, CpPlatformFile *to)
{
    return (bool)(from != NULL && to != NULL && mode_copy(from->fd, to->fd));
}

bool cp_platform_dir_mode_copy(const CpDirRef *from, const CpDirRef *to)
{
    return (bool)(from != NULL && to != NULL && mode_copy(from->fd, to->fd));
}

/* The superuser can write each file, so the mode bits count too. */
bool cp_platform_file_writable_at(const CpDirRef *parent, const char *name)
{
    struct stat info = {0};
    return (bool)(parent != NULL && parent->fd >= 0 && posix_name_ok(name)
        && fstatat(parent->fd, name, &info, AT_SYMLINK_NOFOLLOW) == 0
        && S_ISREG(info.st_mode)
        && (info.st_mode & (mode_t)(S_IWUSR | S_IWGRP | S_IWOTH)) != 0U
        && faccessat(parent->fd, name, W_OK, 0) == 0);
}

CpDirResult cp_platform_lock_at(const CpDirRef *dir, const char *name,
                                CpPlatformFile *lock)
{
    if (dir == NULL || dir->fd < 0 || lock == NULL || !posix_name_ok(name)) {
        return CP_DIR_ERROR;
    }
    const int fd = openat(dir->fd, name,
        O_RDWR | O_CREAT | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC,
        S_IRUSR | S_IWUSR | S_IRGRP | S_IWGRP);
    if (fd < 0) {
        return CP_DIR_ERROR;
    }
    struct flock range = {0};
    range.l_type = F_WRLCK;
    range.l_whence = SEEK_SET;
    if (fcntl(fd, F_SETLK, &range) == -1) {
        const int reason = errno;
        close_quiet(fd);
        return reason == EACCES || reason == EAGAIN ? CP_DIR_EXISTS
                                                    : CP_DIR_ERROR;
    }
    *lock = (CpPlatformFile){fd, NULL, false, {0}};
    return CP_DIR_OK;
}

bool cp_platform_rmdir_at(const CpDirRef *parent, const char *name)
{
    return (bool)(parent != NULL && parent->fd >= 0 && posix_name_ok(name)
                  && unlinkat(parent->fd, name, AT_REMOVEDIR) == 0);
}

bool cp_platform_dir_identity_ref(const CpDirRef *dir, CpDirIdentity *identity)
{
    struct stat info = {0};
    if (dir == NULL || dir->fd < 0 || identity == NULL
        || fstat(dir->fd, &info) != 0 || !S_ISDIR(info.st_mode)) {
        return false;
    }
    identity->part1 = (uint64_t)info.st_dev;
    identity->part2 = (uint64_t)info.st_ino;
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
    if (parent == NULL || parent->fd < 0 || path == NULL || root == NULL
        || owned == NULL || !posix_name_ok(name)) {
        return CP_DIR_ERROR;
    }
    if (mkdirat(parent->fd, name, S_IRWXU) != 0) {
        return errno == EEXIST ? CP_DIR_EXISTS : CP_DIR_ERROR;
    }
    int fd = openat(parent->fd, name,
        O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) {
        return CP_DIR_UNCERTAIN;
    }
    struct stat info = {0};
    bool stat_ok = (bool)(fstat(fd, &info) == 0 && S_ISDIR(info.st_mode));
#ifdef COPPERLINE_TEST_FAULTS
    if (cp_test_stage_env_identity_fail(path,
                                        "COPPERLINE_TEST_STAGE_IDENTITY_FAIL")) {
        close_quiet(fd);
        return CP_DIR_UNCERTAIN;
    }
#endif
    if (!stat_ok) {
        close_quiet(fd);
        return CP_DIR_UNCERTAIN;
    }
    root->fd = fd;
    owned->part1 = (uint64_t)info.st_dev;
    owned->part2 = (uint64_t)info.st_ino;
    return CP_DIR_OK;
}

enum { CP_CLEAN_MAX_DEPTH = CP_MAX_TREE_DEPTH + 2U,
       CP_CLEAN_MAX_ENTRIES = 4096U };

typedef struct {
    DIR *dir;
    char name[CP_NAME_CAP];
    uint64_t dev;
    uint64_t ino;
} PosixCleanLevel;

typedef struct {
    PosixCleanLevel levels[CP_CLEAN_MAX_DEPTH];
    unsigned top;
    unsigned work;
} PosixCleanState;

static bool posix_identity_matches(const struct stat *st,
                                   const CpDirIdentity *id)
{
    return (bool)(id != NULL
        && (uint64_t)st->st_dev == id->part1
        && (uint64_t)st->st_ino == id->part2);
}

static bool posix_clean_name_fits(const char *name)
{
    size_t len = 0U;
    while (len < CP_NAME_CAP && name[len] != '\0') {
        len++;
    }
    return (bool)(len > 0U && len < CP_NAME_CAP);
}

static void close_dir_quiet(DIR *dir)
{
    if (closedir(dir) != 0) {
        return;
    }
}

static int posix_cleanup_push_child(PosixCleanState *state, int parent_fd,
                                    const char *name, const struct stat *st)
{
    if (state->top + 1U >= CP_CLEAN_MAX_DEPTH) {
        return -1;
    }
    int child_fd = openat(parent_fd, name,
        O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (child_fd < 0) {
        return -1;
    }
    struct stat child_st = {0};
    if (fstat(child_fd, &child_st) != 0 || !S_ISDIR(child_st.st_mode)
        || !posix_dev_ino_match(&child_st, st)) {
        close_quiet(child_fd);
        return -1;
    }
    DIR *child_dir = fdopendir(child_fd);
    if (child_dir == NULL) {
        close_quiet(child_fd);
        return -1;
    }
    PosixCleanLevel *next = &state->levels[state->top + 1U];
    if (!cp_copy(next->name, CP_NAME_CAP, name)) {
        close_dir_quiet(child_dir);
        return -1;
    }
    state->top++;
    next->dir = child_dir;
    next->dev = (uint64_t)child_st.st_dev;
    next->ino = (uint64_t)child_st.st_ino;
    return 0;
}

static bool posix_cleanup_finish_child(PosixCleanState *state)
{
    PosixCleanLevel *child = &state->levels[state->top];
    int parent_fd = dirfd(state->levels[state->top - 1U].dir);
    if (parent_fd < 0) {
        return false;
    }
    close_dir_quiet(child->dir);
    child->dir = NULL;
    struct stat st = {0};
    if (fstatat(parent_fd, child->name, &st, AT_SYMLINK_NOFOLLOW) != 0
        || !S_ISDIR(st.st_mode)
        || (uint64_t)st.st_dev != child->dev
        || (uint64_t)st.st_ino != child->ino) {
        return false;
    }
    if (unlinkat(parent_fd, child->name, AT_REMOVEDIR) != 0) {
        return false;
    }
    state->top--;
    return true;
}

static void posix_close_levels(PosixCleanState *state, bool *ok)
{
    for (unsigned i = 0U; i <= state->top && i < CP_CLEAN_MAX_DEPTH; ++i) {
        if (state->levels[i].dir == NULL) {
            continue;
        }
        if (closedir(state->levels[i].dir) != 0) {
            *ok = false;
        }
        state->levels[i].dir = NULL;
    }
}

static bool posix_cleanup_entry(PosixCleanState *state, int dfd,
                                const char *name)
{
    if (!posix_clean_name_fits(name)) {
        return false;
    }
    state->work++;
    if (state->work > CP_CLEAN_MAX_ENTRIES) {
        return false;
    }
    struct stat st = {0};
    if (fstatat(dfd, name, &st, AT_SYMLINK_NOFOLLOW) != 0) {
        return false;
    }
    if (S_ISDIR(st.st_mode)) {
        if (posix_cleanup_push_child(state, dfd, name, &st) != 0) {
            return false;
        }
#ifdef COPPERLINE_TEST_FAULTS
        run_fs_hook(CP_TEST_FS_CLEANUP_CHILD);
#endif
        return true;
    }
    return unlinkat(dfd, name, 0) == 0;
}

static bool posix_cleanup_name(PosixCleanState *state, int dfd,
                               const char *name)
{
    if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0) {
        return true;
    }
    return posix_cleanup_entry(state, dfd, name);
}

static bool posix_cleanup_loop(PosixCleanState *state)
{
    while (state->top < CP_CLEAN_MAX_DEPTH) {
        DIR *cur = state->levels[state->top].dir;
        int dfd = dirfd(cur);
        if (dfd < 0) {
            return false;
        }
        errno = 0;
        struct dirent *entry = readdir(cur); // NOLINT(concurrency-mt-unsafe)
        if (entry != NULL && !posix_cleanup_name(state, dfd, entry->d_name)) {
            return false;
        }
        if (entry != NULL) {
            continue;
        }
        if (errno != 0) {
            return false;
        }
        if (state->top == 0U) {
            return true;
        }
        if (!posix_cleanup_finish_child(state)) {
            return false;
        }
    }
    return false;
}

static bool posix_parent_entry_matches(int parent_fd, const char *name,
                                       const CpDirIdentity *owned)
{
    struct stat st = {0};
    if (parent_fd < 0 || !posix_name_ok(name) || owned == NULL
        || fstatat(parent_fd, name, &st, AT_SYMLINK_NOFOLLOW) != 0
        || !S_ISDIR(st.st_mode)) {
        return false;
    }
    return posix_identity_matches(&st, owned);
}

bool cp_platform_dir_matches_at(const CpDirRef *parent, const char *name,
                                const CpDirIdentity *owned)
{
    if (parent == NULL || parent->fd < 0 || owned == NULL
        || !posix_name_ok(name)) {
        return false;
    }
    return posix_parent_entry_matches(parent->fd, name, owned);
}

static bool posix_cleanup_contents(int root_fd, const CpDirIdentity *owned)
{
    int stream_fd = openat(root_fd, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (stream_fd < 0) {
        return false;
    }
    DIR *root_dir = fdopendir(stream_fd);
    if (root_dir == NULL) {
        close_quiet(stream_fd);
        return false;
    }
    struct stat info = {0};
    int root_stream_fd = dirfd(root_dir);
    if (root_stream_fd < 0 || fstat(root_stream_fd, &info) != 0
        || !S_ISDIR(info.st_mode) || !posix_identity_matches(&info, owned)) {
        close_dir_quiet(root_dir);
        return false;
    }
    PosixCleanState state = {{{0}}, 0U, 0U};
    state.levels[0].dir = root_dir;
    state.levels[0].name[0] = '\0';
    state.levels[0].dev = owned->part1;
    state.levels[0].ino = owned->part2;
    bool ok = posix_cleanup_loop(&state);
    posix_close_levels(&state, &ok);
    return ok;
}

bool cp_platform_publish(const CpDirRef *parent, const char *stage_name,
                         const CpDirRef *root, const CpDirIdentity *owned,
                         const char *dest_name)
{
    if (parent == NULL || parent->fd < 0 || root == NULL || root->fd < 0
        || owned == NULL || !posix_name_ok(stage_name)
        || !posix_name_ok(dest_name)) {
        return false;
    }
    CpDirIdentity root_id = {0U, 0U};
    if (!cp_platform_dir_identity_ref(root, &root_id)
        || root_id.part1 != owned->part1 || root_id.part2 != owned->part2) {
        return false;
    }
    if (!posix_parent_entry_matches(parent->fd, stage_name, owned)) {
        return false;
    }
#if defined(COPPERLINE_PLATFORM_LINUX)
    return (bool)(renameat2(parent->fd, stage_name, parent->fd, dest_name,
                            RENAME_NOREPLACE) == 0);
#elif defined(__APPLE__)
    return (bool)(renameatx_np(parent->fd, stage_name, parent->fd, dest_name,
                               RENAME_EXCL) == 0);
#else
    return false;
#endif
}

bool cp_platform_remove_owned_at(const CpDirRef *parent, const char *name,
                                 const char *path, CpDirRef *root,
                                 const CpDirIdentity *owned)
{
    if (parent == NULL || parent->fd < 0 || path == NULL || root == NULL
        || root->fd < 0 || owned == NULL || name == NULL
        || !posix_name_ok(name)) {
        return false;
    }
#ifdef COPPERLINE_TEST_FAULTS
    test_maybe_swap_root(path);
    run_fs_hook(CP_TEST_FS_CLEANUP_ROOT);
#endif
    CpDirIdentity root_id = {0U, 0U};
    if (!cp_platform_dir_identity_ref(root, &root_id)
        || root_id.part1 != owned->part1 || root_id.part2 != owned->part2
        || !posix_parent_entry_matches(parent->fd, name, owned)) {
        return false;
    }
    if (!posix_cleanup_contents(root->fd, owned)) {
        return false;
    }
#ifdef COPPERLINE_TEST_FAULTS
    run_fs_hook(CP_TEST_FS_CLEANUP_FINAL);
#endif
    if (!posix_parent_entry_matches(parent->fd, name, owned)) {
        return false;
    }
    if (unlinkat(parent->fd, name, AT_REMOVEDIR) != 0) {
        return false;
    }
    struct stat after_st = {0};
    if (fstatat(parent->fd, name, &after_st, AT_SYMLINK_NOFOLLOW) == 0) {
        return false;
    }
    return (bool)(errno == ENOENT);
}

bool cp_platform_remove_owned_tree(const char *root, const CpDirIdentity *owned)
{
    if (!cp_text_is_path(root) || owned == NULL) {
        return false;
    }
    char parent_path[CP_PATH_CAP];
    char base[CP_NAME_CAP];
    if (!cp_path_dirname(parent_path, root)
        || cp_path_basename(base, root) != CP_PATH_NAME_OK) {
        return false;
    }
    CpDirRef parent;
    cp_platform_dir_init(&parent);
    if (!cp_platform_dir_open(&parent, parent_path)) {
        return false;
    }
    CpDirRef child;
    cp_platform_dir_init(&child);
    bool removed = false;
    if (cp_platform_dir_open_at(&parent, base, &child)) {
        removed = cp_platform_remove_owned_at(&parent, base, root, &child,
                                              owned);
    }
    bool child_closed = cp_platform_dir_close(&child);
    bool parent_closed = cp_platform_dir_close(&parent);
    return (bool)(removed && child_closed && parent_closed);
}

static void discard_capture(int fd, const char *pattern, int saved_errno)
{
    close_quiet(fd);
    if (unlink(pattern) == 0) {
#ifdef COPPERLINE_TEST_FAULTS
        cp_test_events |= CP_TEST_EV_UNLINK_OK;
#endif
    }
    errno = saved_errno;
}

static bool path_in_forbidden(const char *forbidden, const char *path)
{
    if (forbidden == NULL || forbidden[0] == '\0' || path == NULL) {
        return false;
    }
    if (cp_platform_path_kind(forbidden) != CP_FS_DIR) {
        return false;
    }
    char canonical[CP_PATH_CAP];
    if (!cp_platform_canonical(canonical, forbidden)) {
        return true;
    }
    return cp_platform_is_within(canonical, path);
}

static int create_capture_fd(const char *project_root, const char *library_root)
{
    /* The compiler can merge this function into its caller. Then a buffer on
     * the stack stays there while the child runs. One child runs at a time. */
    static char directory[CP_ENV_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    static char canonical[CP_PATH_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    static char pattern[CP_PATH_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    const char *base = "/tmp";
    CpEnvResult env = cp_platform_env_get("TMPDIR", directory, sizeof directory);
    if (env == CP_ENV_OVER_LIMIT) {
        return -1;
    }
    if (env == CP_ENV_OK && cp_platform_is_absolute(directory)) {
        base = directory;
    }
    if (!cp_platform_canonical(canonical, base)
        || path_in_forbidden(project_root, canonical)
        || path_in_forbidden(library_root, canonical)) {
        return -1;
    }
    if (!cp_path_join(pattern, canonical, "copperline-out-XXXXXX")) {
        return -1;
    }
    int fd = mkstemp(pattern);
    if (fd < 0) {
        return -1;
    }
    if (fd <= STDERR_FILENO) {
#ifdef COPPERLINE_TEST_FAULTS
        cp_test_events |= CP_TEST_EV_MKSTEMP_LOW;
#endif
        int moved = fcntl(fd, F_DUPFD, STDERR_FILENO + 1);
        if (moved < 0) {
            int saved_errno = errno;
#ifdef COPPERLINE_TEST_FAULTS
            cp_test_events |= CP_TEST_EV_DUPFD_FAIL;
#endif
            discard_capture(fd, pattern, saved_errno);
            return -1;
        }
        close_quiet(fd);
        fd = moved;
    }
    if (unlink(pattern) != 0) {
        close_quiet(fd);
        return -1;
    }
    return fd;
}

/* The signals that ask a process to end. */
enum { END_SIGNALS = 4 };
static const int end_signals[END_SIGNALS] = {SIGHUP, SIGINT, SIGQUIT, SIGTERM};

/* The first end signal that arrived while a child runs, or 0. The handler only
 * records the signal. It does not know the child, so it cannot stop a process
 * group that no longer exists or that another program now uses. */
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
static volatile sig_atomic_t end_signal;

static void end_requested(int number)
{
    if (end_signal == 0) {
        end_signal = number;
    }
}

typedef struct {
    sigset_t blocked;
    sigset_t mask;
    struct sigaction before[END_SIGNALS];
    bool changed[END_SIGNALS];
} EndGuard;

/* Hold the signals back, so that none can arrive between the start of a child
 * and the change of the handlers. */
static bool guard_block(EndGuard *guard)
{
    bool ok = sigemptyset(&guard->blocked) == 0;
    for (size_t i = 0U; i < (size_t)END_SIGNALS; ++i) {
        guard->changed[i] = false;
        ok = (bool)(ok && sigaddset(&guard->blocked, end_signals[i]) == 0);
    }
    return (bool)(ok
        && pthread_sigmask(SIG_BLOCK, &guard->blocked, &guard->mask) == 0);
}

static void guard_release(const EndGuard *guard)
{
    (void)pthread_sigmask(SIG_SETMASK, &guard->mask, NULL);
}

/* Use the handler only for a signal with the default action. A signal that the
 * caller ignores stays ignored. */
static void guard_start(EndGuard *guard)
{
    end_signal = 0;
    for (size_t i = 0U; i < (size_t)END_SIGNALS; ++i) {
        struct sigaction action = {0};
        action.sa_handler = end_requested;
        action.sa_mask = guard->blocked;
        guard->changed[i] = (bool)(
            sigaction(end_signals[i], NULL, &guard->before[i]) == 0
            && guard->before[i].sa_handler == SIG_DFL
            && sigaction(end_signals[i], &action, NULL) == 0);
    }
    guard_release(guard);
}

/* Restore the signals after the end of the child and its group. If a signal
 * asked for the end, this process now ends by its default action. The raised
 * signal waits until the release. */
static void guard_stop(const EndGuard *guard)
{
    (void)pthread_sigmask(SIG_BLOCK, &guard->blocked, NULL);
    for (size_t i = 0U; i < (size_t)END_SIGNALS; ++i) {
        if (guard->changed[i]) {
            (void)sigaction(end_signals[i], &guard->before[i], NULL);
        }
    }
    int number = (int)end_signal;
    end_signal = 0;
    if (number != 0) {
        cp_platform_run_cleanup();
        (void)raise(number);
    }
    guard_release(guard);
}

#if defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer)
#define POSIX_SANITIZED 1
#endif
#endif
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
#define POSIX_SANITIZED 1
#endif

#ifdef COPPERLINE_PLATFORM_LINUX
/* The C library of GNU has its own type for the name of a limit. */
#ifdef __GLIBC__
typedef __rlimit_resource_t LimitName;
#else
typedef int LimitName;
#endif

/* A limit that is lower already stays, because only root can raise it. A child
 * that ended already has no limits to set. */
static bool lower_limit(pid_t pid, LimitName resource, rlim_t bytes) // NOLINT(bugprone-easily-swappable-parameters)
{
    struct rlimit limit = {0, 0};
#ifdef COPPERLINE_TEST_FAULTS
    if (cp_test_failed_limits > 0U) {
        cp_test_failed_limits--;
        return false;
    }
#endif
    if (prlimit(pid, resource, NULL, &limit) != 0) {
        return errno == ESRCH;
    }
    limit.rlim_max = limit.rlim_max < bytes ? limit.rlim_max : bytes;
    limit.rlim_cur = limit.rlim_cur < limit.rlim_max ? limit.rlim_cur
                                                     : limit.rlim_max;
    return (bool)(prlimit(pid, resource, &limit, NULL) == 0
                  || errno == ESRCH);
}
#endif

/* A sanitizer reserves more address space than the limit, so its test programs
 * keep their own. */
static bool limit_child(pid_t pid)
{
#ifdef COPPERLINE_PLATFORM_LINUX
    if (!lower_limit(pid, RLIMIT_FSIZE, (rlim_t)CP_CHILD_MAX_FILE)) {
        return false;
    }
#ifndef POSIX_SANITIZED
    return lower_limit(pid, RLIMIT_AS,
        (rlim_t)CP_CHILD_MAX_MEMORY_MIB * (rlim_t)1048576);
#else
    return true;
#endif
#else
    (void)pid;
    return true;
#endif
}

/* The bytes that a pipe did not take yet. fd is -1 after the last one. */
typedef struct {
    int fd;
    const char *bytes;
    size_t left;
} ChildFeed;

/* A terminal and its state before the child. */
typedef struct {
    int fd;
    struct termios before;
} TerminalState;

/* input_fd is -1 for an empty input. feed is NULL if the input is complete
 * before the child starts. With terminal, the child stays in the
 * process group of this process, because only the group in the foreground can
 * read from the terminal, and it writes its messages there. */
typedef struct {
    int input_fd;
    int output_fd;
    const TerminalState *terminal;
    ChildFeed *feed;
} ChildFiles;

static bool child_files(posix_spawn_file_actions_t *actions,
                        const ChildFiles *files)
{
    const int input = files->input_fd < 0
        ? posix_spawn_file_actions_addopen(actions, STDIN_FILENO, "/dev/null",
                                           O_RDONLY, 0)
        : posix_spawn_file_actions_adddup2(actions, files->input_fd,
                                           STDIN_FILENO);
    return (bool)(input == 0
        && posix_spawn_file_actions_adddup2(actions, files->output_fd,
                                            STDOUT_FILENO) == 0
        && posix_spawn_file_actions_addopen(actions, STDERR_FILENO,
            files->terminal != NULL ? "/dev/tty" : "/dev/null", O_WRONLY, 0) == 0);
}

/* Stop a child that must not run, and reap it. */
static void drop_child(pid_t pid)
{
    (void)kill(-pid, SIGKILL);
    (void)kill(pid, SIGKILL);
    for (unsigned i = 0U; i < POSIX_READ_EINTR_MAX; ++i) {
        if (waitpid(pid, NULL, 0) == pid || errno != EINTR) {
            return;
        }
    }
}

/* mask is the signal mask of the child. */
static bool spawn_child(char *const *args, const ChildFiles *files,
                        const sigset_t *mask, pid_t *pid_out)
{
    posix_spawn_file_actions_t actions;
    posix_spawnattr_t attributes;
    if (posix_spawn_file_actions_init(&actions) != 0) {
        return false;
    }
    bool ready = posix_spawnattr_init(&attributes) == 0;
    const short flags = files->terminal != NULL
        ? (short)POSIX_SPAWN_SETSIGMASK
        : (short)(POSIX_SPAWN_SETPGROUP | POSIX_SPAWN_SETSIGMASK);
    bool ok = (bool)(ready
        && posix_spawnattr_setflags(&attributes, flags) == 0
        && posix_spawnattr_setsigmask(&attributes, mask) == 0
        && posix_spawnattr_setpgroup(&attributes, 0) == 0
        && child_files(&actions, files));
    pid_t pid = 0;
    int spawned = -1;
    if (ok) {
        spawned = posix_spawn(&pid, args[0], &actions, &attributes, args, environ);
    }
    bool clean = !ready || posix_spawnattr_destroy(&attributes) == 0;
    if (posix_spawn_file_actions_destroy(&actions) != 0) {
        clean = false;
    }
    if (spawned != 0) {
        return false;
    }
    if (!limit_child(pid) || !clean) {
        drop_child(pid);
        return false;
    }
    *pid_out = pid;
    return true;
}

/* Call this only while the leader is not reaped: its zombie keeps the number of
 * the group, so no other group can have it. Return false if the system found
 * no process that it could stop. */
static bool kill_group(pid_t pid)
{
#ifdef COPPERLINE_TEST_FAULTS
    if (cp_test_missed_group_kills > 0U) {
        /* A process that is in a fork call can miss the signal of its group. */
        cp_test_missed_group_kills--;
        (void)kill(pid, SIGKILL);
        return true;
    }
#endif
    return kill(-pid, SIGKILL) == 0;
}

typedef enum {
    CP_GROUP_EMPTY = 0,
    CP_GROUP_LIVE = 1,
    CP_GROUP_UNKNOWN = 2
} GroupState;

#ifdef COPPERLINE_PLATFORM_LINUX
typedef enum {
    CP_PROC_SKIP = 0,
    CP_PROC_LIVE = 1,
    CP_PROC_INVALID = 2
} ProcEntryResult;

static bool proc_name_numeric(const char *name)
{
    size_t digits = 0U;
    while (digits < 10U && name[digits] >= '0' && name[digits] <= '9') {
        digits++;
    }
    return (bool)(digits > 0U && name[digits] == '\0');
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool proc_path_for(const char *root, const char *name,
                          char out[CP_PATH_CAP])
{
    size_t pos = 0U;
    for (size_t i = 0U; root[i] != '\0'; ++i) {
        if (pos + 1U >= CP_PATH_CAP) {
            return false;
        }
        out[pos++] = root[i];
    }
    if (pos == 0U) {
        return false;
    }
    if (out[pos - 1U] != '/') {
        if (pos + 1U >= CP_PATH_CAP) {
            return false;
        }
        out[pos++] = '/';
    }
    for (size_t i = 0U; name[i] != '\0'; ++i) {
        if (pos + 1U >= CP_PATH_CAP) {
            return false;
        }
        out[pos++] = name[i];
    }
    static const char suffix[] = "/stat";
    for (size_t i = 0U; suffix[i] != '\0'; ++i) {
        if (pos + 1U >= CP_PATH_CAP) {
            return false;
        }
        out[pos++] = suffix[i];
    }
    out[pos] = '\0';
    return true;
}

static ProcEntryResult proc_stat_live(const char *path,
                                      unsigned long target_pgrp)
{
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        return CP_PROC_INVALID;
    }
    char buf[512];
    ssize_t got = read(fd, buf, sizeof buf - 1U);
    close_quiet(fd);
    if (got <= 0) {
        return CP_PROC_INVALID;
    }
    size_t len = (size_t)got;
    buf[len] = '\0';
    size_t close_at = 0U;
    bool saw_close = false;
    for (size_t i = 0U; i < len; ++i) {
        if (buf[i] == ')') {
            close_at = i;
            saw_close = true;
        }
    }
    if (!saw_close || close_at + 4U >= len || buf[close_at + 1U] != ' ') {
        return CP_PROC_INVALID;
    }
    char state = buf[close_at + 2U];
    size_t pos = close_at + 3U;
    if (buf[pos] != ' ') {
        return CP_PROC_INVALID;
    }
    pos++;
    size_t ppid_start = pos;
    while (pos < len && buf[pos] != ' ') {
        pos++;
    }
    if (pos == ppid_start || pos >= len || buf[pos] != ' ') {
        return CP_PROC_INVALID;
    }
    pos++;
    unsigned long pgrp = 0UL;
    size_t digits = 0U;
    while (pos < len && buf[pos] >= '0' && buf[pos] <= '9') {
        if (pgrp > (ULONG_MAX - 9UL) / 10UL) {
            return CP_PROC_INVALID;
        }
        pgrp = pgrp * 10UL + (unsigned long)(buf[pos] - '0');
        pos++;
        digits++;
    }
    if (digits == 0U || pos >= len || buf[pos] != ' ') {
        return CP_PROC_INVALID;
    }
    return (bool)(pgrp == target_pgrp && state != 'Z'
                  && state != 'X' && state != 'x')
        ? CP_PROC_LIVE : CP_PROC_SKIP;
}

static GroupState scan_dir_state(DIR *dir, const char *proc_root,
                                 unsigned long target, unsigned scan_cap, // NOLINT(bugprone-easily-swappable-parameters)
                                 unsigned *work)
{
    unsigned scanned = 0U;
    while (scanned < scan_cap && *work > 0U) {
        (*work)--;
        errno = 0;
        struct dirent *entry = readdir(dir); // NOLINT(concurrency-mt-unsafe)
        if (entry == NULL) {
            return (bool)(errno == 0) ? CP_GROUP_EMPTY : CP_GROUP_UNKNOWN;
        }
        scanned++;
        char path[CP_PATH_CAP];
        if (!proc_name_numeric(entry->d_name)) {
            continue;
        }
        if (!proc_path_for(proc_root, entry->d_name, path)) {
            return CP_GROUP_UNKNOWN;
        }
        ProcEntryResult result = proc_stat_live(path, target);
        if (result == CP_PROC_LIVE) {
            return CP_GROUP_LIVE;
        }
        if (result == CP_PROC_INVALID) {
            return CP_GROUP_UNKNOWN;
        }
    }
    return CP_GROUP_UNKNOWN;
}

static GroupState group_state_linux(pid_t pgid, const char *proc_root,
                                    unsigned scan_cap, unsigned *work)
{
    if (proc_root == NULL || proc_root[0] == '\0' || work == NULL
        || scan_cap == 0U) {
        return CP_GROUP_UNKNOWN;
    }
    DIR *dir = opendir(proc_root);
    if (dir == NULL) {
        return CP_GROUP_UNKNOWN;
    }
    GroupState state = scan_dir_state(dir, proc_root, (unsigned long)pgid,
                                      scan_cap, work);
    if (closedir(dir) != 0 && state != CP_GROUP_LIVE) {
        state = CP_GROUP_UNKNOWN;
    }
    return state;
}
#endif

static GroupState group_state(pid_t pgid, const char *proc_root,
                              unsigned scan_cap, unsigned *work)
{
#ifdef COPPERLINE_PLATFORM_LINUX
    return group_state_linux(pgid, proc_root, scan_cap, work);
#else
    (void)pgid;
    (void)proc_root;
    (void)scan_cap;
    (void)work;
    return CP_GROUP_LIVE;
#endif
}

static bool wait_budget_exhausted(uint64_t start, bool have_clock,
                                  unsigned limit_ms)
{
    if (!have_clock) {
        return false;
    }
    uint64_t now = 0U;
    if (!cp_platform_clock_ms(&now) || now < start) {
        return true;
    }
    return (bool)(now - start >= (uint64_t)limit_ms);
}

static bool wait_group_empty_with(pid_t pid, const char *proc_root,
                                  unsigned scan_cap, unsigned *work)
{
    if (work == NULL) {
        return false;
    }
    uint64_t start = 0U;
    bool have_clock = cp_platform_clock_ms(&start);
    for (unsigned i = 0U; i < POSIX_GROUP_RETRY_MAX; ++i) {
        if (kill(-pid, 0) != 0 && errno == ESRCH) {
            return true;
        }
        if (*work == 0U || wait_budget_exhausted(start, have_clock,
                                                 POSIX_GROUP_RETRY_MS)) {
            return false;
        }
        if (group_state(pid, proc_root, scan_cap, work) == CP_GROUP_EMPTY) {
            return true;
        }
        cp_platform_sleep_ms(2U);
    }
    if (kill(-pid, 0) != 0 && errno == ESRCH) {
        return true;
    }
    if (*work == 0U || wait_budget_exhausted(start, have_clock,
                                                 POSIX_GROUP_RETRY_MS)) {
        return false;
    }
    return (bool)(group_state(pid, proc_root, scan_cap, work)
                  == CP_GROUP_EMPTY);
}

static bool wait_group_empty(pid_t pid)
{
    unsigned work = POSIX_GROUP_WORK_MAX;
    return wait_group_empty_with(pid, "/proc", POSIX_PROC_SCAN_MAX, &work);
}

#ifdef COPPERLINE_PLATFORM_LINUX
#ifdef COPPERLINE_TEST_FAULTS
int cp_test_group_state(pid_t pgid, const char *proc_root,
                        unsigned scan_cap, unsigned *work);
bool cp_test_wait_group_empty(pid_t pid, const char *proc_root,
                              unsigned scan_cap);

int cp_test_group_state(pid_t pgid, const char *proc_root,
                        unsigned scan_cap, unsigned *work)
{
    return (int)group_state_linux(pgid, proc_root, scan_cap, work);
}

bool cp_test_wait_group_empty(pid_t pid, const char *proc_root,
                              unsigned scan_cap)
{
    unsigned work = POSIX_GROUP_WORK_MAX;
    return wait_group_empty_with(pid, proc_root, scan_cap, &work);
}
#endif
#endif

/* 1: the child ended and is not reaped. 0: it runs. -1: failure. */
static int child_ended(pid_t pid)
{
    siginfo_t info = {0};
#ifdef COPPERLINE_TEST_FAULTS
    uint64_t now = 0U;
    if (cp_test_late_until > 0U && cp_platform_clock_ms(&now)
        && now < cp_test_late_until) {
        cp_platform_sleep_ms(cp_test_late_end_ms);
        return 0;
    }
#endif
    if (waitid(P_PID, (id_t)pid, &info, WEXITED | WNOHANG | WNOWAIT) != 0) {
        return errno == EINTR ? 0 : -1;
    }
    return info.si_pid == pid ? 1 : 0;
}

static bool reap(pid_t pid, int *status)
{
    for (unsigned i = 0U; i < POSIX_READ_EINTR_MAX; ++i) {
        pid_t result = waitpid(pid, status, 0);
        if (result == pid) {
            return true;
        }
        if (result < 0 && errno != EINTR) {
            return false;
        }
    }
    return false;
}

/* Send the kill again. The group is empty when no process takes the signal or
 * when no live process is in it. */
static GroupState kill_and_look(pid_t pid, bool look, unsigned *work)
{
    if (!kill_group(pid)) {
        return look ? CP_GROUP_EMPTY : CP_GROUP_LIVE;
    }
    return look ? group_state(pid, "/proc", POSIX_PROC_SCAN_MAX, work)
                : CP_GROUP_LIVE;
}

/* Stop the group, then reap its leader. One signal is not sufficient on each
 * system: a process that a member starts at the same time can join the group
 * after the signal. So repeat the signal until the leader ended and no other
 * live process is in the group. Only then reap the leader, because its zombie
 * keeps the number of the group. A busy machine can need seconds to end a
 * process after the signal. */
static bool settle_group(pid_t pid, int *status)
{
    unsigned work = POSIX_SETTLE_WORK_MAX;
    unsigned unknown = 0U;
    int ended = 0;
    GroupState group = CP_GROUP_LIVE;
    uint64_t start = 0U;
    const bool have_clock = cp_platform_clock_ms(&start);
    for (unsigned i = 0U; i < POSIX_SETTLE_GROUP_MAX && group != CP_GROUP_EMPTY
                          && unknown < POSIX_UNKNOWN_MAX
                          && !wait_budget_exhausted(start, have_clock,
                                                    POSIX_SETTLE_GROUP_MS); ++i) {
        ended = ended == 1 ? 1 : child_ended(pid);
        if (ended < 0) {
            return false;
        }
        group = kill_and_look(pid, ended == 1, &work);
        unknown += group == CP_GROUP_UNKNOWN ? 1U : 0U;
        if (group != CP_GROUP_EMPTY) {
            cp_platform_sleep_ms(2U);
        }
    }
    return (bool)(ended == 1 && reap(pid, status) && wait_group_empty(pid));
}

/* Stop one child that shares the process group of this process. It first gets
 * the time to restore the terminal. */
static bool settle_single(pid_t pid, int *status)
{
    int ended = child_ended(pid);
    if (ended == 0) {
        (void)kill(pid, SIGTERM);
    }
    for (unsigned i = 0U; i < POSIX_SETTLE_MAX && ended == 0; ++i) {
        cp_platform_sleep_ms(2U);
        ended = child_ended(pid);
    }
    if (ended == 0) {
        (void)kill(pid, SIGKILL);
    }
    return (bool)(ended >= 0 && reap(pid, status));
}

typedef struct {
    pid_t pid;
    unsigned timeout_ms;
    uint64_t start;
    int exit_code;
    int output_fd;
    size_t out_cap;
    bool terminal;
    ChildFeed *feed;
} WaitState;

/* Give the pipe as many bytes as it can take now. This process keeps the other
 * end of the pipe open, so there is no signal when the child ends first. */
static void feed_child(ChildFeed *feed)
{
    for (unsigned i = 0U; i < (unsigned)POSIX_FEED_MAX && feed != NULL
                          && feed->fd >= 0; ++i) {
        const ssize_t got = feed->left == 0U ? 0
            : write(feed->fd, feed->bytes, feed->left);
        if (got > 0) {
            feed->bytes += got;
            feed->left -= (size_t)got;
        } else if (feed->left > 0U && errno == EAGAIN) {
            return;
        } else if (feed->left == 0U || errno != EINTR) {
            /* The child finds the end of its input. */
            close_quiet(feed->fd);
            feed->fd = -1;
        }
    }
}

static int wait_tick(const WaitState *wait)
{
    struct stat info = {0};
    feed_child(wait->feed);
    if (fstat(wait->output_fd, &info) != 0 || !S_ISREG(info.st_mode)
        || info.st_size < 0) {
        return -1;
    }
    if ((unsigned long long)info.st_size >= (unsigned long long)wait->out_cap) {
        return 3;
    }
    int ended = child_ended(wait->pid);
    if (ended != 0) {
        return ended;
    }
    uint64_t now = 0U;
    if (!cp_platform_clock_ms(&now) || now < wait->start) {
        return -1;
    }
    if (now - wait->start >= (uint64_t)wait->timeout_ms
        || end_signal != 0 || cp_platform_interrupted()) {
        return 0;
    }
    cp_platform_sleep_ms(2U);
    return 2;
}

static int wait_loop(const WaitState *wait)
{
    unsigned ticks = wait->timeout_ms / 2U + 4U;
    for (unsigned tick = 0U; tick < ticks; ++tick) {
        int step = wait_tick(wait);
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
    int outcome = wait_loop(wait);
    if (wait->terminal ? !settle_single(pid, &status)
                       : !settle_group(pid, &status)) {
        return CP_SPAWN_FAILED;
    }
    switch (outcome) {
    case 0: return CP_SPAWN_TIMEOUT;
    case 1: return wait_result(wait, status);
    case 3: return CP_SPAWN_TOO_LARGE;
    default: return CP_SPAWN_FAILED;
    }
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
        ssize_t got = read_bounded_retry(fd, out + used, (size_t)info.st_size - used);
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

/* A child that was stopped can leave the echo of the terminal off. In the
 * background, the terminal belongs to another process group. A change of its
 * mode is then wrong, and SIGTTOU would stop this process. */
static bool terminal_back(const TerminalState *terminal)
{
    return (bool)(terminal == NULL || tcgetpgrp(terminal->fd) != getpgrp()
        || tcsetattr(terminal->fd, TCSANOW, &terminal->before) == 0);
}

/* Run the child to its end. This does not close the files. */
static CpSpawnResult run_child(const SpawnRequest *r, const ChildFiles *files)
{
    /* Too large for the stack. One child runs at a time. */
    static char storage[POSIX_MAX_ARGS][CP_PATH_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    char *args[POSIX_MAX_ARGS + 1];
    pid_t pid = 0;
    EndGuard guard;
    cp_platform_process_add();
    if (!copy_args(storage, args, r->argv) || !guard_block(&guard)) {
        return CP_SPAWN_FAILED;
    }
    /* The terminal must be set back before the signals are released, because one
     * of them can end this process. */
    if (!spawn_child(args, files, &guard.mask, &pid)) {
        (void)terminal_back(files->terminal);
        guard_release(&guard);
        return CP_SPAWN_FAILED;
    }
    guard_start(&guard);
    WaitState wait = {pid, r->timeout_ms, 0U, 0, files->output_fd, r->out_cap,
                      files->terminal != NULL, files->feed};
    if (!cp_platform_clock_ms(&wait.start)) {
        wait.start = UINT64_MAX;
    }
    CpSpawnResult result = wait_child(pid, &wait);
    if (!terminal_back(files->terminal)) {
        result = CP_SPAWN_FAILED;
    }
    guard_stop(&guard);
    if (result == CP_SPAWN_OK || result == CP_SPAWN_EXIT) {
        CpSpawnResult read_res = read_capture(files->output_fd, r->out,
                                              r->out_cap, r->out_len);
        if (read_res != CP_SPAWN_OK) {
            result = read_res;
        }
    }
    *r->exit_code = wait.exit_code;
    return result;
}

CpSpawnResult cp_platform_spawn_capture(const char *const *argv, unsigned timeout_ms,
    const char *project_root, const char *library_root,
    char *out, size_t out_cap, size_t *out_len, int *exit_code)
{
    const SpawnRequest request = {argv, timeout_ms, out, out_cap, out_len,
                                  exit_code};
    if (!request_ok(&request, CP_CHILD_MAX_TIMEOUT_MS)) {
        return CP_SPAWN_FAILED;
    }
    int fd = create_capture_fd(project_root, library_root);
    if (fd < 0) {
        return CP_SPAWN_FAILED;
    }
    const ChildFiles files = {-1, fd, NULL, NULL};
    CpSpawnResult result = run_child(&request, &files);
    close_quiet(fd);
    return result;
}

/* Move the file away from the standard streams. No child gets it by accident. */
static int private_fd(int fd)
{
    const int moved = fd < 0
        ? -1 : fcntl(fd, F_DUPFD_CLOEXEC, STDERR_FILENO + 1);
    close_quiet(fd);
    return moved;
}

#ifdef COPPERLINE_PLATFORM_LINUX
/* The file has exactly these bytes. */
static bool same_content(int fd, const char *bytes, size_t length)
{
    char block[POSIX_COMPARE_MAX];
    struct stat info = {0};
    size_t at = 0U;
    bool same = (bool)(fstat(fd, &info) == 0
                       && (unsigned long long)info.st_size == length);
    while (same && at < length) {
        const size_t rest = length - at;
        const size_t part = rest < sizeof block ? rest : sizeof block;
        same = (bool)(pread(fd, block, part, (off_t)at) == (ssize_t)part
                      && memcmp(block, &bytes[at], part) == 0);
        at += part;
    }
    return same;
}

/* The kernel can have more seals on the file, for example F_SEAL_EXEC with the
 * setting vm.memfd_noexec=1. */
static bool has_seals(int fd, int seals) // NOLINT(bugprone-easily-swappable-parameters)
{
    const int got = fcntl(fd, F_GET_SEALS);
    return (bool)(got >= 0 && ((unsigned)got & (unsigned)seals)
                              == (unsigned)seals);
}

/* A file in memory that has the bytes, at its start. Each program of this user
 * can open it below /proc, also while this function runs. So nobody can change
 * the file after the seal, and the function reads it again after the seal. */
static int create_sealed_fd(const char *input, size_t length)
{
    const int seals = F_SEAL_WRITE | F_SEAL_GROW | F_SEAL_SHRINK | F_SEAL_SEAL;
    CpPlatformFile file = {-1, NULL, true, {0}};
    file.fd = private_fd(memfd_create("copperline-input",
                                      MFD_CLOEXEC | MFD_ALLOW_SEALING));
    if (file.fd < 0) {
        return -1;
    }
    bool good = (bool)(cp_platform_file_write(&file, input, length) == CP_FILE_OK
                       && lseek(file.fd, 0, SEEK_SET) == 0);
#ifdef COPPERLINE_TEST_FAULTS
    run_fs_hook(CP_TEST_FS_INPUT_SEAL);
#endif
    good = (bool)(good && fcntl(file.fd, F_ADD_SEALS, seals) == 0
                  && has_seals(file.fd, seals)
                  && same_content(file.fd, input, length));
    if (!good) {
        close_quiet(file.fd);
        return -1;
    }
    return file.fd;
}
#endif

#ifdef POSIX_INPUT_PIPE
/* A pipe has no name. feed gets the end that takes the bytes. */
static int create_input_pipe(const char *input, size_t length, ChildFeed *feed)
{
    int ends[2] = {-1, -1};
    if (pipe(ends) != 0) {
        return -1;
    }
    ends[0] = private_fd(ends[0]);
    ends[1] = private_fd(ends[1]);
    const int flags = ends[1] < 0 ? -1 : fcntl(ends[1], F_GETFL);
    if (ends[0] < 0 || flags < 0
        || fcntl(ends[1], F_SETFL, flags | O_NONBLOCK) != 0) {
        close_quiet(ends[0]);
        close_quiet(ends[1]);
        return -1;
    }
    feed->fd = ends[1];
    feed->bytes = input;
    feed->left = length;
    return ends[0];
}
#endif

static int create_input(const char *input, size_t length, ChildFeed *feed)
{
#ifdef COPPERLINE_PLATFORM_LINUX
#ifdef POSIX_INPUT_PIPE
    if (cp_test_input_pipe) {
        return create_input_pipe(input, length, feed);
    }
#endif
    (void)feed;
    return create_sealed_fd(input, length);
#else
    return create_input_pipe(input, length, feed);
#endif
}

static CpSpawnResult run_with_input(const SpawnRequest *r, const char *input,
                                    size_t length, const TerminalState *terminal)
{
    if (input == NULL) {
        return CP_SPAWN_FAILED;
    }
    CpSpawnResult result = CP_SPAWN_FAILED;
    ChildFeed feed = {-1, NULL, 0U};
    ChildFiles files = {-1, -1, terminal, &feed};
    files.input_fd = create_input(input, length, &feed);
    if (files.input_fd >= 0) {
        files.output_fd = create_capture_fd(NULL, NULL);
        if (files.output_fd >= 0) {
            result = run_child(r, &files);
        }
    }
    close_quiet(feed.fd);
    close_quiet(files.input_fd);
    close_quiet(files.output_fd);
    return result;
}

CpSpawnResult cp_platform_spawn_input(const char *const *argv, unsigned timeout_ms,
    const char *input, size_t input_len,
    char *out, size_t out_cap, size_t *out_len, int *exit_code)
{
    const SpawnRequest request = {argv, timeout_ms, out, out_cap, out_len,
                                  exit_code};
    return request_ok(&request, CP_MAX_TIMEOUT_MS)
        ? run_with_input(&request, input, input_len, NULL) : CP_SPAWN_FAILED;
}

static int open_terminal(void)
{
    return open("/dev/tty", O_RDWR | O_NOCTTY | O_CLOEXEC);
}

/* A process in the background stops when it reads from its terminal. */
bool cp_platform_has_terminal(void)
{
    const int fd = open_terminal();
    const bool ready = (bool)(fd >= 0 && tcgetpgrp(fd) == getpgrp());
    close_quiet(fd);
    return ready;
}

/* The terminal can take no bytes while a person holds its output. */
bool cp_platform_terminal_write(const char *data, size_t len)
{
    enum { PAUSE_MS = 10, PAUSES = CP_TERMINAL_TIMEOUT_MS / PAUSE_MS };
    size_t offset = 0U;
    unsigned pauses = 0U;
    if (data == NULL || !cp_platform_has_terminal()) {
        return false;
    }
    const int fd = open("/dev/tty", O_WRONLY | O_NOCTTY | O_CLOEXEC | O_NONBLOCK);
    bool good = (bool)(fd >= 0);
    while (good && offset < len) {
        const ssize_t part = write_chunk_retry(fd, data + offset, len - offset);
        if (part > 0) {
            offset += (size_t)part;
            pauses = 0U;
        } else {
            good = (bool)((part == 0 || errno == EAGAIN)
                          && pauses < (unsigned)PAUSES);
            pauses++;
            cp_platform_sleep_ms((unsigned)PAUSE_MS);
        }
    }
    close_quiet(fd);
    return good;
}

CpSpawnResult cp_platform_spawn_terminal(const char *const *argv, unsigned timeout_ms,
    const char *input, size_t input_len,
    char *out, size_t out_cap, size_t *out_len, int *exit_code)
{
    const SpawnRequest request = {argv, timeout_ms, out, out_cap, out_len,
                                  exit_code};
    TerminalState terminal;
    if (!request_ok(&request, CP_TERMINAL_TIMEOUT_MS)
        || !cp_platform_has_terminal()) {
        return CP_SPAWN_FAILED;
    }
    terminal.fd = open_terminal();
    const bool known = (bool)(terminal.fd >= 0
                              && tcgetattr(terminal.fd, &terminal.before) == 0);
    const CpSpawnResult result = known
        ? run_with_input(&request, input, input_len, &terminal)
        : CP_SPAWN_FAILED;
    close_quiet(terminal.fd);
    return result;
}

/* The files that only an administrator can change */

bool cp_platform_ssh_keygen(char out[CP_PATH_CAP])
{
    return cp_copy(out, CP_PATH_CAP, "/usr/bin/ssh-keygen");
}

/* /etc is a link on macOS. */
bool cp_platform_approvers(char out[CP_PATH_CAP])
{
#ifdef __APPLE__
    return cp_copy(out, CP_PATH_CAP, "/private/etc/copperline/approvers");
#else
    return cp_copy(out, CP_PATH_CAP, "/etc/copperline/approvers");
#endif
}

/* The object is not a link, owner owns it, and its mode does not let a group
 * or others write to it. On Linux, the mode also shows the largest right of an
 * access control list. */
static bool entry_protected(const char *path, uid_t owner, bool directory)
{
    struct stat info = {0};
    return (bool)(lstat(path, &info) == 0
        && (directory ? S_ISDIR(info.st_mode) : S_ISREG(info.st_mode))
        && info.st_uid == owner
        && (info.st_mode & (mode_t)(S_IWGRP | S_IWOTH)) == 0);
}

/* Whose files are safe, and if the system must also say that this process
 * cannot write: a capability or an access control list can give more than the
 * mode shows. */
typedef struct {
    uid_t owner;
    bool ask;
} Protection;

static bool part_protected(const char *path, const Protection *rule,
                           bool directory)
{
    return (bool)(entry_protected(path, rule->owner, directory)
                  && (!rule->ask
                      || faccessat(AT_FDCWD, path, W_OK, AT_EACCESS) != 0));
}

/* Check each directory from the top, and then the file. A directory that
 * passes keeps its entries, so no user can change the path after its check.
 * The first skip characters are not checked. */
static bool path_protected(const char *path, size_t skip,
                           const Protection *rule)
{
    char part[CP_PATH_CAP] = {0};
    size_t i = 0U;
    if (!cp_text_is_path(path) || path[0] != '/') {
        return false;
    }
    for (; path[i] != '\0'; ++i) {
        if (i >= skip && path[i] == '/'
            && !part_protected(i == 0U ? "/" : part, rule, true)) {
            return false;
        }
        part[i] = path[i];
    }
    return (bool)(i > 1U && path[i - 1U] != '/'
                  && part_protected(part, rule, false));
}

/* Root can change each file. Thus nothing is protected from root. */
bool cp_platform_protected(const char *path)
{
    const Protection rule = {0, true};
    return (bool)(geteuid() != 0 && getuid() != 0
                  && path_protected(path, 0U, &rule));
}

#ifdef COPPERLINE_TEST_FAULTS
bool cp_test_path_protected(const char *base, const char *path, unsigned owner);

/* The rules for another owner, below a directory that the test trusts. */
bool cp_test_path_protected(const char *base, const char *path, unsigned owner)
{
    const Protection rule = {(uid_t)owner, false};
    size_t skip = 0U;
    while (skip < (size_t)CP_PATH_CAP && base[skip] != '\0'
           && base[skip] == path[skip]) {
        skip++;
    }
    return (bool)(base[skip] == '\0'
                  && path_protected(path, skip, &rule));
}
#endif
