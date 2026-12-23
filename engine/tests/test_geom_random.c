/* Random copper with a second calculation.
 *
 * Each layer is a grid of rooms with walls between them, and some walls have a
 * gate. Two rooms are larger than each gate, so these values follow from the
 * plan without geometry:
 *   - the pieces and the holes, from the number of rooms and gates
 *   - the area
 *   - the neck, which is the best of the narrowest gates or links
 * The shortest path comes from a search between all corners of the gates. The
 * shapes go into the mesh in a random order, cut into parts that overlap. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "geom_testing.h"

enum {
    SIDE_MAX = 4,
    ROOMS = SIDE_MAX * SIDE_MAX,
    GATES = 2 * SIDE_MAX * (SIDE_MAX - 1),
    LAYERS = 3,
    RECTS = ROOMS + GATES,
    LINKS = 6,
    LAYER_NODES = 4 * GATES + LINKS + 2,
    NODES = LAYERS * LAYER_NODES,
    SHAPES = 4 * RECTS,
    BOARDS = 400,
    QUERIES = 3,
    /* All plan sizes are a multiple of 65 nm. Then the turned coordinates are
     * whole numbers, and no result has an error of rounding. */
    UNIT = 65,
    ROOM = 20000,
    WALL_MIN = 1000,
    GATE_MIN = 500,
    GATE_MAX = 12000
};

static const double no_way = 1e30;

typedef struct {
    int32_t left;
    int32_t low;
    int32_t right;
    int32_t high;
} Rect;

typedef struct {
    int32_t rooms[2];
    int32_t width;
    Rect rect;
} Gate;

/* A layer of the plan. exists is false for a room without copper. */
typedef struct {
    bool exists[ROOMS];
    Gate gates[GATES];
    int32_t gate_count;
} Floor;

typedef struct {
    double x;
    double y;
    int32_t layer;
    int32_t link;
} Node;

/* A turn by x = (a, -b) / c and y = (b, a) / c. */
typedef struct {
    int32_t a;
    int32_t b;
    int32_t c;
} Turn;

typedef struct {
    Floor floors[LAYERS];
    int32_t side;
    int32_t layers;
    int32_t pitch;
    int32_t link_rooms[LINKS];
    int32_t link_widths[LINKS];
    int32_t links;
    Turn turn;
} Plan;

static Plan plan;
static Node nodes[NODES];
static int32_t node_count = 0;
static double reached[NODES];
static bool finished[NODES];
static CpBoardPoint corners[SHAPES][4];
static CpGeomShape shapes[SHAPES];
static uint32_t shape_count = 0U;
static uint32_t state = 1U;

/* A fixed sequence, the same on each machine. */
static int32_t pick(int32_t low, int32_t high)
{
    state = state * 1664525U + 1013904223U;
    return low + (int32_t)((state >> 8U) % (uint32_t)(high - low + 1));
}

/* ---- Plan ------------------------------------------------------------------ */

static Rect room_rect(int32_t room)
{
    int32_t x = (room % plan.side) * plan.pitch;
    int32_t y = (room / plan.side) * plan.pitch;
    Rect rect = {x, y, x + ROOM, y + ROOM};
    return rect;
}

static void add_gate(Floor *floor, int32_t room, bool up)
{
    Gate *gate = &floor->gates[floor->gate_count];
    int32_t next = up ? room + plan.side : room + 1;
    const Rect here = room_rect(room);
    const Rect there = room_rect(next);
    if (!floor->exists[room] || !floor->exists[next] || pick(0, 9) < 4) {
        return;
    }
    gate->rooms[0] = room;
    gate->rooms[1] = next;
    gate->width = pick(GATE_MIN, GATE_MAX);
    int32_t start = pick(0, ROOM - gate->width);
    const Rect upright = {here.left + start, here.high, here.left + start + gate->width,
                          there.low};
    const Rect flat = {here.right, here.low + start, there.left,
                       here.low + start + gate->width};
    gate->rect = up ? upright : flat;
    floor->gate_count++;
}

static void make_plan(void)
{
    static const Turn turns[4] = {{1, 0, 1}, {3, 4, 5}, {-5, 12, 13}, {0, -1, 1}};
    plan.side = pick(2, SIDE_MAX);
    plan.layers = pick(1, LAYERS);
    plan.pitch = ROOM + pick(WALL_MIN, 4 * WALL_MIN);
    plan.turn = turns[pick(0, 3)];
    for (int32_t i = 0; i < plan.layers; ++i) {
        Floor *floor = &plan.floors[i];
        floor->gate_count = 0;
        for (int32_t room = 0; room < plan.side * plan.side; ++room) {
            floor->exists[room] = (bool)(pick(0, 9) > 0);
        }
        for (int32_t room = 0; room < plan.side * plan.side; ++room) {
            if (room % plan.side + 1 < plan.side) {
                add_gate(floor, room, false);
            }
            if (room / plan.side + 1 < plan.side) {
                add_gate(floor, room, true);
            }
        }
    }
    plan.links = plan.layers > 1 ? pick(1, LINKS) : 0;
    for (int32_t i = 0; i < plan.links; ++i) {
        plan.link_rooms[i] = pick(0, plan.side * plan.side - 1);
        plan.link_widths[i] = pick(0, 2) == 0 ? INT32_MAX : pick(GATE_MIN, GATE_MAX);
    }
}

