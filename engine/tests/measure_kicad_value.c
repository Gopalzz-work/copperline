#include "measure_kicad.h"
#include <float.h>
#include <math.h>
#include <string.h>

/* Separate calculations of the values that have a known difference to KiCad. A name of a
 * difference is only valid for a correct value, so a wrong value of Copperline is still a defect.
 *
 * They use only the numbers of the board file and no function of the measurements. Each object is
 * a list of straight lines with a radius. This is exact, but not for an arc and for the ends of
 * the way over an edge: these are many short parts. */

enum {
    LINES = 65536,
    ARC_PARTS = 2048,
    TOLERANCE = 2000,       /* Of a distance, in nanometres. */
    WAY_TOLERANCE = 60000,  /* Of a way over the edge, for its short parts. */
    ITEMS = 256,
    NODES = 1600,
    WALLS = 64,
    PART = 60000            /* The parts of a wall and of a line, at most. */
};

typedef struct {
    double x;
    double y;
} Point;

typedef struct {
    Point from;
    Point to;
    double radius;
} Line;

typedef struct {
    Line list[LINES];
    size_t count;
    bool known; /* False for an object with another shape. */
    bool area;  /* The lines are the edges of areas, and not the middle of a track. */
} Copper;

static Point at_point(CpBoardPoint from)
{
    return (Point){(double)from.x, (double)from.y};
}

static double apart(Point one, Point two)
{
    return hypot(one.x - two.x, one.y - two.y);
}

/* ---- The copper of an object ---------------------------------------------------------------- */

static void add_line(Copper *copper, Point from, Point to, double radius)
{
    if (copper->count >= (size_t)LINES) {
        copper->known = false;
        return;
    }
    copper->list[copper->count] = (Line){from, to, radius};
    copper->count++;
}

static void add_arc(Copper *copper, const CpBoardSegment *track)
{
    const Point one = at_point(track->start);
    const Point mid = at_point(track->mid);
    const Point two = at_point(track->end);
    const double x1 = mid.x - one.x;
    const double y1 = mid.y - one.y;
    const double x2 = two.x - one.x;
    const double y2 = two.y - one.y;
    const double area = 2.0 * (x1 * y2 - y1 * x2);
    const double s1 = x1 * x1 + y1 * y1;
    const double s2 = x2 * x2 + y2 * y2;
    const Point center = {one.x + (y2 * s1 - y1 * s2) / area, one.y + (x1 * s2 - x2 * s1) / area};
    const double radius = apart(one, center);
    const double start = atan2(one.y - center.y, one.x - center.x);
    const double full = 2.0 * acos(-1.0);
    double turn = atan2(two.y - center.y, two.x - center.x) - start;
    /* The middle point is on the left or on the right of the chord. */
    turn = area > 0.0 ? fmod(turn + full, full) : fmod(turn - full, full);
    Point last = one;
    for (int i = 1; i <= (int)ARC_PARTS; ++i) {
        const double angle = start + turn * (double)i / (double)ARC_PARTS;
        const Point next = {center.x + radius * cos(angle), center.y + radius * sin(angle)};
        add_line(copper, last, next, (double)track->width / 2.0);
        last = next;
    }
}

static Point turned(const CpBoardPad *pad, const CpBoardCopper *form, double x, double y)
{
    const double angle = pad->angle * acos(-1.0) / 180.0;
    const Point center = at_point(form->center);
    return (Point){center.x + x * cos(angle) + y * sin(angle),
                   center.y - x * sin(angle) + y * cos(angle)};
}

/* A pad is a rectangle with a radius: also a circle, where the rectangle is one point. */
static void add_pad(Copper *copper, const MkBoard *board, const CpBoardPad *pad)
{
    const CpBoardCopper *form = &board->index.copper[pad->first_copper];
    const double least = fmin((double)form->size.x, (double)form->size.y);
    double radius = 0.0;
    if (form->outline == CP_BOARD_OUTLINE_CIRCLE || form->outline == CP_BOARD_OUTLINE_OVAL) {
        radius = least / 2.0;
    } else if (form->outline == CP_BOARD_OUTLINE_ROUNDRECT && form->chamfer == 0U) {
        radius = least * form->round_ratio;
    } else if (form->outline != CP_BOARD_OUTLINE_RECT) {
        copper->known = false;
        return;
    }
    const double x = (double)form->size.x / 2.0 - radius;
    const double y = (double)form->size.y / 2.0 - radius;
    const Point corners[5] = {turned(pad, form, -x, -y), turned(pad, form, x, -y),
                              turned(pad, form, x, y), turned(pad, form, -x, y),
                              turned(pad, form, -x, -y)};
    for (int i = 0; i < 4; ++i) {
        add_line(copper, corners[i], corners[i + 1], radius);
    }
}

