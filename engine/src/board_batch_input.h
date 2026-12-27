#ifndef COPPERLINE_BOARD_BATCH_INPUT_H
#define COPPERLINE_BOARD_BATCH_INPUT_H

#include <stdbool.h>
#include <stddef.h>
#include "board_batch.h"
#include "cp_limits.h"
#include "json_pull.h"
#include "kicad_library.h"

/* The edits of a batch as JSON. One text has one edit, or a list of edits:
 *
 *     {"edit": "move", "uuid": "...", "by_nm": [1000000, 0]}
 *
 * docs/board-edits.md has each edit with its members. A member that the edit does
 * not have is an error, so that no part of a request is ignored. */
enum {
    CP_EDIT_INPUT_BYTES = 8388608,
    CP_EDIT_INPUT_POINTS = 262144,
    /* The library names and texts of replaced footprints have their own space. */
    CP_EDIT_LIBRARY_BYTES = 16777216
};

/* The structure is large: give it static storage. */
typedef struct {
    CpBoardOp edits[CP_BATCH_MAX_EDITS];
    CpObjectSpec specs[CP_BATCH_MAX_EDITS];
    size_t count;
    CpBoardPoint points[CP_EDIT_INPUT_POINTS];
    size_t point_count;
    /* The texts of all edits, each with a null byte. */
    char text[CP_EDIT_INPUT_BYTES];
    size_t text_len;
    char library[CP_EDIT_LIBRARY_BYTES];
    size_t library_len;
    /* The libraries of the KiCad installation. */
    CpKlibTable table;
    CpJsonPull pull;
    /* After an error: the number of the edit from 0, and the member and value that
     * are wrong. They can be empty. */
    size_t failed;
    char member[CP_NAME_CAP];
    char value[CP_NAME_CAP];
} CpEditInput;

void cp_edit_input_init(CpEditInput *input);
/* Add the edits of one text after those that are there. The text can go away
 * after the call. */
bool cp_edit_input_add(CpEditInput *input, const char *text, size_t len, CpError *error);

/* Read the footprints that the edits name as "Library:Name". The library is the one
 * that the fp-lib-table of the project names, or else one of the KiCad installation
 * at share. A library of the project must be in the directory of the project. */
bool cp_edit_input_footprints(CpEditInput *input, const char *project, const char *share,
                              CpError *error);

#endif
