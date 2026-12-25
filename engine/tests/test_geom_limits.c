/* Input that is not correct, arrays that are too small, and positions at a corner of
 * the copper. */
#include <math.h>
#include <stdlib.h>
#include "geom_testing.h"

enum {
    MM = 1000000,
    PORTS = CP_GEOM_MAX_PORTS + 1,
    ROUND_POINTS = 24
};

static const CpBoardPoint plane_points[4] = {
    {0, 0}, {20 * MM, 0}, {20 * MM, 10 * MM}, {0, 10 * MM}};
static const CpBoardPoint track_points[2] = {{18 * MM, 5 * MM}, {30 * MM, 9 * MM}};
static const CpBoardPoint pad_point[1] = {{30 * MM, 9 * MM}};
/* These overlap, so the mesh has crossing outlines, curves and corners to remove. */
static const CpGeomShape copper[3] = {
    {plane_points, 4U, 0, true}, {track_points, 2U, MM / 2, false},
    {pad_point, 1U, 2 * MM, false}};

/* ---- Small arrays ----------------------------------------------------------- */

typedef enum {
    VERTICES = 0,
    TRIANGLES = 1,
    LINES = 2,
    STEPS = 3,
    ARRAYS = 4
} Array;

static uint32_t *capacity_of(Array array)
{
    switch (array) {
    case VERTICES:
        return &board.memory.vertex_capacity;
    case TRIANGLES:
        return &board.memory.triangle_capacity;
    case LINES:
        return &board.memory.line_capacity;
    case STEPS:
    case ARRAYS:
    default:
        return &board.memory.step_capacity;
    }
}

/* Build two layers and measure with this capacity of one array. */
static CpGeomStatus measure_with(Array array, uint32_t capacity)
{
    const CpGeomPort from = {.at = {MM, MM}, .layer = 0U};
    const CpGeomPort to = {.at = {MM, 9 * MM}, .layer = 1U};
    const CpGeomEnds ends = {&from, 1U, &to, 1U};
    CpGeomPath path = {.stops = board.stops, .stop_capacity = TEST_STOPS};
    CpGeomNeck neck = {.width = -1};
    board_reset();
    *capacity_of(array) = capacity;
    CpGeomStatus status = board_layer(copper, 3U);
    if (status == CP_GEOM_OK) {
        status = board_layer(copper, 3U);
    }
    if (status == CP_GEOM_OK) {
        board_link(pad_point[0], 3U, MM);
        status = board_net();
    }
    if (status == CP_GEOM_OK) {
        status = cp_geom_path(&board.net, &ends, &path);
    }
    if (status == CP_GEOM_OK) {
        status = cp_geom_neck(&board.net, &ends, &neck);
        CHECK(status != CP_GEOM_OK || (path.link_count == 1U && neck.width > 999990
                                       && neck.width <= MM), "the track is the neck");
    }
    return status;
}

/* An array that is too small gives CP_GEOM_FULL, for each capacity up to the first
 * one that is sufficient. */
static void test_small_arrays(void)
{
    for (int array = 0; array < ARRAYS; ++array) {
        uint32_t capacity = 0U;
        CpGeomStatus status = measure_with((Array)array, capacity);
        while (status == CP_GEOM_FULL && capacity < 5000U) {
            capacity++;
            status = measure_with((Array)array, capacity);
        }
        CHECK(status == CP_GEOM_OK && capacity > 8U, "a capacity that is sufficient");
        CHECK(measure_with((Array)array, 2U * capacity) == CP_GEOM_OK, "a larger capacity");
    }
}

/* ---- Input ------------------------------------------------------------------ */

