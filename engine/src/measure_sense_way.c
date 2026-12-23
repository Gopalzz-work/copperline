#include <math.h>
#include "measure_sense_way.h"

/* The shortest way of a sense line along the nodes of measure_sense_copper.c. */

enum {
    ARC_STEPS = 32, /* The corners of an arc in the outline between the two lines. */
    /* A step across the copper counts two times, so that the way follows the middle lines. */
    STEP_TIMES = 2
};

/* ---- Where two nodes touch ---------------------------------------------------------------- */

/* The way leaves the first node and enters the second one. at is the same place along a track. */
typedef struct {
    CpMeasurePosition leave;
    CpMeasurePosition enter;
    double leave_at;
    double enter_at;
} Meeting;

static bool is_track(const CpMeasureSenseNode *node)
{
    return (bool)(node->ref.kind == CP_BOARD_KIND_TRACK);
}

static CpMeasurePosition position_of(CpBoardPoint point)
{
    const CpMeasurePosition position = {(double)point.x, (double)point.y};
    return position;
}

/* The middle of a via or pad. A zone has no middle that helps, so it keeps the place where the
 * way comes. */
static CpMeasurePosition middle_of(const CpMeasure *m, const CpMeasureSenseNode *node,
                                   CpMeasurePosition place)
{
    if (node->ref.kind == CP_BOARD_KIND_VIA) {
        return position_of(m->index->vias[node->ref.index].position);
    }
    return node->ref.kind == CP_BOARD_KIND_PAD
        ? position_of(m->index->pads[node->ref.index].position) : place;
}

/* Two tracks on one layer: see can_meet. */
static bool tracks_meet(const CpMeasureSenseNode *one, const CpMeasureSenseNode *two,
                        Meeting *meeting)
{
    CpBoardPoint points[2][CP_MEASURE_STRETCH_POINTS];
    CpGeomGap gap = {0, {0, 0}, {0, 0}};
    CpGeomShape first = cp_measure_stretch_shape(&one->stretch, points[0]);
    CpGeomShape second = cp_measure_stretch_shape(&two->stretch, points[1]);
    const int64_t reach = (int64_t)first.radius + second.radius;
    first.radius = 0;
    second.radius = 0;
    if (cp_geom_distance(&first, &second, &gap) != CP_GEOM_OK || gap.distance > reach) {
        return false;
    }
    meeting->leave = position_of(gap.from);
    meeting->enter = position_of(gap.to);
    meeting->leave_at = cp_measure_stretch_nearest(&one->stretch, meeting->leave);
    meeting->enter_at = cp_measure_stretch_nearest(&two->stretch, meeting->enter);
    return true;
}

/* A track and other copper. place gets the place on the track. */
static bool track_meets(CpMeasure *m, const CpMeasureSenseNode *track,
                        const CpMeasureSenseNode *other,
                        CpMeasurePosition *place)
{
    CpBoardPoint points[CP_MEASURE_STRETCH_POINTS];
    CpGeomShape shape = cp_measure_stretch_shape(&track->stretch, points);
    const int64_t radius = shape.radius;
    CpGeomGap best = {INT64_MAX, {0, 0}, {0, 0}};
    if ((other->layers & (1U << track->stretch.layer)) == 0U
        || !cp_measure_sense_shapes(m, other, track->stretch.layer, &m->others)) {
        return false;
    }
    shape.radius = 0;
    for (uint32_t i = 0U; i < m->others.shape_count; ++i) {
        CpGeomGap next = {0, {0, 0}, {0, 0}};
        if (cp_geom_distance(&shape, &m->others.shapes[i], &next) == CP_GEOM_OK
            && next.distance < best.distance) {
            best = next;
        }
    }
    *place = position_of(best.from);
    return (bool)(best.distance <= radius);
}

static bool others_meet(CpMeasure *m, const CpMeasureSenseNode *one, const CpMeasureSenseNode *two,
                        CpMeasurePosition *place)
{
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        if ((one->layers & two->layers & (1U << i)) != 0U
            && cp_measure_sense_shapes(m, one, (CpBoardLayer)i, &m->shapes)
            && cp_measure_sense_shapes(m, two, (CpBoardLayer)i, &m->others)
            && cp_measure_sense_touch(m, place)) {
            return true;
        }
    }
    return false;
}

