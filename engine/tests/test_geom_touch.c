/* Copper that touches itself or other copper at only one point. No path goes through
 * this point, but the point must also not end a path beside it. */
#include <math.h>
#include <stdlib.h>
#include "geom_testing.h"

enum {
    MM = 1000000,
    SIDE = 8, /* Cells in one direction. */
    PLACES = SIDE + 2, /* With an empty cell on each side. */
    CORNERS = 4,
    BOARDS = 400,
    CUT = 200
};

typedef struct {
    CpBoardPoint points[2 * CORNERS];
} Outline;

static bool cells[PLACES][PLACES];
static Outline outlines[SIDE * SIDE];
static CpGeomShape shapes[SIDE * SIDE];

static CpGeomStatus path_of(CpGeomPort from, CpGeomPort to, int64_t *length)
{
    const CpGeomEnds ends = {&from, 1U, &to, 1U};
    CpGeomPath path = {.stops = board.stops, .stop_capacity = TEST_STOPS};
    const CpGeomStatus status = cp_geom_path(&board.net, &ends, &path);
    *length = status == CP_GEOM_OK ? path.length : -1;
    return status;
}

/* ---- One place ------------------------------------------------------------- */

/* A band around three sides of a cell. Its ends touch at the corner (2, 1) mm. The
 * path goes around the corners (1, 1) and (2, 2), and never through (2, 1). */
static void compare_ways(void)
{
    enum { STEPS = 8 };
    for (int32_t i = 0; i < STEPS * STEPS * STEPS * STEPS; ++i) {
        const int32_t part[4] = {
            i % STEPS, i / STEPS % STEPS, i / (STEPS * STEPS) % STEPS, i / (STEPS * STEPS * STEPS)};
        const CpGeomPort from = {.at = {
            2 * MM + 50000 + part[0] * MM / STEPS, MM + 50000 + part[1] * MM / STEPS}};
        const CpGeomPort to = {.at = {
            MM + 50000 + part[2] * MM / STEPS, 50000 + part[3] * MM / STEPS}};
        const double expected = hypot((double)to.at.x - MM, (double)to.at.y - MM) + 2.0 * MM
            + hypot((double)from.at.x - 2.0 * MM, (double)from.at.y - 2.0 * MM);
        int64_t there = 0;
        int64_t back = 0;
        CHECK(path_of(from, to, &there) == CP_GEOM_OK && path_of(to, from, &back) == CP_GEOM_OK
            && there == back && fabs((double)there - expected) <= 1.0, "a path around a point");
    }
}

static void test_band(void)
{
    static const int32_t places[7][2] = {
        {0, 0}, {1, 0}, {0, 1}, {0, 2}, {1, 2}, {2, 2}, {2, 1}};
    static const CpBoardPoint line[13] = {
        {0, 0}, {MM, 0}, {2 * MM, 0}, {2 * MM, MM}, {MM, MM}, {MM, 2 * MM}, {2 * MM, 2 * MM},
        {2 * MM, MM}, {3 * MM, MM}, {3 * MM, 2 * MM}, {3 * MM, 3 * MM}, {0, 3 * MM}, {0, 2 * MM}};
    const CpGeomShape one = {line, 13U, 0, true};
    for (size_t i = 0U; i < 7U; ++i) {
        const int32_t x = places[i][0] * MM;
        const int32_t y = places[i][1] * MM;
        const Outline square = {{{x, y}, {x + MM, y}, {x + MM, y + MM}, {x, y + MM}}};
        outlines[i] = square;
        shapes[i].points = outlines[i].points;
        shapes[i].count = CORNERS;
        shapes[i].radius = 0;
        shapes[i].filled = true;
    }
    board_reset();
    CHECK(board_layer(shapes, 7U) == CP_GEOM_OK && board_net() == CP_GEOM_OK
        && board.layers[0].piece_count == 1U && board.layers[0].hole_count == 1U,
        "a band of squares");
    compare_ways();
    board_reset();
    CHECK(board_layer(&one, 1U) == CP_GEOM_OK && board_net() == CP_GEOM_OK
        && board.layers[0].piece_count == 1U, "a band with one outline");
    compare_ways();
}

/* The top of a notch in the plane touches a triangle. The way from the triangle goes
 * through two vias and a track on another layer, and then around this point. */
static void test_way_back(void)
{
    static const CpBoardPoint notched[7] = {
        {0, 0}, {6 * MM, 0}, {10 * MM, 5 * MM}, {14 * MM, 0}, {20 * MM, 0}, {20 * MM, 9 * MM},
        {0, 9 * MM}};
    static const CpBoardPoint track[2] = {{10 * MM, MM / 2}, {2 * MM, MM / 2}};
    const CpGeomShape low = {track, 2U, MM / 10, false};
    const CpGeomPort piece = {.at = {10 * MM, MM}};
    const CpGeomPort right = {.at = {16 * MM, MM}};
    for (int32_t gap = 0; gap <= 1000; gap += 500) {
        const CpBoardPoint corners[3] = {{8 * MM, 0}, {12 * MM, 0}, {10 * MM, 5 * MM - gap}};
        const CpGeomShape high[2] = {{notched, 7U, 0, true}, {corners, 3U, 0, true}};
        int64_t there = 0;
        int64_t back = 0;
        board_reset();
        CHECK(board_layer(high, 2U) == CP_GEOM_OK && board_layer(&low, 1U) == CP_GEOM_OK,
            "a plane with a triangle");
        board_link(track[0], 3U, MM);
        board_link(track[1], 3U, MM);
        CHECK(board_net() == CP_GEOM_OK && path_of(piece, right, &there) == CP_GEOM_OK
            && path_of(right, piece, &back) == CP_GEOM_OK, "a way with two vias");
        CHECK(there == back && llabs(there - board.depth[1] * 2 - 24889882) <= 1,
            "the length is the same with and without a gap");
    }
}

