#ifndef COPPERLINE_VIEW_RING_H
#define COPPERLINE_VIEW_RING_H

#include <stdint.h>
#include "board_index.h"

enum {
    CP_VIEW_MARK_WORDS = 131072
};

/* Marks for the places where a net has a track, or a pad or via that keeps its
 * copper. A place is a square of the board on one layer. The number of a mark
 * comes from a hash, so there can be marks too many, but none is missing. */
typedef struct {
    uint64_t bits[CP_VIEW_MARK_WORDS];
} CpViewMarks;

/* Make the marks for a board. Add the number of marks to steps. */
void cp_view_marks_make(CpViewMarks *marks, const CpBoardIndex *index, uint64_t *steps);

/* The copper that a pad or via has on one layer, or NULL. KiCad can remove the
 * copper from a layer where no track, via or other pad of the net touches it.
 * Without a mark around it there is none. With a mark, this compares it with
 * the objects of the net. steps grows with the work for that. */
const CpBoardCopper *cp_view_ring(const CpBoardIndex *index, const CpViewMarks *marks,
                                  CpBoardRef ref, CpBoardLayer layer, uint64_t *steps);

#endif