static void test_wrong_shapes(void)
{
    static const CpBoardPoint far[1] = {{CP_GEOM_MAX_NM + 1, 0}};
    static const CpBoardPoint flat[3] = {{0, 0}, {3 * MM, 0}, {9 * MM, 0}};
    static CpBoardPoint list[CP_GEOM_ARC_POINTS];
    const CpGeomShape good = copper[1];
    const CpGeomShape bad = {plane_points, 0U, 0, false};
    const CpGeomArc beyond = {far[0], flat[0], flat[1]};
    const CpGeomArc line = {flat[0], flat[1], flat[2]};
    CpGeomGap gap = {-1, {0, 0}, {0, 0}};
    int64_t value = -1;
    uint32_t count = 9U;
    CHECK(cp_geom_distance(&good, &bad, &gap) == CP_GEOM_BAD_INPUT
        && cp_geom_distance(&bad, &good, &gap) == CP_GEOM_BAD_INPUT
        && cp_geom_distance(&good, &good, NULL) == CP_GEOM_BAD_INPUT, "a distance");
    CHECK(cp_geom_depth(&bad, flat[0], &value) == CP_GEOM_BAD_INPUT
        && cp_geom_depth(&good, flat[0], NULL) == CP_GEOM_BAD_INPUT
        && cp_geom_depth(&good, far[0], &value) == CP_GEOM_OUT_OF_RANGE, "a depth");
    CHECK(cp_geom_arc(NULL, list, CP_GEOM_ARC_POINTS, &count) == CP_GEOM_BAD_INPUT
        && cp_geom_arc(&beyond, list, CP_GEOM_ARC_POINTS, &count) == CP_GEOM_OUT_OF_RANGE
        && cp_geom_arc_length(NULL, &value) == CP_GEOM_BAD_INPUT
        && cp_geom_arc_length(&line, NULL) == CP_GEOM_BAD_INPUT
        && cp_geom_arc_length(&beyond, &value) == CP_GEOM_OUT_OF_RANGE, "an arc");
    CHECK(cp_geom_arc(&line, list, CP_GEOM_ARC_POINTS, &count) == CP_GEOM_OK && count == 3U
        && list[1].x == 3 * MM && cp_geom_arc_length(&line, &value) == CP_GEOM_OK
        && value == 9 * MM, "three points on one line");
}

static void test_wrong_mesh(void)
{
    static const CpBoardPoint line[2] = {{MM, MM}, {9 * MM, MM}};
    static const CpBoardPoint far = {CP_GEOM_MAX_NM + 1, 0};
    const CpGeomShape bad = {line, 0U, 0, false};
    const CpGeomShape inside = {line, 2U, MM / 4, false};
    CpGeomMesh mesh = {.status = CP_GEOM_NOT_READY};
    CpGeomGap gap = {-1, {0, 0}, {0, 0}};
    CpGeomOpening opening = {{0, 0}, {0, 0}, 0, 0};
    CpGeomCover cover = {.openings = &opening, .capacity = 1U};
    int32_t part = 0;
    int64_t area = 0;
    board_reset();
    CHECK(cp_geom_edge_distance(&mesh, &inside, CP_GEOM_EDGE_ANY, &gap) == CP_GEOM_NOT_READY
        && cp_geom_cover(&mesh, line, 2U, &cover) == CP_GEOM_NOT_READY
        && cp_geom_part_area(&mesh, 1, &area) == CP_GEOM_NOT_READY
        && cp_geom_mesh_finish(&mesh) == CP_GEOM_NOT_READY, "a mesh that is not finished");
    CHECK(board_layer(copper, 3U) == CP_GEOM_OK, "copper");
    const CpGeomMesh *good = &board.layers[0];
    CHECK(cp_geom_mesh_distance(good, &inside, NULL) == CP_GEOM_BAD_INPUT
        && cp_geom_edge_distance(good, &inside, CP_GEOM_EDGE_ANY, NULL) == CP_GEOM_BAD_INPUT
        && cp_geom_part_at(good, line[0], NULL) == CP_GEOM_BAD_INPUT
        && cp_geom_part_area(good, 1, NULL) == CP_GEOM_BAD_INPUT, "no place for the result");
    CHECK(cp_geom_mesh_distance(good, &bad, &gap) == CP_GEOM_BAD_INPUT
        && cp_geom_edge_distance(good, &bad, CP_GEOM_EDGE_ANY, &gap) == CP_GEOM_BAD_INPUT
        && cp_geom_cover(good, NULL, 2U, &cover) == CP_GEOM_BAD_INPUT
        && cp_geom_part_at(good, far, &part) == CP_GEOM_OUT_OF_RANGE
        && cp_geom_part_area(good, 0, &area) == CP_GEOM_BAD_INPUT
        && cp_geom_part_area(good, 2, &area) == CP_GEOM_BAD_INPUT
        && cp_geom_part_area(good, -1, &area) == CP_GEOM_BAD_INPUT, "wrong input for a mesh");
    CHECK(cp_geom_plane_edge(&mesh, &inside, NULL, &gap, &part) == CP_GEOM_NOT_READY
        && cp_geom_plane_edge(good, &bad, NULL, &gap, &part) == CP_GEOM_BAD_INPUT
        && cp_geom_plane_edge(good, &inside, NULL, NULL, &part) == CP_GEOM_BAD_INPUT
        && cp_geom_plane_edge(good, &inside, NULL, &gap, NULL) == CP_GEOM_BAD_INPUT,
          "wrong input for the edge of a plane");
    cover.openings = NULL;
    CHECK(cp_geom_cover(good, line, 2U, &cover) == CP_GEOM_BAD_INPUT, "no place for the openings");
    CHECK(board_layer(copper, 0U) == CP_GEOM_OK
        && cp_geom_plane_edge(&board.layers[1], &inside, NULL, &gap, &part)
               == CP_GEOM_NOT_CONNECTED, "a plane without copper");
    CHECK(cp_geom_mesh_distance(good, &inside, &gap) == CP_GEOM_OK && gap.distance == 0
        && gap.from.x == gap.to.x && gap.from.y == gap.to.y, "a shape on the copper");
    CHECK(cp_geom_mesh_finish(&board.layers[0]) == CP_GEOM_BAD_INPUT
        && cp_geom_mesh_add(&board.layers[0], &inside) != CP_GEOM_OK, "the mesh is finished");
    board.memory.vertices = NULL;
    CHECK(cp_geom_mesh_begin(&mesh, &board.memory) == CP_GEOM_BAD_INPUT, "no arrays");
}

