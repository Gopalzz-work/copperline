#include "gerber_grid.h"
#include <math.h>

enum {
    /* The parts of a long probe between its measured points. */
    RING_PARTS = 64,
    /* The time to measure two edges, in steps of a search. */
    GAP_STEPS = 8
};

typedef struct {
    CpGerberPoint a;
    CpGerberPoint b;
} Edge;

typedef struct {
    size_t left;
    size_t right;
    size_t bottom;
    size_t top;
} Cells;

static Edge edge_at(const CpGerberStore *store, uint32_t point)
{
    const CpGerberShape *shape = &store->shapes[store->owners[point]];
    uint32_t next = point + 1U;
    if (next >= shape->first + shape->count) {
        next = shape->area ? shape->first : point;
    }
    Edge edge = {store->points[point], store->points[next]};
    return edge;
}

/* An open path has one edge less than it has points. */
static bool has_edge(const CpGerberShape *shape, uint32_t index)
{
    return (bool)(shape->area || shape->count == 1U || index + 1U < shape->count);
}

/* The sign of the turn from a over b to c. Coordinates are at most 1 m, so the
 * products fit. */
static int side(CpGerberPoint a, CpGerberPoint b, CpGerberPoint c)
{
    int64_t left = ((int64_t)b.x - a.x) * ((int64_t)c.y - a.y);
    int64_t right = ((int64_t)b.y - a.y) * ((int64_t)c.x - a.x);
    if (left == right) {
        return 0;
    }
    return left > right ? 1 : -1;
}

static bool crosses(const Edge *p, const Edge *q)
{
    return (bool)(side(p->a, p->b, q->a) * side(p->a, p->b, q->b) < 0
                  && side(q->a, q->b, p->a) * side(q->a, q->b, p->b) < 0);
}

/* The square of the distance. The coordinates are at most 1 m, so it is exact
 * enough in a double. */
static double point_square(CpGerberPoint point, const Edge *edge)
{
    double dx = (double)edge->b.x - (double)edge->a.x;
    double dy = (double)edge->b.y - (double)edge->a.y;
    double px = (double)point.x - (double)edge->a.x;
    double py = (double)point.y - (double)edge->a.y;
    double length = dx * dx + dy * dy;
    double t = length > 0.0 ? (px * dx + py * dy) / length : 0.0;
    if (t < 0.0) {
        t = 0.0;
    } else if (t > 1.0) {
        t = 1.0;
    }
    px -= t * dx;
    py -= t * dy;
    return px * px + py * py;
}

static double least(double left, double right) // NOLINT(bugprone-easily-swappable-parameters)
{
    return left < right ? left : right;
}

static double edge_distance(const Edge *p, const Edge *q)
{
    if (crosses(p, q)) {
        return 0.0;
    }
    double best = least(point_square(p->a, q), point_square(p->b, q));
    best = least(best, least(point_square(q->a, p), point_square(q->b, p)));
    return sqrt(best);
}

