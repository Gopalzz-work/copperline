#ifndef COPPERLINE_VIEW_FACTS_H
#define COPPERLINE_VIEW_FACTS_H

#include <stdbool.h>
#include <stddef.h>
#include "board_index.h"
#include "view_board.h"

/* The facts of a picture as lines of text: the area, the parts with their pins
 * and nets, the nets, tracks, vias, zones and texts. An agent that cannot see
 * the picture gets the same information. The subject of the picture comes
 * first. All positions are in millimetres and exact. */

enum {
    /* One page is about 1,200 tokens. 1,500 is the limit for a normal reply. A
     * byte outside ASCII counts as two. A line that is longer than a page has a
     * page of its own. */
    CP_VIEW_PAGE_BYTES = 2400,
    CP_VIEW_LINE_CAP = 2048
};

/* text has complete lines, each with a line feed. first is the number of the
 * first line on this page, from 1. next is the first line of the next page, or
 * 0 when this is the last page. */
typedef struct {
    size_t first;
    size_t next;
    size_t total;
    size_t len;
    size_t weight; /* len, with each byte outside ASCII as two. */
    char text[CP_VIEW_PAGE_BYTES + 1];
} CpViewFacts;

/* Write the page that starts with a line. Call it after cp_view_render, because
 * it also says which names the picture does not show. The search for removed
 * copper adds to the work of the picture: return false with the reason
 * limit_exceeded when the sum is above the limit. */
bool cp_view_facts_write(CpViewFacts *facts, const CpView *view,
                         const CpBoardIndex *index, size_t first, CpError *error);

#endif
