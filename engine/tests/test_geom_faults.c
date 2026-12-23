/* Properties for faults that were found and corrected during the work on #58.
 * docs/agents/regression-properties/geom.md has one row for each of them. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "geom_testing.h"

enum {
    UM = 1000,
    MM = 1000000,
    CLUTTER = 60,
    CLUTTER_POINTS = 12,
    /* Number 249 found an edge that moved by 1.2 um. */
    CLUTTER_FIRST = 201,
    CLUTTER_LAST = 250,
    SAMPLES = 40,
    FAN_POINTS = 700,
    /* More than 64, because 64 shapes hid a crossed outline. */
    HIDING = 70,
    LOOSE_CORNERS = 40,
    TOOTH_POINTS = 320,
    TEETH_POINTS = 32 * TOOTH_POINTS
};

static CpBoardPoint points[CLUTTER][CLUTTER_POINTS];
static CpBoardPoint fan[FAN_POINTS];
static CpGeomShape shapes[CLUTTER];
static uint32_t state = 1U;

static int32_t pick(int32_t low, int32_t high)
{
    state = state * 1664525U + 1013904223U;
    return low + (int32_t)((state >> 4U) % (uint32_t)(high - low + 1));
}

/* A point at a length and a direction of index / 64 of a turn. */
static CpBoardPoint around(CpBoardPoint center, double length, int32_t index)
{
    static const double turn = 6.28318530717958647692;
    double angle = turn * (double)index / 64.0;
    CpBoardPoint point = {center.x + (int32_t)lround(length * cos(angle)),
                          center.y + (int32_t)lround(length * sin(angle))};
    return point;
}

/* ---- Outlines that cross ----------------------------------------------- */

/* An area that an outline goes around in the wrong direction must give
 * CP_GEOM_CROSSED, also when other copper covers it. The sizes of the two areas
 * change: when they are equal, the complete outline has the area 0. */
static void test_crossed(void)
{
    static const CpBoardPoint cover_points[4] = {
        {-9 * MM, -9 * MM}, {9 * MM, -9 * MM}, {9 * MM, 9 * MM}, {-9 * MM, 9 * MM}};
    static const CpBoardPoint corner_points[6] = {
        {-9 * MM, -9 * MM}, {9 * MM, -9 * MM}, {9 * MM, 9 * MM}, {-MM, 9 * MM},
        {-MM, 8 * MM}, {-9 * MM, 8 * MM}};
    const CpGeomShape covers[3] = {
        {cover_points, 4U, 0, true}, {cover_points, 4U, MM, true}, {corner_points, 6U, 0, true}};
    for (int32_t size = 1; size <= 5; ++size) {
        const CpBoardPoint bow_points[4] = {
            {-3 * MM, -3 * MM}, {size * MM, size * MM}, {size * MM, -size * MM},
            {-3 * MM, 3 * MM}};
        const CpGeomShape bow = {bow_points, 4U, 0, true};
        board_reset();
        CHECK(board_layer(&bow, 1U) == CP_GEOM_CROSSED, "a crossed outline alone");
        for (int i = 0; i < 3; ++i) {
            const CpGeomShape first[2] = {covers[i], bow};
            const CpGeomShape last[2] = {bow, covers[i]};
            board_reset();
            CHECK(board_layer(first, 2U) == CP_GEOM_CROSSED, "a crossed outline on copper");
            board_reset();
            CHECK(board_layer(last, 2U) == CP_GEOM_CROSSED, "copper on a crossed outline");
        }
    }
    /* The same corners in an order that does not cross. */
    const CpBoardPoint simple_points[4] = {
        {-3 * MM, -3 * MM}, {2 * MM, -2 * MM}, {2 * MM, 2 * MM}, {-3 * MM, 3 * MM}};
    const CpGeomShape simple[2] = {{simple_points, 4U, 0, true}, covers[2]};
    board_reset();
    CHECK(board_layer(simple, 2U) == CP_GEOM_OK, "an outline that does not cross");
}

/* No number of other shapes on the wrong area can hide it. The shapes have no inner
 * corner, or the first one of them has one. */
