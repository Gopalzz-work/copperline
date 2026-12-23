#include "measure_heat.h"

/* The largest area of filled copper that the vias of a thermal pad reach. */

static bool is_better(const CpMeasureContact *next, const CpMeasureContact *best)
{
    const int64_t error = next->size.error + best->size.error;
    if (!best->found || next->size.area > best->size.area + error) {
        return true;
    }
    return (bool)(next->size.area >= best->size.area - error && next->vias > best->vias);
}

/* The vias of the area, and those that connect to it only through spokes. */
static bool count_vias(CpMeasure *m, const CpMeasureAreas *areas, const CpMeasureHeatVias *vias,
                       const uint32_t *found, CpMeasureContact *contact)
{
    for (uint32_t i = 0U; i < vias->count; ++i) {
        const CpMeasureHeatVia *via = &vias->list[i];
        CpMeasureRelief relief = {.spokes = false};
        if (found[i] != contact->area || !cp_measure_area_joins(m, areas, via->at)) {
            continue;
        }
        if (via->ref.kind != CP_BOARD_KIND_NONE
            && !cp_measure_relief(m, via->ref, contact->layer, &relief)) {
            return false;
        }
        contact->first = contact->vias == 0U ? via->ref : contact->first;
        contact->spokes += relief.spokes ? 1U : 0U;
        contact->vias++;
    }
    return true;
}

/* The area at each via on this layer. */
static void find_areas(CpMeasure *m, const CpMeasureAreas *areas, const CpMeasureHeatVias *vias,
                       uint32_t *found, int64_t *narrow)
{
    for (uint32_t i = 0U; i < vias->count; ++i) {
        found[i] = CP_BOARD_NONE;
        if ((vias->list[i].layers & (1U << areas->layer)) == 0U) {
            continue;
        }
        found[i] = cp_measure_area_at(m, areas, vias->list[i].at);
        if (found[i] == CP_BOARD_NONE) {
            const int64_t area = cp_measure_narrow_area(m, areas, vias->list[i].at);
            *narrow = area > *narrow ? area : *narrow;
        }
    }
}

static bool is_first(const uint32_t *found, uint32_t place)
{
    for (uint32_t i = 0U; i < place; ++i) {
        if (found[i] == found[place]) {
            return false;
        }
    }
    return (bool)(found[place] != CP_BOARD_NONE);
}

/* Compare the areas of one layer. */
static bool compare_layer(CpMeasure *m, CpMeasureAreas *areas, const CpMeasureHeatVias *vias,
                          CpMeasureContact *best)
{
    uint32_t found[CP_MEASURE_HEAT_VIAS];
    if (!cp_measure_areas(m, areas)) {
        return false;
    }
    int64_t narrow = best->narrow;
    find_areas(m, areas, vias, found, &narrow);
    for (uint32_t i = 0U; i < vias->count; ++i) {
        CpMeasureContact next = {.found = true, .layer = areas->layer, .area = found[i]};
        if (!is_first(found, i)) {
            continue;
        }
        if (!cp_measure_area_size(m, areas, found[i], &next.size)
            || !count_vias(m, areas, vias, found, &next)) {
            return false;
        }
        if (next.size.filled && next.vias > 0U && is_better(&next, best)) {
            *best = next;
        }
    }
    best->narrow = narrow;
    return true;
}

bool cp_measure_is_known(CpMeasure *m, uint32_t net, CpBoardLayer layer)
{
    return (bool)(cp_measure_mesh(m, net, layer) != NULL
                  && (m->coppers[m->copper_of[net] - 1U].broken & (1U << layer)) == 0U);
}

bool cp_measure_contact(CpMeasure *m, const CpMeasurePad *pad, const CpMeasureHeatVias *vias,
                        CpMeasureContact *best)
{
    const CpMeasureContact none = {.found = false};
    uint32_t layers = 0U;
    *best = none;
    for (uint32_t i = 0U; i < vias->count; ++i) {
        layers |= vias->list[i].layers;
    }
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        CpMeasureAreas areas = {.net = pad->net, .layer = (CpBoardLayer)i, .pin = pad->ref.index,
                                .width = pad->width};
        if (i == pad->layer || (layers & (1U << i)) == 0U) {
            continue;
        }
        if (!cp_measure_is_known(m, pad->net, (CpBoardLayer)i)
            || !compare_layer(m, &areas, vias, best)) {
            return false;
        }
    }
    return true;
}
