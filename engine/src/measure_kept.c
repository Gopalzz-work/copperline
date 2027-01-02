#include "measure_current.h"
#include "geom_net.h"
#include "text.h"

/* The stores of measure_kept.h. */

void cp_measure_kept_reset(CpMeasure *m)
{
    CpMeasureKept *kept = &m->once;
    kept->port_count = 0U;
    kept->round++;
    if (kept->round == 0U) {
        /* No number is left, so an old result could have the same one. */
        cp_measure_zero(kept, sizeof *kept);
        kept->round = 1U;
    }
}

CpGeomCircle cp_measure_circle(CpMeasure *m, const CpGeomMesh *mesh, const CpMeasureCircleAt *place)
{
    uint64_t hash = cp_measure_mixed((uint32_t)place->at.x, (uint32_t)place->at.y);
    hash = cp_measure_mixed(hash, (uint32_t)place->triangle);
    CpMeasureKeptCircle *slot = &m->once.circles[hash % (uint64_t)CP_MEASURE_KEPT_CIRCLES];
    if (m->trial_on) {
        return cp_geom_circle_at(mesh, place->triangle, place->at, place->enough);
    }
    if (slot->round != m->once.round || slot->mesh != mesh || slot->triangle != place->triangle
        || slot->at.x != place->at.x || slot->at.y != place->at.y || slot->enough != place->enough) {
        const CpMeasureKeptCircle next = {
            m->once.round, mesh, place->triangle, place->at, place->enough,
            cp_geom_circle_at(mesh, place->triangle, place->at, place->enough)};
        *slot = next;
    }
    return slot->circle;
}

static CpGeomStatus read_exits(CpMeasure *m, CpMeasureKeptPad *exits)
{
    const CpBoardRef ref = {CP_BOARD_KIND_PAD, exits->pad};
    const CpGeomStatus status = cp_geom_board_ports(m->index, ref, &m->others, m->ports[0],
                                                    (uint32_t)CP_GEOM_MAX_PORTS, &exits->middles);
    /* These are the same positions, and then those outside the edge. */
    return status != CP_GEOM_OK ? status
        : cp_geom_board_exits(m->index, ref, m->passages.net->layers, &m->others, m->ports[0],
                              (uint32_t)CP_GEOM_MAX_PORTS, &exits->count);
}

CpGeomStatus cp_measure_pad_exits(CpMeasure *m, uint32_t pad, CpMeasureExits *exits)
{
    CpMeasureKept *kept = &m->once;
    CpMeasureKeptPad *slot = &kept->pads[pad % (uint32_t)CP_MEASURE_KEPT_PADS];
    if (!m->trial_on && slot->round == kept->round && slot->pad == pad) {
        cp_copy_bytes(m->ports[0], &kept->ports[slot->first], slot->count * sizeof m->ports[0][0]);
        exits->count = slot->count;
        exits->middles = slot->middles;
        return CP_GEOM_OK;
    }
    CpMeasureKeptPad next = {.round = kept->round, .pad = pad, .first = kept->port_count};
    const CpGeomStatus status = read_exits(m, &next);
    exits->count = next.count;
    exits->middles = next.middles;
    if (status == CP_GEOM_OK && !m->trial_on
        && next.count <= (uint32_t)CP_MEASURE_KEPT_PORTS - kept->port_count) {
        cp_copy_bytes(&kept->ports[kept->port_count], m->ports[0], next.count * sizeof m->ports[0][0]);
        kept->port_count += next.count;
        *slot = next;
    }
    return status;
}
