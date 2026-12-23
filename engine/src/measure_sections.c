#include "measure_return.h"
#include <math.h>
#include "geom_math.h"

/* The places of the cross-sections along the traces.
 *
 * There is a section each 0.5 mm, and one at least for each track. A part of the trace in its
 * own pad or via has none. For a pair, a section is only where a track of the other net is
 * parallel beside it on the same layer. */

enum {
    STEP = 500000,
    SAME = 1000,
    PASSES = 64
};

/* The sine of the largest angle between two tracks that are parallel. A track with an arc is a
 * line of short parts, and each of them is at most 3.7 degrees from the direction of the arc for
 * a radius of 0.5 mm. */
static const double parallel_tracks = 0.02;
static const double parallel_arcs = 0.13;

static const CpGeomShape *shape_of(const CpMeasure *m, const CpMeasureWall *wall)
{
    return &m->others.shapes[wall->shape];
}

/* ---- The own pads and vias ---------------------------------------------------------------- */

static bool is_end(const CpMeasureWall *wall)
{
    return (bool)(wall->ref.kind == CP_BOARD_KIND_PAD || wall->ref.kind == CP_BOARD_KIND_VIA);
}

/* The point is in a pad or via of the net of this track. */
static bool in_end(const CpMeasure *m, const CpMeasureWall *track, CpBoardPoint at)
{
    bool found = false;
    for (uint32_t i = 0U; !found && i < m->field.own_count; ++i) {
        const CpMeasureWall *wall = &m->field.walls[i];
        int64_t depth = -1;
        found = (bool)(is_end(wall) && wall->net == track->net && wall->layer == track->layer
                       && cp_measure_box_has(wall->box, at)
                       && cp_geom_depth(shape_of(m, wall), at, &depth) == CP_GEOM_OK
                       && depth >= 0);
    }
    return found;
}

/* ---- Straight ways to a pad or via -------------------------------------------------------- */

/* One end of a straight track, with the direction away from the track. */
typedef struct {
    CpBoardPoint at;
    double x;
    double y;
} End;

static End end_of(const CpMeasure *m, const CpMeasureWall *track, bool last)
{
    const CpGeomShape *shape = shape_of(m, track);
    const CpBoardPoint from = shape->points[last ? 0U : 1U];
    const CpBoardPoint to = shape->points[last ? 1U : 0U];
    const double length = fmax(cp_measure_span(from, to), 1.0);
    const End end = {to, ((double)to.x - (double)from.x) / length,
                     ((double)to.y - (double)from.y) / length};
    return end;
}

/* The other track goes on from this end without a bend, and its other end has the bit. */
static bool goes_on(const CpMeasure *m, const End *end, const CpMeasureWall *other)
{
    bool straight = false;
    for (unsigned bit = 1U; !straight && bit <= 2U; bit *= 2U) {
        const End start = end_of(m, other, (bool)(bit == 1U));
        straight = (bool)((other->straight & bit) != 0U
                          && cp_measure_span(start.at, end->at) <= (double)SAME
                          && start.x * end->x + start.y * end->y < 0.0
                          && fabs(start.x * end->y - start.y * end->x) <= parallel_tracks);
    }
    return straight;
}

static bool is_straight(const CpMeasure *m, uint32_t wall)
{
    return (bool)(m->field.walls[wall].ref.kind == CP_BOARD_KIND_TRACK
                  && !m->index->tracks[m->field.walls[wall].ref.index].arc);
}

/* Find new ends of one track that go straight to a pad or via. */
static bool find_straight(CpMeasure *m, uint32_t track)
{
    CpMeasureWall *wall = &m->field.walls[track];
    const unsigned before = wall->straight;
    for (unsigned bit = 1U; bit <= 2U; bit *= 2U) {
        const End end = end_of(m, wall, (bool)(bit == 2U));
        bool found = (bool)((wall->straight & bit) != 0U || in_end(m, wall, end.at));
        for (uint32_t i = 0U; !found && i < m->field.own_count; ++i) {
            const CpMeasureWall *other = &m->field.walls[i];
            found = (bool)(i != track && other->net == wall->net && other->layer == wall->layer
                           && other->straight != 0U && goes_on(m, &end, other));
        }
        wall->straight |= found ? bit : 0U;
    }
    return (bool)(wall->straight != before);
}

static void find_all_straight(CpMeasure *m)
{
    bool changed = true;
    for (uint32_t i = 0U; changed && i < (uint32_t)PASSES; ++i) {
        changed = false;
        for (uint32_t k = 0U; k < m->field.own_count; ++k) {
            changed = (bool)((is_straight(m, k) && find_straight(m, k)) || changed);
        }
    }
}

