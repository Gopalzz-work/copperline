#ifndef COPPERLINE_MEASURE_OSCILLATOR_H
#define COPPERLINE_MEASURE_OSCILLATOR_H

#include "measure_work.h"

/* The parts of the measurements of an oscillator, for measure_oscillator.c and
 * measure_osc_*.c only. */

/* ---- All rules (measure_oscillator.c) ----------------------------------------------- */

/* The object names a part or a pin. */
bool cp_osc_is_part(const CpMeasureObject *object);
/* Look at the names and the routes of the nets of the oscillator. Each rule about its copper
 * needs this. */
void cp_osc_check_nets(CpMeasure *m);
/* Give the distance as the value, with its place. */
void cp_osc_give_gap(CpMeasure *m, const CpMeasureGap *gap, int64_t error);
/* "C1.1 is 2 mm from " */
void cp_osc_say_gap(CpMeasure *m, const CpMeasureGap *gap);

/* ---- The board edge and the connectors (measure_osc_away.c) ------------------------- */

void cp_osc_board_edge(CpMeasure *m);
void cp_osc_connector(CpMeasure *m);
void cp_osc_fix_board_edge(CpMeasure *m, const CpOblLimit *limit);
void cp_osc_fix_connector(CpMeasure *m, const CpOblLimit *limit);

/* ---- The copper and its ground plane (measure_osc_place.c) ---------------------------- */

/* The layers of the oscillator. own is the layer of its parts, and plane is that of its
 * ground plane or CP_BOARD_NO_LAYER. layers has one bit for each layer from own to plane, or
 * for all layers without a plane. */
typedef struct {
    CpBoardLayer own;
    CpBoardLayer plane;
    uint32_t ground;
    uint32_t layers;
} CpOscPlace;
/* Copy the copper of the oscillator to CpMeasure.counted[0], and find its side and its ground
 * plane. Return false if the plane is not known: the answer is then incomplete. */
bool cp_osc_find_place(CpMeasure *m, CpOscPlace *place);
/* Make CpMeasure.counted[0] empty. */
void cp_osc_start_shapes(CpMeasure *m);
/* Add the area around all pads of each part to CpMeasure.counted[0]. */
void cp_osc_read_areas(CpMeasure *m);
/* The box around everything in CpMeasure.counted[0]. */
CpBoardBox cp_osc_box(const CpMeasure *m);
bool cp_osc_cover(CpMeasure *m, const CpOscPlace *place, CpMeasureCover *cover);
/* "the plane of GND on In1.Cu." */
void cp_osc_say_plane(CpMeasure *m, const CpOscPlace *place);
/* "No other layer has a plane of GND." */
void cp_osc_say_no_plane(CpMeasure *m, const CpOscPlace *place);

/* ---- The ground plane (measure_osc_plane.c) ------------------------------------------- */

void cp_osc_plane_edge(CpMeasure *m);
void cp_osc_ground_gaps(CpMeasure *m);

/* ---- Other signals (measure_osc_signal.c) --------------------------------------------- */

void cp_osc_signals_beneath(CpMeasure *m);
void cp_osc_signal_distance(CpMeasure *m);

#endif
