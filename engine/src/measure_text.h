#ifndef COPPERLINE_MEASURE_TEXT_H
#define COPPERLINE_MEASURE_TEXT_H

#include <stdbool.h>
#include "board_index.h"

/* Copper without an outline in the index: texts, tables, images and similar objects. */

/* The object has copper of its own. A point is only a mark, and a generated object is a set of
 * tracks that have their own records. */
bool cp_measure_has_copper(const CpBoardIndex *index, const CpBoardOther *other);
/* The letters are in this box, for each angle and each side of the text. */
CpBoardBox cp_measure_text_box(const CpBoardIndex *index, const CpBoardLabel *label);
/* Make the box larger, so that it contains the copper of this kind that belongs to a text, a
 * footprint or another object. For an object without a known place, it is the complete board. */
void cp_measure_text_area(const CpBoardIndex *index, CpBoardRef ref, CpBoardBox *box);

#endif
