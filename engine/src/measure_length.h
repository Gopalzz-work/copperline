#ifndef COPPERLINE_MEASURE_LENGTH_H
#define COPPERLINE_MEASURE_LENGTH_H

#include "measure_work.h"

/* The parts of cp_measure_length. */

typedef struct {
    int64_t total;
    int64_t error;
} CpMeasureSum;

/* The copper of a via on one layer. */
typedef struct {
    CpBoardPoint center;
    int64_t radius;
} CpMeasureDisc;

/* Sort the ends of the tracks of a net by their positions. Return false if there is no
 * memory, or if a track or a via is too far from the origin of the board. */
bool cp_measure_trace_ends(CpMeasure *m, const CpBoardNet *record);
/* The first of these ends that is not before the point. */
uint32_t cp_measure_trace_find(const CpMeasure *m, CpBoardPoint at);
/* Add the length of all tracks. It needs the ends. */
bool cp_measure_trace_sum(CpMeasure *m, const CpBoardNet *record, CpMeasureSum *sum);

/* A via of the net. */
CpBoardRef cp_measure_trace_via(const CpMeasure *m, const CpBoardNet *record, uint32_t i);
CpMeasureDisc cp_measure_trace_disc(const CpMeasure *m, CpBoardRef via, CpBoardLayer layer);
/* The point is in the copper of the via, as KiCad tests it. */
bool cp_measure_trace_in(const CpMeasureDisc *disc, CpBoardPoint point);

#endif
