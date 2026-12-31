/* Nets of three and more groups: what the copper of one connection changes for the others. */
#include "route_testing.h"

static uint32_t pad_on(uint32_t group, CpBoardPoint center, uint32_t layers)
{
    return add_pad(OWN, group, center, at(600 * UM, 600 * UM), layers);
}

static bool is_complete(void)
{
    return result_is_correct() && board.outcome == CP_ROUTE_COMPLETE;
}

static bool is_open(CpRouteReason reason)
{
    return result_is_correct() && board.outcome == CP_ROUTE_PARTIAL
        && board.result.reason == reason;
}

static void add_no_vias(CpBoardPoint low, CpBoardPoint high)
{
    const uint32_t area = add_wall(low, high, 1U);
    board.items[area].no_tracks = false;
}

/* A via is only possible with its middle at one of two places on a vertical line, or at one
 * place when they are the same. The upper one is first. */
static void add_via_places(CpBoardPoint first, CpBoardPoint second)
{
    const int32_t size = board.rule.via_size / 2 + 5 * UM;
    const CpBoardPoint end = board.scene.region.max;
    add_no_vias(at(0, 0), at(first.x - size, end.y));
    add_no_vias(at(first.x + size, 0), end);
    add_no_vias(at(first.x - size, 0), at(first.x + size, first.y - size));
    add_no_vias(at(first.x - size, second.y + size), at(first.x + size, end.y));
    if (second.y > first.y) {
        add_no_vias(at(first.x - size, first.y + size), at(first.x + size, second.y - size));
    }
}

/* A ring of other copper around a place, with this distance to its middle. */
static void add_ring(CpBoardPoint middle, int32_t inner, uint32_t layers)
{
    const int32_t outer = inner + 200 * UM;
    const CpBoardPoint low = {middle.x - outer, middle.y - outer};
    const CpBoardPoint high = {middle.x + outer, middle.y + outer};
    (void)add_block(low, at(high.x, middle.y - inner), layers);
    (void)add_block(at(low.x, middle.y + inner), high, layers);
    (void)add_block(low, at(middle.x - inner, high.y), layers);
    (void)add_block(at(middle.x + inner, low.y), high, layers);
}

/* ---- A new via ------------------------------------------------------------------------------ */

/* The first pad is in a ring, and the only place for a via in it is not on a line from its
 * middle. The two other pads need a via there, and then the first one has a way to it. */
static void test_new_goal(void)
{
    const CpBoardPoint place = {10 * MM, 10 * MM};
    for (uint32_t i = 0U; i < 4U; ++i) {
        const uint32_t group = i % 2U;
        /* The via is near the pad, or only near the place that it can reach. */
        const int32_t inner = i < 2U ? 2300 * UM : 3300 * UM;
        board_start(20 * MM, 20 * MM, 3U);
        add_via_places(place, place);
        (void)pad_on(group, at(10 * MM + 12500, 10300 * UM - inner + 12500), 1U);
        (void)pad_on(1U - group, at(6 * MM, 10 * MM), 2U);
        (void)pad_on(2U, at(14 * MM, 10 * MM), 4U);
        add_ring(at(10 * MM, 9 * MM), inner, 1U);
        route_board();
        CHECK(is_complete() && board.result.via_count == 1U, "a way to a new via");
    }
}

/* The first pad is in a closed place, and the only via of the two others is behind the wall.
 * From there a way goes exactly between two lines of the grid of the first pad. */
static void test_new_goal_behind_wall(void)
{
    const CpBoardPoint middle = {10 * MM, 8 * MM};
    const CpBoardPoint via = {10 * MM, 9900 * UM};
    const int32_t left = middle.x - 1200 * UM;
    const int32_t right = middle.x + 1200 * UM;
    const int32_t wall = middle.y + MM;
    const int32_t end = via.y - 505 * UM;
    board_start(20 * MM, 20 * MM, 3U);
    add_via_places(via, via);
    (void)pad_on(0U, at(middle.x + 112500, middle.y), 1U);
    (void)pad_on(1U, at(6 * MM, via.y), 2U);
    (void)pad_on(2U, at(14 * MM, via.y), 4U);
    (void)add_block(at(left, middle.y - 1200 * UM), at(right, middle.y - MM), 1U);
    (void)add_block(at(left, middle.y - 1200 * UM), at(middle.x - MM, end), 1U);
    (void)add_block(at(middle.x + MM, middle.y - 1200 * UM), at(right, end), 1U);
    (void)add_block(at(left, wall), at(middle.x - 305 * UM, end), 1U);
    (void)add_block(at(middle.x + 305 * UM, wall), at(right, end), 1U);
    (void)add_block(at(left, end), at(via.x - 505 * UM, via.y + 700 * UM), 1U);
    (void)add_block(at(via.x + 505 * UM, end), at(right, via.y + 700 * UM), 1U);
    (void)add_block(at(left, via.y + 505 * UM), at(right, via.y + 700 * UM), 1U);
    route_board();
    CHECK(is_complete() && board.result.via_count == 1U, "a way from a new via through a wall");
}

