#ifndef COPPERLINE_CALC_FIELD_GRID_H
#define COPPERLINE_CALC_FIELD_GRID_H

#include "calc_field.h"

/* A cell has the numbers of its left column and its lower row. A node has the
 * numbers of its lines. */
typedef struct {
    size_t column;
    size_t row;
} CpFieldPlace;

/* Make a grid of the right half of the cross section. x = 0 is the symmetry
 * line. The lines are close together at the corners of the conductors and far
 * apart elsewhere. Each edge of a material is on a line. All lengths are in
 * nanometres. False if the trace is not usable or needs too many lines. */
bool cp_field_grid_build(const CpFieldTrace *trace, CpFieldGrid *grid);

/* True for a cell in the trace, in the ground copper of its layer or in the
 * fence. */
bool cp_field_grid_metal(const CpFieldGrid *grid, CpFieldPlace cell);

/* The relative permittivity of a cell that is not metal. */
double cp_field_grid_permittivity(const CpFieldTrace *trace,
                                  const CpFieldGrid *grid, CpFieldPlace cell);

/* The x position of a node. */
double cp_field_grid_x(const CpFieldGrid *grid, CpFieldPlace node);

#endif
