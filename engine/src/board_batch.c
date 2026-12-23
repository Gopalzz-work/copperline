#include "board_batch_part.h"
#include "platform/platform.h"
#include "text.h"

bool cp_batch_refuse(CpError *error, const char *reason, const char *message)
{
    cp_error_set(error, CP_STATUS_INPUT, "invalid_input", reason, message,
        "Nothing was changed. Correct this edit and send the complete batch again.");
    return false;
}

uint64_t cp_batch_hash(const CpBoardWorkspace *board)
{
    uint64_t hash = cp_board_hash_start();
    cp_hash_fnv1a_update(&hash, (const unsigned char *)board->data, board->len);
    return hash;
}

void cp_board_batch_init(CpBoardBatch *batch, char *memory, size_t size)
{
    batch->state = CP_BATCH_EMPTY;
    batch->base = 0U;
    batch->result = 0U;
    batch->base_len = 0U;
    batch->result_len = 0U;
    batch->count = 0U;
    batch->project_start = 0U;
    batch->project_len = 0U;
    batch->project_base[0] = '\0';
    batch->refill_needed = false;
    batch->failed_edit = SIZE_MAX;
    batch->conflict[0] = '\0';
    batch->key_count = 0U;
    batch->pads.count = 0U;
    batch->layers.copper_count = 0U;
    batch->layers.other_count = 0U;
    cp_text_init(&batch->memory, memory, size);
    for (size_t i = 0U; i < (size_t)CP_BATCH_SLOTS; ++i) {
        batch->slots[i] = 0U;
    }
}

/* A new text must be one complete list, so that no other object changes. */
static bool is_one_list(CpObjectText text)
{
    CpObjectWalk walk;
    cp_object_init(&walk, text);
    return (bool)(text.len > 0U && text.data[0] == '(' && cp_object_next(&walk) == CP_WALK_OPEN
                  && cp_object_skip(&walk) && cp_object_next(&walk) == CP_WALK_END);
}

/* Order by position. A new object comes before an object that is deleted at the
 * same position, and two new objects keep the order of their edits. */
