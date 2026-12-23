#ifndef COPPERLINE_CALC_FIELD_WIDTH_H
#define COPPERLINE_CALC_FIELD_WIDTH_H

#include <stdbool.h>
#include <stdint.h>
#include "calc.h"
#include "calc_field.h"

/* The trace widths that give a target impedance. The gap of a pair, the gap to
 * ground copper and the difference between the two faces do not change. */

typedef struct {
    double impedance;     /* Ohm. For a pair: the differential impedance. */
    double tolerance;     /* A ratio: 0.1 permits 10 % more or less. */
    int32_t width_min_nm; /* The widths to examine, of the lower face. */
    int32_t width_max_nm;
} CpFieldGoal;

typedef enum {
    CP_FIELD_WIDTH_NOT_CHECKED = 0,
    CP_FIELD_WIDTH_FOUND = 1,
    CP_FIELD_WIDTH_NONE = 2 /* No examined width gives the impedance. */
} CpFieldWidthState;

typedef struct {
    CpFieldWidthState state;
    /* Why the state is NOT CHECKED. NONE: the impedance is calculated, but its
     * error range is too wide for the tolerance. */
    CpCalcReason reason;
    const char *subject;
    /* The width for the target, or the examined width that is nearest to it. It can
     * only guide if the state is NOT CHECKED. 0: not known. */
    int32_t width_nm;
    /* Only for FOUND: at low and at high, and between them, the impedance with
     * its full error range is within the tolerance. */
    int32_t low_nm;
    int32_t high_nm;
    CpFieldLine line; /* With width_nm. */
} CpFieldWidth;

/* False if the state is not FOUND. */
bool cp_field_width(const CpFieldTrace *trace, const CpFieldGoal *goal,
                    CpFieldWork *work, CpFieldWidth *width);

#endif
