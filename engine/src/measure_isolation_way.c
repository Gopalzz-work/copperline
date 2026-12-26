#include "measure_isolation_way.h"

/* The shortest way along the surface.
 *
 * A short way is straight between two bends, and each bend is at a corner of a wall. From a bend
 * it goes to the nearest point of the copper. So the search is that of the shortest way between
 * the corners that can see each other. Copper that is not convex is in the lists line by line,
 * because a wall can hide its nearest point.
 *
 * A way to the other face goes over a wall of the board. Turn the other face up around the edge
 * of this wall: the way is then a straight line through both faces and the wall between them. A
 * way can also go over more than one wall, for example around a round hole. The search then uses
 * only the corners as its places at the edges, and surface->least has the error of this. */

typedef CpIsoSurfaceSearch Search;
typedef CpIsoSurfaceEnd End;

/* ---- Small functions ----------------------------------------------------------------- */

static double square_root(double x, double y)
{
    return sqrt(x * x + y * y);
}


double cp_iso_box_way(CpBoardBox box, CpBoardPoint at)
{
    const CpBoardBox point = {at, at};
    return cp_measure_box_gap(box, point);
}

/* A way of this length in the plane is longer than the best one, also if it goes straight over
 * the wall. */
bool cp_iso_is_long(const Search *search, double plane)
{
    const CpIsoSurface *surface = search->surface;
    return (bool)(surface->way.found
                  && square_root(plane, surface->thickness) >= surface->way.length);
}

static bool goes_across(const Search *search)
{
    return (bool)(search->surface->thickness > 0.0);
}

static bool opposite(int64_t one, int64_t two)
{
    return (bool)((one < 0 && two > 0) || (one > 0 && two < 0));
}

/* The way can have a bend at the end of this line: both walls are on the same side of it. */
static bool touches(const CpMeasureWalls *walls, uint32_t corner, CpGeomSide line)
{
    return (bool)!opposite(cp_geom_side_of(line, walls->at[cp_wall_before(walls, corner)]),
                           cp_geom_side_of(line, walls->at[cp_wall_after(walls, corner)]));
}

bool cp_iso_can_turn(const CpMeasureWalls *walls, uint32_t corner)
{
    return (bool)(!cp_wall_is_open(walls, &walls->loops[walls->loop[corner]])
                  && cp_wall_turns(walls, corner));
}

/* ---- From the copper to a corner ----------------------------------------------------- */

typedef struct {
    unsigned side;
    uint32_t corner;
} Leg;

/* Use this shape if it is nearer to the corner. */
static void start_from(CpMeasure *m, const Search *search, Leg leg, uint32_t shape)
{
    CpMeasureWalls *walls = &m->walls;
    const CpGeomShape point = {&walls->at[leg.corner], 1U, 0, false};
    CpGeomGap gap = {0, {0, 0}, {0, 0}};
    if (cp_geom_distance(&point, &m->counted[leg.side].shapes[shape], &gap) != CP_GEOM_OK
        || (double)gap.distance >= walls->cost[leg.side][leg.corner]
        || cp_iso_is_long(search, (double)gap.distance + walls->rest[leg.corner])) {
        return;
    }
    const CpGeomSide line = {gap.to, walls->at[leg.corner]};
    if ((goes_across(search) || touches(walls, leg.corner, line))
        && cp_wall_visible(walls, line)) {
        walls->cost[leg.side][leg.corner] = (double)gap.distance;
        walls->start[leg.side][leg.corner] = gap.to;
        walls->shape[leg.side][leg.corner] = shape;
    }
}

/* Find the nearest copper of the side that the corner can see. rest is the least way from the
 * corner to the other side. */
