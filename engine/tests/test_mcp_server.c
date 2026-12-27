#include <stdio.h>
#include <string.h>
#include "../src/mcp_server.h"
#include "../src/platform/platform.h"
#include "../src/sink.h"
#include "../src/text.h"

/* The server with scripted streams and a scripted clock. The tools read the
 * repository fixtures and do not need KiCad. */

#define META "\"_meta\":{\"io.modelcontextprotocol/protocolVersion\":\"2026-07-28\",\"io.modelcontextprotocol/clientCapabilities\":{}}"
#define MODERN(id, method) \
    "{\"jsonrpc\":\"2.0\",\"id\":" id ",\"method\":\"" method "\",\"params\":{" META "}}\n"
#define CALL(id, name, arguments) \
    "{\"jsonrpc\":\"2.0\",\"id\":" id ",\"method\":\"tools/call\",\"params\":{\"name\":\"" name "\",\"arguments\":" arguments "," META "}}\n"
#define PLAIN(id, method) \
    "{\"jsonrpc\":\"2.0\",\"id\":" id ",\"method\":\"" method "\"}\n"
#define PLAIN_CALL(id, name, arguments) \
    "{\"jsonrpc\":\"2.0\",\"id\":" id ",\"method\":\"tools/call\",\"params\":{\"name\":\"" name "\",\"arguments\":" arguments "}}\n"
#define INITIALIZE(id, version) \
    "{\"jsonrpc\":\"2.0\",\"id\":" id ",\"method\":\"initialize\",\"params\":{\"protocolVersion\":\"" version "\",\"capabilities\":{},\"clientInfo\":{\"name\":\"test\",\"version\":\"1\"}}}\n"
#define READY "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"}\n"
#define CANCEL(id) \
    "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/cancelled\",\"params\":{\"requestId\":" id "}}\n"
#define CHECK_ONE "{\"file\":\"requirements/requirements-resolved.json\"}"

enum { MAX_STEPS = 24, OUTPUT_CAP = 2097152 };

/* A busy step arrives only while an operation runs. end closes the input
 * with this step. advance moves the clock when the step arrives. A busy step
 * does not arrive in the first hold polls of the script. late_polls counts
 * the polls after the last reading of the clock, and late_at_write is its value
 * at the first output. */
typedef struct {
    const char *text;
    bool busy;
    bool end;
    bool broken;
    uint64_t advance;
} Step;

typedef struct {
    Step steps[MAX_STEPS];
    size_t at;
    size_t offset;
    uint64_t now;
    bool clock_fails;
    size_t write_limit;
    size_t output_length;
    size_t polls;
    size_t hold;
    size_t late_polls;
    size_t late_at_write;
} Script;

static CpMcpServer server; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpMcpConfig config; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static Script script; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char output[OUTPUT_CAP + 1]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static int failures; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static void check(bool condition, const char *label, const char *detail)
{
    if (!condition) {
        failures++;
        if (fprintf(stderr, "FAIL %s: %s\n%.3000s\n", label, detail, output)
            < 0) {
            failures++;
        }
    }
}

