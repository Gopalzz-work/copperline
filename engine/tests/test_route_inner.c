/* The parts that decide if a result is a success, or a proof that there is no way. The complete
 * router never gives them a wrong path, so this test does. */
#include "route_testing.h"
#include "route_inner.h"

enum {
    ENDS = 3
};

static CpRouteRun run;
static CpRouteResult result;
static CpRouteEnd ends[ENDS + 1];
static CpBoardBox boxes[ENDS + 1];
static CpBoardPoint new_points[2];
static CpRouteVertex path[4];
static double between[CP_ROUTE_MAX_GROUPS * CP_ROUTE_MAX_GROUPS];
/* Memory for the squares and for a small grid. */
static uint64_t space_for_grid[CP_ROUTE_MIN_MEMORY / sizeof(uint64_t)];
static CpBoardBox item_boxes[TEST_ITEMS + CP_ROUTE_MAX_NEW_HOLES];
static CpRouteItem holes[CP_ROUTE_MAX_NEW_HOLES];
static CpBoardPoint hole_points[CP_ROUTE_MAX_NEW_HOLES];
static CpRouteVertex long_path[CP_ROUTE_MAX_VERTICES];
static CpRouteVertex draft[CP_ROUTE_MAX_VERTICES];

/* Three pads on the first layer: two of group 0, and one of group 1 at (9 mm, 5 mm). The path
 * goes from the second one to the third one. */
static void start(void)
{
    const CpRouteVertex first = {{5 * MM, 5 * MM}, 0U, 200 * UM};
    const CpRouteVertex last = {{9 * MM, 5 * MM}, 0U, 200 * UM};
    board_start(20 * MM, 20 * MM, 2U);
    (void)add_pad(OWN, 0U, at(2 * MM, 5 * MM), at(MM, MM), 1U);
    (void)add_pad(OWN, 0U, at(5 * MM, 5 * MM), at(MM, MM), 1U);
    (void)add_pad(OWN, 1U, at(9 * MM, 5 * MM), at(MM, MM), 1U);
    result = (CpRouteResult){.tracks = board.tracks, .track_capacity = 1U, .vias = board.vias,
                             .via_capacity = 1U, .detail = "", .work_limit = UINT64_MAX};
    run = (CpRouteRun){0};
    run.scene = &board.scene;
    run.rule = &board.rule;
    run.result = &result;
    run.ends = ends;
    run.end_boxes = boxes;
    run.end_points = new_points;
    run.between = between;
    run.path = path;
    run.end_count = ENDS;
    run.end_capacity = ENDS + 1U;
    for (uint32_t i = 0U; i < ENDS; ++i) {
        ends[i] = board.ends[i];
        CHECK(cp_geom_box(&ends[i].shape, &boxes[i]) == CP_GEOM_OK, "the box of a pad");
    }
    cp_route_groups(&run);
    path[0] = first;
    path[1] = last;
    run.path_count = 2U;
    run.start_group = 0U;
    run.reached = 2U;
}

/* A path is a connection only when both of its ends are on copper of two groups. */
static void test_joined(void)
{
    start();
    CHECK(cp_route_is_joined(&run), "a path between two groups");
    path[0].at.x -= 500 * UM + 1;
    path[1].at.x += 500 * UM + 1;
    CHECK(cp_route_is_joined(&run), "1 nm beside the copper is an error of the rounding");
    path[0].at.x -= 1;
    CHECK(!cp_route_is_joined(&run), "the start is beside the copper");
    start();
    path[1].at.x += 500 * UM + 2;
    CHECK(!cp_route_is_joined(&run), "the end is beside the copper");
    /* The path stays on one layer, so that it has no gap. Only one of its pads is on this layer. */
    start();
    path[0].layer = 1U;
    path[1].layer = 1U;
    ends[2].layers = 2U;
    CHECK(!cp_route_is_joined(&run), "the start is on another layer");
    ends[1].layers = 2U;
    CHECK(cp_route_is_joined(&run), "the path and both pads are on the second layer");
    ends[2].layers = 1U;
    CHECK(!cp_route_is_joined(&run), "the end is on another layer");
    start();
    path[1].at = at(2 * MM, 5 * MM);
    run.reached = 0U;
    CHECK(!cp_route_is_joined(&run), "both ends are in one group");
    start();
    /* The start is on copper of its group, so only the group of the goal is wrong. */
    ends[1].group = 1U;
    run.start_group = 1U;
    CHECK(!cp_route_is_joined(&run), "the path ends at the group of its start");
    start();
    ends[1].group = 2U;
    CHECK(!cp_route_is_joined(&run), "the path starts on copper of a third group");
    start();
    run.path_count = 0U;
    CHECK(!cp_route_is_joined(&run), "no path");
    start();
    run.reached = CP_BOARD_NONE;
    CHECK(!cp_route_is_joined(&run), "no goal");
    /* The place after the last end has a good end from an earlier connection. */
    start();
    ends[ENDS] = ends[2];
    run.reached = ENDS;
    CHECK(!cp_route_is_joined(&run), "a goal after the last end");
    /* The two groups are one set already, but their ends keep the numbers of their groups. */
    start();
    cp_route_join(&run, 0U, 1U);
    CHECK(!cp_route_is_joined(&run), "a path in one set of groups");
    start();
    ends[1].group = 2U;
    cp_route_groups(&run);
    cp_route_join(&run, 0U, 2U);
    CHECK(cp_route_is_joined(&run), "a path from the second group of a set");
    start();
    ends[2].shape.count = 0U;
    CHECK(!cp_route_is_joined(&run), "a distance that cannot be measured");
}

