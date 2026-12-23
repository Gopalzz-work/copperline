#ifndef COPPERLINE_SCHEM_LAYOUT_FLOW_H
#define COPPERLINE_SCHEM_LAYOUT_FLOW_H

#include "schem_layout_path.h"

/* The direction of the signals of a path set. */

/* Give design, sheet and rails first. This finds the nets with an output or an
 * input. */
void cp_flow_start(CpPathSet *set);
/* Add one unit. A unit without space in the lists stays free. */
void cp_flow_add_unit(CpPathSet *set, size_t component, unsigned unit,
                      bool side);
/* Find the net where the signal comes into each set of the banks. Use this after
 * cp_bank_join and before cp_bank_columns. */
void cp_flow_entries(CpPathSet *set);

/* True if the unit gives this net at the right side, or takes it at the left
 * side. A net that the unit gives and takes is a feedback. */
bool cp_flow_side(const CpPathSet *set, const CpPathUnit *unit, int net,
                  bool gives);
/* The next net after last, in the order of the pins, that the unit gives or
 * takes. index is the place of the search. */
int cp_flow_next(const CpPathSet *set, const CpPathUnit *unit, bool gives,
                 size_t *index);
/* True if a signal comes out of the bank at this net. */
bool cp_flow_gives(const CpPathSet *set, const CpBankRange *range, int net);
/* The only device of the set if it gives a supply, or CP_SCHEM_NONE. */
int cp_flow_source(const CpPathSet *set);
/* True if the bank is on the output of this device. */
bool cp_flow_loads(const CpPathSet *set, const CpBankRange *range);

#endif
