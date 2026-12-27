#ifndef COPPERLINE_FAB_CLI_H
#define COPPERLINE_FAB_CLI_H

#include <stdbool.h>
#include <stdio.h>

/* True for the fabrication commands:
 *   check package, check same-package, check fab-profile, check rotations and
 *   export placement. */
bool cp_fab_cli_accepts(int argc, char **argv);
int cp_fab_cli_run(int argc, char **argv, FILE *out);

#endif