static bool nodes_meet(CpMeasure *m, const CpMeasureSenseNode *one, const CpMeasureSenseNode *two,
                       Meeting *meeting)
{
    CpMeasurePosition place = {0.0, 0.0};
    if (is_track(one) && is_track(two)) {
        return tracks_meet(one, two, meeting);
    }
    if (is_track(one) ? !track_meets(m, one, two, &place)
                      : (is_track(two) ? !track_meets(m, two, one, &place)
                                       : !others_meet(m, one, two, &place))) {
        return false;
    }
    meeting->leave = middle_of(m, one, place);
    meeting->enter = middle_of(m, two, place);
    /* The way goes along a track to the place that is nearest to the middle of the other one. */
    if (is_track(one)) {
        meeting->leave_at = cp_measure_stretch_nearest(&one->stretch, meeting->enter);
        meeting->leave = cp_measure_stretch_at(&one->stretch, meeting->leave_at);
    }
    if (is_track(two)) {
        meeting->enter_at = cp_measure_stretch_nearest(&two->stretch, meeting->leave);
        meeting->enter = cp_measure_stretch_at(&two->stretch, meeting->enter_at);
    }
    return true;
}

/* ---- The search ---------------------------------------------------------------------------- */

static bool is_filled(const CpMeasureSenseNode *node)
{
    return (bool)(node->ref.kind == CP_BOARD_KIND_ZONE || node->ref.kind == CP_BOARD_KIND_SHAPE);
}

static bool touches(const CpMeasureSenseNode *node, uint32_t end, unsigned pads)
{
    return (bool)((node->touches[end] & pads) != 0U);
}

static bool touches_any(const CpMeasureSenseNode *node, unsigned pads)
{
    return (bool)(touches(node, 0U, pads) || touches(node, 1U, pads));
}

/* The end of the node at these pads: see CpMeasureSenseNode.away. */
static uint32_t end_at(const CpMeasureSenseNode *node, unsigned pads)
{
    if (!is_track(node)) {
        return pads == (unsigned)CP_MEASURE_SENSE_FROM ? 0U : 1U;
    }
    return touches(node, 0U, pads) ? 0U : 1U;
}

/* The way starts in each node that touches the first pads, but not in filled copper: a line has a
 * clear way only along traces. */
static void start_node(const CpMeasure *m, CpMeasureSenseNode *node)
{
    const uint32_t start = end_at(node, (unsigned)CP_MEASURE_SENSE_FROM);
    node->reached = (bool)(touches_any(node, (unsigned)CP_MEASURE_SENSE_FROM)
                           && !is_filled(node));
    node->done = false;
    node->looked = 0U;
    node->back = CP_BOARD_NONE;
    node->cost = (double)STEP_TIMES * node->away[start];
    node->part[0] = 0.0;
    node->part[1] = is_track(node) ? node->rim[start] : 0.0;
    node->enter = is_track(node) ? cp_measure_stretch_at(&node->stretch, node->part[1])
                                 : middle_of(m, node, position_of(node->box.min));
    node->leave = node->enter;
}

/* The nearest node that is not finished, or CP_BOARD_NONE. */
static uint32_t next_node(const CpMeasureSense *sense)
{
    uint32_t best = CP_BOARD_NONE;
    for (uint32_t i = 0U; i < sense->node_count; ++i) {
        const CpMeasureSenseNode *node = &sense->nodes[i];
        if (node->reached && !node->done
            && (best == CP_BOARD_NONE || node->cost < sense->nodes[best].cost)) {
            best = i;
        }
    }
    return best;
}

/* A quick test before the exact one. */
static bool can_meet(const CpMeasureSenseNode *one, const CpMeasureSenseNode *two)
{
    return (bool)((one->layers & two->layers) != 0U && one->box.min.x <= two->box.max.x
                  && two->box.min.x <= one->box.max.x && one->box.min.y <= two->box.max.y
                  && two->box.min.y <= one->box.max.y);
}

