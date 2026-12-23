#include "calc_copper_flow.h"

#include <math.h>
#include "calc_copper_mesh.h"

/* The flow in one triangle. An outflow is over a short side: to corner 1, then to
 * corner 2. */
typedef struct {
    double best[2];
    double worst[2];
    double surface; /* Worst flow to the ground. */
    double down;    /* Worst flow to the next layer. */
    double gain;    /* Worst flow into the triangle that leaves over its sides. */
} Flow;

/* The two layers of slots that the evaluation uses first. */
enum {
    HERE = 0,
    BELOW = 1,
    ABOVE = 2
};

typedef struct {
    CpSheetWork *work;
    const CpSheetProblem *problem;
    CpSheetResult *result;
    CpFlowSum *sum;
    uint32_t layer;
    uint32_t cell;
    double value[CP_SHEET_KINDS]; /* Sheet conductance of the cell. */
    double power[CP_SHEET_KINDS]; /* In the cell. */
    double least;                 /* Power of the smallest loss patch. */
    CpSheetPatch carry;           /* Power that waits for a patch. */
    double crowd;                 /* The highest flow for each part of a barrel. */
    uint32_t next[CP_SHEET_KINDS]; /* The first node of the next layer. */
} Scan;

static const double m_per_nm = 1e-9;
/* A window with less copper than this part has only a corner of the copper, if
 * the copper continues outside of it. It is taken as if it had this part. */
static const double least_copper = 0.125;

static double potential_at(const double *solution, uint32_t node)
{
    return node < (uint32_t)CP_NET_MAX_NODES ? solution[node] : 0.0;
}

/* The outflow of the worst solution over a short side. */
static double outflow(const CpMeshTriangle *triangle, size_t side, const uint32_t *slots,
                      const double *solution, double value)
{
    const uint32_t across = slots[triangle->across[side]];
    if (across == CP_MESH_NO_NODE) {
        return 0.0;
    }
    return (triangle->shared[side] ? value : 2.0 * value)
        * (potential_at(solution, slots[triangle->node]) - potential_at(solution, across));
}

/* The worst flow from a triangle to the ground and to the next layer. Return the
 * sum of these and of the flow to the layer above. */
static double leave(const Scan *scan, uint32_t slot, const double *solution, double area,
                    Flow *flow)
{
    const CpSheetWork *work = scan->work;
    const CpSheetLayer *layers = scan->problem->layers;
    const double here = potential_at(solution, work->worst[HERE][slot]);
    double up = 0.0;
    flow->surface = area * layers[scan->layer].surface[CP_SHEET_WORST] * here;
    if (scan->layer > 0U) {
        up = area * layers[scan->layer - 1U].down[CP_SHEET_WORST]
            * (here - potential_at(solution, work->worst[ABOVE][slot]));
    }
    if (scan->layer + 1U < scan->problem->layer_count) {
        flow->down = area * layers[scan->layer].down[CP_SHEET_WORST]
            * (here - potential_at(solution, work->worst[BELOW][slot]));
    }
    return flow->surface + flow->down + up;
}

static double triangle_area(const Scan *scan, const CpMeshTriangle *triangle)
{
    const double size = (double)cp_tree_size(&scan->work->tree, scan->cell) * m_per_nm;
    return cp_mesh_part(triangle) * size * size;
}

static void find_worst(const Scan *scan, const CpMeshTriangle *triangle,
                       const double *solution, bool patches, Flow *flow)
{
    const CpSheetWork *work = scan->work;
    const double value = scan->value[CP_SHEET_WORST];
    flow->worst[0] = 0.0;
    flow->worst[1] = 0.0;
    flow->surface = 0.0;
    flow->down = 0.0;
    flow->gain = 0.0;
    if (!(value > 0.0)) {
        return;
    }
    flow->worst[0] = outflow(triangle, 0U, work->worst[HERE], solution, value);
    flow->worst[1] = outflow(triangle, 1U, work->worst[HERE], solution, value);
    if (scan->problem->board) {
        const double heat = patches ? cp_mesh_part(triangle) * work->heat[scan->cell] : 0.0;
        flow->gain = heat - leave(scan, triangle->node, solution,
                                  triangle_area(scan, triangle), flow);
    }
}

