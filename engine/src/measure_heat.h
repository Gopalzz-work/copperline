#ifndef COPPERLINE_MEASURE_HEAT_H
#define COPPERLINE_MEASURE_HEAT_H

#include <stdbool.h>
#include <stdint.h>
#include "measure_work.h"

/* The parts that the rules for the heat share. */

enum {
    CP_MEASURE_RELIEF_RAYS = 32,
    /* The gap of a thermal relief is not larger than this. The gap is not in the index. */
    CP_MEASURE_RELIEF_MAX = 1500000,
    /* Wide spokes meet at the pad. Then the openings between them start this far from it. */
    CP_MEASURE_RELIEF_NEAR = 200000
};

/* ---- Thermal reliefs (measure_relief.c) ---------------------------------------------------- */

/* The pad or via connects to its layer through spokes: there are openings on at least three sides of it. It uses
 * CpMeasure.shapes. Return false if the layer cannot be measured. */
bool cp_measure_has_spokes(CpMeasure *m, CpBoardRef pad, CpBoardLayer layer, bool *spokes);

/* How far a point is from the shapes of a pad, or 0 in it. */
int64_t cp_measure_from_pad(const CpGeomShapes *pad, CpBoardPoint at);

/* ---- Bare copper (measure_bare.c) --------------------------------------------------------- */

/* The place of the relief of a pad: the box around it with its gap. */
typedef struct {
    CpBoardBox box;
    int64_t gap;
} CpMeasureReliefRing;
/* A trace, or a line of a drawing, is no bare copper. */
bool cp_measure_is_trace(const CpMeasure *m, CpBoardRef ref);
/* The filled zones, pads and vias of a net on one layer, or NULL. fills is a cover of its filled zones, and there was a look at
 * each of its holes. */
const CpMeasureBare *cp_measure_bare(CpMeasure *m, uint32_t net, CpBoardLayer layer, CpMeasureCover *fills);
/* The connected piece of the bare copper at this point, from 1. 0 or less is no copper. */
int32_t cp_measure_bare_part(CpMeasure *m, uint32_t net, CpBoardLayer layer, CpBoardPoint at);
/* The piece has copper of a filled zone or a filled drawing. */
bool cp_measure_bare_filled(CpMeasure *m, const CpMeasureLayerOf *of, int32_t part);
/* Add the shapes of this piece to a mesh, or all of them if bare is NULL. */
CpGeomStatus cp_measure_bare_add(CpMeasure *m, const CpMeasureLayerOf *of, const CpMeasureBare *bare, int32_t part,
                                 CpGeomMesh *mesh);

/* ---- Areas of filled copper (measure_solid.c) -------------------------------------------- */

/* The areas of one piece of the bare copper: the definition of "Neck" in docs/measurements/heat.md. With all, each place where it
 * is not clear if it is a neck is none. unsure is true if there are such places. */
typedef struct {
    uint32_t net;
    CpBoardLayer layer;
    uint32_t pin;    /* The first pad of the subject pin, or CP_BOARD_NONE. */
    CpBoardRef pad;  /* All copper of this pad belongs together, or no kind. */
    int64_t width;
    int32_t part;
    bool all;
    bool unsure;
    const CpMeasureSolid *solid;
} CpMeasureAreas;
/* Fill solid and unsure, and find the areas. The answers below are valid until the next call. */
bool cp_measure_areas(CpMeasure *m, CpMeasureAreas *areas);
/* The number of the area at a point, or CP_BOARD_NONE if the copper there is not as wide as
 * width. */
uint32_t cp_measure_area_at(CpMeasure *m, const CpMeasureAreas *areas, CpBoardPoint at);

/* ---- The size of an area (measure_solid_size.c) ------------------------------------------ */

/* The bare copper in an area. */
typedef struct {
    int64_t area; /* In square nanometres. */
    int64_t error;
    bool filled;  /* It has filled copper, and not only pads and vias. */
    bool has_neck; /* More copper is behind a neck. */
    double neck;
    CpBoardPoint neck_at;
    int64_t behind; /* The area of this copper. */
} CpMeasureAreaSize;
bool cp_measure_area_size(CpMeasure *m, const CpMeasureAreas *areas, uint32_t area,
                          CpMeasureAreaSize *size);
/* For a point where the copper is too narrow: the filled copper there that can still count as
 * an area. A piece of copper is not larger than a square with this width before its first
 * neck. */
int64_t cp_measure_narrow_area(CpMeasure *m, const CpMeasureAreas *areas, CpBoardPoint at);

/* ---- Pads (measure_heat_pad.c) ----------------------------------------------------------- */

