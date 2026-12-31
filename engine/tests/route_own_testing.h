#ifndef COPPERLINE_ROUTE_OWN_TESTING_H
#define COPPERLINE_ROUTE_OWN_TESTING_H

#include "../src/route_move.h"
#include "../src/route_move_inner.h"
#include "route_board_testing.h"

/* A board with a record of own tracks. The text of the board is in the workspace of
 * route_board_testing.h, and the text of the record is in record_text. */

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

/* The state of a net on the board now, from a check without new copper. */
CpRouteBoardAnswer state_of(const char *net);

void test_records(void);
void test_own(void);
void test_views(void);
void test_moves(void);
void test_move_limits(void);
void test_random_moves(void);

/* "list" prints the own objects of a project directory. "preview" routes nets and makes a preview with
 * the board and its record, and "apply" also applies it in one transaction. The words are "net=NAME", or a
 * setting for the next nets: "width=NM", "min=NM", "layers=BITS", "no_vias=1", "via_in_pad=1" and
 * "pads=COUNT". "through=1" and "limit=STEPS" are for the complete board. */
int route_project(int argc, char **argv);

#endif