static void test_hidden_crossing(void)
{
    static const CpBoardPoint bow_points[4] = {
        {-2 * MM, -MM}, {6 * MM, 3 * MM}, {6 * MM, -3 * MM}, {-2 * MM, MM}};
    static const CpBoardPoint corner_points[5] = {
        {-6 * MM, -5 * MM}, {MM, -5 * MM}, {MM, 5 * MM}, {-5 * MM, 5 * MM}, {-5500 * UM, 0}};
    static CpBoardPoint squares[HIDING][4];
    static CpGeomShape list[HIDING + 1];
    for (int32_t i = 0; i < HIDING; ++i) {
        const int32_t size = 3 * MM - 1000 * i;
        const CpBoardPoint square[4] = {
            {-2 * MM - size, -size}, {-2 * MM + size, -size}, {-2 * MM + size, size},
            {-2 * MM - size, size}};
        memcpy(squares[i], square, sizeof square);
        list[i + 1].points = squares[i];
        list[i + 1].count = 4U;
        list[i + 1].filled = true;
    }
    list[0].points = bow_points;
    list[0].count = 4U;
    list[0].filled = true;
    for (uint32_t count = 1U; count <= (uint32_t)HIDING; ++count) {
        board_reset();
        CHECK(board_layer(list, count) == CP_GEOM_CROSSED, "a hidden crossing");
    }
    list[1].points = corner_points;
    list[1].count = 5U;
    for (uint32_t count = 1U; count <= (uint32_t)HIDING; ++count) {
        board_reset();
        CHECK(board_layer(list, count) == CP_GEOM_CROSSED, "a crossing below an inner corner");
    }
}

/* A zone with many long and thin teeth. Each long line goes through hundreds of
 * triangles between the points of two teeth. The work must grow with the number of
 * these triangles, not with its third power: 5,000 points needed 3 s. */
static void test_teeth(void)
{
    static CpBoardPoint teeth[TEETH_POINTS + 2];
    int64_t twice = 0;
    for (int32_t i = 0; i < TEETH_POINTS; ++i) {
        teeth[i].x = 40 * UM * i;
        teeth[i].y = MM + 500 * UM * (i % TOOTH_POINTS);
    }
    teeth[TEETH_POINTS].x = 40 * UM * (TEETH_POINTS - 1);
    const uint32_t count = (uint32_t)TEETH_POINTS + 2U;
    for (uint32_t i = 0U; i < count; ++i) {
        const CpBoardPoint next = teeth[(i + 1U) % count];
        twice += (int64_t)teeth[i].x * next.y - (int64_t)next.x * teeth[i].y;
    }
    const CpGeomShape zone = {teeth, count, 0, true};
    board_reset();
    const clock_t start = clock();
    CHECK(board_layer(&zone, 1U) == CP_GEOM_OK, "a zone with thin teeth");
    CHECK((double)(clock() - start) < 10.0 * (double)CLOCKS_PER_SEC, "the time for thin teeth");
    /* The edges have a length of 10 m, and a point on an edge is rounded. */
    const int64_t more = board.layers[0].area + twice / 2;
    CHECK(more <= INT64_C(10000000000) && more >= -INT64_C(10000000000),
          "the area of thin teeth");
}

/* Corners without copper are close to a long line. Some of them then have only one
 * neighbour on their side of the line. The outline must stay complete. */
static void test_corners_beside_line(void)
{
    static CpBoardPoint corners[LOOSE_CORNERS][3];
    static CpGeomShape loose[LOOSE_CORNERS + 1];
    const CpBoardPoint strip[4] = {
        {-10 * MM, 0}, {10 * MM, 0}, {10 * MM, -MM}, {-10 * MM, -MM}};
    for (uint32_t seed = 1U; seed <= 200U; ++seed) {
        state = seed * 7919U;
        for (int32_t i = 0; i < LOOSE_CORNERS; ++i) {
            const CpBoardPoint corner = {pick(-9 * MM, 9 * MM), pick(-3 * MM, 3 * MM)};
            for (int32_t j = 0; j < 3; ++j) {
                corners[i][j] = corner;
            }
            loose[i].points = corners[i];
            loose[i].count = 3U;
            loose[i].filled = true;
        }
        loose[LOOSE_CORNERS].points = strip;
        loose[LOOSE_CORNERS].count = 4U;
        loose[LOOSE_CORNERS].filled = true;
        board_reset();
        CHECK(board_layer(loose, (uint32_t)LOOSE_CORNERS + 1U) == CP_GEOM_OK
            && board.layers[0].piece_count == 1U && board.layers[0].hole_count == 0U
            && board.layers[0].area == (int64_t)20 * MM * MM, "corners beside a line");
    }
}

/* ---- Straight copper -------------------------------------------------------- */

