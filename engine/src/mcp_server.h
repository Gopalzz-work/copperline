#ifndef COPPERLINE_MCP_SERVER_H
#define COPPERLINE_MCP_SERVER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "mcp_extension.h"
#include "mcp_message.h"
#include "mcp_result.h"
#include "mcp_tools.h"
#include "platform/platform.h"
#include "tool_call.h"

/* Fixed budgets of one server process. Keep docs/mcp-server.md in step. */
enum {
    CP_MCP_MAX_PENDING = 16,
    CP_MCP_ID_HISTORY = 1024,
    CP_MCP_READ_BLOCK = 4096,
    CP_MCP_WRITE_BLOCK = 2048,
    CP_MCP_POLL_BLOCKS = 16,
    CP_MCP_CLOSE_GRACE_MS = 10000,
    CP_MCP_MIN_TIME_LIMIT_MS = 100,
    CP_MCP_MAX_TIME_LIMIT_MS = 600000,
    CP_MCP_DEFAULT_TIME_LIMIT_MS = 120000,
    CP_MCP_MIN_REPORT_LIMIT = 4096,
    CP_MCP_DEFAULT_REPORT_LIMIT = 1048576
};

/* The streams and the clock. The production values are the platform calls. */
typedef struct {
    CpStreamStatus (*read)(void *context, char *buffer, size_t cap, bool wait,
                           size_t *got);
    bool (*write)(void *context, const char *data, size_t len);
    bool (*clock)(void *context, uint64_t *now);
    void *context;
} CpMcpIo;

/* root is a canonical directory. extension is NULL or the tools of the parts.
 * tools is NULL, or the tools of a test in place of them. It ends with NULL. */
typedef struct {
    char root[CP_PATH_CAP];
    unsigned time_limit_ms;
    size_t report_limit;
    const CpMcpExtension *extension;
    const CpTool *const *tools;
} CpMcpConfig;

typedef enum {
    CP_MCP_PHASE_NEW = 0,
    CP_MCP_PHASE_INITIALIZED = 1,
    CP_MCP_PHASE_READY = 2
} CpMcpPhase;

typedef enum {
    CP_MCP_STOP_NONE = 0,
    CP_MCP_STOP_CANCELLED = 1,
    CP_MCP_STOP_TIME = 2,
    CP_MCP_STOP_CLOSING = 3,
    CP_MCP_STOP_OUTPUT = 4
} CpMcpStop;

/* A call has arguments for a tool of the server, or extra for a tool of the
 * extension. extra.tool is then not NULL. */
typedef struct {
    CpMcpId id;
    CpMcpEra era;
    CpMcpArguments arguments;
    CpToolCall extra;
} CpMcpCall;

typedef struct CpMcpServer {
    CpMcpConfig config;
    CpMcpIo io;
    CpJsonTree tree;
    CpMcpMessage message;
    char block[CP_MCP_READ_BLOCK];
    char line[CP_MCP_MESSAGE_MAX];
    size_t line_length;
    bool line_too_long;
    bool ended;
    bool output_failed;
    bool clock_failed;
    uint64_t ended_at;
    CpMcpPhase phase;
    CpMcpEra era;
    CpMcpId history[CP_MCP_ID_HISTORY];
    size_t history_next;
    CpMcpCall queue[CP_MCP_MAX_PENDING];
    size_t queue_count;
    CpMcpCall decoded;
    CpMcpCall current;
    bool running;
    uint64_t started_at;
    CpMcpStop stop;
    CpMcpView rejected;
    CpMcpView view;
    char report[CP_MCP_REPORT_MAX];
} CpMcpServer;

/* Serve one client until its input ends. Return the exit status: 0 after the
 * end of the input, 1 after an input or output failure. */
int cp_mcp_server_run(CpMcpServer *server, const CpMcpConfig *config,
                      const CpMcpIo *io);

/* For an extension. The output function is the emit function of a block sink
 * with the server as its context. Report the result of the last flush, because
 * a failed output ends the server. */
bool cp_mcp_server_send(void *context, const char *data, size_t len);
void cp_mcp_server_sent(CpMcpServer *s, CpSink *sink);
/* Answer a request with an error. refuse uses the current message. */
void cp_mcp_server_error(CpMcpServer *s, const CpMcpId *id, int code, // NOLINT(bugprone-easily-swappable-parameters)
                         const char *problem);
void cp_mcp_server_refuse(CpMcpServer *s, int code, const char *problem); // NOLINT(bugprone-easily-swappable-parameters)
/* A member of the params of the current message, or CP_JSON_TREE_NONE. */
int cp_mcp_server_parameter(const CpMcpServer *s, const char *key);
/* Refuse params with other members. NULL ends the list. */
bool cp_mcp_server_known(CpMcpServer *s, const char *const names[5]);
/* The time, or 0 if the clock failed. That also stops the operation. */
uint64_t cp_mcp_server_now(CpMcpServer *s);
/* Add a call to the end of the queue, or refuse it if the queue is full. */
bool cp_mcp_server_queue(CpMcpServer *s, const CpMcpCall *call);
void cp_mcp_server_unqueue(CpMcpServer *s, size_t index);

#endif
