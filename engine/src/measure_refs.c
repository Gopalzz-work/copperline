#include "measure_return.h"
#include <string.h>

/* The nets of the traces of an obligation, and the plane layers that are their reference. */

enum {
    /* A stackup has rounded numbers. Two distances that differ by less are equal. */
    SAME = 1000
};

bool cp_measure_list_net(CpMeasureNetList *list, uint32_t net)
{
    for (uint32_t i = 0U; i < list->count; ++i) {
        if (list->nets[i] == net) {
            return true;
        }
    }
    if (list->count >= (uint32_t)CP_MEASURE_NET_LIST) {
        return false;
    }
    list->nets[list->count] = net;
    list->count++;
    return true;
}

bool cp_measure_name_before(const CpBoardIndex *index, const uint32_t nets[2])
{
    const CpBoardText first = index->nets[nets[0]].name;
    const CpBoardText second = index->nets[nets[1]].name;
    const size_t least = first.len < second.len ? first.len : second.len;
    const int order = memcmp(index->text + first.start, index->text + second.start, least);
    return (bool)(order < 0 || (order == 0 && first.len < second.len));
}

/* ---- The traces --------------------------------------------------------------------- */

static void add_trace(CpMeasureTraces *traces, uint32_t net)
{
    const CpMeasureTrace trace = {net, {CP_BOARD_NONE, CP_BOARD_NONE}};
    for (uint32_t i = 0U; i < traces->count; ++i) {
        if (traces->list[i].net == net) {
            return;
        }
    }
    if (traces->count < (uint32_t)CP_MEASURE_TRACES) {
        traces->list[traces->count] = trace;
        traces->count++;
    }
}

static void read_traces(CpMeasure *m, CpMeasureTraces *traces)
{
    for (uint32_t i = 0U; cp_measure_object_next(m, 1U << CP_OBL_ROLE_SUBJECT, &i); ++i) {
        const CpMeasureObject *object = &m->objects[i];
        if (object->object->kind == CP_OBL_OBJECT_PART) {
            cp_measure_incomplete(m, "");
            cp_measure_say_object(m, object->ref);
            cp_measure_say(m, " is a part. Name the net of its trace in the obligation.");
        } else if (object->net == CP_BOARD_NONE) {
            cp_measure_incomplete(m, "");
            cp_measure_say_object(m, object->ref);
            cp_measure_say(m, " has no net, so it has no trace.");
        } else {
            add_trace(traces, object->net);
        }
    }
}

void cp_measure_grounds(const CpMeasure *m, CpMeasureNetList *grounds)
{
    const unsigned reference = 1U << CP_OBL_ROLE_REFERENCE;
    grounds->count = 0U;
    for (uint32_t i = 0U; cp_measure_object_next(m, reference, &i); ++i) {
        if (m->objects[i].net != CP_BOARD_NONE) {
            (void)cp_measure_list_net(grounds, m->objects[i].net);
        }
    }
}

/* ---- The two lines of a pair ----------------------------------------------------------- */

/* The rank of the first subject with this net. */
static uint32_t rank_of(const CpMeasure *m, uint32_t net)
{
    for (uint32_t i = 0U; cp_measure_object_next(m, 1U << CP_OBL_ROLE_SUBJECT, &i); ++i) {
        if (m->objects[i].net == net) {
            return m->objects[i].object->rank;
        }
    }
    return 0U;
}

/* The nets have exactly two different ranks. */
static bool has_two_lines(const CpMeasure *m, const CpMeasureTraces *traces)
{
    const uint32_t first = rank_of(m, traces->list[0].net);
    uint32_t second = first;
    bool two = true;
    for (uint32_t i = 1U; i < traces->count; ++i) {
        const uint32_t rank = rank_of(m, traces->list[i].net);
        two = (bool)(two && (rank == first || second == first || rank == second));
        second = rank != first ? rank : second;
    }
    return (bool)(two && second != first);
}

static bool part_has_net(const CpMeasure *m, const CpBoardFootprint *footprint, uint32_t net)
{
    bool found = false;
    for (uint32_t i = 0U; !found && i < footprint->pad_count; ++i) {
        found = (bool)(m->index->pads[footprint->first_pad + i].net == net);
    }
    return found;
}

/* The number of pads of a net on fitted parts that also have the net of a trace. */
static uint32_t common_pads(const CpMeasure *m, const CpBoardNet *record,
                            const CpMeasureTrace *trace)
{
    uint32_t count = 0U;
    for (uint32_t i = 0U; i < record->pad_count; ++i) {
        const uint32_t part = m->index->pads[m->index->net_items[record->first_item + i].index]
                                  .footprint;
        count += cp_measure_is_fitted(m, part)
                && part_has_net(m, &m->index->footprints[part], trace->net) ? 1U : 0U;
    }
    return count;
}

/* One name has a "+" or "P" where the other has a "-" or "N", and only digits and "_" follow.
 * This is the rule of KiCad 10.0.9 for the names of a pair. */
