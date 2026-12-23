#ifndef COPPERLINE_MEASURE_FLOW_H
#define COPPERLINE_MEASURE_FLOW_H

#include <stdbool.h>
#include <stdint.h>
#include "board_types.h"
#include "calc_copper.h"

/* The memory for the calculation of a current in the copper of one net: about 130 MB. Keep it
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
};

#endif
