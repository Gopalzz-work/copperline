#include "route_move_inner.h"

#include <string.h>

/* Route the tasks, and move own copper that is in the way.
 *
 * Each step starts from a good state and ends in a good state. A state is the list of the own tracks
 * and vias that are gone, and the list of the new copper. The board is read again without these
 * tracks for each change, so all rules are those of a board where they do not exist. */

enum {
    /* Both lists of the check: the copper of the board, and that of the session. */
    LISTS = 2
};

typedef enum {
    /* The net is not a part of this change. */
    PLACE_FREE = 0,
    /* Its own copper is gone, and it waits for its new way. */
    PLACE_REMOVED = 1,
    /* It has its way in this change, so it is not removed again. So a change always ends. */
    PLACE_FIXED = 2
} Place;

/* ---- Memory ------------------------------------------------------------------ */

static void reserve_stand(CpRouteArena *arena, const CpBoardIndex *index, uint32_t added,
                          CpRouteStand *stand)
{
    stand->no_tracks = cp_route_reserve(arena, index->counts.tracks, sizeof *stand->no_tracks);
    stand->no_vias = cp_route_reserve(arena, index->counts.vias, sizeof *stand->no_vias);
    stand->copper = cp_route_reserve(arena, added, sizeof *stand->copper);
    stand->count = 0U;
}

static void reserve_facts(CpRouteArena *arena, const CpBoardIndex *index, CpRouteFacts *facts)
{
    facts->open = cp_route_reserve(arena, index->net_count, sizeof *facts->open);
    facts->alone = cp_route_reserve(arena, index->net_count, sizeof *facts->alone);
    facts->parts = cp_route_reserve(arena, index->counts.pads, sizeof *facts->parts);
}

static bool reserve_all(CpRoutePlan *plan, CpError *error)
{
    const CpBoardIndex *index = plan->source.index;
    const CpRouteRecord *record = plan->source.record;
    const CpRouteMemory *memory = &plan->memory.plan;
    const uint32_t added = plan->options.board.new_capacity;
    CpRouteArena arena = {memory->bytes, memory->size, 0U, false};
    if (added > (uint32_t)CP_ROUTE_MAX_ITEMS || plan->task_count > (uint32_t)CP_ROUTE_MAX_ITEMS) {
        return cp_route_refuse(error, "invalid_route_options",
                               "An option of the local router is outside its limits.");
    }
    plan->request_count = record->route_count + plan->task_count;
    plan->requests = cp_route_reserve(&arena, plan->request_count, sizeof *plan->requests);
    plan->pads = cp_route_reserve(&arena, record->name_count, sizeof *plan->pads);
    plan->own_objects = cp_route_reserve(&arena, record->object_count, sizeof *plan->own_objects);
    plan->kinds = cp_route_reserve(&arena, index->net_count, sizeof *plan->kinds);
    plan->places = cp_route_reserve(&arena, index->net_count, sizeof *plan->places);
    plan->moved = cp_route_reserve(&arena, index->net_count, sizeof *plan->moved);
    plan->cut = cp_route_reserve(&arena, index->net_count, sizeof *plan->cut);
    plan->touched = cp_route_reserve(&arena, index->net_count, sizeof *plan->touched);
    plan->changed = cp_route_reserve(&arena, index->counts.zones, sizeof *plan->changed);
    plan->wide = cp_route_reserve(&arena, index->counts.zones, sizeof *plan->wide);
    plan->queue = cp_route_reserve(&arena, index->counts.zones, sizeof *plan->queue);
    plan->patches = cp_route_reserve(&arena, added, sizeof *plan->patches);
    reserve_stand(&arena, index, added, &plan->now);
    reserve_stand(&arena, index, added, &plan->good);
    reserve_facts(&arena, index, &plan->first);
    reserve_facts(&arena, index, &plan->best);
    reserve_facts(&arena, index, &plan->found);
    /* The rest is for the parts of the check. */
    plan->leader_count = arena.full ? 0U
        : (uint32_t)((arena.size - arena.used) / sizeof *plan->leaders < (size_t)UINT32_MAX
                         ? (arena.size - arena.used) / sizeof *plan->leaders : (size_t)UINT32_MAX);
    plan->leaders = cp_route_reserve(&arena, plan->leader_count, sizeof *plan->leaders);
    return !arena.full || cp_route_refuse(error, "limit_exceeded",
        "The board is too large for the memory of the moves of the local router.");
}

