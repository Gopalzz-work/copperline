/* Fuzz mode "batch" of copperline-fuzz-parser. The input is a board, or the
 * text of a project file when it starts with "{". */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "../src/board_batch.h"
#include "../src/text.h"
#include "parts_fuzz.h"

CpPartsFuzz cp_fuzz_board_batch;

enum {
    MEMORY = 2097152,
    MAX_EDITS = 24,
    MM = 1000000
};

static CpBoardBatch batch; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpBoardInfo info; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpBoardInfo after; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char memory[MEMORY]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char before[MEMORY]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char uuids[MAX_EDITS][CP_OBJECT_UUID_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

/* Set two rules of a project. A second time changes nothing. */
static int fuzz_project(const CpFuzzInput *input, unsigned *sink)
{
    CpObjectText text = {input->data, input->len};
    CpError error;
    CpText out;
    cp_text_init(&out, memory, sizeof memory);
    if (!cp_project_set_limit(text, CP_LIMIT_MIN_CLEARANCE, MM, &out, &error)
        || out.failed) {
        return 0;
    }
    *sink ^= (unsigned)out.len;
    CpObjectText once = {memory, out.len};
    CpText again;
    cp_text_init(&again, before, sizeof before);
    if (!cp_project_set_limit(once, CP_LIMIT_MIN_CLEARANCE, MM, &again, &error)
        || (!again.failed && (again.len != once.len
                              || memcmp(before, memory, once.len) != 0))) {
        abort();
    }
    return 0;
}

static void copy_bytes(char *to, const char *from, size_t len)
{
    for (size_t i = 0U; i < len; ++i) {
        to[i] = from[i];
    }
}

/* Collect the UUIDs of the board and of its footprints. */
static size_t collect(CpObjectText board)
{
    CpObjectWalk walk;
    size_t count = 0U;
    cp_walk_init(&walk, board);
    for (size_t step = 0U; step <= board.len && count < (size_t)MAX_EDITS; ++step) {
        CpWalkEvent event = cp_walk_next(&walk);
        if (event == CP_WALK_END || event == CP_WALK_BAD) {
            break;
        }
        if (event == CP_WALK_VALUE && walk.depth >= 3U
            && walk.names[walk.depth] == CP_NAME_UUID
            && walk.token.len == (size_t)CP_OBJECT_UUID_CAP + 1U
            && memchr(board.data + walk.token.start, '\0', walk.token.len) == NULL) {
            copy_bytes(uuids[count], board.data + walk.token.start + 1U, CP_OBJECT_UUID_CAP - 1U);
            uuids[count][CP_OBJECT_UUID_CAP - 1U] = '\0';
            count++;
        }
    }
    return count;
}

static CpBoardOp make_edit(uint64_t *state, const char *uuid)
{
    CpBoardOp edit = {.kind = CP_EDIT_MOVE};
    /* A linear congruential step. The same input gives the same edits. */
    *state = *state * UINT64_C(6364136223846793005) + UINT64_C(1442695040888963407);
    uint64_t value = *state >> 33U;
    edit.kind = (CpBoardEditKind)(value % (uint64_t)CP_EDIT_CREATE);
    edit.uuid = uuid;
    edit.absolute = (bool)((value >> 8U) % 4U == 0U);
    edit.has_center = (bool)((value >> 10U) % 2U == 0U);
    edit.point.x = (int32_t)((value >> 11U) % 100U) * MM;
    edit.angle = (int64_t)((value >> 18U) % 24U) * 15 * CP_OBJECT_DEGREE;
    edit.text = (value >> 4U) % 2U == 0U ? "B.Cu" : "";
    edit.width = (int32_t)((value >> 20U) % 4U) * MM;
    edit.drill = MM / 2;
    return edit;
}

/* Apply the batch and take it back. The bytes of the board must return. */
static void run_batch(const CpFuzzInput *input, CpBoardWorkspace *board, unsigned *sink)
{
    CpError error;
    if (cp_board_batch_apply(&batch, board, &after, &error)) {
        *sink ^= (unsigned)board->len;
        if (board->hash != batch.result || !cp_board_batch_undo(&batch, board, &error)) {
            abort();
        }
    }
    if (board->len != input->len || memcmp(before, board->data, board->len) != 0) {
        abort();
    }
}

int cp_fuzz_board_batch(const CpFuzzInput *input, unsigned *sink)
{
    CpBoardOp edits[MAX_EDITS];
    CpError error;
    CpBoardWorkspace board = {input->data, input->capacity, input->len, 0U, NULL, 0U};
    if (input->len > 0U && input->data[0] == '{') {
        return fuzz_project(input, sink);
    }
    if (input->len >= sizeof before
        || !cp_board_read(input->data, input->len, NULL, &info, &error)) {
        return 0;
    }
    copy_bytes(before, input->data, input->len);
    CpObjectText text = {input->data, input->len};
    board.hash = cp_board_hash_start();
    cp_hash_fnv1a_update(&board.hash, (const unsigned char *)input->data, input->len);
    uint64_t state = board.hash;
    size_t count = collect(text);
    for (size_t i = 0U; i < count; ++i) {
        edits[i] = make_edit(&state, uuids[i]);
    }
    cp_board_batch_init(&batch, memory, sizeof memory);
    CpBatchRequest request = {&board, board.hash, &info, edits, count, {NULL, 0U}};
    /* One refused edit refuses the batch, so each edit also runs alone. */
    for (size_t i = 0U; i <= count; ++i) {
        request.edits = i == 0U ? edits : &edits[i - 1U];
        request.edit_count = i == 0U ? count : 1U;
        bool planned = cp_board_batch_plan(&batch, &request, &error);
        *sink ^= planned ? 1U : 2U;
        if (memcmp(before, board.data, board.len) != 0) {
            abort();
        }
        if (planned) {
            run_batch(input, &board, sink);
        }
    }
    return 0;
}
