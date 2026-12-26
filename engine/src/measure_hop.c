#include "measure_return.h"
#include <math.h>
#include "geom_math.h"

/* The layer changes of a trace, and the ground vias beside them.
 *
 * A via, or a pad with a plated hole, changes the layer of the trace if other copper of the
 * net touches it on two layers. On each of these layers the trace has its reference plane.
 * If the reference is not the same area on both layers, the return current changes its plane
 * too, and it needs a ground via that is on both areas.
 *
 * The via is in a clearance hole of the plane. If that hole is a part of a slot, the plane has
 * no copper at the via. Then the first place of the trace above the plane gives the area: see
 * measure_hop_way.c. The openings of the plane give this place exactly.
 *
 * If the trace has branches at the via, each of them gives an area. If these areas are different, the
 * layer change has no result, and the answer is incomplete. This is also so if a branch goes on for
 * more than 4 mm without an area, or if the net goes on in a zone or a drawn shape before the first
 * area: nobody knows then where the current goes. The order of the tracks and of the nets in the file has no effect. */

static const CpMeasureSpot no_spot = {CP_BOARD_NONE, 0U, 0U};

enum {
    SAME = 10,       /* The ends of an opening are rounded. */
    BEHIND = 2000    /* A point is surely above the area behind its edge. */
};

/* ---- Find the layer changes ----------------------------------------------------------- */

/* Start a layer change without a reference. */
static void clear_spots(CpMeasureHop *hop)
{
    for (uint32_t i = 0U; i < (uint32_t)CP_GEOM_MAX_LAYERS; ++i) {
        for (uint32_t k = 0U; k < (uint32_t)CP_MEASURE_NEAR; ++k) {
            hop->spots[i][k] = no_spot;
        }
    }
}

static uint32_t count_bits(uint32_t bits)
{
    uint32_t count = 0U;
    for (uint32_t i = 0U; i < (uint32_t)CP_GEOM_MAX_LAYERS; ++i) {
        count += (bits >> i) & 1U;
    }
    return count;
}

/* A node of the net can be a via that changes the layer. */
static bool read_hop(CpMeasure *m, const CpMeasureNode *via, uint32_t trace)
{
    /* The place after the last one is for a via that is perhaps no layer change. */
    CpMeasureHop *hop = &m->hops.list[m->hops.count];
    CpGeomLink link;
    if (!cp_geom_board_link(m->index, via->ref, &link)) {
        return true;
    }
    cp_measure_zero(hop, sizeof *hop);
    hop->trace = trace;
    hop->distance = -1;
    hop->ref = via->ref;
    hop->box = via->box;
    hop->at = link.at;
    for (uint32_t i = 0U; i < m->join.count; ++i) {
        if (&m->join.nodes[i] != via) {
            hop->layers |= cp_measure_nodes_layers(m, via, &m->join.nodes[i]);
        }
    }
    if (count_bits(hop->layers) < 2U) {
        return true;
    }
    if (m->hops.count >= (uint32_t)CP_MEASURE_HOPS) {
        cp_measure_give_up(m, "The traces have more than 2048 layer changes.");
        return false;
    }
    clear_spots(hop);
    m->hops.count++;
    return cp_measure_hop_way(m, hop, via);
}

/* ---- The reference at a layer change ------------------------------------------------- */

/* A part before this one has an area, so this part does not count. */
static bool is_behind(const CpMeasureHops *hops, const CpMeasureHopPoint *point, uint32_t place)
{
    uint32_t before = point->before;
    while (before != CP_BOARD_NONE && hops->points[before].spots[place].net == CP_BOARD_NONE) {
        before = hops->points[before].before;
    }
    return (bool)(before != CP_BOARD_NONE);
}

/* The place on the line at this distance from its start. */
static CpBoardPoint place_on(const CpMeasureHopPoint *point, double distance)
{
    const CpGeomSide line = {point->from, point->to};
    const double length = cp_geom_span(line);
    return length > 0.0 ? cp_geom_at(line, fmin(distance / length, 1.0)) : point->from;
}

/* The distance from the start of the part to the first place above the plane. It is below 0 without
 * one. */
