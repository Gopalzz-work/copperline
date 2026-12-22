#ifndef COPPERLINE_SHEET_MARKS_H
#define COPPERLINE_SHEET_MARKS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "sexpr_walk.h"
#include "snapshot_compare.h"

/* The placed objects of one sheet file with their positions, and each UUID of
 * the file. A new save must keep all of them. */
enum {
    CP_MARKS_MAX = 65536,
    CP_MARKS_MAX_IDS = 262144,
    CP_MARKS_TEXT_BYTES = 16777216,
    CP_MARKS_TEXT_CAP = 1024
};

typedef enum {
    CP_MARK_SYMBOL = 0,
    CP_MARK_LABEL = 1,
    CP_MARK_GLOBAL_LABEL = 2,
    CP_MARK_PORT = 3,
    CP_MARK_DIRECTIVE = 4,
    CP_MARK_SHEET = 5,
    CP_MARK_SHEET_PIN = 6,
    CP_MARK_JUNCTION = 7,
    CP_MARK_NO_CONNECT = 8,
    CP_MARK_BUS_ENTRY = 9,
    CP_MARK_WIRE = 10,
    CP_MARK_BUS = 11,
    CP_MARK_TEXT = 12,
    CP_MARK_COUNT = 13
} CpMarkKind;

/* Lengths are in nanometres. x2 and y2 are the end of a wire or the size of a
 * sheet or a bus entry. angle has the scale of a length. */
typedef struct {
    CpMarkKind kind;
    size_t uuid;
    size_t text;
    int64_t x;
    int64_t y;
    int64_t x2;
    int64_t y2;
    int64_t angle;
    char mirror;
    unsigned unit;
} CpMark;

typedef struct {
    CpMark marks[CP_MARKS_MAX];
    size_t count;
    size_t ids[CP_MARKS_MAX_IDS];
    size_t id_count;
    char text[CP_MARKS_TEXT_BYTES];
    size_t text_used;
    CpSexprReader reader;
    size_t order[CP_MARKS_MAX];
    size_t id_order[CP_MARKS_MAX_IDS];
} CpMarks;

/* Read the text of a sheet in any format with S-expressions. */
CpKlibStatus cp_marks_read(CpMarks *marks, const char *text, size_t length);
/* Record each UUID that is malformed or that occurs two times. */
void cp_marks_check(const CpMarks *marks, const char *file,
                    CpComparison *comparison);
/* True when the file has this UUID. */
bool cp_marks_has_id(const CpMarks *marks, const char *uuid);
/* Record each object and each UUID that is not equal in both files. */
void cp_marks_compare(const CpMarks *left, const CpMarks *right,
                      const char *file, CpComparison *comparison);

#endif
