/* Nets that the router cannot connect: the best part, the objects in the way and the
 * reason. No rule becomes smaller. */
#include "route_testing.h"

static uint32_t own_pad(uint32_t group, int32_t x, int32_t y)
{
    return add_pad(OWN, group, at(x, y), at(MM, MM), board.rule.layers);
}

static bool is_open(CpRouteReason reason)
{
    return result_is_correct() && board.outcome == CP_ROUTE_PARTIAL
        && board.result.reason == reason;
}

static bool names(uint32_t object)
{
    bool found = false;
    for (uint32_t i = 0U; i < board.result.blocker_count; ++i) {
        found = found || board.result.blockers[i] == object;
    }
    return found;
}

/* The largest x of the part that is not complete. */
static int32_t farthest_part(void)
{
    int32_t x = 0;
    for (uint32_t i = board.result.partial_track; i < board.result.track_count; ++i) {
        x = board.tracks[i].from.x > x ? board.tracks[i].from.x : x;
        x = board.tracks[i].to.x > x ? board.tracks[i].to.x : x;
    }
    return x;
}

static void test_wall(void)
{
    board_start(20 * MM, 20 * MM, 1U);
    (void)own_pad(0U, 4 * MM, 10 * MM);
    (void)own_pad(1U, 16 * MM, 10 * MM);
    const uint32_t wall = add_track(OTHER, 0U, at(10 * MM, 0), at(10 * MM, 20 * MM), 0U);
    (void)add_pad(OTHER, 0U, at(7 * MM, 6 * MM), at(MM, MM), 1U);
    route_board();
    CHECK(is_open(CP_ROUTE_NO_WAY), "a wall over the complete board");
    CHECK(board.result.blocker_count == 1U && names(wall), "only the wall is in the way");
    CHECK(board.result.missing == 1U && board.result.connections == 1U, "one is missing");
    CHECK(board.result.open_from + board.result.open_to == 1U, "between the two pads");
    CHECK(board.result.partial_track == 0U && board.result.track_count > 0U, "a part");
    /* One of the two sides comes as near to the wall as the rule permits. */
    const int32_t x = farthest_part();
    CHECK(x == 16 * MM || (x <= 9600 * UM && x > 9500 * UM), "up to the wall");
    CHECK(board.result.step == 25000, "the finest grid has no way");
}

/* Two ways through other copper: over one track, or over three. */
static void test_smaller_set(void)
{
    board_start(20 * MM, 20 * MM, 1U);
    (void)own_pad(0U, 4 * MM, 6 * MM);
    (void)own_pad(1U, 16 * MM, 6 * MM);
    for (int32_t i = 0; i < 3; ++i) {
        (void)add_track(OTHER, 0U, at((9 + i) * MM, 3 * MM), at((9 + i) * MM, 20 * MM), 0U);
    }
    (void)add_track(OTHER, 0U, at(9 * MM, 3 * MM), at(11 * MM, 3 * MM), 0U);
    const uint32_t one = add_track(OTHER, 0U, at(10 * MM, 0), at(10 * MM, 2800 * UM), 0U);
    route_board();
    CHECK(is_open(CP_ROUTE_NO_WAY) && board.result.blocker_count == 1U && names(one),
          "the way over one object");
}

/* The shortest way goes through a track that the caller cannot move. The way through the
 * other one is longer. */
static void test_movable(void)
{
    board_start(20 * MM, 20 * MM, 1U);
    (void)own_pad(0U, 4 * MM, 10 * MM);
    (void)own_pad(1U, 16 * MM, 10 * MM);
    const uint32_t fixed = add_track(OTHER, 0U, at(10 * MM, 0), at(10 * MM, 14 * MM), 0U);
    const uint32_t movable = add_track(OTHER + 1U, 0U, at(10 * MM, 14 * MM), at(10 * MM, 20 * MM),
                                       0U);
    route_board();
    CHECK(is_open(CP_ROUTE_NO_WAY) && board.result.blocker_count == 1U && names(fixed),
          "the shortest way");
    board.items[movable].movable = true;
    route_board();
    CHECK(is_open(CP_ROUTE_NO_WAY) && board.result.blocker_count == 1U && names(movable),
          "the way through the track that can be moved");
    /* Now the way through the copper that can be moved is much longer. */
    board.items[movable].shape.radius = 5 * MM;
    route_board();
    CHECK(is_open(CP_ROUTE_NO_WAY) && names(fixed), "the longer way costs more");
}

