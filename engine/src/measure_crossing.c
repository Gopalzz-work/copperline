#include "measure_return.h"
#include <math.h>
#include "geom_math.h"

/* CP_OBL_RETURN_PLANE_CROSSINGS: places where a trace leaves its reference plane.
 *
 * Start with the complete middle line of each track, in straight parts, and remove what is above
 * the plane of each net on the reference layer. The rest has no plane. Parts that touch, or
 * that come to the same via or pad, are one place. */

enum {
    /* Two points nearer than this are one point: the ends of an opening are rounded. */
    SAME = 10,
    /* A curved edge has an error. If a line only touches it, the opening can have this length:
     * 2 * sqrt(2 * r * E) with r = 0.3 mm and E = CP_GEOM_ROUND_ERROR_NM. A gap between two
     * areas is larger. */
    SHORT = 25000
};

/* ---- The middle line of the tracks -------------------------------------------------------- */

/* The points of the middle line. An arc has many. */
static uint32_t line_points(CpMeasure *m, const CpBoardSegment *track)
{
    uint32_t count = 2U;
    m->point_store[0] = track->start;
    m->point_store[1] = track->end;
    if (track->arc) {
        const CpGeomArc arc = {track->start, track->mid, track->end};
        const CpGeomStatus status = cp_geom_arc(&arc, m->point_store,
                                                (uint32_t)CP_MEASURE_POINTS, &count);
        if (status != CP_GEOM_OK) {
            cp_measure_geom_failed(m, status);
            return 0U;
        }
    }
    return count;
}

/* Add the complete middle line of a track. */
static bool add_track(CpMeasure *m, CpMeasureOpen open)
{
    const uint32_t count = line_points(m, &m->index->tracks[open.track]);
    for (uint32_t i = 1U; i < count; ++i) {
        open.from = m->point_store[i - 1U];
        open.to = m->point_store[i];
        open.begin = open.end;
        open.end += cp_measure_span(open.from, open.to);
        if (open.end > open.begin && !cp_measure_open_add(m, &open)) {
            return false;
        }
    }
    return (bool)(count > 0U);
}

/* The track with this place in the net. */
static uint32_t track_of(const CpMeasure *m, const CpBoardNet *net, uint32_t place)
{
    return m->index->net_items[net->first_item + net->pad_count + place].index;
}

/* The tracks to add. Without a layer, take those that have no reference layer. */
typedef struct {
    const CpMeasureReference *reference;
    uint32_t trace;
    uint32_t plane;
} Wanted;

static bool is_wanted(const CpMeasure *m, const Wanted *wanted, uint32_t track)
{
    const uint32_t near = wanted->reference->near[m->index->tracks[track].layer];
    return wanted->plane == CP_BOARD_NONE ? (bool)(near == 0U)
                                          : (bool)((near & (1U << wanted->plane)) != 0U);
}

static bool add_net(CpMeasure *m, const CpBoardNet *net, const Wanted *wanted)
{
    for (uint32_t i = 0U; i < net->track_count; ++i) {
        const CpMeasureOpen open = {
            .track = track_of(m, net, i), .trace = wanted->trace, .plane = wanted->plane};
        if (is_wanted(m, wanted, open.track) && !add_track(m, open)) {
            return false;
        }
    }
    return true;
}

/* Add the tracks whose reference is on this layer. CP_BOARD_NONE is for those without a
 * reference layer. */
static bool add_tracks(CpMeasure *m, const CpMeasureTraces *traces,
                       const CpMeasureReference *reference, uint32_t plane)
{
    for (uint32_t i = 0U; i < traces->count; ++i) {
        const Wanted wanted = {reference, i, plane};
        if (!add_net(m, &m->index->nets[traces->list[i].net], &wanted)) {
            return false;
        }
    }
    return true;
}

/* The copper layers with a track of a trace. */
static uint32_t trace_layers(const CpMeasure *m, const CpMeasureTraces *traces)
{
    uint32_t layers = 0U;
    for (uint32_t i = 0U; i < traces->count; ++i) {
        const CpBoardNet *net = &m->index->nets[traces->list[i].net];
        for (uint32_t k = 0U; k < net->track_count; ++k) {
            layers |= 1U << m->index->tracks[track_of(m, net, k)].layer;
        }
    }
    return layers;
}

static bool read_opens(CpMeasure *m, const CpMeasureTraces *traces,
                       const CpMeasureReference *reference, uint32_t near)
{
    m->opens.count = 0U;
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        const uint32_t first = m->opens.count;
        if ((near & (1U << i)) != 0U
            && (!add_tracks(m, traces, reference, i)
                || !cp_measure_opens_cut(m, traces, i, first))) {
            return false;
        }
    }
    return add_tracks(m, traces, reference, CP_BOARD_NONE);
}

