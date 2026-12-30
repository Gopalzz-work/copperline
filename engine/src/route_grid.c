#include "route_inner.h"

/* The grid of one search. For each item, the points and lines of the grid that are
 * too near to it are closed.
 *
 * All points that are too near to a convex shape make a convex area. So each row
 * of the grid has one closed interval. The points deep in this interval need no
 * measurement. The distance is measured only for the points near its ends, and for
 * the lines from these points to the next ones. */

enum {
    LINES = 4,
    MAX_SPAN_POINTS = 64,
    /* The work for one row of a shape, and for one point of the grid that is measured. Each side
     * of the shape needs so much for each of them. */
    STEPS_PER_ROW = 8,
    STEPS_PER_POINT = 8,
    /* The work for one place of the grid. */
    STEPS_PER_PLACE = 4
};

/* A distance that is larger than each error of a calculation here. */
static const double sure = 1.0;

static const int32_t step_x[CP_ROUTE_DIRECTIONS] = {1, 1, 0, -1, -1, -1, 0, 1};
static const int32_t step_y[CP_ROUTE_DIRECTIONS] = {0, 1, 1, 1, 0, -1, -1, -1};

/* A plane that gets the marks of a shape, for new copper that needs the distance
 * reach from the middle line of the shape. A line between two open points can be closed only
 * when each of them is not farther than reach + margin. */
typedef struct {
    const CpRouteRun *run;
    CpRouteGrid *grid;
    uint8_t *plane;
    const CpGeomShape *shape;
    double reach;
    double margin;
    /* False for a via: it has no lines. */
    bool lines;
} Brush;

/* An interval, or none with low > high. */
typedef struct {
    double low;
    double high;
} Span;

typedef struct {
    int32_t first;
    int32_t last;
} Range;

CpBoardPoint cp_route_at(const CpRouteGrid *grid, uint32_t point)
{
    const uint32_t columns = (uint32_t)grid->columns;
    const CpBoardPoint at = {
        grid->origin.x + (int32_t)(point % columns) * grid->step,
        grid->origin.y + (int32_t)(point / columns) * grid->step};
    return at;
}

/* ---- Rows of a convex shape -------------------------------------------- */

static void widen(Span *span, double x)
{
    span->low = x < span->low ? x : span->low;
    span->high = x > span->high ? x : span->high;
}

/* The place where a line that is moved by its normal crosses the row. */
static void cross_moved(Span *span, CpGeomSide side, double move, double y) // NOLINT(bugprone-easily-swappable-parameters)
{
    const double length = cp_geom_span(side);
    if (length <= 0.0) {
        return;
    }
    const double dx = ((double)side.to.x - (double)side.from.x) / length;
    const double dy = ((double)side.to.y - (double)side.from.y) / length;
    const double start = (double)side.from.y + dx * move;
    const double end = (double)side.to.y + dx * move;
    const bool between = (bool)((start <= y && end > y) || (end <= y && start > y));
    if (between) {
        const double part = (y - start) / (end - start);
        widen(span, (double)side.from.x - dy * move + part * dx * length);
    }
}

/* The part of a row that is not farther than reach from a convex shape. */
static Span row_span(const CpGeomShape *shape, double reach, double y)
{
    Span span = {INFINITY, -INFINITY};
    for (uint32_t i = 0U; i < shape->count; ++i) {
        const double dy = y - (double)shape->points[i].y;
        const double square = reach * reach - dy * dy;
        if (square >= 0.0) {
            const double half = sqrt(square);
            widen(&span, (double)shape->points[i].x - half);
            widen(&span, (double)shape->points[i].x + half);
        }
    }
    const uint32_t sides = shape->count < 2U ? 0U : cp_geom_side_count(shape);
    for (uint32_t i = 0U; i < sides; ++i) {
        const CpGeomSide side = cp_geom_shape_side(shape, i);
        cross_moved(&span, side, reach, y);
        cross_moved(&span, side, -reach, y);
    }
    return span;
}

/* The columns whose points are in the interval. */
static Range columns_in(const CpRouteGrid *grid, Span span)
{
    Range range = {0, -1};
    if (span.low > span.high) {
        return range;
    }
    const double low = ceil((span.low - (double)grid->origin.x) / (double)grid->step);
    const double high = floor((span.high - (double)grid->origin.x) / (double)grid->step);
    const double last = (double)grid->columns - 1.0;
    if (low > last || high < 0.0 || low > high) {
        return range;
    }
    range.first = low < 0.0 ? 0 : (int32_t)low;
    range.last = high > last ? grid->columns - 1 : (int32_t)high;
    return range;
}