static CpStreamStatus script_read(void *context, char *buffer, size_t cap,
                                  bool wait, size_t *got)
{
    Script *s = (Script *)context;
    const Step *step = &s->steps[s->at];
    s->polls += wait ? 0U : 1U;
    s->late_polls += wait ? 0U : 1U;
    if (step->text == NULL) {
        return wait ? CP_STREAM_END : CP_STREAM_EMPTY;
    }
    if (!wait && (!step->busy || s->polls <= s->hold)) {
        return CP_STREAM_EMPTY;
    }
    if (s->offset == 0U) {
        s->now += step->advance;
    }
    if (step->end || step->broken) {
        s->at++;
        return step->end ? CP_STREAM_END : CP_STREAM_ERROR;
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
    if (s->output_length + len > s->write_limit) {
        return false;
    }
    if (s->output_length == 0U) {
        s->late_at_write = s->late_polls;
    }
    memcpy(&output[s->output_length], data, len);
    s->output_length += len;
    output[s->output_length] = '\0';
    return true;
}

static bool script_clock(void *context, uint64_t *now)
{
    Script *s = (Script *)context;
    s->late_polls = 0U;
    *now = s->now;
    return (bool)!s->clock_fails;
}

static void begin(void)
{
    cp_zero_bytes(&script, sizeof script);
    script.write_limit = (size_t)OUTPUT_CAP;
    script.now = 1000U;
    output[0] = '\0';
    config.time_limit_ms = 1000U;
    config.report_limit = (size_t)CP_MCP_DEFAULT_REPORT_LIMIT;
}

static int run(void)
{
    const CpMcpIo io = {script_read, script_write, script_clock, &script};
    return cp_mcp_server_run(&server, &config, &io);
}

static int run_text(const char *text)
{
    begin();
    script.steps[0].text = text;
    return run();
}

static size_t count_of(const char *needle)
{
    size_t count = 0U;
    const char *at = strstr(output, needle);
    while (at != NULL) {
        count++;
        at = strstr(at + 1, needle);
    }
    return count;
}

static bool has(const char *needle)
{
    return (bool)(strstr(output, needle) != NULL);
}

static bool before(const char *first, const char *second)
{
    const char *a = strstr(output, first);
    const char *b = strstr(output, second);
    return (bool)(a != NULL && b != NULL && a < b);
}

static void test_modern(void)
{
    int status = run_text(MODERN("1", "server/discover")
        MODERN("\"two\"", "tools/list") MODERN("3", "ping")
        INITIALIZE("4", "2026-07-28") MODERN("5", "resources/list")
        CALL("6", "check_requirements", CHECK_ONE));
    check(status == 0, "modern", "exit");
    check(count_of("\n") == 6U, "modern", "one line for each answer");
    check(has("\"id\":1,\"result\":{\"resultType\":\"complete\"")
          && has("\"supportedVersions\":[\"2026-07-28\",\"2025-11-25\",\"2025-06-18\"]"), "modern", "discover");
    check(has("\"id\":\"two\",\"result\":{\"resultType\":\"complete\"")
          && has("\"ttlMs\":0,\"cacheScope\":\"private\""), "modern", "list");
    check(has("\"id\":3,\"error\":{\"code\":-32601"), "modern", "no ping");
    check(has("\"id\":4,\"result\":{\"protocolVersion\":\"2025-11-25\""),
          "modern", "initialize offers the latest session revision");
    check(has("\"id\":5,\"error\":{\"code\":-32601"), "modern", "resources");
    check(has("\"id\":6,\"result\":{\"resultType\":\"complete\""), "modern", "call");
}

static void test_modern_meta(void)
{
#define WITH(id, meta) "{\"jsonrpc\":\"2.0\",\"id\":" id ",\"method\":\"tools/list\",\"params\":{\"_meta\":" meta "}}\n"
    int status = run_text(
        WITH("1", "{\"io.modelcontextprotocol/protocolVersion\":\"2027-01-01\",\"io.modelcontextprotocol/clientCapabilities\":{}}")
        WITH("2", "{\"io.modelcontextprotocol/protocolVersion\":\"2026-07-28\"}")
        WITH("3", "{\"io.modelcontextprotocol/clientCapabilities\":{}}")
        WITH("4", "{\"io.modelcontextprotocol/protocolVersion\":\"2026-07-28\",\"io.modelcontextprotocol/clientCapabilities\":[]}")
        WITH("5", "[]") WITH("6", "{}")
        "{\"jsonrpc\":\"2.0\",\"id\":7,\"method\":\"tools/list\",\"params\":{\"cursor\":\"x\"," META "}}\n"
        "{\"jsonrpc\":\"2.0\",\"id\":8,\"method\":\"tools/call\",\"params\":{\"name\":\"check_part\",\"requestState\":\"x\"," META "}}\n"
        PLAIN("9", "server/discover")
        WITH("10", "{\"io.modelcontextprotocol/protocolVersion\":\"2025-11-25\",\"io.modelcontextprotocol/clientCapabilities\":{}}")
        WITH("11", "{\"io.modelcontextprotocol/protocolVersion\":\"2025-06-18\",\"io.modelcontextprotocol/clientCapabilities\":{}}"));
    check(status == 0, "meta", "exit");
    check(has("\"id\":1,\"error\":{\"code\":-32022,\"message\":\"Unsupported protocol version\",\"data\":{\"supported\":[\"2026-07-28\",\"2025-11-25\",\"2025-06-18\"],\"requested\":\"2027-01-01\"}}"),
          "meta", "unsupported version");
    check(count_of("\"code\":-32602") == 10U, "meta", "invalid params");
    check(count_of("This protocol revision uses a session. Send initialize first")
          == 2U, "meta", "a listed session revision says how to start");
    check(count_of("\"result\"") == 0U, "meta", "no result");
}

static void test_legacy(void)
{
    int status = run_text(PLAIN("1", "tools/list") PLAIN("2", "ping")
        INITIALIZE("3", "2025-11-25") PLAIN("4", "tools/list")
        PLAIN("5", "ping") READY PLAIN("6", "tools/list")
        INITIALIZE("7", "2025-11-25") PLAIN("6", "ping")
        PLAIN_CALL("8", "check_requirements", CHECK_ONE)
        PLAIN("9", "prompts/list") PLAIN("10", "tools/list"));
    check(status == 0, "legacy", "exit");
    check(has("\"id\":1,\"error\":{\"code\":-32602"), "legacy", "before initialize");
    check(has("\"id\":2,\"result\":{}}\n"), "legacy", "ping before initialize");
    check(has("\"id\":3,\"result\":{\"protocolVersion\":\"2025-11-25\",\"capabilities\":{\"tools\":{}},\"serverInfo\":{\"name\":\"copperline\""),
          "legacy", "initialize");
    check(has("\"id\":4,\"error\":{\"code\":-32600"), "legacy", "not ready");
    check(has("\"id\":5,\"result\":{}}\n"), "legacy", "ping before ready");
    check(has("\"id\":6,\"result\":{\"tools\":["), "legacy", "list");
    check(has("\"id\":7,\"error\":{\"code\":-32600"), "legacy", "second initialize");
    check(has("\"id\":6,\"error\":{\"code\":-32600"), "legacy", "repeated ID");
    check(has("\"id\":8,\"result\":{\"content\":["), "legacy", "call");
    check(has("\"id\":9,\"error\":{\"code\":-32601"), "legacy", "prompts");
    check(has("\"id\":10,\"result\":{\"tools\":["), "legacy", "list again");
    check(count_of("resultType") == 0U && count_of("ttlMs") == 0U, "legacy",
          "no member of the later revision");
}

static void test_versions(void)
{
    static const char *const offered[][2] = {
        {INITIALIZE("1", "2025-06-18"), "\"protocolVersion\":\"2025-06-18\""},
        {INITIALIZE("1", "2025-03-26"), "\"protocolVersion\":\"2025-11-25\""},
        {INITIALIZE("1", "2024-11-05"), "\"protocolVersion\":\"2025-11-25\""},
        {INITIALIZE("1", "x"), "\"protocolVersion\":\"2025-11-25\""}
    };
    for (size_t i = 0U; i < sizeof offered / sizeof offered[0]; ++i) {
        check(run_text(offered[i][0]) == 0 && has(offered[i][1]), "versions",
              offered[i][1]);
    }
    check(run_text("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":{\"protocolVersion\":\"2025-11-25\",\"capabilities\":{}}}\n") == 0
          && has("\"code\":-32602"), "versions", "clientInfo is required");
    /* An argument error is a protocol error in 2025-06-18 only. */
    check(run_text(INITIALIZE("1", "2025-06-18") READY
                   PLAIN_CALL("2", "check_part", "{\"approve\":true}")) == 0
          && has("\"id\":2,\"error\":{\"code\":-32602"), "versions", "2025-06-18");
    check(run_text(INITIALIZE("1", "2025-11-25") READY
                   PLAIN_CALL("2", "check_part", "{\"approve\":true}")) == 0
          && has("\"id\":2,\"result\":") && has("\"isError\":true"),
          "versions", "2025-11-25");
}

static void test_malformed(void)
{
    int status = run_text("{\n" "\n" "[]\n" "\"x\"\n"
        "{\"jsonrpc\":\"2.0\",\"id\":null,\"method\":\"ping\"}\n"
        "{\"jsonrpc\":\"2.0\",\"id\":1,\"id\":1,\"method\":\"ping\"}\n"
        "{\"jsonrpc\":\"2.0\",\"id\":\"\xFF\",\"method\":\"ping\"}\n"
        "{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":{}}\n"
        "{\"jsonrpc\":\"2.0\",\"method\":\"unknown\",\"params\":4}\n"
        "{\"jsonrpc\":\"2.0\",\"id\":5,\"method\":\"ping\",\"params\":[]}\n"
        "{\"jsonrpc\":");
    check(status == 0, "malformed", "exit");
    check(count_of("\"code\":-32700") == 4U, "malformed", "parse errors");
    check(count_of("\"code\":-32600") == 4U, "malformed", "invalid requests");
    check(count_of("\"id\":5,\"error\":{\"code\":-32602") == 1U, "malformed",
          "params");
    check(count_of("\n") == 9U && count_of("\"id\":") == 1U, "malformed",
          "no answer to a response or a notification");
}

/* A notification never gets an answer. An unknown member does not stop its
 * effect. A wrong version, a repeated member or too much depth does. */
static void test_notifications(void)
{
#define INITIALIZED(extra) \
    "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"" extra "}\n"
#define DEEP ",\"params\":[[[[[[[[[[[[[[[[[[1]]]]]]]]]]]]]]]]]]"
    static const struct {
        const char *line;
        bool effect;
    } cases[] = {
        {INITIALIZED(""), true},
        {INITIALIZED(",\"trace\":\"x\""), true},
        {INITIALIZED(",\"params\":{\"_meta\":{\"a/b\":1},\"later\":2}"), true},
        {INITIALIZED(",\"params\":[]"), true},
        {INITIALIZED(",\"a\":1,\"a\":2"), false},
        {INITIALIZED(DEEP), false},
        {"{\"jsonrpc\":\"1.0\",\"method\":\"notifications/initialized\"}\n", false},
        {"{\"method\":\"notifications/initialized\"}\n", false},
        {"{\"jsonrpc\":\"2.0\",\"method\":\"notifications/later\",\"x\":1}\n", false}
    };
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        begin();
        script.steps[0].text = INITIALIZE("1", "2025-11-25");
        script.steps[1].text = cases[i].line;
        script.steps[2].text = PLAIN("2", "tools/list");
        check(run() == 0, "notification", "exit");
        check(count_of("\n") == 2U, "notification", cases[i].line);
        check(has("\"id\":2,\"result\"") == cases[i].effect, "notification",
              cases[i].line);
    }
    /* A cancellation with an unknown member still cancels. */
    begin();
    script.steps[0].text = CALL("1", "check_requirements", CHECK_ONE)
        CALL("2", "check_requirements", CHECK_ONE)
        "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/cancelled\",\"trace\":1,\"params\":{\"requestId\":2,\"later\":true}}\n";
    check(run() == 0 && has("\"id\":1,\"result\"") && !has("\"id\":2,"),
          "notification", "cancellation with an unknown member");
    /* An unknown envelope member has no effect. An unknown argument or
     * parameter is always an error. */
    check(run_text("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/call\",\"trace\":1,\"params\":{\"name\":\"check_requirements\",\"arguments\":" CHECK_ONE "," META "}}\n"
        "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/call\",\"params\":{\"name\":\"check_requirements\",\"file\":\"x\",\"arguments\":" CHECK_ONE "," META "}}\n"
        CALL("3", "check_requirements", "{\"file\":\"requirements/requirements-resolved.json\",\"later\":1}")) == 0,
          "unknown members", "exit");
    check(has("\"id\":1,\"result\"") && has("\"id\":2,\"error\":{\"code\":-32602")
          && count_of("no such argument") >= 1U
          && count_of("\"isError\":true") == 1U, "unknown members",
          "only the envelope member is ignored");
}