/* The hole of a new via closes the only place for a second one. No object is in the way there,
 * so the result names an object on another way. */
static void test_hole_of_new_via(void)
{
    board_start(20 * MM, 20 * MM, 3U);
    board.rule.hole_to_hole = 1500 * UM;
    add_via_places(at(10 * MM, 10 * MM), at(10 * MM, 11600 * UM));
    (void)pad_on(0U, at(8 * MM, 10 * MM), 1U);
    (void)pad_on(1U, at(12 * MM, 10 * MM), 2U);
    (void)pad_on(2U, at(10 * MM, 14 * MM), 4U);
    add_ring(at(10 * MM, 14 * MM), 3100 * UM, 4U);
    route_board();
    CHECK(is_open(CP_ROUTE_NO_WAY) && board.result.missing == 1U && board.result.via_count == 1U
              && board.result.blocker_count == 1U, "no way at a place near a new hole");
}

/* The first pad has much space, but no via is possible there. The second pad is in an area
 * without tracks, and a via in its middle reaches the plane. When the first pad and one of the
 * others come first, the way between these two others stays. */
static void test_way_of_others(void)
{
    for (int32_t i = 0; i < 2; ++i) {
        const CpBoardPoint first = {150 * MM, 150 * MM};
        const CpBoardPoint second = {first.x + (i == 0 ? 2 : 5) * MM + 37, first.y + 12345};
        const CpBoardPoint plane[4] = {{140 * MM, 140 * MM}, {160 * MM, 140 * MM},
                                       {160 * MM, 160 * MM}, {140 * MM, 160 * MM}};
        board_start(300 * MM, 300 * MM, 2U);
        board.rule.layers = 1U;
        add_via_places(second, second);
        (void)pad_on(0U, first, 1U);
        (void)pad_on(1U, second, 1U);
        const uint32_t area = add_wall(at(second.x - MM, second.y - MM),
                                       at(second.x + MM, second.y + MM), 1U);
        board.items[area].no_vias = false;
        add_end(2U, 2U, shape_of(plane, 4U, 0, true));
        route_board();
        CHECK(result_is_correct() && board.outcome == CP_ROUTE_PARTIAL
                  && board.result.missing == 1U && board.result.partial_via == 1U,
              "a via from the second pad to the plane");
    }
}

/* ---- New tracks ------------------------------------------------------------------------------ */

/* Two pads of one layer are connected, and the track goes over the pad of a third group. A
 * fourth pad is on another layer. */
static void test_passed_pad_with_layer(void)
{
    for (int32_t i = 0; i < 2; ++i) {
        board_start(12 * MM, 12 * MM, 2U);
        board.rule.via_size = 0;
        (void)pad_on(0U, at(2 * MM, 2 * MM), 1U);
        (void)pad_on(1U, at(10 * MM, 2 * MM), 1U);
        /* The middle of this pad is too near to other copper. The new track is on its upper
         * part, or only its edge is on the pad. */
        const int32_t y = i == 0 ? 2400 * UM : 2680 * UM;
        (void)add_pad(OWN, 2U, at(6 * MM, y), at(1200 * UM, 1200 * UM), 1U);
        (void)add_block(at(5 * MM, 2600 * UM), at(7 * MM, 4 * MM), 3U);
        (void)pad_on(3U, at(6 * MM, 10 * MM), 2U);
        route_board();
        CHECK(result_is_correct() && board.outcome == CP_ROUTE_PARTIAL
                  && board.result.missing == (i == 0 ? 1U : 2U), "a new track over a pad");
        CHECK(i == 1 || (board.result.reason == CP_ROUTE_NO_LAYER
                         && board.result.blocker_count == 0U), "no layer for the last pad");
    }
}

/* The new track between two pads is the nearest copper to the closed pad, but the result names
 * ends of the scene. */
static void test_names_of_ends(void)
{
    board_start(20 * MM, 20 * MM, 1U);
    (void)pad_on(0U, at(2 * MM, 5 * MM), 1U);
    (void)pad_on(1U, at(18 * MM, 5 * MM), 1U);
    (void)pad_on(2U, at(9 * MM, 8 * MM), 1U);
    const uint32_t cover = add_pad(OTHER, 0U, at(9 * MM, 8 * MM), at(2 * MM, 2 * MM), 1U);
    route_board();
    CHECK(is_open(CP_ROUTE_END_CLOSED) && board.result.missing == 1U
              && board.result.open_from + board.result.open_to == 2U
              && board.result.blocker_count == 1U && board.result.blockers[0] == cover,
          "the numbers of two ends of the scene");
}

