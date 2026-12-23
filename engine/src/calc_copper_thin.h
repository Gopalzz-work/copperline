#ifndef COPPERLINE_CALC_COPPER_THIN_H
#define COPPERLINE_CALC_COPPER_THIN_H

#include "calc_copper_sheet.h"

/* Copper that is narrower than its squares has flow in the best solution only. Another
 * path can carry the flow of the worst solution, so the power still has an upper limit.
 * But CP_SHEET_BEST shows this copper too wide, so its real density can be much higher
 * than in both solutions. Its squares must be smaller, or the density is not known. */

/* Start a solution. */
void cp_thin_start(CpSheetWork *work);
/* Find peak->thin of a layer, and work->thin for its squares. cp_peak_find comes first,
 * and work->best has the nodes of the layer. Call it for each layer. */
void cp_thin_find(CpSheetWork *work, const CpSheetProblem *problem, uint32_t layer,
                  CpSheetPeak *peak);
/* Divide the squares of narrow copper: all that are important, or only those with a high
 * field. solved is the number of squares in the
 * last solution. True if a square was divided. */
bool cp_thin_divide(CpSheetWork *work, const CpSheetProblem *problem, uint32_t solved,
                    bool any, uint32_t max_cells);

#endif
