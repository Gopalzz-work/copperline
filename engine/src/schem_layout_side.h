#ifndef COPPERLINE_SCHEM_LAYOUT_SIDE_H
#define COPPERLINE_SCHEM_LAYOUT_SIDE_H

#include "schem_layout_path.h"

/* A part at the side of a path hangs on a wire of the path: a pull resistor, a
 * connector or a test point. */

/* Find out if this bank or unit can be at the side of the path. All its nets that
 * a path uses must be in this one, so that a connector of many channels does not
 * go to the first channel. */
bool cp_side_select(const CpPathSet *set, const CpPath *path,
                    const CpPathSide *part, CpPathSide *out);
/* Draw the part next to the wire and join them. The trial layout has the path. It
 * does not change if there is no place. */
bool cp_side_put(CpPathSet *set, const CpPath *path, const CpPathSide *side);

#endif