double cp_gerber_probe_distance(const CpGerberProbe *left, const CpGerberProbe *right)
{
    Edge p = {left->a, left->b};
    Edge q = {right->a, right->b};
    return edge_distance(&p, &q) - (double)left->radius - (double)right->radius;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static size_t clamp_cell(int64_t value, int64_t cell, size_t count)
{
    if (value < 0) {
        return 0U;
    }
    size_t index = (size_t)(value / cell);
    return index < count ? index : count - 1U;
}

/* The cells of the box around an edge that grows by reach on all sides. */
static Cells cells_of(const CpGerberGrid *grid, const Edge *edge, int64_t reach)
{
    int64_t left = edge->a.x < edge->b.x ? edge->a.x : edge->b.x;
    int64_t right = edge->a.x < edge->b.x ? edge->b.x : edge->a.x;
    int64_t bottom = edge->a.y < edge->b.y ? edge->a.y : edge->b.y;
    int64_t top = edge->a.y < edge->b.y ? edge->b.y : edge->a.y;
    Cells cells;
    cells.left = clamp_cell(left - reach - grid->left, grid->cell, grid->columns);
    cells.right = clamp_cell(right + reach - grid->left, grid->cell, grid->columns);
    cells.bottom = clamp_cell(bottom - reach - grid->bottom, grid->cell, grid->rows);
    cells.top = clamp_cell(top + reach - grid->bottom, grid->cell, grid->rows);
    return cells;
}

/* Reduce the columns of one row to the part of a long diagonal edge that is
 * near the row. One extra cell on each side covers the rounding. */
static void row_range(const CpGerberGrid *grid, const Edge *edge, int64_t reach,
                      size_t row, Cells *cells)
{
    double low = (double)(grid->bottom + (int64_t)row * grid->cell - reach);
    double high = low + (double)(grid->cell + 2 * reach);
    double dy = (double)edge->b.y - (double)edge->a.y;
    if (cells->right - cells->left < 4U || fabs(dy) < 1.0) {
        return;
    }
    double from = (low - (double)edge->a.y) / dy;
    double to = (high - (double)edge->a.y) / dy;
    double first = fmax(0.0, fmin(from, to));
    double last = fmin(1.0, fmax(from, to));
    if (first > last) {
        return;
    }
    double dx = (double)edge->b.x - (double)edge->a.x;
    double x1 = (double)edge->a.x + first * dx;
    double x2 = (double)edge->a.x + last * dx;
    int64_t left = (int64_t)floor(fmin(x1, x2)) - reach - grid->cell - grid->left;
    int64_t right = (int64_t)ceil(fmax(x1, x2)) + reach + grid->cell - grid->left;
    size_t start = clamp_cell(left, grid->cell, grid->columns);
    size_t end = clamp_cell(right, grid->cell, grid->columns);
    cells->left = start > cells->left ? start : cells->left;
    cells->right = end < cells->right ? end : cells->right;
}

static void put_cell(CpGerberGrid *grid, size_t cell, uint32_t point, bool write)
{
    if (write) {
        grid->entries[grid->starts[cell]] = point;
    }
    grid->starts[cell]++;
}

/* Count an edge in its cells, or write it. The first pass counts in starts,
 * the second pass uses starts as the write positions. */
static bool put_edge(CpGerberGrid *grid, uint32_t point, bool write, size_t *total)
{
    const CpGerberShape *shape = &grid->store->shapes[grid->store->owners[point]];
    int64_t reach = (int64_t)shape->radius + grid->margin / 2 + 1;
    Edge edge = edge_at(grid->store, point);
    const Cells box = cells_of(grid, &edge, reach);
    for (size_t row = box.bottom; row <= box.top; ++row) {
        Cells cells = box;
        row_range(grid, &edge, reach, row, &cells);
        *total += cells.right - cells.left + 1U;
        if (*total > (size_t)CP_GERBER_GRID_ENTRIES) {
            return false;
        }
        for (size_t column = cells.left; column <= cells.right; ++column) {
            put_cell(grid, row * grid->columns + column, point, write);
        }
    }
    return true;
}

static bool put_shape(CpGerberGrid *grid, const CpGerberShape *shape, bool write, size_t *total)
{
    for (uint32_t k = 0U; k < shape->count; ++k) {
        if (has_edge(shape, k) && !put_edge(grid, shape->first + k, write, total)) {
            return false;
        }
    }
    return true;
}

static bool put_object(CpGerberGrid *grid, const CpGerberObject *object, bool write,
                       size_t *total)
{
    for (uint32_t s = 0U; s < object->shapes; ++s) {
        if (!put_shape(grid, &grid->store->shapes[object->shape + s], write, total)) {
            return false;
        }
    }
    return true;
}

static bool put_all(CpGerberGrid *grid, bool write)
{
    size_t total = 0U;
    for (size_t i = grid->first; i < grid->end; ++i) {
        if (!put_object(grid, &grid->store->objects[i], write, &total)) {
            return false;
        }
    }
    return true;
}

static void measure(CpGerberGrid *grid)
{
    const CpGerberStore *store = grid->store;
    int64_t left = INT32_MAX;
    int64_t bottom = INT32_MAX;
    int64_t right = INT32_MIN;
    int64_t top = INT32_MIN;
    for (size_t i = grid->first; i < grid->end; ++i) {
        const CpGerberObject *object = &store->objects[i];
        for (uint32_t s = 0U; s < object->shapes; ++s) {
            const CpGerberShape *shape = &store->shapes[object->shape + s];
            left = shape->box.left < left ? shape->box.left : left;
            bottom = shape->box.bottom < bottom ? shape->box.bottom : bottom;
            right = shape->box.right > right ? shape->box.right : right;
            top = shape->box.top > top ? shape->box.top : top;
        }
    }
    if (left > right) {
        left = 0;
        right = 0;
        bottom = 0;
        top = 0;
    }
    int64_t width = right - left;
    int64_t height = top - bottom;
    int64_t larger = width > height ? width : height;
    int64_t cell = larger / ((int64_t)CP_GERBER_GRID_SIDE - 1) + 1;
    grid->cell = cell > CP_GERBER_GRID_MIN_CELL_NM ? cell : CP_GERBER_GRID_MIN_CELL_NM;
    grid->left = left;
    grid->bottom = bottom;
    grid->columns = (size_t)(width / grid->cell) + 1U;
    grid->rows = (size_t)(height / grid->cell) + 1U;
}

bool cp_gerber_grid_build(CpGerberGrid *grid, const CpGerberStore *store,
                          size_t first, size_t end, int32_t margin)
{
    grid->store = store;
    grid->first = first;
    grid->end = end;
    grid->margin = margin;
    measure(grid);
    size_t cells = grid->columns * grid->rows;
    for (size_t i = 0U; i <= cells; ++i) {
        grid->starts[i] = 0U;
    }
    for (size_t i = 0U; i < store->shape_count; ++i) {
        grid->inside[i] = 0U;
    }
    if (!put_all(grid, false)) {
        grid->columns = 0U;
        grid->rows = 0U;
        return false;
    }
    uint32_t start = 0U;
    for (size_t i = 0U; i <= cells; ++i) {
        uint32_t count = grid->starts[i];
        grid->starts[i] = start;
        start += count;
    }
    bool written = put_all(grid, true);
    for (size_t i = cells; i > 0U; --i) {
        grid->starts[i] = grid->starts[i - 1U];
    }
    grid->starts[0] = 0U;
    return written;
}

void cp_gerber_grid_init(CpGerberGrid *grid, const CpGerberStore *store)
{
    grid->store = store;
    for (size_t i = 0U; i < (size_t)CP_GERBER_MAX_OBJECTS; ++i) {
        grid->seen[i] = 0U;
    }
    grid->query = 0U;
    grid->steps = 0U;
    grid->incomplete = false;
    grid->columns = 0U;
    grid->rows = 0U;
}

/* A query takes at least one step, so query cannot start again at 0. */
bool cp_gerber_step(CpGerberGrid *grid, uint64_t steps)
{
    if (grid->incomplete || steps > CP_GERBER_MAX_STEPS - grid->steps) {
        grid->incomplete = true;
        return false;
    }
    grid->steps += steps;
    return true;
}

void cp_gerber_pairs_start(CpGerberPairs *pairs)
{
    pairs->cell = 0U;
    pairs->i = 0U;
    pairs->j = 0U;
    pairs->a = 0U;
    pairs->b = 0U;
}

static uint32_t object_of(const CpGerberStore *store, uint32_t point)
{
    return store->shapes[store->owners[point]].object;
}

bool cp_gerber_pairs_next(CpGerberGrid *grid, CpGerberPairs *pairs)
{
    size_t cells = grid->columns * grid->rows;
    while (pairs->cell < cells && cp_gerber_step(grid, 1U)) {
        size_t start = grid->starts[pairs->cell];
        size_t count = grid->starts[pairs->cell + 1U] - start;
        pairs->j++;
        if (pairs->j >= count) {
            pairs->i++;
            pairs->j = pairs->i + 1U;
        }
        if (pairs->j >= count) {
            pairs->cell++;
            pairs->i = 0U;
            pairs->j = 0U;
            continue;
        }
        pairs->a = grid->entries[start + pairs->i];
        pairs->b = grid->entries[start + pairs->j];
        if (object_of(grid->store, pairs->a) != object_of(grid->store, pairs->b)) {
            return true;
        }
    }
    return false;
}

static void add_hit(CpGerberGrid *grid, CpGerberHits *hits, uint32_t object)
{
    if (object >= (uint32_t)CP_GERBER_MAX_OBJECTS || grid->seen[object] == grid->query) {
        return;
    }
    if (hits->count >= (size_t)CP_GERBER_MAX_HITS) {
        grid->incomplete = true;
        return;
    }
    grid->seen[object] = grid->query;
    hits->objects[hits->count] = object;
    hits->count++;
}

/* Find the crossing of an edge and the horizontal line through the point, to
 * the right of the point. */
static bool crossing(const Edge *edge, CpGerberPoint point, double *x)
{
    bool above_a = (bool)(edge->a.y > point.y);
    bool above_b = (bool)(edge->b.y > point.y);
    if (above_a == above_b) {
        return false;
    }
    double t = ((double)point.y - (double)edge->a.y)
        / ((double)edge->b.y - (double)edge->a.y);
    *x = (double)edge->a.x + t * ((double)edge->b.x - (double)edge->a.x);
    int turn = side(edge->a, edge->b, point);
    return above_b ? (bool)(turn > 0) : (bool)(turn < 0);
}

/* Change the state of each area whose edge crosses the line in this cell. An
 * edge is in more than one cell, so count it only in the cell of the crossing.
 * first is the column of the point. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static void toggle_cell(CpGerberGrid *grid, size_t cell, size_t first,
                        CpGerberPoint point)
{
    size_t column = cell % grid->columns;
    for (uint32_t i = grid->starts[cell]; i < grid->starts[cell + 1U]; ++i) {
        uint32_t shape = grid->store->owners[grid->entries[i]];
        Edge edge = edge_at(grid->store, grid->entries[i]);
        double x = 0.0;
        if (!grid->store->shapes[shape].area || !crossing(&edge, point, &x)) {
            continue;
        }
        int64_t at = (int64_t)floor(x) - grid->left;
        size_t found = clamp_cell(at, grid->cell, grid->columns);
        /* The rounding can put it before the cell of the point. */
        if ((found < first ? first : found) == column) {
            grid->inside[shape] ^= 1U;
        }
    }
}

