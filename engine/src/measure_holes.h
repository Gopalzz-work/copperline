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

/* Look into one hole of a plane, and keep the answer in the CpMeasureHoles of the cover. It uses CpMeasure.others. */
void cp_measure_look_into(CpMeasure *m, const CpMeasureCover *cover, uint32_t hole);

#endif