/* A straight track between two vias has no corner. Its width must limit the way,
 * for each direction, width and position of the vias. */
static void test_straight_track(void)
{
    static const CpBoardPoint start = {0, 0};
    for (int32_t i = 0; i < 64; ++i) {
        const int32_t width = 100 * UM + 17 * UM * i;
        const CpBoardPoint line[2] = {start, around(start, 6.0 * MM, i)};
        const CpBoardPoint near[1] = {around(start, 1.0 * MM * (i % 3), i)};
        const CpGeomShape wide[2] = {
            {near, 1U, 2 * MM, false}, {&line[1], 1U, 2 * MM, false}};
        const CpGeomShape track = {line, 2U, width / 2, false};
        const CpGeomPort from = {.at = near[0]};
        const CpGeomPort to = {.at = line[1]};
        const CpGeomEnds ends = {&from, 1U, &to, 1U};
        CpGeomNeck neck = {.width = -1};
        board_reset();
        CHECK(board_layer(wide, 2U) == CP_GEOM_OK && board_layer(&track, 1U) == CP_GEOM_OK,
              "two pads and a track on another layer");
        board_link(near[0], 3U, i % 2 == 0 ? INT32_MAX : 2 * MM);
        board_link(line[1], 3U, INT32_MAX);
        CHECK(board_net() == CP_GEOM_OK
            && cp_geom_neck(&board.net, &ends, &neck) == CP_GEOM_OK, "a way through both vias");
        CHECK(neck.width <= width + 4 && neck.width >= width - 4
            && neck.layer == 1U && neck.link == -1,
            "the width of the track limits the way");
    }
}

/* ---- Edges ------------------------------------------------------------------ */

/* A line on the edge of the copper is on the copper, in both directions. */
static void test_line_on_edge(void)
{
    static const CpBoardPoint center = {MM, -2 * MM};
    CpBoardPoint corners[16];
    CpGeomCover cover = {.openings = NULL, .capacity = 0U};
    for (int32_t i = 0; i < 16; ++i) {
        corners[i] = around(center, i % 2 == 0 ? 5.0 * MM : 3.0 * MM, 4 * i);
    }
    const CpGeomShape star = {corners, 16U, 0, true};
    board_reset();
    CHECK(board_layer(&star, 1U) == CP_GEOM_OK, "a star");
    for (int32_t i = 0; i < 16; ++i) {
        const CpBoardPoint ahead[2] = {corners[i], corners[(i + 1) % 16]};
        const CpBoardPoint back[2] = {ahead[1], ahead[0]};
        CHECK(cp_geom_cover(&board.layers[0], ahead, 2U, &cover) == CP_GEOM_OK
            && cover.count == 0U, "along an edge");
        CHECK(cp_geom_cover(&board.layers[0], back, 2U, &cover) == CP_GEOM_OK
            && cover.count == 0U, "back along an edge");
    }
}

/* Two areas with a common sloping edge that has more corners on one side. The
 * corners are rounded, and the gaps between the areas are no gaps on a board. */
static void test_common_edge(void)
{
    for (int32_t i = 0; i < 40; ++i) {
        const CpBoardPoint low = {pick(-MM, MM), -5 * MM};
        const CpBoardPoint high = {pick(-MM, MM), 5 * MM + pick(0, UM)};
        CpBoardPoint left[12] = {{-9 * MM, -5 * MM}, low};
        for (int32_t j = 1; j <= 8; ++j) {
            left[j + 1].x = low.x + (int32_t)((int64_t)(high.x - low.x) * j / 9);
            left[j + 1].y = low.y + (int32_t)((int64_t)(high.y - low.y) * j / 9);
        }
        left[10] = high;
        left[11].x = -9 * MM;
        left[11].y = 5 * MM;
        const CpBoardPoint right[4] = {low, {9 * MM, -5 * MM}, {9 * MM, 5 * MM}, high};
        const CpGeomShape both[2] = {{left, 12U, 0, true}, {right, 4U, 0, true}};
        board_reset();
        CHECK(board_layer(both, 2U) == CP_GEOM_OK && board.layers[0].piece_count == 1U
            && board.layers[0].hole_count == 0U, "two areas with a common edge are one");
    }
}

/* A gap with many lines in it consists of gaps that are as thin as a rounding error.
 * All of them together are no rounding error, so the gap must stay. Each line is
 * shorter than the line below it, so each triangle has its longest side below. */
