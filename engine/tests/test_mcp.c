#include <stdio.h>
#include <string.h>
#include "../src/inspect.h"
#include "../src/json_tree.h"
#include "../src/mcp_message.h"
#include "../src/mcp_path.h"
#include "../src/mcp_result.h"
#include "../src/mcp_tools.h"
#include "../src/part_resolve.h"
#include "../src/platform/platform.h"
#include "../src/rail.h"
#include "../src/requirements_input.h"
#include "../src/sink.h"
#include "../src/text.h"
#include "copperline/copperline.h"

static int failures; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpJsonTree tree; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpMcpArguments arguments; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static void check(bool condition, const char *label, const char *detail)
{
    if (!condition) {
        failures++;
        if (fprintf(stderr, "FAIL %s: %s\n", label, detail) < 0) {
            failures++;
        }
    }
}

/* Sink */

typedef struct {
    char text[64];
    size_t length;
    unsigned blocks;
    unsigned fail_at;
} Blocks;

static bool take(void *context, const char *data, size_t len)
{
    Blocks *b = (Blocks *)context;
    b->blocks++;
    if (b->blocks == b->fail_at || b->length + len > sizeof b->text) {
        return false;
    }
    memcpy(&b->text[b->length], data, len);
    b->length += len;
    return true;
}

static void test_sink(void)
{
    char small[4] = {'x', 'x', 'x', 'x'};
    CpSink sink;
    cp_sink_buffer(&sink, small, 3U);
    cp_sink_text(&sink, "abc");
    check(!cp_sink_overflowed(&sink) && sink.len == 3U, "sink", "exact fit");
    cp_sink_text(&sink, "defg");
    check(cp_sink_overflowed(&sink) && sink.len == 7U && !sink.failed,
          "sink", "overflow keeps the full count");
    check(memcmp(small, "abcx", 4U) == 0, "sink", "no write past the limit");

    Blocks blocks = {{0}, 0U, 0U, 0U};
    cp_sink_blocks(&sink, small, 4U, take, &blocks);
    cp_sink_text(&sink, "0123456789");
    check(cp_sink_flush(&sink) && blocks.length == 10U && blocks.blocks == 3U
          && memcmp(blocks.text, "0123456789", 10U) == 0, "sink", "blocks");
    Blocks broken = {{0}, 0U, 0U, 2U};
    cp_sink_blocks(&sink, small, 4U, take, &broken);
    cp_sink_text(&sink, "0123456789");
    check(sink.failed && !cp_sink_flush(&sink) && broken.blocks == 2U,
          "sink", "the first failure stays");
    cp_sink_blocks(&sink, small, 0U, take, &blocks);
    check(sink.failed, "sink", "an empty block is refused");
    cp_sink_file(&sink, NULL);
    check(sink.failed, "sink", "a missing stream is refused");
}

/* Messages */

typedef struct {
    const char *label;
    const char *line;
    CpMcpMessageKind kind;
    int code;
    const char *id;
} MessageCase;

