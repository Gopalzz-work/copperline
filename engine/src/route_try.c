#include "route_inner.h"

/* The search for one connection: first on a coarse grid near the two ends, and then
 * on finer grids and in larger regions. */

enum {
    /* The coarsest grid that is used when the memory is too small. */
    MAX_STEP_NM = 1600000,
    MIN_MARGIN_NM = 2000000,
    /* The smallest margin of the finest grid, when the memory is too small. */
    LEAST_MARGIN_NM = 1000000,
    MARGIN_FACTOR = 4,
    MAX_CELLS = 4194304,
    MAX_FLOOD_CELLS = 33554432,
    /* A second, finer search must have a reason: a way with a cost of this many percent
     * of the shortest one. With 125, the tracks of a board with 250 nets are 0.7 %
     * shorter, but the search needs two times as long. */
    LONG_WAY = 250
};

/* The step of a grid. A number that is too large gives the finest grid. */
static int32_t step_of(uint8_t grid)
{
    static const int32_t steps[CP_ROUTE_GRIDS] = {100000, 50000, CP_ROUTE_FINEST_NM};
    return grid < (uint8_t)CP_ROUTE_GRIDS ? steps[grid] : CP_ROUTE_FINEST_NM;
}

/* ---- One attempt ------------------------------------------------------------ */

static int32_t low_of(int32_t left, int32_t right)
{
    return left < right ? left : right;
}

static int32_t high_of(int32_t left, int32_t right)
{
    return left > right ? left : right;
}

/* A value in the range of a side of the region. */
static int32_t limit(int64_t value, int32_t low, int32_t high) // NOLINT(bugprone-easily-swappable-parameters)
{
    const int64_t least = value < low ? low : value;
    return least > high ? high : (int32_t)least;
}

/* A box and a margin around it, in the region of the scene. */
static CpBoardBox window_of(const CpRouteRun *run, const CpBoardBox *box, int64_t margin)
{
    const CpBoardBox *region = &run->scene->region;
    const CpBoardBox window = {
        {limit((int64_t)box->min.x - margin, region->min.x, region->max.x),
         limit((int64_t)box->min.y - margin, region->min.y, region->max.y)},
        {limit((int64_t)box->max.x + margin, region->min.x, region->max.x),
         limit((int64_t)box->max.y + margin, region->min.y, region->max.y)}};
    return window;
}

/* The margin around the two ends of a pair. */
static int64_t margin_of(const CpRoutePair *pair, uint8_t reach)
{
    const int64_t half = (int64_t)(pair->distance / 2.0);
    int64_t margin = half > (int64_t)MIN_MARGIN_NM ? half : (int64_t)MIN_MARGIN_NM;
    for (uint8_t i = 0U; i < reach; ++i) {
        margin *= (int64_t)MARGIN_FACTOR;
    }
    return margin;
}

/* The first position from low that has a distance of whole steps to the position at. */
static int32_t align(int32_t low, int32_t at, int32_t step) // NOLINT(bugprone-easily-swappable-parameters)
{
    int64_t rest = ((int64_t)at - low) % step;
    rest += rest < 0 ? step : 0;
    return (int32_t)(low + rest);
}

/* The layers that the net can use. An area or a track on another layer can be reached
 * with a via. */
static void set_slots(CpRouteRun *run)
{
    CpRouteGrid *grid = &run->grid;
    uint32_t layers = run->rule->layers;
    for (uint32_t i = 0U; i < run->end_count && run->rule->via_size > 0; ++i) {
        layers |= run->ends[i].shape.count >= 2U ? run->ends[i].layers : 0U;
    }
    for (uint32_t layer = 0U; layer < run->scene->layer_count; ++layer) {
        if ((layers >> layer & 1U) != 0U) {
            grid->layer_of[grid->slot_count] = (uint8_t)layer;
            grid->track_slots |= (run->rule->layers >> layer & 1U) << grid->slot_count;
            grid->slot_count++;
        }
    }
}

/* Set the size of the grid. The grid has a point at the start. Return false when it has
 * too many points or none. */
