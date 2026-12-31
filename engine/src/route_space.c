#include "route_inner.h"

/* Distances between new copper and the items near it. The signs are exact: they
 * use whole numbers. A distance uses double, with an error far below 0.01 nm. */

enum {
    ALIGNMENT = 8,
    BIN_SIDE = 64,
    MIN_BIN_NM = 200000,
    /* The work to compare a line with one item in a square, and with one side of its shape. */
    STEPS_PER_ITEM = 4,
    STEPS_PER_SIDE = 8
};

/* Two distances with a smaller difference are equal. KiCad accepts 500 nm. */
static const double same_length = 0.01;

/* ---- Work -------------------------------------------------------------- */

void cp_route_spend(const CpRouteRun *run, uint64_t steps)
{
    run->result->work += steps;
}

bool cp_route_has_work(const CpRouteRun *run)
{
    return (bool)(run->result->work < run->result->work_limit);
}

/* ---- Memory ------------------------------------------------------------ */

void *cp_route_reserve(CpRouteArena *arena, size_t count, size_t size)
{
    const size_t align = (size_t)ALIGNMENT;
    size_t left = arena->size - arena->used;
    if (size == 0U || count > left / size || count * size > left - left % align) {
        arena->full = true;
        return NULL;
    }
    void *start = &arena->bytes[arena->used];
    size_t wanted = count * size;
    arena->used += wanted + (align - wanted % align) % align;
    return start;
}

/* ---- Items ------------------------------------------------------------- */

uint32_t cp_route_items(const CpRouteRun *run)
{
    return run->scene->item_count + run->hole_count;
}

const CpRouteItem *cp_route_item(const CpRouteRun *run, uint32_t index)
{
    return index < run->scene->item_count ? &run->scene->items[index]
        : &run->holes[index - run->scene->item_count];
}

bool cp_route_is_anchor(const CpRouteRun *run, uint32_t index)
{
    return (bool)(index >= run->scene->item_count + run->first_anchor);
}

static double larger(double left, double right)
{
    return left > right ? left : right;
}

static double via_reach(const CpRouteRule *rule, const CpRouteItem *item)
{
    const double copper = (double)rule->via_size / 2.0;
    const double hole = (double)rule->via_drill / 2.0;
    const bool same = (bool)(item->net == rule->net && item->net != CP_BOARD_NONE);
    switch (item->kind) {
    case CP_ROUTE_COPPER:
        return same ? -1.0
            : larger(copper + larger(item->clearance, rule->clearance),
                     hole + (double)rule->hole_clearance);
    case CP_ROUTE_HOLE:
        return larger(hole + (item->slot ? 0.0 : (double)rule->hole_to_hole),
                      same ? 0.0 : copper + (double)item->clearance);
    case CP_ROUTE_AREA:
        return !item->no_vias ? -1.0
            : larger(copper + (double)item->clearance,
                     item->copper ? hole + (double)rule->hole_clearance : -1.0);
    case CP_ROUTE_EDGE:
    default:
        return copper + (double)item->clearance;
    }
}

static double reach_of(const CpRouteRule *rule, const CpRouteItem *item, CpRouteUse use)
{
    if (use == CP_ROUTE_USE_VIA) {
        return via_reach(rule, item);
    }
    const bool same = (bool)(item->net == rule->net && item->net != CP_BOARD_NONE);
    const double half = (double)(use == CP_ROUTE_USE_WIDE ? rule->width : rule->min_width) / 2.0;
    switch (item->kind) {
    case CP_ROUTE_COPPER:
        return same ? -1.0 : half + larger(item->clearance, rule->clearance);
    case CP_ROUTE_HOLE:
        return same ? -1.0 : half + (double)item->clearance;
    case CP_ROUTE_AREA:
        return item->no_tracks ? half + (double)item->clearance : -1.0;
    case CP_ROUTE_EDGE:
    default:
        return half + (double)item->clearance;
    }
}

