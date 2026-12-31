#ifndef COPPERLINE_ROUTE_MOVE_H
#define COPPERLINE_ROUTE_MOVE_H

#include <stdbool.h>
#include <stdint.h>
#include "board_batch.h"
#include "board_index.h"
#include "dsn_board.h"
#include "route_board.h"
#include "route_own.h"
#include "route_record.h"
#include "route_view.h"
#include "status.h"

/* Route nets of a board, and move the own tracks of the router that are in the way.
 *
 *     cp_route_record_load(&record, &place, &memory, hash)
 *     cp_route_own_find(&record, &index, &memory, &own, &error)
 *     cp_route_plan_run(&plan, &source, &options, &memory, tasks, count, &error)
 *     cp_route_plan_edits(&plan, &edits, &error)            for cp_board_batch_plan
 *     cp_route_plan_record(&plan, &batch, name, &memory, &next, &error)
 *     cp_route_record_write(&next, &sink)                   the text of the new record
 *     cp_board_save_preview(...) with this text             both files in one transaction
 *
 * The router deletes only tracks and vias that route_own.h accepts. It never changes another
 * object. An own net that is in the way of a requested net is removed as one unit and routed again
 * with its requests from the record. All its connections must be certain before: an own net that is
 * open here stays, because KiCad can see a connection in it that the check does not see. The change stays only when all of this is true:
 *   - the check of route_board.h accepts all new and moved copper together with the board,
 *   - for each net of the board, no more connections are missing than before, and two pads that
 *     were connected are still connected,
 *   - there is no new doubt for the board (CpRouteDoubt),
 *   - the requested net has fewer missing connections.
 * If not, all tracks are as before. The same is true for new copper without a move.
 *
 * With nothing own, this is the same as cp_route_board_run for each task, but copper that brings a
 * doubt is not kept.
 *
 * The same board, record and tasks give the same result. A step that is above a limit moves nothing.
 * As for route_board.h, fill the zones and run the DRC of KiCad after the edits. */

enum {
    /* The number of nets that one change can remove. */
    CP_ROUTE_MOVE_NETS = 24,
    /* The number of changes for one task. */
    CP_ROUTE_MOVE_ROUNDS = 8,
    /* The number of times that one call can read the board again. */
    CP_ROUTE_MOVE_OPENS = 512
};

/* The usual limit of the work for one task: some searches of CP_ROUTE_WORK. */
#define CP_ROUTE_MOVE_WORK (4ULL * (uint64_t)CP_ROUTE_WORK)

typedef struct {
    const CpBoardIndex *index;
    const CpDsnRules *rules;
    /* The record and its own tracks on this board. */
    const CpRouteRecord *record;
    const CpRouteOwn *own;
} CpRoutePlanSource;

typedef struct {
    CpRouteBoardOptions board;
    /* As in CpDsnBoardRequest. */
    const bool *reserved;
    CpBoardLayerSet routed_layers;
    /* The largest work for one task with all its changes, or 0 for CP_ROUTE_MOVE_WORK. */
    uint64_t work_limit;
} CpRoutePlanOptions;

/* All memory of a call. Each part must be aligned for a uint64_t. view needs about 150 bytes for each
 * track, via and net item, and plan about 200 bytes for each new track. For the other
 * parts, see dsn_board.h and route_board.h. */
typedef struct {
    CpRouteMemory view;
    CpDsnMemory job;
    CpRouteMemory board;
    CpRouteMemory scratch;
    CpRouteMemory plan;
    CpRouteTrack *tracks;
    uint32_t track_capacity;
    CpRouteVia *vias;
    uint32_t via_capacity;
} CpRoutePlanMemory;

/* One net to route. The caller sets net. The other fields are the result.
 *   outcome, reason: those of the last search for this net.
 *   answer: the state of the net after the last check of all copper. Only this says if the net is
 *     connected.
 *   added: the plan has new copper for this request.
 *   moved: the number of other nets that were moved for it.
 *   blockers: the objects in the way in the last search. They were there at that moment. For
 *     CP_ROUTE_ON_NEW, ref.index is the net. The list is an answer only with blockers_known.
 *   error: why the net was refused. */
