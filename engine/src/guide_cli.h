#ifndef COPPERLINE_GUIDE_CLI_H
#define COPPERLINE_GUIDE_CLI_H

#include <stdio.h>
#include "refusal.h"
#include "sink.h"
#include "tool.h"

/* copperline guide: docs/agent-guide.md, which says to an agent how to work
 * with a board. */
int cp_guide_cli_run(int argc, char **argv, FILE *out);
/* The same command for another output. */
int cp_guide_cli_write(int argc, char **argv, CpSink *out);

extern const CpTool cp_tool_read_guide;
extern const CpRefusalTable cp_guide_refusals;

#endif
