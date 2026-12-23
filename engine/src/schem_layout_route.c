#include "schem_layout_route.h"
#include "text.h"

/* A search for the cheapest wire on the drawing grid. A cell is one grid point.
 * The search knows most of the drawing rules, and cp_layout_check has the last
 * word: a wire that it refuses is removed again. */

enum {
    MARGIN = 8,
    MAX_CELLS = 131072,
    MAX_OWN = 1024,
    MAX_POINTS = 32,
    BUCKETS = 64,
    FIRST_PART = 64,
    COST_STEP = 1,
    COST_BEND = 8,
    COST_CROSS = 30,
    COST_NEAR = 1,
    /* A new wire on a wire of the net: the short wire of a pin has its name at
     * the end, so the end is the best place. */
    COST_JOINT = 4,
    COST_STUB = 24,
    WALL_RIGHT = 1,
    WALL_DOWN = 2,
    NEAR = 4,
    ANCHOR = 8,
    STUB = 16
};

typedef enum {
    CELL_FREE = 0,
    /* A wire of another net: a new wire can only go through it, in the
     * direction of the name. */
    CELL_CROSS_FLAT,
    CELL_CROSS_STEEP,
    CELL_BLOCKED,
    CELL_SOURCE,
    CELL_TARGET
} CellKind;

typedef struct {
    int64_t x;
    int64_t y;
} Point;

/* A state is a cell and the direction of the wire that comes to it: flat is 0
 * and steep is 1. The states with one cost are a list, and the lists are in a
 * ring, because one step costs less than the ring is long. */
typedef struct {
    const CpSchematic *design;
    size_t sheet;
    CpLayout *layout;
    size_t net;
    bool labels;
    CpLayoutObstacles obstacles;
    CpLayout saved;
    int64_t left;
    int64_t top;
    int width;
    int height;
    unsigned char kinds[MAX_CELLS];
    unsigned char marks[MAX_CELLS];
    unsigned char arms[MAX_CELLS];
    int cost[2 * MAX_CELLS];
    int from[2 * MAX_CELLS];
    int next[2 * MAX_CELLS];
    int previous[2 * MAX_CELLS];
    int heads[BUCKETS];
    /* The wires of the net, and true for those of the first piece: the piece of
     * the wire number seed. */
    size_t own[MAX_OWN];
    bool first[MAX_OWN];
    size_t own_count;
    size_t seed;
    Point points[MAX_POINTS];
    size_t point_count;
} Router;

/* Too large for the stack. One process runs one command. */
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
static Router router_state;

/* Copies */

void cp_layout_copy(CpLayout *to, const CpLayout *from)
{
    cp_layout_start(to, 0U);
    to->paper = from->paper;
    to->paper_width = from->paper_width;
    to->paper_height = from->paper_height;
    to->frame = from->frame;
    (void)cp_layout_append(to, from);
}

static bool has_space(const CpLayout *to, const CpLayout *from)
{
    return (bool)(from->item_count <= CP_LAYOUT_MAX_ITEMS - to->item_count
        && from->wire_count <= CP_LAYOUT_MAX_WIRES - to->wire_count
        && from->junction_count <= CP_LAYOUT_MAX_WIRES - to->junction_count
        && from->no_connect_count
            <= CP_LAYOUT_MAX_LABELS - to->no_connect_count
        && from->label_count <= CP_LAYOUT_MAX_LABELS - to->label_count);
}

bool cp_layout_append(CpLayout *to, const CpLayout *from)
{
    const size_t base = to->item_count;
    if (!has_space(to, from)) {
        return false;
    }
    for (size_t i = 0U; i < from->item_count; ++i) {
        to->items[to->item_count++] = from->items[i];
    }
    for (size_t i = 0U; i < from->wire_count; ++i) {
        to->wires[to->wire_count] = from->wires[i];
        to->wires[to->wire_count++].owner.item += base;
    }
    for (size_t i = 0U; i < from->junction_count; ++i) {
        to->junctions[to->junction_count] = from->junctions[i];
        to->junctions[to->junction_count++].owner.item += base;
    }
    for (size_t i = 0U; i < from->no_connect_count; ++i) {
        to->no_connects[to->no_connect_count] = from->no_connects[i];
        to->no_connects[to->no_connect_count++].owner.item += base;
    }
    for (size_t i = 0U; i < from->label_count; ++i) {
        to->labels[to->label_count] = from->labels[i];
        to->labels[to->label_count++].owner.item += base;
    }
    return true;
}

/* Wires of the net */

