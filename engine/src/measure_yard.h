#ifndef COPPERLINE_MEASURE_YARD_H
#define COPPERLINE_MEASURE_YARD_H

#include "measure_work.h"

/* The outlines of the parts on each side of the board: the closed lines of the courtyard,
 * or without one the pads and all shapes. The shapes are in CpMeasure.counted[0].
 *
 * As in KiCad, each outline is 5 um smaller than its line, so that two parts that only
 * touch do not overlap. */

typedef enum {
    CP_YARD_EMPTY = 0,   /* The part has nothing on this side. */
    CP_YARD_FOUND = 1,
    CP_YARD_PADS = 2,    /* Found, but the part has only pads. */
    CP_YARD_UNKNOWN = 3, /* No courtyard, no shapes and no pads, or an open courtyard. */
    CP_YARD_FULL = 4
} CpYardState;

void cp_yard_clear(CpMeasure *m);
/* Add the outlines of a part on one side to CpMeasure.yards. Only CP_YARD_FOUND and
 * CP_YARD_PADS add. */
typedef struct {
    uint32_t part;
    bool bottom;
} CpYardSide;
CpYardState cp_yard_read(CpMeasure *m, CpYardSide side);
/* The part has a courtyard on one of the two sides. Without one, cp_yard_read uses its pads and shapes. */
bool cp_yard_is_drawn(const CpMeasure *m, uint32_t part);
/* Join the lines in CpMeasure.others to closed lines at the end of CpMeasure.counted[0], with the
 * same points as KiCad: where two lines do not meet exactly, the end of the line before the gap
 * stays, and the line after it starts there. A line with filled is an arc of three points. With
 * ends, a line with more than two points keeps both of its ends, as a curve in KiCad. */
CpYardState cp_yard_join(CpMeasure *m, bool ends);
/* Add the outline of a zone or a rule area with its holes. The arcs are lines with an error of
 * CP_GEOM_ROUND_ERROR_NM. */
CpYardState cp_yard_zone(CpMeasure *m, uint32_t zone);
/* The outline of a pad or via on one side, not in CpMeasure.yards. Drop it before the next
 * one. Return false without copper there. */
bool cp_yard_copper(CpMeasure *m, CpBoardRef ref, bool bottom, CpMeasureYard *yard);
void cp_yard_drop(CpMeasure *m, const CpMeasureYard *yard);
/* The box around two boxes. */
CpBoardBox cp_yard_both_boxes(CpBoardBox one, CpBoardBox two);
/* Move the outlines of a part. */
void cp_yard_move(CpMeasure *m, CpMeasureYard *yard, CpBoardPoint by);
/* The two have a common area. at is a point there. A part that is completely in a hole of the
 * other one does not overlap. */
bool cp_yard_overlap(const CpMeasure *m, const CpMeasureYard *one, const CpMeasureYard *two,
                     CpBoardPoint *at);

#endif
