#ifndef COPPERLINE_ROUTE_H
#define COPPERLINE_ROUTE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "board_types.h"
#include "geom.h"

/* The local router: it connects the copper of one net with new tracks and vias.
 *
 *     CpRouteResult result = {.tracks = ..., .track_capacity = ..., ...}
 *     cp_route_connect(&scene, &rule, &memory, &result)
 *
 * The scene has the copper, holes and edges near the net, and the positions
 * where a track of the net can start or end. The rule has the sizes and
 * distances for the new copper. The result has new tracks and vias. The router
 * changes nothing, and it never uses a smaller width or distance than the rule.
 *
 * Each new track is horizontal, vertical or at exactly 45 degrees. Two tracks of
 * one connection meet at 135 degrees or more. At a pad, a via or a track that
 * exists, the angle can be smaller.
 *
 * The search runs on a square grid, and a track can also start and end between
 * the points of the grid. The distance to each item is measured with the real
 * shape of the item, not with its box. A grid starts at a pad or track of the net, and the
 * finest one has a step of 25 um. A straight opening with at least 25 um more space than the
 * smallest track needs has a line of each finest grid. An opening with less space can have a
 * line on the grid of one end and none on that of the other end, and it can stay unused. So
 * "no way" means no way on the finest grid of one end of the connection. For such an
 * opening, the outcome can also depend on the order of the ends, the items and their points.
 * When the memory is too small for this grid, the reason is CP_ROUTE_WORK_LIMIT and
 * not "no way".
 *
 * When the search has a route, a second calculation measures it against all items of
 * the scene, and looks if it starts and ends on copper of two different groups. A route
 * that fails there is never in the result.
 *
 * In case of doubt, nothing here is a success. A structure of zeros is a refused call, and a
 * check of copper that was not made. The outcome is CP_ROUTE_COMPLETE only after each
 * connection was measured. A reason says that there is no way only when a complete search on
 * the finest grid showed it.
 *
 * The same input gives the same result, on each computer. There is no random
 * number and thus no seed, and no decision depends on time.
 *
 * There is no allocation: the caller supplies the memory. */

enum {
    CP_ROUTE_MAX_LAYERS = 32,
    CP_ROUTE_MAX_ITEMS = 131072,
    /* All points of the items and ends together. */
    CP_ROUTE_MAX_POINTS = 1048576,
    CP_ROUTE_MAX_ENDS = 2048,
    CP_ROUTE_MAX_GROUPS = 64,
    /* The largest width, distance and via size. */
    CP_ROUTE_MAX_SIZE_NM = 20 * 1000000,
    /* The number of objects in the way that a result can name. */
    CP_ROUTE_MAX_BLOCKERS = 32,
    /* A good size of the memory for boards with four layers. With less, down to
     * CP_ROUTE_MIN_MEMORY, a long connection gets a coarser grid, and a search that
     * needs more memory ends with CP_ROUTE_WORK_LIMIT. */
    CP_ROUTE_MEMORY = 67108864,
    CP_ROUTE_MIN_MEMORY = 8388608,
    /* The largest work of one call. A step needs about 2 to 5 nanoseconds. */
    CP_ROUTE_WORK = 1073741824
};

typedef enum {
    /* Copper of a net, or of no net. New copper of another net needs the larger
     * of the two clearances to it. */
    CP_ROUTE_COPPER = 0,
    /* A drilled hole. New copper of another net needs the clearance of the item
     * to it. The hole of a new via needs hole_to_hole of the rule, for each net. */
    CP_ROUTE_HOLE = 1,
    /* A line of the board edge. All new copper needs the clearance of the item. */
    CP_ROUTE_EDGE = 2,
    /* An area without new tracks, without new vias, or without both. New copper
     * of each net needs the clearance of the item. With 0, it can touch the area. */
    CP_ROUTE_AREA = 3
} CpRouteKind;

/* One item that new copper can be too near to. layers has one bit for each
 * copper layer. net is CP_BOARD_NONE for copper without a net. object is a
 * number of the caller: the result names an item in the way with it. Two items
 * of one object can have the same number. */
typedef struct {
    CpRouteKind kind;
    uint32_t layers;
    uint32_t net;
    uint32_t object;
    CpGeomShape shape;
    int32_t clearance;
    /* Only for an area. */
    bool no_tracks;
    bool no_vias;
    /* Only for an area without vias: it is around copper, so the hole of a new via needs
     * hole_clearance of the rule. */
    bool copper;
    /* Only for a hole: a new hole must not overlap it, but it needs no distance. KiCad does not
     * compare a slot with other holes. */
    bool slot;
    /* 0, or the item is a line across the opening of an arc that is almost a circle. The value is the
     * width of the opening. Copper needs the distance to this item only when the distance from its
     * middle line is larger than the opening: then KiCad uses the complete circle. */
    int32_t opening;
    /* The caller can move this item. It is in the way as each other one, but the search for
     * the objects in the way goes through such items first. */
    bool movable;
} CpRouteItem;

