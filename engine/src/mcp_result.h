#ifndef COPPERLINE_MCP_RESULT_H
#define COPPERLINE_MCP_RESULT_H

#include <stdbool.h>
#include "json_write.h"
#include "mcp_extension.h"
#include "mcp_message.h"
#include "mcp_tools.h"

/* The revision name, for example 2026-07-28. */
const char *cp_mcp_era_version(CpMcpEra era);

/* Each function writes one message and its line end. */
void cp_mcp_write_empty(CpSink *sink, const CpMcpId *id);
/* extension is NULL if the server has only its own tools. */
void cp_mcp_write_initialize(CpSink *sink, const CpMcpId *id, CpMcpEra era,
                             const CpMcpExtension *extension);
void cp_mcp_write_discover(CpSink *sink, const CpMcpId *id,
                           const CpMcpExtension *extension);
void cp_mcp_write_tools(CpSink *sink, const CpMcpId *id, CpMcpEra era,
                        const CpMcpExtension *extension);
/* requested is NULL, or the version text of an unsupported version error. */
void cp_mcp_write_error(CpSink *sink, const CpMcpId *id, int code, // NOLINT(bugprone-easily-swappable-parameters)
                        const char *message, const char *requested);
/* report holds view->report_bytes bytes when view->has_report is true. */
void cp_mcp_write_result(CpSink *sink, const CpMcpId *id, CpMcpEra era,
                         const CpMcpTool *tool, const CpMcpView *view,
                         const char *report);

/* The parts of an answer, for an extension. The 2026-07-28 revision needs meta
 * in each result. escaped is the emit function of a block sink, and it writes
 * JSON as the content of a JSON string. Its context is the output sink. */
void cp_mcp_message_open(CpJsonWriter *w, CpSink *sink, const CpMcpId *id);
void cp_mcp_message_close(CpJsonWriter *w, CpSink *sink);
void cp_mcp_result_meta(CpJsonWriter *w);
bool cp_mcp_emit_escaped(void *context, const char *data, size_t len);

#endif