static CpSchemBox box_of(const CpLayoutWire *w)
{
    const CpSchemBox box = {w->x1 < w->x2 ? w->x1 : w->x2,
        w->y1 < w->y2 ? w->y1 : w->y2, w->x1 < w->x2 ? w->x2 : w->x1,
        w->y1 < w->y2 ? w->y2 : w->y1};
    return box;
}

static bool meet(const CpSchemBox *a, const CpSchemBox *b)
{
    return (bool)(a->left <= b->right && b->left <= a->right
                  && a->top <= b->bottom && b->top <= a->bottom);
}

static bool holds(const CpSchemBox *box, const Point *p)
{
    return (bool)(p->x >= box->left && p->x <= box->right && p->y >= box->top
                  && p->y <= box->bottom);
}

static bool load_wires(Router *r)
{
    r->own_count = 0U;
    for (size_t i = 0U; i < r->layout->wire_count; ++i) {
        if (cp_layout_owner_net(r->design, r->sheet, r->layout,
                &r->layout->wires[i].owner) != (int)r->net) {
            continue;
        }
        if (r->own_count >= (size_t)MAX_OWN) {
            return false;
        }
        r->own[r->own_count] = i;
        r->first[r->own_count] = (bool)(r->own_count == r->seed);
        r->own_count++;
    }
    return (bool)(r->own_count > 0U);
}

/* Add the wire to the first piece if it touches it. */
static bool join_wire(Router *r, size_t index)
{
    const CpSchemBox box = box_of(&r->layout->wires[r->own[index]]);
    for (size_t i = 0U; i < r->own_count && !r->first[index]; ++i) {
        const CpSchemBox other = box_of(&r->layout->wires[r->own[i]]);
        if (r->first[i] && meet(&box, &other)) {
            r->first[index] = true;
            return true;
        }
    }
    return false;
}

/* Find the first piece. True if it has all wires. */
static bool find_piece(Router *r)
{
    bool more = true;
    while (more) {
        more = false;
        for (size_t i = 0U; i < r->own_count; ++i) {
            more = (bool)(join_wire(r, i) || more);
        }
    }
    size_t i = 0U;
    while (i < r->own_count && r->first[i]) {
        i++;
    }
    return (bool)(i == r->own_count);
}

/* Grid */

static int64_t floor_grid(int64_t value)
{
    int64_t steps = value / CP_LAYOUT_GRID;
    return (steps * CP_LAYOUT_GRID > value ? steps - 1 : steps)
        * CP_LAYOUT_GRID;
}

static void include(CpSchemBox *all, const CpSchemBox *box)
{
    all->left = box->left < all->left ? box->left : all->left;
    all->top = box->top < all->top ? box->top : all->top;
    all->right = box->right > all->right ? box->right : all->right;
    all->bottom = box->bottom > all->bottom ? box->bottom : all->bottom;
}

static bool set_grid(Router *r)
{
    CpSchemBox all = box_of(&r->layout->wires[r->own[0]]);
    for (size_t i = 0U; i < r->layout->wire_count; ++i) {
        const CpSchemBox box = box_of(&r->layout->wires[i]);
        include(&all, &box);
    }
    for (size_t i = 0U; i < r->obstacles.area_count; ++i) {
        include(&all, &r->obstacles.areas[i]);
    }
    const int64_t margin = (int64_t)MARGIN * CP_LAYOUT_GRID;
    r->left = floor_grid(all.left - margin);
    r->top = floor_grid(all.top - margin);
    const int64_t width = (all.right - r->left + margin) / CP_LAYOUT_GRID + 1;
    const int64_t height = (all.bottom - r->top + margin) / CP_LAYOUT_GRID + 1;
    if (width > MAX_CELLS || height > MAX_CELLS
        || width * height > MAX_CELLS) {
        return false;
    }
    r->width = (int)width;
    r->height = (int)height;
    for (size_t i = 0U; i < (size_t)(width * height); ++i) {
        r->kinds[i] = (unsigned char)CELL_FREE;
        r->marks[i] = 0U;
        r->arms[i] = 0U;
    }
    return true;
}

/* The cell of a point, or -1 for a point that is not on the grid. */
static int cell_of(const Router *r, int64_t x, int64_t y) // NOLINT(bugprone-easily-swappable-parameters)
{
    const int64_t dx = x - r->left;
    const int64_t dy = y - r->top;
    if (dx < 0 || dy < 0 || dx % CP_LAYOUT_GRID != 0
        || dy % CP_LAYOUT_GRID != 0 || dx / CP_LAYOUT_GRID >= r->width
        || dy / CP_LAYOUT_GRID >= r->height) {
        return -1;
    }
    return (int)(dy / CP_LAYOUT_GRID * r->width + dx / CP_LAYOUT_GRID);
}

