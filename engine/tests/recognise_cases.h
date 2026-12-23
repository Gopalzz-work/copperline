#ifndef COPPERLINE_TEST_RECOGNISE_CASES_H
#define COPPERLINE_TEST_RECOGNISE_CASES_H

#include "../src/layout_obligation.h"

/* The circuits of the recognition tests. Each case has the complete list of its
 * matches, in the order of the result. '?' marks a possible match, which gives
 * no obligation. Thus one false match or one missed match fails the test.
 * recognise_board.h gives the format of the boards. */
typedef struct {
    const char *name;
    const char *board;
    const char *expected;
} RecogniseCase;

/* The objects of one obligation of a circuit, in their order. S is a subject, V
 * is served, R is a reference and A is something to stay away from. NULL: the
 * circuit must have no obligation with this rule. */
typedef struct {
    const char *name; /* Of the circuit. */
    CpOblRuleId rule;
    const char *objects;
} RecogniseObjects;

/* Circuits that must be found. */
extern const RecogniseCase recognise_circuits[];
extern const unsigned recognise_circuit_count;
/* Circuits that look like one of the twelve kinds, but are not. */
extern const RecogniseCase recognise_decoys[];
extern const unsigned recognise_decoy_count;

/* The most important obligations of the circuits above. The complete lists are in
 * fixtures/recognition/circuit-obligations.txt. */
extern const RecogniseObjects recognise_objects[];
extern const unsigned recognise_objects_count;

#endif
