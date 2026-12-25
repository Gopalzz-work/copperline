#ifndef COPPERLINE_UPGRADE_LIBRARIES_H
#define COPPERLINE_UPGRADE_LIBRARIES_H

#include <stdbool.h>
#include <stddef.h>
#include "board_proof_run.h"
#include "cp_limits.h"

enum { CP_UPGRADE_LIBRARIES_SHOWN = 64 };

/* The footprints of a board that one KiCad build cannot find in its libraries.
 * KiCad does not say this if the project ignores the check. known is false if
 * the board, a name or the library table cannot be read, or if the list is
 * full. */
typedef struct {
    char missing[CP_UPGRADE_LIBRARIES_SHOWN][CP_FOOTPRINT_CAP];
    size_t count;
    bool known;
} CpUpgradeLibraries;

/* Look for the footprints of a board after its proof. The run has the installed
 * libraries and the directory of the project. This reads files only. */
void cp_upgrade_libraries_read(const char *board, CpProofRun *run,
                               CpUpgradeLibraries *out);
bool cp_upgrade_libraries_miss(const CpUpgradeLibraries *libraries,
                               const char *footprint);

#endif
