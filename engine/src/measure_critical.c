#include "measure_critical.h"
#include "measure_line.h"

/* Clocks, resets and other sensitive traces: CP_OBL_FAMILY_CRITICAL.
 *
 * The subject is a net, or a pin or a piece of copper on it. "The trace" is the tracks,
 * vias, zones and copper shapes of this net. */

enum {
    SUBJECT = 1 << CP_OBL_ROLE_SUBJECT,
    SIGNAL = 1 << CP_MEASURE_NET_SIGNAL
};

static const CpMeasureGap no_gap = {.found = false};

/* ---- The nets ----------------------------------------------------------------------- */

/* An earlier subject has the same net. */
static bool is_repeated(const CpMeasure *m, uint32_t at)
{
    bool found = false;
    for (uint32_t i = 0U; cp_measure_object_next(m, (unsigned)SUBJECT, &i) && i < at; ++i) {
        found = (bool)(found || m->objects[i].net == m->objects[at].net);
    }
    return found;
}

/* Step through the nets of the subjects. Start with 0 and add 1 after each step. */
static bool net_next(const CpMeasure *m, uint32_t *i)
{
    while (cp_measure_object_next(m, (unsigned)SUBJECT, i)
           && (m->objects[*i].net == CP_BOARD_NONE || is_repeated(m, *i))) {
        (*i)++;
    }
    return (bool)(*i < m->object_count);
}

/* A part has more nets than the trace, and a pin can have none. */
static void check_subjects(CpMeasure *m)
{
    for (uint32_t i = 0U; cp_measure_object_next(m, (unsigned)SUBJECT, &i); ++i) {
        if (m->objects[i].net == CP_BOARD_NONE) {
            cp_measure_skipped(m, 1U);
            cp_measure_incomplete(m, "");
            cp_measure_say_object(m, m->objects[i].ref);
            cp_measure_say(m, m->objects[i].object->kind == CP_OBL_OBJECT_PIN
                           ? " has no net."
                           : " is no trace. Name its net.");
        }
    }
}

static void say_no_trace(CpMeasure *m, uint32_t net)
{
    cp_measure_say_net(m, net);
    cp_measure_say(m, " has no trace.");
}

/* ---- The distance to the board edge ----------------------------------------------------- */

/* The nearest place of the objects of a net to the edge. The first objects are the pads. */
static size_t items_edge(CpMeasure *m, uint32_t net, bool pads, CpMeasureGap *gap)
{
    const CpBoardNet *record = &m->index->nets[net];
    const uint32_t first = pads ? 0U : record->pad_count;
    const uint32_t end = pads ? record->pad_count : record->item_count;
    size_t compared = 0U;
    for (uint32_t i = first; i < end; ++i) {
        const CpBoardRef ref = m->index->net_items[record->first_item + i];
        const bool good = cp_measure_edge_gap(m, ref, gap);
        compared += good && m->shapes.shape_count > 0U ? 1U : 0U;
        cp_measure_skipped(m, good ? 0U : 1U);
    }
    return compared;
}

static void say_edge(CpMeasure *m, const CpMeasureGap *gap)
{
    cp_measure_say_object(m, gap->one);
    cp_measure_say(m, " is ");
    cp_measure_say_mm(m, gap->distance);
    cp_measure_say(m, " from the edge of the board.");
}

static void edge_distance(CpMeasure *m)
{
    CpMeasureGap trace = no_gap;
    CpMeasureGap pad = no_gap;
    uint32_t layers = 0U;
    if (!cp_measure_edge_known(m)) {
        return;
    }
    for (uint32_t i = 0U; net_next(m, &i); ++i) {
        const uint32_t net = m->objects[i].net;
        (void)cp_measure_routed(m, net);
        const size_t compared = items_edge(m, net, false, &trace);
        (void)items_edge(m, net, true, &pad);
        layers |= cp_measure_used_layers(m, net);
        cp_measure_examined(m, compared);
        if (compared == 0U) {
            say_no_trace(m, net);
        } else {
            cp_measure_compared_net(m, net);
        }
    }
    cp_measure_find_plane_height(m, layers);
    if (!trace.found) {
        return;
    }
    const CpMeasureRange range = {trace.distance, trace.distance,
                                  cp_measure_gap_error(&trace)};
    cp_measure_value(m, range);
    cp_measure_gap_place(m, &trace);
    say_edge(m, &trace);
    if (pad.found && pad.distance < trace.distance) {
        cp_measure_say(m, "Pads do not count, but ");
        say_edge(m, &pad);
    }
}

/* ---- Layers -------------------------------------------------------------------------------- */

/* The first copper of the trace on a layer, or no kind. */
static CpBoardRef first_on_layer(CpMeasure *m, const CpBoardNet *record, CpBoardLayer layer)
{
    const CpBoardRef none = {CP_BOARD_KIND_NONE, 0U};
    for (uint32_t i = record->pad_count; i < record->item_count; ++i) {
        const CpBoardRef ref = m->index->net_items[record->first_item + i];
        cp_geom_shapes_clear(&m->shapes);
        if (ref.kind != CP_BOARD_KIND_VIA && cp_measure_shapes(m, ref, layer, &m->shapes)
            && m->shapes.shape_count > 0U) {
            return ref;
        }
    }
    return none;
}

