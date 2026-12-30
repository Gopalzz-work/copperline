#include "route_inner.h"

/* The line of the way, and a shorter line with fewer corners.
 *
 * The search gives a line on the grid. Here, parts of this line are replaced by
 * one to three straight parts between two of its corners, if they are clear, cheaper,
 * and each corner is at least 135 degrees. These parts can be between the lines of the
 * grid. */

enum {
    PASSES = 6,
    MAX_LEGS = 3,
    /* Straight; the four ways with one or two corners. */
    WAYS = 5
};

static const int32_t step_x[CP_ROUTE_DIRECTIONS] = {1, 1, 0, -1, -1, -1, 0, 1};
static const int32_t step_y[CP_ROUTE_DIRECTIONS] = {0, 1, 1, 1, 0, -1, -1, -1};

/* A new part of the path, without its first corner. */
typedef struct {
    CpBoardPoint corners[MAX_LEGS];
    uint32_t count;
} Part;

/* The corners first and last of the path that stay. */
typedef struct {
    uint32_t first;
    uint32_t last;
} Section;

static bool same(CpBoardPoint left, CpBoardPoint right)
{
    return (bool)(left.x == right.x && left.y == right.y);
}

/* ---- The path of the search ----------------------------------------------- */

static bool add(CpRouteRun *run, CpRouteVertex vertex)
{
    if (run->path_count >= (uint32_t)CP_ROUTE_MAX_VERTICES) {
        return false;
    }
    run->path[run->path_count] = vertex;
    run->path_count++;
    return true;
}

static int32_t width_of(const CpRouteRun *run, bool narrow)
{
    return narrow || run->through ? run->rule->min_width : run->rule->width;
}

/* Write the corners from the last state to the start into draft. Return their
 * number, or 0 when there are too many. first is the start. */
static uint32_t walk_back(CpRouteRun *run, uint32_t state, CpRouteStep *first)
{
    const CpRouteGrid *grid = &run->grid;
    const uint32_t most = (uint32_t)CP_ROUTE_MAX_VERTICES;
    uint32_t count = 0U;
    CpRouteStep step = cp_route_step(run, state);
    CpRouteStep after = step;
    for (uint32_t i = 0U; i < run->search.state_count && count < most; ++i) {
        const bool turn = (bool)(i == 0U || step.root || step.slot != after.slot
            || step.direction != after.direction || step.narrow != after.narrow);
        if (turn) {
            const CpRouteVertex vertex = {cp_route_at(grid, step.point),
                                          grid->layer_of[step.slot], width_of(run, step.narrow)};
            run->draft[count] = vertex;
            count++;
        }
        if (step.root) {
            *first = step;
            return count;
        }
        after = step;
        step = cp_route_step(run, step.before);
    }
    return 0U;
}

/* Remove corners without a turn, and lines without a length. */
static void compact(CpRouteRun *run)
{
    uint32_t count = 0U;
    for (uint32_t i = 0U; i < run->path_count; ++i) {
        const CpRouteVertex vertex = run->path[i];
        if (count > 0U && run->path[count - 1U].layer == vertex.layer
            && same(run->path[count - 1U].at, vertex.at)) {
            continue;
        }
        if (count > 1U) {
            const CpRouteVertex *middle = &run->path[count - 1U];
            const CpRouteVertex *before = &run->path[count - 2U];
            const uint8_t into = cp_route_direction(before->at, middle->at);
            const bool line = (bool)(middle->layer == vertex.layer && before->layer == vertex.layer
                && middle->width == vertex.width && into != (uint8_t)CP_ROUTE_NO_DIRECTION
                && into == cp_route_direction(middle->at, vertex.at));
            count -= line ? 1U : 0U;
        }
        run->path[count] = vertex;
        count++;
    }
    run->path_count = count;
}

/* ---- Ends on a track -------------------------------------------------------- */

/* The place where a line from a point meets the middle line of a track, in whole
 * nanometres. Return its distance in steps of the direction, or -1. */
