#include "measure_return.h"
#include <math.h>

/* What is too short along a trace to have an effect.
 *
 * Copper beside a trace or an opening of a plane changes the impedance only if it is longer than
 * about 1 mm along the trace, which is 1/30 of a wavelength at 5 GHz in the board. A trace has
 * many tracks, so the sections on both sides of a joint of two tracks are neighbours too.
 *
 * This is only valid for a few short parts. Many of them together, for example the openings of a
 * plane with a grid, are a load along the trace. So all short parts of a trace together are also not
 * longer than 1 mm, or they all count. */

enum {
    SHORT = 1000000,
    ROUNDED = 10,
    NEAR_COUNT = 96 /* Sections beside each other in one window, also with many short tracks. */
};

/* ---- The tracks with sections -------------------------------------------------------------- */

static bool is_ref(CpBoardRef one, CpBoardRef two)
{
    return (bool)(one.kind == two.kind && one.index == two.index);
}

/* The pad or via of the net of this section at a point. */
static CpBoardRef port_at(const CpMeasure *m, const CpMeasureStretch *piece, CpBoardPoint at)
{
    const CpBoardRef none = {CP_BOARD_KIND_NONE, 0U};
    const uint32_t wall = cp_measure_own_end(m, piece->net, piece->layer, at);
    return wall != CP_BOARD_NONE ? m->field.walls[wall].ref : none;
}

/* The sections of a track follow each other. */
static void find_runs(CpMeasure *m)
{
    CpMeasureField *field = &m->field;
    field->run_count = 0U;
    for (uint32_t i = 0U; i < field->count; ++i) {
        CpMeasureRun *last = field->run_count > 0U ? &field->runs[field->run_count - 1U] : NULL;
        if (last != NULL && last->piece.ref.index == field->sections[i].track) {
            last->count++;
            continue;
        }
        const CpBoardRef track = {CP_BOARD_KIND_TRACK, field->sections[i].track};
        CpMeasureRun *run = &field->runs[field->run_count];
        run->first = i;
        run->count = 1U;
        run->piece = cp_measure_stretch(m->index, track);
        run->box = m->index->tracks[track.index].box;
        run->ports[0] = port_at(m, &run->piece, run->piece.ends[0]);
        run->ports[1] = port_at(m, &run->piece, run->piece.ends[1]);
        field->run_count++;
    }
}

/* ---- Joints --------------------------------------------------------------------------------- */

/* Two sections are neighbours if the part between them is not longer than 1 mm: it can be in a
 * pad or via, or without the other trace of a pair. */
static bool is_near(const CpMeasureSection *one, const CpMeasureSection *two)
{
    return (bool)(cp_measure_span(one->own, two->own)
                  <= (one->length + two->length) / 2.0 + (double)SHORT);
}

/* The first side has a joint to the second one. */
static bool has_joint(const CpMeasureField *field, const uint32_t sides[2])
{
    bool found = false;
    uint32_t at = field->joint_of[sides[0]];
    for (uint32_t i = 0U; !found && at != CP_BOARD_NONE && i < field->joint_count; ++i) {
        found = (bool)(field->joints[at].to == sides[1]);
        at = field->joints[at].next;
    }
    return found;
}

/* Join two sides, in both directions. Return false if there are too many joints. */
static bool join_sides(CpMeasureField *field, uint32_t one, uint32_t two)
{
    const uint32_t sides[2] = {one, two};
    if (!is_near(&field->sections[one / 2U], &field->sections[two / 2U])
        || has_joint(field, sides)) {
        return true;
    }
    if (field->joint_count + 2U > (uint32_t)CP_MEASURE_JOINTS) {
        return false;
    }
    const CpMeasureJoint there = {two, field->joint_of[one]};
    const CpMeasureJoint back = {one, field->joint_of[two]};
    field->joints[field->joint_count] = there;
    field->joints[field->joint_count + 1U] = back;
    field->joint_of[one] = field->joint_count;
    field->joint_of[two] = field->joint_count + 1U;
    field->joint_count += 2U;
    return true;
}

/* The section at one end of a track. */
static uint32_t end_of(const CpMeasureRun *run, uint32_t end)
{
    return end == 0U ? run->first : run->first + run->count - 1U;
}

/* The end of the other track that this end meets: 0 or 1, or 2 without one. They touch, or they
 * are in the same pad or via. */
static uint32_t meets_end(const CpMeasureRun *run, uint32_t end, const CpMeasureRun *other)
{
    const double touch = ((double)run->piece.width + (double)other->piece.width) / 2.0;
    const CpBoardPoint at = run->piece.ends[end];
    const double away[2] = {cp_measure_span(at, other->piece.ends[0]),
                            cp_measure_span(at, other->piece.ends[1])};
    const uint32_t near = away[1] < away[0] ? 1U : 0U;
    uint32_t found = away[near] <= touch ? near : 2U;
    for (uint32_t i = 0U; found == 2U && i < 2U; ++i) {
        found = run->ports[end].kind != CP_BOARD_KIND_NONE
                && is_ref(run->ports[end], other->ports[i]) ? i : 2U;
    }
    return found;
}

