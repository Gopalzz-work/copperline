#include "route_inner.h"

/* The search for the cheapest way between two groups of copper.
 *
 * A state is a point of the grid on one layer, with the direction in which the track
 * arrives. The next track can go on in this direction or turn by 45 degrees. The
 * search takes the states in the order of their cost plus the smallest possible
 * cost to the goal, so the first complete way is the cheapest one on this grid. There is
 * one exception: on the finest grid, a way can end on the copper of a wide track, and
 * the cost of the part to its middle line counts too. So a way that is cheaper by less than
 * this part can stay unused.
 *
 * At first the search knows only the cost to the goal on an empty board. That is good for a
 * short way. When it did not find a way after SHORT_SEARCH states, route_rest.c measures the
 * cost to the goal around the items, and the search starts again with these values. It then
 * looks at few states beside the cheapest way.
 *
 * All costs are whole numbers, and equal costs have a fixed order. So the result
 * is the same on each computer. */

enum {
    /* A power of two, larger than two times the cost of the most expensive move. */
    BUCKETS = 65536,
    COST_BITS = 24,
    LAST_STAMP = 255,
    ROOT = 255,
    NARROW_BIT = 16,
    DIRECTION_BITS = 15,
    /* The smallest number of queue entries for each point of the grid. */
    ENTRIES_EACH = 2,
    SHORT_SEARCH = 4096,
    /* The work for one state, and to prepare one state of the grid. */
    STEPS_PER_STATE = 64,
    STEPS_TO_PREPARE = 1
};

static const uint32_t cost_mask = 0xFFFFFFU;
static const int32_t step_x[CP_ROUTE_DIRECTIONS] = {1, 1, 0, -1, -1, -1, 0, 1};
static const int32_t step_y[CP_ROUTE_DIRECTIONS] = {0, 1, 1, 1, 0, -1, -1, -1};

/* The parts of the number of a state. */
typedef struct {
    uint32_t slot;
    uint32_t point;
    uint32_t direction;
} State;

/* A move to a new state. */
typedef struct {
    uint32_t state;
    uint32_t cost;
    uint8_t from;
} Move;

static uint32_t pack(const CpRouteGrid *grid, const State *state)
{
    return (state->slot * grid->points + state->point) * (uint32_t)CP_ROUTE_STATES
        + state->direction;
}

static State unpack(const CpRouteGrid *grid, uint32_t number)
{
    const uint32_t place = number / (uint32_t)CP_ROUTE_STATES;
    const State state = {place / grid->points, place % grid->points,
                         number % (uint32_t)CP_ROUTE_STATES};
    return state;
}

/* ---- Costs --------------------------------------------------------------- */

static bool has_cost(const CpRouteSearch *search, uint32_t state)
{
    return (bool)(search->cost[state] >> COST_BITS == search->stamp);
}

/* The smallest possible cost of the tracks from a point to the goal. It is 0 when no goal
 * is near the grid. */
static uint32_t measure_goal(const CpRouteRun *run, uint32_t point)
{
    const CpBoardPoint at = cp_route_at(&run->grid, point);
    uint32_t best = UINT32_MAX;
    for (uint32_t i = 0U; i < run->search.goal_count; ++i) {
        const CpBoardBox *box = &run->search.goals[i];
        const int64_t left = (int64_t)box->min.x - at.x;
        const int64_t right = (int64_t)at.x - box->max.x;
        const int64_t above = (int64_t)box->min.y - at.y;
        const int64_t below = (int64_t)at.y - box->max.y;
        const int64_t across = left > right ? left : right;
        const int64_t down = above > below ? above : below;
        const uint32_t cost = cp_route_cost(&run->grid, across > 0 ? across : 0,
                                            down > 0 ? down : 0);
        best = cost < best ? cost : best;
    }
    return best == UINT32_MAX ? 0U : best;
}

/* The same, but each point is measured one time only. */
uint32_t cp_route_straight(CpRouteRun *run, uint32_t point)
{
    uint32_t *rest = &run->search.rest[point];
    if (*rest == UINT32_MAX) {
        *rest = measure_goal(run, point);
    }
    return *rest;
}

/* The smallest cost from a place to the goal that is known. */
static uint32_t rest_of(CpRouteRun *run, uint32_t slot, uint32_t point) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpRouteSearch *search = &run->search;
    if (!search->exact) {
        return cp_route_straight(run, point);
    }
    const uint32_t rest = search->around[slot * run->grid.points + point];
    return rest < search->beyond ? rest : search->beyond;
}

