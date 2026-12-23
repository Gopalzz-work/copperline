#ifndef COPPERLINE_CALC_RETURN_H
#define COPPERLINE_CALC_RETURN_H

#include <stdbool.h>
#include <stdint.h>
#include "calc.h"

/* Where the return current of a trace flows, in solid copper planes that are wide
 * compared with the distance to the trace. */

typedef struct {
    int32_t width_nm;
    int32_t thickness_nm;
    int32_t height_nm;       /* From the trace to the plane of the result. */
    int32_t other_height_nm; /* To the plane on the other side. 0: none. */
    int32_t plane_nm;        /* Thickness of the planes. */
    double frequency_hz;     /* The lowest frequency of the signal. */
} CpReturnTrace;

/* The share of the return current that is in the plane at height_nm, if there are
 * two planes. */
bool cp_return_plane(const CpReturnTrace *trace, CpCalcResult *result);

/* The share of the return current that is in the plane at height_nm and not
 * farther than distance_nm from the centre of the trace. */
bool cp_return_within(const CpReturnTrace *trace, int32_t distance_nm,
                      CpCalcResult *result);

#endif
