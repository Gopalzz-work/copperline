#ifndef COPPERLINE_MEASURE_BESIDE_H
#define COPPERLINE_MEASURE_BESIDE_H

#include "measure_stretch.h"

/* Where the traces of two lines run parallel beside each other: for a pair of nets, and for
 * two sense lines.
 *
 * Two pieces are beside each other where they are on one layer, are parallel, and have no
 * other piece of the two lines between them, parallel or not. A piece is between them where its
 * middle line is outside of the copper of both. Two arcs are parallel if they have almost the same
 * middle. Parts that follow each other with the same distance, or that are at the same place of a
 * piece, are one group. A group that is shorter than its distance does not count: at each corner,
 * a short end of one trace is opposite to a part of the other trace that is far away. */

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
    bool turned; /* KiCad does not take the two pieces as parallel. */
    bool counts;
    uint32_t group;
    double shared; /* The length that is also in another span of the group. */
} CpMeasureSpan;

/* A part of a piece that is near the other line, but without a gap: see cp_measure_lines_apart. low
 * and high are the smallest and the largest gap that was measured at some points. The first run of a
 * group also has the values of the complete group. */
typedef struct {
    uint32_t piece;
    double at[2];
    double low;
    double high;
    bool closed[2]; /* A parallel part or another run goes on at this end. */
    bool leaves;    /* One end is not closed: the lines go away from each other, or to their pads. */
    uint32_t group;
    double length;
} CpMeasureApart;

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
    uint32_t slopes[CP_MEASURE_BESIDE_PIECES]; /* The opposite pieces that are not parallel. */
    uint32_t slope_count;
    double cuts[2 * CP_MEASURE_BESIDE_FACES + 2];
    uint32_t cut_count;
    double blocks[CP_MEASURE_BESIDE_FACES][2]; /* Parts with another piece between, in order. */
    uint32_t block_count;
    double totals[CP_MEASURE_BESIDE_SPANS]; /* Of each group. */
    double widest[CP_MEASURE_BESIDE_SPANS];
    CpMeasureApart runs[CP_MEASURE_BESIDE_PIECES];
    uint32_t run_count;
    bool full;
} CpMeasureBeside;

/* Start without pieces, add the pieces of both lines, and find the spans. If there is no
 * memory, full is true. With starts, for a pair, the parts from two pads or two vias to the
 * first bend only count if cp_measure_beside_only_starts is true for their nets. The search then
 * also finds the spans that KiCad does not take as parallel: their length counts as open. */
void cp_measure_beside_clear(CpMeasureBeside *beside);
void cp_measure_beside_add(CpMeasureBeside *beside, const CpMeasureStretch *piece);
void cp_measure_beside_find(CpMeasureBeside *beside, bool starts);
/* For the net nets[0] of line 0 and the net nets[1] of line 1: the parts from two pads or two
 * vias to the first bend are the only parts of these two nets, so they count. With parts in
 * series, a line has more nets. Two nets are a section of the pair if one of them has its
 * longest parallel part beside the other one. If they are no section, the result is false. */
bool cp_measure_beside_only_starts(const CpMeasureBeside *beside, const uint32_t nets[2]);
/* Only the parts count where the gap is at most this number of times the wider width. */
void cp_measure_beside_limit(CpMeasureBeside *beside, int32_t times);
/* Calculate open and middle for each piece. The result is the sum of one line. */
double cp_measure_beside_open(CpMeasureBeside *beside, uint32_t line);

#endif
