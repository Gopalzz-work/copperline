#ifndef COPPERLINE_BOARD_INSPECT_H
#define COPPERLINE_BOARD_INSPECT_H

#include <stdbool.h>
#include <stdint.h>
#include "board_index.h"
#include "board_report.h"
#include "sink.h"

/* Questions about one open board. The answers come from the index, so a warm
 * engine needs no new read of the board. */

enum {
    /* The size of a reply. A token of a language model is about two bytes or more
     * of this JSON, and a byte outside ASCII counts as two. So a default reply
     * has at most 1,500 tokens and a reply with a limit has at most 8,000. */
    CP_BOARD_REPLY_BYTES = 3000,
    CP_BOARD_REPLY_MAX_BYTES = 16000
};

typedef enum {
    CP_BOARD_ASK_NOTHING = 0,
    CP_BOARD_ASK_PART = 1,
    CP_BOARD_ASK_PAD = 2,
    CP_BOARD_ASK_NET = 3,
    CP_BOARD_ASK_LAYER = 4,
    CP_BOARD_ASK_OBJECT = 5,
    CP_BOARD_ASK_LIST = 6
} CpBoardAsk;

/* text is a reference ("U3"), a pad ("U3.12"), a net name, a layer name, a
 * UUID, or the name of a list: parts, nets, layers or zones. A long answer
 * starts at the entry from. limit is the largest number of entries, or 0 for
 * the default reply size. */
typedef struct {
    CpBoardAsk ask;
    const char *text;
    uint32_t from;
    uint32_t limit;
} CpBoardQuestion;

bool cp_board_list_name(const char *text);

/* Write the answer. When result has an error, write the error and do not use
 * the index. An answer about an object that does not exist is a success with
 * "found": false. Return false if the write failed. */
bool cp_board_answer(const CpBoardResult *result, const CpBoardIndex *index,
                     const CpBoardQuestion *question, CpSink *out);

#endif
