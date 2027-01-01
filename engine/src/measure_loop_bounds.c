#include "measure_work.h"
#include <math.h>
#include "geom_math.h"

/* The ways of the current between the pads of a loop, and the bounds of its inductance.
 *
 * There can be more than one way for the current. Each way alone gives an upper bound, so this
 * file compares the shortest way and that through the nearest vias to a plane, and uses the
 * better one. */

static const double NM = 1e-6;
/* A smaller piece of copper is no mirror: 25 mm2 in square nanometres. */
static const int64_t PLANE_AREA = 25000000000000;
/* A via that is farther from a pad does not count for the area of a loop. */
static const double NEAREST = 5000000.0;

static CpBoardRef pad_ref(uint32_t pad)
{
    const CpBoardRef ref = {CP_BOARD_KIND_PAD, pad};
    return ref;
}

uint32_t cp_measure_loop_layer(const CpMeasure *m, uint32_t pad)
{
    return m->index->footprints[m->index->pads[pad].footprint].bottom
        ? m->index->copper_count - 1U : 0U;
}

/* ---- The ways ------------------------------------------------------------------------------- */

/* An end of a way: a pad, or a hole. */
typedef struct {
    uint32_t pad; /* Or CP_BOARD_NONE. */
    CpGeomStop stop;
    double width;
} End;

/* The smaller side of a pad in mm. */
static double pad_width(const CpMeasure *m, uint32_t pad)
{
    const CpBoardCopper *copper =
        cp_board_copper_at(m->index, pad_ref(pad), (CpBoardLayer)cp_measure_loop_layer(m, pad));
    const CpBoardBox box = m->index->pads[pad].box;
    const double wide = (double)box.max.x - (double)box.min.x;
    const double high = (double)box.max.y - (double)box.min.y;
    const double least = copper != NULL && copper->outline != CP_BOARD_OUTLINE_CUSTOM
        ? fmin((double)copper->size.x, (double)copper->size.y) : fmin(wide, high);
    return fmax(0.05, least * NM);
}

/* The middle of a pad on the side of its part. */
static bool pad_end(CpMeasure *m, uint32_t pad, End *end)
{
    CpGeomPort ports[CP_GEOM_MAX_LAYERS];
    uint32_t count = 0U;
    const uint32_t layer = cp_measure_loop_layer(m, pad);
    const CpGeomStatus status = cp_geom_board_ports(m->index, pad_ref(pad), &m->others, ports,
                                                    (uint32_t)CP_GEOM_MAX_LAYERS, &count);
    if (status != CP_GEOM_OK) {
        cp_measure_geom_failed(m, status);
        return false;
    }
    const End none = {pad, {m->index->pads[pad].position, layer}, pad_width(m, pad)};
    *end = none;
    for (uint32_t i = 0U; i < count; ++i) {
        if (i == 0U || ports[i].layer == layer) {
            end->stop.at = ports[i].at;
        }
    }
    return true;
}

/* The ports of an end: a pad on each of its layers, or a hole on one layer. */
static uint32_t read_ports(CpMeasure *m, const End *end, CpGeomPort *ports)
{
    uint32_t count = 0U;
    if (end->pad == CP_BOARD_NONE) {
        const CpGeomPort port = {end->stop.at, end->stop.layer, 0};
        ports[0] = port;
        return 1U;
    }
    return cp_geom_board_ports(m->index, pad_ref(end->pad), &m->others, ports,
                               (uint32_t)CP_GEOM_MAX_LAYERS, &count) == CP_GEOM_OK ? count : 0U;
}

/* All of the last way is so far from the edge of the area that the copper beside it is known. A
 * piece can be MORE beside the way, and the bounds look CP_LOOP_REACH_MM farther. */
static bool is_known(CpMeasure *m, uint32_t stop_count)
{
    enum { MORE = 1600000 };
    const CpBoardBox inner = cp_measure_larger_box(
        m->loop.area, -(int64_t)MORE - (int64_t)llround(CP_LOOP_REACH_MM / NM));
    bool known = true;
    for (uint32_t i = 0U; m->loop.cut && known && i < stop_count; ++i) {
        known = cp_measure_box_has(inner, m->stops[i].at);
    }
    m->loop.outside = (bool)(m->loop.outside || !known);
    return known;
}

