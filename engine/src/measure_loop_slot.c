#include "measure_work.h"
#include <math.h>
#include "geom_math.h"
#include "geom_mesh.h"

/* What the openings of a mirror add to the upper bound of the inductance.
 *
 * The bound is the energy of one possible current in the plane. That current goes around each
 * opening, so the copper of an opening can also be missing in a larger area: the energy is then
 * larger, and it stays an upper bound. An opening near a way counts as the rectangle around it,
 * because a narrow gap that crosses the way at an angle looks small in each cross-section. The
 * triangles of the mesh give this rectangle, so its size does not depend on the places where
 * this file looks. A piece of the mirror has no current to another piece of it: the mirror is
 * then not possible.
 *
 * In a cross-section the formulas are exact for a line of current. A wide piece is a mean of
 * lines. For more than one opening, the current uses the copper between two of them, or it goes
 * around all of them together. */

enum {
    HOLES = 64,
    NARROW = 64,
    LINES = 3,
    ACROSS = 5,
    PLACES_MAX = 200
};

static const double NM = 1e-6;
static const double REACH = CP_LOOP_REACH_MM;
static const double FAR = 100.0; /* An opening that goes to the end of the reach ends here. */
/* The error of the model for openings: see docs/layout-measurements.md. */
static const double SLOT_MORE = 1.3;
static const double SLOT_STEP = 0.25;
static const double SLOT_END = 1.5;
static const double SLOT_TURN = 0.6;
static const double EDGE = 1e-4; /* A place nearer than this to an edge can be on the copper. */
static const double LINE_PART = 5.0; /* A longer line can have too many openings. */

/* The line below a piece of the way. A place has a distance along it, and one across it, which is
 * larger than 0 on the left side. */
typedef struct {
    const CpGeomMesh *mesh;
    const CpLoopPiece *piece;
    double along[2];
    double length;
    double height;
} Line;

/* A part of the line across the way. */
typedef struct {
    double low;
    double high;
} Range;

typedef struct {
    int32_t part;
    Range range;
} Hole;

/* The openings of one piece. outer is the area around all copper, if the way crosses it. at and
 * step are the places of the narrow openings, in their order. */
typedef struct {
    Hole holes[HOLES];
    uint32_t count;
    bool has_outer;
    Range outer;
    double at[NARROW];
    double step[NARROW];
    uint32_t narrow;
} Openings;

/* The openings of one cross-section, in their order. */
typedef struct {
    Range ranges[CP_LOOP_OPENINGS];
    uint32_t count;
} Section;

static CpBoardPoint point_at(const CpMeasure *m, const Line *line, double along, double across)
{
    return cp_measure_loop_point(
        &m->loop, line->piece->from[0] + along * line->along[0] - across * line->along[1],
        line->piece->from[1] + along * line->along[1] + across * line->along[0]);
}

/* The distances of a point along the line and across it. */
static void place_of(const CpMeasure *m, const Line *line, CpBoardPoint point, double place[2])
{
    const double x = ((double)point.x - (double)m->loop.origin.x) * NM - line->piece->from[0];
    const double y = ((double)point.y - (double)m->loop.origin.y) * NM - line->piece->from[1];
    place[0] = x * line->along[0] + y * line->along[1];
    place[1] = y * line->along[0] - x * line->along[1];
}

static bool is_through(const Range *range)
{
    return (bool)(range->low <= -FAR && range->high >= FAR);
}

static void join_range(Range *range, const Range *other)
{
    range->low = fmin(range->low, other->low);
    range->high = fmax(range->high, other->high);
}

/* ---- The rectangle around an opening ----------------------------------------------------- */

/* The part of the mirror that this file looks at. */
typedef struct {
    double first;
    double last;
    Range across;
} Window;

