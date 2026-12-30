/* The limits of the input. The router checks all of them before it uses its memory. */
#include "route_testing.h"

static void add_two_pads(void)
{
    board_start(20 * MM, 20 * MM, 2U);
    (void)add_pad(OWN, 0U, at(4 * MM, 5 * MM), at(MM, MM), 1U);
    (void)add_pad(OWN, 1U, at(15 * MM, 7 * MM), at(MM, MM), 1U);
    (void)add_pad(OTHER, 0U, at(9 * MM, 5 * MM), at(MM, MM), 1U);
}

/* The router refuses the board with this reason and text, and changes no memory. */
static bool is_refused(CpRouteReason reason, const char *detail)
{
    memory_fill();
    route_board();
    const bool refused = board.outcome == CP_ROUTE_REFUSED && board.result.reason == reason
        && strcmp(board.result.detail, detail) == 0 && board.result.track_count == 0U
        && board.result.missing == CP_BOARD_NONE && board.result.via_count == 0U && memory_is_filled();
    if (!refused) {
        fprintf(stderr, "%s: outcome %d, reason %d, detail %s\n", detail, (int)board.outcome,
                (int)board.result.reason, board.result.detail);
    }
    add_two_pads();
    return refused;
}

static void test_counts(void)
{
    add_two_pads();
    board.scene.layer_count = CP_ROUTE_MAX_LAYERS + 1U;
    CHECK(is_refused(CP_ROUTE_TOO_LARGE, "layers"), "too many layers");
    board.scene.item_count = CP_ROUTE_MAX_ITEMS + 1U;
    CHECK(is_refused(CP_ROUTE_TOO_LARGE, "items"), "too many items");
    board.scene.end_count = CP_ROUTE_MAX_ENDS + 1U;
    CHECK(is_refused(CP_ROUTE_TOO_LARGE, "ends"), "too many ends");
    board.items[2].shape.count = CP_ROUTE_MAX_POINTS;
    CHECK(is_refused(CP_ROUTE_TOO_LARGE, "points"), "too many points");
    board.scene.layer_count = 0U;
    CHECK(is_refused(CP_ROUTE_BAD_INPUT, "scene"), "no layer");
    board.scene.items = NULL;
    CHECK(is_refused(CP_ROUTE_BAD_INPUT, "scene"), "no items");
    board.scene.ends = NULL;
    CHECK(is_refused(CP_ROUTE_BAD_INPUT, "scene"), "no ends");
    board.scene.end_count = 0U;
    CHECK(is_refused(CP_ROUTE_BAD_INPUT, "scene"), "a net without an end");
    board.scene.region.max.x = -1;
    CHECK(is_refused(CP_ROUTE_BAD_INPUT, "scene"), "a region without an area");
    board.scene.region.max.y = -1;
    CHECK(is_refused(CP_ROUTE_BAD_INPUT, "scene"), "a region without a height");
    board.scene.region = (CpBoardBox){{4 * MM, 0}, {3 * MM, 20 * MM}};
    CHECK(is_refused(CP_ROUTE_BAD_INPUT, "scene"), "the left side is beside the right one");
    board.scene.region.max.x = CP_GEOM_MAX_NM + 1;
    CHECK(is_refused(CP_ROUTE_BAD_INPUT, "scene"), "a region outside of the range");
}

/* A board without an item. */
static void test_no_items(void)
{
    add_two_pads();
    board.scene.items = NULL;
    board.scene.item_count = 0U;
    route_board();
    CHECK(result_is_correct() && board.outcome == CP_ROUTE_COMPLETE && board.result.checked == 0U,
          "a scene without items");
}

/* The numbers of x and y have no relation: a narrow board can be far down or far to the right. */
static void test_far_boards(void)
{
    for (int32_t i = 0; i < 2; ++i) {
        const int32_t x = i == 0 ? 0 : 600 * MM;
        const int32_t y = i == 0 ? 600 * MM : 0;
        board_start(20 * MM, 20 * MM, 1U);
        board.scene.region = (CpBoardBox){{x, y}, {x + 20 * MM, y + 20 * MM}};
        (void)add_pad(OWN, 0U, at(x + 4 * MM, y + 5 * MM), at(MM, MM), 1U);
        (void)add_pad(OWN, 1U, at(x + 15 * MM, y + 7 * MM), at(MM, MM), 1U);
        route_board();
        CHECK(result_is_correct() && board.outcome == CP_ROUTE_COMPLETE, "a board that is far away");
    }
}

