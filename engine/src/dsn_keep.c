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
        lines += (uint64_t)job->keepouts[i].shape.point_count + 1U;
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

bool cp_dsn_keep_fixed(CpDsnBuild *build, const CpDsnJob *job)
{
    CpDsnWire *wires = build->lists[CP_DSN_LIST_WIRES].bytes;
    CpDsnVia *vias = build->lists[CP_DSN_LIST_VIAS].bytes;
    if (!cp_dsn_spend(build, count_unlocked(job) * area_steps(job))) {
        return cp_dsn_too_complex(build);
    }
    for (uint32_t i = 0U; i < job->wire_count; ++i) {
        if (!wires[i].locked) {
            wires[i].locked = wire_stays(job, &wires[i]);
            build->kept_tracks[build->wire_tracks[i]] = wires[i].locked;
        }
    }
    for (uint32_t i = 0U; i < job->via_count; ++i) {
        if (!vias[i].locked) {
            vias[i].locked = via_stays(job, &vias[i]);
            build->kept_vias[build->job_vias[i]] = vias[i].locked;
        }
    }
    return true;
}