/* Add the shortest way between two ends. Return false without one. */
static bool add_path(CpMeasure *m, CpLoopWay *way, const End *from, const End *to)
{
    CpGeomNet *net = cp_measure_loop_net(m, way->side);
    CpGeomPath path = {.stops = m->stops, .stop_capacity = (uint32_t)CP_MEASURE_STOPS};
    const CpGeomEnds ends = {m->ports[0], read_ports(m, from, m->ports[0]), m->ports[1],
                             read_ports(m, to, m->ports[1])};
    if (net == NULL || ends.from_count == 0U || ends.to_count == 0U) {
        return false;
    }
    const CpGeomStatus status = cp_geom_path(net, &ends, &path);
    if (status == CP_GEOM_OFF_COPPER || status == CP_GEOM_NOT_CONNECTED) {
        return false;
    }
    if (status != CP_GEOM_OK) {
        cp_measure_geom_failed(m, status);
        return false;
    }
    if (!is_known(m, path.stop_count)) {
        return false;
    }
    const CpGeomStop first = {m->stops[0].at, from->stop.layer};
    const CpGeomStop last = m->stops[path.stop_count - 1U];
    const CpMeasureLoopEnds both = {{from->pad != CP_BOARD_NONE, to->pad != CP_BOARD_NONE},
                                    {from->width, to->width}};
    /* The current of a pad with a hole starts on the side of the part. */
    const bool good = (bool)(cp_measure_loop_via(&m->loop, way, &first, m->stops[0].layer,
                                                 from->width / 4.0)
                             && cp_measure_loop_add(m, way, &both, path.stop_count)
                             && cp_measure_loop_via(&m->loop, way, &last, to->stop.layer,
                                                    to->width / 4.0));
    m->loop.full = (bool)(m->loop.full || !good);
    return good;
}

static void clear_way(CpLoopWay *way, CpLoopSide side)
{
    way->found = false;
    way->side = side;
    way->count = 0U;
    way->place_count = 0U;
    way->mirrors[0] = CP_BOARD_NONE;
    way->mirrors[1] = CP_BOARD_NONE;
}

/* The piece of copper of a net at a hole on one layer, or 0. */
static int32_t part_of_link(const CpGeomNet *net, uint32_t link, uint32_t layer)
{
    const int32_t triangle = net->state[link * net->layer_count + layer].triangle;
    return (net->links[link].layers & (1U << layer)) != 0U && triangle >= 0
        ? net->layers[layer].triangles[triangle].part : 0;
}

/* The nearest hole from the copper of a pad to a plane. plane is the piece of copper there: 0
 * for each piece, and then it becomes that of the hole. If two are equally near, their places decide and not their order. */
static uint32_t nearest_link(const CpGeomNet *net, const End *pad, uint32_t layer,
                             int32_t *plane)
{
    uint32_t best = CP_BOARD_NONE;
    double least = INFINITY;
    int32_t own = 0;
    int32_t found = *plane;
    if (cp_geom_part_at(&net->layers[pad->stop.layer], pad->stop.at, &own) != CP_GEOM_OK
        || own <= 0) {
        return best;
    }
    for (uint32_t i = 0U; i < net->link_count; ++i) {
        const int32_t part = part_of_link(net, i, layer);
        const CpGeomSide side = {pad->stop.at, net->links[i].at};
        if (part > 0 && (*plane == 0 || part == *plane)
            && part_of_link(net, i, pad->stop.layer) == own
            && (cp_geom_span(side) < least
                || (best != CP_BOARD_NONE && !(cp_geom_span(side) > least) && cp_measure_is_before(side.to, net->links[best].at)))) {
            least = cp_geom_span(side);
            best = i;
            found = part;
        }
    }
    *plane = found;
    return best;
}

/* Add the shortest way between two holes in the copper of one layer. Return false without one. */
static bool add_in_plane(CpMeasure *m, CpLoopWay *way, const CpGeomStop stops[2],
                         const CpMeasureLoopEnds *ends)
{
    const CpGeomNet *net = cp_measure_loop_net(m, way->side);
    CpGeomNet plane;
    CpGeomPath path = {.stops = m->stops, .stop_capacity = (uint32_t)CP_MEASURE_STOPS};
    const CpGeomPort ports[2] = {{stops[0].at, 0U, 0}, {stops[1].at, 0U, 0}};
    const CpGeomEnds both = {&ports[0], 1U, &ports[1], 1U};
    if (net == NULL || cp_geom_net_layer(net, stops[0].layer, &plane) != CP_GEOM_OK) {
        return false;
    }
    const CpGeomStatus status = cp_geom_path(&plane, &both, &path);
    if (status != CP_GEOM_OK) {
        if (status != CP_GEOM_OFF_COPPER && status != CP_GEOM_NOT_CONNECTED) {
            cp_measure_geom_failed(m, status);
        }
        return false;
    }
    for (uint32_t i = 0U; i < path.stop_count; ++i) {
        m->stops[i].layer = stops[0].layer;
    }
    return (bool)(is_known(m, path.stop_count)
                  && cp_measure_loop_add(m, way, ends, path.stop_count));
}