/* ---- Places ------------------------------------------------------------------------------- */

static uint32_t root_of(CpMeasureOpens *opens, uint32_t open)
{
    while (opens->list[open].group != open) {
        opens->list[open].group = opens->list[opens->list[open].group].group;
        open = opens->list[open].group;
    }
    return open;
}

static void join(CpMeasureOpens *opens, uint32_t one, uint32_t two)
{
    const uint32_t first = root_of(opens, one);
    const uint32_t second = root_of(opens, two);
    if (first < second) {
        opens->list[second].group = first;
    } else {
        opens->list[first].group = second;
    }
}

/* The ends of a part that are also an end of the track: 1 for from, 2 for to. */
static unsigned track_ends(const CpMeasure *m, const CpMeasureOpen *open)
{
    const CpBoardSegment *track = &m->index->tracks[open->track];
    const unsigned from = cp_measure_span(open->from, track->start) <= (double)SAME
            || cp_measure_span(open->from, track->end) <= (double)SAME ? 1U : 0U;
    const unsigned to = cp_measure_span(open->to, track->start) <= (double)SAME
            || cp_measure_span(open->to, track->end) <= (double)SAME ? 2U : 0U;
    return from | to;
}

/* The distance from a point to the middle line of a track, with or without a plane below it. */
static double from_track(CpMeasure *m, uint32_t track, CpBoardPoint at)
{
    const uint32_t count = line_points(m, &m->index->tracks[track]);
    double best = INFINITY;
    for (uint32_t i = 1U; i < count; ++i) {
        const CpGeomSide line = {m->point_store[i - 1U], m->point_store[i]};
        best = fmin(best, cp_measure_span(at, cp_geom_nearest(line, at)));
    }
    return best;
}

/* This end of a track is on the other track, in the part without a plane. If a strip of the plane is between the end and this
 * part, the trace goes over the plane there, and these are two places. */
static bool is_on(CpMeasure *m, CpBoardPoint end, const CpMeasureOpen *two, double reach)
{
    const CpGeomSide line = {two->from, two->to};
    const double far = cp_measure_span(end, cp_geom_nearest(line, end));
    return (bool)(far <= reach && far <= from_track(m, two->track, end) + (double)SHORT);
}

/* An end of the first track is on the second track, in the part without a plane. */
static bool ends_on(CpMeasure *m, const CpMeasureOpen *one, const CpMeasureOpen *two)
{
    const unsigned ends = track_ends(m, one);
    const double reach = 0.5 * ((double)m->index->tracks[one->track].width
                                + (double)m->index->tracks[two->track].width);
    return (bool)(((ends & 1U) != 0U && is_on(m, one->from, two, reach))
                  || ((ends & 2U) != 0U && is_on(m, one->to, two, reach)));
}

static bool is_one_place(CpMeasure *m, const CpMeasureOpen *one, const CpMeasureOpen *two)
{
    if (one->track == two->track) {
        return (bool)(one->begin <= two->end + (double)SAME
                      && two->begin <= one->end + (double)SAME);
    }
    return (bool)(one->trace == two->trace
                  && m->index->tracks[one->track].layer == m->index->tracks[two->track].layer
                  && (ends_on(m, one, two) || ends_on(m, two, one)));
}

/* Join a part with those before it. */
static void join_before(CpMeasure *m, uint32_t open)
{
    CpMeasureOpens *opens = &m->opens;
    opens->list[open].group = open;
    for (uint32_t i = 0U; i < open; ++i) {
        if (is_one_place(m, &opens->list[open], &opens->list[i])) {
            join(opens, open, i);
        }
    }
}

/* The part is on the copper of this via or pad: it ends there or goes through it. */
static bool comes_to(CpMeasure *m, const CpMeasureOpen *open, const CpMeasureNode *node)
{
    const CpBoardLayer layer = m->index->tracks[open->track].layer;
    const CpBoardPoint ends[2] = {open->from, open->to};
    const CpGeomShape line = {ends, 2U, 0, false};
    const CpBoardBox box = {{open->from.x < open->to.x ? open->from.x : open->to.x,
                             open->from.y < open->to.y ? open->from.y : open->to.y},
                            {open->from.x > open->to.x ? open->from.x : open->to.x,
                             open->from.y > open->to.y ? open->from.y : open->to.y}};
    /* The exact distance is slow, so look at the boxes first. */
    return (bool)((node->layers & (1U << (uint32_t)layer)) != 0U
                  && cp_measure_boxes_near(node->box, box, 0)
                  && cp_measure_node_touches(m, node, &line, layer));
}

