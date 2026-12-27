#include "guide_cli.h"
#include "board_json.h"
#include "copperline_guide.h"
#include "text.h"

static const CpRefusalRule rules[] = {
    {"usage", NULL, "arguments", CP_REFUSAL_ARGUMENT, NULL, "no arguments"}
};

const CpRefusalTable cp_guide_refusals = {rules, sizeof rules / sizeof rules[0], NULL};

/* The guide is one text of the report. */
static void put_guide(CpBoardJson *json)
{
    char part[CP_JSON_CHAR_CAP];
    cp_board_json_field(json, "guide");
    cp_board_json_raw(json, "\"");
    for (size_t line = 0U; line < sizeof cp_guide_lines / sizeof cp_guide_lines[0]; ++line) {
        const char *text = cp_guide_lines[line];
        size_t len = 0U;
        while (text[len] != '\0') {
            len++;
        }
        size_t used = 1U;
        for (size_t at = 0U; at < len && used > 0U; at += used) {
            used = cp_json_char(&text[at], len - at, part);
            cp_board_json_raw(json, part);
        }
    }
    cp_board_json_raw(json, "\"");
}

int cp_guide_cli_write(int argc, char **argv, CpSink *out)
{
    CpBoardJson json;
    bool good = (bool)(argc == 2);
    cp_board_json_init(&json, out);
    cp_board_json_first(&json, "schema");
    cp_board_json_string(&json, "copperline.agent-guide.v1");
    cp_board_json_field(&json, "ok");
    cp_board_json_bool(&json, good);
    cp_board_json_field(&json, "operation");
    cp_board_json_string(&json, "guide");
    if (good) {
        put_guide(&json);
    } else {
        CpError error;
        const CpRefusalFacts facts = {NULL, NULL, argc > 2 ? argv[2] : "none", NULL, "1 or more"};
        cp_error_set(&error, CP_STATUS_INPUT, "invalid_input", "usage",
            "The command has no arguments.", "Usage: copperline guide");
        cp_refusal_write(&json, &cp_guide_refusals, &error, &facts);
        cp_board_json_raw(&json, "}");
    }
    if (!cp_board_json_finish(&json)) {
        return (int)CP_STATUS_INTERNAL;
    }
    return good ? (int)CP_STATUS_OK : (int)CP_STATUS_INPUT;
}

int cp_guide_cli_run(int argc, char **argv, FILE *out)
{
    CpSink sink;
    cp_sink_file(&sink, out);
    return cp_guide_cli_write(argc, argv, &sink);
}

static const CpToolMember members[] = {
    {"guide", "string", "The guide as Markdown text."}
};

const CpTool cp_tool_read_guide = {
    "read_guide", "Read the guide for agents",
    "Get the guide for agents: how to work with a KiCad 10 board, how to read a reply, and what only an engineer can decide. Read it one time before the first board tool.",
    CP_TOOL_COMMAND, "guide", cp_guide_cli_write, NULL,
    NULL, 0U, members, sizeof members / sizeof members[0], false, false
};