/* Add the way through the nearest holes to a plane, and in the plane. */
static bool add_plane_way(CpMeasure *m, CpLoopWay *way, const End ends[2], uint32_t layer)
{
    const CpGeomNet *net = cp_measure_loop_net(m, way->side);
    int32_t plane = 0;
    if (net == NULL || ends[0].stop.layer == layer || ends[1].stop.layer == layer) {
        return false;
    }
    const uint32_t first = nearest_link(net, &ends[0], layer, &plane);
    const uint32_t second = nearest_link(net, &ends[1], layer, &plane);
    if (first == CP_BOARD_NONE || second == CP_BOARD_NONE || first == second) {
        return false;
    }
    const double one = cp_measure_loop_radius(&net->links[first]);
    const double two = cp_measure_loop_radius(&net->links[second]);
    const End out = {CP_BOARD_NONE, {net->links[first].at, ends[0].stop.layer}, 2.0 * one};
    const End back = {CP_BOARD_NONE, {net->links[second].at, ends[1].stop.layer}, 2.0 * two};
    const CpGeomStop stops[2] = {{out.stop.at, layer}, {back.stop.at, layer}};
    const CpMeasureLoopEnds flat = {{false, false}, {2.0 * one, 2.0 * two}};
    return (bool)(add_path(m, way, &ends[0], &out)
                  && cp_measure_loop_via(&m->loop, way, &out.stop, layer, one)
                  && add_in_plane(m, way, stops, &flat)
                  && cp_measure_loop_via(&m->loop, way, &stops[1], back.stop.layer, two)
                  && add_path(m, way, &back, &ends[1]));
}

/* Make both ways of one net. Return false without a way. */
static bool make_ways(CpMeasure *m, CpLoopSide side, const End ends[2])
{
    CpLoopWay *shortest = &m->loop.ways[side == CP_LOOP_SUPPLY ? 0 : 2];
    CpLoopWay *planes = &m->loop.ways[side == CP_LOOP_SUPPLY ? 1 : 3];
    const uint32_t count = m->index->copper_count;
    clear_way(shortest, side);
    clear_way(planes, side);
    shortest->found = add_path(m, shortest, &ends[0], &ends[1]);
    for (uint32_t i = 0U; shortest->found && !planes->found && i < count; ++i) {
        /* The plane nearest to the capacitor comes first. */
        const uint32_t layer = ends[side == CP_LOOP_SUPPLY ? 0 : 1].stop.layer == 0U
            ? i : count - 1U - i;
        if ((m->loop.planes[side] & (1U << layer)) != 0U) {
            clear_way(planes, side);
            planes->found = add_plane_way(m, planes, ends, layer);
        }
    }
    return shortest->found;
}

/* ---- The bounds ----------------------------------------------------------------------------- */

/* The layers on which one of the nets has enough copper to be a mirror. If both have, it is
 * the net with more copper. */
static bool find_planes(CpMeasure *m)
{
    m->loop.planes[0] = 0U;
    m->loop.planes[1] = 0U;
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        const CpGeomMesh *supply = cp_measure_loop_mesh(cp_measure_loop_net(m, CP_LOOP_SUPPLY), i);
        const int64_t first = supply != NULL ? supply->area : 0;
        const CpGeomMesh *ground = cp_measure_loop_mesh(cp_measure_loop_net(m, CP_LOOP_GROUND), i);
        const int64_t second = ground != NULL ? ground->area : 0;
        if (supply == NULL || ground == NULL) {
            return false;
        }
        if (first >= PLANE_AREA || second >= PLANE_AREA) {
            m->loop.planes[second >= first ? 1 : 0] |= 1U << i;
        }
    }
    return true;
}

/* The two parts close the loop. */
static bool make_parts(CpMeasure *m, const End supply[2], const End ground[2])
{
    CpLoopWay *way = &m->loop.ways[4];
    const CpGeomStop chip[2] = {supply[1].stop, ground[0].stop};
    const CpGeomStop capacitor[2] = {ground[1].stop, supply[0].stop};
    clear_way(way, CP_LOOP_PARTS);
    return (bool)(cp_measure_loop_part(&m->loop, way, chip,
                                       fmin(supply[1].width, ground[0].width))
                  && cp_measure_loop_part(&m->loop, way, capacitor,
                                          fmin(ground[1].width, supply[0].width)));
}

