#include "route_inner.h"

/* The groups of the net: which of them are connected, and which are nearest. */

static const double diagonal_part = 0.41421356;
/* Longer than each distance on a board, in nanometres. */
static const double no_layer = 1e12;

static double larger(double left, double right)
{
    return left > right ? left : right;
}

/* The length of the shortest line at multiples of 45 degrees between two boxes. */
static double box_distance(const CpBoardBox *first, const CpBoardBox *second)
{
    const double across = larger(larger((double)second->min.x - (double)first->max.x,
                                        (double)first->min.x - (double)second->max.x), 0.0);
    const double down = larger(larger((double)second->min.y - (double)first->max.y,
                                      (double)first->min.y - (double)second->max.y), 0.0);
    return across > down ? across + diagonal_part * down : down + diagonal_part * across;
}

double cp_route_end_distance(const CpRouteRun *run, uint32_t first, uint32_t second) // NOLINT(bugprone-easily-swappable-parameters)
{
    const uint32_t layers = run->ends[first].layers & run->ends[second].layers
        & run->rule->layers;
    /* Without a layer and without a via, other ends of the two groups are better. */
    const double via = run->rule->via_size > 0 ? (double)CP_ROUTE_VIA_NM : no_layer;
    return box_distance(&run->end_boxes[first], &run->end_boxes[second])
        + (layers != 0U ? 0.0 : via);
}

bool cp_route_has_no_layer(const CpRoutePair *pair)
{
    return (bool)(pair->distance >= no_layer);
}

static double *between(const CpRouteRun *run, uint32_t first, uint32_t second) // NOLINT(bugprone-easily-swappable-parameters)
{
    return &run->between[(size_t)first * (size_t)CP_ROUTE_MAX_GROUPS + second];
}

static uint64_t bit_of(uint32_t group)
{
    return (uint64_t)1U << group;
}

static void put_nearer(CpRouteRun *run, const CpRoutePair *pair)
{
    double *there = between(run, pair->from, pair->to);
    if (pair->distance < *there) {
        *there = pair->distance;
        *between(run, pair->to, pair->from) = pair->distance;
    }
}

/* The search for a pair looks far beyond its two ends, and each other group there is a goal
 * too. So a second search from the same group is only useful for a much larger distance. */
static bool is_new(const CpRouteRun *run, uint32_t group, double distance)
{
    return (bool)(distance > 2.0 * run->tried_at[group]);
}

void cp_route_set_tried(CpRouteRun *run, const CpRoutePair *pair, CpRouteReason reason)
{
    if (run->tried_at[pair->from] < 0.0) {
        /* The first search was for the nearest pair. */
        run->why[pair->from] = reason;
        run->why_step[pair->from] = run->result->step;
    }
    run->tried_at[pair->from] = pair->distance;
}

/* Compare an end with all ends before it. */
static void measure_end(CpRouteRun *run, uint32_t index)
{
    CpRoutePair pair = {0};
    pair.from = run->groups[run->ends[index].group];
    for (uint32_t i = 0U; i < index; ++i) {
        pair.to = run->groups[run->ends[i].group];
        if (pair.to == pair.from) {
            continue;
        }
        pair.distance = cp_route_end_distance(run, index, i);
        if (pair.distance < run->tried_at[pair.to]) {
            /* New copper is nearer than each end before it. */
            run->tried_at[pair.to] = -1.0;
        }
        put_nearer(run, &pair);
    }
}

void cp_route_groups(CpRouteRun *run)
{
    const uint32_t groups = (uint32_t)CP_ROUTE_MAX_GROUPS;
    for (uint32_t i = 0U; i < groups * groups; ++i) {
        run->between[i] = INFINITY;
    }
    for (uint32_t i = 0U; i < groups; ++i) {
        run->groups[i] = i;
        run->why[i] = CP_ROUTE_REASON_NONE;
        run->why_step[i] = 0;
        run->tried_at[i] = -1.0;
    }
    run->open = 0U;
    run->dead = 0U;
    for (uint32_t i = 0U; i < run->end_count; ++i) {
        run->open |= bit_of(run->ends[i].group);
        measure_end(run, i);
    }
}

uint32_t cp_route_open_count(const CpRouteRun *run)
{
    uint32_t count = 0U;
    for (uint32_t i = 0U; i < (uint32_t)CP_ROUTE_MAX_GROUPS; ++i) {
        count += (uint32_t)(run->open >> i & 1U);
    }
    return count;
}

void cp_route_join(CpRouteRun *run, uint32_t group, uint32_t other) // NOLINT(bugprone-easily-swappable-parameters)
{
    const uint64_t both = bit_of(group) | bit_of(other);
    for (uint32_t i = 0U; i < (uint32_t)CP_ROUTE_MAX_GROUPS; ++i) {
        run->groups[i] = run->groups[i] == other ? group : run->groups[i];
        if (i != group && i != other) {
            const CpRoutePair pair = {group, i, *between(run, other, i), 0U, 0U, {0, 0}, {0, 0}};
            put_nearer(run, &pair);
        }
    }
    run->open &= ~bit_of(other);
    run->tried_at[group] = -1.0;
    /* One group was closed, but the other one can have a way. The proof for one of them is no proof
     * for both, and cp_route_reason must not give it. */
    run->dead &= ~both;
}

