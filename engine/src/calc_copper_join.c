#include "calc_copper_join.h"

#include <math.h>
#include "calc_copper_mesh.h"

/* The comparison of two larger polygons takes too long. */
enum { MAX_LINES = 1 << 20 };

/* A smaller part of the highest potential has only a small effect. */
static const double small_step = 0.05;

/* The squares can be too large to show if a hole touches copper, so the shapes
 * themselves are compared. */
static bool is_bare(const CpSheetWork *work, const CpSheetProblem *problem,
                    const CpSheetContact *hole)
{
    const CpCopperDrawing *drawing = &problem->drawing;
    const uint64_t layers = problem->board ? UINT64_C(1) << CP_COPPER_BOARD_LAYER
        : (UINT64_C(2) << hole->bottom) - (UINT64_C(1) << hole->top);
    const uint32_t cell = cp_tree_find(&work->tree, hole->area.start.x, hole->area.start.y);
    if (cell != CP_TREE_NONE && (work->tree.cells[cell].inside & layers) != 0U) {
        return false;
    }
    for (uint32_t i = 0U; i < drawing->shape_count; ++i) {
        const CpCopperShape *shape = &drawing->shapes[i];
        if (((layers >> shape->layer) & 1U) != 0U
            && cp_shape_meets(drawing, &hole->area, shape, (double)problem->edge_nm)) {
            return false;
        }
    }
    return true;
}

bool cp_join_has_bare_hole(const CpSheetWork *work, const CpSheetProblem *problem)
{
    for (uint32_t i = 0U; i < problem->contact_count; ++i) {
        if (problem->contacts[i].terminal == CP_SHEET_NO_TERMINAL
            && is_bare(work, problem, &problem->contacts[i])) {
            return true;
        }
    }
    return false;
}

/* True if two contacts are one piece of metal. */
static bool is_one(const CpSheetProblem *problem, uint32_t a, uint32_t b) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpSheetContact *first = &problem->contacts[a];
    const CpSheetContact *second = &problem->contacts[b];
    const uint64_t lines =
        (uint64_t)(first->area.form == CP_COPPER_POLYGON ? first->area.point_count : 1U)
        * (second->area.form == CP_COPPER_POLYGON ? second->area.point_count : 1U);
    return (bool)(a == b
                  || (first->terminal == second->terminal
                      && first->terminal != CP_SHEET_NO_TERMINAL)
                  || lines > (uint64_t)MAX_LINES
                  || cp_shape_meets(&problem->drawing, &first->area, &second->area, 0.0));
}

static void widen(CpSheetSpan *span, const CpSheetSpan *other)
{
    span->low = fminf(span->low, other->low);
    span->high = fmaxf(span->high, other->high);
}

/* The mean potential of a square in the worst solution. It is empty if the square has
 * no path to the ground. */
static CpSheetSpan mean_potential(const CpSheetWork *work, const CpMeshTriangle *triangles,
                                  uint32_t count, const uint32_t *slots)
{
    const CpSheetSpan none = {INFINITY, -INFINITY};
    double sum = 0.0;
    for (uint32_t i = 0U; i < count; ++i) {
        const uint32_t node = slots[triangles[i].node];
        if (node != CP_NET_GROUND && !cp_net_connected(&work->net, node)) {
            return none;
        }
        sum += cp_mesh_potential(work, CP_SHEET_WORST, node);
    }
    const CpSheetSpan mean = {(float)(sum / (double)count), (float)(sum / (double)count)};
    return mean;
}

/* The three steps from the copper of the worst solution over a gap. */
typedef enum {
    FROM_COPPER = 0, /* Its potentials go to its points. */
    TO_GAP = 1,      /* The points give them to the squares beside it. */
    OVER_GAP = 2     /* These squares give them to all of their points. */
} Step;

/* Give the potentials of the corners of a triangle to a square, or the other way. */
static void pass_on(CpSheetWork *work, const CpMeshTriangle *triangle, CpSheetSpan *span,
                    Step step)
{
    for (size_t k = 0U; k < 3U; ++k) {
        CpSheetSpan *point = &work->point_span[triangle->corner[k]];
        if (step == TO_GAP) {
            widen(span, point);
        } else {
            widen(point, span);
        }
    }
}

