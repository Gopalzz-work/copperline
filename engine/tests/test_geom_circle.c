/* The neck of random copper against a second calculation with a grid.
 *
 * Each cell of the grid has its distance to the nearest edge. So a circle can move
 * from cell to cell where this distance is not smaller than its radius. The grid has
 * an error of a half cell diagonal, and the test permits it:
 *   - A circle that is this much smaller than the result must have a way.
 *   - A circle that is this much larger must have no way that starts and ends with
 *     its center at the two positions. The result can be smaller than the largest
 *     circle that only covers them: see CpGeomNeck. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "../src/geom_net.h"
#include "geom_testing.h"

enum {
    MM = 1000000,
    CELL = 100000,
    CELLS = 200,
    PLACES = CELLS * CELLS,
    CORNERS_MIN = 3,
    CORNERS_MAX = 14,
    AREAS = 300,
    QUERIES = 4,
    TRIES = 200
};

static const double none = -1.0;

static CpBoardPoint corners[CORNERS_MAX];
static uint32_t corner_count = 0U;
static double clear_way[PLACES];
static bool seen[PLACES];
static int32_t waiting[PLACES];
static uint32_t state = 1U;

static int32_t pick(int32_t low, int32_t high)
{
    state = state * 1664525U + 1013904223U;
    return low + (int32_t)((state >> 8U) % (uint32_t)(high - low + 1));
}

/* A star with long and short rays has narrow places near its middle. */
static void make_star(void)
{
    static const double turn = 6.28318530717958647692;
    const int32_t steps = 720;
    const CpBoardPoint middle = {CELLS / 2 * CELL, CELLS / 2 * CELL};
    corner_count = (uint32_t)pick(CORNERS_MIN, CORNERS_MAX);
    for (uint32_t i = 0U; i < corner_count; ++i) {
        const int32_t low = steps * (int32_t)i / (int32_t)corner_count;
        const int32_t high = steps * (int32_t)(i + 1U) / (int32_t)corner_count;
        const double angle = turn * (double)pick(low, high - 1) / (double)steps;
        const double length = (double)(pick(0, 1) == 0 ? pick(300, 2000) : pick(2000, 9500)) * 1e3;
        corners[i].x = middle.x + (int32_t)lround(length * cos(angle));
        corners[i].y = middle.y + (int32_t)lround(length * sin(angle));
    }
}

/* The distance to the nearest edge, or a negative number outside. */
static double room_at(double x, double y)
{
    double least = 1e30;
    bool inside = false;
    for (uint32_t i = 0U; i < corner_count; ++i) {
        const CpBoardPoint from = corners[i];
        const CpBoardPoint to = corners[(i + 1U) % corner_count];
        const double dx = (double)(to.x - from.x);
        const double dy = (double)(to.y - from.y);
        const double px = x - (double)from.x;
        const double py = y - (double)from.y;
        const double part = fmin(fmax((px * dx + py * dy) / (dx * dx + dy * dy), 0.0), 1.0);
        least = fmin(least, hypot(px - part * dx, py - part * dy));
        if ((from.y > y) != (to.y > y) && px < dx * py / dy) {
            inside = !inside;
        }
    }
    return inside ? least : none;
}

static double middle_of(int32_t cell)
{
    return ((double)cell + 0.5) * (double)CELL;
}

static double distance_to(int32_t place, CpBoardPoint point)
{
    return hypot(middle_of(place % CELLS) - (double)point.x,
                 middle_of(place / CELLS) - (double)point.y);
}

/* A circle has a way from the first point to the second one. Its center starts and
 * ends not farther than far from them. */
static bool has_way(CpBoardPoint first, CpBoardPoint second, double radius, double far)
{
    static const int32_t steps[4] = {1, -1, CELLS, -CELLS};
    uint32_t count = 0U;
    for (int32_t i = 0; i < PLACES; ++i) {
        seen[i] = (bool)(clear_way[i] >= radius && distance_to(i, first) <= far);
        if (seen[i]) {
            waiting[count] = i;
            count++;
        }
    }
    for (uint32_t i = 0U; i < count; ++i) {
        const int32_t place = waiting[i];
        if (distance_to(place, second) <= far) {
            return true;
        }
        for (int j = 0; j < 4; ++j) {
            const int32_t next = place + steps[j];
            /* The cells at the edge of the grid are outside of the copper. */
            if (next >= 0 && next < PLACES && !seen[next] && clear_way[next] >= radius) {
                seen[next] = true;
                waiting[count] = next;
                count++;
            }
        }
    }
    return false;
}

/* A point in the copper. Many of them are near a corner. */
static bool pick_point(CpBoardPoint *point)
{
    for (int i = 0; i < TRIES; ++i) {
        const CpBoardPoint corner = corners[pick(0, (int32_t)corner_count - 1)];
        const int32_t far = pick(0, 1) == 0 ? MM / 2 : 4 * MM;
        point->x = corner.x + pick(-far, far);
        point->y = corner.y + pick(-far, far);
        if (room_at((double)point->x, (double)point->y) > 0.0) {
            return true;
        }
    }
    return false;
}