static int64_t meet(CpGeomSide track, CpBoardPoint at, uint8_t direction)
{
    const int64_t dx = (int64_t)track.to.x - track.from.x;
    const int64_t dy = (int64_t)track.to.y - track.from.y;
    const int64_t across = dx * step_y[direction] - dy * step_x[direction];
    const int64_t beside = -cp_geom_side_of(track, at);
    if (across == 0 || beside % across != 0 || beside / across < 0) {
        return -1;
    }
    const int64_t length = beside / across;
    if (length > INT32_MAX / 2) {
        return -1;
    }
    const CpBoardPoint place = {at.x + (int32_t)length * step_x[direction],
                                at.y + (int32_t)length * step_y[direction]};
    const int64_t along = cp_geom_along(track, place);
    return along >= 0 && along <= cp_geom_square(track) ? length : -1;
}

/* The nearest place on the middle line of the track where the path ends. last is the
 * last line of the path. Return false when there is none, or the path is on it. */
static bool find_foot(const CpRouteRun *run, const CpRouteEnd *end, CpGeomSide last,
                      CpBoardPoint *foot)
{
    const CpGeomSide track = {end->shape.points[0], end->shape.points[1]};
    const CpBoardPoint at = last.to;
    const uint8_t into = cp_route_direction(last.from, at);
    const int64_t most = (int64_t)2 * run->grid.step;
    int64_t best = 2 * most;
    bool found = false;
    for (uint8_t i = 0U; i < (uint8_t)CP_ROUTE_DIRECTIONS; ++i) {
        const int64_t steps = meet(track, at, i);
        const uint32_t turn = into == (uint8_t)CP_ROUTE_NO_DIRECTION ? 0U : cp_route_turn(into, i);
        /* Straight on is better than each corner. */
        const int64_t length = turn == 0U ? steps : steps + most;
        if (steps < 0 || steps >= most || length >= best || turn > 1U) {
            continue;
        }
        const CpBoardPoint place = {at.x + (int32_t)steps * step_x[i],
                                    at.y + (int32_t)steps * step_y[i]};
        *foot = place;
        best = length;
        found = true;
    }
    return (bool)(found && (foot->x != at.x || foot->y != at.y));
}

/* The end of these groups with this place on it, for a path that has no link there. */
static uint32_t end_at(const CpRouteRun *run, const CpRouteVertex *vertex, uint64_t groups)
{
    for (uint32_t i = 0U; i < run->end_count; ++i) {
        const CpRouteEnd *end = &run->ends[i];
        if (cp_route_in_groups(run, end, groups) && end->shape.count >= 2U
            && (end->layers >> vertex->layer & 1U) != 0U && cp_route_on_end(run, end, vertex)) {
            return i;
        }
    }
    return CP_BOARD_NONE;
}

static CpRouteUse use_of(const CpRouteRun *run, int32_t width)
{
    return width >= run->rule->width ? CP_ROUTE_USE_WIDE : CP_ROUTE_USE_NARROW;
}

/* Add a short track from the last corner to the middle line of the track there. */
static bool reach_line(CpRouteRun *run, uint64_t groups)
{
    const CpRouteVertex last = run->path[run->path_count - 1U];
    CpRouteVertex before = last;
    run->reached = end_at(run, &last, groups);
    if (run->reached == CP_BOARD_NONE) {
        return false;
    }
    if (run->path_count > 1U && run->path[run->path_count - 2U].layer == last.layer) {
        before = run->path[run->path_count - 2U];
    }
    const CpRouteEnd *end = &run->ends[run->reached];
    const CpGeomSide line = {before.at, last.at};
    /* A via can end where the rule permits no track. */
    const bool track = (bool)((run->rule->layers >> last.layer & 1U) != 0U);
    CpRouteVertex foot = last;
    if (!track || end->shape.count != 2U || !find_foot(run, end, line, &foot.at)) {
        return true;
    }
    const CpRouteProbe probe = {{last.at, foot.at}, last.layer, use_of(run, last.width)};
    return cp_route_is_clear(run, &probe) ? add(run, foot) : true;
}

static void reverse(CpRouteRun *run)
{
    const uint32_t count = run->path_count;
    for (uint32_t i = 0U; i < count; ++i) {
        run->draft[i] = run->path[count - 1U - i];
        /* The width belongs to the line before a corner. */
        run->draft[i].width = i > 0U ? run->path[count - i].width : run->rule->width;
    }
    for (uint32_t i = 0U; i < count; ++i) {
        run->path[i] = run->draft[i];
    }
}

/* ---- The complete path --------------------------------------------------------- */

