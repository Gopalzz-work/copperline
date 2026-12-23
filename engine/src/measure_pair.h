#ifndef COPPERLINE_MEASURE_PAIR_H
#define COPPERLINE_MEASURE_PAIR_H

#include "measure_line.h"

/* The shared parts of the rules for a pair and for sense lines. */

/* All nets of both lines are completely routed. If not, the traces that are there can still
 * show a violation. */
bool cp_measure_lines_ready(CpMeasure *m, const CpMeasureLineNets lines[2]);
/* After cp_measure_beside_open: the longest parts of the line without the other line are the
 * places of the answer, the longest one first. This uses up CpMeasureBeside.open. */
void cp_measure_open_places(CpMeasure *m, uint32_t line);
/* The length of all pieces of a line. A flat arc counts as a straight line, so it is longer
 * by at most error. */
double cp_measure_line_length(const CpMeasure *m, uint32_t line, double *error);

void cp_measure_pair_width(CpMeasure *m);
void cp_measure_fix_pair_width(CpMeasure *m, const CpOblLimit *limit);

#endif
