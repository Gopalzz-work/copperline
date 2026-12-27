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
    /* For the copper of a pad that KiCad removes when nothing connects to it: its
     * hole. All others have no points here. */
    CpSesShape hole;
    /* The layers where such copper comes back after the route: because of copper that was
     * there before, of new copper, or possibly of a zone or of a contact that is not
     * certain. */
    uint64_t old_layers;
    uint64_t fresh_layers;
    uint64_t zone_layers;
    CpSesKind kind;
    uint32_t net;
    /* The clearance of the pad or zone itself, or 0. */
    int32_t clearance;
    /* The pad of the job and its footprint, or CP_BOARD_NONE. A via has no footprint. */
    uint32_t pad;
    uint32_t part;
    uint32_t parent;
    uint32_t line;
    bool seen;
    /* Zones do not connect this pad, or this zone connects no pad. */
    bool no_zone;
    CpDsnPlaneUse use;
    /* A part of an arc of the board. */
    bool arc;
    /* A track or via of the session that was not on the board at this place. */
    bool fresh;
    /* The copper that comes back is too near to different copper. */
    bool crowded;
} CpSesItem;

/* Working memory of the check, owned by the caller. items and order need one
 * entry for each copper record, zone, locked track and locked via of the job,
 * and for each track and via of the session. open needs one entry for each net.
 * steps is the largest work of one count or check. 0 is the usual limit: some seconds.
 * A larger value has no effect. */
typedef struct {
    CpSesItem *items;
    uint32_t *order;
    uint32_t item_capacity;
    uint32_t *open;
    uint32_t open_capacity;
    uint64_t steps;
} CpSesWork;

/* nets is the number of nets with two or more pads that the router can route.
 * skipped_nets is the number of such nets that are not for the router: nothing
 * here examines their connections. wires and vias are the tracks and vias with
 * added = true.
 *
 * connections is the number of missing connections on the nets for the router,
 * without its tracks and without the unlocked copper of the board. unrouted is
 * the number that is still missing with the copper of the session. These counts
 * are from the copper, not from the report of the router. The outline of a zone
 * counts as connected copper. by_zones is the number of connections that only a
 * zone makes. A slot, or a zone of a different net, can cut a zone. So KiCad
 * must confirm these connections after it fills the zones again.
 *
 * outside is the number of tracks and vias that are not used, because they leave
 * the board outline or enter a hole. It is always 0 without drop_outside.
 * zone_tracks is the number of tracks that are not used, because they are on a
 * layer without routing where their net has a zone. These tracks and vias have
 * added = false, and the counts are without them.
 *
 * near_vias is the number of new vias with a hole that is too near to the hole of a
 * different via or of a pad (hole_to_hole). A slot is not compared, as in KiCad. near_rings is the number of unused copper rings that
 * KiCad brings back because of the route, too near to copper of a different net, to a
 * hole or to the edge. A result with one of them is not complete: KiCad reports an error.
 * distances_open is true when the session has a new or changed track or via. Then all
 * other distances are not checked, and only KiCad can check them.
 * refill_zones is true when new copper is in or near a zone or teardrop of a different net,
 * or a zone without a net. The filling of that zone in the board file is then old, and it
 * can touch the new copper. Fill the zones again before you use or check the board. */
typedef struct {
    uint32_t wires;
    uint32_t vias;
    uint32_t connections;
    uint32_t unrouted;
    uint32_t by_zones;
    uint32_t nets;
    uint32_t skipped_nets;
    uint32_t outside;
    uint32_t zone_tracks;
    uint32_t near_vias;
    uint32_t near_rings;
    bool distances_open;
    bool refill_zones;
} CpSesResult;

/* Compare a session with the board that the router got. The session is refused
 * when it
 *   - does not return each locked track and via at its place (session_locked),
 *   - has a locked track or via that is not on the board (session_locked),
 *   - puts copper on a locked track or via of a different net (session_locked),
 *   - connects two nets (session_short). An unlocked track or via that stays at its
 *     place can go over the unused copper of a pad: KiCad removes that copper. But when
 *     the session connects the pad there, KiCad brings the copper back. Then it must not
 *     touch copper of a different net, also not a locked track,
 *   - adds copper to a net that is not for the router (session_net),
 *   - uses a layer without routing where its net has no zone (session_layer),
 *   - uses a different via or a narrower track than the net class (session_via,
 *     session_width), and the net has no unlocked via or track like it,
 *   - goes through an area without tracks or vias (session_keepout).
 * The last rules are not for an unlocked track or via that stays at its place.
 * A locked track that has no length on the grid can be missing: the router
 * cannot return it. It stays on the board.
 * This is not a check of all clearances: KiCad does that. See distances_open.
 * A session or board that needs too much work is refused (session_limit,
 * limit_exceeded).
 *
 * After success the tracks and vias with added = true replace all unlocked
 * tracks and vias of the job. Remove those from the board first: the check looked
 * at the board without them. CpDsnBoard.kept_tracks and kept_vias name the
 * tracks and vias that stay on a KiCad board. An unlocked track that the router
 * kept also has added = true. work->open has the missing connections of each net. session->line and
 * session->net say where a refused item is. */
bool cp_ses_check(const CpDsnJob *job, CpRouterSession *session, const CpSesWork *work,
                  CpSesResult *result, CpError *error);

/* Check the board without a change as a session, before the router starts. Return false
 * when the work limit is not sufficient for it (limit_exceeded). The router usually
 * returns most tracks of a board, so its session needs about the same work. This uses the
 * memory of the session, and leaves it empty. */
bool cp_ses_trial(const CpDsnJob *job, CpRouterSession *session, const CpSesWork *work,
                  CpError *error);

/* Count the missing connections of the board without a session. A pad that is so
 * near the edge that a track to its position leaves the board is an error
 * (invalid_route_pad), if its net is for the router and has two or more pads. */
bool cp_ses_count(const CpDsnJob *job, const CpSesWork *work,
                  CpSesResult *result, CpError *error);

#endif
