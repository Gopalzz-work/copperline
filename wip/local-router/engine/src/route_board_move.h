#ifndef COPPERLINE_ROUTE_BOARD_MOVE_H
#define COPPERLINE_ROUTE_BOARD_MOVE_H

#include <stdbool.h>
#include <stdint.h>
#include "route_board.h"

/* Route several nets, and move new copper that is in the way.
 *
 * The nets are routed in their order. Then the router looks again at each net with a
 * missing connection. When only its own new copper is in the way, it removes the new copper of
 * those nets, routes this net, and routes the other nets again. It keeps the change only when
 * the board then has fewer missing connections. If not, all copper is as before.
 *
 * It removes only copper in CpRouteBoard.copper, so nothing that was on the board before
 * cp_route_board_open. The same input gives the same copper. */

/* One net. The caller sets net. The other fields are the result.
 *   outcome: CP_ROUTE_REFUSED when the net cannot be routed at all. error then has the reason,
 *     and the other nets are routed.
 *   reason, missing: as in CpRouteResult.
 *   moved: how many times the copper of this net was removed for another net. */
typedef struct {
    CpRouteBoardNet net;
    CpRouteOutcome outcome;
    CpRouteReason reason;
    uint32_t missing;
    uint32_t moved;
    CpError error;
    /* Internal. */
    uint32_t state;
    uint32_t old_missing;
    uint32_t old_moved;
    CpRouteReason old_reason;
    CpRouteOutcome old_outcome;
} CpRouteTask;

/* The work of one call. result has the arrays for the new copper of one net. search is the
 * memory for cp_route_connect. saved has space for the copper before a change: with fewer
 * entries than new copper, nothing is moved. */
typedef struct {
    CpRouteTask *tasks;
    uint32_t count;
    const CpRouteMemory *search;
    CpRouteResult *result;
    CpRouteNew *saved;
    uint32_t saved_capacity;
} CpRouteTasks;

/* Return the number of missing connections of all nets that are not refused. */
uint32_t cp_route_board_nets(CpRouteBoard *work, const CpRouteTasks *tasks);

#endif
