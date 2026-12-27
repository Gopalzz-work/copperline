/* The time to route one local net on a board with 500 parts, 2,000 pads and 500 nets.
 * The limit is that of the Phase 2 specification: 100 ms for 95 of 100 nets. The time is
 * the processor time, so that the other work of a test machine does not change the
 * result. The C library of Windows gives the elapsed time instead. A build with a
 * sanitizer or without optimization has a larger limit and routes fewer nets. */
#include <time.h>
#include "route_testing.h"

/* GCC and MSVC define a name for a sanitizer. Clang has __has_feature. GCC and Clang
 * define a name for optimization, and MSVC one for its debug library. */
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
#define SANITIZER 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer) \
    || __has_feature(memory_sanitizer) || __has_feature(undefined_behavior_sanitizer)
#define SANITIZER 1
#endif
#endif
#if defined(SANITIZER) || defined(_DEBUG) || (defined(__GNUC__) && !defined(__OPTIMIZE__))
#define SLOW_BUILD 1
#endif

enum {
#ifdef SLOW_BUILD
    ROUTED_NETS = 20,
    LIMIT_MS = 1000,
#else
    ROUTED_NETS = 100,
    LIMIT_MS = 100,
#endif
    CLOSED_NETS = 10,
    CLOSED_PLACES = 1000000,
    CELLS = 10,
    CELL = 10 * MM,
    CELL_NETS = 5,
    CELL_PADS = 20,
    ROW = 6,
    PADS = CELLS * CELLS * CELL_PADS,
    FIRST_NET = 1000,
    MAX_KEPT = 6000
};

typedef struct {
    CpBoardPoint center;
    CpBoardPoint size;
    uint32_t net;
} Pad;

static Pad pads[PADS];
static uint32_t pad_count;
/* The new copper of the nets that are already routed. */
static CpRouteItem kept[MAX_KEPT];
static CpBoardPoint kept_points[MAX_KEPT][2];
static uint32_t kept_count;

static void put_pad(CpBoardPoint center, CpBoardPoint size, uint32_t net)
{
    const Pad pad = {center, size, net};
    pads[pad_count] = pad;
    ++pad_count;
}

/* One circuit with 12 pins and four parts around it. Each of its five nets has four of
 * the 20 pads, in a random order. */
static void make_cell(int32_t column, int32_t row)
{
    static const int32_t sides[4][2] = {{-1, -1}, {1, -1}, {-1, 1}, {1, 1}};
    const int32_t x = column * CELL + CELL / 2 + random_below(200) * UM;
    const int32_t y = row * CELL + CELL / 2;
    const uint32_t first = FIRST_NET + (uint32_t)(CELL_NETS * (row * CELLS + column));
    uint32_t nets[CELL_PADS];
    uint32_t used = 0U;
    for (uint32_t i = 0U; i < CELL_PADS; ++i) {
        nets[i] = first + i % CELL_NETS;
    }
    for (uint32_t i = CELL_PADS - 1U; i > 0U; --i) {
        const uint32_t other = (uint32_t)random_below((int32_t)i + 1);
        const uint32_t net = nets[i];
        nets[i] = nets[other];
        nets[other] = net;
    }
    for (int32_t i = 0; i < 2 * ROW; ++i) {
        const int32_t side = i % 2 == 0 ? -2200 * UM : 2200 * UM;
        put_pad(at(x + side, y + (i / 2 * 2 - ROW + 1) * 400 * UM), at(900 * UM, 440 * UM),
                nets[used]);
        ++used;
    }
    for (int32_t i = 0; i < 4; ++i) {
        for (int32_t k = -1; k <= 1; k += 2) {
            const int32_t shift = k * 500 * UM;
            put_pad(at(x + sides[i][0] * 3500 * UM + (i % 2 == 0 ? 0 : shift),
                       y + sides[i][1] * 3500 * UM + (i % 2 == 0 ? shift : 0)),
                    at(500 * UM, 500 * UM), nets[used]);
            ++used;
        }
    }
}

static void make_scene(uint32_t net)
{
    uint32_t group = 0U;
    board_start(CELLS * CELL, CELLS * CELL, 2U);
    board.rule = (CpRouteRule){OWN, 200 * UM, 150 * UM, 150 * UM, 500 * UM, 250 * UM,
                               200 * UM, 250 * UM, 3U};
    for (uint32_t i = 0U; i < pad_count; ++i) {
        const bool own = pads[i].net == net;
        const uint32_t item = add_pad(own ? OWN : pads[i].net, group, pads[i].center,
                                      pads[i].size, 1U);
        board.items[item].clearance = 150 * UM;
        group += own ? 1U : 0U;
    }
    for (uint32_t i = 0U; i < kept_count; ++i) {
        const uint32_t item = add_item(kept[i].kind, kept[i].net, kept[i].layers,
                                       shape_of(kept_points[i], kept[i].shape.count,
                                                kept[i].shape.radius, false));
        board.items[item].clearance = kept[i].clearance;
    }
}

