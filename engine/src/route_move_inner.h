#ifndef COPPERLINE_ROUTE_MOVE_INNER_H
#define COPPERLINE_ROUTE_MOVE_INNER_H

#include <stdbool.h>
#include <stdint.h>
#include "route_board_inner.h"
#include "route_move.h"

/* Internal: shared by the route_move files.
 *
 *   route_move.c          the tasks and the changes
 *   route_move_request.c  the requests of the record, and the nets that can move
 *   route_move_zone.c     the zones of nets that move, and the zones that new copper cuts
 *   route_move_facts.c    is a state worse than the one before it?
 *   route_move_out.c      the edits and the new record
 */

/* The own copper of a net on the board. */
typedef enum {
    CP_ROUTE_OWN_NONE = 0,
    CP_ROUTE_OWN_MOVES = 1,
    CP_ROUTE_OWN_STAYS = 2
} CpRouteOwnKind;

/* Read the requests of the record and of the tasks. */
bool cp_route_plan_requests(CpRoutePlan *plan, CpError *error);
/* Find the nets whose own copper can move. The job of the board must be there. */
void cp_route_plan_movable(CpRoutePlan *plan);

/* Has the net of the zone own copper at the zone, so that a move could cut the zone off from its net? */
bool cp_route_plan_holds_zone(CpRoutePlan *plan, const CpBoardZone *zone);
/* Fill plan->cut for the copper of the state now. */
void cp_route_plan_name_cuts(CpRoutePlan *plan);

/* Copy the result of the last check to plan->found. */
void cp_route_plan_facts(CpRoutePlan *plan);
void cp_route_plan_copy_facts(const CpRoutePlan *plan, const CpRouteFacts *from, CpRouteFacts *to);
/* Is plan->found at least as good for each net and for the board? */
bool cp_route_plan_is_as_good(const CpRoutePlan *plan, const CpRouteFacts *before);

#endif
