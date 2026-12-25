#include "calc_copper_mesh.h"

#include <math.h>

enum {
    SIDES = CP_TREE_SIDES,
    FIRST_MARGIN_NM = 1000,
    LAST_MARGIN_NM = 512000 /* A patch that is farther from the sheets is lost. */
};

static const double m2_per_nm2 = 1e-18;

static uint32_t side_slot(uint32_t cell, uint32_t side)
{
    return cell * (uint32_t)CP_SHEET_WORST_SLOTS + side;
}

static uint32_t corner_slot(uint32_t cell, uint32_t corner)
{
    return cell * (uint32_t)CP_SHEET_WORST_SLOTS + (uint32_t)SIDES + corner;
}

/* Two cells of the same size share the node on their common side. */
static uint32_t shared_side(const CpTree *tree, uint32_t cell, uint32_t side)
{
    const uint32_t beside = tree->cells[cell].beside[side];
    if ((side == 1U || side == 2U) && beside != CP_TREE_NONE
        && tree->cells[beside].level == tree->cells[cell].level) {
        return side_slot(beside, side + 2U < 4U ? side + 2U : side - 2U);
    }
    return side_slot(cell, side);
}

/* The way from a triangle over the line between the middle and a corner of its
 * cell, to the triangle at the given side. */
static void cross_diagonal(const CpTree *tree, uint32_t cell, uint32_t corner, // NOLINT(bugprone-easily-swappable-parameters)
                           uint32_t side, CpMeshTriangle *triangle, size_t end)
{
    const bool divided = cp_tree_divided(tree, cell, side);
    triangle->across_cell[end] = cell;
    triangle->across[end] = divided ? corner_slot(cell, corner)
                                    : shared_side(tree, cell, side);
    triangle->shared[end] = !divided;
}

/* The way over one half of a divided side to the smaller cell. */
static void cross_side(const CpTree *tree, uint32_t cell, uint32_t side, uint32_t half, // NOLINT(bugprone-easily-swappable-parameters)
                       CpMeshTriangle *triangle)
{
    const uint32_t beside = tree->cells[cell].beside[side];
    const uint32_t child = tree->cells[beside].child + ((side + 3U - half) & 3U);
    triangle->across_cell[0] = child;
    triangle->across[0] = side_slot(child, (side + 2U) & 3U);
    triangle->shared[0] = false;
}

static void whole_side(const CpTree *tree, uint32_t cell, uint32_t side,
                       CpMeshTriangle *triangle)
{
    const uint32_t next = (side + 1U) & 3U;
    triangle->corner[0] = cp_tree_centre(cell);
    triangle->corner[1] = tree->cells[cell].point[side];
    triangle->corner[2] = tree->cells[cell].point[next];
    triangle->node = shared_side(tree, cell, side);
    cross_diagonal(tree, cell, side, (side + 3U) & 3U, triangle, 0U);
    cross_diagonal(tree, cell, next, next, triangle, 1U);
}

static void half_side(const CpTree *tree, uint32_t cell, uint32_t side, uint32_t half, // NOLINT(bugprone-easily-swappable-parameters)
                      CpMeshTriangle *triangle)
{
    const uint32_t corner = (side + half) & 3U;
    const uint32_t other = (side + 1U - half) & 3U;
    triangle->corner[0] = cp_tree_middle(tree, cell, side);
    triangle->corner[1] = tree->cells[cell].point[corner];
    triangle->corner[2] = cp_tree_centre(cell);
    triangle->node = corner_slot(cell, corner);
    cross_side(tree, cell, side, half, triangle);
    triangle->across_cell[1] = cell;
    triangle->across[1] = corner_slot(cell, other);
    triangle->shared[1] = true;
}

uint32_t cp_mesh_triangles(const CpTree *tree, uint32_t cell,
                           CpMeshTriangle triangles[CP_MESH_TRIANGLES])
{
    uint32_t count = 0U;
    for (uint32_t side = 0U; side < (uint32_t)SIDES; ++side) {
        if (cp_tree_divided(tree, cell, side)) {
            half_side(tree, cell, side, 0U, &triangles[count]);
            half_side(tree, cell, side, 1U, &triangles[count + 1U]);
            count += 2U;
        } else {
            whole_side(tree, cell, side, &triangles[count]);
            count++;
        }
    }
    return count;
}

