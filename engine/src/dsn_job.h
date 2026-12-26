#ifndef COPPERLINE_DSN_JOB_H
#define COPPERLINE_DSN_JOB_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "board_types.h"
#include "status.h"

/* The part of a board that an external router gets, and that its session is
 * checked against. All arrays are owned by the caller. Coordinates are board
 * coordinates in whole nanometres, y down.
 *
 * The router never gets a name of the board. It gets a letter and the index of
 * the record: net n3, layer l0. Thus no character of a name can change the
 * meaning of the file, and a name cannot start a special treatment. */

enum {
    /* One step of the router grid: 0.1 micrometre. */
    CP_DSN_GRID_NM = 100,
    /* A session can move a point by the rounding of the router. */
    CP_DSN_TOLERANCE_NM = 200,
    /* The square of a distance must fit in 64 bits. */
    CP_DSN_MAX_NM = 1000000000,
    /* Farther from its origin, Freerouting uses a coarser grid. */
    CP_DSN_REACH_NM = 600000000,
    /* Thinner copper has no meaning, and the tolerance would hide it. */
    CP_DSN_MIN_WIDTH_NM = 1000,
    CP_DSN_MAX_LAYERS = 32,
    CP_DSN_MAX_RECORDS = 1000000,
    CP_DSN_MAX_SHAPE_POINTS = 65536
};

/* One point is a disc of this width. More points are a line of this width.
 * A filled shape is a polygon of at least 3 points without a width. */
typedef struct {
    uint32_t first_point;
    uint32_t point_count;
    int32_t width;
    bool filled;
} CpDsnShape;

/* via is the via of the class. It is CP_BOARD_NONE only when the job has no via
 * types, or for a class with routed = false: the router uses a via of its own
 * choice for a class without one. The router must not add or change copper of a class with routed = false. */
typedef struct {
    int32_t width;
    int32_t clearance;
    uint32_t via;
    bool routed;
} CpDsnClass;

typedef struct {
    uint32_t net_class;
} CpDsnNet;

/* A kind of via, round on every layer of the set. The router does not get the drill. */
typedef struct {
    int32_t size;
    CpBoardLayerSet layers;
    int32_t drill;
} CpDsnViaType;

/* The pads of one footprint are the records from first_pad. */
typedef struct {
    uint32_t first_pad;
    uint32_t pad_count;
} CpDsnComponent;

/* A pad with copper. All its shapes are one piece for the connections. On each
 * layer with copper of the pad, the position must be in one of the shapes. net
 * is CP_BOARD_NONE for a pad without a net. clearance is for a pad that needs more
 * than its net class, and 0 for all others. A pad with no_zone is not connected by
 * the zones that it touches. hole is only for a pad that has copper with hole_only,
 * and point_count is 0 for all others. */
typedef struct {
    uint32_t net;
    CpBoardPoint position;
    uint32_t first_copper;
    uint32_t copper_count;
    int32_t clearance;
    bool no_zone;
    CpDsnShape hole;
} CpDsnPad;

/* The copper of a pad on the layers of the set, in its place on the board. With
 * hole_only, KiCad removes the copper of these layers when nothing touches the hole
 * there. So only copper that touches the hole is connected. */
typedef struct {
    CpBoardLayerSet layers;
    CpDsnShape shape;
    bool hole_only;
} CpDsnCopper;

/* A straight track. The router must keep a locked track. It can keep, change or
 * remove any other track. All tracks and vias of a class with routed = false must be
 * locked. An arc is a number of straight tracks. */
typedef struct {
    CpBoardPoint ends[2];
    uint32_t net;
    int32_t width;
    CpBoardLayer layer;
    bool locked;
} CpDsnWire;

typedef struct {
    CpBoardPoint position;
    uint32_t net;
    uint32_t type;
    bool locked;
} CpDsnVia;

/* An area without new tracks, vias or both. New copper has the clearance of its
 * net class to the area, or clearance if that is larger. When clearance is not 0, the
 * check accepts a part of a track in the area where it is completely in a pad of its
 * own net: it adds no copper there. */
typedef struct {
    CpBoardLayerSet layers;
    CpDsnShape shape;
    bool tracks;
    bool vias;
    int32_t clearance;
} CpDsnKeepout;

/* A closed line of the board outline, or of a hole in the board. */
typedef struct {
    uint32_t first_point;
    uint32_t point_count;
    bool hole;
} CpDsnContour;

/* The outline of a copper zone that connects the pads of its net. */
typedef struct {
    uint32_t net;
    CpBoardLayer layer;
    uint32_t first_point;
    uint32_t point_count;
} CpDsnPlane;

typedef struct {
    uint32_t layer_count;
    /* The copper layers on which the router can add tracks. */
    CpBoardLayerSet routed_layers;
    /* The zero point of the design file, in whole steps of the grid. All points
     * must be at most CP_DSN_REACH_NM from it, in each direction. Use a point
     * near the board. */
    CpBoardPoint origin;
    int32_t edge_clearance;
    int32_t hole_clearance;
    int32_t hole_to_hole;
    const CpDsnClass *classes;
    uint32_t class_count;
    /* The class with the clearance of the pads without a net. In KiCad that is
     * the class "Default". It can be a class without nets. */
    uint32_t default_class;
    const CpDsnNet *nets;
    uint32_t net_count;
    const CpDsnViaType *via_types;
    uint32_t via_type_count;
    const CpDsnComponent *components;
    uint32_t component_count;
    const CpDsnPad *pads;
    uint32_t pad_count;
    const CpDsnCopper *copper;
    uint32_t copper_count;
    const CpDsnWire *wires;
    uint32_t wire_count;
    const CpDsnVia *vias;
    uint32_t via_count;
    const CpDsnKeepout *keepouts;
    uint32_t keepout_count;
    const CpDsnContour *contours;
    uint32_t contour_count;
    const CpDsnPlane *planes;
    uint32_t plane_count;
    const CpBoardPoint *points;
    uint32_t point_count;
    /* What to do with a new track or via that leaves the board. If false, the
     * complete session is refused. If true, only this copper is not used. */
    bool drop_outside;
} CpDsnJob;

/* Check every index, count and length of a job. The other functions need a job
 * that this function accepted. */
bool cp_dsn_job_check(const CpDsnJob *job, CpError *error);

/* Is the position in the copper of a pad, and not at its edge, on each layer that
 * the copper has? */
bool cp_dsn_pad_holds(const CpDsnCopper *copper, uint32_t count,
                      const CpBoardPoint *points, CpBoardPoint position);

/* Round a length or coordinate to the router grid, in steps of the grid. */
int32_t cp_dsn_grid(int32_t nm);

bool cp_dsn_layer_has(const CpBoardLayerSet *set, uint32_t layer);
bool cp_dsn_layers_overlap(const CpBoardLayerSet *left,
                           const CpBoardLayerSet *right);
/* The set with one layer. */
CpBoardLayerSet cp_dsn_layer_only(uint32_t layer);

#endif
