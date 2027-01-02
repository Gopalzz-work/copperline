/* Tests for the copper geometry with values that a person can calculate.
 * Usage: copperline-geom-tests cases|faults|random */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/geom_math.h"
#include "geom_testing.h"

enum {
    UM = 1000,
    MM = 1000000,
    TEST_VERTICES = 60000,
    TEST_STEPS = 400000
};

TestBoard board;

static CpGeomVertex vertices[TEST_VERTICES];
static CpGeomTriangle triangles[2 * TEST_VERTICES];
static CpGeomLine lines[2 * TEST_VERTICES];
static CpGeomStep steps[TEST_STEPS];
static CpBoardPoint arc_points[CP_GEOM_ARC_POINTS];
static int failures = 0;

void test_check(bool ok, const char *file, int line, const char *label)
{
    if (!ok) {
        failures++;
        printf("FAIL %s:%d %s\n", file, line, label);
    }
}

int test_failures(void)
{
    return failures;
}

/* ---- Boards ---------------------------------------------------------------- */

void board_reset(void)
{
    static const TestBoard empty = {0};
    board = empty;
    board.memory.vertices = vertices;
    board.memory.vertex_capacity = TEST_VERTICES;
    board.memory.triangles = triangles;
    board.memory.triangle_capacity = 2 * TEST_VERTICES;
    board.memory.lines = lines;
    board.memory.line_capacity = 2 * TEST_VERTICES;
    board.memory.steps = steps;
    board.memory.step_capacity = TEST_STEPS;
    board.net.layers = board.layers;
    board.net.depth = board.depth;
    board.net.links = board.links;
    board.net.state = board.state;
    board.net.state_capacity = TEST_LINKS * TEST_LAYERS;
    cp_geom_memory_reset(&board.memory);
}

CpGeomStatus board_layer(const CpGeomShape *shapes, uint32_t count)
{
    CpGeomMesh *mesh = &board.layers[board.net.layer_count];
    CpGeomStatus status = cp_geom_mesh_begin(mesh, &board.memory);
    for (uint32_t i = 0U; status == CP_GEOM_OK && i < count; ++i) {
        status = cp_geom_mesh_add(mesh, &shapes[i]);
    }
    status = status == CP_GEOM_OK ? cp_geom_mesh_finish(mesh) : status;
    board.depth[board.net.layer_count] = (int64_t)board.net.layer_count * MM;
    board.net.layer_count++;
    return status;
}

void board_link(CpBoardPoint at, uint32_t layers, int32_t width)
{
    CpGeomLink link = {at, layers, width};
    board.links[board.net.link_count] = link;
    board.net.link_count++;
}

CpGeomStatus board_net(void)
{
    return cp_geom_net_init(&board.net);
}

static CpGeomPath path_between(CpGeomPort from, CpGeomPort to, CpGeomStatus *status)
{
    const CpGeomEnds ends = {&from, 1U, &to, 1U};
    CpGeomPath path = {.stops = board.stops, .stop_capacity = TEST_STOPS};
    *status = cp_geom_path(&board.net, &ends, &path);
    return path;
}

static CpGeomNeck neck_between(CpGeomPort from, CpGeomPort to, CpGeomStatus *status)
{
    const CpGeomEnds ends = {&from, 1U, &to, 1U};
    CpGeomNeck neck = {.width = -1};
    *status = cp_geom_neck(&board.net, &ends, &neck);
    return neck;
}

static bool near(int64_t value, int64_t expected, int64_t error)
{
    return (bool)(value >= expected - error && value <= expected + error);
}

static bool same(CpBoardPoint point, int32_t x, int32_t y)
{
    return (bool)(point.x == x && point.y == y);
}

/* ---- Shapes ---------------------------------------------------------------- */

static void test_distance(void)
{
    static const CpBoardPoint left[1] = {{0, 0}};
    static const CpBoardPoint right[1] = {{3 * MM, 4 * MM}};
    static const CpBoardPoint square[4] = {
        {10 * MM, 0}, {12 * MM, 0}, {12 * MM, 2 * MM}, {10 * MM, 2 * MM}};
    static const CpBoardPoint inner[1] = {{11 * MM, MM}};
    static const CpBoardPoint cross_a[2] = {{0, 0}, {10 * MM, 10 * MM}};
    static const CpBoardPoint cross_b[2] = {{0, 10 * MM}, {10 * MM, 0}};
    const CpGeomShape pad = {left, 1U, MM, false};
    const CpGeomShape via = {right, 1U, 500 * UM, false};
    const CpGeomShape area = {square, 4U, 0, true};
    const CpGeomShape ring = {square, 4U, 0, false};
    const CpGeomShape point = {inner, 1U, 0, false};
    const CpGeomShape first = {cross_a, 2U, 100 * UM, false};
    const CpGeomShape second = {cross_b, 2U, 100 * UM, false};
    CpGeomGap gap = {-1, {0, 0}, {0, 0}};
    CHECK(cp_geom_distance(&pad, &via, &gap) == CP_GEOM_OK
        && gap.distance == 3500 * UM, "distance of two round shapes");
    CHECK(same(gap.from, 600 * UM, 800 * UM) && same(gap.to, 2700 * UM, 3600 * UM),
        "the ends of the shortest line");
    CHECK(cp_geom_distance(&pad, &area, &gap) == CP_GEOM_OK && gap.distance == 9 * MM
        && same(gap.from, MM, 0) && same(gap.to, 10 * MM, 0), "distance to an area");
    CHECK(cp_geom_distance(&point, &area, &gap) == CP_GEOM_OK && gap.distance == 0,
        "a point in an area touches it");
    CHECK(cp_geom_distance(&point, &ring, &gap) == CP_GEOM_OK && gap.distance == MM,
        "a point in a line without an area does not touch it");
    CHECK(cp_geom_distance(&first, &second, &gap) == CP_GEOM_OK && gap.distance == 0,
        "tracks that cross");
}

