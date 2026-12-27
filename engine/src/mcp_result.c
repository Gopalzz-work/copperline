#include "mcp_result.h"
#include "copperline/copperline.h"
#include "text.h"

#define RESULT_SCHEMA "copperline.mcp-result.v1"
#define VERSION_MODERN "2026-07-28"
#define VERSION_LEGACY "2025-11-25"
#define VERSION_OLD "2025-06-18"

static const char instructions[] =
    "Copperline gives read-only access to KiCad 10 projects and design data below one server root. "
    "Each tool runs the same operation as the copperline command and returns its report. "
    "A successful call is not a verified design: read verdict, outstanding and unverified_claims. "
    "The server cannot approve, waive, sign off or name a reviewer. "
    "lookup_net, preview_value and preview_block give fast local answers that KiCad did not check. "
    "The server does not change files below the root, run a shell or TSX, use the network, install software or switch the KiCad version. "
    "Not supported here: round-trip copy, upgrade preview, symbol generation, routing, export and release. "
    "The command copperline check upgrade compares a project with its upgrade.";

const char *cp_mcp_era_version(CpMcpEra era)
{
    switch (era) {
    case CP_MCP_ERA_OLD: return VERSION_OLD;
    case CP_MCP_ERA_MODERN: return VERSION_MODERN;
    case CP_MCP_ERA_LEGACY:
    case CP_MCP_ERA_NONE:
    default: return VERSION_LEGACY;
    }
}

static void write_integer(CpJsonWriter *w, const char *key, int value)
{
    cp_json_write_micro(w, key, (int64_t)value * INT64_C(1000000));
}

static void write_id(CpJsonWriter *w, const CpMcpId *id)
{
    if (id == NULL || !id->present) {
        return;
    }
    if (id->number) {
        size_t length = 0U;
        while (id->text[length] != '\0') {
            length++;
        }
        cp_json_write_checked(w, "id", id->text, length);
    } else {
        cp_json_write_text(w, "id", id->text);
    }
}

static void message_open(CpJsonWriter *w, CpSink *sink, const CpMcpId *id)
{
    cp_json_write_init_sink(w, sink);
    cp_json_write_object(w, NULL);
    cp_json_write_text(w, "jsonrpc", "2.0");
    write_id(w, id);
}

static void message_close(CpJsonWriter *w, CpSink *sink)
{
    cp_json_write_end(w);
    if (!cp_json_write_finish(w)) {
        sink->failed = true;
    }
}

static void write_server(CpJsonWriter *w, const char *key)
{
    cp_json_write_object(w, key);
    cp_json_write_text(w, "name", "copperline");
    cp_json_write_text(w, "title", "Copperline");
    cp_json_write_text(w, "version", COPPERLINE_VERSION);
    cp_json_write_end(w);
}

static void result_open(CpJsonWriter *w, CpMcpEra era)
{
    cp_json_write_object(w, "result");
    if (era == CP_MCP_ERA_MODERN) {
        cp_json_write_text(w, "resultType", "complete");
        cp_json_write_object(w, "_meta");
        write_server(w, "io.modelcontextprotocol/serverInfo");
        cp_json_write_end(w);
    }
}

static void write_cache(CpJsonWriter *w)
{
    cp_json_write_uint(w, "ttlMs", 0ULL);
    cp_json_write_text(w, "cacheScope", "private");
}

static void write_capabilities(CpJsonWriter *w, CpMcpEra era,
                               const CpMcpExtension *extension)
{
    cp_json_write_object(w, "capabilities");
    cp_json_write_object(w, "tools");
    cp_json_write_end(w);
    if (extension != NULL) {
        extension->write_capabilities(w, era);
    }
    cp_json_write_end(w);
}

void cp_mcp_write_empty(CpSink *sink, const CpMcpId *id)
{
    CpJsonWriter w;
    message_open(&w, sink, id);
    cp_json_write_object(&w, "result");
    cp_json_write_end(&w);
    message_close(&w, sink);
}

