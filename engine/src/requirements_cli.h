#ifndef COPPERLINE_REQUIREMENTS_CLI_H
#define COPPERLINE_REQUIREMENTS_CLI_H

#include <stdbool.h>
#include <stdio.h>
#include "requirements.h"

/* Isolated adapter for `copperline check requirements <file>`.
 * The adapter is single-threaded and non-reentrant. It uses static storage
 * for the large check result, input text, evidence and JSON output buffers.
 * It reads the input file only. It writes one report to out and never changes
 * a source file. */
int cp_requirements_cli_run(int argc, char **argv, FILE *out);

/* Parse one exact CLI quantity value and unit into a CpQuantity value_micro.
 * Value grammar: optional '-', 1 to 13 decimal digits, optional '.' followed
 * by 1 to 6 decimal digits. Exponents, '+', spaces and precision loss are
 * rejected. The scaled value must fit int64_t. On failure out is zeroed. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
bool cp_requirements_cli_parse_quantity(const char *value, const char *unit,
                                        CpQuantity *out);

#endif
