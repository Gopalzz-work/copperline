/* The list of the objects in the way, on boards that this file makes itself. It uses nothing of
 * route_testing.c for the boards, the distances, the connections and the search, so an error
 * there does not hide one here.
 *
 * Most boards are mazes. Their openings are near the limit of the finest grid, and no two pads
 * are on one grid. When the router says that it knows the objects in the way, it gets the board
 * without them, and must connect the two ends. */
#include "route_testing.h"

enum {
    MOST_ITEMS = 600,
    MOST_POINTS = 2400,
    MOST_ENDS = 6,
    MOST_TRACKS = 1024,
    MOST_VIAS = 128,
    /* The places from one side of the region to the other. */
    PLACES = 241,
    LAYERS = 2,
    WALK_STEP = 25000,
    /* More than half of the diagonal of a square of the finest grid. A way with this space on
     * each side has a line of each such grid. */
    SPARE = 18000,
    NODES = MOST_TRACKS * 2 + MOST_VIAS + MOST_ENDS
};

typedef struct {
    CpRouteItem items[MOST_ITEMS];
    CpBoardPoint points[MOST_POINTS];
    CpRouteEnd ends[MOST_ENDS];
    CpRouteScene scene;
    CpRouteRule rule;
    CpRouteTrack tracks[MOST_TRACKS];
    CpRouteVia vias[MOST_VIAS];
    CpRouteResult result;
    uint32_t points_used;
} Maze;

typedef struct {
    uint32_t boards;
    uint32_t mazes;
    uint32_t partial;
    uint32_t known;
    uint32_t unknown;
    uint32_t too_many;
    uint32_t no_layer;
    uint32_t false_success;
    uint32_t wrong_refusal;
    uint32_t wrong_list;
} Tally;

static Maze maze;
static uint64_t maze_memory[CP_ROUTE_MEMORY / 4 / sizeof(uint64_t)];
static uint64_t number;
static uint32_t parents[NODES];
static uint8_t walk_marks[LAYERS][PLACES * PLACES];
static uint32_t walk_queue[LAYERS * PLACES * PLACES];

/* A repeatable number from low to high. */
static int32_t pick(int32_t low, int32_t high)
{
    number ^= number << 13U;
    number ^= number >> 7U;
    number ^= number << 17U;
    return low + (int32_t)((number >> 11U) % (uint64_t)((int64_t)high - low + 1));
}

/* ---- Distances ---------------------------------------------------------------------- */

static double from_line(double x, double y, CpBoardPoint a, CpBoardPoint b)
{
    const double dx = (double)b.x - a.x;
    const double dy = (double)b.y - a.y;
    const double square = dx * dx + dy * dy;
    double part = square > 0.0 ? ((x - a.x) * dx + (y - a.y) * dy) / square : 0.0;
    part = part < 0.0 ? 0.0 : (part > 1.0 ? 1.0 : part);
    return hypot(x - a.x - part * dx, y - a.y - part * dy);
}

static double side(CpBoardPoint a, CpBoardPoint b, CpBoardPoint c)
{
    return ((double)b.x - a.x) * ((double)c.y - a.y) - ((double)b.y - a.y) * ((double)c.x - a.x);
}

static double lines_apart(CpBoardPoint a, CpBoardPoint b, CpBoardPoint c, CpBoardPoint d)
{
    if (side(a, b, c) * side(a, b, d) < 0.0 && side(c, d, a) * side(c, d, b) < 0.0) {
        return 0.0;
    }
    const double first = fmin(from_line(a.x, a.y, c, d), from_line(b.x, b.y, c, d));
    return fmin(first, fmin(from_line(c.x, c.y, a, b), from_line(d.x, d.y, a, b)));
}