/* ---- Marks -------------------------------------------------------------- */

/* The lines from this point to the next points that are too near. */
static uint8_t close_lines(const Brush *brush, CpBoardPoint at)
{
    const int32_t step = brush->grid->step;
    uint8_t marks = 0U;
    for (uint32_t i = 0U; i < (uint32_t)LINES; ++i) {
        const CpGeomSide line = {at, {at.x + step_x[i] * step, at.y + step_y[i] * step}};
        const CpGeomSide next = {line.to, line.to};
        /* The next point has its own mark. */
        if (!cp_route_is_beside(next, brush->shape, brush->reach)
            && cp_route_is_beside(line, brush->shape, brush->reach)) {
            marks |= (uint8_t)((uint32_t)CP_ROUTE_LINE << i);
        }
    }
    return marks;
}

static void mark_point(const Brush *brush, CpBoardPoint at, uint8_t *place)
{
    const double gap = cp_route_point_gap(at, brush->shape);
    if (cp_route_too_near(gap, brush->reach)) {
        *place |= (uint8_t)CP_ROUTE_POINT_CLOSED;
    } else if (brush->lines && gap < brush->reach + brush->margin) {
        *place |= close_lines(brush, at);
    }
}

static bool is_closed(uint8_t place)
{
    return (bool)((place & (uint32_t)CP_ROUTE_POINT_CLOSED) != 0U);
}

/* The range without the closed places at its two ends. */
static Range open_part(const uint8_t *places, Range range)
{
    Range part = range;
    while (part.first <= part.last && is_closed(places[part.first])) {
        part.first++;
    }
    while (part.first <= part.last && is_closed(places[part.last])) {
        part.last--;
    }
    return part;
}

/* Mark the open places of a row. Return the number of places that were measured. */
static uint64_t mark_places(const Brush *brush, uint8_t *places, Range open, int32_t y)
{
    const CpRouteGrid *grid = brush->grid;
    const Range inner = brush->reach <= sure ? (Range){0, -1}
        : columns_in(grid, row_span(brush->shape, brush->reach - sure, (double)y));
    uint64_t measured = 0U;
    for (int32_t x = open.first; x <= open.last; ++x) {
        if (x >= inner.first && x <= inner.last) {
            places[x] |= (uint8_t)CP_ROUTE_POINT_CLOSED;
        } else if (!is_closed(places[x])) {
            const CpBoardPoint at = {grid->origin.x + x * grid->step, y};
            mark_point(brush, at, &places[x]);
            measured++;
        } else {
            /* Another side closed it. */
        }
    }
    return measured;
}

/* A closed place needs no more marks: nothing uses its lines. The outline of a zone has many short
 * sides, and most places near one of them are already closed by the side before it. */
static void mark_row(const Brush *brush, int32_t row)
{
    const CpRouteGrid *grid = brush->grid;
    const int32_t y = grid->origin.y + row * grid->step;
    uint8_t *places = &brush->plane[(size_t)row * (size_t)grid->columns];
    const Range outer = columns_in(grid, row_span(brush->shape,
                                                  brush->reach + brush->margin + sure, (double)y));
    const Range open = open_part(places, outer);
    const uint64_t measured = open.first <= open.last ? mark_places(brush, places, open, y) : 0U;
    cp_route_spend(brush->run, ((uint64_t)STEPS_PER_ROW + (uint64_t)STEPS_PER_POINT * measured)
                                   * brush->shape->count
                               + (uint64_t)(outer.last - outer.first + 1));
}

/* The rows that a shape can touch. */
static Range rows_of(const CpRouteGrid *grid, const CpGeomShape *shape, double margin)
{
    int32_t low = shape->points[0].y;
    int32_t high = low;
    for (uint32_t i = 1U; i < shape->count; ++i) {
        low = shape->points[i].y < low ? shape->points[i].y : low;
        high = shape->points[i].y > high ? shape->points[i].y : high;
    }
    const double first = floor(((double)low - margin - (double)grid->origin.y)
                               / (double)grid->step);
    const double last = ceil(((double)high + margin - (double)grid->origin.y)
                             / (double)grid->step);
    Range rows = {0, -1};
    if (first < (double)grid->rows && last >= 0.0) {
        rows.first = first < 0.0 ? 0 : (int32_t)first;
        rows.last = last >= (double)grid->rows ? grid->rows - 1 : (int32_t)last;
    }
    return rows;
}

