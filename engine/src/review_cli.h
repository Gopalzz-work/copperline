#ifndef COPPERLINE_REVIEW_CLI_H
#define COPPERLINE_REVIEW_CLI_H

#include <stdio.h>
#include "inspect.h"

/* Run "generate review". */
int cp_review_cli_run(int argc, char **argv, CpContext *context, FILE *out);

#endif