/* Join the parts that come to the same via or pad. */
static void join_at(CpMeasure *m, const CpMeasureNode *node, uint32_t trace)
{
    uint32_t last = CP_BOARD_NONE;
    if (node->ref.kind != CP_BOARD_KIND_VIA && node->ref.kind != CP_BOARD_KIND_PAD) {
        return;
    }
    for (uint32_t i = 0U; i < m->opens.count; ++i) {
        const CpMeasureOpen *open = &m->opens.list[i];
        if (open->trace != trace || !comes_to(m, open, node)) {
            continue;
        }
        if (last != CP_BOARD_NONE) {
            join(&m->opens, last, i);
        }
        last = i;
    }
}

static bool join_at_vias(CpMeasure *m, const CpMeasureTraces *traces)
{
    for (uint32_t i = 0U; m->opens.count > 0U && i < traces->count; ++i) {
        if (!cp_measure_nodes_read(m, traces->list[i].net)) {
            return false;
        }
        for (uint32_t k = 0U; k < m->join.count; ++k) {
            join_at(m, &m->join.nodes[k], i);
        }
    }
    return true;
}

/* The length of a part that no earlier part has. The same part of a track can be open on two
 * planes. */
static double new_length(const CpMeasureOpens *opens, uint32_t open)
{
    const CpMeasureOpen *own = &opens->list[open];
    double length = own->end - own->begin;
    for (uint32_t i = 0U; i < open; ++i) {
        const CpMeasureOpen *other = &opens->list[i];
        if (other->track == own->track && other->plane != own->plane) {
            length -= fmax(0.0, fmin(own->end, other->end) - fmax(own->begin, other->begin));
        }
    }
    return length;
}

/* The length of each place, at its root. */
static void measure_places(CpMeasureOpens *opens)
{
    for (uint32_t i = 0U; i < opens->count; ++i) {
        opens->length[i] = 0.0;
    }
    for (uint32_t i = 0U; i < opens->count; ++i) {
        opens->length[root_of(opens, i)] += new_length(opens, i);
    }
}

/* ---- The answer --------------------------------------------------------------------------- */

static size_t count_places(const CpMeasureOpens *opens)
{
    size_t count = 0U;
    for (uint32_t i = 0U; i < opens->count; ++i) {
        count += opens->length[i] >= (double)SHORT ? 1U : 0U;
    }
    return count;
}

/* A place where the trace goes above the plane again. The parts of a track have their order. */
static bool is_edge(const CpMeasure *m, uint32_t open, unsigned end)
{
    const CpMeasureOpens *opens = &m->opens;
    const uint32_t beside = end == 1U ? open - 1U : open + 1U;
    const CpMeasureOpen *own = &opens->list[open];
    if ((track_ends(m, own) & end) != 0U) {
        return false;
    }
    if (beside >= opens->count || opens->list[beside].track != own->track
        || opens->list[beside].plane != own->plane) {
        return true;
    }
    return end == 1U ? (bool)(own->begin - opens->list[beside].end > (double)SAME)
                     : (bool)(opens->list[beside].begin - own->end > (double)SAME);
}

/* The first part of a place with such an edge, or CP_BOARD_NONE. */
static uint32_t part_with_edge(CpMeasure *m, uint32_t root, unsigned end)
{
    uint32_t part = CP_BOARD_NONE;
    for (uint32_t i = 0U; part == CP_BOARD_NONE && i < m->opens.count; ++i) {
        part = root_of(&m->opens, i) == root && is_edge(m, i, end) ? i : CP_BOARD_NONE;
    }
    return part;
}

/* The part of a place at the point where the trace leaves the plane. A trace without a plane
 * from its start to its end has none, so take its start. */
static CpBoardPoint edge_of(CpMeasure *m, uint32_t root, uint32_t *part)
{
    *part = part_with_edge(m, root, 1U);
    if (*part != CP_BOARD_NONE) {
        return m->opens.list[*part].from;
    }
    *part = part_with_edge(m, root, 2U);
    if (*part != CP_BOARD_NONE) {
        return m->opens.list[*part].to;
    }
    *part = root;
    return m->opens.list[root].from;
}

static void place_open(CpMeasure *m, uint32_t root)
{
    uint32_t part = root;
    const CpBoardPoint at = edge_of(m, root, &part);
    const uint32_t track = m->opens.list[part].track;
    const CpMeasurePlace place = {at, m->index->tracks[track].layer,
                                  {CP_BOARD_KIND_TRACK, track}, {CP_BOARD_KIND_NONE, 0U}};
    cp_measure_place(m, &place);
}

