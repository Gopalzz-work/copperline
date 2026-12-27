/* The router on random boards. Each result is measured with the calculation of the test.
 *
 * A board has the same items with each compiler. So there is never more than one random
 * number in the arguments of a call, because C has no order for them. */
#include "geom_math.h"
#include "route_testing.h"

enum {
    SIDE = 12 * MM
};

static CpBoardPoint anywhere(int32_t margin)
{
    const int32_t x = margin + random_below(SIDE - 2 * margin);
    return at(x, margin + random_below(SIDE - 2 * margin));
}

/* Is there space for copper with this radius? */
static bool is_empty(CpBoardPoint center, int32_t radius)
{
    const CpGeomShape point = {&center, 1U, radius, false};
    for (uint32_t i = 0U; i < board.scene.item_count; ++i) {
        CpGeomGap gap = {0};
        const CpRouteItem *item = &board.items[i];
        if (item->kind != CP_ROUTE_AREA
            && (cp_geom_distance(&point, &item->shape, &gap) != CP_GEOM_OK
                || gap.distance < 200 * UM)) {
            return false;
        }
    }
    return true;
}

static bool line_is_empty(CpGeomSide line)
{
    enum { PARTS = 32 };
    bool empty = true;
    for (int32_t i = 0; i <= PARTS && empty; ++i) {
        const CpBoardPoint place = {
            line.from.x + (int32_t)((int64_t)(line.to.x - line.from.x) * i / PARTS),
            line.from.y + (int32_t)((int64_t)(line.to.y - line.from.y) * i / PARTS)};
        empty = is_empty(place, 120 * UM);
    }
    return empty;
}

static CpBoardPoint random_size(int32_t least, int32_t more)
{
    const int32_t x = least + random_below(more);
    return at(x, least + random_below(more));
}

static void add_other_pad(uint32_t net)
{
    const CpBoardPoint size = random_size(300 * UM, MM);
    const CpBoardPoint center = anywhere(MM);
    const uint32_t layer = 1U << random_below((int32_t)board.scene.layer_count);
    if (is_empty(center, (size.x + size.y) / 2)) {
        (void)add_pad(net, 0U, center, size, random_below(4) == 0 ? UINT32_C(3) : layer);
    }
}

/* A star or another outline that is not convex, on one layer. */
static void add_outline(uint32_t net)
{
    enum { CORNERS = 9 };
    /* The circle in parts of 40 degrees. */
    static const int32_t circle[CORNERS][2] = {
        {1000, 0}, {766, 643}, {174, 985}, {-500, 866}, {-940, 342},
        {-940, -342}, {-500, -866}, {174, -985}, {766, -643}};
    CpBoardPoint corners[CORNERS];
    const CpBoardPoint center = anywhere(2 * MM);
    const uint32_t layer = (uint32_t)random_below((int32_t)board.scene.layer_count);
    for (int32_t i = 0; i < CORNERS; ++i) {
        const int32_t radius = 300 + random_below(1200);
        corners[i] = at(center.x + radius * circle[i][0], center.y + radius * circle[i][1]);
    }
    if (is_empty(center, 1500 * UM)) {
        const int32_t radius = random_below(100 * UM);
        (void)add_item(CP_ROUTE_COPPER, net, 1U << layer,
                       shape_of(corners, CORNERS, radius, true));
    }
}

static void add_other_track(uint32_t net)
{
    const CpBoardPoint from = anywhere(MM);
    const int32_t length = 500 * UM + random_below(4 * MM);
    const int32_t x = (random_below(3) - 1) * length;
    const int32_t y = (random_below(3) - 1) * length;
    const uint32_t layer = (uint32_t)random_below((int32_t)board.scene.layer_count);
    const CpBoardPoint to = at(from.x + x, from.y + y);
    const CpGeomSide line = {from, to};
    if (!cp_geom_is_point(line) && (random_below(8) == 0 || line_is_empty(line))) {
        (void)add_track(net, 0U, from, to, layer);
    }
}

/* An area without tracks, without vias, or without both. */
static void add_area(void)
{
    const CpBoardPoint low = anywhere(MM);
    const CpBoardPoint size = random_size(200 * UM, 2 * MM);
    const uint32_t index = add_wall(low, at(low.x + size.x, low.y + size.y),
                                    1U + (uint32_t)random_below(3));
    const int32_t kind = random_below(3);
    board.items[index].no_tracks = (bool)(kind != 0);
    board.items[index].no_vias = (bool)(kind != 1);
    board.items[index].clearance = random_below(3) * 100 * UM;
}

static void add_hole(void)
{
    const CpBoardPoint center = anywhere(MM);
    const int32_t radius = 150 * UM + random_below(800 * UM);
    if (is_empty(center, radius)) {
        (void)add_item(CP_ROUTE_HOLE, random_below(5) == 0 ? OWN : CP_BOARD_NONE, UINT32_C(3),
                       shape_of(&center, 1U, radius, false));
    }
}

