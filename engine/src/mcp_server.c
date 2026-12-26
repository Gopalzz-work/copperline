#include "mcp_server.h"
#include "text.h"

/* One thread serves one client. While an operation runs, the interrupt check
 * reads the input at each file open, each file read and each wait step of a
 * child process. So a cancellation and a ping do not wait for the end of the
 * operation. Only the main loop starts an operation. */

#define META_VERSION "io.modelcontextprotocol/protocolVersion"
#define META_CAPABILITIES "io.modelcontextprotocol/clientCapabilities"
#define META_CLIENT "io.modelcontextprotocol/clientInfo"

static bool send_block(void *context, const char *data, size_t len)
{
    CpMcpServer *s = (CpMcpServer *)context;
    if (!s->output_failed && !s->io.write(s->io.context, data, len)) {
        s->output_failed = true;
    }
    return (bool)!s->output_failed;
}

/* Output. The block is on the stack of each caller, so an answer that is sent
 * while an operation runs does not use shared storage. */
static void send_finish(CpMcpServer *s, CpSink *sink)
{
    if (!cp_sink_flush(sink)) {
        s->output_failed = true;
    }
}

static void send_error(CpMcpServer *s, const CpMcpId *id, int code, // NOLINT(bugprone-easily-swappable-parameters)
                       const char *problem)
{
    char block[CP_MCP_WRITE_BLOCK];
    CpSink sink;
    cp_sink_blocks(&sink, block, sizeof block, send_block, s);
    cp_mcp_write_error(&sink, id, code, problem, NULL);
    send_finish(s, &sink);
}

static void send_version_error(CpMcpServer *s, const char *requested)
{
    char block[CP_MCP_WRITE_BLOCK];
    CpSink sink;
    cp_sink_blocks(&sink, block, sizeof block, send_block, s);
    cp_mcp_write_error(&sink, &s->message.id, CP_MCP_UNSUPPORTED_VERSION,
        "Unsupported protocol version", requested);
    send_finish(s, &sink);
}

static void send_result(CpMcpServer *s, const CpMcpCall *call,
                        const CpMcpView *view)
{
    char block[CP_MCP_WRITE_BLOCK];
    CpSink sink;
    cp_sink_blocks(&sink, block, sizeof block, send_block, s);
    cp_mcp_write_result(&sink, &call->id, call->era, call->arguments.tool, view,
                        s->report);
    send_finish(s, &sink);
}

typedef enum {
    SEND_EMPTY = 0,
    SEND_INITIALIZE = 1,
    SEND_DISCOVER = 2,
    SEND_TOOLS = 3
} SendKind;

static void send_fixed(CpMcpServer *s, SendKind kind, CpMcpEra era)
{
    char block[CP_MCP_WRITE_BLOCK];
    CpSink sink;
    cp_sink_blocks(&sink, block, sizeof block, send_block, s);
    switch (kind) {
    case SEND_INITIALIZE:
        cp_mcp_write_initialize(&sink, &s->message.id, era, s->config.extension);
        break;
    case SEND_DISCOVER:
        cp_mcp_write_discover(&sink, &s->message.id, s->config.extension);
        break;
    case SEND_TOOLS:
        cp_mcp_write_tools(&sink, &s->message.id, era, s->config.extension);
        break;
    case SEND_EMPTY:
    default:
        cp_mcp_write_empty(&sink, &s->message.id);
        break;
    }
    send_finish(s, &sink);
}

static void refuse(CpMcpServer *s, int code, const char *problem) // NOLINT(bugprone-easily-swappable-parameters)
{
    send_error(s, &s->message.id, code, problem);
}

/* Parameters of the current message */

static int parameter(const CpMcpServer *s, const char *key)
{
    return cp_json_tree_member(&s->tree, s->message.params, key);
}

static bool has_kind(const CpMcpServer *s, int node, CpJsonTokenKind kind) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpJsonNode *value = cp_json_tree_node(&s->tree, node);
    return (bool)(value != NULL && value->kind == kind);
}

