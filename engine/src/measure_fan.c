#include "measure_work.h"
#include <math.h>
#include "geom_math.h"
#include "measure_piece.h"

/* Distances between two nets that go to the same part.
 *
 * The pads of this part do not count, and also not a trace from such a pad for as long as
 * its distance to the other net grows. So the program follows each trace from the pad in
 * small steps. The place where the distance does not grow has the largest distance there,
 * so the size of a step has almost no effect on the smallest distance of the rest. */

enum {
    STEP = 25000,
    GROWTH = 2, /* A smaller change is an error of rounding. */
    STEPS_MAX = 100000,
    CHAIN_MAX = 256,
    JOIN = 1000
};

static const CpGeomGap no_gap = {0, {0, 0}, {0, 0}};

/* ---- Nets of one part ------------------------------------------------------------ */

/* The fan-out of this part does not count. */
static bool has_fan_out(const CpMeasure *m, uint32_t part)
{
    bool found = (bool)(!m->fan.limited);
    for (uint32_t i = 0U; !found && i < m->fan.count; ++i) {
        found = (bool)(m->fan.parts[i] == part);
    }
    return (bool)(found && part != CP_BOARD_NONE);
}

/* The object is a pad on such a part that also has the other net. */
static bool is_shared(const CpMeasure *m, CpBoardRef ref, uint32_t other)
{
    const uint32_t part = ref.kind == CP_BOARD_KIND_PAD ? m->index->pads[ref.index].footprint
                                                        : CP_BOARD_NONE;
    bool found = false;
    if (!has_fan_out(m, part)) {
        return false;
    }
    for (uint32_t i = 0U; i < m->index->footprints[part].pad_count; ++i) {
        const uint32_t pad = m->index->footprints[part].first_pad + i;
        found = (bool)(found || m->index->pads[pad].net == other);
    }
    return found;
}

static void mark_part(CpMeasure *m, uint32_t part)
{
    const CpBoardFootprint *record = &m->index->footprints[part];
    for (uint32_t i = 0U; i < record->pad_count; ++i) {
        const uint32_t net = m->index->pads[record->first_pad + i].net;
        if (net != CP_BOARD_NONE) {
            m->net_marks[net] = m->last_mark;
        }
    }
}

/* Give a new mark to each net that has such a part with this net. */
static void mark_nets(CpMeasure *m, uint32_t net)
{
    const CpBoardNet *record = &m->index->nets[net];
    m->last_mark++;
    for (uint32_t i = 0U; i < record->pad_count; ++i) {
        const uint32_t pad = m->index->net_items[record->first_item + i].index;
        const uint32_t part = m->index->pads[pad].footprint;
        if (has_fan_out(m, part)) {
            mark_part(m, part);
        }
    }
}

/* ---- The copper of one net -------------------------------------------------------- */

static double line_length(const CpGeomShape *line)
{
    double length = 0.0;
    for (uint32_t i = 0U; i + 1U < line->count; ++i) {
        const CpGeomSide side = {line->points[i], line->points[i + 1U]};
        length += cp_geom_span(side);
    }
    return length;
}

/* Name the shapes of the list from first. */
static bool name_shapes(CpMeasureCounted *copper, uint32_t first, CpBoardRef ref,
                        CpBoardLayer layer)
{
    for (uint32_t i = first; i < copper->list.shape_count; ++i) {
        if (cp_geom_box(&copper->shapes[i], &copper->boxes[i]) != CP_GEOM_OK) {
            return false;
        }
        copper->refs[i] = ref;
        copper->layers[i] = layer;
        copper->from[i] = 0.0;
        copper->to[i] = line_length(&copper->shapes[i]);
    }
    return true;
}

static bool read_object(CpMeasure *m, CpMeasureCounted *copper, CpBoardRef ref,
                        CpBoardLayerSet layers)
{
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        const uint32_t first = copper->list.shape_count;
        if (cp_board_layer_has(layers, (CpBoardLayer)i)
            && (!cp_piece_shapes(m, ref, (CpBoardLayer)i, &copper->list)
                || !name_shapes(copper, first, ref, (CpBoardLayer)i))) {
            return false;
        }
    }
    return true;
}

