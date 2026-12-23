#ifndef COPPERLINE_CALC_VIA_H
#define COPPERLINE_CALC_VIA_H

#include <stdbool.h>
#include <stdint.h>
#include "calc.h"

/* Static inductance and capacitance of a via. Use them only for a via that is
 * short compared with the wavelength. */

typedef struct {
    int32_t length_nm;   /* The part of the via that has the current. */
    int32_t diameter_nm; /* Outside diameter of the barrel: the drill. */
    /* The nearest via that has the return current, between the same layers. The
     * distance is between the centres. 0: not known. The error is then large. */
    int32_t return_distance_nm;
    int32_t return_diameter_nm;
} CpViaPath;

typedef struct {
    int32_t length_nm;    /* The full via, also a part without current. */
    int32_t pad_nm;       /* Diameter of the pads. */
    int32_t clearance_nm; /* Diameter of the hole in each plane. */
    double permittivity;  /* Of the laminate, relative to a vacuum. */
} CpViaHole;

/* The inductance of the via and its return path, in henry. */
bool cp_via_inductance(const CpViaPath *path, CpCalcResult *result);

/* The capacitance from the via to the planes, in farad. */
bool cp_via_capacitance(const CpViaHole *hole, CpCalcResult *result);

#endif