/* Two vias in copper that can be moved are better than the way through a thin line of copper
 * that cannot be moved. */
static void test_movable_under_vias(void)
{
    const CpBoardPoint line[2] = {{10 * MM, 0}, {10 * MM, 20 * MM}};
    board_start(20 * MM, 20 * MM, 2U);
    board.rule.clearance = 100 * UM;
    (void)add_pad(OWN, 0U, at(4 * MM, 10 * MM), at(MM, MM), 1U);
    (void)add_pad(OWN, 1U, at(16 * MM, 10 * MM), at(MM, MM), 1U);
    const uint32_t fixed = add_item(CP_ROUTE_COPPER, OTHER, 1U, shape_of(line, 2U, 0, false));
    const uint32_t movable = add_block(at(0, 0), at(20 * MM, 20 * MM), 2U);
    board.items[fixed].clearance = 100 * UM;
    board.items[movable].clearance = 100 * UM;
    route_board();
    CHECK(is_open(CP_ROUTE_NO_WAY) && board.result.blocker_count == 1U && names(fixed),
          "through the thin line");
    board.items[movable].movable = true;
    route_board();
    CHECK(is_open(CP_ROUTE_NO_WAY) && board.result.blocker_count == 1U && names(movable),
          "with two vias through the copper that can be moved");
}

static void test_closed_pad(void)
{
    board_start(20 * MM, 20 * MM, 1U);
    (void)own_pad(0U, 4 * MM, 10 * MM);
    (void)own_pad(1U, 16 * MM, 10 * MM);
    const uint32_t near = add_pad(OTHER, 0U, at(16 * MM, 10 * MM), at(3 * MM, 3 * MM), 1U);
    route_board();
    CHECK(is_open(CP_ROUTE_END_CLOSED) && names(near), "a pad under other copper");
    CHECK(farthest_part() > 13 * MM && farthest_part() <= 14200 * UM,
          "the part from the open side");

    /* The third pad is still connected. */
    (void)own_pad(2U, 4 * MM, 4 * MM);
    route_board();
    CHECK(is_open(CP_ROUTE_END_CLOSED) && board.result.connections == 2U
              && board.result.missing == 1U && board.result.partial_track > 0U,
          "the other connection stays");
}

/* The pad is closed, and its partner is connected to a pad far away. */
static void test_closed_pad_of_long_net(void)
{
    board_start(300 * MM, 100 * MM, 1U);
    (void)own_pad(0U, 20 * MM, 50 * MM);
    (void)own_pad(0U, 280 * MM, 50 * MM);
    (void)own_pad(1U, 26 * MM, 50 * MM);
    const uint32_t cover = add_pad(OTHER, 0U, at(26 * MM, 50 * MM), at(3 * MM, 3 * MM), 1U);
    route_board();
    CHECK(is_open(CP_ROUTE_END_CLOSED) && names(cover) && board.result.step == 25 * UM,
          "a closed pad of a long net");

    /* The pad goes beyond the side of the board, and the board goes on to the right. */
    board_start(300 * MM, 100 * MM, 1U);
    (void)own_pad(0U, 200 * UM, 50 * MM);
    (void)own_pad(1U, 6 * MM, 50 * MM);
    (void)add_pad(OTHER, 0U, at(200 * UM, 50 * MM), at(3 * MM, 3 * MM), 1U);
    route_board();
    CHECK(is_open(CP_ROUTE_END_CLOSED), "a closed pad on the side of the board");
}

/* A group with many pads in a box. One pad is outside of the box, and it is the last one. With
 * one layer, the search can use all pads. With four layers, there are too many ways out of
 * the pads, but the result must not be "no way". */