/* Each piece of a path touches the piece before it. A via changes the layer at one place. */
static void test_continuous(void)
{
    const CpRouteVertex pieces[4] = {
        {{5 * MM, 5 * MM}, 0U, 200 * UM}, {{7 * MM, 5 * MM}, 0U, 200 * UM},
        {{7 * MM, 5 * MM}, 1U, 200 * UM}, {{9 * MM, 5 * MM}, 1U, 200 * UM}};
    for (int32_t i = 0; i < 5; ++i) {
        start();
        ends[2].layers = 3U;
        memcpy(path, pieces, sizeof pieces);
        run.path_count = 4U;
        path[1].at.x += i == 1 ? 1 : 0;
        path[2].at.y -= i == 2 ? 1 : 0;
        path[1].at.y += i == 3 ? MM : 0;
        /* The first piece is a via that is not at one place. */
        path[1].layer = i == 4 ? 1U : 0U;
        CHECK(cp_route_is_joined(&run) == (i == 0), "a via that is not at the end of its track");
    }
}

/* The pair of two sets has the numbers of the sets, their distance and their nearest ends. */
static void test_pair_of(void)
{
    start();
    ends[1].group = 2U;
    cp_route_groups(&run);
    cp_route_join(&run, 0U, 2U);
    for (uint32_t i = 0U; i < 2U; ++i) {
        CpRoutePair pair = {0};
        cp_route_pair_of(&run, i == 0U ? 2U : 1U, i == 0U ? 1U : 2U, &pair);
        CHECK(pair.from == i && pair.to == 1U - i && pair.from_end == 1U + i
                  && pair.to_end == 2U - i && pair.from_at.x == (i == 0U ? 5 : 9) * MM
                  && fabs(pair.distance - 3.0 * MM) < 1.0, "the pair of two sets");
    }
}

/* Two sets that become one are not closed any more, also when both were closed before. */
static void test_join_of_closed(void)
{
    start();
    run.dead = 3U;
    run.why[0] = CP_ROUTE_NO_WAY;
    CHECK(cp_route_reason(&run, 0U) == CP_ROUTE_NO_WAY, "a closed group");
    cp_route_join(&run, 0U, 1U);
    CHECK(run.dead == 0U && run.open == 1U && cp_route_reason(&run, 0U) == CP_ROUTE_WORK_LIMIT,
          "the proof for one group is no proof for both");
}

/* A path gets into the result only after its measurement. */
static void test_put(void)
{
    CpRouteCheck check = {0};
    start();
    CHECK(cp_route_put(&run, &check) == CP_ROUTE_FAULT_NONE && result.track_count == 1U
              && check.fault == CP_ROUTE_FAULT_NONE, "one track");
    CHECK(cp_route_put(&run, &check) == CP_ROUTE_FAULT_NOT_CHECKED && result.track_count == 1U
              && strcmp(result.detail, "tracks") == 0, "no space for a second track");
    start();
    run.path_count = 1U;
    CHECK(cp_route_put(&run, &check) == CP_ROUTE_FAULT_NONE && result.track_count == 0U,
          "two ends at one place need no copper");
    run.path_count = 0U;
    CHECK(cp_route_put(&run, &check) == CP_ROUTE_FAULT_NOT_CHECKED && result.track_count == 0U,
          "no path");
    start();
    path[1].at.y += 1;
    CHECK(cp_route_put(&run, &check) == CP_ROUTE_FAULT_ANGLE && result.track_count == 0U,
          "a wrong angle");
}

/* Is the reason only valid while the group is closed? */
static bool is_only_for_closed(CpRouteReason why)
{
    start();
    run.why[1] = why;
    const bool open = cp_route_reason(&run, 1U) == CP_ROUTE_WORK_LIMIT;
    /* Another group is closed. */
    run.dead = 1U;
    const bool other = cp_route_reason(&run, 1U) == CP_ROUTE_WORK_LIMIT;
    run.dead = 2U;
    const bool closed = cp_route_reason(&run, 1U) == why;
    run.left_out = true;
    return open && other && closed && cp_route_reason(&run, 1U) == CP_ROUTE_WORK_LIMIT;
}

static bool is_kept(CpRouteReason why)
{
    start();
    run.why[1] = why;
    return cp_route_reason(&run, 1U) == why;
}

static void test_reason(void)
{
    start();
    CHECK(cp_route_reason(&run, 1U) == CP_ROUTE_WORK_LIMIT, "no search was made");
    CHECK(is_only_for_closed(CP_ROUTE_NO_WAY), "no way");
    CHECK(is_only_for_closed(CP_ROUTE_END_CLOSED), "a closed end");
    CHECK(is_kept(CP_ROUTE_REGION) && is_kept(CP_ROUTE_CHECK_FAILED)
              && is_kept(CP_ROUTE_WORK_LIMIT), "a reason that shows nothing");
}

