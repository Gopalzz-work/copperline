#include "route_testing.h"

TestBoard board;
int failures;

size_t memory_size = CP_ROUTE_MEMORY;
uint64_t work_limit;
static uint64_t memory[CP_ROUTE_MEMORY / sizeof(uint64_t)];
static uint64_t random_state = 1U;

void test_check(bool condition, const char *text, const char *file, int line)
{
    if (!condition) {
        ++failures;
        if (failures <= 20) {
            fprintf(stderr, "FAIL %s:%d: %s\n", file, line, text);
        }
    }
}

void random_start(uint64_t seed)
{
    random_state = seed * 2685821657736338717U + 1U;
}

int32_t random_below(int32_t limit)
{
    random_state ^= random_state >> 12U;
    random_state ^= random_state << 25U;
    random_state ^= random_state >> 27U;
    return (int32_t)((random_state * 2685821657736338717U >> 33U) % (uint64_t)limit);
}

/* ---- Make a board ------------------------------------------------------------- */

CpBoardPoint at(int32_t x, int32_t y)
{
    const CpBoardPoint point = {x, y};
    return point;
}

void board_start(int32_t width, int32_t height, uint32_t layers)
{
    board.point_count = 0U;
    board.scene = (CpRouteScene){board.items, 0U, board.ends, 0U, layers,
                                 {{0, 0}, {width, height}}};
    board.rule = (CpRouteRule){OWN, 200 * UM, 200 * UM, 200 * UM, 600 * UM, 300 * UM,
                               200 * UM, 250 * UM, (1U << layers) - 1U};
}

CpGeomShape shape_of(const CpBoardPoint *points, uint32_t count, int32_t radius, bool filled)
{
    if (board.point_count + count > TEST_POINTS) {
        fputs("FAIL: the test board has too many points\n", stderr);
        exit(1);
    }
    CpBoardPoint *copy = &board.points[board.point_count];
    memcpy(copy, points, count * sizeof *copy);
    board.point_count += count;
    const CpGeomShape shape = {copy, count, radius, filled};
    return shape;
}

uint32_t add_item(CpRouteKind kind, uint32_t net, uint32_t layers, CpGeomShape shape)
{
    const uint32_t index = board.scene.item_count;
    if (index >= TEST_ITEMS) {
        fputs("FAIL: the test board has too many items\n", stderr);
        exit(1);
    }
    CpRouteItem item = {0};
    item.kind = kind;
    item.net = net;
    item.layers = layers;
    item.object = index;
    item.shape = shape;
    item.clearance = kind == CP_ROUTE_AREA ? 0 : 200 * UM;
    item.no_tracks = true;
    item.no_vias = true;
    board.items[index] = item;
    board.scene.item_count++;
    return index;
}

void add_end(uint32_t group, uint32_t layers, CpGeomShape shape)
{
    const CpRouteEnd end = {shape, layers, group};
    board.ends[board.scene.end_count] = end;
    board.scene.end_count++;
}

uint32_t add_pad(uint32_t net, uint32_t group, CpBoardPoint center, CpBoardPoint size,
                 uint32_t layers)
{
    const int32_t x = size.x / 2;
    const int32_t y = size.y / 2;
    const CpBoardPoint corners[4] = {{center.x - x, center.y - y}, {center.x + x, center.y - y},
                                     {center.x + x, center.y + y}, {center.x - x, center.y + y}};
    if (net == OWN) {
        add_end(group, layers, shape_of(&center, 1U, x < y ? x : y, false));
    }
    return add_item(CP_ROUTE_COPPER, net, layers, shape_of(corners, 4U, 0, true));
}

uint32_t add_track(uint32_t net, uint32_t group, CpBoardPoint from, CpBoardPoint to,
                   uint32_t layer)
{
    const CpBoardPoint points[2] = {from, to};
    const CpGeomShape shape = shape_of(points, 2U, 100 * UM, false);
    if (net == OWN) {
        add_end(group, 1U << layer, shape);
    }
    return add_item(CP_ROUTE_COPPER, net, 1U << layer, shape);
}

uint32_t add_block(CpBoardPoint low, CpBoardPoint high, uint32_t layers)
{
    const CpBoardPoint corners[4] = {low, {high.x, low.y}, high, {low.x, high.y}};
    return add_item(CP_ROUTE_COPPER, OTHER, layers, shape_of(corners, 4U, 0, true));
}