/* Does a shape with this margin touch a column of the grid? */
static bool is_in_columns(const CpRouteGrid *grid, const CpGeomShape *shape, double margin)
{
    const double left = (double)grid->origin.x - margin;
    const double right = (double)grid->origin.x + (double)grid->columns * (double)grid->step
        + margin;
    bool before = true;
    bool after = true;
    for (uint32_t i = 0U; i < shape->count; ++i) {
        before = (bool)(before && (double)shape->points[i].x < left);
        after = (bool)(after && (double)shape->points[i].x > right);
    }
    return (bool)(!before && !after);
}

static void mark_convex(const Brush *brush)
{
    const double margin = brush->reach + brush->margin + sure;
    const Range rows = rows_of(brush->grid, brush->shape, margin);
    if (!is_in_columns(brush->grid, brush->shape, margin)) {
        return;
    }
    for (int32_t row = rows.first; row <= rows.last; ++row) {
        mark_row(brush, row);
    }
}

/* ---- Shapes that are not convex ---------------------------------------- */

static bool is_convex(const CpGeomShape *shape)
{
    if (shape->count <= 2U) {
        return true;
    }
    if (!shape->filled || shape->count > (uint32_t)MAX_SPAN_POINTS) {
        return false;
    }
    bool left = false;
    bool right = false;
    int32_t downs = 0;
    for (uint32_t i = 0U; i < shape->count; ++i) {
        const CpGeomSide side = cp_geom_shape_side(shape, i);
        const uint32_t next = i + 1U < shape->count ? i + 1U : 0U;
        const CpGeomSide after = cp_geom_shape_side(shape, next);
        const int64_t turn = cp_geom_side_of(side, after.to);
        left = (bool)(left || turn > 0);
        right = (bool)(right || turn < 0);
        downs += side.from.y <= side.to.y && after.from.y > after.to.y ? 1 : 0;
    }
    /* A star turns in one direction only too, but it goes up and down more often. */
    return (bool)(!(left && right) && downs <= 1);
}

/* Count how often the outline goes around each point, along the rows. */
static void count_turns(const CpRouteGrid *grid, CpGeomSide side)
{
    const bool down = (bool)(side.from.y < side.to.y);
    const CpBoardPoint low = down ? side.from : side.to;
    const CpBoardPoint high = down ? side.to : side.from;
    const CpBoardPoint ends[2] = {low, high};
    const CpGeomShape shape = {ends, 2U, 0, false};
    const Range rows = rows_of(grid, &shape, 0.0);
    const double slope = low.y == high.y ? 0.0
        : ((double)high.x - (double)low.x) / ((double)high.y - (double)low.y);
    for (int32_t row = rows.first; row <= rows.last; ++row) {
        const int32_t y = grid->origin.y + row * grid->step;
        if (y < low.y || y >= high.y) {
            continue;
        }
        const double x = (double)low.x + slope * ((double)y - (double)low.y);
        const double column = ceil((x - (double)grid->origin.x) / (double)grid->step);
        if (column < (double)grid->columns) {
            const size_t start = (size_t)row * (size_t)grid->columns;
            int16_t *place = &grid->turns[start + (column > 0.0 ? (size_t)column : 0U)];
            *place = (int16_t)(*place + (down ? 1 : -1));
        }
    }
}

/* The columns that a shape can touch. */
static Range columns_of(const CpRouteGrid *grid, const CpGeomShape *shape, double margin)
{
    Span span = {INFINITY, -INFINITY};
    for (uint32_t i = 0U; i < shape->count; ++i) {
        widen(&span, (double)shape->points[i].x - margin);
        widen(&span, (double)shape->points[i].x + margin);
    }
    return columns_in(grid, span);
}

