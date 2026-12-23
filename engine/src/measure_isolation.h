#ifndef COPPERLINE_MEASURE_ISOLATION_H
#define COPPERLINE_MEASURE_ISOLATION_H

#include "measure_work.h"

/* The two sides of an isolation: see "an isolation" in layout_obligation.h. */

enum {
    CP_ISO_FIRST = 1,
    CP_ISO_SECOND = 2,
    CP_ISO_BOTH = CP_ISO_FIRST | CP_ISO_SECOND
};

/* Find the side of each net. The marks of the nets have it until the next user of
 * CpMeasure.net_marks. Return false if the two sides are not known: the answer has the reason. */
bool cp_iso_read_sides(CpMeasure *m);
/* CP_ISO_FIRST, CP_ISO_SECOND, or 0 for no side. It is CP_ISO_BOTH for a net of a subject if
 * nothing gives its side: the answer is then incomplete. */
unsigned cp_iso_side(const CpMeasure *m, uint32_t net);
/* The same for a piece of copper. It writes CpMeasure.shapes and CpMeasure.others for a pad
 * without a net. */
unsigned cp_iso_side_of(CpMeasure *m, CpBoardRef ref);

/* Add the copper of one side to the end of a list: all objects with a box that touches box, on
 * the layers with a bit in layers. With lines, each outline that is not convex becomes a list of
 * its lines, and only those that touch the box. boxes, refs and layers of the list belong to its
 * shapes. Return false if it does not fit. */
typedef struct {
    CpBoardBox box;
    uint32_t layers;
    unsigned side;
    bool lines;
} CpIsoSearch;
void cp_iso_clear(CpMeasureCounted *list);
bool cp_iso_read_copper(CpMeasure *m, CpMeasureCounted *list, const CpIsoSearch *search);
/* The box around all copper of a side on these layers. Return false without copper. */
bool cp_iso_box(CpMeasure *m, uint32_t layers, CpBoardBox *box, unsigned side);
/* The box around everything that is not farther than this from the box. */
CpBoardBox cp_iso_reach(CpBoardBox box, int64_t distance);

/* Read the copper of the first side into CpMeasure.counted[0] and that of the second one into
 * CpMeasure.counted[1]. layers has the layers of each side. Copper that is farther than reach
 * from the box around the other side is left out. */
typedef struct {
    uint32_t layers[2];
    int64_t reach;
    bool lines; /* As in CpIsoSearch. */
} CpIsoPair;
bool cp_iso_read_pair(CpMeasure *m, const CpIsoPair *pair);

/* The nearest copper of the first side in CpMeasure.counted[0] and the second one in
 * CpMeasure.counted[1]. Start with found = false and the largest distance that is
 * of interest. one and two are the numbers of the shapes. */
typedef struct {
    bool found;
    CpGeomGap gap;
    uint32_t one;
    uint32_t two;
} CpIsoGap;
bool cp_iso_nearest(CpMeasure *m, CpIsoGap *nearest);

/* A distance that is not smaller than that of the nearest copper of the two sides, on the
 * layers with a bit in layers. It is INT64_MAX if a side has no pad and no via there. */
int64_t cp_iso_bound(const CpMeasure *m, uint32_t layers);

void cp_iso_creepage(CpMeasure *m);
void cp_iso_bridges(CpMeasure *m);

#endif
