#ifndef COPPERLINE_TOOL_CALL_H
#define COPPERLINE_TOOL_CALL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "json_tree.h"
#include "refusal.h"
#include "status.h"
#include "tool.h"

enum {
    /* The program, two words, and an option with a value for each entry. */
    CP_TOOL_MAX_ARGUMENTS = 64,
    CP_TOOL_TEXT_MAX = 8192,
    CP_TOOL_RUN_NONE = -1
};

/* One call of a tool as a command line. The texts are in one buffer, so a copy
 * of the call is complete. received is the time of the request. run is the slot
 * of its run, or CP_TOOL_RUN_NONE while the client waits for the answer. */
typedef struct {
    const CpTool *tool;
    size_t count;
    size_t used;
    uint16_t starts[CP_TOOL_MAX_ARGUMENTS];
    char text[CP_TOOL_TEXT_MAX];
    bool picture;
    bool task;
    uint64_t received;
    int run;
} CpToolCall;

/* Say which argument is wrong, for the report. */
typedef struct {
    CpError error;
    char argument[CP_NAME_CAP];
    char measured[CP_NAME_CAP];
} CpToolProblem;

/* Make the command line of a call. object is a node, or CP_JSON_TREE_NONE. Only
 * the names, the JSON types and the paths are checked here. The command checks
 * the values, so each interface refuses them with the same report. */
bool cp_tool_call_read(CpToolCall *call, const CpTool *tool, const CpJsonTree *tree,
                       int object, const char *root, CpToolProblem *problem);
/* Run the command and write its report. Return the exit status. */
int cp_tool_call_run(CpToolCall *call, CpSink *out);

/* Write the report of a call that has no report of its command:
 * copperline.board-tool.v1. */
void cp_tool_write_problem(CpSink *out, const char *operation, const CpToolProblem *problem);
extern const CpRefusalTable cp_tool_refusals;

#endif