/* New copper is up to half of a via beside its middle, and it must be in the range too. */
static void test_range(void)
{
    static uint64_t work[CP_ROUTE_MIN_MEMORY / sizeof(uint64_t)];
    const CpRouteMemory least = {work, sizeof work};
    const int32_t most = CP_GEOM_MAX_NM - 300 * UM - 1;
    const char *detail = NULL;
    add_two_pads();
    for (int32_t i = 0; i < 8; ++i) {
        const int32_t side = most + i / 4;
        const CpBoardBox region = {{i % 4 == 0 ? -side : 0, i % 4 == 1 ? -side : 0},
                                   {i % 4 == 2 ? side : 20 * MM, i % 4 == 3 ? side : 20 * MM}};
        board.scene.region = region;
        CHECK(cp_route_input(&board.scene, &board.rule, &least, &detail)
                  == (i < 4 ? CP_ROUTE_REASON_NONE : CP_ROUTE_BAD_INPUT),
              "space for the copper of a via at the limit");
    }
    /* A region can be a line. */
    for (int32_t i = 0; i < 2; ++i) {
        board.scene.region = (CpBoardBox){{0, 0}, {i * 20 * MM, (1 - i) * 20 * MM}};
        CHECK(cp_route_input(&board.scene, &board.rule, &least, &detail) == CP_ROUTE_REASON_NONE,
              "a region without a width");
    }
}

static void test_rule(void)
{
    static const struct {
        int32_t width;
        int32_t min_width;
        int32_t clearance;
        int32_t via_size;
        int32_t via_drill;
        const char *detail;
    } rules[] = {
        {200000, 0, 200000, 600000, 300000, "width"},
        {200000, 200001, 200000, 600000, 300000, "width"},
        {CP_ROUTE_MAX_SIZE_NM + 1, 200000, 200000, 600000, 300000, "width"},
        {200000, 200000, -1, 600000, 300000, "clearance"},
        {200000, 200000, CP_ROUTE_MAX_SIZE_NM + 1, 600000, 300000, "clearance"},
        {200000, 200000, 200000, 300000, 300000, "via"},
        {200000, 200000, 200000, 300000, 0, "via"},
        {200000, 200000, 200000, -1, 0, "via"},
        {200000, 200000, 200000, CP_ROUTE_MAX_SIZE_NM + 1, 300000, "via"}};
    add_two_pads();
    for (size_t i = 0U; i < sizeof rules / sizeof rules[0]; ++i) {
        board.rule.width = rules[i].width;
        board.rule.min_width = rules[i].min_width;
        board.rule.clearance = rules[i].clearance;
        board.rule.via_size = rules[i].via_size;
        board.rule.via_drill = rules[i].via_drill;
        CHECK(is_refused(CP_ROUTE_BAD_INPUT, rules[i].detail), "a wrong rule");
    }
    board.rule.net = CP_BOARD_NONE;
    CHECK(is_refused(CP_ROUTE_BAD_INPUT, "net"), "no net");
    board.rule.layers = 0U;
    CHECK(is_refused(CP_ROUTE_BAD_INPUT, "layers"), "no layer for tracks");
    board.rule.layers = 4U;
    CHECK(is_refused(CP_ROUTE_BAD_INPUT, "layers"), "a layer that the board does not have");
    board.rule.hole_clearance = -1;
    CHECK(is_refused(CP_ROUTE_BAD_INPUT, "clearance"), "a negative distance to holes");
    board.rule.hole_to_hole = -1;
    CHECK(is_refused(CP_ROUTE_BAD_INPUT, "clearance"), "a negative distance of holes");
}

