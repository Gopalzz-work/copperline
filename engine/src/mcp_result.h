#ifndef COPPERLINE_MCP_RESULT_H
#define COPPERLINE_MCP_RESULT_H

#include <stdbool.h>
#include "json_write.h"
#include "mcp_message.h"
#include "mcp_tools.h"

#define CP_MCP_VERSION_MODERN "2026-07-28"
#define CP_MCP_VERSION_LEGACY "2025-11-25"
#define CP_MCP_VERSION_OLD "2025-06-18"

/* How the answer is written. Only the 2026-07-28 revision has a result type
 * and the server information in each result. */
typedef enum {
    CP_MCP_ERA_NONE = 0,
    CP_MCP_ERA_OLD = 1,
    CP_MCP_ERA_LEGACY = 2,
    CP_MCP_ERA_MODERN = 3
} CpMcpEra;

const char *cp_mcp_era_version(CpMcpEra era);

/* Each function writes one message and its line end. */
void cp_mcp_write_empty(CpSink *sink, const CpMcpId *id);
void cp_mcp_write_initialize(CpSink *sink, const CpMcpId *id, CpMcpEra era);
void cp_mcp_write_discover(CpSink *sink, const CpMcpId *id);
void cp_mcp_write_tools(CpSink *sink, const CpMcpId *id, CpMcpEra era);
/* requested is NULL, or the version text of an unsupported version error. */
void cp_mcp_write_error(CpSink *sink, const CpMcpId *id, int code, // NOLINT(bugprone-easily-swappable-parameters)
                        const char *message, const char *requested);
/* report holds view->report_bytes bytes when view->has_report is true. */
void cp_mcp_write_result(CpSink *sink, const CpMcpId *id, CpMcpEra era,
                         const CpMcpTool *tool, const CpMcpView *view,
                         const char *report);

#endif
