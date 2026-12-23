#include "tool_own.h"

static const CpToolParameter run_parameters[] = {
    {"run_id", NULL, CP_TOOL_TEXT, true, NULL, 0U, 0U,
     "The run_id of an earlier answer of this server."}
};

const CpTool cp_tool_inspect_run = {
    "inspect_run", "Get the result of a run",
    "Get the state of a run, or its result when it is complete. The result is the same as the direct answer of the first call. Wait poll_ms between two calls.",
    CP_TOOL_INSPECT_RUN, "inspect run", NULL, NULL,
    run_parameters, sizeof run_parameters / sizeof run_parameters[0], NULL, 0U,
    false, false
};

const CpTool cp_tool_cancel_run = {
    "cancel_run", "Cancel a run",
    "Stop a run that waits or works. Its partial result is discarded.",
    CP_TOOL_CANCEL_RUN, "cancel run", NULL, NULL,
    run_parameters, sizeof run_parameters / sizeof run_parameters[0], NULL, 0U,
    false, false
};
