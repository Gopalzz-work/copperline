#include "measure_wall.h"
#include "measure_yard.h"

/* The walls of the board, and straight lines between them. */

enum {
    ROUND_WIDTH = 2000, /* A circle of lines is narrower by up to this. */
    LARGE_LOOP = 2048,  /* The width of a loop with more corners is that of its box. */
    CROSSINGS = 16,
    GROUP = 64, /* Walls with a common box. */
    MILLIMETRE = 1000000
};

/* The corners of a curve turn by at most 360 / CP_GEOM_ROUND_MIN = 22.5 degrees. */
static const double ROUND_SINE = 0.39;

/* ---- Corners ------------------------------------------------------------------------- */

uint32_t cp_wall_before(const CpMeasureWalls *walls, uint32_t corner)
{
    const CpMeasureWallLoop *loop = &walls->loops[walls->loop[corner]];
    return corner > loop->first ? corner - 1U : loop->first + loop->count - 1U;
}

uint32_t cp_wall_after(const CpMeasureWalls *walls, uint32_t corner)
{
    const CpMeasureWallLoop *loop = &walls->loops[walls->loop[corner]];
    return corner + 1U < loop->first + loop->count ? corner + 1U : loop->first;
}

CpGeomSide cp_wall_side(const CpMeasureWalls *walls, uint32_t corner)
{
    const CpGeomSide side = {walls->at[corner], walls->at[cp_wall_after(walls, corner)]};
    return side;
}

/* Positive if the board has less than half of the area around the corner. */
static int64_t bend(const CpMeasureWalls *walls, uint32_t corner)
{
    return cp_geom_side_of(cp_wall_side(walls, cp_wall_before(walls, corner)),
                           walls->at[cp_wall_after(walls, corner)]);
}

bool cp_wall_turns(const CpMeasureWalls *walls, uint32_t corner)
{
    return (bool)(bend(walls, corner) < 0);
}

bool cp_wall_is_round(const CpMeasureWalls *walls, uint32_t corner)
{
    const CpGeomSide in = cp_wall_side(walls, cp_wall_before(walls, corner));
    const CpGeomSide out = cp_wall_side(walls, corner);
    const double area = fabs((double)bend(walls, corner));
    const int64_t ahead = cp_geom_along(in, walls->at[cp_wall_after(walls, corner)]);
    return (bool)(area > 0.0 && ahead > cp_geom_square(in)
                  && area < ROUND_SINE * cp_geom_span(in) * cp_geom_span(out));
}

bool cp_wall_is_open(const CpMeasureWalls *walls, const CpMeasureWallLoop *loop)
{
    return (bool)(loop->narrow || (loop->partly && walls->closed_partly));
}

/* ---- The width of an opening --------------------------------------------------------- */

/* A line that starts on a wall and goes away from the board. */
typedef struct {
    CpBoardPoint from;
    double x;
    double y;
} Ray;

/* The distance along the ray to the wall, or a negative number. */
static double hit(Ray ray, CpGeomSide wall)
{
    const double ax = (double)wall.from.x - (double)ray.from.x;
    const double ay = (double)wall.from.y - (double)ray.from.y;
    const double bx = (double)wall.to.x - (double)ray.from.x;
    const double by = (double)wall.to.y - (double)ray.from.y;
    const double a = ray.x * ay - ray.y * ax;
    const double b = ray.x * by - ray.y * bx;
    const bool beside = (bool)((a > 0.0 && b > 0.0) || (a < 0.0 && b < 0.0));
    if (beside || (a >= 0.0 && a <= 0.0 && b >= 0.0 && b <= 0.0)) {
        return -1.0;
    }
    const double from = ray.x * ax + ray.y * ay;
    const double to = ray.x * bx + ray.y * by;
    return from + (to - from) * a / (a - b);
}

/* The distance to the opposite wall at a right angle to this wall, or INFINITY. */
static double opening_at(const CpMeasureWalls *walls, uint32_t wall, CpBoardPoint from)
{
    const CpGeomSide side = cp_wall_side(walls, wall);
    const double span = cp_geom_span(side);
    double nearest = (double)INFINITY;
    if (span <= 0.0) {
        return nearest;
    }
    const Ray ray = {from, ((double)side.to.y - (double)side.from.y) / span,
                     ((double)side.from.x - (double)side.to.x) / span};
    for (uint32_t i = 0U; i < walls->count; ++i) {
        const double away = i == wall ? -1.0 : hit(ray, cp_wall_side(walls, i));
        nearest = away > 1.0 && away < nearest ? away : nearest;
    }
    return nearest;
}

