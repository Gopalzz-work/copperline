#include <stdlib.h>
#include <string.h>
#include "../src/board.h"
#include "../src/board_index.h"
#include "board_index_helpers.h"
#include "parts_fuzz.h"

enum {
    INDEX_CAP = 4194304,
    TEXT_CAP = 65536,
    CHANGES = 4
};

/* The harness keeps its memory for the lifetime of the process. */
static _Alignas(16) unsigned char first_memory[INDEX_CAP];
static _Alignas(16) unsigned char second_memory[INDEX_CAP];
static char copied[TEXT_CAP];

/* A small hash of the content selects the items and the change. */
static uint32_t seed_of(const char *data, size_t len)
{
    uint32_t seed = 2166136261U;
    for (size_t i = 0U; i < len; ++i) {
        seed = (seed ^ (uint32_t)(unsigned char)data[i]) * 16777619U;
    }
    return seed | 1U;
}

static CpBoardChange select_change(const CpBoardIndex *index, uint32_t *seed)
{
    const CpBoardItem *from = &index->items[next_random(seed, index->counts.items)];
    const CpBoardItem *to = &index->items[next_random(seed, index->counts.items)];
    CpBoardChange change = {to->start, 0U, 0U};
    uint32_t kind = next_random(seed, 3U);
    if (kind != 0U && from->end - from->start <= (uint32_t)TEXT_CAP) {
        change.new_len = from->end - from->start;
        memcpy(copied, index->text + from->start, change.new_len);
    }
    if (kind != 1U) {
        change.old_len = to->end - to->start;
    }
    return change;
}

/* The result must not depend on the old content of the memory. */
static bool stable_build(CpBoardIndex *index, CpBoardIndex *fresh,
                         const CpBoardWorkspace *board)
{
    CpError error;
    CpBoardWorkspace other = *board;
    other.index = second_memory;
    if (!cp_board_index_build(index, board, &error)) {
        return false;
    }
    size_t used = index->memory_used;
    memset(first_memory, 0xAA, used);
    memset(second_memory, 0x55, used);
    if (!cp_board_index_build(index, board, &error)
        || !cp_board_index_build(fresh, &other, &error)
        || index_difference(index, fresh) != NULL) {
        abort();
    }
    return true;
}

/* Build the index of a board, remove, copy or replace one item, and compare the
 * updated index with a new one. A difference stops the process, so that the
 * fuzzer finds it. */
CpPartsFuzz cp_fuzz_board_index;

int cp_fuzz_board_index(const CpFuzzInput *input, unsigned *sink)
{
    static CpBoardInfo info;
    static CpBoardIndex index;
    static CpBoardIndex fresh;
    CpError error;
    CpBoardWorkspace board = {input->data, input->capacity, input->len, 0U,
                              first_memory, sizeof first_memory};
    /* The index must be safe with a text that the reader refuses. */
    if (!stable_build(&index, &fresh, &board)
        || !cp_board_read(board.data, board.len, NULL, &info, &error)) {
        return 0;
    }
    uint32_t seed = seed_of(input->data, input->len);
    for (int i = 0; i < (int)CHANGES && index.counts.items > 0U; ++i) {
        CpBoardChange change = select_change(&index, &seed);
        if (!board_replace(&board, &change, copied)
            || !cp_board_read(board.data, board.len, NULL, &info, &error)) {
            return 0;
        }
        CpBoardWorkspace other = board;
        other.index = second_memory;
        bool updated = cp_board_index_update(&index, &board, &change, &error);
        bool built = cp_board_index_build(&fresh, &other, &error);
        if (updated != built || (built && index_difference(&index, &fresh) != NULL)) {
            abort();
        }
        if (!built) {
            return 0;
        }
    }
    *sink ^= index.counts.items;
    return 0;
}