/* Require that params has only the named members. NULL ends the list. */
static bool parameters_known(CpMcpServer *s, const char *const names[5])
{
    const CpJsonNode *params = cp_json_tree_node(&s->tree, s->message.params);
    int child = params == NULL ? CP_JSON_TREE_NONE : params->first;
    for (size_t i = 0U; params != NULL && i < params->count; ++i) {
        const char *key = cp_json_tree_key(&s->tree, child);
        bool known = false;
        for (size_t k = 0U; k < 5U && names[k] != NULL; ++k) {
            known = (bool)(known || cp_text_is(key, names[k]));
        }
        if (!known) {
            refuse(s, CP_MCP_INVALID_PARAMS,
                   "The params have a member that this method does not support.");
            return false;
        }
        child = cp_json_tree_node(&s->tree, child)->next;
    }
    return true;
}

/* Tool calls */

static bool in_flight(const CpMcpServer *s, const CpMcpId *id)
{
    if (s->running && cp_mcp_id_equal(&s->current.id, id)) {
        return true;
    }
    for (size_t i = 0U; i < s->queue_count; ++i) {
        if (cp_mcp_id_equal(&s->queue[i].id, id)) {
            return true;
        }
    }
    return false;
}

static void queue_remove(CpMcpServer *s, size_t index)
{
    for (size_t i = index; i + 1U < s->queue_count; ++i) {
        s->queue[i] = s->queue[i + 1U];
    }
    s->queue_count--;
}

/* Answer a call that failed before an operation started. */
static void reject_call(CpMcpServer *s, const CpMcpCall *call,
                        const CpError *error)
{
    cp_zero_bytes(&s->rejected, sizeof s->rejected);
    s->rejected.kind = cp_mcp_tool_kind(call->arguments.tool);
    s->rejected.report_limit = s->config.report_limit;
    cp_mcp_view_fail(&s->rejected, error);
    send_result(s, call, &s->rejected);
}

static void refuse_tool(CpMcpServer *s, const char *name)
{
    char message[CP_ERROR_CAP] = {0};
    CpText text;
    cp_text_init(&text, message, sizeof message);
    if (cp_mcp_tool_unsupported(name)) {
        cp_text_add(&text, "Unsupported operation: ");
        cp_text_add(&text, name);
        cp_text_add(&text, s->config.extension == NULL
            ? ". This server has read-only inspections and checks only."
            : s->config.extension->not_offered);
    } else {
        cp_text_add(&text, "Unknown tool: ");
        cp_text_add(&text, name);
    }
    refuse(s, CP_MCP_INVALID_PARAMS, message);
}

static bool queue_add(CpMcpServer *s, const CpMcpCall *call)
{
    if (s->queue_count >= (size_t)CP_MCP_MAX_PENDING) {
        refuse(s, CP_MCP_TOO_MANY_PENDING,
               "Too many pending tool calls. Send this call again after an answer.");
        return false;
    }
    s->queue[s->queue_count] = *call;
    s->queue_count++;
    return true;
}

/* Call a tool of the server. */
static void own_call(CpMcpServer *s, CpMcpEra era, const CpMcpTool *tool, int arguments) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpMcpCall *call = &s->decoded;
    CpError error;
    call->id = s->message.id;
    call->era = era;
    call->extra.tool = NULL;
    if (!cp_mcp_arguments_read(&s->tree, arguments, tool, &call->arguments,
                               &error)) {
        /* The 2025-06-18 revision gives a protocol error for this. */
        if (era == CP_MCP_ERA_OLD) {
            refuse(s, CP_MCP_INVALID_PARAMS, error.message);
        } else {
            reject_call(s, call, &error);
        }
        return;
    }
    (void)queue_add(s, call);
}

static void tools_call(CpMcpServer *s, CpMcpEra era)
{
    /* A server without the tasks capability ignores the legacy task member. */
    if (!parameters_known(s, era == CP_MCP_ERA_MODERN
            ? (const char *const[5]){"name", "arguments", "_meta", NULL}
            : (const char *const[5]){"name", "arguments", "_meta", "task",
                                     NULL})) {
        return;
    }
    int name = parameter(s, "name");
    if (!has_kind(s, name, CP_JSON_TOKEN_STRING)) {
        refuse(s, CP_MCP_INVALID_PARAMS, "The tool name must be a string.");
        return;
    }
    const char *wanted = cp_json_tree_text(&s->tree, name);
    const CpMcpTool *tool = cp_mcp_tool_find(wanted);
    int arguments = parameter(s, "arguments");
    if (tool == NULL && s->config.extension == NULL) {
        refuse_tool(s, wanted);
        return;
    }
    if (arguments != CP_JSON_TREE_NONE
        && !has_kind(s, arguments, CP_JSON_TOKEN_OBJECT_BEGIN)) {
        refuse(s, CP_MCP_INVALID_PARAMS, "The arguments must be an object.");
        return;
    }
    if (tool != NULL) {
        own_call(s, era, tool, arguments);
    } else if (!s->config.extension->call(s, era, wanted, arguments)) {
        refuse_tool(s, wanted);
    }
}