/* Mark all points in a closed outline. */
static void mark_inside(const Brush *brush, uint8_t mark)
{
    const CpRouteGrid *grid = brush->grid;
    const Range rows = rows_of(grid, brush->shape, 0.0);
    const Range columns = columns_of(grid, brush->shape, 0.0);
    cp_route_spend(brush->run, (uint64_t)STEPS_PER_ROW * brush->shape->count
                               + (uint64_t)(rows.last - rows.first + 1)
                                     * (uint64_t)(columns.last - columns.first + 1) * 2U);
    for (int32_t row = rows.first; row <= rows.last; ++row) {
        const size_t start = (size_t)row * (size_t)grid->columns;
        for (int32_t x = columns.first; x <= columns.last; ++x) {
            grid->turns[start + (size_t)x] = 0;
        }
    }
    for (uint32_t i = 0U; i < brush->shape->count; ++i) {
        count_turns(grid, cp_geom_shape_side(brush->shape, i));
    }
    for (int32_t row = rows.first; row <= rows.last; ++row) {
        const size_t start = (size_t)row * (size_t)grid->columns;
        int32_t turns = 0;
        for (int32_t x = columns.first; x <= columns.last; ++x) {
            turns += grid->turns[start + (size_t)x];
            brush->plane[start + (size_t)x] |= turns != 0 ? mark : (uint8_t)0U;
        }
    }
}

static int32_t whole(double value)
{
    const double limited = fmax(fmin(value, (double)INT32_MAX), (double)INT32_MIN);
    return (int32_t)limited;
}

/* The grid with the places from which a shape can touch it. */
static CpBoardBox near_region(const Brush *brush)
{
    const CpRouteGrid *grid = brush->grid;
    const double step = (double)grid->step;
    const double margin = brush->reach + brush->margin + sure + step;
    const CpBoardBox region = {
        {whole((double)grid->origin.x - margin), whole((double)grid->origin.y - margin)},
        {whole((double)grid->origin.x + (double)grid->columns * step + margin),
         whole((double)grid->origin.y + (double)grid->rows * step + margin)}};
    return region;
}

/* Most sides of a large zone are far from the grid. This test is fast. */
static bool is_side_in(const CpBoardBox *region, CpGeomSide side)
{
    return (bool)((side.from.x >= region->min.x || side.to.x >= region->min.x)
                  && (side.from.x <= region->max.x || side.to.x <= region->max.x)
                  && (side.from.y >= region->min.y || side.to.y >= region->min.y)
                  && (side.from.y <= region->max.y || side.to.y <= region->max.y));
}

static void mark_shape(const Brush *brush)
{
    if (is_convex(brush->shape)) {
        mark_convex(brush);
        return;
    }
    if (brush->shape->filled) {
        mark_inside(brush, (uint8_t)CP_ROUTE_POINT_CLOSED);
    }
    const uint32_t sides = cp_geom_side_count(brush->shape);
    const CpBoardBox region = near_region(brush);
    for (uint32_t i = 0U; i < sides && cp_route_has_work(brush->run); ++i) {
        const CpGeomSide side = cp_geom_shape_side(brush->shape, i);
        const CpBoardPoint pair[2] = {side.from, side.to};
        const CpGeomShape line = {pair, 2U, 0, false};
        Brush part = *brush;
        if (is_side_in(&region, side)) {
            part.shape = &line;
            mark_convex(&part);
        }
    }
}

/* ---- The planes --------------------------------------------------------- */

/* When a line of the length L is nearer to a shape than reach between its ends, but not at
 * them, the nearest place is beside the line. So the ends are not farther than the square
 * root of reach * reach + L * L. The longest line is the diagonal. */
static double line_margin(const CpRouteGrid *grid, double reach)
{
    const double step = (double)grid->step;
    return sqrt(reach * reach + 2.0 * step * step) - reach + sure;
}

/* The planes for one use of an item: one for the vias, and one for the tracks. */
typedef struct {
    CpRouteUse use;
    uint8_t *tracks;
    uint8_t *vias;
} Target;

static void mark_item(CpRouteRun *run, const CpRouteItem *item, Target target)
{
    CpRouteGrid *grid = &run->grid;
    const CpRouteUse use = target.use;
    const double reach = cp_route_reach(run->rule, item, use);
    if (reach < 0.0) {
        return;
    }
    const bool lines = (bool)(use != CP_ROUTE_USE_VIA);
    const double middle = reach + (double)item->shape.radius;
    Brush brush = {run, grid, target.vias, &item->shape, middle, lines ? line_margin(grid, middle) : 0.0,
                   lines};
    if (use == CP_ROUTE_USE_VIA) {
        mark_shape(&brush);
        return;
    }
    for (uint32_t slot = 0U; slot < grid->slot_count; ++slot) {
        const bool used = (bool)((item->layers >> grid->layer_of[slot] & 1U) != 0U
                                 && (grid->track_slots >> slot & 1U) != 0U);
        if (used) {
            brush.plane = &target.tracks[(size_t)slot * grid->points];
            mark_shape(&brush);
        }
    }
}

