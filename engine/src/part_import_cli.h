#ifndef COPPERLINE_PART_IMPORT_CLI_H
#define COPPERLINE_PART_IMPORT_CLI_H

#include <stdio.h>

/* Run: copperline import part <request.json> --as-of <date> [options] */
int cp_part_import_cli_run(int argc, char **argv, FILE *out);

#endif
