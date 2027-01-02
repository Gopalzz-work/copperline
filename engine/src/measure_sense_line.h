#ifndef COPPERLINE_MEASURE_SENSE_LINE_H
#define COPPERLINE_MEASURE_SENSE_LINE_H

#include "measure_sense_way.h"

/* The sense lines of an obligation: one for each pin with CP_OBL_ROLE_SERVES. */

enum {
    CP_MEASURE_SENSE_LINES = 16
};
typedef struct {
    const CpMeasureObject *pin;
    CpMeasureSenseNets nets;
} CpMeasureSenseLine;
typedef struct {
    CpMeasureSenseLine lines[CP_MEASURE_SENSE_LINES];
    uint32_t count;
} CpMeasureSenseLines;

/* Find the nets of all lines. The result is false, and the answer is incomplete, if one of the
 * pins has no line to the resistor. The other lines are then still there. */
bool cp_measure_sense_lines(CpMeasure *m, CpMeasureSenseLines *lines);
/* The same, but the lines must also go to two nets of the resistor. */
bool cp_measure_sense_two_lines(CpMeasure *m, CpMeasureSenseLines *lines);
/* The net of the resistor pad where the line starts. */
uint32_t cp_measure_sense_net(const CpMeasureSenseLine *line);

/* Forget the ways in CpMeasure.beside and CpMeasure.sense. Then add the way of each line that the
 * rule needs, as line 0 or 1. Without a clear way the answer is incomplete, and the result is
 * false. */
void cp_measure_sense_start(CpMeasure *m);
bool cp_measure_sense_line(CpMeasure *m, const CpMeasureSenseLine *line, uint32_t number);

/* The rule CP_OBL_SENSE_PARTS_BETWEEN. */
void cp_measure_sense_between(CpMeasure *m);

#endif
