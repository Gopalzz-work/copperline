#include "tool_call.h"
#include "mcp_path.h"
#include "text.h"

static const char list_problem[] = "it must be an array of strings.";

typedef struct {
    CpToolCall *call;
    const CpJsonTree *tree;
    const char *root;
    CpToolProblem *problem;
} Reader;

static const CpRefusalRule rules[] = {
    {"invalid_argument", "no such argument", "arguments", CP_REFUSAL_ARGUMENT,
     "an argument that this tool does not have", "the arguments in the input schema"},
    {"invalid_argument", "at most 16 entries", "arguments", CP_REFUSAL_ARGUMENT, NULL,
     "16 entries"},
    {"invalid_argument", NULL, "arguments", CP_REFUSAL_ARGUMENT, NULL,
     "the type in the input schema"},
    {"missing_argument", NULL, "arguments", CP_REFUSAL_ARGUMENT, "no value", "1 value"},
    {"arguments_too_long", NULL, "arguments", CP_REFUSAL_ARGUMENT, "more than 8191 bytes",
     "8191 bytes for all arguments"},
    {"invalid_path", NULL, "path", CP_REFUSAL_ARGUMENT, NULL,
     "names with / between them, below the server root"},
    {"path_escape", NULL, "path", CP_REFUSAL_ARGUMENT, NULL,
     "a relative path below the server root, without .. and links"},
    {"limit_exceeded", NULL, "path", CP_REFUSAL_ARGUMENT, NULL,
     "1023 bytes, and 127 for each name"},
    {"too_many_calls", NULL, "calls", CP_REFUSAL_QUERY, NULL, "16 calls that wait"},
    {"reply_too_large", NULL, "reply_size", CP_REFUSAL_QUERY, NULL, "16000 bytes"},
    {"no_report", NULL, "report", CP_REFUSAL_QUERY, "no complete JSON report", "1 report"},
    {"run_time_limit", NULL, "time_limit", CP_REFUSAL_QUERY, NULL,
     "the --time-limit-ms value of the server"},
    {"run_cancelled", NULL, "run_state", CP_REFUSAL_QUERY, "cancelled", "completed"},
    {"run_not_found", NULL, "run_exists", CP_REFUSAL_QUERY, "0 found",
     "a run that this server still keeps"}
};

const CpRefusalTable cp_tool_refusals = {rules, sizeof rules / sizeof rules[0], NULL};

/* Add one argument to the command line. */
static bool add(CpToolCall *call, const char *value)
{
    size_t start = call->used;
    if (call->count >= (size_t)CP_TOOL_MAX_ARGUMENTS) {
        return false;
    }
    for (size_t i = 0U; start + i < sizeof call->text; ++i) {
        call->text[start + i] = value[i];
        if (value[i] == '\0') {
            call->starts[call->count] = (uint16_t)start;
            call->count++;
            call->used = start + i + 1U;
            return true;
        }
    }
    return false;
}

/* Add the words of the command, which have one space between them. */
static bool add_words(CpToolCall *call, const char *words)
{
    char word[CP_NAME_CAP];
    size_t len = 0U;
    for (size_t i = 0U; i < sizeof word; ++i) {
        bool end = (bool)(words[i] == '\0' || words[i] == ' ');
        word[len] = (char)(end ? '\0' : words[i]);
        len = end ? 0U : len + 1U;
        if (end && !add(call, word)) {
            return false;
        }
        if (words[i] == '\0') {
            return true;
        }
    }
    return false;
}

static size_t length_of(const char *text, size_t cap)
{
    size_t len = 0U;
    while (len < cap && text[len] != '\0') {
        len++;
    }
    return len;
}

/* Copy a text for the report. A long text ends with "...", never in the middle
 * of a character. */
static void show(char out[CP_NAME_CAP], const char *text)
{
    static const char dots[] = "...";
    uint32_t code = 0U;
    size_t total = length_of(text, (size_t)CP_NAME_CAP);
    size_t len = 0U;
    size_t width = cp_utf8_next(text, total, &code);
    while (width > 0U && len + width + sizeof dots <= (size_t)CP_NAME_CAP) {
        for (size_t i = 0U; i < width; ++i) {
            out[len + i] = text[len + i];
        }
        len += width;
        width = len < total ? cp_utf8_next(&text[len], total - len, &code) : 0U;
    }
    for (size_t i = 0U; len < total && i + 1U < sizeof dots; ++i) {
        out[len + i] = dots[i];
    }
    out[len < total ? len + sizeof dots - 1U : len] = '\0';
}