static void find_best(const Scan *scan, const CpMeshTriangle *triangle, Flow *flow)
{
    const double *solution = scan->work->solution[CP_SHEET_BEST];
    const uint32_t *slots = scan->work->best[HERE];
    const double middle = potential_at(solution, slots[triangle->corner[0]]);
    const double first = potential_at(solution, slots[triangle->corner[1]]);
    const double second = potential_at(solution, slots[triangle->corner[2]]);
    flow->best[0] = scan->value[CP_SHEET_BEST] * (second - middle);
    flow->best[1] = scan->value[CP_SHEET_BEST] * (first - middle);
}

/* Compare the two flows in a triangle. The energy of both together is never
 * less than zero, and it is the range of the power:
 * (worst - best)^2 / best value + worst^2 (1 / worst value - 1 / best value). */
static void add_energy(Scan *scan, const Flow *flow)
{
    const double best = scan->value[CP_SHEET_BEST];
    const double worst = scan->value[CP_SHEET_WORST];
    const double third = flow->gain / 3.0;
    const double mean[2] = {flow->worst[0] - third, flow->worst[1] - third};
    const double spread = flow->gain * flow->gain / 18.0;
    const double low = (flow->best[0] * flow->best[0] + flow->best[1] * flow->best[1])
        / (2.0 * best);
    scan->power[CP_SHEET_BEST] += low;
    if (!(worst > 0.0)) {
        scan->work->error[scan->cell] += low;
        scan->sum->error += low;
        return;
    }
    const double part = 0.5 * (mean[0] * mean[0] + mean[1] * mean[1]) + spread;
    const double step[2] = {mean[0] - flow->best[0], mean[1] - flow->best[1]};
    const double input = part * (1.0 / worst - 1.0 / best);
    const CpTreeCell *cell = &scan->work->tree.cells[scan->cell];
    const uint64_t bit = UINT64_C(1) << scan->layer;
    const bool cut = (bool)(((cell->touch ^ cell->inside) & bit) != 0U);
    const double error = (step[0] * step[0] + step[1] * step[1]) / (2.0 * best)
        + spread / best + (cut ? input : 0.0);
    scan->power[CP_SHEET_WORST] += part / worst;
    scan->work->error[scan->cell] += error;
    scan->sum->error += error;
    scan->sum->fixed += cut ? 0.0 : input;
    scan->sum->extra += part / worst
        - (flow->worst[0] * flow->worst[0] + flow->worst[1] * flow->worst[1]) / (2.0 * worst);
}

/* Compare the two flows from a triangle to another layer or to the ground. step
 * is the difference of the best potentials at its corners. */
static void add_leaving(Scan *scan, double flow, const double value[CP_SHEET_KINDS], // NOLINT(bugprone-easily-swappable-parameters)
                        double area, const double step[3])
{
    const double best = value[CP_SHEET_BEST] * area;
    const double mean = (step[0] + step[1] + step[2]) / 3.0;
    const double squares = (step[0] * step[0] + step[1] * step[1] + step[2] * step[2]) / 3.0;
    if (!(best > 0.0)) {
        return;
    }
    const double other = flow - best * mean;
    const double error = other * other / best + best * fmax(squares - mean * mean, 0.0);
    if (flow != 0.0) {
        scan->sum->fixed += flow * flow * (1.0 / (value[CP_SHEET_WORST] * area) - 1.0 / best);
    }
    scan->work->error[scan->cell] += error;
    scan->sum->error += error;
}

