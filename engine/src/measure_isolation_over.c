#include "measure_isolation_way.h"

/* Ways from the copper on one face over a wall to the copper on the other face. */

enum {
    INSIDE = 3 /* A point on a wall moves this far to the board, because it is rounded. */
};

typedef CpIsoSurfaceSearch Search;
typedef CpIsoSurfaceEnd End;

static double square_root(double x, double y)
{
    return sqrt(x * x + y * y);
}

/* ---- Over one wall ------------------------------------------------------------------- */

/* A wall with its direction. The board is on the left. If a way crosses narrow slots, it can also
 * come to the wall from the other side: behind is then true for this end of the way. */
typedef struct {
    CpGeomSide side;
    double span;
    double x;
    double y;
    bool behind[2];
} Wall;

/* A point as its distance along the wall and its distance from it, on the side where this end of
 * the way comes from. */
typedef struct {
    double along;
    double away;
} Place;

static Place place_at(const Wall *wall, unsigned end, CpBoardPoint at)
{
    const double left = (double)cp_geom_side_of(wall->side, at) / wall->span;
    const Place place = {(double)cp_geom_along(wall->side, at) / wall->span,
                         wall->behind[end] ? -left : left};
    return place;
}

/* The point that is this far to the left of the wall. */
static CpBoardPoint point_at(const Wall *wall, Place place)
{
    const CpBoardPoint by = {
        (int32_t)cp_geom_round(wall->x * place.along - wall->y * place.away),
        (int32_t)cp_geom_round(wall->y * place.along + wall->x * place.away)};
    return cp_measure_moved(wall->side.from, by);
}

/* A line of the outline of a shape, or a corner with the way to it. */
typedef struct {
    CpBoardPoint ends[2];
    int32_t radius;
    double cost;
    uint32_t shape;
    uint32_t corner;
} Source;

/* The next source of one side that is near a wall. rest is the least way on the other side. */
typedef struct {
    unsigned side;
    double rest;
    uint32_t shape;
    uint32_t piece;
    uint32_t corner;
} Steps;

/* Cut off the end of the line that is on the other side of the wall. Return false if nothing is
 * left. */
static bool cut(const Wall *wall, unsigned end, Source *source)
{
    const CpGeomSide line = {source->ends[0], source->ends[1]};
    const double one = place_at(wall, end, line.from).away;
    const double two = place_at(wall, end, line.to).away;
    if (one < 0.0 && two < 0.0) {
        return false;
    }
    if (one < 0.0) {
        source->ends[0] = cp_geom_at(line, one / (one - two));
    } else if (two < 0.0) {
        source->ends[1] = cp_geom_at(line, one / (one - two));
    }
    return true;
}

/* The distance from the source to the wall, with the way to the source. */
static double way_to(const Wall *wall, const Source *source)
{
    const CpBoardPoint ends[2] = {wall->side.from, wall->side.to};
    const CpGeomShape line = {ends, 2U, 0, false};
    const CpGeomShape shape = {source->ends, 2U, source->radius, false};
    CpGeomGap gap = {0, {0, 0}, {0, 0}};
    return cp_geom_distance(&shape, &line, &gap) == CP_GEOM_OK
        ? source->cost + (double)gap.distance : (double)INFINITY;
}

static bool next_line(const CpMeasure *m, const Search *search, const Wall *wall, Steps *steps,
                      Source *source)
{
    const CpMeasureCounted *kept = &m->counted[steps->side];
    const CpBoardBox box = cp_measure_line_box(wall->side);
    while (steps->shape < kept->list.shape_count) {
        const CpGeomShape *shape = &kept->shapes[steps->shape];
        if (steps->piece >= cp_geom_side_count(shape)
            || cp_iso_is_long(search, cp_measure_box_gap(kept->boxes[steps->shape], box)
                                          + steps->rest)) {
            steps->shape++;
            steps->piece = 0U;
            continue;
        }
        const CpGeomSide side = cp_geom_shape_side(shape, steps->piece);
        const Source next = {{side.from, side.to}, shape->radius, 0.0, steps->shape,
                             CP_BOARD_NONE};
        *source = next;
        steps->piece++;
        return true;
    }
    return false;
}

