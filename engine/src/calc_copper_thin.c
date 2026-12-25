#include "calc_copper_thin.h"

#include <float.h>
#include <math.h>
#include "calc_copper_local.h"
#include "calc_copper_mesh.h"

enum { SMALLEST = 4 /* Squares at narrow copper can be this much smaller than the tolerance. */ };

/* The search for wide copper around a square goes as far as the frame of cp_local_fit. */
static const double reach_sizes = 2.2;
static const double reach_edges = 3.4;
/* The shortest way through a window whose middle is at copper, as a part of its side. */
static const double way_part = 0.5;
/* A square with this many times the highest field gets smaller squares first. */
static const double first_part = 2.0;
static const double above_first = 2.02;
/* A closed slit has this many times the voltage of the first network in the second one. */
static const double closed_factor = 2.0;
static const double m_per_nm = 1e-9;

void cp_thin_prepare(CpSheetWork *work, const CpSheetProblem *problem)
{
    for (uint32_t i = 0U; i < (uint32_t)CP_TREE_MAX_CELLS; ++i) {
        work->examined[i] = 0U;
        work->narrow[i] = 0U;
    }
    cp_local_prepare(work, problem);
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
        work->thin[i] = 0.0F;
    }
    work->strongest = 0.0;
}

static uint32_t find_group(CpSheetWork *work, uint32_t cell)
{
    for (int i = 0; i < CP_TREE_MAX_CELLS && work->group[cell] != cell; ++i) {
        work->group[cell] = work->group[work->group[cell]];
        cell = work->group[cell];
    }
    return cell;
}

static void widen(CpSheetSpan *span, float low, float high) // NOLINT(bugprone-easily-swappable-parameters)
{
    span->low = fminf(span->low, low);
    span->high = fmaxf(span->high, high);
}

