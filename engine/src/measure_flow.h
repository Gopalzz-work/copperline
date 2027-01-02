#ifndef COPPERLINE_MEASURE_FLOW_H
#define COPPERLINE_MEASURE_FLOW_H

#include <stdbool.h>
#include <stdint.h>
#include "board_types.h"
#include "calc_copper.h"
#include "measure_current.h"

/* The drop between two pads of one net. */
typedef struct {
    double drop; /* In volts. */
    uint32_t net;
    CpBoardRef pads[2];
    CpMeasureNeck neck;
    uint32_t chain; /* The first pair that connects to this one. */
    bool certain;   /* The current goes through all pairs of the chain, one after the other. */
} CpMeasureDrop;

/* All nets of the path. */
typedef struct {
    CpMeasureDrop pairs[CP_MEASURE_CURRENT_NETS];
    uint32_t count;
} CpMeasureDrops;

/* The memory for the calculation of a current in the copper of one net: about 150 MB. Keep it
 * in the static storage that the commands share, and give its address in CpMeasure.flow. The
 * other rules do not need it. */
struct CpMeasureFlow {
    CpSheetWork sheets;
    CpCopperShape shapes[CP_COPPER_MAX_SHAPES];
    CpBoardPoint points[CP_COPPER_MAX_POINTS];
    CpCopperContact contacts[CP_SHEET_MAX_CONTACTS];
    uint32_t shape_count;
    uint32_t point_count;
    uint32_t contact_count;
    bool full; /* The copper does not fit. */
    CpCopperSheet layers[CP_COPPER_MAX_LAYERS];
    CpCopperAnswer answer;
    CpMeasureDrops path;
};

#endif