static bool find_first(CpMeasure *m, const CpMeasureCover *cover, const CpMeasureHopPoint *point,
                       double *first)
{
    const CpBoardPoint ends[2] = {point->from, point->to};
    const CpGeomShape line = {ends, 2U, 0, false};
    const double length = cp_measure_span(point->from, point->to);
    CpGeomCover found = {.openings = m->opens.found, .capacity = (uint32_t)CP_MEASURE_OPENS};
    *first = 0.0;
    if (length <= 0.0) {
        *first = cp_measure_is_covered(m, cover, point->from) ? 0.0 : -1.0;
        return true;
    }
    if (!cp_measure_openings(m, cover, &line, &found)) {
        return false;
    }
    for (uint32_t i = 0U; i < found.count; ++i) {
        if (cp_measure_span(point->from, found.openings[i].from) <= *first + (double)SAME) {
            *first = fmax(*first, cp_measure_span(point->from, found.openings[i].to));
        }
    }
    *first = *first >= length - (double)SAME ? -1.0 : *first;
    return true;
}

/* Compare the parts of one layer change with the plane of one net. */
static bool look_at_plane(CpMeasure *m, const CpMeasureReference *reference,
                          const CpMeasureCover *cover, const CpMeasureHop *hop)
{
    const uint32_t bit = 1U << cover->layer;
    for (uint32_t i = hop->first_point; i < hop->end_point; ++i) {
        CpMeasureHopPoint *point = &m->hops.points[i];
        /* The plane above comes before the plane below. */
        const uint32_t place = (reference->near[point->layer] & (bit - 1U)) != 0U ? 1U : 0U;
        double first = 0.0;
        if ((reference->near[point->layer] & bit) == 0U || is_behind(&m->hops, point, place)) {
            continue;
        }
        if (!find_first(m, cover, point, &first)) {
            return false;
        }
        const bool known = (bool)(point->spots[place].net != CP_BOARD_NONE);
        if (first < 0.0 || (known && first > point->reached[place] + (double)SAME)) {
            continue;
        }
        const CpMeasureSpot found = {
            cover->net, (uint32_t)cover->layer,
            cp_measure_cover_piece(m, cover, place_on(point, first > 0.0 ? first + (double)BEHIND
                                                                         : 0.0))};
        point->tied[place] = (bool)(known && first + (double)SAME >= point->reached[place]);
        point->spots[place] = found;
        point->reached[place] = first;
    }
    return true;
}

/* Find the one area that all branches of a layer have. Return false if there are two areas. */
static bool settle_side(const CpMeasureHops *hops, const CpMeasureHop *hop, CpMeasureSpot side,
                        CpMeasureSpot *spot)
{
    const uint32_t place = side.piece;
    bool clear = true;
    for (uint32_t i = hop->first_point; i < hop->end_point; ++i) {
        const CpMeasureHopPoint *point = &hops->points[i];
        const CpMeasureSpot *next = &point->spots[place];
        if (point->layer != side.layer || next->net == CP_BOARD_NONE
            || is_behind(hops, point, place)) {
            continue;
        }
        clear = (bool)(clear && !point->tied[place] && next->piece != 0U
                       && (spot->net == CP_BOARD_NONE
                           || (spot->net == next->net && spot->piece == next->piece)));
        *spot = *next;
    }
    return clear;
}

/* The net goes on from this part before the first area: in other copper, or behind the last part. */
static bool goes_on(const CpMeasureHops *hops, const CpMeasureHopPoint *point)
{
    bool found = false;
    bool at_start = false;
    for (uint32_t i = 0U; i < (uint32_t)CP_MEASURE_NEAR; ++i) {
        const bool own = (bool)(point->spots[i].net != CP_BOARD_NONE);
        found = (bool)(found || own || is_behind(hops, point, i));
        at_start = (bool)(at_start || (own && point->reached[i] <= 0.0) || is_behind(hops, point, i));
    }
    return (bool)((point->last && !found) || (point->leaks && !at_start));
}

/* The trace goes on from this layer change without an area on this layer. */
static bool is_lost(const CpMeasureHops *hops, const CpMeasureHop *hop, uint32_t layer)
{
    bool lost = false;
    for (uint32_t i = hop->first_point; !lost && i < hop->end_point; ++i) {
        lost = (bool)(hops->points[i].layer == layer && goes_on(hops, &hops->points[i]));
    }
    return lost;
}

/* Set the reference on each layer. Return false if the branches have different ones. */
static bool settle_hop(const CpMeasure *m, CpMeasureHop *hop)
{
    bool clear = true;
    for (uint32_t k = 0U; k < m->index->copper_count * (uint32_t)CP_MEASURE_NEAR; ++k) {
        const uint32_t layer = k / (uint32_t)CP_MEASURE_NEAR;
        const uint32_t place = k % (uint32_t)CP_MEASURE_NEAR;
        const CpMeasureSpot side = {CP_BOARD_NONE, layer, place};
        clear = (bool)(settle_side(&m->hops, hop, side, &hop->spots[layer][place]) && clear);
    }
    return clear;
}

