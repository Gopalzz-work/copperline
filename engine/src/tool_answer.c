#include "tool_answer.h"
#include "mcp_result.h"
#include "text.h"

/* Start a member whose value the caller writes to the sink. */
static void open_value(CpJsonWriter *w, const char *key)
{
    cp_json_write_checked(w, key, "", 0U);
}

enum {
    PADDING = 64 /* The place of "=" in the digits. */
};

/* Write bytes as Base64 text with padding (RFC 4648). */
static void write_base64(CpSink *sink, const uint8_t *data, size_t size)
{
    static const char digits[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/=";
    for (size_t i = 0U; i < size; i += 3U) {
        size_t left = size - i;
        uint32_t bits = (uint32_t)data[i] << 16U;
        bits |= left > 1U ? (uint32_t)data[i + 1U] << 8U : 0U;
        bits |= left > 2U ? (uint32_t)data[i + 2U] : 0U;
        cp_sink_char(sink, digits[(bits >> 18U) & 63U]);
        cp_sink_char(sink, digits[(bits >> 12U) & 63U]);
        cp_sink_char(sink, digits[left > 1U ? (bits >> 6U) & 63U : PADDING]);
        cp_sink_char(sink, digits[left > 2U ? bits & 63U : PADDING]);
    }
}

static void write_report_text(CpJsonWriter *w, CpSink *sink, const CpToolAnswer *answer)
{
    char block[256] = {0};
    CpSink escaped;
    cp_json_write_object(w, NULL);
    cp_json_write_text(w, "type", "text");
    open_value(w, "text");
    cp_sink_char(sink, '"');
    cp_sink_blocks(&escaped, block, sizeof block, cp_mcp_emit_escaped, sink);
    cp_sink_bytes(&escaped, answer->report, answer->length);
    if (!cp_sink_flush(&escaped)) {
        sink->failed = true;
    }
    cp_sink_char(sink, '"');
    cp_json_write_end(w);
}

void cp_tool_write_result(CpJsonWriter *w, CpSink *sink, const CpToolAnswer *answer)
{
    cp_json_write_array(w, "content");
    write_report_text(w, sink, answer);
    if (answer->picture != NULL) {
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "type", "image");
        open_value(w, "data");
        cp_sink_char(sink, '"');
        write_base64(sink, answer->picture, answer->picture_size);
        cp_sink_char(sink, '"');
        cp_json_write_text(w, "mimeType", "image/png");
        cp_json_write_end(w);
    }
    if (answer->note != NULL) {
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "type", "text");
        cp_json_write_text(w, "text", answer->note);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
    open_value(w, "structuredContent");
    cp_sink_bytes(sink, answer->report, answer->length);
    cp_json_write_bool(w, "isError", answer->is_error);
}

void cp_tool_write_answer(CpSink *sink, const CpMcpId *id, CpMcpEra era,
                          const CpToolAnswer *answer)
{
    CpJsonWriter w;
    cp_mcp_message_open(&w, sink, id);
    cp_json_write_object(&w, "result");
    if (era == CP_MCP_ERA_MODERN) {
        cp_json_write_text(&w, "resultType", "complete");
        cp_mcp_result_meta(&w);
    }
    cp_tool_write_result(&w, sink, answer);
    cp_json_write_end(&w);
    cp_mcp_message_close(&w, sink);
}

/* Schemas */

static void write_words(CpJsonWriter *w, const char *choices)
{
    char word[CP_NAME_CAP];
    size_t len = 0U;
    cp_json_write_array(w, "enum");
    for (size_t i = 0U; i < (size_t)CP_PATH_CAP; ++i) {
        bool end = (bool)(choices[i] == '\0' || choices[i] == '|');
        if (!end && len + 1U < sizeof word) {
            word[len] = choices[i];
            len++;
            continue;
        }
        word[len] = '\0';
        cp_json_write_text(w, NULL, word);
        len = 0U;
        if (choices[i] == '\0') {
            break;
        }
    }
    cp_json_write_end(w);
}

static void write_parameter(CpJsonWriter *w, const CpToolParameter *p)
{
    cp_json_write_object(w, p->name);
    cp_json_write_text(w, "description", p->description);
    switch (p->kind) {
    case CP_TOOL_FLAG:
        cp_json_write_text(w, "type", "boolean");
        break;
    case CP_TOOL_NUMBER:
        cp_json_write_text(w, "type", "integer");
        cp_json_write_uint(w, "minimum", p->low);
        cp_json_write_uint(w, "maximum", p->high);
        break;
    case CP_TOOL_LIST:
        cp_json_write_text(w, "type", "array");
        cp_json_write_uint(w, "maxItems", (unsigned long long)CP_TOOL_MAX_LIST);
        cp_json_write_object(w, "items");
        cp_json_write_text(w, "type", "string");
        cp_json_write_end(w);
        break;
    case CP_TOOL_CHOICE:
        cp_json_write_text(w, "type", "string");
        write_words(w, p->choices);
        break;
    case CP_TOOL_PATH:
    case CP_TOOL_TEXT:
    default:
        cp_json_write_text(w, "type", "string");
        cp_json_write_uint(w, "minLength", 1ULL);
        cp_json_write_uint(w, "maxLength", p->high > 0U ? (unsigned long long)p->high
            : (unsigned long long)CP_PATH_CAP - 1ULL);
        break;
    }
    cp_json_write_end(w);
}

