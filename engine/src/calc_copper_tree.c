#include "calc_copper_tree.h"

/* Point numbers: each point belongs to the leaf that contains it, as its middle,
 * its corner 0, or the middle of its side 3 or side 0. */
enum {
    POINT_CENTRE = 0,
    POINT_CORNER = 1,
    POINT_LEFT = 2,
    POINT_BOTTOM = 3
};

static void start_cell(CpTreeCell *cell, int32_t x, int32_t y, uint32_t parent) // NOLINT(bugprone-easily-swappable-parameters)
{
    cell->x = x;
    cell->y = y;
    cell->parent = parent;
    cell->child = CP_TREE_NONE;
    for (uint32_t i = 0U; i < (uint32_t)CP_TREE_SIDES; ++i) {
        cell->beside[i] = CP_TREE_NONE;
        cell->point[i] = CP_TREE_NONE;
    }
    cell->inside = 0U;
    cell->touch = 0U;
    cell->open = 0U;
    cell->stamp = 0U;
    cell->level = 0U;
}

void cp_tree_start(CpTree *tree, int32_t x, int32_t y, int32_t size) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (tree == NULL) {
        return;
    }
    start_cell(&tree->cells[0], x, y, CP_TREE_NONE);
    tree->cells[0].touch = UINT64_MAX;
    tree->count = 1U;
    tree->size = size;
    tree->max_level = 0U;
    for (int32_t half = size / 2; half > 1 && half % 2 == 0
         && tree->max_level < (uint8_t)CP_TREE_MAX_LEVEL; half /= 2) {
        tree->max_level++;
    }
}

int32_t cp_tree_size(const CpTree *tree, uint32_t cell)
{
    return tree->size >> tree->cells[cell].level;
}

bool cp_tree_leaf(const CpTree *tree, uint32_t cell)
{
    return (bool)(tree->cells[cell].child == CP_TREE_NONE);
}

uint32_t cp_tree_find(const CpTree *tree, int64_t x, int64_t y)
{
    static const uint32_t child_at[2][2] = {{0U, 1U}, {3U, 2U}};
    uint32_t at = 0U;
    const int64_t left = tree->cells[0].x;
    const int64_t bottom = tree->cells[0].y;
    if (x < left || y < bottom || x >= left + tree->size || y >= bottom + tree->size) {
        return CP_TREE_NONE;
    }
    for (int i = 0; i <= CP_TREE_MAX_LEVEL && !cp_tree_leaf(tree, at); ++i) {
        const CpTreeCell *cell = &tree->cells[at];
        const int32_t half = cp_tree_size(tree, at) / 2;
        const size_t right = x >= (int64_t)cell->x + half ? 1U : 0U;
        const size_t up = y >= (int64_t)cell->y + half ? 1U : 0U;
        at = cell->child + child_at[up][right];
    }
    return at;
}

/* The leaf across a side, at the end of the side with the lower coordinates. */
static uint32_t find_across(const CpTree *tree, uint32_t cell, uint32_t side) // NOLINT(bugprone-easily-swappable-parameters)
{
    const int64_t x = tree->cells[cell].x;
    const int64_t y = tree->cells[cell].y;
    const int64_t size = cp_tree_size(tree, cell);
    switch (side) {
    case 0U:
        return cp_tree_find(tree, x, y - 1);
    case 1U:
        return cp_tree_find(tree, x + size, y);
    case 2U:
        return cp_tree_find(tree, x, y + size);
    default:
        return cp_tree_find(tree, x - 1, y);
    }
}

static void divide(CpTree *tree, uint32_t cell)
{
    const CpTreeCell parent = tree->cells[cell];
    const int32_t half = cp_tree_size(tree, cell) / 2;
    const int32_t right[4] = {0, half, half, 0};
    const int32_t up[4] = {0, 0, half, half};
    tree->cells[cell].child = tree->count;
    for (uint32_t i = 0U; i < 4U; ++i) {
        CpTreeCell *child = &tree->cells[tree->count];
        start_cell(child, parent.x + right[i], parent.y + up[i], cell);
        child->level = (uint8_t)(parent.level + 1U);
        child->inside = parent.inside;
        child->touch = parent.touch;
        tree->count++;
    }
}