static void test_many_pads(uint32_t layers)
{
    const uint32_t all = (1U << layers) - 1U;
    enum { ROW = 35, PADS = 1225 };
    const CpBoardPoint low = {3 * MM, 3 * MM};
    const CpBoardPoint high = {7 * MM, 7 * MM};
    board_start(12 * MM, 12 * MM, layers);
    board.rule.via_size = 0;
    for (int32_t i = 0; i < PADS; ++i) {
        const CpBoardPoint pad = {3800 * UM + 13 + i % ROW * 70 * UM,
                                  3800 * UM + 13 + i / ROW * 70 * UM};
        add_end(0U, all, shape_of(&pad, 1U, 100 * UM, false));
    }
    (void)own_pad(0U, 8200 * UM, 8 * MM);
    (void)own_pad(1U, 8200 * UM, 5 * MM);
    (void)add_block(low, at(high.x, low.y + 200 * UM), all);
    (void)add_block(low, at(low.x + 200 * UM, high.y), all);
    (void)add_block(at(low.x, high.y - 200 * UM), high, all);
    (void)add_block(at(high.x - 200 * UM, low.y), high, all);
    route_board();
    CHECK(result_is_correct() && (board.outcome == CP_ROUTE_COMPLETE
                                  || (layers > 1U && board.result.reason == CP_ROUTE_WORK_LIMIT)),
          "the way of the last pad is not closed");
}

/* Other copper has the shape of a trap: the straight way to the closed pad ends in it. The part
 * goes around the trap, because that is nearer to the pad. */
static void test_part_around_trap(void)
{
    board_start(40 * MM, 20 * MM, 1U);
    (void)own_pad(0U, 4 * MM, 10 * MM);
    (void)own_pad(1U, 36 * MM, 10 * MM);
    const uint32_t near = add_pad(OTHER, 0U, at(36 * MM, 10 * MM), at(3 * MM, 3 * MM), 1U);
    (void)add_block(at(12 * MM, 4 * MM), at(30 * MM, 4300 * UM), 1U);
    (void)add_block(at(12 * MM, 15700 * UM), at(30 * MM, 16 * MM), 1U);
    (void)add_block(at(29700 * UM, 4 * MM), at(30 * MM, 16 * MM), 1U);
    route_board();
    CHECK(is_open(CP_ROUTE_END_CLOSED) && names(near) && board.result.blocker_count == 1U,
          "a closed pad behind a trap");
    CHECK(farthest_part() > 34 * MM, "the part that is nearest to the pad");
}

static void test_layers(void)
{
    board_start(20 * MM, 20 * MM, 2U);
    board.rule.via_size = 0;
    (void)add_pad(OWN, 0U, at(4 * MM, 10 * MM), at(MM, MM), 1U);
    (void)add_pad(OWN, 1U, at(16 * MM, 10 * MM), at(MM, MM), 2U);
    route_board();
    CHECK(is_open(CP_ROUTE_NO_LAYER) && board.result.blocker_count == 0U
              && board.result.blockers_known && board.result.step == 0,
          "two layers without a via");

    /* Each of the three pads is on another layer. */
    board_start(20 * MM, 20 * MM, 3U);
    board.rule.via_size = 0;
    (void)add_pad(OWN, 0U, at(4 * MM, 10 * MM), at(MM, MM), 1U);
    (void)add_pad(OWN, 1U, at(8 * MM, 10 * MM), at(MM, MM), 2U);
    (void)add_pad(OWN, 2U, at(16 * MM, 10 * MM), at(MM, MM), 4U);
    route_board();
    CHECK(is_open(CP_ROUTE_NO_LAYER) && board.result.missing == 2U
              && board.result.blocker_count == 0U, "three layers without a via");

    /* The nearest two pads have no layer in common, but two others have. */
    board_start(20 * MM, 20 * MM, 2U);
    board.rule.via_size = 0;
    (void)add_pad(OWN, 0U, at(4 * MM, 5 * MM), at(MM, MM), 1U);
    (void)add_pad(OWN, 0U, at(4 * MM, 15 * MM), at(MM, MM), 2U);
    (void)add_pad(OWN, 1U, at(8 * MM, 5 * MM), at(MM, MM), 2U);
    const uint32_t wall = add_track(OTHER, 0U, at(0, 10 * MM), at(20 * MM, 10 * MM), 1U);
    route_board();
    CHECK(is_open(CP_ROUTE_NO_WAY) && board.result.blocker_count == 1U && names(wall)
              && board.result.open_from + board.result.open_to == 3U,
          "the two pads that have a layer in common");
    board_start(20 * MM, 20 * MM, 2U);
    board.rule.layers = 1U;
    (void)add_pad(OWN, 0U, at(4 * MM + 1, 10 * MM), at(MM, MM), 1U);
    (void)add_pad(OWN, 1U, at(16 * MM + 1, 10 * MM), at(MM, MM), 2U);
    route_board();
    CHECK(result_is_correct() && board.outcome == CP_ROUTE_COMPLETE
              && board.result.via_count == 1U, "a pad on a layer without tracks");
}

