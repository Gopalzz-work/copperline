#ifndef COPPERLINE_CHECK_CLI_H
#define COPPERLINE_CHECK_CLI_H

#include <stdio.h>
#include "check.h"
#include "inspect.h"

/* copperline check schematic, copperline check upgrade and copperline generate
 * expectation. Return the exit status of the process. */
int cp_check_cli_run(int argc, char **argv, CpContext *context, FILE *out);
/* The work storage of these commands, for another command with a check. One
 * process runs one command. */
CpCheck *cp_check_cli_work(void);

#endif
