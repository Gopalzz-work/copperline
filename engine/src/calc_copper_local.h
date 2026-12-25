#ifndef COPPERLINE_CALC_COPPER_LOCAL_H
#define COPPERLINE_CALC_COPPER_LOCAL_H

#include "calc_copper_sheet.h"

/* The drawn copper around one square. The answer comes from the shapes and not from the
 * squares, so it is also right if the squares are larger than the gaps in the copper. */

/* Sort the edges of all shapes and contacts by their place. False if there are more than
 * CP_LOCAL_ENTRIES. */
bool cp_local_prepare(CpSheetWork *work, const CpSheetProblem *problem);
/* What the drawn copper is in and around a square. */
typedef enum {
    CP_LOCAL_PLAIN = 0,  /* No narrow copper has an edge in the square. */
    CP_LOCAL_NARROW = 1, /* Narrow copper can have an edge there. */
    CP_LOCAL_FULL = 2    /* All shapes together fill the square, also with the tolerance. */
} CpLocalFit;

/* Copper is narrow if it is not wider than 2.2 times the size of the square and 3.4 times the
 * edge tolerance. Wider copper has a path of full squares. The function draws all copper that
 * is not farther from the drawn edges in the square than this width. Narrow copper comes into
 * this area at one place and leaves it at another one, or it ends at a contact. If each piece
 * of copper meets the edge of the area at one place only, no narrow copper goes through it.
 * The copper is also narrow if the drawing is too fine, or if the real edges can close or open
 * a gap in the tolerance. A place between two edges only does not count, so the function can miss
 * a neck between two round edges. It chooses squares and proves nothing. */
CpLocalFit cp_local_fit(const CpSheetWork *work, const CpSheetProblem *problem, uint32_t cell,
                        uint32_t layer);

#endif
