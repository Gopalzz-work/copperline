#ifndef COPPERLINE_TEST_RECOGNISE_LIST_H
#define COPPERLINE_TEST_RECOGNISE_LIST_H

/* The complete list of the obligations of a board, as text. */

#include <stdbool.h>
#include <stddef.h>
#include "../src/layout_obligation.h"
#include "../src/recognise.h"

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

/* Look at all obligations of this result. Each object of a certain match must be one of its proven
 * objects, and a possible match has none. outputs has the output nets of each switch net, from a
 * table that does not come from the rules, such as "SW1=+3V3;SW2=+5V VAUX". The feedback net of a
 * converter must have a resistor to one of them. Return NULL, or the text of the first error. */
const char *test_find_unproven(const CpRecognition *result, const CpBoardIndex *index, const CpOblSet *set,
                               const char *outputs);

#endif