static bool set_grid(CpRouteRun *run, const CpRoutePair *pair, const CpBoardBox *window,
                     int32_t step)
{
    const CpBoardPoint at = run->ends[pair->from_end].shape.points[0];
    const CpBoardBox *region = &run->scene->region;
    CpRouteGrid *grid = &run->grid;
    *grid = (CpRouteGrid){0};
    grid->step = step;
    grid->origin.x = align(window->min.x, at.x, step);
    grid->origin.y = align(window->min.y, at.y, step);
    if (grid->origin.x > window->max.x || grid->origin.y > window->max.y) {
        return false;
    }
    grid->columns = (window->max.x - grid->origin.x) / step + 1;
    grid->rows = (window->max.y - grid->origin.y) / step + 1;
    set_slots(run);
    const uint64_t points = (uint64_t)grid->columns * (uint64_t)grid->rows;
    const uint64_t most = run->flood ? (uint64_t)MAX_FLOOD_CELLS : (uint64_t)MAX_CELLS;
    grid->open_sides = (window->max.x < region->max.x ? 1U : 0U)
        | (window->max.y < region->max.y ? 2U : 0U) | (window->min.x > region->min.x ? 4U : 0U)
        | (window->min.y > region->min.y ? 8U : 0U);
    if (points > most || points * grid->slot_count > most) {
        return false;
    }
    grid->points = (uint32_t)points;
    return true;
}

static void clear_arena(CpRouteRun *run)
{
    run->arena.used = run->mark;
    run->arena.full = false;
}

/* Prepare everything for a search. Return false when the memory is too small. */
static bool prepare(CpRouteRun *run, const CpRoutePair *pair, const CpBoardBox *window,
                    int32_t step)
{
    clear_arena(run);
    return cp_route_has_work(run) && set_grid(run, pair, window, step)
        && cp_route_search_memory(run)
        && cp_route_bins(run, *window) && cp_route_grid_fill(run);
}

CpRouteFind cp_route_attempt(CpRouteRun *run, const CpRoutePair *pair, CpRouteTry try)
{
    const CpBoardPoint a = pair->from_at;
    const CpBoardPoint b = pair->to_at;
    const CpBoardBox box = {{low_of(a.x, b.x), low_of(a.y, b.y)},
                            {high_of(a.x, b.x), high_of(a.y, b.y)}};
    const bool finest = (bool)(try.grid + 1U == (uint8_t)CP_ROUTE_GRIDS);
    const int64_t least = try.reach == 0U ? (int64_t)LEAST_MARGIN_NM
        : margin_of(pair, (uint8_t)(try.reach - 1U)) + 1;
    int64_t margin = margin_of(pair, try.reach);
    int32_t step = step_of(try.grid);
    CpBoardBox window = window_of(run, &box, margin);
    bool ready = prepare(run, pair, &window, step);
    /* The coarsest grid can become coarser for a large region. */
    while (!ready && try.grid == 0U && step < MAX_STEP_NM) {
        step *= 2;
        ready = prepare(run, pair, &window, step);
    }
    /* The finest grid can have a smaller region. */
    while (!ready && finest && margin / 2 >= least) {
        margin /= 2;
        window = window_of(run, &box, margin);
        ready = prepare(run, pair, &window, step);
    }
    return ready ? cp_route_search(run) : CP_ROUTE_SEARCH_FULL;
}

/* ---- All attempts of a connection --------------------------------------------- */

enum {
    TRIES = 7,
    SIDES = 2,
    FINEST = CP_ROUTE_GRIDS - 1,
    /* The space around a closed place in the search for a finer way out of it. */
    POCKET_MARGIN_NM = 1000000
};

/* The order of the attempts. A larger region comes after the finest grid near the ends,
 * because most ends without a way are in a small closed place. */
static const CpRouteTry tries[TRIES] = {
    {0U, 0U}, {1U, 0U}, {2U, 0U}, {0U, 1U}, {1U, 1U}, {0U, 2U}, {2U, 1U}};

/* What is known about a connection: for each side and grid, whether the search from there
 * ended because all ways are closed. A side is the start or the goal of the pair. pocket
 * is the box of the places that the last closed search from a side reached, and look
 * says that the finest grid did not look at it yet. far says that a search was closed, but
 * the group has other ends outside of its region. reach is the box of the places that a side
 * reached on the finest grid. edge_step is the grid of the search in the largest region,
 * when it reached the edge of it. */
