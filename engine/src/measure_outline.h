#ifndef COPPERLINE_MEASURE_OUTLINE_H
#define COPPERLINE_MEASURE_OUTLINE_H

#include <stdbool.h>
#include <stdint.h>
#include "board_index.h"
#include "geom_board.h"

/* The edge of the board: all shapes on the layer Edge.Cuts, also those of parts and
 * those around a cutout. The edge is the middle of each line, as in KiCad. */

enum {
    CP_MEASURE_EDGES = 8192,
    CP_MEASURE_EDGE_POINTS = 131072
};

/* Line i of the list is the record shape[i] of the index. The ends of two lines can be up to 0.01 mm
 * from each other. The lines from drawn on close these gaps, so each loop is exactly closed. Line i of
 * them has the record of the line owner[i]. complete is false if not
 * all lines fit. closed is true if the lines form closed loops and nothing else. area
 * is then the area of the board without its cutouts, in square nanometres. Without
 * closed loops it is the area of the box. */
typedef struct {
    CpGeomShapes list;
    CpGeomShape lines[CP_MEASURE_EDGES];
    CpBoardPoint points[CP_MEASURE_EDGE_POINTS];
    CpBoardBox boxes[CP_MEASURE_EDGES];
    uint32_t shape[CP_MEASURE_EDGES];
    uint32_t owner[CP_MEASURE_EDGES];
    uint32_t drawn;
    uint32_t next[CP_MEASURE_EDGES]; /* The loop of each line. */
    double areas[CP_MEASURE_EDGES];  /* Two times the area of each loop. */
    bool complete;
    bool closed;
    bool around; /* See cp_measure_outline_is_around. */
    CpBoardBox box;
    int64_t area;
} CpMeasureOutline;

void cp_measure_outline_read(CpMeasureOutline *outline, const CpBoardIndex *index);
/* The edge is the same, but its records in the index can have other numbers. Return
 * false if the outline must be read again. */
bool cp_measure_outline_follow(CpMeasureOutline *outline, const CpBoardIndex *index);

/* The box of the outline has at least half of the pads. Otherwise the board has only the lines of a cutout
 * or of a slot, and its edge is not drawn. */
bool cp_measure_outline_is_around(const CpMeasureOutline *outline, const CpBoardIndex *index);

/* The shortest line from a shape to the edge. edge is the record of the line in the
 * index. Return false if the board has no edge. */
bool cp_measure_outline_distance(const CpMeasureOutline *outline, const CpGeomShape *shape,
                                 CpGeomGap *gap, uint32_t *edge);

/* The point is on the board and not in a cutout. Only for a closed outline, and not for a
 * point on its line. */
bool cp_measure_outline_has(const CpMeasureOutline *outline, CpBoardPoint point);

#endif
