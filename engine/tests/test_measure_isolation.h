#ifndef COPPERLINE_TEST_MEASURE_ISOLATION_H
#define COPPERLINE_TEST_MEASURE_ISOLATION_H

#include "measure_testing.h"

/* An isolation at x = 50 mm. U1 is the subject at (50, 40): pins 1 to 4 are on the left at x = 46
 * and pins 5 to 8 on the right at x = 54. */

CpBoardPoint ti_at(double x, double y);
/* The nets of the eight pins. NULL is a pin without a net. */
void ti_coupler(const char *const nets[8]);
extern const char *const ti_nets[8];
/* The coupler, and one resistor on each side. R1 is on the left at x = 20 and R2 on the right at
 * x = 80. */
void ti_parts(void);
/* A resistor with a pad at x1 and one at x2. The pads are 1 mm x 1 mm. */
void ti_resistor(const char *name, double x1, double x2, double y, const char *net_one,
                 const char *net_two);
extern const char *const ti_objects;

void test_measure_isolation_creepage(void);

#endif