double cp_mesh_part(const CpMeshTriangle *triangle)
{
    /* Only a triangle at a whole side has its right angle in the middle. */
    return (triangle->corner[0] % (uint32_t)CP_TREE_POINTS == 0U
            && triangle->corner[0] == cp_tree_centre(triangle->across_cell[0])
            && triangle->across_cell[0] == triangle->across_cell[1]) ? 0.25 : 0.125;
}

/* Smaller squares can find copper in a square that is not fully copper. */
static bool can_fill(const CpSheetWork *work, const CpSheetProblem *problem, uint32_t cell)
{
    return (bool)(work->hopeful
                  && (work->smallest || (work->tree.cells[cell].level < work->tree.max_level
                                         && cp_tree_size(&work->tree, cell) > problem->edge_nm)));
}

double cp_mesh_value(const CpSheetWork *work, const CpSheetProblem *problem,
                     uint32_t cell, uint32_t layer, CpSheetKind kind) // NOLINT(bugprone-easily-swappable-parameters)
{
    const uint64_t bit = UINT64_C(1) << layer;
    const uint64_t board = UINT64_C(1) << CP_COPPER_BOARD_LAYER;
    const bool touch = (bool)(kind == CP_SHEET_BEST || can_fill(work, problem, cell));
    const uint64_t mask = touch ? work->tree.cells[cell].touch : work->tree.cells[cell].inside;
    const CpSheetLayer *sheet = &problem->layers[layer];
    const double copper = (mask & bit) != 0U ? sheet->copper[kind] : 0.0;
    if (!problem->board) {
        return copper;
    }
    return (mask & board) != 0U ? sheet->base[kind] + copper : 0.0;
}

static uint32_t find_root(const CpSheetWork *work, uint32_t joint)
{
    for (uint32_t i = 0U; i < (uint32_t)CP_SHEET_MAX_JOINTS && work->parent[joint] != joint;
         ++i) {
        joint = work->parent[joint];
    }
    return joint;
}

/* The lower number becomes the root, so each chain ends. */
static void unite(CpSheetWork *work, uint32_t a, uint32_t b) // NOLINT(bugprone-easily-swappable-parameters)
{
    const uint32_t first = find_root(work, a);
    const uint32_t second = find_root(work, b);
    if (first < second) {
        work->parent[second] = first;
    } else {
        work->parent[first] = second;
    }
}

/* Give a slot to a joint. When it already has one, both are the same metal in this
 * network. Return the joint of the slot. */
static uint32_t take_slot(CpSheetWork *work, uint32_t *slots, uint32_t slot, uint32_t joint)
{
    if (slots[slot] != CP_MESH_NO_NODE) {
        unite(work, slots[slot], joint);
    } else {
        slots[slot] = joint;
    }
    return slots[slot];
}

/* Give the corners of a triangle to a joint. Keep the other joint that meets it. */
static void take_corners(CpSheetWork *work, uint32_t cell, const CpMeshTriangle *triangle, // NOLINT(bugprone-easily-swappable-parameters)
                         uint32_t joint, uint32_t *slots)
{
    for (size_t k = 0U; k < 3U; ++k) {
        const uint32_t other = take_slot(work, slots, triangle->corner[k], joint);
        if (other != joint) {
            work->meeting[cell][0] = other;
            work->meeting[cell][1] = joint;
        }
    }
}

static void take_cell(CpSheetWork *work, uint32_t cell, uint32_t joint, CpSheetKind kind, // NOLINT(bugprone-easily-swappable-parameters)
                      uint32_t *slots)
{
    CpMeshTriangle triangles[CP_MESH_TRIANGLES];
    const uint32_t count = cp_mesh_triangles(&work->tree, cell, triangles);
    for (uint32_t i = 0U; i < count; ++i) {
        if (kind == CP_SHEET_BEST) {
            take_corners(work, cell, &triangles[i], joint, slots);
            continue;
        }
        (void)take_slot(work, slots, triangles[i].node, joint);
        if (triangles[i].across_cell[0] != cell) {
            (void)take_slot(work, slots, triangles[i].across[0], joint);
        }
    }
}

/* Give the slots under a contact to its joint: all squares that it touches, or
 * only those fully inside it. */