static void test_messages(void)
{
    static const MessageCase cases[] = {
        {"request", "{\"jsonrpc\":\"2.0\",\"id\":7,\"method\":\"ping\"}",
         CP_MCP_REQUEST, 0, "7"},
        {"string id", "{\"jsonrpc\":\"2.0\",\"id\":\"a\\u0062\",\"method\":\"x\",\"params\":{}}\r",
         CP_MCP_REQUEST, 0, "ab"},
        {"negative id", "{\"jsonrpc\":\"2.0\",\"id\":-4,\"method\":\"x\"}",
         CP_MCP_REQUEST, 0, "-4"},
        {"notification", "{\"jsonrpc\":\"2.0\",\"method\":\"x\",\"params\":[]}",
         CP_MCP_NOTIFICATION, 0, ""},
        {"response", "{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":{}}",
         CP_MCP_RESPONSE, 0, ""},
        {"error response", "{\"jsonrpc\":\"2.0\",\"error\":{}}",
         CP_MCP_RESPONSE, 0, ""},
        {"empty", "", CP_MCP_REJECTED, CP_MCP_PARSE_ERROR, ""},
        {"cut", "{\"jsonrpc\":\"2.0\"", CP_MCP_REJECTED, CP_MCP_PARSE_ERROR, ""},
        {"trailing", "{} {}", CP_MCP_REJECTED, CP_MCP_PARSE_ERROR, ""},
        {"invalid UTF-8", "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"\xC3\x28\"}",
         CP_MCP_REJECTED, CP_MCP_PARSE_ERROR, ""},
        {"overlong UTF-8", "{\"a\":\"\xC0\xAF\"}", CP_MCP_REJECTED,
         CP_MCP_PARSE_ERROR, ""},
        {"batch", "[{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"ping\"}]",
         CP_MCP_REJECTED, CP_MCP_INVALID_REQUEST, ""},
        {"number", "4", CP_MCP_REJECTED, CP_MCP_INVALID_REQUEST, ""},
        {"duplicate id", "{\"jsonrpc\":\"2.0\",\"id\":1,\"id\":2,\"method\":\"x\"}",
         CP_MCP_REJECTED, CP_MCP_INVALID_REQUEST, ""},
        {"duplicate in params", "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"x\",\"params\":{\"a\":1,\"\\u0061\":2}}",
         CP_MCP_REJECTED, CP_MCP_INVALID_REQUEST, ""},
        {"null id", "{\"jsonrpc\":\"2.0\",\"id\":null,\"method\":\"x\"}",
         CP_MCP_REJECTED, CP_MCP_INVALID_REQUEST, ""},
        {"fraction id", "{\"jsonrpc\":\"2.0\",\"id\":1.5,\"method\":\"x\"}",
         CP_MCP_REJECTED, CP_MCP_INVALID_REQUEST, ""},
        {"exponent id", "{\"jsonrpc\":\"2.0\",\"id\":1e3,\"method\":\"x\"}",
         CP_MCP_REJECTED, CP_MCP_INVALID_REQUEST, ""},
        {"object id", "{\"jsonrpc\":\"2.0\",\"id\":{},\"method\":\"x\"}",
         CP_MCP_REJECTED, CP_MCP_INVALID_REQUEST, ""},
        {"no version", "{\"id\":3,\"method\":\"x\"}", CP_MCP_REJECTED,
         CP_MCP_INVALID_REQUEST, "3"},
        {"other version", "{\"jsonrpc\":\"1.0\",\"id\":3,\"method\":\"x\"}",
         CP_MCP_REJECTED, CP_MCP_INVALID_REQUEST, "3"},
        {"no method", "{\"jsonrpc\":\"2.0\",\"id\":3}", CP_MCP_REJECTED,
         CP_MCP_INVALID_REQUEST, "3"},
        {"method type", "{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":4}",
         CP_MCP_REJECTED, CP_MCP_INVALID_REQUEST, "3"},
        {"extra member", "{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"x\",\"approve\":true}",
         CP_MCP_REQUEST, 0, "3"},
        {"extra member in a notification", "{\"jsonrpc\":\"2.0\",\"method\":\"x\",\"note\":[{\"id\":1}]}",
         CP_MCP_NOTIFICATION, 0, ""},
        {"notification without a version", "{\"method\":\"x\"}",
         CP_MCP_NOTIFICATION, 0, ""},
        {"notification with a repeated member", "{\"jsonrpc\":\"2.0\",\"method\":\"x\",\"a\":1,\"a\":{\"id\":2}}",
         CP_MCP_NOTIFICATION, 0, ""},
        {"repeated member before the ID", "{\"jsonrpc\":\"2.0\",\"method\":\"x\",\"a\":1,\"a\":2,\"\\u0069d\":4}",
         CP_MCP_REJECTED, CP_MCP_INVALID_REQUEST, ""},
        {"deep notification", "{\"jsonrpc\":\"2.0\",\"method\":\"x\",\"params\":[[[[[[[[[[[[[[[[[[1]]]]]]]]]]]]]]]]]]}",
         CP_MCP_NOTIFICATION, 0, ""},
        {"deep request", "{\"jsonrpc\":\"2.0\",\"method\":\"x\",\"params\":[[[[[[[[[[[[[[[[[[1]]]]]]]]]]]]]]]]]],\"id\":1}",
         CP_MCP_REJECTED, CP_MCP_INVALID_REQUEST, ""},
        {"no version", "{\"id\":3,\"method\":\"x\"}",
         CP_MCP_REJECTED, CP_MCP_INVALID_REQUEST, "3"},
        {"method type without an ID", "{\"jsonrpc\":\"2.0\",\"method\":1}",
         CP_MCP_REJECTED, CP_MCP_INVALID_REQUEST, ""},
        {"member names only", "{\"foo\":\"boo\"}",
         CP_MCP_REJECTED, CP_MCP_INVALID_REQUEST, ""},
        {"cut notification", "{\"jsonrpc\":\"2.0\",\"method\":\"x\",\"a\":1,\"a\":2",
         CP_MCP_REJECTED, CP_MCP_INVALID_REQUEST, ""},
        {"invalid UTF-8 outside a string", "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"x\"}\xC3\xA9",
         CP_MCP_REJECTED, CP_MCP_PARSE_ERROR, ""},
        {"invalid UTF-8 in a name", "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"x\",\"\xFF\":1}",
         CP_MCP_REJECTED, CP_MCP_PARSE_ERROR, ""},
        {"params type", "{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"x\",\"params\":[]}",
         CP_MCP_REJECTED, CP_MCP_INVALID_PARAMS, "3"}
    };
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        CpMcpMessage message;
        cp_mcp_message_read(&tree, cases[i].line, strlen(cases[i].line),
                            &message);
        check(message.kind == cases[i].kind, cases[i].label, "kind");
        check(message.code == cases[i].code, cases[i].label, "code");
        check(strcmp(message.id.text, cases[i].id) == 0, cases[i].label, "id");
        check((message.problem != NULL)
              == (cases[i].kind == CP_MCP_REJECTED), cases[i].label, "problem");
    }
}

