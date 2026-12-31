#ifndef COPPERLINE_DSN_BUILD_H
#define COPPERLINE_DSN_BUILD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "board_index.h"
#include "dsn_board.h"
#include "dsn_job.h"
#include "dsn_rules.h"
#include "status.h"

/* Internal: the records of a job while dsn_board.c makes it. The same code runs
 * two times. The first pass counts the records, and the second pass writes them
 * into memory of exactly that size. */

typedef enum {
    CP_DSN_LIST_POINTS = 0,
    CP_DSN_LIST_COPPER = 1,
    CP_DSN_LIST_PADS = 2,
    CP_DSN_LIST_COMPONENTS = 3,
    CP_DSN_LIST_WIRES = 4,
    CP_DSN_LIST_VIAS = 5,
    CP_DSN_LIST_KEEPOUTS = 6,
    CP_DSN_LIST_CONTOURS = 7,
    CP_DSN_LIST_PLANES = 8,
    /* The box of each pad. The job does not have it. */
    CP_DSN_LIST_BOXES = 9,
    CP_DSN_LIST_COUNT = 10
} CpDsnListKind;

/* bytes is NULL in the first pass. */
typedef struct {
    void *bytes;
    uint32_t capacity;
    uint32_t count;
} CpDsnList;

/* The points of one line on the board: straight parts, and arcs as short straight
 * parts. A point that is equal to the point before it is not in the list. */
typedef struct {
    uint32_t first;
    uint32_t count;
    CpBoardPoint start;
    CpBoardPoint last;
} CpDsnPath;

/* A shape becomes copper of the open pad, or an area without tracks and vias. */
typedef enum {
    CP_DSN_TARGET_PAD = 0,
    CP_DSN_TARGET_KEEPOUT = 1
} CpDsnTarget;

/* The arrays with a fixed size have their values in both passes. rules, uses and
 * nets have one value for each net of the index, and one more for the copper
 * without a net. classes and via_types have space for all possible values. */
typedef struct {
    const CpBoardIndex *index;
    CpError *error;
    CpDsnList lists[CP_DSN_LIST_COUNT];
    CpDsnPath path;
    CpDsnTarget target;
    CpBoardLayerSet layers;
    /* New copper of the pad is only connected by its hole. */
    bool hole_only;
    /* The largest distance of the copper or edge in KiCad outside the lines of the paths since
     * the last start with 0. An arc and a curve have such a distance. */
    int32_t path_error;
    /* The largest distance between a curve and the lines of KiCad. */
    int32_t curve_error;
    bool keep_tracks;
    /* The box of the board outline, in the second pass. */
    CpBoardBox outline;
    CpDsnMinimums minimums;
    CpDsnNetRule default_rule;
    /* The smallest distance between an area and the hole of a new via: the copper ring
     * of the via and the clearance of its net. */
    int32_t via_space;
    /* The clearance of new areas, their net, and the layers that they connect in KiCad. */
    int32_t area_clearance;
    uint32_t area_net;
    CpBoardLayerSet area_span;
    /* The open pad has a circle, an arc or a curve in its outline. */
    bool has_curve;
    /* The largest margin of the solder mask of the board and of its objects, or the size of an
     * area with a form that KiCad possibly sees in a different way. */
    int32_t contact_margin;
    /* The clearance of the open footprint, or 0. */
    int32_t part_clearance;
    /* Zones do not connect the pads of the open footprint. */
    bool part_no_zone;
    CpBoardLayerSet routed_layers;
    CpDsnNetRule *rules;
    CpDsnNetUse *uses;
    CpDsnNet *nets;
    CpDsnClass *classes;
    uint32_t class_count;
    CpDsnViaType *via_types;
    int32_t *drills;
    /* One value for each track and via of the index: true when it stays. */
    bool *kept_tracks;
    bool *kept_vias;
    /* The clearance of each pad of the index in the file, or 0. */
    int32_t *pad_clearances;
    /* The object of the board that the open record comes from, and that of each pad, wire,
     * via and area of the job, in the second pass. The other lists have none. */
    CpBoardRef source;
    CpBoardRef *sources[CP_DSN_LIST_COUNT];
    uint32_t via_type_count;
    /* The shapes on "Edge.Cuts" that are not used yet. */
    uint32_t *edges;
    /* A hash table with the UUIDs of the members of locked groups. */
    CpBoardText *locked;
    uint32_t locked_slots;
    /* The work that is left, so that no board needs a very long time. */
    uint64_t steps;
    uint32_t left_out_zones;
} CpDsnBuild;

enum {
    /* Sufficient for a circle with the largest radius on a board. */
    CP_DSN_ARC_PARTS = 4096,
    /* The first pass counts some points that the job does not have. */
    CP_DSN_DRAFT_POINTS = 4 * CP_DSN_MAX_RECORDS,
    /* A step is about 5 nanoseconds. */
    CP_DSN_STEPS = 1073741824
};

/* Set the error and return false. */
bool cp_dsn_refuse(const CpDsnBuild *build, const char *reason, const char *message);

/* Use a number of steps of the work that is left. Return false when there are not
 * so many. Then steps is 0, and the function that adds the objects refuses the
 * board with cp_dsn_too_complex. */
bool cp_dsn_spend(CpDsnBuild *build, uint64_t steps);
bool cp_dsn_too_complex(const CpDsnBuild *build);

/* The clearance of the net class of copper. Copper without a net has the class
 * "Default". A class can have the clearance 0. Then the result is one step of the router
 * grid, because an area with the clearance 0 is not copper (CpDsnKeepout). */
int32_t cp_dsn_net_clearance(const CpDsnBuild *build, uint32_t net);