static void test_depth_and_box(void)
{
    static const CpBoardPoint corners[4] = {
        {0, 0}, {4 * MM, 0}, {4 * MM, 2 * MM}, {0, 2 * MM}};
    const CpGeomShape pad = {corners, 4U, 500 * UM, true};
    static const CpBoardPoint middle = {2 * MM, MM};
    static const CpBoardPoint outside = {2 * MM, -2 * MM};
    int64_t depth = 0;
    CpBoardBox box = {{0, 0}, {0, 0}};
    CHECK(cp_geom_depth(&pad, middle, &depth) == CP_GEOM_OK && depth == 1500 * UM,
        "the depth contains the round corners");
    CHECK(cp_geom_depth(&pad, outside, &depth) == CP_GEOM_OK && depth == -1500 * UM,
        "a point outside has a negative depth");
    CHECK(cp_geom_box(&pad, &box) == CP_GEOM_OK && same(box.min, -500 * UM, -500 * UM)
        && same(box.max, 4500 * UM, 2500 * UM), "the box contains the radius");
}

static void test_input(void)
{
    static const CpBoardPoint far[1] = {{CP_GEOM_MAX_NM, 0}};
    const CpGeomShape edge = {far, 1U, 0, false};
    const CpGeomShape beyond = {far, 1U, 1, false};
    const CpGeomShape none = {far, 0U, 0, false};
    const CpGeomShape large = {far, 1U, CP_GEOM_MAX_RADIUS_NM + 1, false};
    const CpGeomShape negative = {far, 1U, -1, false};
    const CpGeomShape line = {far, 1U, 0, true};
    CpBoardBox box = {{0, 0}, {0, 0}};
    int64_t length = -1;
    CHECK(cp_geom_box(&edge, &box) == CP_GEOM_OK, "the limit of the range is permitted");
    CHECK(cp_geom_box(&beyond, &box) == CP_GEOM_OUT_OF_RANGE, "the range contains the radius");
    CHECK(cp_geom_box(&none, &box) == CP_GEOM_BAD_INPUT, "a shape needs a point");
    CHECK(cp_geom_box(&large, &box) == CP_GEOM_BAD_INPUT, "a radius has a limit");
    CHECK(cp_geom_box(&negative, &box) == CP_GEOM_BAD_INPUT, "a radius is not negative");
    CHECK(cp_geom_box(&line, &box) == CP_GEOM_BAD_INPUT, "an area needs three points");
    CHECK(cp_geom_length(far, 1U, &length) == CP_GEOM_OK && length == 0,
        "one point has no length");
    CHECK(cp_geom_length(NULL, 2U, &length) == CP_GEOM_BAD_INPUT, "no points");
}

static void test_arc(void)
{
    static const CpGeomArc quarter = {{MM, 0}, {707107, 707107}, {0, MM}};
    static const CpGeomArc circle = {{0, 0}, {2 * MM, 0}, {0, 0}};
    static const CpGeomArc straight = {{0, 0}, {MM, MM}, {3 * MM, 3 * MM}};
    static const CpGeomArc large = {
        {CP_GEOM_MAX_NM, 0}, {CP_GEOM_MAX_NM - MM, -900 * MM}, {CP_GEOM_MAX_NM, 900 * MM}};
    uint32_t count = 0U;
    int64_t length = 0;
    bool on_circle = true;
    CHECK(cp_geom_arc(&quarter, arc_points, CP_GEOM_ARC_POINTS, &count) == CP_GEOM_OK
        && same(arc_points[0], MM, 0) && same(arc_points[count - 1U], 0, MM),
        "an arc has its start and its end");
    for (uint32_t i = 0U; i < count; ++i) {
        int64_t x = arc_points[i].x;
        int64_t y = arc_points[i].y;
        on_circle = (bool)(on_circle && x >= 0 && y >= 0
            && near((x * x + y * y) / MM, MM, 4));
    }
    CHECK(on_circle, "the points are on the arc, on its short side");
    CHECK(cp_geom_arc_length(&quarter, &length) == CP_GEOM_OK && near(length, 1570796, 1),
        "the length of a quarter of a circle");
    CHECK(cp_geom_arc_length(&circle, &length) == CP_GEOM_OK && near(length, 6283185, 1),
        "an end at the start is a full circle");
    CHECK(cp_geom_arc(&circle, arc_points, CP_GEOM_ARC_POINTS, &count) == CP_GEOM_OK
        && count >= 17U && same(arc_points[count / 2U], 2 * MM, 0), "points of a circle");
    CHECK(cp_geom_arc_length(&straight, &length) == CP_GEOM_OK && length == 4242641,
        "three points on a line");
    CHECK(cp_geom_arc(&circle, arc_points, 5U, &count) == CP_GEOM_FULL, "a small array");
    CHECK(cp_geom_arc(&large, arc_points, CP_GEOM_ARC_POINTS, &count)
        == CP_GEOM_OUT_OF_RANGE, "an arc that leaves the range");
}

/* The distance from a point to the lines of an arc. */
static double line_distance(double x, double y, uint32_t count)
{
    double best = 1e30;
    for (uint32_t i = 1U; i < count; ++i) {
        const CpBoardPoint from = arc_points[i - 1U];
        const double dx = (double)arc_points[i].x - (double)from.x;
        const double dy = (double)arc_points[i].y - (double)from.y;
        const double square = dx * dx + dy * dy;
        const double along = square > 0.0 ? ((x - from.x) * dx + (y - from.y) * dy) / square : 0.0;
        const double part = fmin(fmax(along, 0.0), 1.0);
        best = fmin(best, hypot(x - from.x - part * dx, y - from.y - part * dy));
    }
    return best;
}

/* The lines of an arc have the permitted error for each radius, each length and each
 * position of the middle point. The points are rounded, so the error is a little
 * larger. */
