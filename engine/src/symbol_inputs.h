#ifndef COPPERLINE_SYMBOL_INPUTS_H
#define COPPERLINE_SYMBOL_INPUTS_H

#include <stdint.h>
#include "project_inputs.h"
#include "sexpr_walk.h"

/* The inputs from a symbol definition of a sheet.
 *
 * A new save by KiCad changes the form of a definition, but not these values: the
 * order of its members, a statement with its usual value, an empty field, the
 * place of the word hide, and "~" for an empty text. */
typedef struct {
    /* The hash of the name. */
    uint64_t name;
    /* All units, and the unit, the number, the name and the type of each pin. */
    uint64_t pins;
    /* The footprint filters. */
    uint64_t filters;
    /* The complete definition. */
    uint64_t all;
    /* The texts that are not fields. */
    CpTextInputs texts;
} CpSymbolInputs;

/* The reader is after the keyword of the definition, and then after the
 * definition. scratch is for its name. */
CpKlibStatus cp_symbol_inputs_read(const CpProjectInputs *project,
                                   CpSexprReader *reader, CpSymbolInputs *out,
                                   char *scratch, size_t cap);

#endif