static void test_divided_gap(void)
{
    enum { GAP_LINES = 19 };
    static CpBoardPoint lines[GAP_LINES][3];
    CpGeomShape list[GAP_LINES + 2];
    const CpBoardPoint low[4] = {{0, -MM}, {9 * MM, -MM}, {9 * MM, 0}, {0, 0}};
    for (int32_t step = 1; step <= 3; ++step) {
        const int32_t gap = step * (GAP_LINES + 1);
        const CpBoardPoint high[4] = {{0, gap}, {9 * MM, gap}, {9 * MM, MM}, {0, MM}};
        const CpGeomShape first = {low, 4U, 0, true};
        const CpGeomShape second = {high, 4U, 0, true};
        list[0] = first;
        list[1] = second;
        for (int32_t i = 0; i < GAP_LINES; ++i) {
            const CpGeomShape line = {lines[i], 3U, 0, true};
            lines[i][0].x = MM / 10 * (i + 1);
            lines[i][1].x = 9 * MM - lines[i][0].x;
            lines[i][2].x = lines[i][1].x;
            lines[i][0].y = step * (i + 1);
            lines[i][1].y = lines[i][0].y;
            lines[i][2].y = lines[i][0].y;
            list[i + 2] = line;
        }
        board_reset();
        CHECK(board_layer(list, (uint32_t)GAP_LINES + 2U) == CP_GEOM_OK, "lines in a gap");
        CHECK(gap <= CP_GEOM_GRID_ERROR_NM || board.layers[0].piece_count == 2U,
            "a gap with lines in it");
    }
}

/* ---- Copper at a port ------------------------------------------------------- */

/* The neck between two ports on one mesh, or -1. */
static int64_t neck_of(const CpGeomShape *list, uint32_t count, CpBoardPoint first,
                       CpBoardPoint last)
{
    const CpGeomPort from = {.at = first};
    const CpGeomPort to = {.at = last};
    const CpGeomEnds ends = {&from, 1U, &to, 1U};
    CpGeomNeck neck = {.width = -1};
    board_reset();
    if (board_layer(list, count) != CP_GEOM_OK || board_net() != CP_GEOM_OK
        || cp_geom_neck(&board.net, &ends, &neck) != CP_GEOM_OK) {
        return -1;
    }
    return neck.width;
}

/* The end of a track is round. Its width is the same there as in the middle. */
static void test_track_end(void)
{
    static const CpBoardPoint start = {0, 0};
    for (int32_t i = 0; i < 64; ++i) {
        const int32_t radius = 40 * UM + 31 * UM * i;
        const CpBoardPoint line[2] = {start, around(start, 9.0 * MM, i)};
        const CpGeomShape track = {line, 2U, radius, false};
        const int64_t width = neck_of(&track, 1U, line[0], line[1]);
        CHECK(width >= 2 * radius - 4 && width <= 2 * radius + 2, "the end of a track");
    }
}

/* A port can be nearer to a narrow place than half of its width. The circle at
 * the port is then large, but the way must go through the narrow place. */
static void test_narrow_beside_port(void)
{
    static const CpBoardPoint wall[8] = {
        {-10 * MM, -9 * MM}, {-MM, -9 * MM}, {0, -200 * UM}, {MM, -9 * MM},
        {10 * MM, -9 * MM}, {10 * MM, 9 * MM}, {0, 200 * UM}, {-10 * MM, 9 * MM}};
    const CpGeomShape shape = {wall, 8U, 0, true};
    const CpBoardPoint far[2] = {{-8 * MM, 0}, {8 * MM, 0}};
    for (int32_t i = 1; i <= 8; ++i) {
        const CpBoardPoint right = {30 * UM * i, 20 * UM * (i - 4)};
        const CpBoardPoint left = {-right.x, right.y};
        CHECK(neck_of(&shape, 1U, far[0], right) == 400 * UM
            && neck_of(&shape, 1U, right, far[0]) == 400 * UM
            && neck_of(&shape, 1U, left, far[1]) == 400 * UM, "a narrow place beside a port");
    }
}

/* A port on an edge or in a sharp corner. The search must have an end. The sine
 * of half of the angle at the tip is 0.6. A circle with the radius r at the tip is
 * r / 0.6 - r from it, so the circle within 1000 nm of the tip is 3000 nm wide. */
