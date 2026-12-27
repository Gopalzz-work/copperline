/* Measure the time to open a board and to answer questions about it.
 * Usage: copperline-board-speed panel <new-board>    write the 500-part panel
 *        copperline-board-speed open <board>         open the board one time
 *        copperline-board-speed ask <board> <reply>  ask about each object
 *        copperline-board-speed check <directory>    do all three with limits
 * The times are in microseconds. The check uses the processor time, so that the
 * other work of a test machine does not change the result. The C library of
 * Windows gives the elapsed time instead. The limits are those of the Phase 2
 * specification: 1 s to open the panel, and 10 ms for an answer. A sanitizer
 * makes each access to memory slower, so a build with one has limits that are
 * five times larger, opens the panel fewer times and asks fewer questions. The
 * check and the command panel print the limits of the build. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../src/board.h"
#include "../src/board_index.h"
#include "../src/board_inspect.h"
#include "../src/cp_limits.h"
#include "../src/text.h"
#include "board_index_helpers.h"

/* GCC and MSVC define a name for a sanitizer. Clang has __has_feature. */
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
#define SANITIZER 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer) \
    || __has_feature(memory_sanitizer) || __has_feature(undefined_behavior_sanitizer)
#define SANITIZER 1
#endif
#endif

enum {
    MAX_SAMPLES = 24000,
#ifdef SANITIZER
    MAX_EACH = 500,
    OPENS = 10,
    LIMIT_FACTOR = 5,
#else
    MAX_EACH = 4000,
    OPENS = 20,
    LIMIT_FACTOR = 1,
#endif
    OPEN_LIMIT_US = 1000000 * LIMIT_FACTOR,
    ANSWER_LIMIT_US = 10000 * LIMIT_FACTOR
};

#ifdef SANITIZER
static const char build_name[] = "sanitizer";
#else
static const char build_name[] = "normal";
#endif

/* The answers of one kind of question. */
typedef struct {
    const char *name;
    size_t count;
    long largest;
} Samples;

static char panel[PANEL_CAP];
static double times[MAX_SAMPLES];
static CpBoardWorkspace board;
static CpBoardIndex board_index;
static CpBoardResult result;
static bool processor_time = false;

static double now_us(void)
{
    struct timespec t = {0};
    if (processor_time) {
        return (double)clock() * 1e6 / (double)CLOCKS_PER_SEC;
    }
    if (timespec_get(&t, TIME_UTC) != TIME_UTC) {
        return -1.0;
    }
    return (double)t.tv_sec * 1e6 + (double)t.tv_nsec / 1e3;
}

static int compare_times(const void *left, const void *right)
{
    double a = *(const double *)left;
    double b = *(const double *)right;
    return (a > b) - (a < b);
}

/* Print the times and return the 95th percentile, or -1 without a time. */
static double report(const Samples *samples)
{
    if (samples->count == 0U) {
        return -1.0;
    }
    qsort(times, samples->count, sizeof times[0], compare_times);
    size_t rank = (samples->count * 95U + 99U) / 100U;
    printf("{\"what\": \"%s\", \"samples\": %zu, \"p50_us\": %.0f, \"p95_us\": %.0f, "
           "\"max_us\": %.0f, \"largest_reply_bytes\": %ld}\n", samples->name,
           samples->count, times[samples->count / 2U], times[rank - 1U],
           times[samples->count - 1U], samples->largest);
    return times[0] < 0.0 ? -1.0 : times[rank - 1U];
}

/* Open, read and index the board, as the first question does. */
static double open_board(const char *path)
{
    double start = now_us();
    cp_error_clear(&result.error);
    if (!cp_board_workspace_open_indexed(&board, path, 0U, &result.error)) {
        fprintf(stderr, "%s\n", result.error.message);
        return -1.0;
    }
    if (!cp_board_read(board.data, board.len, NULL, &result.info, &result.error)
        || !cp_board_index_build(&board_index, &board, &result.error)) {
        fprintf(stderr, "%s\n", result.error.message);
        cp_board_workspace_release(&board);
        return -1.0;
    }
    result.path = path;
    result.opened = true;
    result.bytes = board.len;
    result.hash = board.hash;
    return now_us() - start;
}

static bool answer(Samples *samples, const CpBoardQuestion *question, FILE *out)
{
    long longest = question->limit == 0U ? (long)CP_BOARD_REPLY_BYTES
        : (long)CP_BOARD_REPLY_MAX_BYTES;
    CpSink sink;
    cp_sink_file(&sink, out);
    double start = now_us();
    if (samples->count >= (size_t)MAX_SAMPLES || fseek(out, 0L, SEEK_SET) != 0
        || !cp_board_answer(&result, &board_index, question, &sink) || fflush(out) != 0) {
        return false;
    }
    times[samples->count] = now_us() - start;
    samples->count++;
    long bytes = ftell(out);
    if (bytes > samples->largest) {
        samples->largest = bytes;
    }
    if (bytes <= 0L || bytes > longest) {
        fprintf(stderr, "The reply for '%s' has %ld bytes.\n", question->text, bytes);
        return false;
    }
    return true;
}