/* The first and the last grid line of a range. strict leaves out the limits. */
static void lines(int64_t low, int64_t high, bool strict, int64_t out[2]) // NOLINT(bugprone-easily-swappable-parameters)
{
    out[0] = floor_grid(low);
    out[0] += out[0] < low || (strict && out[0] == low) ? CP_LAYOUT_GRID : 0;
    out[1] = floor_grid(high);
    out[1] -= strict && out[1] == high ? CP_LAYOUT_GRID : 0;
}

static void add_mark(Router *r, int64_t x, int64_t y, int mark) // NOLINT(bugprone-easily-swappable-parameters)
{
    const int cell = cell_of(r, x, y);
    if (cell >= 0) {
        r->marks[cell] = (unsigned char)(r->marks[cell] | (unsigned)mark);
    }
}

/* Mark the grid points in the box. */
static void mark_box(Router *r, const CpSchemBox *box, bool strict, int mark)
{
    int64_t x[2];
    int64_t y[2];
    lines(box->left, box->right, strict, x);
    lines(box->top, box->bottom, strict, y);
    for (int64_t cy = y[0]; cy <= y[1]; cy += CP_LAYOUT_GRID) {
        for (int64_t cx = x[0]; cx <= x[1]; cx += CP_LAYOUT_GRID) {
            add_mark(r, cx, cy, mark);
        }
    }
}

/* A wire between two cells must not go through the inside of the area. It also
 * does not follow the edge of a body, because it looks like a part of it. */
static void add_area(Router *r, const CpSchemBox *area, bool body)
{
    const int64_t grid = CP_LAYOUT_GRID;
    const CpSchemBox flat = {area->left - grid, area->top, area->right,
                             area->bottom};
    const CpSchemBox steep = {area->left, area->top - grid, area->right,
                              area->bottom};
    const CpSchemBox near = {area->left - grid, area->top - grid,
                             area->right + grid, area->bottom + grid};
    mark_box(r, &flat, !body, WALL_RIGHT);
    mark_box(r, &steep, !body, WALL_DOWN);
    mark_box(r, &near, true, NEAR);
}

static void block(Router *r, int64_t x, int64_t y) // NOLINT(bugprone-easily-swappable-parameters)
{
    const int cell = cell_of(r, x, y);
    if (cell >= 0) {
        r->kinds[cell] = (unsigned char)CELL_BLOCKED;
    }
}

/* The cells of one wire. False if it is not on the grid. */
static bool cells_of(const Router *r, const CpLayoutWire *w, int cells[2], // NOLINT(bugprone-easily-swappable-parameters)
                     int *step)
{
    const CpSchemBox box = box_of(w);
    cells[0] = cell_of(r, box.left, box.top);
    cells[1] = cell_of(r, box.right, box.bottom);
    *step = box.top == box.bottom ? 1 : r->width;
    return (bool)(cells[0] >= 0 && cells[1] >= 0
                  && (box.top == box.bottom || box.left == box.right));
}

/* The number of wires that leave each cell of the net. */
static bool add_own(Router *r, size_t index)
{
    const CpLayoutWire *w = &r->layout->wires[r->own[index]];
    int ends[2];
    int step = 1;
    if (!cells_of(r, w, ends, &step)) {
        return false;
    }
    for (int cell = ends[0]; cell <= ends[1]; cell += step) {
        r->arms[cell] = (unsigned char)(r->arms[cell]
            + (cell == ends[0] || cell == ends[1] ? 1U : 2U));
        r->kinds[cell] = (unsigned char)(r->arms[cell] > 2U ? CELL_BLOCKED
            : r->first[index] ? CELL_SOURCE : CELL_TARGET);
    }
    return true;
}

/* A wire of another net. Its ends and the wires that it crosses are blocked. */
static void add_other(Router *r, const CpLayoutWire *w)
{
    int ends[2];
    int step = 1;
    if (!cells_of(r, w, ends, &step)) {
        return;
    }
    const int side = step == 1 ? r->width : 1;
    const CellKind cross = step == 1 ? CELL_CROSS_STEEP : CELL_CROSS_FLAT;
    for (int cell = ends[0]; cell <= ends[1]; cell += step) {
        const bool end = (bool)(cell == ends[0] || cell == ends[1]);
        const bool free = (bool)(r->kinds[cell] == (unsigned char)CELL_FREE);
        r->kinds[cell] = (unsigned char)(end || !free ? CELL_BLOCKED : cross);
        r->marks[cell - side] = (unsigned char)(r->marks[cell - side]
                                                | (unsigned)NEAR);
        r->marks[cell + side] = (unsigned char)(r->marks[cell + side]
                                                | (unsigned)NEAR);
    }
}