/* Close the places around a refused via, but not its own place. */
static void mark_anchor(CpRouteRun *run, const CpRouteItem *item)
{
    const CpRouteGrid *grid = &run->grid;
    const Target vias = {CP_ROUTE_USE_VIA, NULL, grid->via};
    const CpBoardPoint at = item->shape.points[0];
    const int32_t dx = at.x - grid->origin.x;
    const int32_t dy = at.y - grid->origin.y;
    const int32_t column = dx / grid->step;
    const int32_t row = dy / grid->step;
    const bool here = (bool)(dx >= 0 && dy >= 0 && column < grid->columns && row < grid->rows
                             && dx % grid->step == 0 && dy % grid->step == 0);
    uint8_t *place = &grid->via[here ? (size_t)row * (size_t)grid->columns + (size_t)column : 0U];
    const uint8_t before = *place;
    mark_item(run, item, vias);
    *place = here ? before : *place;
}

/* Close the places near one item. */
static void mark_all(CpRouteRun *run, const CpRouteItem *item)
{
    const CpRouteGrid *grid = &run->grid;
    const Target targets[] = {
        {CP_ROUTE_USE_NARROW, grid->narrow, NULL}, {CP_ROUTE_USE_VIA, NULL, grid->via},
        {CP_ROUTE_USE_WIDE, grid->wide, NULL},
        {CP_ROUTE_USE_NARROW, grid->fixed, NULL}, {CP_ROUTE_USE_VIA, NULL, grid->fixed_via}
    };
    const bool vias = (bool)(run->rule->via_size > 0);
    const bool fixed = (bool)(grid->fixed != grid->narrow && !item->movable);
    const bool used[] = {true, vias, grid->wide != grid->narrow, fixed, fixed && vias};
    for (uint32_t i = 0U; i < (uint32_t)(sizeof used / sizeof used[0]); ++i) {
        if (used[i]) {
            mark_item(run, item, targets[i]);
        }
    }
}

static bool item_in_grid(const CpRouteRun *run, uint32_t index)
{
    const CpRouteGrid *grid = &run->grid;
    const CpBoardBox *box = &run->boxes[index];
    const int64_t margin = cp_route_farthest(run->rule, cp_route_item(run, index))
        + (int64_t)2 * grid->step;
    const int64_t right = (int64_t)grid->origin.x + (int64_t)grid->columns * grid->step;
    const int64_t bottom = (int64_t)grid->origin.y + (int64_t)grid->rows * grid->step;
    return (bool)(box->min.x - margin <= right && box->min.y - margin <= bottom
                  && box->max.x + margin >= grid->origin.x
                  && box->max.y + margin >= grid->origin.y);
}

/* Close the places near the new vias of this call. */
static void mark_holes(CpRouteRun *run)
{
    const CpRouteGrid *grid = &run->grid;
    const uint32_t count = cp_route_items(run);
    for (uint32_t i = run->scene->item_count; i < count; ++i) {
        const CpRouteItem *item = cp_route_item(run, i);
        if (!item_in_grid(run, i)) {
            continue;
        }
        if (cp_route_is_anchor(run, i)) {
            mark_anchor(run, item);
        } else {
            mark_all(run, item);
        }
    }
    for (uint32_t i = 0U; i < grid->points && run->hole_count > 0U; ++i) {
        const bool closed = (bool)((grid->via[i] & (uint32_t)CP_ROUTE_POINT_CLOSED) != 0U);
        grid->via[i] |= closed ? (uint8_t)CP_ROUTE_NO_VIA : (uint8_t)0U;
    }
}