/* New copper that has no place in the list of the ends: no reason is a proof after it. */
static void test_full_list(void)
{
    const CpBoardPoint places[2] = {{12 * MM, 5 * MM}, {14 * MM, 5 * MM}};
    const CpRouteEnd track = {{places, 2U, 100 * UM, false}, 1U, 1U};
    start();
    run.why[0] = CP_ROUTE_NO_WAY;
    run.dead = 1U;
    cp_route_add_end(&run, &track);
    CHECK(run.end_count == ENDS + 1U && !run.left_out
              && cp_route_reason(&run, 0U) == CP_ROUTE_NO_WAY, "the last place");
    cp_route_add_end(&run, &track);
    CHECK(run.end_count == ENDS + 1U && run.left_out
              && cp_route_reason(&run, 0U) == CP_ROUTE_WORK_LIMIT, "no place");
}

/* ---- Distances and the grid ------------------------------------------------------------------ */

/* The distances of the search against those of the test. The points are on a lattice, so many
 * lines go through corners and along sides. */
static void test_distances(void)
{
    enum { SHAPES = 400, PLACES = 60, MOST = 8, SCALE = 1000 };
    static const int32_t star[MOST][2] = {{7, 0}, {6, 6}, {0, 7}, {-5, 5},
                                          {-7, 0}, {-6, -6}, {0, -7}, {5, -5}};
    uint32_t inside = 0U;
    random_start(66U);
    for (int32_t i = 0; i < SHAPES; ++i) {
        CpBoardPoint corners[MOST];
        CpGeomShape shape = {corners, 1U + (uint32_t)random_below(MOST), 0, false};
        shape.filled = shape.count >= 3U;
        for (uint32_t k = 0U; k < shape.count; ++k) {
            const int32_t part = 1 + random_below(3);
            const int32_t *ray = star[k * MOST / shape.count];
            corners[k] = at(ray[0] * part * SCALE, ray[1] * part * SCALE);
        }
        for (int32_t k = 0; k < PLACES; ++k) {
            const int32_t x = (random_below(41) - 20) * SCALE;
            const CpBoardPoint from = at(x, (random_below(41) - 20) * SCALE);
            const int32_t far = (random_below(41) - 20) * SCALE;
            const CpBoardPoint to = at(far, (random_below(41) - 20) * SCALE);
            const double gap = test_space(from, from, &shape);
            const double line = test_space(from, to, &shape);
            const double reach = (double)(1 + random_below(9 * SCALE));
            inside += shape.filled && cp_route_inside(from, &shape) ? 1U : 0U;
            CHECK(fabs(cp_route_point_gap(from, &shape) - gap) < 0.001, "a point and a shape");
            CHECK(fabs(line - reach) < 0.1
                      || cp_route_is_beside((CpGeomSide){from, to}, &shape, reach)
                             == (line < reach), "a line and a shape");
            CHECK(fabs(gap - reach) < 0.1
                      || cp_route_is_beside((CpGeomSide){from, from}, &shape, reach)
                             == (gap < reach), "a place and a shape");
        }
    }
    CHECK(inside > 1000U, "many points are in a shape");
}

/* Is a line clear of the large outline? The answer must be that of the test, and it must not depend
 * on the strips. */
static void check_lines(const CpGeomShape *shape, double reach)
{
    enum { LINES = 3000 };
    uint32_t inside = 0U;
    uint32_t clear = 0U;
    uint32_t wrong = 0U;
    for (uint32_t i = 0U; i < LINES; ++i) {
        const CpBoardPoint from = at((3000 + random_below(34000)) * UM, (3000 + random_below(34000)) * UM);
        const CpBoardPoint to = i % 3U == 0U ? from
            : at(from.x + (random_below(4000) - 2000) * UM, from.y + (random_below(4000) - 2000) * UM);
        const CpRouteProbe probe = {{from, to}, 0U, CP_ROUTE_USE_NARROW};
        const double space = test_space(from, to, shape);
        const bool is_clear = cp_route_is_clear(&run, &probe);
        wrong += fabs(space - reach) > 0.1 && is_clear != (space > reach) ? 1U : 0U;
        inside += cp_route_inside(from, shape) ? 1U : 0U;
        clear += is_clear ? 1U : 0U;
    }
    CHECK(wrong == 0U, "a line beside a large outline");
    CHECK(inside > 300U && clear > 300U, "lines in the outline and beside it");
}

