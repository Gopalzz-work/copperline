#ifndef COPPERLINE_UPGRADE_BOARD_H
#define COPPERLINE_UPGRADE_BOARD_H

#include <stdio.h>
#include "board_proof_run.h"
#include "upgrade.h"

/* Compare two proofs of one board, the first one with the old KiCad. source is
 * NULL if there is no old KiCad. The proofs must have ended without an error. */
void cp_upgrade_board_compare(const CpProofRun *source, CpProofRun *target,
                              CpUpgradeBoard *board);

/* Take each call of upgrade: a project without a board gets the same answer. */
bool cp_upgrade_board_accepts(int argc, char **argv);

/* copperline upgrade with the comparison of the board. Return the exit status of
 * the process. */
int cp_upgrade_board_cli_run(int argc, char **argv, FILE *out);

#endif