/* The parts of the check have the numbers of its pieces: see make_space in route_board_check.c. */
static bool leaders_fit(CpRoutePlan *plan, CpError *error)
{
    const CpDsnJob *job = &plan->work.job;
    const uint64_t pieces = (uint64_t)job->copper_count + job->plane_count + job->keepout_count
        + (uint64_t)LISTS * ((uint64_t)job->wire_count + job->via_count
                             + plan->options.board.new_capacity);
    if (pieces > (uint64_t)plan->leader_count) {
        return cp_route_refuse(error, "limit_exceeded",
            "The board is too large for the memory of the moves of the local router.");
    }
    plan->leader_count = (uint32_t)pieces;
    return true;
}

/* ---- States -------------------------------------------------------------------- */

static void copy_stand(const CpRoutePlan *plan, const CpRouteStand *from, CpRouteStand *to)
{
    for (uint32_t i = 0U; i < plan->source.index->counts.tracks; ++i) {
        to->no_tracks[i] = from->no_tracks[i];
    }
    for (uint32_t i = 0U; i < plan->source.index->counts.vias; ++i) {
        to->no_vias[i] = from->no_vias[i];
    }
    for (uint32_t i = 0U; i < from->count; ++i) {
        to->copper[i] = from->copper[i];
    }
    to->count = from->count;
}

/* Keep the first limit of a change. */
static void note_limit(CpRoutePlan *plan, CpRouteMoveLimit limit)
{
    plan->limit = plan->limit == CP_ROUTE_LIMIT_NONE ? limit : plan->limit;
}

static uint32_t find_most_opens(uint32_t limit)
{
    return limit == 0U || limit > (uint32_t)CP_ROUTE_MOVE_OPENS ? (uint32_t)CP_ROUTE_MOVE_OPENS : limit;
}

/* Read the board without the tracks and vias that are gone, and put the new copper on it. */
static bool open_board(CpRoutePlan *plan, CpError *error)
{
    const CpDsnBoardRequest request = {plan->options.reserved, plan->options.routed_layers, true};
    const CpRouteBoardSource source = {&plan->view.index, plan->source.rules, &plan->board};
    const CpRoutePlanMemory *memory = &plan->memory;
    if (plan->opens >= plan->most_opens) {
        note_limit(plan, CP_ROUTE_LIMIT_OPENS);
        return cp_route_refuse(error, "limit_exceeded", "The call needs too many changes.");
    }
    plan->opens++;
    if (!cp_route_view_make(plan->source.index, plan->now.no_tracks, plan->now.no_vias,
                            &memory->view, &plan->view, error)
        || !cp_dsn_board_job(&plan->view.index, plan->source.rules, &request, &memory->job,
                             &plan->board, error)
        || !cp_route_board_open(&plan->work, &source, &plan->options.board, &memory->board,
                                &memory->scratch, error)) {
        return false;
    }
    for (uint32_t i = 0U; i < plan->now.count; ++i) {
        const CpRoutePlanned *piece = &plan->now.copper[i];
        if (!cp_route_board_put(&plan->work, &piece->copper, piece->minimum, error)) {
            return false;
        }
    }
    plan->stale = false;
    return true;
}

/* Go back to the last good state. One more opening is always permitted for this. */
static void go_back(CpRoutePlan *plan)
{
    CpError ignored;
    cp_error_clear(&ignored);
    copy_stand(plan, &plan->good, &plan->now);
    if (plan->opens >= plan->most_opens) {
        plan->opens = plan->most_opens - 1U;
    }
    plan->lost = (bool)(plan->lost || !open_board(plan, &ignored));
}

/* Check all copper of the state now. If no net and no doubt is worse than in the last good state, it is
 * the last good state. */
static bool accept(CpRoutePlan *plan, CpError *error)
{
    if (!cp_route_board_check(&plan->work, &plan->memory.scratch, error)) {
        return false;
    }
    cp_route_plan_facts(plan);
    if (!cp_route_plan_is_as_good(plan, &plan->best)) {
        return cp_route_refuse(error, "route_worse",
            "The new copper gives a doubt for the board, or a net loses a connection.");
    }
    return true;
}

static void keep_stand(CpRoutePlan *plan)
{
    copy_stand(plan, &plan->now, &plan->good);
    cp_route_plan_copy_facts(plan, &plan->found, &plan->best);
}

