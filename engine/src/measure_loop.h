#ifndef COPPERLINE_MEASURE_LOOP_H
#define COPPERLINE_MEASURE_LOOP_H

#include <stdbool.h>
#include <stdint.h>

/* The magnetic field of a small current loop on a board, for measure_loop*.c. All lengths are
 * in mm and all inductances are in nH.
 *
 * At a high frequency the current is only on the surfaces of the copper, and it takes the ways
 * with the smallest energy of the magnetic field. So the energy of each other current that
 * closes the loop is not smaller, and it gives an upper bound of the inductance. The
 * calculations use straight pieces of current. A flat piece has the field of a round wire
 * with a quarter of its width as radius. A copper plane is a mirror for the field. */

typedef struct {
    double x;
    double y;
    double z; /* Above the mirror, or the depth in the board without a mirror. */
} CpLoopPoint;

/* A straight piece of current. radius is that of a round wire with the same field. strip is
 * the inductance for each mm of a flat piece above a plane, or 0 for a via. */
typedef struct {
    CpLoopPoint from;
    CpLoopPoint to;
    double radius;
    double strip;
} CpLoopWire;

/* The energy of a list of pieces with one current, as the inductance. mirror is true for a
 * plane at z = 0. rows gets the part of each piece, also of its field in the others. */
double cp_loop_energy(const CpLoopWire *wires, uint32_t count, bool mirror, double *rows);

/* The inductance for each mm of a long flat trace above a plane. */
typedef struct {
    double width;
    double thickness;
    double height; /* From the plane to the copper. */
} CpLoopStrip;
double cp_loop_strip(const CpLoopStrip *strip);

/* How much an opening in the plane adds for each mm of a line above it. The opening goes from
 * left to right, measured from the place below the line, and is as long as the line. */
typedef struct {
    double left;
    double right;
    double height;
} CpLoopSlot;
double cp_loop_slot(const CpLoopSlot *slot);
/* The same for a plane that has copper only from left to right. */
double cp_loop_neck(const CpLoopSlot *neck);

/* A lower bound for each mm of a trace that has all of the current. Other copper is not nearer
 * than the walls on the left and on the right, measured from the edges of the trace, and not
 * nearer than reach from its middle. below and above are the distances to planes, or 0
 * without a plane. */
typedef struct {
    double width;
    double thickness;
    double below;
    double above;
    double left;
    double right;
    double reach;
} CpLoopSpace;
double cp_loop_least(const CpLoopSpace *space);

/* ---- The loop on the board ---------------------------------------------------------------- */

enum {
    CP_LOOP_PIECES = 128,
    CP_LOOP_PLACES = 160,
    CP_LOOP_WIRES = 3 * CP_LOOP_PIECES,
    CP_LOOP_WAYS = 5,
    CP_LOOP_OPENINGS = 32,
    CP_LOOP_TRIANGLES = 1024,
    CP_LOOP_SEEN = 2048, /* A power of two, above CP_LOOP_TRIANGLES. */
    CP_LOOP_REACH_MM = 3 /* The largest distance to each side of a way. */
};

/* The two nets of the loop, and the parts that close it. */
typedef enum {
    CP_LOOP_SUPPLY = 0,
    CP_LOOP_GROUND = 1,
    CP_LOOP_PARTS = 2
} CpLoopSide;

/* A straight piece of current on the board, in mm from the middle of the capacitor. A flat
 * piece has a width, and both layers are its own. A via has a radius and goes from one layer
 * to the other. more is what the openings of the mirrors add: see CpLoopWay. */
typedef struct {
    double from[2];
    double to[2];
    double width;
    double radius;
    uint32_t first;
    uint32_t last;
    double more[2];
} CpLoopPiece;

/* A place on a way, with its direction and the free copper to each side. step is the length
 * of the way that it stands for. all is true if all of the current must go through the line
 * across the way at this place, because no other copper connects its two sides. */
typedef struct {
    double at[2];
    double along[2];
    double left;
    double right;
    double step;
    uint32_t layer;
    bool all;
} CpLoopPlace;

/* The current between two pads of one net, or in the two parts. mirrors has the layers for the
 * two values CpLoopPiece.more, or CP_BOARD_NONE. copper is the piece of each mirror below the
 * way, or 0 if there is only an opening. */
typedef struct {
    bool found;
    CpLoopSide side;
    CpLoopPiece pieces[CP_LOOP_PIECES];
    uint32_t count;
    CpLoopPlace places[CP_LOOP_PLACES];
    uint32_t place_count;
    uint32_t mirrors[2];
    int32_t copper[2];
} CpLoopWay;

/* The triangles of one opening of a mirror. seen has the number + 1 of each of them. */
typedef struct {
    int32_t queue[CP_LOOP_TRIANGLES];
    int32_t seen[CP_LOOP_SEEN];
    uint32_t count;
} CpLoopFlood;

#endif
