/* The ends of a net: how many there are, where a track or a via can be on them, and areas. */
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

/* An area that permits vias and no tracks, or tracks and no vias. */
static void add_area(CpBoardPoint low, CpBoardPoint high, uint32_t layers, bool vias)
{
    const uint32_t area = add_wall(low, high, layers);
    board.items[area].no_vias = !vias;
    board.items[area].no_tracks = vias;
}

/* Vias are only possible in this box, for their middle. */
static void add_via_place(CpBoardPoint middle, int32_t half, uint32_t layers)
{
    const int32_t size = board.rule.via_size / 2 + half;
    const CpBoardPoint end = board.scene.region.max;
    add_area(at(0, 0), at(end.x, middle.y - size), layers, false);
    add_area(at(0, middle.y + size), end, layers, false);
    add_area(at(0, middle.y - size), at(middle.x - size, middle.y + size), layers, false);
    add_area(at(middle.x + size, middle.y - size), at(end.x, middle.y + size), layers, false);
}

/* A ring of other copper around a pad, with this distance to its middle. */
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

/* ---- The number of the ends ------------------------------------------------------------- */

/* A row of long pads. The nearer pad of the net is closed, and the way out of the next one is
 * exactly between two others. The net has more ends behind a wall, and they change nothing. */
static void route_row(int32_t others, uint32_t layers)
{
    const uint32_t all = (1U << layers) - 1U;
    const CpBoardPoint open = {8 * MM + 12345, 5 * MM + 77};
    const int32_t pitch = 510 * UM;
    const int32_t closed = open.x - 2 * pitch;
    board_start(20 * MM, 20 * MM, layers);
    board.rule.width = 150 * UM;
    board.rule.min_width = 150 * UM;
    board.rule.clearance = 125 * UM;
    board.rule.via_size = 0;
    for (int32_t i = -3; i < 2; ++i) {
        const bool own = i % 2 == 0;
        (void)add_pad(own ? OWN : OTHER, 0U, at(open.x + i * pitch, open.y),
                      at((own ? 200 : 620) * UM, 2 * MM), 1U);
    }
    (void)add_block(at(closed - 50 * UM, 6300 * UM), at(closed + 50 * UM, 6500 * UM), 1U);
    (void)add_block(at(0, 3600 * UM), at(20 * MM, 3900 * UM), all);
    for (int32_t i = 0; i < others; ++i) {
        const int32_t x = 7 * MM + i * 10 * UM;
        (void)add_track(OWN, 0U, at(x, 3300 * UM), at(x + 10 * UM, 3300 * UM), 0U);
    }
    for (uint32_t i = 0U; i < board.scene.item_count; ++i) {
        board.items[i].clearance = 125 * UM;
    }
    (void)add_pad(OWN, 1U, at(closed, 8 * MM), at(400 * UM, 400 * UM), 1U);
    route_board();
}

static void test_number_of_ends(void)
{
    static const int32_t others[] = {0, 8, 24, 200};
    for (uint32_t layers = 1U; layers <= 4U; layers *= 2U) {
        int64_t length = 0;
        for (uint32_t i = 0U; i < 4U; ++i) {
            route_row(others[i], layers);
            CHECK(is_complete(), "the open pad of a row");
            length = i == 0U ? board.result.length : length;
            CHECK(board.result.length == length, "the same way with each number of ends");
        }
    }
}

/* The closed pad has a second pad that is also closed, 60 mm away. */
static void test_closed_pads_apart(void)
{
    const CpBoardPoint first = {5 * MM, 5 * MM};
    const CpBoardPoint second = {60 * MM, 60 * MM};
    board_start(150 * MM, 150 * MM, 1U);
    (void)pad_on(0U, first, 1U);
    add_ring(first, 700 * UM, 1U);
    (void)pad_on(0U, second, 1U);
    add_ring(second, 700 * UM, 1U);
    (void)pad_on(1U, at(9 * MM, 5 * MM), 1U);
    route_board();
    CHECK(is_open(CP_ROUTE_NO_WAY) && board.result.step == 25 * UM, "two closed pads of a group");
}

