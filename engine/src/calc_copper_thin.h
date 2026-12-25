#ifndef COPPERLINE_CALC_COPPER_THIN_H
#define COPPERLINE_CALC_COPPER_THIN_H

#include "calc_copper_sheet.h"

/* Copper that is narrower than its squares: CP_SHEET_BEST shows it too wide and
 * CP_SHEET_WORST does not have it, so its density can be higher than in both solutions.
 * The search has two steps, and none of them uses the direction of the flow:
 *
 * 1. The drawn shapes tell in which squares narrow copper can be (cp_local_fit).
 * 2. Such squares that meet are one group. The current in the group is caused by the
 *    potentials of the wide copper, the pads and the holes around it. A window has a side w.
 *    The mean density in it is the voltage along the current divided by the resistivity and
 *    by the length of the way in the window. The voltage is not more than the difference of
 *    the potentials around the group. The way through copper in the middle of the window has
 *    a length of w / 2 or more. This gives an upper limit for each shape of the copper.
 *
 * If this limit is above the highest density of the two solutions, the squares must be
 * smaller, or the density is not known.
 *
 * The search also finds a square that closes a slit at the place with the highest density. Such
 * a square gets smaller ones too, but it does not change the answer. */

/* Prepare the search for a drawing. */
void cp_thin_prepare(CpSheetWork *work, const CpSheetProblem *problem);
/* Look at the new squares before a solution. This also finds the squares that more than one
 * shape together fill. */
void cp_thin_examine(CpSheetWork *work, const CpSheetProblem *problem);
/* Start the search in a solution. */
void cp_thin_start(CpSheetWork *work);
/* Find peak->thin of a layer, and work->thin for its squares. cp_join_compare and cp_peak_find
 * come first, and work->best has the nodes of the layer. Call it for each layer. */
void cp_thin_find(CpSheetWork *work, const CpSheetProblem *problem, uint32_t layer,
                  CpSheetPeak *peak);
/* Divide the squares that can hide a density above the highest one, or, without any, only
 * those with much more. solved is the number of squares in the last solution. True if a
 * square was divided. */
bool cp_thin_divide(CpSheetWork *work, const CpSheetProblem *problem, uint32_t solved,
                    bool any, uint32_t max_cells);

#endif