/* ---- The queue ------------------------------------------------------------ */

void cp_route_clear_queue(CpRouteSearch *search)
{
    for (uint32_t i = 0U; i < (uint32_t)BUCKETS; ++i) {
        search->buckets[i] = CP_BOARD_NONE;
    }
    search->entry_used = 0U;
    search->entry_free = CP_BOARD_NONE;
    search->current = 0U;
    search->queued = 0U;
}

void cp_route_push(CpRouteSearch *search, uint32_t number, uint32_t f) // NOLINT(bugprone-easily-swappable-parameters)
{
    uint32_t entry = search->entry_free;
    if (entry != CP_BOARD_NONE) {
        search->entry_free = search->entries[entry].next;
    } else if (search->entry_used < search->entry_count) {
        entry = search->entry_used;
        search->entry_used++;
    } else {
        search->full = true;
        return;
    }
    const uint32_t f_now = f < search->current ? search->current : f;
    if (f_now - search->current >= (uint32_t)BUCKETS) {
        search->full = true;
        return;
    }
    uint32_t *bucket = &search->buckets[f_now % (uint32_t)BUCKETS];
    search->entries[entry].state = number;
    search->entries[entry].next = *bucket;
    *bucket = entry;
    search->queued++;
}

bool cp_route_pop(CpRouteSearch *search, uint32_t *number)
{
    for (uint32_t i = 0U; i < (uint32_t)BUCKETS && search->queued > 0U; ++i) {
        uint32_t *bucket = &search->buckets[search->current % (uint32_t)BUCKETS];
        if (search->current >= search->stop) {
            return false;
        }
        if (*bucket != CP_BOARD_NONE) {
            const uint32_t entry = *bucket;
            *number = search->entries[entry].state;
            *bucket = search->entries[entry].next;
            search->entries[entry].next = search->entry_free;
            search->entry_free = entry;
            search->queued--;
            return true;
        }
        search->current++;
    }
    return false;
}

/* Use the move if it is cheaper than each earlier way to the state. */
static void offer(CpRouteRun *run, const Move *move)
{
    CpRouteSearch *search = &run->search;
    if (move->cost >= cost_mask) {
        search->full = true;
        return;
    }
    if (has_cost(search, move->state)
        && (search->cost[move->state] & cost_mask) <= move->cost) {
        return;
    }
    search->cost[move->state] = search->stamp << COST_BITS | move->cost;
    search->from[move->state] = move->from;
    const State state = unpack(&run->grid, move->state);
    cp_route_push(search, move->state, move->cost + rest_of(run, state.slot, state.point));
}

/* Put the starts into the queue that are not more expensive than half of the
 * queue. The others wait, and the queue stops at the cheapest one. */
static void push_roots(CpRouteRun *run)
{
    CpRouteSearch *search = &run->search;
    uint32_t left = 0U;
    search->stop = UINT32_MAX;
    for (uint32_t i = 0U; i < search->root_count; ++i) {
        const CpRouteRoot root = search->roots[i];
        if (root.f < search->current + (uint32_t)BUCKETS / 2U) {
            const Move move = {root.state, root.cost, (uint8_t)ROOT};
            offer(run, &move);
        } else {
            search->roots[left] = root;
            search->stop = root.f < search->stop ? root.f : search->stop;
            left++;
        }
    }
    search->root_count = left;
}

/* Take the state with the lowest cost. Return false when the queue is empty. */
static bool next_state(CpRouteRun *run, uint32_t *state)
{
    CpRouteSearch *search = &run->search;
    bool found = cp_route_pop(search, state);
    /* Each turn takes at least one start. */
    for (uint32_t i = 0U; i < (uint32_t)CP_ROUTE_MAX_ROOTS && !found && search->root_count > 0U;
         ++i) {
        search->current = search->stop;
        push_roots(run);
        found = cp_route_pop(search, state);
    }
    return found;
}

/* ---- Moves ----------------------------------------------------------------- */