/* A teardrop joins a pad and its trace, so the one at such a pad belongs to the fan-out. */
static bool is_teardrop(const CpMeasure *m, CpBoardRef ref, const CpBoardNet *record,
                        uint32_t other)
{
    bool found = false;
    if (ref.kind != CP_BOARD_KIND_ZONE || !m->index->zones[ref.index].teardrop) {
        return false;
    }
    for (uint32_t i = 0U; !found && i < record->pad_count; ++i) {
        const CpBoardRef pad = m->index->net_items[record->first_item + i];
        found = (bool)(cp_measure_boxes_near(m->index->pads[pad.index].box,
                                             m->index->zones[ref.index].box, 0)
                       && is_shared(m, pad, other));
    }
    return found;
}

/* The object counts for the distance to the other net. Only the net of the search is
 * limited to the copper of the subjects. */
static bool is_read(const CpMeasure *m, const CpMeasureCounted *copper, CpBoardRef ref,
                    uint32_t other)
{
    const bool all = (bool)(!m->fan.limited || copper != &m->counted[0]);
    return (bool)((all || cp_measure_is_subject_copper(m, ref)) && !is_shared(m, ref, other)
                  && !is_teardrop(m, ref, &m->index->nets[copper->net], other));
}

/* All copper of the net on these layers, without the pads of the parts with both nets. */
static bool read_copper(CpMeasure *m, CpMeasureCounted *copper, uint32_t other,
                        CpBoardLayerSet layers)
{
    const CpBoardNet *record = &m->index->nets[copper->net];
    const CpGeomShapes list = {
        .shapes = copper->shapes, .shape_capacity = (uint32_t)CP_MEASURE_COUNTED,
        .points = copper->points, .point_capacity = (uint32_t)CP_MEASURE_COUNTED_POINTS};
    copper->list = list;
    cp_measure_reads_net(m, copper->net);
    for (uint32_t i = 0U; i < record->item_count; ++i) {
        const CpBoardRef ref = m->index->net_items[record->first_item + i];
        if (is_read(m, copper, ref, other) && !read_object(m, copper, ref, layers)) {
            return false;
        }
    }
    return true;
}

/* ---- The fan-out --------------------------------------------------------------------- */

/* A way along the traces from a pad. The shapes of the pad on the layer are in
 * CpMeasure.shapes. last is the distance at the last step, or less than 0 in the pad. */
typedef struct {
    CpMeasureCounted *own;
    const CpMeasureCounted *other;
    bool same_layer;
    uint32_t shape;
    bool back; /* The way goes from the end of the trace to its start. */
    double last;
} Walk;

static CpBoardPoint line_end(const CpGeomShape *line, bool last)
{
    return line->points[last ? line->count - 1U : 0U];
}

/* The point at this distance from the start of a line. */
static CpBoardPoint point_at(const CpGeomShape *line, double along)
{
    double rest = along;
    for (uint32_t i = 0U; i + 1U < line->count; ++i) {
        const CpGeomSide side = {line->points[i], line->points[i + 1U]};
        const double length = cp_geom_span(side);
        if (rest <= length && length > 0.0) {
            return cp_geom_at(side, rest / length);
        }
        rest -= length;
    }
    return line_end(line, true);
}

static bool in_pad(const CpMeasure *m, CpBoardPoint at)
{
    const CpGeomShape point = {&at, 1U, 0, false};
    for (uint32_t i = 0U; i < m->shapes.shape_count; ++i) {
        CpGeomGap gap = no_gap;
        if (cp_geom_distance(&point, &m->shapes.shapes[i], &gap) == CP_GEOM_OK
            && gap.distance == 0) {
            return true;
        }
    }
    return false;
}