/* A closed pad, and a second one of the same group near it. The way out of its ring has space
 * for one line of the finest grid only. */
static void test_second_pad_open(void)
{
    const CpBoardPoint first = {5 * MM, 5 * MM};
    const CpBoardPoint second = {5 * MM, 9 * MM};
    const CpBoardPoint low = {second.x - 1200 * UM, second.y - 1200 * UM};
    const CpBoardPoint high = {second.x + 1200 * UM, second.y + 1200 * UM};
    const int32_t middle = second.y + 75 * UM;
    board_start(60 * MM, 60 * MM, 1U);
    (void)pad_on(0U, first, 1U);
    (void)add_pad(OTHER, 0U, first, at(2 * MM, 2 * MM), 1U);
    (void)pad_on(0U, second, 1U);
    (void)add_block(low, at(high.x, second.y - MM), 1U);
    (void)add_block(at(low.x, second.y + MM), high, 1U);
    (void)add_block(at(second.x + MM, low.y), high, 1U);
    (void)add_block(low, at(second.x - MM, middle - 310 * UM), 1U);
    (void)add_block(at(low.x, middle + 310 * UM), at(second.x - MM, high.y), 1U);
    (void)pad_on(1U, at(9 * MM, 5 * MM), 1U);
    route_board();
    CHECK(result_is_correct() && (board.outcome == CP_ROUTE_COMPLETE
                                  || board.result.reason == CP_ROUTE_WORK_LIMIT),
          "the second pad has a way");
}

/* The first pad is closed, and the second one is not on the two coarser grids. All places near
 * it are closed there, but not on the finest grid. */
static void test_second_pad_between_lines(void)
{
    const CpBoardPoint first = {5 * MM, 5 * MM};
    const CpBoardPoint second = {4025 * UM, 6625 * UM};
    const int32_t half = 310 * UM;
    board_start(30 * MM, 30 * MM, 1U);
    (void)pad_on(0U, first, 1U);
    (void)add_pad(OTHER, 0U, first, at(2 * MM, 2 * MM), 1U);
    (void)pad_on(0U, second, 1U);
    (void)add_block(at(second.x - MM, second.y - MM), at(second.x + 3 * MM, second.y - half), 1U);
    (void)add_block(at(second.x - MM, second.y + half), at(second.x + 3 * MM, second.y + MM), 1U);
    (void)add_block(at(second.x - MM, second.y - MM), at(second.x - half, second.y + MM), 1U);
    (void)add_track(OWN, 1U, at(9 * MM, 5 * MM), at(9200 * UM, 5 * MM), 0U);
    route_board();
    CHECK(is_complete(), "a second pad that only the finest grid can leave");
}

/* The first pad is in a ring. The second one is open, but far from the first one and from the
 * goal. */
static void test_second_pad_far(void)
{
    board_start(40 * MM, 40 * MM, 1U);
    (void)pad_on(0U, at(5 * MM, 5 * MM), 1U);
    add_ring(at(5 * MM, 5 * MM), 700 * UM, 1U);
    (void)pad_on(0U, at(5 * MM, 25 * MM), 1U);
    (void)pad_on(1U, at(9 * MM, 5 * MM), 1U);
    route_board();
    CHECK(is_complete(), "the open pad is outside of the first region");
}

/* The way out of the open pad is exactly on its middle line, between two lines of the grid. It
 * starts behind a free place around the pad, so the first links have an end there. */
