/* The local router on small boards with a known result.
 * Usage: copperline-route-tests cases|check|ends|failed|narrow|same|sizes|speed|work
 *        copperline-route-tests random|lists FIRST LAST */
#include "route_testing.h"

/* The result has a complete net with these numbers of tracks and vias. */
static bool is_complete(uint32_t tracks, uint32_t vias)
{
    return result_is_correct() && board.outcome == CP_ROUTE_COMPLETE
        && board.result.track_count == tracks && board.result.via_count == vias;
}

static uint32_t own_pad(uint32_t group, int32_t x, int32_t y)
{
    return add_pad(OWN, group, at(x, y), at(MM, MM), board.rule.layers);
}

static bool all_tracks_on(uint32_t layer)
{
    bool all = true;
    for (uint32_t i = 0U; i < board.result.track_count; ++i) {
        all = all && board.tracks[i].layer == layer;
    }
    return all;
}

static uint32_t tracks_with(int32_t width)
{
    uint32_t count = 0U;
    for (uint32_t i = 0U; i < board.result.track_count; ++i) {
        count += board.tracks[i].width == width ? 1U : 0U;
    }
    return count;
}

/* ---- Lines ---------------------------------------------------------------------- */

static void test_open_board(void)
{
    board_start(20 * MM, 20 * MM, 1U);
    (void)own_pad(0U, 3 * MM, 3 * MM);
    (void)own_pad(1U, 9 * MM, 3 * MM);
    route_board();
    CHECK(is_complete(1U, 0U) && board.result.length == 6 * MM, "a straight line");
    CHECK(board.result.connections == 1U && board.result.missing == 0U, "one connection");
    CHECK(board.result.blocker_count == 0U && board.result.open_from == CP_BOARD_NONE,
          "nothing is open");

    /* The copper on the other layer is not in the way. */
    board_start(20 * MM, 20 * MM, 2U);
    board.rule.layers = 1U;
    (void)own_pad(0U, 3 * MM, 3 * MM);
    (void)own_pad(1U, 8234567, 5345679);
    (void)add_block(at(0, 0), at(20 * MM, 20 * MM), 2U);
    route_board();
    CHECK(is_complete(2U, 0U), "one corner to a pad that is not on the grid");
    CHECK(llabs(board.result.length - (5234567 - 2345679 + 3317291)) < 10, "the shortest line");

    board_start(20 * MM, 20 * MM, 1U);
    (void)own_pad(0U, 3 * MM, 3 * MM);
    route_board();
    CHECK(is_complete(0U, 0U) && board.result.connections == 0U, "one pad needs no track");
}

/* The queue of the search has space for a way of 273 mm. */
static void test_long_ways(void)
{
    board_start(600 * MM, 10 * MM, 1U);
    (void)own_pad(0U, 5 * MM, 5 * MM);
    (void)own_pad(1U, 595 * MM, 5 * MM);
    route_board();
    CHECK(is_complete(1U, 0U) && board.result.length == (int64_t)590 * MM, "from end to end");

    /* A track that is very long, and the other one is near to its end. */
    board_start(600 * MM, 10 * MM, 1U);
    (void)add_track(OWN, 0U, at(2 * MM, 8 * MM), at(598 * MM, 8 * MM), 0U);
    (void)add_track(OWN, 1U, at(590 * MM, 3 * MM), at(591 * MM, 3 * MM), 0U);
    route_board();
    CHECK(is_complete(1U, 0U) && board.result.length == 5 * MM, "to the near part of a track");

    /* The near part is closed. */
    (void)add_wall(at(570 * MM, 5 * MM), at(600 * MM, 6 * MM), 1U);
    route_board();
    CHECK(result_is_correct() && board.outcome == CP_ROUTE_COMPLETE
              && board.result.length > (int64_t)20 * MM && board.result.length < 24 * MM,
          "to the open part of a track");
}

/* A pad between two others with a small distance. Its track must leave it exactly in
 * the direction of the pad. */
static void test_fine_pitch(void)
{
    for (int32_t shift = 0; shift < 5; ++shift) {
        board_start(20 * MM, 20 * MM, 1U);
        board.rule.width = 150 * UM;
        board.rule.min_width = 150 * UM;
        board.rule.clearance = 125 * UM;
        const int32_t x = 9 * MM + shift * 23457;
        for (int32_t i = -3; i <= 3; ++i) {
            (void)add_pad(i == 0 ? OWN : OTHER, 0U, at(x + i * 400 * UM, 5 * MM + 31),
                          at(200 * UM, 1500 * UM), 1U);
        }
        for (uint32_t i = 0U; i < board.scene.item_count; ++i) {
            board.items[i].clearance = 100 * UM;
        }
        (void)own_pad(1U, 14 * MM + 77, 12 * MM + 13);
        route_board();
        CHECK(result_is_correct() && board.outcome == CP_ROUTE_COMPLETE, "a pad with a fine pitch");
        const CpRouteTrack first = board.tracks[0];
        const CpRouteTrack last = board.tracks[board.result.track_count - 1U];
        CHECK((first.from.x == x && first.to.x == x) || (last.from.x == x && last.to.x == x),
              "a straight way out of the pad");
    }
}

