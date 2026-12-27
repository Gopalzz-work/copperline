#include "measure_work.h"
#include <math.h>

/* The shortest way in the copper between the edges of two objects. */

enum {
    /* A path along arcs is shorter by up to this for one full turn. */
    TURN_ERROR = 6300,
    /* More than all errors of a way together. */
    AREA_MORE = 50000
};

/* One end of a way. The ports are in the middle of a round pad or via, and round is
 * then its radius: a way to its edge is shorter by the radius. For each other pad
 * the ports are on its edge. */
typedef struct {
    CpGeomPort *ports;
    uint32_t count;
    int64_t round;
    int64_t error;
} End;

/* The radius of an object with the same round copper on all layers, or 0. */
static int64_t round_of(const CpMeasure *m, CpBoardRef ref)
{
    const CpBoardCopper *copper = NULL;
    if (ref.kind == CP_BOARD_KIND_VIA && m->index->vias[ref.index].copper_count == 1U) {
        copper = &m->index->copper[m->index->vias[ref.index].first_copper];
    } else if (ref.kind == CP_BOARD_KIND_PAD && m->index->pads[ref.index].copper_count == 1U) {
        copper = &m->index->copper[m->index->pads[ref.index].first_copper];
    }
    return copper != NULL && copper->outline == CP_BOARD_OUTLINE_CIRCLE ? copper->size.x / 2 : 0;
}

/* One position in the middle for each layer that has copper. */
static CpGeomStatus middle_end(CpMeasure *m, CpBoardRef ref, uint32_t layers, End *end)
{
    CpGeomPort ports[CP_GEOM_MAX_LAYERS];
    uint32_t count = 0U;
    const CpGeomStatus status = cp_geom_board_ports(m->index, ref, &m->others, ports,
                                                    (uint32_t)CP_GEOM_MAX_LAYERS, &count);
    for (uint32_t i = 0U; status == CP_GEOM_OK && i < count; ++i) {
        if ((layers & (1U << ports[i].layer)) != 0U) {
            end->ports[end->count] = ports[i];
            end->count++;
        }
    }
    end->error = (int64_t)CP_GEOM_ROUND_ERROR_NM;
    return status;
}

/* Positions on the edge, on each layer that has copper. */
static CpGeomStatus rim_end(CpMeasure *m, CpBoardRef ref, uint32_t layers, End *end)
{
    CpGeomStatus status = CP_GEOM_OK;
    uint32_t used = 0U;
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        used += (layers & (1U << i)) != 0U
            && cp_board_copper_at(m->index, ref, (CpBoardLayer)i) != NULL ? 1U : 0U;
    }
    for (uint32_t i = 0U; used > 0U && status == CP_GEOM_OK && i < m->index->copper_count; ++i) {
        if ((layers & (1U << i)) == 0U
            || cp_board_copper_at(m->index, ref, (CpBoardLayer)i) == NULL) {
            continue;
        }
        CpGeomRim rim = {
            end->ports + end->count, (uint32_t)CP_GEOM_MAX_PORTS / used, 0U, 0};
        status = cp_geom_board_rim(m->index, ref, (CpBoardLayer)i, &m->others, &rim);
        end->count += rim.count;
        end->error = rim.error > end->error ? rim.error : end->error;
    }
    return status;
}

static bool make_end(CpMeasure *m, CpBoardRef ref, uint32_t layers, End *end)
{
    CpGeomStatus status = CP_GEOM_BAD_INPUT;
    if (ref.kind == CP_BOARD_KIND_PAD || ref.kind == CP_BOARD_KIND_VIA) {
        end->round = round_of(m, ref);
        status = end->round > 0 ? middle_end(m, ref, layers, end)
                                : rim_end(m, ref, layers, end);
    }
    if (status != CP_GEOM_OK) {
        cp_measure_geom_failed(m, status);
    }
    return (bool)(status == CP_GEOM_OK);
}

/* The layers of the way. offset is the layer of number 0 in the net. */
static uint32_t way_layers(const CpMeasure *m, const CpGeomPath *path, uint32_t offset)
{
    uint32_t layers = 0U;
    for (uint32_t i = 0U; i < path->stop_count; ++i) {
        layers |= 1U << (m->stops[i].layer + offset);
    }
    return layers;
}