static void write_instructions(CpJsonWriter *w, const CpMcpExtension *extension)
{
    cp_json_write_text(w, "instructions",
                       extension == NULL ? instructions : extension->instructions);
}

void cp_mcp_write_initialize(CpSink *sink, const CpMcpId *id, CpMcpEra era,
                             const CpMcpExtension *extension)
{
    CpJsonWriter w;
    message_open(&w, sink, id);
    cp_json_write_object(&w, "result");
    cp_json_write_text(&w, "protocolVersion", cp_mcp_era_version(era));
    write_capabilities(&w, era, extension);
    write_server(&w, "serverInfo");
    write_instructions(&w, extension);
    cp_json_write_end(&w);
    message_close(&w, sink);
}

/* All revisions that the server supports, the latest first. The specification
 * says for the error: "listing the versions it does support". */
static void write_versions(CpJsonWriter *w, const char *key)
{
    cp_json_write_array(w, key);
    cp_json_write_text(w, NULL, VERSION_MODERN);
    cp_json_write_text(w, NULL, VERSION_LEGACY);
    cp_json_write_text(w, NULL, VERSION_OLD);
    cp_json_write_end(w);
}

void cp_mcp_write_discover(CpSink *sink, const CpMcpId *id,
                           const CpMcpExtension *extension)
{
    CpJsonWriter w;
    message_open(&w, sink, id);
    result_open(&w, CP_MCP_ERA_MODERN);
    write_versions(&w, "supportedVersions");
    write_capabilities(&w, CP_MCP_ERA_MODERN, extension);
    write_instructions(&w, extension);
    write_cache(&w);
    cp_json_write_end(&w);
    message_close(&w, sink);
}

void cp_mcp_write_error(CpSink *sink, const CpMcpId *id, int code, // NOLINT(bugprone-easily-swappable-parameters)
                        const char *message, const char *requested)
{
    CpJsonWriter w;
    message_open(&w, sink, id);
    cp_json_write_object(&w, "error");
    write_integer(&w, "code", code);
    cp_json_write_text(&w, "message", message);
    if (requested != NULL) {
        cp_json_write_object(&w, "data");
        write_versions(&w, "supported");
        cp_json_write_text(&w, "requested", requested);
        cp_json_write_end(&w);
    }
    cp_json_write_end(&w);
    message_close(&w, sink);
}

/* Schemas */

static void write_type(CpJsonWriter *w, const char *key, const char *type, // NOLINT(bugprone-easily-swappable-parameters)
                       const char *description)
{
    cp_json_write_object(w, key);
    cp_json_write_text(w, "type", type);
    if (description != NULL) {
        cp_json_write_text(w, "description", description);
    }
    cp_json_write_end(w);
}

static void write_choice(CpJsonWriter *w, const char *key,
                         const char *const values[5])
{
    cp_json_write_object(w, key);
    cp_json_write_text(w, "type", "string");
    cp_json_write_array(w, "enum");
    for (size_t i = 0U; i < 5U && values[i] != NULL; ++i) {
        cp_json_write_text(w, NULL, values[i]);
    }
    cp_json_write_end(w);
    cp_json_write_end(w);
}

static void close_object(CpJsonWriter *w, const char *const names[4])
{
    cp_json_write_end(w);
    cp_json_write_array(w, "required");
    for (size_t i = 0U; i < 4U; ++i) {
        cp_json_write_text(w, NULL, names[i]);
    }
    cp_json_write_end(w);
    cp_json_write_bool(w, "additionalProperties", false);
}

static void write_requirement_place(CpJsonWriter *w)
{
    cp_json_write_text(w, "type", "object");
    cp_json_write_object(w, "properties");
    write_type(w, "requirement_id", "string", NULL);
    write_choice(w, "point", (const char *const[5]){"nominal", "worst_case",
                                                    "transient", NULL});
}