static bool refuse(const Reader *r, const char *argument, const char *reason, // NOLINT(bugprone-easily-swappable-parameters)
                   const char *text)
{
    char message[CP_ERROR_CAP] = {0};
    CpText out;
    show(r->problem->argument, argument[0] == '\0' ? "an empty name" : argument);
    cp_text_init(&out, message, sizeof message);
    cp_text_add(&out, "The argument ");
    cp_text_add(&out, r->problem->argument);
    cp_text_add(&out, " is not valid: ");
    cp_text_add(&out, text);
    cp_error_set(&r->problem->error, CP_STATUS_INPUT, "invalid_input", reason, message,
        "Read the input schema of the tool with tools/list, and send the call again.");
    return false;
}

static bool too_long(const Reader *r, const char *argument)
{
    return refuse(r, argument, "arguments_too_long", "all arguments together are too long.");
}

static const char *kind_name(CpJsonTokenKind kind)
{
    switch (kind) {
    case CP_JSON_TOKEN_STRING: return "a string";
    case CP_JSON_TOKEN_NUMBER: return "a number";
    case CP_JSON_TOKEN_TRUE:
    case CP_JSON_TOKEN_FALSE: return "true or false";
    case CP_JSON_TOKEN_OBJECT_BEGIN: return "an object";
    case CP_JSON_TOKEN_ARRAY_BEGIN: return "an array";
    default: return "null";
    }
}

static bool wrong_type(const Reader *r, const CpToolParameter *p, CpJsonTokenKind kind,
                       const char *text)
{
    show(r->problem->measured, kind_name(kind));
    return refuse(r, p->name, "invalid_argument", text);
}

/* Add the option and its value. */
static bool add_value(const Reader *r, const CpToolParameter *p, const char *value)
{
    if ((p->option != NULL && !add(r->call, p->option)) || !add(r->call, value)) {
        return too_long(r, p->name);
    }
    return true;
}

static bool add_path(const Reader *r, const CpToolParameter *p, const char *value)
{
    char path[CP_PATH_CAP];
    if (!cp_mcp_path_resolve(r->root, value, path, &r->problem->error)) {
        show(r->problem->argument, p->name);
        show(r->problem->measured, value[0] == '\0' ? "an empty path" : value);
        return false;
    }
    return add_value(r, p, path);
}

static bool add_list(const Reader *r, const CpToolParameter *p, const CpJsonNode *node)
{
    int child = node->first;
    if (node->kind != CP_JSON_TOKEN_ARRAY_BEGIN) {
        return wrong_type(r, p, node->kind, list_problem);
    }
    if (node->count > (size_t)CP_TOOL_MAX_LIST) {
        show(r->problem->measured, "more than 16 entries");
        return refuse(r, p->name, "invalid_argument", "it must have at most 16 entries.");
    }
    for (size_t i = 0U; i < node->count; ++i) {
        const CpJsonNode *item = cp_json_tree_node(r->tree, child);
        if (item->kind != CP_JSON_TOKEN_STRING) {
            return wrong_type(r, p, item->kind, list_problem);
        }
        if (!add_value(r, p, cp_json_tree_text(r->tree, child))) {
            return false;
        }
        child = item->next;
    }
    return true;
}

static bool add_flag(const Reader *r, const CpToolParameter *p, CpJsonTokenKind kind)
{
    if (kind != CP_JSON_TOKEN_TRUE && kind != CP_JSON_TOKEN_FALSE) {
        return wrong_type(r, p, kind, "it must be true or false.");
    }
    if (kind == CP_JSON_TOKEN_FALSE) {
        return true;
    }
    if (r->call->tool->picture != NULL && cp_text_is(p->name, "picture")) {
        r->call->picture = true;
    }
    return (bool)(add(r->call, p->option) || too_long(r, p->name));
}