/* ---- Distances --------------------------------------------------------------------- */

/* Two walls with an opening at y = 5 mm. */
static void add_opening(int32_t space, uint32_t layers)
{
    (void)add_block(at(9 * MM, 0), at(10 * MM, 5 * MM - space / 2), layers);
    (void)add_block(at(9 * MM, 5 * MM + space - space / 2), at(10 * MM, 20 * MM), layers);
}

static void test_exact_space(void)
{
    /* The width and two times the distance. */
    const int32_t space = 600 * UM;
    for (int32_t less = 0; less < 2; ++less) {
        board_start(20 * MM, 20 * MM, 1U);
        (void)own_pad(0U, 4 * MM, 5 * MM);
        (void)own_pad(1U, 15 * MM, 5 * MM);
        add_opening(space - 2 * less, 1U);
        route_board();
        CHECK(result_is_correct(), "copper in an exact opening");
        CHECK(board.outcome == (less == 0 ? CP_ROUTE_COMPLETE : CP_ROUTE_PARTIAL),
              "an opening that is exactly wide enough, and one that is 2 nm too small");
    }
}

/* The opening has space for min_width, and not for width. Each layer. */
static void test_narrow_part(void)
{
    for (uint32_t layer = 0U; layer < 4U; ++layer) {
        for (int32_t space = 600; space <= 900; space += 100) {
            board_start(20 * MM, 20 * MM, 4U);
            board.rule.width = 500 * UM;
            board.rule.min_width = 300 * UM;
            board.rule.via_size = 0;
            (void)own_pad(0U, 4 * MM, 5 * MM);
            (void)own_pad(1U, 15 * MM, 5 * MM);
            add_opening(20 * UM, 15U & ~(1U << layer));
            add_opening(space * UM, 1U << layer);
            route_board();
            CHECK(result_is_correct(), "copper in a narrow opening");
            if (space == 600) {
                CHECK(board.outcome == CP_ROUTE_PARTIAL, "never below the smallest width");
                continue;
            }
            CHECK(board.outcome == CP_ROUTE_COMPLETE && all_tracks_on(layer), "the open layer");
            const uint32_t narrow = tracks_with(300 * UM);
            CHECK(space == 900 ? narrow == 0U
                               : narrow > 0U && narrow < board.result.track_count,
                  "narrow only where it is necessary");
        }
    }
}

static void test_edge(void)
{
    /* The edge line goes between the pads, up to 3 mm from the lower side. */
    board_start(20 * MM, 20 * MM, 1U);
    const CpBoardPoint line[2] = {{10 * MM, 0}, {10 * MM, 17 * MM}};
    (void)own_pad(0U, 4 * MM, 5 * MM);
    (void)own_pad(1U, 15 * MM, 5 * MM);
    const uint32_t edge = add_item(CP_ROUTE_EDGE, OWN, 1U, shape_of(line, 2U, 0, false));
    board.items[edge].clearance = 500 * UM;
    route_board();
    CHECK(result_is_correct() && board.outcome == CP_ROUTE_COMPLETE
              && board.result.length > 25 * MM, "around a slot in the board");

    /* A narrow board: only the line in its middle has space for a via. */
    const int32_t height = 1600 * UM;
    const CpBoardPoint low[2] = {{0, 0}, {20 * MM, 0}};
    const CpBoardPoint high[2] = {{0, height}, {20 * MM, height}};
    board_start(20 * MM, height, 2U);
    (void)add_pad(OWN, 0U, at(5 * MM, 900 * UM), at(400 * UM, 400 * UM), 1U);
    (void)add_pad(OWN, 1U, at(15 * MM, 900 * UM), at(400 * UM, 400 * UM), 1U);
    (void)add_block(at(9 * MM, 0), at(11 * MM, height), 1U);
    board.items[add_item(CP_ROUTE_EDGE, OWN, 3U, shape_of(low, 2U, 0, false))].clearance
        = 500 * UM;
    board.items[add_item(CP_ROUTE_EDGE, OWN, 3U, shape_of(high, 2U, 0, false))].clearance
        = 500 * UM;
    route_board();
    CHECK(result_is_correct() && board.outcome == CP_ROUTE_COMPLETE
              && board.result.via_count == 2U && board.vias[0].at.y == height / 2
              && board.vias[1].at.y == height / 2, "two vias between two edges");
}