/* A row of pads, and closed pads beside it. Each new track of the row is near some of them, so
 * the router looks at them again. All pads of the row are connected at the end. */
static void test_closed_pads_beside_row(void)
{
    enum { GROUPS = CP_ROUTE_MAX_GROUPS, CLOSED = 5 };
    board_start(70 * MM, 12 * MM, 1U);
    for (int32_t i = 0; i < GROUPS; ++i) {
        const bool closed = i >= GROUPS - CLOSED;
        const int32_t x = closed ? 3 + 2 * (i - GROUPS + CLOSED) : i + 2;
        const CpBoardPoint pad = {x * MM, closed ? 5900 * UM : 5 * MM};
        (void)add_pad(OWN, (uint32_t)i, pad, at(400 * UM, 400 * UM), 1U);
        if (closed) {
            (void)add_pad(OTHER, 0U, pad, at(300 * UM, 300 * UM), 1U);
        }
    }
    route_board();
    CHECK(is_open(CP_ROUTE_END_CLOSED) && board.result.missing == (uint32_t)CLOSED,
          "all pads of the row");
}

/* The second pad is in a ring, and its opening is only on a grid of 0.1 mm. The two last pads
 * are far away, so the first search from there has a coarser grid. Then the track between
 * them comes near the ring. The first pad is nearer to it, but it is behind a long wall. */
static void test_near_track(void)
{
    const CpBoardPoint ring = {24 * MM, 130 * MM};
    const int32_t line = ring.y + 100 * UM;
    board_start(300 * MM, 300 * MM, 1U);
    (void)pad_on(0U, at(6 * MM, 10 * MM), 1U);
    (void)add_track(OTHER, 0U, at(10 * MM, 0), at(10 * MM, 290 * MM), 0U);
    (void)pad_on(1U, ring, 1U);
    (void)add_block(at(ring.x - MM, ring.y - MM), at(ring.x + MM, ring.y - 800 * UM), 1U);
    (void)add_block(at(ring.x - MM, ring.y + 800 * UM), at(ring.x + MM, ring.y + MM), 1U);
    (void)add_block(at(ring.x + 800 * UM, ring.y - MM), at(ring.x + MM, ring.y + MM), 1U);
    (void)add_block(at(ring.x - MM, ring.y - MM), at(ring.x - 800 * UM, line - 380 * UM), 1U);
    (void)add_block(at(ring.x - MM, line + 380 * UM), at(ring.x - 800 * UM, ring.y + MM), 1U);
    (void)pad_on(2U, at(14 * MM, 10 * MM), 1U);
    (void)pad_on(3U, at(14 * MM, 250 * MM), 1U);
    route_board();
    CHECK(is_open(CP_ROUTE_REGION) && board.result.missing == 1U, "a new track near a closed ring");
    /* Without the work for the last pair, the way outside of the region is not the only reason. */
    work_limit = board.result.work / 4U * 3U;
    route_board();
    CHECK(is_open(CP_ROUTE_WORK_LIMIT) && board.result.missing == 2U && board.result.step == 0
              && board.result.work >= work_limit, "a pair that nobody tried");
    work_limit = 0U;
}

/* Each pad has its nearest partner behind a long wall. The two pads between the walls are far
 * from each other, but nothing is between them. */
static void test_far_pair(void)
{
    board_start(100 * MM, 60 * MM, 1U);
    (void)pad_on(0U, at(8 * MM, 5 * MM), 1U);
    (void)pad_on(1U, at(12 * MM, 5 * MM), 1U);
    (void)pad_on(2U, at(88 * MM, 5 * MM), 1U);
    (void)pad_on(3U, at(92 * MM, 5 * MM), 1U);
    (void)add_track(OTHER, 0U, at(10 * MM, 0), at(10 * MM, 58 * MM), 0U);
    (void)add_track(OTHER, 0U, at(90 * MM, 0), at(90 * MM, 58 * MM), 0U);
    route_board();
    CHECK(result_is_correct() && are_connected(1U, 2U), "the two pads between the walls");
}

void test_other_connections(void)
{
    test_far_pair();
    test_new_goal();
    test_new_goal_behind_wall();
    test_hole_of_new_via();
    test_way_of_others();
    test_passed_pad_with_layer();
    test_names_of_ends();
    test_closed_pads_beside_row();
    test_near_track();
}
