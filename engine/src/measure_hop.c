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
 * no copper at the via. Then the first covered point of the trace gives the area. */

enum {
    RANKS = 6 /* The via itself, and this number of points of its trace minus 1. */
};

/* The distance of each point from the middle of the via, in nanometres. */
static const double rank_distance[RANKS] = {0.0, 250000.0, 500000.0, 1000000.0, 2000000.0,
                                            4000000.0};

static const CpMeasureSpot no_spot = {CP_BOARD_NONE, 0U, 0U, UINT32_MAX};

/* ---- Find the layer changes ----------------------------------------------------------- */

static double square_apart(CpBoardPoint one, CpBoardPoint two)
{
    const double x = (double)one.x - (double)two.x;
    const double y = (double)one.y - (double)two.y;
    return x * x + y * y;
}

/* The other end of a track, or the middle of another object. */
static CpBoardPoint far_end(const CpMeasure *m, const CpMeasureNode *node, CpBoardPoint at)
{
    if (node->ref.kind != CP_BOARD_KIND_TRACK) {
        return at;
    }
    const CpBoardSegment *track = &m->index->tracks[node->ref.index];
    return square_apart(track->start, at) > square_apart(track->end, at) ? track->start
                                                                         : track->end;
}

/* Add the layers on which this node touches the via. */
static void add_touch(CpMeasure *m, const CpMeasureNode *via, const CpMeasureNode *node,
                      CpMeasureHop *hop)
{
    const uint32_t layers = cp_measure_nodes_layers(m, via, node);
    const CpBoardPoint away = far_end(m, node, hop->at);
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        const bool first = (bool)((layers & (1U << i)) != 0U
                                  && ((hop->layers & (1U << i)) == 0U
                                      || square_apart(hop->away[i], hop->at) <= 0.0));
        hop->away[i] = first ? away : hop->away[i];
    }
    hop->layers |= layers;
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
static bool read_hop(CpMeasure *m, uint32_t node, CpMeasureHop hop)
{
    const CpMeasureNode *via = &m->join.nodes[node];
    CpGeomLink link;
    if (!cp_geom_board_link(m->index, via->ref, &link)) {
        return true;
    }
    hop.ref = via->ref;
    hop.box = via->box;
    hop.at = link.at;
    for (uint32_t i = 0U; i < m->join.count; ++i) {
        if (i != node) {
            add_touch(m, via, &m->join.nodes[i], &hop);
        }
    }
    if (count_bits(hop.layers) < 2U) {
        return true;
    }
    if (m->hops.count >= (uint32_t)CP_MEASURE_HOPS) {
        cp_measure_incomplete(m, "The traces have more than 2048 layer changes.");
        return false;
    }
    for (uint32_t i = 0U; i < (uint32_t)CP_GEOM_MAX_LAYERS; ++i) {
        hop.spots[i][0] = no_spot;
        hop.spots[i][1] = no_spot;
    }
    m->hops.list[m->hops.count] = hop;
    m->hops.count++;
    return true;
}

/* ---- The reference at a layer change ------------------------------------------------- */

/* A point of the trace beside a layer change, on one layer. */
static CpBoardPoint point_of_rank(CpGeomSide line, uint32_t rank)
{
    const double length = sqrt(square_apart(line.from, line.to));
    return rank == 0U || length <= 0.0
        ? line.from : cp_geom_at(line, fmin(1.0, rank_distance[rank] / length));
}

/* Look if this net is the reference nearer than the one that is known. */
static void look_beneath(CpMeasure *m, const CpMeasureCover *cover, CpGeomSide line,
                         CpMeasureSpot *spot)
{
    for (uint32_t i = 0U; i < (uint32_t)RANKS && i < spot->rank; ++i) {
        const uint32_t piece = cp_measure_cover_piece(m, cover, point_of_rank(line, i));
        if (piece > 0U) {
            const CpMeasureSpot found = {cover->net, (uint32_t)cover->layer, piece, i};
            *spot = found;
        }
    }
}

/* Compare one layer change with the plane of one net. */
static void look_at_plane(CpMeasure *m, const CpMeasureReference *reference,
                          const CpMeasureCover *cover, CpMeasureHop *hop)
{
    const uint32_t bit = 1U << cover->layer;
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        const CpGeomSide line = {hop->at, hop->away[i]};
        if ((hop->layers & (1U << i)) != 0U && (reference->near[i] & bit) != 0U) {
            /* The plane above comes before the plane below. */
            look_beneath(m, cover, line,
                         &hop->spots[i][(reference->near[i] & (bit - 1U)) != 0U ? 1U : 0U]);
        }
    }
}

/* Compare all layer changes with the plane of one net on one layer. */
static bool look_at_net(CpMeasure *m, const CpMeasureTraces *traces,
                        const CpMeasureReference *reference, CpMeasureSpot plane)
{
    for (uint32_t i = 0U; i < m->hops.count; ++i) {
        CpMeasureHop *hop = &m->hops.list[i];
        const CpMeasureTrace *trace = &traces->list[hop->trace];
        CpMeasureCover cover = {.pair = {trace->pair[0], trace->pair[1]}};
        if (trace->net == plane.net) {
            continue;
        }
        /* The cover stays the same until the pair changes. */
        if (!cp_measure_cover(m, plane.net, (CpBoardLayer)plane.layer, &cover)) {
            return false;
        }
        look_at_plane(m, reference, &cover, hop);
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
        const CpMeasureSpot plane = {planes.nets[i], layer, 0U, 0U};
        if (!look_at_net(m, traces, reference, plane)) {
            return false;
        }
    }
    return true;
}

static bool read_trace(CpMeasure *m, const CpMeasureTraces *traces, uint32_t number)
{
    const CpMeasureHop start = {.trace = number, .distance = -1};
    const uint32_t net = traces->list[number].net;
    /* A trace that is not there can have more layer changes. */
    (void)cp_measure_net_routed(m, net);
    if (!cp_measure_nodes_read(m, net)) {
        return false;
    }
    for (uint32_t i = 0U; i < m->join.count; ++i) {
        if (!read_hop(m, i, start)) {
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
    return true;
}