static void test_small_arcs(void)
{
    static const double radii[] = {900.0, 1000.0, 1500.0, 1905.0, 2500.0, 5000.0, 1e5, 1e6};
    static const double lengths[] = {0.3, 1.0, 2.0, 2.893, 3.1, 3.2, 5.0, 6.2};
    static const double middles[] = {0.02, 0.2, 0.5, 0.98};
    for (uint32_t i = 0U; i < 8U * 8U * 4U; ++i) {
        const double radius = radii[i % 8U];
        const double length = lengths[i / 8U % 8U];
        const double middle = length * middles[i / 64U];
        const CpGeomArc arc = {
            {(int32_t)radius, 0},
            {(int32_t)lround(radius * cos(middle)), (int32_t)lround(radius * sin(middle))},
            {(int32_t)lround(radius * cos(length)), (int32_t)lround(radius * sin(length))}};
        uint32_t count = 0U;
        double worst = 0.0;
        CHECK(cp_geom_arc(&arc, arc_points, CP_GEOM_ARC_POINTS, &count) == CP_GEOM_OK,
            "a small arc");
        for (int j = 0; j <= 100; ++j) {
            const double angle = length * (double)j / 100.0;
            worst = fmax(worst, line_distance(radius * cos(angle), radius * sin(angle), count));
        }
        /* The circle through three rounded points differs more from this one when the
         * middle point is near one end. */
        CHECK(worst <= (double)CP_GEOM_ROUND_ERROR_NM + 2.0 + 2.0 / fmin(middle, length - middle),
            "the error of a small arc");
    }
}

/* ---- Copper ---------------------------------------------------------------- */

static const CpBoardPoint pour_points[4] = {
    {0, 0}, {20 * MM, 0}, {20 * MM, 10 * MM}, {0, 10 * MM}};
static const CpGeomShape pour = {pour_points, 4U, 0, true};

static void test_join(void)
{
    static const CpBoardPoint other[4] = {
        {15 * MM, 5 * MM}, {15 * MM, 15 * MM}, {30 * MM, 15 * MM}, {30 * MM, 5 * MM}};
    static const CpBoardPoint alone[4] = {
        {40 * MM, 0}, {41 * MM, 0}, {41 * MM, MM}, {40 * MM, MM}};
    static const CpBoardPoint edge = {0, 5 * MM};
    const CpGeomShape shapes[3] = {
        pour, {other, 4U, 0, true}, {alone, 4U, 0, true}};
    const CpGeomMesh *mesh = &board.layers[0];
    int64_t area = 0;
    int32_t part = 0;
    board_reset();
    CHECK(board_layer(shapes, 3U) == CP_GEOM_OK, "join three areas");
    CHECK(mesh->piece_count == 2U && mesh->hole_count == 0U && mesh->shape_count == 3U,
        "two pieces");
    CHECK(mesh->area == (int64_t)326 * MM * MM, "the overlap counts one time");
    CHECK(same(mesh->box.min, 0, 0) && same(mesh->box.max, 41 * MM, 15 * MM), "the box");
    CHECK(cp_geom_part_at(mesh, alone[0], &part) == CP_GEOM_OK && part > 0
        && cp_geom_part_area(mesh, part, &area) == CP_GEOM_OK
        && area == (int64_t)MM * MM, "the area of one piece");
    CHECK(cp_geom_part_at(mesh, edge, &part) == CP_GEOM_OK && part > 0,
        "the edge is on the copper");
    CHECK(cp_geom_part_area(mesh, 3, &area) == CP_GEOM_BAD_INPUT
        && cp_geom_part_area(mesh, 0, &area) == CP_GEOM_BAD_INPUT
        && cp_geom_part_area(mesh, -1, &area) == CP_GEOM_BAD_INPUT, "a part that is not there");
}

/* KiCad connects each hole of a fill to its edge by a line that occurs twice. */
static const CpBoardPoint slit_points[11] = {
    {0, 0}, {20 * MM, 0}, {20 * MM, 10 * MM}, {0, 10 * MM}, {0, 4 * MM},
    {8 * MM, 4 * MM}, {8 * MM, 6 * MM}, {12 * MM, 6 * MM}, {12 * MM, 4 * MM},
    {8 * MM, 4 * MM}, {0, 4 * MM}};
static const CpGeomShape slit_pour = {slit_points, 11U, 0, true};

static void test_hole(void)
{
    static const CpBoardPoint in_hole[1] = {{10 * MM, 5 * MM}};
    static const CpBoardPoint near_hole[1] = {{10 * MM, 3 * MM}};
    static const CpBoardPoint at_slit[1] = {{4 * MM, 4 * MM}};
    const CpGeomShape via = {in_hole, 1U, 200 * UM, false};
    const CpGeomShape track = {near_hole, 1U, 200 * UM, false};
    const CpGeomShape slit = {at_slit, 1U, 0, false};
    const CpGeomMesh *mesh = &board.layers[0];
    CpGeomGap gap = {-1, {0, 0}, {0, 0}};
    int64_t area = 0;
    int32_t part = 0;
    board_reset();
    CHECK(board_layer(&slit_pour, 1U) == CP_GEOM_OK && mesh->piece_count == 1U
        && mesh->hole_count == 1U, "a fill with one hole");
    CHECK(mesh->area == (int64_t)192 * MM * MM, "the area without the hole");
    CHECK(cp_geom_part_at(mesh, in_hole[0], &part) == CP_GEOM_OK && part == -1
        && cp_geom_part_area(mesh, part, &area) == CP_GEOM_OK
        && area == (int64_t)8 * MM * MM, "the hole and its area");
    CHECK(cp_geom_mesh_distance(mesh, &via, &gap) == CP_GEOM_OK
        && gap.distance == 800 * UM, "from the hole to the copper");
    CHECK(cp_geom_edge_distance(mesh, &via, CP_GEOM_EDGE_ANY, &gap) == CP_GEOM_OFF_COPPER
        && cp_geom_edge_distance(mesh, &via, CP_GEOM_EDGE_OUTER, &gap) == CP_GEOM_OFF_COPPER,
        "a shape above a hole is not on the copper");
    CHECK(cp_geom_edge_distance(mesh, &track, CP_GEOM_EDGE_ANY, &gap) == CP_GEOM_OK
        && gap.distance == 800 * UM, "the hole is the nearest edge");
    CHECK(cp_geom_edge_distance(mesh, &track, CP_GEOM_EDGE_OUTER, &gap) == CP_GEOM_OK
        && gap.distance == 2800 * UM && same(gap.to, 10 * MM, 0),
        "a hole is not the outer edge");
    CHECK(cp_geom_edge_distance(mesh, &slit, CP_GEOM_EDGE_ANY, &gap) == CP_GEOM_OK
        && gap.distance == 4 * MM, "the line to a hole is no edge");
    static const uint8_t closed[1] = {1U};
    CHECK(cp_geom_plane_edge(mesh, &via, NULL, &gap, &part) == CP_GEOM_OK && gap.distance == 0
        && part == -1 && same(gap.from, 10 * MM, 5 * MM), "a shape above an open hole is at the edge");
    CHECK(cp_geom_plane_edge(mesh, &via, closed, &gap, &part) == CP_GEOM_OK
        && gap.distance == 4800 * UM && part == 0, "a closed hole counts as copper");
}

