#include <math.h>
#include "measure_sense_way.h"

/* The copper of one net as nodes, cut at the pads where a sense line starts and ends. */

enum {
    SAMPLE = 20000,   /* A pad is larger than this step along a track. */
    SAMPLES = 8192,
    HALVES = 30,      /* Half of the step, this number of times, is less than 1 nm. */
    BESIDE_PAD = 1000 /* A cut trace ends this far outside the pad, and does not touch it. */
};

void cp_measure_sense_clear(CpMeasure *m, bool traces)
{
    m->sense.traces = traces;
    m->sense.pad_count = 0U;
    m->sense.node_count = 0U;
    m->sense.direct = false;
    m->sense.other = CP_BOARD_NONE;
}

void cp_measure_sense_pad(CpMeasure *m, uint32_t pad, unsigned end)
{
    CpMeasureSense *sense = &m->sense;
    if (sense->pad_count >= (uint32_t)CP_MEASURE_SENSE_PADS) {
        sense->full = true;
        return;
    }
    sense->pads[sense->pad_count] = pad;
    sense->ends[sense->pad_count] = end;
    sense->pad_count++;
}

static bool is_end(const CpMeasureSense *sense, CpBoardRef ref)
{
    for (uint32_t i = 0U; i < sense->pad_count; ++i) {
        if (ref.kind == CP_BOARD_KIND_PAD && sense->pads[i] == ref.index) {
            return true;
        }
    }
    return false;
}

static bool boxes_touch(const CpBoardBox *one, const CpBoardBox *two, int64_t more)
{
    return (bool)((int64_t)one->min.x - more <= two->max.x
                  && (int64_t)two->min.x - more <= one->max.x
                  && (int64_t)one->min.y - more <= two->max.y
                  && (int64_t)two->min.y - more <= one->max.y);
}

static CpMeasureSenseNode *new_node(CpMeasureSense *sense, const CpMeasureSenseNode *node)
{
    if (sense->node_count >= (uint32_t)CP_MEASURE_SENSE_NODES) {
        sense->full = true;
        return NULL;
    }
    sense->nodes[sense->node_count] = *node;
    sense->node_count++;
    return &sense->nodes[sense->node_count - 1U];
}

/* ---- Tracks ------------------------------------------------------------------------------ */

/* The middle line of the track is this near to a pad where its copper touches the pad. */
static int64_t copper_reach(const CpMeasureSenseNode *track)
{
    return (int64_t)track->stretch.width / 2 + BESIDE_PAD;
}

/* The pads at both ends of the way that are near the track: those of the start of the way go to
 * CpMeasure.shapes, and those of its end to CpMeasure.others. */
static bool read_pads(CpMeasure *m, const CpMeasureSenseNode *track, CpBoardLayer layer)
{
    CpMeasureSense *sense = &m->sense;
    const int64_t more = copper_reach(track);
    cp_geom_shapes_clear(&m->shapes);
    cp_geom_shapes_clear(&m->others);
    for (uint32_t i = 0U; i < sense->pad_count; ++i) {
        const CpBoardRef pad = {CP_BOARD_KIND_PAD, sense->pads[i]};
        CpGeomShapes *list = sense->ends[i] == (unsigned)CP_MEASURE_SENSE_FROM ? &m->shapes
                                                                              : &m->others;
        if (boxes_touch(&track->box, &m->index->pads[pad.index].box, more)
            && cp_board_layer_has(m->index->pads[pad.index].layers, layer)
            && !cp_measure_shapes(m, pad, layer, list)) {
            return false;
        }
    }
    return true;
}

/* The distance of a point to the nearest shape, or 0 in a shape. */
static int64_t away_from(const CpGeomShapes *list, CpBoardPoint point)
{
    int64_t nearest = INT64_MAX;
    for (uint32_t i = 0U; i < list->shape_count; ++i) {
        int64_t depth = 0;
        if (cp_geom_depth(&list->shapes[i], point, &depth) == CP_GEOM_OK && -depth < nearest) {
            nearest = -depth;
        }
    }
    return nearest > 0 ? nearest : 0;
}

/* A look along a track: is its middle line this near to a pad at an end of the way? */
typedef struct {
    const CpMeasureStretch *track;
    int64_t distance;
} Probe;

