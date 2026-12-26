#include "measure_return.h"
#include <math.h>

/* The parts of a trace beside a layer change, for its reference plane.
 *
 * The first part is the via itself. The next ones are straight lines along the copper of the trace, up
 * to 4 mm. The way goes on at each joint, through a pad and into each branch, so a division of a track
 * has no effect. Each part knows the one before it. The way cannot follow a zone or a drawn shape of
 * the net: a part that touches one has leaks set. */

enum {
    TRACKS = 64, /* Of one way. */
    MOST = 4000000, /* The way ends at this distance from the middle of the via. */
    BENT = 1000     /* A straight part differs from an arc by up to this. */
};

/* The way comes to a track at this position on it. */
typedef struct {
    uint32_t node; /* In CpMeasureJoin. */
    double at;
    double distance;
    uint32_t before; /* The last part. */
    bool done;
} Arrival;

typedef struct {
    uint32_t layer;
    uint32_t root; /* The part of the via. */
    uint32_t count;
    Arrival list[TRACKS];
    bool full;
} Way;

static double apart(CpMeasurePosition one, CpBoardPoint two)
{
    return hypot(one.x - (double)two.x, one.y - (double)two.y);
}

static CpMeasurePosition position_of(CpBoardPoint at)
{
    const CpMeasurePosition result = {(double)at.x, (double)at.y};
    return result;
}

/* Another kind of copper of the net touches this part. */
static bool find_leak(CpMeasure *m, const CpMeasureHopPoint *part, int32_t width)
{
    const CpBoardPoint ends[2] = {part->from, part->to};
    const CpGeomShape shape = {ends, 2U, width / 2, false};
    CpBoardBox box = {{0, 0}, {0, 0}};
    bool found = false;
    if (cp_geom_box(&shape, &box) != CP_GEOM_OK) {
        return true;
    }
    for (uint32_t i = 0U; !found && i < m->join.count; ++i) {
        const CpMeasureNode *node = &m->join.nodes[i];
        found = (bool)((node->ref.kind == CP_BOARD_KIND_ZONE || node->ref.kind == CP_BOARD_KIND_SHAPE)
                       && (node->layers & (1U << part->layer)) != 0U
                       && cp_measure_boxes_touch(box, node->box)
                       && cp_measure_node_touches(m, node, &shape, (CpBoardLayer)part->layer));
    }
    return found;
}

/* Add a part with this width of the copper, and return its number. The last one counts for each of
 * them that does not fit. */
static uint32_t add_part(CpMeasure *m, const CpMeasureHopPoint *part, int32_t width)
{
    CpMeasureHops *hops = &m->hops;
    const uint32_t place = hops->point_count;
    if (place >= (uint32_t)CP_MEASURE_HOP_POINTS) {
        hops->full = true;
        return (uint32_t)CP_MEASURE_HOP_POINTS - 1U;
    }
    hops->points[place] = *part;
    hops->points[place].leaks = find_leak(m, part, width);
    for (uint32_t i = 0U; i < (uint32_t)CP_MEASURE_NEAR; ++i) {
        hops->points[place].spots[i].net = CP_BOARD_NONE;
    }
    hops->point_count++;
    return place;
}

/* Add the straight line through a pad. */
static uint32_t add_line(CpMeasure *m, const Way *way, CpGeomSide line, uint32_t before)
{
    const CpMeasureHopPoint part = {.from = line.from, .to = line.to, .before = before,
                                    .layer = way->layer};
    return cp_geom_is_point(line) ? before : add_part(m, &part, 0);
}

/* The way comes to a track. If it was there before, the shorter line counts. The nearest track is the next one,
 * so no shorter line comes to a track that is done: see needs_look. */
static void arrive(Way *way, const Arrival *next)
{
    uint32_t place = 0U;
    if (next->distance > (double)MOST) {
        return;
    }
    while (place < way->count && way->list[place].node != next->node) {
        place++;
    }
    if (place < way->count) {
        Arrival *old = &way->list[place];
        if (next->distance < old->distance) {
            *old = *next;
        }
        return;
    }
    if (way->count >= (uint32_t)TRACKS) {
        way->full = true;
        return;
    }
    way->list[way->count] = *next;
    way->count++;
}