static void test_shapes(void)
{
    static const CpBoardPoint three[3] = {{0, 0}, {MM, 0}, {MM, MM}};
    add_two_pads();
    board.items[1].layers = 4U;
    CHECK(is_refused(CP_ROUTE_BAD_INPUT, "item"), "an item on a layer that is not there");
    board.items[1].layers = 0U;
    CHECK(is_refused(CP_ROUTE_BAD_INPUT, "item"), "an item on no layer");
    board.items[1].kind = (CpRouteKind)9;
    CHECK(is_refused(CP_ROUTE_BAD_INPUT, "item"), "an unknown item");
    board.items[1].clearance = -1;
    CHECK(is_refused(CP_ROUTE_BAD_INPUT, "item"), "a negative distance");
    board.items[1].shape.points = NULL;
    CHECK(is_refused(CP_ROUTE_BAD_INPUT, "item"), "a shape without points");
    board.points[1].x = CP_GEOM_MAX_NM + 1;
    CHECK(is_refused(CP_ROUTE_BAD_INPUT, "item"), "a point outside of the range");
    board.ends[1].group = CP_ROUTE_MAX_GROUPS;
    CHECK(is_refused(CP_ROUTE_BAD_INPUT, "end"), "too many groups");
    board.ends[1].layers = 0U;
    CHECK(is_refused(CP_ROUTE_BAD_INPUT, "end"), "an end on no layer");
    board.ends[1].shape.radius = -1;
    CHECK(is_refused(CP_ROUTE_BAD_INPUT, "end"), "a negative radius");
    board.ends[1].shape = shape_of(three, 3U, 0, false);
    CHECK(is_refused(CP_ROUTE_BAD_INPUT, "end"), "an open line with three points");
}

static void test_memory(void)
{
    add_two_pads();
    for (size_t size = 0U; size < CP_ROUTE_MIN_MEMORY; size += CP_ROUTE_MIN_MEMORY / 2U) {
        memory_size = size;
        CHECK(is_refused(CP_ROUTE_BAD_INPUT, "memory"), "too little memory");
    }
    memory_size = CP_ROUTE_MIN_MEMORY;
    route_board();
    CHECK(result_is_correct() && board.outcome == CP_ROUTE_COMPLETE, "the smallest memory");
    const int64_t length = board.result.length;
    memory_size = CP_ROUTE_MEMORY;
    route_board();
    CHECK(result_is_correct() && board.result.length <= length, "more memory");

    /* A long way with the smallest memory needs a coarser grid. */
    board_start(200 * MM, 200 * MM, 2U);
    (void)add_pad(OWN, 0U, at(4 * MM, 5 * MM), at(MM, MM), 1U);
    (void)add_pad(OWN, 1U, at(190 * MM, 180 * MM), at(MM, MM), 1U);
    route_board();
    CHECK(result_is_correct() && board.outcome == CP_ROUTE_COMPLETE && board.result.step > 100000,
          "a coarser grid for a large region");
    memory_size = CP_ROUTE_MIN_MEMORY;
    (void)add_track(OTHER, 0U, at(100 * MM, 0), at(100 * MM, 200 * MM), 0U);
    (void)add_track(OTHER, 0U, at(100 * MM, 0), at(100 * MM, 200 * MM), 1U);
    route_board();
    CHECK(result_is_correct() && board.outcome == CP_ROUTE_PARTIAL
              && board.result.track_count > 0U && board.result.blocker_count > 0U,
          "a wall and little memory");
    memory_size = CP_ROUTE_MEMORY;
}

/* As many groups and ends as permitted. */
static void test_largest_net(void)
{
    board_start(80 * MM, 80 * MM, 1U);
    for (int32_t i = 0; i < (int32_t)CP_ROUTE_MAX_GROUPS; ++i) {
        (void)add_pad(OWN, (uint32_t)i, at((5 + 10 * (i % 8)) * MM, (5 + 10 * (i / 8)) * MM),
                      at(MM, MM), 1U);
    }
    route_board();
    CHECK(result_is_correct() && board.outcome == CP_ROUTE_COMPLETE
              && board.result.connections == CP_ROUTE_MAX_GROUPS - 1U
              && board.result.length == (int64_t)630 * MM,
          "64 groups with the shortest tree");
}

static bool is_refused_pointer(CpRouteReason reason, const char *detail)
{
    return reason == CP_ROUTE_BAD_INPUT && detail != NULL && strcmp(detail, "pointer") == 0;
}