static void test_cover(void)
{
    static const CpBoardPoint across[2] = {{-2 * MM, 5 * MM}, {22 * MM, 5 * MM}};
    static const CpBoardPoint on_edge[2] = {{0, 0}, {20 * MM, 0}};
    static const CpBoardPoint back[2] = {{20 * MM, 0}, {0, 0}};
    static const CpBoardPoint still[2] = {{MM, MM}, {MM, MM}};
    CpGeomOpening openings[4] = {{{0, 0}, {0, 0}, 0, 0}};
    CpGeomCover cover = {.openings = openings, .capacity = 4U};
    const CpGeomMesh *mesh = &board.layers[0];
    board_reset();
    CHECK(board_layer(&slit_pour, 1U) == CP_GEOM_OK, "a plane with a hole");
    CHECK(cp_geom_cover(mesh, across, 2U, &cover) == CP_GEOM_OK && cover.count == 3U
        && cover.length == 24 * MM && cover.open_length == 8 * MM, "three openings");
    CHECK(openings[0].part == 0 && openings[0].length == 2 * MM && openings[1].part == -1
        && same(openings[1].from, 8 * MM, 5 * MM) && same(openings[1].to, 12 * MM, 5 * MM)
        && openings[2].part == 0, "the hole and the area around the plane");
    cover.capacity = 1U;
    CHECK(cp_geom_cover(mesh, across, 2U, &cover) == CP_GEOM_CUT && cover.count == 3U
        && cover.open_length == 8 * MM, "a cut list has correct numbers");
    CHECK(cp_geom_cover(mesh, on_edge, 2U, &cover) == CP_GEOM_OK && cover.count == 0U
        && cp_geom_cover(mesh, back, 2U, &cover) == CP_GEOM_OK && cover.count == 0U,
        "the edge is on the copper in each direction");
    CHECK(cp_geom_cover(mesh, still, 2U, &cover) == CP_GEOM_BAD_INPUT,
        "a line without a length is not examined");
    CHECK(board_layer(NULL, 0U) == CP_GEOM_OK
        && cp_geom_cover(&board.layers[1], across, 2U, &cover) == CP_GEOM_OK
        && cover.count == 1U && cover.open_length == 24 * MM, "a layer without copper");
}

/* The direction of an outline with an area of half a square nanometre, whose parts are
 * 2 m2 each. */
static void test_thin_direction(void)
{
    enum { FAR = CP_GEOM_MAX_NM };
    CpBoardPoint points[4] = {{FAR, -FAR}, {FAR, FAR - 1}, {1 - FAR, FAR}, {FAR - 1, FAR}};
    const int direction = cp_geom_direction(points, 4U);
    const CpBoardPoint back[4] = {points[0], points[3], points[2], points[1]};
    CHECK(direction != 0 && cp_geom_direction(back, 4U) == -direction,
        "the direction of a very thin outline");
    points[3] = points[1];
    CHECK(cp_geom_direction(points, 4U) == 0, "an outline without an area");
    /* Two parts of 2^32 - 1, and one of -2^32. */
    static const CpBoardPoint sums[5] = {{0, 0}, {65535, 0}, {0, 65537}, {-65535, 1}, {1, 65537}};
    CHECK(cp_geom_direction(sums, 5U) == 1, "a sum of more than 32 bits");
}

/* A mesh with a larger edge. */
static void test_larger_mesh(void)
{
    static const int32_t wrong[] = {-1, CP_GEOM_MAX_RADIUS_NM + 1, INT32_MAX};
    static const CpBoardPoint corners[4] = {
        {0, 0}, {10 * MM, 0}, {10 * MM, 10 * MM}, {0, 10 * MM}};
    const CpGeomShape shapes[2] = {{corners, 4U, 0, true}, {corners, 1U, MM, false}};
    CpGeomMesh *mesh = &board.layers[0];
    CpBoardBox box = {{0, 0}, {0, 0}};
    for (size_t i = 0U; i < sizeof wrong / sizeof wrong[0]; ++i) {
        board_reset();
        CHECK(cp_geom_mesh_begin(mesh, &board.memory) == CP_GEOM_OK, "a new mesh");
        mesh->larger = wrong[i];
        CHECK(cp_geom_mesh_add(mesh, &shapes[1]) == CP_GEOM_BAD_INPUT
            && cp_geom_mesh_finish(mesh) == CP_GEOM_BAD_INPUT, "a wrong distance");
    }
    /* Only the two together are over the limit. */
    board_reset();
    CHECK(cp_geom_mesh_begin(mesh, &board.memory) == CP_GEOM_OK, "a new mesh");
    mesh->larger = CP_GEOM_MAX_RADIUS_NM - MM + 1;
    CHECK(cp_geom_mesh_add(mesh, &shapes[1]) == CP_GEOM_BAD_INPUT
        && cp_geom_mesh_finish(mesh) == CP_GEOM_BAD_INPUT, "a radius that becomes too large");
    board_reset();
    CHECK(cp_geom_mesh_begin(mesh, &board.memory) == CP_GEOM_OK
        && cp_geom_mesh_add(mesh, NULL) == CP_GEOM_BAD_INPUT
        && cp_geom_mesh_finish(mesh) == CP_GEOM_BAD_INPUT, "no shape");
    for (int i = 0; i < 2; ++i) {
        board_reset();
        CHECK(cp_geom_mesh_begin(mesh, &board.memory) == CP_GEOM_OK && mesh->larger == 0,
            "a new mesh is not larger");
        mesh->larger = MM / 2;
        CHECK(cp_geom_mesh_add(mesh, &shapes[i]) == CP_GEOM_OK
            && cp_geom_mesh_finish(mesh) == CP_GEOM_OK, "a larger mesh");
        box = mesh->box;
        const int32_t out = i == 0 ? MM / 2 : 3 * MM / 2;
        const int32_t end = i == 0 ? 21 * MM / 2 : out;
        CHECK(abs(box.min.x + out) <= UM && abs(box.min.y + out) <= UM
            && abs(box.max.x - end) <= UM && abs(box.max.y - end) <= UM, "the larger box");
    }
}