/* All copper layers of the board, and the part of a set with copper layers. */
CpBoardLayerSet cp_dsn_all_layers(const CpDsnBuild *build);
CpBoardLayerSet cp_dsn_copper_layers(const CpDsnBuild *build, CpBoardLayerSet layers);

/* The points in the second pass, or NULL. */
const CpBoardPoint *cp_dsn_points(const CpDsnBuild *build);

/* Round to a coordinate. A value outside the range stops at its limit. */
int32_t cp_dsn_whole(double value);

size_t cp_dsn_record_size(CpDsnListKind kind);
/* Copy one record to the end of its list, with its source. */
void cp_dsn_put(CpDsnBuild *build, CpDsnListKind kind, const void *record);

void cp_dsn_path_start(CpDsnBuild *build, CpBoardPoint point);
void cp_dsn_path_line(CpDsnBuild *build, CpBoardPoint point);
/* Add an arc from arc[0], over arc[1], to arc[2]. */
void cp_dsn_path_arc(CpDsnBuild *build, const CpBoardPoint arc[3]);
/* Add a curve with these four control points. */
void cp_dsn_path_curve(CpDsnBuild *build, const CpBoardPoint points[4]);
/* Replace the last point by the first one. */
void cp_dsn_path_end(CpDsnBuild *build);
/* Add the points of a closed line with arcs, as the index has them. */
void cp_dsn_path_closed(CpDsnBuild *build, const CpBoardPoint *points, uint32_t count,
                        const uint32_t *arcs, uint32_t arc_count);
/* The number of points of the path as a closed line, without its first point at
 * the end. */
uint32_t cp_dsn_path_corners(const CpDsnBuild *build);

/* Give each drawing without a net the clearance of the nets that it touches. Use it after all other
 * copper of the job. */
void cp_dsn_touching_drawings(CpDsnBuild *build);

/* A list in the text of an object, such as (clearance 0.5) in a pad. value is the
 * last word of the last list with this name, as in KiCad, or empty. */
typedef struct {
    const char *name;
    CpBoardText value;
} CpDsnField;

/* Find these lists in the text of an object. All names are searched together,
 * because the text of a footprint can be long. */
void cp_dsn_fields(const CpDsnBuild *build, const CpBoardSource *source,
                   CpDsnField *fields, size_t count);
/* Read a value in millimetres. Return false when there is none. */
bool cp_dsn_field_length(const CpDsnBuild *build, const CpDsnField *field, int32_t *nm);
/* Read the margin of the solder mask from this field. Keep the largest one. */
void cp_dsn_mask_margin(CpDsnBuild *build, const CpDsnField *field);
/* Keep this margin when it is the largest one. */
void cp_dsn_contact_margin(CpDsnBuild *build, int32_t margin);
/* Is a list with this name anywhere in the text of the object? */
bool cp_dsn_has_list(const CpDsnBuild *build, const CpBoardSource *source,
                     const char *name);

/* The size of the table with the members of locked groups: a power of two, or 0
 * for a board without such groups. */
uint32_t cp_dsn_locked_slots(const CpDsnBuild *build);
/* Fill the table. done has one byte for each record in others. */
bool cp_dsn_lock_groups(CpDsnBuild *build, unsigned char *done);
/* KiCad locks each member of a locked group, also in a group in that group. The
 * answer has no meaning when steps is 0. */
bool cp_dsn_in_locked_group(CpDsnBuild *build, CpBoardText uuid);

/* Add one shape at the points from first. */
void cp_dsn_shape(CpDsnBuild *build, uint32_t first, uint32_t count, int32_t width);
/* Add the area in the path, or a line of this width along the path. */
void cp_dsn_path_area(CpDsnBuild *build);
void cp_dsn_path_lines(CpDsnBuild *build, int32_t width);

/* Add the copper outline of a pad, with the angle of the pad on the board. */
void cp_dsn_outline(CpDsnBuild *build, const CpBoardCopper *copper, double angle);
/* Make the path of a graphic shape. Return false when the shape has no line, such
 * as a filled circle. That circle is then a shape already. */
bool cp_dsn_graphic_path(CpDsnBuild *build, const CpBoardShape *shape);
/* Add a graphic shape. */
void cp_dsn_graphic(CpDsnBuild *build, const CpBoardShape *drawn);

/* Add the outline of the board and its holes from the layer "Edge.Cuts". Return
 * false when the lines do not make one closed outline. */
bool cp_dsn_edges(CpDsnBuild *build);

/* Add the footprints with their pads, and the holes in layers without copper. A
 * pad can close its net for the router. */
bool cp_dsn_pads(CpDsnBuild *build);
/* Add the vias that the router cannot describe as pads: with a back drill, with
 * layers without copper, or with different sizes. They stay in their place. */
bool cp_dsn_via_pads(CpDsnBuild *build);
/* Add an area without vias for a round hole that stays on the board. */
void cp_dsn_via_area(CpDsnBuild *build, CpBoardPoint center, int32_t drill);
/* Close the nets with locked tracks or vias beyond the box of the outline, and with an arc whose
 * contacts KiCad possibly does not see. */
void cp_dsn_far_tracks(CpDsnBuild *build);
/* Add the tracks and vias. The classes of the nets must be complete. */
bool cp_dsn_tracks(CpDsnBuild *build);
/* Lock the tracks and vias of the complete job that the router cannot make again. Such a
 * via gets an area for its hole. */
bool cp_dsn_keep_fixed(CpDsnBuild *build, CpDsnJob *job);
/* Add the rule areas, zones, graphic copper and copper texts. */
bool cp_dsn_areas(CpDsnBuild *build);

/* Find or add a via type. */
uint32_t cp_dsn_via_type(CpDsnBuild *build, CpDsnViaType type);

#endif
