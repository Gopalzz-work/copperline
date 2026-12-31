#ifndef COPPERLINE_NETLIST_READ_H
#define COPPERLINE_NETLIST_READ_H

#include <stdbool.h>
#include <stddef.h>
#include "inspect.h"
#include "snapshot.h"
#include "xml_read.h"

/* The netlist that kicad-cli exports with the format kicadxml. The other
 * format of KiCad, kicadsexpr, silently omits each part that is excluded from
 * the board, so it cannot prove a complete connectivity. */
enum { CP_NETLIST_TEXT_CAP = 4096 };

typedef struct {
    CpXmlReader reader;
    size_t part_order[CP_MAX_PARTS];
    size_t component_order[CP_SNAP_MAX_COMPONENTS];
    size_t pin_order[CP_SNAP_MAX_PINS];
    bool seen[CP_SNAP_MAX_COMPONENTS];
    bool sheet_seen[CP_SNAP_MAX_SHEETS];
    char text[CP_NETLIST_TEXT_CAP];
    char name[CP_NETLIST_TEXT_CAP];
    char value[CP_NETLIST_TEXT_CAP];
} CpNetlistWork;

/* Start a snapshot with the sheets and the components of the project files.
 * Units with one reference are one component. Refuse a project with a
 * reference that is missing or that two parts have: KiCad joins such parts in
 * its netlist without an error. */
bool cp_netlist_hierarchy(const CpContext *context, CpSnapshot *snapshot,
                          CpNetlistWork *work, CpError *error);
/* Add what KiCad read. The netlist must name the same root sheet, release,
 * sheets and components as the project files, so that a partial, stale or
 * foreign netlist is refused. */
bool cp_netlist_read(const char *text, size_t length, const char *version,
                     CpSnapshot *snapshot, CpNetlistWork *work,
                     CpError *error);

#endif
