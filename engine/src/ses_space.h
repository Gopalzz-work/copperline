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
 * brings the ring back. A track or a zone must touch the hole for that. A via or a pad
 * can touch the copper of the pad on each of its layers. */

/* The copper after the route: the pieces of cp_ses_check. order has their numbers, sorted
 * by the left edge of the box. The box of a ring contains all copper of its pad. steps is
 * the work that is left. It is 0 after too much work, and then no answer has a meaning. */
typedef struct {
    const CpDsnJob *job;
    CpSesItem *items;
    const uint32_t *order;
    uint32_t count;
    uint64_t *steps;
} CpSesSpace;

/* The number of rings that come back too near to different copper, to a hole or to the
 * edge. When the route makes a ring come back on copper of a different net, shorted is
 * true, and line and net say where. */
typedef struct {
    uint32_t near;
    bool shorted;
    uint32_t line;
    uint32_t net;
} CpSesRings;

CpSesRings cp_ses_rings(const CpSesSpace *space);

/* Count the new vias with a hole that is too near to the hole of a different via, also
 * of the same net. An old via of the board at its place is not new. */
uint32_t cp_ses_near_vias(const CpDsnJob *job, const CpRouterSession *session,
                          uint64_t *steps);

#endif