/* ---- Vias ------------------------------------------------------------------------------ */

static void test_vias(void)
{
    board_start(20 * MM, 20 * MM, 2U);
    (void)add_pad(OWN, 0U, at(4 * MM, 5 * MM), at(MM, MM), 1U);
    (void)add_pad(OWN, 1U, at(15 * MM, 5 * MM), at(MM, MM), 1U);
    const uint32_t wall = add_block(at(9 * MM, 0), at(10 * MM, 20 * MM), 1U);
    route_board();
    CHECK(result_is_correct() && board.outcome == CP_ROUTE_COMPLETE
              && board.result.via_count == 2U, "under a wall");

    /* A hole of the same net: only the distance of the holes. */
    board.items[wall].net = OWN;
    route_board();
    CHECK(is_complete(1U, 0U), "over copper of the same net");

    board_start(20 * MM, 20 * MM, 2U);
    (void)add_pad(OWN, 0U, at(4 * MM, 5 * MM), at(MM, MM), 1U);
    (void)add_pad(OWN, 1U, at(6 * MM, 5 * MM), at(MM, MM), 2U);
    for (int32_t i = 0; i < 40; ++i) {
        const CpBoardPoint hole = at(4 * MM + (i % 8) * 400 * UM, 3 * MM + (i / 8) * MM);
        (void)add_item(CP_ROUTE_HOLE, OWN, 3U, shape_of(&hole, 1U, 100 * UM, false));
    }
    route_board();
    CHECK(result_is_correct() && board.outcome == CP_ROUTE_COMPLETE
              && board.result.via_count == 1U, "a via between holes of the same net");
}

/* A pad in an area without new tracks: the only way is a via in the middle of the pad. */
static void test_via_in_pad(void)
{
    board_start(20 * MM, 20 * MM, 2U);
    (void)add_pad(OWN, 0U, at(4 * MM + 7, 5 * MM + 13), at(MM, MM), 1U);
    (void)add_pad(OWN, 1U, at(15 * MM, 5 * MM), at(MM, MM), 1U);
    const uint32_t area = add_wall(at(MM, 2 * MM), at(8 * MM, 8 * MM), 1U);
    board.items[area].no_vias = false;
    route_board();
    CHECK(result_is_correct() && board.outcome == CP_ROUTE_COMPLETE && board.result.via_count == 2U
              && (board.vias[0].at.x == 4 * MM + 7 || board.vias[1].at.x == 4 * MM + 7),
          "a via in the middle of a pad");

    /* The first via cannot move, so the second one must: up to the copper on layer 1, and
     * then down beside it. */
    board.rule.hole_to_hole = 6 * MM;
    (void)add_block(at(9 * MM, 4 * MM), at(20 * MM, 20 * MM), 2U);
    route_board();
    CHECK(result_is_correct() && board.outcome == CP_ROUTE_COMPLETE && board.result.via_count == 2U,
          "a second via that is far enough from the pad");

    /* Both pads need a via in the middle, and they are not on one grid. */
    board_start(20 * MM, 20 * MM, 2U);
    (void)add_pad(OWN, 0U, at(4 * MM + 7, 5 * MM + 13), at(MM, MM), 1U);
    (void)add_pad(OWN, 1U, at(15 * MM, 9 * MM), at(MM, MM), 1U);
    const uint32_t cover = add_wall(at(0, 0), at(20 * MM, 20 * MM), 1U);
    board.items[cover].no_vias = false;
    route_board();
    CHECK(result_is_correct() && board.outcome == CP_ROUTE_COMPLETE && board.result.via_count == 2U
              && board.vias[0].at.x + board.vias[1].at.x == 19 * MM + 7,
          "a via in the middle of both pads");
}

/* Two pads on different layers, and areas that permit only a track or only a via. */
static void test_areas(void)
{
    for (int32_t i = 0; i < 2; ++i) {
        board_start(12 * MM, 12 * MM, 2U);
        (void)add_pad(OWN, 0U, at(2 * MM, 6 * MM), at(MM, MM), 1U);
        (void)add_pad(OWN, 1U, at(10 * MM, 6 * MM), at(MM, MM), 2U);
        const uint32_t area = add_wall(at(0, 0), at(8 * MM, 12 * MM), 3U);
        board.items[area].no_tracks = i == 1;
        board.items[area].no_vias = i == 0;
        board.items[area].clearance = 150 * UM;
        route_board();
        CHECK(result_is_correct(), "copper with an area");
        CHECK(board.outcome == (i == 0 ? CP_ROUTE_COMPLETE : CP_ROUTE_PARTIAL),
              "tracks are permitted in the area, or not");
        CHECK(i == 1 || (board.result.via_count == 1U && board.vias[0].at.x >= 8450 * UM),
              "no via in the area");
    }
}