/* Add the object of each area around the point, and set the work data back. */
static void collect_cell(CpGerberGrid *grid, size_t cell, CpGerberHits *hits)
{
    for (uint32_t i = grid->starts[cell]; i < grid->starts[cell + 1U]; ++i) {
        uint32_t shape = grid->store->owners[grid->entries[i]];
        if (grid->inside[shape] != 0U) {
            grid->inside[shape] = 0U;
            add_hit(grid, hits, grid->store->shapes[shape].object);
        }
    }
}

static void find_areas(CpGerberGrid *grid, CpGerberPoint point, CpGerberHits *hits)
{
    int64_t x = (int64_t)point.x - grid->left;
    int64_t y = (int64_t)point.y - grid->bottom;
    int64_t width = (int64_t)grid->columns * grid->cell;
    int64_t height = (int64_t)grid->rows * grid->cell;
    if (x < 0 || y < 0 || x >= width || y >= height) {
        return;
    }
    size_t row = (size_t)(y / grid->cell);
    size_t first = (size_t)(x / grid->cell);
    size_t start = row * grid->columns + first;
    size_t end = (row + 1U) * grid->columns;
    if (!cp_gerber_step(grid, 2U * ((uint64_t)grid->starts[end] - grid->starts[start]) + (end - start))) {
        return;
    }
    for (size_t column = first; column < grid->columns; ++column) {
        toggle_cell(grid, row * grid->columns + column, first, point);
    }
    for (size_t column = first; column < grid->columns; ++column) {
        collect_cell(grid, row * grid->columns + column, hits);
    }
}

