#ifndef COPPERLINE_BOARD_COPY_H
#define COPPERLINE_BOARD_COPY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "board_workspace.h"
#include "cp_limits.h"
#include "status.h"

/* Bytes that differ between the source file and the board in memory. start is a
 * position in the source file. All fields are zero for a copy without an
 * edit. */
typedef struct {
    size_t start;
    size_t old_len;
    size_t new_len;
} CpBoardChange;

typedef struct {
    const char *source_path;
    const char *copy_path;
    const CpBoardWorkspace *board;
    uint64_t source_hash;
    CpBoardChange change;
} CpBoardCopyRequest;

/* Write the board in memory to a new file. The copy is written to a private
 * directory, read back, and moved to its name only when every byte is correct
 * and the source file did not change. An existing file is never replaced.
 * out_path receives the complete path of the copy. */
bool cp_board_copy_write(const CpBoardCopyRequest *request,
                         char out_path[CP_PATH_CAP], CpError *error);

/* The same for a batch of edits. The changes are in the order of the file and
 * do not overlap. They are used in place of the change in the request. */
bool cp_board_copy_write_batch(const CpBoardCopyRequest *request,
                               const CpBoardChange *changes, size_t count,
                               char out_path[CP_PATH_CAP], CpError *error);

#endif