/* The outline of a zone has many sides. The router measures only those near a line. */
static void test_large_outlines(void)
{
    enum { LARGE = 900, SMALL = 40 };
    static CpBoardPoint corners[2][LARGE];
    static CpRouteItem items[4];
    static const CpBoardPoint far[2] = {{MM, MM}, {39 * MM, MM}};
    const CpRouteScene scene = {.items = items, .item_count = 4U, .layer_count = 2U,
                                .region = {{0, 0}, {40 * MM, 40 * MM}}};
    const CpRouteRule rule = {.net = 1U, .width = 200 * UM, .min_width = 200 * UM,
                              .clearance = 300 * UM, .layers = 3U};
    random_start(4U);
    for (uint32_t i = 0U; i < 2U; ++i) {
        const uint32_t count = i == 0U ? LARGE : SMALL;
        for (uint32_t k = 0U; k < count; ++k) {
            const double turn = 6.283185307179586 * (double)k / (double)count;
            /* Each eighth part is deep, so the outline goes up and down many times. */
            const double radius = (double)((k * 8U / count % 2U == 0U ? 15000 : 7000)
                                           + random_below(1500)) * UM;
            corners[i][k] = at(20 * MM + (int32_t)(radius * cos(turn)),
                               20 * MM + (int32_t)(radius * sin(turn)));
        }
        items[1U - i] = (CpRouteItem){.kind = CP_ROUTE_COPPER, .layers = i == 0U ? 1U : 2U, .net = 2U,
                                      .shape = {corners[i], count, 0, true}};
    }
    items[2] = (CpRouteItem){.kind = CP_ROUTE_COPPER, .layers = 2U, .net = 2U,
                             .shape = {far, 2U, 100 * UM, false}};
    items[3] = (CpRouteItem){.kind = CP_ROUTE_COPPER, .layers = 2U, .net = 2U,
                             .shape = {corners[0], LARGE, 100 * UM, false}};
    for (uint32_t i = 0U; i < 2U; ++i) {
        run = (CpRouteRun){0};
        result = (CpRouteResult){.detail = "", .work_limit = UINT64_MAX};
        run.scene = &scene;
        run.rule = &rule;
        run.result = &result;
        run.arena.bytes = (unsigned char *)space_for_grid;
        run.arena.size = sizeof space_for_grid;
        CHECK(cp_route_start(&run) && run.strip_count == 1U && cp_route_strips_of(&run, 1U) != NULL
                  && cp_route_strips_of(&run, 0U) == NULL && cp_route_strips_of(&run, 2U) == NULL
                  && cp_route_strips_of(&run, 3U) == NULL,
              "the strips of the large outline");
        run.strip_count = i == 0U ? 1U : 0U;
        CHECK(cp_route_bins(&run, scene.region), "memory for the squares");
        check_lines(&items[1].shape, 400.0 * UM);
        CHECK((result.work < 40000000U) == (i == 0U), "less work with strips");
    }
}

/* A comb has long teeth, so each side is in many strips. The lists stay small. Without memory for
 * the lists, the outline is measured with all sides. */
static void test_strips_of_comb(void)
{
    enum { CORNERS = 60000, FEW = 1200 };
    static CpBoardPoint corners[CORNERS];
    static CpRouteItem item;
    const CpRouteScene scene = {.items = &item, .item_count = 1U, .layer_count = 1U,
                                .region = {{0, 0}, {40 * MM, 40 * MM}}};
    const CpRouteRule rule = {.net = 1U, .width = 200 * UM, .min_width = 200 * UM, .layers = 1U};
    for (uint32_t i = 0U; i < 2U; ++i) {
        const uint32_t count = i == 0U ? FEW : CORNERS;
        for (uint32_t k = 0U; k < count; ++k) {
            corners[k] = at((int32_t)(k * 600U), k % 4U == 1U || k % 4U == 2U ? 20 * MM : (int32_t)k);
        }
        corners[count - 1U] = at((int32_t)(count * 600U), 0);
        item = (CpRouteItem){.kind = CP_ROUTE_COPPER, .layers = 1U, .net = 2U,
                             .shape = {corners, count, 0, true}};
        run = (CpRouteRun){0};
        result = (CpRouteResult){.detail = "", .work_limit = UINT64_MAX};
        run.scene = &scene;
        run.rule = &rule;
        run.result = &result;
        run.arena.bytes = (unsigned char *)space_for_grid;
        run.arena.size = i == 0U ? sizeof space_for_grid : (size_t)CP_ROUTE_MIN_MEMORY / 2U;
        CHECK(cp_route_start(&run) && !run.arena.full && run.strip_count == 1U - i
                  && run.arena.used == run.mark, "a comb");
        const CpRouteStrips *strips = cp_route_strips_of(&run, 0U);
        CHECK((strips != NULL) == (i == 0U)
                  && (strips == NULL || strips->first[strips->count] <= 6U * FEW),
              "the lists of a comb");
    }
}

/* A closed group gets a new try when new copper is near a place that it can reach. The distance
 * is the longest link and one more step. */
