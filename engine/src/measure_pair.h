#ifndef COPPERLINE_MEASURE_PAIR_H
#define COPPERLINE_MEASURE_PAIR_H

#include "measure_line.h"

/* The shared parts of the rules for a pair and for sense lines. */

/* All nets of both lines are completely routed. If not, the traces that are there can still
 * show a violation. */
bool cp_measure_lines_ready(CpMeasure *m, const CpMeasureLineNets lines[2]);
/* Count the zones and shapes of the two lines as not compared: they have no width and no middle
 * line. Teardrops do not count. */
void cp_measure_lines_areas(CpMeasure *m, const CpMeasureLineNets lines[2]);
/* Fill CpMeasure.beside with the tracks of both lines, and find where they are parallel beside each
 * other. With too many tracks, the answer is incomplete and the result is false. */
bool cp_measure_lines_beside(CpMeasure *m, const CpMeasureLineNets lines[2]);
/* Measure the real gap where the two lines are near each other, but not parallel. If a part is longer
 * than a bend makes it, and if its gap is not that of the parallel parts, the answer is incomplete. The
 * result is the largest difference of the other parts, as an error of the gap. Call it after
 * cp_measure_lines_beside. */
double cp_measure_lines_apart(CpMeasure *m);
/* After cp_measure_beside_open: the longest parts of the line without the other line are the
 * places of the answer, the longest one first. This uses up CpMeasureBeside.open. */
void cp_measure_open_places(CpMeasure *m, uint32_t line);
/* The length of all pieces of a line. A flat arc counts as a straight line, so it is longer
 * by at most error. */
double cp_measure_line_length(const CpMeasure *m, uint32_t line, double *error);

/* The copper of the two objects touches on a layer. This uses CpMeasure.shapes and .others. */
bool cp_measure_refs_touch(CpMeasure *m, CpBoardRef one, CpBoardRef two);

/* New widths for some tracks. The rules for the width of a pair and of a trace with a controlled
 * impedance have the same fix. Start with the count 0. */
typedef struct {
    uint32_t count;
    uint32_t tracks[CP_MEASURE_EDITS];
    int32_t widths[CP_MEASURE_EDITS];
} CpMeasureWidths;
/* Return false if there is no space in the list, or if a person locked the track. */
bool cp_measure_widths_add(const CpMeasure *m, CpMeasureWidths *widths, CpBoardRef track,
                           int32_t width);
/* Add the edits to CpMeasure.fix if they give a good board: a wider track has 0.2 mm to other
 * copper, also to the other tracks of the list, and a narrower track keeps its connections. Without
 * a result, the fix is empty. */
bool cp_measure_widths_fix(CpMeasure *m, const CpMeasureWidths *widths);

void cp_measure_pair_width(CpMeasure *m);
void cp_measure_fix_pair_width(CpMeasure *m, const CpOblLimit *limit);

#endif
