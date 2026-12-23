#ifndef COPPERLINE_REQUEST_CLI_H
#define COPPERLINE_REQUEST_CLI_H

#include <stdbool.h>
#include <stdio.h>
#include "refusal.h"
#include "sink.h"
#include "tool.h"

/* copperline review <board.kicad_pcb>: the decisions that an engineer must
 * make about a board. With --request, an agent asks for one. */
bool cp_request_cli_accepts(int argc, char **argv);
int cp_request_cli_run(int argc, char **argv, FILE *out);
/* The same command for another output. */
int cp_request_cli_write(int argc, char **argv, CpSink *out);

extern const CpTool cp_tool_list_requests;
extern const CpTool cp_tool_request_decision;
extern const CpRefusalTable cp_request_refusals;

#endif