/* The first point can be closed for a wide track when a narrow one or a via ends there. */
bool cp_route_line_closed(const uint8_t *plane, uint32_t point, uint32_t direction, // NOLINT(bugprone-easily-swappable-parameters)
                          uint32_t next)
{
    const uint32_t half = (uint32_t)CP_ROUTE_DIRECTIONS / 2U;
    const uint32_t owner = direction < half ? point : next;
    const uint32_t line = (uint32_t)CP_ROUTE_LINE << direction % half;
    return (bool)(((plane[next] | plane[point]) & (uint32_t)CP_ROUTE_POINT_CLOSED) != 0U
                  || (plane[owner] & line) != 0U);
}

bool cp_route_next(CpRouteRun *run, uint32_t point, uint32_t direction, uint32_t *next) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpRouteGrid *grid = &run->grid;
    const int32_t column = (int32_t)(point % (uint32_t)grid->columns) + step_x[direction];
    const int32_t row = (int32_t)(point / (uint32_t)grid->columns) + step_y[direction];
    const uint32_t sides = (column >= grid->columns ? 1U : 0U) | (row >= grid->rows ? 2U : 0U)
        | (column < 0 ? 4U : 0U) | (row < 0 ? 8U : 0U);
    if (sides != 0U) {
        run->search.edge_reached = (bool)(run->search.edge_reached
                                          || (sides & grid->open_sides) != 0U);
        return false;
    }
    *next = (uint32_t)row * (uint32_t)grid->columns + (uint32_t)column;
    return true;
}

/* The factor for a step through an item. */
static uint32_t through_factor(const CpRouteGrid *grid, uint32_t place, uint32_t point, // NOLINT(bugprone-easily-swappable-parameters)
                               uint32_t direction, uint32_t next)
{
    if (!cp_route_line_closed(&grid->narrow[place], point, direction, next)) {
        return 1U;
    }
    return cp_route_line_closed(&grid->fixed[place], point, direction, next)
        ? (uint32_t)CP_ROUTE_BLOCKED_FACTOR : (uint32_t)CP_ROUTE_MOVED_FACTOR;
}

uint32_t cp_route_step_cost(const CpRouteRun *run, uint32_t place, uint32_t point, // NOLINT(bugprone-easily-swappable-parameters)
                            uint32_t direction, uint32_t next)
{
    const CpRouteGrid *grid = &run->grid;
    const uint32_t cost = direction % 2U == 0U ? (uint32_t)CP_ROUTE_STEP_COST
        : (uint32_t)CP_ROUTE_DIAGONAL;
    if (run->through) {
        return cost * through_factor(grid, place, point, direction, next);
    }
    if (!cp_route_line_closed(&grid->wide[place], point, direction, next)) {
        return cost;
    }
    if (grid->wide == grid->narrow
        || cp_route_line_closed(&grid->narrow[place], point, direction, next)) {
        return 0U;
    }
    return cost * (uint32_t)CP_ROUTE_NARROW_FACTOR;
}

/* Move one step in the direction of from. before has the cost and the direction before it. */
static void move_on(CpRouteRun *run, const State *from, const Move *before)
{
    const CpRouteGrid *grid = &run->grid;
    uint32_t next = 0U;
    if (!cp_route_next(run, from->point, from->direction, &next)) {
        return;
    }
    const uint32_t cost = cp_route_step_cost(run, from->slot * grid->points, from->point,
                                             from->direction, next);
    if (cost == 0U) {
        return;
    }
    const bool narrow = (bool)(!run->through && cost > (uint32_t)CP_ROUTE_DIAGONAL);
    const State to = {from->slot, next, from->direction};
    const Move move = {pack(grid, &to), before->cost + cost,
                       (uint8_t)(before->from | (narrow ? (uint32_t)NARROW_BIT : 0U))};
    offer(run, &move);
}

static void add_moves(CpRouteRun *run, const State *state, uint32_t cost)
{
    const uint32_t directions = (uint32_t)CP_ROUTE_DIRECTIONS;
    const bool free = (bool)(state->direction == (uint32_t)CP_ROUTE_FREE);
    const uint32_t count = free ? directions : 3U;
    for (uint32_t i = 0U; i < count; ++i) {
        /* Straight on first, then a turn to each side. */
        const uint32_t turn = i == 2U ? directions - 1U : i;
        State from = *state;
        from.direction = free ? i : (state->direction + turn) % directions;
        const uint32_t bend = free || i == 0U ? 0U : run->search.bend_cost;
        const Move before = {0U, cost + bend, (uint8_t)state->direction};
        move_on(run, &from, &before);
    }
}

