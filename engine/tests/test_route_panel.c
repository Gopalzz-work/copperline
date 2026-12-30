#include "route_board_testing.h"

/* A board with 500 parts, 2,000 pads and 500 nets, as in the Phase 2 specification. Each net
 * connects two neighbours. Many are behind a track of a different net. */

enum {
    PARTS = 500,
    COLUMNS = 25,
    /* Route each net with this distance in the list. */
    STEP = 17,
    ROUTED = PARTS / STEP,
    /* About 100 ms: a step needs less than 4 ns on a usual computer. The time of a test computer is
     * not a good measure, but the number of steps is always the same. */
    LOCAL_WORK = 25000000,
    LARGE_WORK_BYTES = 16777216
};

static char large_text[TEXT_CAP];
static char first_board[TEXT_CAP];
static char second_board[TEXT_CAP];

/* The parts are in a row that turns at each end, so the next part is always a neighbour. */
static void add_part(CpText *out, uint32_t part)
{
    const uint32_t row = part / (uint32_t)COLUMNS;
    const uint32_t place = part % (uint32_t)COLUMNS;
    const uint32_t column = row % 2U == 0U ? place : (uint32_t)COLUMNS - 1U - place;
    const uint32_t before = (part + (uint32_t)PARTS - 1U) % (uint32_t)PARTS;
    cp_text_add(out, "(footprint \"T:P\" (layer \"F.Cu\") (at ");
    cp_text_uint(out, 5U + 8U * column);
    cp_text_char(out, ' ');
    cp_text_uint(out, 5U + 8U * row);
    cp_text_char(out, ')');
    for (uint32_t i = 0U; i < 4U; ++i) {
        static const char *const places[] = {"-1.27 -0.95", "1.27 -0.95", "-1.27 0.95", "1.27 0.95"};
        cp_text_add(out, "(pad \"");
        cp_text_uint(out, i + 1U);
        cp_text_add(out, "\" smd rect (at ");
        cp_text_add(out, places[i]);
        cp_text_add(out, ") (size 0.6 1.1) (layers \"F.Cu\") (net \"N");
        cp_text_uint(out, i % 2U == 0U ? before : part);
        cp_text_add(out, "\"))");
    }
    cp_text_char(out, ')');
}

/* A track between two columns of parts, in each second row. */
static void add_wall(CpText *out, uint32_t number)
{
    const uint32_t x = 9U + 8U * (number % ((uint32_t)COLUMNS - 1U));
    const uint32_t y = 2U + 16U * (number / ((uint32_t)COLUMNS - 1U));
    cp_text_add(out, "(segment (start ");
    cp_text_uint(out, x);
    cp_text_char(out, ' ');
    cp_text_uint(out, y);
    cp_text_add(out, ") (end ");
    cp_text_uint(out, x);
    cp_text_char(out, ' ');
    cp_text_uint(out, y + 6U);
    cp_text_add(out, ") (width 0.25) (layer \"F.Cu\") (net \"WALL\") (uuid \"");
    cp_text_add(out, UUID("aa"));
    cp_text_add(out, "\"))");
}

static bool open_panel(uint32_t capacity)
{
    CpText out;
    CpRouteBoardOptions options = usual_options();
    options.new_capacity = capacity;
    cp_text_init(&out, large_text, sizeof large_text);
    for (uint32_t i = 0U; i < (uint32_t)PARTS; ++i) {
        add_part(&out, i);
    }
    for (uint32_t i = 0U; i < 5U * ((uint32_t)COLUMNS - 1U); ++i) {
        add_wall(&out, i);
    }
    outline_corner = "205 165";
    const bool opened = !out.failed && open_with(large_text, &options);
    outline_corner = NULL;
    check(opened && board_index.counts.pads == 4U * (uint32_t)PARTS, "panel: open");
    return opened;
}

static CpRouteBoardNet panel_net(uint32_t number)
{
    char name[16];
    CpText out;
    cp_text_init(&out, name, sizeof name);
    cp_text_char(&out, 'N');
    cp_text_uint(&out, number);
    return net_named(name);
}

