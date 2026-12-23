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

static void test_missing_pointers(void)
{
    const CpRouteCopper none = {NULL, 0U, NULL, 0U};
    const CpRouteCopper tracks = {NULL, 1U, NULL, 0U};
    const CpRouteCopper vias = {NULL, 0U, NULL, 1U};
    start();
    CHECK(cp_route_check(&board.scene, &board.rule, &none, &check), "no copper");
    CHECK(!cp_route_check(&board.scene, &board.rule, &none, NULL), "no place for the result");
    CHECK(!cp_route_check(NULL, &board.rule, &none, &check)
              && check.fault == CP_ROUTE_FAULT_MEASURE, "no scene");
    CHECK(!cp_route_check(&board.scene, NULL, &none, &check)
              && check.fault == CP_ROUTE_FAULT_MEASURE, "no rule");
    CHECK(!cp_route_check(&board.scene, &board.rule, NULL, &check)
              && check.fault == CP_ROUTE_FAULT_MEASURE, "no copper to look at");
    CHECK(!cp_route_check(&board.scene, &board.rule, &tracks, &check)
              && check.fault == CP_ROUTE_FAULT_MEASURE, "no tracks");
    CHECK(!cp_route_check(&board.scene, &board.rule, &vias, &check)
              && check.fault == CP_ROUTE_FAULT_MEASURE, "no vias");
}

void test_measured_copper(void)
{
    test_limits_of_items();
    test_permitted_items();
    test_widths();
    test_new_holes();
    test_thin_track();
    test_missing_pointers();
}
