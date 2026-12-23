#ifndef COPPERLINE_VIEW_SAY_H
#define COPPERLINE_VIEW_SAY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "board_index.h"
#include "status.h"
#include "view_board.h"
#include "view_facts.h"

/* Write the lines of view_facts.h. Text goes to one line at a time. A complete
 * line goes to the page if it belongs there. */

/* subject is true while the objects of the subject are written. work is the work
 * of the picture and its text. After the limit, slow work is skipped. */
typedef struct {
    CpViewFacts *facts;
    const CpView *view;
    const CpViewScene *scene;
    const CpBoardIndex *index;
    CpText line;
    char buffer[CP_VIEW_LINE_CAP];
    bool subject;
    uint64_t work;
} CpViewWriter;

void cp_say(CpViewWriter *w, const char *text);
/* A number and a word, with an "s" for each number except 1. */
void cp_say_count(CpViewWriter *w, uint64_t count, const char *one);
/* A length in millimetres with all its decimals. */
void cp_say_mm(CpViewWriter *w, int64_t nm);
void cp_say_point(CpViewWriter *w, CpBoardPoint point);
void cp_say_box(CpViewWriter *w, CpBoardBox box);
void cp_say_size(CpViewWriter *w, CpBoardPoint size);
void cp_say_angle(CpViewWriter *w, double angle);

/* A text that is not from this program. Letters that could change the lines
 * around it on a screen, or that are not UTF-8, become "?". */
void cp_say_clean(CpViewWriter *w, const char *text);
void cp_say_text(CpViewWriter *w, CpBoardText text);
void cp_say_net(CpViewWriter *w, uint32_t net);
void cp_say_layer(CpViewWriter *w, CpBoardLayer layer);
/* The copper layers of a set that are on the picture. */
void cp_say_layers(CpViewWriter *w, CpBoardLayerSet layers);

/* Finish the line. */
void cp_say_end(CpViewWriter *w);
/* When the line is long, finish it, start the next one with a text and return
 * true. */
bool cp_say_wrap(CpViewWriter *w, const char *start);
/* True when the next complete line belongs to the page. Skip slow work for
 * other lines, but write the same number of lines. */
bool cp_say_on_page(const CpViewWriter *w);

#endif