static void test_port_on_edge(void)
{
    static const CpBoardPoint tip_points[5] = {
        {0, 0}, {8 * MM, -6 * MM}, {40 * MM, -6 * MM}, {40 * MM, 6 * MM}, {8 * MM, 6 * MM}};
    const CpBoardPoint end = {34 * MM, 0};
    const CpBoardPoint edge = {24 * MM, -6 * MM};
    const CpGeomShape shape = {tip_points, 5U, 0, true};
    int64_t width = neck_of(&shape, 1U, tip_points[0], end);
    CHECK(width >= 0 && width <= 3100, "a port at a sharp tip");
    width = neck_of(&shape, 1U, edge, end);
    CHECK(width <= 12 * MM && width >= 12 * MM - 12 * MM / 256, "a port on an edge");
}

/* A port 3 to 30 nm from the edge of a turned bar. The direction from the edge must
 * come from the edge: the nearest point on it is rounded. */
static void test_port_beside_edge(void)
{
    for (int32_t i = 1; i < 16; ++i) {
        const CpBoardPoint center = {0, 0};
        const CpBoardPoint along = around(center, 30.0 * MM, i);
        const CpBoardPoint out = around(center, 6.0 * MM, i + 16);
        const CpBoardPoint corners[4] = {
            {-along.x - out.x, -along.y - out.y}, {along.x - out.x, along.y - out.y},
            {along.x + out.x, along.y + out.y}, {out.x - along.x, out.y - along.y}};
        const CpGeomShape shape = {corners, 4U, 0, true};
        const CpBoardPoint end = {along.x / 2, along.y / 2};
        for (int32_t step = 1; step <= 10; ++step) {
            const double part = 1.0 - 0.5e-6 * (double)step;
            const CpBoardPoint port = {
                (int32_t)lround((double)out.x * part), (int32_t)lround((double)out.y * part)};
            const int64_t width = neck_of(&shape, 1U, port, end);
            CHECK(width <= 12 * MM + 2 && width >= 12 * MM - 12 * MM / 256,
                "a port beside an edge");
        }
    }
}

/* A straight track of 0.25 mm between two planes, with a port up to 0.02 mm inside
 * each of its ends. The circle of a plane covers the port, but it cannot go through
 * the track. For a way into the plane beside the port, this circle has the center at
 * -c and the radius r with r - c = 0.02 mm - 1000 nm and r * r = c * c + 0.125 * 0.125.
 * The copper gets wider in only one direction from the port. */
static void test_track_between_planes(void)
{
    static const CpBoardPoint corners[12] = {
        {-9 * MM, -5 * MM}, {0, -5 * MM}, {0, -125 * UM}, {7 * MM, -125 * UM},
        {7 * MM, -5 * MM}, {16 * MM, -5 * MM}, {16 * MM, 5 * MM}, {7 * MM, 5 * MM},
        {7 * MM, 125 * UM}, {0, 125 * UM}, {0, 5 * MM}, {-9 * MM, 5 * MM}};
    const CpGeomShape shape = {corners, 12U, 0, true};
    for (int32_t i = 0; i <= 2; ++i) {
        const int32_t inside = 10 * UM * i;
        for (int32_t y = -120 * UM; y <= 120 * UM; y += 40 * UM) {
            const CpBoardPoint first = {inside, y};
            const CpBoardPoint second = {7 * MM - inside, -y};
            CHECK(neck_of(&shape, 1U, first, second) == 250 * UM, "a track between planes");
        }
    }
    const CpBoardPoint ports[2] = {{20 * UM, 0}, {7 * MM - 20 * UM, 0}};
    const CpBoardPoint ends[2] = {{-5 * MM, 0}, {12 * MM, 0}};
    for (int i = 0; i < 2; ++i) {
        const int64_t width = neck_of(&shape, 1U, ports[i], ends[i]);
        CHECK(width >= 836 * UM && width <= 842 * UM, "a way out of a track");
    }
}

/* Copper gets narrower up to a pad of 0.27 mm, which connects a plane on its other
 * side. No neck is on the way from the edge of the pad. With the radius r, the
 * center is at 0.002 mm + r, and r * 1.0008 is 0.135 mm + 0.04 times this. */