static void test_wrong_net(void)
{
    CpGeomPort ports[2] = {{.at = {MM, MM}}, {.at = {CP_GEOM_MAX_NM + 1, 0}}};
    CpGeomEnds ends = {ports, 1U, ports, 1U};
    CpGeomNeck neck = {.width = -1};
    board_reset();
    CHECK(board_net() == CP_GEOM_BAD_INPUT, "a net without a layer");
    CHECK(cp_geom_neck(&board.net, &ends, &neck) != CP_GEOM_OK, "no neck without a net");
    CHECK(board_layer(copper, 3U) == CP_GEOM_OK, "copper");
    board_link(plane_points[0], 1U, MM);
    board.net.state_capacity = 0U;
    CHECK(board_net() == CP_GEOM_FULL, "too few places for the links");
    board.net.state_capacity = 1U;
    CHECK(board_net() == CP_GEOM_OK, "one place is sufficient");
    board.links[0].width = 0;
    CHECK(board_net() == CP_GEOM_BAD_INPUT, "a link without a width");
    board.links[0].width = 1;
    board.links[0].at = ports[1].at;
    CHECK(board_net() == CP_GEOM_OUT_OF_RANGE, "a link that is too far");
    board.links[0].at = plane_points[0];
    CHECK(board_net() == CP_GEOM_OK, "a good link");
    CpGeomNet other = board.net;
    CpGeomNet single;
    CHECK(cp_geom_net_layer(&board.net, 1U, &single) == CP_GEOM_BAD_INPUT
        && cp_geom_net_layer(&board.net, 0U, &single) == CP_GEOM_OK
        && single.layer_count == 1U, "one layer of the net");
    board.net.links = NULL;
    CHECK(board_net() == CP_GEOM_BAD_INPUT, "links without an array");
    board.net = other;
    board.net.state = NULL;
    CHECK(board_net() == CP_GEOM_BAD_INPUT, "links without their states");
    board.net = other;
    board.links[0].layers = 0U;
    CHECK(board_net() == CP_GEOM_BAD_INPUT, "a link without a layer");
    board.links[0].layers = 1U;
    CHECK(board_net() == CP_GEOM_OK, "a good link again");
    ends.to = &ports[1];
    CHECK(cp_geom_neck(&board.net, &ends, &neck) == CP_GEOM_OUT_OF_RANGE, "a port too far");
    ends.to = NULL;
    CHECK(cp_geom_neck(&board.net, &ends, &neck) == CP_GEOM_BAD_INPUT, "no ports");
    board.layers[0].memory = NULL;
    board.layers[1] = board.layers[0];
    board.layers[0].memory = &board.memory;
    board.net.layer_count = 2U;
    CHECK(board_net() == CP_GEOM_BAD_INPUT, "two memories");
    board.layers[1].status = CP_GEOM_CROSSED;
    CHECK(board_net() == CP_GEOM_CROSSED, "a layer with a problem");
}

