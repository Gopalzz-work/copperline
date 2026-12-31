#ifndef COPPERLINE_UPGRADE_CLI_H
#define COPPERLINE_UPGRADE_CLI_H

#include <stdio.h>
#include "inspect.h"

/* copperline upgrade. Return the exit status of the process. */
int cp_upgrade_cli_run(int argc, char **argv, CpContext *context, FILE *out);

#endif