static bool covers(const CpGeomShape *shape, CpBoardPoint at_place)
{
    bool in = false;
    for (uint32_t i = 0U; i < shape->count && shape->filled; ++i) {
        const CpBoardPoint a = shape->points[i];
        const CpBoardPoint b = shape->points[(i + 1U) % shape->count];
        if ((a.y > at_place.y) != (b.y > at_place.y)
            && at_place.x < a.x + ((double)at_place.y - a.y) * ((double)b.x - a.x)
                                      / ((double)b.y - a.y)) {
            in = !in;
        }
    }
    return in;
}

/* From the middle line a-b to the copper of a shape. */
static double apart(CpBoardPoint a, CpBoardPoint b, const CpGeomShape *shape)
{
    const uint32_t open = shape->count < 2U ? 1U : shape->count - 1U;
    const uint32_t lines = shape->filled ? shape->count : open;
    double least = covers(shape, a) ? 0.0 : 1e18;
    for (uint32_t i = 0U; i < lines; ++i) {
        const CpBoardPoint c = shape->points[i];
        least = fmin(least, lines_apart(a, b, c, shape->points[(i + 1U) % shape->count]));
    }
    return least - shape->radius;
}

static double most_of(double left, double right)
{
    return left > right ? left : right;
}

/* The distance that a track or via needs from its middle to an item, or -1. */
static double space_needed(const CpRouteItem *item, int32_t width, bool via)
{
    const CpRouteRule *rule = &maze.rule;
    const int32_t least = item->kind == CP_ROUTE_COPPER ? rule->clearance : 0;
    double needed = (double)width / 2.0 + most_of(item->clearance, least);
    if (item->kind == CP_ROUTE_AREA && !(via ? item->no_vias : item->no_tracks)) {
        return -1.0;
    }
    if (via && item->kind == CP_ROUTE_COPPER) {
        needed = most_of(needed, rule->via_drill / 2.0 + rule->hole_clearance);
    }
    if (via && item->kind == CP_ROUTE_HOLE) {
        needed = most_of(needed, rule->via_drill / 2.0 + rule->hole_to_hole);
    }
    return needed;
}

static bool is_permitted(CpBoardPoint a, CpBoardPoint b, int32_t width, int32_t layer, double more)
{
    for (uint32_t i = 0U; i < maze.scene.item_count; ++i) {
        const CpRouteItem *item = &maze.items[i];
        const double needed = space_needed(item, width, layer < 0);
        if (needed >= 0.0 && (layer < 0 || (item->layers >> layer & 1U) != 0U)
            && apart(a, b, &item->shape) < needed + more) {
            return false;
        }
    }
    return true;
}

/* ---- Connections -------------------------------------------------------------------- */

static uint32_t top(uint32_t node)
{
    while (parents[node] != node) {
        node = parents[node];
    }
    return node;
}

static bool same_place(CpBoardPoint a, CpBoardPoint b)
{
    return a.x == b.x && a.y == b.y;
}

/* How far the middle of new copper can be from other copper, so that both have a part in common
 * that is as wide as the smallest track. A track that goes over a pad connects it too. */
static double common_copper(int32_t width)
{
    return (double)(width - maze.rule.min_width) / 2.0 + 1.0;
}

