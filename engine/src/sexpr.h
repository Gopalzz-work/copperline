#ifndef COPPERLINE_SEXPR_H
#define COPPERLINE_SEXPR_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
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
    char name[CP_TEXT_CAP];
    char file[CP_SHEET_FILE_CAP];
    char uuid[CP_UUID_CAP];
    char page[16];
} ParsedChildSheet;

typedef struct {
    char reference[CP_TEXT_CAP];
    char value[CP_TEXT_CAP];
    char library_id[CP_SHEET_ID_CAP];
    char footprint[CP_FOOTPRINT_CAP];
    char uuid[CP_UUID_CAP];
    unsigned unit;
} ParsedPart;

typedef struct {
    CpLabelKind kind;
    char name[CP_TEXT_CAP];
} ParsedLabel;

typedef enum {
    CP_EDIT_FOUND = 0,
    CP_EDIT_NOT_FOUND = 1,
    CP_EDIT_AMBIGUOUS = 2,
    CP_EDIT_MISSING_FIELD = 3,
    CP_EDIT_LIMIT = 4,
    CP_EDIT_ERROR = 5
} CpEditStatus;

typedef struct {
    size_t content_start;
    size_t content_end;
    char old_value[CP_TEXT_CAP];
} CpEditSpan;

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
    /* Wires, buses, bus entries, connection dots and no-connect marks. The sum
     * of one hash for each item does not depend on their order in the file or
     * on the form of a number. cp_sheet_parse sets both members. */
    uint64_t connection_hash;
    size_t connection_count;
} SheetParseResult;

typedef enum {
    CP_SEXPR_TOKEN_EOF = 0,
    CP_SEXPR_TOKEN_OPEN = 1,
    CP_SEXPR_TOKEN_CLOSE = 2,
    CP_SEXPR_TOKEN_ATOM = 3,
    CP_SEXPR_TOKEN_STRING = 4
} CpSexprTokenKind;

typedef struct {
    CpSexprTokenKind kind;
    size_t start;
    size_t len;
} CpSexprToken;

/* Token reader for library files. It uses the same tokenizer as the sheet
 * parser. The caller sets the token budget, because a stock symbol library
 * has more tokens than a sheet. depth is the depth after the last token. */
typedef struct {
    const char *text;
    size_t len;
    size_t pos;
    size_t tokens;
    size_t max_tokens;
    unsigned depth;
    CpSexprStatus error;
} CpSexprReader;

bool cp_sexpr_reader_init(CpSexprReader *reader, const char *text, size_t len,
                          size_t max_tokens);
/* Return false and keep reader->error on malformed text or a spent budget.
 * The end of the text gives CP_SEXPR_TOKEN_EOF; the caller checks depth. */
bool cp_sexpr_reader_next(CpSexprReader *reader, CpSexprToken *token);
bool cp_sexpr_token_is(const CpSexprReader *reader, const CpSexprToken *token,
                       const char *word);
/* Decode a string token to UTF-8. CP_SEXPR_LIMIT leaves out empty. */
CpSexprStatus cp_sexpr_token_text(const CpSexprReader *reader,
                                  const CpSexprToken *token, char *out,
                                  size_t cap);

/* Append new child sheets, parts and net labels to the caller-owned arrays.
 * The caller checks child_count limits when appending sheets to the inventory. */
CpSexprStatus cp_sheet_parse(const char *text, size_t len, const char *symbol_prefix,
    SheetParseResult *result);

/* Read only the root version and uuid, before the full parse of the root sheet. */
CpSexprStatus cp_sheet_header(const char *text, size_t len, unsigned *version,
    char uuid[CP_UUID_CAP]);

/* Find the unique Value property span of a placed symbol for the reference on
 * this sheet instance path. All other bytes stay untouched. */
CpEditStatus cp_sheet_find_value(const char *text, size_t len,
    const char *sheet_path, const char *reference, CpEditSpan *span,
    CpSexprStatus *sexpr_status);

/* Read the reference of the symbol with its Value content at value_start, as
 * seen from another instance path of the same sheet file. */
CpEditStatus cp_sheet_value_reference(const char *text, size_t len,
    const char *sheet_path, size_t value_start, char reference[CP_TEXT_CAP],
    CpSexprStatus *sexpr_status);

/* Replace the span content in place with the escaped new value. */
/* Write the text that KiCad writes for one byte of a string: an escape for a
 * double quote, a backslash, a line feed and a carriage return, or the same
 * byte. Return true for an escape. */
bool cp_sheet_escape_char(char value, char out[3]);
CpEditStatus cp_sheet_replace_value(char *buffer, size_t cap, size_t len,
    const CpEditSpan *span, const char *new_value, size_t *new_len);

#endif
