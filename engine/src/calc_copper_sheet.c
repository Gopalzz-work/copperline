#include "calc_copper_sheet.h"

#include <math.h>
#include "calc_copper_flow.h"
#include "calc_copper_join.h"
#include "calc_copper_mesh.h"
#include "calc_copper_peak.h"
#include "calc_copper_thin.h"

enum {
    START_LEVEL = 5,       /* Larger cells could reach the side of the tree. */
    START_SIZE = 128,      /* A multiple of it can be divided 6 times. */
    WINDOW_PARTS = 64,     /* The window is this many of its largest power of 2. */
    ERROR_BINS = 64,
    CONTACT_PASSES = 2 * CP_TREE_MAX_LEVEL,
    IDLE_ROUNDS = 4,
    EXTRA_ROUNDS = 8,
    /* A round with few squares needs little time. So narrow copper can have more rounds,
     * until this sum of their squares. */
    EXTRA_CELLS = EXTRA_ROUNDS * CP_TREE_MAX_CELLS
};

/* Divide the cells with this part of the error, far from the target and near. */
static const double part_far = 0.9;
static const double part_near = 0.75;
/* A hole can wait if its flow is less than this part of the flow in the hole with
 * the highest density. */
static const double hole_share = 0.02;
/* Rounding of the solution, as a part of the power. */
static const double slack = 1e-6;
/* Largest difference between two ways to find the same range, as a part of the
 * power. The heat of a patch at the edge of the board is not at the same place in
 * both networks. */
static const double patch_agreement = 2e-3;
/* The tree is larger than the copper by this factor. */
static const double spare = 1.25;

typedef struct {
    CpSheetWork *work;
    const CpSheetProblem *problem;
    CpSheetResult *result;
    CpFlowSum sum;
    double left;        /* The range that does not come from the input. */
    double open;        /* The part of it in cells that can be smaller. */
    double highest;     /* The highest range in one of these cells. */
    uint32_t nodes;     /* Of the larger network. */
    uint32_t links;
    uint32_t max_cells; /* Do not divide more cells after this count. */
    bool bounded;       /* The worst solution has a path for each terminal. */
} Run;

static bool pair_valid(const double pair[CP_SHEET_KINDS])
{
    return (bool)(isfinite(pair[CP_SHEET_BEST]) && isfinite(pair[CP_SHEET_WORST])
                  && pair[CP_SHEET_WORST] >= 0.0
                  && pair[CP_SHEET_BEST] >= pair[CP_SHEET_WORST]);
}

static bool layers_valid(const CpSheetProblem *problem)
{
    if (problem->layers == NULL || problem->layer_count == 0U
        || problem->layer_count > (uint32_t)CP_COPPER_MAX_LAYERS) {
        return false;
    }
    for (uint32_t i = 0U; i < problem->layer_count; ++i) {
        const CpSheetLayer *layer = &problem->layers[i];
        if (!pair_valid(layer->copper) || !pair_valid(layer->base) || !pair_valid(layer->down)
            || !pair_valid(layer->surface) || !(layer->gap[CP_SHEET_BEST] >= 0.0)
            || !(layer->gap[CP_SHEET_WORST] >= layer->gap[CP_SHEET_BEST])
            || !isfinite(layer->gap[CP_SHEET_WORST])
            || (problem->board && !(layer->base[CP_SHEET_WORST] > 0.0))) {
            return false;
        }
    }
    return true;
}

/* Copper on a layer without data would be ignored. */
static bool shapes_valid(const CpSheetProblem *problem)
{
    if (problem->drawing.shapes == NULL
        || problem->drawing.shape_count > (uint32_t)CP_COPPER_MAX_SHAPES) {
        return false;
    }
    for (uint32_t i = 0U; i < problem->drawing.shape_count; ++i) {
        const uint8_t layer = problem->drawing.shapes[i].layer;
        if (layer >= problem->layer_count && layer != (uint8_t)CP_COPPER_BOARD_LAYER) {
            return false;
        }
    }
    return true;
}

/* A larger contact could be too large for the products of its coordinates. */
static bool size_valid(const CpSheetProblem *problem, const CpCopperShape *area)
{
    const CpBoardBox box = cp_shape_box(&problem->drawing, area);
    return (bool)((int64_t)box.max.x - box.min.x <= (int64_t)CP_COPPER_MAX_EXTENT_NM
                  && (int64_t)box.max.y - box.min.y <= (int64_t)CP_COPPER_MAX_EXTENT_NM);
}

