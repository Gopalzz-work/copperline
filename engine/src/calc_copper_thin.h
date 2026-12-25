#ifndef COPPERLINE_CALC_COPPER_THIN_H
#define COPPERLINE_CALC_COPPER_THIN_H

#include "calc_copper_sheet.h"

/* Copper that is narrower than its squares: CP_SHEET_BEST shows it too wide and
 * CP_SHEET_WORST does not have it. A square is unresolved in two cases:
 *
 * 1. The drawn shapes show that narrow copper can go through it (cp_local_fit).
 * 2. It is full copper, but CP_SHEET_WORST has no path from it to the ground. Then only narrow
 *    copper joins it to the other copper.
 *
 * Without unresolved squares, CP_SHEET_WORST joins the same pieces of copper as the drawing, and
 * it does not join others. The solutions then only have a different place of the edges.
 *
 * With them, CP_SHEET_WORST can have an open place that is closed in the drawing. Each such place
 * changes the voltage over the others, so no upper limit for one of them alone is right. The
 * squares must be smaller, or the density is not known. */

/* Prepare the search for a drawing. False if the drawing has too many edges. */
bool cp_thin_prepare(CpSheetWork *work, const CpSheetProblem *problem);
/* Look at the new squares before a solution. This also finds the squares that more than one
 * shape together fill. */
void cp_thin_examine(CpSheetWork *work, const CpSheetProblem *problem);
/* Start the search in a solution. */
void cp_thin_start(CpSheetWork *work);
/* Find peak->unresolved of a layer, and the squares that must be smaller. These are also squares
 * that close a slit at the place with the highest density: they do not change the answer.
 * cp_join_compare and cp_peak_find come first, and work->best has the nodes of the layer. Call it
 * for each layer. */
void cp_thin_find(CpSheetWork *work, const CpSheetProblem *problem, uint32_t layer,
                  CpSheetPeak *peak);
/* Divide the largest of these squares. With any, they can also be smaller than the edge
 * tolerance. solved is the number of squares in the last solution. True if a square was
 * divided. */
bool cp_thin_divide(CpSheetWork *work, const CpSheetProblem *problem, uint32_t solved,
                    bool any, uint32_t max_cells);

#endif
