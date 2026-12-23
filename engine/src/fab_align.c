#include "fab.h"

/* KiCad writes the netlist relative to the drill origin that is saved in the
 * board, also when the other files are absolute. This file finds the origin that
 * agrees with the most holes and pads of the package. The holes come first: the
 * netlist gives the position of a pad, and the copper of a pad can have an offset
 * from it. */

enum {
    ALIGN_SAMPLE = 64,
    ALIGN_TRIES = 8,
    /* A tenth of all steps. The other checks need the rest. */
    ALIGN_STEPS = 100000000,
    ORDER_STEPS = 16,
    /* The largest offset between the position and the copper of a pad. */
    OFFSET_NM = 3000000
};

/* What an origin costs. One hole that is missing counts more than all pads, and one
 * point outside of the pads more than all points that are not in the middle. */
#define COST_MIDDLE 1ULL
#define COST_PAD (1ULL << 20U)
#define COST_HOLE (1ULL << 40U)
#define COST_NONE UINT64_MAX

/* The search for one netlist. It starts with the holes, and uses only the pads when
 * the holes do not give an origin. */
typedef struct {
    CpFabWork *work;
    bool holes;
    /* The points that give the origin, and some of them from all parts of the list. */
    size_t used;
    uint32_t sample[ALIGN_SAMPLE];
    size_t sample_count;
    /* The best origin. found says that it agrees with most points. */
    CpGerberPoint origin;
    uint64_t cost;
    bool found;
} Align;

/* Keep the pads of one outer layer as holes without a diameter. The number of the
 * object is in the place of the file. */
static void add_pads(CpFabWork *work, const CpFabLayer *layer)
{
    for (size_t i = layer->first; i < layer->end; ++i) {
        const CpGerberObject *object = &work->store.objects[i];
        if (object->kind != CP_GERBER_FLASH || object->function == CP_GERBER_FUNCTION_VIA_PAD
            || object->shapes == 0U) {
            continue;
        }
        if (work->pads.count < (size_t)CP_DRILL_MAX_HOLES) {
            CpDrillHole pad = {object->a, object->a, 0, (uint32_t)i, 0U, 0U, false, false};
            work->pads.holes[work->pads.count] = pad;
        }
        work->pads.count++;
    }
}

/* Without a place for all pads, use only the holes. */
static void find_pads(CpFabWork *work)
{
    work->pads.count = 0U;
    if (work->layer_count > 0U) {
        add_pads(work, &work->layers[0]);
    }
    if (work->layer_count > 1U) {
        add_pads(work, &work->layers[work->layer_count - 1U]);
    }
    if (work->pads.count > (size_t)CP_DRILL_MAX_HOLES) {
        work->pads.count = 0U;
    }
    cp_fab_sort_holes(&work->pads, work->pad_order);
}

static bool in_range(int64_t x, int64_t y) // NOLINT(bugprone-easily-swappable-parameters)
{
    return (bool)(x <= CP_GERBER_MAX_NM && x >= -(int64_t)CP_GERBER_MAX_NM
                  && y <= CP_GERBER_MAX_NM && y >= -(int64_t)CP_GERBER_MAX_NM);
}

static bool same_middle(CpGerberPoint left, CpGerberPoint right)
{
    return (bool)(cp_fab_difference(left.x, right.x) <= (int64_t)CP_FAB_POSITION_NM
                  && cp_fab_difference(left.y, right.y) <= (int64_t)CP_FAB_POSITION_NM);
}

/* The hole of a point in the coordinates of the files, or CP_DRILL_MAX_HOLES. */
static size_t hole_of(CpFabWork *work, const CpFabPoint *point)
{
    const CpDrillList *list = &work->drills;
    size_t i = cp_fab_first_hole(list, work->hole_order, point->at.x - (int32_t)CP_FAB_POSITION_NM);
    while (i < list->count) {
        uint32_t index = work->hole_order[i];
        if (cp_fab_hole_middle(&list->holes[index]).x > point->at.x + (int32_t)CP_FAB_POSITION_NM
            || !cp_gerber_step(&work->grid, 1U)) {
            break;
        }
        if (cp_fab_same_hole(point, &list->holes[index])) {
            return index;
        }
        i++;
    }
    return CP_DRILL_MAX_HOLES;
}

