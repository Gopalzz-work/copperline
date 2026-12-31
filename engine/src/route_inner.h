#ifndef COPPERLINE_ROUTE_INNER_H
#define COPPERLINE_ROUTE_INNER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "geom.h"
#include "geom_math.h"
#include "route.h"

/* Internal parts of the router.
 *
 *   route_input.c   check the input
 *   route_space.c   distances between a line and the items near it
 *   route_grid.c    the grid of one search, and the points that items close
 *   route_link.c    the ways from a pad between the points of the grid
 *   route_search.c  the search for the cheapest way
 *   route_rest.c    the costs from each place to the goal around the items
 *   route_flood.c   the proof that a group has no way out of a place
 *   route_path.c    make a line of the way, and make it shorter
 *   route_check.c   the second calculation
 *   route_pairs.c   the groups of the net and the distances between them
 *   route_try.c     the grids for one connection, and the copper of a path
 *   route_why.c     the best part and the objects in the way
 *   route.c         connect all groups
 */

enum {
    /* Directions in steps of 45 degrees: 0 is to the right, 2 is down. */
    CP_ROUTE_DIRECTIONS = 8,
    /* A state without a direction: at the start, and after a via. */
    CP_ROUTE_FREE = 8,
    CP_ROUTE_STATES = 9,
    /* The cost of one step. 17/12 is the diagonal of a square with an error of
     * 0.2 %. */
    CP_ROUTE_STEP_COST = 12,
    CP_ROUTE_DIAGONAL = 17,
    /* A track of min_width costs this many times more than one of width. */
    CP_ROUTE_NARROW_FACTOR = 3,
    /* In the search for the objects in the way, a step through an item or a via on an
     * item costs this many times more. */
    CP_ROUTE_BLOCKED_FACTOR = 40,
    CP_ROUTE_CLOSED_VIA_FACTOR = 5,
    /* The same for items that the caller can move. */
    CP_ROUTE_MOVED_FACTOR = 4,
    CP_ROUTE_MOVED_VIA_FACTOR = 2,
    /* The cost of a corner and of a via, as a length. */
    CP_ROUTE_BEND_NM = 150000,
    CP_ROUTE_VIA_NM = 2500000,
    CP_ROUTE_FINEST_NM = 25000,
    CP_ROUTE_MAX_LINKS = 65536,
    /* The longest way between a pad and the grid, in steps. */
    CP_ROUTE_LINK_STEPS = 64,
    CP_ROUTE_MAX_ROOTS = 65536,
    CP_ROUTE_MAX_VERTICES = 16384,
    CP_ROUTE_NO_DIRECTION = 255,
    /* Marks in the planes of a grid. The four lines from a point of the grid to
     * the right, down and between them have the bits from CP_ROUTE_LINE. */
    CP_ROUTE_POINT_CLOSED = 1,
    CP_ROUTE_LINE = 2,
    /* A via cannot be here, because a new via of this call is too near. No object that is in
     * the way can change that. */
    CP_ROUTE_NO_VIA = 2,
    CP_ROUTE_GOAL_HERE = 1,
    CP_ROUTE_GOAL_LINK = 2,
    CP_ROUTE_START_HERE = 4,
    /* cp_route_flood was at this place. */
    CP_ROUTE_REACHED = 8,
    CP_ROUTE_START_LINK = 16,
    CP_ROUTE_AREA_HERE = 32,
    /* The number of times that a path can change because its own vias are too near. */
    CP_ROUTE_HOLE_TRIES = 8,
    CP_ROUTE_MAX_NEW_HOLES = 1024,
    CP_ROUTE_MAX_NEW_ENDS = 4096
};

/* What the new copper is. */
typedef enum {
    CP_ROUTE_USE_NARROW = 0,
    CP_ROUTE_USE_WIDE = 1,
    CP_ROUTE_USE_VIA = 2
} CpRouteUse;

/* A straight line of new copper, or a via with both points equal. */
typedef struct {
    CpGeomSide line;
    uint32_t layer;
    CpRouteUse use;
} CpRouteProbe;