/* The distance from a place of a trace to the other net, or less than 0 without one. */
static double away(const Walk *walk, CpBoardPoint at)
{
    const CpGeomShape round = {&at, 1U, walk->own->shapes[walk->shape].radius, false};
    CpBoardBox box = {{0, 0}, {0, 0}};
    double best = -1.0;
    if (cp_geom_box(&round, &box) != CP_GEOM_OK) {
        return best;
    }
    for (uint32_t i = 0U; i < walk->other->list.shape_count; ++i) {
        CpGeomGap gap = no_gap;
        const bool compared = (bool)(!walk->same_layer
            || walk->other->layers[i] == walk->own->layers[walk->shape]);
        if (compared && (best < 0.0 || cp_measure_box_gap(box, walk->other->boxes[i]) < best)
            && cp_geom_distance(&round, &walk->other->shapes[i], &gap) == CP_GEOM_OK
            && (best < 0.0 || (double)gap.distance < best)) {
            best = (double)gap.distance;
        }
    }
    return best;
}

/* All of the trace is fan-out. The end is then before the start, also for a trace without a
 * length. */
static void take_all(const Walk *walk)
{
    walk->own->from[walk->shape] = 0.0;
    walk->own->to[walk->shape] = -1.0;
}

/* Take off the trace up to this distance from the side of the pad. */
static void take_off(const Walk *walk, double along, double length)
{
    double *from = &walk->own->from[walk->shape];
    double *to = &walk->own->to[walk->shape];
    if (walk->back) {
        *to = fmin(*to, length - along);
    } else {
        *from = fmax(*from, along);
    }
}

/* The distance grows over this step. The last step of a trace can be so short that its growth
 * is not larger than an error of rounding. */
static bool grows(double last, double next, double step)
{
    return (bool)(step < 0.5 * (double)STEP ? next >= last - (double)GROWTH
                                            : next > last + (double)GROWTH);
}

/* Follow one trace. Return true if all of it is fan-out. */
static bool follow(const CpMeasure *m, Walk *walk)
{
    const CpGeomShape *line = &walk->own->shapes[walk->shape];
    const double length = line_length(line);
    double good = 0.0;
    for (uint32_t i = 0U; i < (uint32_t)STEPS_MAX; ++i) {
        const double along = fmin((double)i * (double)STEP, length);
        const CpBoardPoint at = point_at(line, walk->back ? length - along : along);
        const double distance = walk->last < 0.0 && in_pad(m, at) ? -1.0 : away(walk, at);
        if (walk->last >= 0.0 && i > 0U && !grows(walk->last, distance, along - good)) {
            take_off(walk, good, length);
            return false;
        }
        walk->last = distance;
        good = along;
        if (along >= length) {
            take_all(walk);
            return true;
        }
    }
    take_off(walk, good, length);
    return false;
}

static bool joins(CpBoardPoint one, CpBoardPoint two)
{
    const CpGeomSide side = {one, two};
    return (bool)(cp_geom_square(side) <= (int64_t)JOIN * JOIN);
}

/* Go on to the only other trace that starts where this one ends. */
static bool next_trace(Walk *walk)
{
    const CpMeasureCounted *own = walk->own;
    const CpBoardPoint end = line_end(&own->shapes[walk->shape], (bool)!walk->back);
    uint32_t found = 0U;
    uint32_t next = 0U;
    bool back = false;
    for (uint32_t i = 0U; i < own->list.shape_count; ++i) {
        const bool other = (bool)(i != walk->shape && own->refs[i].kind == CP_BOARD_KIND_TRACK
                                  && own->layers[i] == own->layers[walk->shape]);
        const bool starts = (bool)(other && joins(line_end(&own->shapes[i], false), end));
        if (starts || (other && joins(line_end(&own->shapes[i], true), end))) {
            found++;
            next = i;
            back = (bool)!starts;
        }
    }
    walk->shape = next;
    walk->back = back;
    return (bool)(found == 1U);
}

/* Follow the traces one behind the other, up to the end of the fan-out. */
static void follow_all(const CpMeasure *m, Walk *walk)
{
    bool more = true;
    for (uint32_t i = 0U; more && i < (uint32_t)CHAIN_MAX; ++i) {
        more = (bool)(follow(m, walk) && next_trace(walk));
    }
}

/* Follow all traces that start in the pad, on one layer. */
static void leave_pad(const CpMeasure *m, const Walk *start, CpBoardLayer layer)
{
    const CpMeasureCounted *own = start->own;
    for (uint32_t i = 0U; i < 2U * own->list.shape_count; ++i) {
        const uint32_t shape = i / 2U;
        Walk walk = *start;
        walk.shape = shape;
        walk.back = (bool)(i % 2U != 0U);
        if (own->refs[shape].kind == CP_BOARD_KIND_TRACK && own->layers[shape] == layer
            && in_pad(m, line_end(&own->shapes[shape], walk.back))) {
            follow_all(m, &walk);
        }
    }
}