/* The ends that have such a pad at this place. */
static unsigned ends_at(const CpMeasure *m, const Probe *probe, double at)
{
    const CpBoardPoint point =
        cp_measure_position_point(cp_measure_stretch_at(probe->track, at));
    return (away_from(&m->shapes, point) < probe->distance ? (unsigned)CP_MEASURE_SENSE_FROM : 0U)
        | (away_from(&m->others, point) < probe->distance ? (unsigned)CP_MEASURE_SENSE_TO : 0U);
}

/* Between part[0] and part[1] the line comes to a pad or leaves it. Find this place, on the side
 * without the pad. */
static double find_edge(const CpMeasure *m, const Probe *probe, const double part[2])
{
    double low = part[0];
    double high = part[1];
    const bool inside = (bool)(ends_at(m, probe, low) != 0U);
    for (int i = 0; i < (int)HALVES; ++i) {
        const double middle = (low + high) / 2.0;
        if ((bool)(ends_at(m, probe, middle) != 0U) == inside) {
            low = middle;
        } else {
            high = middle;
        }
    }
    return inside ? high : low;
}

/* A track is cut where its copper touches a pad. Go on from this cut, to the start or to the end
 * of the track, until the middle line comes to the copper of the pad. If the track ends before
 * that, take its end. If it only goes along the pad, take the cut. */
static double find_rim(const CpMeasure *m, const Probe *copper, const double cut[2])
{
    const Probe middle = {copper->track, 1};
    const double step = cut[1] < cut[0] ? -(double)SAMPLE : (double)SAMPLE;
    double part[2] = {cut[0], cut[0]};
    for (int32_t i = 0; i < (int32_t)SAMPLES; ++i) {
        part[1] = cut[0] + step * (double)(i + 1);
        const bool ends = (bool)(part[1] <= 0.0 || part[1] >= copper->track->length);
        part[1] = fmax(0.0, fmin(copper->track->length, part[1]));
        if (ends_at(m, &middle, part[1]) != 0U) {
            /* A point is on the pad from half a nanometre before its edge. */
            const double edge = find_edge(m, &middle, part);
            return step > 0.0 ? ceil(edge) : floor(edge);
        }
        if (ends || ends_at(m, copper, part[1]) == 0U) {
            return ends ? part[1] : cut[0];
        }
        part[0] = part[1];
    }
    return cut[0];
}

/* The part of a track outside the pads. */
static void add_part(CpMeasure *m, const CpMeasureSenseNode *track, const double part[2],
                     const unsigned touches[2])
{
    const Probe copper = {&track->stretch, copper_reach(track)};
    CpMeasureSenseNode *node = part[1] > part[0] ? new_node(&m->sense, track) : NULL;
    if (node == NULL) {
        return;
    }
    for (uint32_t i = 0U; i < 2U; ++i) {
        const double cut[2] = {part[i], i == 0U ? 0.0 : track->stretch.length};
        const double rim = touches[i] != 0U ? find_rim(m, &copper, cut) : part[i];
        const CpBoardPoint at =
            cp_measure_position_point(cp_measure_stretch_at(&track->stretch, rim));
        const int64_t away[2] = {away_from(&m->shapes, at), away_from(&m->others, at)};
        node->touches[i] = touches[i];
        node->rim[i] = rim - part[0];
        node->away[i] = touches[i] != 0U ? (double)(away[0] < away[1] ? away[0] : away[1]) : 0.0;
    }
    cp_measure_stretch_cut(&node->stretch, part);
}

static void add_track(CpMeasure *m, const CpMeasureSenseNode *track)
{
    const Probe copper = {&track->stretch, copper_reach(track)};
    const double length = track->stretch.length;
    const int32_t count = (int32_t)fmin((double)SAMPLES, ceil(length / (double)SAMPLE)) + 1;
    double part[2] = {0.0, 0.0};
    unsigned touches[2] = {0U, 0U};
    unsigned last = ends_at(m, &copper, 0.0);
    for (int32_t i = 1; i <= count; ++i) {
        const double step[2] = {length * (double)(i - 1) / (double)count,
                                length * (double)i / (double)count};
        const unsigned next = ends_at(m, &copper, step[1]);
        /* One pad directly beside the other one, with only this track between them. */
        m->sense.direct = (bool)(m->sense.direct || (last | next) == 3U);
        if (last != 0U && next == 0U) {
            part[0] = find_edge(m, &copper, step);
            touches[0] = last;
        } else if (last == 0U && next != 0U) {
            part[1] = find_edge(m, &copper, step);
            touches[1] = next;
            add_part(m, track, part, touches);
        }
        last = next;
    }
    if (last == 0U) {
        part[1] = length;
        touches[1] = 0U;
        add_part(m, track, part, touches);
    }
}

