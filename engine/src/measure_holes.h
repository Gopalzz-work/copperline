#ifndef COPPERLINE_MEASURE_HOLES_H
#define COPPERLINE_MEASURE_HOLES_H

#include <stdbool.h>
#include <stdint.h>
#include "measure_work.h"

/* The values of CpMeasureHoles.known. */
enum {
    CP_MEASURE_HOLE_NOT_KNOWN = 0,
    CP_MEASURE_HOLE_KNOWN = 1,
    CP_MEASURE_HOLE_HATCHED = 2 /* An object at the hole has a hatched shape, so its copper is not known. */
};

/* What is in one hole of a plane. */
typedef struct {
    bool closed;    /* It is the clearance hole or the thermal relief of one via or pad. */
    bool large;     /* It is such a clearance hole, but larger than the limit. */
    bool hatched;
    bool own;       /* Copper of the plane that is no zone is near. */
    uint32_t owner; /* The net of the via or pad. */
    uint32_t whole; /* The number of the complete hole in the filled zones + 1, or 0 if they were not used. */
} CpMeasureLook;
/* It uses CpMeasure.others. */
CpMeasureLook cp_measure_look_into(CpMeasure *m, const CpMeasureCover *cover, uint32_t hole);

#endif