static void test_message_size(void)
{
    static char text[CP_MCP_MESSAGE_MAX + 200]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    const char *message = PLAIN("1", "ping");
    size_t length = strlen(message) - 1U;
    for (size_t extra = 0U; extra <= 1U; ++extra) {
        size_t pad = (size_t)CP_MCP_MESSAGE_MAX - length + extra;
        memset(text, ' ', pad);
        memcpy(&text[pad], message, length + 1U);
        memcpy(&text[pad + length + 1U], PLAIN("2", "ping"),
               sizeof PLAIN("2", "ping"));
        check(run_text(text) == 0, "message size", "exit");
        check(has("\"id\":1,\"result\"") == (extra == 0U), "message size",
              extra == 0U ? "65536 bytes" : "65537 bytes");
        check(count_of("\"code\":-32600") == extra, "message size", "one error");
        check(has("\"id\":2,\"result\""), "message size", "next message");
    }
}

static void test_calls(void)
{
    int status = run_text(
        CALL("1", "check_requirements", "{\"file\":\"requirements/requirements-ambiguous.json\"}")
        CALL("2", "check_requirements", "{\"file\":\"requirements/requirements-resolved.json\",\"measurements\":[{\"requirement_id\":\"PWR-01\",\"point\":\"nominal\",\"value\":900,\"unit\":\"V\"}]}")
        CALL("3", "inspect_circuit_json", "{\"file\":\"circuit-json/dual-follower.json\"}")
        CALL("4", "check_requirements", "{\"file\":\"requirements/absent.json\"}")
        CALL("5", "check_requirements", "{\"file\":\"../CMakeLists.txt\"}")
        CALL("6", "approve", "{}") CALL("7", "nothing", "{}")
        CALL("8", "inspect_circuit_json", "{\"file\":\"circuit-json/dual-follower.json\",\"tsx\":\"x\"}")
        CALL("9", "inspect_circuit_json", "[]"));
    check(status == 0, "calls", "exit");
    check(has("\"verdict\":\"incomplete\",\"design_verified\":false"), "calls",
          "an incomplete check is not a pass");
    check(has("\"id\":\"requirement:PWR-01/nominal\",\"state\":\"not_checked\""),
          "calls", "stable open item");
    check(has("\"verdict\":\"fail\"") && has("\"reason\":\"above_max\""),
          "calls", "failed limit");
    check(has("\"unverified_claims\":[{\"id\":\"measurements\",\"value\":\"caller\""),
          "calls", "the measurement is a claim");
    check(has("\"id\":\"not_checked:design\""), "calls", "inspection limit");
    check(has("\"reason\":\"missing_file\"") && has("\"reason\":\"path_escape\""),
          "calls", "file errors");
    check(has("\"id\":6,\"error\":{\"code\":-32602,\"message\":\"Unsupported operation: approve."),
          "calls", "approve");
    check(has("\"id\":7,\"error\":{\"code\":-32602,\"message\":\"Unknown tool: nothing\""),
          "calls", "unknown tool");
    check(has("\"id\":9,\"error\":{\"code\":-32602"), "calls", "arguments type");
    check(count_of("\"isError\":true") == 3U && count_of("\"isError\":false") == 3U,
          "calls", "error flags");
    check(count_of("\"design_verified\":true") == 0U, "calls", "never verified");
}

