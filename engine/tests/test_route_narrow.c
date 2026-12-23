/* Boards with one narrow place that the test knows. The router must find a way through each
 * place with more than one step of the finest grid, or say that there can be a way. */
#include "route_testing.h"

/* A wall at x with an opening. free is the space for the middle of the smallest track. */
typedef struct {
    int32_t x;
    int32_t middle;
    int32_t free;
} Opening;

static void add_opening(const Opening *opening, uint32_t layers)
{
    const int32_t half = opening->free / 2 + board.rule.min_width / 2 + board.rule.clearance;
    const int32_t end = board.scene.region.max.y;
    (void)add_block(at(opening->x, 0), at(opening->x + 300 * UM, opening->middle - half), layers);
    (void)add_block(at(opening->x, opening->middle + half), at(opening->x + 300 * UM, end), layers);
}

static bool is_free(const CpRouteTrack *tracks, uint32_t count)
{
    const CpRouteCopper copper = {tracks, count, NULL, 0U};
    CpRouteCheck check = {0};
    return cp_route_check(&board.scene, &board.rule, &copper, &check);
}

/* The way of the test: at 45 degrees to the middle of the opening, through it, and back. */
static bool has_way(const Opening *opening, CpBoardPoint from, CpBoardPoint to)
{
    const int32_t down = opening->middle - from.y;
    const int32_t across = abs(down);
    const CpBoardPoint first = {from.x + across, opening->middle};
    const CpBoardPoint last = {to.x - across, opening->middle};
    const int32_t width = board.rule.min_width;
    const CpRouteTrack tracks[3] = {
        {first, last, width, 0U}, {from, first, width, 0U}, {last, to, width, 0U}};
    return is_free(tracks, down == 0 ? 1U : 3U);
}

/* What the router can say when there is a way that it did not find. */
static bool is_honest(void)
{
    return board.outcome == CP_ROUTE_COMPLETE || board.result.reason == CP_ROUTE_WORK_LIMIT
        || board.result.reason == CP_ROUTE_REGION;
}

/* Two pads with a wall between them. The middle of the opening is not on a line of the grid
 * with the step 2 * least, and only one line of the grid with the step least is free. */
static void route_wall(int32_t distance, uint32_t layers, int32_t least)
{
    const int32_t height = 20 * MM;
    const uint32_t all = (1U << layers) - 1U;
    const CpBoardPoint from = {5 * MM, 10 * MM};
    const CpBoardPoint to = {5 * MM + distance, 10 * MM};
    Opening opening = {5 * MM + distance / 2, 0, 0};
    opening.middle = 8 * MM + (1 + 2 * random_below(4 * MM / (2 * least))) * least;
    opening.free = least + random_below(least);
    board_start(distance + 10 * MM, height, layers);
    (void)add_pad(OWN, 0U, from, at(500 * UM, 500 * UM), all);
    (void)add_pad(OWN, 1U, to, at(500 * UM, 500 * UM), all);
    add_opening(&opening, all);
    route_board();
    CHECK(has_way(&opening, from, to), "the test has a way");
    CHECK(result_is_correct() && is_honest(), "a way through a narrow opening");
}

/* The finest grid needs more memory than there is for the region around both pads, but not
 * for a smaller one. */
static void test_openings(void)
{
    for (uint32_t i = 0U; i < 3U; ++i) {
        random_start(1U + i);
        route_wall(10 * MM, 4U, 25 * UM);
        CHECK(board.outcome == CP_ROUTE_COMPLETE, "an opening for one line of the grid");
        route_wall(30 * MM, 2U, 50 * UM);
        CHECK(board.outcome == CP_ROUTE_COMPLETE, "an opening for two lines of the grid");
    }
}

static void test_little_memory(void)
{
    const size_t before = memory_size;
    uint32_t complete = 0U;
    for (uint32_t i = 0U; i < 8U; ++i) {
        random_start(100U + i);
        memory_size = (size_t)CP_ROUTE_MIN_MEMORY << i % 3U;
        route_wall((8 + 3 * (int32_t)i) * MM, 1U + i % 4U, 25 * UM);
        complete += board.outcome == CP_ROUTE_COMPLETE ? 1U : 0U;
    }
    memory_size = before;
    CHECK(complete > 0U && complete < 8U, "some of the openings need more memory");
}

/* A pad in a box with an opening of 20 um on the side that is not near the other pad.
 * beside is the distance from the middle of the opening to the pad. */
