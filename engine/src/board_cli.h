#ifndef COPPERLINE_BOARD_CLI_H
#define COPPERLINE_BOARD_CLI_H

#include <stdbool.h>
#include <stdio.h>
#include "sink.h"

/* True when the first path argument of "inspect" or "roundtrip" names a
 * .kicad_pcb file. A directory with such a name is a project. */
bool cp_board_cli_accepts(int argc, char **argv);
int cp_board_cli_run(int argc, char **argv, FILE *out);
/* The same command for another output. */
int cp_board_cli_write(int argc, char **argv, CpSink *out);

#endif