static void take_area(CpSheetWork *work, const CpSheetProblem *problem, uint32_t index, // NOLINT(bugprone-easily-swappable-parameters)
                      uint32_t layer, CpSheetKind kind, uint32_t *slots)
{
    CpShapeWalk walk;
    const CpShapeFit needed = kind == CP_SHEET_BEST || work->hopeful ? CP_SHAPE_CUT
                                                                     : CP_SHAPE_INSIDE;
    const CpSheetContact *contact = &problem->contacts[index];
    const uint32_t joint = work->joint[index] + layer - contact->top;
    cp_shape_walk_box(&walk, cp_shape_box(&problem->drawing, &contact->area), 0);
    uint32_t cell = cp_shape_walk_next(&walk, &work->tree);
    for (uint32_t k = 0U; k < (uint32_t)CP_TREE_MAX_CELLS && cell != CP_TREE_NONE; ++k) {
        if (cp_mesh_value(work, problem, cell, layer, kind) > 0.0
            && cp_shape_fit(&problem->drawing, &contact->area, &work->tree, cell, 0) >= needed) {
            take_cell(work, cell, joint, kind, slots);
            work->joint_used[kind][joint] = true;
        }
        cell = cp_shape_walk_next(&walk, &work->tree);
    }
}

static void take_contacts(CpSheetWork *work, const CpSheetProblem *problem, uint32_t layer,
                          CpSheetKind kind, uint32_t *slots)
{
    for (uint32_t i = 0U; i < problem->contact_count; ++i) {
        if (layer >= problem->contacts[i].top && layer <= problem->contacts[i].bottom) {
            take_area(work, problem, i, layer, kind, slots);
        }
    }
}

static void clear_slots(const CpSheetWork *work, CpSheetKind kind, uint32_t *slots)
{
    const uint32_t each = kind == CP_SHEET_BEST ? (uint32_t)CP_SHEET_BEST_SLOTS
                                                : (uint32_t)CP_SHEET_WORST_SLOTS;
    for (uint32_t i = 0U; i < work->tree.count * each; ++i) {
        slots[i] = CP_MESH_NO_NODE;
    }
}

/* The pads of a terminal, and the layers of each pad, are one joint. */
static void join_terminals(CpSheetWork *work, const CpSheetProblem *problem)
{
    uint32_t first[CP_SHEET_MAX_TERMINALS];
    for (size_t i = 0U; i < (size_t)CP_SHEET_MAX_TERMINALS; ++i) {
        first[i] = CP_MESH_NO_NODE;
    }
    for (uint32_t i = 0U; i < problem->contact_count; ++i) {
        const CpSheetContact *contact = &problem->contacts[i];
        const uint32_t terminal = contact->terminal;
        if (terminal == CP_SHEET_NO_TERMINAL) {
            continue;
        }
        if (first[terminal] == CP_MESH_NO_NODE) {
            first[terminal] = work->joint[i];
        }
        for (uint32_t k = 0U; k <= (uint32_t)contact->bottom - contact->top; ++k) {
            unite(work, first[terminal], work->joint[i] + k);
        }
    }
}

/* Number the joints. Those of a terminal at the ground have no number. */
static void number_joints(CpSheetWork *work, const CpSheetProblem *problem, CpSheetKind kind)
{
    uint32_t *node = work->joint_node[kind];
    uint32_t next = 0U;
    for (uint32_t i = 0U; i < work->joint_count; ++i) {
        node[i] = CP_MESH_NO_NODE;
    }
    for (uint32_t i = 0U; i < problem->contact_count; ++i) {
        const uint32_t terminal = problem->contacts[i].terminal;
        if (terminal != CP_SHEET_NO_TERMINAL && problem->terminals[terminal].ground) {
            node[find_root(work, work->joint[i])] = CP_NET_GROUND;
        }
    }
    for (uint32_t i = 0U; i < work->joint_count; ++i) {
        const uint32_t root = find_root(work, i);
        if (node[root] == CP_MESH_NO_NODE) {
            node[root] = next;
            next++;
        }
        node[i] = node[root];
    }
    work->first_node[kind] = next;
    work->node_count = next;
}

