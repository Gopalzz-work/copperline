#ifndef COPPERLINE_TEST_CALC_HEAT_H
#define COPPERLINE_TEST_CALC_HEAT_H

/* Boards for the tests of heat. Lengths are in mm. */
#include "test_calc_copper.h"
#include "../src/calc_heat.h"

static CpHeatSheet sheets[2];
static CpCopperRange sources[4];

/* Two sheets of 35 um with 1.5 mm between them. 10 W/(m2 K) on each side. */
static CpHeatBoard make_board(uint32_t source_count)
{
    CpHeatBoard board = {0};
    for (size_t i = 0U; i < 2U; ++i) {
        sheets[i].thickness = exactly(35e-6);
        sheets[i].insulation = exactly(1.5e-3);
    }
    board.drawing.shapes = drawing.shapes;
    board.drawing.shape_count = drawing.shape_count;
    board.drawing.points = drawing.points;
    board.drawing.point_count = drawing.point_count;
    board.sheets = sheets;
    board.sheet_count = 2U;
    board.contacts = drawing.contacts;
    board.contact_count = drawing.contact_count;
    board.sources = sources;
    board.source_count = source_count;
    board.copper = exactly(400.0);
    board.along = exactly(0.8);
    board.through = exactly(0.3);
    board.top = exactly(10.0);
    board.bottom = exactly(10.0);
    board.ambient = exactly(25.0);
    board.edge = exactly(0.0);
    board.target = 0.04;
    return board;
}

/* A solder area on both layers. */
static inline void add_through_pad(CpCopperShape area, uint32_t source)
{
    add_pad(area, 0U, source);
    drawing.contacts[drawing.contact_count - 1U].bottom = 1U;
}

/* The places of the vias. */
typedef enum {
    IN_PAD = 0,
    BESIDE_PAD = 1, /* On its island. */
    BESIDE_ISLAND = 2
} Place;

/* O4: a pad of 5 mm x 5 mm on an island of copper, 9 vias of 0.3 mm to a full
 * plane on the bottom. The edge of the pad is at x = 32.5 mm, and the edge of the
 * island at 33.5 mm. */
static void draw_pad(Place at)
{
    clear_drawing(0.0);
    add_shape(box((uint8_t)CP_COPPER_BOARD_LAYER, 0.0, 0.0, 60.0, 40.0));
    add_shape(box(0U, 26.5, 16.5, 33.5, 23.5));
    add_shape(box(1U, 1.0, 1.0, 59.0, 39.0));
    add_pad(box(0U, 27.5, 17.5, 32.5, 22.5), 0U, 0U);
    for (int i = 0; i < 9; ++i) {
        if (at == IN_PAD) {
            add_hole(28.8 + 1.2 * (double)(i % 3), 18.8 + 1.2 * (double)(i / 3), 0.3, 1U,
                     range(18e-6, 25e-6));
        } else {
            add_hole(at == BESIDE_PAD ? 33.0 : 34.0, 17.0 + 0.75 * (double)i, 0.3, 1U,
                     range(18e-6, 25e-6));
        }
    }
    sources[0] = exactly(1.5);
}

#endif