static bool add_link(CpRouteRun *run, uint32_t index, bool forward)
{
    const CpRouteLink *link = &run->search.links[index];
    const uint32_t layer = run->grid.layer_of[link->slot];
    const int32_t width = width_of(run, link->narrow);
    const CpRouteVertex corner = {link->corner, layer, width};
    const CpRouteVertex point = {cp_route_at(&run->grid, link->point), layer, width};
    const CpRouteVertex start = {link->at, layer, width};
    /* On another layer, there is a via between the start and the end. */
    const CpRouteVertex end = {link->at, link->layer, width};
    return forward ? add(run, end) && add(run, start) && add(run, corner) && add(run, point)
        : add(run, corner) && add(run, start) && add(run, end);
}

bool cp_route_path(CpRouteRun *run, const CpRouteBest *last)
{
    CpRouteStep first = {0};
    run->path_count = 0U;
    const uint32_t count = walk_back(run, last->state, &first);
    if (count == 0U || (first.link != CP_BOARD_NONE && !add_link(run, first.link, true))) {
        return false;
    }
    for (uint32_t i = 0U; i < count; ++i) {
        if (!add(run, run->draft[count - 1U - i])) {
            return false;
        }
    }
    if (last->link != CP_BOARD_NONE && !add_link(run, last->link, false)) {
        return false;
    }
    compact(run);
    if (first.link == CP_BOARD_NONE) {
        reverse(run);
        const bool added = reach_line(run, run->starts);
        reverse(run);
        if (!added) {
            return false;
        }
    }
    run->reached = last->link != CP_BOARD_NONE ? run->search.links[last->link].end : CP_BOARD_NONE;
    const bool goal = (bool)(last->cost != UINT32_MAX);
    return !goal || last->link != CP_BOARD_NONE || reach_line(run, run->goals);
}

/* ---- A path of one via -------------------------------------------------------------- */

/* The layer of the other end on which a via in the middle of the pad reaches it. */
static uint32_t layer_under(const CpRouteRun *run, const CpRouteEnd *pad, const CpRouteEnd *other)
{
    const CpBoardPoint at = pad->shape.points[0];
    for (uint32_t layer = 0U; layer < run->scene->layer_count; ++layer) {
        const CpRouteVertex vertex = {at, layer, run->rule->min_width};
        const bool used = (bool)((other->layers & ~pad->layers) >> layer & 1U);
        if (used && (other->shape.count == 1U ? same(at, other->shape.points[0])
                                              : cp_route_on_end(run, other, &vertex))) {
            return layer;
        }
    }
    return CP_BOARD_NONE;
}

/* The path is one via in the middle of the pad, from its first layer to this one. */
static void set_via(CpRouteRun *run, const CpRouteEnd *pad, uint32_t layer)
{
    CpRouteVertex upper = {pad->shape.points[0], 0U, run->rule->width};
    while (upper.layer + 1U < (uint32_t)CP_ROUTE_MAX_LAYERS
           && (pad->layers >> upper.layer & 1U) == 0U) {
        upper.layer++;
    }
    const CpRouteVertex lower = {upper.at, layer, run->rule->width};
    run->path[0] = upper;
    run->path[1] = lower;
    run->path_count = 2U;
}

/* Make a path from the pad to an end of another group under it. */
static bool via_in_pad(CpRouteRun *run, const CpRouteEnd *pad)
{
    const uint32_t group = run->groups[pad->group];
    for (uint32_t i = 0U; i < run->end_count; ++i) {
        const bool other = (bool)(run->groups[run->ends[i].group] != group);
        const uint32_t layer = other ? layer_under(run, pad, &run->ends[i]) : CP_BOARD_NONE;
        if (layer != CP_BOARD_NONE) {
            set_via(run, pad, layer);
            run->reached = i;
            return true;
        }
    }
    return false;
}

bool cp_route_direct(CpRouteRun *run, uint32_t group)
{
    bool found = false;
    for (uint32_t i = 0U; i < run->end_count && !found; ++i) {
        const CpRouteEnd *pad = &run->ends[i];
        const CpBoardPoint at = pad->shape.points[0];
        const CpRouteProbe via = {{at, at}, 0U, CP_ROUTE_USE_VIA};
        found = (bool)(run->groups[pad->group] == group && pad->shape.count == 1U
                       && cp_route_is_clear(run, &via) && via_in_pad(run, pad));
    }
    return found;
}

