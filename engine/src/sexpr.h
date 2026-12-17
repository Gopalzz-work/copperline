#ifndef COPPERLINE_SEXPR_H
#define COPPERLINE_SEXPR_H

#include <stdbool.h>
#include <stddef.h>
#include "cp_limits.h"

typedef enum {
    CP_SEXPR_OK = 0,
    CP_SEXPR_MALFORMED = 1,
    CP_SEXPR_DEPTH = 2,
    CP_SEXPR_TOKENS = 3,
    CP_SEXPR_FIELD = 4,
    CP_SEXPR_LIMIT = 5
} CpSexprStatus;

typedef enum {
    CP_LABEL_LOCAL = 0,
    CP_LABEL_GLOBAL = 1,
    CP_LABEL_HIERARCHICAL = 2,
    CP_LABEL_POWER = 3
} CpLabelKind;

typedef struct {
    char name[CP_NAME_CAP];
    char file[CP_SHEET_FILE_CAP];
    char uuid[CP_UUID_CAP];
    char page[16];
} ParsedChildSheet;

typedef struct {
    char reference[CP_NAME_CAP];
    char value[CP_NAME_CAP];
    char library_id[CP_LIB_ID_CAP];
    char footprint[CP_FOOTPRINT_CAP];
    char uuid[CP_UUID_CAP];
    unsigned unit;
} ParsedPart;

typedef struct {
    CpLabelKind kind;
    char name[CP_NAME_CAP];
} ParsedLabel;

typedef struct {
    unsigned version;
    char uuid[CP_UUID_CAP];
    ParsedChildSheet *children;
    size_t child_count;
    size_t child_cap;
    ParsedPart *parts;
    size_t part_count;
    size_t part_cap;
    ParsedLabel *labels;
    size_t label_count;
    size_t label_cap;
} SheetParseResult;

/* Append new child sheets, parts and net labels to the caller-owned arrays.
 * The caller checks child_count limits when appending sheets to the inventory. */
CpSexprStatus cp_sheet_parse(const char *text, size_t len, const char *symbol_prefix,
    SheetParseResult *result);

/* Read only the root version and uuid, before the full parse of the root sheet. */
CpSexprStatus cp_sheet_header(const char *text, size_t len, unsigned *version,
    char uuid[CP_UUID_CAP]);

#endif