static bool contact_valid(const CpSheetProblem *problem, const CpSheetContact *contact)
{
    const CpCopperShape *area = &contact->area;
    const bool polygon = (bool)(area->form == CP_COPPER_POLYGON);
    if (contact->top > contact->bottom || contact->bottom >= problem->layer_count
        || (contact->terminal != CP_SHEET_NO_TERMINAL
            && contact->terminal >= problem->terminal_count)
        || !pair_valid(contact->barrel)
        || (contact->terminal == CP_SHEET_NO_TERMINAL && area->form != CP_COPPER_DISC)) {
        return false;
    }
    if (polygon) {
        return (bool)(area->point_count >= 3U && problem->drawing.points != NULL
                      && area->first_point <= problem->drawing.point_count
                      && area->point_count <= problem->drawing.point_count - area->first_point
                      && size_valid(problem, area));
    }
    return (bool)((area->form == CP_COPPER_TRACK || area->form == CP_COPPER_DISC)
                  && area->width > 0 && size_valid(problem, area));
}

static bool contacts_valid(const CpSheetProblem *problem)
{
    uint32_t joints = 0U;
    if (problem->contact_count > (uint32_t)CP_SHEET_MAX_CONTACTS
        || (problem->contact_count > 0U && problem->contacts == NULL)) {
        return false;
    }
    for (uint32_t i = 0U; i < problem->contact_count; ++i) {
        const CpSheetContact *contact = &problem->contacts[i];
        if (!contact_valid(problem, contact)) {
            return false;
        }
        joints += (uint32_t)contact->bottom - contact->top + 1U;
    }
    return (bool)(joints <= (uint32_t)CP_SHEET_MAX_JOINTS);
}

static bool sources_valid(const CpSheetProblem *problem)
{
    if (problem->terminal_count > (uint32_t)CP_SHEET_MAX_TERMINALS
        || (problem->terminal_count > 0U && problem->terminals == NULL)
        || (problem->patch_count > 0U && problem->patches == NULL)) {
        return false;
    }
    for (uint32_t i = 0U; i < problem->terminal_count; ++i) {
        if (!isfinite(problem->terminals[i].flow)) {
            return false;
        }
    }
    for (uint32_t i = 0U; i < problem->patch_count; ++i) {
        const CpSheetPatch *patch = &problem->patches[i];
        if (!isfinite(patch->flow) || patch->size <= 0
            || patch->size > (int32_t)CP_COPPER_MAX_EXTENT_NM
            || patch->layer >= problem->layer_count
            || patch->at.x > INT32_MAX - patch->size || patch->at.y > INT32_MAX - patch->size) {
            return false;
        }
    }
    return true;
}

static bool problem_valid(const CpSheetProblem *problem)
{
    return (bool)(problem->edge_nm >= 0 && problem->edge_nm < (int32_t)CP_COPPER_MAX_EXTENT_NM / 16
                  && problem->window_nm >= (int32_t)CP_SHEET_MIN_WINDOW_NM
                  && problem->window_nm < (int32_t)CP_COPPER_MAX_EXTENT_NM / 2
                  && problem->target > 0.0 && isfinite(problem->target)
                  && layers_valid(problem) && shapes_valid(problem) && contacts_valid(problem)
                  && sources_valid(problem));
}

/* Round the size of the window so that it can be divided many times. */
static int32_t round_window(int32_t window_nm)
{
    int32_t step = 1;
    for (int i = 0; i < 30 && step <= window_nm / ((int32_t)WINDOW_PARTS * 2); ++i) {
        step *= 2;
    }
    return (window_nm + step / 2) / step * step;
}

/* Stay below the largest network: a new cell adds at most 5 nodes and 12 links to
 * a layer. */
static void limit_cells(Run *run)
{
    const uint32_t count = run->work->tree.count;
    const uint32_t nodes = (uint32_t)CP_NET_MAX_NODES - run->nodes; /* None at the start. */
    const uint32_t links = (uint32_t)CP_NET_MAX_LINKS - run->links;
    const uint32_t room = nodes / 5U < links / 12U ? nodes / 5U : links / 12U;
    const uint32_t more = room / run->problem->layer_count;
    uint32_t most = run->problem->max_cells < (uint32_t)CP_TREE_MAX_CELLS - 256U
        ? run->problem->max_cells : (uint32_t)CP_TREE_MAX_CELLS - 256U;
    if (most > count + more) {
        most = count + more;
    }
    /* One division can cause a few others. */
    run->max_cells = most > 128U ? most - 128U : 0U;
}

/* Put the drawing in the middle of a square that is a power of 2 larger than
 * the window. */
