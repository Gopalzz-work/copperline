#ifndef COPPERLINE_RELAYOUT_BLOCKS_H
#define COPPERLINE_RELAYOUT_BLOCKS_H

#include "relayout_map.h"
#include "sheet_read.h"

/* The blocks of an existing sheet. A block has all elements that touch each
 * other: symbols, child sheets, wires, labels and marks. It moves as one piece,
 * so no connection changes. */
enum {
    CP_BLOCK_MAX_AREAS = 16384,
    CP_BLOCK_MAX_POINTS = 32768,
    CP_BLOCK_MAX_STEPS = 8192,
    CP_BLOCK_GRID = 1270000,
    /* The space between two blocks. */
    CP_BLOCK_GAP = 5080000,
    /* The limit from a heading to the block below it. */
    CP_BLOCK_HEADING = 10160000,
    /* The limit from one block of a group to the next. */
    CP_BLOCK_NEAR = 20320000,
    CP_BLOCK_MAX_HEADINGS = 256,
    /* Wires less than one grid step from one point. */
    CP_BLOCK_MAX_NEAR = 64,
    /* The parts of a block that one command can place alone. */
    CP_BLOCK_MAX_PARTS = 25
};

typedef enum {
    CP_AREA_BODY = 0,
    CP_AREA_PIN = 1,
    CP_AREA_TEXT = 2,
    CP_AREA_WIRE = 3,
    CP_AREA_MARK = 4
} CpBlockAreaKind;

/* box is the place in the source. */
typedef struct {
    CpSchemBox box;
    size_t element;
    CpBlockAreaKind kind;
} CpBlockArea;

/* The order of the groups on the page. */
typedef enum {
    CP_ROLE_INTERFACE = 0,
    CP_ROLE_CONNECTOR = 1,
    CP_ROLE_CHANNEL = 2,
    CP_ROLE_DEVICE = 3,
    CP_ROLE_BYPASS = 4,
    CP_ROLE_BIAS = 5,
    CP_ROLE_OTHER = 6,
    CP_ROLE_FLAG = 7,
    CP_ROLE_TEST_POINT = 8,
    CP_ROLE_COUNT = 9
} CpBlockRole;

/* first and count are a range of member, and area_first and area_count are a
 * range of areas. box is the place in the source after the added space. name
 * and unit are of the symbol that gives the block its role. corner is the left
 * upper corner of the parts without their texts, so it is at the same place in
 * equal blocks. reach is the box with the space for the longest texts of all
 * equal blocks.
 *
 * group is the block directly below the heading of the group, or CP_SCHEM_NONE.
 * In that block, titled is true and title is the area of the heading. */
typedef struct {
    size_t first;
    size_t count;
    size_t area_first;
    size_t area_count;
    CpSchemBox box;
    CpBlockRole role;
    char name[CP_NAME_CAP];
    unsigned unit;
    uint64_t signature;
    CpMovePoint corner;
    CpSchemBox reach;
    int group;
    CpSchemBox title;
    bool titled;
    bool locked;
    bool stretched;
} CpBlock;

typedef struct {
    CpMovePoint at;
    size_t element;
} CpBlockPoint;

/* block is the block of each element, or CP_SCHEM_NONE for a free text.
 * heading is true for a text that moves with a block. core is the part of an
 * element that is rigid: a body with its pins, a frame or one point. */
typedef struct {
    CpReadProject *project;
    const CpReadSheet *file;
    CpMoveMap *map;
    CpSchemError *error;
    CpSchemBox core[CP_MOVE_MAX_ELEMENTS];
    size_t parent[CP_MOVE_MAX_ELEMENTS];
    int block[CP_MOVE_MAX_ELEMENTS];
    bool heading[CP_MOVE_MAX_ELEMENTS];
    size_t member[CP_MOVE_MAX_ELEMENTS];
    CpBlock blocks[CP_MOVE_MAX_ELEMENTS];
    size_t block_count;
    /* The blocks that are not locked, in their order on the page. */
    size_t order[CP_MOVE_MAX_ELEMENTS];
    size_t order_count;
    CpBlockArea areas[CP_BLOCK_MAX_AREAS];
    size_t area_count;
    CpBlockPoint points[CP_BLOCK_MAX_POINTS];
    size_t point_count;
    bool supply[CP_READ_MAX_NODES];
    size_t steps;
} CpBlocks;

/* Find the blocks. project, file, map and error are set. The map and the
 * reader must describe the same text. */
bool cp_blocks_find(CpBlocks *b);
/* Lock the block of the element with this identifier. */
bool cp_blocks_lock(CpBlocks *b, const char *uuid);
/* Lock each block that is not in the group of the part with this reference. The
 * group has at most CP_BLOCK_MAX_PARTS parts. */
bool cp_blocks_only(CpBlocks *b, const char *reference);
/* Add grid steps in each block that is not locked until no text covers another
 * element. Then set the area of each block. */
bool cp_blocks_space(CpBlocks *b);
/* Find the role and the group of each block, and the order of the blocks. */
bool cp_blocks_group(CpBlocks *b);
/* Put each block that is not locked on the page of the sheet. */
bool cp_blocks_place(CpBlocks *b);
/* Compare the finished sheet with the drawing rules. */
bool cp_blocks_check(const CpBlocks *b);

/* Shared steps. */
/* The rest of a division by a positive step, also below zero. */
int64_t cp_block_rest(int64_t value, int64_t step);
/* The box around both. A box with right below left has no area. */
CpSchemBox cp_block_joined(const CpSchemBox *a, const CpSchemBox *b);
CpSchemBox cp_block_area_box(const CpBlocks *b, const CpBlockArea *area);
/* The place of a connection point after the change. */
CpMovePoint cp_block_point(const CpBlocks *b, size_t index);
CpSchemBox cp_block_core_box(const CpBlocks *b, size_t element);
bool cp_block_overlap(const CpBlocks *b, const CpBlockArea *left,
                      const CpBlockArea *right);
/* Find the signature, the corner and the reach of each block. */
void cp_blocks_measure(CpBlocks *b);
/* Blocks of one group with the same parts at the same distances and at the same
 * place in a grid step. */
bool cp_block_equal(const CpBlock *one, const CpBlock *two);
/* The name of an element for a person. */
const char *cp_block_name(const CpBlocks *b, size_t element);
bool cp_block_covered(const CpBlocks *b, size_t element, size_t other);

#endif
