#ifndef COPPERLINE_CALC_FIELD_SOLVE_H
#define COPPERLINE_CALC_FIELD_SOLVE_H

#include "calc_field.h"

/* How the two halves of the cross section act together. */
typedef enum {
    CP_FIELD_SINGLE = 0, /* The symmetry line divides the trace. */
    CP_FIELD_EVEN = 1,   /* Two traces with the same voltage. */
    CP_FIELD_ODD = 2     /* Two traces with opposite voltages. */
} CpFieldMode;

/* The capacitance of one trace for each metre, divided by the permittivity of a
 * vacuum. The exact value is between low and high, also if the solver stops too
 * early, because both are energies of permitted fields. */
typedef struct {
    double low;
    double high;
} CpFieldRange;

/* Solve on the grid in work. With air the permittivity is 1 everywhere. */
bool cp_field_solve(const CpFieldTrace *trace, CpFieldMode mode, bool air,
                    CpFieldWork *work, CpFieldRange *capacitance);

/* Solve only for the upper bound, in air. This is faster. The bounds of two
 * similar cross sections have nearly the same error. */
bool cp_field_solve_upper(const CpFieldTrace *trace, CpFieldMode mode,
                          CpFieldWork *work, double *capacitance);

#endif
