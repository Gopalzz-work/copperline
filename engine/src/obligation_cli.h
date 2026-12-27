#ifndef COPPERLINE_OBLIGATION_CLI_H
#define COPPERLINE_OBLIGATION_CLI_H

#include <stdbool.h>
#include <stdio.h>
#include "sink.h"
#include "tool.h"

/* copperline check obligations <board.kicad_pcb>: the state of each layout
 * obligation, the failures first. */
bool cp_obligation_cli_accepts(int argc, char **argv);
int cp_obligation_cli_run(int argc, char **argv, FILE *out);
/* The same command for another output. */
int cp_obligation_cli_write(int argc, char **argv, CpSink *out);

extern const CpTool cp_tool_check_obligations;

#endif
