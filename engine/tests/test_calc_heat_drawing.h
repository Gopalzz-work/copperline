#ifndef COPPERLINE_TEST_CALC_HEAT_DRAWING_H
#define COPPERLINE_TEST_CALC_HEAT_DRAWING_H

/* Boards for the tests of heat. Lengths are in mm. */
#include "test_calc_copper_drawing.h"
#include "../src/calc_heat.h"

/* The places of the vias. */
typedef enum {
    IN_PAD = 0,
    BESIDE_PAD = 1, /* On its island. */
    BESIDE_ISLAND = 2
} Place;

extern CpHeatSheet heat_sheets[2];
extern CpCopperRange sources[4];

/* Two sheets of 35 um with 1.5 mm between them. 10 W/(m2 K) on each side. */
CpHeatBoard make_board(uint32_t source_count);
/* A solder area on both layers. */
void add_through_pad(CpCopperShape area, uint32_t source);
/* O4: a pad of 5 mm x 5 mm on an island of copper, 9 vias of 0.3 mm to a full
 * plane on the bottom. The edge of the pad is at x = 32.5 mm, and the edge of the
 * island at 33.5 mm. */
void draw_pad(Place at);

#endif