/* Measure the first tracks and vias, and connect what touches. */
static bool measure_copper(uint32_t tracks, uint32_t vias)
{
    const uint32_t first_via = MOST_ENDS + 2U * MOST_TRACKS;
    bool good = true;
    for (uint32_t i = 0U; i < NODES; ++i) {
        parents[i] = i;
    }
    for (uint32_t i = 0U; i < maze.scene.end_count; ++i) {
        for (uint32_t k = 0U; k < i; ++k) {
            if (maze.ends[i].group == maze.ends[k].group) {
                parents[top(i)] = top(k);
            }
        }
    }
    for (uint32_t i = 0U; i < tracks; ++i) {
        const CpRouteTrack *track = &maze.tracks[i];
        const int64_t dx = llabs((int64_t)track->to.x - track->from.x);
        const int64_t dy = llabs((int64_t)track->to.y - track->from.y);
        good = good && (dx == 0 || dy == 0 || dx == dy) && track->width >= maze.rule.min_width
            && is_permitted(track->from, track->to, track->width, (int32_t)track->layer, -3.0);
        const CpBoardPoint places[2] = {track->from, track->to};
        const uint32_t node = MOST_ENDS + 2U * i;
        for (uint32_t end = 0U; end < maze.scene.end_count; ++end) {
            if ((maze.ends[end].layers >> track->layer & 1U) != 0U
                && apart(track->from, track->to, &maze.ends[end].shape)
                       <= common_copper(track->width)) {
                parents[top(node)] = top(end);
            }
        }
        for (uint32_t k = 0U; k < 2U; ++k) {
            for (uint32_t other = 0U; other < i; ++other) {
                const CpRouteTrack *before = &maze.tracks[other];
                if (before->layer == track->layer
                    && from_line(places[k].x, places[k].y, before->from, before->to)
                           <= before->width / 2.0) {
                    parents[top(node)] = top(MOST_ENDS + 2U * other);
                }
            }
        }
        for (uint32_t other = 0U; other < i; ++other) {
            const CpRouteTrack *before = &maze.tracks[other];
            if (before->layer == track->layer
                && (from_line(before->from.x, before->from.y, track->from, track->to) <= 1.0
                    || from_line(before->to.x, before->to.y, track->from, track->to) <= 1.0)) {
                parents[top(node)] = top(MOST_ENDS + 2U * other);
            }
        }
    }
    for (uint32_t i = 0U; i < vias; ++i) {
        const CpBoardPoint place = maze.vias[i].at;
        good = good && maze.rule.via_size > 0
            && is_permitted(place, place, maze.rule.via_size, -1, -3.0);
        for (uint32_t k = 0U; k < i; ++k) {
            good = good && hypot((double)place.x - maze.vias[k].at.x,
                                 (double)place.y - maze.vias[k].at.y)
                    >= (double)maze.rule.via_drill + maze.rule.hole_to_hole - 3.0;
        }
        for (uint32_t k = 0U; k < tracks; ++k) {
            if (from_line(place.x, place.y, maze.tracks[k].from, maze.tracks[k].to)
                <= maze.tracks[k].width / 2.0) {
                parents[top(first_via + i)] = top(MOST_ENDS + 2U * k);
            }
        }
        for (uint32_t end = 0U; end < maze.scene.end_count; ++end) {
            if (apart(place, place, &maze.ends[end].shape) <= common_copper(maze.rule.via_size)) {
                parents[top(first_via + i)] = top(end);
            }
        }
    }
    return good;
}

/* ---- A search for a way with more space -------------------------------------------------- */

static uint32_t walk_add(uint32_t count, int32_t layer, int32_t column, int32_t row)
{
    if (column < 0 || row < 0 || column >= PLACES || row >= PLACES) {
        return count;
    }
    uint8_t *mark = &walk_marks[layer][row * PLACES + column];
    if ((*mark & 5U) != 0U) {
        return count;
    }
    *mark |= 4U;
    walk_queue[count] = (uint32_t)((layer * PLACES + row) * PLACES + column);
    return count + 1U;
}

static CpBoardPoint walk_place(int32_t column, int32_t row)
{
    const CpBoardPoint place = {column * WALK_STEP, row * WALK_STEP};
    return place;
}

/* Close the places near each item: 1 for a track, 2 for a via. A step is 25 um, so the half of
 * its diagonal is the additional space that a track between two places needs. */
