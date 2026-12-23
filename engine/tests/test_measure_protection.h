#ifndef COPPERLINE_TEST_MEASURE_PROTECTION_H
#define COPPERLINE_TEST_MEASURE_PROTECTION_H

#include "measure_testing.h"

/* Boards with a protection part or a filter, for test_measure_protection*.c. */

CpBoardPoint tp_at(int64_t x, int64_t y);
/* Start a part without a courtyard. Add its pads and then ")\n". */
void tp_part(const char *name, CpBoardPoint place);
/* A pad of 1 mm x 1 mm of the part. y is its place in mm. */
void tp_pad(const char *name, int number, double y, const char *net);
/* A part with pad 1 at its middle, and pad 2 on GND 10 mm below. */
void tp_two_pins(const char *name, CpBoardPoint place, const char *net);
/* J1 and U1, the two ends of the line. */
void tp_ends(void);
/* A plane of GND on In1.Cu. */
void tp_ground_plane(void);
/* D1 with pad 1 up, and its ground via 1.5 mm below pad 2. */
void tp_protection(CpBoardPoint place);

/* The other tests of the family. */
void test_measure_protection_ground(void);
void test_measure_protection_filter(void);
void test_measure_protection_path(void);
void test_measure_protection_area(void);
void test_measure_protection_fix(void);

#endif