static void test_way_behind_place(void)
{
    const CpBoardPoint open = {5 * MM, 10 * MM + 12345};
    const int32_t half = 305 * UM;
    board_start(30 * MM, 30 * MM, 1U);
    (void)pad_on(0U, at(5 * MM, 5 * MM), 1U);
    (void)add_pad(OTHER, 0U, at(5 * MM, 5 * MM), at(2 * MM, 2 * MM), 1U);
    (void)pad_on(0U, open, 1U);
    (void)add_block(at(open.x - MM, open.y - MM), at(open.x - 700 * UM, open.y + MM), 1U);
    (void)add_block(at(open.x - MM, open.y - MM), at(open.x + MM, open.y - 700 * UM), 1U);
    (void)add_block(at(open.x - MM, open.y + 700 * UM), at(open.x + MM, open.y + MM), 1U);
    (void)add_block(at(open.x + 700 * UM, open.y - MM), at(open.x + 1200 * UM, open.y - half), 1U);
    (void)add_block(at(open.x + 700 * UM, open.y + half), at(open.x + 1200 * UM, open.y + MM), 1U);
    (void)pad_on(1U, at(9 * MM, 5 * MM), 1U);
    route_board();
    CHECK(is_complete(), "a narrow way behind a free place");
}

/* ---- Vias on the ends --------------------------------------------------------------------- */

enum { PAD = 0, TRACK = 1, AREA = 2, END_KINDS = 3 };

static void add_kind(uint32_t group, int32_t kind, CpBoardPoint middle)
{
    const CpBoardPoint low = {middle.x - MM, middle.y - 2 * MM};
    const CpBoardPoint high = {middle.x + MM, middle.y + 2 * MM};
    const CpBoardPoint corners[4] = {low, {high.x, low.y}, high, {low.x, high.y}};
    if (kind == PAD) {
        (void)pad_on(group, middle, 1U);
    } else if (kind == TRACK) {
        (void)add_track(OWN, group, at(middle.x, low.y), at(middle.x, high.y), 0U);
    } else {
        add_end(group, 1U, shape_of(corners, 4U, 0, true));
    }
    add_area(at(low.x - MM, low.y - MM), at(high.x + MM, high.y + MM), 1U, true);
}

/* The ends are in areas without tracks, so they need a via on their copper. The place is on
 * the grid of the other end, or beside it. */
static void test_only_vias(void)
{
    static const int32_t beside[] = {0, 37, 12345, 30000};
    for (int32_t i = 0; i < END_KINDS * END_KINDS * 4; ++i) {
        const int32_t shift = beside[i % 4];
        board_start(20 * MM, 20 * MM, 2U);
        add_kind(0U, i / 4 % END_KINDS, at(5 * MM + shift, 10 * MM + shift));
        add_kind(1U, i / 4 / END_KINDS, at(15 * MM, 10 * MM));
        route_board();
        CHECK(is_complete() && board.result.via_count == 2U, "a via on each of the two ends");
    }
}

/* A pad on the upper layer and a plane on the other one, where no track is permitted. The
 * pad is in an area without tracks too, so the only way is a via in its middle. The nearer
 * pad of the net is closed for a via, and the open one is not on its grid. */
static void test_via_into_plane(void)
{
    const CpBoardPoint plane[4] = {{0, 0}, {20 * MM, 0}, {20 * MM, 20 * MM}, {0, 20 * MM}};
    for (int32_t i = 0; i < 3; ++i) {
        const CpBoardPoint open = {8 * MM + 37, 8 * MM + 12345};
        board_start(20 * MM, 20 * MM, 2U);
        board.rule.layers = 1U;
        if (i > 0) {
            (void)pad_on(i == 1 ? 0U : 1U, at(4 * MM, 4 * MM), 1U);
            add_area(at(3 * MM, 3 * MM), at(5 * MM, 5 * MM), 1U, false);
        }
        (void)pad_on(i == 2 ? 1U : 0U, open, 1U);
        add_area(at(0, 0), at(20 * MM, 20 * MM), 1U, true);
        add_end(i == 2 ? 0U : 1U, 2U, shape_of(plane, 4U, 0, true));
        route_board();
        CHECK(is_complete() && board.result.via_count == 1U && board.result.track_count == 0U
                  && board.vias[0].at.x == open.x && board.vias[0].at.y == open.y,
              "a via in the middle of a pad into a plane");
    }
}