static void test_missing_input(void)
{
    static uint64_t work[CP_ROUTE_MIN_MEMORY / sizeof(uint64_t)];
    const CpRouteMemory least = {work, sizeof work};
    const char *detail = NULL;
    CpRouteReason reason = CP_ROUTE_REASON_NONE;
    add_two_pads();
    reason = cp_route_input(NULL, &board.rule, &least, &detail);
    CHECK(is_refused_pointer(reason, detail), "no scene");
    reason = cp_route_input(&board.scene, NULL, &least, &detail);
    CHECK(is_refused_pointer(reason, detail), "no rule");
    reason = cp_route_input(&board.scene, &board.rule, NULL, &detail);
    CHECK(is_refused_pointer(reason, detail), "no memory");
    CHECK(cp_route_input(&board.scene, &board.rule, &least, NULL) == CP_ROUTE_BAD_INPUT,
          "no place for the detail");
    CHECK(cp_route_scene(&board.scene, &board.rule, NULL) == CP_ROUTE_BAD_INPUT,
          "no place for the detail of the scene");
    const CpRouteMemory none = {NULL, sizeof work};
    const CpRouteMemory odd = {(unsigned char *)work + 1, sizeof work - 1U + CP_ROUTE_MIN_MEMORY};
    CHECK(cp_route_input(&board.scene, &board.rule, &none, &detail) == CP_ROUTE_BAD_INPUT
              && strcmp(detail, "memory") == 0, "no bytes");
    /* Only the address is read. */
    CHECK(cp_route_input(&board.scene, &board.rule, &odd, &detail) == CP_ROUTE_BAD_INPUT
              && strcmp(detail, "memory") == 0, "an address that is not aligned");
    CHECK(cp_route_connect(&board.scene, &board.rule, &least, NULL) == CP_ROUTE_REFUSED,
          "no place for the result");
    CHECK(cp_route_connect(NULL, NULL, NULL, &board.result) == CP_ROUTE_REFUSED
              && is_refused_pointer(board.result.reason, board.result.detail), "no input");
}

/* The limits themselves are permitted. */
static void test_exact_limits(void)
{
    static CpRouteItem items[CP_ROUTE_MAX_ITEMS];
    static CpRouteEnd ends[CP_ROUTE_MAX_ENDS];
    static uint64_t work[CP_ROUTE_MIN_MEMORY / sizeof(uint64_t)];
    const CpRouteMemory least = {work, sizeof work};
    const CpRouteMemory less = {work, sizeof work - 1U};
    const char *detail = NULL;
    add_two_pads();
    for (size_t i = 0U; i < CP_ROUTE_MAX_ITEMS; ++i) {
        items[i] = board.items[2];
        items[i].clearance = CP_ROUTE_MAX_SIZE_NM;
    }
    for (size_t i = 0U; i < CP_ROUTE_MAX_ENDS; ++i) {
        ends[i] = board.ends[0];
        ends[i].group = CP_ROUTE_MAX_GROUPS - 1U;
    }
    CpRouteScene scene = board.scene;
    CpRouteRule rule = board.rule;
    scene.items = items;
    scene.item_count = CP_ROUTE_MAX_ITEMS;
    scene.ends = ends;
    scene.end_count = CP_ROUTE_MAX_ENDS;
    scene.layer_count = CP_ROUTE_MAX_LAYERS;
    rule.layers = UINT32_MAX;
    rule.width = CP_ROUTE_MAX_SIZE_NM;
    rule.clearance = CP_ROUTE_MAX_SIZE_NM;
    rule.hole_clearance = CP_ROUTE_MAX_SIZE_NM;
    rule.hole_to_hole = CP_ROUTE_MAX_SIZE_NM;
    rule.via_size = CP_ROUTE_MAX_SIZE_NM;
    rule.via_drill = CP_ROUTE_MAX_SIZE_NM - 1;
    CHECK(cp_route_input(&scene, &rule, &least, &detail) == CP_ROUTE_REASON_NONE
              && *detail == '\0', "each value at its limit");
    CHECK(cp_route_input(&scene, &rule, &less, &detail) == CP_ROUTE_BAD_INPUT
              && strcmp(detail, "memory") == 0, "one byte less");
    /* All points: 8 for each item, and one for each end. */
    CpBoardPoint corners[8];
    for (int32_t i = 0; i < 8; ++i) {
        corners[i] = at(i < 4 ? i * MM : (7 - i) * MM, i < 4 ? 0 : MM);
    }
    for (size_t i = 0U; i < CP_ROUTE_MAX_ITEMS; ++i) {
        items[i].shape = (CpGeomShape){corners, 8U, 0, true};
    }
    CHECK(cp_route_input(&scene, &rule, &least, &detail) == CP_ROUTE_TOO_LARGE
              && strcmp(detail, "points") == 0, "too many points in all shapes together");
    CHECK(cp_route_scene(&scene, &rule, &detail) == CP_ROUTE_REASON_NONE,
          "without the ends, there are as many points as permitted");
    scene.item_count = CP_ROUTE_MAX_ITEMS - CP_ROUTE_MAX_ENDS / 8U;
    CHECK(cp_route_input(&scene, &rule, &least, &detail) == CP_ROUTE_REASON_NONE,
          "as many points as permitted");
    scene.item_count++;
    CHECK(cp_route_input(&scene, &rule, &least, &detail) == CP_ROUTE_TOO_LARGE, "8 more points");
}

