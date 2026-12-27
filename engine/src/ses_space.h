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
 * This is the rule of KiCad 10.0.9 (FlashLayer of the pad and via, IsConnectedOnLayer and
 * CN_VISITOR of the connectivity, and the first step of the zone filler). A ring has copper
 * on a layer when one of these is true:
 *   - An item of the same net is connected to the pad, and the item goes through the layer.
 *     The item is a track, an arc, a via or a pad.
 *   - The zone of the same net with the highest priority is over the hole, and its filling
 *     comes to the pad.
 * An item is connected when its copper touches the pad on one layer, and that can be a
 * different layer. A pad or via with removable copper on a layer has only its hole there
 * for this decision, also when the copper is there. So such an item never proves that the
 * copper of a different pad is there, but a contact of the holes does. A plated pad goes
 * through all layers, and any other pad is only on its first layer.
 * KiCad also compares the layers of the solder mask. A pad that can lose copper has only its
 * hole there, and a different pad has the copper of the first or last layer, also when a back
 * drill removes it. On its own layers, a back drill leaves only its hole.
 * Two pads of one footprint do not count, and also not two pads that both remove their
 * unused copper. Two vias, or a pad and a via, count. */

/* The copper after the route: the pieces of cp_ses_check. order has their numbers, sorted
 * by the left edge of the box. The box of a ring contains all copper of its pad. steps is
 * the work that is left. It is 0 after too much work, and then no answer has a meaning. */
typedef struct {
    const CpDsnJob *job;
    CpSesItem *items;
    const uint32_t *order;
    uint32_t count;
    uint64_t *steps;
    /* The pieces are the board before the route. Then only a contact of the copper that is
     * there is of interest. */
    bool board;
} CpSesSpace;

/* The number of rings that come back too near to different copper, to a hole or to the
 * edge. When the route makes a ring come back on copper of a different net, shorted is
 * true, and line and net say where. refill is true when a zone of a different net is near
 * new copper or near such a ring: KiCad must fill it again. */
typedef struct {
    uint32_t near;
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
