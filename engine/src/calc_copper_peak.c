#include "calc_copper_peak.h"

#include <math.h>
#include <stdlib.h>

enum {
    PARTS = 4,       /* The window moves in steps of this part of its size. */
    FINE = 8,        /* A square at a place is at most this part of the window. */
    GRADE = 4,       /* The size of a square near a place, as a part of the distance. */
    BLOCK_LEVELS = 2 /* Compare a square with the one that is this much larger. */
};

/* A place is good enough if no other one is higher by more than this part. */
static const double margin = 0.05;
/* Large squares can hide a part of the density at a corner. So a place with this part
 * of the highest one also gets smaller squares if its density rises. */
static const double hidden_part = 0.8;
static const double least_rise = 1.2;
/* If the first network has less than this part of the density of the second one, there
 * can be a slit in the copper that is closed in the first network. */
static const double closed_part = 0.5;
/* The density at the end of a narrow slit rises with this power of the distance. No
 * other edge of the copper has a higher one. At a pad it can be higher, but there
 * the squares are already smaller than the pad. */
static const double steepest = 0.5;
/* A lower part of the flow is only the rounding of the solution. */
static const double rounding = 1e-6;
/* The part of the highest density or flow that a square of thin copper has. */
static const double thin_part = 0.5;

void cp_peak_start(CpSheetWork *work, uint32_t layer)
{
    const CpSheetTile empty = {{0.0, 0.0}, {0.0, 0.0}};
    for (uint32_t i = 0U; i < work->tree.count; ++i) {
        work->tiles[i] = empty;
        work->thin[i] = (bool)(layer > 0U && work->thin[i]);
    }
}

void cp_peak_add(CpSheetWork *work, uint32_t leaf, CpSheetKind kind, double density, // NOLINT(bugprone-easily-swappable-parameters)
                 double area)
{
    CpSheetTile *tile = &work->tiles[leaf];
    tile->flow[kind] += density * area;
    tile->square[kind] += density * density * area;
}

/* A larger square has the sum of its leaves. A child comes after its parent. */
static void add_leaves(CpSheetWork *work)
{
    for (uint32_t i = work->tree.count - 1U; i > 0U; --i) {
        CpSheetTile *to = &work->tiles[work->tree.cells[i].parent];
        for (size_t k = 0U; k < (size_t)CP_SHEET_KINDS; ++k) {
            to->flow[k] += work->tiles[i].flow[k];
            to->square[k] += work->tiles[i].square[k];
        }
    }
}

static double mean_of(const CpSheetTile *tile, CpSheetKind kind)
{
    return tile->flow[kind] > 0.0 ? tile->square[kind] / tile->flow[kind] : 0.0;
}

/* The density in a window. x and y are its middle. on_copper becomes true if there
 * is copper at the middle, in one of the four parts around it. */
static CpSheetTile make_window(const CpSheetWork *work, int64_t x, int64_t y, bool *on_copper) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpSheetTile window = {{0.0, 0.0}, {0.0, 0.0}};
    *on_copper = false;
    const int32_t part = work->window_nm / (int32_t)PARTS;
    for (int32_t i = 0; i < (int32_t)PARTS * (int32_t)PARTS; ++i) {
        const int32_t column = i % (int32_t)PARTS;
        const int32_t row = i / (int32_t)PARTS;
        const int64_t left = x - work->window_nm / 2 + (int64_t)part * column;
        const int64_t low = y - work->window_nm / 2 + (int64_t)part * row;
        uint32_t cell = cp_tree_find(&work->tree, left + part / 2, low + part / 2);
        if (cell == CP_TREE_NONE) {
            continue;
        }
        for (int k = 0; k < CP_TREE_MAX_LEVEL && cp_tree_size(&work->tree, cell) < part; ++k) {
            cell = work->tree.cells[cell].parent;
        }
        const double side = (double)part / (double)cp_tree_size(&work->tree, cell);
        for (size_t k = 0U; k < (size_t)CP_SHEET_KINDS; ++k) {
            window.flow[k] += side * side * work->tiles[cell].flow[k];
            window.square[k] += side * side * work->tiles[cell].square[k];
        }
        *on_copper = (bool)(*on_copper
            || (abs(2 * column + 1 - (int32_t)PARTS) == 1 && abs(2 * row + 1 - (int32_t)PARTS) == 1
                && work->tiles[cell].flow[CP_SHEET_BEST] > 0.0));
    }
    return window;
}

