#ifndef COPPERLINE_SCHEM_LAYOUT_NOTES_H
#define COPPERLINE_SCHEM_LAYOUT_NOTES_H

#include "schem_layout_parts.h"

/* The engineering notes of the plan, in the region below the circuit. */

/* Give the notes their space on the paper of the layout. The region for the
 * circuit becomes smaller if the notes need more height. True also for a sheet
 * without notes. */
bool cp_notes_fit(const CpSchematic *design, size_t sheet, CpLayout *layout);
/* Append the heading and one text for each note. False without space. */
bool cp_notes_draw(const CpSchematic *design, size_t sheet, CpLayout *layout);

#endif
