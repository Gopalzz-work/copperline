#ifndef COPPERLINE_MEASURE_SENSE_WAY_H
#define COPPERLINE_MEASURE_SENSE_WAY_H

#include "measure_work.h"

/* The search of the way of a sense line on one net, in CpMeasure.sense. */

/* Name the pads at both ends first. end is CP_MEASURE_SENSE_FROM or CP_MEASURE_SENSE_TO. With
 * traces, the filled copper does not count. */
void cp_measure_sense_clear(CpMeasure *m, bool traces);
void cp_measure_sense_pad(CpMeasure *m, uint32_t pad, unsigned end);
/* Read all other copper of the net. It is cut at the edges of these pads. */
bool cp_measure_sense_read(CpMeasure *m, uint32_t net);
/* The shapes of a node on one layer: for a zone, only one area. */
bool cp_measure_sense_shapes(CpMeasure *m, const CpMeasureSenseNode *node, CpBoardLayer layer,
                             CpGeomShapes *list);
/* The shapes in CpMeasure.shapes touch those in CpMeasure.others at this place. */
bool cp_measure_sense_touch(CpMeasure *m, CpMeasurePosition *at);
/* Find the shortest way along traces from the first pads to the last ones, without going through
 * one of them. last gets its last node. Return false without a way. */
bool cp_measure_sense_find(CpMeasure *m, uint32_t *last);
/* Look at all copper that connects to the first pads, but not through the last ones. A pad
 * that does not lead to a pin of the sense lines goes to CpMeasureSense.other. Return true if
 * there is one, or if the copper touches the last pads. */
bool cp_measure_sense_explore(CpMeasure *m);
/* Add the way that was found to line 0 or 1: its traces go to CpMeasure.beside, and its points to
 * CpMeasureSense.points, from the last pads to the first ones. */
void cp_measure_sense_add(CpMeasure *m, uint32_t last, uint32_t line);

/* ---- The nets of a line (measure_sense_net.c) ------------------------------------------- */

/* The nets from a pin to the net of a subject, through resistors in series. pads[i] is the pad
 * of the resistor on nets[i] that leads to the next net. */
enum {
    CP_MEASURE_SENSE_NETS = 8
};
typedef struct {
    bool unclear; /* The pin has more than one way through resistors. The answer then says so. */
    uint32_t count;
    uint32_t nets[CP_MEASURE_SENSE_NETS];
    uint32_t from[CP_MEASURE_SENSE_NETS]; /* The pad where the line comes, or CP_BOARD_NONE. */
    uint32_t to[CP_MEASURE_SENSE_NETS];   /* The pad where it goes on, or CP_BOARD_NONE. */
} CpMeasureSenseNets;
/* Return false if the pads of the object do not lead to a net of a subject, or lead there on more than one way. */
bool cp_measure_sense_nets(CpMeasure *m, const CpMeasureObject *pin, CpMeasureSenseNets *nets);
/* The pad belongs to a pin with CP_OBL_ROLE_SERVES, or to a resistor that leads to one. */
bool cp_measure_sense_allows(CpMeasure *m, uint32_t pad);

#endif
