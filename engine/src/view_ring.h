#ifndef COPPERLINE_VIEW_RING_H
#define COPPERLINE_VIEW_RING_H

#include <stdbool.h>
#include <stdint.h>
#include "board_index.h"

/* KiCad can remove the copper of a pad or via from a layer without a
 * connection. The rule of KiCad 10.0.9 was found with test boards:
 *   - A track of the net on this layer is a connection when it touches the hole.
 *     It is not sufficient that it touches the place of the removed copper.
 *   - Another pad or via of the net that has this layer is a connection when the
 *     two touch on any copper layer. On a layer where a pad or via can lose its
 *     copper, only its hole counts, also when a zone keeps the copper there. On
 *     a layer with a back drill the hole has the size of this drill. Two pads of
 *     one part are never a connection, and also not two pads that can both lose
 *     copper.
 *   - A pad without a plated hole is a connection only on its first copper
 *     layer, and only if it has copper there.
 *   - Zones and graphic shapes are not a connection here.
 * Objects without a net connect to each other. If objects of different nets
 * touch, KiCad gives some of them another net while it opens the board, and
 * then its Gerber files can have more copper. Here only the nets of the file
 * count. */

enum {
    CP_VIEW_MARK_WORDS = 65536,
    CP_VIEW_NEAR_HEADS = 65536,
    CP_VIEW_NEAR_ITEMS = 131072
};

/* A table to find the tracks, pads and vias of a net that are near a place.
 * bits has marks for the squares of the board where a net has a track. The
 * number of a mark comes from a hash, so there can be marks too many, but none
 * is missing. heads and next are lists of pads and then vias, by the square of
 * their middle. complete is false if the board has too many of them. */
typedef struct {
    uint64_t bits[CP_VIEW_MARK_WORDS];
    uint32_t heads[CP_VIEW_NEAR_HEADS];
    uint32_t next[CP_VIEW_NEAR_ITEMS];
    bool complete;
} CpViewNear;

/* Make the table for a board. Add the work to steps. */
void cp_view_near_make(CpViewNear *table, const CpBoardIndex *index, uint64_t *steps);

/* The copper that a pad or via has on one layer, or NULL. steps grows with the
 * work of the search. */
const CpBoardCopper *cp_view_ring(const CpBoardIndex *index, const CpViewNear *table,
                                  CpBoardRef ref, CpBoardLayer layer, uint64_t *steps);

#endif
