#ifndef COPPERLINE_ROUTE_OWN_H
#define COPPERLINE_ROUTE_OWN_H

#include <stdbool.h>
#include <stdint.h>
#include "board_index.h"
#include "route.h"
#include "route_record.h"
#include "status.h"

/* Which tracks and vias of a board does the router own?
 *
 * A track or via is own only when all of this is true:
 *   - the record is good and has its UUID one time, and the board has this UUID one time,
 *   - the kind, the net and all values are equal to those of the record,
 *   - it has no lock and no property that the router does not write, for example an opening of
 *     the solder mask,
 *   - it is in no group.
 * In each other case it is the work of a person, and the router never moves it. */

/* The number of the entries of the record that are not own, by their reason. */
typedef struct {
    /* The board does not have the object. */
    uint32_t missing;
    /* A value, the net or a property is different. */
    uint32_t changed;
    uint32_t locked;
    uint32_t grouped;
    /* The UUID is in the record or on the board more than one time. */
    uint32_t doubled;
} CpRouteOwnLost;

/* tracks and vias have one entry for each record of the index: the number of the object in the
 * record, or CP_BOARD_NONE. count is the number of own objects. */
typedef struct {
    uint32_t *tracks;
    uint32_t *vias;
    uint32_t count;
    CpRouteOwnLost lost;
} CpRouteOwn;

/* Compare the record with the board. The memory must be aligned for a uint64_t. It needs about 32
 * bytes for each object of the board and of the record, and the arrays of own are at its start. On
 * an error (limit_exceeded), nothing is own, and own cannot be used. A record that is not good is
 * no error: then nothing is own. */
bool cp_route_own_find(const CpRouteRecord *record, const CpBoardIndex *index,
                       const CpRouteMemory *memory, CpRouteOwn *own, CpError *error);

#endif
