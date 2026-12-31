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
    /* Sum of the errors of two outlines of pads or arcs. Each one is at most half of this
     * value from the outline in KiCad. */
    CP_DSN_OUTLINE_ERROR_NM = 20000,
    /* The largest distance between an arc or a curve and its short straight parts. The parts of an
     * arc are wider by two times this value. */
    CP_DSN_ARC_ERROR_NM = 500,
    /* KiCad makes lines from the arc of a polygon. They are up to 0.8 um outside the arc, and those
     * of the job are inside it. A drawing has this margin. A rule area does not have it. */
    CP_DSN_POLYGON_ARC_ERROR_NM = 1500,
    /* Copper of the same net that is farther from a pad cannot bring back its unused copper. The
     * largest error of KiCad that we know is 0.083 mm, at a very small arc. */
    CP_DSN_CONTACT_NM = 100000,
    /* Farther from its origin, Freerouting uses a coarser grid. */
    CP_DSN_REACH_NM = 600000000,
    /* Thinner copper has no meaning, and the tolerance would hide it. */
    CP_DSN_MIN_WIDTH_NM = 1000,
    CP_DSN_MAX_LAYERS = 32,
    CP_DSN_MAX_RECORDS = 1000000,
    CP_DSN_MAX_SHAPE_POINTS = 65536
};

/* The custom rules of the project (.kicad_dru). Copperline does not use them for the router, so a
 * route can break one of them. */
typedef enum {
    /* The caller did not look for custom rules. */
    CP_DSN_CUSTOM_UNKNOWN = 0,
    /* The project has no custom rules. */
    CP_DSN_CUSTOM_NONE = 1,
    /* The project has custom rules, and Copperline did not use them. */
    CP_DSN_CUSTOM_NOT_USED = 2
} CpDsnCustomRules;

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
 * the zones that it touches. hole is necessary for a pad that has copper with hole_only.
 * A different pad with a hole can have it too, and point_count is 0 for a pad without one.
 * span has the layers of the pad for its connections in KiCad, also those without copper. With
 * removes, KiCad removes the unused copper of the pad, also when it has no layer for that. via is
 * true for a via that is a pad here. drill is a disc around the hole of a back drill and all
 * copper of the pad. plated is false for a pad that KiCad connects only on its first layer.
 * vague is true for a pad with a form that KiCad possibly sees in a different way: a circle, an
 * arc or a curve in its outline, or a back drill. */
typedef struct {
    uint32_t net;
    CpBoardPoint position;
    uint32_t first_copper;
    uint32_t copper_count;
    int32_t clearance;
    bool no_zone;
    CpDsnShape hole;
    CpBoardLayerSet span;
    bool removes;
    bool via;
    CpDsnShape drill;
    bool plated;
    bool vague;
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
 * locked. An arc is a number of straight tracks with arc = true, next to each other in the list.
 * Each one except the first has follows = true, and it starts where the one before it ends.
 * opening is the distance between the ends of an arc that is larger than half of a circle, or
 * 0. KiCad can see such an arc as a complete circle. */
typedef struct {
    CpBoardPoint ends[2];
    uint32_t net;
    int32_t width;
    CpBoardLayer layer;
    bool locked;
    bool arc;
    int32_t opening;
    bool follows;
} CpDsnWire;

typedef struct {
    CpBoardPoint position;
    uint32_t net;
    uint32_t type;
    bool locked;
} CpDsnVia;

/* An area without new tracks, vias or both, or without pads. New copper has the clearance of its
 * net class to the area, or clearance if that is larger. When clearance is not 0, the
 * check accepts a part of a track in the area where it is completely in a pad of its
 * own net: it adds no copper there. drill is for the area of a round hole: its diameter,
 * with the hole in the only point of the shape. It is 0 for all others. An area with neither
 * a clearance nor a drill is a rule area. pads is only for a rule area, and the router does not
 * get an area that is only for pads. net is the net of the copper in the area, or CP_BOARD_NONE.
 * span has the layers that this copper connects in KiCad. It is empty when it connects nothing. */
typedef struct {
    CpBoardLayerSet layers;
    CpDsnShape shape;
    bool tracks;
    bool vias;
    int32_t clearance;
    int32_t drill;
    bool pads;
    uint32_t net;
    CpBoardLayerSet span;
} CpDsnKeepout;

/* A closed line of the board outline, or of a hole in the board. */
typedef struct {
    uint32_t first_point;
    uint32_t point_count;
    bool hole;
} CpDsnContour;

typedef enum {
    /* The zone connects the pads of its net. The router gets it. */
    CP_DSN_PLANE_JOINS = 0,
    /* A zone with a hole in its outline, or that does not connect its pads, or a teardrop. The
     * router does not get it, but it can bring back the unused copper of a pad or via. */
    CP_DSN_PLANE_PARTLY = 1,
    /* A zone without a net. */
    CP_DSN_PLANE_APART = 2
} CpDsnPlaneUse;

/* The outline of a copper zone. net is CP_BOARD_NONE only with CP_DSN_PLANE_APART.
 * clearance is that of the zone itself. */
typedef struct {
    uint32_t net;
    CpBoardLayer layer;
    uint32_t first_point;
    uint32_t point_count;
    int32_t clearance;
    CpDsnPlaneUse use;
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
    /* KiCad can see a contact of copper that is so far away, in addition to CP_DSN_CONTACT_NM.
     * This is the largest margin of the solder mask, because KiCad also looks for contacts in its
     * openings. */
    int32_t contact_margin;
    /* The net of the tracks and vias without a net, or CP_BOARD_NONE. The router must not
     * change it. */
    uint32_t bare_net;
    /* No function uses the custom rules. The result of the route repeats this value. */
    CpDsnCustomRules custom_rules;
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