int64_t cp_wall_opening(const CpMeasureWalls *walls, uint32_t corner)
{
    const uint32_t before = cp_wall_before(walls, corner);
    const double one = opening_at(walls, before, cp_geom_at(cp_wall_side(walls, before), 0.5));
    const double two = opening_at(walls, corner, cp_geom_at(cp_wall_side(walls, corner), 0.5));
    const double least = fmin(one, two);
    return least < (double)CP_GEOM_MAX_NM ? cp_geom_round(least) : INT64_MAX;
}

/* ---- A straight line ----------------------------------------------------------------- */

/* The places where a line crosses walls: the part of the line, and if the opening is narrow. */
typedef struct {
    uint32_t count;
    double part[CROSSINGS];
    bool narrow[CROSSINGS];
} Crossings;

typedef enum {
    CLEAR = 0,
    BLOCKED = 1,
    CROSSED = 2
} Meeting;

static bool opposite(int64_t one, int64_t two)
{
    return (bool)((one < 0 && two > 0) || (one > 0 && two < 0));
}

/* The line from the corner to this point starts on the board or along a wall. */
static bool is_open_to(const CpMeasureWalls *walls, uint32_t corner, CpBoardPoint to)
{
    if (cp_measure_same_point(walls->at[corner], to)) {
        return true;
    }
    const bool in = (bool)(cp_geom_side_of(cp_wall_side(walls, cp_wall_before(walls, corner)), to)
                           >= 0);
    const bool out = (bool)(cp_geom_side_of(cp_wall_side(walls, corner), to) >= 0);
    return (bool)(cp_wall_turns(walls, corner) ? in || out : in && out);
}

/* The point is on the line between its ends. */
static bool is_inside(CpGeomSide line, CpBoardPoint point)
{
    const int64_t along = cp_geom_along(line, point);
    return (bool)(along > 0 && along < cp_geom_square(line));
}

static Meeting meet(const CpMeasureWalls *walls, uint32_t corner, CpGeomSide way)
{
    const CpGeomSide wall = cp_wall_side(walls, corner);
    const int64_t first = cp_geom_side_of(way, wall.from);
    const int64_t second = cp_geom_side_of(way, wall.to);
    const int64_t from = cp_geom_side_of(wall, way.from);
    const int64_t to = cp_geom_side_of(wall, way.to);
    if (opposite(first, second) && opposite(from, to)) {
        return CROSSED;
    }
    const bool on_way = (bool)(first == 0 && (is_inside(way, wall.from)
                                              || cp_measure_same_point(wall.from, way.from)
                                              || cp_measure_same_point(wall.from, way.to)));
    const bool blocked = (bool)(
        (on_way && !(is_open_to(walls, corner, way.from) && is_open_to(walls, corner, way.to)))
        || (from == 0 && to < 0 && is_inside(wall, way.from))
        || (to == 0 && from < 0 && is_inside(wall, way.to)));
    return blocked ? BLOCKED : CLEAR;
}

/* Keep the crossings in their order along the line. */
static bool add_crossing(const CpMeasureWalls *walls, uint32_t corner, CpGeomSide way,
                         Crossings *crossings)
{
    const CpGeomSide wall = cp_wall_side(walls, corner);
    const double from = (double)cp_geom_side_of(wall, way.from);
    const double part = from / (from - (double)cp_geom_side_of(wall, way.to));
    if (crossings->count >= (uint32_t)CROSSINGS) {
        return false;
    }
    const bool round = (bool)(cp_wall_is_round(walls, corner)
                              || cp_wall_is_round(walls, cp_wall_after(walls, corner)));
    const double width = opening_at(walls, corner, cp_geom_at(way, part))
        + (round ? (double)ROUND_WIDTH : 0.0);
    uint32_t place = crossings->count;
    while (place > 0U && crossings->part[place - 1U] > part) {
        crossings->part[place] = crossings->part[place - 1U];
        crossings->narrow[place] = crossings->narrow[place - 1U];
        place--;
    }
    crossings->part[place] = part;
    crossings->narrow[place] = (bool)(cp_geom_round(width < (double)CP_GEOM_MAX_NM ? width
                                                        : (double)CP_GEOM_MAX_NM)
                                      < walls->groove);
    crossings->count++;
    return true;
}