static void add_zone(Copper *copper, const MkBoard *board, const CpBoardZone *zone)
{
    for (uint32_t i = 0U; i < zone->fill_count; ++i) {
        const CpBoardPolygon *fill =
            &board->index.polygons[zone->first_polygon + zone->outline_count + i];
        for (uint32_t k = 0U; k < fill->point_count; ++k) {
            const uint32_t next = k + 1U < fill->point_count ? k + 1U : 0U;
            add_line(copper, at_point(board->index.points[fill->first_point + k]),
                     at_point(board->index.points[fill->first_point + next]), 0.0);
        }
    }
}

static bool read_copper(const MkBoard *board, CpBoardRef ref, Copper *copper)
{
    copper->count = 0U;
    copper->known = true;
    copper->area = (bool)(ref.kind == CP_BOARD_KIND_PAD || ref.kind == CP_BOARD_KIND_ZONE);
    if (ref.kind == CP_BOARD_KIND_TRACK) {
        const CpBoardSegment *track = &board->index.tracks[ref.index];
        if (track->arc) {
            add_arc(copper, track);
        } else {
            add_line(copper, at_point(track->start), at_point(track->end),
                     (double)track->width / 2.0);
        }
    } else if (ref.kind == CP_BOARD_KIND_VIA) {
        const CpBoardVia *via = &board->index.vias[ref.index];
        const Point at = at_point(via->position);
        add_line(copper, at, at, (double)via->size / 2.0);
    } else if (ref.kind == CP_BOARD_KIND_PAD) {
        add_pad(copper, board, &board->index.pads[ref.index]);
    } else if (ref.kind == CP_BOARD_KIND_ZONE) {
        add_zone(copper, board, &board->index.zones[ref.index]);
    }
    return (bool)(copper->known && copper->count > 0U);
}

/* ---- Distances --------------------------------------------------------------------------------- */

static double side_of(Point from, Point to, Point at)
{
    return (to.x - from.x) * (at.y - from.y) - (to.y - from.y) * (at.x - from.x);
}

static bool cross(Point a, Point b, Point c, Point d)
{
    const double one = side_of(a, b, c);
    const double two = side_of(a, b, d);
    const double three = side_of(c, d, a);
    const double four = side_of(c, d, b);
    return (bool)(((one > 0.0 && two < 0.0) || (one < 0.0 && two > 0.0))
                  && ((three > 0.0 && four < 0.0) || (three < 0.0 && four > 0.0)));
}

static Point nearest_on(Point from, Point to, Point at)
{
    const double x = to.x - from.x;
    const double y = to.y - from.y;
    const double square = x * x + y * y;
    const double part = square > 0.0
        ? fmin(1.0, fmax(0.0, ((at.x - from.x) * x + (at.y - from.y) * y) / square)) : 0.0;
    return (Point){from.x + part * x, from.y + part * y};
}

static double line_gap(const Line *one, const Line *two)
{
    double best = fmin(apart(one->from, nearest_on(two->from, two->to, one->from)),
                       apart(one->to, nearest_on(two->from, two->to, one->to)));
    best = fmin(best, apart(two->from, nearest_on(one->from, one->to, two->from)));
    best = fmin(best, apart(two->to, nearest_on(one->from, one->to, two->to)));
    best = cross(one->from, one->to, two->from, two->to) ? 0.0 : best;
    return fmax(0.0, best - one->radius - two->radius);
}

/* The point is in the area: a line to the right crosses its edges an odd number of times. */
static bool is_inside(const Copper *copper, Point at)
{
    bool inside = false;
    for (size_t i = 0U; copper->area && i < copper->count; ++i) {
        const Line *line = &copper->list[i];
        if ((line->from.y > at.y) != (line->to.y > at.y)) {
            const double x = line->from.x + (at.y - line->from.y) / (line->to.y - line->from.y)
                * (line->to.x - line->from.x);
            inside = x > at.x ? !inside : inside;
        }
    }
    return inside;
}