/* No track is permitted, so only a via at one place can connect the two ends. */
static void test_ends_at_one_place(void)
{
    const CpBoardPoint middle = {7 * MM, 7 * MM};
    const CpBoardPoint area[4] = {{5 * MM, 5 * MM}, {9 * MM, 5 * MM}, {9 * MM, 9 * MM},
                                  {5 * MM, 9 * MM}};
    board_start(12 * MM, 12 * MM, 2U);
    add_area(at(0, 0), at(12 * MM, 12 * MM), 3U, true);
    (void)pad_on(0U, middle, 1U);
    (void)pad_on(1U, middle, 2U);
    route_board();
    CHECK(is_complete() && board.result.via_count == 1U && board.result.track_count == 0U,
          "a via between two pads");

    /* These overlap on one layer. The caller must give them one group, but this is no defect of
     * the router. */
    board_start(12 * MM, 12 * MM, 2U);
    add_area(at(0, 0), at(12 * MM, 12 * MM), 3U, true);
    (void)pad_on(0U, middle, 1U);
    add_end(1U, 1U, shape_of(area, 4U, 0, true));
    route_board();
    CHECK(board.outcome != CP_ROUTE_REFUSED && board.result.reason != CP_ROUTE_CHECK_FAILED,
          "a pad on an area of the same layer");
}

/* The end is a track on a layer where the rule permits no new track, and there is no place for
 * a via on its middle line. */
static void test_track_on_other_layer(void)
{
    for (int32_t i = 0; i < 2; ++i) {
        const int32_t x = 12030 * UM;
        board_start(20 * MM, 20 * MM, 2U);
        board.rule.layers = 1U;
        (void)pad_on(0U, at(5 * MM, 10 * MM), 1U);
        (void)add_track(OWN, 1U, at(x, 5 * MM), at(x + i * 3 * MM, 15 * MM), 1U);
        add_area(at(x + 295 * UM, 0), at(20 * MM, 20 * MM), 3U, false);
        route_board();
        CHECK(is_complete() && board.result.via_count == 1U, "no short track on a closed layer");
    }
}

/* The hole of the via needs more distance to other copper than the copper of the via. */
static void test_hole_clearance(void)
{
    board_start(20 * MM, 20 * MM, 2U);
    board.rule.clearance = 100 * UM;
    board.rule.hole_clearance = 500 * UM;
    (void)pad_on(0U, at(5 * MM, 10 * MM), 1U);
    (void)pad_on(1U, at(8 * MM, 10 * MM), 2U);
    for (int32_t i = 0; i < 4; ++i) {
        const uint32_t block = add_block(at((5500 + 1000 * i) * UM, 9 * MM),
                                         at((5600 + 1000 * i) * UM, 11 * MM), 1U << i % 2);
        board.items[block].clearance = 100 * UM;
    }
    route_board();
    CHECK(is_complete() && board.result.via_count == 1U, "a via far enough for its hole");
}

/* A hole of the same net: its clearance to other copper does not matter for the via. */
static void test_own_hole(void)
{
    const CpBoardPoint place = {10 * MM, 10 * MM};
    const CpBoardPoint hole = {10 * MM, 10600 * UM};
    board_start(20 * MM, 20 * MM, 2U);
    (void)pad_on(0U, at(5 * MM, 10 * MM), 1U);
    (void)pad_on(1U, at(15 * MM, 10 * MM), 2U);
    const uint32_t drill = add_item(CP_ROUTE_HOLE, OWN, 3U, shape_of(&hole, 1U, 150 * UM, false));
    board.items[drill].clearance = MM;
    add_via_place(place, 5 * UM, 3U);
    route_board();
    CHECK(is_complete() && board.result.via_count == 1U, "a via beside a hole of its net");
}

/* The first via can only be in one place, which is on the grid. The second one must go away
 * from it, behind the pad. */