static bool leave_layers(CpMeasure *m, const Walk *start, CpBoardRef pad)
{
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        cp_geom_shapes_clear(&m->shapes);
        if (!cp_measure_shapes(m, pad, (CpBoardLayer)i, &m->shapes)) {
            return false;
        }
        leave_pad(m, start, (CpBoardLayer)i);
    }
    return true;
}

/* Find the fan-out of all pads of one net. */
static bool find_fan_out(CpMeasure *m, CpMeasureCounted *own, const CpMeasureCounted *other,
                         bool same_layer)
{
    const CpBoardNet *record = &m->index->nets[own->net];
    const Walk start = {own, other, same_layer, 0U, false, -1.0};
    for (uint32_t i = 0U; i < record->pad_count; ++i) {
        const CpBoardRef ref = m->index->net_items[record->first_item + i];
        if (is_shared(m, ref, other->net) && !leave_layers(m, &start, ref)) {
            return false;
        }
    }
    return true;
}

/* Keep only the part of a trace that counts. It keeps its place in the list. */
static bool shorten(CpMeasureCounted *copper, uint32_t shape)
{
    CpGeomShapes *list = &copper->list;
    CpGeomShape *line = &copper->shapes[shape];
    const CpBoardPoint start = point_at(line, copper->from[shape]);
    const CpBoardPoint end = point_at(line, copper->to[shape]);
    if (line->count + 2U > list->point_capacity - list->point_count) {
        return false;
    }
    CpBoardPoint *points = &list->points[list->point_count];
    uint32_t count = 1U;
    double along = 0.0;
    points[0] = start;
    for (uint32_t i = 1U; i + 1U < line->count; ++i) {
        const CpGeomSide side = {line->points[i - 1U], line->points[i]};
        along += cp_geom_span(side);
        if (along > copper->from[shape] && along < copper->to[shape]) {
            points[count] = line->points[i];
            count++;
        }
    }
    points[count] = end;
    count++;
    list->point_count += count;
    line->points = points;
    line->count = count;
    return (bool)(cp_geom_box(line, &copper->boxes[shape]) == CP_GEOM_OK);
}

static bool shorten_all(CpMeasureCounted *copper)
{
    for (uint32_t i = 0U; i < copper->list.shape_count; ++i) {
        const bool cut = (bool)(copper->refs[i].kind == CP_BOARD_KIND_TRACK
            && (copper->from[i] > 0.0 || copper->to[i] < line_length(&copper->shapes[i])));
        if (cut && copper->from[i] <= copper->to[i] && !shorten(copper, i)) {
            return false;
        }
    }
    return true;
}

/* ---- Compare --------------------------------------------------------------------------- */

/* A trace that is all fan-out does not count. A trace of one point has no length. */
static bool counts(const CpMeasureCounted *copper, uint32_t shape)
{
    return (bool)(copper->refs[shape].kind != CP_BOARD_KIND_TRACK
                  || copper->from[shape] <= copper->to[shape]);
}

/* The fan-out ends in the middle of the track. */
static bool is_cut(const CpMeasure *m, const CpMeasureCounted *copper, uint32_t shape)
{
    const CpBoardRef ref = copper->refs[shape];
    if (ref.kind != CP_BOARD_KIND_TRACK) {
        return false;
    }
    const CpBoardSegment *track = &m->index->tracks[ref.index];
    const CpGeomSide line = {track->start, track->end};
    return (bool)(track->arc || copper->from[shape] > 0.0 || copper->to[shape] < cp_geom_span(line));
}

