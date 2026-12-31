#include "dsn_build.h"
#include "ses_geom.h"

/* An unlocked track or via that the router cannot make again. It is on a layer
 * without routing, or in an area without tracks or vias. When the router changes
 * such a track, the check refuses the complete session. So the track stays. */

enum {
    /* The work for one line of an area. */
    STEPS_PER_LINE = 4
};

/* The work to compare one track or via with all areas. */
static uint64_t area_steps(const CpDsnJob *job)
{
    uint64_t lines = 1U;
    for (uint32_t i = 0U; i < job->keepout_count; ++i) {
        lines += (uint64_t)job->keepouts[i].shape.point_count;
    }
    return lines * (uint64_t)STEPS_PER_LINE;
}

static bool wire_stays(const CpDsnJob *job, const CpDsnWire *wire)
{
    const CpBoardLayerSet layers = cp_dsn_layer_only(wire->layer);
    /* The router moves copper to its grid. */
    const CpSesShape shape = {wire->ends, 2U,
                              (double)wire->width / 2.0 + (double)CP_DSN_TOLERANCE_NM,
                              false, false};
    return (bool)(!cp_dsn_layer_has(&job->routed_layers, wire->layer)
                  || cp_ses_in_area(job, &shape, &layers, CP_SES_FOR_TRACKS));
}

static bool via_stays(const CpDsnJob *job, const CpDsnVia *via)
{
    const CpDsnViaType *type = &job->via_types[via->type];
    const CpSesShape shape = {&via->position, 1U,
                              (double)type->size / 2.0 + (double)CP_DSN_TOLERANCE_NM,
                              false, false};
    return cp_ses_in_area(job, &shape, &type->layers, CP_SES_FOR_VIAS);
}

static uint32_t count_unlocked(const CpDsnJob *job)
{
    uint32_t count = 0U;
    for (uint32_t i = 0U; i < job->wire_count; ++i) {
        count += job->wires[i].locked ? 0U : 1U;
    }
    for (uint32_t i = 0U; i < job->via_count; ++i) {
        count += job->vias[i].locked ? 0U : 1U;
    }
    return count;
}

/* The via stays, so new vias must keep a distance from its hole. */
static void lock_via(CpDsnBuild *build, CpDsnJob *job, CpDsnVia *via, uint32_t index)
{
    build->source = build->sources[CP_DSN_LIST_VIAS][index];
    const CpBoardVia *source = &build->index->vias[build->source.index];
    via->locked = true;
    build->kept_vias[build->source.index] = true;
    if (source->drill > 0) {
        cp_dsn_via_area(build, source->position, source->drill);
        job->keepout_count = build->lists[CP_DSN_LIST_KEEPOUTS].count;
        job->point_count = build->lists[CP_DSN_LIST_POINTS].count;
    }
}

/* Lock the unlocked vias in the areas of the job "areas". */
static void lock_vias(CpDsnBuild *build, CpDsnJob *job, const CpDsnJob *areas)
{
    CpDsnVia *vias = build->lists[CP_DSN_LIST_VIAS].bytes;
    for (uint32_t i = 0U; i < job->via_count; ++i) {
        if (!vias[i].locked && via_stays(areas, &vias[i])) {
            lock_via(build, job, &vias[i], i);
        }
    }
}

/* The area of a via that stays can close the place of one more via. So look at each new
 * area, also at those that this function adds. Each via adds one area at most. */
static bool lock_near(CpDsnBuild *build, CpDsnJob *job, uint32_t first)
{
    for (uint32_t k = first; k < job->keepout_count; ++k) {
        CpDsnJob one = *job;
        one.keepouts = &job->keepouts[k];
        one.keepout_count = 1U;
        if (!cp_dsn_spend(build, (uint64_t)STEPS_PER_LINE * job->via_count)) {
            return cp_dsn_too_complex(build);
        }
        lock_vias(build, job, &one);
    }
    return true;
}

bool cp_dsn_keep_fixed(CpDsnBuild *build, CpDsnJob *job)
{
    CpDsnWire *wires = build->lists[CP_DSN_LIST_WIRES].bytes;
    /* The areas without those that this function adds. */
    const CpDsnJob before = *job;
    if (!cp_dsn_spend(build, count_unlocked(job) * area_steps(job))) {
        return cp_dsn_too_complex(build);
    }
    for (uint32_t i = 0U; i < job->wire_count; ++i) {
        if (!wires[i].locked) {
            wires[i].locked = wire_stays(job, &wires[i]);
            build->kept_tracks[build->sources[CP_DSN_LIST_WIRES][i].index] = wires[i].locked;
        }
    }
    lock_vias(build, job, &before);
    return lock_near(build, job, before.keepout_count);
}