/* Walls in a pattern of squares, with some openings that are near to the smallest width. */
static void add_maze(void)
{
    enum { CELLS = 8 };
    const int32_t cell = SIDE / CELLS;
    const uint32_t layers = board.scene.layer_count;
    for (int32_t i = 0; i < 2 * CELLS * CELLS * (int32_t)layers; ++i) {
        const int32_t x = i / 2 % CELLS * cell;
        const int32_t y = i / 2 / CELLS % CELLS * cell;
        const int32_t opening = 200 * UM + random_below(600 * UM);
        const uint32_t layer = (uint32_t)(i / (2 * CELLS * CELLS));
        const uint32_t net = (uint32_t)OTHER + (uint32_t)random_below(9);
        const bool down = i % 2 == 0;
        const CpBoardPoint start = at(x, y);
        const CpBoardPoint corner = down ? at(x, y + cell) : at(x + cell, y);
        if (random_below(3) == 0) {
            (void)add_track(net, 0U, start, corner, layer);
        } else if (random_below(3) == 0) {
            const int32_t half = (cell - opening) / 2;
            (void)add_track(net, 0U, start, down ? at(x, y + half) : at(x + half, y), layer);
            (void)add_track(net, 0U, down ? at(x, y + cell - half) : at(x + cell - half, y),
                            corner, layer);
        }
    }
}

static CpBoardPoint empty_place(void)
{
    CpBoardPoint center = anywhere(MM);
    for (int32_t i = 0; i < 100 && !is_empty(center, 1200 * UM); ++i) {
        center = anywhere(MM);
    }
    return center;
}

/* A pad, a track, or an area of the net. */
static void add_own(uint32_t group)
{
    const CpBoardPoint center = empty_place();
    const int32_t part = random_below(500 * UM);
    if (group > 0U && !is_empty(center, 1200 * UM)) {
        return;
    }
    const uint32_t layer = (uint32_t)random_below((int32_t)board.scene.layer_count);
    switch (random_below(8)) {
    case 0:
        (void)add_track(OWN, group, at(center.x - part, center.y),
                        at(center.x + part + 1, center.y), layer);
        break;
    case 1:
        (void)add_track(OWN, group, at(center.x - part, center.y - part),
                        at(center.x + part + 1, center.y + 2 * part), layer);
        break;
    case 2: {
        const CpBoardPoint corners[4] = {{center.x - part, center.y - 700 * UM},
                                         {center.x + 700 * UM, center.y - part},
                                         {center.x + part, center.y + 700 * UM},
                                         {center.x - 700 * UM, center.y + part}};
        const CpGeomShape shape = shape_of(corners, 4U, 0, true);
        add_end(group, 1U << layer, shape);
        (void)add_item(CP_ROUTE_COPPER, OWN, 1U << layer, shape);
        break;
    }
    default: {
        const CpBoardPoint size = random_size(300 * UM, 500 * UM);
        (void)add_pad(OWN, group, center, size, random_below(3) == 0 ? UINT32_C(3) : 1U);
        break;
    }
    }
}

static void add_others(int32_t count)
{
    for (int32_t i = 0; i < count; ++i) {
        const uint32_t net = random_below(12) == 0 ? CP_BOARD_NONE
            : (uint32_t)OTHER + (uint32_t)random_below(9);
        switch (random_below(7)) {
        case 0:
            add_outline(net);
            break;
        case 1:
            add_hole();
            break;
        case 2:
            add_other_track(net);
            break;
        case 3:
            add_area();
            break;
        default:
            add_other_pad(net);
            break;
        }
    }
}

void random_board(uint64_t seed)
{
    static const CpBoardPoint edges[5] = {{0, 0}, {SIDE, 0}, {SIDE, SIDE}, {0, SIDE}, {0, 0}};
    random_start(seed);
    board_start(SIDE, SIDE, 1U + (uint32_t)random_below(2));
    const uint32_t groups = 2U + (uint32_t)random_below(4);
    const bool maze = random_below(3) == 0;
    board.rule.width = (100 + 50 * random_below(maze ? 3 : 6)) * UM;
    board.rule.min_width = board.rule.width - (random_below(2) == 0 ? 0 : 50 * UM);
    board.rule.clearance = (100 + 50 * random_below(maze ? 2 : 4)) * UM;
    board.rule.via_size = random_below(4) == 0 ? 0 : board.rule.via_size;
    for (uint32_t i = 0U; i < 4U; ++i) {
        (void)add_item(CP_ROUTE_EDGE, CP_BOARD_NONE, UINT32_C(3),
                       shape_of(&edges[i], 2U, 0, false));
    }
    if (maze) {
        add_maze();
    }
    const uint32_t own = groups + (uint32_t)random_below(4);
    for (uint32_t i = 0U; i < own; ++i) {
        add_own(i % groups);
    }
    add_others(maze ? random_below(20) : 5 + random_below(90));
    /* An item on no layer of the board is not permitted. */
    const uint32_t layers = (1U << board.scene.layer_count) - 1U;
    for (uint32_t i = 0U; i < board.scene.item_count; ++i) {
        const uint32_t some = board.items[i].layers & layers;
        board.items[i].layers = some != 0U ? some : layers;
        board.items[i].clearance = maze ? 100 * UM : board.items[i].clearance;
    }
    for (uint32_t i = 0U; i < board.scene.end_count; ++i) {
        board.ends[i].layers &= layers;
    }
}