static void test_pass_verdict(void)
{
    int status = run_text(
        CALL("1", "check_requirements", "{\"file\":\"requirements/requirements-resolved.json\",\"measurements\":[{\"requirement_id\":\"PWR-01\",\"point\":\"nominal\",\"value\":\"5\",\"unit\":\"V\"},{\"requirement_id\":\"PWR-01\",\"point\":\"worst_case\",\"value\":5,\"unit\":\"V\"},{\"requirement_id\":\"PWR-01\",\"point\":\"transient\",\"value\":5,\"unit\":\"V\"}]}")
        CALL("2", "check_requirements", "{\"file\":\"requirements/requirements-ambiguous.json\",\"resolution\":{\"requirement_id\":\"PWR-01\",\"point\":\"nominal\",\"mode\":\"peak\",\"source\":\"brief#load\"}}"));
    check(status == 0, "verdict", "exit");
    check(count_of("\"verdict\":\"pass\"") == 1U
          && has("\"complete\":true,\"verdict\":\"pass\""), "verdict", "pass");
    check(has("\"id\":\"resolution_source\",\"value\":\"brief#load\""),
          "verdict", "the resolution source is a claim");
}

static void test_cancel_running(void)
{
    begin();
    script.steps[0].text = CALL("1", "check_requirements", CHECK_ONE)
        CALL("2", "check_requirements", CHECK_ONE);
    script.steps[1] = (Step){CANCEL("\"1\"") CANCEL("9") MODERN("3", "tools/list")
        PLAIN("4", "ping") CANCEL("1"), true, false, false, 0U};
    script.steps[2].text = PLAIN("5", "ping");
    check(run() == 0, "cancel", "exit");
    check(!has("\"id\":1,"), "cancel", "no answer to the cancelled call");
    check(has("\"id\":2,\"result\""), "cancel", "the next call runs");
    check(before("\"id\":4,\"result\":{}", "\"id\":2,\"result\""), "cancel",
          "a ping does not wait");
    check(before("\"id\":3,\"result\"", "\"id\":2,\"result\""), "cancel",
          "a list does not wait");
    check(has("\"id\":5,\"result\":{}"), "cancel", "the server continues");
}