static bool frame_drawing(CpSheetWork *work, const CpSheetProblem *problem, int32_t window_nm)
{
    int64_t low[2] = {INT64_MAX, INT64_MAX};
    int64_t high[2] = {INT64_MIN, INT64_MIN};
    for (uint32_t i = 0U; i < problem->drawing.shape_count; ++i) {
        const CpBoardBox box = cp_shape_box(&problem->drawing, &problem->drawing.shapes[i]);
        low[0] = box.min.x < low[0] ? box.min.x : low[0];
        low[1] = box.min.y < low[1] ? box.min.y : low[1];
        high[0] = box.max.x > high[0] ? box.max.x : high[0];
        high[1] = box.max.y > high[1] ? box.max.y : high[1];
    }
    if (problem->drawing.shape_count == 0U || high[0] <= low[0] || high[1] <= low[1]) {
        return false;
    }
    const int64_t wide = high[0] - low[0] + 2 * (int64_t)problem->edge_nm;
    const int64_t tall = high[1] - low[1] + 2 * (int64_t)problem->edge_nm;
    const double needed = spare * (double)(wide > tall ? wide : tall);
    int64_t size = window_nm;
    /* It must be possible to divide the square as often as at the start. */
    for (int i = 0; i < 31 && ((double)size < needed || size % START_SIZE != 0); ++i) {
        size *= 2;
    }
    const int64_t x = (low[0] + high[0] - size) / 2;
    const int64_t y = (low[1] + high[1] - size) / 2;
    if (size > (int64_t)CP_COPPER_MAX_EXTENT_NM || x < INT32_MIN || y < INT32_MIN
        || x + size > INT32_MAX || y + size > INT32_MAX) {
        return false;
    }
    cp_tree_start(&work->tree, (int32_t)x, (int32_t)y, (int32_t)size);
    return true;
}

/* The box around all shapes of the outline of the board. */
static CpBoardBox outline_box(const CpSheetProblem *problem)
{
    CpBoardBox all = {{INT32_MAX, INT32_MAX}, {INT32_MIN, INT32_MIN}};
    for (uint32_t i = 0U; i < problem->drawing.shape_count; ++i) {
        const CpCopperShape *shape = &problem->drawing.shapes[i];
        const CpBoardBox box = cp_shape_box(&problem->drawing, shape);
        if (shape->layer != (uint8_t)CP_COPPER_BOARD_LAYER) {
            continue;
        }
        all.min.x = box.min.x < all.min.x ? box.min.x : all.min.x;
        all.min.y = box.min.y < all.min.y ? box.min.y : all.min.y;
        all.max.x = box.max.x > all.max.x ? box.max.x : all.max.x;
        all.max.y = box.max.y > all.max.y ? box.max.y : all.max.y;
    }
    return all;
}

/* True if a shape of a board is fully beside the box of the outline. */
static bool has_shape_beside(const CpSheetProblem *problem)
{
    if (!problem->board) {
        return false;
    }
    const CpBoardBox board = outline_box(problem);
    for (uint32_t i = 0U; i < problem->drawing.shape_count; ++i) {
        const CpBoardBox box = cp_shape_box(&problem->drawing, &problem->drawing.shapes[i]);
        if (box.min.x >= board.max.x || box.max.x <= board.min.x || box.min.y >= board.max.y
            || box.max.y <= board.min.y) {
            return true;
        }
    }
    return false;
}

static uint64_t used_layers(const CpSheetProblem *problem)
{
    const uint64_t copper = (UINT64_C(1) << problem->layer_count) - 1U;
    return problem->board ? UINT64_C(1) << CP_COPPER_BOARD_LAYER : copper;
}

static void classify_new(Run *run, uint32_t first)
{
    if (first < run->work->tree.count) {
        cp_shape_classify(&run->work->shapes, &run->problem->drawing, &run->work->tree, first,
                          run->problem->edge_nm);
    }
}

/* Divide the leaves of a level that touch copper. */
static void split_level(Run *run, uint8_t level)
{
    CpTree *tree = &run->work->tree;
    const uint64_t used = used_layers(run->problem);
    const uint32_t count = tree->count;
    for (uint32_t i = 0U; i < count; ++i) {
        if (cp_tree_leaf(tree, i) && tree->cells[i].level == level
            && (tree->cells[i].touch & used) != 0U) {
            (void)cp_tree_split(tree, i);
        }
    }
    classify_new(run, count);
}

static void start_cells(Run *run)
{
    CpTree *tree = &run->work->tree;
    cp_shape_classify(&run->work->shapes, &run->problem->drawing, tree, 0U,
                      run->problem->edge_nm);
    for (uint8_t level = 0U; level < (uint8_t)START_LEVEL; ++level) {
        split_level(run, level);
    }
}

/* What a contact covers in one layer. */
typedef struct {
    bool touched;
    bool inside;
} Cover;

