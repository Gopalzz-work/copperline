#include "mcp_message.h"
#include "text.h"

static void reject(CpMcpMessage *message, int code, const char *problem)
{
    message->kind = CP_MCP_REJECTED;
    message->code = code;
    message->problem = problem;
}

static bool integer_text(const char *text)
{
    size_t i = text[0] == '-' ? 1U : 0U;
    size_t digits = 0U;
    while (text[i] >= '0' && text[i] <= '9') {
        i++;
        digits++;
    }
    return (bool)(digits > 0U && text[i] == '\0');
}

bool cp_mcp_id_read(const CpJsonTree *tree, int node, CpMcpId *id)
{
    const CpJsonNode *value = cp_json_tree_node(tree, node);
    cp_zero_bytes(id, sizeof *id);
    if (value == NULL || (value->kind != CP_JSON_TOKEN_STRING
                          && value->kind != CP_JSON_TOKEN_NUMBER)) {
        return false;
    }
    const char *text = cp_json_tree_text(tree, node);
    bool number = (bool)(value->kind == CP_JSON_TOKEN_NUMBER);
    if (text == NULL || (number && !integer_text(text))
        || !cp_copy(id->text, sizeof id->text, text)) {
        id->text[0] = '\0';
        return false;
    }
    id->number = number;
    id->present = true;
    return true;
}

bool cp_mcp_id_equal(const CpMcpId *left, const CpMcpId *right)
{
    return (bool)(left->present && right->present
                  && left->number == right->number
                  && cp_text_is(left->text, right->text));
}

static bool text_member(const CpJsonTree *tree, int object, const char *key, // NOLINT(bugprone-easily-swappable-parameters)
                        const char *expected)
{
    int node = cp_json_tree_member(tree, object, key);
    const CpJsonNode *value = cp_json_tree_node(tree, node);
    return (bool)(value != NULL && value->kind == CP_JSON_TOKEN_STRING
                  && cp_text_is(cp_json_tree_text(tree, node), expected));
}

/* A message with a method and without an ID is a notification. */
static void ignore(CpMcpMessage *message)
{
    message->kind = CP_MCP_NOTIFICATION;
    message->method[0] = '\0';
    message->code = 0;
    message->problem = NULL;
}

/* Examine only the member names of a message that has no tree. */
static bool notification_names(const char *line, size_t len)
{
    CpJsonScanner scanner;
    bool id = false;
    bool method = false;
    CpJsonScanStatus status = cp_json_scan_init(&scanner, line, len, NULL);
    for (size_t i = 0U; i <= (size_t)CP_JSON_SCAN_TOKEN_CAP
                        && status == CP_JSON_SCAN_OK; ++i) {
        CpJsonToken token;
        char name[8] = {0};
        status = cp_json_scan_next(&scanner, &token, name, sizeof name);
        if (status == CP_JSON_SCAN_OK && token.kind == CP_JSON_TOKEN_KEY
            && scanner.depth == 1U && !token.truncated) {
            id = (bool)(id || cp_text_is(name, "id"));
            method = (bool)(method || cp_text_is(name, "method"));
        }
    }
    return (bool)(status == CP_JSON_SCAN_DONE && method && !id);
}

static bool parse(CpJsonTree *tree, const char *line, size_t len,
                  CpMcpMessage *message)
{
    CpJsonTreeStatus status = cp_json_tree_parse(tree, line, len);
    if (status == CP_JSON_TREE_INVALID) {
        reject(message, CP_MCP_PARSE_ERROR,
               "The message is not one valid JSON value in UTF-8 on one line.");
    } else if (status == CP_JSON_TREE_DUPLICATE_KEY) {
        reject(message, CP_MCP_INVALID_REQUEST,
               "The message has an object with a repeated member name.");
    } else if (status == CP_JSON_TREE_LIMIT) {
        reject(message, CP_MCP_INVALID_REQUEST,
               "The message has more than 16 nested levels, 64 members in one object or 20480 values.");
    }
    if ((status == CP_JSON_TREE_DUPLICATE_KEY || status == CP_JSON_TREE_LIMIT)
        && notification_names(line, len)) {
        ignore(message);
    }
    return (bool)(status == CP_JSON_TREE_OK);
}

/* Read the ID before the other checks, so that an error can name it. A member
 * that JSON-RPC does not define has no effect and is no error. */
static bool envelope(const CpJsonTree *tree, CpMcpMessage *message)
{
    int id = cp_json_tree_member(tree, 0, "id");
    if (id != CP_JSON_TREE_NONE && !cp_mcp_id_read(tree, id, &message->id)) {
        reject(message, CP_MCP_INVALID_REQUEST,
               "The request ID must be a string of at most 128 bytes or an integer.");
        return false;
    }
    int method = cp_json_tree_member(tree, 0, "method");
    const CpJsonNode *name = cp_json_tree_node(tree, method);
    bool named = (bool)(name != NULL && name->kind == CP_JSON_TOKEN_STRING);
    if (!text_member(tree, 0, "jsonrpc", "2.0")) {
        if (named && !message->id.present) {
            ignore(message);
            return false;
        }
        reject(message, CP_MCP_INVALID_REQUEST,
               "The member jsonrpc must be \"2.0\".");
        return false;
    }
    if (!named) {
        reject(message, CP_MCP_INVALID_REQUEST,
               "The member method must be a string.");
        return false;
    }
    /* A longer name is not a method of this server. */
    if (!cp_copy(message->method, sizeof message->method,
                 cp_json_tree_text(tree, method))) {
        message->method[0] = '\0';
    }
    return true;
}

void cp_mcp_message_read(CpJsonTree *tree, const char *line, size_t len,
                         CpMcpMessage *message)
{
    cp_zero_bytes(message, sizeof *message);
    message->params = CP_JSON_TREE_NONE;
    if (!parse(tree, line, len, message)) {
        return;
    }
    const CpJsonNode *root = cp_json_tree_node(tree, 0);
    if (root->kind != CP_JSON_TOKEN_OBJECT_BEGIN) {
        reject(message, CP_MCP_INVALID_REQUEST,
               root->kind == CP_JSON_TOKEN_ARRAY_BEGIN
               ? "Batches are not part of the supported protocol revisions."
               : "The message must be a JSON object.");
        return;
    }
    bool answer = (bool)(cp_json_tree_member(tree, 0, "result")
                         != CP_JSON_TREE_NONE
                         || cp_json_tree_member(tree, 0, "error")
                         != CP_JSON_TREE_NONE);
    if (answer && cp_json_tree_member(tree, 0, "method") == CP_JSON_TREE_NONE) {
        message->kind = CP_MCP_RESPONSE;
        return;
    }
    if (!envelope(tree, message)) {
        return;
    }
    message->kind = message->id.present ? CP_MCP_REQUEST : CP_MCP_NOTIFICATION;
    message->params = cp_json_tree_member(tree, 0, "params");
    const CpJsonNode *params = cp_json_tree_node(tree, message->params);
    if (params != NULL && params->kind != CP_JSON_TOKEN_OBJECT_BEGIN
        && message->kind == CP_MCP_REQUEST) {
        reject(message, CP_MCP_INVALID_PARAMS, "The params must be an object.");
    }
}
