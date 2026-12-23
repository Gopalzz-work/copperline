#ifndef COPPERLINE_REQUIREMENTS_CLI_H
#define COPPERLINE_REQUIREMENTS_CLI_H

#include <stdio.h>

/* Isolated adapter for `copperline check requirements <file>`.
 * The adapter is single-threaded and non-reentrant. It uses static storage
 * for the large check result, input text, evidence and JSON output buffers.
 * It reads the input file only. It writes one report to out and never changes
 * a source file. */
int cp_requirements_cli_run(int argc, char **argv, FILE *out);

#endif