/* ---- The cheapest way ------------------------------------------------------------------- */

/* A long wall between two pads. The way at one end of it is 0.4 mm nearer than the one at the
 * other end. */
static void test_two_ways(void)
{
    for (int32_t i = 0; i < 2; ++i) {
        const int32_t low = i == 0 ? 3000 * UM : 3400 * UM;
        const int32_t high = i == 0 ? 3400 * UM : 3000 * UM;
        board_start(20 * MM, 40 * MM, 1U);
        (void)own_pad(0U, 5 * MM, 20 * MM);
        (void)own_pad(1U, 15 * MM, 20 * MM);
        (void)add_block(at(9 * MM, low), at(10 * MM, 40 * MM - high), 1U);
        route_board();
        CHECK(result_is_correct() && board.outcome == CP_ROUTE_COMPLETE, "around a long wall");
        const int32_t end = board.tracks[board.result.track_count / 2U].from.y;
        CHECK(i == 0 ? end > 20 * MM : end < 20 * MM, "the shorter one of two ways");
        CHECK(board.result.length < 39 * MM, "no way that is longer than necessary");
    }
}

/* Two vias cost as much as a way of 5 mm. */
static void test_way_or_vias(void)
{
    for (int32_t i = 0; i < 2; ++i) {
        const int32_t end = i == 0 ? 14 * MM : 16 * MM;
        board_start(40 * MM, 40 * MM, 2U);
        (void)own_pad(0U, 5 * MM, 10 * MM);
        (void)own_pad(1U, 25 * MM, 10 * MM);
        (void)add_block(at(14 * MM, 0), at(15 * MM, end), 1U);
        board.items[0].layers = 1U;
        board.items[1].layers = 1U;
        board.ends[0].layers = 1U;
        board.ends[1].layers = 1U;
        route_board();
        CHECK(result_is_correct() && board.outcome == CP_ROUTE_COMPLETE, "a wall on one layer");
        CHECK(i == 0 ? board.result.via_count == 0U && board.result.length < 24 * MM
                     : board.result.via_count == 2U && board.result.length == 20 * MM,
              "around a short wall, and under a long one");
    }
}

/* ---- Tracks and areas of the net -------------------------------------------------------- */

/* A channel to the right and then one up. The router makes a way shorter after the search,
 * and one corner of 90 degrees would replace two of 135 degrees here. */
static void test_channel_corner(void)
{
    board_start(20 * MM, 20 * MM, 1U);
    board.rule.width = 100 * UM;
    board.rule.min_width = 100 * UM;
    board.rule.clearance = 50 * UM;
    (void)own_pad(0U, 2 * MM, 5 * MM);
    (void)own_pad(1U, 8100 * UM, 12200 * UM);
    (void)add_block(at(3 * MM, 5105 * UM), at(4970 * UM, 20 * MM), 1U);
    (void)add_block(at(3 * MM, 0), at(5500 * UM, 4895 * UM), 1U);
    (void)add_block(at(5500 * UM, 0), at(5600 * UM, 9 * MM), 1U);
    for (uint32_t i = 0U; i < board.scene.item_count; ++i) {
        board.items[i].clearance = 50 * UM;
    }
    route_board();
    CHECK(is_complete(4U, 0U), "corners of 135 degrees in a channel");
}

static void test_junctions(void)
{
    board_start(20 * MM, 20 * MM, 1U);
    (void)add_track(OWN, 0U, at(2 * MM, 10 * MM + 37), at(18 * MM, 10 * MM + 37), 0U);
    (void)own_pad(1U, 9 * MM + 11, 4 * MM);
    route_board();
    CHECK(is_complete(1U, 0U) && (board.tracks[0].to.y == 10 * MM + 37
                                  || board.tracks[0].from.y == 10 * MM + 37),
          "exactly to the middle line of a track");

    board_start(20 * MM, 20 * MM, 1U);
    (void)own_pad(0U, 2 * MM, 2 * MM);
    (void)own_pad(1U, 18 * MM, 2 * MM);
    (void)own_pad(2U, 10 * MM, 8 * MM);
    route_board();
    CHECK(result_is_correct() && board.outcome == CP_ROUTE_COMPLETE
              && board.result.connections == 2U && board.result.length < 24 * MM,
          "the third pad uses the track between the others");

    board_start(20 * MM, 20 * MM, 1U);
    (void)add_track(OWN, 0U, at(3 * MM, 3 * MM), at(8 * MM, 5 * MM), 0U);
    (void)add_track(OWN, 1U, at(12 * MM, 7 * MM), at(17 * MM, 16 * MM), 0U);
    route_board();
    CHECK(result_is_correct() && board.outcome == CP_ROUTE_COMPLETE, "between two tracks");
}

