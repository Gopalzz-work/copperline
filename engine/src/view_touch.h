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

enum {
    CP_VIEW_SOLID_CORNERS = 16
};

/* All points that are not farther than radius from a point (count 1), a line
 * (count 2) or the area of a polygon (count 3 or more). The polygon has no
 * corner that points to its inside. */
typedef struct {
    CpViewSpot corners[CP_VIEW_SOLID_CORNERS];
    uint32_t count;
    double radius;
} CpViewSolid;

bool cp_view_solids_touch(const CpViewSolid *a, const CpViewSolid *b);

/* The hole of a pad or via on a layer. On a layer with a back drill it is the
 * larger hole, but not for a tertiary drill, because KiCad does not use its size.
 * Return false when the pad has none. */
bool cp_view_solid_hole(const CpBoardIndex *index, CpBoardRef ref, CpBoardLayer layer,
                        CpViewSolid *solid);

/* The radius of a round corner or the length of a cut corner. As in KiCad, it
 * is at most half of the short side. */
int32_t cp_view_corner(const CpBoardCopper *copper, double ratio);

/* The corners of a trapezoid around its middle, before the rotation. */
void cp_view_trapezoid(const CpBoardCopper *copper, CpBoardPoint corners[4]);

/* The copper of a pad or via. A special shape gives its box. */
CpViewSolid cp_view_solid_copper(const CpBoardIndex *index, CpBoardRef ref,
                                 const CpBoardCopper *copper);

/* True when a track or an arc touches a form with 1 or 2 points. */
bool cp_view_track_touches(const CpBoardSegment *track, const CpViewSolid *solid);

#endif