/* A neighbour that is larger than this leaf, or CP_TREE_NONE. */
static uint32_t larger_neighbour(const CpTree *tree, uint32_t cell)
{
    uint32_t larger = CP_TREE_NONE;
    for (uint32_t side = 0U; side < (uint32_t)CP_TREE_SIDES; ++side) {
        const uint32_t across = find_across(tree, cell, side);
        if (across != CP_TREE_NONE && tree->cells[across].level < tree->cells[cell].level) {
            larger = across;
        }
    }
    return larger;
}

bool cp_tree_split(CpTree *tree, uint32_t cell)
{
    uint32_t waiting[CP_TREE_MAX_LEVEL + 1];
    uint32_t used = 1U;
    waiting[0] = cell;
    /* Each waiting cell is larger than the one before it. Each one is divided
     * after at most 4 larger neighbours. */
    for (int i = 0; i < 5 * (CP_TREE_MAX_LEVEL + 1) * 4 && used > 0U; ++i) {
        const uint32_t at = waiting[used - 1U];
        if (!cp_tree_leaf(tree, at)) {
            used--;
            continue;
        }
        const uint32_t larger = larger_neighbour(tree, at);
        if (larger != CP_TREE_NONE && used <= (uint32_t)CP_TREE_MAX_LEVEL) {
            waiting[used] = larger;
            used++;
            continue;
        }
        if (tree->count + 4U > (uint32_t)CP_TREE_MAX_CELLS
            || tree->cells[at].level >= tree->max_level) {
            return false;
        }
        divide(tree, at);
        used--;
    }
    return (bool)(used == 0U);
}

static uint32_t point_number(const CpTree *tree, int64_t x, int64_t y)
{
    const uint32_t leaf = cp_tree_find(tree, x, y);
    if (leaf == CP_TREE_NONE) {
        return CP_TREE_NONE;
    }
    const bool left = (bool)(x == tree->cells[leaf].x);
    const bool bottom = (bool)(y == tree->cells[leaf].y);
    uint32_t kind = (uint32_t)POINT_CENTRE;
    if (left && bottom) {
        kind = (uint32_t)POINT_CORNER;
    } else if (left) {
        kind = (uint32_t)POINT_LEFT;
    } else if (bottom) {
        kind = (uint32_t)POINT_BOTTOM;
    }
    return leaf * (uint32_t)CP_TREE_POINTS + kind;
}

static void connect_leaf(CpTree *tree, uint32_t leaf)
{
    CpTreeCell *cell = &tree->cells[leaf];
    const int64_t size = cp_tree_size(tree, leaf);
    for (uint32_t side = 0U; side < (uint32_t)CP_TREE_SIDES; ++side) {
        uint32_t across = find_across(tree, leaf, side);
        if (across != CP_TREE_NONE && tree->cells[across].level > cell->level) {
            across = tree->cells[across].parent;
        }
        cell->beside[side] = across;
    }
    cell->point[0] = point_number(tree, cell->x, cell->y);
    cell->point[1] = point_number(tree, cell->x + size, cell->y);
    cell->point[2] = point_number(tree, cell->x + size, cell->y + size);
    cell->point[3] = point_number(tree, cell->x, cell->y + size);
}

void cp_tree_connect(CpTree *tree)
{
    for (uint32_t i = 0U; tree != NULL && i < tree->count; ++i) {
        if (cp_tree_leaf(tree, i)) {
            connect_leaf(tree, i);
        }
    }
}

bool cp_tree_divided(const CpTree *tree, uint32_t cell, uint32_t side)
{
    const uint32_t across = tree->cells[cell].beside[side];
    return (bool)(across != CP_TREE_NONE && !cp_tree_leaf(tree, across));
}

uint32_t cp_tree_middle(const CpTree *tree, uint32_t cell, uint32_t side) // NOLINT(bugprone-easily-swappable-parameters)
{
    const int64_t x = tree->cells[cell].x;
    const int64_t y = tree->cells[cell].y;
    const int64_t size = cp_tree_size(tree, cell);
    switch (side) {
    case 0U:
        return point_number(tree, x + size / 2, y);
    case 1U:
        return point_number(tree, x + size, y + size / 2);
    case 2U:
        return point_number(tree, x + size / 2, y + size);
    default:
        return point_number(tree, x, y + size / 2);
    }
}

uint32_t cp_tree_centre(uint32_t cell)
{
    return cell * (uint32_t)CP_TREE_POINTS + (uint32_t)POINT_CENTRE;
}