static Cover find_cover(const Run *run, const CpSheetContact *contact, uint32_t layer)
{
    CpShapeWalk walk;
    Cover cover = {false, false};
    const CpTree *tree = &run->work->tree;
    const CpCopperDrawing *drawing = &run->problem->drawing;
    cp_shape_walk_box(&walk, cp_shape_box(drawing, &contact->area), 0);
    uint32_t cell = cp_shape_walk_next(&walk, tree);
    for (uint32_t k = 0U; k < (uint32_t)CP_TREE_MAX_CELLS && cell != CP_TREE_NONE; ++k) {
        if (cp_mesh_value(run->work, run->problem, cell, layer, CP_SHEET_BEST) > 0.0) {
            const CpShapeFit fit = cp_shape_fit(drawing, &contact->area, tree, cell, 0);
            cover.touched = (bool)(cover.touched || fit != CP_SHAPE_OUTSIDE);
            cover.inside = (bool)(cover.inside
                || (fit == CP_SHAPE_INSIDE
                    && cp_mesh_value(run->work, run->problem, cell, layer, CP_SHEET_WORST) > 0.0));
        }
        cell = cp_shape_walk_next(&walk, tree);
    }
    return cover;
}

/* Divide the cells that a contact touches. False if there is no such cell that
 * can be smaller. */
static bool split_under(Run *run, const CpSheetContact *contact, uint32_t layer)
{
    CpTree *tree = &run->work->tree;
    const CpCopperDrawing *drawing = &run->problem->drawing;
    const CpBoardBox box = cp_shape_box(drawing, &contact->area);
    const uint32_t count = tree->count;
    bool split = false;
    for (uint32_t cell = 0U; cell < count; ++cell) {
        const int64_t size = cp_tree_size(tree, cell);
        const CpTreeCell *at = &tree->cells[cell];
        if (!cp_tree_leaf(tree, cell) || at->x >= box.max.x || at->y >= box.max.y
            || at->x + size <= box.min.x || at->y + size <= box.min.y
            || size <= run->problem->edge_nm
            || !(cp_mesh_value(run->work, run->problem, cell, layer, CP_SHEET_BEST) > 0.0)
            || cp_shape_fit(drawing, &contact->area, tree, cell, 0) == CP_SHAPE_OUTSIDE) {
            continue;
        }
        split = (bool)(cp_tree_split(tree, cell) || split);
    }
    classify_new(run, count);
    return split;
}

/* Make the cells under a contact so small that one is fully inside it. */
static void settle_layer(Run *run, const CpSheetContact *contact, uint32_t layer)
{
    for (int i = 0; i < CONTACT_PASSES && run->work->tree.count < run->max_cells / 2U; ++i) {
        const Cover cover = find_cover(run, contact, layer);
        if (!cover.touched || cover.inside || !split_under(run, contact, layer)) {
            return;
        }
    }
}

static void settle_contact(Run *run, const CpSheetContact *contact)
{
    for (uint32_t layer = contact->top; layer <= contact->bottom; ++layer) {
        settle_layer(run, contact, layer);
    }
}

static void settle_terminals(Run *run)
{
    for (uint32_t i = 0U; i < run->problem->contact_count; ++i) {
        if (run->problem->contacts[i].terminal != CP_SHEET_NO_TERMINAL) {
            settle_contact(run, &run->problem->contacts[i]);
        }
    }
}

/* The first terminal without a path to the ground. */
static uint32_t find_open(const CpSheetWork *work, const CpSheetProblem *problem,
                          CpSheetKind kind)
{
    for (uint32_t i = 0U; i < problem->terminal_count; ++i) {
        const uint32_t node = cp_mesh_terminal(work, problem, i, kind);
        if (node != CP_NET_GROUND
            && (node >= work->node_count || !cp_net_connected(&work->net, node))) {
            return i;
        }
    }
    return CP_SHEET_NO_TERMINAL;
}

static double net_power(const CpSheetWork *work, const double *potential)
{
    double power = 0.0;
    for (uint32_t i = 0U; i < work->node_count; ++i) {
        power += work->current[i] * potential[i];
    }
    return power;
}

/* Make and solve one of the two networks. */
static CpSheetStatus solve_kind(Run *run, CpSheetKind kind)
{
    CpSheetWork *work = run->work;
    const CpSheetStatus status = cp_mesh_build(work, run->problem, kind);
    if (status != CP_SHEET_SOLVED) {
        return status;
    }
    const uint32_t open = find_open(work, run->problem, kind);
    if (open != CP_SHEET_NO_TERMINAL) {
        run->result->terminal = open;
        return kind == CP_SHEET_BEST ? CP_SHEET_OPEN : CP_SHEET_UNBOUNDED;
    }
    if (!cp_net_solve(&work->net, work->current, work->solution[kind])) {
        return CP_SHEET_NOT_CONVERGED;
    }
    run->result->power[kind] = net_power(work, work->solution[kind]);
    run->nodes = work->node_count > run->nodes ? work->node_count : run->nodes;
    run->links = work->net.used_links > run->links ? work->net.used_links : run->links;
    if (work->lost) {
        return kind == CP_SHEET_BEST ? CP_SHEET_INVALID : CP_SHEET_UNBOUNDED;
    }
    return CP_SHEET_SOLVED;
}

