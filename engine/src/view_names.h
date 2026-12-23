#ifndef COPPERLINE_VIEW_NAMES_H
#define COPPERLINE_VIEW_NAMES_H

#include "board_index.h"
#include "view_board.h"

/* Add the names of parts, pins and nets to a picture, then the rulers and the
 * legend. The subject of the picture gets its names first. */
void cp_view_names_draw(CpView *view, const CpBoardIndex *index);

/* The distance between two marks of the ruler in nanometres. */
int64_t cp_view_ruler_step(const CpViewFrame *frame);

#endif
