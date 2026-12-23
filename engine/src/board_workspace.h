#ifndef COPPERLINE_BOARD_WORKSPACE_H
#define COPPERLINE_BOARD_WORKSPACE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "status.h"

enum {
    /* Free bytes after the board for one in-place edit. */
    CP_BOARD_EDIT_SLACK = 128,
    /* The largest number of free bytes that a caller can request. */
    CP_BOARD_MAX_EDIT = 16777216,
    /* Bytes for the index of a board without content. */
    CP_BOARD_INDEX_BASE = 1048576
};

/* The original bytes of one open board. This is the only heap allocation in
 * the engine: one allocation at open, sized from the file, and one release.
 * The board is at the start. The free bytes for edits follow it, up to
 * capacity. The memory of the index is after them. */
typedef struct {
    char *data;
    size_t capacity;
    size_t len;
    uint64_t hash;
    unsigned char *index;
    size_t index_size;
} CpBoardWorkspace;

bool cp_board_workspace_open(CpBoardWorkspace *workspace, const char *path,
                             CpError *error);
/* Open a board with memory for its index and with edit_bytes free bytes for
 * edits, from CP_BOARD_EDIT_SLACK to CP_BOARD_MAX_EDIT. A board near the size
 * limit gets less of both, because the allocation is never larger than the one
 * for a board of the largest size. Compare capacity with len before an edit. */
bool cp_board_workspace_open_indexed(CpBoardWorkspace *workspace, const char *path,
                                     size_t edit_bytes, CpError *error);
/* The start value of the FNV-1a hash in the reports. */
uint64_t cp_board_hash_start(void);
void cp_board_workspace_release(CpBoardWorkspace *workspace);

#endif