static void compare_leaving(Scan *scan, const CpMeshTriangle *triangle, const Flow *flow)
{
    const CpSheetWork *work = scan->work;
    const double *solution = work->solution[CP_SHEET_BEST];
    const CpSheetLayer *layer = &scan->problem->layers[scan->layer];
    const double area = triangle_area(scan, triangle);
    double here[3];
    double step[3];
    for (size_t i = 0U; i < 3U; ++i) {
        here[i] = potential_at(solution, work->best[HERE][triangle->corner[i]]);
        step[i] = here[i] - potential_at(solution, work->best[BELOW][triangle->corner[i]]);
    }
    add_leaving(scan, flow->surface, layer->surface, area, here);
    if (scan->layer + 1U < scan->problem->layer_count) {
        add_leaving(scan, flow->down, layer->down, area, step);
    }
}

/* The cell with half the size of the window, or the leaf itself if it is larger. */
static uint32_t tile_of(const CpSheetWork *work, int32_t window_nm, uint32_t cell)
{
    for (int i = 0; i < CP_TREE_MAX_LEVEL && cp_tree_size(&work->tree, cell) < window_nm / 2;
         ++i) {
        cell = work->tree.cells[cell].parent;
    }
    return cell;
}

static void add_tile(const Scan *scan, const CpMeshTriangle *triangle, const Flow *flow)
{
    CpSheetTile *tile = &scan->work->tiles[tile_of(scan->work, scan->result->window_nm,
                                                   scan->cell)];
    const double area = triangle_area(scan, triangle);
    const double side = sqrt(2.0 * area);
    tile->sum[CP_SHEET_BEST] += hypot(flow->best[0], flow->best[1]) / side * area;
    tile->area[CP_SHEET_BEST] += area;
    if (scan->value[CP_SHEET_WORST] > 0.0) {
        tile->sum[CP_SHEET_WORST] += hypot(flow->worst[0], flow->worst[1]) / side * area;
        tile->area[CP_SHEET_WORST] += area;
    }
}

static CpBoardPoint middle_of(const CpTree *tree, uint32_t cell)
{
    const int32_t half = cp_tree_size(tree, cell) / 2;
    const CpBoardPoint middle = {tree->cells[cell].x + half, tree->cells[cell].y + half};
    return middle;
}

/* Keep the highest pair, by its mean. */
static bool raise_peak(CpSheetPeak *peak, double a, double b)
{
    if (peak->found && a + b <= peak->low + peak->high) {
        return false;
    }
    peak->low = fmin(a, b);
    peak->high = fmax(a, b);
    peak->found = true;
    return true;
}

/* Add the flow in one quarter of a window. */
static void add_quarter(const Scan *scan, int64_t x, int64_t y, CpSheetTile *window)
{
    const CpSheetWork *work = scan->work;
    const uint32_t leaf = cp_tree_find(&work->tree, x, y);
    if (leaf == CP_TREE_NONE) {
        return;
    }
    const uint32_t cell = tile_of(work, scan->result->window_nm, leaf);
    const double ratio = 0.5 * (double)scan->result->window_nm
        / (double)cp_tree_size(&work->tree, cell);
    for (size_t k = 0U; k < (size_t)CP_SHEET_KINDS; ++k) {
        window->sum[k] += work->tiles[cell].sum[k] * ratio * ratio;
        window->area[k] += work->tiles[cell].area[k] * ratio * ratio;
    }
}

/* The flow and the copper in a window. x and y are its middle. */
static CpSheetTile make_window(const Scan *scan, int64_t x, int64_t y)
{
    const int32_t quarter = scan->result->window_nm / 4;
    CpSheetTile window = {{0.0, 0.0}, {0.0, 0.0}};
    add_quarter(scan, x - quarter, y - quarter, &window);
    add_quarter(scan, x + quarter, y - quarter, &window);
    add_quarter(scan, x - quarter, y + quarter, &window);
    add_quarter(scan, x + quarter, y + quarter, &window);
    return window;
}

/* True if no window beside this one has much more copper: then the copper is
 * narrower than the window, and the window is not only at its corner. */
