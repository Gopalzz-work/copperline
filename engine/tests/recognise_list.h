#ifndef COPPERLINE_TEST_RECOGNISE_LIST_H
#define COPPERLINE_TEST_RECOGNISE_LIST_H

/* The complete list of the obligations of a board, as text. */

#include <stdbool.h>
#include <stddef.h>
#include "../src/layout_obligation.h"

enum {
    LINES_CAP = 65536,
    ORDERS = 3
};

/* Write the objects of an obligation, such as "S:C1.1 S:U1.3 V:/SW". The roles
 * are S for a subject, V for serves, R for a reference and A for away from. The
 * rank of an object comes after its role, such as "S1:/USB_DP".
 * Return the number of characters. */
size_t test_list_objects(const CpOblSet *set, const CpObligation *item, char *out, size_t cap);
/* Write one line for each obligation: its rule and its objects. Rules with the
 * same objects, one after the other, share a line. Return false if the text is
 * too long. */
bool test_list_obligations(const CpOblSet *set, bool join, char out[LINES_CAP]);
/* True if both texts have the same lines, in any order. */
bool test_same_lines(const char *left, const char *right);
/* Write the board with its parts in another order: 0 the last part first, 1 the
 * second half first, 2 each second part first. */
bool test_reorder(const char *source, unsigned order, char out[LINES_CAP]);

#endif