/* ---- Own copper in the way ---------------------------------------------------------- */

/* Has the state now copper of this request? */
static bool has_request(const CpRoutePlan *plan, uint32_t request)
{
    bool found = false;
    for (uint32_t i = 0U; !found && i < plan->now.count; ++i) {
        found = (bool)(plan->now.copper[i].request == request);
    }
    return found;
}

/* Can the own copper of the net on the board move? Only when all connections of the net are certain. The
 * check does not see each connection of KiCad, for example that of a track that a person moved a little.
 * So for a net that looks open here, a move can break a connection without a sign of it. */
static bool can_leave(const CpRoutePlan *plan, uint32_t net)
{
    return (bool)(plan->kinds[net] == (uint8_t)CP_ROUTE_OWN_MOVES && plan->best.alone[net] == 0U);
}

/* The net of an own object that this change can remove, or CP_BOARD_NONE. */
static uint32_t owner_of(const CpRoutePlan *plan, uint32_t object)
{
    const CpRouteObject found = cp_route_board_object(object);
    const CpBoardRef ref = cp_route_view_source(&plan->view, found.ref);
    const CpBoardIndex *index = plan->source.index;
    const CpRouteOwn *own = plan->source.own;
    uint32_t net = CP_BOARD_NONE;
    if (found.kind == CP_ROUTE_ON_NEW && ref.index < plan->now.count) {
        net = plan->now.copper[ref.index].copper.net;
        net = plan->kinds[net] == (uint8_t)CP_ROUTE_OWN_NONE || can_leave(plan, net) ? net
                                                                                    : CP_BOARD_NONE;
    } else if (found.kind == CP_ROUTE_ON_BOARD && ref.kind == CP_BOARD_KIND_TRACK
               && own->tracks[ref.index] != CP_BOARD_NONE) {
        net = index->tracks[ref.index].net;
        net = can_leave(plan, net) ? net : CP_BOARD_NONE;
    } else if (found.kind == CP_ROUTE_ON_BOARD && ref.kind == CP_BOARD_KIND_VIA
               && own->vias[ref.index] != CP_BOARD_NONE) {
        net = index->vias[ref.index].net;
        net = can_leave(plan, net) ? net : CP_BOARD_NONE;
    } else {
        /* It is the work of a person. */
    }
    return net != CP_BOARD_NONE && plan->places[net] == (uint8_t)PLACE_FREE ? net : CP_BOARD_NONE;
}

/* Tell the search which copper this change can move, so that it looks for a way through that first. */
static void mark_items(CpRoutePlan *plan)
{
    for (uint32_t i = 0U; i < plan->work.board_items; ++i) {
        plan->work.items[i].movable = (bool)(owner_of(plan, plan->work.items[i].object)
                                             != CP_BOARD_NONE);
    }
}

/* Can this change move all objects in the way of the last search? */
static bool can_move(const CpRoutePlan *plan)
{
    const CpRouteResult *result = &plan->result;
    bool good = (bool)(result->outcome == CP_ROUTE_PARTIAL && result->blockers_known
                       && result->blocker_count > 0U);
    for (uint32_t i = 0U; good && i < result->blocker_count; ++i) {
        good = (bool)(owner_of(plan, result->blockers[i]) != CP_BOARD_NONE);
    }
    return good;
}

/* Remove all own copper of the nets that wait. */
static void remove_waiting(CpRoutePlan *plan)
{
    const CpBoardIndex *index = plan->source.index;
    const CpRouteOwn *own = plan->source.own;
    uint32_t kept = 0U;
    for (uint32_t i = 0U; i < index->counts.tracks; ++i) {
        if (own->tracks[i] != CP_BOARD_NONE
            && plan->places[index->tracks[i].net] == (uint8_t)PLACE_REMOVED) {
            plan->now.no_tracks[i] = true;
        }
    }
    for (uint32_t i = 0U; i < index->counts.vias; ++i) {
        if (own->vias[i] != CP_BOARD_NONE
            && plan->places[index->vias[i].net] == (uint8_t)PLACE_REMOVED) {
            plan->now.no_vias[i] = true;
        }
    }
    for (uint32_t i = 0U; i < plan->now.count; ++i) {
        const CpRoutePlanned piece = plan->now.copper[i];
        if (plan->places[piece.copper.net] != (uint8_t)PLACE_REMOVED) {
            plan->now.copper[kept] = piece;
            kept++;
        }
    }
    plan->now.count = kept;
    plan->stale = true;
}

