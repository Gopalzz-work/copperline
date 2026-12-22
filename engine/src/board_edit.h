#ifndef COPPERLINE_BOARD_EDIT_H
#define COPPERLINE_BOARD_EDIT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "board.h"
#include "board_number.h"
#include "board_workspace.h"

/* One track segment or arc, in integer nanometres. The width fields give the
 * byte range of the width number. */
typedef struct {
    int32_t start_x;
    int32_t start_y;
    int32_t end_x;
    int32_t end_y;
    int32_t width;
    size_t width_start;
    size_t width_end;
} CpBoardTrack;

/* Replace the bytes from start to end - 1 with text, inside one object. */
typedef struct {
    size_t start;
    size_t end;
    const char *text;
} CpBoardEdit;

/* Read the track that a cp_board_read query found by its UUID. */
bool cp_board_track_read(const char *text, const CpBoardInfo *info,
                         CpBoardTrack *track, CpError *error);

/* Read a track width in millimetres. It must have the form that KiCad writes. */
bool cp_board_width_parse(const char *text, int32_t *nm, CpError *error);

/* Apply one edit to the object that before describes. The complete result is
 * read again. The edit is refused, and the workspace is not valid for a copy,
 * when the result has an unknown item, or when anything except the bytes
 * inside that object changes. after receives the facts of the result. */
bool cp_board_edit_apply(CpBoardWorkspace *workspace, const CpBoardEdit *edit,
                         const CpBoardQuery *query, const CpBoardInfo *before,
                         CpBoardInfo *after, CpError *error);

#endif