/* Each opening starts at one crossing and ends at the next one. */
static bool are_narrow(const Crossings *crossings)
{
    bool narrow = (bool)(crossings->count % 2U == 0U);
    for (uint32_t i = 0U; narrow && i < crossings->count; i += 2U) {
        narrow = (bool)(crossings->narrow[i] || crossings->narrow[i + 1U]);
    }
    return narrow;
}

/* The walls of one loop do not stop the line. */
static bool passes(CpMeasureWalls *walls, const CpMeasureWallLoop *loop, CpGeomSide way,
                   Crossings *crossings)
{
    const CpBoardBox box = cp_measure_line_box(way);
    for (uint32_t i = loop->first; i < loop->first + loop->count; ++i) {
        const CpBoardBox wall = cp_measure_line_box(cp_wall_side(walls, i));
        const Meeting meeting = cp_measure_boxes_touch(box, wall) ? meet(walls, i, way) : CLEAR;
        if (meeting == CLEAR || (meeting == CROSSED && walls->groove > 0
                                 && (!loop->slot || loop->partly)
                                 && add_crossing(walls, i, way, crossings))) {
            continue;
        }
        walls->last = i;
        return false;
    }
    return true;
}

bool cp_wall_visible(CpMeasureWalls *walls, CpGeomSide way)
{
    Crossings crossings = {.count = 0U};
    const CpBoardBox box = cp_measure_line_box(way);
    /* The wall that stopped the last line often stops this one too. */
    if (cp_geom_is_point(way)) {
        return true;
    }
    if (walls->groove <= 0 && walls->last < walls->count
        && meet(walls, walls->last, way) != CLEAR) {
        return false;
    }
    for (uint32_t i = 0U; i < walls->loop_count; ++i) {
        const CpMeasureWallLoop *loop = &walls->loops[i];
        if (!cp_wall_is_open(walls, loop) && cp_measure_boxes_touch(box, loop->box)
            && !passes(walls, loop, way, &crossings)) {
            return false;
        }
    }
    return are_narrow(&crossings);
}

/* ---- Read the walls ------------------------------------------------------------------ */

/* The points of a closed line. A point in the middle of a straight wall is no corner. */
static bool add_loop(CpMeasureWalls *walls, const CpBoardPoint *points, uint32_t count)
{
    if (walls->loop_count >= (uint32_t)CP_MEASURE_WALL_LOOPS
        || count > (uint32_t)CP_MEASURE_WALL_CORNERS - walls->count) {
        return false;
    }
    CpMeasureWallLoop loop = {.first = walls->count, .count = 0U, .width = INT64_MAX};
    for (uint32_t i = 0U; i < count; ++i) {
        const CpBoardPoint next = points[i + 1U < count ? i + 1U : 0U];
        const CpBoardPoint before = loop.count > 0U ? walls->at[walls->count - 1U]
                                                    : points[count - 1U];
        const CpGeomSide line = {before, next};
        const bool straight = (bool)(cp_geom_side_of(line, points[i]) == 0
                                     && is_inside(line, points[i]));
        if (!straight && !cp_measure_same_point(points[i], next)) {
            walls->at[walls->count] = points[i];
            walls->loop[walls->count] = walls->loop_count;
            walls->count++;
            loop.count++;
        }
    }
    const CpGeomShape shape = {&walls->at[loop.first], loop.count, 0, false};
    if (loop.count < 3U || cp_geom_box(&shape, &loop.box) != CP_GEOM_OK) {
        walls->count = loop.first;
        return true;
    }
    walls->loops[walls->loop_count] = loop;
    walls->loop_count++;
    return true;
}

