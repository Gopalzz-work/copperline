#include "calc_copper_thin.h"

#include <math.h>
#include "calc_copper_mesh.h"

enum {
    BESIDE = 9,  /* A square and the ones around it, or 8 directions. */
    STEPS = 100, /* More than the longest way has. */
    REACH = 3,   /* The way through partial squares: this many, and 5 times the edge tolerance. */
    WIDE = 10    /* A way through this many squares of full copper is not in narrow copper. */
};

/* A square of full copper is lost if the worst solution has less than this part of the flow
 * of the best one. */
static const double lost_part = 0.1;
/* Copper beside the flow is within 49 degrees of the direction across it. Two of the 8
 * directions to each side then are, for each direction of the flow. */
static const double slant = 0.75;
/* Narrow copper is important if it has more than this part of the highest density. */
static const double least_part = 0.1;
/* Copper with this part of the highest field gets smaller squares first. */
static const double first_part = 0.5;

void cp_thin_start(CpSheetWork *work)
{
    for (uint32_t i = 0U; i < work->tree.count; ++i) {
        work->thin[i] = 0.0F;
    }
    work->strongest = 0.0;
}

/* True for a leaf with flow in the best solution only. */
static bool is_lost(const CpSheetWork *work, uint32_t leaf)
{
    const double *flow = work->tiles[leaf].flow;
    return (bool)(cp_tree_leaf(&work->tree, leaf) && flow[CP_SHEET_BEST] > 0.0
                  && flow[CP_SHEET_WORST] < lost_part * flow[CP_SHEET_BEST]);
}

/* The change of the best potential over a leaf in x and in y. The flow has this
 * direction, or the opposite one. */
static void find_direction(const CpSheetWork *work, uint32_t leaf, double along[2])
{
    double at[CP_TREE_SIDES];
    for (size_t i = 0U; i < (size_t)CP_TREE_SIDES; ++i) {
        at[i] = cp_mesh_potential(work, CP_SHEET_BEST,
                                  work->best[0][work->tree.cells[leaf].point[i]]);
    }
    along[0] = at[1] + at[2] - at[0] - at[3];
    along[1] = at[2] + at[3] - at[0] - at[1];
}

/* Follow the copper from the middle of a leaf in a direction. True if the way comes to a
 * square of full copper that is not lost, or goes through much full copper. */
static bool meets_copper(const CpSheetWork *work, const CpSheetProblem *problem, uint32_t layer, // NOLINT(bugprone-easily-swappable-parameters)
                         uint32_t leaf, const int32_t direction[2])
{
    const CpTree *tree = &work->tree;
    const uint64_t bit = UINT64_C(1) << layer;
    int64_t x = (int64_t)tree->cells[leaf].x + cp_tree_size(tree, leaf) / 2;
    int64_t y = (int64_t)tree->cells[leaf].y + cp_tree_size(tree, leaf) / 2;
    int64_t cut = 0; /* The length of the way in squares that are only partly copper. */
    int64_t full = 0;
    int64_t largest = 0;
    uint32_t cell = leaf;
    for (int i = 0; i < STEPS && cell != CP_TREE_NONE; ++i) {
        const int32_t size = cp_tree_size(tree, cell);
        const bool inside = (bool)((tree->cells[cell].inside & bit) != 0U);
        largest = size > largest ? size : largest;
        if ((tree->cells[cell].touch & bit) == 0U
            || cut > REACH * largest + 5 * (int64_t)problem->edge_nm) {
            return false;
        }
        cut += inside ? 0 : size / 2;
        full += inside ? size / 2 : 0;
        if (full >= WIDE * (int64_t)cp_tree_size(tree, leaf)
            || (inside && !is_lost(work, cell))) {
            return true;
        }
        x += (int64_t)direction[0] * (size / 2);
        y += (int64_t)direction[1] * (size / 2);
        cell = cp_tree_find(tree, x, y);
    }
    return false;
}

/* The squares at the edge of wide copper have no flow in the worst solution, but they are
 * beside full copper, seen across their flow. Narrow copper has nothing beside its flow.
 * If the best solution closes a slit, also the full copper beside it is lost. But this
 * copper is wide. */
