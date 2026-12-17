// SPDX-License-Identifier: GPL-2.0-only WITH Linux-syscall-note
#include "platform.h"
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <spawn.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifdef DARWIN_GROUP_CHECK
#include <sys/sysctl.h>
#include <sys/proc.h>
#endif
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

/* POSIX owns this declaration. The single-threaded launcher never writes through it. */
extern char **environ; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

int file_state(const char *path)
{
    struct stat info;
    if (!path || !*path) {
        return -1;
    }
    if (lstat(path, &info) != 0) {
        return errno == ENOENT ? 0 : -1;
    }
    if (S_ISLNK(info.st_mode) && stat(path, &info) != 0) {
        return -1;
    }
    return S_ISREG(info.st_mode) ? 1 : -1;
}

bool canonical(Path out, const char *path)
{
    char resolved[PATH_MAX];
    return out && printable(path) && realpath(path, resolved) && printable(resolved)
        && copy(out, CAP, resolved);
}

bool new_directory(const char *path)
{
    return (bool)(absolute(path) && mkdir(path, 0700) == 0);
}

bool workspace(Path out)
{
    char pattern[] = "/tmp/c-cpp-XXXXXX";
    return out && mkdtemp(pattern) && canonical(out, pattern);
}

bool environment(const char *key, const char *value)
{
    // Only the single host thread updates the environment before spawn.
    return key && value && setenv(key, value, 1) == 0; // NOLINT(concurrency-mt-unsafe)
}

bool clock_ms(uint64_t *now)
{
    struct timespec ts = {0};
    if (!now || clock_gettime(CLOCK_MONOTONIC, &ts) != 0 || ts.tv_sec < 0
        || (uint64_t)ts.tv_sec > (UINT64_MAX - 999U) / 1000U
        || ts.tv_nsec < 0 || ts.tv_nsec >= 1000000000L) {
        return false;
    }
    *now = (uint64_t)ts.tv_sec * 1000U + (uint64_t)ts.tv_nsec / 1000000U;
    return true;
}

bool change_dir(const char *path)
{
    return absolute(path) && chdir(path) == 0;
}

#ifdef DARWIN_GROUP_CHECK
/* Darwin ignores zombies when signalling a group. Only accept EPERM if the
 * complete group consists of our already exited, unreaped child. */
static bool only_exited_leader(pid_t pid)
{
    int query[] = {CTL_KERN, KERN_PROC, KERN_PROC_PGRP, pid};
    struct kinfo_proc members[2] = {0};
    size_t bytes = sizeof members;
    return sysctl(query, 4U, members, &bytes, NULL, 0) == 0
        && bytes == sizeof members[0] && members[0].kp_proc.p_pid == pid
        && members[0].kp_proc.p_stat == SZOMB;
}
#endif

static bool monitor(pid_t pid, unsigned seconds)
{
    if (pid <= 0 || !seconds || seconds > 300U) {
        return false;
    }
    /* Short trial processes use finer polling than compilers and test suites. */
    unsigned hz = seconds == 60U ? 1000U : 50U;
    const struct timespec delay = {0, seconds == 60U ? 1000000L : 20000000L};
    bool finished = false;
    uint64_t start = 0;
    bool timed = clock_ms(&start);
    for (unsigned tick = 0; timed && tick < seconds * hz; ++tick) {
        siginfo_t info = {0};
        int rc = waitid(P_PID, (id_t)pid, &info, WEXITED | WNOHANG | WNOWAIT);
        int wait_error = rc < 0 ? errno : 0;
        if (wait_error == ECHILD) {
            return false;
        }
        uint64_t now = 0;
        if (!clock_ms(&now) || now < start || now - start >= (uint64_t)seconds * 1000U) {
            break;
        }
        if (rc == 0 && info.si_pid == pid) {
            finished = true;
            break;
        }
        if ((rc < 0 && wait_error != EINTR) || (nanosleep(&delay, NULL) && errno != EINTR)) {
            break;
        }
    }
    /* Keep the leader unreaped until its group is stopped. This prevents PID reuse. */
    bool stopped = (bool)(kill(-pid, SIGKILL) == 0 || errno == ESRCH);
#ifdef DARWIN_GROUP_CHECK
    if (!stopped && finished && errno == EPERM) {
        stopped = only_exited_leader(pid);
    }
#endif
    if (!stopped) {
        perror(finished ? "Cannot confirm process group cleanup after exit" : "Cannot stop running process group");
    }
    for (unsigned tick = 0; tick < 50U; ++tick) {
        int status = 0;
        pid_t result = waitpid(pid, &status, WNOHANG);
        if (result == pid) {
            return stopped && finished && WIFEXITED(status) && WEXITSTATUS(status) == 0;
        }
        if ((result < 0 && errno != EINTR) || (nanosleep(&delay, NULL) && errno != EINTR)) {
            break;
        }
    }
    return false;
}

static bool spawn(char *argv[MAX_ARGS], const char *log, unsigned seconds)
{
    posix_spawn_file_actions_t actions;
    posix_spawnattr_t attr;
    if (posix_spawn_file_actions_init(&actions) != 0) {
        return false;
    }
    bool ready = posix_spawnattr_init(&attr) == 0;
    pid_t pid = 0;
    bool started = ready && posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETPGROUP) == 0
        && posix_spawnattr_setpgroup(&attr, 0) == 0
        && posix_spawn_file_actions_addopen(&actions, 0, "/dev/null", O_RDONLY, 0) == 0
        && posix_spawn_file_actions_addopen(&actions, 1, log,
                                             O_WRONLY | O_CREAT | O_APPEND | O_NOFOLLOW, 0600) == 0
        && posix_spawn_file_actions_adddup2(&actions, 1, 2) == 0
        && posix_spawn(&pid, argv[0], &actions, &attr, argv, environ) == 0;
    bool ok = !ready || posix_spawnattr_destroy(&attr) == 0;
    if (posix_spawn_file_actions_destroy(&actions) != 0) {
        ok = false;
    }
    return started && monitor(pid, seconds) && ok;
}

bool launch(const Args *args, const char *log, unsigned seconds)
{
    if (!args || !absolute(log) || seconds == 0 || seconds > 300U) {
        return false;
    }
    Path storage[MAX_ARGS];
    char *argv[MAX_ARGS] = {0};
    if (!program(storage[0], args->v[0])) {
        return false;
    }
    argv[0] = storage[0];
    for (size_t i = 1; i < MAX_ARGS; ++i) {
        if (!args->v[i]) {
            return spawn(argv, log, seconds);
        }
        if (!copy(storage[i], CAP, args->v[i])) {
            return false;
        }
        argv[i] = storage[i];
    }
    return false;
}
