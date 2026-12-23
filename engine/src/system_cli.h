#ifndef COPPERLINE_SYSTEM_CLI_H
#define COPPERLINE_SYSTEM_CLI_H

#include <stdio.h>

/* copperline simulate system. Return the exit status of the process. */
int cp_system_cli_run(int argc, char **argv, FILE *out);

#endif
