#ifndef COPPERLINE_BOARD_INDEX_HELPERS_H
#define COPPERLINE_BOARD_INDEX_HELPERS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "../src/board_index.h"

enum {
    /* The panel of the speed limits in the Phase 2 specification. */
    PANEL_PARTS = 500,
    PANEL_PADS = 2000,
    PANEL_NETS = 500,
    PANEL_CAP = 8388608
};

/* Write the four-layer panel. Return its length, or 0 if out is too small. */
size_t panel_write(char *out, size_t cap);

bool file_write(const char *path, const char *text, size_t len);

/* Compare every record of two indexes. Return the name of the first table with
 * a difference, or NULL. */
const char *index_difference(const CpBoardIndex *left, const CpBoardIndex *right);

/* A repeatable sequence of numbers. */
uint32_t next_random(uint32_t *state, uint32_t limit);

/* Replace bytes of the board in memory. text must not be in the workspace.
 * Return false if there is no space. */
bool board_replace(CpBoardWorkspace *board, const CpBoardChange *change, const char *text);

#endif