/* Count the layers of one net, and name them. The search can say that copper is not known, so the names come after it. */
static size_t net_layers(CpMeasure *m, uint32_t net)
{
    CpBoardLayer layers[CP_GEOM_MAX_LAYERS] = {(CpBoardLayer)0};
    size_t count = 0U;
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        const CpBoardRef ref = first_on_layer(m, &m->index->nets[net], (CpBoardLayer)i);
        if (ref.kind == CP_BOARD_KIND_NONE) {
            continue;
        }
        const CpMeasurePlace place = {m->shapes.shapes[0].points[0], (CpBoardLayer)i, ref,
                                      {CP_BOARD_KIND_NONE, 0U}};
        cp_measure_place(m, &place);
        layers[count] = (CpBoardLayer)i;
        count++;
    }
    if (count == 0U) {
        return 0U;
    }
    cp_measure_say_net(m, net);
    for (size_t i = 0U; i < count; ++i) {
        cp_measure_say(m, i == 0U ? " uses " : ", ");
        cp_measure_say_layer(m, layers[i]);
    }
    cp_measure_say(m, ".");
    return count;
}

/* The number of layers of the trace with the most. */
static void layer_count(CpMeasure *m)
{
    size_t most = 0U;
    for (uint32_t i = 0U; net_next(m, &i); ++i) {
        const uint32_t net = m->objects[i].net;
        const CpBoardNet *record = &m->index->nets[net];
        (void)cp_measure_routed(m, net);
        const size_t count = net_layers(m, net);
        most = count > most ? count : most;
        if (count == 0U) {
            say_no_trace(m, net);
        } else {
            cp_measure_examined(m, record->item_count - record->pad_count);
            cp_measure_compared_net(m, net);
        }
    }
    if (most > 0U) {
        cp_measure_count(m, most);
    }
}

/* ---- The distance to other signals -------------------------------------------------------- */

static void spacing(CpMeasure *m)
{
    const CpBoardLayerSet layers = cp_measure_layer_set(cp_measure_all_layers(m));
    CpMeasureGap gap = no_gap;
    size_t searched = 0U;
    uint32_t used = 0U;
    for (uint32_t i = 0U; net_next(m, &i); ++i) {
        const CpMeasureNetSearch search = {m->objects[i].net, layers, layers, true,
                                           (unsigned)SIGNAL};
        (void)cp_measure_routed(m, search.net);
        (void)cp_measure_nearest_net(m, &search, &gap);
        searched += m->index->nets[search.net].item_count;
        used |= cp_measure_used_layers(m, search.net);
        cp_measure_compared_net(m, search.net);
    }
    for (uint32_t i = 0U; net_next(m, &i); ++i) {
        const CpMeasureNetSearch search = {m->objects[i].net, layers, layers, true,
                                           (unsigned)SIGNAL};
        cp_measure_nearest_net_end(m, &search, &gap);
    }
    cp_measure_find_plane_height(m, used);
    cp_measure_examined(m, searched);
    if (cp_measure_ground(m) == CP_BOARD_NONE) {
        cp_measure_say(m, "The obligation has no ground net, so supply nets also count.");
    }
    if (!gap.found) {
        if (searched > 0U) {
            cp_measure_none_found(m, "No other signal is on the same layer.");
        }
        return;
    }
    const CpMeasureRange range = {gap.distance, gap.distance, cp_measure_gap_error(&gap)};
    cp_measure_value(m, range);
    cp_measure_gap_place(m, &gap);
    cp_measure_say_object(m, gap.one);
    cp_measure_say(m, " is ");
    cp_measure_say_mm(m, gap.distance);
    cp_measure_say(m, " from ");
    cp_measure_say_object(m, gap.two);
    cp_measure_say(m, " on ");
    cp_measure_say_layer(m, gap.layer);
    cp_measure_say(m, ".");
}

/* ---- The guard ring --------------------------------------------------------------------- */

static void guard_ring_gaps(CpMeasure *m)
{
    const uint32_t guard = cp_measure_ground(m);
    size_t count = 0U;
    for (uint32_t i = 0U; guard != CP_BOARD_NONE && net_next(m, &i); ++i) {
        const CpCriticalRing ring = {m->objects[i].net, guard};
        (void)cp_measure_routed(m, ring.input);
        const size_t examined = m->answer->value.examined;
        count += cp_critical_ring_gaps(m, ring);
        if (m->answer->value.examined > examined) {
            cp_measure_compared_net(m, ring.input);
        }
    }
    if (m->answer->value.examined > 0U) {
        cp_measure_count(m, count);
    }
}

/* ---- The rules ------------------------------------------------------------------------------ */

void cp_measure_critical(CpMeasure *m, CpOblRuleId rule)
{
    check_subjects(m);
    switch (rule) {
    case CP_OBL_CRITICAL_CLOCK_EDGE_DISTANCE:
    case CP_OBL_CRITICAL_RESET_EDGE_DISTANCE:
        edge_distance(m);
        break;
    case CP_OBL_CRITICAL_LAYERS:
        layer_count(m);
        break;
    case CP_OBL_CRITICAL_SPACING:
        spacing(m);
        break;
    case CP_OBL_CRITICAL_GUARD_RING_GAPS:
        guard_ring_gaps(m);
        break;
    default:
        m->answer->value.ran = false;
        break;
    }
}

/* A better place for a trace needs a router. */
void cp_measure_fix_critical(CpMeasure *m, CpOblRuleId rule, const CpOblLimit *limit)
{
    (void)m;
    (void)rule;
    (void)limit;
}