static void start_at(CpMeasure *m, const Search *search, Leg leg)
{
    const CpMeasureCounted *kept = &m->counted[leg.side];
    m->walls.back[leg.side][leg.corner] = CP_BOARD_NONE;
    for (uint32_t i = 0U; i < kept->list.shape_count; ++i) {
        const double away = cp_iso_box_way(kept->boxes[i], m->walls.at[leg.corner]);
        if (away < m->walls.cost[leg.side][leg.corner]
            && !cp_iso_is_long(search, away + m->walls.rest[leg.corner])) {
            start_from(m, search, leg, i);
        }
    }
}

/* ---- From corner to corner ----------------------------------------------------------- */

/* The corners that a short way can use. */
static void find_near(CpMeasure *m, const Search *search, unsigned side)
{
    CpMeasureWalls *walls = &m->walls;
    walls->near_count = 0U;
    for (uint32_t i = 0U; i < walls->count; ++i) {
        const double own = cp_iso_box_way(search->boxes[side], walls->at[i]);
        walls->rest[i] = cp_iso_box_way(search->boxes[1U - side], walls->at[i]);
        walls->cost[side][i] = (double)INFINITY;
        walls->done[i] = false;
        if ((goes_across(search) || cp_iso_can_turn(walls, i))
            && !cp_iso_is_long(search, own + walls->rest[i])) {
            const Leg leg = {side, i};
            start_at(m, search, leg);
            walls->near[walls->near_count] = i;
            walls->near_count++;
        }
    }
}

static uint32_t cheapest(const CpMeasureWalls *walls, unsigned side)
{
    double best = (double)INFINITY;
    uint32_t found = CP_BOARD_NONE;
    for (uint32_t i = 0U; i < walls->near_count; ++i) {
        const uint32_t corner = walls->near[i];
        if (!walls->done[corner] && walls->cost[side][corner] < best) {
            best = walls->cost[side][corner];
            found = corner;
        }
    }
    return found;
}

/* Go from this corner to all others that it can see. */
static void go_on(CpMeasure *m, const Search *search, Leg leg)
{
    CpMeasureWalls *walls = &m->walls;
    double *cost = walls->cost[leg.side];
    for (uint32_t i = 0U; i < walls->near_count; ++i) {
        const uint32_t to = walls->near[i];
        const CpGeomSide line = {walls->at[leg.corner], walls->at[to]};
        const double way = cost[leg.corner] + cp_geom_span(line);
        if (walls->done[to] || way >= cost[to] || cp_iso_is_long(search, way + walls->rest[to])
            || !touches(walls, leg.corner, line)
            || (!goes_across(search) && !touches(walls, to, line))
            || !cp_wall_visible(walls, line)) {
            continue;
        }
        cost[to] = way;
        walls->back[leg.side][to] = leg.corner;
    }
}

/* The shortest way from the copper of the side to each near corner. */
static void spread(CpMeasure *m, const Search *search, unsigned side)
{
    CpMeasureWalls *walls = &m->walls;
    find_near(m, search, side);
    for (uint32_t i = 0U; i < walls->near_count; ++i) {
        const Leg leg = {side, cheapest(walls, side)};
        if (leg.corner == CP_BOARD_NONE) {
            break;
        }
        walls->done[leg.corner] = true;
        if (cp_iso_can_turn(walls, leg.corner)) {
            go_on(m, search, leg);
        }
    }
}

/* ---- The best way -------------------------------------------------------------------- */

void cp_iso_keep_way(CpMeasure *m, const Search *search, double length, const End ends[2])
{
    CpIsoSurface *surface = search->surface;
    CpIsoWay *way = &surface->way;
    surface->least = fmin(surface->least, length);
    if (way->found && length >= way->length) {
        return;
    }
    way->found = true;
    way->length = length;
    way->across = goes_across(search);
    for (unsigned i = 0U; i < 2U; ++i) {
        uint32_t corner = ends[i].corner;
        uint32_t shape = ends[i].shape;
        CpBoardPoint at = ends[i].at;
        /* Each step goes to another corner. */
        for (uint32_t k = 0U; corner != CP_BOARD_NONE && k < m->walls.count; ++k) {
            shape = m->walls.shape[i][corner];
            at = m->walls.start[i][corner];
            corner = m->walls.back[i][corner];
        }
        way->corners[i] = ends[i].corner;
        way->refs[i] = m->counted[i].refs[shape];
        way->layers[i] = m->counted[i].layers[shape];
        way->ends[i] = at;
    }
}

