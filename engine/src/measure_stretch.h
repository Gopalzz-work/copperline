#ifndef COPPERLINE_MEASURE_STRETCH_H
#define COPPERLINE_MEASURE_STRETCH_H

#include <stdbool.h>
#include <stdint.h>
#include "board_index.h"
#include "geom.h"

/* The middle line of one track or arc. A position on it is a length in nanometres from its
 * start, so straight tracks and arcs have the same functions. */

typedef struct {
    double x;
    double y;
} CpMeasurePosition;

/* An arc always has the direction of growing angles, from x to y. A very flat arc is a
 * straight line. ends are the points at 0 and at length. */
typedef struct {
    CpBoardRef ref;
    uint32_t line; /* The number of its line: 0 or 1. */
    CpBoardLayer layer;
    int32_t width;
    bool arc;
    CpBoardPoint ends[2];
    CpMeasurePosition base;  /* The start, or the middle of the circle. */
    CpMeasurePosition along; /* The direction of a straight track. */
    double radius;
    double from; /* The angle of the start of an arc. */
    double length;
} CpMeasureStretch;

CpMeasureStretch cp_measure_stretch(const CpBoardIndex *index, CpBoardRef track);
CpMeasurePosition cp_measure_stretch_at(const CpMeasureStretch *piece, double position);
CpBoardPoint cp_measure_position_point(CpMeasurePosition position);
double cp_measure_position_distance(CpMeasurePosition one, CpMeasurePosition two);
/* The place on the piece that is the nearest one to a point. */
double cp_measure_stretch_nearest(const CpMeasureStretch *piece, CpMeasurePosition point);
/* Keep only the part between two positions. They can also be outside the piece: it then gets
 * longer. */
void cp_measure_stretch_cut(CpMeasureStretch *piece, const double part[2]);
/* The copper of the piece as a line of points with a radius. points has place for
 * CP_MEASURE_STRETCH_POINTS. An arc differs by up to CP_GEOM_ROUND_ERROR_NM. */
enum {
    CP_MEASURE_STRETCH_POINTS = 256
};
CpGeomShape cp_measure_stretch_shape(const CpMeasureStretch *piece, CpBoardPoint *points);

/* The direction of two straight pieces is the same, or opposite, to 1 degree. */
bool cp_measure_stretch_parallel(const CpMeasureStretch *piece, const CpMeasureStretch *other);

/* The part of a piece that has another one opposite to it, at a right angle, with the same
 * direction to 1 degree. at is on the piece, and other is on the other one. side is the
 * distance of the middle lines at both ends. Its sign gives the side. Between the ends it
 * differs from a straight line by at most error. */
typedef struct {
    double at[2];
    double other[2];
    double side[2];
    double error;
} CpMeasureFace;
bool cp_measure_stretch_face(const CpMeasureStretch *piece, const CpMeasureStretch *other,
                           CpMeasureFace *face);

#endif