/* ---- Order ------------------------------------------------------------------ */

/* The distance does not depend on the order of the shapes and of their points. The
 * nearest points are two ends, or an end and the middle of the other line. */
static void test_orders(void)
{
    static const CpBoardPoint base[2] = {{0, 0}, {10 * MM, 0}};
    static const CpBoardPoint others[3][2] = {
        {{13 * MM, 4 * MM}, {20 * MM, 9 * MM}}, {{-3 * MM, 4 * MM}, {-9 * MM, 9 * MM}},
        {{4 * MM, 5 * MM}, {2 * MM, 9 * MM}}};
    static const CpBoardPoint nearest[3] = {{10 * MM, 0}, {0, 0}, {4 * MM, 0}};
    for (int i = 0; i < 3; ++i) {
        for (int order = 0; order < 8; ++order) {
            const bool swap = (bool)((order & 1) != 0);
            const int first = (order & 2) / 2;
            const int second = (order & 4) / 4;
            const CpBoardPoint one[2] = {base[first], base[1 - first]};
            const CpBoardPoint two[2] = {others[i][second], others[i][1 - second]};
            const CpGeomShape line = {one, 2U, 0, false};
            const CpGeomShape other = {two, 2U, MM, false};
            CpGeomGap gap = {-1, {0, 0}, {0, 0}};
            CHECK(cp_geom_distance(swap ? &other : &line, swap ? &line : &other, &gap)
                == CP_GEOM_OK && gap.distance == 4 * MM, "a distance in each order");
            const CpBoardPoint at = swap ? gap.to : gap.from;
            CHECK(at.x == nearest[i].x && at.y == nearest[i].y, "the point on the first line");
        }
    }
    const CpGeomShape plane = {plane_points, 4U, 0, true};
    const CpGeomShape via = {track_points, 1U, MM, false};
    CpGeomGap gap = {-1, {0, 0}, {0, 0}};
    CHECK(cp_geom_distance(&plane, &via, &gap) == CP_GEOM_OK && gap.distance == 0
        && cp_geom_distance(&via, &plane, &gap) == CP_GEOM_OK && gap.distance == 0,
        "a shape in an area");
}

/* ---- Many ports and corners ------------------------------------------------- */

/* The distance to the nearest of many ports, and one port too many. */
static void test_many_ports(void)
{
    static CpGeomPort ports[PORTS];
    const CpGeomPort from = {.at = {MM, 5 * MM}};
    CpGeomPath path = {.stops = board.stops, .stop_capacity = TEST_STOPS};
    board_reset();
    CHECK(board_layer(copper, 3U) == CP_GEOM_OK && board_net() == CP_GEOM_OK, "copper");
    for (int32_t i = 0; i < PORTS; ++i) {
        ports[i].at.x = 19 * MM - 10000 * i;
        ports[i].at.y = 5 * MM;
        ports[i].layer = 0U;
    }
    CpGeomEnds ends = {&from, 1U, ports, CP_GEOM_MAX_PORTS};
    CHECK(cp_geom_path(&board.net, &ends, &path) == CP_GEOM_OK
        && path.length == 18 * MM - 10000 * (CP_GEOM_MAX_PORTS - 1), "the nearest port");
    ends.to_count = (uint32_t)PORTS;
    CHECK(cp_geom_path(&board.net, &ends, &path) == CP_GEOM_BAD_INPUT, "too many ports");
}