static int64_t compare_neck(uint32_t area, CpBoardPoint first, CpBoardPoint second)
{
    static const double cell_error = 0.71 * (double)CELL;
    const CpGeomPort from = {.at = first, .layer = 0U};
    const CpGeomPort to = {.at = second, .layer = 0U};
    const CpGeomEnds ends = {&from, 1U, &to, 1U};
    CpGeomNeck neck = {.width = -1};
    const CpGeomStatus status = cp_geom_neck(&board.net, &ends, &neck);
    const double radius = 0.5 * (double)neck.width;
    const bool good = (bool)(status == CP_GEOM_OK && neck.width > 0);
    const bool narrow = (bool)(radius <= 2.0 * cell_error
        || has_way(from.at, to.at, radius - 2.0 * cell_error, radius + 2.0 * cell_error));
    const bool wide = has_way(from.at, to.at, radius + cell_error, cell_error);
    CHECK(good, "random copper has a neck");
    CHECK(narrow, "the circle can move");
    CHECK(!wide, "no larger circle starts at the position");
    if (!good || !narrow || wide) {
        printf("  area %u, from %d %d to %d %d: %lld\n", (unsigned)area, (int)from.at.x,
               (int)from.at.y, (int)to.at.x, (int)to.at.y, (long long)neck.width);
    }
    return neck.width;
}

/* The mesh and the grid of the star with this number. */
static void start_area(uint32_t area)
{
    state = area * 7919U;
    make_star();
    const CpGeomShape shape = {corners, corner_count, 0, true};
    for (int32_t i = 0; i < PLACES; ++i) {
        clear_way[i] = room_at(middle_of(i % CELLS), middle_of(i / CELLS));
    }
    board_reset();
    CHECK(board_layer(&shape, 1U) == CP_GEOM_OK && board_net() == CP_GEOM_OK, "random copper");
}

/* Stars where a fault in the way of the center gave a much smaller circle. The grid
 * confirms that the circle can move. */
static void test_known_stars(void)
{
    static const struct {
        uint32_t area;
        CpBoardPoint from;
        CpBoardPoint to;
        int64_t width;
    } cases[] = {
        /* The nearest point on the edge is rounded: the direction was not exact. */
        {148U, {9537425, 10537380}, {9666431, 12147222}, 869046},
        {9081U, {9159807, 10345832}, {8789672, 10198557}, 3687825},
        /* The nearest edges are opposite, and the copper gets wider behind. */
        {9974U, {8088602, 8216289}, {10390857, 9938642}, 2835577},
        {16806U, {8765723, 10322762}, {10299480, 9881434}, 1834977}
    };
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        start_area(cases[i].area);
        const int64_t width = compare_neck(cases[i].area, cases[i].from, cases[i].to);
        CHECK(width >= cases[i].width - cases[i].width / 100, "the circle of a known star");
    }
}

/* A triangle without an area has no inside, so a search can stop there. A point on an edge must divide the two
 * triangles beside the edge. */
static void check_mesh(void)
{
    const CpGeomMesh *mesh = &board.layers[0];
    unsigned flat = 0U;
    for (uint32_t i = 0U; i < mesh->triangle_count; ++i) {
        const CpGeomTriangle *triangle = &mesh->triangles[i];
        const CpBoardPoint a = mesh->vertices[triangle->vertex[0]].at;
        const CpBoardPoint b = mesh->vertices[triangle->vertex[1]].at;
        const CpBoardPoint c = mesh->vertices[triangle->vertex[2]].at;
        flat += ((int64_t)b.x - a.x) * ((int64_t)c.y - a.y) - ((int64_t)b.y - a.y) * ((int64_t)c.x - a.x) > 0 ? 0U : 1U;
    }
    CHECK(flat == 0U, "each triangle has an area");
}

/* The circle around its center touches the nearest edge. */
static double worst_circle(void)
{
    const CpGeomMesh *mesh = &board.layers[0];
    double worst = 0.0;
    for (int i = 0; i < 60; ++i) {
        CpBoardPoint point;
        int32_t part = 0;
        if (!pick_point(&point) || cp_geom_part_at(mesh, point, &part) != CP_GEOM_OK || part <= 0) {
            continue;
        }
        const CpGeomCircle circle = cp_geom_circle_at(mesh, mesh->last, point, 1e9);
        const double room = room_at((double)circle.center.x, (double)circle.center.y);
        worst = fmax(worst, 0.5 * circle.width - room);
    }
    return worst;
}

/* The mesh has the foot of a corner on an edge only if no end of the triangle is between them. More feet are more places
 * at which a way starts or turns, and the circle on it can be too small. The number of the points is that of the correct
 * mesh. A computer can round some feet in another way, so a small difference is permitted. */
static void test_meshes(void)
{
    static const uint32_t expected = 5672U;
    double worst = 0.0;
    uint32_t points = 0U;
    for (uint32_t area = 1U; area <= (uint32_t)AREAS; ++area) {
        start_area(area);
        check_mesh();
        points += board.layers[0].vertex_count;
        worst = fmax(worst, worst_circle());
    }
    CHECK(worst <= 2.0, "the circle is in the copper");
    CHECK(points >= expected - expected / 100U && points <= expected + expected / 100U, "the number of points");
    if (points != expected) {
        printf("  %u points in place of %u\n", (unsigned)points, (unsigned)expected);
    }
}

void test_moving_circle(void)
{
    test_known_stars();
    test_meshes();
    for (uint32_t area = 1U; area <= (uint32_t)AREAS; ++area) {
        start_area(area);
        for (int i = 0; i < QUERIES; ++i) {
            CpBoardPoint from;
            CpBoardPoint to;
            if (pick_point(&from) && pick_point(&to)) {
                (void)compare_neck(area, from, to);
            }
        }
    }
}