/* ---- The nearest pair ------------------------------------------------------ */

/* A pad is a better start than a track or an area: it has few ways out. */
static uint32_t start_cost(const CpRouteRun *run, uint32_t group)
{
    uint32_t cost = 0U;
    for (uint32_t i = 0U; i < run->end_count; ++i) {
        const CpRouteEnd *end = &run->ends[i];
        if (run->groups[end->group] == group) {
            cost += end->shape.count == 1U ? 1U : (uint32_t)CP_ROUTE_MAX_NEW_ENDS;
        }
    }
    return cost;
}

/* Set the end of the second set that is nearest to this end, if it is nearer than
 * the distance best. */
static double nearer_end(const CpRouteRun *run, uint32_t count, uint32_t from, double best, // NOLINT(bugprone-easily-swappable-parameters)
                         CpRoutePair *pair)
{
    double least = best;
    for (uint32_t i = 0U; i < count; ++i) {
        const double distance = run->groups[run->ends[i].group] == pair->to
            ? cp_route_end_distance(run, from, i) : INFINITY;
        if (distance < least) {
            least = distance;
            pair->from_end = from;
            pair->to_end = i;
        }
    }
    return least;
}

void cp_route_nearest_ends(const CpRouteRun *run, uint32_t count, CpRoutePair *pair)
{
    double best = INFINITY;
    for (uint32_t i = 0U; i < count; ++i) {
        if (run->groups[run->ends[i].group] == pair->from) {
            best = nearer_end(run, count, i, best, pair);
        }
    }
}

/* Set the ends of the pair that are nearest to each other, and their places. */
static void set_places(const CpRouteRun *run, CpRoutePair *pair)
{
    cp_route_nearest_ends(run, run->end_count, pair);
    const CpGeomShape *from = &run->ends[pair->from_end].shape;
    const CpGeomShape *to = &run->ends[pair->to_end].shape;
    CpGeomGap gap = {0};
    pair->from_at = from->points[0];
    pair->to_at = to->points[0];
    if (cp_geom_distance(from, to, &gap) == CP_GEOM_OK) {
        pair->from_at = from->count == 1U ? pair->from_at : gap.from;
        pair->to_at = to->count == 1U ? pair->to_at : gap.to;
    }
}

static bool has_bit(uint64_t groups, uint32_t group)
{
    return (bool)((groups >> group & 1U) != 0U);
}

CpRoutePair cp_route_turn_around(const CpRoutePair *pair)
{
    const CpRoutePair back = {pair->to, pair->from, pair->distance, pair->to_end, pair->from_end,
                              pair->to_at, pair->from_at};
    return back;
}

/* Set the pair of this group and one of the other sets, if it is nearer. */
static void nearer_group(const CpRouteRun *run, uint32_t group, bool only_new, CpRoutePair *pair)
{
    const uint64_t others = only_new ? run->open & ~run->dead : run->open;
    for (uint32_t i = group + 1U; i < (uint32_t)CP_ROUTE_MAX_GROUPS; ++i) {
        const double distance = *between(run, group, i);
        const bool useful = (bool)(!only_new || is_new(run, group, distance)
                                   || is_new(run, i, distance));
        if (useful && has_bit(others, i) && distance < pair->distance) {
            pair->from = group;
            pair->to = i;
            pair->distance = distance;
        }
    }
}

bool cp_route_pair(const CpRouteRun *run, bool only_new, CpRoutePair *pair)
{
    const uint64_t sets = only_new ? run->open & ~run->dead : run->open;
    *pair = (CpRoutePair){0};
    pair->distance = INFINITY;
    for (uint32_t i = 0U; i < (uint32_t)CP_ROUTE_MAX_GROUPS; ++i) {
        if (has_bit(sets, i)) {
            nearer_group(run, i, only_new, pair);
        }
    }
    if (pair->distance >= INFINITY) {
        return false;
    }
    const bool only_to = (bool)(only_new && !is_new(run, pair->from, pair->distance));
    const bool only_from = (bool)(only_new && !is_new(run, pair->to, pair->distance));
    if (only_to || (!only_from && start_cost(run, pair->to) < start_cost(run, pair->from))) {
        const uint32_t from = pair->from;
        pair->from = pair->to;
        pair->to = from;
    }
    set_places(run, pair);
    return true;
}

void cp_route_pair_of(const CpRouteRun *run, uint32_t from, uint32_t to, CpRoutePair *pair) // NOLINT(bugprone-easily-swappable-parameters)
{
    *pair = (CpRoutePair){0};
    pair->from = run->groups[from];
    pair->to = run->groups[to];
    pair->distance = *between(run, pair->from, pair->to);
    set_places(run, pair);
}

