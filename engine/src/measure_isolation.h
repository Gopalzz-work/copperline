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
 * its lines, and only those that touch the box. surface is for the creepage: each face of a via has
 * its largest ring, as in KiCad. boxes, refs and layers of the list belong to its shapes. Return
 * false if it does not fit. */
typedef struct {
    CpBoardBox box;
    uint32_t layers;
    unsigned side;
    bool lines;
    bool surface;
} CpIsoSearch;
void cp_iso_clear(CpMeasureCounted *list);
bool cp_iso_read_copper(CpMeasure *m, CpMeasureCounted *list, const CpIsoSearch *search);
/* Add the copper of an object on these layers to a list. A plated hole has copper at its wall on
 * each layer from end to end, also where the pad or via has no ring. An outline that is equal to
 * that of the layer above is added one time. of can be NULL, or gets the layer of each shape of the
 * list. */
bool cp_iso_shapes(CpMeasure *m, CpBoardRef ref, uint32_t layers, CpGeomShapes *list,
                   CpBoardLayer *of);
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
    bool surface;
} CpIsoPair;
bool cp_iso_read_pair(CpMeasure *m, const CpIsoPair *pair);

/* ---- The nearest copper (measure_isolation_near.c) ----------------------------------- */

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

/* Find the boxes for a list in CpMeasure.counted. Set CpMeasure.blocks.count to 0 before the first
 * list. */
void cp_iso_group(CpMeasure *m, unsigned list);
/* A shape for the search, with its box. first is the place of its boxes in CpMeasure.blocks. They
 * stay there until the next call of cp_iso_outline or cp_iso_group. */
typedef struct {
    const CpGeomShape *shape;
    CpBoardBox box;
    uint32_t first;
} CpIsoOutline;
CpIsoOutline cp_iso_outline(CpMeasure *m, const CpGeomShape *shape, CpBoardBox box);
/* Keep the distance in best if it is smaller. Return false for a shape that is out of range. */
bool cp_iso_compare(const CpMeasure *m, const CpIsoOutline *one, const CpIsoOutline *two,
                    CpGeomGap *best);
/* The same for the shapes from first to end - 1 of a list after cp_iso_group. The field one of the
 * result does not change. */
typedef struct {
    unsigned list;
    uint32_t first;
    uint32_t end;
} CpIsoRange;
bool cp_iso_nearest_in(const CpMeasure *m, const CpIsoOutline *one, CpIsoRange range,
                       CpIsoGap *nearest);
/* Add the shapes of a list that touch the box to another list, after cp_iso_group. Of a large
 * outline, only the lines near the box are added, and not its area. Return false if they do not
 * fit. */
bool cp_iso_add_near(const CpMeasure *m, unsigned list, CpBoardBox box, CpGeomShapes *to);

/* ---- Copper without a known shape (measure_isolation_known.c) ------------------------ */

/* The result of a rule: the two nearest places, and the box around the way along the surface. */
typedef struct {
    CpBoardPoint ends[2];
    CpBoardBox way;
    int64_t distance;
    bool surface;
} CpIsoResult;
/* Mark each object without a known shape that can change this result, and no other one. */
void cp_iso_check_known(CpMeasure *m, const CpIsoResult *result);
/* Add the box of each such object without a side to the pieces in CpMeasure.counted[0]. Return their kinds.
 * A counterbore that can cut a piece goes to CpMeasure.unknown. full is true if they do not fit. */
unsigned cp_iso_add_strange(CpMeasure *m, bool *full);
/* A zone without a fill can change the result of the isolation. Call cp_iso_zones_start one time after the rule, before
 * the first zone: it reads all copper without a side again. */
void cp_iso_zones_start(CpMeasure *m);
bool cp_iso_zone_counts(CpMeasure *m, const CpMeasureStrange *zone);
/* The same for the pieces between the sides (measure_isolation_bridge.c). */
bool cp_iso_pieces_start(CpMeasure *m);
bool cp_iso_pieces_change(CpMeasure *m, const CpMeasureStrange *zone, unsigned side);
/* The same for a zone without a side: its copper can be a piece or a part of one. */
bool cp_iso_pieces_more(CpMeasure *m, const CpMeasureStrange *zone);

/* A distance that is not smaller than that of the nearest copper of the two sides, on the
 * layers with a bit in layers. It is INT64_MAX if a side has no pad and no via there. */
int64_t cp_iso_bound(const CpMeasure *m, uint32_t layers);

void cp_iso_creepage(CpMeasure *m);
void cp_iso_bridges(CpMeasure *m);

#endif