/* ---- The other trace of a pair ------------------------------------------------------------ */

/* The nearest parallel track. side is 1 or -1 for the direction from the first trace. */
typedef struct {
    uint32_t wall;
    double distance;
    double side;
    bool same_way; /* Its start is at the start of the first trace. */
} Partner;

/* A straight part of the other track. If another part of an arc is before it, a small space is
 * between the outer sides of the two parts, and the round corner fills it. */
typedef struct {
    uint32_t wall;
    CpGeomSide side;
    double radius;
    bool corner;
} Rival;

/* The direction of a side of a track, compared with a section. */
typedef struct {
    double along;  /* The cosine and */
    double across; /* the sine of the angle between them. */
} Turn;

static Turn turn_of(const CpMeasureSection *section, CpGeomSide side)
{
    const double length = fmax(cp_measure_span(side.from, side.to), 1.0);
    const double x = ((double)side.to.x - (double)side.from.x) / length;
    const double y = ((double)side.to.y - (double)side.from.y) / length;
    /* The trace has the direction (y, -x) of its section. */
    const Turn turn = {x * section->y - y * section->x, x * section->x + y * section->y};
    return turn;
}

/* Both tracks go without a bend to two pads or vias on the same side of the section. */
static bool has_pitch(const CpMeasure *m, const CpMeasureWall *track, const Partner *partner)
{
    const unsigned ends = m->field.walls[partner->wall].straight;
    const unsigned turned = partner->same_way ? ends : ((ends & 1U) << 1U) | (ends >> 1U);
    return (bool)((track->straight & turned) != 0U);
}

/* The parallel part is on one side of the section or on the other. */
static void try_sides(const CpMeasureSection *section, const Rival *rival, bool same_way,
                      Partner *best)
{
    for (int i = 0; i < 2; ++i) {
        const double sign = i == 0 ? 1.0 : -1.0;
        const CpMeasureRay ray = {.from = section->at, .x = sign * section->x,
                                  .y = sign * section->y};
        const double corner = rival->corner
            ? cp_measure_ray_circle(&ray, rival->side.from, rival->radius) : HUGE_VAL;
        const double distance = fmin(
            corner, cp_measure_ray_strip(&ray, rival->side, rival->radius));
        if (distance < best->distance) {
            const Partner next = {rival->wall, distance, sign, same_way};
            *best = next;
        }
    }
}

/* Compare one track of the other net with the section. */
static void try_partner(const CpMeasure *m, const CpMeasureSection *section, uint32_t wall,
                        Partner *best)
{
    const CpMeasureWall *other = &m->field.walls[wall];
    const CpGeomShape *shape = shape_of(m, other);
    const bool arcs = (bool)(m->index->tracks[other->ref.index].arc
                             || m->index->tracks[section->track].arc);
    for (uint32_t i = 1U; i < shape->count; ++i) {
        const Rival rival = {wall, {shape->points[i - 1U], shape->points[i]},
                             (double)shape->radius, (bool)(i > 1U)};
        const Turn turn = turn_of(section, rival.side);
        if (fabs(turn.across) <= (arcs ? parallel_arcs : parallel_tracks)) {
            try_sides(section, &rival, (bool)(turn.along >= 0.0), best);
        }
    }
}

/* Move the section to the middle of the pair. Return false if no trace is beside it. */
static bool add_partner(const CpMeasure *m, const CpMeasureWall *track, uint32_t other,
                        CpMeasureSection *section)
{
    Partner best = {CP_BOARD_NONE, HUGE_VAL, 1.0, false};
    for (uint32_t i = 0U; i < m->field.own_count; ++i) {
        const CpMeasureWall *wall = &m->field.walls[i];
        if (wall->net == other && wall->layer == section->layer
            && wall->ref.kind == CP_BOARD_KIND_TRACK) {
            try_partner(m, section, i, &best);
        }
    }
    const double half = (double)section->wide / 2.0;
    if (best.wall == CP_BOARD_NONE || best.distance <= half
        || best.distance - half > (double)INT32_MAX) {
        return false;
    }
    const CpMeasureWall *wall = &m->field.walls[best.wall];
    const int32_t width = m->index->tracks[wall->ref.index].width;
    const double gap = best.distance - half;
    const double shift = best.side * (half + gap / 2.0);
    section->gap = (int32_t)cp_geom_round(gap);
    section->narrow = width < section->narrow ? width : section->narrow;
    section->wide = width > section->wide ? width : section->wide;
    section->half = gap / 2.0 + (double)section->wide;
    section->at.x += (int32_t)cp_geom_round(shift * section->x);
    section->at.y += (int32_t)cp_geom_round(shift * section->y);
    section->pitch = has_pitch(m, track, &best);
    return true;
}

