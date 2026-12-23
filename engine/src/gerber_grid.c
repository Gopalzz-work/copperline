#include "gerber_grid.h"
#include <math.h>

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

static double point_distance(CpGerberPoint point, const Edge *edge)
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
    return hypot(px - t * dx, py - t * dy);
}

static double edge_distance(const Edge *p, const Edge *q)
{
    if (crosses(p, q)) {
        return 0.0;
    }
    double best = point_distance(p->a, q);
    best = fmin(best, point_distance(p->b, q));
    best = fmin(best, point_distance(q->a, p));
    return fmin(best, point_distance(q->b, p));
}

double cp_gerber_edge_gap(const CpGerberStore *store, uint32_t a, uint32_t b)
{
    Edge p = edge_at(store, a);
    Edge q = edge_at(store, b);
    return edge_distance(&p, &q)
        - (double)store->shapes[store->owners[a]].radius
        - (double)store->shapes[store->owners[b]].radius;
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

bool cp_gerber_pairs_next(const CpGerberGrid *grid, CpGerberPairs *pairs)
{
    size_t cells = grid->columns * grid->rows;
    while (pairs->cell < cells) {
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

static void add_hit(CpGerberHits *hits, uint32_t object)
{
    for (size_t i = 0U; i < hits->count; ++i) {
        if (hits->objects[i] == object) {
            return;
        }
    }
    if (hits->count >= (size_t)CP_GERBER_MAX_HITS) {
        hits->full = true;
        return;
    }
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
 * edge is in more than one cell, so count it only in the cell of the crossing. */
static void toggle_cell(CpGerberGrid *grid, size_t row, size_t column,
                        CpGerberPoint point)
{
    size_t cell = row * grid->columns + column;
    for (uint32_t i = grid->starts[cell]; i < grid->starts[cell + 1U]; ++i) {
        uint32_t shape = grid->store->owners[grid->entries[i]];
        Edge edge = edge_at(grid->store, grid->entries[i]);
        double x = 0.0;
        if (!grid->store->shapes[shape].area || !crossing(&edge, point, &x)) {
            continue;
        }
        int64_t at = (int64_t)floor(x) - grid->left;
        if (clamp_cell(at, grid->cell, grid->columns) == column) {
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
            add_hit(hits, grid->store->shapes[shape].object);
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
    for (size_t column = first; column < grid->columns; ++column) {
        toggle_cell(grid, row, column, point);
    }
    for (size_t column = first; column < grid->columns; ++column) {
        collect_cell(grid, row * grid->columns + column, hits);
    }
}

static void find_in_cell(const CpGerberGrid *grid, size_t cell, const CpGerberProbe *probe,
                         int32_t distance, CpGerberHits *hits)
{
    Edge edge = {probe->a, probe->b};
    for (uint32_t i = grid->starts[cell]; i < grid->starts[cell + 1U]; ++i) {
        Edge other = edge_at(grid->store, grid->entries[i]);
        const CpGerberShape *shape = &grid->store->shapes[grid->store->owners[grid->entries[i]]];
        double gap = edge_distance(&edge, &other) - (double)shape->radius - (double)probe->radius;
        if (gap <= (double)distance) {
            add_hit(hits, shape->object);
        }
    }
}

void cp_gerber_find(CpGerberGrid *grid, const CpGerberProbe *probe,
                    int32_t distance, CpGerberHits *hits)
{
    Edge edge = {probe->a, probe->b};
    hits->count = 0U;
    hits->full = false;
    if (grid->columns == 0U) {
        return;
    }
    const Cells box = cells_of(grid, &edge, (int64_t)probe->radius + distance + 1);
    for (size_t row = box.bottom; row <= box.top; ++row) {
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
            best = fmin(best, edge_distance(probe, &edge));
        }
    }
    return best;
}

double cp_gerber_probe_gap(const CpGerberStore *store, const CpGerberProbe *probe,
                           uint32_t object)
{
    const CpGerberObject *o = &store->objects[object];
    Edge edge = {probe->a, probe->b};
    double best = (double)CP_GERBER_MAX_NM * 4.0;
    for (uint32_t s = 0U; s < o->shapes; ++s) {
        const CpGerberShape *shape = &store->shapes[o->shape + s];
        double gap = line_distance(store, shape, &edge);
        if (inside_area(store, shape, probe->a)) {
            gap = -gap;
        }
        best = fmin(best, gap - (double)shape->radius - (double)probe->radius);
    }
    return best;
}

double cp_gerber_probe_ring(const CpGerberStore *store, const CpGerberProbe *probe,
                            uint32_t object)
{
    const CpGerberObject *o = &store->objects[object];
    Edge edge = {probe->a, probe->b};
    double best = -(double)CP_GERBER_MAX_NM;
    for (uint32_t s = 0U; s < o->shapes; ++s) {
        const CpGerberShape *shape = &store->shapes[o->shape + s];
        double margin = 0.0;
        if (shape->area) {
            bool inside = (bool)(inside_area(store, shape, probe->a)
                                 && inside_area(store, shape, probe->b));
            double line = line_distance(store, shape, &edge);
            margin = inside ? line + (double)shape->radius
                : (double)shape->radius - line;
        } else {
            Edge start = {probe->a, probe->a};
            Edge stop = {probe->b, probe->b};
            margin = (double)shape->radius
                - fmax(line_distance(store, shape, &start),
                       line_distance(store, shape, &stop));
        }
        best = fmax(best, margin - (double)probe->radius);
    }
    return best;
}