static bool has_pair_name(const CpMeasure *m, uint32_t net, const CpMeasureTrace *trace)
{
    const CpBoardText one = m->index->nets[net].name;
    const CpBoardText two = m->index->nets[trace->net].name;
    const char *first = m->index->text + one.start;
    const char *second = m->index->text + two.start;
    bool number = true;
    if (one.len != two.len) {
        return false;
    }
    for (uint32_t i = one.len; i > 0U && number; --i) {
        const char a = first[i - 1U];
        const char b = second[i - 1U];
        if (a != b) {
            return (bool)(((a == '+' && b == '-') || (a == '-' && b == '+')
                           || (a == 'P' && b == 'N') || (a == 'N' && b == 'P'))
                          && memcmp(first, second, i - 1U) == 0);
        }
        number = (bool)((a >= '0' && a <= '9') || a == '_');
    }
    return false;
}

/* Without ranks, only the names can show the pairs of more than two nets. */
static uint32_t partner_by_name(const CpMeasure *m, const CpMeasureTraces *traces, uint32_t net)
{
    for (uint32_t i = 0U; i < traces->count; ++i) {
        if (has_pair_name(m, net, &traces->list[i])) {
            return traces->list[i].net;
        }
    }
    return CP_BOARD_NONE;
}

/* The net of the other line beside this one, or CP_BOARD_NONE. With parts in series, it is
 * the one with the most pads on the same parts. */
static uint32_t partner_of(const CpMeasure *m, const CpMeasureTraces *traces, uint32_t net)
{
    uint32_t best = CP_BOARD_NONE;
    uint32_t most = 0U;
    if (traces->count == 2U) {
        return traces->list[traces->list[0].net == net ? 1U : 0U].net;
    }
    if (traces->count < 2U || !has_two_lines(m, traces)) {
        return partner_by_name(m, traces, net);
    }
    for (uint32_t i = 0U; i < traces->count; ++i) {
        const uint32_t common = rank_of(m, traces->list[i].net) != rank_of(m, net)
            ? common_pads(m, &m->index->nets[net], &traces->list[i]) : 0U;
        if (common > most) {
            most = common;
            best = traces->list[i].net;
        }
    }
    return best;
}

static void set_pair(CpMeasureTrace *trace, uint32_t partner)
{
    if (partner != CP_BOARD_NONE) {
        trace->pair[0] = partner < trace->net ? partner : trace->net;
        trace->pair[1] = partner < trace->net ? trace->net : partner;
    }
}

/* A net of the other line that has no partner yet and is on a part with this net. */
static CpMeasureTrace *free_behind(const CpMeasure *m, CpMeasureTraces *traces, uint32_t across)
{
    for (uint32_t i = 0U; i < traces->count; ++i) {
        CpMeasureTrace *trace = &traces->list[i];
        if (trace->pair[0] == CP_BOARD_NONE && rank_of(m, trace->net) == rank_of(m, across)
            && common_pads(m, &m->index->nets[across], trace) > 0U) {
            return trace;
        }
    }
    return NULL;
}

/* With two parts in series on each line, the two nets between them have no part together. But
 * the net before the first part has a partner, and the other line goes on from there. */
static bool pair_by_way(const CpMeasure *m, CpMeasureTraces *traces, CpMeasureTrace *trace)
{
    CpMeasureTrace *other = NULL;
    for (uint32_t i = 0U; other == NULL && i < traces->count; ++i) {
        const CpMeasureTrace *near = &traces->list[i];
        if (near->pair[0] != CP_BOARD_NONE && rank_of(m, near->net) == rank_of(m, trace->net)
            && common_pads(m, &m->index->nets[trace->net], near) > 0U) {
            other = free_behind(m, traces, near->pair[near->pair[0] == near->net ? 1 : 0]);
        }
    }
    if (other != NULL) {
        set_pair(trace, other->net);
        set_pair(other, trace->net);
    }
    return (bool)(other != NULL);
}

bool cp_measure_traces(CpMeasure *m, CpMeasureTraces *traces)
{
    traces->count = 0U;
    read_traces(m, traces);
    for (uint32_t i = 0U; i < traces->count; ++i) {
        set_pair(&traces->list[i], partner_of(m, traces, traces->list[i].net));
    }
    /* Each step along the lines can be the start of the next one. */
    bool changed = (bool)(traces->count > 2U && has_two_lines(m, traces));
    for (uint32_t i = 0U; changed && i < traces->count; ++i) {
        changed = false;
        for (uint32_t k = 0U; k < traces->count; ++k) {
            changed = (bool)((traces->list[k].pair[0] == CP_BOARD_NONE
                              && pair_by_way(m, traces, &traces->list[k])) || changed);
        }
    }
    for (uint32_t i = 0U; i < traces->count; ++i) {
        if (m->index->nets[traces->list[i].net].track_count > 0U) {
            cp_measure_compared_net(m, traces->list[i].net); /* Without a track, it is no trace. */
        }
    }
    return (bool)(traces->count > 0U);
}

