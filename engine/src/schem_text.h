#ifndef COPPERLINE_SCHEM_TEXT_H
#define COPPERLINE_SCHEM_TEXT_H

#include <stdbool.h>
#include <stddef.h>
#include "cp_limits.h"

/* Rules for the text and the file names of a generated KiCad project. */

enum { CP_STEM_CAP = 65 };

/* Return NULL when KiCad shows and compares the text without a change.
 * Otherwise return the reason: invalid_utf8, control_character, text_variable
 * for ${ and @{, or escape_token for a token such as {slash}, which KiCad
 * reads as another character. */
const char *cp_schem_text_problem(const char *text);
/* The text rules and also bus_name: KiCad reads A[0..7] and P{A B} as more
 * than one net. */
const char *cp_schem_net_problem(const char *name);
/* True for a file name without its extension that each supported system
 * accepts: 1 through 64 characters A-Z, a-z, 0-9, _ and -, not - at the start
 * and not a name that Windows reserves. */
bool cp_schem_stem_ok(const char *stem);
/* Make a stem from a group path. Each other character becomes _ and each /
 * between two groups becomes -. The prefix sheet- keeps the stem off the
 * reserved names. */
bool cp_schem_sheet_stem(const char *path, char out[CP_STEM_CAP]);
/* Compare two names. The case of ASCII letters makes no difference. */
bool cp_schem_same_name(const char *left, const char *right);
/* Compare two texts, and each group of digits as one number. */
int cp_schem_natural_compare(const char *left, const char *right);
/* The length of the text in characters, not in bytes. */
size_t cp_schem_columns(const char *text);

#endif
