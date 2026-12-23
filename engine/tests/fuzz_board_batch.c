/* Fuzz mode "batch" of copperline-fuzz-parser. The input is a board, the text of
 * a project file when it starts with "{", a list of edits when it starts with "[",
 * or a library footprint when it starts with "(footprint". */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "../src/board_batch.h"
#include "../src/board_batch_input.h"
#include "../src/text.h"
#include "parts_fuzz.h"

CpPartsFuzz cp_fuzz_board_batch;

enum {
    MEMORY = 2097152,
    MAX_EDITS = 24,
    TARGET = 2048,
    KINDS = 12,
    MM = 1000000
};

static CpBoardBatch batch; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpBoardInfo info; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpBoardInfo after; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char memory[MEMORY]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char before[MEMORY]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char target[TARGET]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpObjectSpec specs[MAX_EDITS]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpBoardPoint points[MAX_EDITS][3]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char uuids[MAX_EDITS][CP_OBJECT_UUID_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static CpEditInput edit_input; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

/* Read a list of edits. Each accepted edit has the values that its kind needs. */
static int fuzz_edits(const CpFuzzInput *input, unsigned *sink)
{
    CpError error;
    cp_edit_input_init(&edit_input);
    if (!cp_edit_input_add(&edit_input, input->data, input->len, &error)) {
        if (error.reason[0] == '\0'
            || (edit_input.failed != edit_input.count && edit_input.failed != SIZE_MAX)) {
            abort();
        }
        return 0;
    }
    for (size_t i = 0U; i < edit_input.count; ++i) {
        const CpBoardOp *edit = &edit_input.edits[i];
        bool create = (bool)(edit->kind == CP_EDIT_CREATE);
        if (create != (bool)(edit->create != NULL)
            || (!create && edit->kind != CP_EDIT_SET_LIMIT && edit->uuid == NULL)) {
            abort();
        }
        *sink ^= (unsigned)edit->kind;
    }
    return 0;
}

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
    cp_object_init(&walk, board);
    for (size_t step = 0U; step <= board.len && count < (size_t)MAX_EDITS; ++step) {
        CpWalkEvent event = cp_object_next(&walk);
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

static CpBoardOp make_edit(uint64_t *state, size_t index)
{
    static const CpObjectName types[KINDS] = {CP_NAME_SEGMENT, CP_NAME_ARC, CP_NAME_VIA,
        CP_NAME_ZONE, CP_NAME_GR_LINE, CP_NAME_GR_RECT, CP_NAME_GR_CIRCLE, CP_NAME_GR_ARC,
        CP_NAME_GR_POLY, CP_NAME_GR_TEXT, CP_NAME_ZONE, CP_NAME_PAD};
    CpBoardOp edit = {.kind = CP_EDIT_MOVE};
    /* A linear congruential step. The same input gives the same edits. */
    *state = *state * UINT64_C(6364136223846793005) + UINT64_C(1442695040888963407);
    uint64_t value = *state >> 33U;
    edit.kind = (CpBoardEditKind)(value % ((uint64_t)CP_EDIT_CREATE + 1U));
    edit.uuid = uuids[index];
    edit.absolute = (bool)((value >> 8U) % 4U == 0U);
    edit.has_center = (bool)((value >> 10U) % 2U == 0U);
    edit.point.x = (int32_t)((value >> 11U) % 100U) * MM;
    edit.angle = (int64_t)((value >> 18U) % 24U) * 15 * CP_OBJECT_DEGREE;
    edit.text = (value >> 4U) % 2U == 0U ? "B.Cu" : "";
    edit.width = (int32_t)((value >> 20U) % 4U) * MM;
    edit.drill = MM / 2;
    for (size_t i = 0U; i < 3U; ++i) {
        points[index][i].x = (int32_t)((value >> (3U * i)) % 16U) * MM;
        points[index][i].y = (int32_t)((value >> (3U * i + 9U)) % 16U) * MM;
    }
    edit.points = points[index];
    edit.point_count = 2U + (size_t)((value >> 5U) % 2U);
    CpObjectSpec spec = {.type = types[(value >> 6U) % (uint64_t)KINDS], .net = ""};
    spec.points = points[index];
    spec.point_count = spec.type == CP_NAME_VIA || spec.type == CP_NAME_GR_TEXT
        ? 1U : edit.point_count;
    spec.layer = "F.Cu";
    spec.last_layer = (value >> 12U) % 2U == 0U ? "B.Cu" : NULL;
    spec.width = MM / 4;
    spec.size = MM;
    spec.drill = MM / 2;
    spec.min_thickness = MM / 4;
    spec.thermal_gap = MM / 2;
    spec.thermal_bridge = MM / 2;
    spec.keepout = (unsigned)((value >> 13U) % 4U);
    spec.text = "a\"b";
    specs[index] = spec;
    edit.create = &specs[index];
    return edit;
}

/* Apply the batch and take it back. The bytes of the board must return. */
static void run_batch(size_t len, CpBoardWorkspace *board, unsigned *sink)
{
    CpError error;
    if (cp_board_batch_apply(&batch, board, &after, &error)) {
        *sink ^= (unsigned)board->len;
        if (board->hash != batch.result || !cp_board_batch_undo(&batch, board, &error)) {
            abort();
        }
    }
    if (board->len != len || memcmp(before, board->data, board->len) != 0) {
        abort();
    }
}

/* Put the library footprint on a small board, on each side. */
static int fuzz_library(const CpFuzzInput *input, unsigned *sink)
{
    static const char small[] = "(kicad_pcb (version 20260206) (generator \"pcbnew\")"
        " (generator_version \"10.0\") (general (thickness 1.6)) (paper \"A4\")"
        " (layers (0 \"F.Cu\" signal) (4 \"In1.Cu\" signal) (2 \"B.Cu\" signal) (1 \"F.Mask\" user)"
        " (3 \"B.Mask\" user) (5 \"F.SilkS\" user) (7 \"B.SilkS\" user)) (setup)"
        " (footprint \"a:b\" (layer \"F.Cu\") (uuid \"99999999-0000-4000-8000-000000000001\")"
        " (at 9 9 90) (property \"Reference\" \"R1\" (at 0 0 90) (layer \"F.SilkS\")"
        " (effects (font (size 1 1) (thickness 0.1)))) (attr smd)"
        " (pad \"1\" smd rect (at 0 0 90) (size 1 1) (layers \"F.Cu\") (net \"A\"))))";
    CpError error;
    CpBoardOp edits[3];
    CpBoardWorkspace board = {target, sizeof target - 1U, sizeof small - 1U, 0U, NULL, 0U};
    copy_bytes(target, small, sizeof small);
    copy_bytes(before, small, sizeof small);
    if (!cp_board_read(board.data, board.len, NULL, &info, &error)) {
        abort();
    }
    board.hash = cp_board_hash_start();
    cp_hash_fnv1a_update(&board.hash, (const unsigned char *)small, board.len);
    for (size_t i = 0U; i < 3U; ++i) {
        CpBoardOp edit = {.kind = CP_EDIT_REPLACE_FOOTPRINT, .text = "c:d",
                          .uuid = "99999999-0000-4000-8000-000000000001"};
        edit.library.data = input->data;
        edit.library.len = input->len;
        edits[i] = edit;
    }
    edits[1].kind = CP_EDIT_FLIP;
    cp_board_batch_init(&batch, memory, sizeof memory);
    /* The first round has one replacement. The second one also flips it and replaces it again. */
    CpBatchRequest request = {&board, board.hash, &info, edits, 1U, {NULL, 0U}};
    for (size_t round = 0U; round < 2U; ++round) {
        bool planned = cp_board_batch_plan(&batch, &request, &error);
        *sink ^= planned ? 4U : 8U;
        if (planned) {
            run_batch(sizeof small - 1U, &board, sink);
        }
        request.edit_count = 3U;
    }
    return 0;
}

int cp_fuzz_board_batch(const CpFuzzInput *input, unsigned *sink)
{
    CpBoardOp edits[MAX_EDITS];
    CpError error;
    CpBoardWorkspace board = {input->data, input->capacity, input->len, 0U, NULL, 0U};
    if (input->len > 0U && input->data[0] == '{') {
        return fuzz_project(input, sink);
    }
    if (input->len > 0U && input->data[0] == '[') {
        return fuzz_edits(input, sink);
    }
    if (input->len > 10U && strncmp(input->data, "(footprint", 10U) == 0) {
        return fuzz_library(input, sink);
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
        edits[i] = make_edit(&state, i);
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
            run_batch(input->len, &board, sink);
        }
    }
    return 0;
}