/* Copper of the net where a new track can start or end.
 *   1 point: a pad or a via. The track ends exactly at this point. A new via can also be
 *     exactly there: an area without vias prevents that.
 *   2 points: a track. The middle of the end of the new track is on the copper of this
 *     line, and on its middle line when a short track to it is possible.
 *   filled: an area, such as a zone or a large pad. Its copper goes beyond the outline by the
 *     radius. The middle of the end of a track, or of a via, is at least min_width / 2 from
 *     the edge of this copper. So the connection is not narrower than min_width, but a wider
 *     track or a via can go over the edge. An area that is narrower than min_width at each
 *     place is closed. On a layer without new tracks, all copper of the via is in the area.
 *     The outline must not cross itself or go around two times, as for each shape of geom.h.
 * The radius is that of the copper. Ends with the same group are connected
 * already. The caller gives ends that overlap the same group: the router does not
 * look for that. Groups are numbers from 0 to CP_ROUTE_MAX_GROUPS - 1. The router
 * connects all groups. */
typedef struct {
    CpGeomShape shape;
    uint32_t layers;
    uint32_t group;
} CpRouteEnd;

/* region is the box that the middle lines of new tracks and the middles of new vias never
 * leave, for example the box of the board edge. The copper itself can go beyond it by half of
 * its width: an item prevents that. This copper must also be in the range of geom.h, so the
 * region must be that much smaller than the range. */
typedef struct {
    const CpRouteItem *items;
    uint32_t item_count;
    const CpRouteEnd *ends;
    uint32_t end_count;
    uint32_t layer_count;
    CpBoardBox region;
} CpRouteScene;

/* The sizes and distances for the new copper of one net. width is the width that
 * the router wants. Where there is no space for it, the router uses min_width,
 * and never less. Make them equal for one width. via_size 0 means no new vias.
 * New vias go through all layers. hole_clearance is the distance from the hole of
 * a new via to copper of another net. layers has the layers for new tracks. */
typedef struct {
    uint32_t net;
    int32_t width;
    int32_t min_width;
    int32_t clearance;
    int32_t via_size;
    int32_t via_drill;
    int32_t hole_clearance;
    int32_t hole_to_hole;
    uint32_t layers;
} CpRouteRule;

/* The memory must be aligned for a uint64_t. */
typedef struct {
    void *bytes;
    size_t size;
} CpRouteMemory;

typedef struct {
    CpBoardPoint from;
    CpBoardPoint to;
    int32_t width;
    uint32_t layer;
} CpRouteTrack;

typedef struct {
    CpBoardPoint at;
} CpRouteVia;

typedef enum {
    /* A mistake in the input, or a size above a limit. The router did not start. */
    CP_ROUTE_REFUSED = 0,
    /* All groups are connected. */
    CP_ROUTE_COMPLETE = 1,
    /* At least one connection is missing. */
    CP_ROUTE_PARTIAL = 2
} CpRouteOutcome;

typedef enum {
    CP_ROUTE_REASON_NONE = 0,
    /* Refused: a value of the input is wrong. detail names it. */
    CP_ROUTE_BAD_INPUT = 1,
    /* Refused: the input is above a limit. detail names it. */
    CP_ROUTE_TOO_LARGE = 2,
    /* No track of the smallest width can leave the pad, via or track at which the
     * missing connection starts or ends, on the finest grid. */
    CP_ROUTE_END_CLOSED = 3,
    /* The items close each way on the finest grid. */
    CP_ROUTE_NO_WAY = 4,
    /* All ways in the largest region of the search are closed on the grid of step, but there
     * can be a way outside of it, or to another end of the two groups that is outside of it.
     * This region goes beyond the two nearest ends by eight times their distance, and by at
     * least 32 mm. */
    CP_ROUTE_REGION = 5,
    /* There can be a way, but the search could not find it. Its memory is too small: when
     * step is not 0, all ways are closed on this grid, but there can be a way through a
     * narrow place that only a finer grid has. Or the work is at its limit: then work is not less
     * than work_limit. Or the array for the tracks or vias of the
     * result is full. Or each way that the search found has two vias too near to each
     * other. */
    CP_ROUTE_WORK_LIMIT = 6,
    /* The second calculation refused a route of the search. This is a defect of
     * the router. The route is not in the result. */
    CP_ROUTE_CHECK_FAILED = 7,
    /* The rule closes the way, not an item: the two groups have no layer for tracks in
     * common, and the rule has no via. There is no object in the way. */
    CP_ROUTE_NO_LAYER = 8
} CpRouteReason;