/* The short flat wires of the pins. */
static void add_stubs(Router *r, size_t index)
{
    const CpSchemBox box = box_of(&r->layout->wires[r->own[index]]);
    size_t i = 0U;
    while (i < r->obstacles.pin_count
           && !(r->obstacles.pins[i].y == box.top
                && (r->obstacles.pins[i].x == box.left
                    || r->obstacles.pins[i].x == box.right))) {
        i++;
    }
    for (int64_t x = box.left; i < r->obstacles.pin_count
         && box.top == box.bottom && x <= box.right; x += CP_LAYOUT_GRID) {
        add_mark(r, x, box.top, STUB);
    }
}

static bool is_own(const Router *r, size_t wire)
{
    size_t i = 0U;
    while (i < r->own_count && r->own[i] != wire) {
        i++;
    }
    return (bool)(i < r->own_count);
}

static void add_points(Router *r)
{
    const CpLayout *l = r->layout;
    const CpLayoutObstacles *o = &r->obstacles;
    for (size_t i = 0U; i < o->pin_count; ++i) {
        block(r, o->pins[i].x, o->pins[i].y);
    }
    for (size_t i = 0U; i < l->junction_count; ++i) {
        block(r, l->junctions[i].x, l->junctions[i].y);
    }
    for (size_t i = 0U; i < l->label_count; ++i) {
        const CpLayoutLabel *label = &l->labels[i];
        if (label->net != r->net || label->port) {
            block(r, label->x, label->y);
        } else {
            add_mark(r, label->x, label->y, ANCHOR);
        }
    }
}

static bool fill_grid(Router *r)
{
    const CpLayout *l = r->layout;
    if (!cp_layout_obstacles(r->design, r->sheet, l, &r->obstacles)
        || !set_grid(r)) {
        return false;
    }
    for (size_t i = 0U; i < r->obstacles.area_count; ++i) {
        const size_t label = i - r->obstacles.labels;
        const bool name = (bool)(i >= r->obstacles.labels
            && label < l->label_count && l->labels[label].net == r->net
            && !l->labels[label].port);
        if (!name || r->labels) {
            add_area(r, &r->obstacles.areas[i], r->obstacles.bodies[i]);
        }
    }
    for (size_t i = 0U; i < r->own_count; ++i) {
        if (!add_own(r, i)) {
            return false;
        }
        add_stubs(r, i);
    }
    for (size_t i = 0U; i < l->wire_count; ++i) {
        if (!is_own(r, i)) {
            add_other(r, &l->wires[i]);
        }
    }
    add_points(r);
    return true;
}

/* Search */

static void unlink_state(Router *r, int state)
{
    const int next = r->next[state];
    const int previous = r->previous[state];
    if (next >= 0) {
        r->previous[next] = previous;
    }
    if (previous >= 0) {
        r->next[previous] = next;
    } else {
        r->heads[r->cost[state] % BUCKETS] = next;
    }
}

static void offer(Router *r, int state, int cost, int from) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (r->cost[state] >= 0) {
        if (r->cost[state] <= cost) {
            return;
        }
        unlink_state(r, state);
    }
    int *head = &r->heads[cost % BUCKETS];
    r->cost[state] = cost;
    r->from[state] = from;
    r->previous[state] = -1;
    r->next[state] = *head;
    if (*head >= 0) {
        r->previous[*head] = state;
    }
    *head = state;
}

static bool can_enter(const Router *r, int cell, int direction) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CellKind kind = (CellKind)r->kinds[cell];
    return (bool)(kind == CELL_FREE || kind == CELL_TARGET
                  || (kind == CELL_CROSS_FLAT && direction == 0)
                  || (kind == CELL_CROSS_STEEP && direction == 1));
}

/* The cost to leave a wire of the net, or to come to it. */
static int joint_cost(const Router *r, int cell)
{
    const unsigned marks = r->marks[cell];
    return (marks & (unsigned)ANCHOR) != 0U ? 0
        : (marks & (unsigned)STUB) != 0U ? COST_STUB : COST_JOINT;
}