/* The proof for the objects in the way needs a copy of all items. Without memory for it, the
 * objects are not known. The work of the proof is a part of searched and checked: it is the work
 * for the scene without the wall. */
static void test_memory_of_proof(void)
{
    /* The least memory has no space to start the proof. With MORE, there is none for its
     * search. But each search before it is the same as with much memory, so that the numbers can be
     * compared. On 2026-12-30, each value of MORE from 1,500,000 to 4,000,000 had this result. When
     * the router needs another size for its data, use the middle of the new range. */
    enum { SCENES = 4, MUCH = CP_ROUTE_MIN_MEMORY * 4, MORE = 2750000 };
    static const size_t sizes[SCENES] = {CP_ROUTE_MIN_MEMORY, CP_ROUTE_MIN_MEMORY + MORE, MUCH,
                                         MUCH};
    static CpRouteItem items[CP_ROUTE_MAX_ITEMS];
    static uint64_t work[MUCH / sizeof(uint64_t)];
    CpRouteResult results[SCENES];
    board_start(2 * MM, MM, 1U);
    (void)add_pad(OWN, 0U, at(300 * UM, 500 * UM), at(200 * UM, 200 * UM), 1U);
    (void)add_pad(OWN, 1U, at(1700 * UM, 500 * UM), at(200 * UM, 200 * UM), 1U);
    const uint32_t near = add_pad(OTHER, 0U, at(600 * UM, 100 * UM), at(100 * UM, 100 * UM), 1U);
    const uint32_t wall = add_track(OTHER, 0U, at(MM, 0), at(MM, MM), 0U);
    items[0] = board.items[wall];
    items[1] = board.items[near];
    for (uint32_t i = 2U; i < CP_ROUTE_MAX_ITEMS; ++i) {
        /* Copper of the net closes nothing. */
        items[i] = board.items[0];
    }
    for (uint32_t i = 0U; i < SCENES; ++i) {
        const CpRouteMemory memory = {work, sizes[i]};
        /* The last scene starts after the wall. */
        const uint32_t first = i == SCENES - 1U ? 1U : 0U;
        board.scene.items = &items[first];
        board.scene.item_count = (uint32_t)CP_ROUTE_MAX_ITEMS - first;
        results[i] = (CpRouteResult){.tracks = board.tracks, .track_capacity = TEST_TRACKS};
        const CpRouteOutcome outcome = cp_route_connect(&board.scene, &board.rule, &memory,
                                                        &results[i]);
        CHECK(outcome == (first == 0U ? CP_ROUTE_PARTIAL : CP_ROUTE_COMPLETE)
                  && results[i].reason == (first == 0U ? CP_ROUTE_NO_WAY : CP_ROUTE_REASON_NONE)
                  && results[i].blockers_known == (i == 2U)
                  && results[i].blocker_count == (i == 2U ? 1U : 0U) && !results[i].more_blockers,
              "a list of objects only with memory for the proof");
    }
    CHECK(results[1].searched > 0U && results[3].searched > 0U
              && results[2].searched == results[1].searched + results[3].searched,
          "the searches of the proof count");
    CHECK(results[1].checked > 0U && results[3].checked > 0U
              && results[2].checked == results[1].checked + results[3].checked,
          "the measurements of the proof count");
}

/* The boards for the limit of the work: a way through many items, a pad that is closed, two groups
 * of which one is closed, and a polygon with many sides. */