/* ---- New copper -------------------------------------------------------------- */

/* A closed group can have a way to new copper when this is near a place that the group can
 * reach. A link can be between them. */
static void look_again(CpRouteRun *run, const CpBoardBox *copper)
{
    const int64_t link = (int64_t)(CP_ROUTE_LINK_STEPS + 2) * (int64_t)CP_ROUTE_FINEST_NM;
    for (uint32_t i = 0U; i < (uint32_t)CP_ROUTE_MAX_GROUPS; ++i) {
        const CpBoardBox *box = &run->dead_box[i];
        const bool near = (bool)(copper->min.x - link <= box->max.x
                                 && copper->max.x + link >= box->min.x
                                 && copper->min.y - link <= box->max.y
                                 && copper->max.y + link >= box->min.y);
        if (near) {
            run->dead &= ~bit_of(i);
        }
    }
}

void cp_route_add_end(CpRouteRun *run, const CpRouteEnd *end)
{
    if (run->end_count >= run->end_capacity) {
        /* The copper is there, but the next tracks do not use it as an end. */
        run->left_out = true;
        return;
    }
    const uint32_t place = (run->end_count - run->scene->end_count) * 2U;
    CpBoardPoint *points = &run->end_points[place];
    points[0] = end->shape.points[0];
    points[1] = end->shape.points[end->shape.count - 1U];
    run->ends[run->end_count] = *end;
    run->ends[run->end_count].shape.points = points;
    (void)cp_geom_box(&end->shape, &run->end_boxes[run->end_count]);
    measure_end(run, run->end_count);
    look_again(run, &run->end_boxes[run->end_count]);
    run->end_count++;
}

/* Is new copper on the copper of an end, so that the connection is not narrower than
 * a track? */
static bool is_on(const CpRouteRun *run, const CpRouteEnd *copper, const CpRouteEnd *end)
{
    const int32_t half = run->rule->min_width / 2;
    CpGeomGap gap = {0};
    CpGeomShape middle = copper->shape;
    if ((copper->layers & end->layers) == 0U || middle.radius < half) {
        return false;
    }
    middle.radius -= half;
    return (bool)(cp_geom_distance(&middle, &end->shape, &gap) == CP_GEOM_OK
                  && gap.distance == 0);
}

/* The first group that has an end under this new copper, or the group of the copper. */
static uint32_t group_under(const CpRouteRun *run, uint32_t copper)
{
    const uint32_t group = run->groups[run->ends[copper].group];
    uint32_t found = group;
    for (uint32_t i = 0U; i < run->end_count && found == group; ++i) {
        const uint32_t other = run->groups[run->ends[i].group];
        found = other != group && is_on(run, &run->ends[copper], &run->ends[i]) ? other : group;
    }
    return found;
}

bool cp_route_touch(CpRouteRun *run)
{
    for (uint32_t i = run->scene->end_count; i < run->end_count; ++i) {
        const uint32_t group = run->groups[run->ends[i].group];
        const uint32_t other = group_under(run, i);
        if (other != group) {
            cp_route_join(run, group, other);
            return true;
        }
    }
    return false;
}

static bool is_via(const CpRouteRun *run, uint32_t index)
{
    return (bool)(run->path[index].layer != run->path[index - 1U].layer);
}

/* Is a later via of the path too near to this one? */
static bool has_near_via(const CpRouteRun *run, uint32_t index)
{
    const double needed = (double)run->rule->via_drill + (double)run->rule->hole_to_hole;
    bool near = false;
    for (uint32_t i = index + 1U; i < run->path_count && !near; ++i) {
        const CpGeomSide line = {run->path[index].at, run->path[i].at};
        near = (bool)(is_via(run, i) && cp_geom_span(line) < needed);
    }
    return near;
}

uint32_t cp_route_near_via(const CpRouteRun *run)
{
    for (uint32_t i = 1U; i < run->path_count; ++i) {
        if (is_via(run, i) && has_near_via(run, i)) {
            return i;
        }
    }
    return 0U;
}

bool cp_route_add_hole(CpRouteRun *run, CpBoardPoint at)
{
    if (run->hole_count >= (uint32_t)CP_ROUTE_MAX_NEW_HOLES) {
        return false;
    }
    const uint32_t index = run->hole_count;
    CpRouteItem hole = {0};
    run->hole_points[index] = at;
    hole.kind = CP_ROUTE_HOLE;
    hole.layers = UINT32_MAX;
    hole.net = run->rule->net;
    hole.object = CP_BOARD_NONE;
    hole.shape.points = &run->hole_points[index];
    hole.shape.count = 1U;
    /* Not less than half of an odd size. */
    hole.shape.radius = (run->rule->via_drill + 1) / 2;
    run->holes[index] = hole;
    (void)cp_geom_box(&hole.shape, &run->boxes[run->scene->item_count + index]);
    run->hole_count++;
    return true;
}
