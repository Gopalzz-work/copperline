#ifndef COPPERLINE_GEOM_MATH_H
#define COPPERLINE_GEOM_MATH_H

#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "geom.h"

/* Exact calculations for geom_*.c. The coordinates are smaller than 2^30, also
 * at the corners of a mesh. Thus a difference is smaller than 2^31, and the sum
 * of two products of differences fits in 63 bits.
 *
 * Products of double values must not become one operation with an addition: the
 * result would depend on the processor. GCC does not do it with -std=c11, and
 * MSVC does not do it with /fp:precise. */
#if defined(__clang__)
#pragma STDC FP_CONTRACT OFF
#endif

/* A straight line with a direction. */
typedef struct {
    CpBoardPoint from;
    CpBoardPoint to;
} CpGeomSide;

/* Positive when the point is left of the line, 0 when it is on the line. Left
 * is counterclockwise for x to the right and y up. */
int64_t cp_geom_side_of(CpGeomSide line, CpBoardPoint point);

/* The position of the point along the line: 0 at from, and the square of the
 * length at to. */
int64_t cp_geom_along(CpGeomSide line, CpBoardPoint point);

/* The square of the length. */
int64_t cp_geom_square(CpGeomSide line);
double cp_geom_span(CpGeomSide line);
bool cp_geom_is_point(CpGeomSide line);

/* The nearest integer. The value must fit. */
int64_t cp_geom_round(double value);

/* The point at a part of the line, from 0 to 1. */
CpBoardPoint cp_geom_at(CpGeomSide line, double part);
bool cp_geom_in_range(CpBoardPoint point);

/* The next corner or side of a triangle. */
int32_t cp_geom_after(int32_t index);
int32_t cp_geom_before(int32_t index);

enum {
    CP_GEOM_ROUND_MIN = 16,
    /* Sufficient for CP_GEOM_MAX_RADIUS_NM. */
    CP_GEOM_ROUND_MAX = 512
};

/* The number of sides for a full circle, so that no point of the circle is more
 * than CP_GEOM_ROUND_ERROR_NM from the sides: a power of 2. */
uint32_t cp_geom_round_sides(double radius);

/* An angle as cosine and sine. */
typedef struct {
    double cosine;
    double sine;
} CpGeomTurn;

/* One turn divided by sides. */
CpGeomTurn cp_geom_turn_step(uint32_t sides);

/* Check the points, the radius and the range. */
CpGeomStatus cp_geom_shape_check(const CpGeomShape *shape);
uint32_t cp_geom_side_count(const CpGeomShape *shape);
CpGeomSide cp_geom_shape_side(const CpGeomShape *shape, uint32_t index);
/* The point of the side that is nearest to the point. */
CpBoardPoint cp_geom_nearest(CpGeomSide side, CpBoardPoint point);
/* The sign of the area of a closed line of points, or 0. */
int cp_geom_direction(const CpBoardPoint *points, uint32_t count);

#endif