static void test_mesh_status(void)
{
    static const CpBoardPoint bow_points[4] = {
        {0, 0}, {10 * MM, 10 * MM}, {10 * MM, 0}, {0, 10 * MM}};
    const CpGeomShape bow = {bow_points, 4U, 0, true};
    CpGeomMesh first = {.status = CP_GEOM_NOT_READY};
    CpGeomMesh second = {.status = CP_GEOM_NOT_READY};
    CpGeomGap gap = {-1, {0, 0}, {0, 0}};
    int32_t part = 0;
    board_reset();
    CHECK(cp_geom_part_at(&first, bow_points[0], &part) == CP_GEOM_NOT_READY,
        "a zeroed mesh has no result");
    CHECK(cp_geom_mesh_begin(&first, &board.memory) == CP_GEOM_OK
        && cp_geom_mesh_begin(&second, &board.memory) == CP_GEOM_NOT_READY,
        "a memory builds one mesh at a time");
    CHECK(cp_geom_part_at(&first, bow_points[0], &part) == CP_GEOM_NOT_READY,
        "a mesh in construction has no result");
    CHECK(cp_geom_mesh_add(&first, &bow) == CP_GEOM_CROSSED
        && cp_geom_mesh_finish(&first) == CP_GEOM_CROSSED
        && cp_geom_mesh_distance(&first, &bow, &gap) == CP_GEOM_CROSSED,
        "an outline that crosses itself");
    CHECK(board.memory.vertices_used == 0U, "a mesh with a problem gives its memory back");
    CHECK(board_layer(NULL, 0U) == CP_GEOM_OK
        && cp_geom_mesh_distance(&board.layers[0], &bow, &gap) == CP_GEOM_NOT_CONNECTED
        && cp_geom_edge_distance(&board.layers[0], &bow, CP_GEOM_EDGE_ANY, &gap)
            == CP_GEOM_OFF_COPPER, "a layer without copper");
    board_reset();
    CHECK(cp_geom_mesh_begin(&first, &board.memory) == CP_GEOM_OK
        && cp_geom_mesh_add(&first, &pour) == CP_GEOM_OK, "start again");
    board.memory.triangle_capacity = first.triangle_count + 1U;
    CHECK(cp_geom_mesh_finish(&first) == CP_GEOM_OK, "the finished mesh is not larger");
    board.memory.triangle_capacity = board.memory.triangles_used + 1U;
    CHECK(cp_geom_mesh_begin(&second, &board.memory) == CP_GEOM_FULL,
        "a full memory permits no mesh");
    board.memory.triangle_capacity = board.memory.triangles_used + 3U;
    CHECK(cp_geom_mesh_begin(&second, &board.memory) == CP_GEOM_OK
        && cp_geom_mesh_add(&second, &pour) == CP_GEOM_FULL
        && cp_geom_mesh_add(&second, &pour) == CP_GEOM_FULL
        && cp_geom_mesh_finish(&second) == CP_GEOM_FULL, "a problem stays");
    CHECK(cp_geom_part_at(&first, bow_points[0], &part) == CP_GEOM_OK && part == 1,
        "a finished mesh stays valid");
}

/* ---- Paths and necks ------------------------------------------------------- */

static void test_split_pour(void)
{
    /* Two halves of a plane with a bridge of 1 mm at one side. */
    static const CpBoardPoint halves[8] = {
        {0, 0}, {20 * MM, 0}, {20 * MM, 10 * MM}, {11 * MM, 10 * MM},
        {11 * MM, MM}, {9 * MM, MM}, {9 * MM, 10 * MM}, {0, 10 * MM}};
    const CpGeomShape shape = {halves, 8U, 0, true};
    const CpGeomPort from = {.at = {8 * MM, 9 * MM}};
    const CpGeomPort to = {.at = {12 * MM, 9 * MM}};
    CpGeomStatus status = CP_GEOM_NOT_READY;
    board_reset();
    CHECK(board_layer(&shape, 1U) == CP_GEOM_OK && board_net() == CP_GEOM_OK, "a split plane");
    CpGeomPath path = path_between(from, to, &status);
    CHECK(status == CP_GEOM_OK && path.stop_count == 4U && path.length == 18124515
        && same(path.stops[1].at, 9 * MM, MM) && same(path.stops[2].at, 11 * MM, MM),
        "the path goes around the split");
    CpGeomNeck neck = neck_between(from, to, &status);
    CHECK(status == CP_GEOM_OK && neck.width == MM && neck.link == -1
        && neck.from.y != neck.to.y, "the bridge is the neck");
}

/* The same plane, whole, narrowed and cut. */
static void test_narrowed_pour(void)
{
    static const int32_t widths[3] = {3 * MM, 800 * UM, 200 * UM};
    const CpGeomPort from = {.at = {2 * MM, 5 * MM}};
    const CpGeomPort to = {.at = {18 * MM, 5 * MM}};
    CpGeomStatus status = CP_GEOM_NOT_READY;
    for (int i = 0; i < 3; ++i) {
        const int32_t low = 5 * MM - widths[i] / 2;
        const int32_t high = 5 * MM + widths[i] / 2;
        const CpBoardPoint points[12] = {
            {0, 0}, {8 * MM, 0}, {8 * MM, low}, {12 * MM, low}, {12 * MM, 0}, {20 * MM, 0},
            {20 * MM, 10 * MM}, {12 * MM, 10 * MM}, {12 * MM, high}, {8 * MM, high},
            {8 * MM, 10 * MM}, {0, 10 * MM}};
        const CpGeomShape shape = {points, 12U, 0, true};
        board_reset();
        CHECK(board_layer(&shape, 1U) == CP_GEOM_OK && board_net() == CP_GEOM_OK, "narrowed");
        CpGeomNeck neck = neck_between(from, to, &status);
        CHECK(status == CP_GEOM_OK && neck.width == widths[i], "the width of the bridge");
        CpGeomPath path = path_between(from, to, &status);
        CHECK(status == CP_GEOM_OK && path.length == 16 * MM, "the path through the bridge");
    }
    const CpBoardPoint right[4] = {
        {12 * MM, 0}, {20 * MM, 0}, {20 * MM, 10 * MM}, {12 * MM, 10 * MM}};
    const CpBoardPoint left[4] = {{0, 0}, {8 * MM, 0}, {8 * MM, 10 * MM}, {0, 10 * MM}};
    const CpGeomShape cut[2] = {{left, 4U, 0, true}, {right, 4U, 0, true}};
    board_reset();
    CHECK(board_layer(cut, 2U) == CP_GEOM_OK && board_net() == CP_GEOM_OK, "cut");
    (void)path_between(from, to, &status);
    CHECK(status == CP_GEOM_NOT_CONNECTED, "no path through a cut");
    (void)neck_between(from, to, &status);
    CHECK(status == CP_GEOM_NOT_CONNECTED, "no neck in a cut");
}