/* Compare a window with the ones before it. The middle of the window must be at
 * copper. The highest density is between the highest lower limit and the highest
 * upper limit of all windows. The lower limit is 0 if the copper has no square
 * that is fully inside it. */
static void check_window(const CpSheetWork *work, int64_t x, int64_t y, CpSheetSpots *spots, // NOLINT(bugprone-easily-swappable-parameters)
                         CpSheetPeak *peak)
{
    const CpBoardPoint here = {(int32_t)x, (int32_t)y};
    bool on_copper = false;
    const CpSheetTile window = make_window(work, x, y, &on_copper);
    const double best = mean_of(&window, CP_SHEET_BEST);
    const double worst = mean_of(&window, CP_SHEET_WORST);
    if (!on_copper || !(best > 0.0)) {
        return;
    }
    peak->high = fmax(peak->high, fmax(best, worst));
    if (fmax(best, worst) > (1.0 + margin) * spots->upper) {
        spots->upper = fmax(best, worst);
        spots->top = here;
        spots->thin = (bool)(worst < rounding * best);
    }
    if (best + worst > spots->most) {
        spots->most = best + worst;
        peak->at = here;
    }
    peak->low = fmax(peak->low, fmin(best, worst));
    peak->found = true;
}

/* Move the window over all places where it contains a part of a square. In a
 * square that is not smaller than the window, one place is enough. */
static void move_over(const CpSheetWork *work, uint32_t cell, CpSheetSpots *spots,
                      CpSheetPeak *peak)
{
    const int64_t part = work->window_nm / (int32_t)PARTS;
    const int64_t size = cp_tree_size(&work->tree, cell);
    const int64_t x = work->tree.cells[cell].x;
    const int64_t y = work->tree.cells[cell].y;
    const int64_t count = size / part + (int64_t)PARTS - 1;
    if (size >= work->window_nm) {
        check_window(work, x + size / 2, y + size / 2, spots, peak);
        return;
    }
    for (int64_t i = 0; i < count * count; ++i) {
        check_window(work, x + (i % count - (int64_t)PARTS / 2 + 1) * part,
                     y + (i / count - (int64_t)PARTS / 2 + 1) * part, spots, peak);
    }
}

/* Find the window with the highest density. It is not higher than the highest one
 * in the squares that the window contains, so only their places are necessary. */
static void move_window(const CpSheetWork *work, CpSheetSpots *spots, CpSheetPeak *peak)
{
    const int32_t part = work->window_nm / (int32_t)PARTS;
    for (uint32_t i = 0U; i < work->tree.count; ++i) {
        const CpSheetTile *tile = &work->tiles[i];
        const int32_t size = cp_tree_size(&work->tree, i);
        if ((size == part || (size > part && cp_tree_leaf(&work->tree, i)))
            && fmax(mean_of(tile, CP_SHEET_BEST), mean_of(tile, CP_SHEET_WORST))
                > 0.5 * spots->most) {
            move_over(work, i, spots, peak);
        }
    }
}

/* Continue the way that the density rises from a larger square to a leaf. */
static double extend(double here, double around, double levels) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (!(here > around && around > 0.0)) {
        return here;
    }
    return here * exp2(levels * fmin(log2(here / around) / (double)BLOCK_LEVELS, steepest));
}