static void test_narrow_to_pad(void)
{
    static const CpBoardPoint corners[10] = {
        {-9 * MM, -5 * MM}, {-MM, -5 * MM}, {-MM, -135 * UM}, {0, -135 * UM},
        {10 * MM, -535 * UM}, {10 * MM, 535 * UM}, {0, 135 * UM}, {-MM, 135 * UM},
        {-MM, 5 * MM}, {-9 * MM, 5 * MM}};
    const CpGeomShape shape = {corners, 10U, 0, true};
    const CpBoardPoint exits[2] = {{2 * UM, 0}, {2 * UM, 60 * UM}};
    const CpBoardPoint end = {9 * MM, 0};
    for (int i = 0; i < 2; ++i) {
        const int64_t width = neck_of(&shape, 1U, exits[i], end);
        CHECK(width >= 270 * UM && width <= 285 * UM, "copper that gets narrower");
        CHECK(neck_of(&shape, 1U, end, exits[i]) == width, "the same way back");
    }
    const int64_t middle = neck_of(&shape, 1U, exits[0], end);
    CHECK(middle >= 279 * UM && middle <= 283 * UM, "the circle that touches the pad");
}

/* A port between two corners that belong to many triangles, because the room above
 * them has many corners. The circle must become as large as the room permits: with
 * the center at c, the radius is 5 mm - c, and also the distance to both corners. */
static void test_corners_of_opening(void)
{
    static CpBoardPoint corners[205];
    static const double step = 3.14159265358979323846 / 200.0;
    for (int32_t i = 0; i <= 200; ++i) {
        corners[i].x = (int32_t)lround(5.0 * MM * cos(step * (double)i));
        corners[i].y = (int32_t)lround(5.0 * MM * sin(step * (double)i));
    }
    const CpBoardPoint opening[4] = {
        {-730 * UM, 0}, {-730 * UM, -3 * MM}, {730 * UM, -3 * MM}, {730 * UM, 0}};
    memcpy(&corners[201], opening, sizeof opening);
    const CpGeomShape shape = {corners, 205U, 0, true};
    const CpBoardPoint port = {144 * UM, 208 * UM};
    const CpBoardPoint end = {0, 2447 * UM};
    const int64_t width = neck_of(&shape, 1U, port, end);
    CHECK(width >= 5100 * UM && width <= 5110 * UM, "the circle leaves the corners");
}

/* The port is on one side of an opening with a width of 2 mm. A circle of 10 mm in
 * the room on the other side reaches 0.101 mm through the opening, so it covers the
 * port. But it cannot move to an end on this side. The largest circle that can do
 * it has a radius of 0.8 mm + 0.6 * x and its center at x = 0.05 mm + radius. */
static void test_other_room(void)
{
    static const CpBoardPoint rooms[10] = {
        {-10 * MM, -5 * MM}, {0, -5 * MM}, {0, -MM}, {8 * MM, -7 * MM}, {30 * MM, -7 * MM},
        {30 * MM, 7 * MM}, {8 * MM, 7 * MM}, {0, MM}, {0, 5 * MM}, {-10 * MM, 5 * MM}};
    static const CpBoardPoint port = {50 * UM, 0};
    static const CpBoardPoint end = {20 * MM, 0};
    static const CpBoardPoint other = {-5 * MM, 0};
    const CpGeomShape shape = {rooms, 10U, 0, true};
    int64_t width = neck_of(&shape, 1U, port, end);
    CHECK(width <= 4150 * UM + 6 * UM && width >= 4150 * UM - 6 * UM, "the circle on this side");
    width = neck_of(&shape, 1U, other, port);
    CHECK(width >= 2 * MM && width <= 10 * MM, "the way through the opening");
}

/* A side of a triangle is a neck only when each of its ends is the nearest point
 * on both edges there. Here the edge goes down on one side of the corner (0, 2), so
 * the way is not 2 mm wide there. The circle at the port is the narrowest place: its
 * radius r is 1.2512 mm. It touches the corner and the lower edge and covers the port
 * at (-0.2, 0.9). */
static void test_no_neck_at_slope(void)
{
    static const CpBoardPoint corners[6] = {
        {-MM, 0}, {20 * MM, 0}, {20 * MM, 20 * MM}, {0, 20 * MM}, {0, 2 * MM}, {-MM, MM}};
    for (int32_t i = 0; i < 4; ++i) {
        const int32_t x = i % 2 == 0 ? 1 : -1;
        const int32_t y = i < 2 ? 1 : -1;
        const CpBoardPoint port = {-200 * UM * x, 900 * UM * y};
        const CpBoardPoint end = {15 * MM * x, 15 * MM * y};
        CpBoardPoint turned[6];
        for (int32_t j = 0; j < 6; ++j) {
            turned[j].x = corners[j].x * x;
            turned[j].y = corners[j].y * y;
        }
        const CpGeomShape shape = {turned, 6U, 0, true};
        const int64_t width = neck_of(&shape, 1U, port, end);
        CHECK(width >= 2480 * UM && width <= 2530 * UM, "no neck beside a slope");
    }
}

