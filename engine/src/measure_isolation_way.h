#ifndef COPPERLINE_MEASURE_ISOLATION_WAY_H
#define COPPERLINE_MEASURE_ISOLATION_WAY_H

#include "measure_isolation.h"
#include "measure_wall.h"

/* The shortest way along the surface between the copper of the two sides. It goes straight from
 * corner to corner of CpMeasure.walls. */

/* refs, layers and ends are for the copper of each side. */
typedef struct {
    bool found;
    double length;
    CpBoardRef refs[2];
    CpBoardLayer layers[2];
    CpBoardPoint ends[2];
    uint32_t corners[2]; /* For the search. */
    bool across;     /* It goes over a wall from one face of the board to the other one. */
    CpBoardBox box;
    bool bends;
    bool round;      /* It goes around a curve. */
    int64_t opening; /* The width of the narrowest slot with a bend, or INT64_MAX. */
} CpIsoWay;

/* least is not larger than the length of any way that was compared. divided is true after
 * cp_wall_divide: only then has a way over more than one wall a small error. over is true if a
 * search looked for a way over a wall. thickness is the way from
 * one face to the other, or 0 for two sides on the same face. layers has the layer of each side
 * as a bit. */
typedef struct {
    CpIsoWay way;
    double least;
    double thickness;
    uint32_t layers[2];
    bool divided;
    bool over;
} CpIsoSurface;
/* Search a way that is shorter than surface->way. Read the walls before. Return false if the
 * copper does not fit. */
bool cp_iso_search_way(CpMeasure *m, CpIsoSurface *surface);

/* ---- The parts of the search --------------------------------------------------------- */

/* boxes are around all copper of each side. */
typedef struct {
    CpIsoSurface *surface;
    CpBoardBox boxes[2];
} CpIsoSurfaceSearch;

double cp_iso_box_way(CpBoardBox box, CpBoardPoint at);
/* A way of this length in the plane is longer than the best one, also if it goes straight over
 * the wall. */
bool cp_iso_is_long(const CpIsoSurfaceSearch *search, double plane);
bool cp_iso_can_turn(const CpMeasureWalls *walls, uint32_t corner);

/* One end of a way: a shape in CpMeasure.counted, or the last corner before the middle of the
 * way. */
typedef struct {
    CpBoardPoint at;
    uint32_t shape;
    uint32_t corner;
} CpIsoSurfaceEnd;
/* Use this way if it is shorter. */
void cp_iso_keep_way(CpMeasure *m, const CpIsoSurfaceSearch *search, double length,
                     const CpIsoSurfaceEnd ends[2]);

/* The ways over the walls, from the ways of both sides to the corners. */
void cp_iso_search_over(CpMeasure *m, const CpIsoSurfaceSearch *search);

#endif