/* ---- A shorter path --------------------------------------------------------------- */

/* The way number way between two points. Return false when it is the same as another
 * way, or not possible. */
static bool make_part(CpBoardPoint from, CpBoardPoint to, uint32_t way, Part *part)
{
    const int32_t dx = to.x - from.x;
    const int32_t dy = to.y - from.y;
    const int32_t x = dx < 0 ? -dx : dx;
    const int32_t y = dy < 0 ? -dy : dy;
    const int32_t both = x < y ? x : y;
    const CpBoardPoint slant = {dx < 0 ? -both : both, dy < 0 ? -both : both};
    const CpBoardPoint flat = {dx - slant.x, dy - slant.y};
    const bool direct = (bool)(both == 0 || x == y);
    if (direct != (way == 0U)) {
        return false;
    }
    const CpBoardPoint half_flat = {flat.x / 2, flat.y / 2};
    const CpBoardPoint half_slant = {slant.x / 2, slant.y / 2};
    CpBoardPoint moves[2] = {{0, 0}, {0, 0}};
    uint32_t corners = way == 0U ? 0U : (way <= 2U ? 1U : 2U);
    switch (way) {
    case 1U:
        moves[0] = flat;
        break;
    case 2U:
        moves[0] = slant;
        break;
    case 3U:
        moves[0] = half_flat;
        moves[1] = slant;
        break;
    case 4U:
        moves[0] = half_slant;
        moves[1] = flat;
        break;
    default:
        break;
    }
    CpBoardPoint at = from;
    for (uint32_t i = 0U; i < corners; ++i) {
        at.x += moves[i].x;
        at.y += moves[i].y;
        part->corners[i] = at;
    }
    part->corners[corners] = to;
    part->count = corners + 1U;
    return true;
}

/* The cost of a line to a corner, with the turn before it. A turn of more than 45
 * degrees has a cost that no path has. */
static double leg_cost(const CpRouteRun *run, uint8_t before, CpGeomSide leg, int32_t width)
{
    const uint32_t turn = cp_route_turn(before, cp_route_direction(leg.from, leg.to));
    const double factor = width < run->rule->width ? (double)CP_ROUTE_NARROW_FACTOR : 1.0;
    const double bend = turn == 0U ? 0.0 : (turn == 1U ? (double)CP_ROUTE_BEND_NM : 1e15);
    return cp_geom_span(leg) * factor + bend;
}

/* The direction of the line into the corner, or FREE at the start and after a via. */
static uint8_t direction_into(const CpRouteRun *run, uint32_t index)
{
    if (index == 0U || run->path[index - 1U].layer != run->path[index].layer) {
        return (uint8_t)CP_ROUTE_FREE;
    }
    return cp_route_direction(run->path[index - 1U].at, run->path[index].at);
}

/* The cost of the path from the first to the last corner of the section, with the turn
 * after it. */
static double old_cost(const CpRouteRun *run, Section section)
{
    double cost = 0.0;
    for (uint32_t i = section.first + 1U; i <= section.last; ++i) {
        const CpGeomSide leg = {run->path[i - 1U].at, run->path[i].at};
        if (!cp_geom_is_point(leg)) {
            cost += leg_cost(run, direction_into(run, i - 1U), leg, run->path[i].width);
        }
    }
    return cost;
}

/* The cost of only the turn at a corner. */
static double turn_cost(const CpRouteRun *run, uint32_t index, uint8_t into) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (index + 1U >= run->path_count || run->path[index + 1U].layer != run->path[index].layer) {
        return 0.0;
    }
    const uint8_t after = cp_route_direction(run->path[index].at, run->path[index + 1U].at);
    const uint32_t turn = cp_route_turn(into, after);
    return turn == 0U ? 0.0 : (turn == 1U ? (double)CP_ROUTE_BEND_NM : 1e15);
}

static double part_cost(const CpRouteRun *run, Section section, const Part *part, int32_t width)
{
    double cost = 0.0;
    uint8_t before = direction_into(run, section.first);
    CpBoardPoint at = run->path[section.first].at;
    for (uint32_t i = 0U; i < part->count; ++i) {
        const CpGeomSide leg = {at, part->corners[i]};
        if (cp_geom_is_point(leg)) {
            return 1e15;
        }
        cost += leg_cost(run, before, leg, width);
        before = cp_route_direction(leg.from, leg.to);
        at = part->corners[i];
    }
    return cost + turn_cost(run, section.last, before);
}

