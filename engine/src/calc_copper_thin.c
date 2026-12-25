#include "calc_copper_thin.h"

#include <math.h>
#include "calc_copper_local.h"
#include "calc_copper_mesh.h"

enum { SMALLEST = 4 /* Squares at narrow copper can be this much smaller than the tolerance. */ };

/* The search for wide copper around a square goes as far as the frame of cp_local_fit. */
static const double reach_sizes = 2.2;
static const double reach_edges = 3.4;
/* A closed slit has this many times the voltage of the first network in the second one. */
static const double closed_factor = 2.0;

bool cp_thin_prepare(CpSheetWork *work, const CpSheetProblem *problem)
{
    for (uint32_t i = 0U; i < (uint32_t)CP_TREE_MAX_CELLS; ++i) {
        work->examined[i] = 0U;
        work->narrow[i] = 0U;
    }
    return cp_local_prepare(work, problem);
}

static void examine(CpSheetWork *work, const CpSheetProblem *problem, uint32_t cell, // NOLINT(bugprone-easily-swappable-parameters)
                    uint32_t layer)
{
    const uint64_t bit = UINT64_C(1) << layer;
    CpTreeCell *at = &work->tree.cells[cell];
    if (!cp_tree_leaf(&work->tree, cell) || (work->examined[cell] & bit) != 0U
        || (at->touch & ~at->inside & bit) == 0U) {
        return;
    }
    const CpLocalFit fit = cp_local_fit(work, problem, cell, layer);
    work->examined[cell] |= bit;
    work->narrow[cell] |= fit == CP_LOCAL_NARROW ? bit : 0U;
    at->inside |= fit == CP_LOCAL_FULL ? bit : 0U;
}

void cp_thin_examine(CpSheetWork *work, const CpSheetProblem *problem)
{
    for (uint32_t i = 0U; i < work->tree.count; ++i) {
        for (uint32_t layer = 0U; layer < problem->layer_count; ++layer) {
            examine(work, problem, i, layer);
        }
    }
}

void cp_thin_start(CpSheetWork *work)
{
    for (uint32_t i = 0U; i < work->tree.count; ++i) {
        work->split[i] = false;
    }
}

/* What a leaf is for the search in one layer. */
typedef enum {
    NO_COPPER = 0,
    PLAIN = 1,  /* Partly copper, but no narrow copper goes through it. */
    NARROW = 2, /* Narrow copper can go through it. */
    LOOSE = 3,  /* Full copper that has no path to the ground in the worst solution. */
    WIDE = 4    /* Full copper with a potential. */
} Role;

static Role role_of(const CpSheetWork *work, uint32_t leaf, uint32_t layer) // NOLINT(bugprone-easily-swappable-parameters)
{
    const uint64_t bit = UINT64_C(1) << layer;
    if ((work->tree.cells[leaf].touch & bit) == 0U) {
        return NO_COPPER;
    }
    if ((work->tree.cells[leaf].inside & bit) != 0U) {
        /* cp_join_compare gives copper without a path only a high value. */
        return isfinite(work->cell_span[leaf].low) ? WIDE : LOOSE;
    }
    return (work->narrow[leaf] & bit) != 0U ? NARROW : PLAIN;
}

/* The potentials of both solutions in the full copper around a square. */
typedef struct {
    CpSheetSpan of[CP_SHEET_KINDS];
} Around;

static void widen(CpSheetSpan *span, float low, float high) // NOLINT(bugprone-easily-swappable-parameters)
{
    span->low = fminf(span->low, low);
    span->high = fmaxf(span->high, high);
}

static void take_leaf(const CpSheetWork *work, uint32_t leaf, Around *around)
{
    widen(&around->of[CP_SHEET_WORST], work->cell_span[leaf].low, work->cell_span[leaf].high);
    for (size_t i = 0U; i < (size_t)CP_TREE_SIDES; ++i) {
        const float best = (float)cp_mesh_potential(
            work, CP_SHEET_BEST, work->best[0][work->tree.cells[leaf].point[i]]);
        widen(&around->of[CP_SHEET_BEST], best, best);
    }
}

/* Start a walk through the leaves in the frame of a square. */
static void start_walk(CpShapeWalk *walk, const CpTree *tree, int32_t edge_nm, uint32_t cell) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpTreeCell *at = &tree->cells[cell];
    const int32_t size = cp_tree_size(tree, cell);
    const CpBoardBox box = {{at->x, at->y}, {at->x + size, at->y + size}};
    const double reach = reach_sizes * (double)size + reach_edges * (double)edge_nm;
    cp_shape_walk_box(walk, box, (int32_t)reach);
}

