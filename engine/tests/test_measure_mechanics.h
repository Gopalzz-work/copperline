#ifndef COPPERLINE_TEST_MEASURE_MECHANICS_H
#define COPPERLINE_TEST_MEASURE_MECHANICS_H

#include "measure_testing.h"

/* Parts with drawings, for test_measure_mechanics*.c. All numbers are in mm. */

CpBoardPoint tm_at(double x, double y);
/* Start a part on the front. more is text in it, such as an attribute. End it with
 * tm_end(). */
void tm_part(const char *name, double x, double y, int angle, const char *more);
void tm_bottom_part(const char *name, double x, double y, int angle, const char *more);
void tm_end(void);
/* Drawings of the part, with a line width of 0.1 mm. */
typedef struct {
    double x1;
    double y1;
    double x2;
    double y2;
} TmBox;
void tm_rect(const char *layer, TmBox box);
void tm_line(const char *layer, TmBox line);
/* A pad of 1 mm x 1 mm on one side, or with a hole of 0.6 mm. The layer is "F", "B" or "*". */
void tm_pad(int number, const char *layer, double x, double y, const char *net);

/* The other tests of the family. */
void test_measure_mechanics_yard(void);
void test_measure_mechanics_marks(void);
void test_measure_mechanics_access(void);

#endif