static void take_step(CpSheetWork *work, uint32_t cell, Step step, const uint32_t *slots) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpMeshTriangle triangles[CP_MESH_TRIANGLES];
    const uint32_t count = cp_mesh_triangles(&work->tree, cell, triangles);
    CpSheetSpan *span = &work->cell_span[cell];
    if (step == FROM_COPPER) {
        *span = mean_potential(work, triangles, count, slots);
    }
    for (uint32_t i = 0U; i < count; ++i) {
        pass_on(work, &triangles[i], span, step);
    }
}

void cp_join_compare(CpSheetWork *work, const CpSheetProblem *problem, uint32_t layer,
                     const uint32_t *slots)
{
    static const Step steps[4] = {FROM_COPPER, TO_GAP, OVER_GAP, TO_GAP};
    const CpSheetSpan none = {INFINITY, -INFINITY};
    for (uint32_t i = 0U; i < work->tree.count; ++i) {
        work->apart[i] = layer == 0U ? 0.0F : work->apart[i];
        work->cell_span[i] = none;
        for (uint32_t k = 0U; k < (uint32_t)CP_SHEET_BEST_SLOTS; ++k) {
            work->point_span[i * (uint32_t)CP_SHEET_BEST_SLOTS + k] = none;
        }
    }
    for (uint32_t i = 0U; i < 4U * work->tree.count && !problem->board; ++i) {
        const uint32_t cell = i % work->tree.count;
        const Step step = steps[i / work->tree.count];
        const bool copper =
            (bool)(cp_mesh_value(work, problem, cell, layer, CP_SHEET_WORST) > 0.0);
        if (cp_tree_leaf(&work->tree, cell) && copper == (step == FROM_COPPER)
            && cp_mesh_value(work, problem, cell, layer, CP_SHEET_BEST) > 0.0) {
            take_step(work, cell, step, slots);
        }
    }
    for (uint32_t i = 0U; i < work->tree.count; ++i) {
        work->apart[i] = fmaxf(work->apart[i], work->cell_span[i].high - work->cell_span[i].low);
    }
}

/* The highest potential of a terminal in the worst solution. */
static double highest_potential(const CpSheetWork *work, const CpSheetProblem *problem)
{
    double most = 0.0;
    for (uint32_t i = 0U; i < problem->terminal_count; ++i) {
        const uint32_t node = cp_mesh_terminal(work, problem, i, CP_SHEET_WORST);
        most = fmax(most, fabs(cp_mesh_potential(work, CP_SHEET_WORST, node)));
    }
    return most;
}

/* The difference between two joints in the worst solution. */
static double step_between(const CpSheetWork *work, const uint32_t joints[2])
{
    const uint32_t *node = work->joint_node[CP_SHEET_WORST];
    return fabs(cp_mesh_potential(work, CP_SHEET_WORST, node[joints[0]])
                - cp_mesh_potential(work, CP_SHEET_WORST, node[joints[1]]));
}

void cp_join_divide(CpSheetWork *work, const CpSheetProblem *problem, bool bounded,
                    uint32_t max_cells)
{
    CpTree *tree = &work->tree;
    const uint32_t count = tree->count;
    const double least = bounded ? small_step * highest_potential(work, problem) : -1.0;
    uint32_t last[2] = {0U, 0U}; /* The next squares often have the same contacts. */
    bool one = true;
    for (uint32_t i = 0U; i < count && tree->count < max_cells / 2U; ++i) {
        const uint32_t *joints = work->meeting[i];
        if (!cp_tree_leaf(tree, i) || cp_tree_size(tree, i) <= problem->edge_nm) {
            continue;
        }
        if (bounded && (double)work->apart[i] > least) {
            (void)cp_tree_split(tree, i);
            continue;
        }
        if (joints[0] == joints[1] || !(step_between(work, joints) > least)) {
            continue;
        }
        if (joints[0] != last[0] || joints[1] != last[1]) {
            last[0] = joints[0];
            last[1] = joints[1];
            one = is_one(problem, work->owner[last[0]], work->owner[last[1]]);
        }
        if (!one) {
            (void)cp_tree_split(tree, i);
        }
    }
    if (tree->count > count) {
        cp_shape_classify(&work->shapes, &problem->drawing, tree, count, problem->edge_nm);
    }
}