/* ---- Along the tracks --------------------------------------------------------------------- */

/* other is the second net of a pair, or CP_BOARD_NONE. */
static bool add_section(CpMeasure *m, const CpMeasureWall *track, uint32_t other,
                        CpMeasureSection *section)
{
    if (in_end(m, track, section->at)
        || (other != CP_BOARD_NONE && !add_partner(m, track, other, section))) {
        return true;
    }
    if (m->field.count >= (uint32_t)CP_MEASURE_SECTIONS) {
        cp_measure_incomplete(m, "The traces are too long for this check.");
        return false;
    }
    m->field.sections[m->field.count] = *section;
    m->field.count++;
    return true;
}

/* The point at this distance from the start of a line, and the direction across it. */
static void set_place(const CpGeomShape *line, double distance, CpMeasureSection *section)
{
    double left = distance;
    for (uint32_t i = 1U; i < line->count; ++i) {
        const CpGeomSide side = {line->points[i - 1U], line->points[i]};
        const double length = cp_measure_span(side.from, side.to);
        if (length > 0.0 && (left <= length || i + 1U == line->count)) {
            section->at = cp_geom_at(side, fmin(left / length, 1.0));
            section->x = -((double)side.to.y - (double)side.from.y) / length;
            section->y = ((double)side.to.x - (double)side.from.x) / length;
            return;
        }
        left -= length;
    }
}

static double line_length(const CpGeomShape *line)
{
    double length = 0.0;
    for (uint32_t i = 1U; i < line->count; ++i) {
        length += cp_measure_span(line->points[i - 1U], line->points[i]);
    }
    return length;
}

static bool add_track(CpMeasure *m, uint32_t wall, const CpMeasureSection *start, uint32_t other)
{
    const CpMeasureWall *track = &m->field.walls[wall];
    const CpGeomShape *line = shape_of(m, track);
    const CpBoardSegment *record = &m->index->tracks[track->ref.index];
    const double length = line_length(line);
    const uint32_t count = (uint32_t)ceil(length / (double)STEP);
    for (uint32_t i = 0U; i < count; ++i) {
        CpMeasureSection section = *start;
        section.track = track->ref.index;
        section.layer = track->layer;
        section.length = length / (double)count;
        section.half = (double)record->width / 2.0;
        section.narrow = record->width;
        section.wide = record->width;
        section.bare = record->mask_open;
        set_place(line, ((double)i + 0.5) * section.length, &section);
        if (!add_section(m, track, other, &section)) {
            return false;
        }
    }
    return true;
}

/* Parallel parts between two pads and the first bend have the pitch of the pads. They do not
 * count if there are others. */
static void drop_pitch(CpMeasureField *field)
{
    uint32_t count = 0U;
    for (uint32_t i = 0U; i < field->count; ++i) {
        count += field->sections[i].pitch ? 0U : 1U;
    }
    if (count == 0U) {
        return;
    }
    count = 0U;
    for (uint32_t i = 0U; i < field->count; ++i) {
        if (!field->sections[i].pitch) {
            field->sections[count] = field->sections[i];
            count++;
        }
    }
    field->count = count;
}

/* Add the sections of one trace, or of the pair that it has. */
static bool add_trace(CpMeasure *m, const CpMeasureSection *start, const CpMeasureTrace *trace,
                      bool pair)
{
    const uint32_t other = pair ? trace->pair[1] : CP_BOARD_NONE;
    bool fits = true;
    for (uint32_t i = 0U; fits && i < m->field.own_count; ++i) {
        const CpMeasureWall *wall = &m->field.walls[i];
        if (wall->ref.kind == CP_BOARD_KIND_TRACK && wall->net == trace->net) {
            fits = add_track(m, i, start, other);
        }
    }
    return fits;
}

bool cp_measure_sections(CpMeasure *m, const CpMeasureTraces *traces, bool pair)
{
    bool fits = true;
    m->field.count = 0U;
    if (pair) {
        find_all_straight(m);
    }
    for (uint32_t i = 0U; fits && i < traces->count; ++i) {
        const CpMeasureTrace *trace = &traces->list[i];
        const CpMeasureSection start = {
            .trace = i, .lower = CP_BOARD_NONE, .close = CP_BOARD_NONE, .far = CP_BOARD_NONE,
            .beside = HUGE_VAL, .ground = HUGE_VAL};
        /* One of the two traces of a pair is sufficient. */
        if (!pair || trace->pair[0] == trace->net) {
            fits = add_trace(m, &start, trace, pair);
        }
    }
    drop_pitch(&m->field);
    return fits;
}