/* ---- Other copper ------------------------------------------------------------------------ */

bool cp_measure_sense_shapes(CpMeasure *m, const CpMeasureSenseNode *node, CpBoardLayer layer,
                             CpGeomShapes *list)
{
    cp_geom_shapes_clear(list);
    if (!cp_measure_shapes(m, node->ref, layer, list)) {
        return false;
    }
    if (node->ref.kind == CP_BOARD_KIND_ZONE) {
        const bool found = (bool)(node->area < list->shape_count);
        list->shapes[0] = list->shapes[found ? node->area : 0U];
        list->shape_count = found ? 1U : 0U;
    }
    return true;
}

bool cp_measure_sense_touch(CpMeasure *m, CpMeasurePosition *at)
{
    CpGeomGap gap = {0, {0, 0}, {0, 0}};
    bool found = false;
    if (!cp_measure_list_gap(m, &m->shapes, &m->others, &gap, &found) || !found
        || gap.distance > 0) {
        return false;
    }
    at->x = (double)gap.from.x;
    at->y = (double)gap.from.y;
    return true;
}

/* The point is this deep in one of the shapes. */
static bool is_deep(const CpGeomShapes *list, CpBoardPoint point, int64_t least)
{
    for (uint32_t i = 0U; i < list->shape_count; ++i) {
        int64_t depth = 0;
        if (cp_geom_depth(&list->shapes[i], point, &depth) == CP_GEOM_OK && depth >= least) {
            return true;
        }
    }
    return false;
}

/* The ring of a via on one layer is completely in the pad in CpMeasure.shapes. */
static bool is_in_pad(const CpMeasure *m, const CpMeasureSenseNode *node)
{
    return (bool)(node->ref.kind == CP_BOARD_KIND_VIA
                  && is_deep(&m->shapes, m->index->vias[node->ref.index].position,
                             m->index->vias[node->ref.index].size / 2));
}

/* The distance from the middle of a via or pad to the pad in CpMeasure.shapes. */
static double middle_away(const CpMeasure *m, const CpMeasureSenseNode *node)
{
    if (node->ref.kind == CP_BOARD_KIND_VIA) {
        return (double)away_from(&m->shapes, m->index->vias[node->ref.index].position);
    }
    return node->ref.kind == CP_BOARD_KIND_PAD
        ? (double)away_from(&m->shapes, m->index->pads[node->ref.index].position) : 0.0;
}

/* Find the pads that a node touches. The copper of a via in such a pad is a part of the pad, so
 * only its other layers count. */
static void mark_node(CpMeasure *m, CpMeasureSenseNode *node, uint32_t place)
{
    const CpBoardPad *pad = &m->index->pads[m->sense.pads[place]];
    const CpBoardRef ref = {CP_BOARD_KIND_PAD, m->sense.pads[place]};
    CpMeasurePosition at = {0.0, 0.0};
    if (!boxes_touch(&node->box, &pad->box, 0)) {
        return;
    }
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        const CpBoardLayer layer = (CpBoardLayer)i;
        cp_geom_shapes_clear(&m->shapes);
        if ((node->layers & (1U << i)) == 0U || !cp_board_layer_has(pad->layers, layer)
            || !cp_measure_shapes(m, ref, layer, &m->shapes)
            || !cp_measure_sense_shapes(m, node, layer, &m->others)
            || !cp_measure_sense_touch(m, &at)) {
            continue;
        }
        node->away[m->sense.ends[place] == (unsigned)CP_MEASURE_SENSE_FROM ? 0 : 1] =
            middle_away(m, node);
        node->touches[0] |= m->sense.ends[place];
        node->layers &= is_in_pad(m, node) ? ~(1U << i) : UINT32_MAX;
    }
}