static void write_input(CpJsonWriter *w, const CpTool *tool)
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

static void write_member(CpJsonWriter *w, const CpToolMember *member)
{
    cp_json_write_object(w, member->name);
    if (cp_text_is(member->type, "object or null")) {
        cp_json_write_array(w, "type");
        cp_json_write_text(w, NULL, "object");
        cp_json_write_text(w, NULL, "null");
        cp_json_write_end(w);
    } else {
        cp_json_write_text(w, "type", member->type);
    }
    cp_json_write_text(w, "description", member->description);
    cp_json_write_end(w);
}

/* The members of an error. Each one is a text, except for the numbers. */
static void write_error(CpJsonWriter *w)
{
    static const CpToolMember names[] = {
        {"category", "string", "Kind of error."},
        {"code", "integer", "Exit status of the command."},
        {"reason", "string", "Stable name of the error."},
        {"check", "string", "The check that refused."},
        {"object", "string", "What the check is about."},
        {"measured", "string", "What the check found."},
        {"limit", "string", "What the check permits."},
        {"message", "string", "The error as a sentence."},
        {"recovery", "string", "The next step."},
        {"line", "integer", "Line in the board file."},
        {"column", "integer", "Column in the board file."}
    };
    enum { NAME_COUNT = sizeof names / sizeof names[0], REQUIRED = 9 };
    cp_json_write_object(w, "error");
    cp_json_write_text(w, "type", "object");
    cp_json_write_object(w, "properties");
    for (size_t i = 0U; i < (size_t)NAME_COUNT; ++i) {
        write_member(w, &names[i]);
    }
    cp_json_write_end(w);
    cp_json_write_array(w, "required");
    for (size_t i = 0U; i < (size_t)REQUIRED; ++i) {
        cp_json_write_text(w, NULL, names[i].name);
    }
    cp_json_write_end(w);
    cp_json_write_end(w);
}

/* Each tool can answer with its own report, a refusal or a run. inspect_run
 * gives the report of another tool, so its schema permits other members. */
static void write_output(CpJsonWriter *w, const CpTool *tool)
{
    static const CpToolMember first[] = {
        {"schema", "string", "Name and version of the report."},
        {"ok", "boolean", "False after an error, and also when a check found a failure or is not complete."},
        {"operation", "string", "The command that made the report."}
    };
    static const CpToolMember last[] = {
        {"run", "object", "The work needs more time: run_id, state and time_left_ms. Call inspect_run."},
        {"next", "string", "What to do about the run."}
    };
    cp_json_write_object(w, "outputSchema");
    cp_json_write_text(w, "type", "object");
    cp_json_write_object(w, "properties");
    for (size_t i = 0U; i < sizeof first / sizeof first[0]; ++i) {
        write_member(w, &first[i]);
    }
    for (size_t i = 0U; i < tool->member_count; ++i) {
        write_member(w, &tool->members[i]);
    }
    for (size_t i = 0U; i < sizeof last / sizeof last[0]; ++i) {
        write_member(w, &last[i]);
    }
    write_error(w);
    cp_json_write_end(w);
    cp_json_write_array(w, "required");
    for (size_t i = 0U; i < sizeof first / sizeof first[0]; ++i) {
        cp_json_write_text(w, NULL, first[i].name);
    }
    cp_json_write_end(w);
    cp_json_write_bool(w, "additionalProperties",
                       (bool)(tool->action == CP_TOOL_INSPECT_RUN));
    cp_json_write_end(w);
}

void cp_tool_write_schema(CpJsonWriter *w, const CpTool *tool)
{
    bool reads = (bool)(!tool->writes && tool->action != CP_TOOL_CANCEL_RUN);
    cp_json_write_object(w, NULL);
    cp_json_write_text(w, "name", tool->name);
    cp_json_write_text(w, "title", tool->title);
    cp_json_write_text(w, "description", tool->description);
    write_input(w, tool);
    write_output(w, tool);
    cp_json_write_object(w, "annotations");
    cp_json_write_bool(w, "readOnlyHint", reads);
    cp_json_write_bool(w, "destructiveHint", false);
    cp_json_write_bool(w, "idempotentHint", true);
    cp_json_write_bool(w, "openWorldHint", false);
    cp_json_write_end(w);
    cp_json_write_end(w);
}
