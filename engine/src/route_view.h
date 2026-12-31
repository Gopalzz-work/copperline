#ifndef COPPERLINE_ROUTE_VIEW_H
#define COPPERLINE_ROUTE_VIEW_H

#include <stdbool.h>
#include <stdint.h>
#include "board_index.h"
#include "route.h"
#include "status.h"

/* The index of a board without some of its tracks and vias, as if they were deleted in the file. All
 * other records keep their numbers. The router uses this to look for ways that its own tracks close.
 *
 * index has its own arrays for the tracks, vias and nets, and those of the first index for all
 * others. items is empty, so the view cannot follow a change of the board. tracks and vias have the
 * number that each record has in the first index. */
typedef struct {
    CpBoardIndex index;
    uint32_t *tracks;
    uint32_t *vias;
} CpRouteView;

/* no_tracks and no_vias have one entry for each record: true leaves it out. The memory must be
 * aligned for a uint64_t. False with limit_exceeded when it is too small. */
bool cp_route_view_make(const CpBoardIndex *index, const bool *no_tracks, const bool *no_vias,
                        const CpRouteMemory *memory, CpRouteView *view, CpError *error);

/* The object of the first index. */
CpBoardRef cp_route_view_source(const CpRouteView *view, CpBoardRef ref);

#endif