/* A short vertical track between two others with the exact distance. Only a new track on
 * the same line can leave it. */
static void add_closed_track(uint32_t group, CpBoardPoint end)
{
    const int32_t apart = 400 * UM;
    (void)add_track(OWN, group, end, at(end.x, end.y + 300 * UM), 0U);
    (void)add_track(OTHER, 0U, at(end.x - apart, end.y - MM), at(end.x - apart, end.y + MM), 0U);
    (void)add_track(OTHER, 0U, at(end.x + apart, end.y - MM), at(end.x + apart, end.y + MM), 0U);
}

static void test_track_ends(void)
{
    /* No grid has points on the lines of both tracks. */
    board_start(20 * MM, 20 * MM, 1U);
    add_closed_track(0U, at(4 * MM, 10 * MM));
    add_closed_track(1U, at(12 * MM + 33333, 10 * MM + 11111));
    route_board();
    CHECK(result_is_correct() && board.outcome == CP_ROUTE_COMPLETE, "from track end to track end");

    /* Other copper closes the middle line of the track, but not the edge of its copper. */
    board_start(20 * MM, 20 * MM, 1U);
    (void)add_track(OWN, 0U, at(8 * MM, 5 * MM), at(12 * MM, 5 * MM), 0U);
    (void)own_pad(1U, 10 * MM, 2 * MM);
    (void)add_block(at(0, 5230 * UM), at(20 * MM, 6 * MM), 1U);
    route_board();
    CHECK(result_is_correct() && board.outcome == CP_ROUTE_COMPLETE
              && board.result.length >= 2900 * UM && board.result.length <= 2930 * UM,
          "to the edge of a track");
}

static void test_copper_areas(void)
{
    const CpBoardPoint corners[6] = {{8 * MM, 2 * MM}, {18 * MM, 2 * MM}, {18 * MM, 18 * MM},
                                     {8 * MM, 18 * MM}, {8 * MM, 12 * MM}, {15 * MM, 12 * MM}};
    /* An area on the same layer. */
    board_start(20 * MM, 20 * MM, 1U);
    (void)own_pad(0U, 4 * MM, 10 * MM);
    add_end(1U, 1U, shape_of(corners, 6U, 0, true));
    route_board();
    CHECK(result_is_correct() && board.outcome == CP_ROUTE_COMPLETE, "a pad to an area");

    /* A plane on an inner layer without tracks: a via must be completely in it. */
    board_start(20 * MM, 20 * MM, 4U);
    board.rule.layers = 9U;
    (void)add_pad(OWN, 0U, at(6 * MM, 5 * MM), at(MM, MM), 1U);
    add_end(1U, 4U, shape_of(corners, 6U, 0, true));
    route_board();
    CHECK(result_is_correct() && board.outcome == CP_ROUTE_COMPLETE
              && board.result.via_count == 1U && board.vias[0].at.x >= 8300 * UM,
          "a via into a plane");

    /* An area that is smaller than the track: the connection is at least as wide as the
     * smallest track. */
    const CpBoardPoint small[4] = {{10 * MM, 5 * MM}, {10300 * UM, 5 * MM},
                                   {10300 * UM, 5300 * UM}, {10 * MM, 5300 * UM}};
    for (uint32_t layer = 0U; layer < 2U; ++layer) {
        board_start(20 * MM, 20 * MM, 2U);
        board.rule.width = MM;
        (void)add_pad(OWN, 0U, at(4 * MM, 5 * MM), at(MM, MM), 1U);
        add_end(1U, 1U << layer, shape_of(small, 4U, 0, true));
        route_board();
        const CpBoardPoint last = board.tracks[board.result.track_count - 1U].to;
        CHECK(result_is_correct() && board.outcome == CP_ROUTE_COMPLETE
                  && board.result.via_count == layer && last.x >= 10100 * UM
                  && last.x <= 10200 * UM && last.y >= 5100 * UM && last.y <= 5200 * UM,
              "the middle of a small area");
        board.rule.layers = 1U;
        route_board();
        CHECK(result_is_correct() && (layer == 0U) == (board.outcome == CP_ROUTE_COMPLETE),
              "a via must be completely in an area on a layer without tracks");
    }
}