static void write_measurements(CpJsonWriter *w)
{
    cp_json_write_text(w, "type", "array");
    cp_json_write_uint(w, "maxItems",
                       (unsigned long long)CP_REQ_OP_MAX_EVIDENCE);
    cp_json_write_object(w, "items");
    write_requirement_place(w);
    cp_json_write_object(w, "value");
    cp_json_write_array(w, "type");
    cp_json_write_text(w, NULL, "string");
    cp_json_write_text(w, NULL, "number");
    cp_json_write_end(w);
    cp_json_write_text(w, "description",
        "Exact decimal with at most six fractional digits and no exponent.");
    cp_json_write_end(w);
    write_type(w, "unit", "string", "Supported unit, for example V or A.");
    close_object(w, (const char *const[4]){"requirement_id", "point", "value",
                                           "unit"});
    cp_json_write_end(w);
}

static void write_resolution(CpJsonWriter *w)
{
    write_requirement_place(w);
    write_choice(w, "mode",
                 (const char *const[5]){"continuous", "peak", NULL});
    write_type(w, "source", "string",
        "Where the answer comes from, without spaces. It is a statement of the caller.");
    close_object(w, (const char *const[4]){"requirement_id", "point", "mode",
                                           "source"});
}

static void write_parameter(CpJsonWriter *w, const CpMcpParameter *parameter)
{
    cp_json_write_object(w, parameter->name);
    cp_json_write_text(w, "description", parameter->description);
    switch (parameter->kind) {
    case CP_MCP_ARG_BOOLEAN:
        cp_json_write_text(w, "type", "boolean");
        break;
    case CP_MCP_ARG_MEASUREMENTS:
        write_measurements(w);
        break;
    case CP_MCP_ARG_RESOLUTION:
        write_resolution(w);
        break;
    case CP_MCP_ARG_PATH:
    case CP_MCP_ARG_OTHER_PATH:
    case CP_MCP_ARG_NAME:
    default:
        cp_json_write_text(w, "type", "string");
        cp_json_write_uint(w, "minLength", 1ULL);
        cp_json_write_uint(w, "maxLength", parameter->kind == CP_MCP_ARG_NAME
            ? (unsigned long long)CP_TEXT_CAP - 1ULL
            : (unsigned long long)CP_PATH_CAP - 1ULL);
        break;
    }
    cp_json_write_end(w);
}

static void write_input_schema(CpJsonWriter *w, const CpMcpTool *tool)
{
    cp_json_write_object(w, "inputSchema");
    cp_json_write_text(w, "type", "object");
    cp_json_write_object(w, "properties");
    for (size_t i = 0U; i < tool->parameter_count; ++i) {
        write_parameter(w, &tool->parameters[i]);
    }
    cp_json_write_end(w);
    cp_json_write_array(w, "required");
    for (size_t i = 0U; i < tool->parameter_count; ++i) {
        if (tool->parameters[i].required) {
            cp_json_write_text(w, NULL, tool->parameters[i].name);
        }
    }
    cp_json_write_end(w);
    cp_json_write_bool(w, "additionalProperties", false);
    cp_json_write_end(w);
}

static void write_nullable(CpJsonWriter *w, const char *key, const char *type, // NOLINT(bugprone-easily-swappable-parameters)
                           const char *description)
{
    cp_json_write_object(w, key);
    cp_json_write_array(w, "type");
    cp_json_write_text(w, NULL, type);
    cp_json_write_text(w, NULL, "null");
    cp_json_write_end(w);
    cp_json_write_text(w, "description", description);
    cp_json_write_end(w);
}

/* The members of the result, in the order in which they are written. */
typedef struct {
    const char *name;
    const char *type;
    const char *description;
} Member;