/* The side of a triangle between both ends of the window. Return false if it is not there. */
static bool side_range(const CpMeasure *m, const Line *line, const Window *window,
                       CpGeomSide side, Range *range)
{
    double from[2];
    double to[2];
    double first = 0.0;
    double last = 1.0;
    place_of(m, line, side.from, from);
    place_of(m, line, side.to, to);
    const double step = to[0] - from[0];
    if (fabs(step) > NM) {
        const double one = (window->first - from[0]) / step;
        const double two = (window->last - from[0]) / step;
        first = fmax(0.0, fmin(one, two));
        last = fmin(1.0, fmax(one, two));
    } else if (from[0] < window->first || from[0] > window->last) {
        return false;
    } else {
        /* The side goes straight across the way. */
    }
    const double start = from[1] + first * (to[1] - from[1]);
    const double end = from[1] + last * (to[1] - from[1]);
    range->low = fmin(start, end);
    range->high = fmax(start, end);
    return (bool)(first <= last);
}

/* Add a triangle to the list if it is not there. Return false if the list is full. */
static bool add_triangle(CpLoopFlood *flood, int32_t triangle)
{
    const uint32_t size = (uint32_t)CP_LOOP_SEEN;
    uint32_t slot = (uint32_t)triangle * 2654435761U % size;
    for (uint32_t i = 0U; i < size && flood->seen[slot] != 0; ++i) {
        if (flood->seen[slot] == triangle + 1) {
            return true;
        }
        slot = (slot + 1U) % size;
    }
    if (flood->count >= (uint32_t)CP_LOOP_TRIANGLES) {
        return false;
    }
    flood->seen[slot] = triangle + 1;
    flood->queue[flood->count] = triangle;
    flood->count++;
    return true;
}

/* Add the range of a triangle, and the triangles beside it that belong to the same opening. */
static bool spread_from(CpMeasure *m, const Line *line, const Window *window, int32_t triangle,
                        Range *range)
{
    const CpGeomTriangle *own = &line->mesh->triangles[triangle];
    bool good = true;
    for (int32_t i = 0; good && i < 3; ++i) {
        const CpGeomEdge edge = {triangle, i};
        Range side;
        if (!side_range(m, line, window, cp_geom_tri_side(line->mesh, edge), &side)) {
            continue;
        }
        join_range(range, &side);
        const int32_t next = own->next[i];
        if (next >= 0 && line->mesh->triangles[next].part == own->part
            && side.high >= window->across.low && side.low <= window->across.high) {
            good = add_triangle(&m->loop.flood, next);
        }
    }
    return good;
}

/* Find how far the opening with this triangle goes across the way. Return false if it has too many
 * triangles. */
static bool spread(CpMeasure *m, const Line *line, const Window *window, int32_t start,
                   Range *range)
{
    const Range none = {INFINITY, -INFINITY};
    bool good = true;
    m->loop.flood.count = 0U;
    cp_measure_zero(m->loop.flood.seen, sizeof m->loop.flood.seen);
    (void)add_triangle(&m->loop.flood, start);
    *range = none;
    for (uint32_t i = 0U; good && i < m->loop.flood.count; ++i) {
        good = spread_from(m, line, window, m->loop.flood.queue[i], range);
    }
    range->low = range->low <= -REACH ? -FAR : fmax(range->low, window->across.low);
    range->high = range->high >= REACH ? FAR : fmin(range->high, window->across.high);
    return good;
}

/* ---- The openings of a piece ------------------------------------------------------------- */

static const Hole *find_hole(const Openings *openings, int32_t part)
{
    const Hole *found = NULL;
    for (uint32_t i = 0U; found == NULL && i < openings->count; ++i) {
        found = openings->holes[i].part == part ? &openings->holes[i] : NULL;
    }
    return found;
}

static bool add_hole(Openings *openings, int32_t part, const Range *range)
{
    const Hole hole = {part, *range};
    if (openings->count >= (uint32_t)HOLES) {
        return false;
    }
    openings->holes[openings->count] = hole;
    openings->count++;
    return true;
}

/* All places of the mirror below the way are on one piece of copper. */
static bool same_copper(CpMeasureLoopMirror *mirror, CpBoardPoint at)
{
    int32_t part = 0;
    if (cp_geom_part_at(mirror->mesh, at, &part) != CP_GEOM_OK) {
        return false;
    }
    if (part > 0 && mirror->copper == 0) {
        mirror->copper = part;
    }
    return (bool)(part <= 0 || part == mirror->copper);
}