static bool read_edge(CpMeasure *m)
{
    cp_geom_shapes_clear(&m->others);
    cp_yard_clear(m);
    for (uint32_t i = 0U; i < m->outline.list.shape_count; ++i) {
        if (!cp_measure_add_shape(&m->others, &m->outline.lines[i])) {
            return false;
        }
    }
    bool good = (bool)(cp_yard_join(m, false) == CP_YARD_FOUND);
    for (uint32_t i = 0U; good && i < m->counted[0].list.shape_count; ++i) {
        good = add_loop(&m->walls, m->counted[0].shapes[i].points, m->counted[0].shapes[i].count);
    }
    return good;
}

/* The two walls have a point in common. Walls beside each other in one loop always have one. */
static bool are_crossed(const CpMeasureWalls *walls, uint32_t one, uint32_t two)
{
    const CpGeomSide first = cp_wall_side(walls, one);
    const CpGeomSide second = cp_wall_side(walls, two);
    if (!cp_measure_boxes_touch(cp_measure_line_box(first), cp_measure_line_box(second))
        || two == cp_wall_after(walls, one) || two == cp_wall_before(walls, one)) {
        return false;
    }
    const int64_t from = cp_geom_side_of(first, second.from);
    const int64_t to = cp_geom_side_of(first, second.to);
    const int64_t start = cp_geom_side_of(second, first.from);
    const int64_t end = cp_geom_side_of(second, first.to);
    return (bool)(!((from > 0 && to > 0) || (from < 0 && to < 0))
                  && !((start > 0 && end > 0) || (start < 0 && end < 0)));
}

/* A later wall has a point in common with this one. The walls are in groups with a box, so that a
 * long edge does not need much time. */
static bool is_wall_crossed(const CpMeasureWalls *walls, uint32_t wall, const CpBoardBox *groups)
{
    const CpBoardBox box = cp_measure_line_box(cp_wall_side(walls, wall));
    bool crossed = false;
    for (uint32_t i = wall + 1U; !crossed && i < walls->count; ++i) {
        if (i % (uint32_t)GROUP == 0U
            && !cp_measure_boxes_touch(box, groups[i / (uint32_t)GROUP])) {
            i += (uint32_t)GROUP - 1U;
        } else {
            crossed = are_crossed(walls, wall, i);
        }
    }
    return crossed;
}

/* The lines of the edge cross or touch, so a place is on the board and in a cutout, or the board
 * has no width there. KiCad refuses such an edge. */
static bool is_edge_crossed(const CpMeasureWalls *walls)
{
    CpBoardBox groups[CP_MEASURE_WALL_CORNERS / GROUP] = {{{0, 0}, {0, 0}}};
    bool crossed = false;
    for (uint32_t i = 0U; i < walls->count; ++i) {
        const CpBoardBox box = cp_measure_line_box(cp_wall_side(walls, i));
        CpBoardBox *group = &groups[i / (uint32_t)GROUP];
        *group = i % (uint32_t)GROUP == 0U ? box : cp_yard_both_boxes(*group, box);
    }
    for (uint32_t i = 0U; !crossed && i < walls->count; ++i) {
        crossed = is_wall_crossed(walls, i, groups);
    }
    return crossed;
}

/* Half of a circle around the end of the line from the other one. */
static bool add_end(CpGeomSide line, double radius, CpGeomShape *outline, CpBoardPoint *points)
{
    const double span = cp_geom_span(line);
    const double x = span > 0.0 ? ((double)line.to.x - (double)line.from.x) / span : 1.0;
    const double y = span > 0.0 ? ((double)line.to.y - (double)line.from.y) / span : 0.0;
    const CpBoardPoint across = {(int32_t)cp_geom_round(-y * radius),
                                 (int32_t)cp_geom_round(x * radius)};
    const CpBoardPoint ahead = {(int32_t)cp_geom_round(x * radius),
                                (int32_t)cp_geom_round(y * radius)};
    const CpBoardPoint back = {-across.x, -across.y};
    const CpGeomArc arc = {cp_measure_moved(line.to, back), cp_measure_moved(line.to, ahead),
                           cp_measure_moved(line.to, across)};
    uint32_t count = 0U;
    const CpGeomStatus status = cp_geom_arc(&arc, &points[outline->count],
                                            (uint32_t)CP_GEOM_ARC_POINTS, &count);
    outline->count += count;
    return (bool)(status == CP_GEOM_OK);
}

