#ifndef COPPERLINE_TEST_RECOGNISE_BOARD_H
#define COPPERLINE_TEST_RECOGNISE_BOARD_H

/* A board for the recognition tests, made from a short text. It fills the
 * CpBoardIndex arrays without a board file.
 *
 *     U1|Package_SO:SOIC-8|LM5160|sheet|x|y|angle|dnp
 *     .1|VIN|power_in|+12V|x|y|w|h
 *
 *     =MPN|GRM155R71C104KA88|
 *
 * A line with '=' is a field of the part above it. A line with a '.' is a pad of
 * the part above it. Lengths are in micrometres.
 * The position of a pad is in its footprint, before the rotation. Each field
 * after the net is optional: the pads are then in two rows. "dnp" is also
 * optional: the part is not fitted. */

#include <stdbool.h>
#include <stddef.h>
#include "../src/board_index.h"

enum {
    TB_TEXT = 4194304,
    TB_PARTS = 16384,
    TB_PADS = 65536,
    TB_NETS = 16384,
    TB_NET_TABLE = 32768,
    TB_LABELS = 64
};

typedef struct {
    CpBoardIndex index;
    char text[TB_TEXT];
    size_t used;
    CpBoardFootprint footprints[TB_PARTS];
    CpBoardPad pads[TB_PADS];
    CpBoardCopper copper[TB_PADS];
    CpBoardNet nets[TB_NETS];
    CpBoardLabel labels[TB_LABELS];
    CpBoardRef net_items[TB_PADS];
    uint32_t net_table[TB_NET_TABLE];
} TestBoard;

/* Return false if the text is wrong or too large. */
bool test_board_make(TestBoard *board, const char *source);
/* Move a part and its pads. */
void test_board_move(TestBoard *board, const char *reference, long x, long y);
/* Put each part on the other side of the board, as KiCad does: the pads are then
 * mirrored in the vertical direction of the footprint. */
void test_board_flip(TestBoard *board);

#endif