/* The error of the distance of two shapes. An end of the fan-out has an error of its own. */
static int64_t error_of(const CpMeasure *m, uint32_t shape, uint32_t other, const CpMeasureGap *gap, int64_t distance)
{
    enum {
        NEAR = 2, /* A pair that is farther away has no effect. */
        FAN_ERROR = 3 /* The fan-out stops at a growth below 2 nm, and the point there is a whole nanometre. */
    };
    const CpMeasureCounted *own = &m->counted[0];
    const CpMeasureCounted *far = &m->counted[1];
    const bool cut = (bool)(is_cut(m, own, shape) || is_cut(m, far, other));
    const bool near = (bool)(!gap->found || distance <= gap->distance + (int64_t)NEAR);
    const bool exact = (bool)(near && !cut && cp_geom_exact(&own->shapes[shape], &far->shapes[other], distance));
    return cp_measure_pair_error(m, own->refs[shape], far->refs[other], exact) + (cut ? (int64_t)FAN_ERROR : 0);
}

static bool compare_shape(const CpMeasure *m, uint32_t shape, bool same_layer, CpMeasureGap *gap)
{
    const CpMeasureCounted *own = &m->counted[0];
    const CpMeasureCounted *other = &m->counted[1];
    bool compared = false;
    for (uint32_t i = 0U; i < other->list.shape_count; ++i) {
        CpGeomGap next = no_gap;
        if (!counts(other, i) || (same_layer && other->layers[i] != own->layers[shape])) {
            continue;
        }
        compared = true;
        if (cp_measure_can_be_near(gap, cp_measure_box_gap(own->boxes[shape], other->boxes[i]))
            && cp_geom_distance(&own->shapes[shape], &other->shapes[i], &next) == CP_GEOM_OK) {
            cp_measure_gap_low(gap, next.distance, error_of(m, shape, i, gap, next.distance));
            const CpMeasureGap better = {
                true, next.distance, next.from, next.to, own->layers[shape], own->refs[shape],
                other->refs[i], gap->unknown, gap->low};
            *gap = !gap->found || next.distance < gap->distance ? better : *gap;
        }
    }
    return compared;
}

/* The two nets have copper in less than the best distance. If not, a search for the fan-out
 * cannot change the result, and most nets of a large part are far away. */
static bool is_near(const CpMeasure *m, bool same_layer, const CpMeasureGap *gap)
{
    const CpMeasureCounted *own = &m->counted[0];
    const CpMeasureCounted *far = &m->counted[1];
    bool near = (bool)!gap->found;
    for (uint32_t i = 0U; !near && i < own->list.shape_count; ++i) {
        for (uint32_t k = 0U; !near && k < far->list.shape_count; ++k) {
            near = (bool)((!same_layer || own->layers[i] == far->layers[k])
                          && cp_measure_can_be_near(
                                 gap, cp_measure_box_gap(own->boxes[i], far->boxes[k])));
        }
    }
    return near;
}

size_t cp_measure_net_gap(CpMeasure *m, const CpMeasureNetSearch *search, uint32_t other,
                          CpMeasureGap *gap)
{
    CpMeasureCounted *own = &m->counted[0];
    CpMeasureCounted *far = &m->counted[1];
    bool compared = false;
    own->net = search->net;
    far->net = other;
    const bool read = (bool)(read_copper(m, own, other, search->on)
                             && read_copper(m, far, search->net, search->near));
    if (read && !is_near(m, search->same_layer, gap)) {
        return own->list.shape_count > 0U && far->list.shape_count > 0U ? 1U : 0U;
    }
    if (!read || !find_fan_out(m, own, far, search->same_layer)
        || !find_fan_out(m, far, own, search->same_layer) || !shorten_all(own)
        || !shorten_all(far)) {
        cp_measure_skipped(m, 1U);
        cp_measure_give_up(m, "A net is too large to find its fan-out.");
        return 0U;
    }
    for (uint32_t i = 0U; i < own->list.shape_count; ++i) {
        compared = (bool)((counts(own, i) && compare_shape(m, i, search->same_layer, gap))
                          || compared);
    }
    return compared ? 1U : 0U;
}

/* ---- The nearest net ----------------------------------------------------------------- */

/* The nets of the parts of this net. Each one is compared one time. */
static size_t compare_shared(CpMeasure *m, const CpMeasureNetSearch *search, CpMeasureGap *gap)
{
    const uint32_t mark = m->last_mark;
    size_t compared = 0U;
    for (uint32_t i = 0U; i < m->index->net_count; ++i) {
        if (i != search->net && m->net_marks[i] == mark
            && (search->kinds & (1U << (unsigned)cp_measure_net_kind(m, i))) != 0U) {
            compared += cp_measure_net_gap(m, search, i, gap);
        }
    }
    return compared;
}

