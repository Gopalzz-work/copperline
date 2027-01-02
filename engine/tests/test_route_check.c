/* The second calculation, cp_route_check, with copper that the test makes. For each rule there
 * is copper at the exact limit, and the same copper 3 nm beyond it. */
#include "route_testing.h"

/* New copper of one kind, at a distance from the item of the test. */
typedef enum {
    TRACK,
    VIA
} Part;

/* One rule. The item is a box that starts at x = 10 mm. gap is the smallest distance between
 * the new copper and the box. For a via that is limited by its hole, it is the distance of
 * the hole. */
typedef struct {
    const char *text;
    Part part;
    CpRouteKind kind;
    uint32_t net;
    int32_t clearance;
    int32_t gap;
    bool from_hole;
} Limit;

static CpRouteCheck check;

static bool measure_track(CpRouteTrack track)
{
    const CpRouteCopper copper = {&track, 1U, NULL, 0U};
    return cp_route_check(&board.scene, &board.rule, &copper, &check);
}

static bool measure_vias(const CpRouteVia *vias, uint32_t count)
{
    const CpRouteCopper copper = {NULL, 0U, vias, count};
    return cp_route_check(&board.scene, &board.rule, &copper, &check);
}

/* Put the part beside the item, and nearer by a number of nanometres. */
static bool measure_part(const Limit *limit, int32_t nearer)
{
    const int32_t size = limit->part == TRACK ? board.rule.width
        : (limit->from_hole ? board.rule.via_drill : board.rule.via_size);
    const int32_t x = 10 * MM - limit->gap - size / 2 + nearer;
    const CpRouteTrack track = {{x, 8 * MM}, {x, 12 * MM}, board.rule.width, 1U};
    const CpRouteVia via = {{x, 10 * MM}};
    return limit->part == TRACK ? measure_track(track) : measure_vias(&via, 1U);
}

static void start(void)
{
    board_start(20 * MM, 20 * MM, 3U);
    board.rule.width = 300 * UM;
    board.rule.min_width = 200 * UM;
}

/* The item is on layer 1 only: a track there and each via must keep the distance. */
static void test_limits_of_items(void)
{
    static const Limit limits[] = {
        {"track, copper", TRACK, CP_ROUTE_COPPER, OTHER, 0, 200 * UM, false},
        {"track, copper with a larger clearance", TRACK, CP_ROUTE_COPPER, OTHER, 350 * UM,
         350 * UM, false},
        {"track, copper without a net", TRACK, CP_ROUTE_COPPER, CP_BOARD_NONE, 0, 200 * UM, false},
        {"track, hole", TRACK, CP_ROUTE_HOLE, OTHER, 260 * UM, 260 * UM, false},
        {"track, hole without a net", TRACK, CP_ROUTE_HOLE, CP_BOARD_NONE, 260 * UM, 260 * UM,
         false},
        {"track, edge", TRACK, CP_ROUTE_EDGE, CP_BOARD_NONE, 500 * UM, 500 * UM, false},
        {"track, area", TRACK, CP_ROUTE_AREA, CP_BOARD_NONE, 120 * UM, 120 * UM, false},
        {"track, area without a clearance", TRACK, CP_ROUTE_AREA, CP_BOARD_NONE, 0, 0, false},
        {"via, copper", VIA, CP_ROUTE_COPPER, OTHER, 0, 200 * UM, false},
        {"via, copper with a larger clearance", VIA, CP_ROUTE_COPPER, OTHER, 350 * UM, 350 * UM,
         false},
        {"via, hole to copper", VIA, CP_ROUTE_COPPER, OTHER, 0, 400 * UM, true},
        {"via, hole", VIA, CP_ROUTE_HOLE, OTHER, 260 * UM, 260 * UM, false},
        {"via, hole to hole", VIA, CP_ROUTE_HOLE, OTHER, 0, 450 * UM, true},
        {"via, hole to a hole of the net", VIA, CP_ROUTE_HOLE, OWN, 900 * UM, 450 * UM, true},
        {"via, edge", VIA, CP_ROUTE_EDGE, CP_BOARD_NONE, 500 * UM, 500 * UM, false},
        {"via, area", VIA, CP_ROUTE_AREA, CP_BOARD_NONE, 120 * UM, 120 * UM, false}};
    for (size_t i = 0U; i < sizeof limits / sizeof limits[0]; ++i) {
        const Limit *limit = &limits[i];
        start();
        /* Only the rule of this line can close the place. */
        board.rule.hole_to_hole = limit->from_hole && limit->kind == CP_ROUTE_HOLE ? limit->gap : 0;
        board.rule.hole_clearance = limit->from_hole ? limit->gap : 0;
        const uint32_t item = add_block(at(10 * MM, 0), at(11 * MM, 20 * MM), 2U);
        board.items[item].kind = limit->kind;
        board.items[item].net = limit->net;
        board.items[item].clearance = limit->clearance;
        CHECK(measure_part(limit, 0), limit->text);
        CHECK(!measure_part(limit, 3) && check.fault == CP_ROUTE_FAULT_CLEARANCE
                  && check.item == item && check.via == (limit->part == VIA)
                  && check.needed == limit->gap && check.distance < limit->gap
                  && check.distance >= limit->gap - 3, limit->text);
        /* On another layer, a track has no distance to it. */
        board.items[item].layers = 5U;
        CHECK(measure_part(limit, 100 * UM) == (limit->part == TRACK), limit->text);
    }
}