/* One end of a neck: count ports in a line. Each one is wider than the one before it. */
static void ports_of_neck(CpGeomPort *ports, int32_t count, CpGeomPort first, bool back)
{
    for (int32_t i = 0; i < count; ++i) {
        CpGeomPort *port = &ports[back ? count - 1 - i : i];
        *port = first;
        port->at.x += MM / 1000 * i;
        port->width += MM / 1000 * i;
    }
}

/* Up to the most ports on both ends of a neck. The widest one is the last one or the first
 * one. All ports of one end are wider than those of the other end, so the widest port of the
 * other end limits the way, and a circle in a wrong place changes the result. */
static void test_many_ports_of_neck(void)
{
    static CpGeomPort ports[2][CP_GEOM_MAX_PORTS];
    static const int32_t counts[6][2] = {
        {CP_GEOM_MAX_PORTS, CP_GEOM_MAX_PORTS}, {CP_GEOM_MAX_PORTS, 1}, {1, CP_GEOM_MAX_PORTS},
        {CP_GEOM_MAX_PORTS, 300}, {300, CP_GEOM_MAX_PORTS}, {1, 1}};
    board_reset();
    CHECK(board_layer(copper, 3U) == CP_GEOM_OK && board_net() == CP_GEOM_OK, "copper");
    for (int32_t i = 0; i < 48; ++i) {
        const int32_t *count = counts[i / 8];
        const int32_t more = (i & 1) != 0 ? MM : 0;
        const CpGeomPort from = {{MM, 5 * MM}, 0U, MM / 1000 + more};
        const CpGeomPort to = {{18 * MM, 5 * MM}, 0U, MM / 1000 + MM - more};
        ports_of_neck(ports[0], count[0], from, (bool)((i & 2) != 0));
        ports_of_neck(ports[1], count[1], to, (bool)((i & 4) != 0));
        const int32_t last[2] = {MM / 1000 * (count[0] - 1), MM / 1000 * (count[1] - 1)};
        const bool second = (bool)(to.width + last[1] < from.width + last[0]);
        const int32_t x = second ? to.at.x + last[1] : from.at.x + last[0];
        const int32_t width = second ? to.width + last[1] : from.width + last[0];
        const CpGeomEnds ends = {ports[0], (uint32_t)count[0], ports[1], (uint32_t)count[1]};
        CpGeomNeck neck;
        CHECK(cp_geom_neck(&board.net, &ends, &neck) == CP_GEOM_OK && neck.width == width
            && neck.from.x == x && neck.to.x == x && neck.from.y == 5 * MM
            && neck.ports_skipped == 0U, "the widest ports");
    }
}

/* Lines and paths from a corner of the copper, in all directions. A corner belongs to
 * several triangles, and the line goes into only one of them. The copper is a round
 * plane with a round hole, and each corner of the hole is a start. */