/* A very small object is exactly at one of the two ends, so only the last part of the way is too
 * near to it. */
static void test_object_at_end(void)
{
    for (int32_t i = 0; i < 4; ++i) {
        const CpBoardPoint ends[2] = {{5 * MM, 5 * MM}, {5 * MM + (i < 2 ? 8 : 3) * MM + 20 * UM,
                                                         5 * MM}};
        board_start(20 * MM, 20 * MM, 1U);
        board.rule.width = 10 * UM;
        board.rule.min_width = 10 * UM;
        board.rule.clearance = 0;
        add_end(0U, 1U, shape_of(&ends[0], 1U, 100 * UM, false));
        add_end(1U, 1U, shape_of(&ends[1], 1U, 100 * UM, false));
        const uint32_t dot = add_item(CP_ROUTE_COPPER, OTHER, 1U,
                                      shape_of(&ends[i % 2], 1U, 2 * UM, false));
        board.items[dot].clearance = 0;
        route_board();
        CHECK(is_open(CP_ROUTE_END_CLOSED) && board.result.blocker_count == 1U && names(dot),
              "an object at the end of the way");
    }
}

/* A new track goes over a pad on another layer. That is no connection to the pad. */
static void test_track_over_pad(void)
{
    for (uint32_t i = 0U; i < 2U; ++i) {
        board_start(20 * MM, 20 * MM, 2U);
        (void)add_pad(OWN, 0U, at(4 * MM, 10 * MM), at(MM, MM), 1U);
        (void)add_pad(OWN, 1U, at(16 * MM, 10 * MM), at(MM, MM), 1U);
        (void)add_pad(OWN, 2U, at(10 * MM, 10 * MM), at(MM, MM), 2U);
        if (i == 0U) {
            board.rule.via_size = 0;
        } else {
            const uint32_t area = add_wall(at(0, 0), at(20 * MM, 20 * MM), 3U);
            board.items[area].no_tracks = false;
        }
        route_board();
        CHECK(is_open(i == 0U ? CP_ROUTE_NO_LAYER : CP_ROUTE_NO_WAY)
                  && board.result.missing == 1U && board.result.partial_track == 1U,
              "a track over a pad on another layer");
    }
}

/* The only way is along the side of the region, with the middle of the track exactly on it. */
static void test_side_of_region(void)
{
    for (int32_t i = 0; i < 2; ++i) {
        board_start(20 * MM, 20 * MM, 1U);
        (void)own_pad(0U, 5 * MM, 5 * MM);
        (void)own_pad(1U, 15 * MM, 5 * MM);
        (void)add_block(at(10 * MM, 300 * UM - i), at(11 * MM, 20 * MM), 1U);
        route_board();
        CHECK(i == 0 ? result_is_correct() && board.outcome == CP_ROUTE_COMPLETE
                     : is_open(CP_ROUTE_NO_WAY), "a way on the side of the region");
    }
}