/* True if each terminal can have a path when smaller cells fill the copper. smallest
 * also permits a path over cells that cannot be smaller. */
static bool can_connect(Run *run, bool smallest)
{
    CpSheetWork *work = run->work;
    work->hopeful = true;
    work->smallest = smallest;
    const CpSheetStatus status = cp_mesh_build(work, run->problem, CP_SHEET_WORST);
    work->hopeful = false;
    work->smallest = false;
    if (status != CP_SHEET_SOLVED || work->lost) {
        return (bool)(status != CP_SHEET_SOLVED);
    }
    const uint32_t open = find_open(work, run->problem, CP_SHEET_WORST);
    if (open != CP_SHEET_NO_TERMINAL) {
        run->result->terminal = open;
    }
    return (bool)(open == CP_SHEET_NO_TERMINAL);
}

/* Without the worst solution, only the cells that it does not have can help. */
static void clear_worst(Run *run)
{
    for (uint32_t i = 0U; i < (uint32_t)CP_NET_MAX_NODES; ++i) {
        run->work->solution[CP_SHEET_WORST][i] = 0.0;
    }
}

bool cp_sheet_in_order(double best, double worst) // NOLINT(bugprone-easily-swappable-parameters)
{
    return (bool)(best >= 0.0 && worst >= best * (1.0 - slack));
}

/* True if the two powers can be the limits of the real one. The difference between
 * them must be the same from the full networks and from each triangle. */
static bool limits_agree(const Run *run)
{
    const double *power = run->result->power;
    const double allowed = run->problem->patch_count > 0U ? patch_agreement : slack;
    return (bool)(cp_sheet_in_order(power[CP_SHEET_BEST], power[CP_SHEET_WORST])
                  && fabs(run->left - run->sum.error) <= allowed * power[CP_SHEET_WORST]);
}

static CpSheetStatus solve_round(Run *run)
{
    CpSheetWork *work = run->work;
    CpSheetResult *result = run->result;
    if (!run->problem->board) {
        cp_thin_examine(work, run->problem);
    }
    cp_tree_connect(&work->tree);
    run->nodes = 0U;
    run->links = 0U;
    result->terminal = CP_SHEET_NO_TERMINAL;
    CpSheetStatus status = solve_kind(run, CP_SHEET_BEST);
    if (status != CP_SHEET_SOLVED) {
        return status;
    }
    status = solve_kind(run, CP_SHEET_WORST);
    run->bounded = (bool)(status == CP_SHEET_SOLVED);
    if (status != CP_SHEET_SOLVED && status != CP_SHEET_UNBOUNDED) {
        return status;
    }
    if (!run->bounded) {
        clear_worst(run);
        result->power[CP_SHEET_WORST] = result->power[CP_SHEET_BEST];
    }
    cp_flow_evaluate(work, run->problem,
                     0.5 * (result->power[CP_SHEET_BEST] + result->power[CP_SHEET_WORST]),
                     result, &run->sum);
    result->power[CP_SHEET_WORST] += run->sum.extra;
    run->left = result->power[CP_SHEET_WORST] - result->power[CP_SHEET_BEST] - run->sum.fixed;
    if (run->bounded && !limits_agree(run)) {
        return CP_SHEET_NOT_CONVERGED;
    }
    return CP_SHEET_SOLVED;
}

/* Remove the error of cells that must not or cannot be smaller. */
static void limit_errors(Run *run)
{
    CpSheetWork *work = run->work;
    const uint64_t used = used_layers(run->problem)
        | (run->problem->board ? (UINT64_C(1) << run->problem->layer_count) - 1U : 0U);
    run->open = 0.0;
    run->highest = 0.0;
    for (uint32_t i = 0U; i < work->tree.count; ++i) {
        const CpTreeCell *cell = &work->tree.cells[i];
        const bool cut = (bool)(((cell->touch ^ cell->inside) & used) != 0U);
        const bool sharp = (bool)(cp_tree_size(&work->tree, i) > run->problem->edge_nm);
        if (!cp_tree_leaf(&work->tree, i) || cell->level >= work->tree.max_level
            || (cut && !sharp) || (!run->bounded && !cut)) {
            work->error[i] = 0.0;
        }
        run->open += work->error[i];
        run->highest = fmax(run->highest, work->error[i]);
    }
}

