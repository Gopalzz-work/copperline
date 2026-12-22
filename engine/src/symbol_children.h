#ifndef COPPERLINE_SYMBOL_CHILDREN_H
#define COPPERLINE_SYMBOL_CHILDREN_H

#include <stdbool.h>
#include <stddef.h>
#include "sexpr_walk.h"

/* The groups directly below one symbol definition, in file order. */

enum { CP_CHILDREN_MAX = 8192 };

/* start and end are offsets in the complete text. name is the name of a
 * property or of a nested symbol, and name_end is the offset after it. empty is
 * true for a property with an empty value. */
typedef struct {
    char word[CP_WALK_WORD_CAP];
    char name[CP_LIB_ID_CAP + 16];
    size_t start;
    size_t end;
    size_t name_end;
    bool empty;
} CpSymbolChild;

typedef struct {
    CpSexprReader reader;
    const char *text;
    size_t base;
} CpSymbolChildren;

/* Open the definition from start to end of the text. */
bool cp_children_open(CpSymbolChildren *c, const char *text, size_t start,
                      size_t end);
/* CP_KLIB_END is the end of the definition. */
CpKlibStatus cp_children_next(CpSymbolChildren *c, CpSymbolChild *child);
/* The text of a nested name after the name of its owner: _1_1 of NAME_1_1. */
const char *cp_children_unit_suffix(const char *name);

#endif