/* KiCad closes the opening of an arc only for copper that needs more space than the opening has. */
static bool is_open(const CpRouteItem *item, double needed)
{
    return (bool)(item->opening > 0 && needed <= (double)item->opening);
}

double cp_route_reach(const CpRouteRule *rule, const CpRouteItem *item, CpRouteUse use)
{
    const double reach = reach_of(rule, item, use);
    return is_open(item, reach) ? -1.0 : reach;
}

CpGeomStatus cp_route_item_gap(const CpGeomShape *copper, const CpRouteItem *item, double needed, int64_t *gap)
{
    CpGeomGap found = {0};
    if (is_open(item, needed)) {
        *gap = CP_ROUTE_NO_ITEM;
        return CP_GEOM_OK;
    }
    const CpGeomStatus status = cp_geom_distance(copper, &item->shape, &found);
    *gap = found.distance;
    return status;
}

/* ---- Distances --------------------------------------------------------- */

bool cp_route_too_near(double gap, double needed)
{
    return (bool)(gap < needed - same_length);
}

static double span(CpBoardPoint from, CpBoardPoint to)
{
    const CpGeomSide side = {from, to};
    return sqrt((double)cp_geom_square(side));
}

static double side_gap(CpGeomSide side, CpBoardPoint point)
{
    const int64_t along = cp_geom_along(side, point);
    if (along <= 0) {
        return span(side.from, point);
    }
    const int64_t square = cp_geom_square(side);
    if (along >= square) {
        return span(side.to, point);
    }
    return fabs((double)cp_geom_side_of(side, point)) / sqrt((double)square);
}

static bool crosses(CpGeomSide first, CpGeomSide second)
{
    const int64_t a = cp_geom_side_of(first, second.from);
    const int64_t b = cp_geom_side_of(first, second.to);
    const int64_t c = cp_geom_side_of(second, first.from);
    const int64_t d = cp_geom_side_of(second, first.to);
    return (bool)(((a > 0 && b < 0) || (a < 0 && b > 0)) && ((c > 0 && d < 0) || (c < 0 && d > 0)));
}

static double smaller(double left, double right)
{
    return left < right ? left : right;
}

static double line_gap(CpGeomSide first, CpGeomSide second)
{
    if (crosses(first, second)) {
        return 0.0;
    }
    return smaller(smaller(side_gap(first, second.from), side_gap(first, second.to)),
                   smaller(side_gap(second, first.from), side_gap(second, first.to)));
}

/* The part of a turn that this side makes around the point. */
static int32_t turn_of(CpGeomSide side, CpBoardPoint point)
{
    const bool down = (bool)(side.from.y <= point.y && side.to.y > point.y);
    const bool up = (bool)(side.to.y <= point.y && side.from.y > point.y);
    const int64_t turn = down || up ? cp_geom_side_of(side, point) : 0;
    if (down) {
        return turn > 0 ? 1 : 0;
    }
    return up && turn < 0 ? -1 : 0;
}

bool cp_route_inside(CpBoardPoint point, const CpGeomShape *shape)
{
    int32_t turns = 0;
    for (uint32_t i = 0U; i < shape->count; ++i) {
        turns += turn_of(cp_geom_shape_side(shape, i), point);
    }
    return (bool)(turns != 0);
}

/* The same with the sides in the strip of the point. */
static bool is_inside_strips(CpBoardPoint point, const CpGeomShape *shape,
                             const CpRouteStrips *strips)
{
    const CpBoardBox here = {point, point};
    const uint32_t strip = cp_route_strip_rows(strips, &here, 0).first;
    int32_t turns = 0;
    for (uint32_t i = strips->first[strip]; i < strips->first[strip + 1U]; ++i) {
        turns += turn_of(cp_geom_shape_side(shape, strips->list[i]), point);
    }
    return (bool)(turns != 0);
}

