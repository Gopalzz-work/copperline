#ifndef COPPERLINE_SIMULATE_CLI_H
#define COPPERLINE_SIMULATE_CLI_H

#include <stdio.h>
#include "inspect.h"

/* Run `copperline simulate circuit` and write its JSON report. The result is
 * the exit status. */
int cp_simulate_cli_run(int argc, char **argv, CpContext *context, FILE *out);

#endif
