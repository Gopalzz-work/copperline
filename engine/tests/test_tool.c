#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/board.h"
#include "../src/board_args.h"
#include "../src/board_request.h"
#include "../src/command_storage.h"
#include "../src/guide_cli.h"
#include "../src/layout_obligation_file.h"
#include "../src/mcp_server.h"
#include "../src/obligation_check.h"
#include "../src/platform/platform.h"
#include "../src/refusal.h"
#include "../src/request_cli.h"
#include "../src/text.h"
#include "../src/tool_call.h"
#include "../src/tool_run.h"
#include "../src/tool_server.h"
#include "../src/tool_table.h"
#include "../src/view_canvas.h"
#include "../src/view_report.h"

/* The tools of the parts in the MCP server, with scripted streams and a
 * scripted clock. The board is a fixture, and KiCad is not necessary. */

#define VERSION "\"io.modelcontextprotocol/protocolVersion\":\"2026-07-28\""
#define CLIENT "\"io.modelcontextprotocol/clientCapabilities\":"
#define META "\"_meta\":{" VERSION "," CLIENT "{}}"
#define TASK_META "\"_meta\":{" VERSION "," CLIENT "{\"extensions\":{\"io.modelcontextprotocol/tasks\":{}}}}"
#define REQUEST(id, method, params) \
    "{\"jsonrpc\":\"2.0\",\"id\":" id ",\"method\":\"" method "\",\"params\":{" params "}}\n"
#define CALL(id, name, arguments) \
    REQUEST(id, "tools/call", "\"name\":\"" name "\",\"arguments\":" arguments "," META)
#define TASK_CALL(id, name, arguments) \
    REQUEST(id, "tools/call", "\"name\":\"" name "\",\"arguments\":" arguments "," TASK_META)
#define TASK(id, method, run) \
    REQUEST(id, "tasks/" method, "\"taskId\":\"" run "\"," TASK_META)
#define PLAIN(id, method) "{\"jsonrpc\":\"2.0\",\"id\":" id ",\"method\":\"" method "\"}\n"
#define PLAIN_CALL(id, name, arguments) \
    REQUEST(id, "tools/call", "\"name\":\"" name "\",\"arguments\":" arguments)
#define INITIALIZE(version) \
    REQUEST("\"i\"", "initialize", "\"protocolVersion\":\"" version "\",\"capabilities\":{},\"clientInfo\":{\"name\":\"test\",\"version\":\"1\"}")
#define READY "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"}\n"
#define CANCEL(id) \
    "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/cancelled\",\"params\":{\"requestId\":" id "}}\n"
#define BOARD "\"board\":\"all-objects.kicad_pcb\""
#define COUNTS "{" BOARD "}"
#define PICTURE "{" BOARD ",\"picture\":true,\"size\":400}"
/* The clock starts at 1000 ms, and the ID has this time. */
#define RUN(number) "run-0000000003e8-" number
#define OF_RUN(number) "{\"run_id\":\"" RUN(number) "\"}"

enum { MAX_STEPS = 100, OUTPUT_CAP = 4194304 };

/* A busy step arrives only while a command runs. advance moves the clock when
 * the step arrives. A busy step does not arrive in the first hold polls. */
typedef struct {
    const char *text;
    bool busy;
    uint64_t advance;
} Step;

typedef struct {
    Step steps[MAX_STEPS];
    size_t count;
    size_t at;
    size_t offset;
    uint64_t now;
    size_t length;
    size_t polls;
    size_t hold;
} Script;

