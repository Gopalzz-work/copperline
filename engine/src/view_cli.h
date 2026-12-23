#ifndef COPPERLINE_VIEW_CLI_H
#define COPPERLINE_VIEW_CLI_H

#include <stdbool.h>
#include <stdio.h>

/* True for "copperline inspect view <board>". */
bool cp_view_cli_accepts(int argc, char **argv);
int cp_view_cli_run(int argc, char **argv, FILE *out);

#endif
