#ifndef COPPERLINE_MEASURE_PROTECTION_H
#define COPPERLINE_MEASURE_PROTECTION_H

#include <stdbool.h>
#include <stdint.h>
#include "measure_work.h"

/* The parts of the measurements of protection parts and filters. Only measure_protection*.c
 * use it.
 *
 * A route goes from one pin of the connector to the protection part. It is on one net, or
 * parts in series such as a fuse are between its nets. */

enum {
    CP_PROTECT_PINS = 64,
    CP_PROTECT_PADS = 32,
    CP_PROTECT_HOPS = 4
};

/* One net of a route: a way from the pad from to the pad to. */
typedef struct {
    uint32_t from;
    uint32_t to;
} CpProtectHop;

/* known is true if the nets and the parts in series connect the pin with the protection
 * part. found is true if there is also copper on each net. length and error are then those
 * of the complete route. ends and end_errors are those from the pin to the end of each net. */
typedef struct {
    bool known;
    bool found;
    uint32_t hop_count;
    CpProtectHop hops[CP_PROTECT_HOPS];
    int64_t length;
    int64_t error;
    int64_t ends[CP_PROTECT_HOPS];
    int64_t end_errors[CP_PROTECT_HOPS];
} CpProtectRoute;

/* The pins of the connector, each one with its first pad. ground is the net to which the
 * protection part leads the current away, or CP_BOARD_NONE. */
typedef struct {
    uint32_t pads[CP_PROTECT_PINS];
    uint32_t count;
    uint32_t ground;
} CpProtectPins;

/* Pads that belong together, such as the pads of one part on one net. */
typedef struct {
    uint32_t pads[CP_PROTECT_PADS];
    uint32_t count;
} CpProtectPads;

/* ---- measure_protection_route.c ------------------------------------------------------ */

/* The pins with CP_OBL_ROLE_SERVES, or without one all pins of connectors on the nets of the
 * protection part. Return false without a pin: the answer is then incomplete. */
bool cp_protect_pins(CpMeasure *m, CpProtectPins *pins);
/* Step through the pads of the protection part, without those on ground or without a net.
 * Start with {0, 0}. */
bool cp_protect_pad_next(const CpMeasure *m, const CpProtectPins *pins, CpMeasureStep *step,
                         uint32_t *pad);
/* The pads of the protection part on a net, without those on ground. */
void cp_protect_subject(CpMeasure *m, const CpProtectPins *pins, uint32_t net,
                        CpProtectPads *pads);
/* The net has a pad of the protection part, and it is not ground. */
bool cp_protect_is_line(const CpMeasure *m, const CpProtectPins *pins, uint32_t net);
/* The pads of the part of this pad on the net of this pad. */
void cp_protect_same_pads(CpMeasure *m, uint32_t pad, CpProtectPads *pads);
/* The shortest route from this pin, with at most CP_PROTECT_HOPS - 1 parts in series. */
void cp_protect_route(CpMeasure *m, const CpProtectPins *pins, uint32_t pin,
                      CpProtectRoute *route);
/* The number of parts in series that the route has, up to the first net without a way. */
uint32_t cp_protect_series_count(const CpProtectRoute *route);
/* The shortest way between two groups of pads of one net. hop gets the best two pads. */
bool cp_protect_way(CpMeasure *m, const CpProtectPads groups[2], CpProtectHop *hop,
                    CpMeasureWay *way);
/* The nearest point on the middle line of the track of the net that has this point, or the point
 * itself. A way can be anywhere in the width of a track. */
CpBoardPoint cp_protect_on_track(const CpMeasure *m, uint32_t net, CpGeomStop at);
/* The pad belongs to the circuit that the part protects: not to a connector, the protection
 * part, a part in series on the route, a part with one pad such as a test point, a part that is not
 * fitted, or a part parallel to the protection part, such as a second one. */
bool cp_protect_is_circuit(const CpMeasure *m, const CpProtectPins *pins,
                           const CpProtectRoute *route, uint32_t pad);

/* ---- measure_protection_ways.c ------------------------------------------------------- */

/* Give up if the line can have more than one way to the protection part. It uses CpMeasure.passages. */
void cp_protect_one_way(CpMeasure *m, const CpProtectPins *pins, const CpProtectRoute *route);

/* ---- measure_protection_path.c ------------------------------------------------------- */

/* The stops of a way, for example those in CpMeasure.stops. */
typedef struct {
    const CpGeomStop *stops;
    uint32_t count;
} CpProtectPath;
/* The distance from a shape to the copper of the pad on this layer, or INT64_MAX without such copper. */
int64_t cp_protect_gap(CpMeasure *m, const CpGeomShape *shape, CpBoardLayer layer, uint32_t pad);
/* The path goes over the copper of the pad. */
bool cp_protect_goes_over(CpMeasure *m, const CpProtectPath *path, uint32_t pad);
/* The length without the depth of the vias, and the place at a distance from the start. */
double cp_protect_path_length(const CpProtectPath *path);
CpGeomStop cp_protect_path_at(const CpProtectPath *path, double along);
/* Copy the way in CpMeasure.stops to CpMeasure.kept, on the middle lines of its tracks. */
void cp_protect_keep_path(CpMeasure *m, uint32_t net, uint32_t count);
/* The error of a place on a path that goes along an arc. */
int64_t cp_protect_arc_error(CpMeasure *m, uint32_t net, CpGeomStop at);

/* ---- measure_protection_touch.c ------------------------------------------------------ */

/* In this order, the last one is the best answer. */
typedef enum {
    CP_PROTECT_APART = 0,
    CP_PROTECT_MAYBE, /* The error does not decide it. */
    CP_PROTECT_TOUCHES
} CpProtectTouch;
/* The path goes across the pad, or the pad touches a trace that the path goes along. With before, the place must be before the
 * one where the path leaves this trace. */
CpProtectTouch cp_protect_touches(CpMeasure *m, const CpProtectPath *path, uint32_t pad, bool before);

/* ---- measure_protection_branch.c ----------------------------------------------------- */

void cp_protect_side_branch(CpMeasure *m);

/* ---- measure_protection_width.c ------------------------------------------------------ */

void cp_protect_trace_width(CpMeasure *m);

/* ---- measure_protection_ground.c ----------------------------------------------------- */

void cp_protect_ground_via(CpMeasure *m);
void cp_protect_fix_ground_via(CpMeasure *m, const CpOblLimit *limit);

/* ---- measure_protection_fix.c -------------------------------------------------------- */

/* Put the part on the line, before the circuit, and give it a ground via. way is the one from the
 * connector to its pad after that. The line then goes across the pad. */
bool cp_protect_fix_place(CpMeasure *m, CpMeasureWay *way);

/* ---- measure_protection_filter.c ----------------------------------------------------- */

void cp_protect_filter(CpMeasure *m);

#endif