static void test_message_limits(void)
{
    CpMcpMessage message;
    char deep[80] = {0};
    for (size_t i = 0U; i < 20U; ++i) {
        deep[i] = '[';
        deep[20U + i] = ']';
    }
    cp_mcp_message_read(&tree, deep, 40U, &message);
    check(message.kind == CP_MCP_REJECTED
          && message.code == CP_MCP_INVALID_REQUEST, "depth", "code");

    char line[256] = "{\"jsonrpc\":\"2.0\",\"method\":\"x\",\"id\":\"";
    size_t start = strlen(line);
    for (size_t length = 128U; length <= 129U; ++length) {
        memset(&line[start], 'i', length);
        memcpy(&line[start + length], "\"}", 3U);
        cp_mcp_message_read(&tree, line, strlen(line), &message);
        check(message.kind == (length == 128U ? CP_MCP_REQUEST
                                              : CP_MCP_REJECTED),
              "id length", length == 128U ? "128 bytes" : "129 bytes");
        check(message.id.present == (length == 128U), "id length", "present");
    }
    CpMcpId number = {true, true, "1"};
    CpMcpId text = {true, false, "1"};
    CpMcpId none = {false, true, "1"};
    check(cp_mcp_id_equal(&number, &number), "id", "equal");
    check(!cp_mcp_id_equal(&number, &text), "id", "1 is not \"1\"");
    check(!cp_mcp_id_equal(&number, &none), "id", "absent");
}

/* Paths */

typedef struct {
    const char *path;
    const char *reason;
} PathCase;