static void work_board(uint32_t kind)
{
    static CpBoardPoint corners[4096];
    board_start(40 * MM, 40 * MM, 2U);
    (void)add_pad(OWN, 0U, at(5 * MM, 20 * MM), at(MM, MM), 1U);
    (void)add_pad(OWN, 1U, at(35 * MM, 20 * MM + 7 * UM), at(MM, MM), 1U);
    for (int32_t i = 0; i < 24 && kind == 0U; ++i) {
        const int32_t x = 8 * MM + i * MM;
        (void)add_track(OTHER, 0U, at(x, i % 2 == 0 ? 0 : 3 * MM), at(x, i % 2 == 0 ? 37 * MM : 40 * MM),
                        (uint32_t)i % 4U / 2U);
    }
    for (int32_t i = 0; i < 4 && (kind == 1U || kind == 2U); ++i) {
        const int32_t x = i == 1 ? 7 * MM : 3 * MM;
        const int32_t y = i == 2 ? 22 * MM : 18 * MM;
        (void)add_item(CP_ROUTE_COPPER, OTHER, 3U,
                       shape_of((const CpBoardPoint[2]){at(x, y), at(i % 2 == 0 ? 7 * MM : x,
                                                                    i % 2 == 0 ? y : 22 * MM)},
                                2U, 100 * UM, false));
    }
    if (kind == 2U) {
        (void)add_pad(OWN, 2U, at(35 * MM, 5 * MM), at(MM, MM), 1U);
    }
    for (int32_t i = 0; i < 4096 && kind == 3U; ++i) {
        const double angle = 6.283185307179586 * i / 4096.0;
        const double radius = (i % 2 == 0 ? 9.0 : 9.2) * MM;
        corners[i] = at(20 * MM + (int32_t)(radius * cos(angle)), 20 * MM + (int32_t)(radius * sin(angle)));
    }
    if (kind == 3U) {
        (void)add_item(CP_ROUTE_COPPER, OTHER, 3U, shape_of(corners, 4096U, 0, true));
    }
}

/* A search has a limit for its work, and not for its time. The work does not go far beyond it, and
 * a search that stopped there proves nothing. */
static void test_work_limit(void)
{
    enum { PARTS = 24 };
    uint64_t most = 0U;
    uint32_t stopped = 0U;
    uint32_t complete = 0U;
    for (uint32_t kind = 0U; kind < 4U; ++kind) {
        work_board(kind);
        work_limit = 0U;
        route_board();
        const CpRouteResult usual = board.result;
        CHECK(result_is_correct() && usual.work_limit == CP_ROUTE_WORK && usual.work > 100000U
                  && usual.outcome == (kind == 1U || kind == 2U ? CP_ROUTE_PARTIAL
                                                                : CP_ROUTE_COMPLETE)
                  && usual.reason == (kind == 1U || kind == 2U ? CP_ROUTE_NO_WAY
                                                               : CP_ROUTE_REASON_NONE),
              "a board without a small limit");
        for (uint32_t part = 0U; part <= PARTS; ++part) {
            /* The last limit is just sufficient. */
            work_limit = usual.work * part / PARTS + 1U;
            route_board();
            const CpRouteResult *now = &board.result;
            const uint64_t over = now->work > work_limit ? now->work - work_limit : 0U;
            most = over > most ? over : most;
            stopped += now->reason == CP_ROUTE_WORK_LIMIT ? 1U : 0U;
            complete += now->outcome == CP_ROUTE_COMPLETE ? 1U : 0U;
            CHECK(result_is_correct() && now->outcome != CP_ROUTE_REFUSED, "a limited search");
            CHECK(now->missing >= usual.missing, "a limited search finds not more");
            CHECK(now->reason == CP_ROUTE_REASON_NONE || now->reason == CP_ROUTE_WORK_LIMIT
                      || (now->reason == CP_ROUTE_REGION && usual.missing > 0U
                          && now->work < work_limit)
                      || (now->reason == usual.reason && usual.missing > 0U),
                  "a limited search shows nothing that is not true");
            CHECK(part < PARTS || (now->work == usual.work && now->reason == usual.reason
                                   && now->length == usual.length
                                   && now->blockers_known == usual.blockers_known),
                  "the limit is just sufficient");
        }
    }
    work_limit = UINT64_MAX;
    work_board(1U);
    route_board();
    CHECK(board.result.work_limit == CP_ROUTE_WORK, "a limit above the usual one");
    work_limit = 0U;
    printf("%u searches stopped, %u complete, at most %llu steps beyond the limit\n", stopped,
           complete, (unsigned long long)most);
    CHECK(stopped >= 40U && complete >= 4U && most < 64000000U, "the work ends near the limit");
}

/* The copper of a zone around a crooked way, with 1,000 short sides. The pads are beside the grid,
 * so their links are close to the copper. */