/* Remove the nets in the way of the last search. False when they are too many. */
static bool make_room(CpRoutePlan *plan)
{
    for (uint32_t i = 0U; i < plan->result.blocker_count; ++i) {
        const uint32_t net = owner_of(plan, plan->result.blockers[i]);
        if (net != CP_BOARD_NONE) {
            plan->places[net] = (uint8_t)PLACE_REMOVED;
            plan->removed++;
        }
    }
    if (plan->removed > (uint32_t)CP_ROUTE_MOVE_NETS) {
        note_limit(plan, CP_ROUTE_LIMIT_NETS);
        return false;
    }
    remove_waiting(plan);
    return true;
}

/* ---- Searches ------------------------------------------------------------------------ */

/* The work that is left for this task. */
static uint64_t steps_left(const CpRoutePlan *plan)
{
    const uint64_t limit = plan->options.work_limit == 0U ? (uint64_t)CP_ROUTE_MOVE_WORK
                                                          : plan->options.work_limit;
    const uint64_t used = plan->steps - plan->task_steps;
    return used < limit ? limit - used : 0U;
}

/* Route one request, and add its copper to the state now. */
static CpRouteOutcome run_request(CpRoutePlan *plan, uint32_t request, CpError *error)
{
    static const CpRouteResult empty = {0};
    const CpRoutePlanMemory *memory = &plan->memory;
    const uint32_t before = plan->work.copper_count;
    plan->result = empty;
    plan->result.tracks = memory->tracks;
    plan->result.track_capacity = memory->track_capacity;
    plan->result.vias = memory->vias;
    plan->result.via_capacity = memory->via_capacity;
    plan->result.work_limit = steps_left(plan);
    if (plan->result.work_limit == 0U) {
        note_limit(plan, CP_ROUTE_LIMIT_SEARCH);
        (void)cp_route_refuse(error, "limit_exceeded", "The task has no work left.");
        return CP_ROUTE_REFUSED;
    }
    mark_items(plan);
    const CpRouteOutcome outcome = cp_route_board_run(&plan->work, &plan->requests[request].net,
                                                      &memory->scratch, &plan->result, error);
    plan->steps += plan->result.work;
    if (plan->result.reason == CP_ROUTE_WORK_LIMIT
        || (outcome == CP_ROUTE_REFUSED && strcmp(error->reason, "limit_exceeded") == 0)) {
        note_limit(plan, CP_ROUTE_LIMIT_SEARCH);
    }
    for (uint32_t i = before; i < plan->work.copper_count; ++i) {
        const CpRoutePlanned piece = {plan->work.copper[i], request, plan->work.rule.min_width};
        plan->now.copper[plan->now.count] = piece;
        plan->now.count++;
    }
    return outcome;
}

/* Is this a request for the net in this change? For the net of the task it is only the task. For the
 * others it is each request whose copper was removed: those of the record, and an earlier task. */
static bool belongs(const CpRoutePlan *plan, uint32_t request, uint32_t net, uint32_t task) // NOLINT(bugprone-easily-swappable-parameters)
{
    const uint32_t routes = plan->source.record->route_count;
    const CpRouteRequest *one = &plan->requests[request];
    if (one->net.net != net || net == plan->requests[task].net.net) {
        return (bool)(request == task);
    }
    return request < routes ? one->usable
                            : (bool)(request < task && plan->tasks[request - routes].added);
}

/* Route all requests of a net. True when the change can move the objects in the way of one of them:
 * then that is the last search. */
static bool route_net(CpRoutePlan *plan, uint32_t net, uint32_t task)
{
    CpError ignored;
    bool blocked = false;
    for (uint32_t i = 0U; !blocked && i < plan->request_count; ++i) {
        if (belongs(plan, i, net, task)) {
            cp_error_clear(&ignored);
            (void)run_request(plan, i, &ignored);
            blocked = can_move(plan);
        }
    }
    return blocked;
}

static uint32_t next_removed(const CpRoutePlan *plan)
{
    uint32_t net = 0U;
    while (net < plan->source.index->net_count && plan->places[net] != (uint8_t)PLACE_REMOVED) {
        net++;
    }
    return net < plan->source.index->net_count ? net : CP_BOARD_NONE;
}

/* ---- A change --------------------------------------------------------------------------- */