static int step_cost(const Router *r, int cell)
{
    const CellKind kind = (CellKind)r->kinds[cell];
    int cost = COST_STEP;
    if (kind == CELL_TARGET) {
        return cost + joint_cost(r, cell);
    }
    cost += kind == CELL_FREE ? 0 : COST_CROSS;
    return cost + ((r->marks[cell] & (unsigned)NEAR) != 0U ? COST_NEAR : 0);
}

/* The four ways from a state. sign is -1 or 1. */
static void visit(Router *r, int state, int direction, int sign) // NOLINT(bugprone-easily-swappable-parameters)
{
    const int cell = state / 2;
    const int column = cell % r->width;
    const int row = cell / r->width;
    const bool out = direction == 0
        ? (bool)(column + sign < 0 || column + sign >= r->width)
        : (bool)(row + sign < 0 || row + sign >= r->height);
    if (out) {
        return;
    }
    const int next = cell + sign * (direction == 0 ? 1 : r->width);
    const int edge = sign > 0 ? cell : next;
    const unsigned wall = direction == 0 ? (unsigned)WALL_RIGHT
                                         : (unsigned)WALL_DOWN;
    const CellKind kind = (CellKind)r->kinds[cell];
    const bool bend = (bool)(state % 2 != direction);
    if ((r->marks[edge] & wall) != 0U || !can_enter(r, next, direction)
        || (bend && (kind == CELL_CROSS_FLAT || kind == CELL_CROSS_STEEP))) {
        return;
    }
    offer(r, 2 * next + direction,
          r->cost[state] + step_cost(r, next)
              + (bend && kind != CELL_SOURCE ? COST_BEND : 0), state);
}

static void visit_all(Router *r, int state)
{
    for (int way = 0; way < 4; ++way) {
        visit(r, state, way / 2, way % 2 == 0 ? 1 : -1);
    }
}

static void start_search(Router *r)
{
    const int count = r->width * r->height;
    for (int i = 0; i < BUCKETS; ++i) {
        r->heads[i] = -1;
    }
    for (int i = 0; i < 2 * count; ++i) {
        r->cost[i] = -1;
    }
    for (int cell = 0; cell < count; ++cell) {
        if (r->kinds[cell] == (unsigned char)CELL_SOURCE) {
            offer(r, 2 * cell, joint_cost(r, cell), -1);
        }
    }
}

/* The state of the nearest target, or -1. */
static int search(Router *r)
{
    int empty = 0;
    int bucket = 0;
    start_search(r);
    while (empty < BUCKETS) {
        const int state = r->heads[bucket];
        if (state < 0) {
            bucket = (bucket + 1) % BUCKETS;
            empty++;
            continue;
        }
        unlink_state(r, state);
        empty = 0;
        if (r->kinds[state / 2] == (unsigned char)CELL_TARGET) {
            return state;
        }
        visit_all(r, state);
    }
    return -1;
}

static bool add_corner(Router *r, int cell)
{
    if (r->point_count >= (size_t)MAX_POINTS) {
        return false;
    }
    const Point p = {r->left + (int64_t)(cell % r->width) * CP_LAYOUT_GRID,
                     r->top + (int64_t)(cell / r->width) * CP_LAYOUT_GRID};
    r->points[r->point_count] = p;
    r->point_count++;
    return true;
}

/* The corners from the target back to the source. */
static bool trace(Router *r, int target)
{
    int state = target;
    r->point_count = 0U;
    if (!add_corner(r, state / 2)) {
        return false;
    }
    while (r->from[state] >= 0) {
        const int before = r->from[state];
        const bool corner = (bool)(r->from[before] < 0
                                   || before % 2 != state % 2);
        if (corner && !add_corner(r, before / 2)) {
            return false;
        }
        state = before;
    }
    return (bool)(r->point_count > 1U);
}

/* Drawing */

/* The first number that no wire and no junction of this pin has. */
static unsigned free_part(const CpLayout *l, const CpLayoutOwner *owner)
{
    unsigned part = FIRST_PART;
    for (size_t i = 0U; i < l->wire_count; ++i) {
        const CpLayoutOwner *o = &l->wires[i].owner;
        part = o->item == owner->item && o->pin == owner->pin
            && o->part >= part ? o->part + 1U : part;
    }
    for (size_t i = 0U; i < l->junction_count; ++i) {
        const CpLayoutOwner *o = &l->junctions[i].owner;
        part = o->item == owner->item && o->pin == owner->pin
            && o->part >= part ? o->part + 1U : part;
    }
    return part;
}

static bool ends_at(const CpLayoutWire *w, const Point *p)
{
    return (bool)((w->x1 == p->x && w->y1 == p->y)
                  || (w->x2 == p->x && w->y2 == p->y));
}