/* Add an opening that the way crosses. Return false if the way crosses all of the mirror. */
static bool add_crossing(CpMeasure *m, const Line *line, Openings *openings,
                         const CpGeomOpening *opening)
{
    const CpGeomSide side = {opening->from, opening->to};
    const int32_t triangle = cp_geom_tri_best(line->mesh, cp_geom_at(side, 0.5));
    const int32_t part = line->mesh->triangles[triangle].part;
    const Window window = {-REACH, line->length + REACH, {-REACH, REACH}};
    Range range;
    if (part > 0 || (part < 0 && find_hole(openings, part) != NULL)) {
        return true;
    }
    if (!spread(m, line, &window, triangle, &range) || is_through(&range)) {
        return false;
    }
    if (part < 0) {
        return add_hole(openings, part, &range);
    }
    if (openings->has_outer) {
        join_range(&range, &openings->outer);
    }
    openings->outer = range;
    openings->has_outer = true;
    return (bool)!is_through(&range);
}

/* The number of the regular places on the line. Each of them stands for the same length. */
static uint32_t place_count(const Line *line)
{
    return (uint32_t)fmin((double)PLACES_MAX, ceil(line->length / SLOT_STEP));
}

/* Add a place for an opening that is between two of the regular places. A place on the edge of an
 * opening does not find it. */
static bool add_narrow(const Line *line, Openings *openings, double from, double to)
{
    const double regular = line->length / (double)place_count(line);
    const double at = (from + to) / 2.0;
    const double step = to - from;
    uint32_t place = openings->narrow;
    if (floor((to - EDGE) / regular - 0.5) >= ceil((from + EDGE) / regular - 0.5)) {
        return true;
    }
    for (uint32_t i = 0U; i < openings->narrow; ++i) {
        if (fabs(openings->at[i] - at) < step / 2.0) {
            return true;
        }
    }
    if (place >= (uint32_t)NARROW) {
        return false;
    }
    while (place > 0U && openings->at[place - 1U] > at) {
        openings->at[place] = openings->at[place - 1U];
        openings->step[place] = openings->step[place - 1U];
        place--;
    }
    openings->at[place] = at;
    openings->step[place] = step;
    openings->narrow++;
    return true;
}

/* Find the openings below a part of the piece, or beside it at a distance across it. */
static bool read_line(CpMeasure *m, const Line *line, const double ends[2], double across,
                      CpMeasureLoopMirror *mirror, Openings *openings)
{
    CpGeomOpening list[CP_LOOP_OPENINGS] = {{.part = 0}};
    CpGeomCover cover = {.openings = list, .capacity = (uint32_t)CP_LOOP_OPENINGS};
    const CpBoardPoint points[2] = {point_at(m, line, ends[0], across),
                                    point_at(m, line, ends[1], across)};
    const CpGeomSide whole = {points[0], points[1]};
    if (cp_geom_is_point(whole)) {
        return true;
    }
    bool good = (bool)(cp_geom_cover(line->mesh, points, 2U, &cover) == CP_GEOM_OK);
    for (uint32_t i = 0U; good && i < cover.count; ++i) {
        double from[2];
        double to[2];
        place_of(m, line, list[i].from, from);
        place_of(m, line, list[i].to, to);
        good = add_narrow(line, openings, from[0], to[0]);
        if (good && across == 0.0) {
            good = (bool)(same_copper(mirror, list[i].from) && same_copper(mirror, list[i].to)
                          && add_crossing(m, line, openings, &list[i]));
        }
    }
    return good;
}

/* Find the openings on three lines: below the piece, and at the height of the piece on both sides.
 * The effect of a narrow opening that starts farther away is very small. */
static bool read_lines(CpMeasure *m, const Line *line, CpMeasureLoopMirror *mirror,
                       Openings *openings)
{
    const double side = fmin(1.0, line->height);
    const double across[LINES] = {0.0, side, -side};
    const uint32_t parts = (uint32_t)ceil(line->length / LINE_PART);
    bool good = same_copper(mirror, point_at(m, line, 0.0, 0.0));
    for (uint32_t i = 0U; good && i < parts * (uint32_t)LINES; ++i) {
        const uint32_t part = i / (uint32_t)LINES;
        const double step = line->length / (double)parts;
        const double first = step * (double)part;
        const double ends[2] = {first, first + step};
        good = read_line(m, line, ends, across[i % (uint32_t)LINES], mirror, openings);
    }
    return good;
}

