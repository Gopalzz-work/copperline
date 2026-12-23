#ifndef COPPERLINE_BOARD_REPORT_H
#define COPPERLINE_BOARD_REPORT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "board.h"
#include "board_edit.h"
#include "board_json.h"
#include "refusal.h"
#include "sink.h"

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
    /* The names for an error. The report adds the file if it is NULL. table has
     * the rules for the errors, or it is NULL for those of the board. */
    CpRefusalFacts refusal;
    const CpRefusalTable *table;
    /* The command did its work, but the board does not pass the check. */
    bool rejected;
} CpBoardResult;

typedef struct {
    const char *schema;
    const char *operation;
} CpBoardHeading;

/* Write the start of a report: the schema, the board and the error. Return
 * true when there is no error. The caller closes the document. */
bool cp_board_report_heading(CpBoardJson *json, const CpBoardHeading *heading,
                             const CpBoardResult *result);
bool cp_board_inspect_report(const CpBoardResult *result, CpSink *out);
bool cp_board_copy_report(const CpBoardResult *result, CpSink *out);

#endif
