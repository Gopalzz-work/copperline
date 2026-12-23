#ifndef COPPERLINE_SCHEM_LAYOUT_PATH_H
#define COPPERLINE_SCHEM_LAYOUT_PATH_H

#include "schem_layout_bank.h"

/* A signal path is one connected drawing of a channel. The signal goes from the
 * left to the right: a port, a bank such as a filter, a unit such as an
 * amplifier with its feedback, and the port of the output. A straight wire joins
 * two stages. Its name stays on the wire if other parts use the net. */
enum {
    CP_PATH_MAX_STAGES = 8,
    /* Equal paths are below each other, at most this number in one block. */
    CP_PATH_MAX_ROWS = 4
};

/* The pins of a unit are first and count in the pin list. */
typedef struct {
    size_t component;
    unsigned unit;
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

/* space is the length of the wire before each stage. lead is the length of the
 * distance from the first part of the end stage to the ports at the left and at
 * the right end. box is the area relative to the first stage. Equal paths have
 * equal lengths and heights. id is the owner of the ports of this path. */
typedef struct {
    int id;
    CpPathStage stages[CP_PATH_MAX_STAGES];
    size_t count;
    int64_t space[CP_PATH_MAX_STAGES];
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
    CpBankSet *bank;
    CpBankRange ranges[CP_CIRCUIT_MAX_COMPONENTS];
    size_t range_count;
    CpPathUnit units[CP_LAYOUT_MAX_ITEMS];
    size_t unit_count;
    CpPathPin pins[CP_SCHEM_MAX_SYMBOL_PINS];
    size_t pin_count;
    /* For each local net: true if an output pin on the sheet gives it. */
    bool driven[CP_SCHEM_MAX_LOCAL_NETS];
    /* The result. A range or a unit of a path is used. */
    bool range_used[CP_CIRCUIT_MAX_COMPONENTS];
    CpPath paths[CP_LAYOUT_MAX_ITEMS];
    size_t path_count;
    /* For each local net: 0, or the identifier of the path that has its port,
     * from 1. A port of an earlier search has CP_SCHEM_NONE. */
    int ports[CP_SCHEM_MAX_LOCAL_NETS];
    /* Each path is drawn here first and compared with the drawing rules. */
    CpLayout trial;
} CpPathSet;

/* Give design, sheet and rails first. This finds the nets with an output. */
void cp_path_start(CpPathSet *set);
/* Add one unit. A unit without space in the lists stays free. */
void cp_path_add_unit(CpPathSet *set, size_t component, unsigned unit);
/* A part from an output of a unit back to an input of the same unit does not
 * start a bank. Use this after cp_bank_join and before cp_bank_columns. */
void cp_path_mark_feedback(const CpPathSet *set, CpBankSet *bank);
/* Find the paths of the ranges and units. A drawing that does not obey the
 * rules is not a path, and its parts stay free. Equal paths come one after the
 * other. */
void cp_path_find(CpPathSet *set);
/* The number of equal paths from first for one block. */
size_t cp_path_rows(const CpPathSet *set, size_t first);
/* Append these paths below each other at the origin. */
bool cp_path_draw(const CpPathSet *set, size_t first, size_t count,
                  CpLayout *layout, CpSchemBox *area);
/* Keep the ports of the paths for the next search on the same sheet. */
void cp_path_keep_ports(CpPathSet *set);

#endif
