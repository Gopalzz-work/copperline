#ifndef COPPERLINE_ROUTE_OWN_TESTING_H
#define COPPERLINE_ROUTE_OWN_TESTING_H

#include "../src/route_move.h"
#include "../src/route_move_inner.h"
#include "route_board_testing.h"

/* A board with a record of own tracks. The text of the board is in the workspace of
 * route_board_testing.h, and the text of the record is in record_text. */

#define WALL(from, to, end) TRACK(from, to, "0.25", "F.Cu", "W", UUID(end))
#define PADS(ref, net, first, second) "(footprint \"T:P\" (layer \"F.Cu\") (at 0 0)" \
    " (property \"Reference\" \"" ref "\" (at 0 0) (layer \"F.SilkS\"))" \
    SMD("1", first, "1 1", net) SMD("2", second, "1 1", net) ")"
/* A connects two pads from left to right, and B two pads from top to bottom. With the walls beside
 * the pads of A, a straight track of A closes each way of B on the front. A can also go around B. */
#define CROSS PADS("RA", "A", "5 8", "15 8") PADS("RB", "B", "10 3", "10 13") \
    WALL("0.6 8", "3.9 8", "01") WALL("16.1 8", "19.4 8", "02")
/* No way for A around B. */
#define CLOSED CROSS WALL("10 0.6", "10 1.9", "03") WALL("10 14.1", "10 15.4", "04")

enum {
    RECORD_CAP = 262144,
    TASKS = 16
};

extern char record_text[RECORD_CAP];
extern size_t record_len;
extern CpRouteRecord record;
extern CpRouteOwn own;
extern CpRoutePlan plan;
extern CpRouteTask tasks[TASKS];
extern CpRoutePlanOptions plan_options;
/* The memory of the plan. A test can make a part smaller. */
extern CpRoutePlanMemory plan_memory;

/* Fill all memory of the plan with one value. A result must not depend on it. */
void fill_memory(int value);

/* Open a board without a record. */
bool start_board(const char *body);
/* Read the record and the own tracks for the board now. An empty text is no file. */
bool read_own(void);
/* The number of own objects of a net. */
uint32_t own_of(const char *net);

/* A task for a net on the front only and without vias, or on all layers. */
CpRouteTask front_task(const char *net);
CpRouteTask any_task(const char *net);
/* Route the tasks. The board does not change. */
bool run_tasks(uint32_t count);
/* The memory for the new record. A test can make it smaller. */
extern size_t record_space;
extern CpBoardBatch plan_batch;
/* Make the batch of the plan. count is the number of its edits. */
bool make_batch(uint32_t *count);
/* Put the plan on the board, and make the new record. Read both again. */
bool apply_plan(void);
/* Make the new record from the last batch. apply_plan does this too. */
bool make_record(void);
/* All steps for one net. True when it is complete. */
bool route_own(const char *net);

/* Keep the text of the board, and see if the plan has no edit. */
extern char kept_text[TEXT_CAP];
extern size_t kept_len;
void keep_text(void);
bool is_unchanged(void);
/* A person changes the text of the board one time, or adds objects at its end. Then the own objects are
 * read again. */
bool person(const char *from, const char *to);
bool add_text(const char *text);

/* The state of a net on the board now, from a check without new copper. */
CpRouteBoardAnswer state_of(const char *net);
bool is_complete(const char *net);

void test_records(void);
void test_own(void);
void test_views(void);
void test_moves(void);
void test_move_requests(void);
void test_move_chains(void);
void test_move_limits(void);
void test_move_counts(void);
/* through is the option through_zones. */
void test_move_zones(bool through);
void test_move_cuts(void);
void test_move_answers(void);
void test_random_moves(uint32_t first_seed);

/* "list" prints the own objects of a project directory. "preview" routes nets and makes a preview with
 * the board and its record, and "apply" also applies it in one transaction. The words are "net=NAME", or a
 * setting for the next nets: "width=NM", "min=NM", "layers=BITS", "no_vias=1", "via_in_pad=1" and
 * "pads=COUNT". "through=1", "limit=STEPS" and "opens=COUNT" are for the complete board. */
int route_project(int argc, char **argv);

#endif