/* Two objects that touch on one of the layers have a way without a length. */
static bool touching(CpMeasure *m, CpBoardRef from, CpBoardRef to, uint32_t layers,
                     CpMeasureWay *way)
{
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        CpGeomGap gap = {0, {0, 0}, {0, 0}};
        bool found = false;
        cp_geom_shapes_clear(&m->shapes);
        cp_geom_shapes_clear(&m->others);
        if ((layers & (1U << i)) != 0U
            && cp_measure_shapes(m, from, (CpBoardLayer)i, &m->shapes)
            && cp_measure_shapes(m, to, (CpBoardLayer)i, &m->others)
            && cp_measure_list_gap(m, &m->shapes, &m->others, &gap, &found)
            && found && gap.distance == 0) {
            const CpGeomStop stop = {gap.from, i};
            m->stops[0] = stop;
            way->found = true;
            way->layers = 1U << i;
            way->stop_count = 1U;
            return true;
        }
    }
    return false;
}

static bool find_way(CpMeasure *m, CpGeomNet *net, const End ends[2], uint32_t offset,
                     CpMeasureWay *way)
{
    const CpGeomEnds both = {ends[0].ports, ends[0].count, ends[1].ports, ends[1].count};
    CpGeomPath path = {.stops = m->stops, .stop_capacity = (uint32_t)CP_MEASURE_STOPS};
    const CpGeomStatus status = cp_geom_path(net, &both, &path);
    if (status == CP_GEOM_OFF_COPPER || status == CP_GEOM_NOT_CONNECTED) {
        return true;
    }
    if (status != CP_GEOM_OK) {
        cp_measure_geom_failed(m, status);
        return false;
    }
    const int64_t length = path.length - ends[0].round - ends[1].round;
    way->found = true;
    way->length = length > 0 ? length : 0;
    way->vertical = path.vertical;
    way->error = ends[0].error + ends[1].error + (int64_t)CP_GEOM_ROUND_ERROR_NM
        + (path.stop_count > 2U ? (int64_t)TURN_ERROR : 0);
    way->links = path.link_count;
    way->stop_count = path.stop_count;
    way->layers = way_layers(m, &path, offset);
    return true;
}

static uint32_t net_of(const CpMeasure *m, CpBoardRef ref)
{
    CpBoardFacts facts;
    return cp_board_facts(m->index, ref, &facts) ? facts.net : CP_BOARD_NONE;
}

/* Start or end in the middle of the copper on each layer. */
static bool middle_ends(CpMeasure *m, CpBoardRef from, CpBoardRef to, End ends[2])
{
    CpGeomStatus status = middle_end(m, from, UINT32_MAX, &ends[0]);
    status = status == CP_GEOM_OK ? middle_end(m, to, UINT32_MAX, &ends[1]) : status;
    ends[0].error = 0;
    ends[1].error = 0;
    if (status != CP_GEOM_OK) {
        cp_measure_geom_failed(m, status);
    }
    return (bool)(status == CP_GEOM_OK);
}

/* No part of the shortest way is farther from its start than its length, so the answer needs only
 * the copper there. Without a way it needs all copper. Two objects that touch need no other
 * copper. */
static void read_around(CpMeasure *m, CpBoardRef from, const CpMeasureWay *way, uint32_t layers)
{
    CpBoardFacts facts;
    const CpBoardLayerSet set = cp_measure_layer_set(layers);
    const bool known = cp_board_facts(m->index, from, &facts);
    if (!known || !way->found) {
        cp_measure_reads_copper(m, net_of(m, from), set, NULL);
        return;
    }
    const CpBoardBox box = cp_measure_larger_box(facts.box, way->length + way->vertical
                                                                + (int64_t)AREA_MORE);
    if (way->stop_count > 1U) {
        cp_measure_reads_copper(m, facts.net, set, &box);
    } else {
        cp_measure_reads_area_of(m, facts.net, set, box);
    }
}

/* The ways of one net on the layers. single is true for one layer without vias. */
static bool make_way(CpMeasure *m, CpBoardRef from, CpBoardRef to, uint32_t layers, bool single,
                     uint32_t offset, CpMeasureWay *way)
{
    const uint32_t net = net_of(m, from);
    End ends[2] = {{m->ports[0], 0U, 0, 0}, {m->ports[1], 0U, 0, 0}};
    if (touching(m, from, to, layers, way)) {
        return true;
    }
    if (!make_end(m, from, layers, &ends[0]) || !make_end(m, to, layers, &ends[1])) {
        return false;
    }
    if (ends[0].count == 0U || ends[1].count == 0U) {
        return true;
    }
    for (uint32_t i = 0U; single && i < 2U; ++i) {
        for (uint32_t k = 0U; k < ends[i].count; ++k) {
            ends[i].ports[k].layer = 0U;
        }
    }
    CpGeomNet *geom = single ? cp_measure_piece_net(m, net, (CpBoardLayer)offset,
                                                    ends[0].ports[0].at)
                             : cp_measure_net(m, net);
    return (bool)(geom != NULL && find_way(m, geom, ends, offset, way));
}

