#ifndef COPPERLINE_BOARD_PROOF_CLI_H
#define COPPERLINE_BOARD_PROOF_CLI_H

#include <stdbool.h>
#include <stdio.h>
#include "tool.h"

/* "check board": prove a board with the design rules check of KiCad. */
bool cp_proof_cli_accepts(int argc, char **argv);
/* Return the exit code: 0 only for the verdict "pass". */
int cp_proof_cli_run(int argc, char **argv, FILE *out);
/* The same report for the MCP server. */
int cp_proof_cli_write(int argc, char **argv, CpSink *out);

extern const CpTool cp_tool_prove_board;

#endif