/* The largest coordinates: the length of a way is not a sign for a layer that is missing. */
static void test_long_board(void)
{
    board_start(1300 * MM, 20 * MM, 1U);
    board.rule.via_size = 0;
    (void)own_pad(0U, 50 * MM, 10 * MM);
    (void)own_pad(1U, 1250 * MM, 10 * MM);
    /* A coordinate of geom.h is not larger than 1 m. */
    route_board();
    CHECK(board.outcome == CP_ROUTE_REFUSED, "a position that is too far away");
    board_start(1300 * MM, 20 * MM, 1U);
    board.scene.region.min.x = -650 * MM;
    board.scene.region.max.x = 650 * MM;
    board.rule.via_size = 0;
    (void)own_pad(0U, -600 * MM, 10 * MM);
    (void)own_pad(1U, 600 * MM, 10 * MM);
    route_board();
    CHECK(result_is_correct() && board.outcome == CP_ROUTE_COMPLETE, "two pads 1.2 m apart");
}

/* The way through this copper has a higher cost than one search can count. */
static void test_long_cover(void)
{
    board_start(MM, 800 * UM, 1U);
    board.scene.region.min.x = -970 * MM;
    board.scene.region.max.x = 970 * MM;
    (void)add_pad(OWN, 0U, at(-950 * MM, 400 * UM), at(200 * UM, 200 * UM), 1U);
    (void)add_pad(OWN, 1U, at(950 * MM, 400 * UM), at(200 * UM, 200 * UM), 1U);
    const uint32_t cover = add_block(at(-960 * MM, 0), at(960 * MM, 800 * UM), 1U);
    route_board();
    CHECK(is_open(CP_ROUTE_END_CLOSED) && board.result.blocker_count == 1U && names(cover),
          "copper over a long way");
}

/* The only opening is far away from the two pads. */
static void test_far_way(void)
{
    board_start(100 * MM, 100 * MM, 1U);
    (void)own_pad(0U, 8 * MM, 10 * MM);
    (void)own_pad(1U, 12 * MM, 10 * MM);
    const uint32_t wall = add_track(OTHER, 0U, at(10 * MM, 0), at(10 * MM, 90 * MM), 0U);
    route_board();
    CHECK(is_open(CP_ROUTE_REGION) && names(wall) && board.result.step == 100 * UM,
          "a way outside of the largest region");

    /* A closed pad is nearer. Its reason says more than that of the other connection. */
    (void)own_pad(2U, 5 * MM, 10 * MM);
    (void)add_track(OTHER, 0U, at(4 * MM, 9 * MM), at(6 * MM, 9 * MM), 0U);
    (void)add_track(OTHER, 0U, at(6 * MM, 9 * MM), at(6 * MM, 11 * MM), 0U);
    (void)add_track(OTHER, 0U, at(6 * MM, 11 * MM), at(4 * MM, 11 * MM), 0U);
    (void)add_track(OTHER, 0U, at(4 * MM, 11 * MM), at(4 * MM, 9 * MM), 0U);
    route_board();
    CHECK(is_open(CP_ROUTE_NO_WAY) && board.result.missing == 2U && board.result.step == 25 * UM,
          "a closed pad, and a way outside of the region");

    board_start(100 * MM, 100 * MM, 1U);
    (void)own_pad(0U, 8 * MM, 10 * MM);
    (void)own_pad(1U, 12 * MM, 10 * MM);
    (void)add_track(OTHER, 0U, at(10 * MM, 0), at(10 * MM, 30 * MM), 0U);
    route_board();
    CHECK(result_is_correct() && board.outcome == CP_ROUTE_COMPLETE, "a way in a larger region");
}

/* Two pads that are not on one grid. The second one is in a box, and its opening has a line of the
 * grid of the first pad, but not of the second one. */
static void start_two_grids(int32_t place)
{
    const CpBoardPoint first = {5 * MM, 10 * MM};
    const CpBoardPoint second = {9 * MM, place};
    board_start(20 * MM, 20 * MM, 1U);
    board.rule.via_size = 0;
    add_end(0U, 1U, shape_of(&first, 1U, 100 * UM, false));
    add_end(1U, 1U, shape_of(&second, 1U, 100 * UM, false));
}

static uint32_t add_thin_wall(const int32_t *line)
{
    const CpBoardPoint wall[2] = {at(line[0] * UM, line[1] * UM), at(line[2] * UM, line[3] * UM)};
    const uint32_t item = add_item(CP_ROUTE_COPPER, OTHER, 1U, shape_of(wall, 2U, 50 * UM, false));
    board.items[item].clearance = 0;
    return item;
}