void cp_mesh_join(CpSheetWork *work, const CpSheetProblem *problem, CpSheetKind kind)
{
    uint32_t *slots = kind == CP_SHEET_BEST ? work->best[0] : work->worst[0];
    work->joint_count = 0U;
    for (uint32_t i = 0U; i < problem->contact_count; ++i) {
        const CpSheetContact *contact = &problem->contacts[i];
        work->joint[i] = work->joint_count;
        for (uint32_t k = contact->top; k <= contact->bottom; ++k) {
            work->owner[work->joint_count] = i;
            work->joint_count++;
        }
    }
    for (uint32_t i = 0U; i < work->tree.count && kind == CP_SHEET_BEST; ++i) {
        work->meeting[i][0] = 0U;
        work->meeting[i][1] = 0U;
    }
    for (uint32_t i = 0U; i < work->joint_count; ++i) {
        work->parent[i] = i;
        work->joint_used[kind][i] = false;
    }
    join_terminals(work, problem);
    for (uint32_t layer = 0U; layer < problem->layer_count; ++layer) {
        clear_slots(work, kind, slots);
        take_contacts(work, problem, layer, kind, slots);
    }
    number_joints(work, problem, kind);
}

static void take_number(CpSheetWork *work, uint32_t *slots, uint32_t slot)
{
    if (slots[slot] == CP_MESH_NO_NODE) {
        slots[slot] = work->node_count;
        work->node_count++;
    }
}

/* Number the slots of a cell that do not have a number. */
static void number_cell(CpSheetWork *work, uint32_t cell, CpSheetKind kind, uint32_t *slots) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpMeshTriangle triangles[CP_MESH_TRIANGLES];
    const uint32_t count = cp_mesh_triangles(&work->tree, cell, triangles);
    for (uint32_t i = 0U; i < count; ++i) {
        if (kind == CP_SHEET_WORST) {
            take_number(work, slots, triangles[i].node);
            continue;
        }
        take_number(work, slots, triangles[i].corner[0]);
        take_number(work, slots, triangles[i].corner[1]);
        take_number(work, slots, triangles[i].corner[2]);
    }
}

void cp_mesh_number(CpSheetWork *work, const CpSheetProblem *problem, uint32_t layer,
                    CpSheetKind kind, uint32_t *slots)
{
    const uint32_t each = kind == CP_SHEET_BEST ? (uint32_t)CP_SHEET_BEST_SLOTS
                                                : (uint32_t)CP_SHEET_WORST_SLOTS;
    clear_slots(work, kind, slots);
    take_contacts(work, problem, layer, kind, slots);
    for (uint32_t i = 0U; i < work->tree.count * each; ++i) {
        if (slots[i] != CP_MESH_NO_NODE) {
            slots[i] = work->joint_node[kind][slots[i]];
        }
    }
    for (uint32_t cell = 0U; cell < work->tree.count; ++cell) {
        if (cp_tree_leaf(&work->tree, cell)
            && cp_mesh_value(work, problem, cell, layer, kind) > 0.0) {
            number_cell(work, cell, kind, slots);
        }
    }
}

/* Add the conductances of one triangle, and its area and heat to its nodes. */
static void add_triangle(CpSheetWork *work, const CpMeshTriangle *triangle,
                         const uint32_t *slots, double value, CpSheetKind kind) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (kind == CP_SHEET_BEST) {
        const uint32_t middle = slots[triangle->corner[0]];
        cp_net_link(&work->net, middle, slots[triangle->corner[1]], 0.5 * value);
        cp_net_link(&work->net, middle, slots[triangle->corner[2]], 0.5 * value);
        return;
    }
    for (size_t i = 0U; i < 2U; ++i) {
        const uint32_t across = triangle->across[i];
        if (triangle->shared[i] && triangle->node < across) {
            cp_net_link(&work->net, slots[triangle->node], slots[across], value);
        } else if (!triangle->shared[i] && slots[across] != CP_MESH_NO_NODE) {
            cp_net_link(&work->net, slots[triangle->node], slots[across], 2.0 * value);
        }
    }
}

static void add_flow(CpSheetWork *work, uint32_t node, double flow)
{
    if (node < (uint32_t)CP_NET_MAX_NODES) {
        work->current[node] += flow;
    }
}

static void add_area(CpSheetWork *work, const CpMeshTriangle *triangle, const uint32_t *slots,
                     double area, double flow, CpSheetKind kind) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (kind == CP_SHEET_WORST) {
        work->share[triangle->node] += (float)area;
        add_flow(work, slots[triangle->node], flow);
        return;
    }
    for (size_t i = 0U; i < 3U; ++i) {
        work->share[triangle->corner[i]] += (float)(area / 3.0);
        add_flow(work, slots[triangle->corner[i]], flow / 3.0);
    }
}

