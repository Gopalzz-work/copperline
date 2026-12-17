/* Linux CI adapter. Time one cold importer process, not the Bun harness. */
#include <stdio.h>

/* The hosted Linux build explicitly selects wait4 with KiB RSS accounting. */
#if !defined(HAVE_LINUX_WAIT4)
int main(void)
{
    return fputs("Cold process timing requires Linux wait4 and KiB RSS accounting.\n", stderr) < 0 ? 1 : 2;
}
#else
#include <stdint.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static int64_t monotonic_us(void)
{
    struct timespec t = {0};
    if (clock_gettime(CLOCK_MONOTONIC, &t) != 0 || t.tv_sec < 0
        || t.tv_sec > (INT64_MAX - 999999) / 1000000) {
        return -1;
    }
    return t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

int main(int argc, char **argv)
{
    if (argc != 2 || (strcmp(argv[1], "./baseline/importer") != 0
                      && strcmp(argv[1], "./candidate/importer") != 0)) {
        return 2;
    }
    if (freopen("fixture.json", "rb", stdin) == NULL) {
        return 2;
    }
    const int64_t start = monotonic_us();
    if (start < 0) {
        return 1;
    }
    const pid_t pid = fork();
    if (pid == 0) {
        if (alarm(5U) != 0U || execl(argv[1], argv[1], (char *)NULL) == -1) {
            _exit(127);
        }
    }
    int status = 0;
    struct rusage usage = {0};
    if (pid < 0 || wait4(pid, &status, 0, &usage) != pid) {
        return 1;
    }
    const int64_t end = monotonic_us();
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0 || end <= start || usage.ru_maxrss <= 0) {
        return 1;
    }
    /* The child's alarm bounds both CPU counters. Linux reports peak RSS in KiB. */
    const long cpu = (usage.ru_utime.tv_sec + usage.ru_stime.tv_sec) * 1000000L
                     + usage.ru_utime.tv_usec + usage.ru_stime.tv_usec;
    const int written = dprintf(STDERR_FILENO, "%lld %ld %ld\n", (long long)(end - start),
                                cpu, usage.ru_maxrss);
    return written > 0 ? 0 : 1;
}
#endif
