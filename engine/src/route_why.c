#include "route_inner.h"

/* What is left when a connection is missing: the best part of it, and the objects in
 * the way.
 *
 * A search on one grid is no proof for another grid, and each grid starts at one of the two
 * ends. So the objects that a search names are only a proposal. The proof is a complete run of
 * the router on the scene without them. */

enum {
    /* The number of proposals for the objects in the way. */
    PROPOSALS = 4,
    SIDES = 2
};

static uint64_t bit_of(uint32_t group)
{
    return (uint64_t)1U << group;
}

/* The ends of the scene in the two sets that are nearest. */
static void name_ends(CpRouteRun *run, const CpRoutePair *pair)
{
    CpRoutePair ends = *pair;
    cp_route_nearest_ends(run, run->scene->end_count, &ends);
    run->result->open_from = ends.from_end;
    run->result->open_to = ends.to_end;
}

/* Search on the middle grid, or on the coarsest one when there is little memory. */
static CpRouteFind search_once(CpRouteRun *run, const CpRoutePair *pair)
{
    const CpRouteTry middle = {1U, 0U};
    const CpRouteTry coarse = {0U, 0U};
    run->starts = bit_of(pair->from);
    run->goals = bit_of(pair->to);
    const CpRouteFind find = cp_route_attempt(run, pair, middle);
    return find == CP_ROUTE_SEARCH_FULL ? cp_route_attempt(run, pair, coarse) : find;
}

/* Find the way to the place that is nearest to the other set. Return the rest of the
 * distance, or a very large value. The path is in run->path. */
static uint32_t nearest_part(CpRouteRun *run, const CpRoutePair *pair)
{
    run->path_count = 0U;
    run->nearest = true;
    const CpRouteFind find = search_once(run, pair);
    run->nearest = false;
    const CpRouteBest last = {UINT32_MAX, run->search.near_state, CP_BOARD_NONE};
    if (find == CP_ROUTE_SEARCH_FULL || run->search.near_state == CP_BOARD_NONE
        || !cp_route_path(run, &last)) {
        run->path_count = 0U;
        return UINT32_MAX;
    }
    cp_route_shorten(run);
    return run->search.near_distance;
}

/* Put the better part of the two sides into the result. */
static void put_part(CpRouteRun *run, const CpRoutePair *pair)
{
    const CpRoutePair back = cp_route_turn_around(pair);
    CpRouteCheck check = {0};
    const uint32_t first = nearest_part(run, pair);
    run->kept_count = run->path_count;
    for (uint32_t i = 0U; i < run->path_count; ++i) {
        run->kept[i] = run->path[i];
    }
    const uint32_t second = nearest_part(run, &back);
    if (first <= second) {
        run->path_count = run->kept_count;
        for (uint32_t i = 0U; i < run->kept_count; ++i) {
            run->path[i] = run->kept[i];
        }
    }
    /* A part that is not permitted is not necessary. */
    (void)cp_route_put(run, &check);
}

/* Look at one line of the path in steps, so that the objects come in their order on
 * the way. */
static void follow_line(CpRouteRun *run, const CpRouteVertex *from, const CpRouteVertex *to)
{
    const int32_t dx = to->at.x - from->at.x;
    const int32_t dy = to->at.y - from->at.y;
    const int32_t x = dx < 0 ? -dx : dx;
    const int32_t y = dy < 0 ? -dy : dy;
    const int32_t steps = (x > y ? x : y) / run->grid.step + 1;
    CpRouteProbe probe = {{from->at, from->at}, to->layer, CP_ROUTE_USE_NARROW};
    for (int32_t i = 1; i <= steps; ++i) {
        probe.line.from = probe.line.to;
        probe.line.to.x = from->at.x + (int32_t)((int64_t)dx * i / steps);
        probe.line.to.y = from->at.y + (int32_t)((int64_t)dy * i / steps);
        cp_route_add_blockers(run, &probe);
    }
}

/* Name the items that are too near to the path. */
static void follow_path(CpRouteRun *run)
{
    for (uint32_t i = 1U; i < run->path_count; ++i) {
        const CpRouteVertex *from = &run->path[i - 1U];
        const CpRouteVertex *to = &run->path[i];
        const CpRouteProbe via = {{to->at, to->at}, to->layer, CP_ROUTE_USE_VIA};
        if (from->layer != to->layer) {
            cp_route_add_blockers(run, &via);
        } else {
            follow_line(run, from, to);
        }
    }
}

