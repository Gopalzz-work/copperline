#ifndef COPPERLINE_TEST_RECOGNISE_CASES_H
#define COPPERLINE_TEST_RECOGNISE_CASES_H

/* The circuits of the recognition tests. Each case has the complete list of its
 * matches, in the order of the result. '?' marks a possible match, which gives
 * no obligation. Thus one false match or one missed match fails the test.
 * recognise_board.h gives the format of the boards. */
typedef struct {
    const char *name;
    const char *board;
    const char *expected;
} RecogniseCase;

/* Circuits that must be found. */
extern const RecogniseCase recognise_circuits[];
extern const unsigned recognise_circuit_count;
/* Circuits that look like one of the twelve kinds, but are not. */
extern const RecogniseCase recognise_decoys[];
extern const unsigned recognise_decoy_count;

#endif
