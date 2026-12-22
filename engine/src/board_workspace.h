#ifndef COPPERLINE_BOARD_WORKSPACE_H
#define COPPERLINE_BOARD_WORKSPACE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "status.h"

enum {
    /* Free bytes after the board for one in-place edit. */
    CP_BOARD_EDIT_SLACK = 128
};

/* The start value of the FNV-1a hash in the reports. */
#define CP_BOARD_HASH_START 14695981039346656037ULL

/* The original bytes of one open board. This is the only heap allocation in
 * the engine: one allocation at open, sized from the file, and one release. */
typedef struct {
    char *data;
    size_t capacity;
    size_t len;
    uint64_t hash;
} CpBoardWorkspace;

bool cp_board_workspace_open(CpBoardWorkspace *workspace, const char *path,
                             CpError *error);
void cp_board_workspace_release(CpBoardWorkspace *workspace);

#endif