/* The walls of the box, and a wall between the two pads. */
static const int32_t box_walls[6][4] = {{7000, 8000, 7000, 9695}, {7000, 10405, 7000, 12000},
                                        {7000, 8000, 11000, 8000}, {11000, 8000, 11000, 12000},
                                        {7000, 12000, 11000, 12000}, {6000, 0, 6000, 20000}};

/* The box shows that there is no way. The list must name one of its walls. */
static void test_pads_on_two_grids(void)
{
    static const int32_t places[4] = {10007500, 10012500, 10017500, 10032500};
    for (uint32_t i = 0U; i < 4U; ++i) {
        start_two_grids(places[i]);
        for (uint32_t k = 0U; k < 5U; ++k) {
            (void)add_thin_wall(box_walls[k]);
        }
        route_board();
        CHECK(result_is_correct() && (board.outcome == CP_ROUTE_COMPLETE || blockers_are_real()),
              "two pads that are not on one grid");
    }
}

/* The first search names only the wall between the pads. The second run of the router must see each
 * wall of the box, also when it is the first or the last item of the scene, and then the list gets
 * one more. */
static void test_last_item(void)
{
    for (uint32_t i = 0U; i < 10U; ++i) {
        /* First, each wall of the box is the last item, and then each one is the first item. */
        const bool first = i >= 5U;
        start_two_grids(10012500);
        uint32_t between = first ? 0U : add_thin_wall(box_walls[5]);
        for (uint32_t k = 1U; k <= 5U; ++k) {
            (void)add_thin_wall(box_walls[(i + k) % 5U]);
        }
        between = first ? add_thin_wall(box_walls[5]) : between;
        route_board();
        CHECK(is_open(CP_ROUTE_NO_WAY) && names(between) && board.result.blocker_count == 2U
                  && blockers_are_real(), "a list that needs the first or the last item of the scene");
    }
}

/* Two walls with a very small opening. The first and the second wall can have the opening at
 * different places of the grid. Each list that is known is a correct one. */
static void test_walls_on_two_grids(void)
{
    for (int32_t i = 0; i < 8; ++i) {
        const int32_t shift = i * 3125;
        const CpBoardPoint places[2] = {{4 * MM, 10 * MM}, {16 * MM, 10 * MM + shift}};
        board_start(20 * MM, 20 * MM, 1U);
        board.rule.via_size = 0;
        add_end(0U, 1U, shape_of(&places[0], 1U, 100 * UM, false));
        add_end(1U, 1U, shape_of(&places[1], 1U, 100 * UM, false));
        for (int32_t k = 0; k < 4; ++k) {
            /* The space for the middle of the track is 6 um, beside the grid of one of the pads. */
            const int32_t middle = 9 * MM + (k < 2 ? 0 : 1) * shift + 12500 * (i % 2);
            const int32_t x = (k < 2 ? 8 : 12) * MM;
            const CpBoardPoint wall[2] = {
                {x, k % 2 == 0 ? 0 : middle + 303 * UM},
                {x, k % 2 == 0 ? middle - 303 * UM : 20 * MM}};
            const uint32_t item = add_item(CP_ROUTE_COPPER, OTHER, 1U,
                                           shape_of(wall, 2U, 0, false));
            board.items[item].clearance = 0;
        }
        route_board();
        CHECK(result_is_correct() && (board.outcome == CP_ROUTE_COMPLETE || blockers_are_real()),
              "two walls that are not on one grid");
    }
}

static void test_many_objects(void)
{
    enum { WALLS = 40 };
    board_start(60 * MM, 6 * MM, 1U);
    (void)own_pad(0U, 2 * MM, 3 * MM);
    (void)own_pad(1U, 58 * MM, 3 * MM);
    for (int32_t i = 0; i < WALLS; ++i) {
        (void)add_track(OTHER, 0U, at((10 + i) * MM, 0), at((10 + i) * MM, 6 * MM), 0U);
    }
    route_board();
    CHECK(is_open(CP_ROUTE_NO_WAY) && board.result.more_blockers && !board.result.blockers_known
              && board.result.blocker_count == (uint32_t)CP_ROUTE_MAX_BLOCKERS,
          "more objects than the list can have");
}

