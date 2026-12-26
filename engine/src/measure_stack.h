#ifndef COPPERLINE_MEASURE_STACK_H
#define COPPERLINE_MEASURE_STACK_H

#include <stdbool.h>
#include <stdint.h>
#include "board_index.h"
#include "geom.h"

/* The build of a board: its copper layers and the material between them, from
 * the stackup in the board file. */

enum {
    CP_MEASURE_CORES = 64
};

/* One sheet of insulation. above is the copper layer above it. thickness is in
 * nanometres. permittivity is relative to a vacuum, or 0 if it is not in the
 * file. */
typedef struct {
    int32_t thickness;
    double permittivity;
    uint32_t above;
} CpMeasureSheet;

/* top is the distance from the top of the first copper layer to the top of each
 * copper layer. stated is false if the file has no complete stackup: the build is
 * then the one that KiCad uses for a new board of this thickness, and hash is 0.
 * hash is otherwise the hash of the text of the stackup, and never 0. The mask is
 * that of the top and of the bottom. refused is true if the file has a stackup, but not with all
 * copper layers and thicknesses. */
typedef struct {
    bool stated;
    bool refused;
    uint64_t hash;
    uint32_t copper_count;
    int64_t top[CP_GEOM_MAX_LAYERS];
    int32_t copper[CP_GEOM_MAX_LAYERS];
    CpMeasureSheet sheets[CP_MEASURE_CORES];
    uint32_t sheet_count;
    CpMeasureSheet mask[2];
} CpMeasureStack;

void cp_measure_stack_read(CpMeasureStack *stack, const CpBoardIndex *index);

/* The insulation between two different copper layers, with the copper layers
 * between them. */
int64_t cp_measure_stack_between(const CpMeasureStack *stack, uint32_t one, uint32_t two);
/* The middle of a copper layer, for the length of a via. */
int64_t cp_measure_stack_middle(const CpMeasureStack *stack, uint32_t layer);

#endif
