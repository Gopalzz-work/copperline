/* Measure the time of one operation in the process that runs it: from the
 * request to the complete report, without a pipe and without a process start.
 * The first line is the request that fills the session. Then there is one line
 * for each sample: the microseconds, the exit status, the digest of the report
 * and the work of the session. With run, start another program and write the
 * peak resident memory of the largest process of it, in KiB, to the error
 * output. It is a test program and is not installed. */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include "../src/native.h"

enum { REPORT_CAP = 8388608, MAX_SAMPLES = 10000, RUN_SECONDS = 60 };

static char report[REPORT_CAP];

static bool now_us(int64_t *out)
{
    struct timespec t = {0};
    if (clock_gettime(CLOCK_MONOTONIC, &t) != 0) {
        return false;
    }
    *out = (int64_t)t.tv_sec * 1000000 + t.tv_nsec / 1000;
    return true;
}

static bool sample(const CpNativeRequest *request)
{
    int64_t start = 0;
    int64_t end = 0;
    CpNative *n = cp_native();
    CpSink sink;
    CpSha256 hash;
    char digest[CP_SHA256_CAP];
    cp_sink_buffer(&sink, report, sizeof report);
    if (!now_us(&start)) {
        return false;
    }
    const CpStatus status = cp_native_run(n, request);
    const bool written = cp_native_report_write(n, &sink);
    if (!now_us(&end) || !written || cp_sink_overflowed(&sink)) {
        return false;
    }
    cp_sha256_init(&hash);
    cp_sha256_update(&hash, report, sink.len);
    cp_sha256_final(&hash, digest);
    const CpSessionWork *work = &n->session->work;
    return printf("%lld %d %s %zu %zu %zu %zu %llu\n", (long long)(end - start),
                  (int)status, digest, work->files_parsed, work->files_reused,
                  work->installations_checked, work->installations_reused,
                  work->processes) > 0;
}

static bool read_request(int argc, char **argv, CpNativeRequest *request)
{
    (void)memset(request, 0, sizeof *request);
    if (argc < 6) {
        return false;
    }
    request->session.project = argv[1];
    request->session.full = strcmp(argv[3], "full") == 0;
    if (strcmp(argv[4], "lookup") == 0 && argc == 6) {
        request->kind = CP_NATIVE_LOOKUP;
        request->name = argv[5];
        return true;
    }
    if (argc < 7) {
        return false;
    }
    request->sheet = argv[5];
    request->reference = argv[6];
    if (strcmp(argv[4], "value") == 0 && argc == 8) {
        request->kind = CP_NATIVE_VALUE;
        request->value = argv[7];
        return true;
    }
    request->kind = CP_NATIVE_BLOCK;
    return strcmp(argv[4], "block") == 0 && argc == 7;
}

/* This process is small, so its own memory does not hide that of the program. */
static int run_program(char **argv)
{
    const pid_t child = fork();
    if (child == 0) {
        /* The limit stays after the start of the program. */
        (void)alarm(RUN_SECONDS);
        (void)execv(argv[0], argv);
        _exit(127);
    }
    int status = 0;
    struct rusage usage;
    if (child < 0 || waitpid(child, &status, 0) != child
        || getrusage(RUSAGE_CHILDREN, &usage) != 0) {
        return 126;
    }
#ifdef __APPLE__
    const long kib = usage.ru_maxrss / 1024;
#else
    const long kib = usage.ru_maxrss;
#endif
    return fprintf(stderr, "peak_rss_kib %ld\n", kib) > 0 && WIFEXITED(status)
        ? WEXITSTATUS(status) : 126;
}

int main(int argc, char **argv)
{
    if (argc > 2 && strcmp(argv[1], "run") == 0) {
        return run_program(&argv[2]);
    }
    CpNativeRequest request;
    char *end = NULL;
    const long count = argc > 2 ? strtol(argv[2], &end, 10) : 0;
    if (!read_request(argc, argv, &request) || count < 1 || count > MAX_SAMPLES
        || end == NULL || *end != '\0') {
        (void)fputs("Usage: copperline-session-bench <project> <samples> warm|full\n"
                    "    (lookup <net> | value <sheet> <reference> <value> | block <sheet> <reference>)\n"
                    "or: copperline-session-bench run <program> [<argument>...]\n",
                    stderr);
        return 2;
    }
    for (long i = 0; i <= count; ++i) {
        if (!sample(&request)) {
            return 1;
        }
    }
    return 0;
}
