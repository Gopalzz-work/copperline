#ifndef COPPERLINE_SCHEM_LAYOUT_PATH_H
#define COPPERLINE_SCHEM_LAYOUT_PATH_H

#include "schem_layout_bank.h"

/* A signal path is one connected drawing of a channel. The signal goes from the
 * left to the right: a port, a bank such as a filter, a unit such as an
 * amplifier with its feedback, and the port of the output. A straight wire joins
 * two stages. Its name stays on the wire if other parts use the net. */
enum {
    CP_PATH_MAX_STAGES = 8,
    /* The parts at the side of one path. */
    CP_PATH_MAX_SIDES = 12,
    /* Equal paths are below each other, at most this number in one block. */
    CP_PATH_MAX_ROWS = 4
};

/* The pins of a unit are first and count in the pin list. A unit with side, such
 * as a connector or a test point, is not a stage: it hangs on a wire of a path. */
typedef struct {
    size_t component;
    unsigned unit;
    bool side;
    bool used;
    size_t first;
    size_t count;
} CpPathUnit;

/* net is a local net or CP_SCHEM_NONE. A supply is not a signal. */
typedef struct {
    const CpSchemSymbolPin *pin;
    int net;
    bool signal;
    bool drives;
} CpPathPin;

/* A stage is a bank or a unit, and at is its index. link is the local net that
 * joins it to the stage before it. */
typedef struct {
    bool bank;
    size_t at;
    int link;
} CpPathStage;

/* A bank or a unit at the side of a path. net is the wire that it hangs on. step
 * is the first place to try: the place of the last drawing. */
typedef struct {
    bool bank;
    size_t at;
    int net;
    int step;
} CpPathSide;

/* space is the length of the wire before each stage. lead is the length of the
 * distance from the first part of the end stage to the ports at the left and at
 * the right end. box is the area relative to the first stage. Equal paths have
 * equal lengths and heights. id is the owner of the ports of this path. source is
 * true for the only device of a sheet if it gives a supply: its supplies are then
 * wires too. alone is true for one unit without a wire to another part: it is a
 * path only if a part comes to its side. */
typedef struct {
    int id;
    bool source;
    bool alone;
    CpPathStage stages[CP_PATH_MAX_STAGES];
    size_t count;
    int64_t space[CP_PATH_MAX_STAGES];
    CpPathSide sides[CP_PATH_MAX_SIDES];
    size_t side_count;
    int64_t lead[2];
    uint64_t signature;
    CpSchemBox box;
} CpPath;

typedef struct {
    /* The caller gives these. A bank of the ranges is one set of the banks. */
    const CpSchematic *design;
    size_t sheet;
    const bool *rails;
    size_t max_stages;
    /* Put parts at the side of the paths. */
    bool with_sides;
    CpBankSet *bank;
    CpBankRange ranges[CP_CIRCUIT_MAX_COMPONENTS];
    size_t range_count;
    /* A bank with side is not a stage. */
    bool range_side[CP_CIRCUIT_MAX_COMPONENTS];
    CpPathUnit units[CP_LAYOUT_MAX_ITEMS];
    size_t unit_count;
    CpPathPin pins[CP_SCHEM_MAX_SYMBOL_PINS];
    size_t pin_count;
    /* For each local net: true if an output pin on the sheet gives it, or if an
     * input pin takes it. reached is for the search of a feedback. */
    bool driven[CP_SCHEM_MAX_LOCAL_NETS];
    bool taken[CP_SCHEM_MAX_LOCAL_NETS];
    bool reached[CP_SCHEM_MAX_LOCAL_NETS];
    /* The result. A range or a unit of a path is used. */
    bool range_used[CP_CIRCUIT_MAX_COMPONENTS];
    CpPath paths[CP_LAYOUT_MAX_ITEMS];
    size_t path_count;
    int last_id;
    /* For each local net: 0, or the identifier of the path that has its port,
     * from 1. A port of an earlier search has CP_SCHEM_NONE. */
    int ports[CP_SCHEM_MAX_LOCAL_NETS];
    /* Each path is drawn here first and compared with the drawing rules. */
    CpLayout trial;
} CpPathSet;

/* Find the paths of the ranges and units. A drawing that does not obey the
 * rules is not a path, and its parts stay free. Equal paths come one after the
 * other. */
void cp_path_find(CpPathSet *set);
/* The number of equal paths from first for one block. */
size_t cp_path_rows(const CpPathSet *set, size_t first);
/* Append these paths below each other at the origin. */
bool cp_path_draw(CpPathSet *set, size_t first, size_t count,
                  CpLayout *layout, CpSchemBox *area);
/* Keep the ports of the paths for the next search on the same sheet. */
void cp_path_keep_ports(CpPathSet *set);

#endif
