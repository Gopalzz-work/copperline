#ifndef COPPERLINE_MEASURE_FIELD_H
#define COPPERLINE_MEASURE_FIELD_H

#include <stdbool.h>
#include <stdint.h>
#include "board_index.h"
#include "calc_field.h"
#include "geom.h"
#include "geom_board.h"
#include "measure_stretch.h"

/* The cross-sections of a trace for the calculation of its impedance. */

enum {
    CP_MEASURE_SECTIONS = 4096,
    CP_MEASURE_RAYS = 2 * CP_MEASURE_SECTIONS,
    CP_MEASURE_WALLS = 32768,
    CP_MEASURE_WALL_POINTS = 16 * CP_MEASURE_WALLS,
    CP_MEASURE_FIELD_LINKS = 65536,
    CP_MEASURE_GROUPS = 64,
    CP_MEASURE_JOINTS = 8 * CP_MEASURE_SECTIONS,
    CP_MEASURE_LINES = 1024 /* A power of two. */
};

/* Why a cross-section has no impedance. */
typedef enum {
    CP_MEASURE_SECTION_GOOD = 0,
    CP_MEASURE_SECTION_NO_PLANE = 1, /* The board has no other plane layer. */
    CP_MEASURE_SECTION_EDGE = 2,     /* The plane has an opening beneath or near the trace. */
    CP_MEASURE_SECTION_BETWEEN = 3,  /* Other copper is between the trace and its plane. */
    CP_MEASURE_SECTION_MODEL = 4,    /* The calculator refuses it. */
    CP_MEASURE_SECTION_APART = 5     /* No via connects the two planes near the trace. */
} CpMeasureSectionState;

/* One cross-section. The sections of a track follow each other. own is the middle of the trace.
 * at is the same, or the middle between the two traces of a pair, and x and y are the direction
 * across the trace. reach is the distance from at to the outer edge of the copper on each side:
 * number 1 is in the direction x and y. A pair can have two widths, and second is the net of its
 * other trace, or CP_BOARD_NONE.
 *
 * lower is the nearest plane layer. close and far are for the other side of an inner trace: the
 * nearest layer with any copper there, and the nearest one with a complete plane. Each of them
 * can be CP_BOARD_NONE. beside is the smallest distance to other copper on the layer of the
 * trace, and ground is the distance at which ground copper is on both sides. Both are
 * HUGE_VAL without such copper. edge is the part of the impedance that the edges of the planes
 * can add. */
typedef struct {
    uint32_t track;
    uint32_t trace; /* In CpMeasureTraces. */
    uint32_t layer;
    uint32_t lower;
    uint32_t close;
    uint32_t far;
    uint32_t second;
    CpBoardPoint own;
    CpBoardPoint at;
    double x;
    double y;
    double reach[2];
    double length; /* Of the part of the trace that it stands for. */
    double shift;  /* From own to the middle of this part, in the direction of the track. */
    double beside;
    double ground;
    double edge;
    int32_t narrow;
    int32_t wide;
    int32_t gap; /* Of a pair, or 0. */
    bool bare;   /* The solder mask is open. */
    CpMeasureSectionState state;
} CpMeasureSection;

/* A line from a point in one direction, to the first copper. */
typedef struct {
    uint32_t section;
    CpBoardPoint from;
    double x;
    double y;
    double reach;
    double hit;    /* The distance to the first copper, or HUGE_VAL. */
    double ground; /* The same for copper that a via near this place connects to the plane. */
} CpMeasureRay;

/* A layer for the rays, and the plane layer that is the reference, or CP_BOARD_NONE. */
typedef struct {
    uint32_t layer;
    uint32_t plane;
} CpMeasureLevel;

/* A pad, via, track or shape on one layer near the traces. */
typedef struct {
    CpBoardBox box;
    CpBoardRef ref;
    uint32_t net;
    uint32_t layer;
    uint32_t shape; /* In the shapes of the field. */
} CpMeasureWall;

/* The sections of one track, and where its ends are. ports has the pad or via at each end. */
typedef struct {
    uint32_t first;
    uint32_t count;
    CpMeasureStretch piece;
    CpBoardBox box;
    CpBoardRef ports[2];
} CpMeasureRun;

/* A section has two sides, and side 1 is in the direction x and y. The number of a side is two
 * times that of the section, or one more. A joint is from one side to the side of a section on
 * the next track. next is the next joint of the same side, or CP_BOARD_NONE. */
typedef struct {
    uint32_t to;
    uint32_t next;
} CpMeasureJoint;

/* Cross-sections with the same layers and widths. smallest and largest have the bounds of the
 * smallest and of the largest impedance. low and high are sections that limit them from the other
 * side. lowest and highest are the sections with the copper that gives smallest[0] and
 * largest[1]. */
typedef struct {
    CpMeasureSection key; /* Its layers and widths are those of the group. */
    double beside_least;  /* The extremes of all sections. */
    double ground_most;
    int32_t gap_least;
    int32_t gap_most;
    double edge_most;
    uint32_t low;
    uint32_t high;
    uint32_t lowest;
    uint32_t highest;
    double smallest[2];
    double largest[2];
} CpMeasureGroup;

/* A result of the calculator. valid is false if it refused the cross-section. */
typedef struct {
    bool used;
    bool valid;
    CpFieldTrace trace;
    double low; /* In ohms, for signals of 200 MHz to 5 GHz. */
    double high;
} CpMeasureLine;

typedef struct {
    uint32_t count;
    CpMeasureSection sections[CP_MEASURE_SECTIONS];
    uint32_t ray_count;
    CpMeasureRay rays[CP_MEASURE_RAYS];
    uint32_t wall_count;
    uint32_t own_count; /* The walls before this one belong to the traces. */
    CpGeomLink links[CP_MEASURE_FIELD_LINKS]; /* The vias of the net beside the traces. */
    CpMeasureWall walls[CP_MEASURE_WALLS];
    /* The outlines of the walls. A list of their own, because the steps between the first and the
     * last use of a wall look into the holes of the planes, and use the lists of CpMeasure. */
    CpGeomShapes shapes;
    CpGeomShape shape_store[CP_MEASURE_WALLS];
    CpBoardPoint point_store[CP_MEASURE_WALL_POINTS];
    bool text; /* The answer already names a text near the traces. */
    uint32_t group_count;
    CpMeasureGroup groups[CP_MEASURE_GROUPS];
    /* Distances on the two sides of each section, and a copy of two lists. */
    double sides[4][CP_MEASURE_SECTIONS];
    double saved[2][CP_MEASURE_SECTIONS];
    uint32_t run_count;
    CpMeasureRun runs[CP_MEASURE_SECTIONS];
    uint32_t joint_count;
    uint32_t joint_of[2 * CP_MEASURE_SECTIONS]; /* The first joint of each side. */
    CpMeasureJoint joints[CP_MEASURE_JOINTS];
    CpMeasureLine lines[CP_MEASURE_LINES]; /* A store for all obligations. */
    CpFieldWork work;
} CpMeasureField;

#endif