double cp_route_point_gap(CpBoardPoint point, const CpGeomShape *shape)
{
    if (shape->filled && cp_route_inside(point, shape)) {
        return 0.0;
    }
    const uint32_t sides = cp_geom_side_count(shape);
    double gap = span(shape->points[0], point);
    for (uint32_t i = 0U; i < sides; ++i) {
        gap = smaller(gap, side_gap(cp_geom_shape_side(shape, i), point));
    }
    return gap;
}

static CpBoardBox line_box(CpGeomSide line)
{
    const CpBoardBox box = {
        {line.from.x < line.to.x ? line.from.x : line.to.x,
         line.from.y < line.to.y ? line.from.y : line.to.y},
        {line.from.x > line.to.x ? line.from.x : line.to.x,
         line.from.y > line.to.y ? line.from.y : line.to.y}};
    return box;
}

static bool is_near(const CpBoardBox *box, const CpBoardBox *region, int64_t margin)
{
    return (bool)((int64_t)box->min.x - margin <= region->max.x
                  && (int64_t)box->max.x + margin >= region->min.x
                  && (int64_t)box->min.y - margin <= region->max.y
                  && (int64_t)box->max.y + margin >= region->min.y);
}

static bool is_side_near(CpGeomSide side, CpGeomSide line, const CpBoardBox *here, double reach)
{
    const CpBoardBox box = line_box(side);
    /* Most sides of a large zone are far away. */
    if (!is_near(&box, here, (int64_t)reach + 1)) {
        return false;
    }
    return cp_route_too_near(cp_geom_is_point(line) ? side_gap(side, line.from)
                                                    : line_gap(side, line), reach);
}

bool cp_route_is_beside(CpGeomSide line, const CpGeomShape *shape, double reach)
{
    const CpBoardBox here = line_box(line);
    const uint32_t sides = cp_geom_side_count(shape);
    const double first = side_gap(line, shape->points[0]);
    bool near = (bool)(cp_route_too_near(first, reach)
                       || (shape->filled && cp_route_inside(line.from, shape)));
    for (uint32_t i = 0U; i < sides && !near; ++i) {
        near = is_side_near(cp_geom_shape_side(shape, i), line, &here, reach);
    }
    return near;
}

/* The same for an outline with strips. */
static bool is_beside_strips(const CpRouteRun *run, CpGeomSide line, const CpGeomShape *shape,
                             const CpRouteStrips *strips, double reach)
{
    const CpBoardBox here = line_box(line);
    const CpRouteRows rows = cp_route_strip_rows(strips, &here, (int64_t)reach + 1);
    const uint32_t end = strips->first[rows.last + 1U];
    bool near = is_inside_strips(line.from, shape, strips);
    cp_route_spend(run, (uint64_t)STEPS_PER_SIDE * (1U + end - strips->first[rows.first]));
    for (uint32_t i = strips->first[rows.first]; i < end && !near; ++i) {
        near = is_side_near(cp_geom_shape_side(shape, strips->list[i]), line, &here, reach);
    }
    return near;
}

/* ---- Items near a line ------------------------------------------------- */

/* The columns and rows of the squares under a box, inside the limits. */
typedef struct {
    int32_t left;
    int32_t right;
    int32_t top;
    int32_t bottom;
} Cells;

static int32_t cell(const CpRouteBins *bins, int64_t distance, int32_t count) // NOLINT(bugprone-easily-swappable-parameters)
{
    const int64_t index = distance / bins->size;
    if (distance < 0) {
        return 0;
    }
    return index >= count ? count - 1 : (int32_t)index;
}

static Cells cells_of(const CpRouteBins *bins, const CpBoardBox *box, int64_t margin)
{
    const Cells cells = {
        cell(bins, (int64_t)box->min.x - margin - bins->region.min.x, bins->columns),
        cell(bins, (int64_t)box->max.x + margin - bins->region.min.x, bins->columns),
        cell(bins, (int64_t)box->min.y - margin - bins->region.min.y, bins->rows),
        cell(bins, (int64_t)box->max.y + margin - bins->region.min.y, bins->rows)};
    return cells;
}

