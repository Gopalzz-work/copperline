#ifndef COPPERLINE_VIEW_REPORT_H
#define COPPERLINE_VIEW_REPORT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include "status.h"
#include "view_board.h"
#include "view_facts.h"

/* The result of one "inspect view" command. view and facts are NULL when there
 * is no picture. output is NULL when no file was written. first_line is the
 * first line of the text that the user wants. line and column are the place of
 * an error in the board file. */
typedef struct {
    const char *path;
    const char *output;
    const CpView *view;
    const CpViewFacts *facts;
    uint64_t hash;
    size_t first_line;
    size_t line;
    size_t column;
    bool opened;
    CpError error;
} CpViewResult;

/* Write the result as one JSON document, copperline.board-view.v1. */
bool cp_view_report(const CpViewResult *result, FILE *out);

#endif
