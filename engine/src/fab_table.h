#ifndef COPPERLINE_FAB_TABLE_H
#define COPPERLINE_FAB_TABLE_H

#include <stdbool.h>
#include <stddef.h>

enum {
    CP_FAB_MAX_COLUMNS = 32,
    CP_FAB_CELL_CAP = 512
};

/* One row of a CSV table. */
typedef struct {
    char cells[CP_FAB_MAX_COLUMNS][CP_FAB_CELL_CAP];
    size_t count;
} CpFabRow;

typedef enum {
    CP_FAB_ROW_OK = 0,
    CP_FAB_ROW_END = 1,
    CP_FAB_ROW_BAD = 2
} CpFabRowStatus;

typedef struct {
    const char *text;
    size_t len;
    size_t pos;
    size_t line;
} CpFabTable;

void cp_fab_table_init(CpFabTable *table, const char *text, size_t len);
/* Read the next row that is not empty. A quote that is not closed, a cell that
 * is too long and too many columns give CP_FAB_ROW_BAD. */
CpFabRowStatus cp_fab_table_next(CpFabTable *table, CpFabRow *row);
/* The reason of CP_FAB_ROW_BAD. */
const char *cp_fab_row_problem(const CpFabTable *table);
/* The column with one of two names, or CP_FAB_MAX_COLUMNS. */
size_t cp_fab_column(const CpFabRow *header, const char *name, const char *other);

#endif