static void test_starts_at_corners(void)
{
    static const double turn = 6.28318530717958647692;
    CpBoardPoint outer[ROUND_POINTS + 1];
    CpBoardPoint inner[ROUND_POINTS + 1];
    CpBoardPoint ring[2 * ROUND_POINTS + 2];
    for (int32_t i = 0; i <= ROUND_POINTS; ++i) {
        const double angle = turn * (double)(i % ROUND_POINTS) / (double)ROUND_POINTS;
        outer[i].x = (int32_t)lround(9.0 * MM * cos(angle));
        outer[i].y = (int32_t)lround(9.0 * MM * sin(angle));
        inner[i].x = (int32_t)lround(3.0 * MM * cos(angle));
        inner[i].y = (int32_t)lround(3.0 * MM * sin(angle));
        ring[i] = outer[i];
        ring[2 * ROUND_POINTS + 1 - i] = inner[i];
    }
    const CpGeomShape shape = {ring, 2U * (uint32_t)ROUND_POINTS + 2U, 0, true};
    CpGeomOpening openings[4];
    CpGeomCover cover = {.openings = openings, .capacity = 4U};
    CpGeomPath path = {.stops = board.stops, .stop_capacity = TEST_STOPS};
    board_reset();
    CHECK(board_layer(&shape, 1U) == CP_GEOM_OK && board_net() == CP_GEOM_OK
        && board.layers[0].hole_count == 1U, "a ring");
    for (int32_t i = 0; i < ROUND_POINTS; ++i) {
        for (int32_t j = 0; j < ROUND_POINTS; ++j) {
            /* A line between two corners of the hole is in the hole. */
            const CpBoardPoint line[2] = {inner[i], inner[j]};
            const CpGeomPort from = {.at = inner[i]};
            const CpGeomPort to = {.at = inner[j]};
            const CpGeomEnds ends = {&from, 1U, &to, 1U};
            const int32_t steps = abs(i - j) < ROUND_POINTS / 2
                ? abs(i - j) : ROUND_POINTS - abs(i - j);
            const double side = 6.0 * MM * sin(0.5 * turn / (double)ROUND_POINTS);
            if (i == j) {
                continue;
            }
            CHECK(cp_geom_cover(&board.layers[0], line, 2U, &cover) == CP_GEOM_OK
                && cover.open_length == (steps == 1 ? 0 : cover.length)
                && cover.count == (steps == 1 ? 0U : 1U), "a line in the hole");
            CHECK(cp_geom_path(&board.net, &ends, &path) == CP_GEOM_OK
                && fabs((double)path.length - side * (double)steps) <= 2.0 * (double)steps,
                "a path around the hole");
        }
        for (int32_t j = 0; j < ROUND_POINTS; ++j) {
            /* A line to the outer edge goes through the hole when it starts there. */
            const CpBoardPoint line[2] = {inner[i], outer[j]};
            const CpBoardPoint back[2] = {outer[j], inner[i]};
            CpGeomCover other = {.openings = openings, .capacity = 4U};
            CHECK(cp_geom_cover(&board.layers[0], line, 2U, &cover) == CP_GEOM_OK
                && cp_geom_cover(&board.layers[0], back, 2U, &other) == CP_GEOM_OK
                && cover.count == other.count
                && llabs(cover.open_length - other.open_length) <= 2, "both directions");
        }
    }
}

/* A triangle of copper touches the plane at only one point, the top of a notch. No
 * copper connects them, but a path in the plane bends around this point. */
static void test_touching_corner(void)
{
    static const CpBoardPoint notched[7] = {
        {0, 0}, {6 * MM, 0}, {10 * MM, 5 * MM}, {14 * MM, 0}, {20 * MM, 0}, {20 * MM, 9 * MM},
        {0, 9 * MM}};
    static const CpBoardPoint piece[3] = {{8 * MM, 0}, {12 * MM, 0}, {10 * MM, 5 * MM}};
    const CpGeomShape shapes[2] = {{notched, 7U, 0, true}, {piece, 3U, 0, true}};
    const CpGeomPort left = {.at = {4 * MM, MM}};
    const CpGeomPort right = {.at = {16 * MM, MM}};
    const CpGeomPort alone = {.at = {10 * MM, MM}};
    CpGeomEnds ends = {&left, 1U, &right, 1U};
    CpGeomPath path = {.stops = board.stops, .stop_capacity = TEST_STOPS};
    for (uint32_t i = 0U; i < 2U; ++i) {
        const CpGeomShape order[2] = {shapes[i], shapes[1U - i]};
        board_reset();
        CHECK(board_layer(order, 2U) == CP_GEOM_OK && board_net() == CP_GEOM_OK
            && board.layers[0].piece_count == 2U, "two pieces that touch at a point");
        ends.to = &right;
        /* 2 * sqrt(6 * 6 + 4 * 4) mm */
        CHECK(cp_geom_path(&board.net, &ends, &path) == CP_GEOM_OK && path.length == 14422205
            && path.stop_count == 3U && path.stops[1].at.y == 5 * MM, "around the point");
        ends.to = &alone;
        CHECK(cp_geom_path(&board.net, &ends, &path) == CP_GEOM_NOT_CONNECTED,
            "a point does not connect");
    }
}

void test_limits(void)
{
    test_orders();
    test_touching_corner();
    test_small_arrays();
    test_wrong_shapes();
    test_wrong_mesh();
    test_wrong_net();
    test_many_ports();
    test_many_ports_of_neck();
    test_starts_at_corners();
}