/* Copper of the net, and an area that closes only tracks or only vias. */
static void test_permitted_items(void)
{
    const Limit track = {"track", TRACK, CP_ROUTE_COPPER, OWN, 0, 0, false};
    const Limit via = {"via", VIA, CP_ROUTE_COPPER, OWN, 0, 0, false};
    start();
    board.rule.hole_to_hole = 0;
    const uint32_t item = add_block(at(10 * MM, 0), at(11 * MM, 20 * MM), 2U);
    board.items[item].net = OWN;
    CHECK(measure_part(&track, 500 * UM) && measure_part(&via, 500 * UM), "copper of the net");
    board.items[item].kind = CP_ROUTE_HOLE;
    CHECK(measure_part(&track, 500 * UM), "a track over a hole of the net");
    board.items[item].kind = CP_ROUTE_EDGE;
    CHECK(!measure_part(&track, 500 * UM) && !measure_part(&via, 500 * UM),
          "an edge has no net");
    board.items[item].kind = CP_ROUTE_AREA;
    board.items[item].no_tracks = false;
    CHECK(measure_part(&track, 500 * UM) && !measure_part(&via, 500 * UM),
          "an area without vias");
    board.items[item].no_tracks = true;
    board.items[item].no_vias = false;
    CHECK(!measure_part(&track, 500 * UM) && measure_part(&via, 500 * UM),
          "an area without tracks");
    /* The hole keeps its distance only to copper where no via can be. */
    board.items[item].copper = true;
    CHECK(measure_part(&via, 500 * UM), "copper that is an area without tracks");
}

/* The widths of a rule, on each layer: only a width below the minimum is a violation. */
static void test_widths(void)
{
    static const int32_t good[] = {200 * UM, 200 * UM + 1, 250 * UM, 299 * UM, 300 * UM, MM};
    start();
    for (uint32_t layer = 0U; layer < board.scene.layer_count; ++layer) {
        CpRouteTrack track = {{2 * MM, 2 * MM}, {8 * MM, 2 * MM}, 0, layer};
        for (size_t i = 0U; i < sizeof good / sizeof good[0]; ++i) {
            track.width = good[i];
            CHECK(measure_track(track), "a width of the rule");
        }
        track.width = 200 * UM - 1;
        CHECK(!measure_track(track) && check.fault == CP_ROUTE_FAULT_WIDTH
                  && check.distance == 200 * UM - 1 && check.needed == 200 * UM,
              "a width below the minimum");
    }
}

/* The third via is too near to the second one only, or to the first one only. */
static void test_new_holes(void)
{
    CpRouteVia vias[3] = {{{2 * MM, 2 * MM}}, {{6 * MM, 2 * MM}}, {{10 * MM, 2 * MM}}};
    start();
    CHECK(measure_vias(vias, 3U), "three vias");
    for (int32_t i = 0; i < 2; ++i) {
        vias[2].at = at(vias[i].at.x + 550 * UM, 2 * MM);
        CHECK(measure_vias(vias, 3U), "a third via at the exact distance");
        vias[2].at.x -= 1;
        CHECK(!measure_vias(vias, 3U) && check.fault == CP_ROUTE_FAULT_HOLES && check.index == 2U,
              "a third via that is too near");
    }
}

/* Copper on copper is a violation, also when the track has a width of 1 nm. */
static void test_thin_track(void)
{
    start();
    board.rule.width = 1;
    board.rule.min_width = 1;
    board.rule.clearance = 0;
    const uint32_t item = add_block(at(10 * MM, 0), at(11 * MM, 20 * MM), 2U);
    board.items[item].clearance = 0;
    const CpRouteTrack over = {{2 * MM, 2 * MM}, {18 * MM, 2 * MM}, 1, 1U};
    const CpRouteTrack beside = {{10 * MM - 1, 2 * MM}, {10 * MM - 1, 8 * MM}, 1, 1U};
    CHECK(!measure_track(over) && check.fault == CP_ROUTE_FAULT_CLEARANCE, "over other copper");
    CHECK(measure_track(beside), "beside other copper");
}