/* The longest place that is shorter than the last one, or the next one with the same length. */
static uint32_t next_place(const CpMeasureOpens *opens, uint32_t last)
{
    uint32_t best = CP_BOARD_NONE;
    for (uint32_t i = 0U; i < opens->count; ++i) {
        const bool after = (bool)(last == CP_BOARD_NONE || opens->length[i] < opens->length[last]
            || (i > last && opens->length[i] <= opens->length[last]));
        if (after && opens->length[i] >= (double)SHORT
            && (best == CP_BOARD_NONE || opens->length[i] > opens->length[best])) {
            best = i;
        }
    }
    return best;
}

static void say_longest(CpMeasure *m, uint32_t root)
{
    uint32_t part = root;
    (void)edge_of(m, root, &part);
    const CpMeasureOpen *open = &m->opens.list[part];
    cp_measure_say(m, "The trace of ");
    cp_measure_say_net(m, m->index->tracks[open->track].net);
    cp_measure_say(m, " on ");
    cp_measure_say_layer(m, m->index->tracks[open->track].layer);
    if (open->plane == CP_BOARD_NONE) {
        cp_measure_say(m, " has no other layer with a plane, for ");
    } else {
        cp_measure_say(m, " has no plane on ");
        cp_measure_say_layer(m, (CpBoardLayer)open->plane);
        cp_measure_say(m, " for ");
    }
    /* Whole micrometres: the ends of an opening are rounded. */
    cp_measure_say_mm(m, (int64_t)round(m->opens.length[root] / 1000.0) * 1000);
    cp_measure_say(m, ".");
}

static void place_all(CpMeasure *m)
{
    const size_t count = count_places(&m->opens);
    uint32_t place = next_place(&m->opens, CP_BOARD_NONE);
    if (place != CP_BOARD_NONE) {
        say_longest(m, place);
    }
    if (count > 1U) {
        cp_measure_say_count(m, count, "place");
        cp_measure_say(m, " of the trace have no plane. This is the longest one.");
    }
    while (place != CP_BOARD_NONE && !m->answer->value.places_cut) {
        place_open(m, place);
        place = next_place(&m->opens, place);
    }
}

void cp_measure_skip_areas(CpMeasure *m, const CpMeasureTraces *traces)
{
    size_t skipped = 0U;
    for (uint32_t i = 0U; i < traces->count; ++i) {
        const CpBoardNet *net = &m->index->nets[traces->list[i].net];
        skipped += net->shape_count;
        for (uint32_t k = 0U; k < net->zone_count; ++k) {
            const uint32_t item = net->first_item + net->pad_count + net->track_count
                + net->via_count + k;
            const CpBoardZone *zone = &m->index->zones[m->index->net_items[item].index];
            skipped += zone->rule_area || zone->teardrop ? 0U : 1U;
        }
    }
    if (skipped > 0U) {
        cp_measure_skipped(m, skipped);
        cp_measure_say(m, "The trace has ");
        cp_measure_say_count(m, skipped, "zone or shape");
        cp_measure_say(m, " without a middle line, which this rule does not compare.");
    }
}

void cp_measure_crossings(CpMeasure *m)
{
    CpMeasureTraces traces;
    CpMeasureReference reference;
    size_t tracks = 0U;
    if (!cp_measure_traces(m, &traces) || !cp_measure_reference(m, &reference)) {
        return;
    }
    for (uint32_t i = 0U; i < traces.count; ++i) {
        (void)cp_measure_routed(m, traces.list[i].net);
        tracks += m->index->nets[traces.list[i].net].track_count;
    }
    const uint32_t layers = trace_layers(m, &traces);
    const uint32_t near = cp_measure_near_layers(&reference, layers);
    cp_measure_skip_areas(m, &traces);
    if (tracks > 0U && near == 0U) {
        cp_measure_examined(m, tracks);
        cp_measure_absent(m, "The trace has no other layer with a plane.");
        return;
    }
    if (!cp_measure_reference_known(m, &reference, layers)
        || !read_opens(m, &traces, &reference, near)) {
        return;
    }
    for (uint32_t i = 0U; i < m->opens.count; ++i) {
        join_before(m, i);
    }
    if (!join_at_vias(m, &traces)) {
        return;
    }
    measure_places(&m->opens);
    cp_measure_examined(m, tracks);
    if (tracks > 0U) {
        cp_measure_count(m, count_places(&m->opens));
        place_all(m);
    }
}
