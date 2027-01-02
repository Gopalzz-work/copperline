#ifndef COPPERLINE_MEASURE_BOX_H
#define COPPERLINE_MEASURE_BOX_H

#include <stdbool.h>
#include <stdint.h>
#include "board_index.h"
#include "geom_math.h"

/* Boxes and points for the searches of the measurements. */

/* The distance between two boxes is never larger than the one of their content. It is 0 for
 * boxes that touch. */
double cp_measure_box_gap(CpBoardBox one, CpBoardBox two);
bool cp_measure_boxes_touch(CpBoardBox one, CpBoardBox two);
/* At most this distance is between the two boxes in x and also in y. */
bool cp_measure_boxes_near(CpBoardBox one, CpBoardBox two, int64_t distance);
/* A point on the edge is in the box. */
bool cp_measure_box_has(CpBoardBox box, CpBoardPoint at);
/* A box with more space on each side. */
CpBoardBox cp_measure_larger_box(CpBoardBox box, int64_t more);
/* The smallest box with both boxes in it. */
CpBoardBox cp_measure_both_boxes(CpBoardBox one, CpBoardBox two);
CpBoardBox cp_measure_line_box(CpGeomSide line);
bool cp_measure_same_point(CpBoardPoint one, CpBoardPoint two);
/* The order of two places: the left one first, and then the upper one. Use it where two objects are equally good, because the order
 * of the objects in the file is no fact of the design. */
bool cp_measure_is_before(CpBoardPoint one, CpBoardPoint two);

#endif
