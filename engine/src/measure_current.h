#ifndef COPPERLINE_MEASURE_CURRENT_H
#define COPPERLINE_MEASURE_CURRENT_H

#include <stdbool.h>
#include <stdint.h>
#include "geom_math.h"
#include "measure_work.h"

/* The parts that the rules for the current and for the heat share. */

/* ---- The ways between pads (measure_passage.c) -------------------------------------- */

/* Start with the copper of a net and without ends. With thick, the thickness of each layer must
 * be known: see measure_passage.h. */
bool cp_measure_passages(CpMeasure *m, CpGeomNet *net, bool thick);
/* Add a pad as an end. With pin, the end has all pads of this part with the same number on
 * the net. An end can have no copper. */
bool cp_measure_end(CpMeasure *m, uint32_t pad, bool pin);
/* Step through the pads of an end. Start with *pad = 0 and add 1 after each step. */
bool cp_measure_end_next(const CpMeasure *m, const CpMeasureEnd *end, uint32_t *pad);
/* Sort the passages and find the joins. The narrowest way and the fewest vias between any two
 * ends are also those of one of the joins. */
bool cp_measure_passages_ready(CpMeasure *m);
/* The width of a passage, or its cross-section in square nanometres with thick. */
double cp_measure_passage_size(const CpMeasure *m, uint32_t passage);

/* A place of a way. For a contact, from and to are the same position beside the pad of
 * the end. For all others, end is CP_BOARD_NONE. */
typedef struct {
    double width;
    CpBoardPoint from;
    CpBoardPoint to;
    CpBoardLayer layer;
    uint32_t end;
} CpMeasureNeck;
void cp_measure_passage_neck(const CpMeasure *m, uint32_t passage, CpMeasureNeck *neck);

/* The same as cp_geom_circle_at in the copper of a net. The result stays until the copper changes (measure_kept.c). */
typedef struct {
    int32_t triangle;
    CpBoardPoint at;
    double enough;
} CpMeasureCircleAt;
CpGeomCircle cp_measure_circle(CpMeasure *m, const CpGeomMesh *mesh, const CpMeasureCircleAt *place);
/* The positions in the middle of a pad and then those beside it, for the copper of CpMeasure.passages. They go to
 * CpMeasure.ports[0]. */
typedef struct {
    uint32_t count;
    uint32_t middles; /* The number of them in the middle. */
} CpMeasureExits;
CpGeomStatus cp_measure_pad_exits(CpMeasure *m, uint32_t pad, CpMeasureExits *exits);

/* The layer of a triangle, and the first node that is a via and not a triangle. */
CpBoardLayer cp_measure_node_layer(const CpMeasurePassages *graph, uint32_t node);
uint32_t cp_measure_first_link(const CpMeasurePassages *graph);

/* ---- All ways (measure_branch.c) --------------------------------------------------------- */

/* Below, ways names the two ends of the ways. With NULL, the ways are between any two ends. */

/* Find all ways that go through no place two times. Do this before the next two functions, with
 * the same ways. */
void cp_measure_find_ways(CpMeasure *m, const CpMeasureTie *ways);

/* The narrowest copper on all these ways. It can be on a branch beside the widest way. The
 * copper of the pads at the ends does not count. Return false if no passage has a smaller size
 * than this one: see cp_measure_passage_size. */
bool cp_measure_narrow_branch(CpMeasure *m, const CpMeasureTie *ways, double size,
                              CpMeasureNeck *neck);

/* The layers of all these ways, and if one of them goes through a hole to another layer. */
typedef struct {
    uint32_t layers;
    bool holes;
} CpMeasureWaysUse;
void cp_measure_ways_use(CpMeasure *m, uint32_t net, const CpMeasureTie *ways,
                         CpMeasureWaysUse *use);

/* A cross-section of the copper that all of the current between two ends goes through, in square
 * nanometres: the sum of the width times the thickness of its parts. It is that of the narrowest
 * place of the widest way, and of the other ways beside it. It is not smaller than the real one,
 * or 0 if it is not known. See measure_section.c. */
double cp_measure_section(CpMeasure *m, uint32_t net, const CpMeasureTie *ways);

/* ---- The narrowest place (measure_neck.c) ------------------------------------------------ */

/* What is at a neck. If a track is the narrowest copper, width is the width of this track
 * from the file. The error is then 0. */
typedef struct {
    int64_t width;
    int64_t error;
    CpBoardRef object; /* A track, a zone or a shape, or no kind. */
    bool track;        /* The width of the object is the result. */
} CpMeasureNarrowest;
bool cp_measure_look_at_neck(CpMeasure *m, uint32_t net, const CpMeasureNeck *neck,
                             CpMeasureNarrowest *narrow);
/* The point is on the copper of the end on this layer. */
bool cp_measure_in_end(CpMeasure *m, uint32_t end, CpBoardLayer layer, CpBoardPoint at);
/* The line touches the copper of the end on this layer. Copper that is not known also counts. */
bool cp_measure_touches_end(CpMeasure *m, uint32_t end, CpBoardLayer layer, CpGeomSide line);
CpBoardPoint cp_measure_middle(CpBoardPoint one, CpBoardPoint two);
/* A line through a track, at a right angle to it. It is at this part of the track, in eighths,
 * and a little longer than the width. */