typedef struct {
    CpRoutePair pairs[SIDES];
    bool closed[SIDES][CP_ROUTE_GRIDS];
    CpRouteReason why[SIDES];
    CpBoardBox pocket[SIDES];
    CpBoardBox reach[SIDES];
    bool look[SIDES];
    bool far[SIDES];
    int32_t step[CP_ROUTE_GRIDS];
    int32_t edge_step;
} Known;

static void copy(CpRouteVertex *to, const CpRouteVertex *from, uint32_t count)
{
    for (uint32_t i = 0U; i < count; ++i) {
        to[i] = from[i];
    }
}

/* Make the path of a search that found a way. */
static bool take_path(CpRouteRun *run)
{
    if (!cp_route_path(run, &run->search.best)) {
        return false;
    }
    cp_route_shorten(run);
    return true;
}

/* A way with vias or a long way can be shorter on a finer grid. Keep the cheaper one. */
static void improve(CpRouteRun *run, const CpRoutePair *pair, CpRouteTry try)
{
    const double cost = cp_route_path_cost(run);
    const double least = pair->distance * (double)LONG_WAY / 100.0 + 2.0 * (double)CP_ROUTE_BEND_NM;
    if (cost <= least || try.grid != 0U || run->grid.step != step_of(0U)) {
        return;
    }
    copy(run->kept, run->path, run->path_count);
    run->kept_count = run->path_count;
    run->kept_reached = run->reached;
    const CpRouteTry finer = {1U, try.reach};
    const int32_t step = run->grid.step;
    const bool found = (bool)(cp_route_attempt(run, pair, finer) == CP_ROUTE_FOUND
                              && take_path(run));
    run->result->step = run->grid.step;
    if (!found || cp_route_path_cost(run) >= cost) {
        copy(run->path, run->kept, run->kept_count);
        run->path_count = run->kept_count;
        run->reached = run->kept_reached;
        run->result->step = step;
    }
}

static uint64_t bit_of(uint32_t group)
{
    return (uint64_t)1U << group;
}

static void include(CpBoardBox *box, const CpBoardBox *other)
{
    box->min.x = low_of(box->min.x, other->min.x);
    box->min.y = low_of(box->min.y, other->min.y);
    box->max.x = high_of(box->max.x, other->max.x);
    box->max.y = high_of(box->max.y, other->max.y);
}

/* Was the last search or flood at this point of the grid? */
static bool is_reached(const CpRouteRun *run, uint32_t point)
{
    const CpRouteGrid *grid = &run->grid;
    uint32_t marks = 0U;
    if (run->search.rest != NULL) {
        return (bool)(run->search.rest[point] != UINT32_MAX);
    }
    for (uint32_t slot = 0U; slot < grid->slot_count; ++slot) {
        marks |= grid->goal[slot * grid->points + point];
    }
    return (bool)((marks & (uint32_t)CP_ROUTE_REACHED) != 0U);
}

/* The box of the start and of all places that the last search reached. */
static CpBoardBox pocket_of(const CpRouteRun *run)
{
    CpBoardBox box = {{INT32_MAX, INT32_MAX}, {INT32_MIN, INT32_MIN}};
    for (uint32_t i = 0U; i < run->end_count; ++i) {
        if (cp_route_in_groups(run, &run->ends[i], run->starts)) {
            include(&box, &run->end_boxes[i]);
        }
    }
    for (uint32_t i = 0U; i < run->grid.points; ++i) {
        if (is_reached(run, i)) {
            const CpBoardPoint at = cp_route_at(&run->grid, i);
            const CpBoardBox place = {at, at};
            include(&box, &place);
        }
    }
    return box;
}

static bool is_closed(CpRouteFind find)
{
    return (bool)(find == CP_ROUTE_SEARCH_CLOSED || find == CP_ROUTE_SEARCH_NO_START);
}

static void start_at(CpRouteRun *run, uint32_t group)
{
    run->starts = bit_of(group);
    run->goals = run->open & ~run->dead & ~run->starts;
}

/* Keep what a search from one side showed. */
static void learn(CpRouteRun *run, Known *known, uint32_t side, CpRouteTry try)
{
    known->closed[side][try.grid] = true;
    known->step[try.grid] = run->grid.step;
    known->why[side] = run->find == CP_ROUTE_SEARCH_CLOSED ? CP_ROUTE_NO_WAY
        : CP_ROUTE_END_CLOSED;
    const CpBoardBox pocket = pocket_of(run);
    if (try.grid != (uint8_t)FINEST) {
        known->pocket[side] = pocket;
        known->look[side] = true;
        return;
    }
    known->reach[side] = pocket;
}