/* ---- Random cells ---------------------------------------------------------- */

static uint32_t next_value(uint32_t limit)
{
    static uint64_t state = 12345U;
    state ^= state << 13U;
    state ^= state >> 7U;
    state ^= state << 17U;
    return (uint32_t)(state >> 16U) % limit;
}

/* Two cells touch only at this corner. */
static bool is_touch(int32_t x, int32_t y, int32_t dx, int32_t dy)
{
    return (bool)(cells[y + dy][x + dx] && !cells[y][x + dx] && !cells[y + dy][x]);
}

/* The outline of a cell. With cut, a corner that only touches loses a small piece. */
static uint32_t draw_cell(int32_t x, int32_t y, int32_t cut, CpBoardPoint *points)
{
    static const int32_t right[CORNERS] = {-1, 1, 1, -1};
    static const int32_t down[CORNERS] = {-1, -1, 1, 1};
    uint32_t count = 0U;
    for (int i = 0; i < CORNERS; ++i) {
        const CpBoardPoint corner = {
            x * MM + (right[i] > 0 ? MM : 0), y * MM + (down[i] > 0 ? MM : 0)};
        const bool is_cut = (bool)(cut > 0 && is_touch(x, y, right[i], down[i]));
        const CpBoardPoint beside = {corner.x - right[i] * cut, corner.y};
        const CpBoardPoint above = {corner.x, corner.y - down[i] * cut};
        const bool first = (bool)(right[i] == down[i]);
        points[count] = !is_cut ? corner : (first ? above : beside);
        count++;
        if (is_cut) {
            points[count] = first ? beside : above;
            count++;
        }
    }
    return count;
}

/* From each corner of the edge, the corners after it go around an area and come back, also
 * where two areas touch. */
static bool corners_are_joined(const CpGeomMesh *mesh)
{
    for (uint32_t i = 0U; i < mesh->vertex_count; ++i) {
        const CpGeomVertex *vertex = &mesh->vertices[i];
        const int32_t end = (int32_t)mesh->vertex_count;
        if ((vertex->after < 0) != (vertex->before < 0) || vertex->after < -1
            || vertex->before < -1 || vertex->after >= end || vertex->before >= end
            || (vertex->after >= 0 && (mesh->vertices[vertex->after].before != (int32_t)i
                                       || mesh->vertices[vertex->before].after != (int32_t)i))) {
            return false;
        }
    }
    return true;
}

static bool draw_cells(int32_t cut)
{
    uint32_t count = 0U;
    for (int32_t i = 0; i < SIDE * SIDE; ++i) {
        const int32_t x = 1 + i % SIDE;
        const int32_t y = 1 + i / SIDE;
        if (cells[y][x]) {
            shapes[count].count = draw_cell(x, y, cut, outlines[count].points);
            shapes[count].points = outlines[count].points;
            shapes[count].radius = 0;
            shapes[count].filled = true;
            count++;
        }
    }
    board_reset();
    return (bool)(board_layer(shapes, count) == CP_GEOM_OK && board_net() == CP_GEOM_OK);
}

static CpGeomPort random_port(void)
{
    CpGeomPort port = {.at = {0, 0}};
    int32_t x = 0;
    int32_t y = 0;
    for (int i = 0; i < 10000 && !cells[y][x]; ++i) {
        x = 1 + (int32_t)next_value(SIDE);
        y = 1 + (int32_t)next_value(SIDE);
    }
    port.at.x = x * MM + 50000 + (int32_t)next_value(900000U);
    port.at.y = y * MM + 50000 + (int32_t)next_value(900000U);
    return port;
}

/* Copper that touches gives the same paths and necks as copper with a very small gap
 * there. */
static void test_cells(void)
{
    for (int i = 0; i < BOARDS; ++i) {
        for (int32_t k = 0; k < SIDE * SIDE; ++k) {
            cells[1 + k / SIDE][1 + k % SIDE] = (bool)(next_value(100U) < 60U || k == 0);
        }
        const CpGeomPort from = random_port();
        const CpGeomPort to = random_port();
        const CpGeomEnds ends = {&from, 1U, &to, 1U};
        CpGeomStatus found[2] = {CP_GEOM_NOT_READY, CP_GEOM_NOT_READY};
        CpGeomNeck necks[2] = {{.width = 0}, {.width = 0}};
        int64_t lengths[2] = {0, 0};
        uint32_t pieces[2] = {0U, 0U};
        for (int k = 0; k < 2; ++k) {
            CHECK(draw_cells(k * CUT), "random cells");
            CHECK(corners_are_joined(&board.layers[0]), "the corners of touching areas");
            pieces[k] = board.layers[0].piece_count;
            found[k] = path_of(from, to, &lengths[k]);
            CHECK(cp_geom_neck(&board.net, &ends, &necks[k]) == found[k], "a neck and a path");
        }
        CHECK(pieces[0] == pieces[1] && found[0] == found[1]
            && llabs(lengths[0] - lengths[1]) <= 5000
            && llabs(necks[0].width - necks[1].width) <= 1000, "touching cells and a gap");
    }
}

void test_touching_areas(void)
{
    test_band();
    test_way_back();
    test_cells();
}