static void tools_list(CpMcpServer *s, CpMcpEra era)
{
    if (parameter(s, "cursor") != CP_JSON_TREE_NONE) {
        refuse(s, CP_MCP_INVALID_PARAMS,
               "The cursor is not valid. The tool list has one page.");
        return;
    }
    if (parameters_known(s, (const char *const[5]){"_meta", NULL})) {
        send_fixed(s, SEND_TOOLS, era);
    }
}

/* The 2026-07-28 revision: each request states its version. */
static bool modern_ready(CpMcpServer *s, int meta)
{
    int version = cp_json_tree_member(&s->tree, meta, META_VERSION);
    int client = cp_json_tree_member(&s->tree, meta, META_CLIENT);
    if (!has_kind(s, version, CP_JSON_TOKEN_STRING)) {
        refuse(s, CP_MCP_INVALID_PARAMS,
               "The params._meta must have the string " META_VERSION ".");
        return false;
    }
    const char *requested = cp_json_tree_text(&s->tree, version);
    if (cp_text_is(requested, cp_mcp_era_version(CP_MCP_ERA_LEGACY))
        || cp_text_is(requested, cp_mcp_era_version(CP_MCP_ERA_OLD))) {
        refuse(s, CP_MCP_INVALID_PARAMS,
               "This protocol revision uses a session. Send initialize first, and no " META_VERSION " in params._meta.");
        return false;
    }
    if (!cp_text_is(requested, cp_mcp_era_version(CP_MCP_ERA_MODERN))) {
        send_version_error(s, requested);
        return false;
    }
    if (!has_kind(s, cp_json_tree_member(&s->tree, meta, META_CAPABILITIES),
                  CP_JSON_TOKEN_OBJECT_BEGIN)
        || (client != CP_JSON_TREE_NONE
            && !has_kind(s, client, CP_JSON_TOKEN_OBJECT_BEGIN))) {
        refuse(s, CP_MCP_INVALID_PARAMS,
               "The params._meta must have the object " META_CAPABILITIES ", and the client information must be an object.");
        return false;
    }
    return true;
}

static void modern_request(CpMcpServer *s, int meta)
{
    if (in_flight(s, &s->message.id)) {
        refuse(s, CP_MCP_INVALID_REQUEST,
               "A request with this ID is still in progress.");
        return;
    }
    if (!modern_ready(s, meta)) {
        return;
    }
    const char *method = s->message.method;
    if (cp_text_is(method, "server/discover")) {
        if (parameters_known(s, (const char *const[5]){"_meta", NULL})) {
            send_fixed(s, SEND_DISCOVER, CP_MCP_ERA_MODERN);
        }
    } else if (cp_text_is(method, "tools/list")) {
        tools_list(s, CP_MCP_ERA_MODERN);
    } else if (cp_text_is(method, "tools/call")) {
        tools_call(s, CP_MCP_ERA_MODERN);
    } else if (s->config.extension == NULL || !s->config.extension->request(s)) {
        refuse(s, CP_MCP_METHOD_NOT_FOUND, "Method not found");
    }
}

/* The revisions with a session: initialize, initialized, then requests. */
static bool history_add(CpMcpServer *s)
{
    for (size_t i = 0U; i < (size_t)CP_MCP_ID_HISTORY; ++i) {
        if (cp_mcp_id_equal(&s->history[i], &s->message.id)) {
            return false;
        }
    }
    s->history[s->history_next] = s->message.id;
    s->history_next = (s->history_next + 1U) % (size_t)CP_MCP_ID_HISTORY;
    return true;
}