/* The hole of a pad without a plating. m->others is free here. */
static bool add_hole(CpMeasure *m, uint32_t pad)
{
    CpMeasureHole hole;
    if (m->index->pads[pad].type != CP_BOARD_PAD_NP_THRU_HOLE || !cp_measure_hole(m, pad, &hole)) {
        return true;
    }
    CpGeomShape outline = {m->other_points, 0U, 0, true};
    const CpGeomSide ahead = {hole.points[0], hole.points[1]};
    const CpGeomSide back = {hole.points[1], hole.points[0]};
    const CpBoardPoint right = {MILLIMETRE, 0};
    const CpGeomSide turned = {cp_measure_moved(hole.points[0], right), hole.points[0]};
    const bool circle = cp_geom_is_point(ahead);
    const uint32_t loop = m->walls.loop_count;
    if (!add_end(ahead, (double)hole.shape.radius, &outline, m->other_points)
        || !add_end(circle ? turned : back, (double)hole.shape.radius, &outline, m->other_points)
        || !add_loop(&m->walls, outline.points, outline.count)) {
        return false;
    }
    if (loop < m->walls.loop_count) {
        m->walls.loops[loop].slot = true;
        m->walls.loops[loop].width = 2 * (int64_t)hole.shape.radius;
    }
    return true;
}

/* ---- The kind of each loop ----------------------------------------------------------- */

static bool loop_has(const CpMeasureWalls *walls, const CpMeasureWallLoop *loop, CpBoardPoint point)
{
    bool inside = false;
    for (uint32_t i = loop->first; i < loop->first + loop->count; ++i) {
        const CpGeomSide wall = cp_wall_side(walls, i);
        const int64_t turn = cp_geom_side_of(wall, point);
        if ((wall.from.y > point.y) != (wall.to.y > point.y)
            && (wall.to.y > wall.from.y ? turn > 0 : turn < 0)) {
            inside = (bool)!inside;
        }
    }
    return inside;
}

/* A loop in an odd number of others is a slot. Put the corners of each loop in an order with the
 * board on the left. */
static void find_slots(CpMeasureWalls *walls, uint32_t edges)
{
    for (uint32_t i = 0U; i < walls->loop_count; ++i) {
        CpMeasureWallLoop *loop = &walls->loops[i];
        const CpBoardPoint point = walls->at[loop->first];
        for (uint32_t k = 0U; i < edges && k < edges; ++k) {
            const bool inside = (bool)(k != i && loop_has(walls, &walls->loops[k], point));
            loop->slot = (bool)(loop->slot != inside);
        }
        const bool left = (bool)(cp_geom_direction(&walls->at[loop->first], loop->count) > 0);
        for (uint32_t k = 0U; left == loop->slot && k < loop->count / 2U; ++k) {
            const uint32_t last = loop->first + loop->count - 1U - k;
            const CpBoardPoint kept = walls->at[loop->first + k];
            walls->at[loop->first + k] = walls->at[last];
            walls->at[last] = kept;
        }
    }
}

/* The width of the strip along this wall that contains the loop. */
static double strip(const CpMeasureWalls *walls, const CpMeasureWallLoop *loop, CpGeomSide wall)
{
    double least = 0.0;
    double most = 0.0;
    for (uint32_t i = loop->first; i < loop->first + loop->count; ++i) {
        const double away = (double)cp_geom_side_of(wall, walls->at[i]);
        least = fmin(least, away);
        most = fmax(most, away);
    }
    return (most - least) / cp_geom_span(wall);
}

static void find_width(const CpMeasureWalls *walls, CpMeasureWallLoop *loop)
{
    const double x = (double)loop->box.max.x - (double)loop->box.min.x;
    const double y = (double)loop->box.max.y - (double)loop->box.min.y;
    double least = fmin(x, y);
    for (uint32_t i = 0U; loop->count <= (uint32_t)LARGE_LOOP && i < loop->count; ++i) {
        least = fmin(least, strip(walls, loop, cp_wall_side(walls, loop->first + i)));
    }
    loop->width = loop->width < INT64_MAX ? loop->width : cp_geom_round(least);
}

