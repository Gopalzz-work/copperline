#ifndef COPPERLINE_VARY_CLI_H
#define COPPERLINE_VARY_CLI_H

#include <stdio.h>
#include "inspect.h"

/* Run `copperline simulate variation` and write its JSON report. The result is
 * the exit status. */
int cp_vary_cli_run(int argc, char **argv, CpContext *context, FILE *out);

#endif