/* A corner of the way, with the narrowest slot that has a bend. */
static void look_at(const CpMeasureWalls *walls, CpIsoWay *way, uint32_t corner)
{
    const CpMeasureWallLoop *loop = &walls->loops[walls->loop[corner]];
    const int64_t width = loop->slot ? loop->width : cp_wall_opening(walls, corner);
    const CpBoardPoint at = walls->at[corner];
    const CpBoardBox box = {{at.x < way->box.min.x ? at.x : way->box.min.x,
                             at.y < way->box.min.y ? at.y : way->box.min.y},
                            {at.x > way->box.max.x ? at.x : way->box.max.x,
                             at.y > way->box.max.y ? at.y : way->box.max.y}};
    way->box = box;
    way->round = (bool)(way->round || cp_wall_is_round(walls, corner));
    if (cp_iso_can_turn(walls, corner)) {
        way->bends = true;
        way->opening = width < way->opening ? width : way->opening;
    }
}

/* Go along the corners of a new best way. */
static void look_along(const CpMeasure *m, CpIsoWay *way)
{
    const CpGeomSide line = {way->ends[0], way->ends[1]};
    way->box = cp_measure_line_box(line);
    way->bends = false;
    way->round = false;
    way->opening = INT64_MAX;
    for (unsigned i = 0U; i < 2U; ++i) {
        uint32_t corner = way->corners[i];
        for (uint32_t k = 0U; corner != CP_BOARD_NONE && k < m->walls.count; ++k) {
            look_at(&m->walls, way, corner);
            corner = m->walls.back[i][corner];
        }
    }
}

/* ---- Ways on one face ---------------------------------------------------------------- */

/* The straight line between two shapes. */
static void go_direct(CpMeasure *m, const Search *search, uint32_t one, uint32_t two)
{
    CpGeomGap gap = {0, {0, 0}, {0, 0}};
    if (cp_geom_distance(&m->counted[0].shapes[one], &m->counted[1].shapes[two], &gap)
            != CP_GEOM_OK
        || cp_iso_is_long(search, (double)gap.distance)) {
        return;
    }
    const CpGeomSide line = {gap.from, gap.to};
    if (cp_wall_visible(&m->walls, line)) {
        const End ends[2] = {{gap.from, one, CP_BOARD_NONE}, {gap.to, two, CP_BOARD_NONE}};
        cp_iso_keep_way(m, search, (double)gap.distance, ends);
    }
}

/* Compare a shape of the first side with all of the second one. There can be some million pairs,
 * so compare the boxes first. */
static void go_from(CpMeasure *m, const Search *search, uint32_t shape)
{
    const CpMeasureCounted *kept = &m->counted[1];
    const CpIsoWay *way = &search->surface->way;
    const CpBoardBox near = way->found
        ? cp_iso_reach(m->counted[0].boxes[shape], cp_geom_round(way->length)) : search->boxes[1];
    for (uint32_t i = 0U; i < kept->list.shape_count; ++i) {
        if (cp_measure_boxes_touch(near, kept->boxes[i])) {
            go_direct(m, search, shape, i);
        }
    }
}

static void search_face(CpMeasure *m, const Search *search)
{
    CpMeasureWalls *walls = &m->walls;
    spread(m, search, 0U);
    for (uint32_t i = 0U; i < walls->count; ++i) {
        const Leg leg = {1U, i};
        walls->cost[1][i] = (double)INFINITY;
        walls->rest[i] = walls->cost[0][i];
        if (walls->cost[0][i] >= (double)INFINITY) {
            continue;
        }
        start_at(m, search, leg);
        if (walls->cost[1][i] < (double)INFINITY) {
            const End ends[2] = {{{0, 0}, 0U, i}, {{0, 0}, 0U, i}};
            cp_iso_keep_way(m, search, walls->cost[0][i] + walls->cost[1][i], ends);
        }
    }
    for (uint32_t i = 0U; i < m->counted[0].list.shape_count; ++i) {
        go_from(m, search, i);
    }
}