typedef struct {
    CpRouteBoardNet net;
    CpRouteOutcome outcome;
    CpRouteReason reason;
    CpRouteBoardAnswer answer;
    bool added;
    uint32_t moved;
    CpRouteObject blockers[CP_ROUTE_MAX_BLOCKERS];
    uint32_t blocker_count;
    bool blockers_known;
    CpError error;
} CpRouteTask;

/* New copper of the plan. request is the route of the record, or the number of the task plus the
 * number of routes. minimum is the smallest width of the request. */
typedef struct {
    CpRouteNew copper;
    uint32_t request;
    int32_t minimum;
} CpRoutePlanned;

/* What the check found for the complete board. parts has one entry for each pad of the index. */
typedef struct {
    uint32_t *open;
    uint32_t *alone;
    uint32_t *parts;
    uint32_t near_vias;
    uint32_t near_rings;
} CpRouteFacts;

/* A request of the record or of a task. */
typedef struct {
    CpRouteBoardNet net;
    /* It can run again: all its names are on the board one time, and it has own copper. */
    bool usable;
} CpRouteRequest;

/* The tracks, vias and copper of one state of the plan. */
typedef struct {
    bool *no_tracks;
    bool *no_vias;
    CpRoutePlanned *copper;
    uint32_t count;
} CpRouteStand;

/* work is the board of the last state, and done is true after a successful call. The other fields are
 * internal. The structure is large: give it static storage. */
typedef struct {
    bool done;
    /* The nets that were moved: one entry for each net of the index. */
    bool *moved;
    uint32_t moved_count;
    uint64_t steps;
    uint64_t task_steps;
    uint32_t opens;

    CpRouteBoard work;
    CpRoutePlanSource source;
    CpRoutePlanOptions options;
    CpRoutePlanMemory memory;
    CpRouteTask *tasks;
    uint32_t task_count;
    CpDsnBoard board;
    CpRouteView view;
    CpRouteResult result;
    CpRouteRequest *requests;
    uint32_t request_count;
    uint32_t *pads;
    uint32_t pad_count;
    /* The state now, and the last one that was good. */
    CpRouteStand now;
    CpRouteStand good;
    /* What the check found before the call, for the last good state, and now. */
    CpRouteFacts first;
    CpRouteFacts best;
    CpRouteFacts found;
    /* One entry for each net: a CpRouteOwnKind, and its place in the change. */
    uint8_t *kinds;
    uint8_t *places;
    /* A pad for each part of the last check. */
    uint32_t *leaders;
    uint32_t leader_count;
    uint32_t *patches;
    /* One entry for each object of the record: it is own on this board. */
    bool *own_objects;
    uint32_t removed;
    bool stale;
    /* The last good state could not be read again. The call then fails. */
    bool lost;
} CpRoutePlan;

/* Route the tasks in their order. A net can be in one task only. False when the board cannot be used
 * or when the last check fails: then there is no plan. A task that is refused is no error of the
 * call. */
bool cp_route_plan_run(CpRoutePlan *plan, const CpRoutePlanSource *source,
                       const CpRoutePlanOptions *options, const CpRoutePlanMemory *memory,
                       CpRouteTask *tasks, uint32_t count, CpError *error);

/* The edits: first the own tracks and vias that go away, and then the new ones. ops needs one entry for
 * each of them, and text also has the UUIDs. */
bool cp_route_plan_edits(const CpRoutePlan *plan, CpRouteBoardEdits *edits, CpError *error);

/* The record after the edits. batch is the planned or applied batch of exactly these edits: it has the
 * UUIDs of the new objects. board is the name of the board file. The record has the routes that are
 * still own, and the new ones. It is refused (record_unusable) when the old file must stay: see
 * cp_route_record_can_replace. */
bool cp_route_plan_record(CpRoutePlan *plan, const CpBoardBatch *batch, const char *board,
                          const CpRouteMemory *memory, CpRouteRecord *next, CpError *error);

#endif