/* A cancellation has the same effect at each poll of one operation. The last
 * poll comes after the last step of the operation. */
static void test_cancel_at_each_poll(void)
{
    check(run_text(CALL("1", "check_requirements", CHECK_ONE)) == 0,
          "each poll", "exit without a cancellation");
    check(has("\"id\":1,\"result\""), "each poll", "answer");
    size_t polls = script.polls;
    check(polls >= 3U && polls < 1000U, "each poll", "number of polls");
    /* Each poll of the operation reads the clock. The poll after it does not. */
    check(script.late_at_write == 1U, "each poll",
          "one poll comes after the last step of the operation");
    static char expected[65536]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    check(run_text(CALL("2", "check_requirements", CHECK_ONE)) == 0
          && script.output_length < sizeof expected, "each poll", "next call");
    memcpy(expected, output, script.output_length + 1U);
    for (size_t hold = 0U; hold <= polls && hold < 1000U; ++hold) {
        begin();
        script.steps[0].text = CALL("1", "check_requirements", CHECK_ONE)
            CALL("2", "check_requirements", CHECK_ONE);
        script.steps[1] = (Step){CANCEL("1"), true, false, false, 0U};
        script.hold = hold;
        check(run() == 0, "each poll", "exit");
        check(has("\"id\":1,") == (hold == polls), "each poll",
              "only a cancellation after the answer has no effect");
        const char *next = strstr(output, "{\"jsonrpc\":\"2.0\",\"id\":2,");
        check(next != NULL && strcmp(next, expected) == 0, "each poll",
              "the next call has no data of the stopped call");
    }
}

