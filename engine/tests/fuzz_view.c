/* Draw a board from the fuzzer and read all its text. The content selects the
 * subject. Each line must be UTF-8 without control characters, and the pages
 * must follow each other. */
#include <stdlib.h>
#include "parts_fuzz.h"
#include "../src/board.h"
#include "../src/board_index.h"
#include "../src/board_workspace.h"
#include "../src/text.h"
#include "../src/view_board.h"
#include "../src/view_facts.h"

enum {
    INDEX_CAP = 4194304,
    MAX_PAGES = 64
};

/* The harness keeps its memory for the lifetime of the process. */
static _Alignas(16) unsigned char index_memory[INDEX_CAP];
static CpBoardIndex board_index;
static CpView view;
static CpViewFacts facts;

CpPartsFuzz cp_fuzz_view;

static CpViewRequest select_request(const CpBoardWorkspace *board, char name[CP_NAME_CAP])
{
    static const CpViewRequest empty = {0};
    CpViewRequest request = empty;
    request.size = CP_VIEW_MIN_SIZE;
    unsigned choice = 0U;
    for (size_t i = 0U; i < board->len; ++i) {
        choice = (choice * 31U) + (unsigned char)board->data[i];
    }
    CpText text;
    cp_text_init(&text, name, CP_NAME_CAP);
    request.crop = (choice % 3U) == 0U ? CP_VIEW_BOARD : CP_VIEW_NET;
    if (request.crop == CP_VIEW_NET && board_index.net_count > 0U) {
        CpBoardText net = board_index.nets[(choice / 3U) % board_index.net_count].name;
        (void)cp_board_text_copy(&board_index, net, name, CP_NAME_CAP);
        request.name = name;
    } else {
        request.crop = CP_VIEW_AREA;
        request.area.left = (int64_t)(choice % 1000U) * 100000;
        request.area.right = request.area.left + 20000000;
        request.area.bottom = 15000000;
    }
    return (choice % 5U) == 0U ? empty : request;
}

static void check_page(size_t first)
{
    if (facts.first != first || facts.len > (size_t)CP_VIEW_PAGE_BYTES
        || !cp_utf8_valid(facts.text, facts.len)) {
        abort();
    }
    for (size_t i = 0U; i < facts.len; ++i) {
        if ((unsigned char)facts.text[i] < 32U && facts.text[i] != '\n') {
            abort();
        }
    }
}

int cp_fuzz_view(const CpFuzzInput *input, unsigned *sink)
{
    static CpBoardInfo info;
    CpError error;
    char name[CP_NAME_CAP];
    CpBoardWorkspace board = {input->data, input->capacity, input->len, 0U,
                              index_memory, sizeof index_memory};
    if (!cp_board_read(board.data, board.len, NULL, &info, &error)
        || !cp_board_index_build(&board_index, &board, &error)) {
        return 0;
    }
    CpViewRequest request = select_request(&board, name);
    request.size = CP_VIEW_MIN_SIZE;
    if (!cp_view_render(&view, &board_index, &request, &error)) {
        return 0;
    }
    size_t next = 1U;
    for (int page = 0; page < (int)MAX_PAGES && next > 0U; ++page) {
        size_t first = next;
        if (!cp_view_facts_write(&facts, &view, &board_index, first, &error)) {
            return 0;
        }
        check_page(first);
        next = facts.next;
        *sink += (unsigned)facts.total;
    }
    if (!cp_view_encode(&view, &error)) {
        abort();
    }
    *sink += (unsigned)view.file_size;
    return 0;
}