/* A pad in a hole of a plane, with four spokes. */
static void test_spokes(void)
{
    static const CpBoardPoint ring[11] = {
        {0, 0}, {20 * MM, 0}, {20 * MM, 20 * MM}, {0, 20 * MM}, {0, 8 * MM},
        {8 * MM, 8 * MM}, {8 * MM, 12 * MM}, {12 * MM, 12 * MM}, {12 * MM, 8 * MM},
        {8 * MM, 8 * MM}, {0, 8 * MM}};
    static const CpBoardPoint pad[1] = {{10 * MM, 10 * MM}};
    static const CpBoardPoint across[2] = {{7 * MM, 10 * MM}, {13 * MM, 10 * MM}};
    static const CpBoardPoint down[2] = {{10 * MM, 7 * MM}, {10 * MM, 13 * MM}};
    const CpGeomShape round = {pad, 1U, MM, false};
    const CpGeomShape shapes[4] = {
        {ring, 11U, 0, true}, round, {across, 2U, 250 * UM, false}, {down, 2U, 150 * UM, false}};
    const CpGeomPort from = {.at = pad[0]};
    const CpGeomPort to = {.at = {MM, MM}};
    CpGeomStatus status = CP_GEOM_NOT_READY;
    board_reset();
    CHECK(board_layer(shapes, 4U) == CP_GEOM_OK && board_net() == CP_GEOM_OK
        && board.layers[0].piece_count == 1U && board.layers[0].hole_count == 4U, "spokes");
    CpGeomNeck neck = neck_between(from, to, &status);
    CHECK(status == CP_GEOM_OK && neck.width == 500 * UM, "the widest spoke is the neck");
}

/* A pad of 1 mm in a wider pour, and a thin track on its other end. A way from the
 * middle of the pad goes through the pad. A way from its edge does not. */
static void test_port_area(void)
{
    static const CpBoardPoint pad_points[4] = {{0, 0}, {4 * MM, 0}, {4 * MM, MM}, {0, MM}};
    static const CpBoardPoint wide_points[4] = {
        {3 * MM, -MM}, {20 * MM, -MM}, {20 * MM, 2 * MM}, {3 * MM, 2 * MM}};
    static const CpBoardPoint thin_points[2] = {{500 * UM, 500 * UM}, {500 * UM, 8 * MM}};
    const CpGeomShape shapes[3] = {
        {pad_points, 4U, 0, true}, {wide_points, 4U, 0, true},
        {thin_points, 2U, 100 * UM, false}};
    /* At the end in the pour, at the track, and without copper. */
    const CpGeomPort edges[3] = {
        {.at = {4 * MM + 2 * UM, 500 * UM}}, {.at = {520 * UM, MM + 2 * UM}},
        {.at = {-2 * UM, 500 * UM}}};
    const CpGeomPort from = {.at = {500 * UM, 500 * UM}};
    const CpGeomPort wide = {.at = {15 * MM, 500 * UM}};
    const CpGeomPort thin = {.at = thin_points[1]};
    CpGeomStatus status = CP_GEOM_NOT_READY;
    board_reset();
    CHECK(board_layer(shapes, 3U) == CP_GEOM_OK && board_net() == CP_GEOM_OK, "a pad");
    CpGeomNeck neck = neck_between(from, wide, &status);
    CHECK(status == CP_GEOM_OK && neck.width == MM, "the pad is the neck");
    const CpGeomEnds ends = {edges, 3U, &wide, 1U};
    CHECK(cp_geom_neck(&board.net, &ends, &neck) == CP_GEOM_OK && neck.width == 3 * MM
        && neck.ports_skipped == 1U, "the way starts at the best edge");
    const CpGeomEnds back = {&thin, 1U, edges, 3U};
    CHECK(cp_geom_neck(&board.net, &back, &neck) == CP_GEOM_OK && neck.width == 200 * UM,
        "the track on the pad counts");
}

/* The circle must cover the port. */
static void test_port_circle(void)
{
    static const CpBoardPoint plane_points[4] = {
        {0, 0}, {40 * MM, 0}, {40 * MM, 10 * MM}, {0, 10 * MM}};
    /* 0.8 mm wide at x = 0. The sine of the angle to the middle line is 0.6. */
    static const CpBoardPoint cone_points[6] = {
        {0, -400 * UM}, {8 * MM, -6400 * UM}, {40 * MM, -6400 * UM}, {40 * MM, 6400 * UM},
        {8 * MM, 6400 * UM}, {0, 400 * UM}};
    const CpGeomShape plane = {plane_points, 4U, 0, true};
    const CpGeomShape cone = {cone_points, 6U, 0, true};
    const CpGeomPort end = {.at = {39 * MM, 5 * MM}};
    const CpGeomPort side = {.at = {MM, 5 * MM}};
    const CpGeomPort corner = {.at = {500 * UM, 500 * UM}};
    const CpGeomPort thin = {.at = {0, 0}};
    CpGeomStatus status = CP_GEOM_NOT_READY;
    board_reset();
    CHECK(board_layer(&plane, 1U) == CP_GEOM_OK && board_net() == CP_GEOM_OK, "a plane");
    CpGeomNeck neck = neck_between(side, end, &status);
    CHECK(status == CP_GEOM_OK && near(neck.width, 10 * MM, 4), "the width of the plane");
    /* The radius r is (r - 0.5 mm) * sqrt(2). The circle can miss the port by
     * 1000 nm and 1 / 128 of the radius. */
    neck = neck_between(corner, end, &status);
    CHECK(status == CP_GEOM_OK && near(neck.width, 3450 * UM, 50 * UM)
        && neck.from.x + neck.to.x < 4 * MM, "a port in a corner");
    board_reset();
    CHECK(board_layer(&cone, 1U) == CP_GEOM_OK && board_net() == CP_GEOM_OK, "a cone");
    neck = neck_between(thin, end, &status);
    CHECK(status == CP_GEOM_OK && near(neck.width, 1620 * UM, 25 * UM)
        && near(neck.from.y, -neck.to.y, 5 * UM), "the narrow end of a cone");
}