int64_t cp_route_farthest(const CpRouteRule *rule, const CpRouteItem *item)
{
    const double wide = cp_route_reach(rule, item, CP_ROUTE_USE_WIDE);
    const double via = rule->via_size > 0 ? cp_route_reach(rule, item, CP_ROUTE_USE_VIA) : -1.0;
    const double most = larger(wide, via);
    return most < 0.0 ? -1 : (int64_t)most + 1;
}

/* The number of squares, and a square from its number. */
static uint32_t cell_count(const Cells *cells)
{
    return (uint32_t)(cells->right - cells->left + 1) * (uint32_t)(cells->bottom - cells->top + 1);
}

static uint32_t square_at(const CpRouteBins *bins, const Cells *cells, uint32_t number)
{
    const uint32_t across = (uint32_t)(cells->right - cells->left + 1);
    return ((uint32_t)cells->top + number / across) * (uint32_t)bins->columns
        + (uint32_t)cells->left + number % across;
}

/* Count one item in each square of its box. With a list, also write it. */
static void put_item(CpRouteBins *bins, const Cells *cells, uint32_t index)
{
    const uint32_t count = cell_count(cells);
    for (uint32_t i = 0U; i < count; ++i) {
        uint32_t *place = &bins->first[square_at(bins, cells, i)];
        if (bins->list != NULL) {
            *place -= 1U;
            bins->list[*place] = index;
        } else {
            *place += 1U;
        }
    }
}

static void put_items(CpRouteRun *run, const CpBoardBox *region)
{
    const uint32_t count = cp_route_items(run);
    for (uint32_t i = 0U; i < count; ++i) {
        const int64_t margin = cp_route_farthest(run->rule, cp_route_item(run, i));
        if (margin >= 0 && is_near(&run->boxes[i], region, margin)) {
            const Cells cells = cells_of(&run->bins, &run->boxes[i], margin);
            put_item(&run->bins, &cells, i);
        }
    }
}

bool cp_route_bins(CpRouteRun *run, CpBoardBox region)
{
    CpRouteBins *bins = &run->bins;
    const int64_t width = (int64_t)region.max.x - region.min.x + 1;
    const int64_t height = (int64_t)region.max.y - region.min.y + 1;
    const int64_t size = (width > height ? width : height) / (int64_t)BIN_SIDE + 1;
    *bins = (CpRouteBins){0};
    bins->region = region;
    bins->size = size > (int64_t)MIN_BIN_NM ? (int32_t)size : (int32_t)MIN_BIN_NM;
    bins->columns = (int32_t)(width / bins->size) + 1;
    bins->rows = (int32_t)(height / bins->size) + 1;
    const uint32_t squares = (uint32_t)bins->columns * (uint32_t)bins->rows;
    bins->first = cp_route_reserve(&run->arena, (size_t)squares + 1U, sizeof *bins->first);
    if (bins->first == NULL) {
        return false;
    }
    for (uint32_t i = 0U; i <= squares; ++i) {
        bins->first[i] = 0U;
    }
    put_items(run, &region);
    uint32_t total = 0U;
    for (uint32_t i = 0U; i <= squares; ++i) {
        total += bins->first[i];
        bins->first[i] = total;
    }
    bins->list_count = total;
    bins->list = cp_route_reserve(&run->arena, (size_t)total + 1U, sizeof *bins->list);
    if (bins->list == NULL) {
        return false;
    }
    /* Each square now has the end of its part, and the writing goes to its start. */
    put_items(run, &region);
    return true;
}

