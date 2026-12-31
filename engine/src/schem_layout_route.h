#ifndef COPPERLINE_SCHEM_LAYOUT_ROUTE_H
#define COPPERLINE_SCHEM_LAYOUT_ROUTE_H

#include "schem_layout_parts.h"

/* Draw wires between the pieces of a net, so that a reader does not have to look
 * for a second label. The layout has one block, and it obeys the drawing rules
 * before and after each wire. */

/* Copy the used elements only. */
void cp_layout_copy(CpLayout *to, const CpLayout *from);
/* Append all elements of a block. False without space for them. */
bool cp_layout_append(CpLayout *to, const CpLayout *from);
/* Join the pieces of a local net with wires, and keep one name on them. A wire
 * that would break a drawing rule is not drawn. True if the net is one piece. */
bool cp_route_net(const CpSchematic *design, size_t sheet, CpLayout *layout,
                  size_t net);
/* Keep one name on each piece of all nets, and remove each end of a wire that
 * holds nothing. Without rails, this is also for the supplies. The drawing does not change if the result would break a rule. */
void cp_route_tidy(const CpSchematic *design, size_t sheet, CpLayout *layout,
                   const bool *rails);

#endif
