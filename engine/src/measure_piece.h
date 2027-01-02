#ifndef COPPERLINE_MEASURE_PIECE_H
#define COPPERLINE_MEASURE_PIECE_H

#include <stdbool.h>
#include <stdint.h>
#include "measure_work.h"

/* Count pieces of copper in an area. The shapes are in CpMeasure.counted[0].
 *
 * A piece is all copper that is connected: shapes on one layer that touch, also through a net tie, and all
 * layers of a via or of a pad with a plated hole. Only the shapes in the list can connect others,
 * so two layers that a via connects outside the area are two pieces. */

/* Add the shapes of an object on one copper layer to a list, as cp_measure_shapes. A plated hole
 * has copper at its wall on each layer from end to end. Without a ring on this layer, the shape is
 * that of the hole. */
bool cp_piece_shapes(CpMeasure *m, CpBoardRef ref, CpBoardLayer layer, CpGeomShapes *list);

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