static void find_in_cell(CpGerberGrid *grid, size_t cell, const CpGerberProbe *probe,
                         int32_t distance, CpGerberHits *hits)
{
    Edge edge = {probe->a, probe->b};
    if (!cp_gerber_step(grid, (uint64_t)grid->starts[cell + 1U] - grid->starts[cell] + 1U)) {
        return;
    }
    for (uint32_t i = grid->starts[cell]; i < grid->starts[cell + 1U]; ++i) {
        Edge other = edge_at(grid->store, grid->entries[i]);
        const CpGerberShape *shape = &grid->store->shapes[grid->store->owners[grid->entries[i]]];
        double gap = edge_distance(&edge, &other) - (double)shape->radius - (double)probe->radius;
        if (gap <= (double)distance) {
            add_hit(grid, hits, shape->object);
        }
    }
}

double cp_gerber_pair_gap(CpGerberGrid *grid, const CpGerberPairs *pairs)
{
    const CpGerberStore *store = grid->store;
    const uint32_t a = pairs->a;
    const uint32_t b = pairs->b;
    if (!cp_gerber_step(grid, (uint64_t)GAP_STEPS)) {
        return (double)CP_GERBER_MAX_NM * 4.0;
    }
    Edge p = edge_at(store, a);
    Edge q = edge_at(store, b);
    return edge_distance(&p, &q)
        - (double)store->shapes[store->owners[a]].radius
        - (double)store->shapes[store->owners[b]].radius;
}

void cp_gerber_find(CpGerberGrid *grid, const CpGerberProbe *probe,
                    int32_t distance, CpGerberHits *hits)
{
    Edge edge = {probe->a, probe->b};
    hits->count = 0U;
    grid->query++;
    if (grid->columns == 0U || grid->incomplete) {
        return;
    }
    const Cells box = cells_of(grid, &edge, (int64_t)probe->radius + distance + 1);
    for (size_t row = box.bottom; row <= box.top && !grid->incomplete; ++row) {
        for (size_t column = box.left; column <= box.right; ++column) {
            find_in_cell(grid, row * grid->columns + column, probe, distance, hits);
        }
    }
    find_areas(grid, probe->a, hits);
}

