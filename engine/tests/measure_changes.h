#ifndef COPPERLINE_MEASURE_CHANGES_H
#define COPPERLINE_MEASURE_CHANGES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "measure_testing.h"

/* Changes of the text of a board, for the tests that are true for each rule. Call them after the
 * text is complete and before mt_open. */

/* Mark a part as "do not populate". Return false if the board does not have it. */
bool mc_not_fitted(const char *part);
/* Replace this text in each place. Return the number of them. */
size_t mc_replace(const char *text, const char *other);
/* Divide each straight track that is longer than two times this length at this distance from its start
 * and from its end. Return the number of new tracks. The copper stays the same. */
size_t mc_divide_tracks(double millimetres);

#endif