/* Compare the slot with the groove width. Only a slot in the edge can have more than one width. */
static void compare_width(const CpMeasureWalls *walls, CpMeasureWallLoop *loop, bool hole)
{
    /* The width between two straight walls is the smallest at the end of one of them. */
    static const double parts[] = {0.001, 0.999};
    bool round = false;
    for (uint32_t i = 0U; i < loop->count; ++i) {
        round = (bool)(round || cp_wall_is_round(walls, loop->first + i));
    }
    loop->narrow = (bool)(loop->width + (round ? (int64_t)ROUND_WIDTH : 0) < walls->groove);
    for (uint32_t i = 0U; !hole && !loop->narrow && !loop->partly && i < loop->count; ++i) {
        const uint32_t wall = loop->first + i;
        for (size_t k = 0U; k < sizeof parts / sizeof parts[0]; ++k) {
            const CpBoardPoint at = cp_geom_at(cp_wall_side(walls, wall), parts[k]);
            loop->partly = (bool)(loop->partly || opening_at(walls, wall, at) + (double)ROUND_WIDTH
                                  < (double)walls->groove);
        }
    }
}

bool cp_wall_read(CpMeasure *m, int64_t groove)
{
    CpMeasureWalls *walls = &m->walls;
    walls->groove = groove;
    walls->closed_partly = false;
    walls->loop_count = 0U;
    walls->count = 0U;
    walls->last = CP_BOARD_NONE;
    if (!cp_measure_edge_known(m) || !m->outline.closed) {
        return false;
    }
    bool good = read_edge(m);
    const uint32_t edges = walls->loop_count;
    if (good && is_edge_crossed(walls)) {
        cp_measure_incomplete(m, "The lines of the board edge cross or touch each other.");
        return false;
    }
    for (uint32_t i = 0U; good && i < m->index->counts.pads; ++i) {
        good = add_hole(m, i);
    }
    if (!good) {
        cp_measure_incomplete(m, "The edge of the board has too many lines.");
        return false;
    }
    find_slots(walls, edges);
    for (uint32_t i = 0U; i < walls->loop_count; ++i) {
        if (walls->loops[i].slot) {
            find_width(walls, &walls->loops[i]);
        }
        if (walls->loops[i].slot && groove > 0) {
            compare_width(walls, &walls->loops[i], (bool)(i >= edges));
        }
    }
    return true;
}

/* ---- Short walls --------------------------------------------------------------------- */

static uint32_t parts_of(CpGeomSide wall, int64_t most)
{
    const double parts = ceil(cp_geom_span(wall) / (double)most);
    return parts > 1.0 ? (uint32_t)parts : 1U;
}

/* Write the pieces of a wall in front of the place end. Return the place of the first one. */
static uint32_t divide(CpMeasureWalls *walls, CpGeomSide wall, uint32_t parts, uint32_t end)
{
    for (uint32_t i = parts; i > 0U; --i) {
        walls->at[end - 1U - (parts - i)] = cp_geom_at(wall, (double)(i - 1U) / (double)parts);
    }
    return end - parts;
}

bool cp_wall_divide(CpMeasureWalls *walls, int64_t most)
{
    double sum = 0.0;
    for (uint32_t i = 0U; i < walls->count; ++i) {
        sum += (double)parts_of(cp_wall_side(walls, i), most);
    }
    if (sum > (double)CP_MEASURE_WALL_CORNERS) {
        return false;
    }
    /* The new places are behind the old ones, so go from the end to the start. */
    uint32_t end = (uint32_t)sum;
    walls->count = end;
    walls->last = CP_BOARD_NONE;
    for (uint32_t i = walls->loop_count; i > 0U; --i) {
        CpMeasureWallLoop *loop = &walls->loops[i - 1U];
        const uint32_t last = end;
        CpBoardPoint next = walls->at[loop->first];
        for (uint32_t k = loop->first + loop->count; k > loop->first; --k) {
            const CpGeomSide wall = {walls->at[k - 1U], next};
            end = divide(walls, wall, parts_of(wall, most), end);
            next = wall.from;
        }
        loop->first = end;
        loop->count = last - end;
        for (uint32_t k = end; k < last; ++k) {
            walls->loop[k] = i - 1U;
        }
    }
    return true;
}