uint32_t add_wall(CpBoardPoint low, CpBoardPoint high, uint32_t layers)
{
    const CpBoardPoint corners[4] = {low, {high.x, low.y}, high, {low.x, high.y}};
    return add_item(CP_ROUTE_AREA, CP_BOARD_NONE, layers, shape_of(corners, 4U, 0, true));
}

/* ---- The same board in another direction ------------------------------------------- */

TestTurn board_turn = TURN_NONE;

/* The board also gets another place, so that x and y have different ranges. To turn a point two
 * times gives the same point again. */
static CpBoardPoint turned(CpBoardPoint point)
{
    switch (board_turn) {
    case TURN_AROUND:
        return at(500 * MM - point.x, -200 * MM - point.y);
    case TURN_MIRROR:
        return at(point.y + 400 * MM, point.x - 400 * MM);
    case TURN_NONE:
    default:
        return point;
    }
}

/* The first layer becomes the last one. The bits of layers that the board does not have stay. */
static uint32_t turned_layers(uint32_t layers)
{
    const uint32_t count = board.scene.layer_count;
    uint32_t result = count < 32U ? layers & ~((1U << count) - 1U) : 0U;
    if (board_turn != TURN_AROUND || count > 32U) {
        return layers;
    }
    for (uint32_t i = 0U; i < count; ++i) {
        result |= (layers >> i & 1U) << (count - 1U - i);
    }
    return result;
}

/* Turn the board and the result. The second call restores them. */
static void turn_board(void)
{
    const CpBoardBox region = board.scene.region;
    const CpBoardPoint first = turned(region.min);
    const CpBoardPoint last = turned(region.max);
    board.scene.region.min = at(first.x < last.x ? first.x : last.x, first.y < last.y ? first.y : last.y);
    board.scene.region.max = at(first.x < last.x ? last.x : first.x, first.y < last.y ? last.y : first.y);
    for (uint32_t i = 0U; i < board.point_count; ++i) {
        board.points[i] = turned(board.points[i]);
    }
    for (uint32_t i = 0U; i < board.scene.item_count; ++i) {
        board.items[i].layers = turned_layers(board.items[i].layers);
    }
    for (uint32_t i = 0U; i < board.scene.end_count; ++i) {
        board.ends[i].layers = turned_layers(board.ends[i].layers);
    }
    board.rule.layers = turned_layers(board.rule.layers);
    for (uint32_t i = 0U; i < board.result.track_count; ++i) {
        CpRouteTrack *track = &board.tracks[i];
        track->from = turned(track->from);
        track->to = turned(track->to);
        track->layer = board_turn == TURN_AROUND ? board.scene.layer_count - 1U - track->layer
                                                 : track->layer;
    }
    for (uint32_t i = 0U; i < board.result.via_count; ++i) {
        board.vias[i].at = turned(board.vias[i].at);
    }
}

void route_board_with(uint32_t tracks, uint32_t vias)
{
    const CpRouteMemory work = {memory, memory_size};
    /* Without a place, the router gets no array at all. */
    board.result = (CpRouteResult){.tracks = tracks + vias > 0U ? board.tracks : NULL,
                                   .track_capacity = tracks,
                                   .vias = tracks + vias > 0U ? board.vias : NULL,
                                   .via_capacity = vias,
                                   .work_limit = work_limit};
    /* The router must not write after the end of its arrays. */
    const CpRouteTrack track = {{-7, -7}, {-7, -7}, -7, 7U};
    const CpRouteVia via = {{-7, -7}};
    board.tracks[tracks] = track;
    board.vias[vias] = via;
    if (board_turn != TURN_NONE) {
        turn_board();
    }
    board.outcome = cp_route_connect(&board.scene, &board.rule, &work, &board.result);
    if (board_turn != TURN_NONE) {
        turn_board();
    }
    CHECK(board.tracks[tracks].layer == 7U && board.vias[vias].at.x == -7,
          "the end of the arrays");
}

void route_board(void)
{
    route_board_with(TEST_TRACKS, TEST_VIAS);
}

void memory_fill(void)
{
    memset(memory, 0xa5, sizeof memory);
}

bool memory_is_filled(void)
{
    bool filled = true;
    for (size_t i = 0U; i < sizeof memory / sizeof memory[0]; ++i) {
        filled = filled && memory[i] == UINT64_C(0xa5a5a5a5a5a5a5a5);
    }
    return filled;
}

/* ---- An own measurement ----------------------------------------------------------- */