/* Use the path that a search from one side found. */
static bool use_path(CpRouteRun *run, const CpRoutePair *pair, CpRouteTry try)
{
    if (!take_path(run)) {
        return false;
    }
    run->start_group = pair->from;
    run->result->step = run->grid.step;
    improve(run, pair, try);
    return true;
}

/* Search from one side to all other groups. Return true when there is a path. */
static bool search_side(CpRouteRun *run, Known *known, uint32_t side, CpRouteTry try)
{
    const CpRoutePair *pair = &known->pairs[side];
    start_at(run, pair->from);
    run->find = cp_route_attempt(run, pair, try);
    if (run->find == CP_ROUTE_FOUND) {
        return use_path(run, pair, try);
    }
    if (is_closed(run->find)) {
        learn(run, known, side, try);
    }
    if (run->find == CP_ROUTE_SEARCH_EDGE && !run->search.edge_reached) {
        known->pocket[side] = pocket_of(run);
        known->far[side] = true;
    }
    if (run->find == CP_ROUTE_SEARCH_EDGE && try.reach + 1U == (uint8_t)CP_ROUTE_REACHES) {
        known->edge_step = run->grid.step;
    }
    return false;
}

/* A side is in a place that is closed on a coarser grid. Look if it is closed on the finest
 * grid too. This needs less memory than a search in the region around both ends. */
static void look_at_pocket(CpRouteRun *run, Known *known, uint32_t side)
{
    const CpRouteTry try = {(uint8_t)FINEST, 0U};
    const CpRoutePair *pair = &known->pairs[side];
    const CpBoardBox window = window_of(run, &known->pocket[side], (int64_t)POCKET_MARGIN_NM);
    if (!known->look[side]) {
        return;
    }
    known->look[side] = false;
    start_at(run, pair->from);
    clear_arena(run);
    run->flood = true;
    const bool ready = (bool)(cp_route_has_work(run)
                              && set_grid(run, pair, &window, step_of((uint8_t)FINEST))
                              && cp_route_bins(run, window) && cp_route_grid_fill(run));
    run->find = ready ? cp_route_flood(run) : CP_ROUTE_SEARCH_FULL;
    run->flood = false;
    if (is_closed(run->find)) {
        learn(run, known, side, try);
    }
}

/* A group can have closed ends that are far from each other. The last step is a look at all
 * of them together. */
static void look_far(CpRouteRun *run, Known *known)
{
    for (uint32_t side = 0U; side < (uint32_t)SIDES; ++side) {
        if (!known->closed[0][FINEST] && !known->closed[1][FINEST] && known->far[side]) {
            known->look[side] = true;
            look_at_pocket(run, known, side);
        }
    }
}

/* The side that is closed on a coarser grid, or the start. A search from there is short. */
static uint32_t closer_side(const Known *known, uint32_t grid)
{
    uint32_t side = 0U;
    for (uint32_t i = 0U; i < grid; ++i) {
        side = known->closed[1][i] && !known->closed[0][i] ? 1U : side;
    }
    return side;
}

/* The last way: a via that is exactly in the middle of a pad. */
static bool search_direct(CpRouteRun *run, const Known *known)
{
    const uint32_t group = known->pairs[0].from;
    const uint32_t other = known->pairs[1].from;
    clear_arena(run);
    run->grid.step = CP_ROUTE_FINEST_NM;
    if (run->rule->via_size == 0 || !cp_route_has_work(run)
        || !cp_route_bins(run, run->scene->region)) {
        return false;
    }
    const bool first = cp_route_direct(run, group);
    if (first || cp_route_direct(run, other)) {
        run->start_group = first ? group : other;
        run->result->step = run->grid.step;
        return true;
    }
    return false;
}

/* The result of all attempts. Only the finest grid shows that a side has no way to any
 * group: a finer grid than the last one can have a way through a narrow place. */