static void test_fixed_via(void)
{
    const CpBoardPoint first = {5 * MM, 10 * MM};
    board_start(20 * MM, 20 * MM, 2U);
    board.rule.hole_to_hole = 8 * MM;
    (void)pad_on(0U, at(3 * MM, 10 * MM), 1U);
    (void)pad_on(1U, at(12 * MM, 10 * MM), 1U);
    add_area(at(0, 0), at(first.x - 305 * UM, 20 * MM), 3U, false);
    add_area(at(first.x + 305 * UM, 0), at(8 * MM, 20 * MM), 3U, false);
    add_area(at(0, 0), at(8 * MM, first.y - 305 * UM), 3U, false);
    add_area(at(0, first.y + 305 * UM), at(8 * MM, 20 * MM), 3U, false);
    (void)add_block(at(7 * MM, 0), at(7200 * UM, 20 * MM), 1U);
    route_board();
    CHECK(is_complete() && board.result.via_count == 2U, "the second via goes away");
}

/* ---- Areas ----------------------------------------------------------------------------------- */

/* Two areas of one group, one of them in the other. */
static void test_areas_in_areas(void)
{
    const CpBoardPoint big[4] = {{5 * MM, 10 * MM}, {8 * MM, 10 * MM}, {8 * MM, 10240 * UM},
                                 {5 * MM, 10240 * UM}};
    const CpBoardPoint small[4] = {{5 * MM, 10060 * UM}, {8 * MM, 10060 * UM},
                                   {8 * MM, 10180 * UM}, {5 * MM, 10180 * UM}};
    for (int32_t i = 0; i < 4; ++i) {
        const uint32_t group = i < 2 ? 0U : 1U;
        board_start(20 * MM, 20 * MM, 1U);
        (void)pad_on(1U - group, at(15 * MM, 5 * MM), 1U);
        add_end(group, 1U, shape_of(i % 2 == 0 ? big : small, 4U, 0, true));
        add_end(group, 1U, shape_of(i % 2 == 0 ? small : big, 4U, 0, true));
        route_board();
        CHECK(is_complete() && board.result.length < 10 * MM, "a thin area in another one");
    }
}

/* An area whose copper goes over its outline by the radius: an oblong pad. */
static void test_round_areas(void)
{
    static const int32_t sizes[6][2] = {{10, 200}, {0, 200}, {0, 100}, {150, 25}, {0, 99},
                                        {150, 24}};
    for (int32_t i = 0; i < 6; ++i) {
        const int32_t x = 12 * MM;
        const int32_t y = 10 * MM;
        const int32_t height = sizes[i][0] * UM;
        const CpBoardPoint corners[4] = {{x, y}, {x + MM, y}, {x + MM, y + height},
                                         {x, y + height}};
        board_start(20 * MM, 20 * MM, 1U);
        add_end(0U, 1U, shape_of(corners, 4U, sizes[i][1] * UM, true));
        (void)pad_on(1U, at(3 * MM, i == 3 || i == 5 ? 3 * MM + 75 * UM : 3 * MM), 1U);
        route_board();
        /* The copper must be as high as the smallest track. */
        CHECK(result_is_correct() && (height + 2 * sizes[i][1] * UM >= 200 * UM)
                  == (board.outcome == CP_ROUTE_COMPLETE), "an area with round corners");
        CHECK(board.outcome == CP_ROUTE_COMPLETE
                  || (board.result.reason == CP_ROUTE_END_CLOSED
                      && board.result.blocker_count == 0U),
              "no object makes an area narrow");
        const CpRouteTrack *first = &board.tracks[0];
        const CpRouteTrack *last = &board.tracks[board.result.track_count - 1U];
        const CpBoardPoint end = first->from.x > last->to.x ? first->from : last->to;
        CHECK(board.outcome != CP_ROUTE_COMPLETE || sizes[i][1] <= 100 || end.x < x,
              "the track ends in the round part");
    }
}