static double from_line(CpBoardPoint point, CpBoardPoint a, CpBoardPoint b)
{
    const double dx = (double)b.x - a.x;
    const double dy = (double)b.y - a.y;
    const double px = (double)point.x - a.x;
    const double py = (double)point.y - a.y;
    const double square = dx * dx + dy * dy;
    double part = square > 0.0 ? (px * dx + py * dy) / square : 0.0;
    part = part < 0.0 ? 0.0 : (part > 1.0 ? 1.0 : part);
    return hypot(px - part * dx, py - part * dy);
}

static double turn(CpBoardPoint a, CpBoardPoint b, CpBoardPoint c)
{
    return ((double)b.x - a.x) * ((double)c.y - a.y) - ((double)b.y - a.y) * ((double)c.x - a.x);
}

static bool cross(CpBoardPoint a, CpBoardPoint b, CpBoardPoint c, CpBoardPoint d)
{
    return turn(a, b, c) * turn(a, b, d) < 0.0 && turn(c, d, a) * turn(c, d, b) < 0.0;
}

/* Is the point in the outline? It uses angles, not crossings. */
static bool in_outline(CpBoardPoint point, const CpGeomShape *shape)
{
    double sum = 0.0;
    for (uint32_t i = 0U; i < shape->count; ++i) {
        const CpBoardPoint a = shape->points[i];
        const CpBoardPoint b = shape->points[(i + 1U) % shape->count];
        const double ax = (double)a.x - point.x;
        const double ay = (double)a.y - point.y;
        const double bx = (double)b.x - point.x;
        const double by = (double)b.y - point.y;
        sum += atan2(ax * by - ay * bx, ax * bx + ay * by);
    }
    return fabs(sum) > 3.0;
}

/* The distance between the copper of a line with a radius, and a shape. Negative when
 * they overlap. */
static double space(CpBoardPoint a, CpBoardPoint b, double radius, const CpGeomShape *shape)
{
    double least = from_line(shape->points[0], a, b);
    const uint32_t sides = shape->filled ? shape->count : shape->count - 1U;
    for (uint32_t i = 0U; i < sides; ++i) {
        const CpBoardPoint c = shape->points[i];
        const CpBoardPoint d = shape->points[(i + 1U) % shape->count];
        const double near = fmin(fmin(from_line(a, c, d), from_line(b, c, d)),
                                 fmin(from_line(c, a, b), from_line(d, a, b)));
        least = cross(a, b, c, d) ? 0.0 : fmin(least, near);
    }
    if (shape->filled && in_outline(a, shape)) {
        least = 0.0;
    }
    return least - radius - shape->radius;
}

double test_space(CpBoardPoint from, CpBoardPoint to, const CpGeomShape *shape)
{
    return space(from, to, 0.0, shape);
}

static bool track_keeps(const CpRouteTrack *track, const CpRouteItem *item)
{
    const double found = space(track->from, track->to, track->width / 2.0, &item->shape);
    const bool own = item->net == OWN;
    if ((item->layers >> track->layer & 1U) == 0U) {
        return true;
    }
    if (item->kind == CP_ROUTE_AREA) {
        return !item->no_tracks || found >= item->clearance - 1.0;
    }
    if (own && item->kind != CP_ROUTE_EDGE) {
        return true;
    }
    const int32_t needed = item->kind == CP_ROUTE_COPPER && board.rule.clearance > item->clearance
        ? board.rule.clearance : item->clearance;
    return found >= needed - 1.0;
}

static bool via_keeps(CpBoardPoint via, const CpRouteItem *item)
{
    const CpRouteRule *rule = &board.rule;
    const double copper = space(via, via, rule->via_size / 2.0, &item->shape);
    const double hole = space(via, via, rule->via_drill / 2.0, &item->shape);
    const bool own = item->net == OWN;
    const double needed = fmax(rule->clearance, item->clearance);
    switch (item->kind) {
    case CP_ROUTE_COPPER:
        return own || (copper >= needed - 1.0 && hole >= rule->hole_clearance - 1.0);
    case CP_ROUTE_HOLE:
        return hole >= rule->hole_to_hole - 1.0 && (own || copper >= item->clearance - 1.0);
    case CP_ROUTE_AREA:
        return !item->no_vias || copper >= item->clearance - 1.0;
    case CP_ROUTE_EDGE:
    default:
        return copper >= item->clearance - 1.0;
    }
}

