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
        bool spokes = false;
        if (found[i] != contact->area) {
            continue;
        }
        if (via->ref.kind != CP_BOARD_KIND_NONE
            && !cp_measure_has_spokes(m, via->ref, areas->layer, &spokes)) {
            return false;
        }
        contact->first = contact->vias == 0U ? via->ref : contact->first;
        contact->spokes += spokes ? 1U : 0U;
        contact->vias++;
    }
    return true;
}

/* The ring of a via on this layer, or NULL. */
static const CpBoardCopper *ring_of(const CpMeasure *m, const CpMeasureAreas *areas, const CpMeasureHeatVia *via)
{
    return via->ref.kind == CP_BOARD_KIND_NONE ? NULL : cp_board_copper_at(m->index, via->ref, areas->layer);
}

/* The ring of a via can touch a plane that its center does not reach. This is the only area at the ring apart from the one at the
 * center, or CP_BOARD_NONE. */
static uint32_t area_at_ring(CpMeasure *m, const CpMeasureAreas *areas, const CpMeasureHeatVia *via, uint32_t center)
{
    enum { PLACES = 16 };
    static const double turn = 6.283185307179586;
    const CpBoardCopper *ring = ring_of(m, areas, via);
    uint32_t found = CP_BOARD_NONE;
    for (int i = 0; ring != NULL && i < (int)PLACES; ++i) {
        const double angle = turn * (double)i / (double)PLACES;
        const double radius = 0.5 * (double)(ring->size.x < ring->size.y ? ring->size.x : ring->size.y);
        const CpBoardPoint by = {(int32_t)lround(radius * cos(angle)), (int32_t)lround(radius * sin(angle))};
        uint32_t next = cp_measure_area_at(m, areas, cp_measure_moved(via->at, by));
        next = next == center ? CP_BOARD_NONE : next;
        if (next != CP_BOARD_NONE && found != CP_BOARD_NONE && next != found) {
            return CP_BOARD_NONE;
        }
        found = next != CP_BOARD_NONE ? next : found;
    }
    return found;
}

/* The area that a via reaches. If the ring is as wide as the thermal pad, the area at its center can be this ring alone. */
static uint32_t area_of_via(CpMeasure *m, const CpMeasureAreas *areas, const CpMeasureHeatVia *via)
{
    const uint32_t center = cp_measure_area_at(m, areas, via->at);
    const CpBoardCopper *ring = ring_of(m, areas, via);
    CpMeasureAreaSize size = {.filled = true};
    if (center != CP_BOARD_NONE
        && (ring == NULL || ring->size.x < areas->width || ring->size.y < areas->width
            || !cp_measure_area_size(m, areas, center, &size) || size.filled)) {
        return center;
    }
    const uint32_t beside = area_at_ring(m, areas, via, center);
    return beside != CP_BOARD_NONE ? beside : center;
}

/* The vias of a thermal pad on one layer. part has the piece of bare copper at each one. */
typedef struct {
    const CpMeasureHeatVias *vias;
    int32_t part[CP_MEASURE_HEAT_VIAS];
    uint32_t area[CP_MEASURE_HEAT_VIAS];
} Reached;