static CpRouteReason conclude(CpRouteRun *run, const Known *known)
{
    const bool from = known->closed[0][FINEST];
    if (from || known->closed[1][FINEST]) {
        const uint32_t side = from ? 0U : 1U;
        const uint32_t group = known->pairs[side].from;
        run->result->step = known->step[FINEST];
        run->why[group] = known->why[side];
        run->why_step[group] = known->step[FINEST];
        run->dead |= bit_of(group);
        run->dead_box[group] = known->reach[side];
        return known->why[side];
    }
    run->result->step = 0;
    for (uint32_t i = 0U; i < (uint32_t)FINEST; ++i) {
        if (known->closed[0][i] || known->closed[1][i]) {
            run->result->step = known->step[i];
        }
    }
    if (run->result->step == 0 && known->edge_step > 0) {
        run->result->step = known->edge_step;
        return CP_ROUTE_REGION;
    }
    return CP_ROUTE_WORK_LIMIT;
}

/* One attempt from one or both sides. Return true when there is a path. When the goal of the
 * pair is closed on this grid, the start can have a way to another group. */
static bool search_sides(CpRouteRun *run, Known *known, CpRouteTry try)
{
    const uint64_t pair = bit_of(known->pairs[0].from) | bit_of(known->pairs[0].to);
    const uint32_t side = closer_side(known, try.grid);
    const uint32_t other = 1U - side;
    if (known->closed[0][try.grid] || known->closed[1][try.grid]) {
        return (bool)(!known->closed[0][try.grid] && (run->open & ~run->dead & ~pair) != 0U
                      && search_side(run, known, 0U, try));
    }
    if (search_side(run, known, side, try)) {
        return true;
    }
    /* The other side can be in a closed place. */
    return try.reach == 0U && !known->closed[side][try.grid] && search_side(run, known, other, try);
}

CpRouteReason cp_route_find(CpRouteRun *run, const CpRoutePair *pair)
{
    Known known = {0};
    known.pairs[0] = *pair;
    known.pairs[1] = cp_route_turn_around(pair);
    for (uint32_t i = 0U; i < (uint32_t)TRIES; ++i) {
        const uint8_t grid = tries[i].grid;
        for (uint32_t side = 0U; side < (uint32_t)SIDES && grid == (uint8_t)FINEST; ++side) {
            look_at_pocket(run, &known, side);
        }
        if (known.closed[0][FINEST] || known.closed[1][FINEST]) {
            break;
        }
        if (search_sides(run, &known, tries[i])) {
            return CP_ROUTE_REASON_NONE;
        }
    }
    if (search_direct(run, &known)) {
        return CP_ROUTE_REASON_NONE;
    }
    look_far(run, &known);
    return conclude(run, &known);
}

/* ---- The copper of a path ------------------------------------------------------- */

static bool put_part(CpRouteResult *result, const CpRouteVertex *from, const CpRouteVertex *to)
{
    if (from->layer != to->layer) {
        if (result->via_count >= result->via_capacity) {
            result->detail = "vias";
            return false;
        }
        result->vias[result->via_count].at = to->at;
        result->via_count++;
        return true;
    }
    if (result->track_count >= result->track_capacity) {
        result->detail = "tracks";
        return false;
    }
    const CpRouteTrack track = {from->at, to->at, to->width, to->layer};
    result->tracks[result->track_count] = track;
    result->track_count++;
    return true;
}

CpRouteFault cp_route_put(CpRouteRun *run, CpRouteCheck *check)
{
    CpRouteResult *result = run->result;
    const uint32_t tracks = result->track_count;
    const uint32_t vias = result->via_count;
    bool room = true;
    *check = (CpRouteCheck){0};
    if (run->path_count <= 1U) {
        /* Two ends with one place in common need no copper. No place is no path. */
        return run->path_count == 1U ? CP_ROUTE_FAULT_NONE : CP_ROUTE_FAULT_NOT_CHECKED;
    }
    for (uint32_t i = 1U; i < run->path_count && room; ++i) {
        room = put_part(result, &run->path[i - 1U], &run->path[i]);
    }
    const uint32_t count = result->track_count - tracks;
    const CpRouteCopper copper = {count > 0U ? &result->tracks[tracks] : NULL, count,
                                  result->vias, result->via_count};
    cp_route_spend(run, (uint64_t)run->path_count * run->scene->item_count);
    if (room && cp_route_check(run->scene, run->rule, &copper, check)) {
        result->checked += check->checked;
        return CP_ROUTE_FAULT_NONE;
    }
    result->track_count = tracks;
    result->via_count = vias;
    return check->fault;
}