static CpMcpServer server; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpMcpConfig config; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static Script script; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char output[OUTPUT_CAP + 1]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char other[OUTPUT_CAP + 1]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static int failures; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char desk[CP_PATH_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static void check(bool condition, const char *label, const char *detail)
{
    if (!condition) {
        failures++;
        (void)fprintf(stderr, "FAIL %s: %s\n%.3000s\n", label, detail, output);
    }
}

static CpStreamStatus script_read(void *context, char *buffer, size_t cap, bool wait,
                                  size_t *got)
{
    Script *s = (Script *)context;
    const Step *step = &s->steps[s->at];
    s->polls += wait ? 0U : 1U;
    if (s->at >= s->count) {
        return wait ? CP_STREAM_END : CP_STREAM_EMPTY;
    }
    if (!wait && (!step->busy || s->polls <= s->hold)) {
        return CP_STREAM_EMPTY;
    }
    if (s->offset == 0U) {
        s->now += step->advance;
    }
    size_t length = strlen(step->text) - s->offset;
    *got = length < cap ? length : cap;
    memcpy(buffer, step->text + s->offset, *got);
    s->offset += *got;
    if (*got == length) {
        s->offset = 0U;
        s->at++;
    }
    return *got == 0U ? CP_STREAM_EMPTY : CP_STREAM_DATA;
}

static bool script_write(void *context, const char *data, size_t len)
{
    Script *s = (Script *)context;
    if (s->length + len > (size_t)OUTPUT_CAP) {
        return false;
    }
    memcpy(&output[s->length], data, len);
    s->length += len;
    output[s->length] = '\0';
    return true;
}

static bool script_clock(void *context, uint64_t *now)
{
    *now = ((const Script *)context)->now;
    return true;
}

static void begin(void)
{
    memset(&script, 0, sizeof script);
    script.now = 1000U;
    output[0] = '\0';
    config.time_limit_ms = 10000U;
    config.report_limit = (size_t)CP_MCP_DEFAULT_REPORT_LIMIT;
    config.extension = &cp_tool_extension;
    config.tools = NULL;
}

static void idle(const char *text)
{
    script.steps[script.count++] = (Step){text, false, 0U};
}

/* The message comes after a pause. */
static void later(const char *text, uint64_t advance)
{
    script.steps[script.count++] = (Step){text, false, advance};
}

static void busy(const char *text, uint64_t advance)
{
    script.steps[script.count++] = (Step){text, true, advance};
}

static void run(const char *label)
{
    const CpMcpIo io = {script_read, script_write, script_clock, &script};
    check(cp_mcp_server_run(&server, &config, &io) == 0, label, "exit");
}

static bool has(const char *needle)
{
    return (bool)(strstr(output, needle) != NULL);
}

static size_t count_of(const char *needle)
{
    size_t count = 0U;
    for (const char *at = strstr(output, needle); at != NULL; at = strstr(at + 1, needle)) {
        count++;
    }
    return count;
}

/* The text of the answer with this ID after its ID, up to the line end. */
static size_t answer(const char *id, char *out, size_t cap)
{
    char start[64];
    (void)snprintf(start, sizeof start, "{\"jsonrpc\":\"2.0\",\"id\":%s,", id);
    const char *from = strstr(output, start);
    const char *end = from == NULL ? NULL : strchr(from, '\n');
    size_t length = end == NULL ? 0U : (size_t)(end - from) - strlen(start);
    out[0] = '\0';
    if (end != NULL && length < cap) {
        memcpy(out, from + strlen(start), length);
        out[length] = '\0';
    }
    return length;
}

static bool answer_has(const char *id, const char *needle)
{
    (void)answer(id, other, sizeof other);
    return (bool)(strstr(other, needle) != NULL);
}

/* Each triggered refusal has all its members, and none is empty (L6). */
static bool refused_with(const char *id, const char *reason, const char *object,
                         const char *measured)
{
    static const char *const names[] = {"reason", "object", "measured"};
    const char *const values[] = {reason, object, measured};
    static const char *const others[] = {"check", "limit", "message", "recovery"};
    char text[512];
    bool good = answer_has(id, "\"isError\":true");
    for (size_t i = 0U; i < 3U; ++i) {
        (void)snprintf(text, sizeof text, "\"%s\":\"%s\"", names[i], values[i]);
        good = good && answer_has(id, text);
    }
    for (size_t i = 0U; i < 4U; ++i) {
        (void)snprintf(text, sizeof text, "\"%s\":\"", others[i]);
        good = good && answer_has(id, text);
        (void)snprintf(text, sizeof text, "\"%s\":\"\"", others[i]);
        good = good && !answer_has(id, text);
    }
    return good && !answer_has(id, "\":\"none\"") && !answer_has(id, "\":\"internal\"");
}

static void test_direct(void)
{
    begin();
    idle(CALL("1", "inspect_board", COUNTS));
    busy("", 1999U);
    run("direct");
    check(answer_has("1", "copperline.board-inspect.v1") && !has("run_id"), "direct",
          "a call below two seconds has its report");
}

/* The result of a run is the same as the direct answer. */
static void test_detach(void)
{
    static char direct[65536]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    begin();
    idle(CALL("1", "inspect_board", COUNTS));
    run("detach");
    check(answer("1", direct, sizeof direct) > 100U, "detach", "direct answer");
    begin();
    idle(CALL("1", "inspect_board", COUNTS) CALL("2", "inspect_board", "{" BOARD ",\"part\":\"R1\"}"));
    busy("", 2000U);
    busy(CALL("3", "inspect_run", OF_RUN("1")) CALL("4", "inspect_run", OF_RUN("2")), 500U);
    idle(CALL("5", "inspect_run", OF_RUN("1")) CALL("6", "inspect_run", OF_RUN("2")));
    run("detach");
    check(answer_has("1", "\"run_id\":\"" RUN("1") "\"") && answer_has("1", "\"state\":\"running\""),
          "detach", "the running call becomes a run");
    check(answer_has("2", "\"run_id\":\"" RUN("2") "\"") && answer_has("2", "\"state\":\"queued\""),
          "detach", "the waiting call becomes a run");
    check(answer_has("3", "\"state\":\"running\"") && answer_has("3", "\"ran_ms\":2500")
          && answer_has("3", "\"time_left_ms\":7500") && answer_has("3", "\"poll_ms\":1000"),
          "detach", "state while it runs");
    check(answer_has("4", "\"state\":\"queued\"") && answer_has("4", "\"waited_ms\":2500"),
          "detach", "state while it waits");
    (void)answer("5", other, sizeof other);
    check(strcmp(other, direct) == 0, "detach", "the result is the direct answer");
    check(answer_has("6", "\"selection\""), "detach", "the second result");
    check(count_of("\"id\":1,") == 1U && count_of("\"id\":2,") == 1U, "detach",
          "each call has one answer");
}

static void test_cancel(void)
{
    begin();
    idle(CALL("1", "inspect_board", COUNTS) CALL("2", "inspect_board", COUNTS)
         CALL("3", "inspect_board", COUNTS));
    busy("", 2000U);
    busy(CALL("4", "cancel_run", OF_RUN("1")) CALL("5", "cancel_run", OF_RUN("2")), 0U);
    idle(CALL("6", "inspect_run", OF_RUN("1")) CALL("7", "inspect_run", OF_RUN("2"))
         CALL("8", "inspect_run", OF_RUN("3")) CALL("9", "cancel_run", OF_RUN("3"))
         CALL("10", "inspect_run", "{\"run_id\":\"run-1\"}")
         CALL("11", "cancel_run", "{\"run_id\":\"" RUN("4") "\"}"));
    run("cancel");
    check(answer_has("4", "\"state\":\"stopping\""), "cancel", "the running call");
    check(answer_has("5", "\"state\":\"cancelled\""), "cancel", "the waiting call");
    check(refused_with("6", "run_cancelled", RUN("1"), "cancelled"), "cancel", "a cancelled run has no result");
    check(refused_with("7", "run_cancelled", RUN("2"), "cancelled"), "cancel", "a cancelled waiting run");
    check(answer_has("5", "\"waited_ms\":2000,\"ran_ms\":0"), "cancel",
          "a run that did not start did not work");
    check(answer_has("8", "copperline.board-inspect.v1"), "cancel", "the next run is complete");
    check(answer_has("9", "\"state\":\"completed\""), "cancel", "a complete run stays complete");
    check(refused_with("10", "run_not_found", "run-1", "0 found")
          && refused_with("11", "run_not_found", RUN("4"), "0 found"), "cancel", "an unknown run");
    /* The cancellation of the protocol still works for a call without a run. */
    begin();
    idle(CALL("1", "view_board", PICTURE) CALL("2", "inspect_board", COUNTS));
    busy(CANCEL("1"), 0U);
    run("cancel");
    check(!has("\"id\":1,") && answer_has("2", "copperline.board-inspect.v1"), "cancel",
          "notifications/cancelled");
}

/* A stopped command gives no report, and the next one has no data of it. */
static void test_cancel_at_each_poll(void)
{
    static char expected[262144]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    begin();
    idle(CALL("2", "view_board", PICTURE));
    run("each poll");
    check(answer("2", expected, sizeof expected) > 1000U, "each poll", "picture");
    size_t polls = script.polls;
    check(polls >= 4U && polls < 200U, "each poll", "number of polls");
    for (size_t hold = 0U; hold < polls; ++hold) {
        begin();
        idle(CALL("1", "view_board", PICTURE) CALL("2", "view_board", PICTURE));
        busy(CANCEL("1"), 0U);
        script.hold = hold;
        run("each poll");
        (void)answer("2", other, sizeof other);
        check(!has("\"id\":1,") && strcmp(other, expected) == 0, "each poll",
              "the next call is not changed");
    }
}

static void test_time_limit(void)
{
    begin();
    idle(CALL("1", "inspect_board", COUNTS) CALL("2", "inspect_board", COUNTS));
    busy("", 2000U);
    busy("", 8000U);
    idle(CALL("3", "inspect_run", OF_RUN("1")) CALL("4", "inspect_run", OF_RUN("2")));
    run("time limit");
    check(refused_with("3", "run_time_limit", "inspect_board", "10000 ms and not complete")
          && answer_has("3", "\"code\":6"), "time limit",
          "a run ends at the limit");
    check(answer_has("4", "copperline.board-inspect.v1"), "time limit",
          "the next run has its own limit");
    begin();
    config.time_limit_ms = 1000U;
    idle(CALL("1", "inspect_board", COUNTS));
    busy("", 1000U);
    run("time limit");
    check(refused_with("1", "run_time_limit", "inspect_board", "1000 ms and not complete")
          && !has("run_id"), "time limit",
          "a limit below two seconds");
}

/* Fill each slot with a result. The time after it is 1000 ms + 32 * 2000 ms. */
static void fill_slots(void)
{
    begin();
    for (int i = 0; i < (int)CP_RUN_COUNT; ++i) {
        idle(CALL("1", "inspect_board", COUNTS));
        busy("", 2000U);
    }
}

static void test_slots(void)
{
    /* Each long call gets an ID. The oldest result that the client has goes
     * first, and then the oldest result. */
    fill_slots();
    idle(CALL("2", "inspect_run", OF_RUN("5")) CALL("3", "inspect_run", OF_RUN("3")));
    for (int i = 0; i < 3; ++i) {
        idle(CALL("1", "inspect_board", COUNTS));
        busy("", 2000U);
    }
    idle(CALL("4", "inspect_run", OF_RUN("3")) CALL("5", "inspect_run", OF_RUN("5"))
         CALL("6", "inspect_run", OF_RUN("1")) CALL("7", "inspect_run", OF_RUN("2"))
         CALL("8", "inspect_run", OF_RUN("35")));
    run("slots");
    check(count_of("\"id\":1,") == (size_t)CP_RUN_COUNT + 3U
          && count_of("\"ran_ms\":2000") == (size_t)CP_RUN_COUNT + 3U, "slots",
          "each long call has an ID");
    check(answer_has("4", "run_not_found") && answer_has("5", "run_not_found"), "slots",
          "the results that the client has go first");
    check(answer_has("6", "run_not_found") && answer_has("7", "copperline.board-inspect.v1")
          && answer_has("8", "copperline.board-inspect.v1"), "slots", "then the oldest result");
    /* After ten minutes, a new run takes the place of the oldest one, also if the
     * client read a later one. */
    fill_slots();
    idle(CALL("6", "inspect_run", OF_RUN("7")));
    /* The first run ended at 3000 ms, and the second one at 5000 ms. */
    later(CALL("2", "inspect_board", COUNTS), 603000U - 65000U);
    busy("", 1999U);
    busy("", 1U);
    idle(CALL("3", "inspect_run", OF_RUN("1")) CALL("4", "inspect_run", OF_RUN("33"))
         CALL("5", "inspect_run", OF_RUN("7")));
    run("slots");
    check(answer_has("3", "run_not_found"), "slots", "the oldest run is gone");
    check(answer_has("2", RUN("33")), "slots", "the new run");
    check(answer_has("5", "copperline.board-inspect.v1"), "slots", "the others stay");
}

static void test_full_queue(void)
{
    /* All messages arrive while the first call works. */
    static const char call[] = CALL("%d", "inspect_board", COUNTS);
    static char all[65536]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    size_t used = 0U;
    for (int i = 0; i <= (int)CP_MCP_MAX_PENDING; ++i) {
        const char *mark = strstr(call, "%d");
        used += (size_t)snprintf(&all[used], sizeof all - used, "%.*s%d%s", (int)(mark - call),
                                 call, 100 + i, mark + 2);
    }
    begin();
    idle(CALL("99", "inspect_board", COUNTS));
    busy(all, 0U);
    run("full queue");
    check(answer_has("100", "\"isError\":false") && answer_has("115", "\"isError\":false"),
          "full queue", "the others");
    check(refused_with("116", "too_many_calls", "inspect_board", "17 calls that wait")
          && answer_has("116", "\"limit\":\"16 calls that wait\""), "full queue", "the refusal");
}

/* Commands that break the rules for a report */

static int fill(CpSink *out, const char *unit, size_t count)
{
    cp_sink_text(out, "{\"a\":\"");
    for (size_t i = 0U; i < count; ++i) {
        cp_sink_text(out, unit);
    }
    cp_sink_text(out, "\"}\n");
    return 0;
}

static int largest_run(int argc, char **argv, CpSink *out)
{
    (void)argc;
    (void)argv;
    return fill(out, "x", (size_t)CP_TOOL_REPLY_MAX - 9U);
}

static int large_run(int argc, char **argv, CpSink *out)
{
    (void)argc;
    (void)argv;
    return fill(out, "x", (size_t)CP_TOOL_REPLY_MAX - 8U);
}

/* 3 bytes that count as 6 */
static int wide_run(int argc, char **argv, CpSink *out)
{
    (void)argc;
    (void)argv;
    return fill(out, "\xe5\x90\x8d", 3000U);
}

static int broken_run(int argc, char **argv, CpSink *out)
{
    (void)argc;
    (void)argv;
    cp_sink_text(out, "{\"a\":}\n");
    return 0;
}

static int open_run(int argc, char **argv, CpSink *out)
{
    (void)argc;
    (void)argv;
    cp_sink_text(out, "{\"a\":1}");
    return 0;
}

static int silent_run(int argc, char **argv, CpSink *out)
{
    (void)argc;
    (void)argv;
    (void)out;
    return 1;
}

#define STUB(name, function, slow) \
    {name, "Test", "Test.", CP_TOOL_COMMAND, "test", function, NULL, NULL, 0U, NULL, 0U, false, slow}

static void test_reports(void)
{
    static const CpTool stubs[] = {
        STUB("largest", largest_run, false), STUB("large", large_run, false),
        STUB("wide", wide_run, false), STUB("broken", broken_run, false),
        STUB("open", open_run, false), STUB("silent", silent_run, false),
        STUB("slow", largest_run, true)
    };
    static const CpTool *const table[] = {
        &stubs[0], &stubs[1], &stubs[2], &stubs[3], &stubs[4], &stubs[5], &stubs[6], NULL
    };
    begin();
    config.tools = table;
    idle(CALL("1", "largest", "{}") CALL("2", "large", "{}") CALL("3", "wide", "{}")
         CALL("4", "broken", "{}") CALL("5", "open", "{}") CALL("6", "silent", "{}")
         CALL("7", "slow", "{}") CALL("8", "missing", "{}"));
    run("reports");
    check(answer_has("1", "xxxx") && answer_has("1", "\"isError\":false"), "reports",
          "the largest report");
    check(refused_with("2", "reply_too_large", "large", "16001 bytes") && !answer_has("2", "xxxx"),
          "reports", "one byte more");
    check(refused_with("3", "reply_too_large", "wide", "18009 bytes"), "reports",
          "letters outside ASCII count two times");
    check(refused_with("4", "no_report", "broken", "no complete JSON report")
          && refused_with("5", "no_report", "open", "no complete JSON report")
          && refused_with("6", "no_report", "silent", "no complete JSON report"), "reports",
          "a wrong report");
    check(answer_has("7", "\"state\":\"queued\"") && answer_has("7", "\"waited_ms\":0"), "reports",
          "a slow tool has an ID at once");
    check(answer_has("8", "\"code\":-32602"), "reports",
          "an unknown tool");
}

#ifdef _WIN32
/* A program that reads the directory and does not permit another one to write. */
static HANDLE hold_desk(void)
{
    return CreateFileA(desk, FILE_LIST_DIRECTORY | SYNCHRONIZE,
        FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS, NULL);
}

static DWORD WINAPI release_later(LPVOID context)
{
    Sleep(200U);
    return CloseHandle((HANDLE)context) != 0 ? 0U : 1U;
}

/* The first call uses all waits. */
static int held_run(int argc, char **argv, CpSink *out)
{
    CpDirRef dir;
    HANDLE holder = hold_desk();
    (void)argc;
    (void)argv;
    check(holder != INVALID_HANDLE_VALUE && !cp_platform_dir_open(&dir, desk)
          && CloseHandle(holder) != 0, "waits", "a directory that stays held");
    cp_sink_text(out, "{}\n");
    return 0;
}

/* The next call waits again. */
static int released_run(int argc, char **argv, CpSink *out)
{
    CpDirRef dir;
    HANDLE holder = hold_desk();
    HANDLE thread = CreateThread(NULL, 0U, release_later, holder, 0U, NULL);
    (void)argc;
    (void)argv;
    check(holder != INVALID_HANDLE_VALUE && thread != NULL
          && cp_platform_dir_open(&dir, desk) && cp_platform_dir_close(&dir), "waits",
          "a new operation has its own waits");
    check(thread != NULL && WaitForSingleObject(thread, 5000U) == WAIT_OBJECT_0
          && CloseHandle(thread) != 0, "waits", "thread");
    cp_sink_text(out, "{}\n");
    return 0;
}

static void test_waits(void)
{
    static const CpTool stubs[] = {
        STUB("held", held_run, false), STUB("released", released_run, false)
    };
    static const CpTool *const table[] = {&stubs[0], &stubs[1], NULL};
    begin();
    config.tools = table;
    idle(CALL("1", "held", "{}") CALL("2", "released", "{}"));
    run("waits");
    check(answer_has("1", "\"isError\":false") && answer_has("2", "\"isError\":false"), "waits",
          "two operations of one server");
}
#endif

/* Requests in a directory that the test can change */

#define ASK(id, reason) \
    CALL(id, "request_decision", "{\"board\":\"b.kicad_pcb\",\"action\":\"approve\",\"reason\":\"" reason "\"}")

static size_t files(const char *suffix)
{
    static char names[CP_REQUEST_MAX + 1][CP_NAME_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    char path[CP_PATH_CAP];
    size_t count = 0U;
    check(cp_path_join(path, desk, "b.requests")
          && cp_platform_list_matching(path, suffix, names, (size_t)CP_REQUEST_MAX + 1U, &count)
              == CP_SCAN_OK, "requests", "the directory");
    return count;
}

/* Remove the requests of an earlier run of this test. */
static void clear_requests(void)
{
    char path[CP_PATH_CAP];
    char name[32];
    for (unsigned i = 1U; i <= (unsigned)CP_REQUEST_MAX; ++i) {
        (void)snprintf(name, sizeof name, "b.requests/%04u.json", i);
        check(cp_path_join(path, desk, name), "requests", "path");
        (void)remove(path);
    }
}

static void copy_board(void)
{
    static char data[262144]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    char path[CP_PATH_CAP];
    check(cp_path_join(path, config.root, "all-objects.kicad_pcb"), "requests", "path");
    FILE *in = fopen(path, "rb");
    check(cp_path_join(path, desk, "b.kicad_pcb"), "requests", "path");
    FILE *out = fopen(path, "wb");
    size_t size = in == NULL ? 0U : fread(data, 1U, sizeof data, in);
    check(size > 0U && size < sizeof data && out != NULL
          && fwrite(data, 1U, size, out) == size, "requests", "copy");
    check(in != NULL && fclose(in) == 0 && out != NULL && fclose(out) == 0, "requests", "close");
}

/* A stopped request never adds a second file for the same request, and it never
 * leaves a part of a file. */
static void test_stopped_request(void)
{
    static CpMcpConfig before; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    before = config;
    clear_requests();
    copy_board();
    (void)cp_copy(config.root, sizeof config.root, desk);
    begin();
    idle(ASK("1", "first"));
    run("stopped request");
    check(answer_has("1", "engineer_required") && files(".json") == 1U, "stopped request", "one");
    begin();
    idle(ASK("1", "first"));
    run("stopped request");
    size_t polls = script.polls;
    check(answer_has("1", "\"repeated\":true") && polls >= 4U && polls < 100U,
          "stopped request", "number of polls");
    for (size_t hold = 0U; hold < polls; ++hold) {
        begin();
        idle(ASK("1", "first"));
        busy(CANCEL("1"), 0U);
        script.hold = hold;
        run("stopped request");
        check(!has("\"id\":1,") && files(".json") == 1U, "stopped request", "no second file");
    }
    for (size_t hold = 0U; hold < polls + 8U; ++hold) {
        size_t old = files(".json");
        begin();
        idle(ASK("1", "second"));
        busy(CANCEL("1"), 0U);
        script.hold = hold;
        run("stopped request");
        check(files(".json") <= 2U && files(".json") >= old && files(".new") == 0U,
              "stopped request", "one complete file or none");
    }
    config = before;
}

static void test_pictures(void)
{
    begin();
    idle(CALL("1", "view_board", PICTURE) CALL("2", "view_board", "{" BOARD "}"));
    busy("", 2000U);
    idle(CALL("3", "inspect_run", OF_RUN("1")) CALL("4", "inspect_run", OF_RUN("2"))
         CALL("5", "view_board", "{" BOARD ",\"picture\":true,\"size\":401}"));
    busy("", 2000U);
    idle(CALL("6", "inspect_run", OF_RUN("1")) CALL("7", "inspect_run", OF_RUN("3")));
    run("pictures");
    check(answer_has("3", "\"type\":\"image\"") && answer_has("3", "\"mimeType\":\"image/png\""),
          "pictures", "the picture of a run");
    check(answer_has("4", "\"picture\":null") && !answer_has("4", "\"type\":\"image\""),
          "pictures", "a call without a picture");
    check(!answer_has("6", "\"type\":\"image\"") && answer_has("6", "newer picture"), "pictures",
          "only the newest picture stays");
    check(answer_has("7", "\"type\":\"image\""), "pictures", "the newest picture");
}

static void test_tasks(void)
{
    begin();
    idle(TASK_CALL("1", "inspect_board", COUNTS) TASK_CALL("2", "inspect_board", COUNTS));
    busy("", 2000U);
    busy(TASK("3", "get", RUN("1")) TASK("4", "cancel", RUN("2")) TASK("5", "get", RUN("2")), 0U);
    idle(TASK("6", "get", RUN("1")) TASK("7", "get", RUN("9")) TASK("8", "update", RUN("1"))
         REQUEST("9", "tasks/get", "\"taskId\":\"" RUN("1") "\"," META)
         REQUEST("10", "tasks/get", "\"taskId\":\"" RUN("1") "\",\"other\":1," TASK_META)
         REQUEST("11", "tasks/list", TASK_META)
         REQUEST("12", "tasks/get", "\"taskId\":7," TASK_META)
         CALL("13", "inspect_run", OF_RUN("1")));
    run("tasks");
    check(answer_has("1", "\"resultType\":\"task\"") && answer_has("1", "\"status\":\"working\"")
          && answer_has("1", "\"taskId\":\"" RUN("1") "\""), "tasks", "the call gives a task");
    check(answer_has("3", "\"status\":\"working\"") && !answer_has("3", "\"structuredContent\""),
          "tasks", "a task that works");
    check(answer_has("4", "\"resultType\":\"complete\""), "tasks", "cancel");
    check(answer_has("5", "\"status\":\"cancelled\""), "tasks", "a cancelled task");
    check(answer_has("6", "\"status\":\"completed\"")
          && answer_has("6", "copperline.board-inspect.v1"), "tasks", "the result");
    check(answer_has("7", "\"code\":-32602"), "tasks", "an unknown task");
    check(answer_has("8", "\"resultType\":\"complete\""), "tasks", "update");
    check(answer_has("9", "\"code\":-32021") && answer_has("9", "\"requiredCapabilities\""),
          "tasks", "a client without the extension");
    check(answer_has("10", "\"code\":-32602"), "tasks", "an unknown parameter");
    check(answer_has("11", "\"code\":-32601"), "tasks", "an unknown method");
    check(answer_has("12", "\"code\":-32602"), "tasks", "an ID that is no text");
    check(answer_has("13", "copperline.board-inspect.v1"), "tasks", "a task is also a run");
}

static void test_revisions(void)
{
    static char modern[131072]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    begin();
    idle(REQUEST("1", "server/discover", META) REQUEST("2", "tools/list", META));
    run("revisions");
    check(answer_has("1", "\"io.modelcontextprotocol/tasks\":{}"), "revisions", "capability");
    size_t length = answer("2", modern, sizeof modern);
    check(length > 1000U && length < sizeof modern, "revisions", "list");
    check(answer_has("2", "\"name\":\"read_guide\""), "revisions", "a tool of a part");
    begin();
    idle(INITIALIZE("2025-11-25") READY PLAIN("2", "tools/list")
         PLAIN_CALL("3", "inspect_board", "{}") PLAIN("4", "tasks/get")
         PLAIN_CALL("5", "approve", "{}"));
    run("revisions");
    check(!has("io.modelcontextprotocol/tasks"), "revisions", "an older revision has no tasks");
    check(answer_has("3", "\"reason\":\"missing_argument\""), "revisions",
          "wrong arguments are a tool error");
    check(answer_has("4", "\"code\":-32601"), "revisions", "tasks/get in an older revision");
    check(answer_has("5", "\"code\":-32602") && answer_has("5", "request_decision"), "revisions",
          "approve");
    begin();
    idle(INITIALIZE("2025-06-18") READY PLAIN_CALL("3", "inspect_board", "{}"));
    run("revisions");
    check(answer_has("3", "\"code\":-32602"), "revisions",
          "wrong arguments are a protocol error in the oldest revision");
    begin();
    config.extension = NULL;
    idle(REQUEST("1", "server/discover", META) REQUEST("2", "tools/list", META)
         CALL("3", "inspect_board", COUNTS) TASK("4", "get", RUN("1")));
    run("revisions");
    check(!has("\"name\":\"inspect_board\"") && count_of("\"inputSchema\"") == 11U
          && !has("io.modelcontextprotocol/tasks\":{"), "revisions", "a server without parts");
    check(answer_has("3", "\"code\":-32602") && answer_has("4", "\"code\":-32601"), "revisions",
          "calls to a server without parts");
}

#define FOUR "\"x\",\"x\",\"x\",\"x\","
#define MANY "[" FOUR FOUR FOUR FOUR "\"x\"]"

static void test_arguments(void)
{
    static char text[16384]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    static char name[8000]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    begin();
    idle(CALL("1", "inspect_board", "{" BOARD ",\"approve\":true}")
         CALL("2", "inspect_board", "{\"board\":7}")
         CALL("3", "inspect_board", "{\"board\":\"../all-objects.kicad_pcb\"}")
         CALL("4", "inspect_board", "{\"board\":\"a//b.kicad_pcb\"}")
         CALL("5", "view_board", "{" BOARD ",\"objects\":\"x\"}")
         CALL("6", "view_board", "{" BOARD ",\"objects\":[1]}")
         CALL("7", "view_board", "{" BOARD ",\"picture\":\"yes\"}")
         CALL("8", "view_board", "{" BOARD ",\"picture\":false}")
         CALL("9", "inspect_board", "{" BOARD ",\"limit\":1.5}")
         CALL("10", "inspect_board", "[]"));
    idle(REQUEST("11", "tools/call", "\"name\":\"read_guide\"," META)
         CALL("12", "view_board", "{" BOARD ",\"objects\":[]}")
         CALL("13", "inspect_board", "{" BOARD ",\"list\":\"nets\",\"limit\":1}"));
    memset(name, 'n', sizeof name - 1U);
    (void)snprintf(text, sizeof text,
        CALL("14", "inspect_board", "{" BOARD ",\"net\":\"%s\",\"part\":\"%.900s\"}"), name, name);
    idle(text);
    run("arguments");
    check(refused_with("1", "invalid_argument", "approve",
                       "an argument that this tool does not have"), "arguments", "an unknown name");
    check(refused_with("2", "invalid_argument", "board", "a number"), "arguments",
          "a number for a path");
    check(refused_with("3", "path_escape", "board", "../all-objects.kicad_pcb"), "arguments",
          "a path outside the root");
    check(refused_with("4", "invalid_path", "board", "a//b.kicad_pcb"), "arguments",
          "an empty name");
    check(refused_with("5", "invalid_argument", "objects", "a string")
          && refused_with("6", "invalid_argument", "objects", "a number"), "arguments", "a list");
    check(refused_with("7", "invalid_argument", "picture", "a string"), "arguments", "a flag");
    check(answer_has("8", "\"picture\":null"), "arguments", "a flag that is false");
    check(refused_with("9", "usage", "--limit", "1.5"), "arguments", "a fraction");
    check(answer_has("10", "\"code\":-32602"), "arguments", "arguments that are no object");
    check(answer_has("11", "copperline.agent-guide.v1"), "arguments", "no arguments");
    check(answer_has("12", "copperline.board-view.v1"), "arguments", "an empty list");
    check(answer_has("13", "\"next\":1"), "arguments", "a page");
    check(refused_with("14", "arguments_too_long", "net", "more than 8191 bytes"), "arguments",
          "too many bytes");
    begin();
    (void)snprintf(text, sizeof text, CALL("1", "inspect_board", "{\"board\":\"%.128s\"}"), name);
    idle(text);
    idle(CALL("2", "inspect_board", "{}") CALL("3", "inspect_board", "{\"board\":\"\"}")
         CALL("4", "inspect_board", "{" BOARD ",\"\":1}")
         CALL("5", "view_board", "{" BOARD ",\"objects\":" MANY "}"));
    run("arguments");
    (void)snprintf(text, sizeof text, "%.124s...", name);
    check(refused_with("1", "limit_exceeded", "board", text), "arguments", "a long name");
    check(refused_with("2", "missing_argument", "board", "no value"), "arguments", "no board");
    check(refused_with("3", "invalid_path", "board", "an empty path"), "arguments", "empty path");
    check(refused_with("4", "invalid_argument", "an empty name",
                       "an argument that this tool does not have"), "arguments", "no name");
    check(refused_with("5", "invalid_argument", "objects", "more than 16 entries")
          && answer_has("5", "\"limit\":\"16 entries\""), "arguments", "a long list");
    begin();
    idle(CALL("1", "inspect_run", "{\"run_id\":\"\"}") CALL("2", "cancel_run", "{\"run_id\":\"\"}"));
    run("arguments");
    check(refused_with("1", "run_not_found", "an empty text", "0 found")
          && refused_with("2", "run_not_found", "an empty text", "0 found"), "arguments",
          "an empty run ID");
}

/* True if the text names each tool that writes, in the order of the table, and no
 * other tool. */
static bool names_writers(const char *text, const CpTool *const *tools, size_t count)
{
    char expected[1024];
    CpText out;
    size_t writers = 0U;
    size_t at = 0U;
    cp_text_init(&out, expected, sizeof expected);
    for (size_t i = 0U; i < count; ++i) {
        writers += tools[i]->writes ? 1U : 0U;
    }
    cp_text_add(&out, " and only ");
    for (size_t i = 0U; i < count; ++i) {
        if (tools[i]->writes) {
            cp_text_add(&out, at == 0U ? "" : at + 1U == writers ? " and " : ", ");
            cp_text_add(&out, tools[i]->name);
            at++;
        }
    }
    cp_text_add(&out, " write new files. ");
    return (bool)(!out.failed && writers > 1U && strstr(text, expected) != NULL);
}

/* An agent reads in the instructions which tools write. */
static void test_writers(void)
{
    enum { MOST_TOOLS = 64 };
    static const CpTool later_writer = {.name = "zz_later", .writes = true};
    static const CpTool later_reader = {.name = "zz_later", .writes = false};
    const CpTool *tools[MOST_TOOLS + 1];
    const char *text = cp_tool_extension.instructions;
    size_t count = cp_tool_count();
    check(count > 0U && count <= (size_t)MOST_TOOLS, "writers", "number of tools");
    if (count == 0U || count > (size_t)MOST_TOOLS) {
        return;
    }
    for (size_t i = 0U; i < count; ++i) {
        tools[i] = cp_tool_at(i);
    }
    check(names_writers(text, tools, count), "writers", text);
    tools[count] = &later_reader;
    check(names_writers(text, tools, count + 1U), "writers", "a later tool that reads");
    tools[count] = &later_writer;
    check(!names_writers(text, tools, count + 1U), "writers", "a later tool that writes");
    for (size_t i = 0U; i < count; ++i) {
        CpTool changed = *tools[i];
        const CpTool *saved = tools[i];
        changed.writes = !changed.writes;
        tools[i] = &changed;
        check(!names_writers(text, tools, count), "writers", changed.name);
        tools[i] = saved;
    }
}

/* Each error has all its texts (L6). A command replaces measured only if the
 * table has none, so the text "none" is then a defect of the table. */
static void check_rule(const CpRefusalTable *table, const CpRefusalRule *rule)
{
    static const char *const members[] = {
        "\"check\":\"", "\"object\":\"", "\"measured\":\"", "\"limit\":\"", "\"message\":\"",
        "\"recovery\":\""
    };
    char text[2048];
    CpSink sink;
    CpBoardJson json;
    CpError error;
    const CpRefusalFacts facts = {"file", "query", "argument", "output",
                                  rule->measured == NULL ? "measured" : NULL};
    cp_error_set(&error, CP_STATUS_INPUT, "invalid_input", rule->reason,
                 rule->message == NULL ? "message" : rule->message, "recovery");
    cp_sink_buffer(&sink, text, sizeof text - 1U);
    cp_board_json_init(&json, &sink);
    cp_refusal_write(&json, table, &error, &facts);
    text[sink.len < sizeof text ? sink.len : 0U] = '\0';
    for (size_t i = 0U; i < sizeof members / sizeof members[0]; ++i) {
        const char *at = strstr(text, members[i]);
        check(at != NULL && at[strlen(members[i])] != '"', rule->reason, members[i]);
    }
    check(strstr(text, "\"none\"") == NULL && strstr(text, "\"internal\"") == NULL,
          rule->reason, "each member has a value");
    check(cp_refusal_find(table, &error) == rule, rule->reason, "the rule can be found");
}

static void test_refusals(void)
{
    const CpRefusalTable *tables[] = {
        &cp_board_refusals, &cp_view_refusals, &cp_obligation_refusals, &cp_request_refusals,
        &cp_tool_refusals, &cp_guide_refusals
    };
    for (size_t t = 0U; t < sizeof tables / sizeof tables[0]; ++t) {
        for (size_t i = 0U; i < tables[t]->count; ++i) {
            check_rule(tables[t], &tables[t]->rules[i]);
        }
    }
}

/* Findings: the failures first, and pages with a limit for the bytes. */
static CpOblMeasurement measured; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static const CpOblMeasurement *measure(void *context, const CpOblSet *set,
                                       const CpObligation *item)
{
    memset(&measured, 0, sizeof measured);
    if (item->number % 3U == 0U) {
        return NULL;
    }
    measured.ran = true;
    measured.board_hash = *(const uint64_t *)context;
    measured.basis = cp_obl_basis(set, item);
    measured.examined = 1U;
    measured.has_value = true;
    measured.low = item->number % 3U == 1U ? 1000000 : 5000000;
    measured.high = measured.low;
    return &measured;
}

static void add_obligations(CpOblSet *set, unsigned count)
{
    CpOblObject objects[2];
    CpOblStated limit;
    CpOblDraft draft;
    CpError error;
    uint32_t number = 0U;
    memset(&limit, 0, sizeof limit);
    limit.source = CP_OBL_SOURCE_DATASHEET;
    limit.limit.has_max = true;
    limit.limit.max = 2000000;
    (void)cp_copy(limit.evidence, sizeof limit.evidence, "Data sheet, page 7");
    cp_obl_init(set);
    for (unsigned i = 1U; i <= count; ++i) {
        char name[32];
        memset(objects, 0, sizeof objects);
        memset(&draft, 0, sizeof draft);
        (void)snprintf(name, sizeof name, "NET%u", i);
        objects[0].kind = CP_OBL_OBJECT_NET;
        objects[0].name = name;
        objects[0].identity = i;
        draft.rule = CP_OBL_GENERAL_TRACE_LENGTH;
        draft.origin = CP_OBL_ORIGIN_AGENT;
        draft.statement = "The trace is short";
        draft.match = "Test";
        draft.objects = objects;
        draft.object_count = 1U;
        draft.limits = &limit;
        draft.limit_count = 1U;
        check(cp_obl_add(set, &draft, &number, &error), "findings", error.message);
    }
}

static size_t obligations(CpOblWork *work, CpOblQuestion *question, uint64_t hash)
{
    CpSink sink;
    CpBoardResult result;
    memset(&result, 0, sizeof result);
    result.path = "board.kicad_pcb";
    check(cp_obligation_judge(work, question, hash), "findings", "judge");
    result.rejected = (bool)!cp_obligation_passed(work);
    cp_sink_buffer(&sink, output, sizeof output - 1U);
    check(cp_obligation_report(work, question, &result, hash, &sink), "findings", "report");
    output[sink.len] = '\0';
    return sink.len;
}

static void test_findings(void)
{
    CpOblWork *work = &cp_command_storage.mcp.operation.obligation.work;
    uint64_t hash = 77U;
    CpOblQuestion question = {0U, 0U, 100U, measure, &hash};
    memset(work, 0, sizeof *work);
    add_obligations(&work->set, 9U);
    size_t length = obligations(work, &question, hash);
    check(length < 16000U, "findings", "size");
    check(has("\"counts\":{\"failed\":3,\"not_checked\":3,\"not_applicable\":0,\"waived\":0,\"passed\":3,\"removed\":0}")
          && has("\"ok\":false") && has("\"complete\":false"), "findings", "counts");
    const char *order[] = {"OB-002", "OB-005", "OB-008", "OB-003", "OB-006", "OB-009"};
    const char *at = strstr(output, "\"items\":[");
    for (size_t i = 0U; i < 6U && at != NULL; ++i) {
        at = strstr(at, "{\"obligation\":\"");
        check(at != NULL && strncmp(at + 15, order[i], 6U) == 0, "findings",
              "the failures are first, then what is not checked");
        at = at == NULL ? NULL : at + 15;
    }
    check(at != NULL && strstr(at, "{\"obligation\":\"") == NULL && !has("OB-001"), "findings",
          "a pass is only counted");
    check(has("\"unmeasured\":{\"count\":3,\"message\":\"This version has no checker"), "findings",
          "the meaning of no_measurement");
    check(has("\"value\":5") || has("\"measured\":"), "findings", "measured value");
    /* The pages give each finding one time. */
    size_t found = 0U;
    question.limit = 0U;
    for (question.from = 0U; question.from < 6U; ) {
        length = obligations(work, &question, hash);
        size_t items = count_of("{\"obligation\":\"");
        check(items > 0U && length < 3000U, "findings", "a small page");
        found += items;
        question.from += (uint32_t)items;
        if (items == 0U) {
            break;
        }
    }
    check(found == 6U && has("\"next\":null"), "findings", "all pages");
    question.from = 100U;
    (void)obligations(work, &question, hash);
    check(has("\"items\":[],\"next\":null"), "findings", "a page after the end");
    question = (CpOblQuestion){2U, 0U, 0U, measure, &hash};
    (void)obligations(work, &question, hash);
    check(count_of("{\"obligation\":\"") == 1U && has("OB-002"), "findings", "one obligation");
    /* Only passes: the check is good. */
    question = (CpOblQuestion){0U, 0U, 0U, measure, &hash};
    add_obligations(&work->set, 1U);
    (void)obligations(work, &question, hash);
    check(has("\"ok\":true") && has("\"complete\":true") && has("\"passed\":1")
          && !has("unmeasured"), "findings", "a board that passes");
    cp_obl_init(&work->set);
    (void)obligations(work, &question, hash);
    check(has("\"ok\":false"), "findings", "a board without obligations does not pass");
}

static bool stop(void *context)
{
    (void)context;
    return true;
}

static void test_stopped(void)
{
    CpOblWork *work = &cp_command_storage.mcp.operation.obligation.work;
    CpOblQuestion question = {0U, 0U, 0U, NULL, NULL};
    add_obligations(&work->set, 1U);
    cp_platform_set_interrupt(stop, NULL);
    check(!cp_obligation_judge(work, &question, 1U), "stopped", "the check stops");
    static char lines[262144]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    CpSink sink;
    CpError error;
    add_obligations(&work->set, 100U);
    cp_sink_buffer(&sink, lines, sizeof lines);
    check(cp_obl_write(&work->set, &sink), "stopped", "the file");
    check(!cp_obl_load(&work->set, lines, sink.len, &work->tree, &error)
          && cp_text_is(error.reason, "stopped"), "stopped", "the reader of the obligations");
    cp_platform_set_interrupt(NULL, NULL);
    check(cp_obl_load(&work->set, lines, sink.len, &work->tree, &error)
          && work->set.count == 100U, "stopped", "the same file without a stop");
    check(cp_obligation_number("OB-014") == 14U && cp_obligation_number("OB-0") == 0U
          && cp_obligation_number("OB-") == 0U && cp_obligation_number("ob-1") == 0U
          && cp_obligation_number("OB-1x") == 0U && cp_obligation_number("OB-1000000") == 0U,
          "stopped", "IDs");
}

/* The reader of a board and the drawing stop too. */
static void test_long_loops(void)
{
    static char text[65536]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    static CpCanvas canvas; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    CpBoardInfo info;
    CpError error;
    static const char start[] = "(kicad_pcb (version 20260206) (generator \"pcbnew\") ";
    memcpy(text, start, sizeof start - 1U);
    text[sizeof start - 1U] = ' ';
    for (size_t i = sizeof start; i < sizeof text; ++i) {
        static const char item[] = "(net 1 \"\") ";
        text[i] = item[(i - sizeof start) % (sizeof item - 1U)];
    }
    cp_platform_set_interrupt(stop, NULL);
    check(!cp_board_read(text, sizeof text, NULL, &info, &error)
          && strstr(error.message, "The read was stopped.") != NULL, "stopped", "the reader");
    canvas.work = 0U;
    cp_canvas_add_work(&canvas, 1U);
    check(!cp_canvas_too_much_work(&canvas), "stopped", "a small amount of work");
    cp_canvas_add_work(&canvas, 50000000U);
    check(cp_canvas_too_much_work(&canvas), "stopped", "the drawing");
    cp_platform_set_interrupt(NULL, NULL);
}

static void test_long_texts(void)
{
    static char text[8192]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    static char out[8192]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    static const size_t lengths[] = {0U, 1023U, 1024U, 1025U, 4095U, 4096U, 4097U, 5000U};
    for (size_t i = 0U; i < sizeof lengths / sizeof lengths[0]; ++i) {
        CpSink sink;
        CpBoardJson json;
        bool whole = lengths[i] <= 4096U;
        size_t kept = whole ? lengths[i] : 4096U;
        memset(text, 'x', sizeof text);
        text[lengths[i]] = '\0';
        cp_sink_buffer(&sink, out, sizeof out);
        cp_board_json_init(&json, &sink);
        cp_board_json_string(&json, text);
        check(sink.len == kept + (whole ? 2U : 5U) && json.bytes == sink.len
              && memcmp(&out[1], text, kept) == 0
              && memcmp(&out[kept + 1U], whole ? "\"" : "...\"", whole ? 1U : 4U) == 0,
              "long texts", "complete or marked");
    }
}

/* Write a report with a head and the largest page. Return its weight: a byte
 * outside ASCII counts two times. */
static size_t weigh_page(size_t head, const char *letter, uint32_t limit)
{
    static char text[4200]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    static char out[65536]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    char name[64];
    CpSink sink;
    CpBoardJson json;
    CpBoardJson counter;
    CpBoardJsonPage page;
    size_t weight = 0U;
    memset(text, 0, sizeof text);
    memset(text, 'p', head);
    name[0] = '\0';
    for (int i = 0; i < 8; ++i) {
        (void)strcat(name, letter);
    }
    cp_sink_buffer(&sink, out, sizeof out);
    cp_board_json_init(&json, &sink);
    cp_board_json_first(&json, "schema");
    cp_board_json_string(&json, text);
    cp_board_json_page_open(&json, &page, "nets", 0U, limit, 99999U);
    cp_board_json_init(&counter, NULL);
    cp_board_json_string(&counter, name);
    while (cp_board_json_page_take(&json, &page, counter.bytes)) {
        cp_board_json_string(&json, name);
    }
    cp_board_json_page_close(&json, &page, 99999U);
    check(cp_board_json_finish(&json) && page.count > 5U, "page size", "entries");
    for (size_t i = 0U; i < sink.len; ++i) {
        weight += (unsigned char)out[i] > 127U ? 2U : 1U;
    }
    check(weight == json.bytes, "page size", "the weight");
    return weight;
}

static void test_page_size(void)
{
    static const char *const letters[] = {"x", "\xe5\x90\x8d"};
    static const size_t heads[] = {0U, 500U, 1000U, 2200U};
    for (size_t i = 0U; i < 4U; ++i) {
        for (size_t k = 0U; k < 2U; ++k) {
            size_t small = weigh_page(heads[i], letters[k], 0U);
            size_t large = weigh_page(heads[i], letters[k], 9999U);
            check(small > 2700U && small <= 3000U, "page size", "a reply without a limit");
            check(large > 14700U && large <= 16000U, "page size", "a large reply");
        }
    }
}

static void test_board_arguments(void)
{
    char path[CP_PATH_CAP];
    static char longest[CP_PATH_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    uint32_t value = 7U;
    check(cp_board_args_number("0", 0U, &value) && value == 0U, "numbers", "zero");
    check(cp_board_args_number(NULL, 1U, &value) && value == 0U, "numbers", "no text");
    check(cp_board_args_number("999999999", 1U, &value) && value == 999999999U, "numbers",
          "largest");
    check(!cp_board_args_number("1000000000", 0U, &value)
          && !cp_board_args_number("0", 1U, &value)
          && !cp_board_args_number("", 0U, &value)
          && !cp_board_args_number("-1", 0U, &value)
          && !cp_board_args_number("1 ", 0U, &value), "numbers", "not valid");
    check(cp_board_args_beside("a/B.KICAD_PCB", ".requests", path)
          && strcmp(path, "a/B.requests") == 0, "names", "beside");
    check(!cp_board_args_beside("a/b.kicad_sch", ".requests", path)
          && !cp_board_args_is_board(".kicad_pcb"), "names", "no board");
    memset(longest, 'a', sizeof longest - 1U);
    memcpy(&longest[sizeof longest - 11U], ".kicad_pcb", 11U);
    check(!cp_board_args_beside(longest, ".layout-profile.json", path), "names", "too long");
}

int main(int argc, char **argv)
{
    if (argc != 3 || !cp_platform_canonical(config.root, argv[1])
        || !cp_platform_canonical(desk, argv[2])) {
        return 1;
    }
    test_direct();
    test_detach();
    test_cancel();
    test_cancel_at_each_poll();
    test_time_limit();
    test_slots();
    test_full_queue();
    test_reports();
#ifdef _WIN32
    test_waits();
#endif
    test_stopped_request();
    test_pictures();
    test_tasks();
    test_revisions();
    test_arguments();
    test_writers();
    test_refusals();
    test_findings();
    test_stopped();
    test_long_loops();
    test_long_texts();
    test_page_size();
    test_board_arguments();
    if (failures != 0) {
        return 1;
    }
    return puts("PASS unit_tool") == EOF ? 1 : 0;
}
