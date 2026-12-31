#ifndef COPPERLINE_STOCK_CLI_H
#define COPPERLINE_STOCK_CLI_H

#include <stdio.h>

/* Run copperline check stock. The return value is the process exit status. */
int cp_stock_cli_run(int argc, char **argv, FILE *out);

#endif
