#ifndef COPPERLINE_MEASURE_KEPT_H
#define COPPERLINE_MEASURE_KEPT_H

#include <stdint.h>
#include "geom.h"

/* Results of the geometry that more than one rule needs, for measure_kept.c. For each net with a current, the rules for its
 * width, its density and its vias start at the same pads and go through the same vias. Each store has a place for each key. A
 * new result takes the place of an old one, so a result that is not there only costs time. */

enum {
    CP_MEASURE_KEPT_CIRCLES = 8192,
    CP_MEASURE_KEPT_PADS = 1024,
    CP_MEASURE_KEPT_PORTS = 16384
};

/* round is the number of the copper: see CpMeasureKept. */
typedef struct {
    uint32_t round;
    const CpGeomMesh *mesh;
    int32_t triangle;
    CpBoardPoint at;
    double enough;
    CpGeomCircle circle;
} CpMeasureKeptCircle;

/* The positions of cp_geom_board_exits. The first ones are those of cp_geom_board_ports. */
typedef struct {
    uint32_t round;
    uint32_t pad;
    uint32_t first;
    uint32_t count;
    uint32_t middles;
} CpMeasureKeptPad;

typedef struct {
    uint32_t round; /* Another number after each change of the copper, so all results before are old. */
    uint32_t port_count;
    CpMeasureKeptCircle circles[CP_MEASURE_KEPT_CIRCLES];
    CpMeasureKeptPad pads[CP_MEASURE_KEPT_PADS];
    CpGeomPort ports[CP_MEASURE_KEPT_PORTS];
} CpMeasureKept;

#endif