/* The density that the window could have in a leaf that is too large for it. An
 * error at the edge of the copper raises only one of the networks, but an inner
 * corner raises both. A leaf that is larger than the window or only partly copper
 * can hide a corner from one of them, and the first network can close a narrow slit.
 * So the higher one counts there. */
static double reach_of(const CpSheetWork *work, uint32_t leaf)
{
    const int32_t size = cp_tree_size(&work->tree, leaf);
    const double levels = log2((double)PARTS * (double)size / (double)work->window_nm);
    uint32_t block = leaf;
    for (int i = 0; i < BLOCK_LEVELS && work->tree.cells[block].parent != CP_TREE_NONE; ++i) {
        block = work->tree.cells[block].parent;
    }
    const double best = mean_of(&work->tiles[leaf], CP_SHEET_BEST);
    const double worst = mean_of(&work->tiles[leaf], CP_SHEET_WORST);
    const double best_around = mean_of(&work->tiles[block], CP_SHEET_BEST);
    const double worst_around = mean_of(&work->tiles[block], CP_SHEET_WORST);
    if (size > work->window_nm || !(worst > 0.0) || best < closed_part * worst) {
        return fmax(extend(best, best_around, levels), extend(worst, worst_around, levels));
    }
    return extend(0.5 * (best + worst), 0.5 * (best_around + worst_around), levels);
}

/* The distance from a place to a square: the larger one of both directions. */
static int64_t distance_to(const CpTree *tree, uint32_t cell, CpBoardPoint at)
{
    const int64_t size = cp_tree_size(tree, cell);
    const int64_t half = size / 2;
    const int64_t x = (int64_t)tree->cells[cell].x + half - at.x;
    const int64_t y = (int64_t)tree->cells[cell].y + half - at.y;
    const int64_t wide = x < 0 ? -x : x;
    const int64_t high = y < 0 ? -y : y;
    const int64_t most = (wide > high ? wide : high) - half;
    return most > 0 ? most : 0;
}

/* True if a square is too large for its distance from a place. */
static bool is_rough(const CpSheetWork *work, uint32_t cell, CpBoardPoint at)
{
    const int64_t size = cp_tree_size(&work->tree, cell);
    const int64_t distance = distance_to(&work->tree, cell, at) - work->window_nm / 2;
    return (bool)(size > work->window_nm / (int32_t)FINE && size * (int64_t)GRADE > distance);
}

/* True if one of the first places covers the leaf. */
static bool is_covered(const CpSheetWork *work, const CpSheetSpots *spots, uint32_t leaf)
{
    for (uint32_t i = 0U; i < spots->count; ++i) {
        if (is_rough(work, leaf, spots->at[i])) {
            return true;
        }
    }
    return false;
}

/* True if a leaf is near the settled place and small enough for its distance. The
 * density then rises to that place, whose value is known. */
static bool is_settled(const CpSheetWork *work, const CpSheetSpots *spots, uint32_t leaf)
{
    const int64_t size = cp_tree_size(&work->tree, leaf);
    return (bool)(spots->settled && !is_rough(work, leaf, spots->last)
                  && distance_to(&work->tree, leaf, spots->last) < 2 * size * (int64_t)GRADE);
}

/* True if smaller squares are necessary at a leaf. reach is the density that the
 * window could have there, and highest is the highest one that is known. */
static bool is_doubtful(const CpSheetWork *work, uint32_t leaf, double reach, double highest) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpSheetTile *tile = &work->tiles[leaf];
    const double mean = fmax(mean_of(tile, CP_SHEET_BEST), mean_of(tile, CP_SHEET_WORST));
    return (bool)(reach > (1.0 + margin) * highest
                  || (reach > hidden_part * highest && reach > least_rise * mean));
}

/* Find the highest density that the window could have in a leaf that is too large
 * for it. Return the leaf with the highest one that no place covers. */
