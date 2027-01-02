#ifndef COPPERLINE_MEASURE_KICAD_DRAW_H
#define COPPERLINE_MEASURE_KICAD_DRAW_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "../src/board_index.h"

/* The parts of the generated boards for the paired runs with KiCad. Each board has equal cells
 * with random copper. The same seed gives the same board. */

typedef struct {
    int32_t columns;
    int32_t rows;
    CpBoardPoint size;
} MkGrid;

void mk_start_random(uint32_t seed);
/* A number from low to high. */
int32_t mk_pick(int32_t low, int32_t high);
/* The next number for a UUID. */
unsigned mk_name(void);
double mk_mm(int32_t nm);

/* Start a board with a rectangle around all cells. */
void mk_start_board(const MkGrid *grid);
void mk_go_to_cell(const MkGrid *grid, int32_t cell);
/* A point of the current cell. */
CpBoardPoint mk_at(int32_t x, int32_t y);

void mk_via(CpBoardPoint place, const char *net, int32_t size);
/* A part with one pad of a random form. */
void mk_one_pad(CpBoardPoint place, const char *net);
/* A track of 0.2 mm with a random bend to one side. */
void mk_arc(const char *layer, CpBoardPoint from, CpBoardPoint to, const char *net);
/* A random way from one point to the next one, on all layers. Each layer change has a via. */
void mk_random_way(const CpBoardPoint *points, int count, const char *net);
/* A zone whose copper has the same form as its outline. */
void mk_zone(const char *net, const char *layer, const CpBoardPoint *points, size_t count);

/* The boards of measure_kicad_sides.c and measure_kicad_power.c. */
void mk_make_sides(void);
void mk_make_power(void);
void mk_make_parts(void);
/* The board of measure_kicad_fills.c, without the fills. */
void mk_make_fills(void);

#endif
