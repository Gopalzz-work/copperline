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
 * no copper at the via. Then the first covered point of the trace gives the area.
 *
 * If more tracks go to the via on one layer, each of them gives an area. If these areas are
 * different, the layer change has no result, and the answer is incomplete. The order of the tracks
 * and of the nets in the file has no effect. */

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

/* Add the other end of a track, one time. */
static void add_line(CpMeasureHopSide *side, CpBoardPoint away)
{
    const uint32_t kept = side->count < (uint32_t)CP_MEASURE_HOP_LINES
        ? side->count : (uint32_t)CP_MEASURE_HOP_LINES;
    for (uint32_t i = 0U; i < kept; ++i) {
        if (side->away[i].x == away.x && side->away[i].y == away.y) {
            return;
        }
    }
    if (side->count < (uint32_t)CP_MEASURE_HOP_LINES) {
        side->away[side->count] = away;
    }
    side->count++;
}

/* Add the layers on which this node touches the via. */
static void add_touch(CpMeasure *m, const CpMeasureNode *via, const CpMeasureNode *node,
                      CpMeasureHop *hop)
{
    const uint32_t layers = cp_measure_nodes_layers(m, via, node);
    const CpBoardPoint away = far_end(m, node, hop->at);
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        if ((layers & (1U << i)) != 0U && square_apart(away, hop->at) > 0.0) {
            add_line(&hop->sides[i], away);
        }
    }
    hop->layers |= layers;
}

static void clear_side(CpMeasureHopSide *side, CpBoardPoint at)
{
    if (side->count == 0U) {
        side->away[0] = at; /* Only the point of the via itself. */
        side->count = 1U;
    }
    for (uint32_t i = 0U; i < (uint32_t)CP_MEASURE_NEAR; ++i) {
        for (uint32_t line = 0U; line < (uint32_t)CP_MEASURE_HOP_LINES; ++line) {
            side->spots[i][line] = no_spot;
            side->tied[i][line] = false;
        }
    }
}

/* Start a layer change without a reference. */
static void clear_spots(CpMeasureHop *hop)
{
    for (uint32_t i = 0U; i < (uint32_t)CP_GEOM_MAX_LAYERS; ++i) {
        clear_side(&hop->sides[i], hop->at);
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
            add_touch(m, via, &m->join.nodes[i], hop);
        }
    }
    if (count_bits(hop->layers) < 2U) {
        return true;
    }
    if (m->hops.count >= (uint32_t)CP_MEASURE_HOPS) {
        cp_measure_incomplete(m, "The traces have more than 2048 layer changes.");
        return false;
    }
    clear_spots(hop);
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

/* Look if this net is the reference nearer than the one that is known, or equally near. */
static void look_beneath(CpMeasure *m, const CpMeasureCover *cover, CpGeomSide line,
                         CpMeasureSpot *spot, bool *tied)
{
    for (uint32_t i = 0U; i < (uint32_t)RANKS && i <= spot->rank; ++i) {
        const uint32_t piece = cp_measure_cover_piece(m, cover, point_of_rank(line, i));
        if (piece > 0U) {
            const CpMeasureSpot found = {cover->net, (uint32_t)cover->layer, piece, i};
            *tied = (bool)(i == spot->rank);
            *spot = found;
            return;
        }
    }
}

/* Compare one layer change with the plane of one net. */
static void look_at_plane(CpMeasure *m, const CpMeasureReference *reference,
                          const CpMeasureCover *cover, CpMeasureHop *hop)
{
    const uint32_t bit = 1U << cover->layer;
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        CpMeasureHopSide *side = &hop->sides[i];
        /* The plane above comes before the plane below. */
        const uint32_t place = (reference->near[i] & (bit - 1U)) != 0U ? 1U : 0U;
        if ((hop->layers & (1U << i)) == 0U || (reference->near[i] & bit) == 0U) {
            continue;
        }
        for (uint32_t k = 0U; k < side->count && k < (uint32_t)CP_MEASURE_HOP_LINES; ++k) {
            const CpGeomSide line = {hop->at, side->away[k]};
            look_beneath(m, cover, line, &side->spots[place][k], &side->tied[place][k]);
        }
    }
}

/* Find the one area that all tracks of a layer have. A track without an area does not count.
 * Return false if there are two areas. */
static bool settle_side(const CpMeasureHopSide *side, uint32_t place, CpMeasureSpot *spot)
{
    bool clear = (bool)(side->count <= (uint32_t)CP_MEASURE_HOP_LINES);
    for (uint32_t i = 0U; i < side->count && i < (uint32_t)CP_MEASURE_HOP_LINES; ++i) {
        const CpMeasureSpot *next = &side->spots[place][i];
        if (next->net == CP_BOARD_NONE) {
            continue;
        }
        clear = (bool)(clear && !side->tied[place][i]
                       && (spot->net == CP_BOARD_NONE
                           || (spot->net == next->net && spot->piece == next->piece)));
        *spot = *next;
    }
    return clear;
}

/* Set the reference of each layer change. */
static void settle_hops(CpMeasure *m)
{
    size_t unclear = 0U;
    for (uint32_t i = 0U; i < m->hops.count; ++i) {
        CpMeasureHop *hop = &m->hops.list[i];
        for (uint32_t k = 0U; k < m->index->copper_count * (uint32_t)CP_MEASURE_NEAR; ++k) {
            const uint32_t layer = k / (uint32_t)CP_MEASURE_NEAR;
            const uint32_t place = k % (uint32_t)CP_MEASURE_NEAR;
            const bool clear = (bool)((hop->layers & (1U << layer)) == 0U
                || settle_side(&hop->sides[layer], place, &hop->spots[layer][place]));
            hop->unclear = (bool)(hop->unclear || !clear);
        }
        for (uint32_t k = 0U; hop->unclear && k < m->index->copper_count; ++k) {
            hop->spots[k][0] = no_spot;
            hop->spots[k][1] = no_spot;
        }
        unclear += hop->unclear ? 1U : 0U;
    }
    if (unclear > 0U) {
        cp_measure_say(m, "At ");
        cp_measure_say_count(m, unclear, "layer change");
        cp_measure_incomplete(m, ", more tracks go to one layer and have different reference "
                                 "planes there. The check does not know which one the return "
                                 "current uses.");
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
