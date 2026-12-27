#ifndef COPPERLINE_ROUTER_TRIAL_BOARD_H
#define COPPERLINE_ROUTER_TRIAL_BOARD_H

/* Boards for the comparison of two routers (#69). A board is made from its
 * numbers only, so each computer gets the same board.
 *
 * The parts are in a grid with cells of 8 mm: an IC with 8 pads, a chip part
 * with 2 pads, a transistor with 3 pads or a connector with 2 holes. Most nets
 * connect parts that are near each other, as on a real board. Between the rows
 * are locked tracks of nets that are not for the router. A board with four
 * layers has a ground zone on the second layer. */
#include "../src/dsn_job.h"

enum {
    TRIAL_PARTS = 400,
    TRIAL_PADS = 3600,
    TRIAL_NETS = 2000,
    TRIAL_LOCKED = 64
};

typedef struct {
    uint32_t seed;
    uint32_t parts;
    uint32_t layers;
} TrialBoard;

typedef struct {
    CpDsnJob job;
    CpBoardPoint points[4 + 4 + 5 * TRIAL_PADS];
    CpDsnNet nets[TRIAL_NETS];
    CpDsnComponent components[TRIAL_PARTS + 2 * TRIAL_LOCKED];
    CpDsnPad pads[TRIAL_PADS];
    CpDsnKeepout holes[TRIAL_PADS];
    CpDsnCopper copper[TRIAL_PADS];
    CpDsnWire wires[TRIAL_LOCKED];
    CpDsnViaType via;
    CpDsnContour outline;
    CpDsnPlane ground;
} TrialJob;

/* False when the board needs more memory than TrialJob has. */
bool trial_board_make(const TrialBoard *board, TrialJob *out);

#endif