/* Copper beside a diagonal line of the grid: the two ends of the line are far enough from it,
 * but a place between them is 100 nm too near. It is nearer to one end or to the other. */
static void test_beside_diagonal(void)
{
    for (int32_t i = 0; i < 2; ++i) {
        const int32_t along = i == 0 ? -7071 : 7071 - 100 * UM;
        const CpBoardPoint hole = {7 * MM + along + 212061, 7 * MM + along - 212061};
        board_start(12 * MM, 12 * MM, 1U);
        (void)own_pad(0U, 5 * MM, 5 * MM);
        (void)own_pad(1U, 9 * MM, 9 * MM);
        (void)add_item(CP_ROUTE_HOLE, OTHER, 1U, shape_of(&hole, 1U, 0, false));
        route_board();
        CHECK(result_is_correct() && board.outcome == CP_ROUTE_COMPLETE
                  && board.result.track_count > 1U, "around a point beside a diagonal");
    }
}

/* Copper outside of the region: its clearance goes into the region, and closes the way between
 * the region's side and the block. */
static void test_copper_outside(void)
{
    const CpBoardPoint line[2] = {{-50 * UM, 0}, {-50 * UM, 10 * MM}};
    for (int32_t i = 0; i < 2; ++i) {
        board_start(12 * MM, 10 * MM, 1U);
        (void)own_pad(0U, 2 * MM, 2 * MM);
        (void)own_pad(1U, 2 * MM, 8 * MM);
        (void)add_block(at((i == 0 ? 600 : 500) * UM, 5 * MM), at(12 * MM, 5200 * UM), 1U);
        (void)add_item(CP_ROUTE_COPPER, OTHER, 1U, shape_of(line, 2U, 0, false));
        route_board();
        CHECK(result_is_correct() && (i == 0) == (board.outcome == CP_ROUTE_COMPLETE)
                  && (i == 0 || board.result.reason == CP_ROUTE_NO_WAY),
              "copper on the outer side of the region");
    }
}

/* A pad on the side of the region. No line of the grid of the other pad is there. */
static void test_side_pad(void)
{
    board_start(10010 * UM, 5 * MM, 1U);
    (void)own_pad(0U, 0, 2 * MM);
    (void)own_pad(1U, 10010 * UM, 2 * MM);
    route_board();
    CHECK(result_is_correct() && board.outcome == CP_ROUTE_COMPLETE
              && board.result.length == 10010 * UM, "two pads on the sides of the region");
}

/* A fine row of long pads of the net. One of them is open, and the way out is exactly
 * between the next pads. The number of the other pads changes nothing. */
static void test_long_row(void)
{
    enum { PADS = 65, PITCH = 510 * UM };
    board_start(100 * MM, 20 * MM, 1U);
    board.rule.width = 150 * UM;
    board.rule.min_width = 150 * UM;
    board.rule.clearance = 125 * UM;
    const int32_t left = 5 * MM + 12345;
    const int32_t open = left + (PADS / 2 + 1) * PITCH;
    for (int32_t i = 0; i < PADS; ++i) {
        const int32_t x = left + i * PITCH;
        const bool own = i % 2 == 1;
        (void)add_pad(own ? OWN : OTHER, 0U, at(x, 5 * MM + 77),
                      at((own ? 200 : 620) * UM, 2 * MM), 1U);
        if (own && x != open) {
            (void)add_block(at(x - 50 * UM, 6300 * UM), at(x + 50 * UM, 6500 * UM), 1U);
        }
    }
    (void)add_block(at(0, 2 * MM), at(100 * MM, 3 * MM), 1U);
    for (uint32_t i = 0U; i < board.scene.item_count; ++i) {
        board.items[i].clearance = 125 * UM;
    }
    (void)own_pad(1U, open - 2 * PITCH, 8 * MM);
    route_board();
    CHECK(result_is_correct() && board.outcome == CP_ROUTE_COMPLETE
              && board.result.length < 5 * MM, "the open pad of a long row");
}

/* A new track can go over a pad without an end in its middle. */
static void test_passed_pad(void)
{
    board_start(12 * MM, 12 * MM, 1U);
    (void)own_pad(0U, 2 * MM, 2 * MM);
    (void)own_pad(1U, 10 * MM, 2 * MM);
    /* The middle of this pad is too near to other copper, but its upper part is not. */
    (void)add_pad(OWN, 2U, at(6 * MM, 2400 * UM), at(1200 * UM, 1200 * UM), 1U);
    (void)add_block(at(5 * MM, 2600 * UM), at(7 * MM, 4 * MM), 1U);
    route_board();
    CHECK(result_is_correct() && board.outcome == CP_ROUTE_COMPLETE, "the track is on the pad");
}