bool cp_route_grid_fill(CpRouteRun *run)
{
    CpRouteGrid *grid = &run->grid;
    const size_t cells = (size_t)grid->points * grid->slot_count;
    /* A search through the items has only one width. */
    const bool two_widths = (bool)(run->rule->width > run->rule->min_width && !run->flood
                                   && !run->through);
    const bool two_kinds = (bool)(run->through && run->movable);
    const uint8_t no_via = run->rule->via_size > 0 ? (uint8_t)0U : (uint8_t)CP_ROUTE_POINT_CLOSED;
    grid->narrow = cp_route_reserve(&run->arena, cells, 1U);
    grid->wide = two_widths ? cp_route_reserve(&run->arena, cells, 1U) : grid->narrow;
    grid->fixed = two_kinds ? cp_route_reserve(&run->arena, cells, 1U) : grid->narrow;
    grid->goal = cp_route_reserve(&run->arena, cells, 1U);
    grid->via = cp_route_reserve(&run->arena, grid->points, 1U);
    grid->fixed_via = two_kinds ? cp_route_reserve(&run->arena, grid->points, 1U) : grid->via;
    grid->turns = cp_route_reserve(&run->arena, grid->points, sizeof *grid->turns);
    cp_route_spend(run, (uint64_t)STEPS_PER_PLACE * (cells + run->scene->item_count));
    if (run->arena.full || !cp_route_has_work(run)) {
        return false;
    }
    for (size_t i = 0U; i < cells; ++i) {
        grid->narrow[i] = 0U;
        grid->wide[i] = 0U;
        grid->fixed[i] = 0U;
        grid->goal[i] = 0U;
    }
    for (uint32_t i = 0U; i < grid->points; ++i) {
        grid->via[i] = no_via;
        grid->fixed_via[i] = no_via;
    }
    mark_holes(run);
    for (uint32_t i = 0U; i < run->scene->item_count && cp_route_has_work(run); ++i) {
        if (item_in_grid(run, i)) {
            mark_all(run, cp_route_item(run, i));
        }
    }
    return cp_route_has_work(run);
}

/* ---- Goals --------------------------------------------------------------- */

bool cp_route_in_groups(const CpRouteRun *run, const CpRouteEnd *end, uint64_t groups)
{
    return (bool)((groups >> run->groups[end->group] & 1U) != 0U);
}

/* The largest distance of a point of the grid from the middle line of a track. With
 * half of the diagonal of a square, no way can cross the track without such a point.
 * But the end of the new track must have its middle on the copper of the track. The
 * finest grid is for places with little space: there, each place on the copper is
 * permitted. */
static double line_reach(const CpRouteRun *run, const CpRouteEnd *end)
{
    const double cross = 0.7072 * (double)run->grid.step;
    const double copper = (double)end->shape.radius;
    return cross < copper && run->grid.step > (int32_t)CP_ROUTE_FINEST_NM ? cross : copper;
}

/* How far the middle of new copper can be outside of the outline of an area. A negative
 * value is the distance that it needs from the outline. New copper needs half of its size
 * to the edge of the copper of the area, and this edge is outside of the outline by the
 * radius. On a layer without new tracks, only a via can reach the area. */
static double area_reach(const CpRouteRun *run, const CpRouteEnd *end, uint32_t layer)
{
    const bool tracks = (bool)((run->rule->layers >> layer & 1U) != 0U);
    return (double)end->shape.radius
        - (double)(tracks ? run->rule->min_width : run->rule->via_size) / 2.0;
}

bool cp_route_on_end(const CpRouteRun *run, const CpRouteEnd *end, const CpRouteVertex *vertex)
{
    const CpBoardPoint at = vertex->at;
    if (!end->shape.filled) {
        return (bool)(cp_route_point_gap(at, &end->shape) <= line_reach(run, end) + sure);
    }
    /* The marks of the grid can differ by an error of the calculation. */
    const double reach = area_reach(run, end, vertex->layer) + sure;
    const uint32_t sides = reach < 0.0 ? cp_geom_side_count(&end->shape) : 0U;
    bool in = (bool)(cp_route_point_gap(at, &end->shape) <= (reach < 0.0 ? sure : reach));
    for (uint32_t i = 0U; i < sides && in; ++i) {
        const CpGeomSide side = cp_geom_shape_side(&end->shape, i);
        const CpBoardPoint pair[2] = {side.from, side.to};
        const CpGeomShape line = {pair, 2U, 0, false};
        in = (bool)(cp_route_point_gap(at, &line) >= -reach);
    }
    return in;
}

/* A plane of the goals. */
typedef struct {
    uint8_t *places;
    uint32_t layer;
    uint8_t mark;
    bool remove;
} Goal;