/* A part of the memory of the caller. */
typedef struct {
    unsigned char *bytes;
    size_t size;
    size_t used;
    bool full;
} CpRouteArena;

/* The items near the region of a search, in squares of equal size. first has the
 * position of the first item of each square in list, and one more. */
typedef struct {
    CpBoardBox region;
    int32_t size;
    int32_t columns;
    int32_t rows;
    uint32_t *first;
    uint32_t *list;
    uint32_t list_count;
} CpRouteBins;

/* The sides of the outline of an item in horizontal strips: see route_strips.c. first has the
 * position of the first side of each strip in list, and one more. */
typedef struct {
    uint32_t item;
    uint32_t count;
    int64_t top;
    int64_t height;
    uint32_t *first;
    uint32_t *list;
} CpRouteStrips;

/* Two numbers of strips. */
typedef struct {
    uint32_t first;
    uint32_t last;
} CpRouteRows;

/* One search area. A plane has one byte for each point of the grid, and for each
 * slot. A slot is a layer that this net uses. */
typedef struct {
    CpBoardPoint origin;
    int32_t step;
    int32_t columns;
    int32_t rows;
    uint32_t points;
    uint32_t slot_count;
    uint8_t layer_of[CP_ROUTE_MAX_LAYERS];
    /* The slots on which new tracks are permitted. */
    uint32_t track_slots;
    /* The sides of the grid where the board goes on: bit 0 is the right side, 1 the
     * bottom, 2 the left side and 3 the top. */
    uint32_t open_sides;
    uint8_t *narrow;
    uint8_t *wide;
    uint8_t *via;
    /* The places of narrow and via that are closed by an item that the caller cannot move.
     * They are only different in a search through the items. */
    uint8_t *fixed;
    uint8_t *fixed_via;
    uint8_t *goal;
    int16_t *turns;
} CpRouteGrid;

/* A way between an end and a point of the grid: from the end in the direction
 * out to the corner, and from there in the direction in to the point. layer is that of
 * the end. When it is not the layer of the slot, the way starts with a via at the end. */
typedef struct {
    CpBoardPoint at;
    CpBoardPoint corner;
    uint32_t point;
    uint32_t cost;
    uint32_t end;
    uint8_t slot;
    uint8_t layer;
    uint8_t out;
    uint8_t in;
    bool narrow;
    bool closed;
} CpRouteLink;

/* A start of the search. f is the cost with the smallest possible cost of the rest. */
typedef struct {
    uint32_t f;
    uint32_t state;
    uint32_t cost;
} CpRouteRoot;

typedef struct {
    uint32_t state;
    uint32_t next;
} CpRouteEntry;

/* A corner of a line. width is that of the track that ends here. A via is two
 * corners at one position on different layers. */
typedef struct {
    CpBoardPoint at;
    uint32_t layer;
    int32_t width;
} CpRouteVertex;

typedef enum {
    CP_ROUTE_FOUND = 0,
    /* All ways are closed. */
    CP_ROUTE_SEARCH_CLOSED = 1,
    /* The same, but a larger region can have a way: the search reached the edge of
     * its region, or an end is outside. */
    CP_ROUTE_SEARCH_EDGE = 2,
    CP_ROUTE_SEARCH_FULL = 3,
    /* There is no way to start or to end. */
    CP_ROUTE_SEARCH_NO_START = 4
} CpRouteFind;

/* The best way so far. state is the last state, and link the way from there to the
 * end, or CP_BOARD_NONE. */
typedef struct {
    uint32_t cost;
    uint32_t state;
    uint32_t link;
} CpRouteBest;