/* The way did not come to this track before, or only on a longer line. */
static bool needs_look(const Way *way, uint32_t node, double distance)
{
    bool needs = true;
    for (uint32_t i = 0U; i < way->count; ++i) {
        needs = (bool)(needs && (way->list[i].node != node
                                 || (!way->list[i].done && distance < way->list[i].distance)));
    }
    return needs;
}

/* The track with the shortest way that needs a look, or NULL. */
static Arrival *next_track(Way *way)
{
    Arrival *best = NULL;
    for (uint32_t i = 0U; i < way->count; ++i) {
        Arrival *next = &way->list[i];
        if (!next->done && (best == NULL || next->distance < best->distance)) {
            best = next;
        }
    }
    return best;
}

/* ---- Along one track --------------------------------------------------------------------- */

/* Add the parts from the start of the way on this track to a position. Return the last one. The way
 * ends at its largest distance, and goes on behind it. */
static uint32_t add_parts(CpMeasure *m, const Way *way, const Arrival *from,
                          const CpMeasureStretch *piece, double to)
{
    const double whole = fabs(to - from->at);
    const double length = fmin(whole, (double)MOST - from->distance);
    const double sign = to < from->at ? -1.0 : 1.0;
    const double most = piece->arc ? sqrt(8.0 * (double)BENT * piece->radius) : length;
    const uint32_t count = length > 0.0 ? (uint32_t)ceil(length / fmax(most, 1.0)) : 0U;
    uint32_t last = from->before;
    for (uint32_t i = 0U; i < count; ++i) {
        const double begin = from->at + sign * length * (double)i / (double)count;
        const double end = from->at + sign * length * (double)(i + 1U) / (double)count;
        const CpMeasureHopPoint part = {
            .from = cp_measure_position_point(cp_measure_stretch_at(piece, begin)),
            .to = cp_measure_position_point(cp_measure_stretch_at(piece, end)), .before = last,
            .layer = way->layer, .last = (bool)(i + 1U == count && whole > length)};
        last = add_part(m, &part, piece->width);
    }
    return last;
}

/* ---- To the next track ------------------------------------------------------------------- */

/* Where one track touches another one. */
typedef struct {
    bool found;
    double own;
    double other;
    CpGeomSide pad; /* The line in a pad between them. */
} Joint;

/* An end of one track is on the other one. */
static void meet_end(const CpMeasureStretch *piece, const CpMeasureStretch *other, uint32_t end,
                     Joint *joint)
{
    const CpBoardPoint at = piece->ends[end];
    const double near = cp_measure_stretch_nearest(other, position_of(at));
    const double touch = ((double)piece->width + (double)other->width) / 2.0;
    if (!joint->found && apart(cp_measure_stretch_at(other, near), at) <= touch) {
        joint->found = true;
        joint->own = end == 0U ? 0.0 : piece->length;
        joint->other = near;
    }
}

/* The tracks cross or touch each other between their ends. */
static void meet_between(const CpMeasureStretch *piece, const CpMeasureStretch *other, Joint *joint)
{
    CpBoardPoint points[2][CP_MEASURE_STRETCH_POINTS];
    CpGeomShape lines[2] = {cp_measure_stretch_shape(piece, points[0]),
                            cp_measure_stretch_shape(other, points[1])};
    CpGeomGap gap = {0, {0, 0}, {0, 0}};
    const int64_t touch = (int64_t)lines[0].radius + (int64_t)lines[1].radius;
    lines[0].radius = 0;
    lines[1].radius = 0;
    if (cp_geom_distance(&lines[0], &lines[1], &gap) == CP_GEOM_OK && gap.distance <= touch) {
        joint->found = true;
        joint->own = cp_measure_stretch_nearest(piece, position_of(gap.from));
        joint->other = cp_measure_stretch_nearest(other, position_of(gap.to));
    }
}