static bool item_is_clear(const CpRouteRun *run, const CpRouteProbe *probe, uint32_t index)
{
    const CpRouteItem *item = cp_route_item(run, index);
    if (probe->use != CP_ROUTE_USE_VIA && (item->layers >> probe->layer & 1U) == 0U) {
        return true;
    }
    const double needed = cp_route_reach(run->rule, item, probe->use);
    const CpBoardBox box = line_box(probe->line);
    const CpGeomSide apart = {probe->line.from, item->shape.points[0]};
    if (cp_route_is_anchor(run, index) && cp_geom_is_point(apart)) {
        return true;
    }
    if (needed < 0.0 || !is_near(&run->boxes[index], &box, (int64_t)needed + 1)) {
        return true;
    }
    const double reach = needed + (double)item->shape.radius;
    const CpRouteStrips *strips = item->shape.count > 2U ? cp_route_strips_of(run, index) : NULL;
    if (strips != NULL) {
        return (bool)!is_beside_strips(run, probe->line, &item->shape, strips, reach);
    }
    cp_route_spend(run, (uint64_t)STEPS_PER_SIDE * item->shape.count);
    return (bool)!cp_route_is_beside(probe->line, &item->shape, reach);
}

bool cp_route_near_hole(const CpRouteRun *run, CpBoardPoint at)
{
    const CpRouteProbe probe = {{at, at}, 0U, CP_ROUTE_USE_VIA};
    const uint32_t count = cp_route_items(run);
    bool near = false;
    for (uint32_t i = run->scene->item_count; i < count && !near; ++i) {
        near = (bool)!item_is_clear(run, &probe, i);
    }
    return near;
}

/* The squares know only the items near their region. */
static bool in_bins(const CpRouteBins *bins, const CpBoardBox *box)
{
    return (bool)(box->min.x >= bins->region.min.x && box->min.y >= bins->region.min.y
                  && box->max.x <= bins->region.max.x && box->max.y <= bins->region.max.y);
}

bool cp_route_is_clear(const CpRouteRun *run, const CpRouteProbe *probe)
{
    const CpRouteBins *bins = &run->bins;
    const CpBoardBox box = line_box(probe->line);
    if (!in_bins(bins, &box)) {
        return false;
    }
    const Cells cells = cells_of(bins, &box, 0);
    const uint32_t count = cell_count(&cells);
    bool clear = true;
    for (uint32_t i = 0U; i < count && clear; ++i) {
        const uint32_t square = square_at(bins, &cells, i);
        cp_route_spend(run, (uint64_t)STEPS_PER_ITEM
                                * (1U + bins->first[square + 1U] - bins->first[square]));
        for (uint32_t k = bins->first[square]; k < bins->first[square + 1U] && clear; ++k) {
            clear = item_is_clear(run, probe, bins->list[k]);
        }
    }
    return clear;
}

/* Add the object of an item in the way once. A new via of this call has no object. */
static void add_blocker(CpRouteRun *run, const CpRouteProbe *probe, uint32_t index)
{
    if (index >= run->scene->item_count || item_is_clear(run, probe, index)) {
        return;
    }
    CpRouteResult *result = run->result;
    const uint32_t object = run->scene->items[index].object;
    for (uint32_t i = 0U; i < result->blocker_count; ++i) {
        if (result->blockers[i] == object) {
            return;
        }
    }
    if (result->blocker_count >= (uint32_t)CP_ROUTE_MAX_BLOCKERS) {
        result->more_blockers = true;
        return;
    }
    result->blockers[result->blocker_count] = object;
    result->blocker_count++;
}

void cp_route_add_blockers(CpRouteRun *run, const CpRouteProbe *probe)
{
    const CpRouteBins *bins = &run->bins;
    const CpBoardBox box = line_box(probe->line);
    const Cells cells = cells_of(bins, &box, 0);
    const uint32_t count = cell_count(&cells);
    for (uint32_t i = 0U; i < count; ++i) {
        const uint32_t square = square_at(bins, &cells, i);
        for (uint32_t k = bins->first[square]; k < bins->first[square + 1U]; ++k) {
            add_blocker(run, probe, bins->list[k]);
        }
    }
}