size_t cp_measure_nearest_net(CpMeasure *m, const CpMeasureNetSearch *search, CpMeasureGap *gap)
{
    const CpBoardNet *record = &m->index->nets[search->net];
    size_t compared = 0U;
    mark_nets(m, search->net);
    for (uint32_t i = 0U; i < record->item_count; ++i) {
        const CpMeasureSearch one = {
            m->index->net_items[record->first_item + i], search->on, search->near,
            search->same_layer, true, search->kinds};
        compared += cp_measure_nearest(m, &one, gap) ? 1U : 0U;
    }
    return compared + compare_shared(m, search, gap);
}

void cp_measure_net_unknown(CpMeasure *m, const CpMeasureNetSearch *search,
                            const CpMeasureGap *gap)
{
    const CpBoardNet *record = &m->index->nets[search->net];
    if (!gap->unknown) {
        return;
    }
    mark_nets(m, search->net);
    for (uint32_t i = 0U; i < record->item_count; ++i) {
        const CpMeasureSearch one = {
            m->index->net_items[record->first_item + i], search->on, search->near,
            search->same_layer, true, search->kinds};
        cp_measure_nearest_unknown(m, &one, gap);
    }
}

/* ---- The copper of the subjects -------------------------------------------------------- */

enum {
    SUBJECT_NETS = 64
};

/* The nets of the subjects that were compared. */
typedef struct {
    uint32_t nets[SUBJECT_NETS];
    uint32_t count;
} Done;

/* Return false for a net that is in the list. A full list only makes the search slower. */
static bool is_new(Done *done, uint32_t net)
{
    for (uint32_t i = 0U; i < done->count; ++i) {
        if (done->nets[i] == net) {
            return false;
        }
    }
    if (done->count < (uint32_t)SUBJECT_NETS) {
        done->nets[done->count] = net;
        done->count++;
    }
    return true;
}

/* The copper without a known shape near all copper of the subjects. */
static void say_subject_unknown(CpMeasure *m, const CpMeasureNetSearch *search,
                                const CpMeasureGap *gap)
{
    CpMeasureStep step = {0U, 0U};
    CpBoardRef ref = {CP_BOARD_KIND_NONE, 0U};
    while (gap->unknown && cp_measure_copper_next(m, &step, &ref)) {
        CpBoardFacts facts;
        const CpMeasureSearch near = {ref, search->on, search->near, search->same_layer, true,
                                      search->kinds};
        m->last_mark++;
        if (cp_board_facts(m->index, ref, &facts) && facts.net != CP_BOARD_NONE) {
            mark_nets(m, facts.net);
        }
        cp_measure_nearest_unknown(m, &near, gap);
    }
}

size_t cp_measure_subject_gap(CpMeasure *m, const CpMeasureNetSearch *search, CpMeasureGap *gap)
{
    Done done = {{0U}, 0U};
    CpMeasureStep step = {0U, 0U};
    CpBoardRef ref = {CP_BOARD_KIND_NONE, 0U};
    size_t compared = 0U;
    m->fan.limited = true;
    while (cp_measure_copper_next(m, &step, &ref)) {
        CpBoardFacts facts;
        const bool good = cp_board_facts(m->index, ref, &facts);
        const uint32_t net = good ? facts.net : CP_BOARD_NONE;
        CpMeasureNetSearch one = *search;
        one.net = net;
        m->last_mark++;
        if (net != CP_BOARD_NONE) {
            mark_nets(m, net);
        }
        const CpMeasureSearch near = {ref, search->on, search->near, search->same_layer, true,
                                      search->kinds};
        compared += cp_measure_nearest(m, &near, gap) ? 1U : 0U;
        if (net != CP_BOARD_NONE && is_new(&done, net)) {
            compared += compare_shared(m, &one, gap);
        }
    }
    say_subject_unknown(m, search, gap);
    m->fan.limited = false;
    return compared;
}