bool cp_measure_track_section(CpMeasure *m, CpBoardRef track, uint32_t eighths,
                              CpBoardPoint line[2]);

/* ---- Layer changes (measure_layers.c) --------------------------------------------------- */

/* The layer change of the widest way between two ends that has the fewest vias in parallel.
 * vias has the first ones, as numbers of the links of the net. Copper of at least this width is
 * as wide as the way. */
typedef struct {
    bool found;
    double width;
    uint32_t count;
    uint32_t vias[CP_MEASURE_PLACES];
    CpBoardLayer from;
    CpBoardLayer to;
} CpMeasureChange;
/* Return false if the net is too large. */
bool cp_measure_layer_change(CpMeasure *m, const CpMeasureTie *way, CpMeasureChange *change);

/* ---- The path of the current (measure_ends.c) ------------------------------------------- */

enum {
    CP_MEASURE_CURRENT_NETS = 64
};

/* The nets on which the obligation has a path. */
typedef struct {
    uint32_t nets[CP_MEASURE_CURRENT_NETS];
    uint32_t count;
} CpMeasureCurrentNets;
void cp_measure_current_nets(CpMeasure *m, CpMeasureCurrentNets *list);
/* The check is incomplete if a part that is not fitted opens the path between two named ends
 * (measure_series.c). */
void cp_measure_series(CpMeasure *m);
/* The copper of a net if all of it can be measured, or NULL. In the search of a fix, it is the
 * copper after the edits in CpMeasure.fix. */
CpGeomNet *cp_measure_current_copper(CpMeasure *m, uint32_t net);
/* Find all ways between the pins that the obligation names, or without two of them between
 * all pads of the net. It counts the ways, and it says which pads have no way. */
bool cp_measure_current_ways(CpMeasure *m, uint32_t net, CpGeomNet *geom);
/* The same with the order of the cross-sections: see thick in measure_passage.h. */
bool cp_measure_current_sections(CpMeasure *m, uint32_t net, CpGeomNet *geom);

/* ---- The two rules for copper (measure_current.c) ---------------------------------------- */

/* The narrowest way of all nets of the path. all has the ways of the other nets too. */
typedef struct {
    bool found;
    CpMeasureSpread all;
    uint32_t net;
    CpBoardRef pads[2]; /* The first pad of each end. */
    CpMeasureNeck neck;
    CpMeasureNarrowest narrow;
    bool has_branch;
    bool has_vias;
    CpMeasureNeck branch;
} CpMeasureWidth;
void cp_measure_find_width(CpMeasure *m, CpMeasureWidth *best);
/* The tie with the narrowest passage. There must be one. */
const CpMeasureTie *cp_measure_narrowest_tie(const CpMeasurePassages *graph);

/* The layer change with the fewest vias. */
typedef struct {
    CpMeasureChange change;
    uint32_t net;
    CpBoardRef pads[2];
} CpMeasureVias;
void cp_measure_find_vias(CpMeasure *m, CpMeasureVias *best);
/* The via or the pad of a link, or no kind for a new via. The links have the order of the items
 * of the net. */
CpBoardRef cp_measure_link_object(const CpMeasure *m, const CpBoardNet *net, uint32_t link);

/* ---- The current density (measure_density.c) ----------------------------------------------- */

/* The highest density of a net, in millionths of A/mm2. The real one is from low to high. value
 * is the best answer between them. */
typedef struct {
    bool found;
    uint32_t net;
    double current;     /* In millionths of an ampere. */
    CpBoardRef pads[2]; /* The first pad of each end. */
    double low;
    double value;
    double high;
    bool unsure;  /* Not all of the current has to go through the thinnest place. */
    bool holes;   /* The current goes through holes to another layer. */
    bool other;   /* The thinnest place is possibly between two other pads. */
    double margin; /* The thinnest place can be smaller by this, in square nanometres. */
    uint32_t place_count;
    CpMeasureNeck necks[2]; /* The thinnest copper of all ways first. */
    CpMeasureNarrowest narrow[2];
} CpMeasureDensity;
/* Return false without a density: the note then has the reason. */
bool cp_measure_find_density(CpMeasure *m, CpMeasureDensity *worst);
void cp_measure_density(CpMeasure *m);
/* The ambient temperature, as a lower limit of a temperature that needs more inputs. */
void cp_measure_least_temperature(CpMeasure *m);
void cp_measure_copper_temperature(CpMeasure *m);
/* The current of the obligation in millionths of an ampere, or 0 with a note. */
double cp_measure_read_current(CpMeasure *m);
/* The copper of each layer has a thickness in the board file. If not, the note says so. */
bool cp_measure_has_thickness(CpMeasure *m);

/* ---- The voltage drop (measure_voltage_drop.c) -------------------------------------------- */

/* A lower limit: see measure_voltage_drop.c. It needs CpMeasure.flow. */
void cp_measure_voltage_drop(CpMeasure *m);

/* ---- Sets of nodes ------------------------------------------------------------------ */

/* Put all nodes in a set of their own. */
void cp_measure_sets_start(uint32_t *root, uint32_t count);
uint32_t cp_measure_set_of(uint32_t *root, uint32_t node);

#endif