/* The error from which on cells are divided: the highest ones together have the
 * given part of the full error. Only the first cells have an error. */
static double find_threshold(const Run *run, double part, uint32_t count) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpSheetWork *work = run->work;
    double bins[ERROR_BINS] = {0.0};
    double sum = 0.0;
    for (uint32_t i = 0U; i < count; ++i) {
        int bin = 0;
        if (work->error[i] > 0.0) {
            bin = (int)fmin(2.0 * log2(run->highest / work->error[i]), (double)ERROR_BINS - 1.0);
            bins[bin] += work->error[i];
        }
    }
    for (int i = 0; i < ERROR_BINS; ++i) {
        sum += bins[i];
        if (sum >= part * run->open) {
            return run->highest * exp2(-0.5 * ((double)i + 1.0));
        }
    }
    return 0.0;
}

/* Divide the cells with the most error. solved is the number of cells that have a
 * solution. */
static void refine(Run *run, bool rough, uint32_t solved, uint32_t most) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpSheetWork *work = run->work;
    const uint32_t count = work->tree.count;
    const double threshold = find_threshold(run, rough ? part_far : part_near, solved);
    for (uint32_t i = 0U; i < solved && run->highest > 0.0; ++i) {
        if (work->error[i] >= threshold && work->error[i] > 0.0
            && cp_tree_leaf(&work->tree, i) && work->tree.count < most) {
            (void)cp_tree_split(&work->tree, i);
        }
    }
    classify_new(run, count);
}

/* True for a leaf that is only partly copper and can be smaller. */
static bool is_cut(const Run *run, uint32_t cell)
{
    const CpTreeCell *at = &run->work->tree.cells[cell];
    return (bool)(cp_tree_leaf(&run->work->tree, cell)
                  && (at->touch & ~at->inside & used_layers(run->problem)) != 0U
                  && at->level < run->work->tree.max_level
                  && cp_tree_size(&run->work->tree, cell) > run->problem->edge_nm);
}

/* Large cells can close a gap in the copper. The best solution then has no flow, and
 * no error, on the longer way that the worst one needs. So divide the largest cells
 * at the edges of the copper too, in a part of the room. */
static void split_edges(Run *run)
{
    CpTree *tree = &run->work->tree;
    const uint32_t count = tree->count;
    uint8_t level = UINT8_MAX;
    for (uint32_t i = 0U; i < count; ++i) {
        level = tree->cells[i].level < level && is_cut(run, i) ? tree->cells[i].level : level;
    }
    for (uint32_t i = 0U; i < count && tree->count < run->max_cells / 8U; ++i) {
        if (tree->cells[i].level == level && is_cut(run, i)) {
            (void)cp_tree_split(tree, i);
        }
    }
    classify_new(run, count);
}

/* Prepare the next round. */
static void divide_cells(Run *run, bool rough)
{
    const uint32_t solved = run->work->tree.count;
    /* The search for the highest density needs a part of the room. */
    uint32_t most = run->problem->board ? run->max_cells : run->max_cells - run->max_cells / 8U;
    cp_join_divide(run->work, run->problem, run->bounded, !run->bounded, run->max_cells / 2U);
    if (!run->bounded) {
        split_edges(run);
    } else if (!run->problem->board
               && cp_thin_divide(run->work, run->problem, solved, false, most)) {
        most = run->max_cells / 2U; /* Keep room for the next squares of this copper. */
    }
    refine(run, rough, solved, most);
}

/* Prepare a round only for the highest density. Heat has none. True if there is copper
 * that is narrower than its squares. */
static bool divide_places(Run *run)
{
    const uint32_t solved = run->work->tree.count;
    if (run->problem->board) {
        return false;
    }
    cp_join_divide(run->work, run->problem, true, true, run->max_cells);
    const bool thin = cp_thin_divide(run->work, run->problem, solved, true, run->max_cells);
    cp_peak_divide(run->work, run->problem, run->max_cells);
    return thin;
}

/* A hole that carries flow needs a cell that is fully inside it. */
static void settle_holes(Run *run)
{
    for (uint32_t i = 0U; i < run->problem->contact_count; ++i) {
        const CpSheetContact *contact = &run->problem->contacts[i];
        double most = 0.0;
        for (uint32_t layer = contact->top; layer < contact->bottom; ++layer) {
            const uint32_t joint = run->work->joint[i] + layer - contact->top;
            const uint32_t *node = &run->work->joint_node[CP_SHEET_BEST][joint];
            const double step = cp_mesh_potential(run->work, CP_SHEET_BEST, node[0])
                - cp_mesh_potential(run->work, CP_SHEET_BEST, node[1]);
            const double gap = run->problem->layers[layer].gap[CP_SHEET_BEST];
            most = gap > 0.0 ? fmax(most, fabs(step) * contact->barrel[CP_SHEET_BEST] / gap) : most;
        }
        if (most > hole_share * run->result->barrel.value
            && contact->terminal == CP_SHEET_NO_TERMINAL
            && run->work->tree.count < run->max_cells) {
            settle_contact(run, contact);
        }
    }
}