static bool comes_after(const CpBatchPatch *left, const CpBatchPatch *right)
{
    if (left->old_start != right->old_start) {
        return (bool)(left->old_start > right->old_start);
    }
    if ((left->old_len == 0U) != (right->old_len == 0U)) {
        return (bool)(left->old_len > 0U);
    }
    return (bool)(left->edit > right->edit);
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static void sift(CpBatchPatch *patches, size_t root, size_t count)
{
    size_t parent = root;
    for (size_t child = parent * 2U + 1U; child < count; child = parent * 2U + 1U) {
        if (child + 1U < count && comes_after(&patches[child + 1U], &patches[child])) {
            child++;
        }
        if (!comes_after(&patches[child], &patches[parent])) {
            return;
        }
        CpBatchPatch other = patches[parent];
        patches[parent] = patches[child];
        patches[child] = other;
        parent = child;
    }
}

static void sort_patches(CpBatchPatch *patches, size_t count)
{
    for (size_t i = count / 2U; i > 0U; --i) {
        sift(patches, i - 1U, count);
    }
    for (size_t end = count; end > 1U; --end) {
        CpBatchPatch last = patches[end - 1U];
        patches[end - 1U] = patches[0];
        patches[0] = last;
        sift(patches, 0U, end - 1U);
    }
}

/* Complete the changed bytes: a deleted object goes with the white space before
 * it, and a new object gets a line of its own. */
static bool complete_patch(CpBatchPlanner *planner, CpBatchPatch *patch)
{
    CpText *memory = &planner->batch->memory;
    CpObjectText text = {memory->data + patch->new_text, patch->new_len};
    if (patch->action == CP_BATCH_DELETED && patch->old_len > 0U) {
        CpObjectSpan span = {patch->old_start, patch->old_start + patch->old_len};
        span = cp_object_with_space(planner->board.data, span);
        patch->old_start = span.start;
        patch->old_len = span.end - span.start;
    } else if (patch->new_len > 0U && !is_one_list(text)) {
        return cp_batch_refuse(planner->error, "edit_invalid",
                               "The new text of an object is not one complete list.");
    }
    if (patch->action == CP_BATCH_CREATED) {
        /* The memory has CR LF and a tab before each new text. */
        size_t prefix = planner->survey.crlf ? 3U : 2U;
        patch->new_text -= prefix;
        patch->new_len += prefix;
    }
    patch->old_text = memory->len;
    cp_object_add(memory, planner->board.data, patch->old_start,
                  patch->old_start + patch->old_len);
    return true;
}

/* An object that the batch created and deleted again, or that has its old text
 * again, is no change. */
static bool has_change(const CpBatchPlanner *planner, const CpBatchPatch *patch)
{
    CpObjectText old = {planner->board.data + patch->old_start, patch->old_len};
    CpObjectText new = {planner->batch->memory.data + patch->new_text, patch->new_len};
    return (bool)!cp_object_same(old, new);
}

static void drop_unchanged(CpBatchPlanner *planner)
{
    CpBoardBatch *batch = planner->batch;
    size_t kept = 0U;
    for (size_t i = 0U; i < batch->count; ++i) {
        if (has_change(planner, &batch->patches[i])) {
            batch->patches[kept] = batch->patches[i];
            kept++;
        }
    }
    batch->count = kept;
    CpObjectText project = {batch->memory.data + batch->project_start, batch->project_len};
    if (cp_object_same(project, planner->request->project)) {
        batch->project_len = 0U;
    }
    batch->refill_needed = (bool)(batch->refill_needed
                                  && (batch->count > 0U || batch->project_len > 0U));
}

/* Calculate the new positions and the hash of the result. */
static bool finish_result(CpBatchPlanner *planner)
{
    CpBoardBatch *batch = planner->batch;
    const unsigned char *board = (const unsigned char *)planner->board.data;
    size_t copied = 0U;
    size_t len = 0U;
    batch->result = cp_board_hash_start();
    for (size_t i = 0U; i < batch->count; ++i) {
        CpBatchPatch *patch = &batch->patches[i];
        if (patch->old_start < copied) {
            return cp_batch_refuse(planner->error, "edit_invalid", "Two changes overlap.");
        }
        cp_hash_fnv1a_update(&batch->result, board + copied, patch->old_start - copied);
        cp_hash_fnv1a_update(&batch->result,
            (const unsigned char *)batch->memory.data + patch->new_text, patch->new_len);
        len += patch->old_start - copied;
        patch->new_start = len;
        len += patch->new_len;
        copied = patch->old_start + patch->old_len;
        batch->changes[i].start = patch->old_start;
        batch->changes[i].old_len = patch->old_len;
        batch->changes[i].new_len = patch->new_len;
    }
    cp_hash_fnv1a_update(&batch->result, board + copied, planner->board.len - copied);
    batch->result_len = len + planner->board.len - copied;
    if (batch->result_len > (size_t)CP_BOARD_MAX_BYTES
        || batch->result_len > planner->request->board->capacity) {
        return cp_batch_refuse(planner->error, "limit_exceeded",
            "The changed board does not fit in the memory for edits. Use smaller batches.");
    }
    return true;
}

static bool finish(CpBatchPlanner *planner)
{
    CpBoardBatch *batch = planner->batch;
    if (planner->deleted && !cp_batch_leave_groups(planner)) {
        return false;
    }
    planner->edit = SIZE_MAX;
    drop_unchanged(planner);
    for (size_t i = 0U; i < batch->count; ++i) {
        if (!complete_patch(planner, &batch->patches[i])) {
            return false;
        }
    }
    if (batch->memory.failed) {
        return cp_batch_refuse(planner->error, "limit_exceeded",
            "The edits need more memory than the batch has. Use smaller batches.");
    }
    sort_patches(batch->patches, batch->count);
    return finish_result(planner);
}

static bool check_request(CpBatchPlanner *planner)
{
    const CpBatchRequest *request = planner->request;
    planner->edit = SIZE_MAX;
    if (request->info == NULL || request->info->format == NULL || request->info->read_only
        || request->info->unknown.total > 0U) {
        cp_error_set(planner->error, CP_STATUS_SCOPE, "unsupported_scope", "board_read_only",
            "Copperline can read this board format but not write it.",
            "Save a copy of the board with the supported KiCad version.");
        return false;
    }
    if (planner->batch->base != request->base) {
        cp_error_set(planner->error, CP_STATUS_INPUT, "invalid_input", "board_changed",
            "The board changed after the preview.",
            "Nothing was changed. Look at the difference and make a new preview.");
        return false;
    }
    if (request->edit_count == 0U || request->edit_count > (size_t)CP_BATCH_MAX_EDITS) {
        return cp_batch_refuse(planner->error, "invalid_batch",
            "A batch has at least one edit and at most the documented number.");
    }
    return true;
}

static bool run(CpBatchPlanner *planner)
{
    CpBoardBatch *batch = planner->batch;
    if (!check_request(planner) || !cp_batch_collect(planner)) {
        return false;
    }
    planner->edit = SIZE_MAX;
    if (!cp_batch_survey(planner)
        || !cp_object_layers_read(cp_object_part(planner->board, planner->survey.layers),
                                  &batch->layers)) {
        return cp_batch_refuse(planner->error, "object_incomplete",
                               "The board has no complete layer table and setup.");
    }
    if (!cp_batch_survey_groups(planner)) {
        return false;
    }
    for (size_t i = 0U; i < planner->request->edit_count; ++i) {
        planner->edit = i;
        if (cp_platform_interrupted()) {
            cp_error_set(planner->error, CP_STATUS_TIMEOUT, "timeout", "stopped",
                "The command was stopped before it was complete.", "Run the command again.");
            return false;
        }
        if (!cp_batch_edit(planner, &planner->request->edits[i])) {
            return false;
        }
    }
    return finish(planner);
}

bool cp_board_batch_plan(CpBoardBatch *batch, const CpBatchRequest *request, CpError *error)
{
    CpBatchPlanner planner;
    cp_board_batch_init(batch, batch->memory.data, batch->memory.cap);
    planner.batch = batch;
    planner.request = request;
    planner.board.data = request->board->data;
    planner.board.len = request->board->len;
    planner.error = error;
    planner.deleted = false;
    batch->base = cp_batch_hash(request->board);
    batch->base_len = request->board->len;
    if (request->project.data != NULL) {
        CpSha256 hash;
        cp_sha256_init(&hash);
        cp_sha256_update(&hash, request->project.data, request->project.len);
        cp_sha256_final(&hash, batch->project_base);
    }
    if (!run(&planner)) {
        batch->failed_edit = planner.edit;
        batch->count = 0U;
        batch->project_len = 0U;
        return false;
    }
    batch->state = CP_BATCH_PLANNED;
    return true;
}
