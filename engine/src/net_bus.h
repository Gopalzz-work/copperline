#ifndef COPPERLINE_NET_BUS_H
#define COPPERLINE_NET_BUS_H

#include "net_graph.h"
#include "net_sheet.h"

/* KiCad joins a bus with each name on the same sheet that is a member of the bus,
 * also if no entry connects them. The members then are on the nets of the other
 * sheets with this bus.
 *
 * Add the names of the members of each bus on one use of a sheet file, and the
 * names that can be members, to the names of the graph. A bus whose members this
 * reader does not know is joined with all names of the sheet. */
void cp_bus_add(CpNetGraph *graph, const CpNetSheet *x);

#endif