/* ---- The reference planes ------------------------------------------------------------- */

/* The plane layers with the smallest distance to this layer. */
static uint32_t nearest_layers(const CpMeasure *m, uint32_t planes, uint32_t layer)
{
    int64_t best = INT64_MAX;
    uint32_t layers = 0U;
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        if (i != layer && (planes & (1U << i)) != 0U) {
            const int64_t distance = cp_measure_stack_between(&m->stack, layer, i);
            best = distance < best ? distance : best;
        }
    }
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        const bool near = (bool)(i != layer && (planes & (1U << i)) != 0U
                                 && cp_measure_stack_between(&m->stack, layer, i)
                                        <= best + (int64_t)SAME);
        layers |= near ? 1U << i : 0U;
    }
    return layers;
}

bool cp_measure_reference(CpMeasure *m, CpMeasureReference *reference)
{
    const CpMeasureReference empty = {.planes = 0U};
    *reference = empty;
    if (!cp_measure_planes_known(m)) {
        return false;
    }
    reference->planes = cp_measure_plane_layers(m);
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        const uint32_t above = reference->planes & ((1U << i) - 1U);
        const uint32_t below = reference->planes & ~((1U << i) | ((1U << i) - 1U));
        reference->near[i] = nearest_layers(m, reference->planes, i);
        reference->unsure |= !m->stack.stated && above != 0U && below != 0U ? 1U << i : 0U;
    }
    return true;
}

bool cp_measure_reference_known(CpMeasure *m, const CpMeasureReference *reference, uint32_t layers)
{
    if ((reference->unsure & layers) == 0U) {
        return true;
    }
    cp_measure_incomplete(m, "The board file has no stackup, so the nearest plane layer of an "
                             "inner trace is not known.");
    return false;
}

uint32_t cp_measure_near_layers(const CpMeasureReference *reference, uint32_t layers)
{
    uint32_t near = 0U;
    for (uint32_t i = 0U; i < (uint32_t)CP_GEOM_MAX_LAYERS; ++i) {
        near |= (layers & (1U << i)) != 0U ? reference->near[i] : 0U;
    }
    return near;
}

static bool has_fill(const CpMeasure *m, const CpBoardZone *zone, CpBoardLayer layer)
{
    bool found = false;
    for (uint32_t i = 0U; !found && i < zone->fill_count; ++i) {
        found = (bool)(m->index->polygons[zone->first_polygon + zone->outline_count + i].layer
                       == layer);
    }
    return found;
}

/* The largest outline of a filled zone of the net on the layer. */
static double outline_of(const CpMeasure *m, uint32_t net, CpBoardLayer layer)
{
    const CpBoardNet *record = &m->index->nets[net];
    const uint32_t first = record->first_item + record->pad_count + record->track_count
        + record->via_count;
    double most = 0.0;
    for (uint32_t i = 0U; i < record->zone_count; ++i) {
        const CpBoardZone *zone = &m->index->zones[m->index->net_items[first + i].index];
        const double x = (double)zone->box.max.x - (double)zone->box.min.x;
        const double y = (double)zone->box.max.y - (double)zone->box.min.y;
        most = has_fill(m, zone, layer) ? fmax(most, x * y) : most;
    }
    return most;
}

/* The net with the larger plane comes first. The order in the file has no effect, because a rule does not
 * always need each of these nets. */
static void order_nets(const CpMeasure *m, CpBoardLayer layer, CpMeasureNetList *list)
{
    double sizes[CP_MEASURE_NET_LIST];
    for (uint32_t i = 0U; i < list->count; ++i) {
        const uint32_t net = list->nets[i];
        const double size = outline_of(m, net, layer);
        uint32_t place = i;
        while (place > 0U
               && (sizes[place - 1U] < size
                   || (!(sizes[place - 1U] > size)
                       && cp_measure_net_name(m->index, list->nets[place - 1U])
                              > cp_measure_net_name(m->index, net)))) {
            sizes[place] = sizes[place - 1U];
            list->nets[place] = list->nets[place - 1U];
            place--;
        }
        sizes[place] = size;
        list->nets[place] = net;
    }
}

bool cp_measure_plane_nets(CpMeasure *m, CpBoardLayer layer, CpMeasureNetList *list)
{
    bool fits = true;
    list->count = 0U;
    cp_measure_reads(m, (unsigned)CP_MEASURE_READ_ZONES);
    for (uint32_t i = 0U; i < m->index->counts.zones; ++i) {
        const CpBoardZone *zone = &m->index->zones[i];
        if (!zone->rule_area && !zone->teardrop && zone->net != CP_BOARD_NONE
            && has_fill(m, zone, layer)) {
            fits = (bool)(cp_measure_list_net(list, zone->net) && fits);
        }
    }
    if (!fits) {
        cp_measure_give_up(m, "A plane layer has more than 256 nets.");
        return false;
    }
    order_nets(m, layer, list);
    return true;
}