static void keep_item(CpRouteKind kind, uint32_t layers, CpBoardPoint from, CpBoardPoint to,
                      int32_t radius)
{
    /* Without this copper, the next nets are too easy. */
    CHECK(kept_count < MAX_KEPT, "space for the copper of all nets");
    if (kept_count < MAX_KEPT) {
        CpRouteItem item = {0};
        item.kind = kind;
        item.net = kept_count + 2U * FIRST_NET;
        item.layers = layers;
        item.clearance = kind == CP_ROUTE_HOLE ? 200 * UM : 150 * UM;
        item.shape.count = from.x == to.x && from.y == to.y ? 1U : 2U;
        item.shape.radius = radius;
        kept[kept_count] = item;
        kept_points[kept_count][0] = from;
        kept_points[kept_count][1] = to;
        ++kept_count;
    }
}

static void keep_copper(void)
{
    for (uint32_t i = 0U; i < board.result.partial_track; ++i) {
        const CpRouteTrack *track = &board.tracks[i];
        keep_item(CP_ROUTE_COPPER, 1U << track->layer, track->from, track->to, track->width / 2);
    }
    for (uint32_t i = 0U; i < board.result.partial_via; ++i) {
        const CpBoardPoint place = board.vias[i].at;
        keep_item(CP_ROUTE_COPPER, 3U, place, place, board.rule.via_size / 2);
        keep_item(CP_ROUTE_HOLE, 3U, place, place, board.rule.via_drill / 2);
    }
}

static int compare(const void *left, const void *right)
{
    const double a = *(const double *)left;
    const double b = *(const double *)right;
    return (a > b) - (a < b);
}

/* Close the last pad of a net on both layers. The search must not go through the
 * complete region on each grid to find that there is no way. The number of places does
 * not depend on the computer. */
static void test_closed_nets(void)
{
    uint64_t most = 0U;
    uint32_t closed = 0U;
    for (uint32_t i = 0U; i < CLOSED_NETS; ++i) {
        make_scene(FIRST_NET + ROUTED_NETS + i);
        const CpBoardPoint pad = board.ends[board.scene.end_count - 1U].shape.points[0];
        for (int32_t side = 0; side < 8; ++side) {
            const int32_t shift = (side % 2 == 0 ? -700 : 700) * UM;
            const bool flat = side % 4 < 2;
            const int32_t half = 700 * UM;
            const CpBoardPoint from = flat ? at(-half, shift) : at(shift, -half);
            const CpBoardPoint to = flat ? at(half, shift) : at(shift, half);
            (void)add_track(FIRST_NET - 1U, 0U, at(pad.x + from.x, pad.y + from.y),
                            at(pad.x + to.x, pad.y + to.y), side < 4 ? 0U : 1U);
        }
        route_board();
        most = board.result.searched > most ? board.result.searched : most;
        CHECK(result_is_correct(), "a net with a closed pad");
        closed += board.outcome == CP_ROUTE_PARTIAL ? 1U : 0U;
    }
    printf("%d nets with a closed pad: at most %u places, limit %u\n", CLOSED_NETS,
           (uint32_t)most, (uint32_t)CLOSED_PLACES);
    CHECK(closed == CLOSED_NETS, "each net has a closed pad");
    CHECK(most <= CLOSED_PLACES, "the work for a net without a way");
}

void test_speed(void)
{
    static double times[ROUTED_NETS];
    uint32_t complete = 0U;
    random_start(7U);
    for (int32_t i = 0; i < CELLS * CELLS; ++i) {
        make_cell(i % CELLS, i / CELLS);
    }
    CHECK(pad_count == PADS, "2,000 pads");
    for (uint32_t i = 0U; i < ROUTED_NETS; ++i) {
        make_scene(FIRST_NET + i);
        const clock_t start = clock();
        route_board();
        times[i] = (double)(clock() - start) * 1e3 / (double)CLOCKS_PER_SEC;
        CHECK(result_is_correct(), "a net of the board");
        complete += board.outcome == CP_ROUTE_COMPLETE ? 1U : 0U;
        keep_copper();
    }
    qsort(times, ROUTED_NETS, sizeof times[0], compare);
    const double most = times[ROUTED_NETS * 95U / 100U];
    printf("%d nets, %u complete, %u items at the end: median %.1f ms, 95 of 100 below %.1f ms,"
           " longest %.1f ms, limit %d ms\n", ROUTED_NETS, complete, board.scene.item_count,
           times[ROUTED_NETS / 2], most, times[ROUTED_NETS - 1], LIMIT_MS);
    CHECK(most <= (double)LIMIT_MS, "one local net in the time limit");
    CHECK(complete * 10U >= ROUTED_NETS * 9U, "most nets are complete");
    test_closed_nets();
}