static bool part_is_clear(const CpRouteRun *run, Section section, const Part *part, int32_t width)
{
    CpRouteProbe probe = {{run->path[section.first].at, run->path[section.first].at},
                          run->path[section.last].layer, use_of(run, width)};
    for (uint32_t i = 0U; i < part->count; ++i) {
        probe.line.from = probe.line.to;
        probe.line.to = part->corners[i];
        if (!cp_route_is_clear(run, &probe)) {
            return false;
        }
    }
    return true;
}

static bool replace(CpRouteRun *run, Section section, const Part *part, int32_t width)
{
    const uint32_t rest = run->path_count - section.last - 1U;
    const uint32_t count = section.first + 1U + part->count + rest;
    if (count > (uint32_t)CP_ROUTE_MAX_VERTICES) {
        return false;
    }
    for (uint32_t i = 0U; i < rest; ++i) {
        run->draft[i] = run->path[section.last + 1U + i];
    }
    const uint32_t layer = run->path[section.last].layer;
    for (uint32_t i = 0U; i < part->count; ++i) {
        const CpRouteVertex vertex = {part->corners[i], layer, width};
        run->path[section.first + 1U + i] = vertex;
    }
    for (uint32_t i = 0U; i < rest; ++i) {
        run->path[section.first + 1U + part->count + i] = run->draft[i];
    }
    run->path_count = count;
    return true;
}

/* Replace the section by the cheapest clear way, if that is cheaper. */
static bool shorten(CpRouteRun *run, Section section)
{
    const uint32_t widths = run->rule->width == run->rule->min_width ? 1U : 2U;
    double best = old_cost(run, section)
        + turn_cost(run, section.last, direction_into(run, section.last)) - 1.0;
    Part chosen = {0};
    int32_t chosen_width = 0;
    for (uint32_t i = 0U; i < (uint32_t)WAYS * widths; ++i) {
        const int32_t width = i % widths == 0U ? run->rule->width : run->rule->min_width;
        Part part = {0};
        if (!make_part(run->path[section.first].at, run->path[section.last].at, i / widths,
                       &part)) {
            continue;
        }
        const double cost = part_cost(run, section, &part, width);
        if (cost < best && part_is_clear(run, section, &part, width)) {
            best = cost;
            chosen = part;
            chosen_width = width;
        }
    }
    return (bool)(chosen.count > 0U && replace(run, section, &chosen, chosen_width));
}

/* The last corner on the same layer as the first one. */
static uint32_t same_layer(const CpRouteRun *run, uint32_t first)
{
    uint32_t last = first;
    while (last + 1U < run->path_count && run->path[last + 1U].layer == run->path[first].layer) {
        ++last;
    }
    return last;
}

/* Replace the longest possible section that starts at a corner. */
static bool shorten_from(CpRouteRun *run, uint32_t first)
{
    bool changed = false;
    for (uint32_t last = same_layer(run, first); last > first && !changed && cp_route_has_work(run);
         --last) {
        const Section section = {first, last};
        changed = shorten(run, section);
    }
    return changed;
}

static bool tidy_once(CpRouteRun *run)
{
    bool changed = false;
    for (uint32_t first = 0U; first + 1U < run->path_count; ++first) {
        const bool shorter = shorten_from(run, first);
        changed = (bool)(changed || shorter);
    }
    compact(run);
    return changed;
}

void cp_route_shorten(CpRouteRun *run)
{
    for (uint32_t i = 0U; i < (uint32_t)PASSES; ++i) {
        if (!tidy_once(run)) {
            return;
        }
    }
}

double cp_route_path_cost(const CpRouteRun *run)
{
    const Section all = {0U, run->path_count > 0U ? run->path_count - 1U : 0U};
    double cost = 0.0;
    for (uint32_t i = 1U; i < run->path_count; ++i) {
        cost += run->path[i].layer != run->path[i - 1U].layer ? (double)CP_ROUTE_VIA_NM : 0.0;
    }
    return cost + old_cost(run, all);
}
