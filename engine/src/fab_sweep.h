#ifndef COPPERLINE_FAB_SWEEP_H
#define COPPERLINE_FAB_SWEEP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "fab_pieces.h"
#include "gerber_grid.h"

/* The exact comparison of two unions of pieces: the copper of a pad in a file, and the
 * shape that the board gives. A line goes over all edges. Between two events (the end of
 * an edge or a crossing) the edges have one order, so each place is in the image, in the
 * shape, in both or in none. The two are the same when each place that is in only one of
 * them is near the edge of the shape. No place is between the tested ones, so a hole, a
 * slit or a notch cannot hide. A strip that is narrower than the tolerance is near the edge at
 * each of its places, so the comparison also looks at the connected pieces and the holes. */

enum {
    CP_FAB_SWEEP_EDGES = 131072,
    CP_FAB_SWEEP_ACTIVE = 4096
};

/* A position in nm. */
typedef struct {
    double x;
    double y;
} CpFabLocal;

typedef enum {
    CP_FAB_SET_IMAGE = 0,
    CP_FAB_SET_BOARD,
    /* The parts that a negative margin removes from the shape of the board. */
    CP_FAB_SET_CUT,
    CP_FAB_SETS
} CpFabSet;

typedef struct {
    /* a is the end with the lower y. */
    CpFabLocal a;
    CpFabLocal b;
    uint32_t piece;
    /* The height of the edge divided by its length. */
    float slope;
    int8_t way;
    uint8_t set;
} CpFabSweepEdge;

/* One edge at the line, between two events. */
typedef struct {
    uint32_t edge;
    double low;
    double high;
} CpFabCrossed;

typedef struct {
    CpFabLocal a;
    CpFabLocal b;
} CpFabSide;

typedef struct {
    CpGerberGrid *grid;
    CpFabSweepEdge edges[CP_FAB_SWEEP_EDGES];
    size_t count;
    uint32_t order[CP_FAB_SWEEP_EDGES];
    /* The number of turns around the place for each piece. */
    int32_t turns[CP_FAB_SWEEP_EDGES];
    uint32_t pieces;
    CpFabCrossed active[CP_FAB_SWEEP_ACTIVE];
    size_t active_count;
    /* The edge of the shape, and the last part of it for each edge. */
    CpFabSide sides[CP_FAB_SWEEP_EDGES];
    /* 1 where the shape starts, and -1 where it ends. */
    int8_t side_ways[CP_FAB_SWEEP_EDGES];
    size_t side_count;
    uint32_t last_side[CP_FAB_SWEEP_EDGES];
    /* The direction of the line, and the middle of the coordinates. */
    CpFabLocal way;
    CpFabLocal middle;
    /* The differences that count. */
    unsigned kinds;
    /* There was no place, or a piece crosses itself. The result is then not known. */
    bool failed;
    /* An edge has the direction of the line. Use another direction. */
    bool flat;
    /* The outline that is added now. */
    CpFabSet set;
    double radius;
    CpFabLocal first;
    CpFabLocal first_way;
    CpFabLocal last;
    CpFabLocal last_way;
    bool filled;
    bool started;
    CpFabPieces pieces_of;
} CpFabSweep;

/* What the comparison found. */
typedef enum {
    CP_FAB_SWEEP_SAME = 0,
    CP_FAB_SWEEP_OTHER,
    CP_FAB_SWEEP_UNKNOWN,
    /* Do it again with the next direction. */
    CP_FAB_SWEEP_FLAT
} CpFabSwept;

enum { CP_FAB_SWEEP_WAYS = 4 };

/* Start a comparison. way selects one of the directions. */
void cp_fab_sweep_start(CpFabSweep *sweep, CpGerberGrid *grid, CpFabLocal middle, int way);
/* A filled contour, or a line with this radius: start it, add each side in order, and end
 * it. A contour with a radius is both of them. */
void cp_fab_sweep_outline(CpFabSweep *sweep, CpFabSet set, bool filled, double radius);
void cp_fab_sweep_side(CpFabSweep *sweep, CpFabLocal a, CpFabLocal b);
void cp_fab_sweep_end(CpFabSweep *sweep);
/* A circle, or a ring when inner is more than 0. */
void cp_fab_sweep_ring(CpFabSweep *sweep, CpFabSet set, CpFabLocal middle, double outer,
                       double inner);
/* Which differences count: copper outside the shape, a place of the shape without copper,
 * and other connected pieces or holes. CP_FAB_SWEEP_ALL is all of them. */
enum {
    CP_FAB_SWEEP_EXTRA = 1,
    CP_FAB_SWEEP_MISSING = 2,
    CP_FAB_SWEEP_PIECES = 4,
    CP_FAB_SWEEP_ALL = 7,
    /* A piece or a hole that is not larger than this needs no partner. */
    CP_FAB_SWEEP_SMALL_NM = 6000
};
/* Compare the image with the shape of the board, after the shape became smaller by cut. */
CpFabSwept cp_fab_sweep_compare(CpFabSweep *sweep, unsigned kinds, double cut, double step);

#endif
