#include "route_inner.h"

/* Connect all groups of a net, one after the other. */

void cp_route_clear(CpRouteResult *result)
{
    static const char none[] = "";
    CpRouteResult empty = {0};
    empty.tracks = result->tracks;
    empty.track_capacity = result->tracks == NULL ? 0U : result->track_capacity;
    empty.vias = result->vias;
    empty.via_capacity = result->vias == NULL ? 0U : result->via_capacity;
    empty.work_limit = result->work_limit > 0U && result->work_limit < (uint64_t)CP_ROUTE_WORK
        ? result->work_limit : (uint64_t)CP_ROUTE_WORK;
    empty.outcome = CP_ROUTE_REFUSED;
    empty.missing = CP_BOARD_NONE;
    empty.detail = none;
    empty.open_from = CP_BOARD_NONE;
    empty.open_to = CP_BOARD_NONE;
    *result = empty;
}

bool cp_route_start(CpRouteRun *run)
{
    const CpRouteScene *scene = run->scene;
    CpRouteArena *arena = &run->arena;
    const size_t holes = (size_t)CP_ROUTE_MAX_NEW_HOLES;
    const size_t groups = (size_t)CP_ROUTE_MAX_GROUPS;
    const size_t vertices = (size_t)CP_ROUTE_MAX_VERTICES;
    run->end_capacity = scene->end_count + (uint32_t)CP_ROUTE_MAX_NEW_ENDS;
    run->boxes = cp_route_reserve(arena, scene->item_count + holes, sizeof *run->boxes);
    run->holes = cp_route_reserve(arena, holes, sizeof *run->holes);
    run->hole_points = cp_route_reserve(arena, holes, sizeof *run->hole_points);
    run->ends = cp_route_reserve(arena, run->end_capacity, sizeof *run->ends);
    run->end_boxes = cp_route_reserve(arena, run->end_capacity, sizeof *run->end_boxes);
    run->end_points = cp_route_reserve(arena, (size_t)CP_ROUTE_MAX_NEW_ENDS * 2U,
                                       sizeof *run->end_points);
    run->between = cp_route_reserve(arena, groups * groups, sizeof *run->between);
    run->path = cp_route_reserve(arena, vertices, sizeof *run->path);
    run->draft = cp_route_reserve(arena, vertices, sizeof *run->draft);
    run->kept = cp_route_reserve(arena, vertices, sizeof *run->kept);
    if (arena->full) {
        return false;
    }
    for (uint32_t i = 0U; i < scene->item_count; ++i) {
        (void)cp_geom_box(&scene->items[i].shape, &run->boxes[i]);
        run->movable = (bool)(run->movable || scene->items[i].movable);
    }
    cp_route_make_strips(run);
    run->mark = arena->used;
    for (uint32_t i = 0U; i < scene->end_count; ++i) {
        run->ends[i] = scene->ends[i];
        (void)cp_geom_box(&scene->ends[i].shape, &run->end_boxes[i]);
    }
    run->end_count = scene->end_count;
    run->first_anchor = (uint32_t)holes;
    cp_route_groups(run);
    return true;
}

/* Add the new copper to the group of the start, and connect the group that it reached. */
static bool keep_path(CpRouteRun *run)
{
    const uint32_t group = run->start_group;
    bool room = true;
    for (uint32_t i = 1U; i < run->path_count; ++i) {
        const CpRouteVertex *from = &run->path[i - 1U];
        const CpRouteVertex *to = &run->path[i];
        const CpBoardPoint points[2] = {from->at, to->at};
        const bool via = (bool)(from->layer != to->layer);
        const CpRouteEnd end = {{points, via ? 1U : 2U,
                                 (via ? run->rule->via_size : to->width) / 2, false},
                                via ? UINT32_MAX : 1U << to->layer, group};
        cp_route_add_end(run, &end);
        room = (bool)(room && (!via || cp_route_add_hole(run, to->at)));
    }
    cp_route_join(run, group, run->groups[run->ends[run->reached].group]);
    return room;
}

/* A path without copper is a connection only when the two ends have one place in
 * common. */
static bool has_copper(const CpRouteRun *run)
{
    const CpRouteEnd *end = &run->ends[run->reached];
    /* A place in an area is not nearer than half of a track to its edge. */
    return (bool)(run->path_count > 1U || end->shape.filled
                  || cp_route_point_gap(run->path[0].at, &end->shape) < (double)end->shape.radius);
}

/* Is this end of the path on the copper of the end? An error of the rounding is 1 nm. */
static bool is_on_copper(const CpRouteEnd *end, const CpRouteVertex *vertex)
{
    const CpGeomShape place = {&vertex->at, 1U, 0, false};
    CpGeomGap gap = {0};
    return (bool)((end->layers >> vertex->layer & 1U) != 0U
                  && cp_geom_distance(&place, &end->shape, &gap) == CP_GEOM_OK
                  && gap.distance <= 1);
}

/* Does each piece of the path touch the piece before it? A track goes from one corner to the
 * next one. A via changes the layer, and it must do that at one place: put_part writes only its
 * second corner. */
static bool is_continuous(const CpRouteRun *run)
{
    bool joined = true;
    for (uint32_t i = 1U; i < run->path_count && joined; ++i) {
        const CpGeomSide piece = {run->path[i - 1U].at, run->path[i].at};
        joined = (bool)(run->path[i - 1U].layer == run->path[i].layer || cp_geom_is_point(piece));
    }
    return joined;
}