/* ---- Copper ---------------------------------------------------------------- */

static CpBoardPoint turned(int32_t x, int32_t y)
{
    CpBoardPoint point = {
        UNIT / plan.turn.c * (plan.turn.a * x - plan.turn.b * y),
        UNIT / plan.turn.c * (plan.turn.b * x + plan.turn.a * y)
    };
    return point;
}

static CpBoardPoint center_of(int32_t room)
{
    const Rect rect = room_rect(room);
    return turned((rect.left + rect.right) / 2, (rect.low + rect.high) / 2);
}

static void add_rect(Rect rect)
{
    int32_t x[4] = {rect.left, rect.right, rect.right, rect.left};
    int32_t y[4] = {rect.low, rect.low, rect.high, rect.high};
    int32_t first = pick(0, 3);
    bool back = (bool)(pick(0, 1) == 1);
    for (int32_t i = 0; i < 4; ++i) {
        int32_t corner = (first + (back ? 3 * i : i)) % 4;
        corners[shape_count][i] = turned(x[corner], y[corner]);
    }
    const CpGeomShape shape = {corners[shape_count], 4U, 0, true};
    shapes[shape_count] = shape;
    shape_count++;
}

/* Cut some rectangles into two parts that overlap or only touch. */
static void add_parts(Rect rect)
{
    Rect first = rect;
    Rect second = rect;
    int32_t kind = pick(0, 3);
    if (kind == 1) {
        first.right = pick(rect.left + 1, rect.right);
        second.left = pick(rect.left, first.right - (first.right == rect.right ? 1 : 0));
    } else if (kind == 2) {
        first.high = pick(rect.low + 1, rect.high);
        second.low = pick(rect.low, first.high - (first.high == rect.high ? 1 : 0));
    }
    add_rect(first);
    if (kind > 0) {
        add_rect(second);
    }
}

static CpGeomStatus make_layer(const Floor *floor)
{
    shape_count = 0U;
    for (int32_t i = 0; i < plan.side * plan.side; ++i) {
        if (floor->exists[i]) {
            add_parts(room_rect(i));
        }
    }
    for (int32_t i = 0; i < floor->gate_count; ++i) {
        add_parts(floor->gates[i].rect);
    }
    for (uint32_t i = 0U; i < shape_count; ++i) {
        uint32_t other = (uint32_t)pick((int32_t)i, (int32_t)shape_count - 1);
        const CpGeomShape shape = shapes[i];
        shapes[i] = shapes[other];
        shapes[other] = shape;
    }
    return board_layer(shapes, shape_count);
}

/* ---- Second calculation ---------------------------------------------------- */

/* The part of the line from t = 0 to t = 1 that is in the rectangle. */
static bool clip(const Rect *rect, const Node *from, const Node *to, double range[2])
{
    const double start[2] = {from->x, from->y};
    const double step[2] = {to->x - from->x, to->y - from->y};
    const double low[2] = {(double)rect->left, (double)rect->low};
    const double high[2] = {(double)rect->right, (double)rect->high};
    range[0] = 0.0;
    range[1] = 1.0;
    for (int i = 0; i < 2; ++i) {
        if (fabs(step[i]) < 1e-9) {
            if (start[i] < low[i] || start[i] > high[i]) {
                return false;
            }
            continue;
        }
        double first = (low[i] - start[i]) / step[i];
        double last = (high[i] - start[i]) / step[i];
        range[0] = fmax(range[0], fmin(first, last));
        range[1] = fmin(range[1], fmax(first, last));
    }
    return (bool)(range[0] <= range[1]);
}

/* The complete line is on copper: go from rectangle to rectangle. */
static bool sees(const Node *from, const Node *to)
{
    static const double small = 1e-9;
    const Floor *floor = &plan.floors[from->layer];
    double end = 0.0;
    for (int32_t i = 0; i < RECTS && end < 1.0 - small; ++i) {
        double best = end;
        for (int32_t j = 0; j < plan.side * plan.side + floor->gate_count; ++j) {
            int32_t room = j < plan.side * plan.side ? j : -1;
            const Rect rect = room >= 0 ? room_rect(room)
                : floor->gates[j - plan.side * plan.side].rect;
            double range[2] = {0.0, 0.0};
            if ((room < 0 || floor->exists[room]) && clip(&rect, from, to, range)
                && range[0] <= end + small && range[1] > best) {
                best = range[1];
            }
        }
        if (best <= end) {
            return false;
        }
        end = best;
    }
    return (bool)(end >= 1.0 - small);
}