/* Look for one way through the items, and name them. When two of its vias are too near to each
 * other, return true: the next search does not use this place. */
static bool find_through(CpRouteRun *run, const CpRoutePair *pair)
{
    if (search_once(run, pair) != CP_ROUTE_FOUND || !cp_route_path(run, &run->search.best)) {
        return false;
    }
    const uint32_t near = cp_route_near_via(run);
    if (near > 0U) {
        return cp_route_add_hole(run, run->path[near].at);
    }
    follow_path(run);
    return false;
}

/* Find the way through as little of the items as possible, and add these items to the list of
 * the result. The grid of one end can have an open way where the grid of the other end has none.
 * So when the search from one end adds nothing, the next one starts from the other end. When the
 * finest grid of an end is closed, its middle grid is closed too, because it is a part of it.
 * Return false when no search added an object. */
static bool propose(CpRouteRun *run, const CpRoutePair *pair)
{
    const CpRoutePair pairs[SIDES] = {*pair, cp_route_turn_around(pair)};
    const uint32_t holes = run->hole_count;
    const uint32_t count = run->result->blocker_count;
    run->through = true;
    run->first_anchor = holes;
    for (uint32_t i = 0U; i < (uint32_t)SIDES && run->result->blocker_count == count
             && !run->result->more_blockers; ++i) {
        bool more = true;
        for (uint32_t k = 0U; k < (uint32_t)CP_ROUTE_HOLE_TRIES && more; ++k) {
            more = find_through(run, &pairs[i]);
        }
        run->hole_count = holes;
    }
    run->first_anchor = (uint32_t)CP_ROUTE_MAX_NEW_HOLES;
    run->through = false;
    return (bool)(run->result->blocker_count > count);
}

/* ---- The proof ---------------------------------------------------------------- */

/* A second run of the router. Its scene has the items that are not in the list. Its copper is
 * after that of the result, in the arrays of the caller. */
typedef struct {
    CpRouteScene scene;
    CpRouteResult result;
} Proof;

/* Is this object in the list? */
static bool is_listed(const CpRouteResult *list, uint32_t object)
{
    bool found = false;
    for (uint32_t i = 0U; i < list->blocker_count && !found; ++i) {
        found = (bool)(list->blockers[i] == object);
    }
    return found;
}

/* Copy the items that are not in the list. Return false when the memory is too small. */
static bool leave_out(CpRouteRun *run, const CpRouteScene *scene, const CpRouteResult *list,
                      Proof *proof)
{
    CpRouteItem *items = cp_route_reserve(&run->arena, scene->item_count, sizeof *items);
    if (items == NULL) {
        return false;
    }
    proof->scene = *scene;
    proof->scene.items = items;
    proof->scene.item_count = 0U;
    for (uint32_t i = 0U; i < scene->item_count; ++i) {
        if (!is_listed(list, scene->items[i].object)) {
            items[proof->scene.item_count] = scene->items[i];
            proof->scene.item_count++;
        }
    }
    return true;
}

/* Prepare the second run. It replaces all data of the run. */
static bool start_proof(CpRouteRun *run, const CpRouteScene *scene, const CpRouteResult *list,
                        Proof *proof)
{
    static const char none[] = "";
    const CpRouteRule *rule = run->rule;
    const CpRouteArena arena = {run->arena.bytes, run->arena.size, 0U, false};
    const bool tracks = (bool)(list->track_count < list->track_capacity);
    const bool vias = (bool)(list->via_count < list->via_capacity);
    *proof = (Proof){0};
    proof->result.detail = none;
    proof->result.tracks = tracks ? &list->tracks[list->track_count] : NULL;
    proof->result.track_capacity = list->track_capacity - list->track_count;
    proof->result.vias = vias ? &list->vias[list->via_count] : NULL;
    proof->result.via_capacity = list->via_capacity - list->via_count;
    proof->result.work_limit = list->work_limit;
    proof->result.work = list->work;
    *run = (CpRouteRun){0};
    run->rule = rule;
    run->arena = arena;
    run->result = &proof->result;
    run->scene = &proof->scene;
    return leave_out(run, scene, list, proof) && cp_route_start(run);
}

/* Fill the list, and look if the router connects the two open ends without these objects. If it
 * does not, search for more objects on this smaller scene. After PROPOSALS runs, the answer is
 * not known. An incomplete list is no answer: it stays only when it is full. */
