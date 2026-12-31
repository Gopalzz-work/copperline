#ifndef COPPERLINE_MEASURE_LINE_H
#define COPPERLINE_MEASURE_LINE_H

#include "measure_work.h"

/* The nets that the rules for groups, pairs and sense lines compare. */

/* Step through the members of a group: each net of the obligation one time, but not a net with
 * CP_OBL_ROLE_REFERENCE. Start with *i = 0 and add 1 after each step. */
bool cp_measure_member_next(const CpMeasure *m, uint32_t *i, uint32_t *net);

/* The net has copper that connects all its pads, so its number of vias is final. This also
 * counts the net as examined or as skipped. */
bool cp_measure_net_ready(CpMeasure *m, uint32_t net);
/* The same, with the length of the net. */
bool cp_measure_net_length(CpMeasure *m, uint32_t net, CpMeasureLength *length);

/* The two lines of a pair: see "a pair" in layout_obligation.h. */
enum {
    CP_MEASURE_LINE_NETS = 16
};
typedef struct {
    uint32_t count;
    uint32_t nets[CP_MEASURE_LINE_NETS];
} CpMeasureLineNets;
/* Without two lines the answer is incomplete, and the result is false. */
bool cp_measure_two_lines(CpMeasure *m, CpMeasureLineNets lines[2]);
/* "USB_P", or "the line of USB_P" if it has more nets. */
void cp_measure_say_line(CpMeasure *m, const CpMeasureLineNets *line);

/* Tracks on two or more layers end in this plated hole of a pad, so it is a via. */
bool cp_measure_pad_is_via(CpMeasure *m, uint32_t net, CpBoardRef pad);
/* The vias of a net. As in KiCad, a pin with a plated hole is no via, also if the net changes its
 * layer there. */
uint32_t cp_measure_via_count(CpMeasure *m, uint32_t net);

/* The traces of a net, and other copper that is no pad and no via. One bit for each layer. */
uint32_t cp_measure_used_layers(CpMeasure *m, uint32_t net);

/* A limit can be a number of times the distance to the reference plane. Give the largest distance of these layers. Without
 * a stackup in the file or a plane layer, or if the plane layers are not known, the distance is not known. */
void cp_measure_find_plane_height(CpMeasure *m, uint32_t layers);

/* The first pad of a net, or else its first object, as a place for the reply. */
void cp_measure_net_place(CpMeasure *m, uint32_t net);

/* Compare one more net or line. value[0] is with the height of the vias, and value[1] is
 * without it. Both are the same for a number of vias. */
typedef struct {
    uint32_t net;
    int64_t value;
} CpMeasureExtreme;
typedef struct {
    uint32_t count;
    int64_t error; /* The largest one. */
    CpMeasureExtreme low[2];
    CpMeasureExtreme high[2];
} CpMeasureExtremes;
void cp_measure_extremes_add(CpMeasureExtremes *extremes, uint32_t net,
                             const CpMeasureLength *length);

#endif