static void test_paths(void)
{
    static const PathCase cases[] = {
        {"inspect-mini", ""}, {".", ""}, {"a/b.c/d", ""}, {"..x/y..z", ""},
        {"CONSOLE/COMA/COM10/nul1", ""},
        {"", "invalid_path"}, {"/etc/passwd", "path_escape"},
        {"..", "path_escape"}, {"a/../../b", "path_escape"},
        {"a/..", "path_escape"}, {"./a", "invalid_path"},
        {"a/.", "invalid_path"}, {"a//b", "invalid_path"},
        {"a/", "invalid_path"}, {"a\\..\\b", "path_escape"},
        {"C:/x", "path_escape"}, {"c:x", "path_escape"},
        {"\\\\server\\share", "path_escape"}, {"//server/share", "path_escape"},
        {"\\\\?\\C:\\x", "path_escape"}, {"//./pipe/x", "path_escape"},
        {"a.json:stream", "path_escape"}, {"NUL", "invalid_path"},
        {"a/con", "invalid_path"}, {"Aux.json/x", "invalid_path"},
        {"com1.kicad_pro", "invalid_path"}, {"x/LPT9", "invalid_path"},
        {"nul .txt", "invalid_path"}, {"CONIN$", "invalid_path"},
        {"a./b", "invalid_path"}, {"a /b", "invalid_path"},
        {"a\nb", "invalid_path"}, {"\xFF", "invalid_path"},
        {"a\xC2\x85", "invalid_path"}, {"a\"b", "invalid_path"}
    };
    char root[CP_PATH_CAP] = {0};
    check(cp_platform_canonical(root, "fixtures"), "path", "root");
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        char out[CP_PATH_CAP] = {0};
        CpError error;
        cp_error_clear(&error);
        bool ok = cp_mcp_path_resolve(root, cases[i].path, out, &error);
        check(ok == (cases[i].reason[0] == '\0'), "path", cases[i].path);
        check(strcmp(error.reason, cases[i].reason) == 0, "path reason",
              cases[i].path);
        check(!ok || strncmp(out, root, strlen(root)) == 0, "path root",
              cases[i].path);
    }
    char name[200] = {0};
    CpError error;
    char out[CP_PATH_CAP] = {0};
    memset(name, 'n', 127U);
    check(cp_mcp_path_resolve(root, name, out, &error), "path", "127 bytes");
    name[127] = 'n';
    check(!cp_mcp_path_resolve(root, name, out, &error)
          && strcmp(error.reason, "limit_exceeded") == 0, "path", "128 bytes");
}

/* Arguments */

typedef struct {
    const char *tool;
    const char *json;
    const char *problem;
} ArgumentCase;

#define POINT "\"requirement_id\":\"PWR-01\",\"point\":\"nominal\""