static const Member members[] = {
    {"schema", "string", "Always " RESULT_SCHEMA "."},
    {"tool", "string", NULL},
    {"kind", "string", "inspection or check."},
    {"ok", "boolean", "The member ok of the report, also when the result omits the report. False when the operation failed."},
    {"exit_status", "integer", "Exit status of the copperline command for the same input."},
    {"complete", "boolean", "True when the operation had something to examine and each item has a result. The report never says something else."},
    {"verdict", "string", "none for an inspection. pass, fail, incomplete or error for a check."},
    {"design_verified", "boolean", "Always false. No tool of this server verifies a design."},
    {"authority", "string", "Always none. The result is not an approval."},
    {"summary", "string", NULL},
    {"changed", "object", "The changed scope. The tools change nothing."},
    {"outstanding", "array", "Open checks and missing information, with stable IDs."},
    {"outstanding_count", "integer", "Number of open items, also those that outstanding omits."},
    {"outstanding_truncated", "boolean", NULL},
    {"unverified_claims", "array", "Statements of a record or of the caller that Copperline did not verify."},
    {"report_bytes", "integer", "Full size of the report."},
    {"report_limit_bytes", "integer", NULL},
    {"report_truncated", "boolean", "True when the report did not fit and report is null."}
};

static void write_output_schema(CpJsonWriter *w)
{
    cp_json_write_object(w, "outputSchema");
    cp_json_write_text(w, "type", "object");
    cp_json_write_object(w, "properties");
    for (size_t i = 0U; i < sizeof members / sizeof members[0]; ++i) {
        write_type(w, members[i].name, members[i].type,
                   members[i].description);
    }
    write_nullable(w, "miss_basis", "string",
        "What a confirmed miss of check_part rests on: proved_differences, or reviewed_rejection for the unverified statement of a reviewer. Otherwise null.");
    write_nullable(w, "open_symbol_count", "integer",
        "Number of stock symbols that no proof rules out, also when the report was omitted. Null when check_part did not compare symbols.");
    write_nullable(w, "session", "object",
        "What lookup_net or a preview did again for this call: files_compared, files_parsed, files_reused, installations_checked, installations_reused, kicad_processes and full. It is not a part of the report. Null for each other tool.");
    write_nullable(w, "error", "object", "Category, reason, message and recovery.");
    write_nullable(w, "report_omitted", "object",
        "Reason, message and recovery when a finished operation has a result but the report is not in it. The other members still describe the full operation.");
    write_nullable(w, "report", "object",
        "The same report that the copperline command writes for this input.");
    cp_json_write_end(w);
    cp_json_write_array(w, "required");
    for (size_t i = 0U; i < sizeof members / sizeof members[0]; ++i) {
        cp_json_write_text(w, NULL, members[i].name);
    }
    cp_json_write_text(w, NULL, "miss_basis");
    cp_json_write_text(w, NULL, "open_symbol_count");
    cp_json_write_text(w, NULL, "session");
    cp_json_write_text(w, NULL, "error");
    cp_json_write_text(w, NULL, "report_omitted");
    cp_json_write_text(w, NULL, "report");
    cp_json_write_end(w);
    cp_json_write_bool(w, "additionalProperties", false);
    cp_json_write_end(w);
}

static void write_tool(CpJsonWriter *w, const CpMcpTool *tool)
{
    cp_json_write_object(w, NULL);
    cp_json_write_text(w, "name", tool->name);
    cp_json_write_text(w, "title", tool->title);
    cp_json_write_text(w, "description", tool->description);
    write_input_schema(w, tool);
    write_output_schema(w);
    cp_json_write_object(w, "annotations");
    cp_json_write_bool(w, "readOnlyHint", true);
    cp_json_write_bool(w, "destructiveHint", false);
    cp_json_write_bool(w, "idempotentHint", true);
    cp_json_write_bool(w, "openWorldHint", false);
    cp_json_write_end(w);
    cp_json_write_end(w);
}

