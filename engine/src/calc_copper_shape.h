#ifndef COPPERLINE_CALC_COPPER_SHAPE_H
#define COPPERLINE_CALC_COPPER_SHAPE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "board_types.h"
#include "calc_copper_tree.h"

/* The copper as a drawing: polygons, tracks and discs that can overlap. */

enum {
    CP_COPPER_MAX_LAYERS = 32,
    CP_COPPER_BOARD_LAYER = 32, /* The area of the board itself. */
    CP_COPPER_MAX_SHAPES = 65536,
    CP_COPPER_MAX_POINTS = 262144,
    CP_COPPER_MAX_EXTENT_NM = 1 << 30,
    CP_SHAPE_BANDS = 1024,
    CP_SHAPE_BAND_ENTRIES = 2 * CP_COPPER_MAX_POINTS,
    CP_SHAPE_WALK = 4 * (CP_TREE_MAX_LEVEL + 1)
};

typedef enum {
    CP_COPPER_POLYGON = 0,
    CP_COPPER_TRACK = 1, /* A line with round ends. */
    CP_COPPER_DISC = 2
} CpCopperForm;

/* The points of a polygon are one closed line. A hole is connected to the edge
 * by a line that occurs two times, as in the filled zones of KiCad. */
typedef struct {
    CpCopperForm form;
    uint8_t layer;      /* 0 is the top copper layer. */
    CpBoardPoint start; /* Of a track, or the middle of a disc. */
    CpBoardPoint end;   /* Of a track. */
    int32_t width;      /* Of a track, or the diameter of a disc. */
    uint32_t first_point; /* Of a polygon. */
    uint32_t point_count;
} CpCopperShape;

typedef struct {
    const CpCopperShape *shapes;
    uint32_t shape_count;
    const CpBoardPoint *points;
    uint32_t point_count;
} CpCopperDrawing;

typedef enum {
    CP_SHAPE_OUTSIDE = 0,
    CP_SHAPE_CUT = 1,
    CP_SHAPE_INSIDE = 2
} CpShapeFit;

/* Finds the leaves that a box or a line crosses, one after the other. */
typedef struct {
    int64_t min_x;
    int64_t min_y;
    int64_t max_x;
    int64_t max_y;
    CpBoardPoint start; /* Of the line. */
    CpBoardPoint end;
    bool line;
    int32_t margin; /* Around each cell. */
    uint32_t used;
    uint32_t waiting[CP_SHAPE_WALK];
} CpShapeWalk;

typedef struct {
    bool edge[CP_COPPER_MAX_POINTS]; /* The line from a point to the next one is
                                        an edge of the copper. */
    uint32_t order[CP_COPPER_MAX_POINTS];
    uint32_t band_start[CP_SHAPE_BANDS + 1];
    uint32_t band_edge[CP_SHAPE_BAND_ENTRIES];
    uint32_t band_count;
    int64_t band_low;
    int64_t band_height;
} CpShapeWork;

/* Check the drawing and remove the lines that connect holes. */
bool cp_shape_prepare(CpShapeWork *work, const CpCopperDrawing *drawing);
/* The box around a shape. An empty box for a shape without an area. */
CpBoardBox cp_shape_box(const CpCopperDrawing *drawing, const CpCopperShape *shape);
/* Compare the leaves from the cell with this number on with all shapes. edge_nm
 * is the largest distance between the real and the drawn edge of the copper. */
void cp_shape_classify(CpShapeWork *work, const CpCopperDrawing *drawing,
                       CpTree *tree, uint32_t first, int32_t edge_nm);
/* Compare one leaf with one shape, for a shape with few points. */
CpShapeFit cp_shape_fit(const CpCopperDrawing *drawing, const CpCopperShape *shape,
                        const CpTree *tree, uint32_t cell, int32_t edge_nm);

/* True if the distance between two shapes is not more than the gap. */
bool cp_shape_meets(const CpCopperDrawing *drawing, const CpCopperShape *a,
                    const CpCopperShape *b, double gap_nm);

void cp_shape_walk_box(CpShapeWalk *walk, CpBoardBox box, int32_t margin);
/* The next leaf, or CP_TREE_NONE at the end. */
uint32_t cp_shape_walk_next(CpShapeWalk *walk, const CpTree *tree);

#endif