static void test_cancel_queued(void)
{
    begin();
    script.steps[0].text = CALL("1", "check_requirements", CHECK_ONE)
        CALL("2", "check_requirements", CHECK_ONE)
        CALL("3", "check_requirements", CHECK_ONE) CANCEL("2")
        CALL("3", "check_requirements", CHECK_ONE);
    script.steps[1] = (Step){CALL("1", "check_requirements", CHECK_ONE), true,
                             false, false, 0U};
    check(run() == 0, "queue", "exit");
    check(has("\"id\":1,\"result\"") && has("\"id\":3,\"result\""), "queue", "run");
    check(!has("\"id\":2,"), "queue", "removed");
    check(has("\"id\":3,\"error\":{\"code\":-32600"), "queue",
          "repeated ID of a waiting call");
    check(has("\"id\":1,\"error\":{\"code\":-32600"), "queue",
          "repeated ID of the running call");
}

static void test_pending_limit(void)
{
    static char text[8192]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    CpSink sink;
    cp_sink_buffer(&sink, text, sizeof text - 1U);
    for (unsigned i = 0U; i < (unsigned)CP_MCP_MAX_PENDING + 2U; ++i) {
        char id[2] = {(char)('a' + (int)i), '\0'};
        cp_sink_text(&sink, "{\"jsonrpc\":\"2.0\",\"id\":\"");
        cp_sink_text(&sink, id);
        cp_sink_text(&sink, "\",\"method\":\"tools/call\",\"params\":{\"name\":\"check_requirements\",\"arguments\":" CHECK_ONE "," META "}}\n");
    }
    text[sink.len] = '\0';
    begin();
    script.steps[0].text = CALL("1", "check_requirements", CHECK_ONE);
    script.steps[1] = (Step){text, true, false, false, 0U};
    check(run() == 0, "pending", "exit");
    check(count_of("\"code\":-31000") == 2U, "pending", "two calls too many");
    check(count_of("\"result\"") == (size_t)CP_MCP_MAX_PENDING + 1U, "pending",
          "each accepted call has an answer");
    check(has("\"id\":\"q\",\"error\"") && has("\"id\":\"r\",\"error\""),
          "pending", "the last calls are refused");
}