static void initialize(CpMcpServer *s)
{
    if (s->phase != CP_MCP_PHASE_NEW) {
        refuse(s, CP_MCP_INVALID_REQUEST,
               "The session is already initialized.");
        return;
    }
    int version = parameter(s, "protocolVersion");
    int client = parameter(s, "clientInfo");
    if (!has_kind(s, version, CP_JSON_TOKEN_STRING)
        || !has_kind(s, parameter(s, "capabilities"),
                     CP_JSON_TOKEN_OBJECT_BEGIN)
        || !has_kind(s, cp_json_tree_member(&s->tree, client, "name"),
                     CP_JSON_TOKEN_STRING)
        || !has_kind(s, cp_json_tree_member(&s->tree, client, "version"),
                     CP_JSON_TOKEN_STRING)) {
        refuse(s, CP_MCP_INVALID_PARAMS,
               "The initialize request needs protocolVersion, capabilities and clientInfo with name and version.");
        return;
    }
    /* For another version, offer the latest version that has initialize. */
    s->era = cp_text_is(cp_json_tree_text(&s->tree, version),
                        cp_mcp_era_version(CP_MCP_ERA_OLD))
        ? CP_MCP_ERA_OLD : CP_MCP_ERA_LEGACY;
    s->phase = CP_MCP_PHASE_INITIALIZED;
    send_fixed(s, SEND_INITIALIZE, s->era);
}

static void legacy_request(CpMcpServer *s)
{
    const char *method = s->message.method;
    bool list = cp_text_is(method, "tools/list");
    bool call = cp_text_is(method, "tools/call");
    bool discover = cp_text_is(method, "server/discover");
    if (in_flight(s, &s->message.id) || !history_add(s)) {
        refuse(s, CP_MCP_INVALID_REQUEST,
               "The session already used this request ID.");
    } else if (cp_text_is(method, "ping")) {
        send_fixed(s, SEND_EMPTY, s->era);
    } else if (cp_text_is(method, "initialize")) {
        initialize(s);
    } else if (discover || ((list || call) && s->phase == CP_MCP_PHASE_NEW)) {
        refuse(s, CP_MCP_INVALID_PARAMS,
               "State the protocol version: put " META_VERSION " and " META_CAPABILITIES " in params._meta, or send initialize first.");
    } else if (!list && !call) {
        refuse(s, CP_MCP_METHOD_NOT_FOUND, "Method not found");
    } else if (s->phase != CP_MCP_PHASE_READY) {
        refuse(s, CP_MCP_INVALID_REQUEST,
               "The session is not ready. Send notifications/initialized first.");
    } else if (list) {
        tools_list(s, s->era);
    } else {
        tools_call(s, s->era);
    }
}

static void request(CpMcpServer *s)
{
    int meta = parameter(s, "_meta");
    if (meta != CP_JSON_TREE_NONE
        && !has_kind(s, meta, CP_JSON_TOKEN_OBJECT_BEGIN)) {
        refuse(s, CP_MCP_INVALID_PARAMS, "The params._meta must be an object.");
        return;
    }
    if (cp_json_tree_member(&s->tree, meta, META_VERSION) != CP_JSON_TREE_NONE
        || cp_json_tree_member(&s->tree, meta, META_CAPABILITIES)
        != CP_JSON_TREE_NONE) {
        modern_request(s, meta);
    } else {
        legacy_request(s);
    }
}

/* Notifications never get an answer. An unknown ID is ignored, because the
 * answer can already be on its way. */
static void cancel(CpMcpServer *s)
{
    CpMcpId id;
    if (!cp_mcp_id_read(&s->tree, parameter(s, "requestId"), &id)) {
        return;
    }
    if (s->running && cp_mcp_id_equal(&s->current.id, &id)) {
        s->stop = CP_MCP_STOP_CANCELLED;
        return;
    }
    for (size_t i = 0U; i < s->queue_count; ++i) {
        if (cp_mcp_id_equal(&s->queue[i].id, &id)) {
            queue_remove(s, i);
            return;
        }
    }
}