/* ---- The search ---------------------------------------------------------------------- */

static void search_both(CpMeasure *m, const Search *search)
{
    CpIsoWay *way = &search->surface->way;
    const double before = way->found ? way->length : (double)INFINITY;
    if (goes_across(search)) {
        search->surface->over = true;
        spread(m, search, 0U);
        spread(m, search, 1U);
        cp_iso_search_over(m, search);
    } else {
        search_face(m, search);
    }
    if (way->found && way->length < before) {
        look_along(m, way);
    }
}

/* Leave only the two nearest points in the lists. */
static bool use_points(CpMeasure *m, const CpIsoGap *nearest)
{
    const uint32_t shapes[2] = {nearest->one, nearest->two};
    const CpBoardPoint points[2] = {nearest->gap.from, nearest->gap.to};
    bool good = true;
    for (unsigned i = 0U; i < 2U; ++i) {
        CpMeasureCounted *kept = &m->counted[i];
        const CpBoardRef ref = kept->refs[shapes[i]];
        const CpBoardLayer layer = kept->layers[shapes[i]];
        const CpGeomShape point = {&points[i], 1U, 0, false};
        const CpBoardBox box = {points[i], points[i]};
        cp_iso_clear(kept);
        good = (bool)(cp_measure_add_shape(&kept->list, &point) && good);
        kept->refs[0] = ref;
        kept->layers[0] = layer;
        kept->boxes[0] = box;
    }
    return good;
}

/* The way between the two nearest points of the copper is often good. The complete search is then
 * short. Return false if no way can be shorter, or if the copper does not fit. */
static bool search_nearest(CpMeasure *m, const Search *search)
{
    const CpIsoSurface *surface = search->surface;
    CpIsoPair pair = {{surface->layers[0], surface->layers[1]}, INT64_MAX, false, true};
    pair.reach = surface->way.found ? cp_geom_round(surface->way.length) + 1 : pair.reach;
    if (surface->thickness <= 0.0) {
        const int64_t bound = cp_iso_bound(m, surface->layers[0]);
        pair.reach = bound < pair.reach ? bound : pair.reach;
    }
    CpIsoGap nearest = {.gap = {.distance = INT64_MAX}};
    if (!cp_iso_read_pair(m, &pair) || !cp_iso_nearest(m, &nearest) || !nearest.found
        || cp_iso_is_long(search, (double)nearest.gap.distance) || !use_points(m, &nearest)) {
        return false;
    }
    search_both(m, search);
    return (bool)!cp_iso_is_long(search, (double)nearest.gap.distance);
}

bool cp_iso_search_way(CpMeasure *m, CpIsoSurface *surface)
{
    Search search = {surface, {{{0, 0}, {0, 0}}, {{0, 0}, {0, 0}}}};
    for (unsigned i = 0U; i < 2U; ++i) {
        if (!cp_iso_box(m, surface->layers[i], &search.boxes[i], i + 1U)) {
            return true;
        }
    }
    if (cp_iso_is_long(&search, cp_measure_box_gap(search.boxes[0], search.boxes[1]))) {
        return true;
    }
    if (search_nearest(m, &search)) {
        const CpIsoPair pair = {{surface->layers[0], surface->layers[1]},
                                surface->way.found ? cp_geom_round(surface->way.length) + 1
                                                   : INT64_MAX, true, true};
        if (cp_iso_read_pair(m, &pair)) {
            search_both(m, &search);
        }
    }
    return (bool)!m->full;
}
