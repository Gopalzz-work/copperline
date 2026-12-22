#ifndef COPPERLINE_SCHEM_DIFF_H
#define COPPERLINE_SCHEM_DIFF_H

#include <stdbool.h>
#include <stddef.h>
#include "kicad_library.h"

/* The differences of two symbol definitions, in words that a person can check:
 * one line for each field, pin property and statement. Graphics and text
 * layout have one line with two hashes. */

enum {
    CP_DIFF_ITEM_CAP = 96,
    CP_DIFF_VALUE_CAP = 160,
    CP_DIFF_LIST_CAP = 128
};

/* before or after is empty when that definition does not have the item. A long
 * value ends with "...". */
typedef struct {
    char item[CP_DIFF_ITEM_CAP];
    char before[CP_DIFF_VALUE_CAP];
    char after[CP_DIFF_VALUE_CAP];
} CpSymbolDifference;

/* count includes the differences that are not in the list. */
typedef struct {
    CpSymbolDifference items[CP_DIFF_LIST_CAP];
    size_t stored;
    size_t count;
} CpSymbolDifferences;

typedef struct {
    const char *text;
    size_t length;
} CpSymbolText;

/* Storage for the pins of both definitions. */
typedef struct {
    CpKlibSymbol before;
    CpKlibSymbol after;
    bool paired[CP_KLIB_MAX_PINS];
} CpDiffWork;

/* Return false for a definition that cannot be read. */
bool cp_symbol_differences(const CpSymbolText *before,
                           const CpSymbolText *after, CpDiffWork *work,
                           CpSymbolDifferences *out);

#endif
