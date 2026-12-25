#ifndef COPPERLINE_UPGRADE_CLI_H
#define COPPERLINE_UPGRADE_CLI_H

#include <stdio.h>
#include "check.h"
#include "inspect.h"
#include "upgrade.h"

/* The storage of the command, and the step for the board or NULL. */
typedef struct {
    CpContext *context;
    CpCheck *check;
    CpUpgradeBoardStep board;
} CpUpgradeCliWork;

/* copperline upgrade. Return the exit status of the process. */
int cp_upgrade_cli_with(int argc, char **argv, const CpUpgradeCliWork *work,
                        FILE *out);
/* The same without the board, for a build without the board parts. */
int cp_upgrade_cli_run(int argc, char **argv, CpContext *context, FILE *out);

#endif