void cp_mcp_write_tools(CpSink *sink, const CpMcpId *id, CpMcpEra era,
                        const CpMcpExtension *extension)
{
    CpJsonWriter w;
    message_open(&w, sink, id);
    result_open(&w, era);
    cp_json_write_array(&w, "tools");
    for (size_t i = 0U; i < (size_t)CP_MCP_TOOL_COUNT; ++i) {
        write_tool(&w, cp_mcp_tool_at(i));
    }
    if (extension != NULL) {
        extension->write_tools(&w);
    }
    cp_json_write_end(&w);
    if (era == CP_MCP_ERA_MODERN) {
        write_cache(&w);
    }
    cp_json_write_end(&w);
    message_close(&w, sink);
}

/* Results */

static void write_outstanding(CpJsonWriter *w, const CpMcpView *view)
{
    cp_json_write_array(w, "outstanding");
    for (size_t i = 0U; i < view->outstanding_stored; ++i) {
        const CpMcpItem *item = &view->outstanding[i];
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "id", item->id);
        cp_json_write_text(w, "state", item->state);
        cp_json_write_text(w, "reason", item->reason);
        cp_json_write_text(w, "message", item->message);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
    cp_json_write_uint(w, "outstanding_count",
                       (unsigned long long)view->outstanding_count);
    cp_json_write_bool(w, "outstanding_truncated",
        (bool)(view->outstanding_more
               || view->outstanding_count > view->outstanding_stored));
}

