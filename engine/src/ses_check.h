#ifndef COPPERLINE_SES_CHECK_H
#define COPPERLINE_SES_CHECK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "dsn_job.h"
#include "ses_geom.h"
#include "ses_read.h"
#include "status.h"

typedef enum {
    CP_SES_PAD = 0,
    CP_SES_LOCKED = 1,
    CP_SES_PLANE = 2,
    CP_SES_ADDED = 3
} CpSesKind;

/* One piece of copper in the check. parent joins the pieces that touch. */
typedef struct {
    CpBoardBox box;
    CpBoardLayerSet layers;
    CpSesShape shape;
    CpSesKind kind;
    uint32_t net;
    uint32_t parent;
    uint32_t line;
    bool seen;
} CpSesItem;

/* Working memory of the check, owned by the caller. items and order need one
 * entry for each copper record, zone, locked track and locked via of the job,
 * and for each track and via of the session. open needs one entry for each net. */
typedef struct {
    CpSesItem *items;
    uint32_t *order;
    uint32_t item_capacity;
    uint32_t *open;
    uint32_t open_capacity;
} CpSesWork;

/* connections is the number of missing connections on the nets that the router
 * can route, without its tracks. unrouted is the number that is still missing
 * with them. These counts are from the copper, not from the report of the
 * router. A zone counts as connected copper. KiCad must confirm the result
 * after the zones are filled again. */
typedef struct {
    uint32_t wires;
    uint32_t vias;
    uint32_t connections;
    uint32_t unrouted;
} CpSesResult;

/* Compare a session with the board that the router got. The session is refused
 * when it
 *   - does not return each locked track and via at its place (session_locked),
 *   - has a locked track or via that is not on the board (session_locked),
 *   - puts copper on a locked track or via of a different net (session_locked),
 *   - connects two nets (session_short),
 *   - adds copper to a net that is not for the router (session_net),
 *   - uses a layer without routing (session_layer),
 *   - uses a different via or a narrower track than the net class (session_via,
 *     session_width),
 *   - leaves the board outline (session_outline).
 * This is not a check of clearances: KiCad does that. After success, the field
 * added marks the new tracks and vias, and work->open has the missing
 * connections of each net. session->line and session->net say where a refused
 * item is. */
bool cp_ses_check(const CpDsnJob *job, CpSession *session, const CpSesWork *work,
                  CpSesResult *result, CpError *error);

/* Count the missing connections of the board without a session. */
bool cp_ses_count(const CpDsnJob *job, const CpSesWork *work,
                  CpSesResult *result, CpError *error);

#endif
