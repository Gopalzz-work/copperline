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
    CP_SES_ADDED = 3,
    /* An area of the job. */
    CP_SES_AREA = 4
} CpSesKind;

/* One piece of copper in the check. parent joins the pieces that touch. */
typedef struct {
    CpBoardBox box;
    CpBoardLayerSet layers;
    CpSesShape shape;
    /* For the copper of a pad that KiCad removes when nothing connects to it: its
     * hole. All others have no points here. */
    CpSesShape hole;
    /* The layers that the piece goes through for its connections in KiCad. It is empty for
     * an area that cannot connect. */
    CpBoardLayerSet span;
    /* The layers where such copper is possibly there, where it is there with certainty, and
     * where new copper is the reason for that. */
    uint64_t maybe;
    uint64_t sure;
    uint64_t fresh_sure;
    /* The layers of maybe where new copper or a zone is one of the reasons. */
    uint64_t changed;
    CpSesKind kind;
    uint32_t net;
    /* The clearance of the pad, zone or area itself, or what the hole of a via needs around
     * its copper. It is 0 when the net class is sufficient. */
    int32_t clearance;
    /* The pad of the job and its footprint, or CP_BOARD_NONE. A via has no footprint. */
    uint32_t pad;
    uint32_t part;
    uint32_t parent;
    uint32_t line;
    bool seen;
    /* Zones do not connect this pad, or this zone connects no pad. */
    bool no_zone;
    /* A part of an arc of the board, and its track in the job. */
    bool arc;
    uint32_t wire;
    /* KiCad possibly sees a different form of this piece. So it is no proof of copper. */
    bool vague;
    /* A rule area without vias or without pads. */
    bool no_vias;
    bool no_pads;
    /* A track or via of the session that was not on the board at this place. */
    bool fresh;
    /* The copper that is possibly there is too near to different copper. The route can have
     * changed one of the two, or it was so before the route. */
    bool crowded;
    bool crowded_before;
} CpSesItem;

/* Working memory of the check, owned by the caller. items and order need one
 * entry for each copper record, zone, locked track and locked via of the job,
 * and for each track and via of the session. A job with copper that KiCad can remove also
 * needs one entry for each area. open needs one entry for each net.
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
 * are from the copper, not from the report of the router. Only the contacts that KiCad sees
 * with certainty are connections. The outline of a zone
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
 * different via or of a pad (hole_to_hole). A slot is not compared, as in KiCad. near_rings is
 * the number of copper rings that KiCad can remove, that are possibly there after the route, and
 * that are too near to copper of a different net, to a hole or to the edge, or in a rule area. The
 * route can have changed one of the two. A result with one of them is not complete: KiCad can
 * report a new error. old_rings is the number of other such rings: the route changed no copper
 * that has an effect on them, so KiCad reports the same as before the route.
 * distances_open is true when the session has a new or changed track or via. Then all
 * other distances are not checked, and only KiCad can check them.
 * refill_zones is true when new copper is in or near a zone or teardrop of a different net,
 * or a zone without a net. The filling of that zone in the board file is then old, and it
 * can touch the new copper. Always fill the zones again before each check with KiCad, also when
 * refill_zones is false. A pad in the board file can have an old connection to a zone
 * (zone_layer_connections), also when that zone does not exist any more. Copperline does not
 * use this field, and KiCad corrects it only when it fills the zones. Without that, KiCad can report
 * a short circuit (shorting_items) that is not there.
 * custom_rules is the value of the job. When it is not CP_DSN_CUSTOM_NONE, the route can break a
 * custom rule of the project, and the user must know that. Only KiCad checks these rules.
 *
 * checked is true only after cp_ses_check accepted a session. After a count or a refusal it is
 * false, and then unrouted, outside and the distances are not an answer. Use cp_ses_complete
 * to ask if a result is complete. */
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
    uint32_t old_rings;
    bool distances_open;
    bool refill_zones;
    CpDsnCustomRules custom_rules;
    bool checked;
} CpSesResult;

/* Is the route complete? Only an accepted session can be, and only when the job has a net for
 * the router, no connection is missing, all copper is used and no new hole or ring is too near.
 * distances_open and by_zones are not in this answer: KiCad must fill the zones and check
 * the board before anyone calls it finished. */
bool cp_ses_complete(const CpSesResult *result);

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

/* What the caller permits in addition. widths has one value for each net of the job: the smallest
 * width of a new track of the net, when that is below the width of its class. 0 means that the
 * width of the class is the smallest one. Use this only for a width that a person asked for, and
 * that is not below the minimum of the board. */
typedef struct {
    const int32_t *widths;
} CpSesPermit;

/* The same as cp_ses_check, with a permission. cp_ses_check has none. */
bool cp_ses_check_permitted(const CpDsnJob *job, CpRouterSession *session, const CpSesWork *work,
                            const CpSesPermit *permit, CpSesResult *result, CpError *error);

/* After a successful check: the connected part of each pad of the job. Two pads with the same
 * number are connected, also by a zone of the job. parts has one entry for each pad. */
void cp_ses_parts(const CpDsnJob *job, const CpSesWork *work, uint32_t *parts);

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
