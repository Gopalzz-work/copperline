#ifndef COPPERLINE_SCHEM_VERIFY_H
#define COPPERLINE_SCHEM_VERIFY_H

#include <stdbool.h>
#include <stddef.h>
#include "schem.h"
#include "sheet_read.h"

/* The number of objects that the comparison found equal. */
typedef struct {
    size_t instances;
    size_t components;
    size_t units;
    size_t pins;
    size_t nets;
    size_t open_pins;
    size_t no_connects;
    size_t power_flags;
    size_t definitions;
    size_t identifiers;
} CpSchemProof;

/* Compare the project that was read from the files with the design. The read
 * project must be connected. The first difference is an error of category
 * internal with the reason readback_mismatch. */
bool cp_schem_verify(const CpSchematic *design, CpReadProject *project,
                     CpSchemProof *proof, CpSchemError *error);

#endif