/* The wire of the net at this point, or the wire count. */
static size_t wire_at(const Router *r, const Point *p)
{
    for (size_t i = 0U; i < r->own_count; ++i) {
        const CpSchemBox box = box_of(&r->layout->wires[r->own[i]]);
        if (holds(&box, p)) {
            return r->own[i];
        }
    }
    return r->layout->wire_count;
}

/* Divide the wire at the point. KiCad joins wires at their ends. */
static bool divide(Router *r, size_t index, const Point *p)
{
    CpLayout *l = r->layout;
    CpLayoutWire rest = l->wires[index];
    if (ends_at(&rest, p)) {
        return true;
    }
    l->wires[index].x2 = p->x;
    l->wires[index].y2 = p->y;
    rest.x1 = p->x;
    rest.y1 = p->y;
    rest.owner.part = free_part(l, &rest.owner);
    return cp_layout_add_wire(l, &rest);
}

/* A junction where the new wire meets two others. */
static bool put_dot(Router *r, const CpLayoutOwner *owner, const Point *p)
{
    CpLayout *l = r->layout;
    size_t arms = 0U;
    for (size_t i = 0U; i < l->wire_count; ++i) {
        arms += ends_at(&l->wires[i], p) ? 1U : 0U;
    }
    if (arms < 3U) {
        return true;
    }
    CpLayoutPoint dot = {*owner, p->x, p->y};
    dot.owner.part = free_part(l, owner);
    return cp_layout_add_junction(l, &dot);
}

static bool put_route(Router *r)
{
    CpLayout *l = r->layout;
    const Point ends[2] = {r->points[0], r->points[r->point_count - 1U]};
    CpLayoutOwner owners[2];
    for (size_t i = 0U; i < 2U; ++i) {
        const size_t wire = wire_at(r, &ends[i]);
        if (wire >= l->wire_count) {
            return false;
        }
        owners[i] = l->wires[wire].owner;
        if (!divide(r, wire, &ends[i])) {
            return false;
        }
    }
    CpLayoutOwner owner = owners[1];
    owner.part = free_part(l, &owner);
    for (size_t i = 0U; i + 1U < r->point_count; ++i) {
        const CpLayoutWire wire = {owner, r->points[i].x, r->points[i].y,
                                   r->points[i + 1U].x, r->points[i + 1U].y};
        if (!cp_layout_add_wire(l, &wire)) {
            return false;
        }
        owner.part++;
    }
    return (bool)(put_dot(r, &owners[1], &ends[1])
                  && put_dot(r, &owners[0], &ends[0]));
}

/* Names */

/* A wire of the first piece is at the point. */
static bool on_piece(const Router *r, const Point *p)
{
    for (size_t i = 0U; i < r->own_count; ++i) {
        const CpSchemBox box = box_of(&r->layout->wires[r->own[i]]);
        if (r->first[i] && holds(&box, p)) {
            return true;
        }
    }
    return false;
}

/* A name of the first piece. The other pieces keep their names. */
static bool is_name(const Router *r, size_t index)
{
    const CpLayoutLabel *label = &r->layout->labels[index];
    const Point p = {label->x, label->y};
    return (bool)(label->net == r->net && !label->port && on_piece(r, &p));
}

/* The number of the wires that end at the point. */
static size_t ends_near(const CpLayout *l, const Point *p)
{
    size_t arms = 0U;
    for (size_t i = 0U; i < l->wire_count; ++i) {
        arms += ends_at(&l->wires[i], p) ? 1U : 0U;
    }
    return arms;
}

/* Give the first names of the piece, and keep only one of them, at the index
 * at. */
static size_t take_names(Router *r, CpLayoutLabel *names, size_t limit,
                         size_t *at)
{
    CpLayout *l = r->layout;
    size_t found = 0U;
    size_t count = 0U;
    for (size_t i = 0U; i < l->label_count; ++i) {
        const CpLayoutLabel label = l->labels[i];
        const bool own = is_name(r, i);
        *at = own && found == 0U ? count : *at;
        if (own && found < limit) {
            names[found] = label;
            found++;
        }
        if (!own || *at == count) {
            l->labels[count] = label;
            count++;
        }
    }
    l->label_count = count;
    return found;
}

static bool obeys(const Router *r)
{
    CpSchemError error;
    cp_zero_bytes(&error, sizeof error);
    return cp_layout_check(r->design, r->sheet, r->layout, &error);
}

