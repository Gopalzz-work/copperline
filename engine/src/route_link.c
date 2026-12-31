#include "route_inner.h"

/* The ways between a pad and the grid.
 *
 * The middle of a pad is usually not a point of the grid. A track must leave a
 * narrow pad exactly along its middle line, or it is too near to the next pad.
 * So a link goes from the middle in one of the eight directions, and after the
 * pads it changes to the nearest line of the grid with one corner of 135 degrees.
 *
 * A link can also start with a via in the middle of the pad, and then leave it on another
 * layer.
 *
 * The finest grid must show that a pad is closed, so there the links of each pad are as long
 * as possible. Most of them are not necessary: a track can take a shorter link and go on
 * beside it on the grid. The list does not have these. So it has space for the links of many
 * pads, and the way of one pad does not depend on the number of the others. */

enum {
    /* The copper of a via is wider than a track, so there is space for a corner near it. */
    VIA_STEPS = 2,
    /* On the finest grid, the list has all links up to this number of steps. */
    FIRST_STEPS = 4,
    /* The two lines of the grid beside a link. */
    SIDES = 2
};

static const int32_t step_x[CP_ROUTE_DIRECTIONS] = {1, 1, 0, -1, -1, -1, 0, 1};
static const int32_t step_y[CP_ROUTE_DIRECTIONS] = {0, 1, 1, 1, 0, -1, -1, -1};

/* One end on one layer. column and row are the point of the grid at the upper left
 * of the end, or at the end. They can be -1. via_cost is 0 when the end is on the layer of
 * the slot. */
typedef struct {
    CpRouteRun *run;
    uint32_t end;
    uint8_t slot;
    uint8_t layer;
    bool via_closed;
    uint32_t via_cost;
    CpBoardPoint at;
    int32_t column;
    int32_t row;
    /* The largest number of steps, and the number up to which the list has all links. */
    int32_t steps;
    int32_t all;
} Exit;

/* The width of a track that can go through a link. */
typedef enum {
    WAY_CLOSED = 0,
    WAY_NARROW = 1,
    WAY_WIDE = 2
} Way;

/* One direction from an end. step is the number of the line of the grid across it. ways has
 * the last link to each of the two lines beside it. */
typedef struct {
    uint8_t out;
    int32_t step;
    Way ways[SIDES];
} Ray;

/* A corner, and the point of the grid behind it. */
typedef struct {
    CpBoardPoint corner;
    int32_t column;
    int32_t row;
} Turn;

uint8_t cp_route_direction(CpBoardPoint from, CpBoardPoint to)
{
    const int64_t dx = (int64_t)to.x - from.x;
    const int64_t dy = (int64_t)to.y - from.y;
    const bool straight = (bool)(dx == 0 || dy == 0 || dx == dy || dx == -dy);
    if (!straight || (dx == 0 && dy == 0)) {
        return (uint8_t)CP_ROUTE_NO_DIRECTION;
    }
    const int32_t x = (dx > 0 ? 1 : 0) - (dx < 0 ? 1 : 0);
    const int32_t y = (dy > 0 ? 1 : 0) - (dy < 0 ? 1 : 0);
    uint8_t direction = 0U;
    for (uint8_t i = 0U; i < (uint8_t)CP_ROUTE_DIRECTIONS; ++i) {
        direction = step_x[i] == x && step_y[i] == y ? i : direction;
    }
    return direction;
}

uint32_t cp_route_turn(uint8_t first, uint8_t second)
{
    if (first >= (uint8_t)CP_ROUTE_FREE || second >= (uint8_t)CP_ROUTE_FREE) {
        return 0U;
    }
    const uint32_t around = ((uint32_t)first + (uint32_t)CP_ROUTE_DIRECTIONS - second)
        % (uint32_t)CP_ROUTE_DIRECTIONS;
    return around <= 4U ? around : (uint32_t)CP_ROUTE_DIRECTIONS - around;
}

uint32_t cp_route_cost(const CpRouteGrid *grid, int64_t dx, int64_t dy)
{
    const int64_t x = dx < 0 ? -dx : dx;
    const int64_t y = dy < 0 ? -dy : dy;
    const int64_t less = x < y ? x : y;
    const int64_t more = x < y ? y : x;
    const int64_t cost = (more - less) * (int64_t)CP_ROUTE_STEP_COST
        + less * (int64_t)CP_ROUTE_DIAGONAL;
    return (uint32_t)(cost / grid->step);
}

/* ---- One link ------------------------------------------------------------ */

static bool leg_is_clear(const Exit *from, CpGeomSide leg, CpRouteUse use)
{
    const CpRouteProbe probe = {leg, from->run->grid.layer_of[from->slot], use};
    return cp_route_is_clear(from->run, &probe);
}