/* A tip of copper on an inner layer, a plane on the next one, and a via between
 * them 1 mm from the tip. The sine of half of the angle at the tip is 0.6. A circle
 * that touches both edges has its center at c and the radius 0.6 * c. It covers the
 * position p at c - 0.6 * c = p, so its width is 3 * p, and it touches the edges at
 * x = 0.64 * 2.5 * p. */
static void test_tip(void)
{
    static const CpBoardPoint tip_points[5] = {
        {0, 0}, {8 * MM, -6 * MM}, {40 * MM, -6 * MM}, {40 * MM, 6 * MM}, {8 * MM, 6 * MM}};
    static const CpBoardPoint plane_points[4] = {
        {-9 * MM, -9 * MM}, {40 * MM, -9 * MM}, {40 * MM, 9 * MM}, {-9 * MM, 9 * MM}};
    const CpGeomShape tip = {tip_points, 5U, 0, true};
    const CpGeomShape plane = {plane_points, 4U, 0, true};
    const CpBoardPoint hole = {MM, 0};
    const CpGeomPort above = {.at = {30 * MM, 0}, .layer = 1U};
    const CpGeomPort below = {.at = {30 * MM, 0}, .layer = 2U};
    /* The best position is not the first one. */
    const CpGeomPort list[3] = {
        {.at = {MM / 2, 0}, .layer = 2U}, {.at = {2 * MM, 0}, .layer = 2U},
        {.at = {MM, 0}, .layer = 2U}};
    const CpGeomEnds ends[2] = {{list, 3U, &below, 1U}, {&below, 1U, list, 3U}};
    CpGeomStatus status = CP_GEOM_NOT_READY;
    board_reset();
    CHECK(board_layer(NULL, 0U) == CP_GEOM_OK && board_layer(&plane, 1U) == CP_GEOM_OK
        && board_layer(&tip, 1U) == CP_GEOM_OK, "a plane and a tip");
    board_link(hole, 6U, 9 * MM);
    CHECK(board_net() == CP_GEOM_OK, "a via near the tip");
    const CpGeomPath path = path_between(above, below, &status);
    CHECK(status == CP_GEOM_OK && path.length == 59 * MM && path.vertical == MM,
        "the distance between two inner layers");
    for (int i = 0; i < 2; ++i) {
        const CpGeomNeck neck =
            neck_between(i == 0 ? above : below, i == 0 ? below : above, &status);
        CHECK(status == CP_GEOM_OK && near(neck.width, 3 * MM, 25 * UM) && neck.link == -1
            && neck.layer == 2U && near(neck.from.x, 1600 * UM, 50 * UM)
            && near(neck.from.y, -neck.to.y, 50 * UM), "the copper around the via");
    }
    for (int i = 0; i < 2; ++i) {
        CpGeomNeck neck = {.width = -1};
        CHECK(cp_geom_neck(&board.net, &ends[i], &neck) == CP_GEOM_OK
            && near(neck.width, 6 * MM, 50 * UM) && near(neck.from.x, 3200 * UM, 100 * UM),
            "the best of three positions");
    }
}

static void test_layers(void)
{
    static const CpBoardPoint top_points[2] = {{0, 0}, {10 * MM, 0}};
    static const CpBoardPoint low_points[2] = {{10 * MM, 0}, {10 * MM, 5 * MM}};
    const CpGeomShape top = {top_points, 2U, 300 * UM, false};
    const CpGeomShape low = {low_points, 2U, 400 * UM, false};
    const CpGeomPort from = {.at = top_points[0], .layer = 0U};
    const CpGeomPort to = {.at = low_points[1], .layer = 2U};
    const CpGeomPort wrong = {.at = low_points[1], .layer = 3U};
    CpGeomStatus status = CP_GEOM_NOT_READY;
    board_reset();
    CHECK(board_layer(&top, 1U) == CP_GEOM_OK && board_layer(NULL, 0U) == CP_GEOM_OK
        && board_layer(&low, 1U) == CP_GEOM_OK, "three layers");
    CHECK(board_net() == CP_GEOM_OK, "no via");
    (void)path_between(from, to, &status);
    CHECK(status == CP_GEOM_NOT_CONNECTED, "layers without a via");
    board_link(low_points[0], 7U, 200 * UM);
    CHECK(board_net() == CP_GEOM_OK && board.net.joints == 2U && board.net.joints_skipped == 1U,
        "a via with one layer without copper");
    CpGeomPath path = path_between(from, to, &status);
    CHECK(status == CP_GEOM_OK && path.length == 17 * MM && path.vertical == 2 * MM
        && path.link_count == 1U && path.stop_count == 4U && path.stops[1].layer == 0U
        && path.stops[2].layer == 2U, "a path through a via");
    CpGeomNeck neck = neck_between(from, to, &status);
    CHECK(status == CP_GEOM_OK && neck.width == 200 * UM && neck.link == 0
        && same(neck.from, 10 * MM, 0), "the via is the neck");
    board.links[0].width = INT32_MAX;
    CHECK(board_net() == CP_GEOM_OK, "a via without a limit");
    neck = neck_between(from, to, &status);
    CHECK(status == CP_GEOM_OK && near(neck.width, 600 * UM, 2 * CP_GEOM_ROUND_ERROR_NM)
        && neck.link == -1,
        "the narrower track is the neck");
    (void)path_between(from, wrong, &status);
    CHECK(status == CP_GEOM_BAD_INPUT, "a layer that the net does not have");
    board.links[0].layers = 8U;
    CHECK(board_net() == CP_GEOM_BAD_INPUT, "a link to a layer that is not there");
    (void)path_between(from, to, &status);
    CHECK(status != CP_GEOM_OK, "a net with a problem has no path");
}

