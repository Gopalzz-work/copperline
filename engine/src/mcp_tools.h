#ifndef COPPERLINE_MCP_TOOLS_H
#define COPPERLINE_MCP_TOOLS_H

#include <stdbool.h>
#include <stddef.h>
#include "mcp_message.h"
#include "requirements_input.h"
#include "session.h"
#include "status.h"

/* The tools of the MCP server. Each tool calls the operation that the command
 * line calls, and writes the report of the command line. */
enum {
    CP_MCP_TOOL_COUNT = 11,
    CP_MCP_MAX_PARAMETERS = 6,
    CP_MCP_MAX_OUTSTANDING = 64,
    CP_MCP_MAX_CLAIMS = 40,
    CP_MCP_CLAIM_ID_CAP = 128,
    CP_MCP_ITEM_CAP = 384,
    CP_MCP_REPORT_MAX = 4194304
};

typedef enum {
    CP_MCP_OP_INSPECT_PROJECT = 0,
    CP_MCP_OP_INSPECT_PART = 1,
    CP_MCP_OP_INSPECT_NET = 2,
    CP_MCP_OP_INSPECT_CIRCUIT_JSON = 3,
    CP_MCP_OP_CHECK_REQUIREMENTS = 4,
    CP_MCP_OP_CHECK_PART = 5,
    CP_MCP_OP_CHECK_RAILS = 6,
    CP_MCP_OP_CHECK_SCHEMATIC = 7,
    CP_MCP_OP_LOOKUP_NET = 8,
    CP_MCP_OP_PREVIEW_VALUE = 9,
    CP_MCP_OP_PREVIEW_BLOCK = 10
} CpMcpOperation;

typedef enum {
    CP_MCP_ARG_PATH = 0,
    CP_MCP_ARG_OTHER_PATH = 1,
    CP_MCP_ARG_NAME = 2,
    CP_MCP_ARG_BOOLEAN = 3,
    CP_MCP_ARG_MEASUREMENTS = 4,
    CP_MCP_ARG_RESOLUTION = 5,
    CP_MCP_ARG_SHEET = 6,
    CP_MCP_ARG_VALUE = 7,
    CP_MCP_ARG_REVISION = 8
} CpMcpParameterKind;

typedef struct {
    const char *name;
    CpMcpParameterKind kind;
    bool required;
    const char *description;
} CpMcpParameter;

typedef struct {
    const char *name;
    const char *title;
    CpMcpOperation operation;
    const char *description;
    CpMcpParameter parameters[CP_MCP_MAX_PARAMETERS];
    size_t parameter_count;
} CpMcpTool;

/* The decoded arguments of one call. Paths are still relative to the root. */
typedef struct {
    const CpMcpTool *tool;
    char path[CP_PATH_CAP];
    char other_path[CP_PATH_CAP];
    char name[CP_TEXT_CAP];
    char sheet[CP_SHEET_FILE_CAP];
    char value[CP_NAME_CAP];
    char revision[CP_SHA256_CAP];
    bool flag;
    CpRequirementsCheckRequest requirements;
    CpRequirementEvidence evidence[CP_REQ_OP_MAX_EVIDENCE];
} CpMcpArguments;

/* One open item. id is stable: the same input gives the same ID in each run
 * and it has the names that the report of the command line uses. */
typedef struct {
    char id[CP_MCP_ITEM_CAP];
    const char *state;
    char reason[CP_REQ_OP_REASON_CAP];
    char message[CP_MCP_ITEM_CAP];
} CpMcpItem;

typedef struct {
    char id[CP_MCP_CLAIM_ID_CAP];
    char value[CP_MCP_ITEM_CAP];
    const char *message;
} CpMcpClaim;

/* The result of one call. The counts include the items that are not stored.
 * outstanding_more is true when the operation itself stopped its list early.
 * report_bytes is the full size of the report, also when it did not fit.
 * miss_basis says what a confirmed miss rests on, or is empty. open_symbols is
 * the full number of stock symbols that no proof rules out, and has_open is
 * true when a part check compared the symbols. */
typedef struct {
    CpStatus status;
    bool ok;
    bool complete;
    const char *kind;
    const char *verdict;
    char summary[CP_SUMMARY_CAP];
    CpMcpItem outstanding[CP_MCP_MAX_OUTSTANDING];
    size_t outstanding_stored;
    size_t outstanding_count;
    bool outstanding_more;
    CpMcpClaim claims[CP_MCP_MAX_CLAIMS];
    size_t claim_count;
    char miss_basis[24];
    size_t open_symbols;
    bool has_open;
    CpError error;
    /* Why the result has no report although the operation has a result. It does
     * not change the verdict. The status is CP_STATUS_OK without an omission. */
    CpError omission;
    size_t report_bytes;
    size_t report_limit;
    bool has_report;
    /* What a warm operation read again. It is not in the report. */
    CpSessionWork work;
    bool has_work;
} CpMcpView;

/* The report buffer of the caller. limit is at most cap. */
typedef struct {
    char *data;
    size_t limit;
} CpMcpReport;

const CpMcpTool *cp_mcp_tool_at(size_t index);
const CpMcpTool *cp_mcp_tool_find(const char *name);
/* "inspection" or "check". */
const char *cp_mcp_tool_kind(const CpMcpTool *tool);
/* True for an operation that Copperline names but does not offer here. */
bool cp_mcp_tool_unsupported(const char *name);

/* Decode and check the arguments. object is a node, or CP_JSON_TREE_NONE.
 * Unknown members, wrong types and missing members are errors. */
bool cp_mcp_arguments_read(const CpJsonTree *tree, int object,
                           const CpMcpTool *tool, CpMcpArguments *arguments,
                           CpError *error);

void cp_mcp_view_fail(CpMcpView *view, const CpError *error);
/* Run one tool below the canonical root. */
void cp_mcp_tool_run(const char *root, CpMcpArguments *arguments,
                     const CpMcpReport *report, CpMcpView *view);

#endif