/* Read all copper of both nets. */
static bool read_all(CpMeasure *m)
{
    const uint32_t *nets = m->loop.nets;
    m->loop.trials[0] = nets[0];
    m->loop.trials[1] = nets[1];
    if (m->fix.count > 0U) {
        /* The second trial needs its net in the store: no other check has read it perhaps. */
        return (bool)(cp_measure_net(m, nets[1]) != NULL && cp_measure_trial(m, nets[0]) != NULL
                      && cp_measure_trial_more(m, nets[1]) != NULL);
    }
    return (bool)(cp_measure_net(m, nets[0]) != NULL && cp_measure_net(m, nets[1]) != NULL);
}

/* The box of a pad and of the via that is the nearest to it. The current goes to a plane there. */
static CpBoardBox box_of_pad(const CpMeasure *m, uint32_t number)
{
    const CpBoardPad *pad = &m->index->pads[number];
    const uint32_t count = m->index->nets[pad->net].via_count + m->fix.count;
    CpBoardBox nearest = pad->box;
    double least = NEAREST;
    for (uint32_t i = 0U; i < count; ++i) {
        CpBoardPoint at = {0, 0};
        if (!cp_measure_trial_via(m, pad->net, &at, i)) {
            continue;
        }
        const CpBoardBox via = {at, at};
        const double gap = cp_measure_box_gap(pad->box, via);
        if (gap < least || (!(gap > least) && cp_measure_is_before(at, nearest.min))) {
            least = gap;
            nearest = via;
        }
    }
    return cp_measure_both_boxes(pad->box, nearest);
}

bool cp_measure_loop_read(CpMeasure *m, const CpMeasureLoopPads *pads, uint32_t attempt)
{
    enum { AROUND = 5500000 };
    cp_measure_trial_end(m);
    m->loop.outside = false;
    m->loop.full = false;
    m->loop.nets[CP_LOOP_SUPPLY] = m->index->pads[pads->capacitor[CP_LOOP_SUPPLY]].net;
    m->loop.nets[CP_LOOP_GROUND] = m->index->pads[pads->capacitor[CP_LOOP_GROUND]].net;
    m->loop.cut = (bool)(attempt + 1U < (uint32_t)CP_LOOP_TRIES);
    if (!m->loop.cut) {
        return (bool)(attempt < (uint32_t)CP_LOOP_TRIES && read_all(m));
    }
    if (!cp_measure_trial_start(m)) {
        return false;
    }
    const CpBoardBox supply = cp_measure_both_boxes(box_of_pad(m, pads->capacitor[0]),
                                                    box_of_pad(m, pads->chip[0]));
    const CpBoardBox ground = cp_measure_both_boxes(box_of_pad(m, pads->capacitor[1]),
                                                    box_of_pad(m, pads->chip[1]));
    m->loop.area = cp_measure_larger_box(cp_measure_both_boxes(supply, ground),
                                         (int64_t)AROUND * ((int64_t)attempt + 1));
    m->loop.trials[0] = m->loop.nets[0];
    m->loop.trials[1] = m->loop.nets[1];
    for (uint32_t i = 0U; i < 2U; ++i) {
        cp_measure_reads_copper(m, m->loop.nets[i], cp_measure_layer_set(cp_measure_all_layers(m)),
                                &m->loop.area);
    }
    return cp_measure_trial_area(m, m->loop.nets, &m->loop.area);
}

bool cp_measure_loop_bounds(CpMeasure *m, const CpMeasureLoopPads *pads, CpMeasureLoopSum *best)
{
    End supply[2];
    End ground[2];
    m->loop.origin = m->index->pads[pads->capacitor[CP_LOOP_SUPPLY]].position;
    best->most = INFINITY;
    if (!find_planes(m) || !pad_end(m, pads->capacitor[0], &supply[0])
        || !pad_end(m, pads->chip[0], &supply[1]) || !pad_end(m, pads->chip[1], &ground[0])
        || !pad_end(m, pads->capacitor[1], &ground[1])
        || !make_ways(m, CP_LOOP_SUPPLY, supply) || !make_ways(m, CP_LOOP_GROUND, ground)
        || !make_parts(m, supply, ground)) {
        return false;
    }
    for (uint32_t i = 0U; i < 4U; ++i) {
        CpMeasureLoopSum next = {{&m->loop.ways[i / 2U], &m->loop.ways[2U + i % 2U],
                                  &m->loop.ways[4]}, INFINITY, 0.0, {0.0, 0.0, 0.0}};
        if (next.ways[0]->found && next.ways[1]->found && cp_measure_loop_most(m, &next)
            && next.most < best->most) {
            *best = next;
        }
    }
    return (bool)(isfinite(best->most) && cp_measure_loop_least(m, best));
}
