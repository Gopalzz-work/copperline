#include "measure_return.h"
#include <math.h>

/* The points of a trace beside a layer change, for its reference plane.
 *
 * The first point is the via itself. The next ones are at fixed distances along the copper of the
 * trace, up to 4 mm. The way goes on at each joint, through a pad and into each branch, so a division
 * of a track has no effect. Each point knows the one before it. */

enum {
    TRACKS = 64, /* Of one way. */
    RANKS = 6    /* The via itself, and this number of points minus 1. */
};

/* The distance of each point from the middle of the via, in nanometres. */
static const double rank_distance[RANKS] = {0.0, 250000.0, 500000.0, 1000000.0, 2000000.0,
                                            4000000.0};

/* The way comes to a track at this position on it. */
typedef struct {
    uint32_t node; /* In CpMeasureJoin. */
    double at;
    double distance;
    uint32_t before; /* The last point. */
    bool done;
} Arrival;

typedef struct {
    uint32_t layer;
    uint32_t root; /* The point of the via. */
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

/* Add a point, and return its number. The last one counts for each of them that does not fit. */
static uint32_t add_point(CpMeasure *m, const CpMeasureHopPoint *point)
{
    CpMeasureHops *hops = &m->hops;
    const uint32_t place = hops->point_count;
    if (place >= (uint32_t)CP_MEASURE_HOP_POINTS) {
        hops->full = true;
        return (uint32_t)CP_MEASURE_HOP_POINTS - 1U;
    }
    hops->points[place] = *point;
    for (uint32_t i = 0U; i < (uint32_t)CP_MEASURE_NEAR; ++i) {
        hops->points[place].spots[i].net = CP_BOARD_NONE;
    }
    hops->point_count++;
    return place;
}

/* The way comes to a track. If it was there before, the shorter line counts. */
static void arrive(Way *way, const Arrival *next)
{
    uint32_t place = 0U;
    if (next->distance > rank_distance[RANKS - 1]) {
        return;
    }
    while (place < way->count && way->list[place].node != next->node) {
        place++;
    }
    if (place < way->count) {
        Arrival *old = &way->list[place];
        if (!old->done && next->distance < old->distance) {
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

/* Add the points of one direction of the track. Return the last one. */
static uint32_t add_points(CpMeasure *m, const Way *way, const Arrival *from,
                           const CpMeasureStretch *piece, bool forward)
{
    const double length = forward ? piece->length - from->at : from->at;
    uint32_t last = from->before;
    for (uint32_t i = 1U; i < (uint32_t)RANKS; ++i) {
        const double more = rank_distance[i] - from->distance;
        if (more <= 0.0 || more > length) {
            continue;
        }
        const double at = from->at + (forward ? more : -more);
        const CpMeasureHopPoint point = {
            .at = cp_measure_position_point(cp_measure_stretch_at(piece, at)), .before = last,
            .layer = way->layer, .rank = i, .last = (bool)(i + 1U == (uint32_t)RANKS)};
        last = add_point(m, &point);
    }
    return last;
}

/* The last point of the way before this distance. */
static uint32_t point_before(const CpMeasure *m, uint32_t last, double distance)
{
    uint32_t point = last;
    while (m->hops.points[point].before != CP_BOARD_NONE
           && rank_distance[m->hops.points[point].rank] > distance) {
        point = m->hops.points[point].before;
    }
    return point;
}

/* ---- To the next track ------------------------------------------------------------------- */

/* Where one track touches another one. */
typedef struct {
    bool found;
    double own;
    double other;
    double more; /* The way in a pad between them. */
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

/* Both tracks end in this pad. */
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
            joint->more = cp_measure_span(one, two);
        }
    }
}

static Joint joint_of(const CpMeasure *m, const Way *way, const CpMeasureStretch *piece,
                      const CpMeasureStretch *other)
{
    Joint joint = {false, 0.0, 0.0, 0.0};
    Joint back = {false, 0.0, 0.0, 0.0};
    meet_end(piece, other, 0U, &joint);
    meet_end(piece, other, 1U, &joint);
    meet_end(other, piece, 0U, &back);
    meet_end(other, piece, 1U, &back);
    if (!joint.found && back.found) {
        const Joint turned = {true, back.other, back.own, 0.0};
        return turned;
    }
    for (uint32_t i = 0U; !joint.found && i < m->join.count; ++i) {
        const CpMeasureNode *pad = &m->join.nodes[i];
        if (pad->ref.kind == CP_BOARD_KIND_PAD && (pad->layers & (1U << way->layer)) != 0U) {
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
    const uint32_t last[2] = {add_points(m, way, from, &piece, false),
                              add_points(m, way, from, &piece, true)};
    /* The largest pad that a way goes through is not larger than the way. */
    const CpBoardBox box = cp_measure_larger_box(own->box, (int64_t)rank_distance[RANKS - 1]);
    for (uint32_t i = 0U; i < m->join.count; ++i) {
        const CpMeasureNode *node = &m->join.nodes[i];
        if (i == from->node || !is_track(node, way->layer)
            || !cp_measure_boxes_touch(box, node->box)) {
            continue;
        }
        const CpMeasureStretch other = cp_measure_stretch(m->index, node->ref);
        const Joint joint = joint_of(m, way, &piece, &other);
        if (joint.found) {
            const double distance = from->distance + fabs(joint.own - from->at) + joint.more;
            const Arrival next = {i, joint.other, distance,
                                  point_before(m, last[joint.own >= from->at ? 1 : 0], distance),
                                  false};
            arrive(way, &next);
        }
    }
}

/* ---- The start ------------------------------------------------------------------------------ */

/* The pad is in the copper of the via, and the track ends in this pad. */
static void start_in_pad(const CpMeasure *m, Way *way, const CpMeasureHop *hop,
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
            const Arrival first = {i / 2U, i % 2U == 0U ? 0.0 : piece.length,
                                   cp_measure_span(hop->at, end), way->root, false};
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

bool cp_measure_hop_way(CpMeasure *m, CpMeasureHop *hop, const CpMeasureNode *via)
{
    hop->first_point = m->hops.point_count;
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        Way way = {.layer = i};
        const CpMeasureHopPoint own = {.at = hop->at, .before = CP_BOARD_NONE, .layer = i};
        if ((hop->layers & (1U << i)) == 0U) {
            continue;
        }
        way.root = add_point(m, &own);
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
        cp_measure_incomplete(m, "The traces have too many branches beside their layer changes.");
    }
    return (bool)!m->hops.full;
}