static void add_node(double x, double y, int32_t layer, int32_t link)
{
    const Node node = {x, y, layer, link};
    nodes[node_count] = node;
    node_count++;
}

static void add_room_node(int32_t room, int32_t layer, int32_t link)
{
    const Rect rect = room_rect(room);
    add_node(0.5 * (double)(rect.left + rect.right), 0.5 * (double)(rect.low + rect.high),
             layer, link);
}

static void make_nodes(void)
{
    node_count = 0;
    for (int32_t layer = 0; layer < plan.layers; ++layer) {
        const Floor *floor = &plan.floors[layer];
        for (int32_t i = 0; i < floor->gate_count; ++i) {
            const Rect rect = floor->gates[i].rect;
            add_node((double)rect.left, (double)rect.low, layer, -1);
            add_node((double)rect.right, (double)rect.low, layer, -1);
            add_node((double)rect.right, (double)rect.high, layer, -1);
            add_node((double)rect.left, (double)rect.high, layer, -1);
        }
        for (int32_t i = 0; i < plan.links; ++i) {
            if (floor->exists[plan.link_rooms[i]]) {
                add_room_node(plan.link_rooms[i], layer, i);
            }
        }
    }
}

/* Two rooms on two layers. */
typedef struct {
    int32_t rooms[2];
    int32_t layers[2];
} Query;

/* The length of the shortest path, or no_way. */
static double path_length(const Query *query)
{
    int32_t count = node_count;
    add_room_node(query->rooms[0], query->layers[0], -1);
    add_room_node(query->rooms[1], query->layers[1], -1);
    for (int32_t i = 0; i < node_count; ++i) {
        reached[i] = no_way;
        finished[i] = false;
    }
    reached[count] = 0.0;
    for (int32_t round = 0; round < node_count; ++round) {
        int32_t best = -1;
        for (int32_t i = 0; i < node_count; ++i) {
            best = !finished[i] && (best < 0 || reached[i] < reached[best]) ? i : best;
        }
        finished[best] = true;
        if (best == count + 1 || reached[best] >= no_way) {
            break;
        }
        for (int32_t i = 0; i < node_count; ++i) {
            const Node *from = &nodes[best];
            const Node *to = &nodes[i];
            double step = no_way;
            if (!finished[i] && from->layer == to->layer) {
                double length = hypot(to->x - from->x, to->y - from->y);
                step = reached[best] + length < reached[i] && sees(from, to) ? length : no_way;
            } else if (from->link >= 0 && from->link == to->link) {
                step = (double)(1000000 * abs(from->layer - to->layer)) / (double)UNIT;
            }
            reached[i] = fmin(reached[i], reached[best] + step);
        }
    }
    node_count = count;
    return reached[count + 1];
}

static bool raise_to(int32_t *value, int32_t limit)
{
    bool more = (bool)(limit > *value);
    *value = more ? limit : *value;
    return more;
}

static int32_t smaller(int32_t first, int32_t second)
{
    return first < second ? first : second;
}

/* The widest way between the rooms: 0 for none, INT32_MAX for no limit. */
static int32_t widest_way(const Query *query)
{
    static int32_t wide[LAYERS][ROOMS];
    bool more = true;
    for (int32_t i = 0; i < LAYERS * ROOMS; ++i) {
        wide[i / ROOMS][i % ROOMS] = 0;
    }
    wide[query->layers[0]][query->rooms[0]] = INT32_MAX;
    for (int32_t round = 0; more && round < LAYERS * ROOMS; ++round) {
        more = false;
        for (int32_t layer = 0; layer < plan.layers; ++layer) {
            for (int32_t i = 0; i < plan.floors[layer].gate_count; ++i) {
                const Gate *gate = &plan.floors[layer].gates[i];
                int32_t *one = &wide[layer][gate->rooms[0]];
                int32_t *two = &wide[layer][gate->rooms[1]];
                more = raise_to(one, smaller(*two, gate->width)) || more;
                more = raise_to(two, smaller(*one, gate->width)) || more;
            }
        }
        for (int32_t i = 0; i < plan.links * LAYERS * LAYERS; ++i) {
            int32_t link = i / (LAYERS * LAYERS);
            int32_t room = plan.link_rooms[link];
            int32_t from = i / LAYERS % LAYERS;
            int32_t to = i % LAYERS;
            if (from < plan.layers && to < plan.layers && plan.floors[from].exists[room]
                && plan.floors[to].exists[room]) {
                more = raise_to(&wide[to][room],
                    smaller(wide[from][room], plan.link_widths[link])) || more;
            }
        }
    }
    return wide[query->layers[1]][query->rooms[1]];
}