/* The proof for the list writes its copper after that of the result. An array without space for it
 * gives no proof, and the list is then empty. */
static void test_proof_in_full_arrays(void)
{
    const CpBoardPoint low = {10 * MM, 8 * MM};
    board_start(20 * MM, 20 * MM, 2U);
    (void)add_pad(OWN, 0U, at(4 * MM, 4 * MM), at(MM, MM), 1U);
    (void)add_pad(OWN, 1U, at(8 * MM, 4 * MM), at(MM, MM), 2U);
    (void)add_pad(OWN, 2U, at(14 * MM, 12 * MM), at(MM, MM), 1U);
    /* Without this copper on both layers, the last pad has a way. A via must go around a part of
     * the board that has no tracks on the layer of this pad. */
    const uint32_t cover = add_block(low, at(18 * MM, 16 * MM), 3U);
    (void)add_wall(at(0, 6 * MM), at(20 * MM, 7 * MM), 1U);
    route_board();
    const CpRouteResult first = board.result;
    CHECK(is_open(CP_ROUTE_END_CLOSED) && first.blockers_known && names(cover)
              && first.blocker_count == 1U && first.partial_via == 1U && first.track_count > 0U,
          "one object in the way");
    route_board_with(first.track_count, TEST_VIAS);
    CHECK(is_open(CP_ROUTE_END_CLOSED) && !board.result.blockers_known
              && board.result.blocker_count == 0U && board.result.checked < first.checked,
          "no space for the tracks of the proof");
    route_board_with(TEST_TRACKS, first.via_count);
    CHECK(is_open(CP_ROUTE_END_CLOSED) && !board.result.blockers_known
              && board.result.blocker_count == 0U, "no space for the vias of the proof");
}

/* An array of the result that is too small never gives wrong numbers. */
static void test_full_arrays(void)
{
    board_start(20 * MM, 20 * MM, 2U);
    (void)add_pad(OWN, 0U, at(4 * MM, 5 * MM), at(MM, MM), 1U);
    (void)add_pad(OWN, 1U, at(15 * MM, 5 * MM), at(MM, MM), 1U);
    (void)add_track(OTHER, 0U, at(10 * MM, 0), at(10 * MM, 20 * MM), 0U);
    route_board_with(0U, TEST_VIAS);
    CHECK(is_open(CP_ROUTE_WORK_LIMIT) && strcmp(board.result.detail, "tracks") == 0
              && board.result.track_count == 0U && !board.result.blockers_known
              && board.result.blocker_count == 0U, "no space for tracks, also not for the proof");
    route_board_with(TEST_TRACKS, 1U);
    CHECK(is_open(CP_ROUTE_WORK_LIMIT) && strcmp(board.result.detail, "vias") == 0
              && board.result.via_count <= 1U, "no space for vias");
    route_board_with(0U, 0U);
    CHECK(is_open(CP_ROUTE_WORK_LIMIT) && board.result.length == 0, "no arrays");
}

/* Two pads on the upper layer, with a wall between them. */
static void start_wall(CpBoardPoint size, int32_t hole_to_hole)
{
    const int32_t middle = size.x / 2;
    board_start(size.x, size.y, 2U);
    board.rule.hole_to_hole = hole_to_hole;
    (void)add_pad(OWN, 0U, at(middle - 1500 * UM, size.y / 2), at(MM, MM), 1U);
    (void)add_pad(OWN, 1U, at(middle + 1500 * UM, size.y / 2), at(MM, MM), 1U);
    (void)add_track(OTHER, 0U, at(middle, 0), at(middle, size.y), 0U);
}

/* The shortest way under a wall has two vias that are too near to each other. */
static void test_near_vias(void)
{
    start_wall(at(20 * MM, 20 * MM), 5 * MM);
    route_board();
    CHECK(result_is_correct() && board.outcome == CP_ROUTE_COMPLETE && board.result.via_count == 2U,
          "another place for one of the vias");

    /* A board without two places that are far enough from each other. */
    start_wall(at(6 * MM, 3 * MM), 7 * MM);
    route_board();
    CHECK(is_open(CP_ROUTE_WORK_LIMIT) && board.result.missing == 1U
              && *board.result.detail == '\0', "no place for the second via");
    CHECK(board.result.blocker_count == 1U && names(2U),
          "the wall, because the way under it has no place for its vias");
}