/* Two groups with areas that overlap: they are connected without new copper. */
static void test_areas_overlap(void)
{
    const CpBoardPoint low[4] = {{2 * MM, 2 * MM}, {6 * MM, 2 * MM}, {6 * MM, 6 * MM},
                                 {2 * MM, 6 * MM}};
    const CpBoardPoint high[4] = {{5 * MM, 5 * MM}, {9 * MM, 5 * MM}, {9 * MM, 9 * MM},
                                  {5 * MM, 9 * MM}};
    board_start(12 * MM, 12 * MM, 1U);
    add_end(0U, 1U, shape_of(low, 4U, 0, true));
    add_end(1U, 1U, shape_of(high, 4U, 0, true));
    route_board();
    CHECK(board.outcome == CP_ROUTE_COMPLETE && board.result.track_count == 0U,
          "two areas that overlap");
}

/* Other copper covers the complete area. */
static void test_covered_area(void)
{
    const CpBoardPoint area[4] = {{5 * MM, 5 * MM}, {7 * MM, 5 * MM}, {7 * MM, 7 * MM},
                                  {5 * MM, 7 * MM}};
    board_start(20 * MM, 12 * MM, 1U);
    add_end(0U, 1U, shape_of(area, 4U, 0, true));
    (void)pad_on(1U, at(15 * MM, 6 * MM), 1U);
    const uint32_t cover = add_block(at(4 * MM, 4 * MM), at(8 * MM, 8 * MM), 1U);
    route_board();
    CHECK(is_open(CP_ROUTE_END_CLOSED) && board.result.blocker_count == 1U
              && board.result.blockers[0] == cover, "the copper over an area");
}

/* The start is a large area in a ring. The opening is at its lower side, and it has space for
 * one line of the finest grid. There are more places in the area than the search can start
 * from, and with the larger one more than the proof can hold. */
static void test_large_start(int32_t size)
{
    const CpBoardPoint low = {5 * MM, 5 * MM};
    const CpBoardPoint high = {low.x + size, low.y + size};
    const CpBoardPoint corners[4] = {low, {high.x, low.y}, high, {low.x, high.y}};
    const CpBoardPoint ring[2] = {{low.x - MM, low.y - MM}, {high.x + MM, high.y + MM}};
    const int32_t middle = low.x + size / 2 + 25 * UM;
    const CpBoardPoint other[4] = {{high.x + 3 * MM, low.y}, {high.x + 3500 * UM, low.y},
                                   {high.x + 3500 * UM, high.y}, {high.x + 3 * MM, high.y}};
    board_start(size + 9 * MM, size + 9 * MM, 1U);
    add_end(0U, 1U, shape_of(corners, 4U, 0, true));
    add_end(1U, 1U, shape_of(other, 4U, 0, true));
    (void)add_block(at(ring[0].x, ring[0].y - 200 * UM), at(ring[1].x, ring[0].y), 1U);
    (void)add_block(at(ring[0].x - 200 * UM, ring[0].y - 200 * UM),
                    at(ring[0].x, ring[1].y + 200 * UM), 1U);
    (void)add_block(at(ring[1].x, ring[0].y - 200 * UM),
                    at(ring[1].x + 200 * UM, ring[1].y + 200 * UM), 1U);
    (void)add_block(at(ring[0].x, ring[1].y), at(middle - 310 * UM, ring[1].y + 200 * UM), 1U);
    (void)add_block(at(middle + 310 * UM, ring[1].y), at(ring[1].x, ring[1].y + 200 * UM), 1U);
    route_board();
    CHECK(result_is_correct() && (board.outcome == CP_ROUTE_COMPLETE
                                  || board.result.reason == CP_ROUTE_WORK_LIMIT),
          "a way out of a large area");
}

/* The start is a large area in a closed ring, and a small one below it. This one has an opening
 * for one line of the finest grid. The places in the large area can fill each list. The goal
 * has more parts than the start, so the search begins at the start. */