/* The part of a patch that is in a cell, or a small part if it is only near. */
static double patch_part(const CpTree *tree, const CpSheetPatch *patch, uint32_t cell, // NOLINT(bugprone-easily-swappable-parameters)
                         int32_t margin)
{
    const double size = (double)cp_tree_size(tree, cell);
    const double x = (double)tree->cells[cell].x - (double)patch->at.x;
    const double y = (double)tree->cells[cell].y - (double)patch->at.y;
    const double side = (double)patch->size;
    const double wide = fmin(x + size, side) - fmax(x, 0.0);
    const double high = fmin(y + size, side) - fmax(y, 0.0);
    return margin > 0 ? 1.0 : wide * high / (side * side);
}

/* Go through the cells within the margin around a patch. Return the sum of their
 * parts. With a flow, give it to them. */
static double cover_patch(CpSheetWork *work, const CpSheetProblem *problem,
                          const CpSheetPatch *patch, CpSheetKind kind, int32_t margin, // NOLINT(bugprone-easily-swappable-parameters)
                          double flow)
{
    CpShapeWalk walk;
    const CpBoardBox box = {patch->at, {patch->at.x + patch->size, patch->at.y + patch->size}};
    double covered = 0.0;
    cp_shape_walk_box(&walk, box, margin);
    uint32_t cell = cp_shape_walk_next(&walk, &work->tree);
    for (uint32_t k = 0U; k < (uint32_t)CP_TREE_MAX_CELLS && cell != CP_TREE_NONE; ++k) {
        if (cp_mesh_value(work, problem, cell, patch->layer, kind) > 0.0) {
            const double part = patch_part(&work->tree, patch, cell, margin);
            covered += part;
            work->heat[cell] += flow * part;
        }
        cell = cp_shape_walk_next(&walk, &work->tree);
    }
    return covered;
}

/* Divide the flow of a patch between the cells that it covers. At the edge of the
 * board, the nearest cells of this network get all of it. */
static void add_patch(CpSheetWork *work, const CpSheetProblem *problem,
                      const CpSheetPatch *patch, CpSheetKind kind)
{
    int32_t margin = 0;
    for (int32_t next = FIRST_MARGIN_NM; margin <= LAST_MARGIN_NM; next *= 2) {
        const double covered = cover_patch(work, problem, patch, kind, margin, 0.0);
        if (covered > 0.0) {
            (void)cover_patch(work, problem, patch, kind, margin, patch->flow / covered);
            return;
        }
        margin = next;
    }
    work->lost = true;
}

void cp_mesh_heat(CpSheetWork *work, const CpSheetProblem *problem, uint32_t layer, // NOLINT(bugprone-easily-swappable-parameters)
                  CpSheetKind kind)
{
    for (uint32_t i = 0U; i < work->tree.count; ++i) {
        work->heat[i] = 0.0;
    }
    for (uint32_t i = 0U; i < problem->patch_count; ++i) {
        if (problem->patches[i].layer == layer) {
            add_patch(work, problem, &problem->patches[i], kind);
        }
    }
}

static void add_cell(CpSheetWork *work, const CpSheetProblem *problem, uint32_t cell, // NOLINT(bugprone-easily-swappable-parameters)
                     double value, CpSheetKind kind, const uint32_t *slots)
{
    CpMeshTriangle triangles[CP_MESH_TRIANGLES];
    const double size = (double)cp_tree_size(&work->tree, cell);
    const uint32_t count = cp_mesh_triangles(&work->tree, cell, triangles);
    for (uint32_t i = 0U; i < count; ++i) {
        const double part = cp_mesh_part(&triangles[i]);
        add_triangle(work, &triangles[i], slots, value, kind);
        if (problem->board) {
            add_area(work, &triangles[i], slots, part * size * size * m2_per_nm2,
                     part * work->heat[cell], kind);
        }
    }
}

static void add_sheet(CpSheetWork *work, const CpSheetProblem *problem, uint32_t layer,
                      CpSheetKind kind, const uint32_t *slots)
{
    cp_mesh_heat(work, problem, layer, kind);
    for (uint32_t cell = 0U; cell < work->tree.count; ++cell) {
        const double value = cp_tree_leaf(&work->tree, cell)
            ? cp_mesh_value(work, problem, cell, layer, kind) : 0.0;
        if (value > 0.0) {
            add_cell(work, problem, cell, value, kind, slots);
        }
    }
}