/* ---- Compare --------------------------------------------------------------- */

static void compare_layer(int32_t layer)
{
    const Floor *floor = &plan.floors[layer];
    const CpGeomMesh *mesh = &board.layers[layer];
    int32_t names[ROOMS];
    int32_t rooms = 0;
    int32_t joins = 0;
    int64_t area = 0;
    for (int32_t i = 0; i < plan.side * plan.side; ++i) {
        names[i] = i;
        rooms += floor->exists[i] ? 1 : 0;
        area += floor->exists[i] ? (int64_t)ROOM * ROOM : 0;
    }
    for (int32_t i = 0; i < floor->gate_count; ++i) {
        const Gate *gate = &floor->gates[i];
        int32_t old = names[gate->rooms[0]];
        int32_t name = names[gate->rooms[1]];
        joins += old != name ? 1 : 0;
        for (int32_t j = 0; j < plan.side * plan.side; ++j) {
            names[j] = names[j] == old ? name : names[j];
        }
        area += (int64_t)gate->width * (plan.pitch - ROOM);
    }
    CHECK(mesh->piece_count == (uint32_t)(rooms - joins), "the number of pieces");
    CHECK(mesh->hole_count == (uint32_t)(floor->gate_count - joins), "the number of holes");
    CHECK(mesh->area == area * UNIT * UNIT, "the area");
}

static void compare_way(const Query *query)
{
    const CpGeomPort from = {
        .at = center_of(query->rooms[0]), .layer = (uint32_t)query->layers[0]};
    const CpGeomPort to = {
        .at = center_of(query->rooms[1]), .layer = (uint32_t)query->layers[1]};
    const CpGeomEnds ends = {&from, 1U, &to, 1U};
    CpGeomPath path = {.stops = board.stops, .stop_capacity = TEST_STOPS};
    CpGeomNeck neck = {.width = -1};
    CpGeomStatus found = cp_geom_path(&board.net, &ends, &path);
    CpGeomStatus wide = cp_geom_neck(&board.net, &ends, &neck);
    if (!plan.floors[query->layers[0]].exists[query->rooms[0]]
        || !plan.floors[query->layers[1]].exists[query->rooms[1]]) {
        CHECK(found == CP_GEOM_OFF_COPPER && wide == CP_GEOM_OFF_COPPER, "a missing room");
        return;
    }
    double length = path_length(query);
    int32_t width = widest_way(query);
    CpGeomStatus expected = length < no_way ? CP_GEOM_OK : CP_GEOM_NOT_CONNECTED;
    CHECK(found == expected && wide == expected && (width > 0) == (length < no_way),
        "the connection");
    if (expected == CP_GEOM_OK) {
        CHECK(fabs((double)path.length - length * (double)UNIT) <= 1.0, "the shortest path");
        /* Without a gate and a limit, the copper of a room is the neck. Two gates
         * can make the circle a little larger. */
        CHECK((width == INT32_MAX ? neck.width >= (int64_t)ROOM * UNIT - 4
                                                   : neck.width == (int64_t)width * UNIT),
              "the width of the neck");
    }
}

static void test_board(void)
{
    make_plan();
    board_reset();
    for (int32_t i = 0; i < plan.layers; ++i) {
        CHECK(make_layer(&plan.floors[i]) == CP_GEOM_OK, "a layer");
        compare_layer(i);
    }
    for (int32_t i = 0; i < plan.links; ++i) {
        int32_t width = plan.link_widths[i];
        board_link(center_of(plan.link_rooms[i]), (1U << (uint32_t)plan.layers) - 1U,
                   width == INT32_MAX ? width : width * UNIT);
    }
    CHECK(board_net() == CP_GEOM_OK, "the net");
    make_nodes();
    for (int32_t i = 0; i < QUERIES; ++i) {
        const Query query = {
            {pick(0, plan.side * plan.side - 1), pick(0, plan.side * plan.side - 1)},
            {pick(0, plan.layers - 1), pick(0, plan.layers - 1)}
        };
        compare_way(&query);
    }
}

void test_random_copper(void)
{
    for (uint32_t seed = 1U; seed <= (uint32_t)BOARDS; ++seed) {
        int before = test_failures();
        state = seed;
        test_board();
        if (test_failures() != before) {
            printf("FAIL random copper with seed %u\n", (unsigned)seed);
        }
    }
}