/* Route the net of the task, and then all nets that were in the way. False when that is not
 * possible. The state now can then be anything. */
static bool route_all(CpRoutePlan *plan, uint32_t task)
{
    CpError ignored;
    uint32_t net = plan->requests[task].net.net;
    bool good = make_room(plan);
    cp_error_clear(&ignored);
    /* Each pass removes a net or gives one its place, and none comes back. */
    for (uint32_t i = 0U; good && net != CP_BOARD_NONE
             && i <= 2U * (uint32_t)CP_ROUTE_MOVE_NETS + 1U; ++i) {
        if (plan->stale && !open_board(plan, &ignored)) {
            return false;
        }
        if (route_net(plan, net, task)) {
            good = make_room(plan);
        } else {
            plan->places[net] = (uint8_t)PLACE_FIXED;
            net = next_removed(plan);
        }
    }
    return (bool)(good && net == CP_BOARD_NONE && !plan->stale);
}

/* Has the net of the task fewer missing connections than in the last good state? */
static bool is_better(const CpRoutePlan *plan, uint32_t net)
{
    return (bool)(plan->found.alone[net] < plan->best.alone[net]
                  || plan->found.open[net] < plan->best.open[net]);
}

/* Name the objects in the way for the caller. */
static void put_blockers(const CpRoutePlan *plan, CpRouteTask *task)
{
    const CpRouteResult *result = &plan->result;
    task->blocker_count = result->blocker_count;
    task->blockers_known = result->blockers_known;
    for (uint32_t i = 0U; i < result->blocker_count; ++i) {
        CpRouteObject object = cp_route_board_object(result->blockers[i]);
        object.ref = cp_route_view_source(&plan->view, object.ref);
        if (object.kind == CP_ROUTE_ON_NEW && object.ref.index < plan->now.count) {
            object.ref.index = plan->now.copper[object.ref.index].copper.net;
        }
        task->blockers[i] = object;
    }
}

/* Try one change for the task. If it is not good, all is as before. */
static bool change(CpRoutePlan *plan, uint32_t number)
{
    CpRouteTask *task = &plan->tasks[number];
    const uint32_t request = plan->source.record->route_count + number;
    const uint32_t net = task->net.net;
    CpError ignored;
    cp_error_clear(&ignored);
    plan->removed = 0U;
    const bool good = route_all(plan, request) && accept(plan, &ignored) && is_better(plan, net);
    if (good) {
        task->moved += plan->removed;
        for (uint32_t i = 0U; i < plan->source.index->net_count; ++i) {
            plan->moved[i] = (bool)(plan->moved[i]
                || (plan->places[i] == (uint8_t)PLACE_FIXED && i != net));
        }
        keep_stand(plan);
    } else {
        task->limit = plan->limit;
        go_back(plan);
    }
    return good;
}

/* ---- Tasks ----------------------------------------------------------------------------------- */

static void start_change(CpRoutePlan *plan, uint32_t net)
{
    for (uint32_t i = 0U; i < plan->source.index->net_count; ++i) {
        plan->places[i] = (uint8_t)PLACE_FREE;
    }
    if (net < plan->source.index->net_count) {
        plan->places[net] = (uint8_t)PLACE_FIXED;
    }
}

/* Search for the net of the task in the last good state, and keep good copper. */
static bool search(CpRoutePlan *plan, uint32_t number)
{
    CpRouteTask *task = &plan->tasks[number];
    const uint32_t before = plan->now.count;
    start_change(plan, task->net.net);
    plan->limit = CP_ROUTE_LIMIT_NONE;
    task->outcome = run_request(plan, plan->source.record->route_count + number, &task->error);
    task->reason = plan->result.reason;
    put_blockers(plan, task);
    task->limit = plan->limit;
    if (task->outcome == CP_ROUTE_REFUSED) {
        return false;
    }
    if (plan->now.count == before) {
        return true;
    }
    if (!accept(plan, &task->error)) {
        go_back(plan);
        return false;
    }
    keep_stand(plan);
    return true;
}

static bool is_double(const CpRoutePlan *plan, uint32_t number)
{
    bool found = false;
    for (uint32_t i = 0U; !found && i < number; ++i) {
        found = (bool)(plan->tasks[i].net.net == plan->tasks[number].net.net);
    }
    return found;
}