static void line_done(CpMcpServer *s)
{
    cp_mcp_message_read(&s->tree, s->line, s->line_length, &s->message);
    s->line_length = 0U;
    switch (s->message.kind) {
    case CP_MCP_REJECTED:
        refuse(s, s->message.code, s->message.problem);
        break;
    case CP_MCP_REQUEST:
        request(s);
        break;
    case CP_MCP_NOTIFICATION:
        if (cp_text_is(s->message.method, "notifications/cancelled")) {
            cancel(s);
        } else if (cp_text_is(s->message.method, "notifications/initialized")
                   && s->phase == CP_MCP_PHASE_INITIALIZED) {
            s->phase = CP_MCP_PHASE_READY;
        }
        break;
    case CP_MCP_RESPONSE:
    default:
        break;
    }
}

static void take_byte(CpMcpServer *s, char value)
{
    if (value == '\n') {
        if (s->line_too_long) {
            s->line_too_long = false;
            s->line_length = 0U;
            return;
        }
        line_done(s);
        return;
    }
    if (s->line_too_long) {
        return;
    }
    if (s->line_length >= sizeof s->line) {
        s->line_too_long = true;
        send_error(s, NULL, CP_MCP_INVALID_REQUEST,
                   "The message is longer than 65536 bytes.");
        return;
    }
    s->line[s->line_length] = value;
    s->line_length++;
}

/* Without a clock there is no time limit, so a failure stops the operation. */
static uint64_t now_ms(CpMcpServer *s)
{
    uint64_t now = 0U;
    if (!s->io.clock(s->io.context, &now)) {
        s->clock_failed = true;
        return 0U;
    }
    return now;
}

static void input_end(CpMcpServer *s, bool failed)
{
    s->ended = true;
    s->ended_at = now_ms(s);
    s->output_failed = (bool)(s->output_failed || failed);
    if (s->line_length > 0U && !s->line_too_long && !failed) {
        send_error(s, NULL, CP_MCP_PARSE_ERROR,
                   "The input ended inside a message.");
    }
    s->line_length = 0U;
}

/* Read one block. Return false when no more input is ready. An operation does
 * not start in this function, so the interrupt check cannot call it again. */
static bool take_block(CpMcpServer *s, bool wait)
{
    size_t got = 0U;
    if (s->ended || s->output_failed) {
        return false;
    }
    CpStreamStatus status = s->io.read(s->io.context, s->block,
                                       sizeof s->block, wait, &got);
    if (status == CP_STREAM_END || status == CP_STREAM_ERROR) {
        input_end(s, (bool)(status == CP_STREAM_ERROR));
        return false;
    }
    for (size_t i = 0U; i < got && !s->output_failed; ++i) {
        take_byte(s, s->block[i]);
    }
    return (bool)(status == CP_STREAM_DATA);
}

static void take_ready_input(CpMcpServer *s)
{
    for (unsigned i = 0U; i < (unsigned)CP_MCP_POLL_BLOCKS; ++i) {
        if (!take_block(s, false)) {
            return;
        }
    }
}

static bool closing(CpMcpServer *s)
{
    if (!s->ended) {
        return false;
    }
    uint64_t now = now_ms(s);
    return (bool)(s->clock_failed || now < s->ended_at
                  || now - s->ended_at >= (uint64_t)CP_MCP_CLOSE_GRACE_MS);
}

/* The interrupt check of the platform layer. */
static bool must_stop(void *context)
{
    CpMcpServer *s = (CpMcpServer *)context;
    take_ready_input(s);
    if (s->stop != CP_MCP_STOP_NONE) {
        return true;
    }
    uint64_t now = now_ms(s);
    if (s->output_failed) {
        s->stop = CP_MCP_STOP_OUTPUT;
    } else if (closing(s)) {
        s->stop = CP_MCP_STOP_CLOSING;
    } else if (s->clock_failed || now < s->started_at
               || now - s->started_at >= (uint64_t)s->config.time_limit_ms) {
        s->stop = CP_MCP_STOP_TIME;
    }
    if (s->config.extension != NULL) {
        s->config.extension->poll(s, now);
    }
    return (bool)(s->stop != CP_MCP_STOP_NONE);
}

static void refuse_closing(CpMcpServer *s, const CpMcpId *id)
{
    send_error(s, id, CP_MCP_CLOSING,
        "The input ended and the server closed before this call was complete.");
}