static bool next_corner(const CpMeasure *m, Steps *steps, Source *source)
{
    const CpMeasureWalls *walls = &m->walls;
    while (steps->corner < walls->count) {
        const uint32_t i = steps->corner;
        steps->corner++;
        if (walls->cost[steps->side][i] < (double)INFINITY && cp_iso_can_turn(walls, i)) {
            const Source next = {{walls->at[i], walls->at[i]}, 0, walls->cost[steps->side][i], 0U,
                                 i};
            *source = next;
            return true;
        }
    }
    return false;
}

/* near is the length to the wall. */
static bool next_source(const CpMeasure *m, const Search *search, const Wall *wall, Steps *steps,
                        Source *source, double *near)
{
    bool found = false;
    while (!found && (next_line(m, search, wall, steps, source)
                      || next_corner(m, steps, source))) {
        *near = cut(wall, steps->side, source) ? way_to(wall, source) : (double)INFINITY;
        found = (bool)(*near < (double)INFINITY
                       && !cp_iso_is_long(search, *near + steps->rest));
    }
    return found;
}

/* The way from the first source over the wall to the second one. */
static void go_over(CpMeasure *m, const Search *search, const Wall *wall, const Source pair[2])
{
    const double thickness = search->surface->thickness;
    CpBoardPoint before[2] = {{0, 0}, {0, 0}};
    CpBoardPoint after[2] = {{0, 0}, {0, 0}};
    for (unsigned i = 0U; i < 2U; ++i) {
        const Place start = place_at(wall, 0U, pair[0].ends[i]);
        const Place place = place_at(wall, 1U, pair[1].ends[i]);
        const Place other = {place.along, -place.away - thickness};
        before[i] = point_at(wall, start);
        after[i] = point_at(wall, other);
    }
    const CpGeomShape one = {before, 2U, pair[0].radius, false};
    const CpGeomShape two = {after, 2U, pair[1].radius, false};
    CpGeomGap gap = {0, {0, 0}, {0, 0}};
    if (cp_geom_distance(&one, &two, &gap) != CP_GEOM_OK) {
        return;
    }
    const double length = pair[0].cost + (double)gap.distance + pair[1].cost;
    const Wall plain = {wall->side, wall->span, wall->x, wall->y, {false, false}};
    const Place from = place_at(&plain, 0U, gap.from);
    const Place to = place_at(&plain, 0U, gap.to);
    const double slope = (to.along - from.along) / (from.away - to.away);
    const Place edge = {from.along + slope * from.away, (double)INSIDE};
    const Place other = {edge.along + slope * thickness, (double)INSIDE};
    if (from.away < 0.0 || to.away > -thickness || edge.along < 0.0 || edge.along > wall->span
        || other.along < 0.0 || other.along > wall->span) {
        return;
    }
    const Place start = {from.along, wall->behind[0] ? -from.away : from.away};
    const Place end = {to.along, wall->behind[1] ? to.away + thickness : -to.away - thickness};
    const CpGeomSide first = {point_at(wall, start), point_at(wall, edge)};
    const CpGeomSide second = {point_at(wall, end), point_at(wall, other)};
    if (cp_wall_visible(&m->walls, first) && cp_wall_visible(&m->walls, second)) {
        const End ends[2] = {{first.from, pair[0].shape, pair[0].corner},
                             {second.from, pair[1].shape, pair[1].corner}};
        cp_iso_keep_way(m, search, length, ends);
    }
}

static void search_sources(CpMeasure *m, const Search *search, const Wall *wall, double rest)
{
    Steps one = {.side = 0U, .rest = rest};
    Source pair[2];
    double near = 0.0;
    while (next_source(m, search, wall, &one, &pair[0], &near)) {
        Steps two = {.side = 1U, .rest = near};
        while (next_source(m, search, wall, &two, &pair[1], &near)) {
            go_over(m, search, wall, pair);
        }
    }
}

