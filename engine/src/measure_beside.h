#ifndef COPPERLINE_MEASURE_BESIDE_H
#define COPPERLINE_MEASURE_BESIDE_H

#include "measure_stretch.h"

/* Where the traces of two lines run parallel beside each other: for a pair of nets, and for
 * two sense lines.
 *
 * Two pieces are beside each other where they are on one layer, are parallel, and have no
 * other parallel piece of the two lines between them. Two arcs are parallel if they have
 * the same middle. Parts that follow each other with the same distance are one group. A
 * group that is shorter than its distance does not count: at each corner, a short end of one
 * trace is opposite to a part of the other trace that is far away. */

enum {
    CP_MEASURE_BESIDE_PIECES = 4096,
    CP_MEASURE_BESIDE_SPANS = 8192,
    CP_MEASURE_BESIDE_FACES = 512
};

/* What the end of a straight run touches, as bits. */
enum {
    CP_MEASURE_PORT_PAD = 1,
    CP_MEASURE_PORT_VIA = 2
};

/* A part where two pieces are beside each other. Number 0 is on line 0, and number 1 on
 * line 1. gap is from copper to copper at both ends. Between them, it differs by up to error
 * from a straight line. */
typedef struct {
    uint32_t pieces[2];
    double at[2][2];
    double gap[2];
    double error;
    double distance; /* The larger one of the middle lines. */
    bool starts; /* From two pads or two vias to the first bend. */
    bool counts;
    uint32_t group;
} CpMeasureSpan;

/* A piece opposite to the current one. */
typedef struct {
    uint32_t piece;
    CpMeasureFace face;
} CpMeasureNeighbour;

typedef struct {
    CpMeasureStretch pieces[CP_MEASURE_BESIDE_PIECES];
    uint32_t next[CP_MEASURE_BESIDE_PIECES][2]; /* The piece straight ahead, or CP_BOARD_NONE. */
    uint8_t ports[CP_MEASURE_BESIDE_PIECES][2];
    double open[CP_MEASURE_BESIDE_PIECES];   /* The length without the other line beside it. */
    double middle[CP_MEASURE_BESIDE_PIECES]; /* The middle of the longest part of it. */
    uint32_t piece_count;
    CpMeasureSpan spans[CP_MEASURE_BESIDE_SPANS];
    uint32_t span_count;
    CpMeasureNeighbour near[CP_MEASURE_BESIDE_FACES];
    uint32_t near_count;
    double cuts[2 * CP_MEASURE_BESIDE_FACES + 2];
    uint32_t cut_count;
    double totals[CP_MEASURE_BESIDE_SPANS]; /* Of each group. */
    double widest[CP_MEASURE_BESIDE_SPANS];
    bool full;
} CpMeasureBeside;

/* Start without pieces, add the pieces of both lines, and find the spans. If there is no
 * memory, full is true. With starts, the parts from two pads or two vias to the first bend
 * do not count, unless there are no others. */
void cp_measure_beside_clear(CpMeasureBeside *beside);
void cp_measure_beside_add(CpMeasureBeside *beside, const CpMeasureStretch *piece);
void cp_measure_beside_find(CpMeasureBeside *beside, bool starts);
/* Only the parts count where the gap is at most this number of times the wider width. */
void cp_measure_beside_limit(CpMeasureBeside *beside, int32_t times);
/* Calculate open and middle for each piece. The result is the sum of one line. */
double cp_measure_beside_open(CpMeasureBeside *beside, uint32_t line);

#endif