static void start_box(CpBoardPoint pad, int32_t beside)
{
    const int32_t half = 310 * UM;
    const int32_t middle = pad.y + beside;
    board_start(60 * MM, 60 * MM, 1U);
    board.rule.via_size = 0;
    (void)add_pad(OWN, 0U, pad, at(400 * UM, 400 * UM), 1U);
    (void)add_pad(OWN, 1U, at(pad.x + 6 * MM, pad.y), at(400 * UM, 400 * UM), 1U);
    (void)add_block(at(pad.x - 1200 * UM, pad.y - 1200 * UM), at(pad.x + 1200 * UM, pad.y - MM),
                    1U);
    (void)add_block(at(pad.x - 1200 * UM, pad.y + MM), at(pad.x + 1200 * UM, pad.y + 1200 * UM),
                    1U);
    (void)add_block(at(pad.x + MM, pad.y - 1200 * UM), at(pad.x + 1200 * UM, pad.y + 1200 * UM),
                    1U);
    (void)add_block(at(pad.x - 1200 * UM, pad.y - 1200 * UM), at(pad.x - MM, middle - half), 1U);
    (void)add_block(at(pad.x - 1200 * UM, middle + half), at(pad.x - MM, pad.y + 1200 * UM), 1U);
}

/* The finest grid finds a way out of the box, but its memory is too small to go around the
 * long wall. The coarser grids find no way out of the box. */
static void test_box(void)
{
    const CpBoardPoint pad = {30 * MM, 30 * MM};
    start_box(pad, 75 * UM);
    route_board();
    CHECK(result_is_correct() && board.outcome == CP_ROUTE_COMPLETE && board.result.step == 25 * UM,
          "a way out of the box");
    (void)add_block(at(pad.x + 3 * MM, pad.y - 8 * MM), at(pad.x + 3200 * UM, pad.y + 8 * MM), 1U);
    route_board();
    CHECK(result_is_correct() && board.outcome == CP_ROUTE_PARTIAL
              && board.result.reason == CP_ROUTE_WORK_LIMIT && board.result.step == 50 * UM,
          "a way that needs more memory");
    /* Without a line of the finest grid in the opening, the box is closed. */
    start_box(pad, 87 * UM);
    route_board();
    CHECK(result_is_correct() && board.outcome == CP_ROUTE_PARTIAL
              && board.result.reason == CP_ROUTE_NO_WAY && board.result.step == 25 * UM,
          "a closed box");
}

/* The two pads and the opening are on a small board, so no way leaves it. */
static void test_small_board(void)
{
    const Opening opening = {1050 * UM, 1525 * UM, 30 * UM};
    board_start(2200 * UM, 3 * MM, 1U);
    board.scene.region.min.x = 660 * UM;
    (void)add_pad(OWN, 0U, at(700 * UM, 1500 * UM), at(300 * UM, 300 * UM), 1U);
    (void)add_pad(OWN, 1U, at(1900 * UM, 1500 * UM), at(300 * UM, 300 * UM), 1U);
    add_opening(&opening, 1U);
    route_board();
    CHECK(result_is_correct() && board.outcome == CP_ROUTE_COMPLETE, "a way on a small board");
}

/* The pad is in a closed box on its layer. There is one place for a via in the box, and its
 * middle is only on a line of the finest grid. */
static void test_small_via_place(void)
{
    const CpBoardPoint pad = {10 * MM, 10 * MM};
    const CpBoardPoint low = {pad.x + 1025 * UM - 315 * UM, pad.y + 1025 * UM - 315 * UM};
    const CpBoardPoint high = {low.x + 630 * UM, low.y + 630 * UM};
    const int32_t end = 20 * MM;
    const CpBoardPoint ring[5] = {{7 * MM, 7 * MM}, {13 * MM, 7 * MM}, {13 * MM, 13 * MM},
                                  {7 * MM, 13 * MM}, {7 * MM, 7 * MM}};
    board_start(end, end, 2U);
    (void)add_pad(OWN, 0U, pad, at(MM, MM), 1U);
    (void)add_pad(OWN, 1U, at(17 * MM, 10 * MM), at(MM, MM), 3U);
    (void)add_item(CP_ROUTE_COPPER, OTHER, 1U, shape_of(ring, 5U, 100 * UM, false));
    const uint32_t first = add_wall(at(0, 0), at(low.x, end), 3U);
    (void)add_wall(at(high.x, 0), at(end, end), 3U);
    (void)add_wall(at(0, 0), at(end, low.y), 3U);
    (void)add_wall(at(0, high.y), at(end, end), 3U);
    for (uint32_t i = first; i < board.scene.item_count; ++i) {
        board.items[i].no_tracks = false;
    }
    route_board();
    CHECK(result_is_correct() && board.outcome == CP_ROUTE_COMPLETE && board.result.via_count == 1U,
          "a way out with a via");
}

void test_narrow_ways(void)
{
    test_small_board();
    test_small_via_place();
    test_openings();
    test_little_memory();
    test_box();
}