/* Both tracks end in this pad or via, or go across its middle. */
static void meet_pad(const CpMeasureNode *pad, const CpMeasureStretch *piece,
                     const CpMeasureStretch *other, Joint *joint)
{
    for (uint32_t i = 0U; !joint->found && i < 4U; ++i) {
        const CpBoardPoint one = piece->ends[i / 2U];
        const CpBoardPoint two = other->ends[i % 2U];
        if (cp_measure_box_has(pad->box, one) && cp_measure_box_has(pad->box, two)) {
            joint->found = true;
            joint->own = i / 2U == 0U ? 0.0 : piece->length;
            joint->other = i % 2U == 0U ? 0.0 : other->length;
            joint->pad = (CpGeomSide){one, two};
        }
    }
    const CpGeomSide across = {pad->box.min, pad->box.max};
    const CpMeasurePosition middle = position_of(cp_geom_at(across, 0.5));
    const double own = cp_measure_stretch_nearest(piece, middle);
    const double far = cp_measure_stretch_nearest(other, middle);
    const CpGeomSide line = {cp_measure_position_point(cp_measure_stretch_at(piece, own)),
                             cp_measure_position_point(cp_measure_stretch_at(other, far))};
    if (!joint->found && cp_measure_box_has(pad->box, line.from)
        && cp_measure_box_has(pad->box, line.to)) {
        const Joint found = {true, own, far, line};
        *joint = found;
    }
}

static Joint joint_of(const CpMeasure *m, const Way *way, const CpMeasureStretch *piece,
                      const CpMeasureStretch *other)
{
    Joint joint = {.found = false};
    Joint back = {.found = false};
    meet_end(piece, other, 0U, &joint);
    meet_end(piece, other, 1U, &joint);
    meet_end(other, piece, 0U, &back);
    meet_end(other, piece, 1U, &back);
    if (!joint.found && back.found) {
        const Joint turned = {.found = true, .own = back.other, .other = back.own};
        return turned;
    }
    if (!joint.found && cp_measure_boxes_touch(m->index->tracks[piece->ref.index].box,
                                               m->index->tracks[other->ref.index].box)) {
        meet_between(piece, other, &joint);
    }
    for (uint32_t i = 0U; !joint.found && i < m->join.count; ++i) {
        const CpMeasureNode *pad = &m->join.nodes[i];
        if ((pad->ref.kind == CP_BOARD_KIND_PAD || pad->ref.kind == CP_BOARD_KIND_VIA)
            && (pad->layers & (1U << way->layer)) != 0U) {
            meet_pad(pad, piece, other, &joint);
        }
    }
    return joint;
}

static bool is_track(const CpMeasureNode *node, uint32_t layer)
{
    return (bool)(node->ref.kind == CP_BOARD_KIND_TRACK && (node->layers & (1U << layer)) != 0U);
}

/* Go along one track, and to each track that touches it. */
static void follow(CpMeasure *m, Way *way, const Arrival *from)
{
    const CpMeasureNode *own = &m->join.nodes[from->node];
    const CpMeasureStretch piece = cp_measure_stretch(m->index, own->ref);
    (void)add_parts(m, way, from, &piece, 0.0);
    (void)add_parts(m, way, from, &piece, piece.length);
    /* The largest pad that a way goes through is not larger than the way. */
    const CpBoardBox box = cp_measure_larger_box(own->box, (int64_t)MOST);
    for (uint32_t i = 0U; i < m->join.count; ++i) {
        const CpMeasureNode *node = &m->join.nodes[i];
        if (i == from->node || !is_track(node, way->layer)
            || !cp_measure_boxes_touch(box, node->box)) {
            continue;
        }
        const CpMeasureStretch other = cp_measure_stretch(m->index, node->ref);
        const Joint joint = joint_of(m, way, &piece, &other);
        const double distance = from->distance + fabs(joint.own - from->at)
            + cp_geom_span(joint.pad);
        if (joint.found && distance <= (double)MOST && needs_look(way, i, distance)) {
            const uint32_t before = add_parts(m, way, from, &piece, joint.own);
            const Arrival next = {i, joint.other, distance, add_line(m, way, joint.pad, before),
                                  false};
            arrive(way, &next);
        }
    }
}