uint32_t cp_route_via_cost(const CpRouteRun *run, uint32_t point)
{
    const CpRouteGrid *grid = &run->grid;
    const uint32_t closed = (uint32_t)CP_ROUTE_POINT_CLOSED;
    if (run->rule->via_size == 0 || (grid->via[point] & (uint32_t)CP_ROUTE_NO_VIA) != 0U) {
        return 0U;
    }
    if ((grid->via[point] & closed) == 0U) {
        return run->search.via_cost;
    }
    if (!run->through) {
        return 0U;
    }
    return run->search.via_cost * ((grid->fixed_via[point] & closed) != 0U
        ? (uint32_t)CP_ROUTE_CLOSED_VIA_FACTOR : (uint32_t)CP_ROUTE_MOVED_VIA_FACTOR);
}

static void add_vias(CpRouteRun *run, const State *state, uint32_t cost)
{
    const CpRouteGrid *grid = &run->grid;
    const uint32_t via = cp_route_via_cost(run, state->point);
    for (uint32_t slot = 0U; slot < grid->slot_count && via > 0U; ++slot) {
        if (slot != state->slot) {
            const State to = {slot, state->point, (uint32_t)CP_ROUTE_FREE};
            const Move move = {pack(grid, &to), cost + via, (uint8_t)state->slot};
            offer(run, &move);
        }
    }
}

/* ---- The goal ------------------------------------------------------------- */

static void finish_links(CpRouteRun *run, const State *state, uint32_t cost)
{
    CpRouteSearch *search = &run->search;
    for (uint32_t i = search->goal_links; i < search->link_count; ++i) {
        const CpRouteLink *link = &search->links[i];
        if (link->point != state->point || link->slot != state->slot) {
            continue;
        }
        /* The track goes through the link in the opposite direction. */
        const uint8_t back = link->in >= (uint8_t)CP_ROUTE_FREE ? link->in
            : (uint8_t)((link->in + 4U) % (uint32_t)CP_ROUTE_DIRECTIONS);
        const uint32_t turn = cp_route_turn((uint8_t)state->direction, back);
        const uint32_t total = cost + link->cost + (turn == 1U ? search->bend_cost : 0U);
        if (turn <= 1U && total < search->best.cost) {
            search->best.cost = total;
            search->best.state = pack(&run->grid, state);
            search->best.link = i;
        }
    }
}

static void finish(CpRouteRun *run, const State *state, uint32_t cost)
{
    CpRouteSearch *search = &run->search;
    const uint8_t goal = run->grid.goal[(size_t)state->slot * run->grid.points + state->point];
    if ((goal & (uint32_t)CP_ROUTE_GOAL_HERE) != 0U && cost < search->best.cost) {
        search->best.cost = cost;
        search->best.state = pack(&run->grid, state);
        search->best.link = CP_BOARD_NONE;
    }
    if ((goal & (uint32_t)CP_ROUTE_GOAL_LINK) != 0U) {
        finish_links(run, state, cost);
    }
}

/* ---- Preparation ------------------------------------------------------------ */

bool cp_route_search_memory(CpRouteRun *run)
{
    CpRouteSearch *search = &run->search;
    CpRouteArena *arena = &run->arena;
    const size_t cells = (size_t)run->grid.points * run->grid.slot_count;
    const size_t states = cells * (size_t)CP_ROUTE_STATES;
    *search = (CpRouteSearch){0};
    search->target = CP_BOARD_NONE;
    search->state_count = (uint32_t)states;
    search->cost = cp_route_reserve(arena, states, sizeof *search->cost);
    search->from = cp_route_reserve(arena, states, 1U);
    search->rest = cp_route_reserve(arena, run->grid.points, sizeof *search->rest);
    search->around = cp_route_reserve(arena, cells, sizeof *search->around);
    search->entry_count = (uint32_t)(cells * (size_t)ENTRIES_EACH) + (uint32_t)CP_ROUTE_MAX_ROOTS;
    search->entries = cp_route_reserve(arena, search->entry_count, sizeof *search->entries);
    search->buckets = cp_route_reserve(arena, BUCKETS, sizeof *search->buckets);
    search->roots = cp_route_reserve(arena, CP_ROUTE_MAX_ROOTS, sizeof *search->roots);
    search->links = cp_route_reserve(arena, CP_ROUTE_MAX_LINKS, sizeof *search->links);
    cp_route_spend(run, (uint64_t)STEPS_TO_PREPARE * states);
    if (arena->full || !cp_route_has_work(run)) {
        return false;
    }
    for (size_t i = 0U; i < states; ++i) {
        search->cost[i] = 0U;
    }
    const uint32_t step_cost = (uint32_t)CP_ROUTE_STEP_COST;
    search->bend_cost = (uint32_t)(CP_ROUTE_BEND_NM / run->grid.step) * step_cost;
    search->via_cost = (uint32_t)(CP_ROUTE_VIA_NM / run->grid.step) * step_cost;
    return true;
}

