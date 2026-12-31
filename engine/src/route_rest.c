#include "route_inner.h"

/* The smallest costs from each place of the grid to the goal, around the items.
 *
 * A place is a point of the grid on one layer. The costs are those of the search without
 * the corners, so a way is never cheaper than its measured cost. The search needs that to
 * find the cheapest way. There are nine states for each place, so to measure all places is
 * much faster than to search from all states. */

enum {
    /* The places are measured up to this cost behind the first start. The corners of a way
     * cost less in most cases. If not, the search is only slower. */
    EXTRA = 600,
    /* The work for one place. */
    STEPS_PER_PLACE = 32
};

/* Use a way to a place if it is the cheapest one. */
static void visit(CpRouteSearch *search, uint32_t place, uint32_t cost) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (cost < search->around[place]) {
        search->around[place] = cost;
        cp_route_push(search, place, cost);
    }
}

/* Visit all places that one step or one via reaches. A step costs the same in both
 * directions. */
static void go_on(CpRouteRun *run, uint32_t place)
{
    const CpRouteGrid *grid = &run->grid;
    CpRouteSearch *search = &run->search;
    const uint32_t cost = search->current;
    const uint32_t slot = place / grid->points;
    const uint32_t point = place % grid->points;
    const uint32_t first = place - point;
    const bool tracks = (bool)((grid->track_slots >> slot & 1U) != 0U);
    for (uint32_t i = 0U; i < (uint32_t)CP_ROUTE_DIRECTIONS && tracks; ++i) {
        uint32_t next = 0U;
        const uint32_t step = cp_route_next(run, point, i, &next)
            ? cp_route_step_cost(run, first, point, i, next) : 0U;
        if (step > 0U) {
            visit(search, first + next, cost + step);
        }
    }
    const uint32_t via = cp_route_via_cost(run, point);
    for (uint32_t i = 0U; i < grid->slot_count && via > 0U; ++i) {
        visit(search, i * grid->points + point, cost + via);
    }
}

static void clear(CpRouteRun *run)
{
    CpRouteSearch *search = &run->search;
    cp_route_clear_queue(search);
    search->stop = UINT32_MAX;
    for (uint32_t i = 0U; i < run->grid.points * run->grid.slot_count; ++i) {
        search->around[i] = UINT32_MAX;
    }
}

/* Start from the marked places and the links from first to last. */
static void begin(CpRouteRun *run, uint32_t mark, uint32_t first, uint32_t last) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpRouteGrid *grid = &run->grid;
    CpRouteSearch *search = &run->search;
    for (uint32_t i = 0U; i < grid->points * grid->slot_count; ++i) {
        if ((grid->goal[i] & mark) != 0U && cp_route_can_end(run, i)) {
            visit(search, i, 0U);
        }
    }
    for (uint32_t i = first; i < last; ++i) {
        const CpRouteLink *link = &search->links[i];
        visit(search, link->slot * grid->points + link->point, link->cost);
    }
}

/* Take the place with the lowest cost. Return false when there is none. Without work that is left,
 * the costs are not complete. */
static bool next_place(const CpRouteRun *run, CpRouteSearch *search, uint32_t *place)
{
    search->full = (bool)(search->full || !cp_route_has_work(run));
    cp_route_spend(run, (uint64_t)STEPS_PER_PLACE);
    bool found = cp_route_pop(search, place);
    /* An entry is old when a cheaper way to its place came first. */
    while (found && search->around[*place] != search->current) {
        found = cp_route_pop(search, place);
    }
    return (bool)(found && !search->full);
}

bool cp_route_measure(CpRouteRun *run)
{
    const uint32_t starts = (uint32_t)CP_ROUTE_START_HERE | (uint32_t)CP_ROUTE_START_LINK;
    CpRouteSearch *search = &run->search;
    uint32_t place = 0U;
    bool found = false;
    clear(run);
    if (search->target == CP_BOARD_NONE) {
        begin(run, (uint32_t)CP_ROUTE_GOAL_HERE, search->goal_links, search->link_count);
    } else {
        visit(search, search->target, 0U);
    }
    while (next_place(run, search, &place)) {
        if (!found && (run->grid.goal[place] & starts) != 0U) {
            found = true;
            search->stop = search->current + (uint32_t)EXTRA;
        }
        go_on(run, place);
        run->result->searched++;
    }
    search->beyond = search->stop;
    return (bool)(found && !search->full);
}

uint32_t cp_route_reach_all(CpRouteRun *run)
{
    CpRouteSearch *search = &run->search;
    uint32_t nearest = CP_BOARD_NONE;
    uint32_t least = UINT32_MAX;
    uint32_t place = 0U;
    clear(run);
    search->edge_reached = false;
    begin(run, (uint32_t)CP_ROUTE_START_HERE, 0U, search->goal_links);
    while (next_place(run, search, &place)) {
        const uint32_t distance = cp_route_straight(run, place % run->grid.points);
        nearest = distance < least ? place : nearest;
        least = distance < least ? distance : least;
        go_on(run, place);
        run->result->searched++;
    }
    return nearest;
}