/* Go from the node to all others that touch it, without filled copper. */
static void go_on(CpMeasure *m, uint32_t from)
{
    CpMeasureSense *sense = &m->sense;
    const CpMeasureSenseNode *node = &sense->nodes[from];
    for (uint32_t i = 0U; i < sense->node_count; ++i) {
        CpMeasureSenseNode *next = &sense->nodes[i];
        Meeting meeting = {{0.0, 0.0}, {0.0, 0.0}, 0.0, 0.0};
        if (next->done || is_filled(next) || !can_meet(node, next)
            || !nodes_meet(m, node, next, &meeting)) {
            continue;
        }
        const double inside = is_track(node)
            ? fabs(meeting.leave_at - node->part[1])
            : cp_measure_position_distance(node->enter, meeting.leave);
        const double cost = node->cost + inside
            + (double)STEP_TIMES * cp_measure_position_distance(meeting.leave, meeting.enter);
        if (!next->reached || cost < next->cost) {
            next->reached = true;
            next->cost = cost;
            next->back = from;
            next->leave = meeting.leave;
            next->enter = meeting.enter;
            next->part[0] = meeting.leave_at;
            next->part[1] = meeting.enter_at;
        }
    }
}

static void start_search(CpMeasure *m)
{
    for (uint32_t i = 0U; i < m->sense.node_count; ++i) {
        start_node(m, &m->sense.nodes[i]);
    }
}

/* The end of the node where the way comes to the last pads. */
static uint32_t last_end(const CpMeasureSenseNode *node)
{
    const uint32_t end = end_at(node, (unsigned)CP_MEASURE_SENSE_TO);
    const bool both = (bool)(is_track(node) && end == 0U
                             && touches(node, 1U, (unsigned)CP_MEASURE_SENSE_TO));
    return both && fabs(node->rim[1] - node->part[1]) < fabs(node->rim[0] - node->part[1])
        ? 1U : end;
}

bool cp_measure_sense_find(CpMeasure *m, uint32_t *last)
{
    CpMeasureSense *sense = &m->sense;
    double best = 0.0;
    *last = CP_BOARD_NONE;
    start_search(m);
    for (uint32_t i = 0U; i < sense->node_count; ++i) {
        const uint32_t at = next_node(sense);
        if (at == CP_BOARD_NONE || (*last != CP_BOARD_NONE && sense->nodes[at].cost >= best)) {
            break;
        }
        CpMeasureSenseNode *node = &sense->nodes[at];
        node->done = true;
        if (touches_any(node, (unsigned)CP_MEASURE_SENSE_TO)) {
            const uint32_t end = last_end(node);
            const double rest = (double)STEP_TIMES * node->away[end]
                + (is_track(node) ? fabs(node->rim[end] - node->part[1]) : 0.0);
            const bool better = (bool)(*last == CP_BOARD_NONE || node->cost + rest < best);
            best = better ? node->cost + rest : best;
            *last = better ? at : *last;
        }
        go_on(m, at);
    }
    return (bool)(*last != CP_BOARD_NONE);
}

/* ---- All copper of a line ----------------------------------------------------------------- */

typedef struct {
    bool at_last; /* The copper touches the last pads. */
    bool ends;    /* It goes to a pad that has another purpose. */
} Copper;

/* The node belongs to the copper of the line. */
static void visit(CpMeasure *m, uint32_t at, Copper *copper)
{
    CpMeasureSenseNode *node = &m->sense.nodes[at];
    node->reached = true;
    node->done = true;
    copper->at_last = (bool)(copper->at_last
                             || touches_any(node, (unsigned)CP_MEASURE_SENSE_TO));
    if (node->ref.kind == CP_BOARD_KIND_PAD && !cp_measure_sense_allows(m, node->ref.index)) {
        m->sense.other = node->ref.index;
        copper->ends = true;
    }
}

/* The next node that touches this one and is new, or CP_BOARD_NONE. */
static uint32_t next_touching(CpMeasure *m, uint32_t from)
{
    CpMeasureSense *sense = &m->sense;
    CpMeasureSenseNode *node = &sense->nodes[from];
    while (node->looked < sense->node_count) {
        const CpMeasureSenseNode *next = &sense->nodes[node->looked];
        Meeting meeting = {{0.0, 0.0}, {0.0, 0.0}, 0.0, 0.0};
        node->looked++;
        if (!next->reached && can_meet(node, next) && nodes_meet(m, node, next, &meeting)) {
            return node->looked - 1U;
        }
    }
    return CP_BOARD_NONE;
}