static void include(CpBoardBox *box, const CpBoardBox *other)
{
    box->min.x = other->min.x < box->min.x ? other->min.x : box->min.x;
    box->min.y = other->min.y < box->min.y ? other->min.y : box->min.y;
    box->max.x = other->max.x > box->max.x ? other->max.x : box->max.x;
    box->max.y = other->max.y > box->max.y ? other->max.y : box->max.y;
}

/* Can this box have a part in the grid? */
static bool near_grid(const CpRouteRun *run, const CpBoardBox *box)
{
    const CpRouteGrid *grid = &run->grid;
    const int64_t step = grid->step;
    return (bool)(box->max.x >= grid->origin.x - step && box->max.y >= grid->origin.y - step
                  && box->min.x <= grid->origin.x + step * grid->columns
                  && box->min.y <= grid->origin.y + step * grid->rows);
}

/* The boxes of the goal. When there are many, the last box has the rest. */
static void goal_boxes(CpRouteRun *run)
{
    CpRouteSearch *search = &run->search;
    search->goal_count = 0U;
    for (uint32_t i = 0U; i < run->end_count; ++i) {
        const CpRouteEnd *end = &run->ends[i];
        if (!cp_route_in_groups(run, end, run->goals) || !near_grid(run, &run->end_boxes[i])) {
            continue;
        }
        /* A point of the grid beside a line is a goal too. */
        const int32_t margin = (end->shape.count == 1U ? 0 : run->grid.step)
            + (end->shape.filled ? end->shape.radius : 0);
        CpBoardBox box = {{INT32_MAX, INT32_MAX}, {INT32_MIN, INT32_MIN}};
        for (uint32_t k = 0U; k < end->shape.count; ++k) {
            const CpBoardPoint at = end->shape.points[k];
            const CpBoardBox place = {{at.x - margin, at.y - margin},
                                      {at.x + margin, at.y + margin}};
            include(&box, &place);
        }
        if (search->goal_count < (uint32_t)CP_ROUTE_DIRECTIONS) {
            search->goals[search->goal_count] = box;
            search->goal_count++;
        } else {
            include(&search->goals[CP_ROUTE_DIRECTIONS - 1], &box);
        }
    }
}

static void add_root(CpRouteRun *run, const State *state, uint32_t cost)
{
    CpRouteSearch *search = &run->search;
    if (search->root_count >= (uint32_t)CP_ROUTE_MAX_ROOTS) {
        search->full = true;
        return;
    }
    CpRouteRoot *root = &search->roots[search->root_count];
    root->state = pack(&run->grid, state);
    root->cost = cost;
    root->f = cost + rest_of(run, state->slot, state->point);
    search->root_count++;
}

/* Start from each point of the grid on a track or area of the start, in one layer.
 * Return true when a track or area of the goal has an open point there. */
static bool add_line_roots(CpRouteRun *run, uint32_t slot)
{
    const CpRouteGrid *grid = &run->grid;
    const uint32_t first = slot * grid->points;
    const uint8_t *goal = &grid->goal[first];
    uint32_t marks = 0U;
    for (uint32_t i = 0U; i < grid->points; ++i) {
        if (goal[i] == 0U || !cp_route_can_end(run, first + i)) {
            continue;
        }
        marks |= goal[i];
        if ((goal[i] & (uint32_t)CP_ROUTE_START_HERE) != 0U) {
            const State state = {slot, i, (uint32_t)CP_ROUTE_FREE};
            add_root(run, &state, 0U);
        }
    }
    return (bool)((marks & (uint32_t)CP_ROUTE_GOAL_HERE) != 0U);
}

/* A new number for the costs, so that the old ones are not valid. */
static void new_stamp(CpRouteSearch *search)
{
    if (search->stamp == (uint32_t)LAST_STAMP) {
        for (uint32_t i = 0U; i < search->state_count; ++i) {
            search->cost[i] = 0U;
        }
        search->stamp = 0U;
    }
    search->stamp++;
}