static void test_way_in_zone(void)
{
    enum { CORNERS = 500, BOARDS = 12 };
    static CpBoardPoint corners[CORNERS + 2];
    uint32_t complete = 0U;
    for (int32_t i = 0; i < BOARDS; ++i) {
        /* A track of 0.2 mm needs 0.6 mm between the two sides. The way is 0.84 mm or 0.56 mm high. */
        const int32_t space = (i % 3 == 2 ? 280 : 420) * UM;
        CpBoardPoint first = {0, 0};
        CpBoardPoint last = {0, 0};
        board_start(30 * MM, 20 * MM, 1U);
        for (int32_t side = -1; side <= 1; side += 2) {
            for (int32_t k = 0; k < CORNERS; ++k) {
                const int32_t x = k * (30 * MM / (CORNERS - 1));
                const double turn = (double)x / (2.5 * MM) + (double)i;
                const int32_t middle = 10 * MM + (int32_t)(sin(turn) * (double)(900 + 40 * i) * UM);
                corners[k] = at(x, middle + side * space);
                first = k == 40 ? at(x, middle) : first;
                last = k == CORNERS - 40 ? at(x, middle) : last;
            }
            corners[CORNERS] = at(30 * MM, side < 0 ? 0 : 20 * MM);
            corners[CORNERS + 1] = at(0, side < 0 ? 0 : 20 * MM);
            (void)add_item(CP_ROUTE_COPPER, OTHER, 1U, shape_of(corners, CORNERS + 2U, 0, true));
        }
        (void)add_pad(OWN, 0U, first, at(100 * UM, 100 * UM), 1U);
        (void)add_pad(OWN, 1U, last, at(100 * UM, 100 * UM), 1U);
        route_board();
        complete += board.result.outcome == CP_ROUTE_COMPLETE ? 1U : 0U;
        CHECK(result_is_correct() && (board.result.outcome == CP_ROUTE_COMPLETE) == (i % 3 != 2)
                  && (i % 3 != 2 || board.result.reason == CP_ROUTE_NO_WAY
                      || board.result.reason == CP_ROUTE_END_CLOSED), "a way in the copper of a zone");
    }
    CHECK(complete == 8U, "the ways in the copper of a zone");
}

/* The work can end at each place of the search. A net that has a way never gets a reason that says
 * that there is none, and a closed pad never gets a wrong list of objects. */
static void test_each_limit(void)
{
    enum { LIMITS = 300 };
    uint32_t stopped = 0U;
    for (uint32_t kind = 0U; kind < 2U; ++kind) {
        board_start(5 * MM, 4 * MM, 1U);
        (void)add_pad(OWN, 0U, at(MM, 2 * MM), at(400 * UM, 400 * UM), 1U);
        (void)add_pad(OWN, 1U, at(4 * MM, 2 * MM + 7 * UM), at(400 * UM, 400 * UM), 1U);
        (void)add_track(OTHER, 0U, at(2 * MM, 0), at(2 * MM, 3 * MM), 0U);
        (void)add_track(OTHER, 0U, at(3 * MM, kind == 0U ? MM : 0), at(3 * MM, 4 * MM), 0U);
        work_limit = 0U;
        route_board();
        const CpRouteResult usual = board.result;
        CHECK((usual.outcome == CP_ROUTE_COMPLETE) == (kind == 0U) && usual.work > LIMITS,
              "a small board without a small limit");
        for (uint32_t part = 0U; part < LIMITS; ++part) {
            work_limit = usual.work * part / LIMITS + 1U;
            route_board();
            const CpRouteResult *now = &board.result;
            stopped += now->reason == CP_ROUTE_WORK_LIMIT ? 1U : 0U;
            CHECK(result_is_correct() && (kind == 1U || now->reason == CP_ROUTE_REASON_NONE
                                          || now->reason == CP_ROUTE_WORK_LIMIT),
                  "no way is wrong after a small limit");
            CHECK(!now->blockers_known || (now->blocker_count == usual.blocker_count
                                           && now->blockers[0] == usual.blockers[0]),
                  "the objects after a small limit");
        }
        printf("small board %u: work %.0f\n", kind, (double)usual.work);
    }
    work_limit = 0U;
    CHECK(stopped > (uint32_t)LIMITS / 2U, "many limits stop the search");
}

void test_sizes(void)
{
    test_missing_input();
    test_exact_limits();
    test_counts();
    test_no_items();
    test_far_boards();
    test_range();
    test_rule();
    test_shapes();
    test_memory();
    test_memory_of_proof();
    test_largest_net();
}

void test_work(void)
{
    test_work_limit();
    test_each_limit();
    test_way_in_zone();
}