static void test_ports(void)
{
    const CpGeomPort good = {.at = {MM, MM}};
    const CpGeomPort off = {.at = {-MM, MM}};
    const CpGeomPort list[2] = {off, good};
    const CpGeomPort end = {.at = {5 * MM, 4 * MM}};
    CpGeomEnds ends = {list, 2U, &end, 1U};
    CpGeomPath path = {.stops = board.stops, .stop_capacity = 1U};
    board_reset();
    CHECK(board_layer(&pour, 1U) == CP_GEOM_OK && board_net() == CP_GEOM_OK, "a plane");
    CHECK(cp_geom_path(&board.net, &ends, &path) == CP_GEOM_CUT && path.length == 5 * MM
        && path.stop_count == 2U && path.ports_skipped == 1U, "a port without copper");
    ends.from_count = 1U;
    CHECK(cp_geom_path(&board.net, &ends, &path) == CP_GEOM_OFF_COPPER
        && path.ports_skipped == 1U, "an end without copper");
    ends.from_count = 0U;
    CHECK(cp_geom_path(&board.net, &ends, &path) == CP_GEOM_BAD_INPUT, "an end without ports");
    ends.from = &end;
    ends.from_count = 1U;
    path.stop_capacity = TEST_STOPS;
    CHECK(cp_geom_path(&board.net, &ends, &path) == CP_GEOM_OK && path.length == 0,
        "a path to the same point");
    board.memory.step_capacity = 1U;
    ends.from = &good;
    CHECK(cp_geom_path(&board.net, &ends, &path) == CP_GEOM_FULL, "a small queue");
    CHECK(cp_geom_path(&board.net, &ends, &path) != CP_GEOM_CUT, "it is no cut list");
}

/* A mesh serves only the last net. */
/* The width of a contact limits a way that starts or ends there. */
static void test_contact_ports(void)
{
    static const CpBoardPoint corners[4] = {{0, 0}, {20 * MM, 0}, {20 * MM, 2 * MM}, {0, 2 * MM}};
    const CpGeomShape bar = {corners, 4U, 0, true};
    const CpGeomPort thin[2] = {
        {{5 * MM, 900 * UM}, 0U, 300 * UM}, {{6 * MM, 900 * UM}, 0U, 500 * UM}};
    const CpGeomPort open[2] = {{{15 * MM, MM}, 0U, 0}, {{16 * MM, MM}, 0U, 3 * MM}};
    CpGeomNeck neck = {.width = -1};
    board_reset();
    CHECK(board_layer(&bar, 1U) == CP_GEOM_OK && board_net() == CP_GEOM_OK, "one bar");
    for (uint32_t i = 0U; i < 4U; ++i) {
        const uint32_t count = i / 2U + 1U;
        const CpGeomEnds ends = {
            i % 2U == 0U ? thin : open, count, i % 2U == 0U ? open : thin, count};
        const CpBoardPoint at = thin[count - 1U].at;
        CHECK(cp_geom_neck(&board.net, &ends, &neck) == CP_GEOM_OK
            && neck.width == (i < 2U ? 300 : 500) * UM && neck.link == -1
            && neck.from.x == at.x && neck.from.y == at.y
            && neck.to.x == at.x && neck.to.y == at.y, "the widest contact is the neck");
    }
    const CpGeomEnds wide = {&open[0], 1U, &open[1], 1U};
    CHECK(cp_geom_neck(&board.net, &wide, &neck) == CP_GEOM_OK && neck.width == 2 * MM
        && neck.from.x == neck.to.x && llabs((long long)neck.from.y - neck.to.y) == 2 * MM,
        "the bar is narrower than the contact");
}

static void test_stamps(void)
{
    const CpGeomPort from = {.at = {MM, MM}};
    const CpGeomPort to = {.at = {5 * MM, 4 * MM}};
    CpGeomStatus status = CP_GEOM_NOT_READY;
    board_reset();
    (void)path_between(from, to, &status);
    CHECK(status == CP_GEOM_NOT_READY, "a zeroed net is not ready");
    CHECK(board_layer(&pour, 1U) == CP_GEOM_OK && board_net() == CP_GEOM_OK, "a net");
    CpGeomNet other = board.net;
    CHECK(cp_geom_net_init(&other) == CP_GEOM_OK, "another net with the same mesh");
    (void)path_between(from, to, &status);
    CHECK(status == CP_GEOM_NOT_READY, "the first net lost its mesh");
    CHECK(board_net() == CP_GEOM_OK, "start the first net again");
    (void)path_between(from, to, &status);
    CHECK(status == CP_GEOM_OK, "the net has its mesh again");
    board.net.layer_count = 0U;
    CHECK(board_layer(&pour, 1U) == CP_GEOM_OK, "build the mesh again");
    (void)path_between(from, to, &status);
    CHECK(status == CP_GEOM_NOT_READY, "the new mesh has no links");
}

static void test_hand_cases(void)
{
    test_distance();
    test_depth_and_box();
    test_input();
    test_arc();
    test_small_arcs();
    test_join();
    test_hole();
    test_cover();
    test_thin_direction();
    test_larger_mesh();
    test_mesh_status();
    test_split_pour();
    test_narrowed_pour();
    test_spokes();
    test_port_area();
    test_port_circle();
    test_tip();
    test_layers();
    test_ports();
    test_contact_ports();
    test_stamps();
}

/* One argument selects the group of tests, so that they can run in parallel. */
int main(int argc, char **argv)
{
    const char *group = argc == 2 ? argv[1] : "";
    if (strcmp(group, "cases") == 0) {
        test_hand_cases();
        test_limits();
    } else if (strcmp(group, "faults") == 0) {
        test_corrected_faults();
        test_touching_areas();
    } else if (strcmp(group, "random") == 0) {
        test_random_copper();
        test_moving_circle();
    } else {
        fputs("usage: copperline-geom-tests cases|faults|random\n", stderr);
        return 2;
    }
    if (failures == 0) {
        printf("PASS copper geometry: %s\n", group);
    }
    return failures == 0 ? 0 : 1;
}