/* The point is in the box of the pad, but not in its middle. */
static bool in_pad(const CpFabWork *work, uint32_t object, CpGerberPoint at)
{
    const CpGerberObject *pad = &work->store.objects[object];
    bool inside = false;
    for (uint32_t i = 0U; i < pad->shapes && i < 4U; ++i) {
        const CpGerberBox *box = &work->store.shapes[pad->shape + i].box;
        inside = (bool)(inside || (at.x >= box->left && at.x <= box->right
                                   && at.y >= box->bottom && at.y <= box->top));
    }
    return inside;
}

/* What the pad at a point in the coordinates of the files costs. */
static uint64_t pad_cost(CpFabWork *work, CpGerberPoint at)
{
    const CpDrillList *list = &work->pads;
    uint64_t cost = COST_PAD;
    size_t i = cp_fab_first_hole(list, work->pad_order, at.x - (int32_t)OFFSET_NM);
    while (i < list->count && cost > 0U) {
        const CpDrillHole *pad = &list->holes[work->pad_order[i]];
        if (pad->a.x > at.x + (int32_t)OFFSET_NM || !cp_gerber_step(&work->grid, 1U)) {
            break;
        }
        if (same_middle(pad->a, at)) {
            cost = 0U;
        } else if (cost > COST_MIDDLE && in_pad(work, pad->file, at)) {
            cost = COST_MIDDLE;
        }
        i++;
    }
    return cost;
}

/* What one point costs when it moves by origin. */
static uint64_t point_cost(CpFabWork *work, size_t index, CpGerberPoint origin)
{
    CpFabPoint moved = work->netlist.points[index];
    bool drilled = (bool)(moved.drill > 0);
    int64_t x = (int64_t)moved.at.x + origin.x;
    int64_t y = (int64_t)moved.at.y + origin.y;
    if (!in_range(x, y) || !cp_gerber_step(&work->grid, ORDER_STEPS)) {
        return drilled ? COST_HOLE : COST_PAD;
    }
    moved.at.x = (int32_t)x;
    moved.at.y = (int32_t)y;
    if (!drilled) {
        return pad_cost(work, moved.at);
    }
    return hole_of(work, &moved) == (size_t)CP_DRILL_MAX_HOLES ? COST_HOLE : 0U;
}

/* The points that a part of the search uses: those with a hole, or the others. */
static bool uses(const CpFabWork *work, size_t index, bool drilled)
{
    size_t places = drilled ? work->drills.count : work->pads.count;
    return (bool)((work->netlist.points[index].drill > 0) == drilled && places > 0U);
}

/* The origin leaves less than half of these points without a hole or a pad. */
static bool agrees(const Align *align, uint64_t cost, size_t count)
{
    uint64_t missed = cost / (align->holes ? COST_HOLE : COST_PAD);
    return (bool)(cost != COST_NONE && 2U * missed < (uint64_t)count);
}

/* Add the cost of all points with a hole, or of all others. Stop at end, because
 * this origin is then not better, and when the search has used its steps. */
static uint64_t add_costs(const Align *align, bool drilled, CpGerberPoint origin, uint64_t cost,
                          uint64_t end)
{
    CpFabWork *work = align->work;
    for (size_t i = 0U; i < work->netlist.count && cost < end; ++i) {
        /* A point of the other kind takes a step too. */
        bool step = cp_gerber_step(&work->grid, 1U);
        if (!step || work->grid.steps >= (uint64_t)ALIGN_STEPS) {
            return COST_NONE;
        }
        cost += uses(work, i, drilled) ? point_cost(work, i, origin) : 0U;
    }
    return cost;
}

/* In a regular grid of holes, an origin that is wrong by one row agrees with most
 * points, so use all points. */
static uint64_t full_cost(const Align *align, CpGerberPoint origin, uint64_t end)
{
    uint64_t cost = align->holes ? add_costs(align, true, origin, 0U, end) : 0U;
    return cost < end ? add_costs(align, false, origin, cost, end) : cost;
}

/* Keep this origin if it agrees with most points and costs less than the best one.
 * The points of the sample come first, because most origins do not agree with
 * them. */
static void try_origin(Align *align, CpGerberPoint origin)
{
    uint64_t end = align->found ? align->cost : COST_NONE;
    uint64_t cost = 0U;
    for (size_t i = 0U; i < align->sample_count && cost < end; ++i) {
        cost += point_cost(align->work, align->sample[i], origin);
    }
    if (cost >= end || !agrees(align, cost, align->sample_count)) {
        return;
    }
    cost = full_cost(align, origin, end);
    if (cost < end && agrees(align, cost, align->used) && !align->work->grid.incomplete) {
        align->origin = origin;
        align->cost = cost;
        align->found = true;
    }
}