/* Put the name on a flat wire of the piece. */
static bool move_name(Router *r, CpLayoutLabel *label)
{
    const CpLayout *l = r->layout;
    for (size_t i = 0U; i < 2U * r->own_count; ++i) {
        const CpSchemBox box = box_of(&l->wires[r->own[i / 2U]]);
        if (box.top != box.bottom || !r->first[i / 2U]) {
            continue;
        }
        label->x = i % 2U == 0U ? box.left : box.right;
        label->y = box.top;
        label->angle = i % 2U == 0U ? 0U : 180U;
        if (obeys(r)) {
            return true;
        }
    }
    return false;
}

/* Loose ends */

static bool has_mark(const Router *r, const Point *p)
{
    const CpLayout *l = r->layout;
    for (size_t i = 0U; i < l->label_count; ++i) {
        if (l->labels[i].x == p->x && l->labels[i].y == p->y) {
            return true;
        }
    }
    for (size_t i = 0U; i < r->obstacles.pin_count; ++i) {
        if (r->obstacles.pins[i].x == p->x && r->obstacles.pins[i].y == p->y) {
            return true;
        }
    }
    return false;
}

/* The end of the wire of the net that holds nothing: 0 or 1, or 2 without a loose
 * end. */
static size_t loose_end(const Router *r, size_t wire)
{
    const CpLayoutWire *w = &r->layout->wires[wire];
    const Point ends[2] = {{w->x1, w->y1}, {w->x2, w->y2}};
    size_t end = 0U;
    while (end < 2U && (ends_near(r->layout, &ends[end]) > 1U
                        || has_mark(r, &ends[end]))) {
        end++;
    }
    return end;
}

static int64_t distance(const Point *a, const Point *b)
{
    const int64_t x = a->x > b->x ? a->x - b->x : b->x - a->x;
    const int64_t y = a->y > b->y ? a->y - b->y : b->y - a->y;
    return x + y;
}

/* The place on the wire nearest to the loose end where it holds something: an end
 * of another wire, a label or the other end. */
static Point holder_of(const Router *r, size_t wire, size_t end) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpLayout *l = r->layout;
    const CpLayoutWire *w = &l->wires[wire];
    const CpSchemBox box = box_of(w);
    const Point ends[2] = {{w->x1, w->y1}, {w->x2, w->y2}};
    Point best = ends[1U - end];
    for (size_t i = 0U; i < 2U * l->wire_count; ++i) {
        const CpLayoutWire *other = &l->wires[i / 2U];
        const Point p = {i % 2U == 0U ? other->x1 : other->x2,
                         i % 2U == 0U ? other->y1 : other->y2};
        if (i / 2U != wire && holds(&box, &p)
            && distance(&p, &ends[end]) < distance(&best, &ends[end])) {
            best = p;
        }
    }
    for (size_t i = 0U; i < l->label_count; ++i) {
        const Point p = {l->labels[i].x, l->labels[i].y};
        if (holds(&box, &p)
            && distance(&p, &ends[end]) < distance(&best, &ends[end])) {
            best = p;
        }
    }
    return best;
}

static void remove_wire(CpLayout *l, size_t index)
{
    for (size_t i = index; i + 1U < l->wire_count; ++i) {
        l->wires[i] = l->wires[i + 1U];
    }
    l->wire_count--;
}

/* A junction joins three wires. */
static void remove_dots(CpLayout *l, const Point *p)
{
    size_t count = 0U;
    for (size_t i = 0U; i < l->junction_count; ++i) {
        const CpLayoutPoint dot = l->junctions[i];
        if (dot.x != p->x || dot.y != p->y || ends_near(l, p) > 2U) {
            l->junctions[count] = dot;
            count++;
        }
    }
    l->junction_count = count;
}

/* Make one loose wire shorter, or remove it. */
static bool trim_once(Router *r)
{
    CpLayout *l = r->layout;
    size_t i = 0U;
    size_t end = 2U;
    while (i < r->own_count && end == 2U) {
        end = r->first[i] ? loose_end(r, r->own[i]) : 2U;
        i += end == 2U ? 1U : 0U;
    }
    if (i == r->own_count) {
        return false;
    }
    const size_t wire = r->own[i];
    CpLayoutWire *w = &l->wires[wire];
    const Point to = holder_of(r, wire, end);
    const bool all = (bool)(end == 0U ? w->x2 == to.x && w->y2 == to.y
                                      : w->x1 == to.x && w->y1 == to.y);
    if (all) {
        remove_wire(l, wire);
        remove_dots(l, &to);
        return true;
    }
    w->x1 = end == 0U ? to.x : w->x1;
    w->y1 = end == 0U ? to.y : w->y1;
    w->x2 = end == 0U ? w->x2 : to.x;
    w->y2 = end == 0U ? w->y2 : to.y;
    return true;
}