/* The end is on the middle part of the other track: the section there, or CP_BOARD_NONE. */
static uint32_t meets_middle(const CpMeasureField *field, const CpMeasureRun *run, uint32_t end,
                             const CpMeasureRun *other)
{
    const CpBoardPoint at = run->piece.ends[end];
    const CpMeasurePosition point = {(double)at.x, (double)at.y};
    const CpMeasurePosition near = cp_measure_stretch_at(
        &other->piece, cp_measure_stretch_nearest(&other->piece, point));
    uint32_t best = CP_BOARD_NONE;
    double least = HUGE_VAL;
    if (cp_measure_position_distance(point, near)
        > ((double)run->piece.width + (double)other->piece.width) / 2.0) {
        return CP_BOARD_NONE;
    }
    for (uint32_t i = other->first; i < other->first + other->count; ++i) {
        const double distance = cp_measure_span(field->sections[i].own, at);
        best = distance < least ? i : best;
        least = fmin(least, distance);
    }
    return best;
}

/* The end is in the box around the other track, or in the same pad or via as one of its ends. */
static bool can_meet(const CpMeasureRun *run, uint32_t end, const CpMeasureRun *other)
{
    const CpBoardBox box = cp_measure_larger_box(other->box, (int64_t)run->piece.width / 2);
    return (bool)(cp_measure_box_has(box, run->piece.ends[end])
                  || (run->ports[end].kind != CP_BOARD_KIND_NONE
                      && (is_ref(run->ports[end], other->ports[0])
                          || is_ref(run->ports[end], other->ports[1]))));
}

/* Join the sections at one end of a track with those of another track. If two starts or two ends
 * meet, the sides change. At the middle of the other track, both sides go on there on the side of
 * the first track. */
static bool join_end(CpMeasureField *field, uint32_t one, uint32_t end, uint32_t two)
{
    const CpMeasureRun *run = &field->runs[one];
    const CpMeasureRun *other = &field->runs[two];
    const uint32_t from = 2U * end_of(run, end);
    if (!can_meet(run, end, other)) {
        return true;
    }
    const uint32_t met = meets_end(run, end, other);
    if (met < 2U) {
        const uint32_t to = 2U * end_of(other, met);
        const uint32_t turned = met == end ? 1U : 0U;
        return (bool)(join_sides(field, from, to + turned)
                      && join_sides(field, from + 1U, to + 1U - turned));
    }
    const uint32_t middle = meets_middle(field, run, end, other);
    if (middle == CP_BOARD_NONE) {
        return true;
    }
    const CpMeasureSection *own = &field->sections[from / 2U];
    const CpMeasureSection *there = &field->sections[middle];
    const double side = ((double)own->own.x - (double)there->own.x) * there->x
        + ((double)own->own.y - (double)there->own.y) * there->y;
    const uint32_t to = 2U * middle + (side >= 0.0 ? 1U : 0U);
    return (bool)(join_sides(field, from, to) && join_sides(field, from + 1U, to));
}

/* The two tracks are on one layer and their sections belong to one trace. */
static bool is_same_trace(const CpMeasureField *field, uint32_t one, uint32_t two)
{
    const CpMeasureSection *first = &field->sections[field->runs[one].first];
    const CpMeasureSection *second = &field->sections[field->runs[two].first];
    return (bool)(one != two && first->layer == second->layer && first->trace == second->trace);
}

bool cp_measure_join_sections(CpMeasure *m)
{
    CpMeasureField *field = &m->field;
    bool fits = true;
    find_runs(m);
    field->joint_count = 0U;
    for (uint32_t i = 0U; i < 2U * field->count; ++i) {
        field->joint_of[i] = CP_BOARD_NONE;
    }
    for (uint32_t i = 0U; fits && i < field->run_count; ++i) {
        for (uint32_t k = 0U; fits && k < field->run_count; ++k) {
            fits = (bool)(!is_same_trace(field, i, k)
                          || (join_end(field, i, 0U, k) && join_end(field, i, 1U, k)));
        }
    }
    if (!fits) {
        cp_measure_incomplete(m, "The traces have too many joints for this check.");
    }
    return fits;
}

/* ---- The window ------------------------------------------------------------------------------ */

/* The sides near one side. The first ones are in the window, and the others are beside it. */
typedef struct {
    uint32_t inside;
    uint32_t count;
    uint32_t sides[NEAR_COUNT];
} Window;

static double value_of(const CpMeasureField *field, uint32_t side)
{
    return field->saved[side % 2U][side / 2U];
}

static void add_side(Window *window, uint32_t side)
{
    for (uint32_t i = 0U; i < window->count; ++i) {
        if (window->sides[i] == side) {
            return;
        }
    }
    if (window->count < (uint32_t)NEAR_COUNT) {
        window->sides[window->count] = side;
        window->count++;
    }
}

