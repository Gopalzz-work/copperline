#include "measure_heat.h"
#include <math.h>

/* The largest area of filled copper that the vias of a thermal pad reach. */

enum {
    CANDIDATES = 64
};

/* The areas that can be the largest one. With the errors of two areas, it is not always clear which
 * one is larger, and then the number of vias is not clear too. */
typedef struct {
    int64_t area;
    int64_t error;
    uint32_t vias;
} Candidate;

typedef struct {
    Candidate list[CANDIDATES];
    uint32_t count;
    int64_t narrow; /* The largest one of cp_measure_narrow_area. */
} Candidates;

/* If two areas are equally large, use the one with more vias. */
static bool is_better(const CpMeasureContact *next, const CpMeasureContact *best)
{
    return (bool)(!best->found || next->size.area > best->size.area
                  || (next->size.area == best->size.area && next->vias > best->vias));
}

static bool add_candidate(CpMeasure *m, const CpMeasureContact *next, Candidates *all)
{
    if (all->count >= (uint32_t)CANDIDATES) {
        cp_measure_give_up(m, "The thermal pad reaches too many areas for this check.");
        return false;
    }
    const Candidate one = {next->size.area, next->size.error, next->vias};
    all->list[all->count] = one;
    all->count++;
    return true;
}

/* The limits of the largest area, and of the number of its vias. */
static void find_limits(const Candidates *all, uint32_t vias, CpMeasureContact *best)
{
    CpMeasureSpread areas = {.found = false};
    for (uint32_t i = 0U; i < all->count; ++i) {
        cp_measure_spread_add(&areas, all->list[i].area, all->list[i].error);
    }
    const int64_t least = areas.found ? areas.largest[0] : 0;
    best->least = best->vias;
    best->most = best->vias;
    for (uint32_t i = 0U; i < all->count; ++i) {
        const Candidate *next = &all->list[i];
        if (next->area + next->error >= least) {
            best->least = next->vias < best->least ? next->vias : best->least;
            best->most = next->vias > best->most ? next->vias : best->most;
        }
    }
    if (all->narrow > least) {
        /* Copper that is almost as wide as the pad is possibly the largest area. */
        best->least = 0U;
        best->most = vias;
    }
    cp_measure_spread_add(&areas, 0, all->narrow);
    best->range = cp_measure_spread_largest(&areas);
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

/* The ring of a via can touch a plane that its center does not reach. This is the only area at the ring, or CP_BOARD_NONE. */
static uint32_t area_at_ring(CpMeasure *m, const CpMeasureAreas *areas, const CpMeasureHeatVia *via)
{
    enum { PLACES = 16 };
    static const double turn = 6.283185307179586;
    const CpBoardCopper *ring = via->ref.kind == CP_BOARD_KIND_NONE ? NULL
        : cp_board_copper_at(m->index, via->ref, areas->layer);
    uint32_t found = CP_BOARD_NONE;
    for (int i = 0; ring != NULL && i < (int)PLACES; ++i) {
        const double angle = turn * (double)i / (double)PLACES;
        const double radius = 0.5 * (double)(ring->size.x < ring->size.y ? ring->size.x : ring->size.y);
        const CpBoardPoint by = {(int32_t)lround(radius * cos(angle)), (int32_t)lround(radius * sin(angle))};
        const uint32_t next = cp_measure_area_at(m, areas, cp_measure_moved(via->at, by));
        if (next != CP_BOARD_NONE && found != CP_BOARD_NONE && next != found) {
            return CP_BOARD_NONE;
        }
        found = next != CP_BOARD_NONE ? next : found;
    }
    return found;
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
        found[i] = found[i] == CP_BOARD_NONE ? area_at_ring(m, areas, &vias->list[i]) : found[i];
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
                          Candidates *all, CpMeasureContact *best)
{
    uint32_t found[CP_MEASURE_HEAT_VIAS];
    if (!cp_measure_areas(m, areas)) {
        return false;
    }
    find_areas(m, areas, vias, found, &all->narrow);
    for (uint32_t i = 0U; i < vias->count; ++i) {
        CpMeasureContact next = {.found = true, .layer = areas->layer, .area = found[i]};
        if (!is_first(found, i)) {
            continue;
        }
        if (!cp_measure_area_size(m, areas, found[i], &next.size)
            || !count_vias(m, areas, vias, found, &next)) {
            return false;
        }
        if (!next.size.filled || next.vias == 0U) {
            continue;
        }
        if (!add_candidate(m, &next, all)) {
            return false;
        }
        if (is_better(&next, best)) {
            *best = next;
        }
    }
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
    Candidates all = {.count = 0U, .narrow = 0};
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
            || !compare_layer(m, &areas, vias, &all, best)) {
            return false;
        }
    }
    find_limits(&all, vias->count, best);
    return true;
}
