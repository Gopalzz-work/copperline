#ifndef COPPERLINE_MEASURE_ROUTE_H
#define COPPERLINE_MEASURE_ROUTE_H

#include <stdbool.h>
#include <stdint.h>
#include "board_types.h"
#include "geom_board.h"

/* The line of a trace, for the length that KiCad gives for its rule "length".
 *
 * KiCad 10.0.9 joins the tracks and arcs of a trace to one line of points. An arc has
 * points in this line, and it keeps its exact length. The ends of the line are then cut
 * at the edges of vias and pads. These functions do the same steps with the same
 * rounding, so that the length is the same. */

enum {
    CP_MEASURE_ROUTE_POINTS = 131072, /* A line starts in the middle and grows to both sides. */
    CP_MEASURE_ROUTE_ARCS = 32768,
    CP_MEASURE_ROUTE_ENDS = 131072,
    /* No arc, and the largest distance between an arc and its points. */
    CP_MEASURE_ROUTE_STRAIGHT = -1,
    CP_MEASURE_ROUTE_ERROR = 1000
};

/* A point of the line. first is an arc with this point. A point at the end of one arc and
 * the start of the next one has both. */
typedef struct {
    CpBoardPoint at;
    int32_t first;
    int32_t second;
} CpMeasureRoutePoint;

/* An arc of the line. The angle is in degrees and has a sign: it is positive for x to y. The
 * width has only an effect on the number of points. */
typedef struct {
    CpBoardPoint start;
    CpBoardPoint end;
    CpBoardPoint center;
    double radius;
    double angle;
    double from; /* The angle of the start. */
    int32_t width;
} CpMeasureRouteArc;

typedef struct {
    CpMeasureRoutePoint points[CP_MEASURE_ROUTE_POINTS];
    uint32_t first;
    uint32_t count;
} CpMeasureRouteLine;

/* An end of a track, in the order of its position. */
typedef struct {
    CpBoardPoint at;
    uint32_t track; /* The number in the net. */
    CpBoardLayer layer;
} CpMeasureRouteEnd;

/* The work space. lines[now] is the line, and the other one is for the next step. */
typedef struct {
    CpMeasureRouteLine lines[2];
    uint32_t now;
    CpMeasureRouteArc arcs[CP_MEASURE_ROUTE_ARCS];
    uint32_t arc_count;
    CpMeasureRouteEnd ends[CP_MEASURE_ROUTE_ENDS];
    uint32_t end_count;
    uint32_t used[CP_MEASURE_ROUTE_ENDS]; /* The number of the line of each track, or 0. */
    bool mixed; /* Not all tracks have the direction of the line. */
    bool wrong; /* KiCad has a wrong length for an arc: see cp_measure_route_cut. */
    bool full;  /* The line is not complete. */
} CpMeasureRoute;

/* One track or arc of a trace. mid is equal to start for a straight track. */
typedef struct {
    CpBoardPoint start;
    CpBoardPoint mid;
    CpBoardPoint end;
    int32_t width;
    bool arc;
} CpMeasureRouteTrack;

/* Start a line with one track. turned starts it at the end of the track. */
void cp_measure_route_start(CpMeasureRoute *route, const CpMeasureRouteTrack *track, bool turned);
/* Join a track to the start or to the end of the line. One of its ends is there. */
void cp_measure_route_join(CpMeasureRoute *route, const CpMeasureRouteTrack *track, bool at_start);

/* The first or the last point. */
CpBoardPoint cp_measure_route_end(const CpMeasureRoute *route, bool at_start);
const CpMeasureRouteLine *cp_measure_route_line(const CpMeasureRoute *route);
/* The arc that has the points i - 1 and i, or CP_MEASURE_ROUTE_STRAIGHT. */
int32_t cp_measure_route_arc(const CpMeasureRouteLine *line, uint32_t i);

/* Replace all points before the point keep with center and crossing, or all points
 * behind it. KiCad calculates the rest of a cut arc again from three points. The rounding of
 * these points can turn a flat arc to the other side: its length is then that of almost a full
 * circle, and wrong is true. */
typedef struct {
    CpBoardPoint center;
    CpBoardPoint crossing;
    uint32_t keep;
    bool at_start;
} CpMeasureRouteCut;
void cp_measure_route_cut(CpMeasureRoute *route, const CpMeasureRouteCut *cut);

/* The length of the line, in nanometres. arc_count is the number of its arcs. */
int64_t cp_measure_route_length(const CpMeasureRoute *route, uint32_t *arc_count);

/* Add the line of points that KiCad makes from an arc, or from a full circle with the same start
 * and end. error is the largest distance between the arc and its points. Return false without
 * memory. */
bool cp_measure_route_round(const CpMeasureRouteTrack *track, int32_t error, CpGeomShapes *list);
/* The point of an arc at a part of its angle, from 0 to 1. */
CpBoardPoint cp_measure_route_arc_at(const CpMeasureRouteArc *arc, double part);
/* The angle of a point along the arc, from 0 for its start to 1 for its end. */
double cp_measure_route_arc_part(const CpMeasureRouteArc *arc, CpBoardPoint point);

#endif