static CpBoardPoint grid_point(const Exit *from, int32_t column, int32_t row) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpRouteGrid *grid = &from->run->grid;
    const CpBoardPoint at = {grid->origin.x + column * grid->step,
                             grid->origin.y + row * grid->step};
    return at;
}

static bool in_grid(const CpRouteGrid *grid, int32_t column, int32_t row) // NOLINT(bugprone-easily-swappable-parameters)
{
    return (bool)(column >= 0 && row >= 0 && column < grid->columns && row < grid->rows);
}

/* Add the link over this corner. Return false when the straight part is closed: a
 * longer link in this direction is then closed too. */
static bool add_link(const Exit *from, uint8_t out, const Turn *turn, Way *way)
{
    CpRouteRun *run = from->run;
    const CpRouteGrid *grid = &run->grid;
    CpRouteSearch *search = &run->search;
    *way = WAY_CLOSED;
    if (!in_grid(grid, turn->column, turn->row)) {
        return false;
    }
    if (search->link_count >= (uint32_t)CP_ROUTE_MAX_LINKS) {
        search->full = true;
        return false;
    }
    const CpBoardPoint point = grid_point(from, turn->column, turn->row);
    const CpGeomSide first = {from->at, turn->corner};
    const CpGeomSide second = {turn->corner, point};
    const bool two = (bool)!cp_geom_is_point(second);
    const bool wide = (bool)(leg_is_clear(from, first, CP_ROUTE_USE_WIDE)
                             && leg_is_clear(from, second, CP_ROUTE_USE_WIDE));
    const bool start = (bool)(wide || leg_is_clear(from, first, CP_ROUTE_USE_NARROW));
    const bool open = (bool)(wide || (start && leg_is_clear(from, second, CP_ROUTE_USE_NARROW)));
    if (!open && !run->through) {
        return start;
    }
    *way = wide ? WAY_WIDE : WAY_NARROW;
    const uint32_t factor = wide ? 1U
        : (uint32_t)(open ? CP_ROUTE_NARROW_FACTOR : CP_ROUTE_BLOCKED_FACTOR);
    CpRouteLink link = {0};
    link.at = from->at;
    link.corner = turn->corner;
    link.point = (uint32_t)turn->row * (uint32_t)grid->columns + (uint32_t)turn->column;
    link.cost = cp_route_cost(grid, (int64_t)point.x - from->at.x, (int64_t)point.y - from->at.y)
        * factor + (two ? search->bend_cost : 0U) + from->via_cost;
    link.end = from->end;
    link.slot = from->slot;
    link.layer = from->layer;
    link.out = out;
    link.in = two ? cp_route_direction(turn->corner, point) : out;
    link.narrow = (bool)!wide;
    link.closed = (bool)(!open || from->via_closed);
    search->links[search->link_count] = link;
    search->link_count++;
    return true;
}

/* Can a track take the last link to this side, and then go one step on the grid to the
 * point of this link? */
static bool is_beside_last(const Exit *from, const Ray *ray, const Turn *turn, Way way)
{
    const CpRouteGrid *grid = &from->run->grid;
    const int32_t column = turn->column - step_x[ray->out];
    const int32_t row = turn->row - step_y[ray->out];
    const size_t start = (size_t)from->slot * grid->points;
    const uint8_t *plane = way == WAY_WIDE ? &grid->wide[start] : &grid->narrow[start];
    if (way == WAY_CLOSED || !in_grid(grid, turn->column, turn->row)
        || !in_grid(grid, column, row)) {
        return false;
    }
    const uint32_t columns = (uint32_t)grid->columns;
    return (bool)!cp_route_line_closed(plane, (uint32_t)row * columns + (uint32_t)column, ray->out,
                                       (uint32_t)turn->row * columns + (uint32_t)turn->column);
}

/* Add the link to one side, if it is necessary. Return false when each longer link in this
 * direction is closed. */
static bool link_side(const Exit *from, Ray *ray, uint32_t side, const Turn *turn)
{
    Way *way = &ray->ways[side];
    if (ray->step >= from->all && is_beside_last(from, ray, turn, *way)) {
        return true;
    }
    return add_link(from, ray->out, turn, way);
}

/* ---- The links of one direction ------------------------------------------ */

static int32_t distance(int32_t left, int32_t right)
{
    return left > right ? left - right : right - left;
}

/* Along a row or column of the board, and then to one of the two nearest lines of
 * the grid. */