typedef struct {
    uint32_t *cost;
    uint8_t *from;
    /* The smallest cost from each point to the goal on an empty board, or UINT32_MAX when the
     * search did not reach the point. */
    uint32_t *rest;
    /* The smallest cost from each place of the grid to the goal around the items. It is only
     * used with exact. A place with a larger cost than beyond costs at least beyond. */
    uint32_t *around;
    uint32_t beyond;
    bool exact;
    /* The search ends at this place, or CP_BOARD_NONE. */
    uint32_t target;
    uint32_t state_count;
    CpRouteEntry *entries;
    uint32_t entry_count;
    uint32_t entry_used;
    uint32_t entry_free;
    uint32_t *buckets;
    uint32_t current;
    uint32_t queued;
    /* The queue gives no entry with this f or a larger one. */
    uint32_t stop;
    /* The costs of the last search have this number in their upper bits. */
    uint32_t stamp;
    CpRouteRoot *roots;
    uint32_t root_count;
    CpRouteLink *links;
    uint32_t link_count;
    /* The links of the goal are after those of the start. */
    uint32_t goal_links;
    CpBoardBox goals[CP_ROUTE_DIRECTIONS];
    uint32_t goal_count;
    bool edge_reached;
    bool full;
    CpRouteBest best;
    /* The state that is nearest to the goal. */
    uint32_t near_state;
    uint32_t near_distance;
    uint32_t bend_cost;
    uint32_t via_cost;
} CpRouteSearch;

/* All data of one call. */
typedef struct {
    const CpRouteScene *scene;
    const CpRouteRule *rule;
    CpRouteArena arena;
    /* The box of each item. */
    CpBoardBox *boxes;
    /* The large outlines of the scene, with rising numbers of their items. */
    CpRouteStrips *strips;
    uint32_t strip_count;
    /* New vias of this call: their holes are items. */
    CpRouteItem *holes;
    CpBoardPoint *hole_points;
    uint32_t hole_count;
    /* The holes from this number belong to a path that was refused, because another of
     * its vias was too near. A new via can be exactly there, but not near it. */
    uint32_t first_anchor;
    /* The ends of the scene, and then the new tracks and vias. */
    CpRouteEnd *ends;
    CpBoardPoint *end_points;
    uint32_t end_count;
    uint32_t end_capacity;
    /* New copper is not in the list of the ends, because the list was full. So a search does
     * not show any more that there is no way. */
    bool left_out;
    uint32_t groups[CP_ROUTE_MAX_GROUPS];
    CpBoardBox *end_boxes;
    /* The distance between each two groups, with a row for each group. */
    double *between;
    /* The arena before the data of one search. */
    size_t mark;
    CpRouteBins bins;
    CpRouteGrid grid;
    CpRouteSearch search;
    /* One bit for each group: the starts and goals of the search. */
    uint64_t starts;
    uint64_t goals;
    /* Each connected set of groups has one bit, that of the group with its number in
     * groups. */
    uint64_t open;
    /* The groups that a complete search found to be closed. */
    uint64_t dead;
    /* Why the search from a group found no way, and the step for the result. */
    CpRouteReason why[CP_ROUTE_MAX_GROUPS];
    int32_t why_step[CP_ROUTE_MAX_GROUPS];
    /* The largest distance of a pair for which a search from this group found no way, or a
     * negative value. */
    double tried_at[CP_ROUTE_MAX_GROUPS];
    /* New copper can give a closed group a way when it is near this box of the places that the
     * group can reach. */
    CpBoardBox dead_box[CP_ROUTE_MAX_GROUPS];
    /* Search through closed points at a higher cost. */
    bool through;
    /* The scene has items that the caller can move. */
    bool movable;
    /* Search for the place that is nearest to the goal, also when the goal is closed. */
    bool nearest;
    /* The end of the last search. */
    CpRouteFind find;
    /* The next grid is for cp_route_flood: it has no plane for tracks of width. */
    bool flood;
    /* The group at the start of the last path, and the end at which it stops. */
    uint32_t start_group;
    uint32_t reached;
    CpRouteVertex *path;
    uint32_t path_count;
    CpRouteVertex *draft;
    CpRouteVertex *kept;
    uint32_t kept_count;
    uint32_t kept_reached;
    CpRouteResult *result;
} CpRouteRun;

/* Two sets of groups that are not connected, with the numbers of their nearest ends
 * and the nearest places on them. */
typedef struct {
    uint32_t from;
    uint32_t to;
    double distance;
    uint32_t from_end;
    uint32_t to_end;
    CpBoardPoint from_at;
    CpBoardPoint to_at;
} CpRoutePair;