/* Connect a layer with the layer above it, and an outer layer with the ground. */
static void add_vertical(CpSheetWork *work, const CpSheetProblem *problem, uint32_t layer, // NOLINT(bugprone-easily-swappable-parameters)
                         CpSheetKind kind, const uint32_t *slots, const uint32_t *above)
{
    const uint32_t each = kind == CP_SHEET_BEST ? (uint32_t)CP_SHEET_BEST_SLOTS
                                                : (uint32_t)CP_SHEET_WORST_SLOTS;
    for (uint32_t i = 0U; i < work->tree.count * each; ++i) {
        const double area = (double)work->share[i];
        if (!(area > 0.0) || slots[i] == CP_MESH_NO_NODE) {
            continue;
        }
        cp_net_link(&work->net, slots[i], CP_NET_GROUND,
                    area * problem->layers[layer].surface[kind]);
        if (layer > 0U && above[i] != CP_MESH_NO_NODE) {
            cp_net_link(&work->net, slots[i], above[i],
                        area * problem->layers[layer - 1U].down[kind]);
        }
    }
}

/* The plating of a contact between each two layers. */
static void add_barrel(CpSheetWork *work, const CpSheetProblem *problem, uint32_t index, // NOLINT(bugprone-easily-swappable-parameters)
                       CpSheetKind kind)
{
    const CpSheetContact *contact = &problem->contacts[index];
    for (uint32_t layer = contact->top; layer < contact->bottom; ++layer) {
        const uint32_t joint = work->joint[index] + layer - contact->top;
        const double length = problem->layers[layer].gap[kind];
        if (length > 0.0) {
            cp_net_link(&work->net, work->joint_node[kind][joint],
                        work->joint_node[kind][joint + 1U], contact->barrel[kind] / length);
        }
    }
}

uint32_t cp_mesh_terminal(const CpSheetWork *work, const CpSheetProblem *problem,
                          uint32_t terminal, CpSheetKind kind) // NOLINT(bugprone-easily-swappable-parameters)
{
    for (uint32_t i = 0U; i < problem->contact_count; ++i) {
        if (problem->contacts[i].terminal == terminal) {
            return work->joint_node[kind][work->joint[i]];
        }
    }
    return CP_MESH_NO_NODE;
}

double cp_mesh_potential(const CpSheetWork *work, CpSheetKind kind, uint32_t node)
{
    return node < (uint32_t)CP_NET_MAX_NODES ? work->solution[kind][node] : 0.0;
}

CpSheetStatus cp_mesh_build(CpSheetWork *work, const CpSheetProblem *problem,
                            CpSheetKind kind)
{
    uint32_t *slots = kind == CP_SHEET_BEST ? work->best[0] : work->worst[0];
    uint32_t *above = kind == CP_SHEET_BEST ? work->best[1] : work->worst[1];
    cp_net_clear(&work->net);
    work->lost = false;
    for (size_t i = 0U; i < (size_t)CP_NET_MAX_NODES; ++i) {
        work->current[i] = 0.0;
    }
    cp_mesh_join(work, problem, kind);
    for (uint32_t layer = 0U; layer < problem->layer_count; ++layer) {
        cp_mesh_number(work, problem, layer, kind, slots);
        if (work->node_count > (uint32_t)CP_NET_MAX_NODES) {
            return CP_SHEET_TOO_LARGE;
        }
        for (uint32_t i = 0U; i < work->tree.count * (uint32_t)CP_SHEET_WORST_SLOTS; ++i) {
            work->share[i] = 0.0F;
        }
        add_sheet(work, problem, layer, kind, slots);
        if (problem->board) {
            add_vertical(work, problem, layer, kind, slots, above);
        }
        uint32_t *used = slots;
        slots = above;
        above = used;
    }
    for (uint32_t i = 0U; i < problem->contact_count; ++i) {
        add_barrel(work, problem, i, kind);
    }
    for (uint32_t i = 0U; i < problem->terminal_count; ++i) {
        add_flow(work, cp_mesh_terminal(work, problem, i, kind), problem->terminals[i].flow);
    }
    return cp_net_prepare(&work->net, work->node_count) ? CP_SHEET_SOLVED : CP_SHEET_TOO_LARGE;
}