static bool is_narrow(const Scan *scan, int64_t x, int64_t y, double area) // NOLINT(bugprone-easily-swappable-parameters)
{
    const int64_t half = scan->result->window_nm / 2;
    double most = 0.0;
    for (int64_t i = 0; i < 9; ++i) {
        const CpSheetTile beside = make_window(scan, x + (i % 3 - 1) * half,
                                               y + (i / 3 - 1) * half);
        most = fmax(most, beside.area[CP_SHEET_BEST]);
    }
    return (bool)(2.0 * area >= most);
}

/* Compare the mean flow in a window with the highest one. */
static void check_window(const Scan *scan, int64_t x, int64_t y)
{
    CpSheetPeak *peak = &scan->result->density[scan->layer];
    const double side = (double)scan->result->window_nm * m_per_nm;
    const CpSheetTile window = make_window(scan, x, y);
    const double area = window.area[CP_SHEET_BEST];
    const double other = window.area[CP_SHEET_WORST];
    double least = least_copper * side * side;
    if (area < least && is_narrow(scan, x, y, area)) {
        least = 0.0;
    }
    if (!(area > 0.0)) {
        return;
    }
    const double best = window.sum[CP_SHEET_BEST] / fmax(area, least);
    const double worst = other > 0.0 ? window.sum[CP_SHEET_WORST] / fmax(other, least) : best;
    if (raise_peak(peak, best, worst)) {
        peak->at.x = (int32_t)x;
        peak->at.y = (int32_t)y;
        peak->layer = scan->layer;
    }
}

/* Move the window over the copper in steps of half its size. */
static void find_density(const Scan *scan)
{
    const CpSheetWork *work = scan->work;
    for (uint32_t i = 0U; i < work->tree.count; ++i) {
        const int64_t size = cp_tree_size(&work->tree, i);
        const int64_t x = work->tree.cells[i].x;
        const int64_t y = work->tree.cells[i].y;
        if (!(work->tiles[i].area[CP_SHEET_BEST] > 0.0)) {
            continue;
        }
        check_window(scan, x, y);
        check_window(scan, x + size, y);
        check_window(scan, x, y + size);
        check_window(scan, x + size, y + size);
    }
}

static void find_potential(const Scan *scan, const CpMeshTriangle *triangles, uint32_t count)
{
    const CpSheetWork *work = scan->work;
    double best = 0.0;
    double worst = 0.0;
    double part = 0.0;
    if (!(scan->value[CP_SHEET_WORST] > 0.0)) {
        return;
    }
    for (uint32_t i = 0U; i < count; ++i) {
        const double weight = cp_mesh_part(&triangles[i]);
        const uint32_t *corner = triangles[i].corner;
        best += weight / 3.0
            * (potential_at(work->solution[CP_SHEET_BEST], work->best[HERE][corner[0]])
               + potential_at(work->solution[CP_SHEET_BEST], work->best[HERE][corner[1]])
               + potential_at(work->solution[CP_SHEET_BEST], work->best[HERE][corner[2]]));
        worst += weight * potential_at(work->solution[CP_SHEET_WORST],
                                       work->worst[HERE][triangles[i].node]);
        part += weight;
    }
    if (raise_peak(&scan->result->potential, best / part, worst / part)) {
        scan->result->potential.at = middle_of(&work->tree, scan->cell);
        scan->result->potential.layer = scan->layer;
    }
}

/* Write the power that waits. When the list is full, the last patch gets it. */
static void write_loss(Scan *scan)
{
    CpSheetResult *result = scan->result;
    CpSheetPatch *losses = scan->problem->losses;
    if (losses == NULL || scan->problem->loss_capacity == 0U || !(scan->carry.flow > 0.0)) {
        return;
    }
    if (result->loss_count < scan->problem->loss_capacity) {
        losses[result->loss_count] = scan->carry;
        result->loss_count++;
    } else {
        losses[result->loss_count - 1U].flow += scan->carry.flow;
    }
    scan->carry.flow = 0.0;
}

