#ifndef COPPERLINE_SCHEM_WRITE_H
#define COPPERLINE_SCHEM_WRITE_H

#include <stdbool.h>
#include <stddef.h>
#include "schem_layout.h"
#include "toolchain.h"

/* Write the files of a generated project as text. Each file has line feeds
 * only. The order of the elements is the order that KiCad 10 writes. */
bool cp_write_sheet(const CpSchematic *design, size_t sheet,
                    const CpLayout *layout, CpText *out, CpSchemError *error);
bool cp_write_project(const CpSchematic *design, CpText *out);
/* The project library table with one relative path. */
bool cp_write_table(CpText *out);
bool cp_write_toolchain(const CpCandidate *toolchain, CpText *out);
/* The UUID of one placed unit. component must be a component of the first
 * instance of its sheet: each instance of the sheet has the same symbols. */
bool cp_write_unit_uuid(const CpSchematic *design, size_t component,
                        unsigned unit, char out[CP_UUID_CAP]);
/* The path of one instance: the identifiers from the root sheet, for example
 * /ROOT/CHILD. */
bool cp_write_instance_path(const CpSchematic *design, size_t instance,
                            char out[CP_INSTANCE_CAP]);
/* The number in #FLG of a power flag. */
unsigned cp_write_flag_number(const CpSchematic *design, size_t instance,
                              size_t net);

#endif