/* The area at each via of this piece. */
static void find_areas(CpMeasure *m, const CpMeasureAreas *areas, Reached *reached, int64_t *narrow)
{
    for (uint32_t i = 0U; i < reached->vias->count; ++i) {
        const CpMeasureHeatVia *via = &reached->vias->list[i];
        reached->area[i] = CP_BOARD_NONE;
        if (reached->part[i] != areas->part) {
            continue;
        }
        reached->area[i] = area_of_via(m, areas, via);
        if (reached->area[i] == CP_BOARD_NONE) {
            const int64_t area = cp_measure_narrow_area(m, areas, via->at);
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

/* Compare the areas of one piece. */
static bool compare_part(CpMeasure *m, const CpMeasureAreas *areas, Reached *reached, Candidates *all, CpMeasureContact *best)
{
    find_areas(m, areas, reached, &all->narrow);
    for (uint32_t i = 0U; i < reached->vias->count; ++i) {
        CpMeasureContact next = {.found = true, .layer = areas->layer, .part = areas->part, .area = reached->area[i]};
        if (!is_first(reached->area, i)) {
            continue;
        }
        if (!cp_measure_area_size(m, areas, reached->area[i], &next.size)
            || !count_vias(m, areas, reached->vias, reached->area, &next)) {
            return false;
        }
        if (!next.size.filled) {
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

/* No via before this one is on the same piece. */
static bool is_new_part(const Reached *reached, uint32_t place)
{
    for (uint32_t i = 0U; i < place; ++i) {
        if (reached->part[i] == reached->part[place]) {
            return false;
        }
    }
    return (bool)(reached->part[place] > 0);
}

/* Compare the areas of one layer. A piece without a filled zone, such as the ring of a via in a hole, has none. */
static bool compare_layer(CpMeasure *m, CpMeasureAreas *areas, const CpMeasureHeatVias *vias,
                          Candidates *all, CpMeasureContact *best)
{
    const CpMeasureLayerOf of = {areas->net, areas->layer};
    Reached reached = {.vias = vias};
    bool unsure = false;
    for (uint32_t i = 0U; i < vias->count; ++i) {
        reached.part[i] = (vias->list[i].layers & (1U << areas->layer)) == 0U
            ? 0 : cp_measure_bare_part(m, areas->net, areas->layer, vias->list[i].at);
    }
    for (uint32_t i = 0U; i < vias->count; ++i) {
        areas->part = reached.part[i];
        if (!is_new_part(&reached, i) || !cp_measure_bare_filled(m, &of, areas->part)) {
            continue;
        }
        if (!cp_measure_areas(m, areas) || !compare_part(m, areas, &reached, all, best)) {
            return false;
        }
        unsure = (bool)(unsure || areas->unsure);
    }
    areas->unsure = unsure;
    return true;
}

bool cp_measure_is_known(CpMeasure *m, uint32_t net, CpBoardLayer layer)
{
    return (bool)(cp_measure_mesh(m, net, layer) != NULL
                  && (m->coppers[m->copper_of[net] - 1U].broken & (1U << layer)) == 0U);
}

/* The largest area with one answer to each place where it is not clear if it is a neck. */
static bool find_largest(CpMeasure *m, const CpMeasurePad *pad, const CpMeasureHeatVias *vias, bool all, CpMeasureContact *best,
                         bool *unsure)
{
    const CpMeasureContact none = {.found = false};
    Candidates list = {.count = 0U, .narrow = 0};
    uint32_t layers = 0U;
    *best = none;
    *unsure = false;
    for (uint32_t i = 0U; i < vias->count; ++i) {
        layers |= vias->list[i].layers;
    }
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        CpMeasureAreas areas = {.net = pad->net, .layer = (CpBoardLayer)i, .pin = pad->ref.index,
                                .width = pad->width, .all = all};
        if (i == pad->layer || (layers & (1U << i)) == 0U) {
            continue;
        }
        if (!cp_measure_is_known(m, pad->net, (CpBoardLayer)i)
            || !compare_layer(m, &areas, vias, &list, best)) {
            return false;
        }
        *unsure = (bool)(*unsure || areas.unsure);
    }
    find_limits(&list, vias->count, best);
    return true;
}

static int64_t smaller(int64_t one, int64_t two)
{
    return one < two ? one : two;
}

CpMeasureRange cp_measure_range_of(CpMeasureRange one, CpMeasureRange two)
{
    const int64_t low = smaller(one.low - one.error, two.low - two.error);
    const int64_t high = -smaller(-one.high - one.error, -two.high - two.error);
    const int64_t middle = low + (high - low) / 2;
    const CpMeasureRange range = {middle, middle, high - middle};
    return range;
}

bool cp_measure_contact(CpMeasure *m, const CpMeasurePad *pad, const CpMeasureHeatVias *vias,
                        CpMeasureContact *best)
{
    CpMeasureContact more;
    bool unsure = false;
    if (!find_largest(m, pad, vias, false, best, &unsure)) {
        return false;
    }
    best->between[0] = best->size.area;
    best->between[1] = best->size.area;
    if (!unsure) {
        return true;
    }
    if (!find_largest(m, pad, vias, true, &more, &unsure)) {
        return false;
    }
    if (more.size.area == best->size.area && more.vias == best->vias) {
        return true;
    }
    const CpMeasureContact less = *best;
    *best = less.found ? less : more;
    best->range = cp_measure_range_of(less.range, more.range);
    best->least = (uint32_t)smaller(less.least, more.least);
    best->most = (uint32_t)-smaller(-(int64_t)less.most, -(int64_t)more.most);
    best->between[1] = more.size.area;
    best->between[0] = less.size.area;
    return true;
}
