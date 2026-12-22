#ifndef COPPERLINE_BOARD_H
#define COPPERLINE_BOARD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "board_format.h"
#include "cp_limits.h"
#include "status.h"

/* Budgets of the board reader. Keep these values in sync with
 * docs/kicad-board-format.md. */
enum {
    CP_BOARD_MAX_BYTES = 268435456,
    CP_BOARD_MAX_DEPTH = 64,
    CP_BOARD_MAX_UNKNOWN = 32,
    CP_BOARD_PATH_CAP = 256
};

/* The kind of one item in an item list. */
typedef enum {
    CP_BOARD_UNKNOWN_LIST = 0,
    CP_BOARD_UNKNOWN_WORD = 1,
    CP_BOARD_UNKNOWN_VALUE = 2
} CpBoardUnknownKind;

/* One distinct item, with its first position. A list without a name has the
 * name "*none" in the path. */
typedef struct {
    CpBoardUnknownKind kind;
    char path[CP_BOARD_PATH_CAP];
    size_t line;
    size_t column;
    size_t count;
} CpBoardUnknown;

/* A bounded list of distinct items, with the total number of all items. */
typedef struct {
    CpBoardUnknown items[CP_BOARD_MAX_UNKNOWN];
    size_t listed;
    size_t total;
    bool truncated;
} CpBoardItemList;

/* One object that a query found by its UUID. start and end cover the list with
 * its parentheses. depth is 2 for a child of the board. */
typedef struct {
    size_t matches;
    size_t start;
    size_t end;
    size_t depth;
    char type[CP_NAME_CAP];
} CpBoardObject;

/* Facts of one complete read. format is NULL when the board format is not
 * supported. The board is valid only when cp_board_read returns true. */
typedef struct {
    const CpBoardFormat *format;
    bool has_number;
    uint32_t number;
    char generator[CP_NAME_CAP];
    char generator_version[CP_VERSION_CAP];
    bool read_only;
    size_t line;
    size_t column;
    size_t depth;
    size_t counts[CP_BOARD_MAX_COUNTS];
    /* Items that the format does not define. */
    CpBoardItemList unknown;
    /* Lists that KiCad skips: only a legacy rule for every name accepts them. */
    CpBoardItemList skipped;
    CpBoardObject object;
} CpBoardInfo;

/* Optional requests to the reader. uuid selects one object. seen has one byte
 * for each entry of the format and records the entries that the board uses. */
typedef struct {
    const char *uuid;
    unsigned char *seen;
    size_t seen_count;
} CpBoardQuery;

void cp_board_info_init(CpBoardInfo *info);

/* Check the complete board against the grammar of its own format. Return true
 * only for a complete board without unknown items. query can be NULL. */
bool cp_board_read(const char *text, size_t len, const CpBoardQuery *query,
                   CpBoardInfo *info, CpError *error);

#endif
