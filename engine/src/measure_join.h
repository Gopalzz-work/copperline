#ifndef COPPERLINE_MEASURE_JOIN_H
#define COPPERLINE_MEASURE_JOIN_H

#include <stdbool.h>
#include <stdint.h>
#include "board_index.h"

/* Which copper of a net touches which other copper. */

enum {
    CP_MEASURE_NODES = 131072,
    CP_MEASURE_JOIN_SLOTS = 65536
};

typedef enum {
    CP_MEASURE_LOOSE_TRACK = 0,
    CP_MEASURE_LOOSE_VIA = 1,
    CP_MEASURE_LOOSE_AREA = 2,
    CP_MEASURE_LOOSE_SHAPE = 3,
    CP_MEASURE_LOOSE_KINDS = 4
} CpMeasureLoose;

/* The result for one net. examined is the number of its tracks, vias, copper shapes and zone
 * areas. loose has those of each kind that connect to no pad. routed is true if all pads
 * connect. It is valid as long as text is the hash of the net in the history. */
typedef struct {
    uint64_t name;
    uint64_t text;
    uint32_t examined;
    uint32_t loose[CP_MEASURE_LOOSE_KINDS];
    bool routed;
} CpMeasureJoined;

/* One object, or one filled polygon of a zone. polygon is CP_BOARD_NONE for the others.
 * layers has one bit for each copper layer. */
typedef struct {
    CpBoardRef ref;
    uint32_t polygon;
    uint32_t layers;
    CpBoardBox box;
} CpMeasureNode;

/* The nodes of the last net. The pieces of its copper follow as nodes without an object, if
 * the net has zones. group is another node of the same connected copper, or the node itself.
 * area is the piece of a polygon, or CP_BOARD_NONE. */
typedef struct {
    uint32_t count;
    uint32_t used; /* With the pieces. */
    CpMeasureNode nodes[CP_MEASURE_NODES];
    uint32_t group[CP_MEASURE_NODES];
    uint32_t area[CP_MEASURE_NODES];
    bool pad[CP_MEASURE_NODES]; /* The group of this node has a pad. */
    CpMeasureJoined slots[CP_MEASURE_JOIN_SLOTS];
} CpMeasureJoin;

#endif
