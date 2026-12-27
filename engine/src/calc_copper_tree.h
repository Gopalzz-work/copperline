#ifndef COPPERLINE_CALC_COPPER_TREE_H
#define COPPERLINE_CALC_COPPER_TREE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* A square that is divided into smaller squares where the copper needs it. The
 * same squares apply to all layers. A cell has 4 children or none. The sizes of
 * two leaves with a common side differ by at most a factor of 2.
 *
 *   corner 3 --side 2-- corner 2     The children have the numbers of the
 *      |                   |         corners. y increases from side 0 to
 *    side 3             side 1       side 2.
 *      |                   |
 *   corner 0 --side 0-- corner 1                                          */

enum {
    CP_TREE_MAX_CELLS = 131072,
    CP_TREE_MAX_LEVEL = 24,
    CP_TREE_SIDES = 4,
    CP_TREE_POINTS = 4 /* Point numbers for each cell. */
};

#define CP_TREE_NONE UINT32_MAX

/* The masks have one bit for each layer. */
typedef struct {
    int32_t x; /* Corner 0. */
    int32_t y;
    uint32_t parent;
    uint32_t child; /* The first of 4 cells, or CP_TREE_NONE. */
    uint32_t beside[CP_TREE_SIDES]; /* The cell across a side: not smaller than
                                     this cell, or CP_TREE_NONE. */
    uint32_t point[CP_TREE_SIDES]; /* The number of the point at a corner. */
    uint64_t inside; /* The full cell is copper. */
    uint64_t touch;  /* There can be copper in the cell. */
    uint64_t open;   /* Not yet compared with the copper. */
    uint32_t stamp;
    uint8_t level;
} CpTreeCell;

typedef struct {
    CpTreeCell cells[CP_TREE_MAX_CELLS];
    uint32_t count;
    int32_t size; /* Of the full square, in nanometres. */
    uint8_t max_level; /* A smaller cell has no exact middle. */
} CpTree;

/* Start with one cell. The factors of 2 in its size limit the levels. */
void cp_tree_start(CpTree *tree, int32_t x, int32_t y, int32_t size);
int32_t cp_tree_size(const CpTree *tree, uint32_t cell);
bool cp_tree_leaf(const CpTree *tree, uint32_t cell);
/* The leaf that contains a point, or CP_TREE_NONE. A point on a side belongs to
 * the cell with the higher coordinates. */
uint32_t cp_tree_find(const CpTree *tree, int64_t x, int64_t y);
/* Divide a leaf, and its larger neighbours first. False if there is no room. */
bool cp_tree_split(CpTree *tree, uint32_t cell);
/* Find the neighbours and point numbers of all leaves again after a change. */
void cp_tree_connect(CpTree *tree);
/* True if the neighbours across a side are smaller. */
bool cp_tree_divided(const CpTree *tree, uint32_t cell, uint32_t side);
/* The number of the point in the middle of a divided side. */
uint32_t cp_tree_middle(const CpTree *tree, uint32_t cell, uint32_t side);
/* The number of the point in the middle of a cell. */
uint32_t cp_tree_centre(uint32_t cell);

#endif
