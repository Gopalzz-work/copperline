#ifndef COPPERLINE_GERBER_MACRO_H
#define COPPERLINE_GERBER_MACRO_H

#include "gerber_read.h"

/* Decimal numbers in 10^-6 units: nanometres for a length in millimetres. */
typedef struct {
    int64_t values[CP_GERBER_MAX_PARAMS];
    size_t count;
} CpGerberParams;

/* Read one decimal number that uses the complete text. */
bool cp_gerber_decimal(const char *text, size_t len, int64_t *value);
/* Convert a number of the file to nanometres. Return false above 1 m. */
bool cp_gerber_to_nm(double value, bool inches, int32_t *nm);
/* Add the points of an arc after its start. clockwise and full select the
 * direction and a complete circle. */
typedef struct {
    CpGerberPoint start;
    CpGerberPoint end;
    double center_x;
    double center_y;
    bool clockwise;
    bool full;
} CpGerberArc;
bool cp_gerber_add_arc(CpGerberStore *store, const CpGerberArc *arc);
/* Add the shapes of a macro for the given parameters, around the origin. body
 * has the statements of the macro. */
CpGerberStatus cp_gerber_macro_shapes(CpGerberStore *store, const char *body,
                                      size_t len, const CpGerberParams *params,
                                      bool inches);

#endif
