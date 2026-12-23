#ifndef COPPERLINE_MEASURE_CRITICAL_H
#define COPPERLINE_MEASURE_CRITICAL_H

#include "measure_work.h"

/* The guard ring of a sensitive input (measure_ring.c), for measure_critical.c only. */

typedef struct {
    uint32_t input; /* The net inside. */
    uint32_t guard; /* The net of the ring. */
} CpCriticalRing;
/* The number of gaps in the ring, on all layers with copper of the input. It also says them
 * and gives their places. An input without a ring on a layer is one gap. */
size_t cp_critical_ring_gaps(CpMeasure *m, CpCriticalRing ring);

#endif
