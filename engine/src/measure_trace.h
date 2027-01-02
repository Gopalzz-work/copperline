#ifndef COPPERLINE_MEASURE_TRACE_H
#define COPPERLINE_MEASURE_TRACE_H

#include <stdbool.h>
#include <stdint.h>
#include "board_index.h"
#include "geom.h"

/* The traces of an obligation, and the planes that are their reference. */

enum {
    CP_MEASURE_NET_LIST = 256,
    CP_MEASURE_TRACES = 64, /* An obligation has at most this number of objects. */
    CP_MEASURE_HOPS = 2048,
    CP_MEASURE_OPENS = 8192,
    CP_MEASURE_NEAR = 2, /* One plane layer above and one below can be equally near. */
    CP_MEASURE_HOP_POINTS = 32768
};

/* Each net is one time in the list. */
typedef struct {
    uint32_t count;
    uint32_t nets[CP_MEASURE_NET_LIST];
} CpMeasureNetList;

/* One net of the obligation. pair has the nets of its pair in the order of their numbers, or
 * two times CP_BOARD_NONE: see CpMeasureCover. */
typedef struct {
    uint32_t net;
    uint32_t pair[2];
} CpMeasureTrace;

typedef struct {
    uint32_t count;
    CpMeasureTrace list[CP_MEASURE_TRACES];
} CpMeasureTraces;

/* The reference plane layers of each copper layer. planes and near have one bit for each
 * layer. unsure has the layers with planes on both sides, if the board file has no stackup. */
typedef struct {
    uint32_t planes;
    uint32_t near[CP_GEOM_MAX_LAYERS];
    uint32_t unsure;
} CpMeasureReference;

/* The area of a plane that is the reference at one point. net is CP_BOARD_NONE without one. */
typedef struct {
    uint32_t net;
    uint32_t layer;
    uint32_t piece;
} CpMeasureSpot;

/* A straight part of the trace beside a layer change on one layer, from the via or from the part before
 * it. The part of the via itself has the same two points, and before is CP_BOARD_NONE. spots has the
 * first area of the plane above and below this part, and reached its distance from the start of the
 * part. tied is set if two areas start there. The trace goes on behind a part with last, and other
 * copper of the net touches a part with leaks. */
typedef struct {
    CpBoardPoint from;
    CpBoardPoint to;
    uint32_t before;
    uint32_t layer;
    bool last;
    bool leaks;
    bool tied[CP_MEASURE_NEAR];
    double reached[CP_MEASURE_NEAR];
    CpMeasureSpot spots[CP_MEASURE_NEAR];
} CpMeasureHopPoint;

/* A via or a plated pad of a trace that connects more layers. layers has the copper layers on
 * which other copper of the net touches it. spots has the reference on each of them, or no net
 * if unclear is set: the tracks there then have different ones, or no point of the trace has one
 * although the trace goes on. first_point and end_point give its parts in CpMeasureHops. */
typedef struct {
    CpBoardRef ref;
    uint32_t trace; /* The number of the net in CpMeasureTraces. */
    CpBoardPoint at;
    CpBoardBox box;
    uint32_t layers;
    uint32_t first_point;
    uint32_t end_point;
    CpMeasureSpot spots[CP_GEOM_MAX_LAYERS][CP_MEASURE_NEAR];
    bool unclear;
    bool changes; /* The reference is another plane. */
    bool missing; /* No ground via connects the two planes. */
    int64_t distance; /* To the farthest of the ground vias that it needs, or -1. */
    int64_t error;
    CpBoardRef ground;
    CpMeasureSpot from; /* The two areas of the worst connection. */
    CpMeasureSpot to;
} CpMeasureHop;

typedef struct {
    uint32_t count;
    CpMeasureHop list[CP_MEASURE_HOPS + 1]; /* The last place is only for the search. */
    uint32_t point_count;
    bool full;
    CpMeasureHopPoint points[CP_MEASURE_HOP_POINTS];
} CpMeasureHops;

/* A straight part of the middle line of a track without a plane beneath it. from and to have
 * the distances begin and end from the start of the track. plane is the layer without copper, or
 * CP_BOARD_NONE if no other layer is a plane layer. group is another part of the same place,
 * or the part itself. */
typedef struct {
    uint32_t track;
    uint32_t trace;
    uint32_t plane;
    uint32_t group;
    CpBoardPoint from;
    CpBoardPoint to;
    double begin;
    double end;
} CpMeasureOpen;

typedef struct {
    uint32_t count;
    CpMeasureOpen list[CP_MEASURE_OPENS];
    CpMeasureOpen next[CP_MEASURE_OPENS];
    double length[CP_MEASURE_OPENS]; /* Of each group. */
    CpGeomOpening found[CP_MEASURE_OPENS];
    bool every; /* The clearance holes and the thermal reliefs count too: see CpMeasureCover.every. */
} CpMeasureOpens;

#endif
