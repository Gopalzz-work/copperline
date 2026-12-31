#ifndef COPPERLINE_ROUTE_TESTING_H
#define COPPERLINE_ROUTE_TESTING_H

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "route.h"

/* A small board for the tests of the router, and an own check of the result: it uses
 * neither the search nor the functions of the engine for distances. */

enum {
    UM = 1000,
    MM = 1000000,
    TEST_ITEMS = 8192,
    TEST_POINTS = 65536,
    TEST_ENDS = 2048,
    TEST_TRACKS = 4096,
    TEST_VIAS = 512,
    /* The net of the new tracks, and the first of the other nets. */
    OWN = 1,
    OTHER = 100
};

typedef struct {
    CpRouteItem items[TEST_ITEMS];
    CpRouteEnd ends[TEST_ENDS];
    CpBoardPoint points[TEST_POINTS];
    uint32_t point_count;
    CpRouteScene scene;
    CpRouteRule rule;
    CpRouteTrack tracks[TEST_TRACKS + 1];
    CpRouteVia vias[TEST_VIAS + 1];
    CpRouteResult result;
    CpRouteOutcome outcome;
} TestBoard;

extern TestBoard board;
extern int failures;

#define CHECK(condition, text) test_check((condition), (text), __FILE__, __LINE__)

void test_check(bool condition, const char *text, const char *file, int line);

/* An empty board from (0, 0), with a width and distance of 200 um, and a via of
 * 600 um with a drill of 300 um. */
void board_start(int32_t width, int32_t height, uint32_t layers);
CpBoardPoint at(int32_t x, int32_t y);
CpGeomShape shape_of(const CpBoardPoint *points, uint32_t count, int32_t radius, bool filled);
/* Add an item, and return its number. The object has the same number. */
uint32_t add_item(CpRouteKind kind, uint32_t net, uint32_t layers, CpGeomShape shape);
void add_end(uint32_t group, uint32_t layers, CpGeomShape shape);
/* A rectangle around a center. A pad of OWN is also an end of the group. */
uint32_t add_pad(uint32_t net, uint32_t group, CpBoardPoint center, CpBoardPoint size,
                 uint32_t layers);
uint32_t add_track(uint32_t net, uint32_t group, CpBoardPoint from, CpBoardPoint to,
                   uint32_t layer);
/* A box of copper of another net. */
uint32_t add_block(CpBoardPoint low, CpBoardPoint high, uint32_t layers);
/* A box without copper, tracks and vias. */
uint32_t add_wall(CpBoardPoint low, CpBoardPoint high, uint32_t layers);

/* Route each board in another direction: with the last corner and the last layer first, or with
 * x and y exchanged. The test sees the board and the result in the usual direction. */
typedef enum {
    TURN_NONE = 0,
    TURN_AROUND = 1,
    TURN_MIRROR = 2
} TestTurn;

extern TestTurn board_turn;

/* Route the board with memory_size bytes of memory. */
extern size_t memory_size;
/* The limit of the work, or 0 for the usual one. */
extern uint64_t work_limit;
void route_board(void);
void route_board_with(uint32_t tracks, uint32_t vias);
/* Fill the memory of the router with a pattern, and look if it is still there. */
void memory_fill(void);
bool memory_is_filled(void);
/* Look at the result: the clearances, the angles, the widths, and that complete means
 * that all groups are connected. Return true when everything is correct. */
bool result_is_correct(void);
/* The number of ends of the scene that the new copper connects to the first one. */
uint32_t connected_ends(uint32_t tracks, uint32_t vias);
/* After connected_ends or result_is_correct: are two ends of the scene connected? */
bool are_connected(uint32_t first, uint32_t second);

/* A complete search on a grid of points, with a small additional distance. Return
 * true when it finds no way between ends that are not connected. */
bool no_way_is_real(void);

/* Take the objects in the way off the board, and route it again. Return true when the missing
 * connection then has a way, or when the list is empty for a permitted reason. */
bool blockers_are_real(void);

/* The distance between a line without a width and a shape with its radius, by the test. */
double test_space(CpBoardPoint from, CpBoardPoint to, const CpGeomShape *shape);

/* The clearances of one new track or via to all items, by the test. */
bool test_track_keeps(const CpRouteTrack *track);
bool test_via_keeps(CpBoardPoint via);

/* A board of 12 x 12 mm with random items and ends. */
void random_board(uint64_t seed);

/* A repeatable random number below a limit. */
void random_start(uint64_t seed);
int32_t random_below(int32_t limit);

void test_ends_of_net(void);
void test_failed_nets(void);
void test_measured_copper(void);
void test_inner_parts(void);
void test_narrow_ways(void);
void test_sizes(void);
void test_work(void);
void test_speed(void);
void test_other_connections(void);
void test_object_lists(uint64_t first, uint64_t last);
void test_random_boards(uint64_t first, uint64_t last);
void test_same_everywhere(void);

#endif
