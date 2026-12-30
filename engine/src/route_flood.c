#include "route_inner.h"

/* A proof that a group has no way out of a place.
 *
 * This looks at all places of the grid that new copper can reach from the group, without
 * the angles between the tracks. So it reaches each place that the search can reach, and
 * some more. When it leaves the region or reaches a goal, that shows nothing. When it does
 * not, there is no way on this grid. The region has all ends of the group.
 *
 * It has only one byte for each place, so it can look at a much larger region than the
 * search with the same memory. */

enum {
    /* A power of two. The queue has only the places at the border of the part that was
     * reached. */
    QUEUE = 1048576,
    /* The work for one place. */
    STEPS_PER_PLACE = 16
};

typedef struct {
    uint32_t *places;
    uint32_t first;
    uint32_t count;
    bool at_goal;
} Queue;

/* Put a place into the queue once. */
static void visit(CpRouteRun *run, Queue *queue, uint32_t place)
{
    const uint32_t goals = (uint32_t)CP_ROUTE_GOAL_HERE | (uint32_t)CP_ROUTE_GOAL_LINK;
    uint8_t *mark = &run->grid.goal[place];
    if ((*mark & (uint32_t)CP_ROUTE_REACHED) != 0U) {
        return;
    }
    if (queue->count >= (uint32_t)QUEUE) {
        run->search.full = true;
        return;
    }
    queue->at_goal = (bool)(queue->at_goal || (*mark & goals) != 0U);
    *mark |= (uint8_t)CP_ROUTE_REACHED;
    queue->places[(queue->first + queue->count) % (uint32_t)QUEUE] = place;
    queue->count++;
}

/* Visit all places that a track or via reaches from the first place of the queue. */
static void go_on(CpRouteRun *run, Queue *queue)
{
    const CpRouteGrid *grid = &run->grid;
    const uint32_t place = queue->places[queue->first];
    const uint32_t slot = place / grid->points;
    const uint32_t point = place % grid->points;
    const uint32_t start = place - point;
    const bool tracks = (bool)((grid->track_slots >> slot & 1U) != 0U);
    queue->first = (queue->first + 1U) % (uint32_t)QUEUE;
    queue->count--;
    for (uint32_t i = 0U; i < (uint32_t)CP_ROUTE_DIRECTIONS && tracks; ++i) {
        uint32_t next = 0U;
        if (cp_route_next(run, point, i, &next)
            && !cp_route_line_closed(&grid->narrow[start], point, i, next)) {
            visit(run, queue, start + next);
        }
    }
    const bool via = (bool)((grid->via[point] & (uint32_t)CP_ROUTE_POINT_CLOSED) == 0U);
    for (uint32_t i = 0U; i < grid->slot_count && via; ++i) {
        visit(run, queue, i * grid->points + point);
    }
}

/* Mark the goals, and visit all places where new copper can start. */
static void start(CpRouteRun *run, Queue *queue)
{
    CpRouteGrid *grid = &run->grid;
    CpRouteSearch *search = &run->search;
    const uint32_t cells = grid->points * grid->slot_count;
    cp_route_grid_goals(run);
    cp_route_links(run, run->starts);
    search->goal_links = search->link_count;
    cp_route_links(run, run->goals);
    for (uint32_t i = search->goal_links; i < search->link_count; ++i) {
        const CpRouteLink *link = &search->links[i];
        grid->goal[link->slot * grid->points + link->point] |= (uint8_t)CP_ROUTE_GOAL_LINK;
    }
    for (uint32_t i = 0U; i < search->goal_links; ++i) {
        visit(run, queue, search->links[i].slot * grid->points + search->links[i].point);
    }
    for (uint32_t i = 0U; i < cells; ++i) {
        if ((grid->goal[i] & (uint32_t)CP_ROUTE_START_HERE) != 0U && cp_route_can_end(run, i)) {
            visit(run, queue, i);
        }
    }
}

CpRouteFind cp_route_flood(CpRouteRun *run)
{
    CpRouteSearch *search = &run->search;
    CpRouteArena *arena = &run->arena;
    const uint32_t cells = run->grid.points * run->grid.slot_count;
    Queue queue = {0};
    *search = (CpRouteSearch){0};
    search->links = cp_route_reserve(arena, CP_ROUTE_MAX_LINKS, sizeof *search->links);
    queue.places = cp_route_reserve(arena, QUEUE, sizeof *queue.places);
    if (arena->full) {
        return CP_ROUTE_SEARCH_FULL;
    }
    start(run, &queue);
    const bool closed = (bool)(queue.count == 0U);
    bool more = (bool)!closed;
    for (uint32_t i = 0U; i < cells && more; ++i) {
        go_on(run, &queue);
        run->result->searched++;
        cp_route_spend(run, (uint64_t)STEPS_PER_PLACE);
        search->full = (bool)(search->full || !cp_route_has_work(run));
        more = (bool)(queue.count > 0U && !queue.at_goal && !search->edge_reached
                      && !search->full);
    }
    if (search->full) {
        return CP_ROUTE_SEARCH_FULL;
    }
    if (queue.at_goal || search->edge_reached) {
        return CP_ROUTE_SEARCH_EDGE;
    }
    return closed ? CP_ROUTE_SEARCH_NO_START : CP_ROUTE_SEARCH_CLOSED;
}