static void test_look_again(void)
{
    enum { NEAR = 66 * CP_ROUTE_FINEST_NM, HALF = 100 * UM };
    static const CpBoardBox reached = {{8 * MM, 38 * MM}, {10 * MM, 40 * MM}};
    static const int32_t sides[4][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
    for (uint32_t i = 0U; i < 8U; ++i) {
        const int32_t *side = sides[i % 4U];
        const int32_t far = MM + NEAR + HALF + (i < 4U ? 0 : 1);
        const CpBoardPoint place = {9 * MM + side[0] * far, 39 * MM + side[1] * far};
        const CpRouteEnd via = {{&place, 1U, HALF, false}, 3U, 1U};
        start();
        run.dead = 1U;
        run.dead_box[0] = reached;
        cp_route_add_end(&run, &via);
        CHECK((run.dead == 0U) == (i < 4U), "a new try for a closed group");
    }
}

enum {
    /* The random boards of test_grid without large outlines. */
    SMALL_BOARDS = 12
};

/* New vias: the first one stays, and the others belong to a path that was refused. They are on a
 * point of the grid, beside it, and on each side of the grid. */
static void add_holes(void)
{
    const CpRouteGrid *grid = &run.grid;
    const int32_t step = grid->step;
    const CpBoardPoint first = grid->origin;
    const CpBoardPoint last = cp_route_at(grid, grid->points - 1U);
    const CpBoardPoint places[] = {
        {first.x + 40 * step, first.y + 60 * step}, {first.x + 60 * step, first.y + 30 * step},
        {first.x + 90 * step + 7, first.y + 50 * step}, {first.x - step, first.y + 20 * step},
        {first.x + 100 * step, first.y - 3 * step}, {last.x + step, last.y - 9 * step},
        {last.x - 30 * step, last.y + step}, {last.x, last.y}, first};
    for (size_t i = 0U; i < sizeof places / sizeof places[0]; ++i) {
        CHECK(cp_route_add_hole(&run, places[i]), "a new hole");
    }
}

/* Outlines with many short sides, as the copper of a zone has them. Each one is only partly in the
 * window. */
static void add_outlines(uint32_t number)
{
    enum { CORNERS = 90 };
    static const int32_t middles[4][2] = {{2, 3}, {9, 3}, {2, 8}, {9, 8}};
    CpBoardPoint corners[CORNERS];
    for (uint32_t i = 0U; i < CORNERS; ++i) {
        const double turn = 6.283185307179586 * (double)i / (double)CORNERS;
        const double radius = (double)(900 + 300 * (int32_t)(i % 9U) + random_below(40)) * UM;
        corners[i] = at(middles[number][0] * MM + (int32_t)(radius * cos(turn)),
                        middles[number][1] * MM + (int32_t)(radius * sin(turn)));
    }
    (void)add_item(CP_ROUTE_COPPER, OTHER, 1U << number % 2U, shape_of(corners, CORNERS, 0, true));
}

/* A grid over a part of a random board. The board goes on at each side. */
static bool start_grid(uint64_t seed)
{
    const CpBoardBox window = {{2 * MM, 3 * MM}, {9 * MM, 8 * MM}};
    random_board(seed);
    for (uint32_t i = 0U; i < 4U && seed > SMALL_BOARDS; ++i) {
        add_outlines(i);
    }
    if (seed > SMALL_BOARDS) {
        /* The sides of this outline go through the window, and all corners are outside. In each
         * second board, the outline goes the other way around. */
        const int32_t low = (int32_t)(seed % 7U) * 100 * UM;
        const CpBoardPoint corners[7] = {at(200 * UM, 5 * MM + low), at(6500 * UM, MM),
                                         at(11 * MM, 6 * MM + low),
                                         at(11 * MM, 7 * MM + low), at(6500 * UM, 11 * MM),
                                         at(5800 * UM, 9 * MM), at(5200 * UM, 11 * MM)};
        CpBoardPoint turned[7];
        for (uint32_t i = 0U; i < 7U; ++i) {
            turned[i] = corners[seed % 2U == 0U ? i : 6U - i];
        }
        (void)add_item(CP_ROUTE_COPPER, OTHER, 1U << seed % 3U % 2U,
                       shape_of(turned, 7U, 0, true));
    }
    run = (CpRouteRun){0};
    result = (CpRouteResult){.detail = "", .work_limit = UINT64_MAX};
    run.scene = &board.scene;
    run.rule = &board.rule;
    run.result = &result;
    run.boxes = item_boxes;
    run.first_anchor = CP_ROUTE_MAX_NEW_HOLES;
    run.arena.bytes = (unsigned char *)space_for_grid;
    run.arena.size = sizeof space_for_grid;
    for (uint32_t i = 0U; i < board.scene.item_count; ++i) {
        (void)cp_geom_box(&board.items[i].shape, &item_boxes[i]);
    }
    run.grid.origin = at(window.min.x + 4 * (int32_t)seed + 7, window.min.y + 3);
    run.grid.step = 50 * UM;
    run.grid.columns = (window.max.x - run.grid.origin.x) / run.grid.step + 1;
    run.grid.rows = (window.max.y - run.grid.origin.y) / run.grid.step + 1;
    run.grid.points = (uint32_t)run.grid.columns * (uint32_t)run.grid.rows;
    run.grid.slot_count = board.scene.layer_count;
    run.grid.layer_of[1] = 1U;
    run.grid.track_slots = 3U;
    run.holes = holes;
    run.hole_points = hole_points;
    run.first_anchor = 1U;
    if (board.rule.via_size > 0) {
        add_holes();
    }
    return cp_route_bins(&run, window) && cp_route_grid_fill(&run);
}

/* The squares know nothing outside of their region, so no place there is clear. */
static void test_outside(void)
{
    const CpBoardBox region = {{2 * MM, 3 * MM}, {9 * MM, 8 * MM}};
    const CpBoardPoint places[4] = {{2 * MM, 3 * MM}, {9 * MM, 3 * MM}, {2 * MM, 8 * MM},
                                    {9 * MM, 8 * MM}};
    CHECK(start_grid(1U), "memory for a grid");
    board.scene.item_count = 0U;
    run.hole_count = 0U;
    run.arena.used = 0U;
    CHECK(cp_route_bins(&run, region), "memory for the squares");
    for (uint32_t i = 0U; i < 4U; ++i) {
        const CpBoardPoint place = places[i];
        const CpBoardPoint beside = {place.x + (i % 2U == 0U ? -1 : 1), place.y};
        const CpBoardPoint above = {place.x, place.y + (i < 2U ? -1 : 1)};
        const CpRouteProbe in = {{place, place}, 0U, CP_ROUTE_USE_NARROW};
        const CpRouteProbe first = {{place, beside}, 0U, CP_ROUTE_USE_NARROW};
        const CpRouteProbe second = {{above, place}, 0U, CP_ROUTE_USE_NARROW};
        CHECK(cp_route_is_clear(&run, &in) && !cp_route_is_clear(&run, &first)
                  && !cp_route_is_clear(&run, &second), "a line to a place outside");
    }
}

/* Is the mark of this place, or of the line to the next place, that of the measurement? */
static bool mark_is_correct(uint32_t slot, uint32_t point, uint32_t direction, CpRouteUse use)
{
    const uint8_t *plane = &(use == CP_ROUTE_USE_WIDE ? run.grid.wide : run.grid.narrow)
        [slot * run.grid.points];
    CpRouteProbe probe = {{cp_route_at(&run.grid, point), cp_route_at(&run.grid, point)}, slot, use};
    uint32_t next = 0U;
    if (use == CP_ROUTE_USE_VIA) {
        return cp_route_is_clear(&run, &probe) == (run.grid.via[point] == 0U);
    }
    if (direction >= (uint32_t)CP_ROUTE_DIRECTIONS) {
        return cp_route_is_clear(&run, &probe)
            == ((plane[point] & (uint32_t)CP_ROUTE_POINT_CLOSED) == 0U);
    }
    if (!cp_route_next(&run, point, direction, &next)) {
        return true;
    }
    probe.line.to = cp_route_at(&run.grid, next);
    return cp_route_is_clear(&run, &probe)
        == !cp_route_line_closed(plane, point, direction, next);
}

/* The marks of the grid come from rows of closed points, and the measurement from single
 * distances. Both must close the same places: a mark too much gives a wrong "no way". */
static void test_grid(void)
{
    enum { BOARDS = SMALL_BOARDS + 28 };
    uint32_t wrong = 0U;
    uint32_t open = 0U;
    for (uint64_t seed = 1U; seed <= BOARDS; ++seed) {
        CHECK(start_grid(seed), "memory for a grid");
        for (uint32_t i = 0U; i < run.grid.points * run.grid.slot_count; ++i) {
            const uint32_t slot = i / run.grid.points;
            const uint32_t point = i % run.grid.points;
            const uint32_t direction = (i + (uint32_t)seed) % ((uint32_t)CP_ROUTE_DIRECTIONS + 1U);
            wrong += mark_is_correct(slot, point, direction, CP_ROUTE_USE_NARROW) ? 0U : 1U;
            wrong += mark_is_correct(slot, point, direction, CP_ROUTE_USE_WIDE) ? 0U : 1U;
            wrong += board.rule.via_size == 0
                || mark_is_correct(slot, point, direction, CP_ROUTE_USE_VIA) ? 0U : 1U;
            open += run.grid.narrow[i] == 0U ? 1U : 0U;
        }
    }
    CHECK(wrong == 0U, "each mark of the grid is the measured one");
    CHECK(open > 10000U, "the boards have open places");
}

/* ---- The links between the ends and the grid --------------------------------------------------- */

/* A link must end on the grid, and its two lines must be clear and at multiples of 45 degrees. */
static bool link_is_correct(const CpRouteLink *link)
{
    const CpRouteUse use = link->narrow ? CP_ROUTE_USE_NARROW : CP_ROUTE_USE_WIDE;
    const uint32_t layer = run.grid.layer_of[link->slot];
    if (link->point >= run.grid.points || link->slot >= run.grid.slot_count || link->closed) {
        return false;
    }
    const CpBoardPoint last = cp_route_at(&run.grid, link->point);
    const CpRouteProbe first = {{link->at, link->corner}, layer, use};
    const CpRouteProbe second = {{link->corner, last}, layer, use};
    const CpRouteProbe via = {{link->at, link->at}, layer, CP_ROUTE_USE_VIA};
    const bool one = link->at.x == link->corner.x && link->at.y == link->corner.y;
    const bool none = last.x == link->corner.x && last.y == link->corner.y;
    return (one || cp_route_direction(link->at, link->corner) == link->out)
        && (none || cp_route_direction(link->corner, last) == link->in)
        && cp_route_turn(link->out, link->in) <= 1U && cp_route_is_clear(&run, &first)
        && cp_route_is_clear(&run, &second)
        && (layer == link->layer || cp_route_is_clear(&run, &via));
}

/* Pads near each side of the grid, and beside its last lines. */
static void test_links(void)
{
    static CpRouteLink links[CP_ROUTE_MAX_LINKS];
    static CpRouteEnd pads[16];
    static CpBoardBox pad_boxes[16];
    static CpBoardPoint middles[16];
    uint32_t count = 0U;
    uint32_t wrong = 0U;
    uint32_t sides = 0U;
    for (uint64_t seed = 1U; seed <= 12U; ++seed) {
        CHECK(start_grid(seed), "memory for a grid");
        const CpBoardPoint first = run.grid.origin;
        const CpBoardPoint last = cp_route_at(&run.grid, run.grid.points - 1U);
        for (int32_t i = 0; i < 16; ++i) {
            const int32_t along = (i / 4 + 1) * MM + i * 7;
            const int32_t shift = (i / 4) * 13 * UM + i % 4;
            middles[i] = i % 4 == 0 ? at(first.x + shift, first.y + along)
                : (i % 4 == 1 ? at(last.x - shift, first.y + along)
                              : (i % 4 == 2 ? at(first.x + along, first.y + shift)
                                            : at(first.x + along, last.y - shift)));
            pads[i] = (CpRouteEnd){{&middles[i], 1U, 100 * UM, false}, 1U, 0U};
            CHECK(cp_geom_box(&pads[i].shape, &pad_boxes[i]) == CP_GEOM_OK, "the box of a pad");
        }
        run.ends = pads;
        run.end_boxes = pad_boxes;
        run.end_count = 16U;
        run.search.links = links;
        run.search.bend_cost = 1U;
        run.search.via_cost = 1U;
        cp_route_links(&run, 1U);
        for (uint32_t i = 0U; i < run.search.link_count; ++i) {
            wrong += link_is_correct(&links[i]) ? 0U : 1U;
        }
        for (uint32_t i = 0U; i < run.search.link_count; ++i) {
            const uint32_t columns = (uint32_t)run.grid.columns;
            const uint32_t column = links[i].point % columns;
            const uint32_t row = links[i].point / columns;
            sides |= (column == 0U ? 1U : 0U) | (row == 0U ? 2U : 0U)
                | (column + 1U == columns ? 4U : 0U)
                | (row + 1U == (uint32_t)run.grid.rows ? 8U : 0U);
        }
        count += run.search.link_count;
        /* A search through the items also has the closed links. They end on the grid too. */
        run.through = true;
        run.search.link_count = 0U;
        cp_route_links(&run, 1U);
        for (uint32_t i = 0U; i < run.search.link_count; ++i) {
            const CpBoardPoint end = cp_route_at(&run.grid, links[i].point % run.grid.points);
            const bool same = end.x == links[i].corner.x && end.y == links[i].corner.y;
            wrong += links[i].point < run.grid.points
                && (same || cp_route_direction(links[i].corner, end) == links[i].in) ? 0U : 1U;
        }
        run.through = false;
    }
    /* The last place of the list, and no place. */
    for (uint32_t i = 0U; i < 2U; ++i) {
        run.search.link_count = CP_ROUTE_MAX_LINKS - 1U + i;
        run.search.full = false;
        cp_route_links(&run, 1U);
        CHECK(run.search.link_count == CP_ROUTE_MAX_LINKS && run.search.full, "a full list");
    }
    CHECK(wrong == 0U, "each link is clear and ends on the grid");
    CHECK(count > 1000U && sides == 15U, "the pads have links, also to each side of the grid");
}

/* The number of the first via of a path that is too near to a later via. A corner is no via. */
static void test_near_via(void)
{
    static const int32_t distances[4] = {550 * UM, 550 * UM - 1, 5 * MM, 0};
    for (uint32_t i = 0U; i < 4U; ++i) {
        const int32_t x = 5 * MM + distances[i];
        const CpRouteVertex vertices[7] = {
            {{2 * MM, 5 * MM}, 0U, 200 * UM}, {{5 * MM, 5 * MM}, 0U, 200 * UM},
            {{5 * MM, 5 * MM}, 1U, 200 * UM}, {{5 * MM + 100 * UM, 5 * MM}, 1U, 200 * UM},
            {{x, 5 * MM}, 1U, 200 * UM}, {{x, 5 * MM}, 0U, 200 * UM},
            {{x + 100 * UM, 5 * MM}, 0U, 200 * UM}};
        start();
        run.path = long_path;
        for (uint32_t k = 0U; k < 7U; ++k) {
            run.path[k] = vertices[k];
        }
        run.path_count = 7U;
        CHECK(cp_route_near_via(&run) == (i % 2U == 0U ? 0U : 2U), "two vias of a path");
    }
}

/* Only multiples of 45 degrees have a direction. */
static void test_directions(void)
{
    static const int32_t steps[8][2] = {{1, 0}, {1, 1}, {0, 1}, {-1, 1},
                                        {-1, 0}, {-1, -1}, {0, -1}, {1, -1}};
    const CpBoardPoint from = {5 * MM, 7 * MM};
    for (uint8_t i = 0U; i < 8U; ++i) {
        const int32_t *step = steps[i];
        const CpBoardPoint to = {from.x + step[0] * 9, from.y + step[1] * 9};
        const CpBoardPoint beside = {to.x + (step[0] == 0 ? 1 : 0),
                                     to.y + (step[0] == 0 ? 0 : 1)};
        CHECK(cp_route_direction(from, to) == i, "a direction");
        CHECK(cp_route_direction(from, beside) == (uint8_t)CP_ROUTE_NO_DIRECTION, "no direction");
        for (uint8_t k = 0U; k < 8U; ++k) {
            const uint32_t apart = i > k ? (uint32_t)i - k : (uint32_t)k - i;
            CHECK(cp_route_turn(i, k) == (apart > 4U ? 8U - apart : apart), "a turn");
        }
        CHECK(cp_route_turn(i, CP_ROUTE_FREE) == 0U && cp_route_turn(CP_ROUTE_FREE, i) == 0U,
              "no turn from a place without a direction");
    }
    CHECK(cp_route_direction(from, from) == (uint8_t)CP_ROUTE_NO_DIRECTION, "no line");
}

/* ---- The queue ---------------------------------------------------------------------------------- */

/* The queue gives the lowest cost first, stops at its limit, and never loses a number silently:
 * without a place, the search is not complete. */
static void test_queue(void)
{
    enum { PLACES = 300, LAST = 65535 };
    static CpRouteEntry entries[PLACES];
    static uint32_t buckets[LAST + 1];
    CpRouteSearch search = {0};
    uint32_t number = 0U;
    uint32_t before = 0U;
    search.entries = entries;
    search.entry_count = PLACES;
    search.buckets = buckets;
    search.stop = UINT32_MAX;
    cp_route_clear_queue(&search);
    random_start(5U);
    for (uint32_t i = 0U; i < PLACES; ++i) {
        const uint32_t cost = (uint32_t)random_below(LAST + 1);
        cp_route_push(&search, cost, cost);
    }
    CHECK(!search.full, "space for all numbers");
    for (uint32_t i = 0U; i < PLACES; ++i) {
        const bool found = cp_route_pop(&search, &number);
        CHECK(found && number >= before && search.current == number, "the lowest cost first");
        before = number;
    }
    CHECK(!cp_route_pop(&search, &number), "an empty queue");
    for (uint32_t i = 0U; i <= PLACES; ++i) {
        CHECK(!search.full, "space for a number");
        cp_route_push(&search, i, before);
    }
    CHECK(search.full, "one number too much");
    cp_route_clear_queue(&search);
    search.full = false;
    cp_route_push(&search, 1U, LAST);
    CHECK(!search.full, "the largest cost");
    cp_route_push(&search, 1U, LAST + 1U);
    CHECK(search.full, "a cost that is too large");
    search.stop = LAST;
    CHECK(!cp_route_pop(&search, &number), "the limit of the queue");
    search.stop = LAST + 1U;
    CHECK(cp_route_pop(&search, &number) && number == 1U, "a number before the limit");
}

/* ---- A shorter path --------------------------------------------------------------------------- */

static bool is_vertex(uint32_t index, CpBoardPoint place, uint32_t layer)
{
    const CpRouteVertex *vertex = &run.path[index];
    return vertex->at.x == place.x && vertex->at.y == place.y && vertex->layer == layer;
}

/* A detour before a via, and one corner too much after it. The part that does not change must
 * stay in its order. */
static void test_shorten(void)
{
    static const int32_t places[9][3] = {{2, 2, 0}, {3, 2, 0}, {4, 3, 0}, {5, 3, 0}, {6, 2, 0},
                                         {7, 2, 0}, {7, 2, 1}, {9, 2, 1}, {10, 3, 1}};
    board_start(20 * MM, 20 * MM, 2U);
    run = (CpRouteRun){0};
    run.scene = &board.scene;
    run.rule = &board.rule;
    run.result = &result;
    run.path = long_path;
    run.draft = draft;
    run.arena.bytes = (unsigned char *)space_for_grid;
    run.arena.size = sizeof space_for_grid;
    CHECK(cp_route_bins(&run, board.scene.region), "memory for the squares");
    for (uint32_t i = 0U; i < 9U; ++i) {
        const CpRouteVertex vertex = {at(places[i][0] * MM, places[i][1] * MM),
                                      (uint32_t)places[i][2], 200 * UM};
        run.path[i] = vertex;
    }
    const CpRouteVertex last = {at(12 * MM, 3 * MM), 1U, 200 * UM};
    run.path[9] = last;
    run.path_count = 10U;
    cp_route_shorten(&run);
    CHECK(run.path_count == 5U && is_vertex(0U, at(2 * MM, 2 * MM), 0U)
              && is_vertex(1U, at(7 * MM, 2 * MM), 0U) && is_vertex(2U, at(7 * MM, 2 * MM), 1U)
              && is_vertex(3U, at(11 * MM, 2 * MM), 1U) && is_vertex(4U, last.at, 1U),
          "a shorter path with its via");
}

void test_inner_parts(void)
{
    test_distances();
    test_large_outlines();
    test_strips_of_comb();
    test_look_again();
    test_grid();
    test_outside();
    test_links();
    test_near_via();
    test_directions();
    test_queue();
    test_shorten();
    test_joined();
    test_continuous();
    test_join_of_closed();
    test_pair_of();
    test_put();
    test_reason();
    test_full_list();
}