/* ---- The second calculation ---------------------------------------------------------------- */

static CpRouteFault fault_of(CpRouteTrack track, uint32_t *item)
{
    const CpRouteCopper copper = {&track, 1U, NULL, 0U};
    CpRouteCheck check = {0};
    const bool good = cp_route_check(&board.scene, &board.rule, &copper, &check);
    *item = check.item;
    CHECK(good == (check.fault == CP_ROUTE_FAULT_NONE), "the fault and the result agree");
    CHECK(!good || check.checked == 1U, "the track is measured against the pad");
    return check.fault;
}

static CpRouteFault via_fault(CpBoardPoint first, CpBoardPoint second)
{
    const CpRouteTrack track = {{2 * MM, 16 * MM}, {3 * MM, 16 * MM}, 200 * UM, 0U};
    const CpRouteVia vias[2] = {{first}, {second}};
    const CpRouteCopper copper = {&track, 1U, vias, 2U};
    CpRouteCheck check = {0};
    const bool good = cp_route_check(&board.scene, &board.rule, &copper, &check);
    CHECK(good == (check.fault == CP_ROUTE_FAULT_NONE), "the fault and the result agree");
    CHECK(check.via != good, "the fault is in a via");
    CHECK(check.fault != CP_ROUTE_FAULT_HOLES
              || (check.index == 1U && check.needed == 250 * UM && check.distance == 249 * UM),
          "the measured distance of the holes");
    CHECK(check.fault != CP_ROUTE_FAULT_CLEARANCE
              || (check.index == 1U && check.item == 0U && check.needed == 200 * UM
                  && check.distance == 200 * UM - 1), "the measured distance to the pad");
    return check.fault;
}

/* The path ends beside the middle line of a track, 30 um away. The short track to the middle line
 * goes on at 45 degrees. A right angle there would be as short, but it is not permitted. */
static void test_corner_at_track(void)
{
    for (int32_t i = 0; i < 4; ++i) {
        const int32_t beside = (i % 2 == 0 ? 30 : -30) * UM;
        const bool flat = i < 2;
        const CpBoardPoint pad = flat ? at(2 * MM, 5 * MM + beside) : at(5 * MM + beside, 2 * MM);
        board_start(20 * MM, 20 * MM, 1U);
        (void)add_pad(OWN, 0U, pad, at(MM, MM), 1U);
        (void)add_track(OWN, 1U, flat ? at(10 * MM, 5 * MM) : at(5 * MM, 10 * MM),
                        flat ? at(15 * MM, 5 * MM) : at(5 * MM, 15 * MM), 0U);
        route_board();
        const CpRouteTrack *last = &board.tracks[board.result.track_count - 1U];
        CHECK(is_complete(2U, 0U) && last->to.x == (flat ? 10030 * UM : 5 * MM)
                  && last->to.y == (flat ? 5 * MM : 10030 * UM), "a corner at an existing track");
    }
}

