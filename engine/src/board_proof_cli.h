#ifndef COPPERLINE_BOARD_PROOF_CLI_H
#define COPPERLINE_BOARD_PROOF_CLI_H

#include <stdbool.h>
#include <stdio.h>

/* "check board": prove a board with the design rules check of KiCad. */
bool cp_proof_cli_accepts(int argc, char **argv);
/* Return the exit code: 0 only for the verdict "pass". */
int cp_proof_cli_run(int argc, char **argv, FILE *out);

#endif