/* The last pad is on a layer without tracks, so it needs a via in its middle. The hole of the
 * first via is too near to it, on the complete board. There is no way through any object, so
 * the list of the objects is not an answer. */
static void test_unknown_objects(void)
{
    board_start(12 * MM, 12 * MM, 3U);
    board.rule.layers = 3U;
    board.rule.hole_to_hole = 20 * MM;
    (void)add_pad(OWN, 0U, at(4 * MM, 4 * MM), at(MM, MM), 1U);
    (void)add_pad(OWN, 1U, at(6 * MM, 4 * MM), at(MM, MM), 2U);
    (void)add_pad(OWN, 2U, at(6 * MM, 10 * MM), at(MM, MM), 4U);
    route_board();
    CHECK(result_is_correct() && board.outcome == CP_ROUTE_PARTIAL && board.result.missing == 1U
              && board.result.via_count == 1U && board.result.blocker_count == 0U
              && !board.result.blockers_known, "no way through the objects");
}

/* Vias are permitted only in two small places. Their distance is 0.22 nm less than the holes
 * need, and half of the drill is not a whole number of nanometres. */
static void test_odd_drill(void)
{
    const int32_t end = 20 * MM;
    const CpBoardPoint line[2] = {{10350 * UM, 0}, {10350 * UM, end}};
    const int32_t boxes[7][4] = {{0, 0, 9850, 20000}, {10150, 0, 10550, 20000},
                                 {10850, 0, 20000, 20000}, {9850, 0, 10150, 9850},
                                 {9850, 10150, 10150, 20000}, {10550, 0, 10850, 9950},
                                 {10550, 10250, 10850, 20000}};
    board_start(end, end, 2U);
    board.rule.via_size = 300 * UM;
    board.rule.via_drill = 200001;
    board.rule.hole_to_hole = 507106;
    board.rule.clearance = 0;
    board.rule.hole_clearance = 0;
    for (uint32_t i = 0U; i < 7U; ++i) {
        const uint32_t area = add_wall(at(boxes[i][0] * UM, boxes[i][1] * UM),
                                       at(boxes[i][2] * UM, boxes[i][3] * UM), 3U);
        board.items[area].no_tracks = false;
    }
    const uint32_t wall = add_item(CP_ROUTE_COPPER, OTHER, 1U, shape_of(line, 2U, 0, false));
    board.items[wall].clearance = 0;
    (void)add_pad(OWN, 0U, at(5 * MM, 10 * MM), at(MM, MM), 1U);
    (void)add_pad(OWN, 1U, at(10 * MM, 15 * MM), at(MM, MM), 2U);
    (void)add_pad(OWN, 2U, at(15 * MM, 10 * MM), at(MM, MM), 1U);
    route_board();
    CHECK(is_open(CP_ROUTE_NO_WAY) && board.result.missing == 1U, "holes that are too near");
    board.rule.hole_to_hole = 507105;
    route_board();
    CHECK(result_is_correct() && board.outcome == CP_ROUTE_COMPLETE && board.result.via_count == 2U,
          "holes at the smallest distance");
}

void test_failed_nets(void)
{
    test_wall();
    test_smaller_set();
    test_movable();
    test_movable_under_vias();
    test_closed_pad();
    test_closed_pad_of_long_net();
    test_part_around_trap();
    test_layers();
    if (board_turn == TURN_NONE) {
        /* These boards need the most time, and another direction shows nothing new. */
        test_many_pads(1U);
        test_many_pads(4U);
        test_long_board();
        test_long_cover();
    }
    test_far_way();
    test_pads_on_two_grids();
    test_last_item();
    test_walls_on_two_grids();
    test_many_objects();
    test_full_arrays();
    test_proof_in_full_arrays();
    test_near_vias();
    test_unknown_objects();
    test_object_at_end();
    test_track_over_pad();
    test_side_of_region();
    test_odd_drill();
}