/* The search can find a better origin and has steps for it. */
static bool can_try(const Align *align)
{
    bool done = (bool)(align->found && align->cost < (align->holes ? COST_PAD : COST_MIDDLE));
    return (bool)(!done && !align->work->grid.incomplete
                  && align->work->grid.steps < (uint64_t)ALIGN_STEPS);
}

static void add_corner(CpGerberBox *box, CpGerberPoint at)
{
    box->left = at.x < box->left ? at.x : box->left;
    box->right = at.x > box->right ? at.x : box->right;
    box->bottom = at.y < box->bottom ? at.y : box->bottom;
    box->top = at.y > box->top ? at.y : box->top;
}

/* Try the origins that put the outer points on the outer holes or pads. If nothing
 * is missing there, one of them is correct, also in a large grid. The netlist does
 * not have each hole without plating. */
static void try_corners(Align *align)
{
    const CpFabWork *work = align->work;
    const CpDrillList *list = align->holes ? &work->drills : &work->pads;
    CpGerberBox points = {INT32_MAX, INT32_MAX, INT32_MIN, INT32_MIN};
    CpGerberBox places = points;
    for (size_t i = 0U; i < work->netlist.count; ++i) {
        const CpFabPoint *point = &work->netlist.points[i];
        if (uses(work, i, align->holes) && (!align->holes || point->plated)) {
            add_corner(&points, point->at);
        }
    }
    for (size_t i = 0U; i < list->count; ++i) {
        if (!align->holes || list->holes[i].plated) {
            add_corner(&places, cp_fab_hole_middle(&list->holes[i]));
        }
    }
    if (points.left > points.right || places.left > places.right) {
        return;
    }
    const int64_t x[2] = {(int64_t)places.left - points.left, (int64_t)places.right - points.right};
    const int64_t y[2] = {(int64_t)places.bottom - points.bottom, (int64_t)places.top - points.top};
    for (size_t i = 0U; i < 4U && can_try(align); ++i) {
        if (in_range(x[i % 2U], y[i / 2U])) {
            CpGerberPoint origin = {(int32_t)x[i % 2U], (int32_t)y[i / 2U]};
            try_origin(align, origin);
        }
    }
}

/* Try the origin that puts one point of the netlist on each hole or pad in turn. */
static void try_places(Align *align, const CpFabPoint *point)
{
    const CpDrillList *list = align->holes ? &align->work->drills : &align->work->pads;
    CpGerberPoint last = {0, 0};
    for (size_t i = 0U; i < list->count && can_try(align); ++i) {
        const CpDrillHole *hole = &list->holes[i];
        CpFabPoint moved = *point;
        moved.at = cp_fab_hole_middle(hole);
        int64_t x = (int64_t)moved.at.x - point->at.x;
        int64_t y = (int64_t)moved.at.y - point->at.y;
        if ((align->holes && !cp_fab_same_hole(&moved, hole)) || !in_range(x, y)) {
            continue;
        }
        CpGerberPoint origin = {(int32_t)x, (int32_t)y};
        if (origin.x != last.x || origin.y != last.y) {
            try_origin(align, origin);
        }
        last = origin;
    }
}

static void take_sample(Align *align)
{
    const CpFabWork *work = align->work;
    size_t count = work->netlist_ready ? work->netlist.count : 0U;
    size_t seen = 0U;
    align->used = 0U;
    align->sample_count = 0U;
    for (size_t i = 0U; i < count; ++i) {
        align->used += uses(work, i, align->holes) ? 1U : 0U;
    }
    size_t step = (align->used / (size_t)ALIGN_SAMPLE) + 1U;
    for (size_t i = 0U; i < count; ++i) {
        if (!uses(work, i, align->holes)) {
            continue;
        }
        if (seen % step == 0U && align->sample_count < (size_t)ALIGN_SAMPLE) {
            align->sample[align->sample_count] = (uint32_t)i;
            align->sample_count++;
        }
        seen++;
    }
}

/* KiCad uses the drill origin of the board or no origin for the other files, so a
 * board leaves two possible origins. Without a board, or when it has another drill
 * origin now, compare the holes or the pads. */
