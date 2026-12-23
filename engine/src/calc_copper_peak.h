#ifndef COPPERLINE_CALC_COPPER_PEAK_H
#define COPPERLINE_CALC_COPPER_PEAK_H

#include "calc_copper_sheet.h"

/* The highest flow density in a layer. The density in a window is its mean,
 * weighted by the flow:
 *
 *     integral of density^2 / integral of density
 *
 * With the area as the weight, a short and narrow neck would disappear in the
 * wide copper at its ends. At a sharp inner corner, both means have a limit that
 * depends on the size of the window. The window moves in steps of a quarter of its
 * side, and its middle is at copper. */

/* Start a layer. */
void cp_peak_start(CpSheetWork *work, uint32_t layer);
/* Add a part of a leaf. density is for each metre of width. */
void cp_peak_add(CpSheetWork *work, uint32_t leaf, CpSheetKind kind, double density,
                 double area);
/* Find the highest density of the layer, and the places to look at again. */
void cp_peak_find(CpSheetWork *work, uint32_t layer, CpSheetPeak *peak);
/* Divide the squares of narrow copper that has a high density in CP_SHEET_BEST and no
 * flow in CP_SHEET_WORST. */
void cp_peak_divide_thin(CpSheetWork *work, const CpSheetProblem *problem, uint32_t max_cells);
/* Do the same, and divide the squares near these places in all layers. Their size
 * becomes at most a 1/8 of the window, or at most a quarter of the distance from the window. */
void cp_peak_divide(CpSheetWork *work, const CpSheetProblem *problem, uint32_t max_cells);

#endif
