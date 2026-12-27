#include "geom.h"
#include "measure_work.h"

/* A counterbore can divide an area of a plane. Then only one side of it is the largest area, and a via on the other side
 * does not reach the plane any more. This has an effect at each distance from the counterbore, so the rules for the ground
 * vias ask for the complete plane. */

static bool is_main_there(const CpMeasurePlanes *planes, uint32_t area, uint32_t layer)
{
    uint32_t root = area;
    while (planes->group[root] != root) {
        root = planes->group[root];
    }
    return (bool)(planes->filled[area] && (planes->main[root] & (1U << layer)) != 0U);
}

/* A via of a largest area is not in the largest part of it without the copper in the box. CpMeasure.joined keeps the
 * largest part of each area. */
static bool divides(CpMeasure *m, const CpGeomNet *net, uint32_t layer, CpBoardBox box)
{
    const CpGeomMesh *mesh = &net->layers[layer];
    const CpMeasurePlanes *planes = &m->planes;
    bool found = false;
    m->holes.mesh = NULL; /* Its list is the space for the groups. */
    cp_geom_cut(mesh, box, m->holes.next);
    for (uint32_t i = planes->first[layer]; i < planes->first[layer + 1U]; ++i) {
        m->joined[i] = CP_BOARD_NONE;
    }
    for (uint32_t i = 0U; !found && i < net->link_count; ++i) {
        const CpBoardPoint at = net->links[i].at;
        int32_t part = 0;
        if ((net->links[i].layers & (1U << layer)) == 0U || cp_geom_part_at(mesh, at, &part) != CP_GEOM_OK
            || part <= 0) {
            continue;
        }
        const uint32_t area = planes->first[layer] + (uint32_t)part - 1U;
        const int32_t group = is_main_there(planes, area, layer)
            ? cp_geom_cut_group(mesh, box, m->holes.next, at) : -1;
        if (group >= 0) {
            const bool known = (bool)(m->joined[area] != CP_BOARD_NONE);
            const int32_t largest = known ? (int32_t)m->joined[area] : cp_geom_cut_largest(mesh, box, m->holes.next, part);
            m->joined[area] = largest >= 0 ? (uint32_t)largest : CP_BOARD_NONE;
            found = (bool)(largest != group);
        }
    }
    return found;
}

bool cp_measure_plane_divided(CpMeasure *m, const CpGeomNet *net, uint32_t number)
{
    bool found = (bool)((m->stranges.full & (unsigned)CP_MEASURE_STRANGE_CUT) != 0U);
    for (uint32_t i = 0U; !found && i < m->stranges.count; ++i) {
        const CpMeasureStrange *cut = &m->stranges.list[i];
        if (cut->kind != (unsigned)CP_MEASURE_STRANGE_CUT || cut->net != number) {
            continue;
        }
        for (uint32_t layer = 0U; !found && layer < net->layer_count; ++layer) {
            found = (bool)((m->planes.planes & (1U << layer)) != 0U
                           && cp_board_layer_has(cut->layers, (CpBoardLayer)layer)
                           && divides(m, net, layer, cut->box));
        }
    }
    return found;
}