/* The distance between the copper of two objects, seen from above. -1 if it is not known. */
static double object_gap(const MkBoard *board, const CpBoardRef refs[2])
{
    static Copper coppers[2];
    double best = DBL_MAX;
    if (!read_copper(board, refs[0], &coppers[0]) || !read_copper(board, refs[1], &coppers[1])) {
        return -1.0;
    }
    if (is_inside(&coppers[0], coppers[1].list[0].from)
        || is_inside(&coppers[1], coppers[0].list[0].from)) {
        return 0.0;
    }
    for (size_t i = 0U; i < coppers[0].count; ++i) {
        for (size_t k = 0U; k < coppers[1].count; ++k) {
            best = fmin(best, line_gap(&coppers[0].list[i], &coppers[1].list[k]));
        }
    }
    return best;
}

bool mk_gap_agrees(const MkBoard *board, const MkCheck *check)
{
    const double gap = object_gap(board, check->places);
    const bool good = (bool)(gap >= 0.0 && fabs(gap - (double)check->low)
                                               <= (double)TOLERANCE + (double)check->error);
    if (!good) {
        printf("    The separate calculation gives a distance of %.6f mm.\n", gap / 1e6);
    }
    return good;
}

/* ---- The width of the tracks ------------------------------------------------------------------- */

/* The number of groups of pads that tracks with at least this width connect. */
static uint32_t count_groups(const MkBoard *board, const CpBoardNet *net, int64_t width)
{
    const CpBoardRef *items = &board->index.net_items[net->first_item];
    uint32_t numbers[ITEMS];
    uint32_t groups = 0U;
    for (uint32_t i = 0U; i < net->item_count; ++i) {
        numbers[i] = i;
    }
    for (uint32_t i = 0U; i < net->item_count * net->item_count; ++i) {
        const uint32_t places[2] = {i / net->item_count, i % net->item_count};
        const CpBoardRef refs[2] = {items[places[0]], items[places[1]]};
        CpBoardFacts facts[2];
        bool wide = (bool)(places[0] < places[1]);
        for (int k = 0; k < 2; ++k) {
            wide = (bool)(wide && cp_board_facts(&board->index, refs[k], &facts[k])
                          && (refs[k].kind != CP_BOARD_KIND_TRACK
                              || board->index.tracks[refs[k].index].width >= width));
        }
        if (!wide || numbers[places[0]] == numbers[places[1]]
            || !cp_board_layer_overlap(facts[0].layers, facts[1].layers)
            || fabs(object_gap(board, refs)) > 0.0) {
            continue;
        }
        const uint32_t old = numbers[places[1]];
        for (uint32_t k = 0U; k < net->item_count; ++k) {
            numbers[k] = numbers[k] == old ? numbers[places[0]] : numbers[k];
        }
    }
    for (uint32_t i = 0U; i < net->pad_count; ++i) {
        bool first = true;
        for (uint32_t k = 0U; k < i; ++k) {
            first = (bool)(first && numbers[i] != numbers[k]);
        }
        groups += first ? 1U : 0U;
    }
    return groups;
}

bool mk_width_agrees(const MkBoard *board, const MkCheck *check)
{
    const CpBoardNet *net = &board->index.nets[check->nets[0]];
    if (net->item_count > (uint32_t)ITEMS || net->pad_count < 2U) {
        return false;
    }
    const uint32_t groups = count_groups(board, net, check->low);
    return (bool)(groups == count_groups(board, net, 0)
                  && groups < count_groups(board, net, check->low + 1));
}

/* ---- The way over the edge ---------------------------------------------------------------------- */

/* The walls of the slots and of the outer edge, and the points of a way. A way goes in straight
 * lines from point to point on one face, and straight over a wall from a point of one face to a
 * point of the other one. cost and done have first the points of the top, and then the same ones of
 * the bottom. */
typedef struct {
    Line walls[WALLS];
    size_t wall_count;
    Point points[NODES];
    uint64_t on[NODES]; /* The walls of the point, one bit for each. */
    size_t count;
    double cost[2 * NODES];
    bool done[2 * NODES];
} Ways;

static void add_wall(Ways *ways, Point from, Point to)
{
    if (ways->wall_count < (size_t)WALLS) {
        ways->walls[ways->wall_count] = (Line){from, to, 0.0};
        ways->wall_count++;
    }
}

