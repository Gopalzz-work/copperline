#ifndef COPPERLINE_MEASURE_MECHANICS_H
#define COPPERLINE_MEASURE_MECHANICS_H

#include "measure_work.h"

/* The rules of CP_OBL_FAMILY_MECHANICS. */

void cp_mech_lock(CpMeasure *m);
void cp_mech_height(CpMeasure *m);
void cp_mech_overlaps(CpMeasure *m);
void cp_mech_polarity(CpMeasure *m);
void cp_mech_access(CpMeasure *m);

/* Search a fix. value is that of the rule after it. */
bool cp_mech_fix_lock(CpMeasure *m, int64_t *value);
bool cp_mech_fix_height(CpMeasure *m, int64_t *value);
bool cp_mech_fix_overlaps(CpMeasure *m, int64_t *value);

/* A field of the part says something about its height, also if the text is not clear. */
bool cp_mech_names_height(const CpMeasure *m, uint32_t part);
/* The largest height that the properties of a part give, such as "Height" with "1.2 mm".
 * Return false without one. */
bool cp_mech_part_height(const CpMeasure *m, uint32_t part, int64_t *height);

#endif