bool test_track_keeps(const CpRouteTrack *track)
{
    bool keeps = true;
    for (uint32_t i = 0U; i < board.scene.item_count && keeps; ++i) {
        keeps = track_keeps(track, &board.items[i]);
    }
    return keeps;
}

bool test_via_keeps(CpBoardPoint via)
{
    bool keeps = true;
    for (uint32_t i = 0U; i < board.scene.item_count && keeps; ++i) {
        keeps = via_keeps(via, &board.items[i]);
    }
    return keeps;
}

static bool copper_is_correct(void)
{
    const CpRouteResult *result = &board.result;
    for (uint32_t i = 0U; i < result->track_count; ++i) {
        const CpRouteTrack *track = &board.tracks[i];
        const int32_t dx = abs(track->to.x - track->from.x);
        const int32_t dy = abs(track->to.y - track->from.y);
        const bool permitted = (board.rule.layers >> track->layer & 1U) != 0U;
        if ((dx != 0 && dy != 0 && dx != dy) || (dx == 0 && dy == 0) || !permitted
            || (track->width != board.rule.width && track->width != board.rule.min_width)) {
            return false;
        }
        if (!test_track_keeps(track)) {
            return false;
        }
    }
    for (uint32_t i = 0U; i < result->via_count; ++i) {
        if (!test_via_keeps(board.vias[i].at)) {
            return false;
        }
        for (uint32_t k = 0U; k < i; ++k) {
            const double holes = from_line(board.vias[i].at, board.vias[k].at, board.vias[k].at);
            if (holes < board.rule.via_drill + board.rule.hole_to_hole - 1.0) {
                return false;
            }
        }
    }
    return true;
}

/* Does other copper of the net touch the place between two tracks? The connection can then
 * have another part there, and the angle can be smaller. */
static bool is_junction(uint32_t second)
{
    const CpBoardPoint place = board.tracks[second].from;
    for (uint32_t i = 0U; i < board.scene.end_count; ++i) {
        if (space(place, place, 0.0, &board.ends[i].shape) < 1.0) {
            return true;
        }
    }
    for (uint32_t i = 0U; i < board.result.track_count; ++i) {
        const CpRouteTrack *track = &board.tracks[i];
        if (i + 1U != second && i != second
            && from_line(place, track->from, track->to) < track->width / 2.0) {
            return true;
        }
    }
    return false;
}

/* Two tracks of one connection meet at 135 degrees or more, so their directions have an
 * angle of 45 degrees or less. */
static bool corners_are_wide(void)
{
    bool wide = true;
    for (uint32_t i = 1U; i < board.result.track_count && wide; ++i) {
        const CpRouteTrack *first = &board.tracks[i - 1U];
        const CpRouteTrack *second = &board.tracks[i];
        const double ax = (double)first->to.x - first->from.x;
        const double ay = (double)first->to.y - first->from.y;
        const double bx = (double)second->to.x - second->from.x;
        const double by = (double)second->to.y - second->from.y;
        const bool next = first->layer == second->layer && first->to.x == second->from.x
            && first->to.y == second->from.y;
        const double cosine = (ax * bx + ay * by) / (hypot(ax, ay) * hypot(bx, by));
        wide = !next || cosine > 0.7071 || is_junction(i);
    }
    return wide;
}

/* ---- An own look at the connections -------------------------------------------------- */

/* Copper for the connections: an end, a track or a via. */
typedef struct {
    CpGeomShape shape;
    CpBoardPoint points[2];
    uint32_t layers;
} Copper;

static Copper copper[TEST_ENDS + TEST_TRACKS + TEST_VIAS];
static uint32_t parent[TEST_ENDS + TEST_TRACKS + TEST_VIAS];

static uint32_t root_of(uint32_t index)
{
    while (parent[index] != index) {
        index = parent[index];
    }
    return index;
}

/* A connection to copper of the scene must be as wide as a track. */
static bool overlap(const Copper *first, const Copper *second, bool scene)
{
    const double depth = scene ? board.rule.min_width / 2.0 - 2.0 : 1.0;
    if ((first->layers & second->layers) == 0U) {
        return false;
    }
    /* The first one is always a track or a via. */
    const CpGeomShape *line = &first->shape;
    const CpBoardPoint last = line->points[line->count - 1U];
    return space(line->points[0], last, line->radius, &second->shape) < -depth;
}