/* Add the neighbours of a side: on the same track, and over the joints. */
static void add_neighbours(const CpMeasureField *field, Window *window, uint32_t side)
{
    const uint32_t number = side / 2U;
    const CpMeasureSection *list = field->sections;
    if (number > 0U && list[number - 1U].track == list[number].track
        && is_near(&list[number - 1U], &list[number])) {
        add_side(window, side - 2U);
    }
    if (number + 1U < field->count && list[number + 1U].track == list[number].track
        && is_near(&list[number + 1U], &list[number])) {
        add_side(window, side + 2U);
    }
    uint32_t at = field->joint_of[side];
    for (uint32_t i = 0U; at != CP_BOARD_NONE && i < field->joint_count; ++i) {
        add_side(window, field->joints[at].to);
        at = field->joints[at].next;
    }
}

/* The side has a smaller value. Between two equal values, the place decides, so that the order of
 * the tracks has no effect. */
static bool is_less(const CpMeasureField *field, uint32_t one, uint32_t two)
{
    const double first = value_of(field, one);
    const double second = value_of(field, two);
    const CpMeasureSection *own = &field->sections[one / 2U];
    const CpMeasureSection *other = &field->sections[two / 2U];
    if (first < second || first > second) {
        return (bool)(first < second);
    }
    if (own->own.x != other->own.x) {
        return (bool)(own->own.x < other->own.x);
    }
    if (own->own.y != other->own.y) {
        return (bool)(own->own.y < other->own.y);
    }
    return (bool)(own->length > other->length
                  || (!(own->length < other->length) && one % 2U < two % 2U));
}

/* Move the neighbour with the smallest value into the window. Return its value. */
static double take_least(const CpMeasureField *field, Window *window)
{
    uint32_t least = window->inside;
    for (uint32_t i = window->inside + 1U; i < window->count; ++i) {
        least = is_less(field, window->sides[i], window->sides[least]) ? i : least;
    }
    const uint32_t side = window->sides[least];
    window->sides[least] = window->sides[window->inside];
    window->sides[window->inside] = side;
    window->inside++;
    return value_of(field, side);
}

/* The length that the last side adds. The other side of its section has the same length. */
static double added_length(const CpMeasureField *field, const Window *window)
{
    const uint32_t last = window->sides[window->inside - 1U];
    double length = field->sections[last / 2U].length;
    for (uint32_t i = 0U; i + 1U < window->inside; ++i) {
        length = window->sides[i] == (last ^ 1U) ? 0.0 : length;
    }
    return length;
}

/* The smallest number that is not below the values of more than 1 mm of the trace around this
 * side. A complete trace that is shorter keeps its values. The side keeps its value too if the window
 * has too many sections, so that their order has no effect. */
static double window_value(const CpMeasureField *field, uint32_t side)
{
    Window window = {1U, 1U, {side}};
    double value = value_of(field, side);
    double length = field->sections[side / 2U].length;
    add_neighbours(field, &window, side);
    while (length <= (double)(SHORT + ROUNDED) && window.inside < window.count
           && window.count < (uint32_t)NEAR_COUNT) {
        value = fmax(value, take_least(field, &window));
        length += added_length(field, &window);
        add_neighbours(field, &window, window.sides[window.inside - 1U]);
    }
    return window.count < (uint32_t)NEAR_COUNT ? value : value_of(field, side);
}

/* The length of the sections of a trace that lost their value on one of their sides. */
static double dropped_length(const CpMeasureField *field, double *const lists[2], uint32_t trace)
{
    double length = 0.0;
    for (uint32_t i = 0U; i < field->count; ++i) {
        const bool dropped = (bool)(lists[0][i] > field->saved[0][i]
                                    || lists[1][i] > field->saved[1][i]);
        length += dropped && field->sections[i].trace == trace ? field->sections[i].length : 0.0;
    }
    return length;
}

/* Too many short parts of one trace all keep their values. */
static void restore_many(CpMeasureField *field, double *const lists[2])
{
    uint32_t traces = 0U;
    for (uint32_t i = 0U; i < field->count; ++i) {
        traces = field->sections[i].trace >= traces ? field->sections[i].trace + 1U : traces;
    }
    for (uint32_t trace = 0U; trace < traces; ++trace) {
        const bool many = (bool)(dropped_length(field, lists, trace) > (double)(SHORT + ROUNDED));
        for (uint32_t i = 0U; many && i < field->count; ++i) {
            const bool own = (bool)(field->sections[i].trace == trace);
            lists[0][i] = own ? field->saved[0][i] : lists[0][i];
            lists[1][i] = own ? field->saved[1][i] : lists[1][i];
        }
    }
}

void cp_measure_drop_short(CpMeasureField *field, double *const lists[2], double most)
{
    for (uint32_t i = 0U; i < 2U * field->count; ++i) {
        field->saved[i % 2U][i / 2U] = lists[i % 2U][i / 2U];
    }
    for (uint32_t i = 0U; i < 2U * field->count; ++i) {
        if (value_of(field, i) < most) {
            lists[i % 2U][i / 2U] = window_value(field, i);
        }
    }
    restore_many(field, lists);
}
