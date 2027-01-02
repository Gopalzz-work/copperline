#ifndef COPPERLINE_MEASURE_SENSE_H
#define COPPERLINE_MEASURE_SENSE_H

#include "measure_stretch.h"

/* The way of a sense line from a pin back to the pad of the sense resistor. */

enum {
    CP_MEASURE_SENSE_NODES = 8192,
    CP_MEASURE_SENSE_PADS = 64,
    CP_MEASURE_SENSE_POINTS = 8192
};

/* The two ends of a way, as bits. */
enum {
    CP_MEASURE_SENSE_FROM = 1,
    CP_MEASURE_SENSE_TO = 2
};

/* A piece of copper of the net outside these pads: a part of a track, a via, another pad, one
 * area of a zone or a shape. touches has the ends that it touches: for a track, one value for
 * its start and one for its end. The other fields belong to the search: the way comes from the node
 * back, leaves it at leave, and enters this node at enter. part has the same two places along the
 * other track and along this one. */
typedef struct {
    CpBoardRef ref;
    uint32_t layers; /* One bit for each copper layer. */
    CpBoardBox box;
    CpMeasureStretch stretch;
    double rim[2]; /* Along the track: where its middle line comes to the edge of the pads. */
    /* The distance from this place to the pad, if the track ends before it. For other copper,
     * the distance from its middle: number 0 to the first pads, and number 1 to the last ones. */
    double away[2];
    uint32_t area; /* The number of the filled area of a zone on its layer. */
    unsigned touches[2];
    double cost;
    CpMeasurePosition leave;
    CpMeasurePosition enter;
    double part[2];
    uint32_t back;
    uint32_t looked; /* The nodes before this one were compared. */
    bool reached;
    bool done;
} CpMeasureSenseNode;

typedef struct {
    CpMeasureSenseNode nodes[CP_MEASURE_SENSE_NODES];
    uint32_t node_count;
    uint32_t pads[CP_MEASURE_SENSE_PADS]; /* At the ends of the way. */
    unsigned ends[CP_MEASURE_SENSE_PADS];
    uint32_t pad_count;
    bool direct;  /* A track or a pad goes from one end to the other without other copper. */
    bool traces;  /* Leave out the filled copper: a way through it has no clear length. */
    bool full;
    uint32_t other; /* A pad that also connects to the line, or CP_BOARD_NONE. */
    /* The points of two lines, from the resistor to the pin. */
    CpMeasurePosition points[2][CP_MEASURE_SENSE_POINTS];
    uint32_t point_count[2];
    /* Where the middle line of a trace does not end in the middle of the next object, the way
     * has a step across the copper. The steps are not a part of the length. Along the middle
     * lines, the way would be longer by up to two times their sum: this is the value here. */
    double steps[2];
} CpMeasureSense;

#endif
