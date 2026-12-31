#ifndef COPPERLINE_TX_CLI_H
#define COPPERLINE_TX_CLI_H

#include <stdio.h>
#include "inspect.h"

/* copperline tx <project> [--checkpoint <name>] [--recover <digest>]
 * Return the exit code. */
int cp_tx_cli_run(int argc, char **argv, CpContext *context, FILE *out);

#ifdef COPPERLINE_TEST_FAULTS
/* copperline tx-test-apply <project> <content>: apply all differences between
 * the two directories. Only the test program has this command. */
int cp_tx_cli_test_apply(int argc, char **argv, FILE *out);
#endif

#endif
