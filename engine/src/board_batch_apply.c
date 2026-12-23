#include "board_batch_part.h"
#include "text.h"

/* One change as the exchange sees it: the bytes to remove and to write. */
typedef struct {
    size_t from;
    size_t from_len;
    size_t to;
    size_t to_len;
    size_t text;
} Exchange;

static Exchange exchange_of(const CpBatchPatch *patch, bool undo)
{
    Exchange change = {patch->old_start, patch->old_len, patch->new_start, patch->new_len,
                       patch->new_text};
    if (undo) {
        change.from = patch->new_start;
        change.from_len = patch->new_len;
        change.to = patch->old_start;
        change.to_len = patch->old_len;
        change.text = patch->old_text;
    }
    return change;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static void move_bytes(char *data, size_t from, size_t to, size_t len)
{
    if (to < from) {
        for (size_t i = 0U; i < len; ++i) {
            data[to + i] = data[from + i];
        }
    } else if (to > from) {
        for (size_t i = len; i > 0U; --i) {
            data[to + i - 1U] = data[from + i - 1U];
        }
    }
}

/* Move the bytes after a change to their new place. down selects the parts that
 * move to the start of the file. */
static void move_gap(const CpBoardBatch *batch, CpBoardWorkspace *board, size_t index,
                     bool undo, bool down)
{
    size_t end = undo ? batch->result_len : batch->base_len;
    if (index + 1U < batch->count) {
        end = exchange_of(&batch->patches[index + 1U], undo).from;
    }
    Exchange change = exchange_of(&batch->patches[index], undo);
    size_t from = change.from + change.from_len;
    size_t to = change.to + change.to_len;
    if ((to < from) == down) {
        move_bytes(board->data, from, to, end - from);
    }
}

/* Replace the changed bytes. First the parts that move to the start, from the
 * first one. Then the parts that move to the end, from the last one. In this
 * order no part covers bytes that another part still needs. */
static void exchange(const CpBoardBatch *batch, CpBoardWorkspace *board, bool undo)
{
    for (size_t i = 0U; i < batch->count; ++i) {
        move_gap(batch, board, i, undo, true);
    }
    for (size_t i = batch->count; i > 0U; --i) {
        move_gap(batch, board, i - 1U, undo, false);
    }
    for (size_t i = 0U; i < batch->count; ++i) {
        Exchange change = exchange_of(&batch->patches[i], undo);
        for (size_t k = 0U; k < change.to_len; ++k) {
            board->data[change.to + k] = batch->memory.data[change.text + k];
        }
    }
    board->len = undo ? batch->base_len : batch->result_len;
    board->hash = cp_batch_hash(board);
}

static bool fail(CpError *error, const char *reason, const char *message)
{
    cp_error_set(error, CP_STATUS_INTERNAL, "internal", reason, message,
        "Do not save this board. Open the file again.");
    return false;
}

static bool changed(CpError *error)
{
    cp_error_set(error, CP_STATUS_INPUT, "invalid_input", "board_changed",
        "The board is not the revision that the batch was made for.",
        "Nothing was changed. Look at the difference and make a new preview.");
    return false;
}

bool cp_board_batch_apply(CpBoardBatch *batch, CpBoardWorkspace *workspace,
                          CpBoardInfo *after, CpError *error)
{
    if (batch->state != CP_BATCH_PLANNED) {
        return cp_batch_refuse(error, "batch_not_planned",
                               "The batch has no complete preview.");
    }
    if (workspace->len != batch->base_len || cp_batch_hash(workspace) != batch->base) {
        return changed(error);
    }
    if (batch->result_len > workspace->capacity) {
        return cp_batch_refuse(error, "limit_exceeded",
            "The changed board does not fit in the memory for edits. Use smaller batches.");
    }
    exchange(batch, workspace, false);
    bool exact = (bool)(workspace->hash == batch->result);
    if (exact && cp_board_read(workspace->data, workspace->len, NULL, after, error)) {
        batch->state = CP_BATCH_APPLIED;
        return true;
    }
    exchange(batch, workspace, true);
    if (workspace->hash != batch->base) {
        batch->state = CP_BATCH_EMPTY;
        return fail(error, "undo_failed", "The old bytes of the board did not return.");
    }
    if (!exact) {
        return fail(error, "result_mismatch", "The result is not equal to its preview.");
    }
    return cp_batch_refuse(error, "edit_invalid",
        "The changed board is not valid in the KiCad format, so all edits were taken back.");
}

bool cp_board_batch_undo(CpBoardBatch *batch, CpBoardWorkspace *workspace, CpError *error)
{
    if (batch->state != CP_BATCH_APPLIED) {
        return cp_batch_refuse(error, "batch_not_applied", "The batch is not applied.");
    }
    if (workspace->len != batch->result_len || cp_batch_hash(workspace) != batch->result
        || batch->base_len > workspace->capacity) {
        return changed(error);
    }
    exchange(batch, workspace, true);
    if (workspace->hash != batch->base) {
        batch->state = CP_BATCH_EMPTY;
        return fail(error, "undo_failed", "The old bytes of the board did not return.");
    }
    batch->state = CP_BATCH_PLANNED;
    return true;
}

CpBoardChange cp_board_batch_range(const CpBoardBatch *batch)
{
    CpBoardChange range = {0U, 0U, 0U};
    if (batch->count > 0U) {
        const CpBatchPatch *first = &batch->patches[0];
        const CpBatchPatch *last = &batch->patches[batch->count - 1U];
        range.start = first->old_start;
        range.old_len = last->old_start + last->old_len - first->old_start;
        range.new_len = last->new_start + last->new_len - first->new_start;
    }
    return range;
}