static void test_time_limit(void)
{
    begin();
    script.steps[0].text = CALL("1", "check_requirements", CHECK_ONE);
    script.steps[1] = (Step){"", true, false, false, 999U};
    check(run() == 0 && has("\"isError\":false"), "time limit", "below");
    begin();
    script.steps[0].text = CALL("1", "check_requirements", CHECK_ONE)
        CALL("2", "check_requirements", CHECK_ONE);
    script.steps[1] = (Step){"", true, false, false, 1000U};
    check(run() == 0, "time limit", "exit");
    check(has("\"exit_status\":6") && has("\"reason\":\"operation_time_limit\"")
          && count_of("\"isError\":true") == 1U, "time limit", "timeout result");
    check(has("\"id\":2,\"result\"") && count_of("\"isError\":false") == 1U,
          "time limit", "the next call has its own limit");
    begin();
    script.clock_fails = true;
    script.steps[0].text = CALL("1", "check_requirements", CHECK_ONE);
    check(run() == 0 && !has("\"isError\":false"), "time limit",
          "a failed clock stops the operation");
}

static void test_closing(void)
{
    begin();
    script.steps[0].text = CALL("1", "check_requirements", CHECK_ONE)
        CALL("2", "check_requirements", CHECK_ONE);
    script.steps[1] = (Step){"", true, true, false, 0U};
    check(run() == 0 && count_of("\"isError\":false") == 2U, "closing",
          "received calls finish");
    begin();
    config.time_limit_ms = 600000U;
    script.steps[0].text = CALL("1", "check_requirements", CHECK_ONE)
        CALL("2", "check_requirements", CHECK_ONE);
    script.steps[1] = (Step){"", true, true, false, 0U};
    /* The scripted clock does not move after the end, so move it before. */
    script.steps[2].text = NULL;
    script.now = UINT64_MAX;
    check(run() == 0, "closing", "exit at the end of the clock");
}

/* The clock moves with each reading, so the grace period can pass. */
static bool moving_clock(void *context, uint64_t *now)
{
    Script *s = (Script *)context;
    s->now += 4000U;
    *now = s->now;
    return true;
}

/* The time after the end of the input at which each call starts. */
static uint64_t late_ms; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static bool late_clock(void *context, uint64_t *now)
{
    (void)context;
    *now = server.ended_at == 0U ? 1000U : server.ended_at + late_ms;
    return true;
}

