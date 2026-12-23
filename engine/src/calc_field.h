#ifndef COPPERLINE_CALC_FIELD_H
#define COPPERLINE_CALC_FIELD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "calc.h"

/* The impedance of a trace, or of two equal traces, above a plane. The cross
 * section is solved two times on one grid: once for the potential and once for
 * the flux. The first solution gives an upper bound of the capacitance and the
 * second a lower bound, so each result has its own numerical error. */

enum {
    CP_FIELD_LAYER_CAP = 8, /* Dielectric layers on one side of the trace. */
    CP_FIELD_LINE_CAP = 208 /* Grid lines in one direction. */
};

typedef struct {
    int32_t thickness_nm;
    double permittivity; /* Relative to a vacuum. */
} CpFieldLayer;

/* Solder mask on an outer trace. */
typedef struct {
    int32_t laminate_nm; /* Thickness on the laminate. */
    int32_t trace_nm;    /* Thickness on the trace and on its sides. */
    double permittivity;
} CpFieldCoat;

/* The planes have no edge, slot or split near the trace. The lower plane is
 * always present. Turn the stackup over for a trace on the bottom layer. All
 * ground copper has one potential, so vias must connect it near the trace. The
 * text of the model gives the largest distance. */
typedef struct {
    int32_t width_lower_nm; /* Width of the face nearer to the lower plane. */
    int32_t width_upper_nm;
    int32_t thickness_nm;
    /* The distance between the two traces of a pair, and from a trace to ground
     * copper on the same layer. Both are measured between the wider faces. 0
     * means that there is no second trace or no ground copper. */
    int32_t pair_gap_nm;
    int32_t ground_gap_nm;
    CpFieldLayer lower[CP_FIELD_LAYER_CAP]; /* From the trace down to the plane. */
    size_t lower_count;
    /* From the trace up. An outer trace has none, and can have a coat. */
    CpFieldLayer upper[CP_FIELD_LAYER_CAP];
    size_t upper_count;
    bool upper_plane;         /* A plane on the last upper layer. Otherwise air. */
    double side_permittivity; /* Beside an inner trace: the resin. */
    CpFieldCoat coat;         /* permittivity 0: no coat. */
    /* The frequencies that the signal needs. 0: not stated. */
    double frequency_low_hz;
    double frequency_high_hz;
} CpFieldTrace;

typedef struct {
    bool pair;
    /* One trace: the characteristic impedance. A pair: the differential one. */
    CpCalcResult impedance;
    CpCalcResult common; /* Only for a pair: the common-mode impedance. */
    /* Delay for each metre of one trace, or of the differential signal. */
    CpCalcResult delay;
    /* The frequencies for which the neglected effects stay small, from the skin
     * effect at the stated frequency. Without one it is an estimate. */
    double band_low_hz;
    double band_high_hz;
} CpFieldLine;

/* Storage for the solution. The content has no meaning for the caller. */
typedef struct {
    size_t columns; /* Lines, not cells. */
    size_t rows;
    double lower_x[CP_FIELD_LINE_CAP]; /* Below the upper face of the trace the
                                        * lines can be inclined, */
    double upper_x[CP_FIELD_LINE_CAP]; /* because a trace is a trapezoid. */
    double y[CP_FIELD_LINE_CAP];
    size_t trace_left;
    size_t trace_right;
    size_t ground_left; /* columns: no ground copper on this layer. */
    size_t fence;       /* Metal from here on, between that copper and the plane. */
    size_t coat_left;
    size_t coat_right;
    size_t coat_ground;
    size_t trace_bottom;
    size_t trace_top;
    size_t coat_low;
    size_t coat_high;
} CpFieldGrid;

enum { CP_FIELD_NODE_CAP = CP_FIELD_LINE_CAP * CP_FIELD_LINE_CAP };

typedef struct {
    CpFieldGrid grid;
    double potential[CP_FIELD_NODE_CAP];
    double diagonal[CP_FIELD_NODE_CAP];
    double east[CP_FIELD_NODE_CAP];
    double north[CP_FIELD_NODE_CAP];
    double corner[CP_FIELD_NODE_CAP];
    double inverse[CP_FIELD_NODE_CAP];
    double pivot_east[CP_FIELD_NODE_CAP];
    double pivot_north[CP_FIELD_NODE_CAP];
    double residual[CP_FIELD_NODE_CAP];
    double direction[CP_FIELD_NODE_CAP];
    double product[CP_FIELD_NODE_CAP];
    unsigned char fixed[CP_FIELD_NODE_CAP];
} CpFieldWork;

/* Calculate the line. False if a result is NOT CHECKED. Each result then has
 * its reason. */
bool cp_field_line(const CpFieldTrace *trace, CpFieldWork *work,
                   CpFieldLine *line);

#endif