static void search_wall(CpMeasure *m, const Search *search, uint32_t corner)
{
    const CpGeomSide side = cp_wall_side(&m->walls, corner);
    const double span = cp_geom_span(side);
    const CpBoardBox box = cp_measure_line_box(side);
    const double rest = cp_measure_box_gap(search->boxes[1], box);
    const unsigned kinds = m->walls.groove > 0 ? 4U : 1U;
    if (cp_iso_is_long(search, cp_measure_box_gap(search->boxes[0], box) + rest)) {
        return;
    }
    for (unsigned i = 0U; i < kinds; ++i) {
        const Wall wall = {side, span, ((double)side.to.x - (double)side.from.x) / span,
                           ((double)side.to.y - (double)side.from.y) / span,
                           {(bool)((i & 1U) != 0U), (bool)((i & 2U) != 0U)}};
        search_sources(m, search, &wall, rest);
    }
}

/* ---- Over more walls ----------------------------------------------------------------- */

/* A way crosses the edge of a wall between two corners. This search uses the nearest corner, so
 * its way is longer. The best way has no first-order change along the edge. Its second-order
 * change is the sum of the curvatures of the way before the edge, of the wall and of the way on
 * it. */
static double error_at(const CpMeasure *m, const Search *search, unsigned side, uint32_t corner)
{
    const CpMeasureWalls *walls = &m->walls;
    const CpGeomSide in = cp_wall_side(walls, cp_wall_before(walls, corner));
    const CpGeomSide out = cp_wall_side(walls, corner);
    const uint32_t back = walls->back[side][corner];
    const CpGeomSide last = {walls->at[corner], back == CP_BOARD_NONE ? walls->start[side][corner]
                                                                       : walls->at[back]};
    const double longest = fmax(cp_geom_span(in), cp_geom_span(out));
    const double turn = !cp_wall_is_round(walls, corner) ? 0.0
        : fabs((double)cp_geom_side_of(in, out.to)) / (cp_geom_span(in) * cp_geom_span(out));
    const double bend = 1.0 / fmax(1.0, cp_geom_span(last)) + 1.0 / search->surface->thickness
        + 2.0 * turn / longest;
    return fmin(longest, longest * longest / 8.0 * bend);
}

/* A way that goes to the other face between these two corners. */
static void try_corners(CpMeasure *m, const Search *search, const uint32_t corners[2],
                        double along)
{
    CpIsoSurface *surface = search->surface;
    const double rest = m->walls.cost[1][corners[1]];
    if (rest >= (double)INFINITY) {
        return;
    }
    const double length = m->walls.cost[0][corners[0]] + square_root(along, surface->thickness)
        + rest;
    const End ends[2] = {{{0, 0}, 0U, corners[0]}, {{0, 0}, 0U, corners[1]}};
    if (surface->divided) {
        surface->least = fmin(surface->least, length - error_at(m, search, 0U, corners[0])
                                                  - error_at(m, search, 1U, corners[1]));
    }
    cp_iso_keep_way(m, search, length, ends);
}

/* Go along the walls from a corner on the first face to each corner on the other face. */
static void go_round(CpMeasure *m, const Search *search, uint32_t from, bool ahead)
{
    const CpMeasureWalls *walls = &m->walls;
    const uint32_t count = walls->loops[walls->loop[from]].count;
    double along = 0.0;
    uint32_t to = from;
    for (uint32_t i = 0U; i < count && !cp_iso_is_long(search, walls->cost[0][from] + along);
         ++i) {
        const uint32_t corners[2] = {from, to};
        try_corners(m, search, corners, along);
        const uint32_t next = ahead ? cp_wall_after(walls, to) : cp_wall_before(walls, to);
        const CpGeomSide wall = {walls->at[to], walls->at[next]};
        along += cp_geom_span(wall);
        to = next;
    }
}

void cp_iso_search_over(CpMeasure *m, const Search *search)
{
    const CpMeasureWalls *walls = &m->walls;
    for (uint32_t i = 0U; i < walls->count; ++i) {
        if (walls->cost[0][i] < (double)INFINITY) {
            go_round(m, search, i, true);
            go_round(m, search, i, false);
        }
    }
    for (uint32_t i = 0U; !search->surface->divided && i < walls->count; ++i) {
        search_wall(m, search, i);
    }
}