static void find_origin(Align *align)
{
    CpBoardPoint board = {0, 0};
    const CpGerberPoint zero = {0, 0};
    take_sample(align);
    align->origin = zero;
    align->cost = full_cost(align, zero, COST_NONE);
    if (cp_fab_drill_origin(align->work, &board)) {
        CpGerberPoint origin = {board.x, -board.y};
        uint64_t cost = full_cost(align, origin, align->cost);
        align->origin = cost < align->cost ? origin : zero;
        align->cost = cost < align->cost ? cost : align->cost;
    }
    align->found = agrees(align, align->cost, align->used);
    if (align->found && (align->work->has_board || align->cost < COST_PAD)) {
        return;
    }
    try_corners(align);
    /* One point can be a hole that is missing in the drill files. */
    for (size_t i = 0U; i < align->sample_count && i < (size_t)ALIGN_TRIES && can_try(align); ++i) {
        try_places(align, &align->work->netlist.points[align->sample[i]]);
    }
}

/* The place in the files that belongs to a point, if they have the same middle. */
static bool place_of(const Align *align, size_t index, CpGerberPoint *place)
{
    CpFabWork *work = align->work;
    CpFabPoint moved = work->netlist.points[index];
    int64_t x = (int64_t)moved.at.x + align->origin.x;
    int64_t y = (int64_t)moved.at.y + align->origin.y;
    if (!uses(work, index, align->holes) || !in_range(x, y)
        || !cp_gerber_step(&work->grid, ORDER_STEPS)) {
        return false;
    }
    moved.at.x = (int32_t)x;
    moved.at.y = (int32_t)y;
    if (align->holes) {
        size_t hole = hole_of(work, &moved);
        if (hole < (size_t)CP_DRILL_MAX_HOLES) {
            *place = cp_fab_hole_middle(&work->drills.holes[hole]);
        }
        return (bool)(hole < (size_t)CP_DRILL_MAX_HOLES);
    }
    size_t i = cp_fab_first_hole(&work->pads, work->pad_order,
                                 moved.at.x - (int32_t)CP_FAB_POSITION_NM);
    while (i < work->pads.count && cp_gerber_step(&work->grid, 1U)) {
        *place = work->pads.holes[work->pad_order[i]].a;
        if (same_middle(*place, moved.at)) {
            return true;
        }
        if (place->x > moved.at.x + (int32_t)CP_FAB_POSITION_NM) {
            return false;
        }
        i++;
    }
    return false;
}

/* Each position of the netlist is rounded, so use the mean of all pairs. */
static CpGerberPoint mean_origin(const Align *align)
{
    int64_t x = 0;
    int64_t y = 0;
    int64_t count = 0;
    for (size_t i = 0U; i < align->work->netlist.count; ++i) {
        CpGerberPoint place = {0, 0};
        if (place_of(align, i, &place)) {
            x += (int64_t)place.x - align->work->netlist.points[i].at.x;
            y += (int64_t)place.y - align->work->netlist.points[i].at.y;
            count++;
        }
    }
    CpGerberPoint mean = align->origin;
    if (count > 0) {
        mean.x = (int32_t)(x / count);
        mean.y = (int32_t)(y / count);
    }
    return mean;
}

static void move_netlist(CpFabWork *work, CpGerberPoint origin)
{
    for (size_t i = 0U; i < work->netlist.count; ++i) {
        CpGerberPoint *at = &work->netlist.points[i].at;
        int64_t x = (int64_t)at->x + origin.x;
        int64_t y = (int64_t)at->y + origin.y;
        at->x = (int32_t)(x > CP_GERBER_MAX_NM ? CP_GERBER_MAX_NM : x);
        at->y = (int32_t)(y > CP_GERBER_MAX_NM ? CP_GERBER_MAX_NM : y);
        at->x = at->x < -(int32_t)CP_GERBER_MAX_NM ? -(int32_t)CP_GERBER_MAX_NM : at->x;
        at->y = at->y < -(int32_t)CP_GERBER_MAX_NM ? -(int32_t)CP_GERBER_MAX_NM : at->y;
    }
}

void cp_fab_align_netlist(CpFabWork *work)
{
    Align align = {work, true, 0U, {0U}, 0U, {0, 0}, COST_NONE, false};
    work->netlist_origin = align.origin;
    if (!work->netlist_ready) {
        return;
    }
    find_pads(work);
    find_origin(&align);
    if (!align.found) {
        align.holes = false;
        find_origin(&align);
    }
    if (!align.found || work->grid.incomplete) {
        return;
    }
    CpGerberPoint origin = mean_origin(&align);
    if (cp_fab_difference(origin.x, 0) > (int64_t)CP_FAB_POSITION_NM
        || cp_fab_difference(origin.y, 0) > (int64_t)CP_FAB_POSITION_NM) {
        work->netlist_origin = origin;
        move_netlist(work, origin);
    }
}
