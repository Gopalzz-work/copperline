#ifndef COPPERLINE_MEASURE_PIECE_H
#define COPPERLINE_MEASURE_PIECE_H

#include <stdbool.h>
#include <stdint.h>
#include "measure_work.h"

/* Count pieces of copper in an area. The shapes are in CpMeasure.counted[0].
 *
 * A piece is all copper of one net on one layer that touches in the area. A via belongs to the
 * pieces that it touches, but it does not join pieces of different layers. A via without one is
 * a piece itself, one time for all its layers. */

void cp_piece_clear(CpMeasure *m);
/* Add the copper of an object on one layer. Only the shapes that touch the area count, or all
 * for NULL. */
bool cp_piece_add(CpMeasure *m, CpBoardRef ref, CpBoardLayer layer, const CpGeomShape *area);
/* Find the pieces. Return false if there are too many shapes to compare them. */
bool cp_piece_join(CpMeasure *m);
/* Step through the first shape of each piece. Start with 0 and add 1 after each step. */
bool cp_piece_next(const CpMeasure *m, uint32_t *shape);
/* The shape belongs to the piece with this first shape. */
bool cp_piece_has(const CpMeasure *m, uint32_t piece, uint32_t shape);

#endif
