#ifndef COPPERLINE_MEASURE_WALL_H
#define COPPERLINE_MEASURE_WALL_H

#include "geom_math.h"
#include "measure_work.h"

/* The walls of the board, CpMeasure.walls: what a way along the surface goes around.
 *
 * The way crosses a slot that is narrower than the groove width. The width of a slot or a hole is
 * that of the narrowest strip that contains it. If this is not sufficient, for example for a slot
 * with the shape of an L or a notch in the edge, the way crosses it where the distance to the
 * opposite wall, at a right angle to one of the two walls, is smaller than the groove width. */

/* Read all walls. It uses CpMeasure.others and CpMeasure.counted[0]. Return false if the edge of
 * the board is not known: the answer is then incomplete. */
bool cp_wall_read(CpMeasure *m, int64_t groove);

/* Divide the walls into pieces that are not longer than this. Return false if there are too many
 * corners: nothing changes then. */
bool cp_wall_divide(CpMeasureWalls *walls, int64_t most);

/* The corners before and after a corner of the same loop. */
uint32_t cp_wall_before(const CpMeasureWalls *walls, uint32_t corner);
uint32_t cp_wall_after(const CpMeasureWalls *walls, uint32_t corner);
/* The next wall as a line. */
CpGeomSide cp_wall_side(const CpMeasureWalls *walls, uint32_t corner);
/* A short way can have a bend at this corner. */
bool cp_wall_turns(const CpMeasureWalls *walls, uint32_t corner);
/* The corner is one of a curve. */
bool cp_wall_is_round(const CpMeasureWalls *walls, uint32_t corner);
/* The way crosses this loop everywhere. */
bool cp_wall_is_open(const CpMeasureWalls *walls, const CpMeasureWallLoop *loop);
/* The width of the opening beside the corner, or INT64_MAX. */
int64_t cp_wall_opening(const CpMeasureWalls *walls, uint32_t corner);

/* The straight line is on the board. It can touch the walls. */
bool cp_wall_visible(CpMeasureWalls *walls, CpGeomSide way);

#endif