/* The lines and rectangles of the slots near the two objects. The outer edge is around all of them,
 * and it is too far away for a short way. */
static void read_walls(const MkBoard *board, CpBoardBox near, Ways *ways)
{
    const CpBoardLayer edge = cp_board_layer_find(&board->index, "Edge.Cuts");
    ways->wall_count = 0U;
    for (uint32_t i = 0U; i < board->index.counts.shapes; ++i) {
        const CpBoardShape *shape = &board->index.shapes[i];
        const CpBoardPoint *points = &board->index.points[shape->first_point];
        const bool rect = (bool)(shape->kind == CP_BOARD_SHAPE_RECT);
        if (shape->layer != edge || shape->point_count < 2U
            || (!rect && shape->kind != CP_BOARD_SHAPE_LINE)
            || shape->box.max.x < near.min.x || shape->box.min.x > near.max.x
            || shape->box.max.y < near.min.y || shape->box.min.y > near.max.y
            || (shape->box.min.x <= near.min.x && shape->box.max.x >= near.max.x
                && shape->box.min.y <= near.min.y && shape->box.max.y >= near.max.y)) {
            continue;
        }
        const Point one = at_point(points[0]);
        const Point two = at_point(points[rect ? 2 : 1]);
        if (!rect) {
            add_wall(ways, one, two);
            continue;
        }
        add_wall(ways, one, (Point){two.x, one.y});
        add_wall(ways, (Point){two.x, one.y}, two);
        add_wall(ways, two, (Point){one.x, two.y});
        add_wall(ways, (Point){one.x, two.y}, one);
    }
}

/* Points along all walls. The corners are exact. */
static void add_points(Ways *ways)
{
    ways->count = 0U;
    for (size_t i = 0U; i < ways->wall_count; ++i) {
        const Line *wall = &ways->walls[i];
        const double parts = ceil(apart(wall->from, wall->to) / (double)PART);
        for (double k = 0.0; k < parts && ways->count < (size_t)NODES; k += 1.0) {
            ways->points[ways->count] = (Point){
                wall->from.x + (wall->to.x - wall->from.x) * k / parts,
                wall->from.y + (wall->to.y - wall->from.y) * k / parts};
            ways->count++;
        }
    }
}

/* Find the walls of each point. A corner is on two walls. */
static void find_walls(Ways *ways)
{
    for (size_t i = 0U; i < ways->count; ++i) {
        ways->on[i] = 0U;
        for (size_t k = 0U; k < ways->wall_count; ++k) {
            const Point near = nearest_on(ways->walls[k].from, ways->walls[k].to, ways->points[i]);
            ways->on[i] |= apart(near, ways->points[i]) < 1.0 ? 1ULL << k : 0U;
        }
    }
}

/* No wall is between the two points. Points of a wall are not behind it. The middle point of the
 * line must not be in a slot, so a line from wall to wall of one slot is not free. */
static bool is_free(const Ways *ways, Point from, Point to)
{
    const Point middle = {(from.x + to.x) / 2.0, (from.y + to.y) / 2.0};
    size_t right = 0U;
    for (size_t i = 0U; i < ways->wall_count; ++i) {
        const Line *wall = &ways->walls[i];
        if (cross(from, to, wall->from, wall->to)
            && apart(from, nearest_on(wall->from, wall->to, from)) > 1.0
            && apart(to, nearest_on(wall->from, wall->to, to)) > 1.0) {
            return false;
        }
        const bool spans = (bool)((wall->from.y > middle.y) != (wall->to.y > middle.y));
        const double x = spans ? wall->from.x + (middle.y - wall->from.y)
                / (wall->to.y - wall->from.y) * (wall->to.x - wall->from.x) : 0.0;
        right += spans && x > middle.x ? 1U : 0U;
        if (apart(middle, nearest_on(wall->from, wall->to, middle)) <= 1.0) {
            return true; /* Along the wall. */
        }
    }
    return (bool)(right % 2U == 0U);
}

/* The shortest straight way from the copper to a point, or a very large one. */
static double from_copper(const Ways *ways, const Copper *copper, Point to)
{
    double best = DBL_MAX;
    for (size_t i = 0U; i < copper->count; ++i) {
        const Line *line = &copper->list[i];
        const double parts = fmax(1.0, ceil(apart(line->from, line->to) / (double)PART));
        for (double k = -1.0; k <= parts; k += 1.0) {
            const Point at = k < 0.0 ? nearest_on(line->from, line->to, to)
                : (Point){line->from.x + (line->to.x - line->from.x) * k / parts,
                          line->from.y + (line->to.y - line->from.y) * k / parts};
            const double length = fmax(0.0, apart(at, to) - line->radius);
            best = length < best && is_free(ways, at, to) ? length : best;
        }
    }
    return best;
}