/* Set the reference of each layer change. */
static void settle_hops(CpMeasure *m)
{
    size_t different = 0U;
    size_t lost = 0U;
    for (uint32_t i = 0U; i < m->hops.count; ++i) {
        CpMeasureHop *hop = &m->hops.list[i];
        const bool clear = settle_hop(m, hop);
        bool open = false;
        for (uint32_t k = 0U; clear && k < m->index->copper_count; ++k) {
            open = (bool)(open || is_lost(&m->hops, hop, k));
        }
        different += clear ? 0U : 1U;
        lost += open ? 1U : 0U;
        hop->unclear = (bool)(!clear || open);
        if (hop->unclear) {
            clear_spots(hop);
        }
    }
    if (different > 0U) {
        cp_measure_say(m, "At ");
        cp_measure_say_count(m, different, "layer change");
        cp_measure_incomplete(m, ", more tracks go to one layer and have different reference "
                                 "planes there. The check does not know which one the return "
                                 "current uses.");
    }
    if (lost > 0U) {
        cp_measure_say(m, "At ");
        cp_measure_say_count(m, lost, "layer change");
        cp_measure_incomplete(m, ", the trace has no plane for more than 4 mm, or it goes on in a "
                                 "zone or a drawn shape before it comes to a plane. So its "
                                 "reference is not known there. See return.plane_crossings.");
    }
}

/* Compare all layer changes with the plane of one net on one layer. */
static bool look_at_net(CpMeasure *m, const CpMeasureTraces *traces,
                        const CpMeasureReference *reference, CpMeasureSpot plane)
{
    for (uint32_t i = 0U; i < m->hops.count; ++i) {
        CpMeasureHop *hop = &m->hops.list[i];
        const CpMeasureTrace *trace = &traces->list[hop->trace];
        CpMeasureCover cover;
        if (trace->net == plane.net) {
            continue;
        }
        /* The cover stays the same until the pair changes. */
        if (!cp_measure_cover(m, plane.net, (CpBoardLayer)plane.layer, trace->pair, &cover)) {
            return false;
        }
        if (!look_at_plane(m, reference, &cover, hop)) {
            return false;
        }
    }
    return true;
}

static bool look_at_layer(CpMeasure *m, const CpMeasureTraces *traces,
                          const CpMeasureReference *reference, uint32_t layer)
{
    CpMeasureNetList planes;
    if (!cp_measure_plane_nets(m, (CpBoardLayer)layer, &planes)) {
        return false;
    }
    for (uint32_t i = 0U; i < planes.count; ++i) {
        const CpMeasureSpot plane = {planes.nets[i], layer, 0U};
        if (!look_at_net(m, traces, reference, plane)) {
            return false;
        }
    }
    return true;
}

static bool read_trace(CpMeasure *m, const CpMeasureTraces *traces, uint32_t number)
{
    const uint32_t net = traces->list[number].net;
    /* A trace that is not there can have more layer changes. */
    (void)cp_measure_net_routed(m, net);
    if (!cp_measure_nodes_read(m, net)) {
        return false;
    }
    for (uint32_t i = 0U; i < m->join.count; ++i) {
        if (!read_hop(m, &m->join.nodes[i], number)) {
            return false;
        }
    }
    return true;
}

bool cp_measure_read_hops(CpMeasure *m, const CpMeasureTraces *traces)
{
    CpMeasureReference reference;
    uint32_t layers = 0U;
    m->hops.count = 0U;
    m->hops.point_count = 0U;
    m->hops.full = false;
    if (!cp_measure_reference(m, &reference)) {
        return false;
    }
    for (uint32_t i = 0U; i < traces->count; ++i) {
        if (!read_trace(m, traces, i)) {
            return false;
        }
    }
    for (uint32_t i = 0U; i < m->hops.count; ++i) {
        layers |= m->hops.list[i].layers;
    }
    if (!cp_measure_reference_known(m, &reference, layers)) {
        return false;
    }
    layers = cp_measure_near_layers(&reference, layers);
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        if ((layers & (1U << i)) != 0U && !look_at_layer(m, traces, &reference, i)) {
            return false;
        }
    }
    settle_hops(m);
    return true;
}