static CpSheetStatus solve_rounds(Run *run)
{
    CpSheetStatus status = CP_SHEET_SOLVED;
    double lowest = INFINITY;
    uint32_t idle = 0U;
    uint32_t extra = 0U; /* For the rounds that are only for the highest density. */
    for (uint32_t i = 0U; i < (uint32_t)CP_SHEET_MAX_ROUNDS; ++i) {
        run->result->rounds = i + 1U;
        status = solve_round(run);
        if (status != CP_SHEET_SOLVED) {
            return status;
        }
        if (!run->bounded && !can_connect(run, false)) {
            /* The cells that seem to join two pieces of copper meet only at a corner. */
            return can_connect(run, true) || run->work->lost ? CP_SHEET_UNBOUNDED : CP_SHEET_OPEN;
        }
        const double power = fabs(run->result->power[CP_SHEET_WORST]);
        limit_cells(run);
        limit_errors(run);
        const double part = run->bounded && power > 0.0 ? run->open / power : INFINITY;
        idle = part < 0.97 * lowest || !run->bounded ? 0U : idle + 1U;
        lowest = part < lowest ? part : lowest;
        if (run->bounded && !(power > 0.0)) {
            break;
        }
        const bool enough = (bool)(part <= run->problem->target || idle >= (uint32_t)IDLE_ROUNDS);
        const uint32_t before = run->work->tree.count;
        /* The solutions must belong to the last cells. A few more cells do not
         * help. */
        if (i + 1U == (uint32_t)CP_SHEET_MAX_ROUNDS || run->max_cells < before + before / 16U
            || extra >= (uint32_t)EXTRA_CELLS) {
            break;
        }
        if (!enough) {
            divide_cells(run, (bool)(part > 4.0 * run->problem->target));
        }
        if (enough || (run->bounded && run->work->tree.count == before)) {
            extra += divide_places(run) ? before : (uint32_t)CP_TREE_MAX_CELLS;
        }
        settle_holes(run);
        if (run->work->tree.count == before) {
            break;
        }
    }
    return run->bounded ? CP_SHEET_SOLVED : CP_SHEET_UNBOUNDED;
}

/* The only terminal with a flow, or CP_SHEET_NO_TERMINAL. */
static uint32_t only_source(const CpSheetProblem *problem)
{
    uint32_t only = CP_SHEET_NO_TERMINAL;
    uint32_t sources = 0U;
    if (problem->patch_count > 0U) {
        return CP_SHEET_NO_TERMINAL;
    }
    for (uint32_t i = 0U; i < problem->terminal_count; ++i) {
        if (problem->terminals[i].flow != 0.0 && !problem->terminals[i].ground) {
            only = i;
            sources++;
        }
    }
    return sources == 1U ? only : CP_SHEET_NO_TERMINAL;
}

/* The power of the only source is its flow times its potential. */
static void only_range(CpSheetResult *result, uint32_t only, double flow) // NOLINT(bugprone-easily-swappable-parameters)
{
    const double least = result->power[CP_SHEET_BEST] * (1.0 - slack) / flow;
    const double most = result->power[CP_SHEET_WORST] * (1.0 + slack) / flow;
    result->low[only] = fmin(least, most);
    result->high[only] = fmax(least, most);
}

/* The potential of a terminal for a flow of 1 into it, in the present network. */
static bool unit_power(Run *run, uint32_t terminal, CpSheetKind kind, double *power)
{
    CpSheetWork *work = run->work;
    const uint32_t node = cp_mesh_terminal(work, run->problem, terminal, kind);
    *power = 0.0;
    if (node == CP_NET_GROUND) {
        return true;
    }
    for (uint32_t i = 0U; i < work->node_count; ++i) {
        work->current[i] = 0.0;
    }
    work->current[node] = 1.0;
    if (!cp_net_solve(&work->net, work->current, work->unit)) {
        return false;
    }
    *power = work->unit[node];
    return true;
}

/* The full power and the potential V of each terminal t are products of two
 * solutions, for the real flows and for a flow of 1 into t. The error of such a
 * product is not more than the root of the ranges of both powers:
 *
 *     |V - (V_best + V_worst) / 2| <= sqrt(range(all) * range(t)) / 2
 *
 * For the only source, V follows from the full power. */