uint32_t connected_ends(uint32_t tracks, uint32_t vias)
{
    const uint32_t ends = board.scene.end_count;
    const uint32_t count = ends + tracks + vias;
    for (uint32_t i = 0U; i < count; ++i) {
        parent[i] = i;
        if (i < ends) {
            copper[i].shape = board.ends[i].shape;
            copper[i].layers = board.ends[i].layers;
            continue;
        }
        const bool track = i < ends + tracks;
        const CpRouteTrack *from = &board.tracks[track ? i - ends : 0U];
        copper[i].points[0] = track ? from->from : board.vias[i - ends - tracks].at;
        copper[i].points[1] = from->to;
        copper[i].layers = track ? 1U << from->layer : UINT32_MAX;
        copper[i].shape = (CpGeomShape){copper[i].points, track ? 2U : 1U,
                                        (track ? from->width : board.rule.via_size) / 2, false};
    }
    for (uint32_t i = 0U; i < count; ++i) {
        for (uint32_t k = 0U; k < i; ++k) {
            const bool same = i < ends && board.ends[i].group == board.ends[k].group;
            if (same || (i >= ends && overlap(&copper[i], &copper[k], k < ends))) {
                parent[root_of(i)] = root_of(k);
            }
        }
    }
    uint32_t connected = 0U;
    for (uint32_t i = 0U; i < ends; ++i) {
        connected += root_of(i) == root_of(0U) ? 1U : 0U;
    }
    return connected;
}

/* ---- An own search for a way -------------------------------------------------------- */

enum {
    FLOOD_STEP = 50 * UM,
    FLOOD_MORE = 36 * UM,
    FLOOD_SIDE = 241,
    FLOOD_LAYERS = 2,
    FLOOD_POINTS = FLOOD_SIDE * FLOOD_SIDE
};

static uint8_t flood[FLOOD_LAYERS][FLOOD_POINTS];
static uint32_t flood_queue[FLOOD_LAYERS * FLOOD_POINTS];

enum {
    CLOSED = 1,
    NO_VIA = 2,
    SEEN = 4
};

/* Close the points at which the smallest track or a via, with the additional distance, is
 * too near to an item. */
static CpBoardBox flood_boxes[TEST_ITEMS];

static bool is_far(CpBoardPoint place, const CpBoardBox *box)
{
    enum { MOST = 2 * MM };
    return place.x < box->min.x - MOST || place.x > box->max.x + MOST
        || place.y < box->min.y - MOST || place.y > box->max.y + MOST;
}

static void close_points(uint32_t point, CpBoardPoint place)
{
    const CpRouteTrack here = {place, place, board.rule.min_width, 0U};
    for (uint32_t i = 0U; i < board.scene.item_count; ++i) {
        CpRouteItem item = board.items[i];
        if (is_far(place, &flood_boxes[i])) {
            continue;
        }
        item.shape.radius += FLOOD_MORE;
        for (uint32_t layer = 0U; layer < board.scene.layer_count; ++layer) {
            CpRouteTrack track = here;
            track.layer = layer;
            if (!track_keeps(&track, &item)) {
                flood[layer][point] |= (uint8_t)CLOSED;
            }
            if (!via_keeps(place, &item)) {
                flood[layer][point] |= (uint8_t)NO_VIA;
            }
        }
    }
}

static uint32_t flood_add(uint32_t count, uint32_t layer, int32_t column, int32_t row)
{
    if (column < 0 || row < 0 || column >= FLOOD_SIDE || row >= FLOOD_SIDE) {
        return count;
    }
    const uint32_t point = (uint32_t)(row * FLOOD_SIDE + column);
    if ((flood[layer][point] & (CLOSED | SEEN)) != 0U) {
        return count;
    }
    flood[layer][point] |= (uint8_t)SEEN;
    flood_queue[count] = layer * FLOOD_POINTS + point;
    return count + 1U;
}

/* The middle of a small area, or the first point of a line. */
static CpBoardPoint middle_of(const CpGeomShape *shape)
{
    int64_t x = 0;
    int64_t y = 0;
    for (uint32_t i = 0U; i < shape->count; ++i) {
        x += shape->points[i].x;
        y += shape->points[i].y;
    }
    return shape->filled ? at((int32_t)(x / shape->count), (int32_t)(y / shape->count))
                         : shape->points[0];
}

