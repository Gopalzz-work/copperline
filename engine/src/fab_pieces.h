#ifndef COPPERLINE_FAB_PIECES_H
#define COPPERLINE_FAB_PIECES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The connected pieces and the holes of two shapes, seen by a line that moves over them.
 * A strip or a slit that is narrower than the tolerance is near the edge at each of its
 * places. So a comparison of places does not find it, but the pieces or the holes are not
 * the same. */

enum {
    CP_FAB_PIECE_RUNS = 4097,
    CP_FAB_PIECE_NODES = 65536,
    CP_FAB_PIECE_PAIRS = 65536
};

/* One of the two shapes. */
typedef enum {
    CP_FAB_FORM_IMAGE = 0,
    CP_FAB_FORM_BOARD,
    CP_FAB_FORMS
} CpFabForm;

/* The part of the line between two edges, at the start and at the end of a step. */
typedef struct {
    double left[2];
    double right[2];
    uint32_t node;
    bool inside;
} CpFabRun;

typedef struct {
    CpFabRun runs[CP_FAB_PIECE_RUNS];
    size_t count;
} CpFabLineRow;

/* A piece or a hole, or a part of one that is not joined yet. */
typedef struct {
    double low[2];
    double high[2];
    uint32_t parent;
    /* The piece of the other shape at the same place. */
    uint32_t partner;
    CpFabForm form;
} CpFabNode;

typedef struct {
    CpFabNode nodes[CP_FAB_PIECE_NODES];
    uint32_t count;
    /* Two pieces of the two shapes that have a place in common. */
    uint32_t pairs[CP_FAB_PIECE_PAIRS][2];
    size_t pair_count;
    /* The last step and this step for each shape. */
    CpFabLineRow rows[CP_FAB_FORMS][2];
    int now;
    /* The end of the last step. */
    double at;
    /* There was no place for all pieces. */
    bool full;
} CpFabPieces;

void cp_fab_pieces_start(CpFabPieces *pieces);
/* The next step starts here. Do this before its parts. */
void cp_fab_pieces_begin(CpFabPieces *pieces, double low);
/* Add the next part of the line. A thin part comes from the rounding, so it is a part of its
 * neighbours. The first part starts at -INFINITY and the last one ends at INFINITY. */
void cp_fab_pieces_run(CpFabPieces *pieces, CpFabForm form, const CpFabRun *run, bool thin);
/* The line moved from low to high, and all parts of it are there. */
void cp_fab_pieces_step(CpFabPieces *pieces, double low, double high);
/* After the last step: each piece and each hole of a shape has one partner in the other
 * shape. This is not necessary for one that is not larger than this size. */
bool cp_fab_pieces_same(CpFabPieces *pieces, double size);

#endif