static Around look_around(const CpSheetWork *work, const CpSheetProblem *problem, uint32_t cell, // NOLINT(bugprone-easily-swappable-parameters)
                          uint32_t layer)
{
    Around around = {{{INFINITY, -INFINITY}, {INFINITY, -INFINITY}}};
    CpShapeWalk walk;
    start_walk(&walk, &work->tree, problem->edge_nm, cell);
    uint32_t leaf = cp_shape_walk_next(&walk, &work->tree);
    for (uint32_t k = 0U; k < (uint32_t)CP_TREE_MAX_CELLS && leaf != CP_TREE_NONE; ++k) {
        if (role_of(work, leaf, layer) == WIDE) {
            take_leaf(work, leaf, &around);
        }
        leaf = cp_shape_walk_next(&walk, &work->tree);
    }
    return around;
}

/* Full copper gets a path to the ground only if the squares at its edges are smaller. */
static void split_around(CpSheetWork *work, const CpSheetProblem *problem, uint32_t cell, // NOLINT(bugprone-easily-swappable-parameters)
                         uint32_t layer)
{
    CpShapeWalk walk;
    start_walk(&walk, &work->tree, problem->edge_nm, cell);
    uint32_t leaf = cp_shape_walk_next(&walk, &work->tree);
    for (uint32_t k = 0U; k < (uint32_t)CP_TREE_MAX_CELLS && leaf != CP_TREE_NONE; ++k) {
        work->split[leaf] = (bool)(work->split[leaf] || role_of(work, leaf, layer) == PLAIN);
        leaf = cp_shape_walk_next(&walk, &work->tree);
    }
}

/* True for a square in the window with the highest density. */
static bool is_at_top(const CpSheetWork *work, uint32_t cell, uint32_t layer) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpBoardPoint top = work->spots[layer].top;
    const double half = 0.5 * (double)cp_tree_size(&work->tree, cell);
    const double x = (double)work->tree.cells[cell].x + half - (double)top.x;
    const double y = (double)work->tree.cells[cell].y + half - (double)top.y;
    return (bool)(fmax(fabs(x), fabs(y)) <= half + 0.5 * (double)work->window_nm);
}

/* If the first network closes a slit at one place only, all the current over the slit goes through
 * this place. The upper value is then right, but much too high. The second network has a much
 * higher voltage around this square than the first one. So make the square smaller, but do not
 * refuse the density for it. */
static bool is_closed(const CpSheetWork *work, const CpSheetProblem *problem, uint32_t cell, // NOLINT(bugprone-easily-swappable-parameters)
                      uint32_t layer, double strongest) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpSheetTile *tile = &work->tiles[cell];
    if (!(tile->square[CP_SHEET_BEST] > strongest * tile->flow[CP_SHEET_BEST])) {
        return false;
    }
    const Around around = look_around(work, problem, cell, layer);
    const CpSheetSpan *best = &around.of[CP_SHEET_BEST];
    const CpSheetSpan *worst = &around.of[CP_SHEET_WORST];
    return (bool)((double)worst->high - (double)worst->low
                  > closed_factor * ((double)best->high - (double)best->low));
}

void cp_thin_find(CpSheetWork *work, const CpSheetProblem *problem, uint32_t layer,
                  CpSheetPeak *peak)
{
    for (uint32_t i = 0U; i < work->tree.count; ++i) {
        const Role role = cp_tree_leaf(&work->tree, i) ? role_of(work, i, layer) : NO_COPPER;
        if (role == PLAIN && peak->found && is_at_top(work, i, layer)
            && is_closed(work, problem, i, layer, peak->high)) {
            work->split[i] = true;
        } else if (role == NARROW) {
            work->split[i] = true;
            peak->unresolved = true;
        } else if (role == LOOSE) {
            split_around(work, problem, i, layer);
            peak->unresolved = true;
        }
    }
}

/* The size of the largest square that must be smaller and can be, or 0. */
static int32_t find_largest(const CpSheetWork *work, uint32_t solved, int32_t edge) // NOLINT(bugprone-easily-swappable-parameters)
{
    int32_t largest = 0;
    for (uint32_t i = 0U; i < solved; ++i) {
        const int32_t size = cp_tree_size(&work->tree, i);
        if (work->split[i] && cp_tree_leaf(&work->tree, i) && size > edge
            && work->tree.cells[i].level < work->tree.max_level && size > largest) {
            largest = size;
        }
    }
    return largest;
}

bool cp_thin_divide(CpSheetWork *work, const CpSheetProblem *problem, uint32_t solved, // NOLINT(bugprone-easily-swappable-parameters)
                    bool any, uint32_t max_cells)
{
    CpTree *tree = &work->tree;
    const uint32_t count = tree->count;
    const int32_t smallest = any ? problem->edge_nm / (int32_t)SMALLEST : problem->edge_nm;
    const int32_t largest = find_largest(work, solved, smallest);
    /* One large square can close the copper. Then small ones at another place do not help. */
    for (uint32_t i = 0U; i < solved && largest > 0 && tree->count < max_cells; ++i) {
        const int32_t size = cp_tree_size(tree, i);
        if (work->split[i] && cp_tree_leaf(tree, i) && size > smallest
            && size >= largest / 2) {
            (void)cp_tree_split(tree, i);
        }
    }
    cp_shape_classify(&work->shapes, &problem->drawing, tree, count, problem->edge_nm);
    return (bool)(tree->count > count);
}