static CpSheetStatus find_ranges(Run *run)
{
    CpSheetWork *work = run->work;
    CpSheetResult *result = run->result;
    const CpSheetProblem *problem = run->problem;
    const uint32_t only = only_source(problem);
    double high[CP_SHEET_MAX_TERMINALS];
    double most = 0.0; /* The highest potential. The rounding of each one depends on it. */
    for (uint32_t i = 0U; i < problem->terminal_count; ++i) {
        const uint32_t node = cp_mesh_terminal(work, problem, i, CP_SHEET_WORST);
        result->high[i] = cp_mesh_potential(work, CP_SHEET_WORST, node);
        most = fmax(most, fabs(result->high[i]));
        if (i == only || node == CP_NET_GROUND) {
            high[i] = 0.0;
            continue;
        }
        if (!unit_power(run, i, CP_SHEET_WORST, &high[i])) {
            return CP_SHEET_NOT_CONVERGED;
        }
        result->high[i] += cp_flow_extra(work, problem, work->solution[CP_SHEET_WORST], true,
                                         work->unit);
        high[i] += cp_flow_extra(work, problem, work->unit, false, work->unit);
    }
    const CpSheetStatus status = cp_mesh_build(work, problem, CP_SHEET_BEST);
    if (status != CP_SHEET_SOLVED) {
        return status;
    }
    const double range = fmax(result->power[CP_SHEET_WORST] - result->power[CP_SHEET_BEST], 0.0);
    for (uint32_t i = 0U; i < problem->terminal_count; ++i) {
        const uint32_t node = cp_mesh_terminal(work, problem, i, CP_SHEET_BEST);
        const double best = cp_mesh_potential(work, CP_SHEET_BEST, node);
        const double middle = 0.5 * (best + result->high[i]);
        double low = 0.0;
        if (i == only) {
            continue;
        }
        if (!unit_power(run, i, CP_SHEET_BEST, &low) || !cp_sheet_in_order(low, high[i])) {
            return CP_SHEET_NOT_CONVERGED;
        }
        const double half = 0.5 * sqrt(range * fmax(high[i] - low, 0.0)) + slack * most;
        result->low[i] = middle - half;
        result->high[i] = middle + half;
    }
    if (only != CP_SHEET_NO_TERMINAL) {
        only_range(result, only, problem->terminals[only].flow);
    }
    return CP_SHEET_SOLVED;
}

void cp_sheet_solve(CpSheetWork *work, const CpSheetProblem *problem, CpSheetResult *result)
{
    static const CpSheetResult empty = {0};
    if (result == NULL) {
        return;
    }
    *result = empty;
    result->status = CP_SHEET_INVALID;
    result->terminal = CP_SHEET_NO_TERMINAL;
    if (work == NULL || problem == NULL || !problem_valid(problem)
        || !cp_shape_prepare(&work->shapes, &problem->drawing)) {
        return;
    }
    result->window_nm = round_window(problem->window_nm);
    if (!frame_drawing(work, problem, result->window_nm)) {
        return;
    }
    if (has_shape_beside(problem)) {
        result->status = CP_SHEET_BESIDE;
        return;
    }
    if (!problem->board && !cp_thin_prepare(work, problem)) {
        result->status = CP_SHEET_TOO_MANY_EDGES;
        return;
    }
    work->hopeful = false;
    work->smallest = false;
    work->window_nm = result->window_nm;
    for (uint32_t i = 0U; i < (uint32_t)CP_COPPER_MAX_LAYERS; ++i) {
        const CpSheetSpots none = {{{0, 0}}, 0U, 0.0, 0.0, {0, 0}, false, {0, 0}, false};
        work->spots[i] = none;
    }
    Run run = {work, problem, result, {0.0, 0.0, 0.0}, 0.0, 0.0, 0.0, 0U, 0U, 0U, false};
    limit_cells(&run);
    start_cells(&run);
    const uint32_t bare = cp_join_find_bare(work, problem);
    if (bare < problem->contact_count) {
        result->terminal = problem->contacts[bare].terminal;
        result->status =
            result->terminal == CP_SHEET_NO_TERMINAL ? CP_SHEET_BESIDE : CP_SHEET_OPEN;
        return;
    }
    settle_terminals(&run);
    result->status = solve_rounds(&run);
    if (result->status == CP_SHEET_SOLVED) {
        result->status = find_ranges(&run);
        result->power[CP_SHEET_BEST] *= 1.0 - slack;
        result->power[CP_SHEET_WORST] *= 1.0 + slack;
    }
    result->cells = work->tree.count;
}
