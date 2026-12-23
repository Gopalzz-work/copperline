#ifndef COPPERLINE_BOARD_REPORT_H
#define COPPERLINE_BOARD_REPORT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include "board.h"
#include "board_edit.h"

/* The facts of one board command. info is empty until the board was read. */
typedef struct {
    const char *path;
    bool opened;
    size_t bytes;
    uint64_t hash;
    CpBoardInfo info;
    CpError error;
    bool copied;
    char copy_path[CP_PATH_CAP];
    size_t copy_bytes;
    uint64_t copy_hash;
    bool edited;
    const char *uuid;
    CpBoardTrack before;
    CpBoardTrack after;
} CpBoardResult;

bool cp_board_inspect_report(const CpBoardResult *result, FILE *out);
bool cp_board_copy_report(const CpBoardResult *result, FILE *out);

#endif