static void unite(CpSheetWork *work, uint32_t a, uint32_t b) // NOLINT(bugprone-easily-swappable-parameters)
{
    const uint32_t first = find_group(work, a);
    const uint32_t second = find_group(work, b);
    const uint32_t root = first < second ? first : second;
    const uint32_t other = first < second ? second : first;
    if (root == other) {
        return;
    }
    work->group[other] = root;
    for (size_t k = 0U; k < (size_t)CP_SHEET_KINDS; ++k) {
        widen(&work->group_span[k][root], work->group_span[k][other].low,
              work->group_span[k][other].high);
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

/* Give the potentials of a leaf of full copper to a group. */
static void take_leaf(CpSheetWork *work, uint32_t cell, uint32_t leaf) // NOLINT(bugprone-easily-swappable-parameters)
{
    const uint32_t root = find_group(work, cell);
    widen(&work->group_span[CP_SHEET_WORST][root], work->cell_span[leaf].low,
          work->cell_span[leaf].high);
    for (size_t i = 0U; i < (size_t)CP_TREE_SIDES; ++i) {
        const float best = (float)cp_mesh_potential(
            work, CP_SHEET_BEST, work->best[0][work->tree.cells[leaf].point[i]]);
        widen(&work->group_span[CP_SHEET_BEST][root], best, best);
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

/* Give the potentials of the full copper in the frame of a square to its group. */
static void take_wide(CpSheetWork *work, const CpSheetProblem *problem, uint32_t cell, // NOLINT(bugprone-easily-swappable-parameters)
                      uint32_t layer)
{
    CpShapeWalk walk;
    start_walk(&walk, &work->tree, problem->edge_nm, cell);
    uint32_t leaf = cp_shape_walk_next(&walk, &work->tree);
    for (uint32_t k = 0U; k < (uint32_t)CP_TREE_MAX_CELLS && leaf != CP_TREE_NONE; ++k) {
        if (role_of(work, leaf, layer) == WIDE) {
            take_leaf(work, cell, leaf);
        }
        leaf = cp_shape_walk_next(&walk, &work->tree);
    }
}

/* Give the potentials around a square at the edge of wide copper to a group. The square is not
 * in a group itself, so its own range can keep them for the next group. */
static void take_edge(CpSheetWork *work, const CpSheetProblem *problem, uint32_t cell, // NOLINT(bugprone-easily-swappable-parameters)
                      uint32_t edge, uint32_t layer)
{
    if (!work->group_known[edge]) {
        work->group_known[edge] = true;
        take_wide(work, problem, edge, layer);
    }
    const uint32_t root = find_group(work, cell);
    for (size_t k = 0U; k < (size_t)CP_SHEET_KINDS; ++k) {
        widen(&work->group_span[k][root], work->group_span[k][edge].low,
              work->group_span[k][edge].high);
    }
}

/* Join a square with the ones near it that narrow copper can also use, and take the
 * potentials of the full copper. Between them, there can be squares at the edge of wide copper.
 * So look for full copper also from there. */
static void look_around(CpSheetWork *work, const CpSheetProblem *problem, uint32_t cell, // NOLINT(bugprone-easily-swappable-parameters)
                        uint32_t layer)
{
    CpShapeWalk walk;
    take_wide(work, problem, cell, layer);
    start_walk(&walk, &work->tree, problem->edge_nm, cell);
    uint32_t leaf = cp_shape_walk_next(&walk, &work->tree);
    for (uint32_t k = 0U; k < (uint32_t)CP_TREE_MAX_CELLS && leaf != CP_TREE_NONE; ++k) {
        const Role role = role_of(work, leaf, layer);
        if (role == PLAIN) {
            take_edge(work, problem, cell, leaf, layer);
        } else if (role == NARROW || role == LOOSE) {
            unite(work, cell, leaf);
        }
        leaf = cp_shape_walk_next(&walk, &work->tree);
    }
}

static void start_groups(CpSheetWork *work)
{
    const CpSheetSpan none = {INFINITY, -INFINITY};
    for (uint32_t i = 0U; i < work->tree.count; ++i) {
        work->group[i] = i;
        work->group_known[i] = false;
        work->group_span[CP_SHEET_BEST][i] = none;
        work->group_span[CP_SHEET_WORST][i] = none;
    }
}

/* The lowest and the highest potential of all terminals. */
static CpSheetSpan span_of_net(const CpSheetWork *work, const CpSheetProblem *problem)
{
    CpSheetSpan span = {0.0F, 0.0F};
    for (uint32_t i = 0U; i < problem->terminal_count; ++i) {
        const float here = (float)cp_mesh_potential(
            work, CP_SHEET_WORST, cp_mesh_terminal(work, problem, i, CP_SHEET_WORST));
        widen(&span, here, here);
    }
    return span;
}

/* A pad or a hole gives its potential to the groups that it touches. A hole without a path to
 * the ground in the worst solution can have each potential of the net. */
static void take_contact(CpSheetWork *work, const CpSheetProblem *problem, uint32_t index, // NOLINT(bugprone-easily-swappable-parameters)
                         uint32_t layer, CpSheetSpan all)
{
    CpShapeWalk walk;
    const CpSheetContact *contact = &problem->contacts[index];
    const uint32_t joint = work->joint[index] + layer - contact->top;
    const uint32_t node = work->joint_node[CP_SHEET_WORST][joint];
    if (node == CP_NET_GROUND || cp_net_connected(&work->net, node)) {
        all.low = (float)cp_mesh_potential(work, CP_SHEET_WORST, node);
        all.high = all.low;
    }
    const float best = (float)cp_mesh_potential(work, CP_SHEET_BEST,
                                                work->joint_node[CP_SHEET_BEST][joint]);
    cp_shape_walk_box(&walk, cp_shape_box(&problem->drawing, &contact->area), 1);
    uint32_t leaf = cp_shape_walk_next(&walk, &work->tree);
    for (uint32_t k = 0U; k < (uint32_t)CP_TREE_MAX_CELLS && leaf != CP_TREE_NONE; ++k) {
        const Role role = role_of(work, leaf, layer);
        if (role == NARROW || role == LOOSE) {
            const uint32_t root = find_group(work, leaf);
            widen(&work->group_span[CP_SHEET_WORST][root], all.low, all.high);
            widen(&work->group_span[CP_SHEET_BEST][root], best, best);
        }
        leaf = cp_shape_walk_next(&walk, &work->tree);
    }
}

static void make_groups(CpSheetWork *work, const CpSheetProblem *problem, uint32_t layer)
{
    for (uint32_t i = 0U; i < work->tree.count; ++i) {
        const Role role = cp_tree_leaf(&work->tree, i) ? role_of(work, i, layer) : NO_COPPER;
        if (role == NARROW || role == LOOSE) {
            look_around(work, problem, i, layer);
        }
    }
    const CpSheetSpan all = span_of_net(work, problem);
    for (uint32_t i = 0U; i < problem->contact_count; ++i) {
        if (problem->contacts[i].top <= layer && problem->contacts[i].bottom >= layer) {
            take_contact(work, problem, i, layer, all);
        }
    }
}

/* The highest mean field that a window can have in the group of a square. */
static double field_of(CpSheetWork *work, uint32_t cell)
{
    const uint32_t root = find_group(work, cell);
    double voltage = 0.0;
    for (size_t k = 0U; k < (size_t)CP_SHEET_KINDS; ++k) {
        const CpSheetSpan *span = &work->group_span[k][root];
        voltage = span->high > span->low
            ? fmax(voltage, (double)span->high - (double)span->low) : voltage;
    }
    return voltage / (way_part * (double)work->window_nm * m_per_nm);
}

/* The squares with this field must be smaller. Full copper gets a path to the ground only if
 * the squares at its edges are smaller. */
static void mark(CpSheetWork *work, const CpSheetProblem *problem, uint32_t cell, // NOLINT(bugprone-easily-swappable-parameters)
                 uint32_t layer, float field) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpShapeWalk walk;
    if (role_of(work, cell, layer) == NARROW) {
        work->thin[cell] = fmaxf(work->thin[cell], field);
        return;
    }
    start_walk(&walk, &work->tree, problem->edge_nm, cell);
    uint32_t leaf = cp_shape_walk_next(&walk, &work->tree);
    for (uint32_t k = 0U; k < (uint32_t)CP_TREE_MAX_CELLS && leaf != CP_TREE_NONE; ++k) {
        if (role_of(work, leaf, layer) == PLAIN) {
            work->thin[leaf] = fmaxf(work->thin[leaf], field);
        }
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
static void open_slit(CpSheetWork *work, const CpSheetProblem *problem, uint32_t cell, // NOLINT(bugprone-easily-swappable-parameters)
                      uint32_t layer, double strongest) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpSheetTile *tile = &work->tiles[cell];
    if (!(tile->square[CP_SHEET_BEST] > strongest * tile->flow[CP_SHEET_BEST]
              * problem->layers[layer].copper[CP_SHEET_BEST])) {
        return;
    }
    if (!work->group_known[cell]) {
        work->group_known[cell] = true;
        take_wide(work, problem, cell, layer);
    }
    const CpSheetSpan *best = &work->group_span[CP_SHEET_BEST][cell];
    const CpSheetSpan *worst = &work->group_span[CP_SHEET_WORST][cell];
    if ((double)worst->high - (double)worst->low
        > closed_factor * ((double)best->high - (double)best->low)) {
        work->thin[cell] = fmaxf(work->thin[cell], (float)(above_first * strongest));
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
    start_groups(work);
    make_groups(work, problem, layer);
    for (uint32_t i = 0U; i < work->tree.count; ++i) {
        const Role role = cp_tree_leaf(&work->tree, i) ? role_of(work, i, layer) : NO_COPPER;
        if (role == PLAIN && is_at_top(work, i, layer)) {
            open_slit(work, problem, i, layer, peak->high / conductance);
        }
        if (role != NARROW && role != LOOSE) {
            continue;
        }
        const double field = field_of(work, i);
        if (field * conductance > peak->high) {
            peak->thin = fmax(peak->thin, field * conductance);
            mark(work, problem, i, layer, (float)field);
        }
    }
    work->strongest = fmax(work->strongest, peak->high / conductance);
}

/* The size of the largest square with a higher field that can be smaller, or 0. */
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
    const double least = (any ? 1.0 : first_part) * work->strongest;
    const int32_t smallest = problem->edge_nm / (int32_t)SMALLEST;
    const int32_t largest = find_largest(work, solved, least, smallest);
    /* One large square can close the copper. Then small ones at another place do not help. */
    for (uint32_t i = 0U; i < solved && largest > 0 && tree->count < max_cells; ++i) {
        const int32_t size = cp_tree_size(tree, i);
        if ((double)work->thin[i] > least && cp_tree_leaf(tree, i) && size > smallest
            && size >= largest / 2) {
            (void)cp_tree_split(tree, i);
        }
    }
    cp_shape_classify(&work->shapes, &problem->drawing, tree, count, problem->edge_nm);
    return (bool)(tree->count > count);
}