/* Mark the places where the links of the start and of the goal end. */
static void mark_links(CpRouteRun *run)
{
    const CpRouteSearch *search = &run->search;
    for (uint32_t i = 0U; i < search->link_count; ++i) {
        const CpRouteLink *link = &search->links[i];
        run->grid.goal[link->slot * run->grid.points + link->point] |=
            (uint8_t)(i < search->goal_links ? CP_ROUTE_START_LINK : CP_ROUTE_GOAL_LINK);
    }
}

static bool prepare(CpRouteRun *run)
{
    CpRouteSearch *search = &run->search;
    CpRouteGrid *grid = &run->grid;
    new_stamp(search);
    cp_route_clear_queue(search);
    search->root_count = 0U;
    search->link_count = 0U;
    search->edge_reached = false;
    search->full = false;
    search->near_state = CP_BOARD_NONE;
    search->near_distance = UINT32_MAX;
    search->best = (CpRouteBest){UINT32_MAX, CP_BOARD_NONE, CP_BOARD_NONE};
    goal_boxes(run);
    for (uint32_t i = 0U; i < grid->points; ++i) {
        search->rest[i] = UINT32_MAX;
    }
    cp_route_grid_goals(run);
    cp_route_links(run, run->starts);
    search->goal_links = search->link_count;
    cp_route_links(run, run->goals);
    for (uint32_t i = 0U; i < search->goal_links; ++i) {
        const CpRouteLink *link = &search->links[i];
        const State state = {link->slot, link->point, link->in};
        add_root(run, &state, link->cost);
    }
    bool goal_open = (bool)(search->link_count > search->goal_links);
    for (uint32_t slot = 0U; slot < grid->slot_count; ++slot) {
        const bool line_open = add_line_roots(run, slot);
        goal_open = (bool)(goal_open || line_open);
    }
    mark_links(run);
    return (bool)((goal_open || run->nearest) && search->root_count > 0U);
}

/* ---- The search --------------------------------------------------------------- */

/* Go on from a state. Return false when no cheaper way is possible. */
static bool expand(CpRouteRun *run, uint32_t number)
{
    CpRouteSearch *search = &run->search;
    if (search->current >= search->best.cost) {
        return false;
    }
    const State state = unpack(&run->grid, number);
    const uint32_t cost = search->cost[number] & cost_mask;
    if (cost + rest_of(run, state.slot, state.point) != search->current) {
        /* A cheaper way to this state came first. */
        return true;
    }
    const uint32_t distance = cp_route_straight(run, state.point);
    if (distance < search->near_distance) {
        search->near_distance = distance;
        search->near_state = number;
    }
    if (state.slot * run->grid.points + state.point == search->target) {
        return false;
    }
    finish(run, &state, cost);
    if ((run->grid.track_slots >> state.slot & 1U) != 0U) {
        add_moves(run, &state, cost);
    }
    const bool after_via = (bool)(state.direction == (uint32_t)CP_ROUTE_FREE
                                  && search->from[number] != (uint8_t)ROOT);
    if (!after_via) {
        add_vias(run, &state, cost);
    }
    return true;
}

/* Is an end of these groups outside of the grid, or a part of it? Nothing is outside at a
 * side where the board ends. */
static bool is_outside(const CpRouteRun *run, uint64_t groups)
{
    const CpRouteGrid *grid = &run->grid;
    const CpBoardPoint last = cp_route_at(grid, grid->points - 1U);
    uint32_t sides = 0U;
    for (uint32_t i = 0U; i < run->end_count; ++i) {
        const CpBoardBox *box = &run->end_boxes[i];
        if (cp_route_in_groups(run, &run->ends[i], groups)) {
            sides |= (box->max.x > last.x ? 1U : 0U) | (box->max.y > last.y ? 2U : 0U)
                | (box->min.x < grid->origin.x ? 4U : 0U)
                | (box->min.y < grid->origin.y ? 8U : 0U);
        }
    }
    return (bool)((sides & grid->open_sides) != 0U);
}

