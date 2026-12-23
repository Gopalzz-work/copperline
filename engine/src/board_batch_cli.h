#ifndef COPPERLINE_BOARD_BATCH_CLI_H
#define COPPERLINE_BOARD_BATCH_CLI_H

#include <stdbool.h>
#include <stdio.h>
#include "board_batch.h"
#include "board_batch_input.h"
#include "board_batch_save.h"
#include "refusal.h"
#include "sink.h"
#include "tool.h"

/* copperline eval <board.kicad_pcb>: a preview of a batch of board edits, or what
 * changed since a preview. It changes no file of the project. */

enum {
    /* The new and old texts of the changed objects. */
    CP_BATCH_CLI_MEMORY = 33554432,
    CP_BATCH_CLI_PROJECT = 4194304
};

/* The structure is large. It is a member of the storage of all commands. */
typedef struct {
    CpContext context;
    CpToolchain toolchain;
    CpEditInput input;
    CpBoardBatch batch;
    CpBoardSave save;
    CpBoardSaveCheck check;
    CpBoardDifference difference;
    char project[CP_BATCH_CLI_PROJECT + 1];
    char memory[CP_BATCH_CLI_MEMORY];
} CpBoardBatchStorage;

bool cp_board_batch_cli_accepts(int argc, char **argv);
int cp_board_batch_cli_run(int argc, char **argv, FILE *out);

extern const CpRefusalTable cp_board_batch_refusals;
extern const CpTool cp_tool_edit_board;
extern const CpTool cp_tool_compare_board;

#endif