/* The caller sets the arrays and their capacities. work_limit is the largest work of this call,
 * or 0 for CP_ROUTE_WORK. A larger value has no effect. work is the work that was made: a
 * number of steps that does not depend on the computer or its load. It can be larger than the
 * limit: it then also has the next part of the work, which the router did not start. After the
 * limit, the result has the connections that are complete.
 *
 * connections is the number that the net needs: its groups minus 1. missing is
 * the number that it still needs. It is CP_BOARD_NONE when the router did not start.
 *
 * The tracks before partial_track and the vias before partial_via are complete
 * connections. When a connection is missing, those after them are the best part of
 * the shortest one: from one end to the place that is nearest to the other. It
 * can be empty. open_from and open_to are the numbers of an end in each of
 * the two groups.
 *
 * blockers has the objects in the way. It is only an answer when blockers_known is true. The
 * router then ran again on the scene without all items of these objects, and it connected
 * open_from and open_to. The list then has at least one object, with one exception:
 * CP_ROUTE_NO_LAYER. There, the rule closes the way, also on an empty board. The list is one
 * possible set. The search goes through as little of the objects as possible, but when its
 * first set is not sufficient, it adds more objects. The objects of each such search are in the
 * order of the way from one of the two groups to the other.
 *
 * When blockers_known is false, nothing is proved, and there can be objects in the way:
 *   - The list is full, and more_blockers is true. It has the first objects, but not all.
 *   - In each other case the list is empty. The search found no object, for example in an area
 *     that is narrower than min_width, or where each via is too near to another new via. Or
 *     four sets were not sufficient. Or the memory, or the space in tracks and vias after the
 *     copper of this result, is too small for the proof.
 * The proof writes into tracks and vias after track_count and via_count. This copper is not a
 * part of the result.
 *
 * step is the grid of the last new path. When a connection is missing, it is the grid of
 * the search that gave the reason, or 0 when no search did. checked is the number of
 * distances that the second calculation measured. searched is the number of places that
 * all searches took from their queues, also those of the proof for blockers. It is a measure
 * of the work that does not depend on the computer. length is the length of all new tracks. */
typedef struct {
    CpRouteTrack *tracks;
    uint32_t track_capacity;
    CpRouteVia *vias;
    uint32_t via_capacity;
    uint64_t work_limit;

    uint64_t work;
    CpRouteOutcome outcome;
    CpRouteReason reason;
    const char *detail;
    uint32_t track_count;
    uint32_t via_count;
    uint32_t partial_track;
    uint32_t partial_via;
    uint32_t connections;
    uint32_t missing;
    uint32_t open_from;
    uint32_t open_to;
    uint32_t blockers[CP_ROUTE_MAX_BLOCKERS];
    uint32_t blocker_count;
    bool more_blockers;
    bool blockers_known;
    int32_t step;
    int64_t length;
    uint64_t checked;
    uint64_t searched;
} CpRouteResult;

/* Check the scene without its ends, and the rule. Return the reason, and in detail a constant
 * text that names the value. */
CpRouteReason cp_route_scene(const CpRouteScene *scene, const CpRouteRule *rule,
                             const char **detail);

/* The same, and also the ends and the memory. The router does this first. */
CpRouteReason cp_route_input(const CpRouteScene *scene, const CpRouteRule *rule,
                             const CpRouteMemory *memory, const char **detail);

/* Connect the groups of the net. */
CpRouteOutcome cp_route_connect(const CpRouteScene *scene, const CpRouteRule *rule,
                                const CpRouteMemory *memory, CpRouteResult *result);

/* What a new track or via can violate. */
typedef enum {
    /* There is no result: a pointer is NULL, cp_route_scene does not accept the scene or the
     * rule, there is no copper to measure, or no check was made. */
    CP_ROUTE_FAULT_NOT_CHECKED = 0,
    /* All copper was measured, and it has no violation. */
    CP_ROUTE_FAULT_NONE = 1,
    /* A track is not at a multiple of 45 degrees, or it has no length. */
    CP_ROUTE_FAULT_ANGLE = 2,
    /* A track is narrower than min_width. */
    CP_ROUTE_FAULT_WIDTH = 3,
    CP_ROUTE_FAULT_LAYER = 4,
    /* Nearer to an item than permitted. */
    CP_ROUTE_FAULT_CLEARANCE = 5,
    /* The holes of two new vias are too near to each other. */
    CP_ROUTE_FAULT_HOLES = 6,
    /* Outside of the region of the scene. */
    CP_ROUTE_FAULT_REGION = 7,
    /* A distance cannot be measured. */
    CP_ROUTE_FAULT_MEASURE = 8
} CpRouteFault;

/* New copper of one net. */
typedef struct {
    const CpRouteTrack *tracks;
    uint32_t track_count;
    const CpRouteVia *vias;
    uint32_t via_count;
} CpRouteCopper;

/* The first violation. index is the track or via, item the item of the scene,
 * or CP_BOARD_NONE. distance is the measured value and needed the limit, for a
 * width, a clearance and a distance of holes. checked counts the measured
 * distances: with 0, no item was near enough to measure. */
typedef struct {
    CpRouteFault fault;
    bool via;
    uint32_t index;
    uint32_t item;
    int64_t distance;
    int64_t needed;
    uint64_t checked;
} CpRouteCheck;

/* Measure new copper against a scene, without a grid and without data of the
 * search. Return true only when all of it was measured and has no violation: the fault is
 * then CP_ROUTE_FAULT_NONE. It checks the scene and the rule first. Without any copper, the
 * answer is false. A track below the preferred width, but not below min_width, is no
 * violation. It does not look at the connections. */
bool cp_route_check(const CpRouteScene *scene, const CpRouteRule *rule,
                    const CpRouteCopper *copper, CpRouteCheck *check);

#endif