static void add_node(CpMeasure *m, CpMeasureSenseNode *node)
{
    for (uint32_t i = 0U; i < m->sense.pad_count; ++i) {
        mark_node(m, node, i);
    }
    (void)new_node(&m->sense, node);
}

/* Each filled area of a zone on this layer is a node. */
static bool add_areas(CpMeasure *m, const CpMeasureSenseNode *zone, CpBoardLayer layer)
{
    cp_geom_shapes_clear(&m->shapes);
    if (!cp_measure_shapes(m, zone->ref, layer, &m->shapes)) {
        return false;
    }
    const uint32_t count = m->shapes.shape_count;
    for (uint32_t i = 0U; i < count; ++i) {
        CpMeasureSenseNode area = *zone;
        area.layers = 1U << layer;
        area.area = i;
        if (cp_measure_sense_shapes(m, &area, layer, &m->shapes)
            && cp_geom_box(&m->shapes.shapes[0], &area.box) == CP_GEOM_OK) {
            add_node(m, &area);
        }
    }
    return true;
}

static bool add_copper(CpMeasure *m, CpMeasureSenseNode *node)
{
    if (node->ref.kind == CP_BOARD_KIND_TRACK) {
        node->stretch = cp_measure_stretch(m->index, node->ref);
        if (!read_pads(m, node, node->stretch.layer)) {
            return false;
        }
        add_track(m, node);
        return true;
    }
    if (node->ref.kind != CP_BOARD_KIND_ZONE) {
        add_node(m, node);
        return true;
    }
    bool good = true;
    for (uint32_t i = 0U; good && i < m->index->copper_count; ++i) {
        good = (bool)((node->layers & (1U << i)) == 0U || add_areas(m, node, (CpBoardLayer)i));
    }
    return good;
}

/* A pad at the start of the way touches one at its end. */
static bool pads_touch(CpMeasure *m, uint32_t from, uint32_t to)
{
    const CpBoardRef pads[2] = {{CP_BOARD_KIND_PAD, from}, {CP_BOARD_KIND_PAD, to}};
    CpMeasurePosition at = {0.0, 0.0};
    if (!boxes_touch(&m->index->pads[from].box, &m->index->pads[to].box, 0)) {
        return false;
    }
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        cp_geom_shapes_clear(&m->shapes);
        cp_geom_shapes_clear(&m->others);
        if (cp_measure_shapes(m, pads[0], (CpBoardLayer)i, &m->shapes)
            && cp_measure_shapes(m, pads[1], (CpBoardLayer)i, &m->others)
            && cp_measure_sense_touch(m, &at)) {
            return true;
        }
    }
    return false;
}

static bool ends_touch(CpMeasure *m)
{
    const CpMeasureSense *sense = &m->sense;
    for (uint32_t i = 0U; i < sense->pad_count * sense->pad_count; ++i) {
        const uint32_t from = i / sense->pad_count;
        const uint32_t to = i % sense->pad_count;
        if (sense->ends[from] == (unsigned)CP_MEASURE_SENSE_FROM
            && sense->ends[to] == (unsigned)CP_MEASURE_SENSE_TO
            && pads_touch(m, sense->pads[from], sense->pads[to])) {
            return true;
        }
    }
    return false;
}

bool cp_measure_sense_read(CpMeasure *m, uint32_t net)
{
    const CpBoardNet *record = &m->index->nets[net];
    m->sense.direct = ends_touch(m);
    cp_measure_reads_net(m, net);
    for (uint32_t i = 0U; i < record->item_count; ++i) {
        const CpBoardRef ref = m->index->net_items[record->first_item + i];
        CpBoardFacts facts;
        const bool filled = (bool)(ref.kind == CP_BOARD_KIND_ZONE
                                   || ref.kind == CP_BOARD_KIND_SHAPE);
        if (is_end(&m->sense, ref) || (filled && m->sense.traces)
            || !cp_board_facts(m->index, ref, &facts)) {
            continue;
        }
        CpMeasureSenseNode node = {.ref = ref, .layers = (uint32_t)facts.layers.bits[0],
                              .box = facts.box, .back = CP_BOARD_NONE};
        if (!add_copper(m, &node)) {
            return false;
        }
    }
    if (m->sense.full) {
        cp_measure_geom_failed(m, CP_GEOM_FULL);
    }
    return (bool)!m->sense.full;
}