static bool find_ends(CpMeasure *m, CpBoardRef from, CpBoardRef to, uint32_t layers, bool single,
                      uint32_t offset, CpMeasureWay *way)
{
    const CpMeasureWay none = {false, 0, 0, 0, 0U, 0U, 0U};
    const uint32_t net = net_of(m, from);
    const bool alone = m->alone;
    const bool unchecked = m->unchecked;
    *way = none;
    if (net == CP_BOARD_NONE || net != net_of(m, to)) {
        return true;
    }
    m->alone = true;
    m->unchecked = (bool)(unchecked || !alone);
    const bool good = make_way(m, from, to, layers, single, offset, way);
    m->alone = alone;
    m->unchecked = unchecked;
    if (!alone) {
        read_around(m, from, way, layers);
    }
    return good;
}

bool cp_measure_way(CpMeasure *m, CpBoardRef from, CpBoardRef to, CpMeasureWay *way)
{
    return find_ends(m, from, to, cp_measure_all_layers(m), false, 0U, way);
}

bool cp_measure_layer_way(CpMeasure *m, CpBoardRef from, CpBoardRef to, CpBoardLayer layer,
                          CpMeasureWay *way)
{
    return find_ends(m, from, to, 1U << layer, true, layer, way);
}

/* The middle of a new via: see cp_measure_trial_new_via. */
static void new_via_end(const CpMeasure *m, uint32_t edit, End *end)
{
    const CpGeomPort port = {m->fix.edits[edit].at, 0U, 0};
    end->ports[0] = port;
    end->count = 1U;
    end->round = m->fix.edits[edit].width / 2;
    end->error = (int64_t)CP_GEOM_ROUND_ERROR_NM;
}

bool cp_measure_trial_way(CpMeasure *m, CpBoardRef from, CpBoardRef to, CpBoardLayer layer,
                          CpMeasureWay *way)
{
    const CpMeasureWay none = {false, 0, 0, 0, 0U, 0U, 0U};
    const uint32_t layers = 1U << layer;
    End ends[2] = {{m->ports[0], 0U, 0, 0}, {m->ports[1], 0U, 0, 0}};
    *way = none;
    if (to.kind == CP_BOARD_KIND_NONE) {
        new_via_end(m, to.index, &ends[1]);
    } else if (touching(m, from, to, layers, way)) {
        return true;
    } else if (!make_end(m, to, layers, &ends[1])) {
        return false;
    } else {
        /* It is a via or a pad of the board. */
    }
    if (!make_end(m, from, layers, &ends[0])) {
        return false;
    }
    for (uint32_t i = 0U; i < 2U; ++i) {
        for (uint32_t k = 0U; k < ends[i].count; ++k) {
            ends[i].ports[k].layer = 0U;
        }
    }
    if (ends[0].count == 0U || ends[1].count == 0U) {
        return true;
    }
    return (bool)(cp_geom_net_layer(&m->trial_geom, layer, &m->trial_layer) == CP_GEOM_OK
                  && find_way(m, &m->trial_layer, ends, layer, way));
}

bool cp_measure_port_way(CpMeasure *m, uint32_t count, CpBoardRef to, CpMeasureWay *way)
{
    const CpMeasureWay none = {false, 0, 0, 0, 0U, 0U, 0U};
    End ends[2] = {{m->ports[0], count, 0, 0}, {m->ports[1], 0U, 0, 0}};
    *way = none;
    if (!make_end(m, to, UINT32_MAX, &ends[1])) {
        return false;
    }
    CpGeomNet *geom = cp_measure_net(m, net_of(m, to));
    return (bool)(geom != NULL
                  && (count == 0U || ends[1].count == 0U || find_way(m, geom, ends, 0U, way)));
}

bool cp_measure_middle_way(CpMeasure *m, CpBoardRef from, CpBoardRef to, CpMeasureWay *way)
{
    const CpMeasureWay none = {false, 0, 0, 0, 0U, 0U, 0U};
    const uint32_t net = net_of(m, from);
    End ends[2] = {{m->ports[0], 0U, 0, 0}, {m->ports[1], 0U, 0, 0}};
    *way = none;
    if (net == CP_BOARD_NONE || net != net_of(m, to)) {
        return true;
    }
    cp_measure_reads_net(m, net);
    if (!middle_ends(m, from, to, ends)) {
        return false;
    }
    if (ends[0].count == 0U || ends[1].count == 0U) {
        return true;
    }
    CpGeomNet *geom = cp_measure_net(m, net);
    return (bool)(geom != NULL && find_way(m, geom, ends, 0U, way));
}