static bool straight_link(const Exit *from, Ray *ray)
{
    const int32_t n = ray->step;
    const bool flat = (bool)(step_y[ray->out] == 0);
    const int32_t sign = flat ? step_x[ray->out] : step_y[ray->out];
    const int32_t across = (flat ? from->column : from->row) + (sign > 0 ? n + 1 : -n);
    const int32_t beside = flat ? from->row : from->column;
    bool open = false;
    for (int32_t i = 0; i < (int32_t)SIDES; ++i) {
        Turn turn = {from->at, flat ? across : beside + i, flat ? beside + i : across};
        const CpBoardPoint point = grid_point(from, turn.column, turn.row);
        const int32_t along = flat ? distance(point.x, from->at.x) : distance(point.y, from->at.y);
        const int32_t shift = flat ? distance(point.y, from->at.y) : distance(point.x, from->at.x);
        if (along < shift || (i == 1 && shift == from->run->grid.step)) {
            /* Too near for the corner, or the end is on the first line. */
            open = (bool)(open || along < shift);
            continue;
        }
        turn.corner.x = flat ? point.x - sign * shift : from->at.x;
        turn.corner.y = flat ? from->at.y : point.y - sign * shift;
        open = (bool)(link_side(from, ray, (uint32_t)i, &turn) || open);
    }
    return open;
}

/* The next line of the grid from a position, in the direction of sign. */
static int32_t next_line(int64_t position, int32_t step, int32_t sign) // NOLINT(bugprone-easily-swappable-parameters)
{
    const int64_t down = position >= 0 ? position / step
        : -((-position + (int64_t)step - 1) / step);
    return (int32_t)(sign < 0 || down * step == position ? down : down + 1);
}

/* Along a diagonal to a line of the grid, and then along this line. */
static bool diagonal_link(const Exit *from, Ray *ray)
{
    const CpRouteGrid *grid = &from->run->grid;
    const int32_t n = ray->step;
    const int32_t sx = step_x[ray->out];
    const int32_t sy = step_y[ray->out];
    Turn turn = {from->at, from->column + (sx > 0 ? n + 1 : -n), from->row + (sy > 0 ? n + 1 : -n)};
    const CpBoardPoint line = grid_point(from, turn.column, turn.row);
    const int32_t row = turn.row;
    bool open = false;
    /* To the column. */
    int32_t length = distance(line.x, from->at.x);
    turn.corner.x = line.x;
    turn.corner.y = from->at.y + sy * length;
    turn.row = next_line((int64_t)turn.corner.y - grid->origin.y, grid->step, sy);
    open = (bool)(length == 0 || link_side(from, ray, 0U, &turn));
    /* To the row. */
    length = distance(line.y, from->at.y);
    turn.row = row;
    turn.corner.x = from->at.x + sx * length;
    turn.corner.y = line.y;
    turn.column = next_line((int64_t)turn.corner.x - grid->origin.x, grid->step, sx);
    return (bool)(length == 0 || link_side(from, ray, 1U, &turn) || open);
}

static void link_exit(const Exit *from)
{
    const CpBoardPoint first = grid_point(from, from->column, from->row);
    if (first.x == from->at.x && first.y == from->at.y) {
        const Turn here = {from->at, from->column, from->row};
        Way way = WAY_CLOSED;
        (void)add_link(from, (uint8_t)CP_ROUTE_FREE, &here, &way);
        return;
    }
    for (uint8_t out = 0U; out < (uint8_t)CP_ROUTE_DIRECTIONS; ++out) {
        Ray ray = {out, 0, {WAY_CLOSED, WAY_CLOSED}};
        bool open = true;
        while (ray.step < from->steps && open && cp_route_has_work(from->run)) {
            open = out % 2U == 0U ? straight_link(from, &ray) : diagonal_link(from, &ray);
            ray.step++;
        }
    }
}

/* ---- All links of a group ------------------------------------------------ */

/* The number of places of an end where a link can start: a pad or via, or the two
 * ends of a track of the scene. An end that is not near the region has none. */
static uint32_t exits_of(const CpRouteRun *run, uint32_t index, uint64_t groups)
{
    const CpRouteEnd *end = &run->ends[index];
    const CpBoardBox *box = &run->end_boxes[index];
    const CpBoardBox *region = &run->bins.region;
    const bool near = (bool)(box->max.x >= region->min.x && box->min.x <= region->max.x
                             && box->max.y >= region->min.y && box->min.y <= region->max.y);
    const bool used = (bool)(near && cp_route_in_groups(run, end, groups) && !end->shape.filled
                             && (end->shape.count == 1U || index < run->scene->end_count));
    return used ? end->shape.count : 0U;
}

/* Is this place in the region of the search? It can be beside the last line of the grid. */
static bool in_region(const CpBoardBox *region, CpBoardPoint at)
{
    return (bool)(at.x >= region->min.x && at.x <= region->max.x && at.y >= region->min.y
                  && at.y <= region->max.y);
}

