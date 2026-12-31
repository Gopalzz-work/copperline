#ifndef COPPERLINE_EVAL_CLI_H
#define COPPERLINE_EVAL_CLI_H

#include <stdio.h>
#include "inspect.h"

/* The command "eval". context is work storage. The result is the exit code. */
int cp_eval_cli_run(int argc, char **argv, CpContext *context, FILE *out);

#endif