/* The middle of new copper can be on each side of the region, and never 1 nm beyond it. */
static void test_region_and_layers(void)
{
    static const int32_t sides[4][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
    start();
    for (uint32_t i = 0U; i < 8U; ++i) {
        const int32_t *side = sides[i % 4U];
        const int32_t more = i < 4U ? 0 : 1;
        const CpBoardPoint middle = {10 * MM, 10 * MM};
        const CpBoardPoint end = {middle.x + side[0] * (10 * MM + more),
                                  middle.y + side[1] * (10 * MM + more)};
        const CpRouteTrack out = {middle, end, 300 * UM, 0U};
        const CpRouteTrack in = {end, middle, 300 * UM, 0U};
        const CpRouteVia via = {end};
        const CpRouteFault fault = more == 0 ? CP_ROUTE_FAULT_NONE : CP_ROUTE_FAULT_REGION;
        CHECK(measure_track(out) == (more == 0) && check.fault == fault, "the end of a track");
        CHECK(measure_track(in) == (more == 0) && check.fault == fault, "the start of a track");
        CHECK(measure_vias(&via, 1U) == (more == 0) && check.fault == fault, "a via");
    }
    /* A layer that the board does not have, also with a number that has the same bit. */
    for (uint32_t layer = 3U; layer < 40U; ++layer) {
        const CpRouteTrack track = {{2 * MM, 2 * MM}, {8 * MM, 2 * MM}, 300 * UM, layer};
        CHECK(!measure_track(track) && check.fault == CP_ROUTE_FAULT_LAYER, "no such layer");
    }
    board.rule.layers = 2U;
    const CpRouteTrack first = {{2 * MM, 2 * MM}, {8 * MM, 2 * MM}, 300 * UM, 0U};
    CHECK(!measure_track(first) && check.fault == CP_ROUTE_FAULT_LAYER,
          "a layer that the rule does not have");
}

/* Half of an odd width is not a whole number. The distance can then be 0.5 nm less than the limit,
 * which is the error of the rounding, but not 1.5 nm less. */
static void test_odd_width(void)
{
    start();
    const uint32_t item = add_block(at(10 * MM, 0), at(11 * MM, 20 * MM), 2U);
    board.items[item].clearance = 0;
    CpRouteTrack track = {{10 * MM - 300 * UM, 2 * MM}, {10 * MM - 300 * UM, 8 * MM}, 200001, 1U};
    CHECK(measure_track(track), "half of a nanometre less");
    track.from.x += 1;
    track.to.x += 1;
    CHECK(!measure_track(track) && check.fault == CP_ROUTE_FAULT_CLEARANCE,
          "one nanometre and a half less");
}

static bool is_not_checked(const CpRouteScene *scene, const CpRouteRule *rule,
                           const CpRouteCopper *copper)
{
    /* The values of an earlier check must not stay. */
    check = (CpRouteCheck){.fault = CP_ROUTE_FAULT_NONE, .checked = 7U};
    return !cp_route_check(scene, rule, copper, &check)
        && check.fault == CP_ROUTE_FAULT_NOT_CHECKED && check.checked == 0U;
}

/* A check that examined nothing is no success: without copper, and with a scene or rule that
 * the router does not accept. The copper itself has no violation. */
static void test_not_checked(void)
{
    static const CpRouteCheck zero = {0};
    const CpRouteTrack track = {{2 * MM, 2 * MM}, {8 * MM, 2 * MM}, 300 * UM, 0U};
    const CpRouteVia via = {{2 * MM, 6 * MM}};
    const CpRouteCopper copper = {&track, 1U, NULL, 0U};
    const CpRouteCopper vias = {NULL, 0U, &via, 1U};
    const CpRouteCopper none = {&track, 0U, &via, 0U};
    start();
    const uint32_t item = add_block(at(10 * MM, 0), at(11 * MM, 20 * MM), 2U);
    CHECK(zero.fault == CP_ROUTE_FAULT_NOT_CHECKED, "a check that nobody made");
    CHECK(cp_route_check(&board.scene, &board.rule, &copper, &check)
              && check.fault == CP_ROUTE_FAULT_NONE, "one track");
    CHECK(cp_route_check(&board.scene, &board.rule, &vias, &check)
              && check.fault == CP_ROUTE_FAULT_NONE, "one via");
    CHECK(is_not_checked(&board.scene, &board.rule, &none), "arrays without copper");
    const CpRouteItem good = board.items[item];
    board.items[item].layers = 0U;
    CHECK(is_not_checked(&board.scene, &board.rule, &copper), "an item on no layer");
    board.items[item] = good;
    board.items[item].kind = (CpRouteKind)9;
    CHECK(is_not_checked(&board.scene, &board.rule, &copper), "an unknown item");
    board.items[item] = good;
    board.items[item].shape.count = 0U;
    CHECK(is_not_checked(&board.scene, &board.rule, &copper), "an item without points");
    board.items[item] = good;
    CpRouteScene scene = board.scene;
    scene.items = NULL;
    CHECK(is_not_checked(&scene, &board.rule, &copper), "no items");
    scene = board.scene;
    scene.item_count = CP_ROUTE_MAX_ITEMS + 1U;
    CHECK(is_not_checked(&scene, &board.rule, &copper), "too many items");
    CpRouteRule rule = board.rule;
    rule.clearance = -1;
    CHECK(is_not_checked(&board.scene, &rule, &copper), "a negative distance");
    rule = board.rule;
    rule.min_width = 0;
    CHECK(is_not_checked(&board.scene, &rule, &copper), "no smallest width");
}

static void test_missing_pointers(void)
{
    const CpRouteTrack track = {{2 * MM, 2 * MM}, {8 * MM, 2 * MM}, 300 * UM, 0U};
    const CpRouteCopper copper = {&track, 1U, NULL, 0U};
    const CpRouteCopper none = {NULL, 0U, NULL, 0U};
    const CpRouteCopper tracks = {NULL, 1U, NULL, 0U};
    const CpRouteCopper vias = {NULL, 0U, NULL, 1U};
    start();
    CHECK(is_not_checked(&board.scene, &board.rule, &none), "no copper");
    CHECK(!cp_route_check(&board.scene, &board.rule, &copper, NULL), "no place for the result");
    CHECK(is_not_checked(NULL, &board.rule, &copper), "no scene");
    CHECK(is_not_checked(&board.scene, NULL, &copper), "no rule");
    CHECK(is_not_checked(&board.scene, &board.rule, NULL), "no copper to look at");
    CHECK(is_not_checked(&board.scene, &board.rule, &tracks), "no tracks");
    CHECK(is_not_checked(&board.scene, &board.rule, &vias), "no vias");
}

/* Random tracks and vias on random boards, against the measurement of the test. The items are on
 * each side of the copper, so a distance that is not measured shows here. */
static void test_random_copper(void)
{
    enum { BOARDS = 40, PARTS = 250, MOST = 3 * MM };
    static const int32_t steps[8][2] = {{1, 0}, {1, 1}, {0, 1}, {-1, 1},
                                        {-1, 0}, {-1, -1}, {0, -1}, {1, -1}};
    uint32_t good = 0U;
    uint32_t bad = 0U;
    for (uint64_t seed = 1U; seed <= BOARDS; ++seed) {
        random_board(seed);
        for (uint32_t i = 0U; i < PARTS; ++i) {
            const int32_t length = 1 + random_below(MOST);
            const int32_t *step = steps[random_below(8)];
            const int32_t x = MOST + random_below(6 * MM);
            const CpBoardPoint from = at(x, MOST + random_below(6 * MM));
            const uint32_t layer = (uint32_t)random_below((int32_t)board.scene.layer_count);
            const CpRouteTrack track = {
                from, {from.x + step[0] * length, from.y + step[1] * length},
                board.rule.min_width + random_below(200 * UM), layer};
            const CpRouteVia via = {from};
            const bool keeps = test_track_keeps(&track);
            CHECK((board.rule.layers >> layer & 1U) == 0U || measure_track(track) == keeps,
                  "a random track");
            CHECK(board.rule.via_size == 0 || measure_vias(&via, 1U) == test_via_keeps(from),
                  "a random via");
            good += keeps ? 1U : 0U;
            bad += keeps ? 0U : 1U;
        }
    }
    CHECK(good > 1000U && bad > 1000U, "random copper with and without a violation");
}

void test_measured_copper(void)
{
    test_random_copper();
    test_region_and_layers();
    test_odd_width();
    test_limits_of_items();
    test_permitted_items();
    test_widths();
    test_new_holes();
    test_thin_track();
    test_not_checked();
    test_missing_pointers();
}