static void close_places(void)
{
    memset(walk_marks, 0, sizeof walk_marks);
    for (uint32_t i = 0U; i < 2U * maze.scene.item_count; ++i) {
        const CpRouteItem *item = &maze.items[i / 2U];
        const bool via = i % 2U == 1U;
        const int32_t width = via ? maze.rule.via_size : maze.rule.min_width;
        const double needed = space_needed(item, width, via) + SPARE;
        CpBoardPoint low = item->shape.points[0];
        CpBoardPoint high = low;
        for (uint32_t k = 1U; k < item->shape.count; ++k) {
            const CpBoardPoint at_corner = item->shape.points[k];
            low.x = at_corner.x < low.x ? at_corner.x : low.x;
            low.y = at_corner.y < low.y ? at_corner.y : low.y;
            high.x = at_corner.x > high.x ? at_corner.x : high.x;
            high.y = at_corner.y > high.y ? at_corner.y : high.y;
        }
        const int32_t far = (int32_t)needed + item->shape.radius + WALK_STEP;
        const int32_t left = (int32_t)most_of((low.x - far) / WALK_STEP, 0);
        const int32_t upper = (int32_t)most_of((low.y - far) / WALK_STEP, 0);
        if (needed < SPARE) {
            continue;
        }
        for (int32_t row = upper; row < PLACES && row * WALK_STEP <= high.y + far; ++row) {
            for (int32_t column = left; column < PLACES && column * WALK_STEP <= high.x + far;
                 ++column) {
                const CpBoardPoint place = walk_place(column, row);
                if (apart(place, place, &item->shape) >= needed) {
                    continue;
                }
                for (uint32_t layer = 0U; layer < LAYERS; ++layer) {
                    const bool here = (item->layers >> layer & 1U) != 0U;
                    walk_marks[layer][row * PLACES + column] |=
                        (uint8_t)(via ? 2U : (here ? 1U : 0U));
                }
            }
        }
    }
}

/* Is there a way with this space between the copper of two ends? */
static bool has_wide_way(uint32_t from, uint32_t to)
{
    const int32_t layers = (int32_t)maze.scene.layer_count;
    uint32_t count = 0U;
    close_places();
    for (uint32_t end = 0U; end < maze.scene.end_count; ++end) {
        const CpBoardPoint middle = maze.ends[end].shape.points[0];
        for (int32_t layer = 0; layer < layers && top(end) == top(from); ++layer) {
            if ((maze.ends[end].layers >> layer & 1U) != 0U) {
                count = walk_add(count, layer, (middle.x + WALK_STEP / 2) / WALK_STEP,
                                 (middle.y + WALK_STEP / 2) / WALK_STEP);
            }
        }
    }
    for (uint32_t i = 0U; i < count; ++i) {
        const int32_t place = (int32_t)(walk_queue[i] % (PLACES * PLACES));
        const int32_t layer = (int32_t)(walk_queue[i] / (PLACES * PLACES));
        for (int32_t k = 0; k < 9; ++k) {
            count = walk_add(count, layer, place % PLACES + k % 3 - 1, place / PLACES + k / 3 - 1);
        }
        for (int32_t k = 0; k < layers && maze.rule.via_size > 0
                 && (walk_marks[layer][place] & 2U) == 0U; ++k) {
            count = walk_add(count, k, place % PLACES, place / PLACES);
        }
    }
    const CpBoardPoint goal = maze.ends[to].shape.points[0];
    const int32_t place = (goal.y + WALK_STEP / 2) / WALK_STEP * PLACES
        + (goal.x + WALK_STEP / 2) / WALK_STEP;
    bool found = false;
    for (int32_t layer = 0; layer < layers; ++layer) {
        found = found || ((maze.ends[to].layers >> layer & 1U) != 0U
                          && (walk_marks[layer][place] & 4U) != 0U);
    }
    return found;
}

/* ---- Boards -------------------------------------------------------------------------- */

