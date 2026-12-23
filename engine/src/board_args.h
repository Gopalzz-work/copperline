#ifndef COPPERLINE_BOARD_ARGS_H
#define COPPERLINE_BOARD_ARGS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "cp_limits.h"
#include "refusal.h"

/* The command line of a board command: one board file, and options that each
 * have one value. The value goes to the place that the option names. */
typedef struct {
    const char *name;
    const char **value;
} CpBoardOption;

typedef struct {
    const CpBoardOption *options;
    size_t count;
    const char **board;
} CpBoardOptions;

/* Read the arguments from argv[first] on. After a problem, give an error with
 * the reason "usage", and the argument and its value in facts. */
bool cp_board_args_read(int argc, char **argv, int first, const CpBoardOptions *options,
                        const char *usage, CpRefusalFacts *facts, CpError *error);
/* Read a whole number from low to 999999999. No text gives fallback. */
bool cp_board_args_number(const char *text, uint32_t low, uint32_t fallback, uint32_t *value);
/* True for a path that ends with .kicad_pcb. */
bool cp_board_args_is_board(const char *path);
/* The path of a file or a directory of Copperline beside the board: the path of
 * the board, with suffix instead of .kicad_pcb. */
bool cp_board_args_beside(const char *board, const char *suffix, char out[CP_PATH_CAP]);

#endif