bool cp_route_is_joined(const CpRouteRun *run)
{
    if (run->path_count == 0U || run->reached >= run->end_count || !is_continuous(run)) {
        return false;
    }
    const CpRouteEnd *goal = &run->ends[run->reached];
    bool start = false;
    for (uint32_t i = 0U; i < run->end_count && !start; ++i) {
        start = (bool)(run->groups[run->ends[i].group] == run->start_group
                       && is_on_copper(&run->ends[i], &run->path[0]));
    }
    return (bool)(start && run->groups[goal->group] != run->start_group
                  && is_on_copper(goal, &run->path[run->path_count - 1U]));
}

/* Find a path and put it into the result. When two of its vias are too near to each
 * other, look for another path. */
static CpRouteReason find_path(CpRouteRun *run, const CpRoutePair *pair)
{
    for (uint32_t i = 0U; i < (uint32_t)CP_ROUTE_HOLE_TRIES; ++i) {
        CpRouteCheck check = {0};
        const CpRouteReason reason = cp_route_find(run, pair);
        if (reason != CP_ROUTE_REASON_NONE) {
            /* With an anchor, another pair of vias can have a way. */
            return i == 0U ? reason : CP_ROUTE_WORK_LIMIT;
        }
        const CpRouteFault fault = has_copper(run) && cp_route_is_joined(run)
            ? cp_route_put(run, &check) : CP_ROUTE_FAULT_NOT_CHECKED;
        if (*run->result->detail != '\0') {
            return CP_ROUTE_WORK_LIMIT;
        }
        if (fault != CP_ROUTE_FAULT_HOLES) {
            return fault == CP_ROUTE_FAULT_NONE ? CP_ROUTE_REASON_NONE : CP_ROUTE_CHECK_FAILED;
        }
        const uint32_t index = cp_route_near_via(run);
        if (index == 0U || !cp_route_add_hole(run, run->path[index].at)) {
            return CP_ROUTE_CHECK_FAILED;
        }
    }
    return CP_ROUTE_WORK_LIMIT;
}

/* Find and keep one connection. */
static CpRouteReason connect(CpRouteRun *run, const CpRoutePair *pair)
{
    const uint32_t holes = run->hole_count;
    const uint64_t dead = run->dead;
    run->first_anchor = holes;
    const CpRouteReason reason = find_path(run, pair);
    run->hole_count = holes;
    run->first_anchor = (uint32_t)CP_ROUTE_MAX_NEW_HOLES;
    if (reason == CP_ROUTE_WORK_LIMIT || reason == CP_ROUTE_CHECK_FAILED) {
        /* The searches with an anchor do not show that a group is closed. */
        run->dead = dead;
    }
    if (reason != CP_ROUTE_REASON_NONE) {
        if (run->dead == dead) {
            cp_route_set_tried(run, pair, reason);
        }
        return reason;
    }
    return keep_path(run) ? CP_ROUTE_REASON_NONE : CP_ROUTE_WORK_LIMIT;
}

/* Try the nearest pair that is left. Return false when nothing more is possible. */
static bool connect_next(CpRouteRun *run)
{
    CpRoutePair pair = {0};
    if (!cp_route_pair(run, true, &pair) || cp_route_has_no_layer(&pair)) {
        /* No pair is left that can have a way, but a new track can be on another end. */
        return cp_route_touch(run);
    }
    (void)connect(run, &pair);
    return *run->result->detail == '\0';
}

void cp_route_connect_groups(CpRouteRun *run, uint32_t first, uint32_t second) // NOLINT(bugprone-easily-swappable-parameters)
{
    /* After each new connection, some of the other groups can get a new try. */
    const uint32_t limit = (uint32_t)CP_ROUTE_MAX_GROUPS * (uint32_t)CP_ROUTE_MAX_GROUPS;
    bool more = true;
    run->result->connections = cp_route_open_count(run) - 1U;
    for (uint32_t i = 0U; i < limit && more; ++i) {
        more = (bool)(cp_route_has_work(run) && connect_next(run)
                      && (first == second || run->groups[first] != run->groups[second]));
    }
    run->result->missing = cp_route_open_count(run) - 1U;
}

static int64_t length_of(const CpRouteResult *result)
{
    int64_t length = 0;
    for (uint32_t i = 0U; i < result->track_count; ++i) {
        const CpGeomSide line = {result->tracks[i].from, result->tracks[i].to};
        length += cp_geom_round(cp_geom_span(line));
    }
    return length;
}

CpRouteOutcome cp_route_connect(const CpRouteScene *scene, const CpRouteRule *rule,
                                const CpRouteMemory *memory, CpRouteResult *result)
{
    if (result == NULL) {
        return CP_ROUTE_REFUSED;
    }
    cp_route_clear(result);
    result->reason = cp_route_input(scene, rule, memory, &result->detail);
    if (result->reason != CP_ROUTE_REASON_NONE) {
        return CP_ROUTE_REFUSED;
    }
    CpRouteRun run = {0};
    run.scene = scene;
    run.rule = rule;
    run.result = result;
    run.arena.bytes = memory->bytes;
    run.arena.size = memory->size;
    if (!cp_route_start(&run)) {
        result->reason = CP_ROUTE_TOO_LARGE;
        result->detail = "memory";
        return CP_ROUTE_REFUSED;
    }
    result->outcome = CP_ROUTE_PARTIAL;
    cp_route_connect_groups(&run, 0U, 0U);
    result->partial_track = result->track_count;
    result->partial_via = result->via_count;
    if (result->missing == 0U) {
        result->outcome = CP_ROUTE_COMPLETE;
    } else {
        result->reason = *result->detail != '\0' ? CP_ROUTE_WORK_LIMIT : CP_ROUTE_REASON_NONE;
        cp_route_explain(&run);
        if (result->reason == CP_ROUTE_REGION && !cp_route_has_work(&run)) {
            /* Other pairs were not tried. */
            result->reason = CP_ROUTE_WORK_LIMIT;
            result->step = 0;
        }
    }
    result->length = length_of(result);
    return result->outcome;
}