/* A plane has thousands of objects, and a comparison with its outline is slow. So go on with each
 * new object at once: a plane then leads to another pad after a few comparisons. */
static void go_deep(CpMeasure *m, uint32_t root, Copper *copper)
{
    CpMeasureSense *sense = &m->sense;
    uint32_t at = root;
    sense->nodes[root].back = CP_BOARD_NONE;
    /* Each node is new one time and finished one time. */
    for (uint32_t i = 0U; !copper->ends && at != CP_BOARD_NONE && i <= 2U * sense->node_count;
         ++i) {
        const uint32_t next = next_touching(m, at);
        if (next != CP_BOARD_NONE) {
            visit(m, next, copper);
            sense->nodes[next].back = at;
        }
        at = next != CP_BOARD_NONE ? next : sense->nodes[at].back;
    }
}

bool cp_measure_sense_explore(CpMeasure *m)
{
    CpMeasureSense *sense = &m->sense;
    Copper copper = {sense->direct, false};
    start_search(m);
    /* First only the traces, so that the pad for the note is the nearest one. */
    for (uint32_t i = 0U; !copper.ends && i < sense->node_count; ++i) {
        const uint32_t at = next_node(sense);
        if (at == CP_BOARD_NONE) {
            break;
        }
        visit(m, at, &copper);
        go_on(m, at);
    }
    for (uint32_t i = 0U; !copper.ends && i < sense->node_count; ++i) {
        if (!sense->nodes[i].reached
            && touches_any(&sense->nodes[i], (unsigned)CP_MEASURE_SENSE_FROM)) {
            visit(m, i, &copper);
        }
    }
    for (uint32_t i = 0U; !copper.ends && i < sense->node_count; ++i) {
        if (sense->nodes[i].reached) {
            go_deep(m, i, &copper);
        }
    }
    return (bool)(copper.at_last || copper.ends);
}

/* ---- The way that was found ------------------------------------------------------------------ */

static void add_point(CpMeasureSense *sense, uint32_t line, CpMeasurePosition point)
{
    if (sense->point_count[line] >= (uint32_t)CP_MEASURE_SENSE_POINTS) {
        sense->full = true;
        return;
    }
    sense->points[line][sense->point_count[line]] = point;
    sense->point_count[line]++;
}

/* The way goes along the track from part[0] to part[1]. */
static void add_stretch(CpMeasure *m, const CpMeasureSenseNode *node, const double part[2],
                        uint32_t line)
{
    CpMeasureStretch piece = node->stretch;
    const double cut[2] = {fmin(part[0], part[1]), fmax(part[0], part[1])};
    const uint32_t steps = piece.arc ? (uint32_t)ARC_STEPS : 1U;
    for (uint32_t i = 0U; i <= steps; ++i) {
        const double at = part[0] + (part[1] - part[0]) * (double)i / (double)steps;
        add_point(&m->sense, line, cp_measure_stretch_at(&node->stretch, at));
    }
    if (cut[1] > cut[0]) {
        cp_measure_stretch_cut(&piece, cut);
        piece.line = line;
        cp_measure_beside_add(&m->beside, &piece);
    }
}

void cp_measure_sense_add(CpMeasure *m, uint32_t last, uint32_t line)
{
    CpMeasureSense *sense = &m->sense;
    const uint32_t end = last_end(&sense->nodes[last]);
    double leave = sense->nodes[last].rim[end];
    uint32_t at = last;
    double steps = sense->nodes[last].away[end];
    for (uint32_t i = 0U; at != CP_BOARD_NONE && i < sense->node_count; ++i) {
        const CpMeasureSenseNode *node = &sense->nodes[at];
        if (is_track(node)) {
            const double part[2] = {leave, node->part[1]};
            add_stretch(m, node, part, line);
        } else {
            add_point(sense, line, node->enter);
        }
        steps += node->back == CP_BOARD_NONE
            ? node->away[end_at(node, (unsigned)CP_MEASURE_SENSE_FROM)]
            : cp_measure_position_distance(node->leave, node->enter);
        leave = node->part[0];
        at = node->back;
    }
    sense->steps[line] += (double)STEP_TIMES * steps;
}