/* A mesh of the shapes in CpMeasure.others, such as those of a pad. It is in the free end of the memory, so use it before
 * the next mesh. */
CpGeomStatus cp_measure_pad_mesh(CpMeasure *m, CpGeomMesh *mesh);

/* A pad on one layer. width is its smaller side, and area is in square nanometres. */
typedef struct {
    CpBoardRef ref;
    uint32_t net;
    CpBoardLayer layer;
    CpBoardPoint center;
    int64_t width;
    double area;
} CpMeasurePad;
/* Return false without copper on this layer. It uses CpMeasure.others. */
bool cp_measure_read_pad(CpMeasure *m, uint32_t index, CpBoardLayer layer, CpMeasurePad *pad);
/* The layer of a pad on the side of its part, or its first layer with copper. */
CpBoardLayer cp_measure_pad_side(const CpMeasure *m, uint32_t pad);
/* Two pads of a part with the same number and net are one pin. */
bool cp_measure_same_pin(const CpMeasure *m, uint32_t one, uint32_t two);
/* Step through all pads of the pin with this pad. Start with *pad = 0, and add 1. */
bool cp_measure_pin_next(const CpMeasure *m, uint32_t pin, uint32_t *pad);
/* The same, and also the plated holes of the part with their center in the thermal pad. Its vias in the footprint can
 * have another number. It uses CpMeasure.others. */
bool cp_measure_own_next(CpMeasure *m, uint32_t pin, uint32_t *pad);

/* The largest pad of a subject on the side of its part, or its largest pad if it has none there. single is false if a pad of
 * another pin is as large. */
typedef struct {
    CpMeasurePad pad;
    bool found;
    bool single;
} CpMeasureLargest;
void cp_measure_largest_pad(CpMeasure *m, const CpMeasureObject *object, CpMeasureLargest *best);
bool cp_measure_is_largest(CpMeasure *m, uint32_t pad, const CpMeasureLargest *best);
/* The pad is on the other side of the board, and has at least 1/4 of the area of the thermal pad. */
bool cp_measure_is_opposite(CpMeasure *m, uint32_t pad, const CpMeasureLargest *best);
/* The point is in the thermal pad. Its pin can have several large pads. */
bool cp_measure_in_pad(CpMeasure *m, const CpMeasurePad *pad, CpBoardPoint at);

bool cp_measure_pad_vias(CpMeasure *m, const CpMeasurePad *pad, CpMeasureHeatVias *vias);

/* The value for a range in square nanometres. */
CpMeasureRange cp_measure_area_value(CpMeasureRange area);

/* ---- The two rules for a thermal pad (measure_heat_contact.c, measure_heat.c) ----------- */

/* The largest area that the vias reach. */
typedef struct {
    bool found;
    CpBoardLayer layer;
    int32_t part;     /* The piece of the bare copper that has it. */
    uint32_t area;
    CpMeasureAreaSize size;
    uint32_t vias;    /* That connect to it. least and most are the limits of this number, if it is
                       * not clear which area is the largest one. */
    uint32_t least;
    uint32_t most;
    uint32_t spokes;  /* Those that connect only through spokes. */
    CpBoardRef first; /* One of them. */
    CpMeasureRange range; /* Of the largest area, in square nanometres. */
    int64_t between[2]; /* The two areas if it is not clear what is a neck. They are equal if it is clear. */
} CpMeasureContact;
/* The range from the first area to the second one, with their errors. */
CpMeasureRange cp_measure_range_of(CpMeasureRange one, CpMeasureRange two);
/* Compare the areas at these vias. Return false if a layer cannot be measured. */
bool cp_measure_contact(CpMeasure *m, const CpMeasurePad *pad, const CpMeasureHeatVias *vias,
                        CpMeasureContact *best);
/* All copper of the net on this layer is known. */
bool cp_measure_is_known(CpMeasure *m, uint32_t net, CpBoardLayer layer);

typedef struct {
    bool found;
    CpMeasurePad pad;
    CpMeasureHeatVias vias;
    CpMeasureContact contact;
    CpMeasureSpread all; /* The numbers or the areas of all subjects. */
} CpMeasureThermal;
/* The thermal pad of a part or pin. Without one, the answer is incomplete. */
bool cp_measure_thermal_pad(CpMeasure *m, const CpMeasureObject *object, CpMeasurePad *pad);
/* The thermal pad with the fewest vias at its area, or else with the smallest area. */
bool cp_measure_find_contact(CpMeasure *m, bool count, CpMeasureThermal *worst);

#endif
