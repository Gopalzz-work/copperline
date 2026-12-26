#ifndef COPPERLINE_MEASURE_PASSAGE_H
#define COPPERLINE_MEASURE_PASSAGE_H

#include <stdbool.h>
#include <stdint.h>
#include "board_types.h"
#include "geom.h"

/* All ways of a current between the pads of one net.
 *
 * cp_geom_neck gives the widest way between two ends. A net can have hundreds of pads, and a
 * check also needs the other ways and the vias on them. So the copper becomes a graph here.
 * The nodes are the triangles of all layers, the vias, and the ends. The passages between them
 * have the same widths as in cp_geom_neck: the length of a side between two triangles, the
 * circle in the copper around a via, and the contact of a pad. The hole of a via has no width
 * here: CP_OBL_CURRENT_VIA_COUNT and CP_OBL_CURRENT_DENSITY examine it.
 *
 * The passages are in CpMeasure.steps, the widest one first. A search in geom.h uses the same
 * array, so do not call one between the functions below. key is the width of a passage, root
 * and left are its two nodes, and right and side are free for a search. With thick, the order is
 * that of the cross-sections: the width times the thickness of the layer. All words such as
 * widest and narrowest then speak of the cross-section. */

enum {
    CP_MEASURE_PASS_NODES = 524288,
    CP_MEASURE_ENDS = 4096,
    CP_MEASURE_DOORS = 65536,
    CP_MEASURE_JOINS = 8192
};

/* A position directly outside a pad where a way can start: see cp_geom_board_exits. */
typedef struct {
    CpBoardPoint at;
    uint32_t node;
    bool middle;     /* In the middle of the pad and not outside. */
    int32_t contact; /* The width of the contact, or 0 for no limit. */
    double width;
} CpMeasureDoor;

/* One end of the ways: a pad, or all pads of one pin. */
typedef struct {
    CpBoardRef pad; /* The first one. */
    bool pin;       /* Each pad of the part with the same number and net belongs to the end. */
    bool apart;     /* It has several pads, or other copper on more than one layer. */
    bool joined;
    uint32_t first_door;
    uint32_t door_count;
} CpMeasureEnd;

/* The widest way between two ends, with the passage that limits it. The way does not go through
 * a part: two pads of a third end without copper between them do not connect the two ends.
 * flat means that the way stays on one layer. */
typedef struct {
    uint32_t one;
    uint32_t two;
    uint32_t passage;
    bool flat;
} CpMeasureTie;

typedef struct {
    CpGeomNet *net;
    uint32_t first[CP_GEOM_MAX_LAYERS + 1]; /* The node of the first triangle of a layer. */
    uint32_t first_end; /* The nodes of the vias are before it. */
    bool thick;
    uint32_t node_count;
    uint32_t passage_count;
    uint32_t end_count;
    uint32_t door_count;
    uint32_t join_count;
    CpMeasureEnd ends[CP_MEASURE_ENDS];
    CpMeasureDoor doors[CP_MEASURE_DOORS];
    CpMeasureTie joins[CP_MEASURE_JOINS];
    /* Work space with one number for each node. */
    uint32_t root[CP_MEASURE_PASS_NODES];
    uint32_t area[CP_MEASURE_PASS_NODES];
    uint32_t mark[CP_MEASURE_PASS_NODES];
    uint32_t head[CP_MEASURE_PASS_NODES];
    uint32_t order[CP_MEASURE_PASS_NODES];
    uint32_t low[CP_MEASURE_PASS_NODES];
    uint32_t up[CP_MEASURE_PASS_NODES];
    uint32_t stack[CP_MEASURE_PASS_NODES];
} CpMeasurePassages;

#endif