/* How far a search goes around a pair, and the number of its grid. */
typedef struct {
    uint8_t grid;
    uint8_t reach;
} CpRouteTry;

enum {
    CP_ROUTE_GRIDS = 3,
    CP_ROUTE_REACHES = 3
};

/* ---- route_strips.c ---------------------------------------------------- */

/* Make the strips of all large outlines, as far as there is memory for them. */
void cp_route_make_strips(CpRouteRun *run);
/* The strips of an item, or NULL. */
const CpRouteStrips *cp_route_strips_of(const CpRouteRun *run, uint32_t index);
/* The strips that a box with this margin touches. */
CpRouteRows cp_route_strip_rows(const CpRouteStrips *strips, const CpBoardBox *box, int64_t margin);

/* ---- route_space.c ----------------------------------------------------- */

/* Count work, and look if there is work left. Without it, each search stops, and it shows
 * nothing. */
void cp_route_spend(const CpRouteRun *run, uint64_t steps);
bool cp_route_has_work(const CpRouteRun *run);

void *cp_route_reserve(CpRouteArena *arena, size_t count, size_t size);

/* The number of items, with the holes of new vias. */
uint32_t cp_route_items(const CpRouteRun *run);
const CpRouteItem *cp_route_item(const CpRouteRun *run, uint32_t index);

/* Is this item the place of a via that was refused? */
bool cp_route_is_anchor(const CpRouteRun *run, uint32_t index);

/* The distance that the middle of new copper needs from the edge of an item, or
 * a negative value when the item does not close anything for it. */
double cp_route_reach(const CpRouteRule *rule, const CpRouteItem *item, CpRouteUse use);

/* Measure from copper to an item: 0 when they touch. needed is the distance that the middle line of the
 * copper needs. For the opening of an arc that is not closed at this distance, gap is CP_ROUTE_NO_ITEM.
 * Only this function and cp_route_reach know that rule, so measure to an item only with one of them.
 * Copper that touches other copper is a different question: is_solid leaves out each opening. */
#define CP_ROUTE_NO_ITEM ((int64_t)1 << 40)
CpGeomStatus cp_route_item_gap(const CpGeomShape *copper, const CpRouteItem *item, double needed, int64_t *gap);

/* The largest distance at which an item closes something, or -1 for none. */
int64_t cp_route_farthest(const CpRouteRule *rule, const CpRouteItem *item);

/* Is a line or a point nearer than reach to a shape without its radius? */
bool cp_route_is_beside(CpGeomSide line, const CpGeomShape *shape, double reach);
/* The distance from a point to a shape without its radius: 0 in a filled shape. */
double cp_route_point_gap(CpBoardPoint point, const CpGeomShape *shape);
bool cp_route_inside(CpBoardPoint point, const CpGeomShape *shape);

/* Is this distance too small? */
bool cp_route_too_near(double gap, double needed);

/* Put the items near a region in squares. */
bool cp_route_bins(CpRouteRun *run, CpBoardBox region);
/* Is the new copper far enough from all items? It is false outside of the region. */
bool cp_route_is_clear(const CpRouteRun *run, const CpRouteProbe *probe);
/* Is a new via too near to another new via of this call? */
bool cp_route_near_hole(const CpRouteRun *run, CpBoardPoint at);
/* Add the objects of all items that are too near to the list of the result. */
void cp_route_add_blockers(CpRouteRun *run, const CpRouteProbe *probe);

/* ---- route_grid.c ------------------------------------------------------ */

/* The position of a point of the grid. */
CpBoardPoint cp_route_at(const CpRouteGrid *grid, uint32_t point);

/* Prepare the grid with all closed points. run->grid has the origin, the step and
 * the size. */
bool cp_route_grid_fill(CpRouteRun *run);

/* Is the end in one of these groups? */
bool cp_route_in_groups(const CpRouteRun *run, const CpRouteEnd *end, uint64_t groups);

/* Mark the points of the grid on the tracks and areas of the start and the goal. */
void cp_route_grid_goals(CpRouteRun *run);

/* Is the point on this line or area of the end? */
bool cp_route_on_end(const CpRouteRun *run, const CpRouteEnd *end, const CpRouteVertex *vertex);