/* The same board gives the same copper, whatever the memory had before. */
static bool is_repeatable(void)
{
    static CpRouteTrack tracks[TEST_TRACKS];
    static CpRouteVia vias[TEST_VIAS];
    const CpRouteResult first = board.result;
    memcpy(tracks, board.tracks, first.track_count * sizeof *tracks);
    memcpy(vias, board.vias, first.via_count * sizeof *vias);
    route_board();
    return first.track_count == board.result.track_count
        && first.via_count == board.result.via_count && first.reason == board.result.reason
        && first.checked == board.result.checked
        && first.searched == board.result.searched && first.length == board.result.length
        && memcmp(tracks, board.tracks, first.track_count * sizeof *tracks) == 0
        && memcmp(vias, board.vias, first.via_count * sizeof *vias) == 0
        && memcmp(first.blockers, board.result.blockers, sizeof first.blockers) == 0;
}

/* Without the objects in the way, the missing connection has a way. */
static bool blockers_are_real(void)
{
    const CpRouteResult first = board.result;
    uint32_t count = 0U;
    if (first.reason == CP_ROUTE_NO_LAYER) {
        return first.blockers_known && first.blocker_count == 0U && board.rule.via_size == 0
            && (board.ends[first.open_from].layers & board.ends[first.open_to].layers) == 0U;
    }
    if (!first.blockers_known || first.blocker_count == 0U || first.more_blockers) {
        return false;
    }
    for (uint32_t i = 0U; i < board.scene.item_count; ++i) {
        bool gone = false;
        for (uint32_t k = 0U; k < first.blocker_count; ++k) {
            gone = (bool)(gone || first.blockers[k] == board.items[i].object);
        }
        board.items[count] = board.items[i];
        count += gone ? 0U : 1U;
    }
    board.scene.item_count = count;
    route_board();
    return result_is_correct() && are_connected(first.open_from, first.open_to);
}

static uint64_t mix(uint64_t digest, int64_t value)
{
    return (digest ^ (uint64_t)value) * UINT64_C(1099511628211);
}

/* One number for all tracks, vias and objects in the way of a result. */
static uint64_t digest_of(uint64_t start)
{
    const CpRouteResult *result = &board.result;
    uint64_t digest = mix(mix(start, (int64_t)result->reason), result->length);
    for (uint32_t i = 0U; i < result->track_count; ++i) {
        const CpRouteTrack *track = &board.tracks[i];
        digest = mix(mix(mix(digest, track->from.x), track->from.y), track->width);
        digest = mix(mix(mix(digest, track->to.x), track->to.y), track->layer);
    }
    for (uint32_t i = 0U; i < result->via_count; ++i) {
        digest = mix(mix(digest, board.vias[i].at.x), board.vias[i].at.y);
    }
    for (uint32_t i = 0U; i < result->blocker_count; ++i) {
        digest = mix(digest, result->blockers[i]);
    }
    return digest;
}

/* The same copper with each compiler, processor and operating system. A change of the
 * search can change this number. Then look at the new routes before you replace it. */
void test_same_everywhere(void)
{
    const uint64_t expected = UINT64_C(0xaa94c71a2e5be642);
    uint64_t digest = 0U;
    for (uint64_t seed = 1U; seed <= 40U; ++seed) {
        random_board(seed);
        route_board();
        digest = digest_of(digest);
    }
    CHECK(digest == expected, "the same tracks as on another computer");
    if (digest != expected) {
        printf("digest 0x%08lx%08lx\n", (unsigned long)(digest >> 32U),
               (unsigned long)(digest & UINT32_MAX));
    }
}

void test_random_boards(uint64_t first, uint64_t last)
{
    uint32_t outcomes[3] = {0U, 0U, 0U};
    uint32_t reasons[9] = {0U};
    uint32_t blockers = 0U;
    for (uint64_t seed = first; seed <= last; ++seed) {
        random_board(seed);
        route_board();
        const bool correct = result_is_correct();
        if (!correct) {
            printf("board %d: outcome %d reason %d\n", (int)seed, (int)board.outcome,
                   (int)board.result.reason);
        }
        CHECK(correct, "a random board");
        ++outcomes[board.outcome];
        ++reasons[board.result.reason];
        blockers += board.result.blocker_count;
        CHECK(seed % 4U != 0U || is_repeatable(), "the same result again");
        if (board.outcome == CP_ROUTE_PARTIAL) {
            const bool closed = no_way_is_real();
            const bool real = blockers_are_real();
            CHECK(closed, "a missing connection has no way");
            CHECK(real, "a way without the objects in the way");
            if (!real || !closed) {
                printf("board %d: closed %d, blockers %d\n", (int)seed, closed, real);
            }
        }
    }
    printf("complete %u, partial %u; closed %u, no way %u, region %u, limit %u, check failed %u,"
           " layer %u\n", outcomes[1], outcomes[2], reasons[3], reasons[4], reasons[5], reasons[6],
           reasons[7], reasons[8]);
    printf("%u objects in the way\n", blockers);
}
