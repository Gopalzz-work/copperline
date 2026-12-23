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
    check(answer_has("6", "\"reason\":\"run_cancelled\"") && answer_has("6", "\"isError\":true"),
          "cancel", "a cancelled run has no result");
    check(answer_has("7", "\"reason\":\"run_cancelled\""), "cancel", "a cancelled waiting run");
    check(answer_has("8", "copperline.board-inspect.v1"), "cancel", "the next run is complete");
    check(answer_has("9", "\"state\":\"completed\""), "cancel", "a complete run stays complete");
    check(answer_has("10", "\"reason\":\"run_not_found\"")
          && answer_has("11", "\"reason\":\"run_not_found\""), "cancel", "an unknown run");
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
    check(answer_has("3", "\"reason\":\"run_time_limit\"") && answer_has("3", "\"code\":6")
          && answer_has("3", "\"measured\":\"10000 ms and not complete\""), "time limit",
          "a run ends at the limit");
    check(answer_has("4", "copperline.board-inspect.v1"), "time limit",
          "the next run has its own limit");
    begin();
    config.time_limit_ms = 1000U;
    idle(CALL("1", "inspect_board", COUNTS));
    busy("", 1000U);
    run("time limit");
    check(answer_has("1", "\"reason\":\"run_time_limit\"") && !has("run_id"), "time limit",
          "a limit below two seconds");
}

static void test_slots(void)
{
    begin();
    for (int i = 0; i < (int)CP_RUN_COUNT + 1; ++i) {
        idle(CALL("1", "inspect_board", COUNTS));
        busy("", 2000U);
    }
    idle(CALL("2", "inspect_run", OF_RUN("1")) CALL("3", "inspect_run", OF_RUN("32")));
    run("slots");
    check(count_of("\"run_id\"") == (size_t)CP_RUN_COUNT, "slots", "number of runs");
    check(answer_has("2", "copperline.board-inspect.v1")
          && answer_has("3", "copperline.board-inspect.v1"), "slots", "each result stays");
    check(count_of("\"id\":1,") == (size_t)CP_RUN_COUNT + 1U
          && count_of("copperline.board-inspect.v1") == 6U, "slots",
          "without a slot, the call waits for its report");
    /* After ten minutes, a new run takes the place of the oldest one. */
    begin();
    for (int i = 0; i < (int)CP_RUN_COUNT; ++i) {
        idle(CALL("1", "inspect_board", COUNTS));
        busy("", 2000U);
    }
    /* The first run ended at 3000 ms, and the second one at 5000 ms. */
    later(CALL("2", "inspect_board", COUNTS), 603000U - 65000U);
    busy("", 1999U);
    busy("", 1U);
    idle(CALL("3", "inspect_run", OF_RUN("1")) CALL("4", "inspect_run", OF_RUN("33"))
         CALL("5", "inspect_run", OF_RUN("2")));
    run("slots");
    check(answer_has("3", "run_not_found"), "slots", "the oldest run is gone");
    check(answer_has("2", RUN("33")), "slots", "the new run");
    check(answer_has("5", "copperline.board-inspect.v1"), "slots", "the others stay");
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
    check(answer_has("1", "\"reason\":\"invalid_argument\"") && answer_has("1", "\"object\":\"approve\""),
          "arguments", "an unknown argument");
    check(answer_has("2", "invalid_argument"), "arguments", "a number for a path");
    check(answer_has("3", "path_escape"), "arguments", "a path outside the root");
    check(answer_has("4", "invalid_path"), "arguments", "an empty name");
    check(answer_has("5", "invalid_argument") && answer_has("6", "invalid_argument"), "arguments",
          "a list");
    check(answer_has("7", "invalid_argument"), "arguments", "a flag");
    check(answer_has("8", "\"picture\":null"), "arguments", "a flag that is false");
    check(answer_has("9", "\"measured\":\"1.5\"") || answer_has("9", "invalid_argument"),
          "arguments", "a fraction");
    check(answer_has("10", "\"code\":-32602"), "arguments", "arguments that are no object");
    check(answer_has("11", "copperline.agent-guide.v1"), "arguments", "no arguments");
    check(answer_has("12", "copperline.board-view.v1"), "arguments", "an empty list");
    check(answer_has("13", "\"next\":1"), "arguments", "a page");
    check(answer_has("14", "arguments_too_long") || answer_has("14", "usage"), "arguments",
          "too many bytes");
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
    check(has("\"ok\":true") && has("\"complete\":true") && has("\"passed\":1"), "findings",
          "a board that passes");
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
    cp_platform_set_interrupt(NULL, NULL);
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
    if (argc != 2 || !cp_platform_canonical(config.root, argv[1])) {
        return 1;
    }
    test_direct();
    test_detach();
    test_cancel();
    test_cancel_at_each_poll();
    test_time_limit();
    test_slots();
    test_pictures();
    test_tasks();
    test_revisions();
    test_arguments();
    test_refusals();
    test_findings();
    test_stopped();
    test_long_loops();
    test_long_texts();
    test_board_arguments();
    if (failures != 0) {
        return 1;
    }
    return puts("PASS unit_tool") == EOF ? 1 : 0;
}
