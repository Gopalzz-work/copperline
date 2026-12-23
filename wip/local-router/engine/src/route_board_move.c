#include "route_board_move.h"

#include "route_board_inner.h"

/* Route several nets, and move new copper that is in the way. */

enum {
    /* The number of nets that one change can route again. */
    STEPS = 24,
    ROUNDS = 4
};

typedef enum {
    STATE_PLACED = 0,
    /* The copper of this net was removed for another net. */
    STATE_REMOVED = 1,
    /* This net has a place in the change, so its copper stays. */
    STATE_FIXED = 2
} State;

/* ---- One net -------------------------------------------------------------- */

static void refuse(CpRouteTask *task, const char *reason, const char *message)
{
    task->outcome = CP_ROUTE_REFUSED;
    task->missing = 0U;
    cp_error_set(&task->error, CP_STATUS_INPUT, "input", reason, message,
                 "Correct the request or the board and try again.");
}

/* Look for the way of one net, and keep nothing yet. */
static void search(CpRouteBoard *work, const CpRouteTasks *tasks, CpRouteTask *task)
{
    CpRouteResult *result = tasks->result;
    if (!cp_route_board_net(work, &task->net, &task->error)) {
        task->outcome = CP_ROUTE_REFUSED;
        task->missing = 0U;
        return;
    }
    task->outcome = cp_route_connect(&work->scene, &work->rule, tasks->search, result);
    task->reason = result->reason;
    task->missing = result->missing;
    if (task->outcome == CP_ROUTE_REFUSED) {
        refuse(task, "limit_exceeded", "The local router refused the size of the net or the board.");
    }
}

static void keep(CpRouteBoard *work, const CpRouteTasks *tasks, CpRouteTask *task)
{
    if (task->outcome != CP_ROUTE_REFUSED
        && !cp_route_board_keep(work, tasks->result, &task->error)) {
        task->outcome = CP_ROUTE_PARTIAL;
        task->reason = CP_ROUTE_WORK_LIMIT;
        task->missing = tasks->result->connections;
    }
}

static bool is_double(const CpRouteTasks *tasks, uint32_t number)
{
    bool found = false;
    for (uint32_t i = 0U; i < number; ++i) {
        found = (bool)(found || tasks->tasks[i].net.net == tasks->tasks[number].net.net);
    }
    return found;
}

static uint32_t missing_of(const CpRouteTasks *tasks)
{
    uint32_t missing = 0U;
    for (uint32_t i = 0U; i < tasks->count; ++i) {
        missing += tasks->tasks[i].missing;
    }
    return missing;
}

/* ---- A change --------------------------------------------------------------- */

static bool save(const CpRouteBoard *work, const CpRouteTasks *tasks)
{
    if (work->copper_count > tasks->saved_capacity) {
        return false;
    }
    for (uint32_t i = 0U; i < work->copper_count; ++i) {
        tasks->saved[i] = work->copper[i];
    }
    for (uint32_t i = 0U; i < tasks->count; ++i) {
        CpRouteTask *task = &tasks->tasks[i];
        task->state = (uint32_t)STATE_PLACED;
        task->old_missing = task->missing;
        task->old_moved = task->moved;
        task->old_reason = task->reason;
        task->old_outcome = task->outcome;
    }
    return true;
}

static void restore(CpRouteBoard *work, const CpRouteTasks *tasks, uint32_t count)
{
    cp_route_board_put_back(work, tasks->saved, count);
    for (uint32_t i = 0U; i < tasks->count; ++i) {
        CpRouteTask *task = &tasks->tasks[i];
        task->missing = task->old_missing;
        task->moved = task->old_moved;
        task->reason = task->old_reason;
        task->outcome = task->old_outcome;
    }
}

/* Tell the search which copper this change can move. */
static void mark_movable(CpRouteBoard *work, const CpRouteTasks *tasks)
{
    for (uint32_t i = 0U; i < tasks->count; ++i) {
        const CpRouteTask *task = &tasks->tasks[i];
        if (task->outcome != CP_ROUTE_REFUSED) {
            work->movable[task->net.net] = task->state == (uint32_t)STATE_FIXED ? 0U : 1U;
        }
    }
    cp_route_board_put_back(work, work->copper, work->copper_count);
}