/* Is a place of the grid open for a track or for a via, so that new copper can start or end
 * there on a track or area of the net? place is the number of the point in its slot. */
bool cp_route_can_end(const CpRouteRun *run, uint32_t place);

/* ---- route_link.c ------------------------------------------------------ */

/* Find the ways between all pads and vias of the groups and the grid. */
void cp_route_links(CpRouteRun *run, uint64_t groups);

/* The direction from one point to another, or CP_ROUTE_NO_DIRECTION when it is not at a
 * multiple of 45 degrees. */
uint8_t cp_route_direction(CpBoardPoint from, CpBoardPoint to);
/* The number of steps of 45 degrees between two directions, 0 to 4. FREE has no
 * angle to another direction. */
uint32_t cp_route_turn(uint8_t first, uint8_t second);
/* The length of a line of the grid directions, as a cost: rounded down. */
uint32_t cp_route_cost(const CpRouteGrid *grid, int64_t dx, int64_t dy);

/* ---- route_search.c ---------------------------------------------------- */

bool cp_route_search_memory(CpRouteRun *run);
/* Search from the start groups to the nearest goal group. */
CpRouteFind cp_route_search(CpRouteRun *run);

/* The smallest cost of the tracks from a point to the goal on an empty board. It also says
 * that the search reached this point. */
uint32_t cp_route_straight(CpRouteRun *run, uint32_t point);
/* The queue of numbers, with the lowest f first. */
void cp_route_clear_queue(CpRouteSearch *search);
void cp_route_push(CpRouteSearch *search, uint32_t number, uint32_t f);
bool cp_route_pop(CpRouteSearch *search, uint32_t *number);
/* The cost of one step of a track from a point to the next one, or 0 when it is closed. place
 * is the first place of the slot. */
uint32_t cp_route_step_cost(const CpRouteRun *run, uint32_t place, uint32_t point,
                            uint32_t direction, uint32_t next);
/* The cost of a via, or 0 when it is closed. */
uint32_t cp_route_via_cost(const CpRouteRun *run, uint32_t point);

/* The next point of the grid in a direction. Return false at the edge, and set
 * edge_reached when the board goes on there. */
bool cp_route_next(CpRouteRun *run, uint32_t point, uint32_t direction, uint32_t *next);
/* Is the line from a point in this direction closed? next is its other end. */
bool cp_route_line_closed(const uint8_t *plane, uint32_t point, uint32_t direction,
                          uint32_t next);

/* The parts of a state on the way, and the state before it. */
typedef struct {
    uint32_t point;
    uint32_t before;
    uint8_t slot;
    uint8_t direction;
    bool narrow;
    /* The way starts here. link is the link to this place, or CP_BOARD_NONE. */
    bool root;
    uint32_t link;
} CpRouteStep;

CpRouteStep cp_route_step(const CpRouteRun *run, uint32_t state);

/* ---- route_rest.c ------------------------------------------------------ */

/* Measure search.around from the goal, or from search.target. Return false when no start has a
 * way to it. */
bool cp_route_measure(CpRouteRun *run);
/* Visit all places that new copper can reach from the start, and set edge_reached. Return the
 * place that is nearest to the goal on an empty board. */
uint32_t cp_route_reach_all(CpRouteRun *run);

/* ---- route_flood.c ----------------------------------------------------- */

/* Show that the start groups have no way out of the grid and to a goal. The answer
 * CP_ROUTE_SEARCH_EDGE shows nothing: there can be a way. All ends of the start groups must
 * be in the region of the grid. */
CpRouteFind cp_route_flood(CpRouteRun *run);

/* ---- route_path.c ------------------------------------------------------ */

/* Make the path to a state, and then through a link. Return false when it has too
 * many corners. */
bool cp_route_path(CpRouteRun *run, const CpRouteBest *last);
/* Make a path of one via in the middle of a pad of the group, to an end of another group under
 * it. Such a place can be beside each grid. Return false when there is none. It needs the
 * squares of route_space.c. */