static void test_arguments(void)
{
    static const ArgumentCase cases[] = {
        {"inspect_part", "{\"project\":\"p\",\"reference\":\"R1\"}", NULL},
        {"inspect_part", "{\"project\":\"p\"}", "argument reference is missing"},
        {"inspect_part", "{}", "argument project is missing"},
        {"inspect_part", "{\"project\":\"p\",\"reference\":\"\"}", "reference: it is empty"},
        {"inspect_part", "{\"project\":\"p\",\"reference\":4}", "must be a string"},
        {"inspect_part", "{\"project\":\"p\",\"reference\":\"R1\",\"force\":true}", "no such argument"},
        {"inspect_net", "{\"project\":\"p\",\"reference\":\"R1\"}", "no such argument"},
        {"lookup_net", "{\"project\":\"p\",\"name\":\"GND\"}", NULL},
        {"lookup_net", "{\"project\":\"p\",\"name\":\"GND\",\"full\":true}", NULL},
        {"lookup_net", "{\"project\":\"p\",\"name\":\"GND\",\"full\":1}", "true or false"},
        {"lookup_net", "{\"project\":\"p\",\"name\":\"GND\",\"revision\":\"12\"}", "revision"},
        {"lookup_net", "{\"project\":\"p\"}", "argument name is missing"},
        {"preview_value", "{\"project\":\"p\",\"sheet\":\"s\",\"reference\":\"R1\",\"value\":\"1k\"}", NULL},
        {"preview_value", "{\"project\":\"p\",\"sheet\":\"s\",\"reference\":\"R1\"}", "argument value is missing"},
        {"preview_value", "{\"project\":\"p\",\"sheet\":\"../s\",\"reference\":\"R1\",\"value\":\"1k\"}", "sheet"},
        {"preview_value", "{\"project\":\"p\",\"sheet\":\"s\",\"reference\":\"R1\",\"value\":\"1k\",\"apply\":true}", "no such argument"},
        {"preview_block", "{\"project\":\"p\",\"sheet\":\"s\",\"reference\":\"R1\"}", NULL},
        {"preview_block", "{\"project\":\"p\",\"reference\":\"R1\"}", "argument sheet is missing"},
        {"check_part", "{\"record\":\"r\",\"reviewed\":\"b\",\"open_symbols\":true}", NULL},
        {"check_part", "{\"record\":\"r\",\"open_symbols\":\"true\"}", "true or false"},
        {"check_part", "{\"record\":\"r\",\"reviewer\":\"me\"}", "no such argument"},
        {"check_part", "{\"record\":\"r\",\"approve\":true}", "no such argument"},
        {"check_part", "{\"record\":\"r\",\"reviewed\":\"\"}", "reviewed: it is empty"},
        {"check_rails", "{\"model\":\"m\"}", NULL},
        {"check_rails", "{}", "argument model is missing"},
        {"check_rails", "{\"model\":\"m\",\"file\":\"f\"}", "no such argument"},
        {"check_rails", "{\"model\":\"m\",\"reviewer\":\"me\"}", "no such argument"},
        {"check_schematic", "{\"project\":\"p\",\"expectation\":\"e.json\"}", NULL},
        {"check_schematic", "{\"project\":\"p\"}", "expectation"},
        {"check_schematic", "{\"project\":\"p\",\"expectation\":\"e\",\"output\":\"x\"}", "no such argument"},
        {"check_requirements", "{\"file\":\"f\",\"measurements\":[{" POINT ",\"value\":5.25,\"unit\":\"V\"}]}", NULL},
        {"check_requirements", "{\"file\":\"f\",\"measurements\":[{" POINT ",\"value\":\"5\",\"unit\":\"V\"}]}", NULL},
        {"check_requirements", "{\"file\":\"f\",\"measurements\":[]}", NULL},
        {"check_requirements", "{\"file\":\"f\",\"measurements\":{}}", "must be an array"},
        {"check_requirements", "{\"file\":\"f\",\"measurements\":[4]}", "measurements[0]: it must be an object"},
        {"check_requirements", "{\"file\":\"f\",\"measurements\":[{" POINT ",\"value\":5e0,\"unit\":\"V\"}]}", "value must be a decimal"},
        {"check_requirements", "{\"file\":\"f\",\"measurements\":[{" POINT ",\"value\":5,\"unit\":\"parsec\"}]}", "value must be a decimal"},
        {"check_requirements", "{\"file\":\"f\",\"measurements\":[{" POINT ",\"value\":true,\"unit\":\"V\"}]}", "value: it has the wrong type"},
        {"check_requirements", "{\"file\":\"f\",\"measurements\":[{" POINT ",\"value\":5,\"unit\":4}]}", "unit: it has the wrong type"},
        {"check_requirements", "{\"file\":\"f\",\"measurements\":[{" POINT ",\"value\":5}]}", "required member is missing"},
        {"check_requirements", "{\"file\":\"f\",\"measurements\":[{" POINT ",\"value\":5,\"unit\":\"V\",\"waive\":1}]}", "measurements[0].waive: this member is not known"},
        {"check_requirements", "{\"file\":\"f\",\"measurements\":[{\"requirement_id\":\"a b\",\"point\":\"nominal\",\"value\":5,\"unit\":\"V\"}]}", "requirement_id is not a valid"},
        {"check_requirements", "{\"file\":\"f\",\"measurements\":[{\"requirement_id\":\"a\",\"point\":\"typ\",\"value\":5,\"unit\":\"V\"}]}", "point must be"},
        {"check_requirements", "{\"file\":\"f\",\"resolution\":{" POINT ",\"mode\":\"peak\",\"source\":\"brief#1\"}}", NULL},
        {"check_requirements", "{\"file\":\"f\",\"resolution\":{" POINT ",\"mode\":\"both\",\"source\":\"b\"}}", "mode must be"},
        {"check_requirements", "{\"file\":\"f\",\"resolution\":{" POINT ",\"mode\":\"peak\",\"source\":\"a b\"}}", "source must have"},
        {"check_requirements", "{\"file\":\"f\",\"resolution\":[]}", "must be an object"}
    };
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        CpError error;
        cp_error_clear(&error);
        check(cp_json_tree_parse(&tree, cases[i].json, strlen(cases[i].json))
              == CP_JSON_TREE_OK, "arguments", cases[i].json);
        bool ok = cp_mcp_arguments_read(&tree, 0,
            cp_mcp_tool_find(cases[i].tool), &arguments, &error);
        check(ok == (cases[i].problem == NULL), "arguments", cases[i].json);
        check(ok || strstr(error.message, cases[i].problem) != NULL,
              cases[i].json, error.message);
    }
}