static bool add_parameter(const Reader *r, const CpToolParameter *p, int at)
{
    const CpJsonNode *node = cp_json_tree_node(r->tree, at);
    switch (p->kind) {
    case CP_TOOL_FLAG:
        return add_flag(r, p, node->kind);
    case CP_TOOL_LIST:
        return add_list(r, p, node);
    case CP_TOOL_NUMBER:
        return node->kind == CP_JSON_TOKEN_NUMBER
            ? add_value(r, p, cp_json_tree_text(r->tree, at))
            : wrong_type(r, p, node->kind, "it must be a whole number.");
    case CP_TOOL_PATH:
        return node->kind == CP_JSON_TOKEN_STRING
            ? add_path(r, p, cp_json_tree_text(r->tree, at))
            : wrong_type(r, p, node->kind, "it must be a string.");
    case CP_TOOL_TEXT:
    case CP_TOOL_CHOICE:
    default:
        return node->kind == CP_JSON_TOKEN_STRING
            ? add_value(r, p, cp_json_tree_text(r->tree, at))
            : wrong_type(r, p, node->kind, "it must be a string.");
    }
}

/* Each member of the arguments must be a parameter of the tool. */
static bool names_known(const Reader *r, int object)
{
    const CpTool *tool = r->call->tool;
    const CpJsonNode *node = cp_json_tree_node(r->tree, object);
    int child = node == NULL ? CP_JSON_TREE_NONE : node->first;
    for (size_t i = 0U; node != NULL && i < node->count; ++i) {
        const char *name = cp_json_tree_key(r->tree, child);
        bool known = false;
        for (size_t k = 0U; k < tool->parameter_count; ++k) {
            known = (bool)(known || cp_text_is(name, tool->parameters[k].name));
        }
        if (!known) {
            return refuse(r, name, "invalid_argument", "this tool has no such argument.");
        }
        child = cp_json_tree_node(r->tree, child)->next;
    }
    return true;
}

bool cp_tool_call_read(CpToolCall *call, const CpTool *tool, const CpJsonTree *tree,
                       int object, const char *root, CpToolProblem *problem)
{
    const Reader r = {call, tree, root, problem};
    cp_zero_bytes(call, sizeof *call);
    cp_zero_bytes(problem, sizeof *problem);
    call->tool = tool;
    call->run = CP_TOOL_RUN_NONE;
    if (!names_known(&r, object)) {
        return false;
    }
    if (tool->action == CP_TOOL_COMMAND
        && (!add(call, "copperline") || !add_words(call, tool->command))) {
        return too_long(&r, tool->name);
    }
    for (size_t i = 0U; i < tool->parameter_count; ++i) {
        const CpToolParameter *p = &tool->parameters[i];
        int at = cp_json_tree_member(tree, object, p->name);
        if (at != CP_JSON_TREE_NONE && !add_parameter(&r, p, at)) {
            return false;
        }
        if (at == CP_JSON_TREE_NONE && p->required) {
            return refuse(&r, p->name, "missing_argument", "it is required.");
        }
    }
    return true;
}

int cp_tool_call_run(CpToolCall *call, CpSink *out)
{
    char *argv[CP_TOOL_MAX_ARGUMENTS + 1] = {NULL};
    for (size_t i = 0U; i < call->count; ++i) {
        argv[i] = &call->text[call->starts[i]];
    }
    return call->tool->run((int)call->count, argv, out);
}

void cp_tool_write_problem(CpSink *out, const char *operation, const CpToolProblem *problem) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpBoardJson json;
    const CpRefusalFacts facts = {NULL, problem->argument, problem->argument, NULL,
        problem->measured[0] == '\0' ? NULL : problem->measured};
    cp_board_json_init(&json, out);
    cp_board_json_first(&json, "schema");
    cp_board_json_string(&json, "copperline.board-tool.v1");
    cp_board_json_field(&json, "ok");
    cp_board_json_bool(&json, false);
    cp_board_json_field(&json, "operation");
    cp_board_json_string(&json, operation);
    cp_refusal_write(&json, &cp_tool_refusals, &problem->error, &facts);
    cp_board_json_raw(&json, "}");
    (void)cp_board_json_finish(&json);
}