/* The point with the shortest way that is not done, or the number of all points. */
static size_t next_point(const Ways *ways)
{
    size_t best = 2U * ways->count;
    for (size_t i = 0U; i < 2U * ways->count; ++i) {
        if (!ways->done[i] && ways->cost[i] < DBL_MAX
            && (best == 2U * ways->count || ways->cost[i] < ways->cost[best])) {
            best = i;
        }
    }
    return best;
}

/* The shortest way from one object on a face to the other object on a face (0 or 1). */
static double shortest(Ways *ways, const Copper coppers[2], const size_t faces[2], double thickness)
{
    double best = DBL_MAX;
    const size_t count = ways->count;
    for (size_t i = 0U; i < 2U * count; ++i) {
        ways->done[i] = false;
        ways->cost[i] = i / count == faces[0]
            ? from_copper(ways, &coppers[0], ways->points[i % count]) : DBL_MAX;
    }
    for (size_t i = next_point(ways); i < 2U * count && ways->cost[i] < best; i = next_point(ways)) {
        const Point at = ways->points[i % count];
        const size_t face = i / count;
        ways->done[i] = true;
        if (face == faces[1]) {
            const double rest = from_copper(ways, &coppers[1], at);
            best = rest < DBL_MAX ? fmin(best, ways->cost[i] + rest) : best;
        }
        for (size_t k = 0U; k < count; ++k) {
            const size_t next = face * count + k;
            const size_t through = (1U - face) * count + k;
            const double length = apart(at, ways->points[k]);
            if (ways->cost[i] + length < ways->cost[next] && is_free(ways, at, ways->points[k])) {
                ways->cost[next] = ways->cost[i] + length;
            }
            if ((ways->on[i % count] & ways->on[k]) != 0U) {
                ways->cost[through] = fmin(ways->cost[through],
                                           ways->cost[i] + hypot(length, thickness));
            }
        }
    }
    return best;
}

bool mk_edge_agrees(const MkBoard *board, const MkCheck *check, double thickness)
{
    static Copper coppers[2];
    static Ways ways;
    CpBoardFacts facts[2];
    double best = DBL_MAX;
    for (int i = 0; i < 2; ++i) {
        if (!cp_board_facts(&board->index, check->places[i], &facts[i])
            || !read_copper(board, check->places[i], &coppers[i])) {
            return false;
        }
    }
    const CpBoardBox near = {
        {(facts[0].box.min.x < facts[1].box.min.x ? facts[0].box.min.x : facts[1].box.min.x) - 1000000,
         (facts[0].box.min.y < facts[1].box.min.y ? facts[0].box.min.y : facts[1].box.min.y) - 1000000},
        {(facts[0].box.max.x > facts[1].box.max.x ? facts[0].box.max.x : facts[1].box.max.x) + 1000000,
         (facts[0].box.max.y > facts[1].box.max.y ? facts[0].box.max.y : facts[1].box.max.y) + 1000000}};
    read_walls(board, near, &ways);
    add_points(&ways);
    find_walls(&ways);
    for (size_t i = 0U; i < 4U; ++i) {
        const size_t faces[2] = {i / 2U, i % 2U};
        const CpBoardLayer layers[2] = {
            faces[0] == 0U ? (CpBoardLayer)0 : (CpBoardLayer)(board->index.copper_count - 1U),
            faces[1] == 0U ? (CpBoardLayer)0 : (CpBoardLayer)(board->index.copper_count - 1U)};
        if (cp_board_layer_has(facts[0].layers, layers[0])
            && cp_board_layer_has(facts[1].layers, layers[1]) && ways.count > 0U) {
            best = fmin(best, shortest(&ways, coppers, faces, thickness));
        }
    }
    const bool good = (bool)(fabs(best - (double)check->low)
                             <= (double)WAY_TOLERANCE + (double)check->error);
    if (!good) {
        printf("    The separate calculation gives a way of %.6f mm.\n", best / 1e6);
    }
    return good;
}