/* All received calls together have 10 seconds after the end of the input. */
static void test_grace_limit(void)
{
    const CpMcpIo io = {script_read, script_write, late_clock, &script};
    for (uint64_t extra = 0U; extra < 2U; ++extra) {
        late_ms = 9999U + extra;
        begin();
        config.time_limit_ms = 600000U;
        script.steps[0].text = CALL("1", "check_requirements", CHECK_ONE)
            CALL("2", "check_requirements", CHECK_ONE);
        script.steps[1] = (Step){"", true, true, false, 0U};
        check(cp_mcp_server_run(&server, &config, &io) == 0, "grace limit", "exit");
        check(count_of("\"isError\":false") == (extra == 0U ? 2U : 0U), "grace limit",
              "results before the limit only");
        check(count_of("\"code\":-31001") == (extra == 0U ? 0U : 2U), "grace limit",
              "errors from the limit on");
    }
}

static void test_grace_period(void)
{
    begin();
    config.time_limit_ms = 600000U;
    script.steps[0].text = CALL("1", "check_requirements", CHECK_ONE)
        CALL("2", "check_requirements", CHECK_ONE)
        CALL("3", "check_requirements", CHECK_ONE);
    script.steps[1] = (Step){"", true, true, false, 0U};
    const CpMcpIo io = {script_read, script_write, moving_clock, &script};
    check(cp_mcp_server_run(&server, &config, &io) == 0, "grace", "exit");
    check(count_of("\"code\":-31001") >= 1U, "grace", "closing error");
    check(count_of("\n") == 3U, "grace", "each call has one answer");
}

static void test_stream_failures(void)
{
    begin();
    script.write_limit = 10U;
    script.steps[0].text = PLAIN("1", "ping") PLAIN("2", "ping");
    check(run() == 1 && script.output_length == 0U, "streams", "closed output");
    begin();
    script.write_limit = 9000U;
    script.steps[0].text = CALL("1", "inspect_circuit_json", "{\"file\":\"circuit-json/dual-follower.json\"}")
        CALL("2", "check_requirements", CHECK_ONE);
    check(run() == 1 && !has("\"id\":2,"), "streams", "output closes in a result");
    begin();
    script.steps[0].text = PLAIN("1", "ping");
    script.steps[1] = (Step){"", false, false, true, 0U};
    check(run() == 1 && has("\"id\":1,\"result\""), "streams", "read error");
    begin();
    script.steps[0] = (Step){"", false, true, false, 0U};
    check(run() == 0 && script.output_length == 0U, "streams", "no input");
    begin();
    config.report_limit = (size_t)CP_MCP_REPORT_MAX + 1U;
    check(run() == 1, "streams", "the report limit has a maximum");
}

static void test_report_limit(void)
{
    begin();
    config.report_limit = 4096U;
    script.steps[0].text = CALL("1", "inspect_circuit_json", "{\"file\":\"circuit-json/dual-follower.json\"}")
        CALL("2", "check_requirements", CHECK_ONE);
    check(run() == 0, "report limit", "exit");
    check(has("\"report_bytes\":4169,\"report_limit_bytes\":4096,\"report_truncated\":true"),
          "report limit", "exact size");
    check(has("\"ok\":true,\"exit_status\":0,\"complete\":true,\"verdict\":\"none\"")
          && has("\"error\":null,\"report_omitted\":{\"reason\":\"report_limit\"")
          && has("\"report\":null") && !has("not_checked:operation"),
          "report limit", "an omitted report does not change the result");
    check(count_of("\"isError\":false") == 2U
          && has("\"report_omitted\":null,\"report\":{"), "report limit",
          "small report");
}

int main(void)
{
    if (!cp_platform_canonical(config.root, "fixtures")) {
        return 1;
    }
    test_modern();
    test_modern_meta();
    test_legacy();
    test_versions();
    test_malformed();
    test_notifications();
    test_message_size();
    test_calls();
    test_pass_verdict();
    test_cancel_running();
    test_cancel_at_each_poll();
    test_cancel_queued();
    test_pending_limit();
    test_time_limit();
    test_closing();
    test_grace_period();
    test_grace_limit();
    test_stream_failures();
    test_report_limit();
    if (failures != 0) {
        return 1;
    }
    return puts("PASS unit_mcp_server") == EOF ? 1 : 0;
}