static bool is_thin(const CpSheetWork *work, const CpSheetProblem *problem, uint32_t layer, // NOLINT(bugprone-easily-swappable-parameters)
                    uint32_t leaf)
{
    double along[2];
    find_direction(work, leaf, along);
    const double most = slant * hypot(along[0], along[1]);
    for (int32_t i = 0; i < BESIDE; ++i) {
        const int32_t step[2] = {i % 3 - 1, i / 3 - 1};
        const double x = (double)step[0];
        const double y = (double)step[1];
        if ((step[0] != 0 || step[1] != 0)
            && fabs(x * along[0] + y * along[1]) <= most * hypot(x, y)
            && meets_copper(work, problem, layer, leaf, step)) {
            return false;
        }
    }
    return true;
}

/* True for a leaf that is only partly copper. */
static bool is_cut(const CpSheetWork *work, uint32_t leaf, uint32_t layer) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpTreeCell *cell = &work->tree.cells[leaf];
    return (bool)((((cell->touch & ~cell->inside) >> layer) & 1U) != 0U);
}

/* Keep the field for a leaf in narrow copper, and for the squares beside it that are not
 * smaller. One of them can close the way into the wide copper or into a pad, also if it has
 * no flow itself. Only a square that is partly copper needs smaller ones. */
static void mark_thin(CpSheetWork *work, uint32_t leaf, uint32_t layer, float field) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpTree *tree = &work->tree;
    const int32_t size = cp_tree_size(tree, leaf);
    const int64_t x = (int64_t)tree->cells[leaf].x + size / 2;
    const int64_t y = (int64_t)tree->cells[leaf].y + size / 2;
    for (int32_t i = 0; i < BESIDE; ++i) {
        const uint32_t cell = cp_tree_find(tree, x + (int64_t)size * (i % 3 - 1),
                                           y + (int64_t)size * (i / 3 - 1));
        if (cell != CP_TREE_NONE && cp_tree_size(tree, cell) >= size
            && is_cut(work, cell, layer)) {
            work->thin[cell] = fmaxf(work->thin[cell], field);
        }
    }
}

void cp_thin_find(CpSheetWork *work, const CpSheetProblem *problem, uint32_t layer,
                  CpSheetPeak *peak)
{
    /* The field is the density in a layer with the conductance 1. So it can be compared
     * with other layers. */
    const double conductance = problem->layers[layer].copper[CP_SHEET_BEST];
    if (!peak->found) {
        return;
    }
    for (uint32_t i = 0U; i < work->tree.count; ++i) {
        const CpSheetTile *tile = &work->tiles[i];
        if (!is_lost(work, i)) {
            continue;
        }
        const double density = tile->square[CP_SHEET_BEST] / tile->flow[CP_SHEET_BEST];
        if (density > least_part * peak->high && is_thin(work, problem, layer, i)) {
            peak->thin = fmax(peak->thin, density);
            mark_thin(work, i, layer, (float)(density / conductance));
        }
    }
    work->strongest = fmax(work->strongest, peak->high / conductance);
}

/* The size of the largest square of narrow copper that can be smaller, or 0. */
static int32_t find_largest(const CpSheetWork *work, uint32_t solved, double least, // NOLINT(bugprone-easily-swappable-parameters)
                            int32_t edge)
{
    int32_t largest = 0;
    for (uint32_t i = 0U; i < solved; ++i) {
        const int32_t size = cp_tree_size(&work->tree, i);
        if ((double)work->thin[i] > least && cp_tree_leaf(&work->tree, i) && size > edge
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
    const double least = (any ? least_part : first_part) * work->strongest;
    const int32_t largest = find_largest(work, solved, least, problem->edge_nm);
    /* One large square can close the copper. Then small ones at another place do not help. */
    for (uint32_t i = 0U; i < solved && largest > 0 && tree->count < max_cells; ++i) {
        const int32_t size = cp_tree_size(tree, i);
        if ((double)work->thin[i] > least && cp_tree_leaf(tree, i) && size > problem->edge_nm
            && size >= largest / 2) {
            (void)cp_tree_split(tree, i);
        }
    }
    cp_shape_classify(&work->shapes, &problem->drawing, tree, count, problem->edge_nm);
    return (bool)(tree->count > count);
}
