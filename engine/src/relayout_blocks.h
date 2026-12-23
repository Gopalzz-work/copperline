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
    /* The space between two blocks, and the limit for a heading above one. */
    CP_BLOCK_GAP = 5080000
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
    CP_ROLE_CONNECTOR = 0,
    CP_ROLE_CHANNEL = 1,
    CP_ROLE_DEVICE = 2,
    CP_ROLE_BYPASS = 3,
    CP_ROLE_BIAS = 4,
    CP_ROLE_OTHER = 5,
    CP_ROLE_FLAG = 6,
    CP_ROLE_TEST_POINT = 7,
    CP_ROLE_COUNT = 8
} CpBlockRole;

/* first and count are a range of member, and area_first and area_count are a
 * range of areas. box is the place in the source after the added space. name
 * and unit are of the symbol that gives the block its role. */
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
    int64_t reference_y;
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
/* Add grid steps in each block that is not locked until no text covers another
 * element. Then set the area of each block. */
bool cp_blocks_space(CpBlocks *b);
/* Put each block that is not locked on the page of the sheet. */
bool cp_blocks_place(CpBlocks *b);
/* Compare the finished sheet with the drawing rules. */
bool cp_blocks_check(const CpBlocks *b);

/* Shared steps. */
CpSchemBox cp_block_area_box(const CpBlocks *b, const CpBlockArea *area);
CpSchemBox cp_block_core_box(const CpBlocks *b, size_t element);
bool cp_block_overlap(const CpBlocks *b, const CpBlockArea *left,
                      const CpBlockArea *right);
/* The name of an element for a person. */
const char *cp_block_name(const CpBlocks *b, size_t element);
bool cp_block_covered(const CpBlocks *b, size_t element, size_t other);

#endif
