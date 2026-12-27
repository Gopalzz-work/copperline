#ifndef COPPERLINE_VIEW_CLI_H
#define COPPERLINE_VIEW_CLI_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include "sink.h"

/* True for "copperline inspect view <board>". */
bool cp_view_cli_accepts(int argc, char **argv);
int cp_view_cli_run(int argc, char **argv, FILE *out);
/* The same command for another output. */
int cp_view_cli_write(int argc, char **argv, CpSink *out);
/* The PNG file of the last command, or NULL if it made none. The next command
 * replaces it. */
const uint8_t *cp_view_cli_picture(size_t *size);

#endif