static void test_measurement_limit(void)
{
    static char json[65536]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    const char *item = "{" POINT ",\"value\":1,\"unit\":\"V\"}";
    for (size_t count = 256U; count <= 257U; ++count) {
        CpSink sink;
        CpError error;
        cp_sink_buffer(&sink, json, sizeof json);
        cp_sink_text(&sink, "{\"file\":\"f\",\"measurements\":[");
        for (size_t i = 0U; i < count; ++i) {
            cp_sink_text(&sink, i == 0U ? "" : ",");
            cp_sink_text(&sink, item);
        }
        cp_sink_text(&sink, "]}");
        check(cp_json_tree_parse(&tree, json, sink.len) == CP_JSON_TREE_OK,
              "measurement limit", "parse");
        bool ok = cp_mcp_arguments_read(&tree, 0,
            cp_mcp_tool_find("check_requirements"), &arguments, &error);
        check(ok == (count == 256U), "measurement limit",
              count == 256U ? "256" : "257");
        check(arguments.requirements.evidence_count == 256U,
              "measurement limit", "stored");
    }
}

static void test_tool_names(void)
{
    static const char *const refused[] = {"approve", "waive", "reject",
        "reopen", "sign", "sign_off", "review", "shell", "tsx", "upgrade_preview", "install", "switch_version",
        "roundtrip"};
    for (size_t i = 0U; i < sizeof refused / sizeof refused[0]; ++i) {
        check(cp_mcp_tool_find(refused[i]) == NULL
              && cp_mcp_tool_unsupported(refused[i]), "tool name", refused[i]);
    }
    for (size_t i = 0U; i < (size_t)CP_MCP_TOOL_COUNT; ++i) {
        const CpMcpTool *tool = cp_mcp_tool_at(i);
        check(cp_mcp_tool_find(tool->name) == tool
              && !cp_mcp_tool_unsupported(tool->name), "tool name", tool->name);
        /* A tool reads only. No tool adds a decision to a history. A lookup
         * and a preview answer from memory and write no file. */
        check(strncmp(tool->name, "inspect_", 8U) == 0
              || strncmp(tool->name, "check_", 6U) == 0
              || strncmp(tool->name, "lookup_", 7U) == 0
              || strncmp(tool->name, "preview_", 8U) == 0, "tool only reads",
              tool->name);
        for (size_t k = 0U; k < tool->parameter_count; ++k) {
            const char *name = tool->parameters[k].name;
            check(strstr(name, "approv") == NULL
                  && strstr(name, "reviewer") == NULL
                  && strstr(name, "person") == NULL
                  && strstr(name, "decision") == NULL
                  && strstr(name, "command") == NULL, "parameter name", name);
        }
    }
    check(cp_mcp_tool_at((size_t)CP_MCP_TOOL_COUNT) == NULL, "tool name", "end");
    check(cp_mcp_tool_find("inspect") == NULL
          && !cp_mcp_tool_unsupported("inspect"), "tool name", "inspect");
}

/* The path check comes before the file is opened, so the directory can change
 * between them. Each operation must confine the file that it opened. */
typedef union {
    CpContext inspect;
    CpRequirementsWork requirements;
    struct {
        CpPartWork work;
        CpPartCheck check;
    } part;
    CpRailRun rail;
} Storage;