static uint32_t find_rough(const CpSheetWork *work, const CpSheetSpots *spots, double known,
                           double *reach)
{
    double highest = 0.0;
    uint32_t leaf = CP_TREE_NONE;
    for (uint32_t i = 0U; i < work->tree.count; ++i) {
        if (!cp_tree_leaf(&work->tree, i) || !(work->tiles[i].flow[CP_SHEET_BEST] > 0.0)
            || cp_tree_size(&work->tree, i) <= work->window_nm / (int32_t)PARTS
            || is_settled(work, spots, i)) {
            continue;
        }
        const double here = reach_of(work, i);
        *reach = fmax(*reach, here);
        if (here > highest && is_doubtful(work, i, here, known) && !is_covered(work, spots, i)) {
            highest = here;
            leaf = i;
        }
    }
    return leaf;
}

/* Collect the places that need smaller squares. */
static void find_spots(const CpSheetWork *work, CpSheetPeak *peak, CpSheetSpots *spots)
{
    double reach = 0.0;
    for (int i = 0; i + 1 < CP_SHEET_SPOTS; ++i) {
        const uint32_t leaf = find_rough(work, spots, peak->high, &reach);
        if (leaf == CP_TREE_NONE) {
            break;
        }
        const int32_t half = cp_tree_size(&work->tree, leaf) / 2;
        spots->at[spots->count].x = work->tree.cells[leaf].x + half;
        spots->at[spots->count].y = work->tree.cells[leaf].y + half;
        spots->count++;
    }
    peak->high = fmax(peak->high, reach);
}

/* True if the squares in a window are at most half as large as the window. */
static bool is_fine(const CpSheetWork *work, CpBoardPoint at)
{
    for (uint32_t i = 0U; i < work->tree.count; ++i) {
        if (cp_tree_leaf(&work->tree, i) && work->tiles[i].flow[CP_SHEET_BEST] > 0.0
            && cp_tree_size(&work->tree, i) > work->window_nm / 2
            && distance_to(&work->tree, i, at) < work->window_nm / 2) {
            return false;
        }
    }
    return true;
}

/* True if no other place needs smaller squares than the window. A place with
 * smaller ones can have only a little more than its density now, and the range
 * contains that. */
static bool is_known(const CpSheetWork *work, const CpSheetSpots *spots)
{
    for (uint32_t i = spots->moved ? 1U : 0U; i < spots->count; ++i) {
        const uint32_t cell = cp_tree_find(&work->tree, spots->at[i].x, spots->at[i].y);
        if (cell != CP_TREE_NONE && cp_tree_size(&work->tree, cell) > work->window_nm) {
            return false;
        }
    }
    return true;
}

/* The flow through a leaf that is only partly copper, or 0 if the worst solution has
 * flow in it. */
static double lost_flow(const CpSheetWork *work, uint32_t leaf, uint32_t layer) // NOLINT(bugprone-easily-swappable-parameters)
{
    const double *flow = work->tiles[leaf].flow;
    if (!cp_tree_leaf(&work->tree, leaf) || flow[CP_SHEET_WORST] > rounding * flow[CP_SHEET_BEST]
        || ((work->tree.cells[leaf].inside >> layer) & 1U) != 0U) {
        return 0.0;
    }
    return flow[CP_SHEET_BEST] / (double)cp_tree_size(&work->tree, leaf);
}

/* Copper that is narrower than its squares has no flow in the worst solution, also if
 * only one square of a track is too large. So mark all of its squares: the ones with
 * a high density, and the larger ones, where the flow is wider. */
static void mark_thin(CpSheetWork *work, uint32_t layer, const CpSheetSpots *spots)
{
    double most = 0.0;
    for (uint32_t i = 0U; i < work->tree.count; ++i) {
        most = fmax(most, lost_flow(work, i, layer));
    }
    for (uint32_t i = 0U; i < work->tree.count; ++i) {
        const double flow = lost_flow(work, i, layer);
        work->thin[i] = (bool)(work->thin[i] || (flow > 0.0 && (flow > thin_part * most
            || mean_of(&work->tiles[i], CP_SHEET_BEST) > thin_part * spots->upper)));
    }
}