bool cp_route_direct(CpRouteRun *run, uint32_t group);
/* Make the path shorter, with fewer corners and as wide as possible. */
void cp_route_shorten(CpRouteRun *run);
/* The cost of the path as a length, with its corners and vias. */
double cp_route_path_cost(const CpRouteRun *run);

/* ---- route_pairs.c ----------------------------------------------------- */

/* Prepare the groups and the distances between them. */
void cp_route_groups(CpRouteRun *run);
/* The number of sets that are not connected. */
uint32_t cp_route_open_count(const CpRouteRun *run);
/* The length of the shortest line at multiples of 45 degrees between two ends, with
 * the cost of a via when they have no layer in common. */
double cp_route_end_distance(const CpRouteRun *run, uint32_t first, uint32_t second);
/* The nearest ends of the pair have no layer in common, and the rule has no via. */
bool cp_route_has_no_layer(const CpRoutePair *pair);
/* Set the ends of the two sets of the pair that are nearest to each other. Use only
 * the first count ends. */
void cp_route_nearest_ends(const CpRouteRun *run, uint32_t count, CpRoutePair *pair);
/* The two nearest sets. With only_new, none of them is closed, and at least one had no search
 * for ends that are so far away. The search starts at from. */
bool cp_route_pair(const CpRouteRun *run, bool only_new, CpRoutePair *pair);
/* The pair of the sets of these two groups. */
void cp_route_pair_of(const CpRouteRun *run, uint32_t from, uint32_t to, CpRoutePair *pair);
/* The same pair with the start and the goal exchanged. */
CpRoutePair cp_route_turn_around(const CpRoutePair *pair);
void cp_route_join(CpRouteRun *run, uint32_t group, uint32_t other);
/* The search for this pair found no way, but the start is not closed. */
void cp_route_set_tried(CpRouteRun *run, const CpRoutePair *pair, CpRouteReason reason);
/* Add new copper to a group. The end has 1 or 2 points. */
void cp_route_add_end(CpRouteRun *run, const CpRouteEnd *end);
/* New copper can be on the pads of another group without an end there. Connect the
 * first two groups with such copper. Return false when there are none. */
bool cp_route_touch(CpRouteRun *run);
/* Add the hole of a new via. Return false when there are too many. */
bool cp_route_add_hole(CpRouteRun *run, CpBoardPoint at);
/* The number of the first corner of the path at a via that is too near to a later via of the
 * path, or 0 when there is none. */
uint32_t cp_route_near_via(const CpRouteRun *run);

/* ---- route_try.c ------------------------------------------------------- */

/* Make the grid and search once. */
CpRouteFind cp_route_attempt(CpRouteRun *run, const CpRoutePair *pair, CpRouteTry try);
/* Find the path for one connection, from one of the groups of the pair to the nearest
 * group. When there is none, why and dead of the run have the reason. */
CpRouteReason cp_route_find(CpRouteRun *run, const CpRoutePair *pair);
/* Write the path into the result and measure it. On a fault, the result does not get
 * the path. */
CpRouteFault cp_route_put(CpRouteRun *run, CpRouteCheck *check);

/* ---- route.c ------------------------------------------------------------ */

/* Set the result of a refused call. The arrays and the limit of the work stay. */
void cp_route_clear(CpRouteResult *result);

/* Reserve the memory that stays for all connections, copy the ends and prepare the groups. The
 * run has its scene, rule, result and arena. Return false when the memory is too small. */
bool cp_route_start(CpRouteRun *run);
/* Connect all groups, or stop when these two are connected. Two equal numbers mean all. */
void cp_route_connect_groups(CpRouteRun *run, uint32_t first, uint32_t second);
/* Does the path start on copper of its start group, and end on copper of another group, and
 * does each piece touch the piece before it? */
bool cp_route_is_joined(const CpRouteRun *run);

/* ---- route_why.c ------------------------------------------------------- */

/* Why the group has no way. A reason that says that there is none is only valid while the
 * group is closed. In each other case, the answer is CP_ROUTE_WORK_LIMIT. */
CpRouteReason cp_route_reason(const CpRouteRun *run, uint32_t group);
/* Complete the result when a connection is missing. */
void cp_route_explain(CpRouteRun *run);

#endif
