#ifndef COPPERLINE_CALC_COPPER_JOIN_H
#define COPPERLINE_CALC_COPPER_JOIN_H

#include "calc_copper_sheet.h"

/* What the pads and holes of a drawing touch, and the false joins of the network
 * CP_SHEET_BEST. It joins all contacts and all copper whose squares meet, also if they
 * do not touch in the drawing. The flow then takes the first false join, and the
 * other squares of the same gap seem to have no error. */

/* True if a hole touches no copper in its layers, or, for heat, not the board. */
bool cp_join_has_bare_hole(const CpSheetWork *work, const CpSheetProblem *problem);
/* Find work->apart for a layer. slots has the nodes of CP_SHEET_WORST, whose network
 * is in work->net. Call it for each layer in order. For heat, the board fills each gap,
 * so work->apart stays 0. */
void cp_join_compare(CpSheetWork *work, const CpSheetProblem *problem, uint32_t layer,
                     const uint32_t *slots);
/* Divide the squares of false joins if their two sides have a different potential in
 * CP_SHEET_WORST. If that network has no solution, divide only those of contacts. */
void cp_join_divide(CpSheetWork *work, const CpSheetProblem *problem, bool bounded,
                    uint32_t max_cells);

#endif