static void put_shape(CpRouteKind kind, uint32_t layers, const CpBoardPoint *corners,
                      uint32_t count, int32_t radius)
{
    const uint32_t index = maze.scene.item_count;
    if (maze.scene.item_count >= MOST_ITEMS || maze.points_used + count > MOST_POINTS) {
        return;
    }
    CpBoardPoint *points = &maze.points[maze.points_used];
    CpRouteItem item = {0};
    memcpy(points, corners, count * sizeof *points);
    item.kind = kind;
    item.layers = layers;
    item.net = 9U + (uint32_t)pick(0, 5);
    /* Some objects have more than one item. */
    item.object = 5000U + index / (index % 7U == 6U ? 2U : 1U);
    item.shape.points = points;
    item.shape.count = count;
    item.shape.radius = radius;
    item.shape.filled = count > 2U;
    item.clearance = kind == CP_ROUTE_COPPER ? pick(0, 1) * maze.rule.clearance : pick(0, 200 * UM);
    item.no_tracks = kind == CP_ROUTE_AREA;
    item.no_vias = pick(0, 1) == 0;
    maze.items[maze.scene.item_count] = item;
    maze.scene.item_count++;
    maze.points_used += count;
}

static void put_line(uint32_t layers, CpBoardPoint from, CpBoardPoint to, int32_t radius)
{
    const CpBoardPoint corners[2] = {from, to};
    put_shape(CP_ROUTE_COPPER, layers, corners, same_place(from, to) ? 1U : 2U, radius);
}

static void put_end(uint32_t group, CpBoardPoint place)
{
    CpRouteEnd *end = &maze.ends[maze.scene.end_count];
    maze.points[maze.points_used] = place;
    end->shape = (CpGeomShape){&maze.points[maze.points_used], 1U, pick(75, 150) * UM, false};
    end->layers = maze.scene.layer_count == 1U ? 1U : 1U + (uint32_t)pick(0, 2);
    end->group = group;
    maze.points_used++;
    maze.scene.end_count++;
}

/* One wall between two corners of the maze, with or without an opening. */
static void put_wall(uint32_t layers, CpBoardPoint from, CpBoardPoint to)
{
    const int32_t radius = pick(1, 60) * UM;
    const bool flat = from.y == to.y;
    const int32_t length = flat ? to.x - from.x : to.y - from.y;
    /* The space for the middle of the track is from -6 to 45 um. */
    const int32_t opening = maze.rule.min_width + 2 * maze.rule.clearance + 2 * radius
        + pick(-6000, 45000);
    const int32_t before = length > opening ? pick(0, length - opening) : 0;
    const int32_t kind = pick(0, 9);
    if (kind < 3) {
        return;
    }
    if (kind < 6 || length <= opening) {
        put_line(layers, from, to, radius);
        return;
    }
    const CpBoardPoint first = {from.x + (flat ? before : 0), from.y + (flat ? 0 : before)};
    const CpBoardPoint last = {first.x + (flat ? opening : 0), first.y + (flat ? 0 : opening)};
    put_line(layers, from, first, radius);
    put_line(layers, last, to, radius);
}

static void put_mazes(void)
{
    const int32_t cells = pick(2, 5);
    const int32_t side_of_cell = 6 * MM / cells;
    for (uint32_t layer = 0U; layer < maze.scene.layer_count; ++layer) {
        for (int32_t i = 0; i < (cells + 1) * (cells + 1); ++i) {
            const CpBoardPoint corner = {i % (cells + 1) * side_of_cell,
                                         i / (cells + 1) * side_of_cell};
            const CpBoardPoint right = {corner.x + side_of_cell, corner.y};
            const CpBoardPoint down = {corner.x, corner.y + side_of_cell};
            if (i % (cells + 1) < cells) {
                put_wall(1U << layer, corner, right);
            }
            if (i / (cells + 1) < cells) {
                put_wall(1U << layer, corner, down);
            }
        }
    }
    for (uint32_t i = 0U; i < (uint32_t)pick(2, MOST_ENDS); ++i) {
        /* Not on one grid: each coordinate is a random number of nanometres. */
        const CpBoardPoint place = {pick(0, cells - 1) * side_of_cell + side_of_cell / 2
                                        + pick(-90000, 90000),
                                    pick(0, cells - 1) * side_of_cell + side_of_cell / 2
                                        + pick(-90000, 90000)};
        put_end(i, place);
    }
}

