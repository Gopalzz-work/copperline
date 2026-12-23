#ifndef COPPERLINE_CHECK_CLI_H
#define COPPERLINE_CHECK_CLI_H

#include <stdio.h>
#include "check.h"
#include "inspect.h"

/* copperline check schematic, copperline check upgrade and copperline generate
 * expectation. Return the exit status of the process. */
int cp_check_cli_run(int argc, char **argv, CpContext *context, FILE *out);

/* The storage of a check, about 150 MB. One process runs one command, so
 * another command can use it. */
CpCheck *cp_check_cli_storage(void);

#endif