static void test_second_check(void)
{
    uint32_t item = 0U;
    board_start(20 * MM, 20 * MM, 2U);
    board.rule.layers = 1U;
    const uint32_t pad = add_pad(OTHER, 0U, at(10 * MM, 10 * MM), at(MM, MM), 1U);
    const CpRouteTrack good = {{2 * MM, 9200 * UM}, {18 * MM, 9200 * UM}, 200 * UM, 0U};
    CHECK(fault_of(good, &item) == CP_ROUTE_FAULT_NONE, "a track at the exact distance");
    CpRouteTrack bad = good;
    bad.from.y += 3;
    bad.to.y += 3;
    CHECK(fault_of(bad, &item) == CP_ROUTE_FAULT_CLEARANCE && item == pad, "3 nm too near");
    bad = good;
    bad.to.y += 1;
    CHECK(fault_of(bad, &item) == CP_ROUTE_FAULT_ANGLE, "another angle");
    bad = good;
    bad.to = bad.from;
    CHECK(fault_of(bad, &item) == CP_ROUTE_FAULT_ANGLE, "a track without a length");
    bad = good;
    bad.width -= 1;
    CHECK(fault_of(bad, &item) == CP_ROUTE_FAULT_WIDTH, "too narrow");
    bad = good;
    bad.layer = 1U;
    CHECK(fault_of(bad, &item) == CP_ROUTE_FAULT_LAYER, "a layer that is not permitted");
    bad = good;
    bad.to.x = 21 * MM;
    CHECK(fault_of(bad, &item) == CP_ROUTE_FAULT_REGION, "outside of the board");
    CHECK(via_fault(at(2 * MM, 2 * MM), at(2550 * UM, 2 * MM)) == CP_ROUTE_FAULT_NONE,
          "two vias at the exact distance");
    CHECK(via_fault(at(2 * MM, 2 * MM), at(2549 * UM, 2 * MM)) == CP_ROUTE_FAULT_HOLES,
          "two vias too near to each other");
    CHECK(via_fault(at(2 * MM, 2 * MM), at(10 * MM, 9 * MM + 1)) == CP_ROUTE_FAULT_CLEARANCE,
          "a via too near to a pad");
    /* A hole of the same net: only the distance between the holes counts. */
    const CpBoardPoint hole = at(5 * MM, 5 * MM);
    CpRouteCheck check = {0};
    CpRouteVia via = {{5400 * UM, 5 * MM}};
    const CpRouteCopper copper = {NULL, 0U, &via, 1U};
    const uint32_t drill = add_item(CP_ROUTE_HOLE, OWN, 3U, shape_of(&hole, 1U, 0, false));
    CHECK(cp_route_check(&board.scene, &board.rule, &copper, &check), "a hole at the distance");
    via.at.x -= 1;
    CHECK(!cp_route_check(&board.scene, &board.rule, &copper, &check)
              && check.fault == CP_ROUTE_FAULT_CLEARANCE && check.item == drill
              && check.distance == 250 * UM - 1, "a via too near to a hole of its net");
    CHECK(via_fault(at(2 * MM, 2 * MM), at(-1, 9 * MM)) == CP_ROUTE_FAULT_REGION,
          "a via outside of the board");
    board.rule.via_size = 0;
    CHECK(via_fault(at(2 * MM, 2 * MM), at(4 * MM, 2 * MM)) == CP_ROUTE_FAULT_LAYER,
          "a via that the rule does not have");
}

static void test_basic(void)
{
    test_open_board();
    test_long_ways();
    test_fine_pitch();
    test_exact_space();
    test_narrow_part();
    test_edge();
    test_vias();
    test_via_in_pad();
    test_areas();
    test_two_ways();
    test_way_or_vias();
    test_channel_corner();
    test_junctions();
    test_corner_at_track();
    test_track_ends();
    test_copper_areas();
    test_beside_diagonal();
    test_copper_outside();
    test_side_pad();
    test_long_row();
    test_passed_pad();
    test_second_check();
}

/* The scenes of other groups in another direction. The result must be the same. All groups in
 * both directions need too much time with a sanitizer. */
static void test_turned(TestTurn turn)
{
    board_turn = turn;
    test_ends_of_net();
    if (turn == TURN_AROUND) {
        test_other_connections();
    } else {
        test_failed_nets();
    }
}

int main(int argc, char **argv)
{
    const char *group = argc >= 2 ? argv[1] : "";
    if (strcmp(group, "cases") == 0) {
        test_basic();
    } else if (strcmp(group, "ends") == 0) {
        test_ends_of_net();
    } else if (strcmp(group, "again") == 0) {
        test_other_connections();
    } else if (strcmp(group, "failed") == 0) {
        test_failed_nets();
    } else if (strcmp(group, "check") == 0) {
        test_measured_copper();
    } else if (strcmp(group, "inner") == 0) {
        test_inner_parts();
    } else if (strcmp(group, "narrow") == 0) {
        test_narrow_ways();
    } else if (strcmp(group, "sizes") == 0) {
        test_sizes();
    } else if (strcmp(group, "work") == 0) {
        test_work();
    } else if (strcmp(group, "around") == 0) {
        test_turned(TURN_AROUND);
    } else if (strcmp(group, "mirror") == 0) {
        test_turned(TURN_MIRROR);
    } else if (strcmp(group, "speed") == 0) {
        test_speed();
    } else if (argc == 4 && atoi(argv[2]) > 0 && atoi(argv[2]) <= atoi(argv[3])
               && (strcmp(group, "random") == 0 || strcmp(group, "lists") == 0)) {
        (strcmp(group, "random") == 0 ? test_random_boards : test_object_lists)(
            (uint64_t)atoi(argv[2]), (uint64_t)atoi(argv[3]));
    } else if (strcmp(group, "same") == 0) {
        test_same_everywhere();
    } else {
        fputs("usage: copperline-route-tests "
              "again|around|cases|check|ends|failed|inner|mirror|narrow|same|sizes|speed|work|"
              "random FIRST LAST|lists FIRST LAST\n", stderr);
        return 2;
    }
    if (failures == 0) {
        printf("PASS local router: %s\n", group);
    }
    return failures == 0 ? 0 : 1;
}