/* The net of an object in the way that this change can move, or NULL. */
static CpRouteTask *owner_of(const CpRouteBoard *work, const CpRouteTasks *tasks, uint32_t object)
{
    if (object >> (uint32_t)CP_ROUTE_OBJECT_SHIFT != (uint32_t)CP_ROUTE_OBJECT_NEW) {
        return NULL;
    }
    const uint32_t net = work->copper[object & (uint32_t)CP_ROUTE_OBJECT_MASK].net;
    for (uint32_t i = 0U; i < tasks->count; ++i) {
        CpRouteTask *task = &tasks->tasks[i];
        if (task->net.net == net && task->outcome != CP_ROUTE_REFUSED) {
            return task->state == (uint32_t)STATE_FIXED ? NULL : task;
        }
    }
    return NULL;
}

/* Can this change move all objects in the way of the last search? */
static bool can_move(const CpRouteBoard *work, const CpRouteTasks *tasks)
{
    const CpRouteResult *result = tasks->result;
    bool good = (bool)(result->blocker_count > 0U && !result->more_blockers);
    for (uint32_t i = 0U; good && i < result->blocker_count; ++i) {
        good = (bool)(owner_of(work, tasks, result->blockers[i]) != NULL);
    }
    return good;
}

/* Remove the nets in the way of the last search. */
static void make_room(CpRouteBoard *work, const CpRouteTasks *tasks)
{
    const CpRouteResult *result = tasks->result;
    /* The numbers of the objects are only correct before the first net is removed. */
    for (uint32_t i = 0U; i < result->blocker_count; ++i) {
        CpRouteTask *owner = owner_of(work, tasks, result->blockers[i]);
        if (owner != NULL && owner->state == (uint32_t)STATE_PLACED) {
            owner->state = (uint32_t)STATE_REMOVED;
            owner->missing = 0U;
            owner->moved++;
        }
    }
    for (uint32_t i = 0U; i < tasks->count; ++i) {
        if (tasks->tasks[i].state == (uint32_t)STATE_REMOVED) {
            cp_route_board_remove(work, tasks->tasks[i].net.net);
        }
    }
}

static CpRouteTask *next_removed(const CpRouteTasks *tasks)
{
    for (uint32_t i = 0U; i < tasks->count; ++i) {
        if (tasks->tasks[i].state == (uint32_t)STATE_REMOVED) {
            return &tasks->tasks[i];
        }
    }
    return NULL;
}

/* Route a net with a missing connection, and then all nets that were in the way. A net that
 * has its new place in this change is not removed again, so the change ends. Return true
 * when fewer connections are missing. */
static bool change(CpRouteBoard *work, const CpRouteTasks *tasks, CpRouteTask *first)
{
    const uint32_t before = missing_of(tasks);
    const uint32_t count = work->copper_count;
    CpRouteTask *task = first;
    bool better = true;
    if (!save(work, tasks)) {
        return false;
    }
    for (uint32_t i = 0U; better && task != NULL && i < (uint32_t)STEPS; ++i) {
        task->state = (uint32_t)STATE_FIXED;
        mark_movable(work, tasks);
        search(work, tasks, task);
        if (task->missing > 0U && can_move(work, tasks)) {
            make_room(work, tasks);
        } else {
            keep(work, tasks, task);
            better = (bool)(missing_of(tasks) < before);
            task = next_removed(tasks);
        }
    }
    if (!better || task != NULL) {
        restore(work, tasks, count);
        return false;
    }
    return true;
}

/* ---- All nets ----------------------------------------------------------------- */

/* Route each net in its order. */
static void route_each(CpRouteBoard *work, const CpRouteTasks *tasks)
{
    for (uint32_t i = 0U; i < tasks->count; ++i) {
        CpRouteTask *task = &tasks->tasks[i];
        task->moved = 0U;
        cp_error_clear(&task->error);
        if (is_double(tasks, i)) {
            refuse(task, "invalid_route_net", "Another request has the same net.");
        } else {
            search(work, tasks, task);
            keep(work, tasks, task);
        }
    }
}

/* Try a change for each net that is not complete. Return true when one was good. */
static bool change_each(CpRouteBoard *work, const CpRouteTasks *tasks)
{
    bool changed = false;
    for (uint32_t i = 0U; i < tasks->count; ++i) {
        CpRouteTask *task = &tasks->tasks[i];
        if (task->outcome == CP_ROUTE_PARTIAL && change(work, tasks, task)) {
            changed = true;
        }
    }
    return changed;
}

uint32_t cp_route_board_nets(CpRouteBoard *work, const CpRouteTasks *tasks)
{
    bool changed = true;
    route_each(work, tasks);
    for (uint32_t round = 0U; changed && round < (uint32_t)ROUNDS; ++round) {
        changed = change_each(work, tasks);
    }
    return missing_of(tasks);
}