/* Write the name that a user types for this object. */
static bool name_object(CpBoardAsk ask, uint32_t i, char *text, size_t cap)
{
    if (ask == CP_BOARD_ASK_NET) {
        return cp_board_text_copy(&board_index, board_index.nets[i].name, text, cap);
    }
    const CpBoardPad *pad = &board_index.pads[i];
    uint32_t part = ask == CP_BOARD_ASK_PART ? i : pad->footprint;
    if (!cp_board_text_copy(&board_index, board_index.footprints[part].reference, text, cap)
        || ask == CP_BOARD_ASK_PART) {
        return ask == CP_BOARD_ASK_PART;
    }
    size_t len = strlen(text);
    if (len + 1U >= cap) {
        return false;
    }
    text[len] = '.';
    return cp_board_text_copy(&board_index, pad->number, text + len + 1U, cap - len - 1U);
}

/* Ask about each object, or about at most MAX_EACH objects of a large board. */
static bool ask_all(CpBoardAsk ask, uint32_t limit, FILE *out)
{
    static const char *const names[] = {"", "part", "pad", "net"};
    static const char *const long_names[] = {"", "part, long", "pad, long", "net, long"};
    char text[CP_NAME_CAP * 2];
    Samples samples = {limit == 0U ? names[ask] : long_names[ask], 0U, 0L};
    uint32_t count = ask == CP_BOARD_ASK_NET ? board_index.net_count
        : (ask == CP_BOARD_ASK_PAD ? board_index.counts.pads : board_index.counts.footprints);
    uint32_t step = (count + (uint32_t)MAX_EACH - 1U) / (uint32_t)MAX_EACH;
    for (uint32_t i = 0U; i < count; i += step) {
        CpBoardQuestion question = {ask, text, 0U, limit};
        if (!name_object(ask, i, text, sizeof text) || !answer(&samples, &question, out)) {
            fprintf(stderr, "No answer for %s %u.\n", samples.name, (unsigned)i);
            return false;
        }
    }
    double p95 = report(&samples);
    return (bool)(p95 >= 0.0 && p95 <= (double)ANSWER_LIMIT_US);
}

static int ask_board(const char *path, const char *reply)
{
    static const CpBoardAsk asks[] = {CP_BOARD_ASK_PART, CP_BOARD_ASK_PAD, CP_BOARD_ASK_NET};
    bool ok = true;
    if (open_board(path) < 0.0) {
        return 1;
    }
    FILE *out = fopen(reply, "wb");
    for (size_t i = 0U; out != NULL && i < 6U && ok; ++i) {
        ok = ask_all(asks[i / 2U], i % 2U == 0U ? 0U : 100000U, out);
    }
    if (out == NULL || fclose(out) != 0 || remove(reply) != 0) {
        ok = false;
    }
    cp_board_workspace_release(&board);
    return ok ? 0 : 1;
}

static int write_panel(const char *path)
{
    size_t len = panel_write(panel, sizeof panel);
    printf("{\"what\": \"limits\", \"build\": \"%s\", \"open_us\": %d, \"answer_us\": %d}\n",
           build_name, OPEN_LIMIT_US, ANSWER_LIMIT_US);
    return len > 0U && file_write(path, panel, len) ? 0 : 1;
}

static int check_all(const char *directory)
{
    char path[CP_PATH_CAP];
    char reply[CP_PATH_CAP];
    Samples samples = {"open the panel", 0U, 0L};
    processor_time = true;
    if (snprintf(path, sizeof path, "%s/board-speed.kicad_pcb", directory) <= 0
        || snprintf(reply, sizeof reply, "%s/board-speed.json", directory) <= 0
        || write_panel(path) != 0) {
        return 1;
    }
    for (int i = 0; i < OPENS; ++i) {
        double time = open_board(path);
        if (time < 0.0) {
            return 1;
        }
        cp_board_workspace_release(&board);
        times[samples.count] = time;
        samples.count++;
    }
    double p95 = report(&samples);
    if (p95 < 0.0 || p95 > (double)OPEN_LIMIT_US || ask_board(path, reply) != 0) {
        return 1;
    }
    return puts("PASS unit_board_speed") == EOF ? 1 : 0;
}

int main(int argc, char **argv)
{
    cp_board_info_init(&result.info);
    if (argc == 3 && strcmp(argv[1], "panel") == 0) {
        return write_panel(argv[2]);
    }
    if (argc == 3 && strcmp(argv[1], "open") == 0) {
        double time = open_board(argv[2]);
        return time < 0.0 || printf("%.0f\n", time) < 0 ? 1 : 0;
    }
    if (argc == 4 && strcmp(argv[1], "ask") == 0) {
        return ask_board(argv[2], argv[3]);
    }
    return argc == 3 && strcmp(argv[1], "check") == 0 ? check_all(argv[2]) : 2;
}