static void answer_time_limit(CpMcpServer *s)
{
    CpError error;
    cp_error_set(&error, CP_STATUS_TIMEOUT, "timeout", "operation_time_limit",
        "The operation passed the time limit of the server. The partial result was discarded.",
        "Check the KiCad installation, or start the server with a larger --time-limit-ms value.");
    reject_call(s, &s->current, &error);
}

/* Run the current call. */
static void execute(CpMcpServer *s)
{
    const CpMcpReport report = {s->report, s->config.report_limit};
    cp_platform_operation_begin();
    cp_platform_set_interrupt(must_stop, s);
    if (s->current.extra.tool != NULL) {
        s->config.extension->execute(s);
    } else {
        cp_zero_bytes(&s->view, sizeof s->view);
        cp_mcp_tool_run(s->config.root, &s->current.arguments, &report, &s->view);
    }
    cp_platform_set_interrupt(NULL, NULL);
    /* A cancellation can arrive after the last step of the operation. */
    take_ready_input(s);
}

static void finish(CpMcpServer *s)
{
    switch (s->stop) {
    case CP_MCP_STOP_NONE:
        send_result(s, &s->current, &s->view);
        break;
    case CP_MCP_STOP_TIME:
        answer_time_limit(s);
        break;
    case CP_MCP_STOP_CLOSING:
        refuse_closing(s, &s->current.id);
        break;
    case CP_MCP_STOP_CANCELLED:
    case CP_MCP_STOP_OUTPUT:
    default:
        break;
    }
}

static void run_next(CpMcpServer *s)
{
    s->current = s->queue[0];
    queue_remove(s, 0U);
    s->stop = CP_MCP_STOP_NONE;
    s->started_at = now_ms(s);
    s->running = true;
    if (closing(s)) {
        s->stop = CP_MCP_STOP_CLOSING;
    } else {
        execute(s);
    }
    if (s->current.extra.tool != NULL) {
        s->config.extension->finish(s);
    } else {
        finish(s);
    }
    s->running = false;
}

int cp_mcp_server_run(CpMcpServer *server, const CpMcpConfig *config,
                      const CpMcpIo *io)
{
    if (server == NULL || config == NULL || io == NULL
        || config->report_limit > sizeof server->report) {
        return (int)CP_STATUS_INTERNAL;
    }
    cp_zero_bytes(server, sizeof *server);
    server->config = *config;
    server->io = *io;
    if (config->extension != NULL) {
        config->extension->start(server);
    }
    /* The loop ends with the input. Each pass handles one block or one call. */
    while (!server->output_failed
           && (!server->ended || server->queue_count > 0U)) {
        if (server->queue_count > 0U) {
            run_next(server);
        } else if (!take_block(server, true) && !server->ended
                   && !server->output_failed) {
            continue;
        }
    }
    return server->output_failed ? (int)CP_STATUS_INTERNAL
                                 : (int)CP_STATUS_OK;
}

/* The functions for an extension */

bool cp_mcp_server_send(void *context, const char *data, size_t len)
{
    return send_block(context, data, len);
}

void cp_mcp_server_sent(CpMcpServer *s, CpSink *sink)
{
    send_finish(s, sink);
}

void cp_mcp_server_error(CpMcpServer *s, const CpMcpId *id, int code, // NOLINT(bugprone-easily-swappable-parameters)
                         const char *problem)
{
    send_error(s, id, code, problem);
}

void cp_mcp_server_refuse(CpMcpServer *s, int code, const char *problem) // NOLINT(bugprone-easily-swappable-parameters)
{
    refuse(s, code, problem);
}

int cp_mcp_server_parameter(const CpMcpServer *s, const char *key)
{
    return parameter(s, key);
}

bool cp_mcp_server_known(CpMcpServer *s, const char *const names[5])
{
    return parameters_known(s, names);
}

uint64_t cp_mcp_server_now(CpMcpServer *s)
{
    return now_ms(s);
}

bool cp_mcp_server_queue(CpMcpServer *s, const CpMcpCall *call)
{
    return queue_add(s, call);
}

void cp_mcp_server_unqueue(CpMcpServer *s, size_t index)
{
    queue_remove(s, index);
}