static void find_blockers(CpRouteRun *run, const CpRoutePair *pair)
{
    const CpRouteScene *scene = run->scene;
    CpRouteResult *result = run->result;
    const uint32_t from = scene->ends[result->open_from].group;
    const uint32_t to = scene->ends[result->open_to].group;
    CpRoutePair open = *pair;
    Proof proof = {0};
    bool more = true;
    for (uint32_t i = 0U; i < (uint32_t)PROPOSALS && more; ++i) {
        run->result = result;
        if (!propose(run, &open) || result->more_blockers) {
            break;
        }
        more = start_proof(run, scene, result, &proof);
        if (more) {
            cp_route_connect_groups(run, from, to);
            result->searched += proof.result.searched;
            result->checked += proof.result.checked;
            result->work = proof.result.work;
            result->blockers_known = (bool)(run->groups[from] == run->groups[to]);
            /* More objects do not help when the arrays are full. */
            more = (bool)(!result->blockers_known && *proof.result.detail == '\0');
        }
        if (more) {
            cp_route_pair_of(run, from, to, &open);
        }
    }
    if (!result->blockers_known && !result->more_blockers) {
        result->blocker_count = 0U;
    }
    run->result = result;
    run->scene = scene;
}

/* The layers on which a track can start at this group. */
static uint32_t layers_of(const CpRouteRun *run, uint32_t group)
{
    uint32_t layers = 0U;
    for (uint32_t i = 0U; i < run->end_count; ++i) {
        const CpRouteEnd *end = &run->ends[i];
        if (run->groups[end->group] == group) {
            layers |= end->layers & run->rule->layers;
        }
    }
    return layers;
}

/* Does the rule permit a way between the two groups on an empty board? A via can be in
 * each pad, track or area. */
static bool has_layer(const CpRouteRun *run, const CpRoutePair *pair)
{
    return (bool)(run->rule->via_size > 0
                  || (layers_of(run, pair->from) & layers_of(run, pair->to)) != 0U);
}

CpRouteReason cp_route_reason(const CpRouteRun *run, uint32_t group)
{
    const CpRouteReason why = run->why[group];
    const bool closed = (bool)((run->dead & bit_of(group)) != 0U && !run->left_out);
    if (why == CP_ROUTE_REASON_NONE
        || (!closed && (why == CP_ROUTE_END_CLOSED || why == CP_ROUTE_NO_WAY))) {
        return CP_ROUTE_WORK_LIMIT;
    }
    return why;
}

/* The reason that says the most. */
static CpRouteReason stronger(CpRouteReason first, CpRouteReason second)
{
    static const CpRouteReason order[] = {CP_ROUTE_CHECK_FAILED, CP_ROUTE_END_CLOSED,
                                          CP_ROUTE_NO_WAY, CP_ROUTE_REGION};
    for (uint32_t i = 0U; i < (uint32_t)(sizeof order / sizeof order[0]); ++i) {
        if (first == order[i] || second == order[i]) {
            return order[i];
        }
    }
    return CP_ROUTE_WORK_LIMIT;
}

/* The grid of the search that gave this reason, or 0 when no search did. */
static int32_t step_of(const CpRouteRun *run, const CpRoutePair *pair, CpRouteReason reason)
{
    if (run->why[pair->from] == reason) {
        return run->why_step[pair->from];
    }
    return run->why[pair->to] == reason ? run->why_step[pair->to] : 0;
}

void cp_route_explain(CpRouteRun *run)
{
    CpRouteResult *result = run->result;
    CpRoutePair pair = {0};
    result->partial_track = result->track_count;
    result->partial_via = result->via_count;
    if (!cp_route_pair(run, false, &pair)) {
        result->reason = CP_ROUTE_WORK_LIMIT;
        return;
    }
    int32_t step = result->step;
    const char *detail = result->detail;
    if (result->reason == CP_ROUTE_REASON_NONE) {
        result->reason = stronger(cp_route_reason(run, pair.from), cp_route_reason(run, pair.to));
        step = step_of(run, &pair, result->reason);
    }
    name_ends(run, &pair);
    put_part(run, &pair);
    if (has_layer(run, &pair)) {
        find_blockers(run, &pair);
    } else {
        result->reason = CP_ROUTE_NO_LAYER;
        result->blockers_known = true;
        step = 0;
    }
    result->step = step;
    result->detail = detail;
}