/* Add power to the list. A small one waits for the next, so that the list has
 * room for all. */
static void add_loss(Scan *scan, CpBoardPoint at, int32_t size, uint32_t layer, double power) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (!(power > 0.0)) {
        return;
    }
    scan->carry.at = at;
    scan->carry.size = size;
    scan->carry.layer = layer;
    scan->carry.flow += power;
    if (scan->carry.flow > scan->least) {
        write_loss(scan);
    }
}

static void scan_cell(Scan *scan)
{
    CpMeshTriangle triangles[CP_MESH_TRIANGLES];
    CpSheetWork *work = scan->work;
    const uint32_t count = cp_mesh_triangles(&work->tree, scan->cell, triangles);
    scan->power[CP_SHEET_BEST] = 0.0;
    scan->power[CP_SHEET_WORST] = 0.0;
    for (uint32_t i = 0U; i < count; ++i) {
        Flow flow;
        find_best(scan, &triangles[i], &flow);
        find_worst(scan, &triangles[i], work->solution[CP_SHEET_WORST], true, &flow);
        add_energy(scan, &flow);
        if (scan->problem->board) {
            compare_leaving(scan, &triangles[i], &flow);
        } else {
            add_tile(scan, &triangles[i], &flow);
        }
    }
    find_potential(scan, triangles, count);
    const CpBoardPoint corner = {work->tree.cells[scan->cell].x, work->tree.cells[scan->cell].y};
    add_loss(scan, corner, cp_tree_size(&work->tree, scan->cell), scan->layer,
             0.5 * (scan->power[CP_SHEET_BEST] + scan->power[CP_SHEET_WORST]));
}

/* Find the nodes of a layer. The nodes of the layers before it are known. */
static void number_layer(Scan *scan, uint32_t layer, CpSheetKind kind, uint32_t *slots)
{
    if (layer < scan->problem->layer_count) {
        scan->work->node_count = scan->next[kind];
        cp_mesh_number(scan->work, scan->problem, layer, kind, slots);
        scan->next[kind] = scan->work->node_count;
    }
}

/* Go to a layer: find its nodes and those of the next one. */
static void step_layer(Scan *scan, uint32_t layer, CpSheetKind kind)
{
    CpSheetWork *work = scan->work;
    const bool best = (bool)(kind == CP_SHEET_BEST);
    uint32_t *here = best ? work->best[HERE] : work->worst[HERE];
    uint32_t *below = best ? work->best[BELOW] : work->worst[BELOW];
    const uint32_t used = work->tree.count
        * (best ? (uint32_t)CP_SHEET_BEST_SLOTS : (uint32_t)CP_SHEET_WORST_SLOTS);
    scan->layer = layer;
    if (layer == 0U) {
        scan->next[kind] = work->first_node[kind];
        number_layer(scan, 0U, kind, here);
    }
    for (uint32_t i = 0U; i < used && layer > 0U; ++i) {
        if (!best) {
            work->worst[ABOVE][i] = here[i];
        }
        here[i] = below[i];
    }
    number_layer(scan, layer + 1U, kind, below);
}

static void scan_layer(Scan *scan)
{
    CpSheetWork *work = scan->work;
    if (scan->problem->board) {
        cp_mesh_heat(work, scan->problem, scan->layer, CP_SHEET_WORST);
    }
    for (uint32_t i = 0U; i < work->tree.count; ++i) {
        const CpSheetTile empty = {{0.0, 0.0}, {0.0, 0.0}};
        work->tiles[i] = empty;
    }
    for (uint32_t cell = 0U; cell < work->tree.count; ++cell) {
        if (!cp_tree_leaf(&work->tree, cell)) {
            continue;
        }
        scan->cell = cell;
        scan->value[CP_SHEET_BEST] =
            cp_mesh_value(work, scan->problem, cell, scan->layer, CP_SHEET_BEST);
        scan->value[CP_SHEET_WORST] =
            cp_mesh_value(work, scan->problem, cell, scan->layer, CP_SHEET_WORST);
        if (scan->value[CP_SHEET_BEST] > 0.0) {
            scan_cell(scan);
        }
    }
    if (!scan->problem->board) {
        find_density(scan);
    }
}

