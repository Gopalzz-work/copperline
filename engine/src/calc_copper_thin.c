#include "calc_copper_thin.h"

#include <float.h>
#include <math.h>
#include "calc_copper_mesh.h"

enum {
    BESIDE = 9,  /* A square and the ones around it, or 8 directions. */
    STEPS = 100, /* More than the longest way has. */
    REACH = 3,   /* The way through partial squares: this many, and 5 times the edge tolerance. */
    OVER = 6,    /* The same for a way from one side of a gap to the other one. */
    NO_COPPER = -1,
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
/* The tangent of 22.5 degrees. One of the 8 directions is within this angle of the flow. */
static const double nearest = 0.41421356237309503;
static const double m_per_nm = 1e-9;
/* The density is known only for a neck that has at least this many windows. */
static const double shortest_neck = 1.25;
/* Copper beside the flow is near if it is not farther than this part of the way along the flow.
 * In a gap it is farther, also if the direction is 22.5 degrees wrong. */
static const double near_part = 0.4;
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

/* Follow the copper from the middle of a leaf in a direction. If the way comes to a square of
 * full copper that is not lost, or goes through much full copper, return its length in squares
 * that are only partly copper, along x or y. If there is none within the reach, return
 * NO_COPPER. */
static int64_t find_copper(const CpSheetWork *work, const CpSheetProblem *problem, uint32_t layer, // NOLINT(bugprone-easily-swappable-parameters)
                           uint32_t leaf, const int32_t direction[2], int64_t reach)
{
    const CpTree *tree = &work->tree;
    const uint64_t bit = UINT64_C(1) << layer;
    /* A place on the line between two squares belongs to the higher one, so a way to lower
     * coordinates starts 1 nm beside the middle. */
    int64_t x = (int64_t)tree->cells[leaf].x + cp_tree_size(tree, leaf) / 2
        - (direction[0] < 0 ? 1 : 0);
    int64_t y = (int64_t)tree->cells[leaf].y + cp_tree_size(tree, leaf) / 2
        - (direction[1] < 0 ? 1 : 0);
    int64_t cut = 0; /* The length of the way in squares that are only partly copper. */
    int64_t full = 0;
    int64_t largest = 0;
    uint32_t cell = leaf;
    for (int i = 0; i < STEPS && cell != CP_TREE_NONE; ++i) {
        const int32_t size = cp_tree_size(tree, cell);
        const bool inside = (bool)((tree->cells[cell].inside & bit) != 0U);
        largest = size > largest ? size : largest;
        if ((tree->cells[cell].touch & bit) == 0U
            || cut > reach * largest + 5 * (int64_t)problem->edge_nm) {
            return NO_COPPER;
        }
        cut += inside ? 0 : size / 2;
        full += inside ? size / 2 : 0;
        if (full >= WIDE * (int64_t)cp_tree_size(tree, leaf)
            || (inside && !is_lost(work, cell))) {
            return cut;
        }
        x += (int64_t)direction[0] * (size / 2);
        y += (int64_t)direction[1] * (size / 2);
        cell = cp_tree_find(tree, x, y);
    }
    return NO_COPPER;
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
            && find_copper(work, problem, layer, leaf, step, REACH) != NO_COPPER) {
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

/* The way from the middle of a leaf to wide copper in a direction and in the opposite one: the
 * shorter one, or both together. INFINITY if there is no such copper. */
static double find_way(const CpSheetWork *work, const CpSheetProblem *problem, uint32_t layer, // NOLINT(bugprone-easily-swappable-parameters)
                       uint32_t leaf, const int32_t direction[2], bool both)
{
    const int32_t back[2] = {-direction[0], -direction[1]};
    const int64_t first = find_copper(work, problem, layer, leaf, direction, OVER);
    const int64_t second = find_copper(work, problem, layer, leaf, back, OVER);
    const double ahead = first == NO_COPPER ? (double)INFINITY : (double)first;
    const double behind = second == NO_COPPER ? (double)INFINITY : (double)second;
    return hypot((double)direction[0], (double)direction[1])
        * (both ? ahead + behind : fmin(ahead, behind));
}

/* The distance between two pieces of wide copper if a leaf is between them, or 0. The way along
 * the flow comes to wide copper at both ends, and there is none near it beside the flow, as at an
 * edge or a corner. The best solution closes the gap there. There can be nothing in the gap, or
 * narrow copper that is_thin does not find, because it also sees the wide copper. Only smaller
 * squares show the difference. A gap that is shorter than each neck with a known density has no
 * effect. */
static double find_gap(const CpSheetWork *work, const CpSheetProblem *problem, uint32_t layer, // NOLINT(bugprone-easily-swappable-parameters)
                       uint32_t leaf)
{
    double along[2];
    int32_t ahead[2] = {0, 0};
    if (!is_cut(work, leaf, layer) || cp_tree_size(&work->tree, leaf) <= problem->edge_nm) {
        return 0.0;
    }
    find_direction(work, leaf, along);
    const double least = nearest * fmax(fabs(along[0]), fabs(along[1]));
    for (size_t i = 0U; i < 2U; ++i) {
        if (fabs(along[i]) > least) {
            ahead[i] = along[i] > 0.0 ? 1 : -1;
        }
    }
    const int32_t beside[2] = {-ahead[1], ahead[0]};
    const double length = find_way(work, problem, layer, leaf, ahead, true);
    if (!isfinite(length) || length < shortest_neck * (double)work->window_nm
        || find_way(work, problem, layer, leaf, beside, false) < near_part * length) {
        return 0.0;
    }
    return length * m_per_nm;
}

/* The highest density that a lost leaf shows or can hide, or 0 if it is not above the least one or
 * if the leaf is only the edge of wide copper. The field in narrow copper over a gap is about the
 * difference of the two sides divided by the distance. */
static double hidden_density(const CpSheetWork *work, const CpSheetProblem *problem,
                             uint32_t layer, uint32_t leaf, double least)
{
    const CpSheetTile *tile = &work->tiles[leaf];
    const double density = tile->square[CP_SHEET_BEST] / tile->flow[CP_SHEET_BEST];
    const double apart = (double)work->apart[leaf];
    const double gap = find_gap(work, problem, layer, leaf);
    double most = density;
    if (gap > 0.0 && apart < 0.5 * (double)FLT_MAX) { /* Both sides have a path to the ground. */
        most = fmax(most, problem->layers[layer].copper[CP_SHEET_BEST] * apart / gap);
    }
    if (gap > 0.0 && most > least) {
        return most;
    }
    return density > least && is_thin(work, problem, layer, leaf) ? density : 0.0;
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
        if (!is_lost(work, i)) {
            continue;
        }
        const double density = hidden_density(work, problem, layer, i, least_part * peak->high);
        if (density > 0.0) {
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
