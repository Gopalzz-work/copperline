#ifndef COPPERLINE_VIEW_TOUCH_H
#define COPPERLINE_VIEW_TOUCH_H

#include <stdbool.h>
#include <stdint.h>
#include "board_index.h"

/* Forms of copper and holes, to find out if two of them touch. */

typedef struct {
    double x;
    double y;
} CpViewSpot;

/* All points that are not farther than radius from a point (count 1), a line
 * (count 2) or the area of a polygon with 4 corners (count 4). */
typedef struct {
    CpViewSpot corners[4];
    uint32_t count;
    double radius;
} CpViewSolid;

bool cp_view_solids_touch(const CpViewSolid *a, const CpViewSolid *b);

/* The hole of a pad or via. Return false when it has none. */
bool cp_view_solid_hole(const CpBoardIndex *index, CpBoardRef ref, CpViewSolid *solid);

/* The copper of a pad or via. A trapezoid and a custom outline give their
 * box, and cut corners are not cut here. */
CpViewSolid cp_view_solid_copper(const CpBoardIndex *index, CpBoardRef ref,
                                 const CpBoardCopper *copper);

/* True when a track or an arc touches a form with 1 or 2 points. */
bool cp_view_track_touches(const CpBoardSegment *track, const CpViewSolid *solid);

#endif