void cp_peak_find(CpSheetWork *work, uint32_t layer, CpSheetPeak *peak)
{
    CpSheetSpots *spots = &work->spots[layer];
    add_leaves(work);
    spots->count = 0U;
    spots->most = 0.0;
    spots->upper = 0.0;
    spots->thin = false;
    if (spots->settled) {
        check_window(work, spots->top.x, spots->top.y, spots, peak);
        spots->most = 0.0;
        check_window(work, spots->last.x, spots->last.y, spots, peak);
    }
    const double last = spots->most;
    move_window(work, spots, peak);
    if (!peak->found) {
        return;
    }
    peak->layer = layer;
    if (spots->thin) {
        mark_thin(work, layer, spots);
    }
    spots->moved = (bool)(!spots->settled || spots->most > (1.0 + margin) * last);
    if (spots->moved) {
        spots->at[0] = peak->at;
        spots->count = 1U;
    }
    find_spots(work, peak, spots);
    const bool fine = is_fine(work, peak->at);
    peak->settled = (bool)(fine && is_fine(work, spots->top) && is_known(work, spots));
    if (!peak->settled && spots->count == 0U) {
        /* The density does not rise there, but its window needs smaller squares too. */
        spots->at[0] = fine ? spots->top : peak->at;
        spots->count = 1U;
    }
}

/* Divide the squares that are too large for one place, one time. */
static bool divide_near(CpSheetWork *work, uint32_t layer, CpBoardPoint at,
                        uint32_t max_cells)
{
    CpTree *tree = &work->tree;
    const uint32_t count = tree->count;
    bool divided = false;
    for (uint32_t i = 0U; i < count && tree->count < max_cells; ++i) {
        if (cp_tree_leaf(tree, i) && ((tree->cells[i].touch >> layer) & 1U) != 0U
            && is_rough(work, i, at)) {
            divided = (bool)(cp_tree_split(tree, i) || divided);
        }
    }
    return divided;
}

/* Divide the squares near a place until each one is small enough. */
static void divide_place(CpSheetWork *work, const CpSheetProblem *problem, uint32_t layer, // NOLINT(bugprone-easily-swappable-parameters)
                         CpBoardPoint at, uint32_t max_cells)
{
    for (int i = 0; i < CP_TREE_MAX_LEVEL; ++i) {
        const uint32_t first = work->tree.count;
        if (!divide_near(work, layer, at, max_cells)) {
            return;
        }
        cp_shape_classify(&work->shapes, &problem->drawing, &work->tree, first,
                          problem->edge_nm);
    }
}

void cp_peak_divide_thin(CpSheetWork *work, const CpSheetProblem *problem, uint32_t max_cells)
{
    CpTree *tree = &work->tree;
    const uint32_t count = tree->count;
    for (uint32_t i = 0U; i < count && tree->count < max_cells; ++i) {
        if (work->thin[i] && cp_tree_size(tree, i) > problem->edge_nm) {
            (void)cp_tree_split(tree, i);
        }
    }
    cp_shape_classify(&work->shapes, &problem->drawing, tree, count, problem->edge_nm);
}

void cp_peak_divide(CpSheetWork *work, const CpSheetProblem *problem, uint32_t max_cells)
{
    cp_peak_divide_thin(work, problem, max_cells);
    for (uint32_t layer = 0U; layer < problem->layer_count; ++layer) {
        CpSheetSpots *spots = &work->spots[layer];
        if (spots->moved) {
            spots->last = spots->at[0];
            spots->settled = true;
        }
        for (uint32_t i = 0U; i < spots->count; ++i) {
            divide_place(work, problem, layer, spots->at[i], max_cells);
        }
        if (spots->count > 0U) {
            divide_place(work, problem, layer, spots->top, max_cells);
        }
    }
}