/* Two ports in the middle of 400 sharp corners, all 5 mm away. The search for the
 * nearest edge must look at each of them. */
static void test_many_corners(void)
{
    static const double step = 6.28318530717958647692 / 800.0;
    static CpBoardPoint corners[800];
    const CpBoardPoint first = {0, 0};
    const CpBoardPoint second = {MM, 0};
    for (int32_t i = 0; i < 800; ++i) {
        const double length = i % 2 == 0 ? 5.0 * MM : 9.0 * MM;
        corners[i].x = (int32_t)lround(length * cos(step * (double)i));
        corners[i].y = (int32_t)lround(length * sin(step * (double)i));
    }
    const CpGeomShape shape = {corners, 800U, 0, true};
    const int64_t width = neck_of(&shape, 1U, first, second);
    CHECK(width <= 10 * MM + 1000 && width >= 10 * MM - 10 * MM / 256, "many sharp corners");
}

/* ---- Curved edges ----------------------------------------------------------- */

/* The place between two circles, or between a circle and a straight edge, is as
 * wide as the line between the crossing points. An edge of a circle can be 1000 nm
 * from the real one, and the header has the error of such a place. */
static void test_crossed_circles(void)
{
    for (int32_t i = 1; i <= 9; ++i) {
        const double radius = 1.0 * MM;
        const int32_t apart = i * MM / 10;
        const double exact = 2.0 * sqrt(radius * radius - (double)apart * apart);
        const double error = 8.0 * CP_GEOM_ROUND_ERROR_NM * radius / exact
            + CP_GEOM_GRID_ERROR_NM;
        const CpBoardPoint middle[2] = {{-apart, 0}, {apart, 0}};
        const CpBoardPoint plane_points[4] = {
            {0, -9 * MM}, {9 * MM, -9 * MM}, {9 * MM, 9 * MM}, {0, 9 * MM}};
        const CpGeomShape circles[2] = {{&middle[0], 1U, MM, false}, {&middle[1], 1U, MM, false}};
        const CpGeomShape edge[2] = {circles[0], {plane_points, 4U, 0, true}};
        const CpBoardPoint far = {6 * MM, 0};
        CHECK(fabs((double)neck_of(circles, 2U, middle[0], middle[1]) - exact) <= error,
              "two circles");
        CHECK(fabs((double)neck_of(edge, 2U, middle[0], far) - exact) <= error,
              "a circle and a straight edge");
    }
}

/* ---- Difficult meshes ------------------------------------------------------- */

/* Three tracks of a memory board. Their ends have so many almost equal corners
 * that a fixed list of 128 places to look at was too small. */
static void test_track_joint(void)
{
    static const CpBoardPoint joints[4] = {
        {165360000, 212674395}, {165378781, 212674395}, {162327820, 212674395},
        {168455810, 209597366}};
    const CpBoardPoint lines[3][2] = {
        {joints[0], joints[1]}, {joints[0], joints[2]}, {joints[1], joints[3]}};
    const CpGeomShape tracks[3] = {
        {lines[0], 2U, 50000, false}, {lines[1], 2U, 55000, false}, {lines[2], 2U, 50000, false}};
    const int64_t width = neck_of(tracks, 3U, joints[2], joints[3]);
    CHECK(width >= 99996 && width <= 100002, "tracks with a short piece");
}

/* Many corners on both sides of a narrow place. The construction must have an end
 * and must find the neck for each number of corners. */
static void test_fans(void)
{
    for (int32_t count = 20; count <= 340; count += 40) {
        uint32_t used = 0U;
        for (int32_t i = 0; i <= count; ++i) {
            double part = 2.0 * (double)i / (double)count - 1.0;
            fan[used].x = (int32_t)lround(part * 3.0 * MM);
            fan[used].y = (int32_t)lround(100.0 * UM + 400.0 * UM * part * part);
            used++;
        }
        for (int32_t i = count; i >= 0; --i) {
            fan[used].x = fan[i].x;
            fan[used].y = -fan[i].y;
            used++;
        }
        const CpGeomShape waist = {fan, used, 0, true};
        const CpGeomPort from = {.at = {-29 * MM / 10, 0}};
        const CpGeomPort to = {.at = {29 * MM / 10, 0}};
        const CpGeomEnds ends = {&from, 1U, &to, 1U};
        CpGeomNeck neck = {.width = -1};
        board_reset();
        CHECK(board_layer(&waist, 1U) == CP_GEOM_OK && board_net() == CP_GEOM_OK
            && cp_geom_neck(&board.net, &ends, &neck) == CP_GEOM_OK
            && neck.width == 200 * UM, "the neck between two curved edges");
    }
}