/* Route some nets, check them, and write the board. Return the number of complete nets. */
static uint32_t route_panel(char *copy)
{
    uint32_t complete = 0U;
    bool local = true;
    for (uint32_t i = 0U; i < (uint32_t)ROUTED; ++i) {
        const CpRouteBoardNet net = panel_net(i * (uint32_t)STEP);
        local = run(&net) == CP_ROUTE_COMPLETE && result.connections == 3U
            && result.work < (uint64_t)LOCAL_WORK && local;
    }
    check(local, "panel: each net in a short time");
    check(check_all(), "panel: the check");
    for (uint32_t i = 0U; i < (uint32_t)PARTS; ++i) {
        const CpRouteBoardNet net = panel_net(i);
        const CpRouteBoardAnswer answer = cp_route_board_answer(&work, &net);
        complete += answer.state == CP_ROUTE_NET_COMPLETE ? 1U : 0U;
        check(answer.state == CP_ROUTE_NET_COMPLETE
              || (answer.state == CP_ROUTE_NET_OPEN && answer.missing == 3U), "panel: an answer");
    }
    check(save_copper(), "panel: the edits");
    (void)memcpy(copy, workspace.data, workspace.len + 1U);
    return complete;
}

/* The same board and the same requests give the same tracks. */
static void test_same_board(void)
{
    if (!open_panel((uint32_t)NEW_COPPER)) {
        return;
    }
    const uint32_t complete = route_panel(first_board);
    check(complete == (uint32_t)ROUTED, "panel: the nets of the requests are complete");
    const uint32_t tracks_before = board_index.counts.tracks;
    /* Nothing in the memory can change the result. */
    (void)memset(work_space.bytes, 0xA5, work_space.size);
    (void)memset(scratch.bytes, 0x5A, scratch.size);
    if (open_panel((uint32_t)NEW_COPPER)) {
        check(board_index.counts.tracks < tracks_before && route_panel(second_board) == complete
              && strcmp(first_board, second_board) == 0, "panel: the same board again");
    }
}

/* Each step after a good route fails one time. The route stays, and the next try is good. */
static void test_failed_steps(void)
{
    const CpRouteMemory little = {scratch.bytes, 256U};
    CpRouteBoardEdits edits = {NULL, NULL, 0U, NULL, 0U, 0U};
    if (!open_panel(8U)) {
        return;
    }
    const CpRouteBoardNet net = panel_net(0U);
    check(run(&net) == CP_ROUTE_COMPLETE && result.connections == 3U, "failed: the first net");
    const uint32_t count = work.copper_count;
    CpRouteOutcome outcome = CP_ROUTE_COMPLETE;
    for (uint32_t i = 1U; i <= 8U && outcome == CP_ROUTE_COMPLETE; ++i) {
        const CpRouteBoardNet next = panel_net(i);
        outcome = run(&next);
        if (outcome == CP_ROUTE_COMPLETE) {
            cp_route_board_remove(&work, next.net);
        }
        check(work.copper_count == count, "failed: the copper of the first net");
    }
    check(outcome == CP_ROUTE_REFUSED && cp_text_is(error.reason, "limit_exceeded"),
          "failed: a net without space for its copper");
    cp_error_clear(&error);
    check(!cp_route_board_check(&work, &little, &error) && work.copper_count == count,
          "failed: no memory for the check");
    cp_error_clear(&error);
    check(check_all() && cp_route_board_answer(&work, &net).state == CP_ROUTE_NET_COMPLETE,
          "failed: the check again");
    check(!cp_route_board_edits(&work, &edits, &error) && work.checked
          && work.copper_count == count, "failed: no space for the edits");
    cp_error_clear(&error);
    const uint32_t before = board_index.counts.tracks + board_index.counts.vias;
    check(save_copper() && board_index.counts.tracks + board_index.counts.vias == before + count,
          "failed: the route is on the board");
}

void test_panel(void)
{
    test_same_board();
    test_failed_steps();
}