static bool inside_area(const CpGerberStore *store, const CpGerberShape *shape,
                        CpGerberPoint point)
{
    bool inside = false;
    for (uint32_t k = 0U; k < shape->count && shape->area; ++k) {
        Edge edge = edge_at(store, shape->first + k);
        double x = 0.0;
        inside = (bool)(crossing(&edge, point, &x) ? !inside : inside);
    }
    return inside;
}

static double line_distance(const CpGerberStore *store, const CpGerberShape *shape,
                            const Edge *probe)
{
    double best = (double)CP_GERBER_MAX_NM * 4.0;
    for (uint32_t k = 0U; k < shape->count; ++k) {
        if (has_edge(shape, k)) {
            Edge edge = edge_at(store, shape->first + k);
            best = least(best, edge_distance(probe, &edge));
        }
    }
    return best;
}

/* Each measurement of a shape goes through all of its points. */
static bool step_shape(CpGerberGrid *grid, const CpGerberShape *shape)
{
    return cp_gerber_step(grid, 1U + (shape->area ? 2U : 1U) * (uint64_t)shape->count);
}

double cp_gerber_probe_gap(CpGerberGrid *grid, const CpGerberProbe *probe, uint32_t object)
{
    const CpGerberStore *store = grid->store;
    const CpGerberObject *o = &store->objects[object];
    Edge edge = {probe->a, probe->b};
    double best = (double)CP_GERBER_MAX_NM * 4.0;
    for (uint32_t s = 0U; s < o->shapes; ++s) {
        const CpGerberShape *shape = &store->shapes[o->shape + s];
        if (!step_shape(grid, shape)) {
            return (double)CP_GERBER_MAX_NM * 4.0;
        }
        double gap = line_distance(store, shape, &edge);
        if (inside_area(store, shape, probe->a)) {
            gap = -gap;
        }
        best = fmin(best, gap - (double)shape->radius - (double)probe->radius);
    }
    return best;
}

/* The width of material of one shape around a point. */
static double depth(CpGerberGrid *grid, const CpGerberShape *shape, CpGerberPoint at)
{
    Edge edge = {at, at};
    if (!step_shape(grid, shape)) {
        return -(double)CP_GERBER_MAX_NM;
    }
    double line = line_distance(grid->store, shape, &edge);
    return (double)shape->radius + (inside_area(grid->store, shape, at) ? line : -line);
}

/* The least depth of one shape along the probe, if it is more than least. In a
 * shape without a notch, the least depth is at one of the ends. */
static double shape_ring(CpGerberGrid *grid, const CpGerberShape *shape,
                         const CpGerberProbe *probe, double least)
{
    Edge edge = {probe->a, probe->b};
    double ring = fmin(depth(grid, shape, probe->a), depth(grid, shape, probe->b));
    bool point = (bool)(probe->a.x == probe->b.x && probe->a.y == probe->b.y);
    if (point || ring <= least || !step_shape(grid, shape)) {
        return ring;
    }
    double line = line_distance(grid->store, shape, &edge);
    if (line > 0.0 && inside_area(grid->store, shape, probe->a)) {
        return (double)shape->radius + line;
    }
    for (int i = 1; i < (int)RING_PARTS && ring > least; ++i) {
        double part = (double)i / (double)RING_PARTS;
        CpGerberPoint at = {
            (int32_t)((double)probe->a.x + part * ((double)probe->b.x - (double)probe->a.x)),
            (int32_t)((double)probe->a.y + part * ((double)probe->b.y - (double)probe->a.y))};
        ring = fmin(ring, depth(grid, shape, at));
    }
    return ring;
}

double cp_gerber_probe_ring(CpGerberGrid *grid, const CpGerberProbe *probe, uint32_t object)
{
    const CpGerberStore *store = grid->store;
    const CpGerberObject *o = &store->objects[object];
    double radius = (double)probe->radius;
    double best = -(double)CP_GERBER_MAX_NM;
    for (uint32_t s = 0U; s < o->shapes; ++s) {
        const CpGerberShape *shape = &store->shapes[o->shape + s];
        best = fmax(best, shape_ring(grid, shape, probe, fmax(best + radius, 0.0)) - radius);
    }
    return best;
}