static void write_claims(CpJsonWriter *w, const CpMcpView *view)
{
    cp_json_write_array(w, "unverified_claims");
    for (size_t i = 0U; i < view->claim_count; ++i) {
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "id", view->claims[i].id);
        cp_json_write_text(w, "value", view->claims[i].value);
        cp_json_write_text(w, "message", view->claims[i].message);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

static void write_failure(CpJsonWriter *w, const CpError *error)
{
    if (error->status == CP_STATUS_OK) {
        cp_json_write_null(w, "error");
        return;
    }
    cp_json_write_object(w, "error");
    cp_json_write_text(w, "category", error->category);
    cp_json_write_text(w, "reason", error->reason);
    cp_json_write_text(w, "message", error->message);
    cp_json_write_optional(w, "recovery", error->recovery);
    cp_json_write_end(w);
}

static void write_omission(CpJsonWriter *w, const CpError *omission)
{
    if (omission->status == CP_STATUS_OK) {
        cp_json_write_null(w, "report_omitted");
        return;
    }
    cp_json_write_object(w, "report_omitted");
    cp_json_write_text(w, "reason", omission->reason);
    cp_json_write_text(w, "message", omission->message);
    cp_json_write_text(w, "recovery", omission->recovery);
    cp_json_write_end(w);
}

static void write_session(CpJsonWriter *w, const CpMcpView *view)
{
    const CpSessionWork *work = &view->work;
    if (!view->has_work) {
        cp_json_write_null(w, "session");
        return;
    }
    cp_json_write_object(w, "session");
    cp_json_write_bool(w, "full", work->full);
    cp_json_write_uint(w, "files_compared", work->files_compared);
    cp_json_write_uint(w, "files_parsed", work->files_parsed);
    cp_json_write_uint(w, "files_reused", work->files_reused);
    cp_json_write_uint(w, "installations_checked", work->installations_checked);
    cp_json_write_uint(w, "installations_reused", work->installations_reused);
    cp_json_write_uint(w, "kicad_processes", work->processes);
    cp_json_write_end(w);
}

static void write_envelope(CpSink *sink, const CpMcpTool *tool,
                           const CpMcpView *view, const char *report)
{
    CpJsonWriter w;
    cp_json_write_init_sink(&w, sink);
    cp_json_write_object(&w, NULL);
    cp_json_write_text(&w, "schema", RESULT_SCHEMA);
    cp_json_write_text(&w, "tool", tool->name);
    cp_json_write_text(&w, "kind", view->kind);
    cp_json_write_bool(&w, "ok", view->ok);
    cp_json_write_uint(&w, "exit_status", (unsigned long long)view->status);
    cp_json_write_bool(&w, "complete", view->complete);
    cp_json_write_text(&w, "verdict", view->verdict);
    cp_json_write_bool(&w, "design_verified", false);
    cp_json_write_text(&w, "authority", "none");
    cp_json_write_text(&w, "summary", view->summary);
    cp_json_write_object(&w, "changed");
    cp_json_write_bool(&w, "changed", false);
    cp_json_write_array(&w, "files");
    cp_json_write_end(&w);
    cp_json_write_end(&w);
    write_outstanding(&w, view);
    write_claims(&w, view);
    cp_json_write_optional(&w, "miss_basis", view->miss_basis);
    if (view->has_open) {
        cp_json_write_uint(&w, "open_symbol_count",
                           (unsigned long long)view->open_symbols);
    } else {
        cp_json_write_null(&w, "open_symbol_count");
    }
    cp_json_write_uint(&w, "report_bytes",
                       (unsigned long long)view->report_bytes);
    cp_json_write_uint(&w, "report_limit_bytes",
                       (unsigned long long)view->report_limit);
    cp_json_write_bool(&w, "report_truncated",
        (bool)(!view->has_report && view->report_bytes > view->report_limit));
    write_session(&w, view);
    write_failure(&w, &view->error);
    write_omission(&w, &view->omission);
    if (view->has_report) {
        cp_json_write_checked(&w, "report", report, view->report_bytes);
    } else {
        cp_json_write_null(&w, "report");
    }
    cp_json_write_end(&w);
    if (w.failed) {
        sink->failed = true;
    }
}

/* Write JSON text as the content of a JSON string. */
static bool emit_escaped(void *context, const char *data, size_t len)
{
    CpSink *sink = (CpSink *)context;
    for (size_t i = 0U; i < len; ++i) {
        if (data[i] == '"' || data[i] == '\\') {
            cp_sink_char(sink, '\\');
        }
        cp_sink_char(sink, data[i]);
    }
    return (bool)!sink->failed;
}

void cp_mcp_write_result(CpSink *sink, const CpMcpId *id, CpMcpEra era,
                         const CpMcpTool *tool, const CpMcpView *view,
                         const char *report)
{
    CpJsonWriter w;
    char block[256] = {0};
    CpSink escaped;
    message_open(&w, sink, id);
    result_open(&w, era);
    cp_json_write_array(&w, "content");
    cp_json_write_object(&w, NULL);
    cp_json_write_text(&w, "type", "text");
    cp_json_write_checked(&w, "text", "\"", 1U);
    cp_sink_blocks(&escaped, block, sizeof block, emit_escaped, sink);
    write_envelope(&escaped, tool, view, report);
    if (!cp_sink_flush(&escaped)) {
        sink->failed = true;
    }
    cp_sink_char(sink, '"');
    cp_json_write_end(&w);
    cp_json_write_end(&w);
    cp_json_write_checked(&w, "structuredContent", "", 0U);
    write_envelope(sink, tool, view, report);
    cp_json_write_bool(&w, "isError",
                       (bool)(view->error.status != CP_STATUS_OK));
    cp_json_write_end(&w);
    message_close(&w, sink);
}

/* The parts of an answer, for an extension */

void cp_mcp_message_open(CpJsonWriter *w, CpSink *sink, const CpMcpId *id)
{
    message_open(w, sink, id);
}

void cp_mcp_message_close(CpJsonWriter *w, CpSink *sink)
{
    message_close(w, sink);
}

void cp_mcp_result_meta(CpJsonWriter *w)
{
    cp_json_write_object(w, "_meta");
    write_server(w, "io.modelcontextprotocol/serverInfo");
    cp_json_write_end(w);
}

bool cp_mcp_emit_escaped(void *context, const char *data, size_t len)
{
    return emit_escaped(context, data, len);
}