/* Why a search cannot start: no way out of the starts, or no way into the goals. */
static CpRouteFind no_start(const CpRouteRun *run)
{
    const uint64_t groups = run->search.root_count == 0U ? run->starts : run->goals;
    if (run->search.full) {
        return CP_ROUTE_SEARCH_FULL;
    }
    return is_outside(run, groups) ? CP_ROUTE_SEARCH_EDGE : CP_ROUTE_SEARCH_NO_START;
}

/* Go on until the end of the search, or for this number of states. Return true when the
 * search is not complete. */
static bool take_states(CpRouteRun *run, uint64_t count)
{
    uint32_t state = 0U;
    bool more = true;
    push_roots(run);
    for (uint64_t i = 0U; i < count && more && cp_route_has_work(run); ++i) {
        more = (bool)(next_state(run, &state) && expand(run, state));
        run->result->searched++;
        cp_route_spend(run, (uint64_t)STEPS_PER_STATE);
    }
    return more;
}

/* Start again with the costs around the items. Return true when the search is not complete. */
static bool search_around(CpRouteRun *run)
{
    CpRouteSearch *search = &run->search;
    if (run->nearest) {
        search->target = cp_route_reach_all(run);
    }
    if (!cp_route_measure(run)) {
        /* There is no way. Find out how far the start has one. */
        (void)cp_route_reach_all(run);
        return search->full;
    }
    search->exact = true;
    const bool more = (bool)(!prepare(run)
        || take_states(run, (uint64_t)search->state_count * 4U + (uint64_t)BUCKETS));
    search->exact = false;
    search->target = CP_BOARD_NONE;
    return more;
}

CpRouteFind cp_route_search(CpRouteRun *run)
{
    CpRouteSearch *search = &run->search;
    if (!prepare(run)) {
        return no_start(run);
    }
    const bool more = (bool)(take_states(run, SHORT_SEARCH) && search_around(run));
    if (search->best.state != CP_BOARD_NONE) {
        return CP_ROUTE_FOUND;
    }
    if (search->full || more) {
        return CP_ROUTE_SEARCH_FULL;
    }
    return search->edge_reached || is_outside(run, run->starts) ? CP_ROUTE_SEARCH_EDGE
        : CP_ROUTE_SEARCH_CLOSED;
}

/* ---- The way back --------------------------------------------------------------- */

/* The state on the other layer from which the via came. */
static uint32_t before_via(const CpRouteRun *run, uint32_t number, uint32_t point)
{
    const CpRouteSearch *search = &run->search;
    const uint32_t cost = (search->cost[number] & cost_mask) - cp_route_via_cost(run, point);
    State state = {search->from[number], point, 0U};
    uint32_t found = number;
    for (uint32_t i = 0U; i < (uint32_t)CP_ROUTE_STATES; ++i) {
        state.direction = (uint32_t)CP_ROUTE_STATES - 1U - i;
        const uint32_t before = pack(&run->grid, &state);
        if (has_cost(search, before) && (search->cost[before] & cost_mask) == cost) {
            found = before;
        }
    }
    return found;
}

static uint32_t root_link(const CpRouteRun *run, const State *state, uint32_t cost)
{
    const CpRouteSearch *search = &run->search;
    for (uint32_t i = 0U; i < search->goal_links; ++i) {
        const CpRouteLink *link = &search->links[i];
        if (link->slot == state->slot && link->point == state->point
            && link->in == state->direction && link->cost == cost) {
            return i;
        }
    }
    return CP_BOARD_NONE;
}

CpRouteStep cp_route_step(const CpRouteRun *run, uint32_t state)
{
    const CpRouteSearch *search = &run->search;
    const State here = unpack(&run->grid, state);
    const uint8_t from = search->from[state];
    CpRouteStep step = {here.point, state, (uint8_t)here.slot, (uint8_t)here.direction,
                        false, false, CP_BOARD_NONE};
    if (from == (uint8_t)ROOT) {
        step.root = true;
        step.link = root_link(run, &here, search->cost[state] & cost_mask);
    } else if (here.direction == (uint32_t)CP_ROUTE_FREE) {
        step.before = before_via(run, state, here.point);
    } else {
        const int32_t back = step_x[here.direction] + step_y[here.direction] * run->grid.columns;
        const State before = {here.slot, (uint32_t)((int32_t)here.point - back),
                              from & (uint32_t)DIRECTION_BITS};
        step.before = pack(&run->grid, &before);
        step.narrow = (bool)((from & (uint32_t)NARROW_BIT) != 0U);
    }
    return step;
}