/* ---- One cross-section ------------------------------------------------------------------- */

/* The rectangle around a hole that is only on one side of the way. A very large hole counts as all
 * of this side. */
static bool add_beside(CpMeasure *m, const Line *line, Openings *openings, double along,
                       const Hole *hole)
{
    const double middle = (hole->range.low + hole->range.high) / 2.0;
    const Range side = {middle > 0.0 ? 0.0 : -REACH, middle > 0.0 ? REACH : 0.0};
    const Range all = {middle > 0.0 ? 0.0 : -FAR, middle > 0.0 ? FAR : 0.0};
    const Window window = {0.0, line->length, side};
    const int32_t triangle = cp_geom_tri_best(line->mesh, point_at(m, line, along, middle));
    Range range;
    if (line->mesh->triangles[triangle].part != hole->part) {
        return true;
    }
    const bool good = spread(m, line, &window, triangle, &range);
    return add_hole(openings, hole->part, good ? &range : &all);
}

/* All of an opening has the same current on its left side. So if it goes to the end of the reach
 * at one place, it can go there at each place. */
static void widen(Range *range, const Range *all)
{
    if (all->low <= -FAR) {
        range->low = -FAR;
    } else if (all->high >= FAR) {
        range->high = FAR;
    } else {
        join_range(range, all);
    }
}

/* Make the opening at a place as large as all of it. Return false if it goes to both sides. */
static bool widen_hole(CpMeasure *m, const Line *line, Openings *openings, double along,
                       Hole *hole)
{
    Range *range = &hole->range;
    range->low = range->low < 1e-3 - REACH ? -FAR : range->low;
    range->high = range->high > REACH - 1e-3 ? FAR : range->high;
    const bool inside = (bool)(range->low > -FAR && range->high < FAR);
    if (hole->part == 0) {
        const bool left = (bool)(range->low + range->high > 0.0);
        const Range side = {left ? range->low : -FAR, left ? FAR : range->high};
        if (inside) {
            widen(range, openings->has_outer ? &openings->outer : &side);
        }
        return (bool)!is_through(range);
    }
    const Hole *all = find_hole(openings, hole->part);
    if (all == NULL && inside && fmin(fabs(range->low), fabs(range->high)) < line->height) {
        if (!add_beside(m, line, openings, along, hole)) {
            return false;
        }
        all = find_hole(openings, hole->part);
    }
    if (all != NULL) {
        widen(range, &all->range);
    }
    return (bool)!is_through(range);
}

/* Add a range, and join it with those that it touches. The others stay in their order and do not
 * touch each other. */
static void add_range(Section *section, const Range *range)
{
    Range all = *range;
    uint32_t kept = 0U;
    for (uint32_t i = 0U; i < section->count; ++i) {
        const Range other = section->ranges[i];
        if (other.low <= all.high && all.low <= other.high) {
            join_range(&all, &other);
        } else {
            section->ranges[kept] = other;
            kept++;
        }
    }
    uint32_t place = kept;
    while (place > 0U && section->ranges[place - 1U].low > all.low) {
        section->ranges[place] = section->ranges[place - 1U];
        place--;
    }
    section->ranges[place] = all;
    section->count = kept + 1U;
}

/* Find the openings across the way at a place. Return false if the mirror is not there. */
static bool read_section(CpMeasure *m, const Line *line, Openings *openings, double along,
                         Section *section)
{
    const CpLoopPlace place = {
        .at = {line->piece->from[0] + along * line->along[0],
               line->piece->from[1] + along * line->along[1]},
        .along = {line->along[0], line->along[1]}};
    CpMeasureLoopCut cut;
    section->count = 0U;
    if (!cp_measure_loop_cut(m, line->mesh, &place, &cut)) {
        return false;
    }
    for (uint32_t i = 0U; i < cut.count; ++i) {
        Hole hole = {cut.parts[i], {cut.to[i], cut.from[i]}};
        if (!widen_hole(m, line, openings, along, &hole)) {
            return false;
        }
        add_range(section, &hole.range);
    }
    return (bool)(section->count != 1U || !is_through(&section->ranges[0]));
}

