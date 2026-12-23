#include "fab.h"

/* KiCad writes the netlist relative to the drill origin that is saved in the
 * board, also when the other files are absolute. This file finds the origin that
 * agrees with the most holes and pads of the package. */

enum {
    ALIGN_SAMPLE = 64,
    ALIGN_TRIES = 8,
    /* A tenth of all steps. */
    ALIGN_STEPS = 100000000,
    ORDER_STEPS = 16
};

/* Some points of the netlist, from all parts of the list. */
typedef struct {
    uint32_t points[ALIGN_SAMPLE];
    size_t count;
    /* The number of all points that have something to compare. */
    size_t used;
    /* The first and the last copper layer have a pad. */
    bool sides[2];
} Sample;

/* The best origin of the netlist, and its number of points without a hole or a
 * pad. */
typedef struct {
    CpGerberPoint origin;
    size_t missed;
    bool found;
} Best;

/* Keep the pads of one outer layer as holes without a diameter. */
static void add_pads(CpFabWork *work, const CpFabLayer *layer, uint16_t side)
{
    for (size_t i = layer->first; i < layer->end; ++i) {
        const CpGerberObject *object = &work->store.objects[i];
        if (object->kind != CP_GERBER_FLASH || object->function == CP_GERBER_FUNCTION_VIA_PAD) {
            continue;
        }
        if (work->pads.count < (size_t)CP_DRILL_MAX_HOLES) {
            CpDrillHole pad = {object->a, object->a, 0, 0U, side, side, false, false};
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
        add_pads(work, &work->layers[0], 1U);
    }
    if (work->layer_count > 1U) {
        add_pads(work, &work->layers[work->layer_count - 1U], 2U);
    }
    if (work->pads.count > (size_t)CP_DRILL_MAX_HOLES) {
        work->pads.count = 0U;
    }
    cp_fab_sort_holes(&work->pads, work->pad_order);
}

/* The outer layer of a pad without a hole. */
static size_t side_of(const CpFabPoint *point)
{
    return point->side > 1U ? 1U : 0U;
}

/* The package has holes, or pads on the side of the point. */
static bool comparable(const CpFabWork *work, const Sample *sample, const CpFabPoint *point)
{
    return point->drill > 0 ? (bool)(work->drills.count > 0U) : sample->sides[side_of(point)];
}

static bool same_place(const CpFabPoint *point, const CpDrillHole *hole)
{
    if (point->drill > 0) {
        return cp_fab_same_hole(point, hole);
    }
    return (bool)((size_t)hole->from == side_of(point) + 1U
        && cp_fab_difference(hole->a.x, point->at.x) <= (int64_t)CP_FAB_POSITION_NM
        && cp_fab_difference(hole->a.y, point->at.y) <= (int64_t)CP_FAB_POSITION_NM);
}

static bool in_range(int64_t x, int64_t y) // NOLINT(bugprone-easily-swappable-parameters)
{
    return (bool)(x <= CP_GERBER_MAX_NM && x >= -(int64_t)CP_GERBER_MAX_NM
                  && y <= CP_GERBER_MAX_NM && y >= -(int64_t)CP_GERBER_MAX_NM);
}

/* The hole or the pad of the files for a point that moves by origin, or
 * CP_DRILL_MAX_HOLES. The search in the order takes the first steps. */
static size_t place_of(CpFabWork *work, const CpFabPoint *point, CpGerberPoint origin)
{
    const CpDrillList *list = point->drill > 0 ? &work->drills : &work->pads;
    const uint32_t *order = point->drill > 0 ? work->hole_order : work->pad_order;
    CpFabPoint moved = *point;
    int64_t x = (int64_t)point->at.x + origin.x;
    int64_t y = (int64_t)point->at.y + origin.y;
    if (!in_range(x, y) || !cp_gerber_step(&work->grid, ORDER_STEPS)) {
        return CP_DRILL_MAX_HOLES;
    }
    moved.at.x = (int32_t)x;
    moved.at.y = (int32_t)y;
    size_t i = cp_fab_first_hole(list, order, moved.at.x - (int32_t)CP_FAB_POSITION_NM);
    while (i < list->count) {
        const CpDrillHole *hole = &list->holes[order[i]];
        if (cp_fab_hole_middle(hole).x > moved.at.x + (int32_t)CP_FAB_POSITION_NM
            || !cp_gerber_step(&work->grid, 1U)) {
            break;
        }
        if (same_place(&moved, hole)) {
            return order[i];
        }
        i++;
    }
    return CP_DRILL_MAX_HOLES;
}

static Sample take_sample(const CpFabWork *work)
{
    Sample sample = {{0U}, 0U, 0U, {false, false}};
    size_t count = work->netlist_ready ? work->netlist.count : 0U;
    size_t seen = 0U;
    for (size_t i = 0U; i < work->pads.count; ++i) {
        sample.sides[work->pads.holes[i].from - 1U] = true;
    }
    for (size_t i = 0U; i < count; ++i) {
        sample.used += comparable(work, &sample, &work->netlist.points[i]) ? 1U : 0U;
    }
    size_t step = (sample.used / (size_t)ALIGN_SAMPLE) + 1U;
    for (size_t i = 0U; i < count; ++i) {
        if (!comparable(work, &sample, &work->netlist.points[i])) {
            continue;
        }
        if (seen % step == 0U && sample.count < (size_t)ALIGN_SAMPLE) {
            sample.points[sample.count] = (uint32_t)i;
            sample.count++;
        }
        seen++;
    }
    return sample;
}

/* Keep this origin if it leaves fewer points without a hole or a pad than the
 * best one, and less than half of them. In a regular grid of holes, an origin that
 * is wrong by one row agrees with most points, so compare all points. The points
 * of the sample come first, because most origins do not agree with them. */
static void try_origin(CpFabWork *work, const Sample *sample, CpGerberPoint origin, Best *best)
{
    size_t end = best->found ? best->missed : (sample->used + 1U) / 2U;
    size_t missed = 0U;
    for (size_t i = 0U; i < sample->count && missed < end; ++i) {
        const CpFabPoint *point = &work->netlist.points[sample->points[i]];
        missed += place_of(work, point, origin) == (size_t)CP_DRILL_MAX_HOLES ? 1U : 0U;
    }
    if (missed >= end) {
        return;
    }
    missed = 0U;
    for (size_t i = 0U; i < work->netlist.count && missed < end; ++i) {
        const CpFabPoint *point = &work->netlist.points[i];
        /* A point without a comparison takes a step too. */
        bool miss = comparable(work, sample, point)
            ? (bool)(place_of(work, point, origin) == (size_t)CP_DRILL_MAX_HOLES)
            : (bool)!cp_gerber_step(&work->grid, 1U);
        missed += miss ? 1U : 0U;
    }
    if (missed < end && !work->grid.incomplete) {
        best->origin = origin;
        best->missed = missed;
        best->found = true;
    }
}

static void add_corner(CpGerberBox *box, CpGerberPoint at)
{
    box->left = at.x < box->left ? at.x : box->left;
    box->right = at.x > box->right ? at.x : box->right;
    box->bottom = at.y < box->bottom ? at.y : box->bottom;
    box->top = at.y > box->top ? at.y : box->top;
}

/* Look for a better origin. After one agrees with most points, use only a part of
 * the steps for this. */
static bool can_try(const CpFabWork *work, const Best *best)
{
    return (bool)(!work->grid.incomplete
        && (!best->found || (best->missed > 0U && work->grid.steps < (uint64_t)ALIGN_STEPS)));
}

/* Try the origins that put the outer points on the outer holes and pads. If
 * nothing is missing there, one of them is correct, also in a large grid. The
 * netlist does not have each hole without plating. */
static void try_corners(CpFabWork *work, const Sample *sample, Best *best)
{
    CpGerberBox points = {INT32_MAX, INT32_MAX, INT32_MIN, INT32_MIN};
    CpGerberBox places = points;
    for (size_t i = 0U; i < work->netlist.count; ++i) {
        const CpFabPoint *point = &work->netlist.points[i];
        if (comparable(work, sample, point) && (point->drill == 0 || point->plated)) {
            add_corner(&points, point->at);
        }
    }
    for (size_t i = 0U; i < work->drills.count; ++i) {
        if (work->drills.holes[i].plated) {
            add_corner(&places, cp_fab_hole_middle(&work->drills.holes[i]));
        }
    }
    for (size_t i = 0U; i < work->pads.count; ++i) {
        add_corner(&places, work->pads.holes[i].a);
    }
    if (points.left > points.right || places.left > places.right) {
        return;
    }
    const int64_t x[2] = {(int64_t)places.left - points.left, (int64_t)places.right - points.right};
    const int64_t y[2] = {(int64_t)places.bottom - points.bottom, (int64_t)places.top - points.top};
    for (size_t i = 0U; i < 4U && can_try(work, best); ++i) {
        if (in_range(x[i % 2U], y[i / 2U])) {
            CpGerberPoint origin = {(int32_t)x[i % 2U], (int32_t)y[i / 2U]};
            try_origin(work, sample, origin, best);
        }
    }
}

/* Try the origin that puts one point of the netlist on each hole or pad in turn. */
static void try_places(CpFabWork *work, const CpFabPoint *point, const Sample *sample, Best *best)
{
    const CpDrillList *list = point->drill > 0 ? &work->drills : &work->pads;
    CpGerberPoint last = {0, 0};
    for (size_t i = 0U; i < list->count && can_try(work, best); ++i) {
        const CpDrillHole *hole = &list->holes[i];
        CpFabPoint moved = *point;
        moved.at = cp_fab_hole_middle(hole);
        int64_t x = (int64_t)moved.at.x - point->at.x;
        int64_t y = (int64_t)moved.at.y - point->at.y;
        if (!same_place(&moved, hole) || !in_range(x, y)) {
            continue;
        }
        CpGerberPoint origin = {(int32_t)x, (int32_t)y};
        if (origin.x != last.x || origin.y != last.y) {
            try_origin(work, sample, origin, best);
        }
        last = origin;
    }
}

/* KiCad uses the drill origin of the board or no origin for the other files, so
 * a board leaves two possible origins. Without it, compare the holes and pads. */
static Best best_origin(CpFabWork *work, const Sample *sample)
{
    Best best = {{0, 0}, 0U, false};
    const CpGerberPoint zero = {0, 0};
    CpBoardPoint board = {0, 0};
    try_origin(work, sample, zero, &best);
    if (cp_fab_drill_origin(work, &board)) {
        CpGerberPoint origin = {board.x, -board.y};
        try_origin(work, sample, origin, &best);
    }
    if (best.found && work->has_board) {
        return best;
    }
    try_corners(work, sample, &best);
    /* One point can be a hole that is missing in the drill files. */
    for (size_t i = 0U; i < sample->count && i < (size_t)ALIGN_TRIES && can_try(work, &best); ++i) {
        try_places(work, &work->netlist.points[sample->points[i]], sample, &best);
    }
    return best;
}

/* Each position of the netlist is rounded, so use the mean of all pairs. */
static CpGerberPoint mean_origin(CpFabWork *work, const Sample *sample, CpGerberPoint origin)
{
    int64_t x = 0;
    int64_t y = 0;
    int64_t count = 0;
    for (size_t i = 0U; i < work->netlist.count; ++i) {
        const CpFabPoint *point = &work->netlist.points[i];
        size_t place = comparable(work, sample, point) ? place_of(work, point, origin)
            : (size_t)CP_DRILL_MAX_HOLES;
        if (place < (size_t)CP_DRILL_MAX_HOLES) {
            const CpDrillList *list = point->drill > 0 ? &work->drills : &work->pads;
            CpGerberPoint middle = cp_fab_hole_middle(&list->holes[place]);
            x += (int64_t)middle.x - point->at.x;
            y += (int64_t)middle.y - point->at.y;
            count++;
        }
    }
    CpGerberPoint mean = origin;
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
    CpGerberPoint origin = {0, 0};
    work->netlist_origin = origin;
    find_pads(work);
    const Sample sample = take_sample(work);
    const Best best = best_origin(work, &sample);
    if (!best.found) {
        return;
    }
    origin = mean_origin(work, &sample, best.origin);
    if (cp_fab_difference(origin.x, 0) > (int64_t)CP_FAB_POSITION_NM
        || cp_fab_difference(origin.y, 0) > (int64_t)CP_FAB_POSITION_NM) {
        work->netlist_origin = origin;
        move_netlist(work, origin);
    }
}