/* Set or remove the mark at the points that are not farther than reach from a line. */
static void mark_near_line(const CpRouteGrid *grid, const Goal *goal, const CpGeomShape *line,
                           double reach)
{
    const Range rows = rows_of(grid, line, reach);
    for (int32_t row = rows.first; row <= rows.last; ++row) {
        const double y = (double)grid->origin.y + (double)row * (double)grid->step;
        const Range range = columns_in(grid, row_span(line, reach, y));
        uint8_t *places = &goal->places[(size_t)row * (size_t)grid->columns];
        for (int32_t x = range.first; x <= range.last; ++x) {
            const uint32_t others = places[x] & ~(uint32_t)goal->mark;
            places[x] = (uint8_t)(goal->remove ? others : others | goal->mark);
        }
    }
}

/* Mark the points of an area where new copper can end. The marks of this area come first,
 * and then the points near its outline get them too or lose them. So this does not change
 * the marks of another area. */
static void mark_area(CpRouteRun *run, const CpRouteEnd *end, const Goal *goal)
{
    CpRouteGrid *grid = &run->grid;
    const uint32_t here = (uint32_t)CP_ROUTE_AREA_HERE;
    const double reach = area_reach(run, end, goal->layer);
    const double beside = reach < 0.0 ? -reach - sure : reach;
    const uint32_t sides = beside < 0.0 ? 0U : cp_geom_side_count(&end->shape);
    const Brush brush = {run, grid, goal->places, &end->shape, 0.0, 0.0, false};
    const Goal area = {goal->places, goal->layer, (uint8_t)here, (bool)(reach < 0.0)};
    mark_inside(&brush, (uint8_t)here);
    for (uint32_t i = 0U; i < sides; ++i) {
        const CpGeomSide side = cp_geom_shape_side(&end->shape, i);
        const CpBoardPoint pair[2] = {side.from, side.to};
        const CpGeomShape line = {pair, 2U, 0, false};
        mark_near_line(grid, &area, &line, beside);
    }
    const Range rows = rows_of(grid, &end->shape, (double)end->shape.radius);
    const Range columns = columns_of(grid, &end->shape, (double)end->shape.radius);
    for (int32_t row = rows.first; row <= rows.last; ++row) {
        uint8_t *places = &goal->places[(size_t)row * (size_t)grid->columns];
        for (int32_t x = columns.first; x <= columns.last; ++x) {
            const uint32_t marks = places[x];
            places[x] = (uint8_t)((marks & here) != 0U ? (marks & ~here) | goal->mark : marks);
        }
    }
}

static void mark_goal(CpRouteRun *run, const CpRouteEnd *end, uint8_t mark)
{
    CpRouteGrid *grid = &run->grid;
    for (uint32_t slot = 0U; slot < grid->slot_count; ++slot) {
        const Goal goal = {&grid->goal[(size_t)slot * grid->points], grid->layer_of[slot], mark,
                           false};
        if ((end->layers >> grid->layer_of[slot] & 1U) == 0U) {
            continue;
        }
        if (end->shape.filled) {
            mark_area(run, end, &goal);
        } else {
            mark_near_line(grid, &goal, &end->shape, line_reach(run, end));
        }
    }
}

void cp_route_grid_goals(CpRouteRun *run)
{
    CpRouteGrid *grid = &run->grid;
    for (size_t i = 0U; i < (size_t)grid->points * grid->slot_count; ++i) {
        grid->goal[i] = 0U;
    }
    for (uint32_t i = 0U; i < run->end_count; ++i) {
        const CpRouteEnd *end = &run->ends[i];
        if (end->shape.count < 2U) {
            continue;
        }
        if (cp_route_in_groups(run, end, run->goals)) {
            mark_goal(run, end, (uint8_t)CP_ROUTE_GOAL_HERE);
        } else if (cp_route_in_groups(run, end, run->starts)) {
            mark_goal(run, end, (uint8_t)CP_ROUTE_START_HERE);
        }
    }
}

bool cp_route_can_end(const CpRouteRun *run, uint32_t place)
{
    const CpRouteGrid *grid = &run->grid;
    const uint32_t both = (uint32_t)grid->narrow[place] & (uint32_t)grid->via[place % grid->points];
    return (bool)(run->through || (both & (uint32_t)CP_ROUTE_POINT_CLOSED) == 0U);
}
