#ifndef COPPERLINE_MCP_MESSAGE_H
#define COPPERLINE_MCP_MESSAGE_H

#include <stdbool.h>
#include <stddef.h>
#include "json_tree.h"

/* Fixed budgets for one message of the Model Context Protocol. Keep
 * docs/mcp-server.md in step. */
enum {
    CP_MCP_MESSAGE_MAX = 65536,
    CP_MCP_ID_CAP = 129,
    CP_MCP_METHOD_CAP = 64
};

/* JSON-RPC codes, codes of the MCP revision 2026-07-28 and two codes of this
 * server. The own codes are outside the range that JSON-RPC reserves. */
enum {
    CP_MCP_PARSE_ERROR = -32700,
    CP_MCP_INVALID_REQUEST = -32600,
    CP_MCP_METHOD_NOT_FOUND = -32601,
    CP_MCP_INVALID_PARAMS = -32602,
    CP_MCP_INTERNAL_ERROR = -32603,
    CP_MCP_MISSING_CAPABILITY = -32021,
    CP_MCP_UNSUPPORTED_VERSION = -32022,
    CP_MCP_TOO_MANY_PENDING = -31000,
    CP_MCP_CLOSING = -31001
};

typedef enum {
    CP_MCP_REJECTED = 0,
    CP_MCP_REQUEST = 1,
    CP_MCP_NOTIFICATION = 2,
    CP_MCP_RESPONSE = 3
} CpMcpMessageKind;

/* How the answer is written. Only the 2026-07-28 revision has a result type
 * and the server information in each result. */
typedef enum {
    CP_MCP_ERA_NONE = 0,
    CP_MCP_ERA_OLD = 1,
    CP_MCP_ERA_LEGACY = 2,
    CP_MCP_ERA_MODERN = 3
} CpMcpEra;

/* text is the decoded string, or the integer as the client wrote it. */
typedef struct {
    bool present;
    bool number;
    char text[CP_MCP_ID_CAP];
} CpMcpId;

/* params is a node of the tree, or CP_JSON_TREE_NONE. For a rejected message,
 * code and problem give the error. */
typedef struct {
    CpMcpMessageKind kind;
    CpMcpId id;
    char method[CP_MCP_METHOD_CAP];
    int params;
    int code;
    const char *problem;
} CpMcpMessage;

/* Read one message without its line end. A notification with a defect has no
 * method, so it has no effect and gets no answer. */
void cp_mcp_message_read(CpJsonTree *tree, const char *line, size_t len,
                         CpMcpMessage *message);
/* Read a string or an integer as a request ID. */
bool cp_mcp_id_read(const CpJsonTree *tree, int node, CpMcpId *id);
bool cp_mcp_id_equal(const CpMcpId *left, const CpMcpId *right);

#endif