static void test_large_closed_start(int32_t size, int32_t distance)
{
    const CpBoardPoint low = {2 * MM, 2 * MM};
    const CpBoardPoint high = {low.x + size, low.y + size};
    const CpBoardPoint large[4] = {low, {high.x, low.y}, high, {low.x, high.y}};
    const CpBoardPoint middle = {high.x - MM, high.y + 3 * MM};
    const CpBoardPoint small[4] = {{middle.x - 200 * UM, middle.y - 200 * UM},
                                   {middle.x + 200 * UM, middle.y - 200 * UM},
                                   {middle.x + 200 * UM, middle.y + 200 * UM},
                                   {middle.x - 200 * UM, middle.y + 200 * UM}};
    const int32_t line = middle.y + 25 * UM;
    board_start(size + distance + 6 * MM, size + distance + 9 * MM, 1U);
    add_end(0U, 1U, shape_of(large, 4U, 0, true));
    add_end(0U, 1U, shape_of(small, 4U, 0, true));
    for (int32_t i = 0; i < 3; ++i) {
        (void)add_track(OWN, 1U, at(high.x + distance, high.y - i * MM),
                        at(high.x + distance, high.y - (i + 1) * MM), 0U);
    }
    (void)add_block(at(low.x - MM, low.y - MM), at(high.x + MM, low.y - 500 * UM), 1U);
    (void)add_block(at(low.x - MM, low.y - MM), at(low.x - 500 * UM, high.y + MM), 1U);
    (void)add_block(at(high.x + 500 * UM, low.y - MM), at(high.x + MM, high.y + MM), 1U);
    (void)add_block(at(low.x - MM, high.y + 500 * UM), at(high.x + MM, high.y + MM), 1U);
    (void)add_block(at(middle.x - 1200 * UM, middle.y - 1200 * UM),
                    at(middle.x - MM, middle.y + 1200 * UM), 1U);
    (void)add_block(at(middle.x - MM, middle.y - 1200 * UM), at(middle.x + MM, middle.y - MM), 1U);
    (void)add_block(at(middle.x - MM, middle.y + MM), at(middle.x + MM, middle.y + 1200 * UM), 1U);
    (void)add_block(at(middle.x + MM, middle.y - 1200 * UM),
                    at(middle.x + 1200 * UM, line - 310 * UM), 1U);
    (void)add_block(at(middle.x + MM, line + 310 * UM),
                    at(middle.x + 1200 * UM, middle.y + 1200 * UM), 1U);
    route_board();
    CHECK(result_is_correct() && (board.outcome == CP_ROUTE_COMPLETE
                                  || board.result.reason == CP_ROUTE_WORK_LIMIT),
          "the small area has a way");
}

/* ---- The end of a path on a track ----------------------------------------------------------- */

/* A short part from the edge of a track to its middle line is not possible beside other
 * copper. */
static void test_foot(void)
{
    for (int32_t i = 1; i <= 60; i += 7) {
        board_start(20 * MM, 20 * MM, 1U);
        (void)add_track(OWN, 0U, at(8 * MM, 5 * MM), at(12 * MM, 5 * MM), 0U);
        (void)pad_on(1U, at(10 * MM, 2 * MM), 1U);
        (void)add_block(at(0, (5300 - i) * UM), at(20 * MM, 6 * MM), 1U);
        route_board();
        CHECK(is_complete(), "to the edge of a track beside other copper");
    }
}

void test_ends_of_net(void)
{
    test_number_of_ends();
    test_closed_pads_apart();
    test_second_pad_open();
    test_second_pad_between_lines();
    test_second_pad_far();
    test_way_behind_place();
    test_only_vias();
    test_via_into_plane();
    test_ends_at_one_place();
    test_track_on_other_layer();
    test_hole_clearance();
    test_own_hole();
    test_fixed_via();
    test_areas_in_areas();
    test_round_areas();
    test_areas_overlap();
    test_covered_area();
    test_large_start(8 * MM);
    test_large_start(26 * MM);
    test_large_closed_start(7 * MM, 3 * MM);
    test_large_closed_start(26 * MM, 90 * MM);
    test_foot();
}