/* The finest grid shows that a way is closed. */
static bool is_proof(const CpRouteRun *run)
{
    return (bool)(run->grid.step <= (int32_t)CP_ROUTE_FINEST_NM && !run->through);
}

/* The number of steps from an end until a track is beside the next pads. When there are
 * many ends, each one gets less, but not on the finest grid. */
static int32_t link_steps(const CpRouteRun *run, const CpRouteEnd *end, uint32_t exits)
{
    if (is_proof(run)) {
        return (int32_t)CP_ROUTE_LINK_STEPS;
    }
    const int64_t length = (int64_t)end->shape.radius + run->rule->clearance + run->rule->width;
    const int64_t steps = run->grid.step > (int32_t)CP_ROUTE_FINEST_NM
        ? length / run->grid.step + 3 : (int64_t)CP_ROUTE_LINK_STEPS;
    const int64_t share = (int64_t)CP_ROUTE_MAX_LINKS / 2 / (int64_t)(2 * CP_ROUTE_DIRECTIONS)
        / (exits > 0U ? exits : 1U);
    int64_t most = share < (int64_t)CP_ROUTE_LINK_STEPS ? share : (int64_t)CP_ROUTE_LINK_STEPS;
    most = most < 2 ? 2 : most;
    return (int32_t)(steps < most ? steps : most);
}

static uint8_t first_layer(uint32_t layers)
{
    uint8_t layer = 0U;
    while ((layers >> layer & 1U) == 0U && layer + 1U < (uint8_t)CP_ROUTE_MAX_LAYERS) {
        layer++;
    }
    return layer;
}

/* The links to the layers that the end does not have, with a via in its middle. */
static void link_vias(const Exit *start, const CpRouteEnd *end)
{
    const CpRouteRun *run = start->run;
    const CpRouteGrid *grid = &run->grid;
    const CpRouteProbe probe = {{start->at, start->at}, 0U, CP_ROUTE_USE_VIA};
    const bool closed = (bool)(run->rule->via_size == 0 || !cp_route_is_clear(run, &probe));
    if (run->rule->via_size == 0 || end->shape.count > 1U || (closed && !run->through)
        || cp_route_near_hole(run, start->at)) {
        return;
    }
    Exit from = *start;
    from.layer = first_layer(end->layers);
    from.via_closed = closed;
    from.via_cost = run->search.via_cost
        * (closed ? (uint32_t)CP_ROUTE_CLOSED_VIA_FACTOR : 1U);
    from.steps = from.steps < (int32_t)VIA_STEPS ? from.steps : (int32_t)VIA_STEPS;
    for (uint32_t slot = 0U; slot < grid->slot_count; ++slot) {
        const bool other = (bool)((end->layers >> grid->layer_of[slot] & 1U) == 0U
                                  && (grid->track_slots >> slot & 1U) != 0U);
        from.slot = (uint8_t)slot;
        if (other) {
            link_exit(&from);
        }
    }
}

static void link_layers(Exit *from, const CpRouteEnd *end)
{
    const CpRouteGrid *grid = &from->run->grid;
    if (!in_region(&from->run->bins.region, from->at)) {
        return;
    }
    from->column = next_line((int64_t)from->at.x - grid->origin.x, grid->step, -1);
    from->row = next_line((int64_t)from->at.y - grid->origin.y, grid->step, -1);
    for (uint32_t slot = 0U; slot < grid->slot_count; ++slot) {
        const bool used = (bool)((end->layers >> grid->layer_of[slot] & 1U) != 0U
                                 && (grid->track_slots >> slot & 1U) != 0U);
        from->slot = (uint8_t)slot;
        from->layer = grid->layer_of[slot];
        if (used) {
            link_exit(from);
        }
    }
    link_vias(from, end);
}

void cp_route_links(CpRouteRun *run, uint64_t groups)
{
    uint32_t exits = 0U;
    for (uint32_t i = 0U; i < run->end_count; ++i) {
        exits += exits_of(run, i, groups);
    }
    for (uint32_t i = 0U; i < run->end_count; ++i) {
        const uint32_t count = exits_of(run, i, groups);
        for (uint32_t k = 0U; k < count; ++k) {
            Exit from = {run, i, 0U, 0U, false, 0U, run->ends[i].shape.points[k], 0, 0, 0, 0};
            from.steps = link_steps(run, &run->ends[i], exits * run->grid.slot_count);
            from.all = is_proof(run) ? (int32_t)FIRST_STEPS : from.steps;
            link_layers(&from, &run->ends[i]);
        }
    }
    /* Without work that is left, some links are missing. */
    run->search.full = (bool)(run->search.full || !cp_route_has_work(run));
}
