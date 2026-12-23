#ifndef COPPERLINE_SCHEM_LAYOUT_SIDES_H
#define COPPERLINE_SCHEM_LAYOUT_SIDES_H

#include "schem_layout_parts.h"

/* The pin index at the right of the circuit and the notes below it. The style
 * detail places only the circuit, in the region that these texts leave free.
 * This module does not depend on how the style does that. */

/* Reserve the space of the texts in the regions of the paper. Without enough
 * space, the region for the circuit is empty, so that the style goes to the
 * next paper. cp_layout_set_paper calls this for each paper. */
void cp_sides_fit(CpLayout *layout);
/* Place the circuit, the pin index and the notes of a sheet. An index that does
 * not fit is not a refusal: the sheet then says that it has none. */
bool cp_layout_with_sides(const CpSchematic *design, size_t sheet,
                          CpLayout *layout, CpSchemError *error);

#endif