/* ---- The result for a piece -------------------------------------------------------------- */

static double slot_at(const Line *line, double low, double high, double at)
{
    const CpLoopSlot slot = {low - at, high - at, line->height};
    return cp_loop_slot(&slot);
}

/* What the openings add for each mm of a line at one place across the way. sum is that of the
 * single openings. */
static double line_more(const Line *line, const Section *section, double at, double *sum)
{
    double least = slot_at(line, section->ranges[0].low,
                           section->ranges[section->count - 1U].high, at);
    for (uint32_t i = 0U; i < section->count; ++i) {
        *sum += slot_at(line, section->ranges[i].low, section->ranges[i].high, at);
        if (i + 1U < section->count) {
            const CpLoopSlot neck = {section->ranges[i].high - at,
                                     section->ranges[i + 1U].low - at, line->height};
            least = fmin(least, cp_loop_neck(&neck));
        }
    }
    return least;
}

/* What the openings of one cross-section add for each mm. turn and half are for their ends: see
 * CpMeasureLoopMirror. */
typedef struct {
    double more;
    double turn;
    double half;
} Added;

/* The mean of the lines across the width of the piece. */
static Added section_more(const Line *line, const Section *section)
{
    Added added = {0.0, 0.0, 0.0};
    for (int i = 0; i < (int)ACROSS; ++i) {
        const double at = (((double)i + 0.5) / (double)ACROSS - 0.5) * line->piece->width;
        /* The mirror can end behind the reach, so the current uses only the copper up to there. */
        const CpLoopSlot known = {-REACH - at, REACH - at, line->height};
        double sum = 0.0;
        added.more += cp_loop_neck(&known) / (double)ACROSS;
        added.more += section->count > 0U
            ? line_more(line, section, at, &sum) / (double)ACROSS : 0.0;
        added.turn += sum / (double)ACROSS;
    }
    for (uint32_t i = 0U; i < section->count; ++i) {
        added.half = fmax(added.half, (section->ranges[i].high - section->ranges[i].low) / 2.0);
    }
    return added;
}

/* The current in the plane also goes around both ends of an opening, and this is similar to a
 * longer opening. */
static double ends_more(const CpMeasureLoopMirror *last, const Added *next)
{
    const double change = last->half >= 0.0 ? fabs(next->turn - last->turn) : 0.0;
    return SLOT_TURN * change * fmin(SLOT_END, fmax(next->half, last->half));
}

bool cp_measure_loop_more(CpMeasure *m, CpMeasureLoopMirror *mirror, const CpLoopPiece *piece,
                          double *more)
{
    const double x = piece->to[0] - piece->from[0];
    const double y = piece->to[1] - piece->from[1];
    const double length = hypot(x, y);
    const Line line = {mirror->mesh, piece, {x / length, y / length}, length, mirror->height};
    Openings openings = {.count = 0U};
    if (!read_lines(m, &line, mirror, &openings)) {
        return false;
    }
    const uint32_t count = place_count(&line);
    const double step = length / (double)count;
    uint32_t used = 0U;
    double sum = 0.0;
    for (uint32_t i = 0U; i < count + openings.narrow; ++i) {
        const double regular = step * ((double)(i - used) + 0.5);
        const bool narrow = (bool)(used < openings.narrow && (i - used >= count
                                                             || openings.at[used] < regular));
        Section section;
        if (!read_section(m, &line, &openings, narrow ? openings.at[used] : regular, &section)) {
            return false;
        }
        const Added next = section_more(&line, &section);
        sum += next.more * (narrow ? openings.step[used] : step) + ends_more(mirror, &next);
        mirror->turn = next.turn;
        mirror->half = next.half;
        used += narrow ? 1U : 0U;
    }
    *more = SLOT_MORE * sum;
    return true;
}