/* Copper in each direction, polygons, areas and holes. */
static void put_others(void)
{
    const int32_t count = pick(5, 60);
    for (int32_t i = 0; i < count; ++i) {
        const CpBoardPoint middle = {pick(0, 6 * MM), pick(0, 6 * MM)};
        const uint32_t layers = maze.scene.layer_count == 1U ? 1U : 1U + (uint32_t)pick(0, 2);
        const int32_t x = pick(100 * UM, 700 * UM);
        const int32_t y = pick(-400 * UM, 400 * UM);
        const CpBoardPoint corners[4] = {
            {middle.x - x, middle.y - y}, {middle.x + y, middle.y - x},
            {middle.x + x, middle.y + y}, {middle.x - y, middle.y + x}};
        const int32_t kind = pick(0, 9);
        if (kind < 5) {
            const CpBoardPoint to = {middle.x + 3 * y, middle.y + 2 * x};
            put_line(layers, middle, to, pick(50, 150) * UM);
        } else if (kind < 8) {
            put_shape(CP_ROUTE_COPPER, layers, corners, 4U, pick(0, 50) * UM);
        } else if (kind == 8) {
            put_shape(CP_ROUTE_AREA, layers, corners, 4U, 0);
        } else {
            put_shape(CP_ROUTE_HOLE, 3U >> (2U - maze.scene.layer_count), &middle, 1U,
                      pick(100, 300) * UM);
        }
    }
    for (uint32_t i = 0U; i < (uint32_t)pick(2, MOST_ENDS); ++i) {
        const CpBoardPoint place = {pick(300 * UM, 5700 * UM), pick(300 * UM, 5700 * UM)};
        put_end(i, place);
    }
}

/* Two of three boards are mazes. */
static bool make_maze(uint64_t seed)
{
    number = seed * UINT64_C(0x9E3779B97F4A7C15) + 1U;
    (void)pick(0, 1);
    memset(&maze, 0, sizeof maze);
    maze.scene.items = maze.items;
    maze.scene.ends = maze.ends;
    maze.scene.layer_count = (uint32_t)pick(1, LAYERS);
    maze.scene.region = (CpBoardBox){{0, 0}, {6 * MM, 6 * MM}};
    const int32_t width = pick(2, 5) * 50 * UM;
    maze.rule = (CpRouteRule){1U, width + pick(0, 1) * 50 * UM, width, pick(2, 5) * 50 * UM,
                              pick(0, 2) == 0 ? 0 : 500 * UM, 250 * UM, 200 * UM, 250 * UM, 3U};
    maze.rule.layers = maze.scene.layer_count == 1U ? 1U : 3U;
    if (seed % 3U != 0U) {
        put_mazes();
    } else {
        put_others();
    }
    return seed % 3U != 0U;
}

static void route_maze(void)
{
    const CpRouteMemory memory = {maze_memory, sizeof maze_memory};
    maze.result = (CpRouteResult){.tracks = maze.tracks, .track_capacity = MOST_TRACKS,
                                  .vias = maze.vias, .via_capacity = MOST_VIAS};
    (void)cp_route_connect(&maze.scene, &maze.rule, &memory, &maze.result);
}

/* Each number of the result against the measurement. */
static bool is_true_result(void)
{
    const CpRouteResult *result = &maze.result;
    /* The last part of a partial result connects nothing, but it also has no violation. */
    if (result->outcome == CP_ROUTE_REFUSED || result->reason == CP_ROUTE_CHECK_FAILED
        || !measure_copper(result->track_count, result->via_count)
        || !measure_copper(result->partial_track, result->partial_via)) {
        return false;
    }
    uint32_t groups = 0U;
    for (uint32_t i = 0U; i < maze.scene.end_count; ++i) {
        /* The root of a set can be a track, so count each set at its first end. */
        bool first = true;
        for (uint32_t k = 0U; k < i; ++k) {
            first = first && top(k) != top(i);
        }
        groups += first ? 1U : 0U;
    }
    return (groups == 1U) == (result->outcome == CP_ROUTE_COMPLETE)
        && result->missing == groups - 1U;
}