/* ---- The start ------------------------------------------------------------------------------ */

/* The pad is in the copper of the via, and the track ends in this pad. */
static void start_in_pad(CpMeasure *m, Way *way, const CpMeasureHop *hop,
                         const CpMeasureNode *pad)
{
    for (uint32_t i = 0U; i < 2U * m->join.count; ++i) {
        const CpMeasureNode *node = &m->join.nodes[i / 2U];
        if (!is_track(node, way->layer) || !cp_measure_boxes_touch(pad->box, node->box)) {
            continue;
        }
        const CpMeasureStretch piece = cp_measure_stretch(m->index, node->ref);
        const CpBoardPoint end = piece.ends[i % 2U];
        if (cp_measure_box_has(pad->box, end)) {
            const CpGeomSide line = {hop->at, end};
            const Arrival first = {i / 2U, i % 2U == 0U ? 0.0 : piece.length, cp_geom_span(line),
                                   add_line(m, way, line, way->root), false};
            arrive(way, &first);
        }
    }
}

static void start(CpMeasure *m, Way *way, const CpMeasureHop *hop, const CpMeasureNode *via)
{
    const uint32_t bit = 1U << way->layer;
    for (uint32_t i = 0U; i < m->join.count; ++i) {
        const CpMeasureNode *node = &m->join.nodes[i];
        const bool pad = (bool)(node->ref.kind == CP_BOARD_KIND_PAD);
        if ((node->layers & bit) == 0U || (!pad && node->ref.kind != CP_BOARD_KIND_TRACK)
            || (node != via && (cp_measure_nodes_layers(m, via, node) & bit) == 0U)) {
            continue;
        }
        if (pad) {
            start_in_pad(m, way, hop, node);
            continue;
        }
        const CpMeasureStretch piece = cp_measure_stretch(m->index, node->ref);
        const double at = cp_measure_stretch_nearest(&piece, position_of(hop->at));
        const Arrival first = {i, at, apart(cp_measure_stretch_at(&piece, at), hop->at),
                               way->root, false};
        arrive(way, &first);
    }
}

/* A zone or a drawn shape of the net touches the via on this layer. */
static bool has_leak(CpMeasure *m, const CpMeasureNode *via, uint32_t bit)
{
    bool found = false;
    for (uint32_t i = 0U; !found && i < m->join.count; ++i) {
        const CpMeasureNode *node = &m->join.nodes[i];
        found = (bool)((node->ref.kind == CP_BOARD_KIND_ZONE || node->ref.kind == CP_BOARD_KIND_SHAPE)
                       && (node->layers & bit) != 0U
                       && (cp_measure_nodes_layers(m, via, node) & bit) != 0U);
    }
    return found;
}

bool cp_measure_hop_way(CpMeasure *m, CpMeasureHop *hop, const CpMeasureNode *via)
{
    hop->first_point = m->hops.point_count;
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        Way way = {.layer = i};
        const CpMeasureHopPoint own = {.from = hop->at, .to = hop->at, .before = CP_BOARD_NONE,
                                       .layer = i};
        if ((hop->layers & (1U << i)) == 0U) {
            continue;
        }
        way.root = add_part(m, &own, 0);
        m->hops.points[way.root].leaks = has_leak(m, via, 1U << i);
        start(m, &way, hop, via);
        for (Arrival *next = next_track(&way); next != NULL; next = next_track(&way)) {
            const Arrival from = *next;
            next->done = true;
            follow(m, &way, &from);
        }
        m->hops.full = (bool)(m->hops.full || way.full);
    }
    hop->end_point = m->hops.point_count;
    if (m->hops.full) {
        cp_measure_give_up(m, "The traces have too many branches beside their layer changes.");
    }
    return (bool)!m->hops.full;
}