static void make_clutter(void)
{
    for (int32_t i = 0; i < CLUTTER; ++i) {
        const CpBoardPoint center = {pick(-10 * MM, 10 * MM), pick(-10 * MM, 10 * MM)};
        const CpBoardPoint end = {pick(-10 * MM, 10 * MM), pick(-10 * MM, 10 * MM)};
        int32_t kind = pick(0, 9);
        CpGeomShape shape = {points[i], 1U, pick(100, 700) * UM, false};
        points[i][0] = center;
        if (kind < 5) {
            points[i][1] = end;
            shape.count = 2U;
            shape.radius = pick(1, 8) * 25 * UM;
        } else if (kind < 7) {
            shape.count = CLUTTER_POINTS;
            shape.radius = kind == 5 ? 0 : 50 * UM;
            shape.filled = true;
            for (int32_t j = 0; j < CLUTTER_POINTS; ++j) {
                points[i][j] = around(center, (double)pick(500 * UM, 5 * MM),
                                      64 * j / CLUTTER_POINTS);
            }
        }
        shapes[i] = shape;
    }
}

/* Compare a point with each shape. Near an edge the point does not decide. */
static bool agrees(const CpGeomMesh *mesh, CpBoardPoint point)
{
    int64_t best = INT64_MIN;
    int32_t part = 0;
    if (cp_geom_part_at(mesh, point, &part) != CP_GEOM_OK) {
        return false;
    }
    for (int32_t i = 0; i < CLUTTER; ++i) {
        int64_t depth = 0;
        if (cp_geom_depth(&shapes[i], point, &depth) != CP_GEOM_OK) {
            return false;
        }
        best = depth > best ? depth : best;
    }
    if (best > CP_GEOM_ROUND_ERROR_NM + CP_GEOM_GRID_ERROR_NM) {
        return (bool)(part > 0);
    }
    return (bool)(best >= -CP_GEOM_GRID_ERROR_NM || part <= 0);
}

/* Shapes in random positions. Each construction must have an end, the copper must
 * be at the same places as the shapes, and the order must not matter. */
static void test_clutter(void)
{
    for (uint32_t seed = (uint32_t)CLUTTER_FIRST; seed <= (uint32_t)CLUTTER_LAST; ++seed) {
        state = seed;
        make_clutter();
        board_reset();
        bool good = (bool)(board_layer(shapes, CLUTTER) == CP_GEOM_OK);
        for (int32_t i = 0; i < CLUTTER / 2; ++i) {
            const CpGeomShape shape = shapes[i];
            shapes[i] = shapes[CLUTTER - 1 - i];
            shapes[CLUTTER - 1 - i] = shape;
        }
        good = board_layer(shapes, CLUTTER) == CP_GEOM_OK && good;
        const CpGeomMesh *mesh = &board.layers[0];
        const CpGeomMesh *other = &board.layers[1];
        good = good && mesh->piece_count == other->piece_count
            && mesh->hole_count == other->hole_count
            && fabs((double)mesh->area - (double)other->area) < 1e-6 * (double)mesh->area;
        for (int32_t i = 0; good && i < SAMPLES; ++i) {
            const CpBoardPoint point = {pick(-12 * MM, 12 * MM), pick(-12 * MM, 12 * MM)};
            good = agrees(mesh, point);
        }
        CHECK(good, "random shapes");
        if (!good) {
            printf("FAIL random shapes with seed %u\n", (unsigned)seed);
        }
    }
}

void test_corrected_faults(void)
{
    test_crossed();
    test_hidden_crossing();
    test_teeth();
    test_corners_beside_line();
    test_straight_track();
    test_line_on_edge();
    test_common_edge();
    test_divided_gap();
    test_track_end();
    test_narrow_beside_port();
    test_port_on_edge();
    test_port_beside_edge();
    test_track_between_planes();
    test_narrow_to_pad();
    test_corners_of_opening();
    test_other_room();
    test_no_neck_at_slope();
    test_many_corners();
    test_crossed_circles();
    test_track_joint();
    test_fans();
    test_clutter();
}