static uint32_t flood_from(uint32_t end)
{
    uint32_t count = 0U;
    for (uint32_t i = 0U; i < board.scene.end_count; ++i) {
        const CpBoardPoint place = middle_of(&board.ends[i].shape);
        const int32_t column = (place.x + FLOOD_STEP / 2) / FLOOD_STEP;
        const int32_t row = (place.y + FLOOD_STEP / 2) / FLOOD_STEP;
        for (uint32_t layer = 0U; layer < board.scene.layer_count; ++layer) {
            if (root_of(i) == root_of(end) && (board.ends[i].layers >> layer & 1U) != 0U) {
                count = flood_add(count, layer, column, row);
            }
        }
    }
    for (uint32_t i = 0U; i < count; ++i) {
        const uint32_t layer = flood_queue[i] / FLOOD_POINTS;
        const uint32_t point = flood_queue[i] % FLOOD_POINTS;
        const int32_t column = (int32_t)(point % FLOOD_SIDE);
        const int32_t row = (int32_t)(point / FLOOD_SIDE);
        for (int32_t k = 0; k < 9; ++k) {
            count = flood_add(count, layer, column + k % 3 - 1, row + k / 3 - 1);
        }
        if (board.rule.via_size > 0 && (flood[layer][point] & NO_VIA) == 0U) {
            for (uint32_t k = 0U; k < board.scene.layer_count; ++k) {
                count = flood_add(count, k, column, row);
            }
        }
    }
    return count;
}

/* Is an end with another root on a point that the search reached? */
static bool flood_reached(uint32_t from)
{
    for (uint32_t i = 0U; i < board.scene.end_count; ++i) {
        const CpBoardPoint place = middle_of(&board.ends[i].shape);
        const int32_t column = (place.x + FLOOD_STEP / 2) / FLOOD_STEP;
        const int32_t row = (place.y + FLOOD_STEP / 2) / FLOOD_STEP;
        for (uint32_t layer = 0U; layer < board.scene.layer_count; ++layer) {
            if (root_of(i) != root_of(from) && (board.ends[i].layers >> layer & 1U) != 0U
                && (flood[layer][row * FLOOD_SIDE + column] & SEEN) != 0U) {
                return true;
            }
        }
    }
    return false;
}

bool no_way_is_real(void)
{
    (void)connected_ends(board.result.partial_track, board.result.partial_via);
    memset(flood, 0, sizeof flood);
    for (uint32_t i = 0U; i < board.scene.item_count; ++i) {
        (void)cp_geom_box(&board.items[i].shape, &flood_boxes[i]);
    }
    for (uint32_t i = 0U; i < FLOOD_POINTS; ++i) {
        close_points(i, at((int32_t)(i % FLOOD_SIDE) * FLOOD_STEP,
                           (int32_t)(i / FLOOD_SIDE) * FLOOD_STEP));
    }
    (void)flood_from(board.result.open_from);
    return !flood_reached(board.result.open_from);
}

bool are_connected(uint32_t first, uint32_t second)
{
    return root_of(first) == root_of(second);
}

bool result_is_correct(void)
{
    const CpRouteResult *result = &board.result;
    const CpRouteCopper all = {board.tracks, result->track_count, board.vias, result->via_count};
    const bool is_empty = result->track_count + result->via_count == 0U;
    CpRouteCheck check = {0};
    if (board.outcome == CP_ROUTE_REFUSED || result->outcome != board.outcome
        || !copper_is_correct() || !corners_are_wide()
        /* A route without copper is not measured. */
        || cp_route_check(&board.scene, &board.rule, &all, &check) == is_empty
        || check.fault != (is_empty ? CP_ROUTE_FAULT_NOT_CHECKED : CP_ROUTE_FAULT_NONE)) {
        return false;
    }
    const uint32_t connected = connected_ends(result->partial_track, result->partial_via);
    if (board.outcome == CP_ROUTE_COMPLETE) {
        return result->missing == 0U && result->reason == CP_ROUTE_REASON_NONE
            && connected == board.scene.end_count && result->partial_track == result->track_count;
    }
    return result->missing > 0U && result->missing <= result->connections
        && result->reason != CP_ROUTE_REASON_NONE
        /* A list is known, full, or empty. Only a rule without a layer has no object. */
        && result->blockers_known == (!result->more_blockers
               && (result->blocker_count > 0U || result->reason == CP_ROUTE_NO_LAYER))
        && (!result->more_blockers || result->blocker_count == (uint32_t)CP_ROUTE_MAX_BLOCKERS)
        && result->reason != CP_ROUTE_CHECK_FAILED && connected < board.scene.end_count;
}
