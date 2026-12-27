#ifndef COPPERLINE_VIEW_COVER_H
#define COPPERLINE_VIEW_COVER_H

#include <stdint.h>
#include "board_index.h"
#include "view_frame.h"

/* The part of an area that the filled copper of a zone covers on one layer, in
 * thousandths and rounded down. Thus 1000 means the complete area. Copper that
 * covers less than one thousandth gives 0, and no copper gives -1. work grows
 * by the number of points. */
int32_t cp_view_cover(const CpBoardIndex *index, const CpBoardZone *zone, CpBoardLayer layer,
                      const CpViewArea *area, uint64_t *work);

#endif
