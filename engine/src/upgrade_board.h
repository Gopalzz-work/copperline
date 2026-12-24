#ifndef COPPERLINE_UPGRADE_BOARD_H
#define COPPERLINE_UPGRADE_BOARD_H

#include <stdio.h>
#include "board_proof_run.h"
#include "upgrade.h"
#include "upgrade_libraries.h"

/* Compare two proofs of one board, the first one with the old KiCad. source or
 * target is NULL if there is no KiCad for it or if its proof did not end. libraries
 * has the missing footprints of the source and of the target. */
void cp_upgrade_board_compare(const CpProofRun *source, CpProofRun *target,
                              const CpUpgradeLibraries libraries[2],
                              CpUpgradeBoard *board);

/* Take each call of upgrade: a project without a board gets the same answer. */
bool cp_upgrade_board_accepts(int argc, char **argv);

/* copperline upgrade with the comparison of the board. Return the exit status of
 * the process. */
int cp_upgrade_board_cli_run(int argc, char **argv, FILE *out);

#endif
