#ifndef COPPERLINE_FAB_NETLIST_H
#define COPPERLINE_FAB_NETLIST_H

#include "gerber_read.h"

enum {
    CP_FAB_MAX_POINTS = 131072,
    CP_FAB_MAX_ALIASES = 16384,
    /* The file has steps of 0.0001 inch. */
    CP_FAB_NETLIST_STEP_NM = 2540,
    /* KiCad writes D9999 for each hole of this size or larger. */
    CP_FAB_NETLIST_HOLE_NM = 25397460,
    /* KiCad writes only the last characters of a longer name. */
    CP_FAB_NETLIST_NAME = 58,
    /* The characters of a part and of a pin. */
    CP_FAB_NETLIST_PART = 6,
    CP_FAB_NETLIST_PIN = 4
};

/* One pad, via or hole of an IPC-D-356 netlist. The names are positions in the
 * store. net is the name in the field of the file, or 0 for a pad without a net.
 * net_name is its longer name, if the file has one. Two nets can have the same
 * net_name, because KiCad cuts it. The file has the first 6 characters
 * of a reference and the first 4 of a pin. side is 0 for both sides, 1 for the
 * top and the number of the last copper layer for the bottom. drill is 0 for
 * a surface pad. */
typedef struct {
    CpGerberPoint at;
    uint32_t net;
    uint32_t net_name;
    uint32_t part;
    uint32_t pin;
    int32_t drill;
    /* The first and the last copper layer of a hole that does not go through
     * all layers, or 0. */
    uint16_t from;
    uint16_t to;
    uint16_t side;
    bool plated;
    bool via;
} CpFabPoint;

/* A short name of the file and the complete name of the net. */
typedef struct {
    uint32_t name;
    uint32_t net;
} CpFabAlias;

typedef struct {
    CpFabPoint points[CP_FAB_MAX_POINTS];
    size_t count;
    CpFabAlias aliases[CP_FAB_MAX_ALIASES];
    size_t alias_count;
} CpFabNetlist;

/* Read the IPC-D-356 file of KiCad. The names go to the store. */
bool cp_fab_netlist_read(const char *text, size_t len, CpGerberStore *store,
                         CpFabNetlist *netlist, CpGerberError *error);

#endif