/* Take the listed objects away, and route the board again. */
static bool list_is_sufficient(const CpRouteResult *first)
{
    uint32_t count = 0U;
    for (uint32_t i = 0U; i < maze.scene.item_count; ++i) {
        bool listed = false;
        for (uint32_t k = 0U; k < first->blocker_count; ++k) {
            listed = listed || first->blockers[k] == maze.items[i].object;
        }
        maze.items[count] = maze.items[i];
        count += listed ? 0U : 1U;
    }
    maze.scene.item_count = count;
    route_maze();
    return is_true_result() && top(first->open_from) == top(first->open_to);
}

/* Without a via, the two groups have no layer in common. */
static bool has_no_layer(const CpRouteResult *result)
{
    uint32_t layers[2] = {0U, 0U};
    for (uint32_t i = 0U; i < maze.scene.end_count; ++i) {
        layers[0] |= top(i) == top(result->open_from) ? maze.ends[i].layers : 0U;
        layers[1] |= top(i) == top(result->open_to) ? maze.ends[i].layers : 0U;
    }
    return maze.rule.via_size == 0 && (layers[0] & layers[1]) == 0U
        && result->reason == CP_ROUTE_NO_LAYER;
}

static void look_at_partial(Tally *tally, uint64_t seed)
{
    const CpRouteResult first = maze.result;
    const bool closed = first.reason == CP_ROUTE_NO_WAY || first.reason == CP_ROUTE_END_CLOSED;
    bool good = true;
    tally->partial++;
    if (closed && has_wide_way(first.open_from, first.open_to)) {
        tally->wrong_refusal++;
        printf("board %u: there is a way\n", (uint32_t)seed);
    }
    if (!first.blockers_known) {
        tally->unknown++;
        tally->too_many += first.more_blockers ? 1U : 0U;
        good = first.more_blockers || first.blocker_count == 0U;
        printf("board %u: the objects are not known, reason %d\n", (uint32_t)seed,
               (int)first.reason);
    } else if (first.blocker_count == 0U) {
        tally->no_layer++;
        good = has_no_layer(&first);
    } else {
        tally->known++;
        good = !first.more_blockers && list_is_sufficient(&first);
    }
    if (!good) {
        tally->wrong_list++;
        printf("board %u: the list of %u objects is wrong, reason %d\n", (uint32_t)seed,
               first.blocker_count, (int)first.reason);
    }
}

void test_object_lists(uint64_t first, uint64_t last)
{
    Tally tally = {0};
    for (uint64_t seed = first; seed <= last; ++seed) {
        tally.mazes += make_maze(seed) ? 1U : 0U;
        tally.boards++;
        route_maze();
        if (!is_true_result()) {
            tally.false_success++;
            printf("board %u: a wrong result\n", (uint32_t)seed);
        }
        if (maze.result.outcome == CP_ROUTE_PARTIAL) {
            look_at_partial(&tally, seed);
        }
    }
    printf("%u boards, %u mazes, %u partial: %u lists known, %u unknown (%u with too many objects),"
           " %u without a layer; %u wrong results, %u wrong refusals, %u wrong lists\n",
           tally.boards, tally.mazes, tally.partial, tally.known, tally.unknown, tally.too_many,
           tally.no_layer, tally.false_success, tally.wrong_refusal, tally.wrong_list);
    CHECK(tally.false_success == 0U, "each result agrees with the measurement");
    CHECK(tally.wrong_refusal == 0U, "no way with sufficient space is refused");
    CHECK(tally.wrong_list == 0U, "without the listed objects, there is a way");
    /* Each list is permitted to be unknown. But the router must know nearly all of them. */
    CHECK((tally.unknown - tally.too_many) * 200U <= tally.known, "nearly all lists are known");
}