/* Give the error of a hole to the cells under it, so that they are divided. */
static void mark_hole(Scan *scan, const CpSheetContact *contact, double error)
{
    CpShapeWalk walk;
    CpSheetWork *work = scan->work;
    cp_shape_walk_box(&walk, cp_shape_box(&scan->problem->drawing, &contact->area), 0);
    uint32_t cell = cp_shape_walk_next(&walk, &work->tree);
    for (uint32_t k = 0U; k < (uint32_t)CP_TREE_MAX_CELLS && cell != CP_TREE_NONE; ++k) {
        work->error[cell] += error;
        cell = cp_shape_walk_next(&walk, &work->tree);
    }
}

/* Keep the hole with the highest flow for each part of its plating. This is not
 * always the hole with the highest flow. */
static void keep_hole(Scan *scan, uint32_t index, uint32_t layer, // NOLINT(bugprone-easily-swappable-parameters)
                      const double flow[CP_SHEET_KINDS])
{
    const CpSheetContact *contact = &scan->problem->contacts[index];
    CpSheetPeak *peak = &scan->result->barrel;
    const double low = fmin(fabs(flow[0]), fabs(flow[1]));
    const double high = fmax(fabs(flow[0]), fabs(flow[1]));
    const double crowd = high / contact->barrel[CP_SHEET_WORST];
    if (peak->found && crowd <= scan->crowd) {
        return;
    }
    scan->crowd = crowd;
    peak->low = low;
    peak->high = high;
    peak->at = contact->area.start;
    peak->layer = layer;
    peak->found = true;
    scan->result->barrel_contact = index;
}

/* The flow between two layers in one hole. */
static void scan_hole(Scan *scan, uint32_t index, uint32_t layer)
{
    const CpSheetWork *work = scan->work;
    const CpSheetContact *contact = &scan->problem->contacts[index];
    const uint32_t joint = work->joint[index] + layer - contact->top;
    double flow[CP_SHEET_KINDS] = {0.0, 0.0};
    double resistance[CP_SHEET_KINDS] = {0.0, 0.0};
    for (size_t k = 0U; k < (size_t)CP_SHEET_KINDS; ++k) {
        const CpSheetKind kind = k == 0U ? CP_SHEET_BEST : CP_SHEET_WORST;
        const double step = cp_mesh_potential(work, kind, work->joint_node[k][joint])
            - cp_mesh_potential(work, kind, work->joint_node[k][joint + 1U]);
        if (!(contact->barrel[k] > 0.0)) {
            return;
        }
        resistance[k] = scan->problem->layers[layer].gap[k] / contact->barrel[k];
        if (!(resistance[k] > 0.0)) {
            return;
        }
        flow[k] = step / resistance[k];
    }
    const double error = (flow[1] - flow[0]) * (flow[1] - flow[0]) * resistance[0];
    const double fixed = flow[1] * flow[1] * (resistance[1] - resistance[0]);
    scan->sum->error += error;
    scan->sum->fixed += fixed;
    if (!work->joint_used[CP_SHEET_WORST][joint]
        || !work->joint_used[CP_SHEET_WORST][joint + 1U]) {
        mark_hole(scan, contact, error);
    }
    const double half = 0.25 * (flow[0] * flow[0] * resistance[0]
                                + flow[1] * flow[1] * resistance[1]);
    const CpBoardBox box = cp_shape_box(&scan->problem->drawing, &contact->area);
    add_loss(scan, box.min, box.max.x - box.min.x, layer, half);
    add_loss(scan, box.min, box.max.x - box.min.x, layer + 1U, half);
    keep_hole(scan, index, layer, flow);
}