static void route_task(CpRoutePlan *plan, uint32_t number)
{
    CpRouteTask *task = &plan->tasks[number];
    if (is_double(plan, number)) {
        (void)cp_route_refuse(&task->error, "invalid_route_net", "Another request has the same net.");
        return;
    }
    plan->task_steps = plan->steps;
    bool more = search(plan, number);
    for (uint32_t i = 0U; more && !plan->lost && i < (uint32_t)CP_ROUTE_MOVE_ROUNDS; ++i) {
        /* After a good change, the last search was for another net. */
        more = can_move(plan) && change(plan, number) && search(plan, number);
    }
    if (more && !plan->lost && can_move(plan)) {
        task->limit = CP_ROUTE_LIMIT_ROUNDS;
    }
    /* A change for a later task looks at this. */
    task->added = has_request(plan, plan->source.record->route_count + number);
}

static void clear_task(CpRouteTask *task)
{
    const CpRouteTask empty = {.net = task->net};
    *task = empty;
    cp_error_clear(&task->error);
}

/* The check of all copper at the end. It must be as good as the board before the call. */
static bool finish(CpRoutePlan *plan, CpError *error)
{
    if (plan->lost || !cp_route_board_check(&plan->work, &plan->memory.scratch, error)) {
        return cp_route_refuse(error, "not_checked", "The result of the local router was not checked.");
    }
    cp_route_plan_facts(plan);
    if (!cp_route_plan_is_as_good(plan, &plan->first)) {
        return cp_route_refuse(error, "not_checked",
                               "A net has fewer connections than before the route.");
    }
    /* The answers look at this. */
    cp_route_plan_name_cuts(plan);
    for (uint32_t i = 0U; i < plan->task_count; ++i) {
        CpRouteTask *task = &plan->tasks[i];
        if (!is_double(plan, i)) {
            task->answer = cp_route_board_answer(&plan->work, &task->net);
            task->added = has_request(plan, plan->source.record->route_count + i);
            /* All copper of the net is connected without a zone. */
            const bool whole = (bool)(task->answer.missing == 0U && task->answer.by_zones == 0U);
            task->limit = whole ? CP_ROUTE_LIMIT_NONE : task->limit;
        }
    }
    for (uint32_t i = 0U; i < plan->source.index->net_count; ++i) {
        plan->moved_count += plan->moved[i] ? 1U : 0U;
    }
    plan->done = true;
    return true;
}

static void clear_lists(CpRoutePlan *plan)
{
    for (uint32_t i = 0U; i < plan->source.index->counts.tracks; ++i) {
        plan->now.no_tracks[i] = false;
    }
    for (uint32_t i = 0U; i < plan->source.index->counts.vias; ++i) {
        plan->now.no_vias[i] = false;
    }
    for (uint32_t i = 0U; i < plan->source.index->net_count; ++i) {
        plan->moved[i] = false;
    }
}

bool cp_route_plan_run(CpRoutePlan *plan, const CpRoutePlanSource *source,
                       const CpRoutePlanOptions *options, const CpRoutePlanMemory *memory,
                       CpRouteTask *tasks, uint32_t count, CpError *error)
{
    static const CpRoutePlan empty = {0};
    *plan = empty;
    plan->source = *source;
    plan->options = *options;
    plan->memory = *memory;
    plan->tasks = tasks;
    plan->task_count = count;
    plan->most_opens = find_most_opens(options->open_limit);
    for (uint32_t i = 0U; i < count; ++i) {
        clear_task(&tasks[i]);
    }
    /* The new copper would stay without a record. A later call can perhaps read the file. */
    if (source->record->state == CP_ROUTE_RECORD_UNREADABLE) {
        return cp_route_refuse(error, "record_unreadable",
            "The record of the routes cannot be read now. Close the programs that use it, and try again.");
    }
    if (!reserve_all(plan, error) || !cp_route_plan_requests(plan, error)) {
        return false;
    }
    clear_lists(plan);
    if (!open_board(plan, error) || !leaders_fit(plan, error)
        || !cp_route_board_check(&plan->work, &plan->memory.scratch, error)) {
        return false;
    }
    cp_route_plan_movable(plan);
    cp_route_plan_facts(plan);
    cp_route_plan_copy_facts(plan, &plan->found, &plan->first);
    keep_stand(plan);
    for (uint32_t i = 0U; i < count && !plan->lost; ++i) {
        route_task(plan, i);
    }
    return finish(plan, error);
}