static Storage storage; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static void test_operation_roots(void)
{
    char inside[CP_PATH_CAP] = {0};
    char outside[CP_PATH_CAP] = {0};
    check(cp_platform_canonical(inside, "fixtures/requirements")
          && cp_platform_canonical(outside, "fixtures/part-evidence"),
          "roots", "canonical");
    for (size_t i = 0U; i < 2U; ++i) {
        const char *label = i == 0U ? "requirements in the root"
                                    : "requirements outside the root";
        CpRequirementsCheckRequest request;
        cp_zero_bytes(&request, sizeof request);
        const CpRequirementsFile file = {i == 0U ? inside : outside,
            "fixtures/requirements/requirements-resolved.json"};
        CpStatus status = cp_requirements_check_file(&file, &request,
                                                     &storage.requirements);
        check(status == (i == 0U ? CP_STATUS_GATE : CP_STATUS_INPUT), label,
              "status");
        check(strcmp(storage.requirements.result.error.reason,
                     i == 0U ? "" : "unreadable_file") == 0, label, "reason");
    }
    const CpPartRequest part = {"fixtures/part-evidence/records/resistor.json",
                                NULL, false, inside};
    check(cp_part_check_run(&part, &storage.part.work, &storage.part.check)
          == CP_STATUS_INPUT
          && strcmp(storage.part.check.error.reason, "unreadable_file") == 0,
          "record outside the root", "reason");
    check(cp_rail_check_run("fixtures/rails/nominal.rails.json", inside,
                            &storage.rail) == CP_STATUS_INPUT
          && strcmp(storage.rail.error.error.reason, "unreadable_input") == 0,
          "rail model outside the root", "reason");
    const CpInspectRequest project = {"fixtures/inspect-mini", NULL, NULL,
                                      inside};
    cp_context_init(&storage.inspect);
    check(cp_inspect_run(&storage.inspect, &project) == (int)CP_STATUS_INPUT
          && strcmp(storage.inspect.error.reason, "path_escape") == 0,
          "project outside the root", "reason");
}

/* Give the part of the tools list that starts at key, up to the next close. */
static bool listed(const char *list, const char *key, const char *text)
{
    const char *at = strstr(list, key);
    const char *end = at == NULL ? NULL : strchr(at, '}');
    const char *found = at == NULL ? NULL : strstr(at, text);
    return (bool)(end != NULL && found != NULL && found < end);
}

/* The descriptions tell a client which file to give and what ok means. They
 * must agree with the constants that the loaders and the reports use. */
static void test_descriptions(void)
{
    static char list[65536];
    static CpRequirementsDocument document;
    static const char wrong[] = "{\"schema\":\"" COPPERLINE_REQUIREMENTS_REPORT_SCHEMA "\"}";
    CpSink sink;
    const CpMcpId id = {true, true, "1"};
    cp_sink_buffer(&sink, list, sizeof list);
    cp_mcp_write_tools(&sink, &id, CP_MCP_ERA_MODERN, NULL);
    check(!sink.failed && sink.len < sizeof list, "description", "tools list");
    list[sink.len < sizeof list ? sink.len : 0U] = '\0';
    check(listed(list, "\"file\":{\"description\":\"Relative path of the requirements",
                 COPPERLINE_REQUIREMENTS_SCHEMA "."), "description", "requirements input");
    check(strstr(list, COPPERLINE_REQUIREMENTS_REPORT_SCHEMA) == NULL, "description",
          "no input has the report schema");
    check(listed(list, "\"record\":", COPPERLINE_PART_SCHEMA "."), "description",
          "part record");
    check(listed(list, "\"model\":", COPPERLINE_RAIL_MODEL_SCHEMA "."),
          "description", "rail model");
    check(listed(list, "\"ok\":", "also when the result omits the report"),
          "description", "ok of an omitted report");
    check(cp_requirements_load(wrong, strlen(wrong), &document)
          == CP_REQ_LOAD_INVALID_SCHEMA, "description", "report schema as input");
}

int main(void)
{
    test_sink();
    test_messages();
    test_descriptions();
    test_message_limits();
    test_paths();
    test_arguments();
    test_measurement_limit();
    test_tool_names();
    test_operation_roots();
    if (failures != 0) {
        return 1;
    }
    return puts("PASS unit_mcp") == EOF ? 1 : 0;
}