static void scan_holes(Scan *scan)
{
    for (uint32_t i = 0U; i < scan->problem->contact_count; ++i) {
        const CpSheetContact *contact = &scan->problem->contacts[i];
        if (contact->terminal != CP_SHEET_NO_TERMINAL) {
            continue;
        }
        for (uint32_t layer = contact->top; layer < contact->bottom; ++layer) {
            scan_hole(scan, i, layer);
        }
    }
}

void cp_flow_evaluate(CpSheetWork *work, const CpSheetProblem *problem, double mean,
                      CpSheetResult *result, CpFlowSum *sum)
{
    const CpFlowSum none = {0.0, 0.0, 0.0};
    const CpSheetPeak empty = {0.0, 0.0, {0, 0}, 0U, false};
    Scan scan = {work, problem, result, sum, 0U, 0U, {0.0, 0.0}, {0.0, 0.0}, 0.0,
                 {{0, 0}, 0, 0U, 0.0}, 0.0, {0U, 0U}};
    *sum = none;
    result->potential = empty;
    result->barrel = empty;
    result->barrel_contact = 0U;
    result->loss_count = 0U;
    if (problem->loss_capacity > 1U) {
        scan.least = 2.0 * mean / (double)(problem->loss_capacity - 1U);
    }
    for (uint32_t i = 0U; i < work->tree.count; ++i) {
        work->error[i] = 0.0;
    }
    for (uint32_t layer = 0U; layer < problem->layer_count; ++layer) {
        result->density[layer] = empty;
        step_layer(&scan, layer, CP_SHEET_BEST);
        step_layer(&scan, layer, CP_SHEET_WORST);
        scan_layer(&scan);
    }
    scan_holes(&scan);
    write_loss(&scan);
}

/* The part of cp_flow_extra from one cell of the layer of scan. */
static double extra_of_cell(Scan *scan, uint32_t cell, const double *solution, bool patches,
                            const double *other)
{
    CpMeshTriangle triangles[CP_MESH_TRIANGLES];
    const double value = cp_mesh_value(scan->work, scan->problem, cell, scan->layer,
                                       CP_SHEET_WORST);
    double total = 0.0;
    if (!(value > 0.0)) {
        return 0.0;
    }
    const uint32_t count = cp_mesh_triangles(&scan->work->tree, cell, triangles);
    scan->cell = cell;
    scan->value[CP_SHEET_WORST] = value;
    for (uint32_t i = 0U; i < count; ++i) {
        Flow a;
        Flow b;
        find_worst(scan, &triangles[i], solution, patches, &a);
        find_worst(scan, &triangles[i], other, false, &b);
        total += (a.gain * b.gain - a.gain * (b.worst[0] + b.worst[1])
                  - b.gain * (a.worst[0] + a.worst[1])) / (6.0 * value);
    }
    return total;
}

double cp_flow_extra(CpSheetWork *work, const CpSheetProblem *problem, // NOLINT(bugprone-easily-swappable-parameters)
                     const double *solution, bool patches, const double *other)
{
    Scan scan = {work, problem, NULL, NULL, 0U, 0U, {0.0, 0.0}, {0.0, 0.0}, 0.0,
                 {{0, 0}, 0, 0U, 0.0}, 0.0, {0U, 0U}};
    double total = 0.0;
    for (uint32_t layer = 0U; layer < problem->layer_count && problem->board; ++layer) {
        step_layer(&scan, layer, CP_SHEET_WORST);
        cp_mesh_heat(work, problem, layer, CP_SHEET_WORST);
        for (uint32_t cell = 0U; cell < work->tree.count; ++cell) {
            total += cp_tree_leaf(&work->tree, cell)
                ? extra_of_cell(&scan, cell, solution, patches, other) : 0.0;
        }
    }
    return total;
}