/* The end of a short wire that had a name holds nothing after the name goes. */
static bool trim(Router *r)
{
    for (size_t i = 0U; i < (size_t)MAX_OWN && trim_once(r); ++i) {
        if (!load_wires(r)) {
            return false;
        }
        (void)find_piece(r);
    }
    return obeys(r);
}

/* One name is sufficient for a piece. The best place is at the end of a short
 * wire, and then on a flat wire. */
static bool select_name(Router *r)
{
    CpLayoutLabel names[8];
    CpLayout *l = r->layout;
    if (!load_wires(r)) {
        return false;
    }
    (void)find_piece(r);
    size_t at = l->label_count;
    const size_t count = take_names(r, names, sizeof names / sizeof names[0],
                                    &at);
    if (count == 0U) {
        return false;
    }
    CpLayoutLabel *label = &l->labels[at];
    for (size_t i = 0U; i < 3U * count; ++i) {
        const CpLayoutLabel *name = &names[i % count];
        const Point p = {name->x, name->y};
        const bool end = (bool)(ends_near(l, &p) < 2U);
        const bool flat = (bool)(name->angle == 0U || name->angle == 180U);
        const size_t kind = end ? 0U : flat ? 1U : 2U;
        *label = *name;
        if (kind == i / count && obeys(r)) {
            return trim(r);
        }
    }
    return (bool)(move_name(r, label) && trim(r));
}

static size_t count_names(const Router *r)
{
    size_t count = 0U;
    for (size_t i = 0U; i < r->layout->label_count; ++i) {
        count += is_name(r, i) ? 1U : 0U;
    }
    return count;
}

/* Draw one wire from the first piece to the nearest other one. */
static bool join_once(Router *r)
{
    cp_layout_copy(&r->saved, r->layout);
    for (int trial = 0; trial < 2; ++trial) {
        r->labels = (bool)(trial == 1);
        const int target = fill_grid(r) ? search(r) : -1;
        if (target >= 0 && trace(r, target) && put_route(r)
            && select_name(r)) {
            return true;
        }
        cp_layout_copy(r->layout, &r->saved);
    }
    return false;
}

bool cp_route_net(const CpSchematic *design, size_t sheet, CpLayout *layout, // NOLINT(bugprone-easily-swappable-parameters)
                  size_t net)
{
    if (design == NULL || layout == NULL || sheet >= design->sheet_count) {
        return false;
    }
    Router *r = &router_state;
    r->design = design;
    r->sheet = sheet;
    r->layout = layout;
    r->net = net;
    r->seed = 0U;
    for (size_t i = 0U; i < (size_t)MAX_OWN; ++i) {
        if (!load_wires(r)) {
            return false;
        }
        if (find_piece(r)) {
            return true;
        }
        if (!join_once(r)) {
            return false;
        }
    }
    return false;
}

/* True if a wire of the piece has a loose end. */
static bool is_loose(const Router *r)
{
    size_t i = 0U;
    while (i < r->own_count
           && (!r->first[i] || loose_end(r, r->own[i]) == 2U)) {
        i++;
    }
    return (bool)(i < r->own_count);
}

/* Keep one name on each piece of the net. */
static void tidy_net(Router *r)
{
    r->seed = 0U;
    for (size_t i = 0U; i < (size_t)MAX_OWN && load_wires(r)
         && i < r->own_count; ++i) {
        r->seed = i;
        (void)load_wires(r);
        (void)find_piece(r);
        if (count_names(r) < 2U && !is_loose(r)) {
            continue;
        }
        cp_layout_copy(&r->saved, r->layout);
        if (!select_name(r)) {
            cp_layout_copy(r->layout, &r->saved);
        }
    }
}

void cp_route_tidy(const CpSchematic *design, size_t sheet, CpLayout *layout,
                   const bool *rails)
{
    if (design == NULL || layout == NULL || sheet >= design->sheet_count) {
        return;
    }
    Router *r = &router_state;
    r->design = design;
    r->sheet = sheet;
    r->layout = layout;
    if (!cp_layout_obstacles(design, sheet, layout, &r->obstacles)) {
        return;
    }
    const CpSchemSheet *own = &design->sheets[sheet];
    for (size_t i = 0U; i < own->net_count; ++i) {
        r->net = own->net_start + i;
        if (rails == NULL || !rails[design->nets[r->net].net]) {
            tidy_net(r);
        }
    }
}
