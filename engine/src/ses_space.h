#ifndef COPPERLINE_SES_SPACE_H
#define COPPERLINE_SES_SPACE_H

#include <stdbool.h>
#include <stdint.h>
#include "dsn_job.h"
#include "ses_check.h"
#include "ses_read.h"

/* The distances that the router cannot know. Only these are examined here. All other
 * distances are for KiCad.
 *
 * KiCad removes the unused copper ring of a pad on a layer where nothing connects to it,
 * so different copper can be in that place. When the route connects the pad there, KiCad
 * brings the ring back.
 *
 * Each ring has one of three states on each layer:
 *   - It is possibly there. This is the usual state, before and after the route. The ring is
 *     then compared with all other copper that is there or possibly there. When one is too
 *     near, the ring is counted. The result is then not complete, when the route can have
 *     changed something there: the other copper is new, or a zone or new copper is one of the
 *     pieces that can connect one of the two rings. If not, KiCad makes the same decision as
 *     before the route.
 *   - It is not there. This needs a proof: no piece of copper that can connect, and that goes
 *     through the layer, is near the box of the complete pad. The box has the largest copper
 *     and the holes of the pad. Near is CP_DSN_CONTACT_NM and the largest margin of the solder
 *     mask. Copper of the same net or without a net can connect. Copper of a different net
 *     must touch the pad, but KiCad can give each net to a via without one. A pad with a
 *     circle, an arc or a curve in its outline, a pad with a back drill and an arc of more
 *     than half of a circle have a larger box. Thus this proof does not use the details of
 *     the rule of KiCad.
 *   - It is there with certainty. This needs a proof too, and it is used only to refuse a
 *     board or a session.
 *
 * The proof that a ring is there is the rule of KiCad 10.0.9 (FlashLayer of the pad and via,
 * IsConnectedOnLayer and CN_VISITOR of the connectivity): an item of the same net is connected
 * to the pad, and the item goes through the layer. The item is a track, a via or a pad. Its
 * copper touches the pad on one layer, and that can be a different layer. A pad or via with
 * removable copper on a layer has only its hole there for this decision, also when the copper
 * is there. A plated pad goes through all layers, and any other pad is only on its first
 * layer. Two pads of one footprint do not count, and also not two pads that both remove their
 * unused copper. Two vias, or a pad and a via, count. */

/* The copper after the route: the pieces of cp_ses_check. order has their numbers, sorted
 * by the left edge of the box. The box of a ring contains all copper of its pad. With rings,
 * the areas of the job are pieces too. steps is the work that is left. It is 0 after too much
 * work, and then no answer has a meaning. */
typedef struct {
    const CpDsnJob *job;
    CpSesItem *items;
    const uint32_t *order;
    uint32_t count;
    uint64_t *steps;
    /* The pieces are the board before the route. Then only a certain contact is of interest. */
    bool board;
} CpSesSpace;

/* near is the number of rings that are possibly there, and too near to different copper, to a
 * hole or to the edge, or in a rule area without vias or pads. old is the number of such rings
 * where the route changed nothing. When the route makes a ring come
 * back on copper of a different net, and this is certain, shorted is true, and line and net say
 * where. refill is true when a zone of a different net is near new copper or near a ring that is
 * possibly there: KiCad must fill it again. */
typedef struct {
    uint32_t near;
    uint32_t old;
    bool shorted;
    uint32_t line;
    uint32_t net;
    bool refill;
} CpSesRings;

CpSesRings cp_ses_rings(const CpSesSpace *space);

/* Count the new vias with a hole that is too near to the hole of a different via or of a
 * pad, also of the same net. An old via of the board at its place is not new. */
uint32_t cp_ses_near_vias(const CpDsnJob *job, const CpRouterSession *session,
                          uint64_t *steps);

#endif
