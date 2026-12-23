/* Unit tests for batches of board edits.
 * Usage: copperline-board-batch-tests <boards-directory> <work-directory> */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../src/board_batch.h"
#include "../src/board_batch_part.h"
#include "../src/board_copy.h"
#include "../src/cp_limits.h"
#include "../src/platform/platform.h"
#include "../src/text.h"

enum {
    BOARD_CAP = 4194304,
    MEMORY_CAP = 8388608,
    MAX_OBJECTS = 256,
    MM = 1000000
};

#define DEG CP_OBJECT_DEGREE
#define FIX "c0b0a1d0-0000-4000-8000-0000000000"
#define TRACK "11111111-aaaa-4aaa-8aaa-000000000001"
#define NEW "99999999-0000-4000-8000-0000000000"

static int failures = 0;
static char board_text[BOARD_CAP];
static char before[BOARD_CAP];
static char expected[BOARD_CAP];
static char memory[MEMORY_CAP];
static CpBoardBatch batch;
static CpBoardWorkspace board;
static CpBoardInfo info;
static CpBoardInfo after;
static CpBoardDigest old_digest;
static CpBoardDigest new_digest;
static CpError error;
static const char *project_text;

static void check(bool ok, const char *label)
{
    if (!ok) {
        failures++;
        printf("FAIL %s (reason %s: %s %s)\n", label, error.reason, error.message,
               batch.conflict);
    }
}

static uint64_t hash_of(const char *data, size_t len)
{
    uint64_t hash = cp_board_hash_start();
    cp_hash_fnv1a_update(&hash, (const unsigned char *)data, len);
    return hash;
}

/* Take the text in the buffer as the open board. */
static bool open_text(size_t len)
{
    board.data = board_text;
    board.capacity = sizeof board_text - 1U;
    board.len = len;
    board_text[len] = '\0';
    board.hash = hash_of(board_text, len);
    board.index = NULL;
    board.index_size = 0U;
    cp_error_clear(&error);
    bool ok = cp_board_read(board.data, board.len, NULL, &info, &error);
    check(ok, "the test board is valid");
    return ok;
}

static bool open_file(const char *directory, const char *name)
{
    char path[CP_PATH_CAP];
    (void)snprintf(path, sizeof path, "%s/%s", directory, name);
    FILE *file = fopen(path, "rb");
    size_t len = file == NULL ? 0U : fread(board_text, 1U, sizeof board_text - 1U, file);
    if (file == NULL || fclose(file) != 0 || len == 0U) {
        printf("FAIL cannot read %s\n", path);
        failures++;
        return false;
    }
    return open_text(len);
}

/* A small board with two copper layers and these objects. */
static bool open_body(const char *setup, const char *body)
{
    int len = snprintf(board_text, sizeof board_text,
        "(kicad_pcb\n\t(version 20260206)\n\t(generator \"pcbnew\")\n"
        "\t(generator_version \"10.0\")\n\t(general\n\t\t(thickness 1.6)\n\t)\n"
        "\t(paper \"A4\")\n\t(layers\n\t\t(0 \"F.Cu\" signal)\n\t\t(2 \"B.Cu\" signal)\n"
        "\t\t(5 \"F.SilkS\" user)\n\t\t(7 \"B.SilkS\" user)\n\t\t(1 \"F.Mask\" user)\n"
        "\t\t(3 \"B.Mask\" user)\n\t\t(25 \"Edge.Cuts\" user)\n\t)\n"
        "\t(setup%s\n\t)\n%s\t(embedded_fonts no)\n)\n", setup, body);
    return open_text(len > 0 ? (size_t)len : 0U);
}

/* Plan the edits. A plan never changes the board. */
static bool plan(const CpBoardOp *edits, size_t count)
{
    CpBatchRequest request = {&board, board.hash, &info, edits, count, {NULL, 0U}};
    if (project_text != NULL) {
        request.project.data = project_text;
        request.project.len = strlen(project_text);
    }
    memcpy(before, board.data, board.len + 1U);
    cp_error_clear(&error);
    bool ok = cp_board_batch_plan(&batch, &request, &error);
    check(memcmp(before, board.data, board.len + 1U) == 0, "a preview changes no byte");
    return ok;
}

/* The bytes outside the listed changes are equal, and each change is where the
 * batch says. */
static void check_outside(void)
{
    size_t old_at = 0U;
    size_t new_at = 0U;
    bool same = true;
    for (size_t i = 0U; i < batch.count; ++i) {
        const CpBatchPatch *patch = &batch.patches[i];
        const CpBoardChange *change = &batch.changes[i];
        size_t len = patch->old_start - old_at;
        same = (bool)(same && patch->new_start == new_at + len
            && memcmp(before + old_at, board.data + new_at, len) == 0
            && change->start == patch->old_start && change->old_len == patch->old_len
            && change->new_len == patch->new_len);
        old_at = patch->old_start + patch->old_len;
        new_at = patch->new_start + patch->new_len;
    }
    same = (bool)(same && batch.base_len - old_at == board.len - new_at
        && memcmp(before + old_at, board.data + new_at, batch.base_len - old_at) == 0);
    check(same, "only the listed changes differ");
    CpBoardChange range = cp_board_batch_range(&batch);
    check(batch.count == 0U || (range.start == batch.patches[0].old_start
        && range.old_len - range.new_len == batch.base_len - board.len),
        "the range covers every change");
}

static bool apply(const CpBoardOp *edits, size_t count, const char *label)
{
    bool ok = (bool)(plan(edits, count)
                     && cp_board_batch_apply(&batch, &board, &after, &error));
    check(ok, label);
    if (ok) {
        board.data[board.len] = '\0';
        check_outside();
        check(board.hash == batch.result && hash_of(board.data, board.len) == board.hash,
              "the hash of the result");
    }
    return ok;
}

static void undo(void)
{
    bool ok = cp_board_batch_undo(&batch, &board, &error);
    board.data[board.len] = '\0';
    check(ok && board.len == batch.base_len && memcmp(before, board.data, board.len) == 0
              && board.hash == batch.base,
          "undo returns the exact bytes");
}

static bool refused(const CpBoardOp *edits, size_t count, const char *reason, size_t edit)
{
    bool ok = plan(edits, count);
    bool right = (bool)(!ok && cp_text_is(error.reason, reason) && batch.failed_edit == edit
                        && batch.count == 0U && batch.state == CP_BATCH_EMPTY);
    if (!right) {
        printf("FAIL expected the refusal %s\n", reason);
    }
    check(right, "the batch is refused");
    check(!cp_board_batch_apply(&batch, &board, &after, &error)
              && cp_text_is(error.reason, "batch_not_planned"),
          "a refused batch cannot be applied");
    return right;
}

static bool has(const char *text)
{
    return (bool)(strstr(board.data, text) != NULL);
}

/* The result must be the old board with one text replaced one time. */
static void check_replaced(const char *old, const char *new, const char *label)
{
    const char *place = strstr(before, old);
    size_t start = place == NULL ? 0U : (size_t)(place - before);
    (void)snprintf(expected, sizeof expected, "%.*s%s%s", (int)start, before, new,
                   before + start + strlen(old));
    check(place != NULL && strcmp(expected, board.data) == 0, label);
}

static CpBoardOp edit_of(CpBoardEditKind kind, const char *uuid)
{
    CpBoardOp edit;
    memset(&edit, 0, sizeof edit);
    edit.kind = kind;
    edit.uuid = uuid;
    return edit;
}

static CpBoardOp move_by(const char *uuid, int32_t x, int32_t y)
{
    CpBoardOp edit = edit_of(CP_EDIT_MOVE, uuid);
    edit.point.x = x;
    edit.point.y = y;
    return edit;
}

static CpBoardOp turn_by(const char *uuid, int64_t angle)
{
    CpBoardOp edit = edit_of(CP_EDIT_ROTATE, uuid);
    edit.angle = angle;
    edit.has_center = true;
    return edit;
}

static CpBoardOp text_edit(CpBoardEditKind kind, const char *uuid, const char *text)
{
    CpBoardOp edit = edit_of(kind, uuid);
    edit.text = text;
    return edit;
}

static CpBoardOp size_edit(CpBoardEditKind kind, const char *uuid, int32_t width,
                           int32_t drill)
{
    CpBoardOp edit = edit_of(kind, uuid);
    edit.width = width;
    edit.drill = drill;
    return edit;
}

/* One edit of one track changes only the bytes of its value (C3, B7). */
static void test_track(const char *boards)
{
    if (!open_file(boards, "all-objects.kicad_pcb")) {
        return;
    }
    CpBoardOp edits[3] = {edit_of(CP_EDIT_UNLOCK, TRACK),
                          size_edit(CP_EDIT_SET_WIDTH, TRACK, 330000, 0),
                          edit_of(CP_EDIT_LOCK, TRACK)};
    if (apply(edits, 3U, "set the width of a locked track")) {
        const char *uuid = strstr(before, "(uuid \"" TRACK "\")");
        const char *start = uuid;
        while (start > before && strncmp(start, "(width ", 7U) != 0) {
            start--;
        }
        size_t at = (size_t)(start - before) + 7U;
        size_t old_len = strcspn(start + 7U, ")");
        check(batch.count == 1U && batch.patches[0].action == CP_BATCH_CHANGED
                  && batch.patches[0].type == CP_NAME_SEGMENT
                  && strcmp(batch.patches[0].uuid, TRACK) == 0,
              "the change names the track");
        check(memcmp(before, board.data, at) == 0
                  && strncmp(board.data + at, "0.33)", 5U) == 0
                  && strcmp(board.data + at + 4U, before + at + old_len) == 0,
              "only the width of the track changed");
        undo();
        check(cp_board_batch_apply(&batch, &board, &after, &error), "apply again after undo");
        undo();
    }
    CpBoardOp move = move_by(TRACK, MM, 0);
    (void)refused(&move, 1U, "object_locked", 0U);
    check(refused(&move, 1U, "object_locked", 0U)
              && strcmp(batch.conflict, "segment " TRACK) == 0,
          "the refusal names the locked track");
}

typedef struct {
    char uuid[CP_OBJECT_UUID_CAP];
    CpObjectName type;
} Listed;

static Listed objects[MAX_OBJECTS];
static size_t object_count;

/* List each object at the top of the board with its UUID. */
static void list_objects(void)
{
    CpObjectText text = {board.data, board.len};
    CpObjectWalk walk;
    CpObjectSpan value;
    object_count = 0U;
    cp_object_init(&walk, text);
    for (size_t step = 0U; step <= text.len; ++step) {
        CpWalkEvent event = cp_object_next(&walk);
        if (event == CP_WALK_END || event == CP_WALK_BAD) {
            break;
        }
        if (event != CP_WALK_OPEN || walk.depth != 2U) {
            continue;
        }
        CpObjectSpan span = {walk.token.start, 0U};
        if (!cp_object_skip(&walk)) {
            break;
        }
        span.end = walk.token.start + 1U;
        CpObjectText object = cp_object_part(text, span);
        if (object_count < (size_t)MAX_OBJECTS
            && cp_object_child_value(object, CP_NAME_UUID, 0U, &value)
            && value.end - value.start == (size_t)CP_OBJECT_UUID_CAP + 1U) {
            Listed *item = &objects[object_count];
            memcpy(item->uuid, object.data + value.start + 1U, CP_OBJECT_UUID_CAP - 1U);
            item->uuid[CP_OBJECT_UUID_CAP - 1U] = '\0';
            item->type = cp_object_type(object);
            object_count++;
        }
    }
}

static bool is_group(CpObjectName type)
{
    return type == CP_NAME_GROUP || type == CP_NAME_GENERATED;
}

/* Unlock every object and group, so that the other edits are possible. A member
 * can be unlocked only after its group. */
static void unlock_all(void)
{
    static CpBoardOp edits[MAX_OBJECTS];
    size_t count = 0U;
    list_objects();
    for (size_t i = 0U; i < 2U * object_count; ++i) {
        const Listed *object = &objects[i % object_count];
        CpObjectName type = object->type;
        if (type != CP_NAME_TARGET && type != CP_NAME_POINT
            && is_group(type) == (i < object_count)) {
            edits[count] = edit_of(CP_EDIT_UNLOCK, object->uuid);
            count++;
        }
    }
    (void)apply(edits, count, "unlock every object");
}

/* A type that Copperline refuses to change in this way. With the end of a UUID
 * it is one object only. */
typedef struct {
    CpObjectName type;
    CpBoardEditKind kind;
    const char *uuid;
    const char *reason;
} Refusal;

static const char *refusal_of(const Listed *object, CpBoardEditKind kind)
{
    static const Refusal refusals[] = {
        {CP_NAME_TARGET, CP_EDIT_FLIP, "", "edit_unsupported"},
        {CP_NAME_TARGET, CP_EDIT_LOCK, "", "edit_unsupported"},
        {CP_NAME_POINT, CP_EDIT_FLIP, "", "edit_unsupported"},
        {CP_NAME_POINT, CP_EDIT_LOCK, "", "edit_unsupported"},
        {CP_NAME_BARCODE, CP_EDIT_FLIP, "", "edit_unsupported"},
        {CP_NAME_TABLE, CP_EDIT_ROTATE, "", "edit_unsupported"},
        {CP_NAME_TABLE, CP_EDIT_FLIP, "", "edit_unsupported"},
        {CP_NAME_IMAGE, CP_EDIT_ROTATE, "", "edit_unsupported"},
        {CP_NAME_IMAGE, CP_EDIT_FLIP, "", "edit_unsupported"},
        {CP_NAME_DIMENSION, CP_EDIT_ROTATE, "", "edit_unsupported"},
        {CP_NAME_DIMENSION, CP_EDIT_FLIP, "", "edit_unsupported"},
        {CP_NAME_GROUP, CP_EDIT_MOVE, "", "edit_unsupported"},
        {CP_NAME_GROUP, CP_EDIT_ROTATE, "", "edit_unsupported"},
        {CP_NAME_GROUP, CP_EDIT_FLIP, "", "edit_unsupported"},
        {CP_NAME_GROUP, CP_EDIT_DELETE, "", "edit_unsupported"},
        {CP_NAME_GENERATED, CP_EDIT_MOVE, "", "edit_unsupported"},
        {CP_NAME_GENERATED, CP_EDIT_ROTATE, "", "edit_unsupported"},
        {CP_NAME_GENERATED, CP_EDIT_FLIP, "", "edit_unsupported"},
        {CP_NAME_GENERATED, CP_EDIT_DELETE, "", "edit_unsupported"},
        /* An image, a dimension and a table are in this footprint. */
        {CP_NAME_FOOTPRINT, CP_EDIT_ROTATE, FIX "08", "edit_unsupported"},
        {CP_NAME_FOOTPRINT, CP_EDIT_FLIP, FIX "08", "edit_unsupported"},
        /* It also has locked parts. */
        {CP_NAME_FOOTPRINT, CP_EDIT_DELETE, FIX "08", "object_locked"},
        /* A back drill, and two pad stacks. */
        {CP_NAME_VIA, CP_EDIT_FLIP, FIX "74", "edit_unsupported"},
        {CP_NAME_VIA, CP_EDIT_FLIP, FIX "78", "edit_unsupported"},
        {CP_NAME_VIA, CP_EDIT_FLIP, FIX "79", "edit_unsupported"},
        /* This track belongs to a tuning pattern. */
        {CP_NAME_SEGMENT, CP_EDIT_MOVE, FIX "04", "object_in_pattern"},
        {CP_NAME_SEGMENT, CP_EDIT_ROTATE, FIX "04", "object_in_pattern"},
        {CP_NAME_SEGMENT, CP_EDIT_FLIP, FIX "04", "object_in_pattern"},
        {CP_NAME_SEGMENT, CP_EDIT_DELETE, FIX "04", "object_in_pattern"}
    };
    for (size_t i = 0U; i < sizeof refusals / sizeof refusals[0]; ++i) {
        if (refusals[i].type == object->type && refusals[i].kind == kind
            && (refusals[i].uuid[0] == '\0' || strcmp(refusals[i].uuid, object->uuid) == 0)) {
            return refusals[i].reason;
        }
    }
    return NULL;
}

/* Every object of KiCad 10 can be changed, deleted and restored (L7). */
static void test_every_object(const char *boards)
{
    static const CpBoardEditKind kinds[] = {CP_EDIT_MOVE, CP_EDIT_ROTATE, CP_EDIT_FLIP,
                                            CP_EDIT_LOCK, CP_EDIT_DELETE};
    if (!open_file(boards, "all-objects.kicad_pcb")) {
        return;
    }
    unlock_all();
    check(object_count >= 50U, "the test board has its objects");
    for (size_t i = 0U; i < object_count; ++i) {
        for (size_t k = 0U; k < sizeof kinds / sizeof kinds[0]; ++k) {
            const char *reason = refusal_of(&objects[i], kinds[k]);
            CpBoardOp edit = edit_of(kinds[k], objects[i].uuid);
            edit.has_center = true;
            edit.center.x = 100 * MM;
            edit.point.x = 1234567;
            edit.point.y = -MM;
            edit.angle = 90 * DEG;
            if (reason != NULL) {
                (void)refused(&edit, 1U, reason, 0U);
            } else if (apply(&edit, 1U, objects[i].uuid)) {
                check(batch.count >= 1U, "the edit changed the object");
                undo();
            }
        }
    }
}

/* The batch gives the first text again. A text with an outline font loses the
 * stored outlines of its letters in a turn or flip, and nothing else. */
static bool returns(const CpBoardOp *edits, size_t count, const char *uuid)
{
    if (!plan(edits, count)) {
        return false;
    }
    if (strcmp(uuid, FIX "58") != 0 && strcmp(uuid, FIX "5a") != 0) {
        return batch.result == batch.base;
    }
    const CpBatchPatch *patch = &batch.patches[0];
    const char *old = board.data + patch->old_start;
    const char *cache = strstr(old, "\n\t\t(render_cache");
    size_t head = cache == NULL ? 0U : (size_t)(cache - old);
    const char *new = batch.memory.data + patch->new_text;
    return batch.count == 1U && head > 0U && head < patch->new_len && patch->new_len < patch->old_len
        && memcmp(new, old, head) == 0
        && memcmp(new + head, old + patch->old_len - (patch->new_len - head),
                  patch->new_len - head) == 0
        && strncmp(new + head, "\n\t\t(render_cache", 16U) != 0;
}

/* A quarter turn four times, two flips, and a move there and back give the first
 * text again, except for the forms that KiCad normalizes. */
static void test_return(const char *boards)
{
    size_t compared = 0U;
    if (!open_file(boards, "all-objects.kicad_pcb")) {
        return;
    }
    unlock_all();
    for (size_t i = 0U; i < object_count; ++i) {
        const char *uuid = objects[i].uuid;
        CpBoardOp moves[2] = {move_by(uuid, 7 * MM + 13, -5), move_by(uuid, -7 * MM - 13, 5)};
        CpBoardOp turns[4] = {turn_by(uuid, 90 * DEG), turn_by(uuid, 90 * DEG),
                              turn_by(uuid, 90 * DEG), turn_by(uuid, 90 * DEG)};
        CpBoardOp flips[2] = {edit_of(CP_EDIT_FLIP, uuid), edit_of(CP_EDIT_FLIP, uuid)};
        flips[0].has_center = true;
        flips[1].has_center = true;
        if (refusal_of(&objects[i], CP_EDIT_MOVE) == NULL) {
            check(plan(moves, 2U) && batch.result == batch.base, uuid);
            compared++;
        }
        if (refusal_of(&objects[i], CP_EDIT_ROTATE) == NULL) {
            check(returns(turns, 4U, uuid), uuid);
            compared++;
        }
        if (refusal_of(&objects[i], CP_EDIT_FLIP) == NULL) {
            check(returns(flips, 2U, uuid), uuid);
            compared++;
        }
    }
    check(compared >= 100U, "the return test compared the objects");
}

static CpObjectSpec spec_of(CpObjectName type, const char *uuid, const CpBoardPoint *points,
                            size_t count, const char *layer)
{
    CpObjectSpec spec;
    memset(&spec, 0, sizeof spec);
    spec.type = type;
    spec.uuid = uuid;
    spec.points = points;
    spec.point_count = count;
    spec.layer = layer;
    spec.net = "";
    spec.width = 200000;
    return spec;
}

enum { NEW_OBJECTS = 11 };

static CpBoardPoint corners[4] = {{10 * MM, 10 * MM}, {30 * MM, 12 * MM},
                                  {28 * MM, 30 * MM}, {11 * MM, 29 * MM}};
static CpObjectSpec specs[NEW_OBJECTS];
static CpBoardOp creates[NEW_OBJECTS];

/* One new object of each type that Copperline can make. */
static void make_specs(void)
{
    static const char *const uuids[NEW_OBJECTS] = {NEW "01", NEW "02", NEW "03", NEW "04",
        NEW "05", NEW "06", NEW "07", NEW "08", NEW "09", NEW "10", NEW "11"};
    specs[0] = spec_of(CP_NAME_SEGMENT, uuids[0], corners, 2U, "F.Cu");
    specs[1] = spec_of(CP_NAME_ARC, uuids[1], corners, 3U, "B.Cu");
    specs[2] = spec_of(CP_NAME_VIA, uuids[2], corners, 1U, NULL);
    specs[2].size = 600000;
    specs[2].drill = 300000;
    specs[3] = spec_of(CP_NAME_ZONE, uuids[3], corners, 4U, "F.Cu");
    specs[3].last_layer = "B.Cu";
    specs[3].name = "power";
    specs[3].clearance = 200000;
    specs[3].min_thickness = 250000;
    specs[3].thermal_gap = 300000;
    specs[3].thermal_bridge = 400000;
    specs[3].priority = 2U;
    specs[4] = spec_of(CP_NAME_ZONE, uuids[4], corners, 3U, "F.Cu");
    specs[4].min_thickness = 250000;
    specs[4].thermal_gap = 300000;
    specs[4].thermal_bridge = 400000;
    specs[4].keepout = 3U;
    specs[5] = spec_of(CP_NAME_GR_LINE, uuids[5], corners, 2U, "Edge.Cuts");
    specs[6] = spec_of(CP_NAME_GR_RECT, uuids[6], corners, 2U, "F.SilkS");
    specs[7] = spec_of(CP_NAME_GR_CIRCLE, uuids[7], corners, 2U, "F.SilkS");
    specs[8] = spec_of(CP_NAME_GR_ARC, uuids[8], corners, 3U, "B.SilkS");
    specs[9] = spec_of(CP_NAME_GR_POLY, uuids[9], corners, 4U, "F.Cu");
    specs[9].filled = true;
    specs[10] = spec_of(CP_NAME_GR_TEXT, uuids[10], corners, 1U, "F.SilkS");
    specs[10].text = "Netz \"5V\" \\ \xc3\xa9";
    specs[10].size = MM;
    specs[10].width = 150000;
    for (size_t i = 0U; i < (size_t)NEW_OBJECTS; ++i) {
        creates[i] = edit_of(CP_EDIT_CREATE, NULL);
        creates[i].create = &specs[i];
    }
}

/* Create each type on an empty board and on a full board. Then change it, delete
 * it and restore it. */
static void test_create(const char *boards, bool empty)
{
    if (empty ? !open_body("", "") : !open_file(boards, "all-objects.kicad_pcb")) {
        return;
    }
    make_specs();
    size_t original = board.len;
    if (!apply(creates, (size_t)NEW_OBJECTS, "create one object of each type")) {
        return;
    }
    check(batch.count == (size_t)NEW_OBJECTS, "each new object is one change");
    check(has("\t(segment\n\t\t(start 10 10)\n\t\t(end 30 12)\n\t\t(width 0.2)\n\t\t(layer \"F.Cu\")\n"
              "\t\t(net \"\")\n\t\t(uuid \"" NEW "01\")\n\t)\n"), "a new track");
    check(has("(gr_text \"Netz \\\"5V\\\" \\\\ \xc3\xa9\""), "the text of a new label");
    (void)strcpy(expected, board.data);
    size_t created = board.len;
    info = after;
    CpBoardOp second = creates[0];
    (void)refused(&second, 1U, "invalid_uuid", 0U);
    for (size_t i = 0U; i < (size_t)NEW_OBJECTS; ++i) {
        CpBoardOp both[2] = {move_by(specs[i].uuid, MM, MM), turn_by(specs[i].uuid, 30 * DEG)};
        CpBoardOp gone = edit_of(CP_EDIT_DELETE, specs[i].uuid);
        if (apply(both, 2U, "change a new object")) {
            undo();
        }
        if (apply(&gone, 1U, "delete a new object")) {
            check(!has(specs[i].uuid), "the object is gone");
            undo();
        }
    }
    CpBoardOp all[NEW_OBJECTS];
    for (size_t i = 0U; i < (size_t)NEW_OBJECTS; ++i) {
        all[i] = edit_of(CP_EDIT_DELETE, specs[i].uuid);
    }
    if (apply(all, (size_t)NEW_OBJECTS, "delete all new objects")) {
        check(board.len == original, "the board has its length from before");
        undo();
        check(board.len == created && strcmp(expected, board.data) == 0,
              "undo restores all deleted objects");
    }
}

/* An edit of an object from the same batch, and an object without a UUID. */
static void test_chain(void)
{
    if (!open_body("", "")) {
        return;
    }
    make_specs();
    CpBoardOp edits[4] = {creates[0], move_by(specs[0].uuid, MM, 0),
                          edit_of(CP_EDIT_LOCK, specs[0].uuid),
                          edit_of(CP_EDIT_DELETE, specs[0].uuid)};
    if (apply(edits, 3U, "change an object that the batch made")) {
        check(batch.count == 1U && batch.patches[0].action == CP_BATCH_CREATED
                  && has("(start 11 10)") && has("(locked yes)"), "one new object");
        undo();
    }
    (void)refused(edits, 4U, "object_locked", 3U);
    edits[2] = edits[3];
    check(plan(edits, 3U) && batch.count == 0U && batch.result == batch.base,
          "an object that is made and deleted is no change");
    edits[3] = move_by(specs[0].uuid, MM, 0);
    (void)refused(edits, 4U, "object_not_found", 3U);
    CpBoardOp twice[2] = {creates[0], creates[0]};
    (void)refused(twice, 2U, "invalid_uuid", 1U);
    specs[0].uuid = NULL;
    char first[CP_OBJECT_UUID_CAP];
    if (apply(twice, 2U, "make two objects without a UUID")) {
        (void)strcpy(first, batch.patches[0].uuid);
        check(strcmp(first, batch.patches[1].uuid) != 0 && first[14] == '8',
              "the new objects have different UUIDs");
        undo();
        check(apply(twice, 2U, "make the objects again")
                  && strcmp(first, batch.patches[0].uuid) == 0,
              "the same batch of the same board gives the same UUIDs");
        undo();
    }
}

static const char small_board[] =
    "\t(footprint \"Old:R\"\n\t\t(layer \"F.Cu\")\n\t\t(uuid \"" NEW "20\")\n\t\t(at 50 40 90)\n"
    "\t\t(property \"Reference\" \"R7\"\n\t\t\t(at 0 -2 90)\n\t\t\t(layer \"F.SilkS\")\n"
    "\t\t\t(uuid \"" NEW "21\")\n\t\t\t(effects\n\t\t\t\t(font\n\t\t\t\t\t(size 1 1)\n"
    "\t\t\t\t\t(thickness 0.15)\n\t\t\t\t)\n\t\t\t)\n\t\t)\n"
    "\t\t(property \"Value\" \"10k\"\n\t\t\t(at 0 2 90)\n\t\t\t(layer \"F.Fab\")\n"
    "\t\t\t(uuid \"" NEW "22\")\n\t\t\t(effects\n\t\t\t\t(font\n\t\t\t\t\t(size 1 1)\n"
    "\t\t\t\t\t(thickness 0.15)\n\t\t\t\t)\n\t\t\t)\n\t\t)\n"
    "\t\t(path \"/abc\")\n\t\t(clearance 0.31)\n\t\t(attr smd dnp)\n"
    "\t\t(fp_line\n\t\t\t(start -1 0)\n\t\t\t(end 1 0)\n\t\t\t(stroke\n\t\t\t\t(width 0.1)\n"
    "\t\t\t\t(type solid)\n\t\t\t)\n\t\t\t(layer \"F.SilkS\")\n\t\t\t(uuid \"" NEW "23\")\n\t\t)\n"
    "\t\t(pad \"1\" smd rect\n\t\t\t(at -1 0 90)\n\t\t\t(size 1 1)\n\t\t\t(layers \"F.Cu\" \"F.Mask\")\n"
    "\t\t\t(net \"GND\")\n\t\t\t(pintype \"passive\")\n\t\t\t(uuid \"" NEW "24\")\n\t\t)\n"
    "\t\t(pad \"2\" smd rect\n\t\t\t(at 1 0 90)\n\t\t\t(size 1 1)\n\t\t\t(layers \"F.Cu\" \"F.Mask\")\n"
    "\t\t\t(net \"VCC\")\n\t\t\t(uuid \"" NEW "25\")\n\t\t)\n\t)\n"
    "\t(segment\n\t\t(start 1 1)\n\t\t(end 5 1)\n\t\t(width 0.2)\n\t\t(layer \"F.Cu\")\n"
    "\t\t(net \"GND\")\n\t\t(uuid \"" NEW "30\")\n\t)\n"
    "\t(via\n\t\t(at 5 1)\n\t\t(size 0.6)\n\t\t(drill 0.3)\n\t\t(layers \"F.Cu\" \"B.Cu\")\n"
    "\t\t(net \"GND\")\n\t\t(uuid \"" NEW "31\")\n\t)\n"
    "\t(group \"inner\"\n\t\t(uuid \"" NEW "40\")\n\t\t(members \"" NEW "30\" \"" NEW "31\")\n\t)\n"
    "\t(group \"outer\"\n\t\t(uuid \"" NEW "41\")\n\t\t(members \"" NEW "40\")\n\t)\n";

static const char project[] =
    "{\n  \"board\": {\n    \"design_settings\": {\n      \"defaults\": {\n"
    "        \"rules\": {\"min_clearance\": 9.0}\n      },\n      \"rules\": {\n"
    "        \"max_error\": 0.005,\n        \"min_clearance\": 0.0,\n"
    "        \"min_track_width\": 0.2\n      }\n    }\n  },\n  \"rules\": {\"min_clearance\": 8.0}\n}\n";

/* Each edit changes exactly one text of the board. */
typedef struct {
    CpBoardEditKind kind;
    const char *uuid;
    const char *text;
    int32_t width;
    int32_t drill;
    const char *old;
    const char *new;
} Setter;

static void test_setters(void)
{
    static const Setter setters[] = {
        {CP_EDIT_SET_WIDTH, NEW "30", NULL, 1250000, 0,
         "(width 0.2)\n\t\t(layer", "(width 1.25)\n\t\t(layer"},
        {CP_EDIT_SET_LAYER, NEW "30", "B.Cu", 0, 0,
         "(layer \"F.Cu\")\n\t\t(net \"GND\")", "(layer \"B.Cu\")\n\t\t(net \"GND\")"},
        {CP_EDIT_SET_NET, NEW "30", "VCC", 0, 0,
         "(net \"GND\")\n\t\t(uuid \"" NEW "30\")", "(net \"VCC\")\n\t\t(uuid \"" NEW "30\")"},
        {CP_EDIT_SET_NET, NEW "30", "", 0, 0,
         "(net \"GND\")\n\t\t(uuid \"" NEW "30\")", "(net \"\")\n\t\t(uuid \"" NEW "30\")"},
        {CP_EDIT_LOCK, NEW "30", NULL, 0, 0,
         "\t\t(layer \"F.Cu\")\n\t\t(net \"GND\")",
         "\t\t(locked yes)\n\t\t(layer \"F.Cu\")\n\t\t(net \"GND\")"},
        {CP_EDIT_SET_VIA, NEW "31", NULL, 800000, 400000,
         "(size 0.6)\n\t\t(drill 0.3)", "(size 0.8)\n\t\t(drill 0.4)"},
        {CP_EDIT_SET_TEXT, NEW "22", "4k7 \"x\"", 0, 0, "\"10k\"", "\"4k7 \\\"x\\\"\""},
        {CP_EDIT_HIDE, NEW "21", NULL, 0, 0,
         "\t\t\t(layer \"F.SilkS\")\n\t\t\t(uuid \"" NEW "21\")",
         "\t\t\t(layer \"F.SilkS\")\n\t\t\t(hide yes)\n\t\t\t(uuid \"" NEW "21\")"},
        {CP_EDIT_SET_WIDTH, NEW "23", NULL, 120000, 0, "(width 0.1)", "(width 0.12)"},
    };
    if (!open_body("", small_board)) {
        return;
    }
    for (size_t i = 0U; i < sizeof setters / sizeof setters[0]; ++i) {
        CpBoardOp edit = size_edit(setters[i].kind, setters[i].uuid, setters[i].width,
                                   setters[i].drill);
        edit.text = setters[i].text;
        if (apply(&edit, 1U, setters[i].new)) {
            check_replaced(setters[i].old, setters[i].new, setters[i].new);
            undo();
        }
    }
    CpBoardOp show[2] = {edit_of(CP_EDIT_HIDE, NEW "21"), edit_of(CP_EDIT_SHOW, NEW "21")};
    check(plan(show, 2U) && batch.result == batch.base, "hide and show");
    CpBoardPoint points[2] = {{2 * MM, 3 * MM}, {4 * MM, 5 * MM}};
    CpBoardOp edit = edit_of(CP_EDIT_SET_POINTS, NEW "30");
    edit.points = points;
    edit.point_count = 2U;
    if (apply(&edit, 1U, "set the points of a track")) {
        check_replaced("(start 1 1)\n\t\t(end 5 1)", "(start 2 3)\n\t\t(end 4 5)", "the points");
        undo();
    }
    /* The footprint is at 50 40 with an angle of 90 degrees. */
    edit = move_by(NEW "23", 50 * MM, 41 * MM);
    edit.kind = CP_EDIT_SET_POINTS;
    points[0].x = 50 * MM;
    points[0].y = 42 * MM;
    points[1].x = 50 * MM;
    points[1].y = 38 * MM;
    edit.points = points;
    edit.point_count = 2U;
    if (apply(&edit, 1U, "set the points of a line in a footprint")) {
        check_replaced("(start -1 0)\n\t\t\t(end 1 0)", "(start -2 0)\n\t\t\t(end 2 0)",
                       "the points relative to the footprint");
        undo();
    }
}

/* All or nothing: one edit that is not possible refuses the batch. */
static void test_refusals(void)
{
    static const Setter wrong[] = {
        {CP_EDIT_MOVE, NEW "99", NULL, 0, 0, "object_not_found", NULL},
        {CP_EDIT_MOVE, NULL, NULL, 0, 0, "object_missing", NULL},
        {CP_EDIT_SET_WIDTH, NEW "30", NULL, 0, 0, "invalid_width", NULL},
        {CP_EDIT_SET_WIDTH, NEW "31", NULL, MM, 0, "edit_unsupported", NULL},
        {CP_EDIT_SET_LAYER, NEW "30", "In1.Cu", 0, 0, "layer_not_found", NULL},
        {CP_EDIT_SET_LAYER, NEW "30", "F.SilkS", 0, 0, "layer_not_copper", NULL},
        {CP_EDIT_SET_NET, NEW "30", "GDN", 0, 0, "net_not_found", NULL},
        {CP_EDIT_SET_VIA, NEW "31", NULL, 300000, 300000, "invalid_via", NULL},
        {CP_EDIT_SET_TEXT, NEW "22", "a\xff", 0, 0, "invalid_text", NULL},
        {CP_EDIT_SET_TEXT, NEW "30", "a", 0, 0, "edit_unsupported", NULL},
        {CP_EDIT_DELETE, NEW "24", NULL, 0, 0, "edit_unsupported", NULL},
        {CP_EDIT_DELETE, NEW "21", NULL, 0, 0, "edit_unsupported", NULL},
        {CP_EDIT_MOVE, NEW "24", NULL, 0, 0, "edit_unsupported", NULL},
        {CP_EDIT_REPLACE_FOOTPRINT, NEW "20", "a:b", 0, 0, "invalid_footprint", NULL},
        {CP_EDIT_SET_LAYER, NEW "30", "\"B.Cu\"", 0, 0, "layer_not_found", NULL},
        {CP_EDIT_SET_WIDTH, NEW "30", NULL, INT32_MAX, 0, "invalid_width", NULL},
        {CP_EDIT_SET_VIA, NEW "31", NULL, INT32_MAX, 300000, "invalid_via", NULL},
        {CP_EDIT_SET_LIMIT, NULL, NULL, INT32_MAX, 0, "invalid_limit", NULL},
        {CP_EDIT_COUNT, NEW "30", NULL, 0, 0, "invalid_edit", NULL}
    };
    if (!open_body("", small_board)) {
        return;
    }
    for (size_t i = 0U; i < sizeof wrong / sizeof wrong[0]; ++i) {
        CpBoardOp edits[3] = {move_by(NEW "20", MM, MM),
                              size_edit(wrong[i].kind, wrong[i].uuid, wrong[i].width,
                                        wrong[i].drill),
                              move_by(NEW "20", MM, MM)};
        edits[1].text = wrong[i].text;
        edits[1].point.x = MM;
        if (!refused(edits, 3U, wrong[i].old, 1U)) {
            printf("  refusal %lu\n", (unsigned long)i);
        }
    }
    CpBoardOp far = move_by(NEW "20", INT32_MAX, 0);
    (void)refused(&far, 1U, "outside_range", 0U);
    CpBoardOp center = edit_of(CP_EDIT_ROTATE, NEW "30");
    center.angle = 90 * DEG;
    (void)refused(&center, 1U, "center_missing", 0U);
    (void)refused(&center, 0U, "invalid_batch", SIZE_MAX);
    center.kind = CP_EDIT_SET_POINTS;
    center.point_count = 2U;
    (void)refused(&center, 1U, "invalid_points", 0U);
    static char name[1024];
    memset(name, 'n', sizeof name - 1U);
    CpBoardOp net = text_edit(CP_EDIT_SET_NET, NEW "30", name);
    (void)refused(&net, 1U, "limit_exceeded", 0U);
    (void)refused(&center, (size_t)CP_BATCH_MAX_EDITS + 1U, "invalid_batch", SIZE_MAX);
    CpBoardOp limit = size_edit(CP_EDIT_SET_LIMIT, NULL, MM, 0);
    limit.limit = CP_LIMIT_MIN_CLEARANCE;
    (void)refused(&limit, 1U, "project_missing", 0U);
}

/* The board changed after the preview. Nothing is written, and the difference
 * names what changed (B9). */
static void test_changed_board(void)
{
    static CpBoardDifference difference;
    if (!open_body("", small_board)) {
        return;
    }
    CpBoardOp edit = move_by(NEW "20", MM, MM);
    cp_board_digest(&old_digest, &board);
    check(plan(&edit, 1U), "a preview");
    /* A person makes the track wider, deletes the via and adds a line. */
    size_t base_len = batch.base_len;
    const char *via = strstr(small_board, "\t(via");
    size_t head = (size_t)(via - small_board);
    char body[8192];
    (void)snprintf(body, sizeof body, "%.*s%s%s", (int)head, small_board,
        "\t(gr_line\n\t\t(start 0 0)\n\t\t(end 1 1)\n\t\t(stroke\n\t\t\t(width 0.1)\n"
        "\t\t\t(type solid)\n\t\t)\n\t\t(layer \"F.SilkS\")\n\t\t(uuid \"" NEW "50\")\n\t)\n",
        strstr(small_board, "\t(group"));
    char *width = strstr(body, "(width 0.2)");
    width[9] = '3';
    if (!open_body("", body)) {
        return;
    }
    (void)strcpy(before, board.data);
    check(board.len != base_len && !cp_board_batch_apply(&batch, &board, &after, &error)
              && cp_text_is(error.reason, "board_changed"),
          "a changed board refuses the preview");
    check(strcmp(before, board.data) == 0, "the refusal changes no byte");
    cp_board_digest(&new_digest, &board);
    cp_board_digest_compare(&old_digest, &new_digest, &difference);
    check(difference.complete && difference.created == 1U && difference.changed == 1U
              && difference.deleted == 1U && difference.listed == 3U,
          "the difference has three objects");
    bool found[3] = {false, false, false};
    for (size_t i = 0U; i < difference.listed && i < 3U; ++i) {
        const CpDigestChange *item = &difference.items[i];
        found[0] = (bool)(found[0] || (item->action == CP_BATCH_CHANGED
            && strcmp(item->uuid, NEW "30") == 0 && item->type == CP_NAME_SEGMENT));
        found[1] = (bool)(found[1] || (item->action == CP_BATCH_DELETED
            && strcmp(item->uuid, NEW "31") == 0 && item->type == CP_NAME_VIA));
        found[2] = (bool)(found[2] || (item->action == CP_BATCH_CREATED
            && strcmp(item->uuid, NEW "50") == 0 && item->type == CP_NAME_GR_LINE));
    }
    check(found[0] && found[1] && found[2], "the difference names the objects");
    cp_board_digest_compare(&new_digest, &new_digest, &difference);
    check(difference.listed == 0U && difference.complete, "a board has no difference to itself");
    /* The same length with other bytes. */
    check(plan(&edit, 1U), "a second preview");
    width = strstr(board.data, "(width 0.3)");
    width[9] = '4';
    check(!cp_board_batch_apply(&batch, &board, &after, &error)
              && cp_text_is(error.reason, "board_changed"), "one other byte refuses the preview");
    CpBatchRequest request = {&board, board.hash, &info, &edit, 1U, {NULL, 0U}};
    check(!cp_board_batch_plan(&batch, &request, &error)
              && cp_text_is(error.reason, "board_changed"),
          "a plan for another revision is refused");
    width[9] = '3';
    if (apply(&edit, 1U, "apply on the new revision")) {
        width = strstr(board.data, "(width 0.3)");
        width[9] = '4';
        check(!cp_board_batch_undo(&batch, &board, &error)
                  && cp_text_is(error.reason, "board_changed"),
              "undo refuses a board that changed after the batch");
        width[9] = '3';
        undo();
        check(!cp_board_batch_undo(&batch, &board, &error)
                  && cp_text_is(error.reason, "batch_not_applied"), "one undo for one batch");
    }
}

typedef struct {
    const char *before;
    const char *now;
    size_t created;
    size_t changed;
    size_t deleted;
    CpObjectName type;
} Difference;

#define LINE(x, id) "\t(gr_line\n\t\t(start " x " 0)\n\t\t(end 9 9)\n\t\t(layer \"F.SilkS\")\n" \
    "\t\t(uuid \"" NEW id "\")\n\t)\n"

/* The objects that differ, also without a UUID and with a UUID that is on the
 * board more than one time. */
static void test_difference(void)
{
    static const Difference rows[] = {
        {"\t(property \"a\" \"1\")\n\t(variants)\n",
         "\t(title_block\n\t\t(title \"t\")\n\t)\n\t(property \"a\" \"1\")\n\t(variants)\n",
         1U, 0U, 0U, CP_NAME_TITLE_BLOCK},
        {"\t(title_block\n\t\t(title \"t\")\n\t)\n\t(variants)\n",
         "\t(title_block\n\t\t(title \"u\")\n\t)\n\t(variants)\n", 0U, 1U, 0U,
         CP_NAME_TITLE_BLOCK},
        {"\t(property \"a\" \"1\")\n\t(property \"b\" \"1\")\n", "\t(property \"a\" \"1\")\n",
         0U, 0U, 1U, CP_NAME_PROPERTY},
        {LINE("1", "01") LINE("2", "01") LINE("3", "01"), LINE("2", "01") LINE("3", "01"),
         0U, 0U, 1U, CP_NAME_GR_LINE},
        {LINE("1", "01") LINE("2", "01") LINE("3", "01"), LINE("1", "01") LINE("3", "01"),
         0U, 0U, 1U, CP_NAME_GR_LINE},
        {LINE("1", "01") LINE("2", "01"), LINE("1", "01") LINE("2", "01") LINE("3", "01"),
         1U, 0U, 0U, CP_NAME_GR_LINE},
        {LINE("1", "01") LINE("2", "01"), LINE("5", "01") LINE("2", "01"),
         0U, 1U, 0U, CP_NAME_GR_LINE},
        {LINE("1", "01") LINE("2", "02"), LINE("2", "02") LINE("1", "01"), 0U, 0U, 0U,
         CP_NAME_OTHER},
        /* KiCad sorts these when it saves. */
        {"\t(property \"b\" \"1\")\n\t(property \"c\" \"1\")\n",
         "\t(property \"a\" \"1\")\n\t(property \"b\" \"1\")\n\t(property \"c\" \"1\")\n",
         1U, 0U, 0U, CP_NAME_PROPERTY},
        {"\t(zone (layer \"F.Cu\") (priority 1))\n\t(zone (layer \"F.Cu\") (priority 2))\n",
         "\t(zone (layer \"F.Cu\") (priority 2))\n\t(zone (layer \"F.Cu\") (priority 1))\n",
         0U, 0U, 0U, CP_NAME_OTHER}
    };
    static CpBoardDifference difference;
    for (size_t i = 0U; i < sizeof rows / sizeof rows[0]; ++i) {
        if (!open_body("", rows[i].before)) {
            return;
        }
        cp_board_digest(&old_digest, &board);
        if (!open_body("", rows[i].now)) {
            return;
        }
        cp_board_digest(&new_digest, &board);
        for (size_t way = 0U; way < 2U; ++way) {
            const Difference *row = &rows[i];
            cp_board_digest_compare(way == 0U ? &old_digest : &new_digest,
                                    way == 0U ? &new_digest : &old_digest, &difference);
            size_t total = row->created + row->changed + row->deleted;
            bool right = (bool)(difference.changed == row->changed
                && difference.created == (way == 0U ? row->created : row->deleted)
                && difference.deleted == (way == 0U ? row->deleted : row->created)
                && difference.listed == total && difference.only_layout == (total == 0U)
                && (total == 0U || difference.items[0].type == row->type));
            check(right, "the difference has only the changed objects");
            if (!right) {
                printf("  row %lu: %lu created, %lu changed, %lu deleted\n", (unsigned long)i,
                       (unsigned long)difference.created, (unsigned long)difference.changed,
                       (unsigned long)difference.deleted);
            }
        }
    }
}

/* Teardrops have no UUID, and KiCad writes them in another order. An object with a
 * UUID is in the list of the difference also when many of them change. */
static void test_teardrops(void)
{
    enum { DROPS = 40 };
    static CpBoardDifference difference;
    static char body[8192];
    for (size_t i = 0U; i < 3U; ++i) {
        size_t len = (size_t)snprintf(body, sizeof body, "%s",
                                      i == 0U ? LINE("1", "01") : LINE("2", "01"));
        for (size_t j = 0U; j < (size_t)DROPS; ++j) {
            size_t number = i == 0U ? j : (size_t)DROPS - j;
            len += (size_t)snprintf(body + len, sizeof body - len,
                "\t(zone (layer \"F.Cu\") (priority %lu))\n",
                (unsigned long)(i == 2U ? number + 100U : number));
        }
        if (!open_body("", body)) {
            return;
        }
        cp_board_digest(i == 0U ? &old_digest : &new_digest, &board);
        if (i == 0U) {
            continue;
        }
        cp_board_digest_compare(&old_digest, &new_digest, &difference);
        size_t changed = i == 1U ? 2U : (size_t)DROPS + 1U;
        check(difference.changed == changed && difference.created + difference.deleted == 0U
                  && strcmp(difference.items[0].uuid, NEW "01") == 0,
              "the changed line is the first one in the difference");
    }
}

/* Compare a board with one more object to a board with more objects than a digest
 * can hold. The objects that a digest does not know are not in the difference. */
static void test_large_difference(void)
{
    enum { MANY = 66000 };
    static CpBoardDifference difference;
    static const char *const names[] = {"00000000-0000-4000-8000-000000000000",
                                        "ffffffff-0000-4000-8000-000000000000"};
    for (size_t i = 0U; i < 3U; ++i) {
        size_t len = (size_t)snprintf(board_text, sizeof board_text, "(kicad_pcb");
        if (i > 0U) {
            len += (size_t)snprintf(board_text + len, sizeof board_text - len,
                                    "(net (uuid \"%s\"))", names[i - 1U]);
        }
        for (size_t j = 0U; j < (size_t)MANY; ++j) {
            len += (size_t)snprintf(board_text + len, sizeof board_text - len,
                "(net (uuid \"77777777-0000-4000-8000-%012lu\"))",
                (unsigned long)(j * 1237U % (size_t)MANY));
        }
        len += (size_t)snprintf(board_text + len, sizeof board_text - len, ")");
        board.data = board_text;
        board.len = len;
        board.hash = hash_of(board_text, len);
        cp_board_digest(i == 0U ? &old_digest : &new_digest, &board);
        if (i == 0U) {
            continue;
        }
        cp_board_digest_compare(&old_digest, &new_digest, &difference);
        size_t known = i == 1U ? 1U : 0U;
        check(!difference.complete && !difference.only_layout && difference.changed == 0U
                  && difference.deleted == 0U && difference.created == known
                  && difference.listed == known,
              "only the new object is in the difference of two large boards");
        cp_board_digest_compare(&new_digest, &old_digest, &difference);
        check(difference.deleted == known && difference.created == 0U,
              "only the old object is in the difference of two large boards");
    }
}

/* A locked object or group refuses each edit and is named (B8). Deleted objects
 * leave their groups. */
static void test_locks(void)
{
    if (!open_body("", small_board)) {
        return;
    }
    CpBoardOp group = edit_of(CP_EDIT_LOCK, NEW "41");
    CpBoardOp part = edit_of(CP_EDIT_LOCK, NEW "20");
    CpBoardOp locks[2] = {group, part};
    if (!apply(locks, 2U, "lock a group and a footprint")) {
        return;
    }
    info = after;
    CpBoardOp edits[2] = {move_by(NEW "20", MM, 0), move_by(NEW "30", MM, 0)};
    check(refused(edits, 1U, "object_locked", 0U)
              && strcmp(batch.conflict, "footprint " NEW "20") == 0,
          "the locked footprint is named");
    check(refused(&edits[1], 1U, "object_locked", 0U)
              && strcmp(batch.conflict, "group " NEW "41") == 0,
          "the locked outer group is named");
    edits[0].uuid = NEW "23";
    (void)refused(edits, 1U, "object_locked", 0U);
    edits[0] = edit_of(CP_EDIT_UNLOCK, NEW "41");
    if (apply(edits, 2U, "unlock the group and move its member")) {
        undo();
    }
    CpBoardOp gone[3] = {edit_of(CP_EDIT_UNLOCK, NEW "41"), edit_of(CP_EDIT_DELETE, NEW "30"),
                         edit_of(CP_EDIT_DELETE, NEW "31")};
    if (apply(gone, 2U, "delete one member")) {
        check(has("(members \"" NEW "31\")"), "the group keeps its other member");
        undo();
    }
    if (apply(gone, 3U, "delete all members")) {
        check(!has("(group") && !has(NEW "40"), "groups without members are gone");
        undo();
    }
}

#define LETTERS "(effects (font (size 1 1) (thickness 0.15)))"
#define STROKE "(stroke (width 0.1) (type solid))"

static const char library[] =
    "(footprint \"R_0603\"\n\t(version 20260206)\n\t(generator \"pcbnew\")\n"
    "\t(generator_version \"10.0\")\n\t(layer \"F.Cu\")\n\t(descr \"a chip\")\n\t(tags \"\")\n"
    "\t(property \"Reference\" \"REF**\"\n\t\t(at 0 -1 0)\n\t\t(layer \"F.SilkS\")\n"
    "\t\t(effects\n\t\t\t(font\n\t\t\t\t(size 1 1)\n\t\t\t\t(thickness 0.15)\n\t\t\t)\n\t\t)\n\t)\n"
    "\t(property \"Datasheet\" \"\"\n\t\t(at 0 0 0)\n\t\t(layer \"F.Fab\")\n\t\t(hide yes)\n"
    "\t\t(effects\n\t\t\t(font\n\t\t\t\t(size 1 1)\n\t\t\t\t(thickness 0.15)\n\t\t\t)\n\t\t)\n\t)\n"
    "\t(attr smd exclude_from_bom)\n\t(duplicate_pad_numbers_are_jumpers no)\n"
    "\t(fp_text user \"L\"\n\t\t(at 1 0 0)\n\t\t(layer \"F.SilkS\")\n\t\t(effects\n\t\t\t(font\n"
    "\t\t\t\t(size 1 1)\n\t\t\t\t(thickness 0.15)\n\t\t\t)\n\t\t\t(justify left)\n\t\t)\n\t)\n"
    "\t(pad \"1\" smd roundrect\n\t\t(at -0.8 0)\n\t\t(size 0.9 0.95)\n"
    "\t\t(layers \"F.Cu\" \"F.Mask\")\n\t\t(roundrect_rratio 0.25)\n\t\t(solder_mask_margin 0.05)\n\t)\n"
    "\t(pad \"2\" smd roundrect\n\t\t(at 0.8 0)\n\t\t(size 0.9 0.95)\n"
    "\t\t(layers \"F.Cu\" \"F.Mask\")\n\t\t(roundrect_rratio 0.25)\n\t)\n"
    "\t(zone\n\t\t(layers \"F.Cu\" \"In1.Cu\")\n\t\t(hatch edge 0.5)\n\t\t(connect_pads\n"
    "\t\t\t(clearance 0)\n\t\t)\n\t\t(min_thickness 0.25)\n\t\t(keepout\n\t\t\t(tracks not_allowed)\n"
    "\t\t\t(vias not_allowed)\n\t\t\t(pads allowed)\n\t\t\t(copperpour allowed)\n"
    "\t\t\t(footprints allowed)\n\t\t)\n\t\t(placement\n\t\t\t(enabled no)\n\t\t\t(sheetname \"\")\n\t\t)\n"
    "\t\t(fill\n\t\t\t(thermal_gap 0.5)\n"
    "\t\t\t(thermal_bridge_width 0.5)\n\t\t)\n\t\t(polygon\n\t\t\t(pts\n\t\t\t\t(xy 0 0) (xy 1 0) (xy 1 1)\n"
    "\t\t\t)\n\t\t)\n\t)\n\t(embedded_fonts no)\n)\n";

static CpBoardOp replace_with(const char *text)
{
    CpBoardOp edit = text_edit(CP_EDIT_REPLACE_FOOTPRINT, NEW "20", "New:R_0603");
    edit.library.data = text;
    edit.library.len = strlen(text);
    return edit;
}

/* A footprint with one locked line, and a locked field. */
static void test_locked_parts(void)
{
    static char body[8192];
    static const char line[] = "(layer \"F.SilkS\")\n\t\t\t(uuid \"" NEW "23\")";
    static const char field[] = "(layer \"F.Fab\")";
    const char *place = strstr(small_board, line);
    (void)snprintf(body, sizeof body, "%.*s(locked yes)\n\t\t\t%s", (int)(place - small_board),
                   small_board, place);
    CpBoardOp edit = replace_with(library);
    if (open_body("", body)) {
        check(refused(&edit, 1U, "object_locked", 0U)
                  && strcmp(batch.conflict, "fp_line " NEW "23") == 0,
              "the locked part of the old footprint is named");
        CpBoardOp gone = edit_of(CP_EDIT_DELETE, NEW "20");
        check(refused(&gone, 1U, "object_locked", 0U)
                  && strcmp(batch.conflict, "fp_line " NEW "23") == 0,
              "the locked part of the deleted footprint is named");
        CpBoardOp both[2] = {edit_of(CP_EDIT_UNLOCK, NEW "23"), edit};
        check(plan(both, 2U), "replace a footprint after its line is unlocked");
    }
    place = strstr(small_board, field);
    (void)snprintf(body, sizeof body, "%.*s(locked yes)\n\t\t\t%s", (int)(place - small_board),
                   small_board, place);
    check(open_body("", body) && plan(&edit, 1U), "a locked field stays, so it prevents nothing");
    CpBoardOp whole = edit_of(CP_EDIT_DELETE, NEW "20");
    check(refused(&whole, 1U, "object_locked", 0U)
              && strcmp(batch.conflict, "property " NEW "22") == 0,
          "a locked field prevents the deletion of its footprint");
    /* KiCad always writes the name of a field with quotes. */
    static const char name[] = "\"Value\"";
    place = strstr(small_board, name);
    (void)snprintf(body, sizeof body, "%.*sValue%s", (int)(place - small_board), small_board,
                   place + strlen(name));
    check(open_body("", body) && refused(&edit, 1U, "object_incomplete", 0U),
          "a field without the form of KiCad is not copied");
}

/* Two groups name track 30, and the second one is locked. A third group has the
 * footprint. */
static void test_two_groups(void)
{
    static char body[8192];
    const char *groups = strstr(small_board, "\t(group");
    for (size_t i = 0U; i < 2U; ++i) {
        (void)snprintf(body, sizeof body, "%.*s"
            "\t(group \"a\"\n\t\t(uuid \"" NEW "40\")\n\t\t%s(members \"" NEW "30\" \"" NEW "31\")\n\t)\n"
            "\t(group \"b\"\n\t\t(uuid \"" NEW "41\")\n\t\t%s(members \"" NEW "30\")\n\t)\n"
            "\t(group \"c\"\n\t\t(uuid \"" NEW "42\")\n\t\t(locked yes)\n\t\t(members \"" NEW "20\")\n\t)\n",
            (int)(groups - small_board), small_board, i == 0U ? "" : "(locked yes)\n\t\t",
            i == 0U ? "(locked yes)\n\t\t" : "");
        if (!open_body("", body)) {
            return;
        }
        CpBoardOp edit = move_by(NEW "30", MM, 0);
        if (i == 0U) {
            check(refused(&edit, 1U, "object_locked", 0U)
                      && strcmp(batch.conflict, "group " NEW "41") == 0,
                  "the last group has the object");
            continue;
        }
        edit.kind = CP_EDIT_DELETE;
        if (apply(&edit, 1U, "delete an object that two groups name")) {
            check(!has(NEW "30") && !has(NEW "41") && has("(members \"" NEW "31\")"),
                  "both groups lose the object");
            undo();
        }
        edit = move_by(NEW "23", MM, 0);
        check(refused(&edit, 1U, "object_locked", 0U)
                  && strcmp(batch.conflict, "group " NEW "42") == 0,
              "a line of a footprint has the lock of the group of the footprint");
        CpBoardOp both[3] = {edit_of(CP_EDIT_UNLOCK, NEW "42"), edit, edit};
        both[2].kind = CP_EDIT_MOVE;
        check(plan(both, 3U), "the line can move after the group is unlocked");
        both[1] = edit_of(CP_EDIT_LOCK, NEW "42");
        (void)refused(both, 3U, "object_locked", 2U);
    }
}

/* KiCad locks each member of a locked group when it saves. An unlock of a member
 * would then have no effect, so it is refused until the group is free. */
static void test_unlock_member(void)
{
    if (!open_body("", small_board)) {
        return;
    }
    CpBoardOp edits[4] = {edit_of(CP_EDIT_LOCK, NEW "30"), edit_of(CP_EDIT_LOCK, NEW "41"),
                          edit_of(CP_EDIT_UNLOCK, NEW "30"), edit_of(CP_EDIT_UNLOCK, NEW "30")};
    check(refused(edits, 3U, "object_locked", 2U)
              && strcmp(batch.conflict, "group " NEW "41") == 0,
          "the locked group of the unlocked object is named");
    edits[2].uuid = NEW "40";
    check(refused(edits, 3U, "object_locked", 2U)
              && strcmp(batch.conflict, "group " NEW "41") == 0,
          "the locked group of the unlocked group is named");
    edits[2].uuid = NEW "41";
    check(plan(edits, 4U), "the group and then its member can be unlocked");
}

/* A lock in the batch protects a member that the batch moved before. */
static void test_lock_after_move(void)
{
    static const char *const groups[] = {NEW "40", NEW "41"};
    if (!open_body("", small_board)) {
        return;
    }
    for (size_t i = 0U; i < 2U; ++i) {
        CpBoardOp edits[5] = {move_by(NEW "30", MM, 0), edit_of(CP_EDIT_LOCK, groups[i]),
                              edit_of(CP_EDIT_UNLOCK, groups[i]), move_by(NEW "30", MM, 0),
                              move_by(NEW "30", MM, 0)};
        check(plan(edits, 4U), "the member moves again after its group is unlocked");
        edits[2] = edits[3];
        check(refused(edits, 3U, "object_locked", 2U) && strstr(batch.conflict, groups[i]) != NULL,
              "a group that was locked after the first move");
    }
}

/* A chain of groups, each with the group before it as its only member. The first
 * one has track 30 or line 21. The outer groups are first in the text, and the last
 * group has the object too. KiCad then puts the object in that last group. */
static size_t write_chain(char *out, size_t cap, size_t count, const char *member,
                          const char *last)
{
    size_t len = 0U;
    for (size_t i = count; i > 0U; --i) {
        char inner[64];
        (void)snprintf(inner, sizeof inner, "88888888-0000-4000-8000-%012lu",
                       (unsigned long)i - 1U);
        len += (size_t)snprintf(out + len, cap - len,
            "\t(group \"\" (uuid \"88888888-0000-4000-8000-%012lu\") (members \"%s\"))\n",
            (unsigned long)i, i == 1U ? member : inner);
    }
    if (last != NULL) {
        len += (size_t)snprintf(out + len, cap - len,
            "\t(group \"\" (uuid \"" NEW "90\") (members \"%s\" \"%s\"))\n", member, last);
    }
    return len;
}

/* 31 groups around an object are permitted, and 32 are not. */
static void test_deep_groups(void)
{
    static char body[16384];
    const char *groups = strstr(small_board, "\t(group");
    size_t head = (size_t)(groups - small_board);
    /* The last group of the object is the chain, or a group beside the chain. */
    for (size_t i = 0U; i < 8U; ++i) {
        size_t count = i % 2U == 0U ? 31U : 32U;
        bool inside = (bool)(i >= 4U);
        const char *member = inside ? NEW "23" : NEW "30";
        const char *last = i % 4U < 2U ? NULL : inside ? NEW "24" : NEW "31";
        const char *part = strstr(small_board, "\t\t(pad \"1\"");
        size_t start = inside ? (size_t)(part - small_board) : head;
        memcpy(body, small_board, start);
        size_t len = start + write_chain(body + start, sizeof body - start, count, member, last);
        (void)snprintf(body + len, sizeof body - len, "%.*s", (int)(head - start),
                       small_board + start);
        CpBoardOp edits[2] = {move_by(member, MM, 0), edit_of(CP_EDIT_DELETE, member)};
        if (!open_body("", body)) {
            return;
        }
        if (count == 31U) {
            if (apply(edits, 2U, "move and delete an object in 31 groups")) {
                check(!has(member) && !has("88888888-0000-4000-8000-0000000000")
                          && has(NEW "90") == (last != NULL),
                      "the empty groups are gone");
                undo();
            }
            continue;
        }
        check(plan(edits, 1U) == (last != NULL), "a move with 32 groups");
        check(!plan(edits, 2U) && cp_text_is(error.reason, "limit_exceeded"),
              "a deletion with 32 groups");
    }
}

/* The refusal names the edit that deleted the member of a group. */
static void test_group_edit(void)
{
    static char body[8192];
    const char *groups = strstr(small_board, "\t(group");
    (void)snprintf(body, sizeof body, "%.*s"
        "\t(group \"a\" (uuid \"" NEW "40\") (members \"" NEW "30\" \"" NEW "31\"))\n"
        "\t(group \"b\" (uuid \"" NEW "40\") (members \"" NEW "29\"))\n"
        "\t(group \"c\" (uuid \"" NEW "42\") (members \"" NEW "30\" \"" NEW "31\"))\n",
        (int)(groups - small_board), small_board);
    CpBoardOp edits[4] = {move_by(NEW "23", MM, 0), edit_of(CP_EDIT_DELETE, NEW "30"),
                          move_by(NEW "23", MM, 0), move_by(NEW "23", MM, 0)};
    if (open_body("", body)) {
        (void)refused(edits, 3U, "object_ambiguous", 1U);
        /* An earlier edit of the same object. */
        edits[2] = edits[1];
        edits[1] = move_by(NEW "30", MM, 0);
        (void)refused(edits, 4U, "object_ambiguous", 2U);
        /* Two members of the group. The later deletion counts. */
        edits[1] = edit_of(CP_EDIT_DELETE, NEW "30");
        edits[2] = edit_of(CP_EDIT_DELETE, NEW "31");
        (void)refused(edits, 4U, "object_ambiguous", 2U);
    }
    /* The deletion makes the inner group empty, and two outer groups are equal. */
    (void)snprintf(body, sizeof body, "%.*s"
        "\t(group \"a\" (uuid \"" NEW "40\") (members \"" NEW "30\"))\n"
        "\t(group \"b\" (uuid \"" NEW "41\") (members \"" NEW "40\"))\n"
        "\t(group \"c\" (uuid \"" NEW "41\") (members \"" NEW "31\"))\n"
        "\t(group \"d\" (uuid \"" NEW "42\") (members \"" NEW "40\"))\n",
        (int)(groups - small_board), small_board);
    edits[1] = move_by(NEW "23", MM, 0);
    if (open_body("", body)) {
        (void)refused(&edits[1], 3U, "object_ambiguous", 1U);
    }
}

/* Copperline changes a part of a footprint, but not a part of that part. */
static void test_deep_part(void)
{
    static const char body[] = "\t(footprint \"L:T\" (layer \"F.Cu\") (uuid \"" NEW "20\") (at 5 5)\n"
        "\t\t(table (column_count 1) (uuid \"" NEW "21\") (layer \"F.SilkS\")\n"
        "\t\t\t(column_widths 5) (row_heights 3) (cells (table_cell \"a\" (start 0 0) (end 5 3)\n"
        "\t\t\t(margins 1 1 1 1) (span 1 1) (layer \"F.SilkS\") (uuid \"" NEW "22\")))))\n";
    CpBoardOp edit = text_edit(CP_EDIT_SET_TEXT, NEW "22", "b");
    if (open_body("", body)) {
        (void)refused(&edit, 1U, "edit_unsupported", 0U);
        edit = move_by(NEW "22", MM, 0);
        (void)refused(&edit, 1U, "edit_unsupported", 0U);
        edit.uuid = NEW "29";
        (void)refused(&edit, 1U, "object_not_found", 0U);
    }
}

/* Two groups with one UUID. Each edit that needs the group is refused. */
static void test_equal_groups(void)
{
    static char body[8192];
    const char *groups = strstr(small_board, "\t(group");
    for (size_t i = 0U; i < 2U; ++i) {
        const char *lock = "(locked yes)\n\t\t";
        (void)snprintf(body, sizeof body, "%.*s"
            "\t(group \"a\"\n\t\t(uuid \"" NEW "40\")\n\t\t%s(members \"" NEW "30\")\n\t)\n"
            "\t(group \"b\"\n\t\t(uuid \"" NEW "40\")\n\t\t%s(members \"" NEW "31\")\n\t)\n",
            (int)(groups - small_board), small_board, i == 0U ? lock : "", i == 0U ? "" : lock);
        if (!open_body("", body)) {
            return;
        }
        CpBoardOp edits[2] = {move_by(NEW "30", MM, 0), edit_of(CP_EDIT_DELETE, NEW "31")};
        (void)refused(edits, 1U, "object_ambiguous", 0U);
        (void)refused(&edits[1], 1U, "object_ambiguous", 0U);
        edits[0] = edit_of(CP_EDIT_UNLOCK, NEW "40");
        (void)refused(edits, 1U, "object_ambiguous", 0U);
        edits[0] = move_by(NEW "20", MM, 0);
        check(plan(edits, 1U), "an object outside the two groups can move");
    }
}

/* A group with the UUID of a footprint. An edit of a part of the footprint must not
 * make the footprint take the place of the group. */
static void test_group_like_footprint(void)
{
    static char body[8192];
    const char *groups = strstr(small_board, "\t(group");
    CpBoardOp edits[2] = {move_by(NEW "23", MM, 0), edit_of(CP_EDIT_DELETE, NEW "30")};
    for (size_t i = 0U; i < 4U; ++i) {
        (void)snprintf(body, sizeof body, "%.*s"
            "\t(group \"a\"\n\t\t(uuid \"" NEW "20\")\n\t\t%s(members \"" NEW "30\"%s)\n\t)\n",
            (int)(groups - small_board), small_board, i < 2U ? "" : "(locked yes)\n\t\t",
            i % 2U == 0U ? "" : " \"" NEW "31\"");
        if (!open_body("", body)) {
            return;
        }
        edits[1] = edit_of(CP_EDIT_DELETE, NEW "30");
        (void)refused(edits, 2U, "object_ambiguous", 1U);
        edits[1] = move_by(NEW "30", MM, 0);
        (void)refused(edits, 2U, "object_ambiguous", 1U);
        check(plan(edits, 1U), "the part of the footprint can move");
    }
}

/* A lock can change in a tuning pattern, and this does not permit a move. */
static void test_pattern_lock(const char *boards)
{
    CpBoardOp edits[4] = {edit_of(CP_EDIT_UNLOCK, FIX "85"), edit_of(CP_EDIT_LOCK, FIX "04"),
                          edit_of(CP_EDIT_UNLOCK, FIX "04"), move_by(FIX "04", MM, 0)};
    if (open_file(boards, "all-objects.kicad_pcb")) {
        check(plan(edits, 3U), "lock and unlock a member of a tuning pattern");
        (void)refused(edits, 4U, "object_in_pattern", 3U);
    }
}

/* The letters of a UUID in an edit can be large. */
static void test_large_letters(void)
{
    CpBoardOp edit = move_by("ABCDEF00-0000-4000-8000-00000000000A", MM, 0);
    check(open_body("", "\t(segment (start 1 1) (end 5 1) (width 0.2) (layer \"F.Cu\") (net \"\")"
                        " (uuid \"abcdef00-0000-4000-8000-00000000000a\"))\n") && plan(&edit, 1U),
          "a UUID with large letters");
}

/* A part of a footprint with the UUID of the footprint. */
static void test_part_like_footprint(void)
{
    static const char *const parts[] = {
        "\t\t(fp_text user \"A\" (at 0 0 0) (layer \"F.SilkS\") (uuid \"" NEW "20\") " LETTERS ")\n",
        "\t\t(fp_line (start 0 0) (end 1 0) (layer \"F.SilkS\") (uuid \"" NEW "20\"))\n",
        "\t\t(group \"a\" (uuid \"" NEW "20\") (members \"" NEW "21\"))\n", ""};
    static const CpBoardEditKind kinds[] = {CP_EDIT_DELETE, CP_EDIT_MOVE, CP_EDIT_LOCK,
                                            CP_EDIT_FLIP};
    static char body[1024];
    for (size_t i = 0U; i < 16U; ++i) {
        (void)snprintf(body, sizeof body, "\t(footprint \"L:T\"\n\t\t(layer \"F.Cu\")\n"
            "\t\t(uuid \"" NEW "20\")\n\t\t(at 5 5)\n%s\t)\n", parts[i / 4U]);
        CpBoardOp edit = edit_of(kinds[i % 4U], NEW "20");
        edit.point.x = MM;
        if (!open_body("", body)) {
            return;
        }
        if (i < 12U) {
            (void)refused(&edit, 1U, "object_ambiguous", 0U);
        } else {
            check(plan(&edit, 1U), "a footprint with its own UUID changes");
        }
    }
}

/* The lock of the text of a dimension is the lock of the dimension. */
static void test_locked_dimension(void)
{
    CpBoardOp edit = move_by(NEW "50", MM, 0);
    check(open_body("", "\t(dimension (type aligned) (layer \"F.SilkS\") (uuid \"" NEW "50\")"
                        " (pts (xy 0 0) (xy 9 0)) (height 1) (gr_text \"9\" (locked yes) (at 0 0)"
                        " (layer \"F.SilkS\") (uuid \"" NEW "50\")))\n")
              && refused(&edit, 1U, "object_locked", 0U)
              && strcmp(batch.conflict, "dimension " NEW "50") == 0,
          "the dimension with a locked text is named");
}

/* A pad without a net keeps the name and type of its pin. */
static void test_pin_names(void)
{
    static const char net[] = "(net \"GND\")\n\t\t\t(pintype";
    static char body[8192];
    const char *place = strstr(small_board, net);
    CpBoardOp edit = replace_with(library);
    if (place == NULL) {
        check(false, "the board has a pad with a pin type");
        return;
    }
    (void)snprintf(body, sizeof body, "%.*s(pinfunction \"A\")%s", (int)(place - small_board),
                   small_board, place + strlen("(net \"GND\")"));
    if (open_body("", body) && apply(&edit, 1U, "replace a footprint with a free pin")) {
        check(has("(roundrect_rratio 0.25)\n\t\t\t(pinfunction \"A\")\n"
                  "\t\t\t(pintype \"passive\")\n\t\t\t(solder_mask_margin 0.05)"),
              "a pad without a net keeps the name of its pin");
        undo();
    }
}

/* A pad without a number gets no net and no pin. */
static void test_pad_number(void)
{
    static const char old_pad[] = "(pad \"1\" smd rect\n\t\t\t(at -1 0 90)";
    static const char new_pad[] = "\t(pad \"1\" smd roundrect";
    static char body[8192];
    static char text[8192];
    const char *place = strstr(small_board, old_pad);
    const char *pad = strstr(library, new_pad);
    (void)snprintf(text, sizeof text, "%.*s\t(pad \"\"%s", (int)(pad - library), library,
                   pad + strlen("\t(pad \"1\""));
    CpBoardOp edit = replace_with(text);
    for (size_t i = 0U; i < 2U; ++i) {
        (void)snprintf(body, sizeof body, "%.*s(pad \"\"%s", (int)(place - small_board), small_board,
                       place + strlen("(pad \"1\""));
        char *net = strstr(body, i == 0U ? "GND\")\n\t\t\t(pintype" : "no such text");
        if (net != NULL) {
            /* Only a pin type, without a net. */
            (void)memcpy(net, "\")   ", 5U);
        }
        if (!open_body("", body)) {
            return;
        }
        if (i == 1U) {
            (void)refused(&edit, 1U, "pad_missing", 0U);
        } else if (apply(&edit, 1U, "replace a footprint with a pad without a number")) {
            check(has("(pad \"\" smd roundrect") && !has("passive"),
                  "the pad without a number has no pin");
            undo();
        }
    }
}

/* KiCad moves an arc to the other side when its middle point is near an end. */
static void test_new_arc(void)
{
    static const CpBoardPoint points[3] = {{0, 0}, {MM * 4 / 5, -MM * 12 / 5}, {8 * MM, 0}};
    CpObjectSpec spec = spec_of(CP_NAME_GR_ARC, NULL, points, 3U, "F.SilkS");
    CpBoardOp edit = edit_of(CP_EDIT_CREATE, NULL);
    edit.create = &spec;
    if (open_body("", "") && apply(&edit, 1U, "create an arc with a middle near its start")) {
        check(has("(start 0 0)\n\t\t(mid 4 -4)\n\t\t(end 8 0)"),
              "a graphic arc has its real middle");
        undo();
    }
}

static void test_replace(void)
{
    static char other[8192];
    if (!open_body("", small_board)) {
        return;
    }
    CpBoardOp edit = replace_with(library);
    if (apply(&edit, 1U, "replace a footprint")) {
        check(batch.count == 1U && has("(footprint \"New:R_0603\"\n\t\t(layer \"F.Cu\")\n"
                  "\t\t(uuid \"" NEW "20\")\n\t\t(at 50 40 90)\n\t\t(descr \"a chip\")\n"
                  "\t\t(property \"Reference\" \"R7\""),
              "the place, UUID and fields stay");
        check(has("(property \"Datasheet\" \"\"") && has("\"10k\"") && has("(path \"/abc\")")
                  && has("(clearance 0.31)") && has("(attr smd dnp)") && !has("REF**"),
              "the board keeps its own items");
        check(has("(pad \"1\" smd roundrect\n\t\t\t(at -0.8 0 90)\n\t\t\t(size 0.9 0.95)\n"
                  "\t\t\t(layers \"F.Cu\" \"F.Mask\")\n\t\t\t(roundrect_rratio 0.25)\n"
                  "\t\t\t(net \"GND\")\n\t\t\t(pintype \"passive\")\n\t\t\t(solder_mask_margin 0.05)\n"
                  "\t\t\t(uuid \""),
              "a new pad has the net of the old pad");
        check(has("(net \"VCC\")") && !has(NEW "24") && !has(NEW "23"),
              "the old pads and graphics are gone");
        /* The local corners 0 0, 1 0 and 1 1 after a quarter turn at 50 40. */
        check(has("\t\t\t(layer \"F.Cu\")\n") && has("(xy 50 40) (xy 50 39) (xy 51 39)"),
              "a zone of the library is on the layers of the board");
        undo();
    }
    CpBoardOp turned[2] = {edit_of(CP_EDIT_FLIP, NEW "20"), edit};
    if (apply(turned, 2U, "replace a footprint on the back")) {
        check(has("(footprint \"New:R_0603\"\n\t\t(layer \"B.Cu\")")
                  && has("(layers \"B.Cu\" \"B.Mask\")") && !has("\"F.Mask\")\n\t\t\t(roundrect"),
              "the new footprint is on the back");
        undo();
    }
    /* The library has no pad 2. */
    (void)strcpy(other, library);
    strstr(other, "(pad \"2\"")[6] = '3';
    edit = replace_with(other);
    (void)refused(&edit, 1U, "pad_missing", 0U);
    (void)strcpy(other, library);
    strstr(other, "20260206")[7] = '7';
    edit = replace_with(other);
    (void)refused(&edit, 1U, "footprint_format", 0U);
    (void)strcpy(other, library);
    other[strlen(other) - 4U] = '\0';
    edit = replace_with(other);
    (void)refused(&edit, 1U, "invalid_footprint", 0U);
    edit = replace_with(small_board);
    (void)refused(&edit, 1U, "footprint_format", 0U);
}

/* KiCad can export a library from a board with a schematic. The footprint does not
 * get the links of the other board. */
static void test_library_links(void)
{
    static const char links[] =
        "\t(component_classes (class \"Other\"))\n\t(path \"/other\")\n\t(sheetname \"/other/\")\n"
        "\t(sheetfile \"other.kicad_sch\")\n\t(units (unit (name \"A\") (pins \"1\")))\n"
        "\t(solder_paste_margin 0.12)\n\t(clearance 0.13)\n\t(zone_connect 0)\n"
        "\t(attr smd through_hole)\n";
    static const char pads[] = "(layers \"In1.Cu\" \"*.Mask\") (remove_unused_layers no)";
    static char text[8192];
    static char body[8192];
    const char *attr = strstr(library, "\t(attr");
    const char *rest = strstr(library, "\t(duplicate_pad");
    const char *pad = strstr(library, "\t(pad \"2\"");
    const char *zone = strstr(library, "\t(zone");
    (void)snprintf(text, sizeof text, "%.*s%s%.*s"
        "\t(pad \"2\" thru_hole circle (at 0.8 0) (size 1 1) (drill 0.5) %s)\n"
        "\t(variant (name \"Lite\") (dnp yes))\n%s", (int)(attr - library), library, links,
        (int)(pad - rest), rest, pads, strstr(zone, "\t(embedded_fonts"));
    CpBoardOp edit = replace_with(text);
    if (!open_body("", small_board)) {
        return;
    }
    if (apply(&edit, 1U, "replace with the links of another board")) {
        check(!has("other") && !has("Other") && !has("(units") && !has("(variant")
                  && has("(path \"/abc\")"),
              "the footprint has only the links of its own board");
        check(has("(solder_paste_margin 0.12)") && has("(clearance 0.31)") && !has("0.13")
                  && has("(zone_connect 0)"),
              "a clearance of the library is used if the board has none");
        check(has("(attr smd through_hole dnp)"), "the attributes in the order of KiCad");
        check(has("(layers \"*.Cu\" \"*.Mask\")\n\t\t\t(remove_unused_layers no)")
                  || has("(layers \"*.Cu\" \"*.Mask\") (remove_unused_layers no)"),
              "a plated hole is on all copper layers");
        check(has("(net \"VCC\")"), "a plated hole on a missing layer has its net");
        undo();
    }
    /* A board footprint without a link does not get one. */
    const char *path = strstr(small_board, "\t\t(path \"/abc\")\n");
    (void)snprintf(body, sizeof body, "%.*s%s", (int)(path - small_board), small_board,
                   strstr(path, "\t\t(clearance"));
    if (open_body("", body) && apply(&edit, 1U, "replace a footprint without links")) {
        check(!has("(path") && !has("(sheetname") && !has("(sheetfile")
                  && !has("(component_classes"), "no link of the library");
        undo();
    }
}

/* The library footprint with one more list before its fonts. */
static CpBoardOp replace_plus(char *text, size_t size, const char *list)
{
    const char *end = strstr(library, "\t(embedded_fonts");
    (void)snprintf(text, size, "%.*s%s\n%s", (int)(end - library), library, list, end);
    return replace_with(text);
}

static void test_library_text(void)
{
#define PART "77777777-0000-4000-8000-00000000000"
    static char text[131072];
    static char body[8192];
    if (!open_body("", small_board)) {
        return;
    }
    /* Two lines with one UUID get two UUIDs. */
    CpBoardOp edit = replace_plus(text, sizeof text,
        "\t(fp_line (start 0 0) (end 1 0) " STROKE " (layer \"F.SilkS\") (uuid \"" PART "2\"))\n"
        "\t(fp_line (start 0 1) (end 1 1) " STROKE " (layer \"F.SilkS\") (uuid \"" PART "2\"))");
    if (apply(&edit, 1U, "replace with two equal UUIDs")) {
        const char *first = strstr(board.data, "(fp_line (start 0 0)");
        const char *second = strstr(board.data, "(fp_line (start 0 1)");
        first = first == NULL ? NULL : strstr(first, "(uuid \"");
        second = second == NULL ? NULL : strstr(second, "(uuid \"");
        check(first != NULL && second != NULL && strncmp(first, second, 44U) != 0,
              "each line has its own UUID");
        undo();
    }
    edit = replace_plus(text, sizeof text,
        "\t(property ki_fp_filters \"R_*\")");
    if (apply(&edit, 1U, "replace with a filter field")) {
        check(has("(property ki_fp_filters \"R_*\")"), "the filter field has no UUID");
        undo();
    }
    static const char bad[3][24] = {"New:R\n0603", "New:R\x7f", "New:\xc3"};
    for (size_t i = 0U; i < 3U; ++i) {
        edit = replace_with(library);
        edit.text = bad[i];
        (void)refused(&edit, 1U, "invalid_footprint", 0U);
    }
    size_t used = 0U;
    static char fields[100000];
    for (size_t i = 0U; i < 520U; ++i) {
        used += (size_t)snprintf(fields + used, sizeof fields - used,
            "\t(property \"F%lu\" \"\" (at 0 0 0) (layer \"F.Fab\") " LETTERS ")\n", (unsigned long)i);
    }
    edit = replace_plus(text, sizeof text, fields);
    (void)refused(&edit, 1U, "invalid_footprint", 0U);
    /* The board has its own paste ratio. */
    const char *path = strstr(small_board, "\t\t(path");
    (void)snprintf(body, sizeof body, "%.*s\t\t(solder_paste_margin_ratio -0.2)\n%s",
                   (int)(path - small_board), small_board, path);
    const char *kind = strstr(library, "\t(attr");
    (void)snprintf(text, sizeof text, "%.*s\t(solder_paste_ratio -0.1)\n%s", (int)(kind - library),
                   library, kind);
    edit = replace_with(text);
    if (open_body("", body) && apply(&edit, 1U, "replace with an older name of a list")) {
        check(has("(solder_paste_margin_ratio -0.2)") && !has("-0.1)"),
              "the paste ratio of the board stays");
        undo();
    }
#undef PART
}

/* A group of the library loses the members that the board does not take. */
static void test_library_groups(void)
{
#define PART "77777777-0000-4000-8000-00000000000"
    static const char start[] = "(footprint \"R\"\n\t(version 20260206)\n"
        "\t(generator \"pcbnew\")\n\t(layer \"F.Cu\")\n"
        "\t(property \"Reference\" \"REF**\" (at 0 0 0) (layer \"F.SilkS\") (uuid \"" PART "1\") " LETTERS ")\n"
        "\t(attr smd)\n\t(duplicate_pad_numbers_are_jumpers no)\n"
        "\t(fp_line (start 0 0) (end 1 0) " STROKE " (layer \"F.SilkS\") (uuid \"" PART "2\"))\n"
        "\t(pad \"1\" smd rect (at -1 0) (size 1 1) (layers \"F.Cu\") (uuid \"" PART "3\"))\n"
        "\t(pad \"2\" smd rect (at 1 0) (size 1 1) (layers \"F.Cu\") (uuid \"" PART "4\"))\n"
        "\t(zone (layers \"In1.Cu\") (uuid \"" PART "5\") (hatch edge 0.5)\n"
        "\t\t(connect_pads (clearance 0)) (min_thickness 0.25) (fill (thermal_gap 0.5) (thermal_bridge_width 0.5))\n"
        "\t\t(polygon (pts (xy 0 0) (xy 1 0) (xy 1 1))))\n"
        "\t(group \"parts\" (uuid \"" PART "6\") (members ";
    static char text[4096];
    if (!open_body("", small_board)) {
        return;
    }
    (void)snprintf(text, sizeof text, "%s\"" PART "1\" \"" PART "2\" \"" PART "5\" \"" PART
                   "3\" \"" PART "9\"))\n\t(embedded_fonts no)\n)\n", start);
    /* The case of the letters has no meaning, and nothing has the last UUID. */
    CpBoardOp edit = replace_with(text);
    if (apply(&edit, 1U, "replace with a group")) {
        const char *group = strstr(board.data, "(members \"");
        size_t len = group == NULL ? 0U : strcspn(group, ")");
        check(len == 9U + 2U * 38U + 1U, "the group has two members");
        for (size_t i = 0U; len > 0U && i < 2U; ++i) {
            char uuid[64];
            (void)snprintf(uuid, sizeof uuid, "(uuid %.38s)", group + 9U + 39U * i);
            check(has(uuid), "each member is in the footprint");
        }
        check(len > 0U && memcmp(group + 9U, group + 48U, 38U) < 0,
              "the members are in the order of their UUIDs");
        undo();
    }
    (void)snprintf(text, sizeof text, "%s\"" PART "1\" \"" PART "5\"))\n\t(embedded_fonts no)\n)\n", start);
    edit = replace_with(text);
    (void)refused(&edit, 1U, "invalid_footprint", 0U);
#undef PART
}

/* The layers of a new zone are in the order of the layer numbers. */
static void test_zone_layers(const char *boards)
{
    if (!open_file(boards, "all-objects.kicad_pcb")) {
        return;
    }
    make_specs();
    specs[3].name = "new zone";
    if (apply(&creates[3], 1U, "a zone on every copper layer")) {
        check(has("(layers \"F.Cu\" \"B.Cu\" \"In1.Cu\" \"In2.Cu\")\n\t\t(uuid \"" NEW "04"),
              "the order of the layers");
        undo();
    }
    CpBoardOp layer[2] = {creates[3], text_edit(CP_EDIT_SET_LAYER, NEW "04", "F.SilkS")};
    (void)refused(layer, 2U, "layer_not_copper", 1U);
    layer[0] = creates[4];
    layer[1] = text_edit(CP_EDIT_SET_NET, NEW "05", "GND");
    (void)refused(layer, 2U, "edit_unsupported", 1U);
}

/* KiCad turns an upright text of a footprint, and its anchor changes sides. */
static void test_upright(void)
{
    if (!open_body("", small_board)) {
        return;
    }
    CpBoardOp edits[2] = {replace_with(library), edit_of(CP_EDIT_ROTATE, NEW "20")};
    if (!apply(edits, 1U, "replace the footprint before the turn")) {
        return;
    }
    info = after;
    check(has("(at 1 0 90)") && has("(justify left)"), "a quarter turn keeps the anchor");
    edits[1].angle = 90 * DEG;
    if (apply(&edits[1], 1U, "turn to 180 degrees")) {
        check(has("(at 1 0 0)") && has("(justify right)"), "the text is upright again");
        undo();
    }
    edits[1].angle = -90 * DEG;
    if (apply(&edits[1], 1U, "turn to 0 degrees")) {
        check(has("(at 1 0 0)") && has("(justify left)"), "no exchange at 0 degrees");
        undo();
    }
}

static bool project_is(const char *text)
{
    return (bool)(batch.project_len == strlen(text)
                  && memcmp(memory + batch.project_start, text, batch.project_len) == 0);
}

static void test_limits(void)
{
    static char wanted[2048];
    if (!open_body("\n\t\t(pad_to_mask_clearance 0)", "")) {
        return;
    }
    CpBoardOp edits[3] = {size_edit(CP_EDIT_SET_LIMIT, NULL, 50000, 0),
                          size_edit(CP_EDIT_SET_LIMIT, NULL, 100000, 0),
                          size_edit(CP_EDIT_SET_LIMIT, NULL, -20000, 0)};
    edits[1].limit = CP_LIMIT_MASK_MIN_WIDTH;
    edits[2].limit = CP_LIMIT_PASTE_CLEARANCE;
    if (apply(edits, 3U, "set limits of the board")) {
        check(has("(setup\n\t\t(pad_to_mask_clearance 0.05)\n\t\t(solder_mask_min_width 0.1)\n"
                  "\t\t(pad_to_paste_clearance -0.02)\n\t)"), "the limits are in the setup");
        undo();
    }
    /* KiCad writes no list for two of the limits at 0. */
    edits[0].width = 0;
    edits[1].width = 0;
    edits[2].width = 0;
    if (open_body("\n\t\t(pad_to_mask_clearance 0.1)\n\t\t(solder_mask_min_width 0.1)", "")
        && apply(edits, 3U, "set limits of the board to 0")) {
        check(has("(setup\n\t\t(pad_to_mask_clearance 0)\n\t)"), "only the first limit stays");
        undo();
    }
    edits[1].width = 100000;
    edits[2].width = -20000;
    project_text = project;
    edits[0].limit = CP_LIMIT_MIN_CLEARANCE;
    edits[0].width = 150000;
    edits[1].limit = CP_LIMIT_MIN_SILK_CLEARANCE;
    edits[1].width = MM;
    if (apply(edits, 2U, "set limits of the project")) {
        const char *old = "\"min_clearance\": 0.0,\n";
        const char *place = strstr(project, old);
        (void)snprintf(wanted, sizeof wanted, "%.*s%s%s", (int)(place - project), project,
            "\"min_clearance\": 0.15,\n        \"min_silk_clearance\": 1.0,\n",
            place + strlen(old));
        check(batch.count == 0U && project_is(wanted), "only the two rules changed");
        undo();
    }
    project_text = "{\"board\": {}}";
    (void)refused(edits, 1U, "rules_missing", 0U);
    project_text = "{\"board\": ";
    (void)refused(edits, 1U, "invalid_project", 0U);
    project_text = "{\"board\":{\"design_settings\":{\"rules\":{}}}}";
    check(plan(edits, 2U)
              && project_is("{\"board\":{\"design_settings\":{\"rules\":"
                            "{\"min_silk_clearance\": 1.0,\"min_clearance\": 0.15}}}}"),
          "the first rules of a project");
    edits[0].width = -1;
    (void)refused(edits, 1U, "invalid_limit", 0U);
    /* KiCad uses its default instead of a larger value. */
    static const int32_t largest[CP_LIMIT_COUNT] = {0, 0, 0, 25, 100, 25, 100, 10, 10, 10, 100,
                                                    100, 25, 25, 25, 25, 25};
    for (size_t i = (size_t)CP_LIMIT_MIN_CLEARANCE; i < (size_t)CP_LIMIT_COUNT; ++i) {
        edits[0].limit = (CpBoardLimit)i;
        edits[0].width = largest[i] * MM;
        check(plan(edits, 1U), cp_board_limit_name((CpBoardLimit)i));
        edits[0].width++;
        (void)refused(edits, 1U, "invalid_limit", 0U);
    }
    project_text = NULL;
}

/* Give the open board CR LF line ends. */
static bool use_crlf(void)
{
    size_t len = 0U;
    for (size_t i = 0U; i < board.len; ++i) {
        if (board.data[i] == '\n') {
            expected[len++] = '\r';
        }
        expected[len++] = board.data[i];
    }
    memcpy(board_text, expected, len);
    return open_text(len);
}

/* KiCad saves a board with its own line endings. The difference then has the
 * object that changed, and no others. */
static void test_line_endings(void)
{
    static const char *const now[4] = {
        LINE("1", "01") LINE("2", "02") LINE("3", "03"),
        LINE("1", "01") LINE("7", "02") LINE("3", "03"),
        LINE("1", "01") LINE("2", "02") LINE("3", "03") LINE("4", "04"),
        LINE("1", "01") LINE("2", "02")
    };
    static CpBoardDifference difference;
    for (size_t i = 0U; i < 8U; ++i) {
        bool swap = (bool)(i >= 4U);
        size_t row = i % 4U;
        if (!open_body("", swap ? now[row] : now[0]) || !use_crlf()) {
            return;
        }
        cp_board_digest(swap ? &new_digest : &old_digest, &board);
        if (!open_body("", swap ? now[0] : now[row])) {
            return;
        }
        cp_board_digest(swap ? &old_digest : &new_digest, &board);
        cp_board_digest_compare(&old_digest, &new_digest, &difference);
        check(difference.changed == (row == 1U ? 1U : 0U)
                  && difference.created == (row == 2U ? 1U : 0U)
                  && difference.deleted == (row == 3U ? 1U : 0U)
                  && difference.only_layout == (row == 0U),
              "other line endings are not a change of an object");
    }
    /* The reader skips a carriage return alone, but another number is a change. */
    if (open_body("", LINE("1", "01"))) {
        cp_board_digest(&old_digest, &board);
        char *line = strstr(board.data, "\t\t(end");
        line[0] = '\r';
        cp_board_digest(&new_digest, &board);
        cp_board_digest_compare(&old_digest, &new_digest, &difference);
        check(difference.changed == 0U && difference.only_layout, "one carriage return");
        line = strchr(line, '9');
        check(line != NULL, "a number");
        line[0] = '8';
        cp_board_digest(&new_digest, &board);
        cp_board_digest_compare(&old_digest, &new_digest, &difference);
        check(difference.changed == 1U && !difference.only_layout, "another number");
    }
}

#define PART(x, id) "\t\t(fp_line\n\t\t\t(start " x " 0)\n\t\t\t(end 9 0)\n" \
    "\t\t\t(uuid \"" NEW id "\")\n\t\t)\n"
#define PARTS(name, parts) "\t(footprint \"" name "\"\n\t\t(uuid \"" NEW "20\")\n" parts "\t)\n"

/* KiCad can write the parts of a footprint in another order. Only another part, or
 * a part that is there one more time, is a change. In the third row the sum of the
 * FNV hashes of the parts is equal, so it needs one more step. */
static void test_order_of_parts(void)
{
    static const char *const now[] = {
        PARTS("L:A", PART("1", "22") PART("4", "66")),
        PARTS("L:A", PART("4", "66") PART("1", "22")),
        PARTS("L:A", PART("4", "22") PART("1", "66")),
        PARTS("L:B", PART("1", "22") PART("4", "66")),
        PARTS("L:A", PART("1", "22")),
        PARTS("L:A", PART("1", "22") PART("4", "66") PART("4", "66")),
        PARTS("L:A", PART("1", "22") PART("4", "66") PART("4", "66") PART("4", "66"))
    };
    static CpBoardDifference difference;
    for (size_t i = 0U; i < sizeof now / sizeof now[0]; ++i) {
        if (!open_body("", now[0])) {
            return;
        }
        cp_board_digest(&old_digest, &board);
        if (!open_body("", now[i])) {
            return;
        }
        cp_board_digest(&new_digest, &board);
        cp_board_digest_compare(&old_digest, &new_digest, &difference);
        check(difference.changed == (i < 2U ? 0U : 1U) && difference.only_layout == (i == 1U)
                  && difference.created == 0U && difference.deleted == 0U,
              "the order of the parts is not a change");
    }
}

#define FIELD(name, value) "\t\t(property \"" name "\" \"" value "\")\n"
#define TEXT(kind, value) "\t\t(fp_text " kind " \"" value "\" (at 0 0) (layer \"F.Fab\"))\n"
#define POINT(x) "\t\t(point (at " x " 0) (size 1) (layer \"F.Fab\"))\n"
#define ZERO "00000000-0000-0000-0000-0000000000"
#define GROUP(id, member) "\t\t(group \"\"\n\t\t\t(uuid \"" NEW id "\")\n\t\t\t(members \"" member "\")\n\t\t)\n"

/* The order counts where KiCad uses it: the last of two fields with one name gives
 * the value, and the last group with an object has the object. */
static void test_order_that_counts(void)
{
    static const char *const rows[][2] = {
        {FIELD("A", "1") FIELD("B", "2"), FIELD("B", "2") FIELD("A", "1")},
        {TEXT("user", "1") TEXT("user", "2"), TEXT("user", "2") TEXT("user", "1")},
        {POINT("1") POINT("2"), POINT("2") POINT("1")},
        {GROUP("31", NEW "22") GROUP("32", NEW "31"), GROUP("32", NEW "31") GROUP("31", NEW "22")},
        {FIELD("A", "1") FIELD("A", "2"), FIELD("A", "2") FIELD("A", "1")},
        {FIELD("A", "1") FIELD("B", "0") FIELD("A", "2"), FIELD("A", "2") FIELD("B", "0") FIELD("A", "1")},
        {FIELD("AB", "1") FIELD("A\\x42", "2"), FIELD("A\\x42", "2") FIELD("AB", "1")},
        {FIELD("A", "1") "\t\t(property A \"2\")\n", "\t\t(property A \"2\")\n" FIELD("A", "1")},
        {TEXT("value", "1") TEXT("value", "2"), TEXT("value", "2") TEXT("value", "1")},
        {TEXT("reference", "1") FIELD("Reference", "2"), FIELD("Reference", "2") TEXT("reference", "1")},
        {GROUP("31", NEW "22") GROUP("32", NEW "22"), GROUP("32", NEW "22") GROUP("31", NEW "22")},
        {GROUP("31", NEW "2a") GROUP("32", NEW "2A"), GROUP("32", NEW "2A") GROUP("31", NEW "2a")},
        {GROUP("31", NEW "22") GROUP("32", "{" NEW "22}"), GROUP("32", "{" NEW "22}") GROUP("31", NEW "22")},
        {GROUP("31", "22") GROUP("32", ZERO "22"), GROUP("32", ZERO "22") GROUP("31", "22")}
    };
    char body[2048];
    static CpBoardDifference difference;
    for (size_t i = 0U; i < sizeof rows / sizeof rows[0]; ++i) {
        for (size_t k = 0U; k < 2U; ++k) {
            (void)snprintf(body, sizeof body, PARTS("L:A", PART("1", "22") "%s"), rows[i][k]);
            if (!open_body("", body)) {
                return;
            }
            cp_board_digest(k == 0U ? &old_digest : &new_digest, &board);
        }
        cp_board_digest_compare(&old_digest, &new_digest, &difference);
        check(difference.changed == (i < 4U ? 0U : 1U) && difference.only_layout == (i < 4U),
              "an order that counts is a change");
    }
}

/* Write a group with this number of members, and then two groups with one member. */
static size_t write_groups(char *out, size_t cap, size_t members, bool exchanged)
{
    static const char *const last[] = {GROUP("31", NEW "22") GROUP("32", NEW "22"),
                                       GROUP("32", NEW "22") GROUP("31", NEW "22")};
    CpText text;
    char number[16];
    cp_text_init(&text, out, cap);
    cp_text_add(&text, "(footprint \"L:A\"\n(group \"\" (uuid \"" NEW "30\") (members");
    for (size_t i = 0U; i < members; ++i) {
        (void)snprintf(number, sizeof number, "%08x", (unsigned)i);
        cp_text_add(&text, " \"");
        cp_text_add(&text, number);
        cp_text_add(&text, "-0000-4000-8000-000000000000\"");
    }
    cp_text_add(&text, "))\n");
    cp_text_add(&text, last[exchanged ? 1U : 0U]);
    cp_text_add(&text, ")");
    check(!text.failed, "the text of the groups");
    return text.len;
}

/* The order also counts when there are more names than the table can have. */
static void test_many_names(void)
{
    static const size_t members[] = {0U, 510U, 511U, 512U, 600U};
    static char texts[2][65536];
    for (size_t i = 0U; i < sizeof members / sizeof members[0]; ++i) {
        CpDigestItem items[2];
        for (size_t k = 0U; k < 2U; ++k) {
            const CpObjectText text = {texts[k],
                write_groups(texts[k], sizeof texts[k], members[i], k == 1U)};
            cp_batch_digest_item(text, &items[k]);
        }
        check(items[0].content != items[1].content, "two groups with one member");
    }
}

/* KiCad can write a list on one line that had more. */
static void test_space(void)
{
    static const char *const now[] = {
        "\t(gr_text \"a\\\"  b\"\n\t\t(at 1 2)\n\t\t(uuid \"" NEW "01\")\n\t)\n",
        "\t( gr_text  \"a\\\"  b\"(at 1\t2 )(uuid\n\"" NEW "01\"))\n",
        "\t(gr_text \"a\\\" b\"\n\t\t(at 1 2)\n\t\t(uuid \"" NEW "01\")\n\t)\n",
        "\t(gr_text \"a\\\"  b\"\n\t\t(at 12)\n\t\t(uuid \"" NEW "01\")\n\t)\n"
    };
    /* A quote in a word starts no text, and # is a comment only at the start of a line. */
    static const char *const pairs[][2] = {
        {"(gr_text \"a\"\n# x\n(at 1 2))", "(gr_text \"a\"\n# x (at 1 2)\n)"},
        {"(members \"a\"\n# \"b\"\n)", "(members \"a\" # \"b\"\n)"},
        {"(property 3\"x \"a  b\")", "(property 3\"x \"a b\")"},
        {"(gr_line (start 1 2) (end 3 4))", "(gr_line (start 1 2) (mid 3 4))"},
        {"(gr_line (start 1 2) \"a", "(gr_line (start 1 2) \"b"},
        {"(property 3\"x \"a (b\")", "(property 3\"x \"a(b\")"}
    };
    CpDigestItem items[sizeof now / sizeof now[0]];
    for (size_t i = 0U; i < sizeof now / sizeof now[0]; ++i) {
        const CpObjectText text = {now[i], strlen(now[i])};
        cp_batch_digest_item(text, &items[i]);
        check((items[i].content == items[0].content) == (i < 2U), "the space in an object");
    }
    for (size_t i = 0U; i < sizeof pairs / sizeof pairs[0]; ++i) {
        const CpObjectText left = {pairs[i][0], strlen(pairs[i][0])};
        const CpObjectText right = {pairs[i][1], strlen(pairs[i][1])};
        cp_batch_digest_item(left, &items[0]);
        cp_batch_digest_item(right, &items[1]);
        check(items[0].content != items[1].content, "another value");
    }
}

static bool stop_third(void *context)
{
    size_t *calls = context;
    (*calls)++;
    return *calls == 3U;
}

/* A stop between two edits refuses the batch. */
static void test_stop(void)
{
    static const char body[] = LINE("1", "01");
    CpBoardOp edits[4];
    size_t calls = 0U;
    if (!open_body("", body)) {
        return;
    }
    for (size_t i = 0U; i < 4U; ++i) {
        edits[i] = edit_of(i % 2U == 0U ? CP_EDIT_LOCK : CP_EDIT_UNLOCK, NEW "01");
    }
    cp_platform_set_interrupt(stop_third, &calls);
    (void)refused(edits, 4U, "stopped", 2U);
    cp_platform_set_interrupt(NULL, NULL);
}

static void check_crlf(void)
{
    bool same = true;
    for (size_t i = 0U; i < board.len; ++i) {
        bool feed = (bool)(board.data[i] == '\n');
        bool after_return = (bool)(i > 0U && board.data[i - 1U] == '\r');
        same = (bool)(same && feed == after_return);
    }
    check(same, "each line end is CR LF");
}

/* The line ends of the file stay, also in new text (L9). */
static void test_crlf(const char *boards)
{
    if (!open_file(boards, "all-objects.kicad_pcb") || !use_crlf()) {
        return;
    }
    make_specs();
    static CpBoardOp edits[NEW_OBJECTS + 6];
    memcpy(edits, creates, sizeof creates);
    size_t count = (size_t)NEW_OBJECTS;
    edits[count++] = edit_of(CP_EDIT_UNLOCK, TRACK);
    edits[count++] = edit_of(CP_EDIT_DELETE, TRACK);
    edits[count++] = edit_of(CP_EDIT_UNLOCK, FIX "59");
    edits[count] = turn_by(FIX "59", 33 * DEG);
    count++;
    edits[count] = size_edit(CP_EDIT_SET_LIMIT, NULL, 50000, 0);
    edits[count].limit = CP_LIMIT_PASTE_CLEARANCE;
    count++;
    if (apply(edits, count, "edit a board with CR LF")) {
        check_crlf();
        undo();
    }
    /* A library file has its own line ends. */
    static char other[2U * sizeof library];
    size_t len = 0U;
    for (size_t i = 0U; library[i] != '\0'; ++i) {
        if (library[i] == '\n') {
            other[len++] = '\r';
        }
        other[len++] = library[i];
    }
    CpBoardOp replace[2] = {replace_with(library), replace_with(other)};
    if (!open_body("", small_board) || !use_crlf()) {
        return;
    }
    for (size_t i = 0U; i < 2U; ++i) {
        if (apply(&replace[i], 1U, "replace a footprint on a board with CR LF")) {
            check_crlf();
            undo();
        }
    }
}

/* The batch refuses when its memory or the memory of the board is full. */
static void test_capacity(void)
{
    if (!open_body("", small_board)) {
        return;
    }
    make_specs();
    specs[0].net = "VCC";
    CpBoardOp edits[4] = {move_by(NEW "20", MM, 0), creates[3],
                          text_edit(CP_EDIT_SET_NET, NEW "30", "VCC"), creates[0]};
    size_t needed = 0U;
    check(plan(edits, 4U), "a plan with enough memory");
    needed = batch.memory.len;
    for (size_t size = 0U; size <= needed; size += 7U) {
        cp_board_batch_init(&batch, memory, size);
        bool ok = plan(edits, 4U);
        if (ok || !cp_text_is(error.reason, "limit_exceeded")) {
            check(false, "a small memory is refused");
            break;
        }
    }
    cp_board_batch_init(&batch, memory, sizeof memory);
    board.capacity = board.len + 10U;
    (void)refused(edits, 4U, "limit_exceeded", SIZE_MAX);
    board.capacity = sizeof board_text - 1U;
}

/* A footprint with its own groups: a locked one with a line, and one with only a
 * circle in it. */
static const char grouped[] =
    "\t(footprint \"L:G\"\n\t\t(layer \"F.Cu\")\n\t\t(uuid \"" NEW "20\")\n\t\t(at 50 40)\n"
    "\t\t(fp_line\n\t\t\t(start -1 0)\n\t\t\t(end 1 0)\n\t\t\t(layer \"F.SilkS\")\n"
    "\t\t\t(uuid \"" NEW "21\")\n\t\t)\n"
    "\t\t(fp_circle\n\t\t\t(center 0 0)\n\t\t\t(end 1 0)\n\t\t\t(layer \"F.SilkS\")\n"
    "\t\t\t(uuid \"" NEW "22\")\n\t\t)\n"
    "\t\t(fp_poly\n\t\t\t(pts\n\t\t\t\t(xy 0 0) (xy 1 0) (xy 1 1)\n\t\t\t)\n"
    "\t\t\t(locked yes)\n\t\t\t(layer \"F.SilkS\")\n\t\t\t(uuid \"" NEW "23\")\n\t\t)\n"
    "\t\t(group \"a\"\n\t\t\t(uuid \"" NEW "24\")\n\t\t\t(locked yes)\n"
    "\t\t\t(members \"" NEW "21\")\n\t\t)\n"
    "\t\t(group \"b\"\n\t\t\t(uuid \"" NEW "25\")\n\t\t\t(members \"" NEW "22\")\n\t\t)\n"
    "\t\t(group \"c\"\n\t\t\t(uuid \"" NEW "26\")\n\t\t\t(members \"" NEW "25\")\n\t\t)\n"
    "\t\t(group \"d\"\n\t\t\t(uuid \"" NEW "27\")\n\t\t\t(members \"" NEW "26\" \"" NEW "28\")\n\t\t)\n"
    "\t\t(fp_line\n\t\t\t(start 0 1)\n\t\t\t(end 1 1)\n\t\t\t(layer \"F.SilkS\")\n"
    "\t\t\t(uuid \"" NEW "28\")\n\t\t)\n"
    "\t)\n"
    "\t(gr_line\n\t\t(start 0 0)\n\t\t(end 1 0)\n\t\t(layer \"F.SilkS\")\n\t\t(uuid \"" NEW "30\")\n\t)\n"
    "\t(gr_line\n\t\t(start 0 5)\n\t\t(end 1 5)\n\t\t(layer \"F.SilkS\")\n\t\t(uuid \"" NEW "30\")\n\t)\n";

/* The groups in a footprint protect and lose their members as groups of the
 * board do. */
static void test_inner_groups(void)
{
    if (!open_body("", grouped)) {
        return;
    }
    CpBoardOp edit = move_by(NEW "21", MM, 0);
    check(refused(&edit, 1U, "object_locked", 0U)
              && strcmp(batch.conflict, "group " NEW "24") == 0,
          "the locked group in the footprint is named");
    edit.kind = CP_EDIT_DELETE;
    (void)refused(&edit, 1U, "object_locked", 0U);
    edit = move_by(NEW "23", MM, 0);
    /* The lock of each group in the chain protects the circle. */
    static const char *const chain[] = {NEW "25", NEW "26", NEW "27"};
    for (size_t i = 0U; i < 3U; ++i) {
        CpBoardOp both[2] = {edit_of(CP_EDIT_LOCK, chain[i]), move_by(NEW "22", MM, 0)};
        check(refused(both, 2U, "object_locked", 1U)
                  && strstr(batch.conflict, chain[i]) != NULL,
              "a locked group around other groups");
        both[1].kind = CP_EDIT_DELETE;
        (void)refused(both, 2U, "object_locked", 1U);
    }
    check(refused(&edit, 1U, "object_locked", 0U)
              && strcmp(batch.conflict, "fp_poly " NEW "23") == 0,
          "the locked polygon in the footprint is named");
    edit = edit_of(CP_EDIT_DELETE, NEW "22");
    if (apply(&edit, 1U, "delete the last member of a group in a footprint")) {
        check(!has(NEW "22") && !has(NEW "25") && !has(NEW "26") && has(NEW "24")
                  && has("(members \"" NEW "28\")"),
              "the empty groups are gone and the other groups stay");
        undo();
    }
    CpBoardOp gone[2] = {edit, edit_of(CP_EDIT_DELETE, NEW "28")};
    if (apply(gone, 2U, "delete all members of nested groups in a footprint")) {
        check(!has(NEW "27") && !has(NEW "28") && has(NEW "24"), "the outer group is gone too");
        undo();
    }
    /* A group in a footprint goes with its last member, not at the end. */
    gone[1] = edit_of(CP_EDIT_LOCK, NEW "25");
    (void)refused(gone, 2U, "object_not_found", 1U);
    edit = move_by(NEW "30", MM, 0);
    (void)refused(&edit, 1U, "object_ambiguous", 0U);
    CpBoardPoint points[3] = {{0, 0}, {MM, 0}, {MM, MM}};
    CpBoardOp both[2] = {edit_of(CP_EDIT_UNLOCK, NEW "23"),
                         edit_of(CP_EDIT_SET_POINTS, NEW "23")};
    both[1].points = points;
    both[1].point_count = 3U;
    (void)refused(both, 2U, "edit_unsupported", 1U);
}

static const char two_inner[] =
    "\t(footprint \"L:G\"\n\t\t(layer \"F.Cu\")\n\t\t(uuid \"" NEW "20\")\n\t\t(at 50 40)\n"
    "\t\t(fp_line\n\t\t\t(start -1 0)\n\t\t\t(end 1 0)\n\t\t\t(layer \"F.SilkS\")\n"
    "\t\t\t(uuid \"" NEW "21\")\n\t\t)\n"
    "\t\t(fp_line\n\t\t\t(start -1 1)\n\t\t\t(end 1 1)\n\t\t\t(layer \"F.SilkS\")\n"
    "\t\t\t(uuid \"" NEW "22\")\n\t\t)\n"
    "\t\t(group \"a\"\n\t\t\t(uuid \"" NEW "24\")\n\t\t\t%s(members \"" NEW "21\" \"" NEW "22\")\n\t\t)\n"
    "\t\t(group \"b\"\n\t\t\t(uuid \"%s\")\n\t\t\t%s(members \"" NEW "21\")\n\t\t)\n"
    "\t\t(group \"c\"\n\t\t\t(uuid \"" NEW "26\")\n\t\t\t(members \"" NEW "25\")\n\t\t)\n"
    "\t)\n";

/* Two groups of a footprint name a line. Vary the locked group and the UUID of the
 * second group. */
static void test_two_inner_groups(void)
{
    static char body[4096];
    static const char lock[] = "(locked yes)\n\t\t\t";
    CpBoardOp edit = move_by(NEW "21", MM, 0);
    (void)snprintf(body, sizeof body, two_inner, "", NEW "25", lock);
    if (open_body("", body)) {
        check(refused(&edit, 1U, "object_locked", 0U)
                  && strcmp(batch.conflict, "group " NEW "25") == 0,
              "the last group in the footprint has the line");
        edit.kind = CP_EDIT_UNLOCK;
        check(refused(&edit, 1U, "object_locked", 0U)
                  && strcmp(batch.conflict, "group " NEW "25") == 0,
              "a line in a locked group of a footprint cannot be unlocked");
    }
    (void)snprintf(body, sizeof body, two_inner, lock, NEW "25", "");
    if (open_body("", body)) {
        edit.kind = CP_EDIT_DELETE;
        if (apply(&edit, 1U, "delete a line that two groups of a footprint name")) {
            check(!has(NEW "21") && !has(NEW "25") && !has(NEW "26")
                      && has("(members \"" NEW "22\")"),
                  "both groups of the footprint lose the line");
            undo();
        }
    }
    (void)snprintf(body, sizeof body, two_inner, "", NEW "24", "");
    if (open_body("", body)) {
        (void)refused(&edit, 1U, "object_ambiguous", 0U);
        edit = edit_of(CP_EDIT_DELETE, NEW "22");
        (void)refused(&edit, 1U, "object_ambiguous", 0U);
    }
}

/* A field on copper and one on the silkscreen, and a zone of a footprint or of
 * the board with copper. */
static bool open_filled(bool nested)
{
    static char body[8192];
    static const char zone[] = "\t(zone\n\t\t(net \"GND\")\n\t\t(layer \"F.Cu\")\n"
        "\t\t(uuid \"" NEW "60\")\n\t\t(hatch edge 0.5)\n\t\t(connect_pads\n\t\t\t(clearance 0.2)\n\t\t)\n"
        "\t\t(min_thickness 0.25)\n\t\t(fill yes\n\t\t\t(thermal_gap 0.3)\n"
        "\t\t\t(thermal_bridge_width 0.3)\n\t\t)\n"
        "\t\t(polygon\n\t\t\t(pts\n\t\t\t\t(xy 0 0) (xy 9 0) (xy 9 9)\n\t\t\t)\n\t\t)\n"
        "\t\t(filled_polygon\n\t\t\t(layer \"F.Cu\")\n\t\t\t(pts\n"
        "\t\t\t\t(xy 0 0) (xy 9 0) (xy 9 9)\n\t\t\t)\n\t\t)\n\t)\n";
    static const char field[] = "\t\t(property \"Note\" \"x\"\n\t\t\t(at 0 3 90)\n"
        "\t\t\t(layer \"F.Cu\")\n\t\t\t(uuid \"" NEW "26\")\n\t\t\t(effects\n\t\t\t\t(font\n"
        "\t\t\t\t\t(size 1 1)\n\t\t\t\t\t(thickness 0.15)\n\t\t\t\t)\n\t\t\t)\n\t\t)\n";
    const char *path = strstr(small_board, "\t\t(path");
    const char *end = strstr(small_board, "\t)\n\t(segment");
    const char *groups = strstr(small_board, "\t(group");
    (void)snprintf(body, sizeof body, "%.*s%s%.*s%s%.*s%s%s", (int)(path - small_board),
        small_board, field, (int)(end - path), path, nested ? zone : "", (int)(groups - end),
        end, nested ? "" : zone, groups);
    return open_body("", body);
}

/* refill_needed is true when a change can make the copper of a zone wrong. */
static void test_refill(void)
{
    CpBoardOp edits[] = {move_by(NEW "20", MM, 0), move_by(NEW "30", MM, 0),
        edit_of(CP_EDIT_DELETE, NEW "31"), text_edit(CP_EDIT_SET_NET, NEW "30", "VCC"),
        edit_of(CP_EDIT_HIDE, NEW "26"), text_edit(CP_EDIT_SET_LAYER, NEW "23", "F.Cu"),
        size_edit(CP_EDIT_SET_LIMIT, NULL, 300000, 0),
        size_edit(CP_EDIT_SET_LIMIT, NULL, 300000, 0),
        size_edit(CP_EDIT_SET_LIMIT, NULL, 300000, 0),
        size_edit(CP_EDIT_SET_LIMIT, NULL, 300000, 0),
        /* These do not touch copper. */
        move_by(NEW "21", MM, 0), edit_of(CP_EDIT_HIDE, NEW "21"),
        edit_of(CP_EDIT_LOCK, NEW "30"), size_edit(CP_EDIT_SET_LIMIT, NULL, 50000, 0),
        size_edit(CP_EDIT_SET_LIMIT, NULL, MM, 0)};
    const size_t copper = 10U;
    edits[6].limit = CP_LIMIT_MIN_CLEARANCE;
    edits[7].limit = CP_LIMIT_MIN_COPPER_EDGE_CLEARANCE;
    edits[8].limit = CP_LIMIT_MIN_CONNECTION;
    edits[9].limit = CP_LIMIT_MIN_HOLE_CLEARANCE;
    edits[13].limit = CP_LIMIT_MASK_CLEARANCE;
    edits[14].limit = CP_LIMIT_MIN_SILK_CLEARANCE;
    project_text = project;
    for (size_t round = 0U; round < 3U; ++round) {
        if (round == 2U ? !open_body("", small_board) : !open_filled(round == 1U)) {
            break;
        }
        for (size_t i = 0U; i < sizeof edits / sizeof edits[0]; ++i) {
            if (round == 2U && i == 4U) {
                continue;
            }
            check(plan(&edits[i], 1U) && batch.refill_needed == (round < 2U && i < copper),
                  "the zones need a fill only after a change of copper");
        }
        /* A new track and a new line on silkscreen. */
        make_specs();
        check(plan(&creates[0], 1U) && batch.refill_needed == (round < 2U)
                  && plan(&creates[6], 1U) && !batch.refill_needed,
              "the zones need a fill after new copper");
    }
    project_text = NULL;
}

/* A library zone with copper needs a new fill on a board that had none. */
static void test_refill_library(void)
{
    static const char fill[] = "\n\t\t(filled_polygon (layer \"F.Cu\") (pts (xy 0 0) (xy 1 0) (xy 1 1)))";
    static const char end[] = "\n\t)\n\t(embedded_fonts";
    static char text[8192];
    const char *place = strstr(library, end);
    const char *rules = strstr(library, "\n\t\t(keepout");
    const char *rest = strstr(library, "\n\t\t(fill");
    for (size_t i = 0U; i < 2U; ++i) {
        (void)snprintf(text, sizeof text, "%.*s%.*s%s%s", (int)(rules - library), library,
                       (int)(place - rest), rest, i == 0U ? fill : "", place);
        CpBoardOp edits[2] = {replace_with(text), move_by(NEW "30", MM, 0)};
        check(open_body("", small_board) && plan(edits, 1U) && batch.refill_needed == (i == 0U)
                  && plan(edits, 2U) && batch.refill_needed == (i == 0U)
                  && plan(&edits[1], 1U) && !batch.refill_needed,
              "a library zone with copper needs a new fill");
    }
}

/* Edits that return to the old text are no change. */
static void test_no_change(void)
{
    if (!open_filled(false)) {
        return;
    }
    CpBoardOp edits[4] = {edit_of(CP_EDIT_HIDE, NEW "26"), edit_of(CP_EDIT_SHOW, NEW "26"),
                          move_by(NEW "30", MM, 0), move_by(NEW "30", -MM, 0)};
    check(plan(edits, 4U) && batch.count == 0U && batch.result == batch.base
              && !batch.refill_needed,
          "reverted edits are not listed");
    CpBoardOp limit = size_edit(CP_EDIT_SET_LIMIT, NULL, 200000, 0);
    limit.limit = CP_LIMIT_MIN_TRACK_WIDTH;
    project_text = project;
    check(plan(&limit, 1U) && batch.project_len == 0U, "a limit with its value from before");
    limit.width++;
    check(plan(&limit, 1U) && batch.project_len > 0U, "a limit with a new value");
    project_text = NULL;
}

/* The absolute form: an object goes to a point or gets an angle. */
static void test_absolute(void)
{
    if (!open_body("", small_board)) {
        return;
    }
    CpBoardOp edit = move_by(NEW "30", 3 * MM, 4 * MM);
    edit.absolute = true;
    if (apply(&edit, 1U, "move a track to a point")) {
        check_replaced("(start 1 1)\n\t\t(end 5 1)", "(start 3 4)\n\t\t(end 7 4)",
                       "the start of the track is at the point");
        undo();
    }
    edit.uuid = NEW "20";
    if (apply(&edit, 1U, "move a footprint to a point")) {
        check_replaced("(at 50 40 90)", "(at 3 4 90)", "the footprint is at the point");
        undo();
    }
    edit.uuid = NEW "23";
    (void)refused(&edit, 1U, "edit_unsupported", 0U);
    static const int64_t angles[] = {INT64_MAX, INT64_MIN, 360 * DEG + 1, -360 * DEG - 1};
    for (size_t i = 0U; i < 8U; ++i) {
        edit = turn_by(NEW "20", angles[i / 2U]);
        edit.absolute = (bool)(i % 2U == 0U);
        (void)refused(&edit, 1U, "invalid_angle", 0U);
    }
    edit = turn_by(NEW "20", 360 * DEG);
    check(plan(&edit, 1U) && batch.count == 0U, "one turn is no change");
    edit = turn_by(NEW "20", 90 * DEG);
    edit.absolute = true;
    check(plan(&edit, 1U) && batch.result == batch.base, "a footprint with the angle already");
    edit.uuid = NEW "30";
    (void)refused(&edit, 1U, "edit_unsupported", 0U);
}

/* A new object with a wrong value. The reason names what is wrong. */
typedef struct {
    size_t base;
    const char *reason;
    size_t count;
    const char *layer;
    const char *last_layer;
    int32_t width;
    int32_t size;
    int32_t drill;
} WrongNew;

static void test_wrong_new(void)
{
    static const WrongNew wrong[] = {
        {0U, "invalid_points", 3U, "F.Cu", NULL, MM, 0, 0},
        {0U, "layer_not_copper", 2U, "F.SilkS", NULL, MM, 0, 0},
        {0U, "layer_not_found", 2U, "In7.Cu", NULL, MM, 0, 0},
        {0U, "invalid_width", 2U, "F.Cu", NULL, 0, 0, 0},
        {1U, "invalid_points", 2U, "F.Cu", NULL, MM, 0, 0},
        {2U, "invalid_via", 1U, NULL, NULL, 0, 300000, 300000},
        {2U, "invalid_via", 1U, "F.Cu", "F.Cu", 0, 600000, 300000},
        {2U, "layer_not_copper", 1U, "F.Cu", "In7.Cu", 0, 600000, 300000},
        {2U, "invalid_via", 1U, "In1.Cu", NULL, 0, 600000, 300000},
        {2U, "invalid_via", 1U, "F.Cu,B.Cu", NULL, 0, 600000, 300000},
        {2U, "invalid_via", 1U, "\"F.Cu\"", NULL, 0, 600000, 300000},
        {3U, "invalid_points", 2U, "F.Cu", NULL, 0, 0, 0},
        {5U, "layer_not_found", 2U, "User.9", NULL, MM, 0, 0},
        {5U, "invalid_width", 2U, "F.SilkS", NULL, 0, 0, 0},
        {10U, "invalid_text", 1U, "F.SilkS", NULL, MM, MM, 0},
        {10U, "layer_not_found", 1U, "User.9", NULL, MM / 10, MM, 0},
        {5U, "layer_not_found", 2U, "\"F.SilkS\"", NULL, MM, 0, 0},
        {0U, "layer_not_found", 2U, "\"F.Cu\"", NULL, MM, 0, 0},
        {2U, "layer_not_copper", 1U, "F.Cu", "\"B.Cu\"", 0, 600000, 300000},
        {0U, "outside_range", 2U, "F.Cu", NULL, INT32_MAX, 0, 0},
        {2U, "outside_range", 1U, NULL, NULL, 0, INT32_MAX, 300000}
    };
    if (!open_body("", small_board)) {
        return;
    }
    for (size_t i = 0U; i < sizeof wrong / sizeof wrong[0]; ++i) {
        make_specs();
        CpObjectSpec *spec = &specs[wrong[i].base];
        spec->point_count = wrong[i].count;
        spec->layer = wrong[i].layer;
        spec->last_layer = wrong[i].last_layer;
        spec->width = wrong[i].width;
        spec->size = wrong[i].size;
        spec->drill = wrong[i].drill;
        if (!refused(&creates[wrong[i].base], 1U, wrong[i].reason, 0U)) {
            printf("  new object %lu\n", (unsigned long)i);
        }
    }
    /* A via through the board can name one of its two ends. */
    static const char *const ends[3] = {NULL, "F.Cu", "B.Cu"};
    for (size_t i = 0U; i < 3U; ++i) {
        make_specs();
        specs[2].layer = ends[i];
        specs[2].last_layer = NULL;
        bool planned = plan(&creates[2], 1U);
        const char *made = batch.memory.data + batch.patches[0].new_text;
        check(planned && strstr(made, "(via\n") != NULL
                  && strstr(made, "(layers \"F.Cu\" \"B.Cu\")") != NULL,
              "a via through the board");
    }
    static const int32_t letters[2] = {999, 250000001};
    for (size_t i = 0U; i < 2U; ++i) {
        make_specs();
        specs[10].size = letters[i];
        specs[10].width = 100;
        (void)refused(&creates[10], 1U, "invalid_text", 0U);
    }
    /* KiCad gives a line and an arc of width 0 another width. A filled area keeps it. */
    static const size_t shapes[3] = {5U, 8U, 9U};
    for (size_t i = 0U; i < 3U; ++i) {
        make_specs();
        specs[shapes[i]].width = 0;
        specs[shapes[i]].filled = true;
        CpBoardOp *shape = &creates[shapes[i]];
        check(i < 2U ? refused(shape, 1U, "invalid_width", 0U) : plan(shape, 1U),
              "the width 0 is only for an area");
    }
    make_specs();
    specs[3].name = "\xff";
    (void)refused(&creates[3], 1U, "invalid_text", 0U);
    make_specs();
    specs[3].priority = (uint32_t)INT32_MAX + 1U;
    (void)refused(&creates[3], 1U, "invalid_zone", 0U);
    CpBoardPoint loop[4] = {{0, 0}, {MM, 0}, {MM, MM}, {0, 0}};
    make_specs();
    specs[3].points = loop;
    (void)refused(&creates[3], 1U, "invalid_points", 0U);
    specs[9].points = loop;
    check(plan(&creates[9], 1U), "KiCad keeps the last point of a graphic polygon");
    loop[1] = loop[0];
    (void)refused(&creates[9], 1U, "invalid_points", 0U);
    CpBoardPoint line[3] = {{0, 0}, {MM, MM}, {2 * MM, 2 * MM}};
    make_specs();
    /* KiCad writes a UUID in small letters. */
    specs[0].uuid = "ABCDEF00-0000-4000-8000-0000000000AB";
    if (apply(creates, 1U, "a new object with large letters in its UUID")) {
        check(has("(uuid \"abcdef00-0000-4000-8000-0000000000ab\")"), "small letters");
        undo();
    }
    make_specs();
    specs[1].points = line;
    (void)refused(&creates[1], 1U, "invalid_points", 0U);
    line[1] = line[0];
    specs[0].points = line;
    (void)refused(&creates[0], 1U, "invalid_points", 0U);
    line[1].x = -INT32_MAX;
    (void)refused(&creates[0], 1U, "outside_range", 0U);
    make_specs();
    specs[3].clearance = INT32_MAX;
    (void)refused(&creates[3], 1U, "outside_range", 0U);
    make_specs();
    specs[3].min_thickness = 0;
    (void)refused(&creates[3], 1U, "invalid_zone", 0U);
    specs[3].type = CP_NAME_FOOTPRINT;
    (void)refused(&creates[3], 1U, "invalid_type", 0U);
    specs[2].micro = true;
    specs[2].net = "GND";
    specs[9].net = "GND";
    CpBoardOp nets[2] = {creates[2], creates[9]};
    if (apply(nets, 2U, "a new microvia and polygon with a net")) {
        check(has("(via micro\n"), "the microvia");
        undo();
    }
}

/* The board or its memory changes between the preview and the exchange. */
static void test_exchange(void)
{
    if (!open_body("", small_board)) {
        return;
    }
    CpBoardOp edit = text_edit(CP_EDIT_SET_TEXT, NEW "22", "a much longer value of the part");
    check(plan(&edit, 1U), "a plan with a longer result");
    board.capacity = board.len + 1U;
    check(!cp_board_batch_apply(&batch, &board, &after, &error)
              && cp_text_is(error.reason, "limit_exceeded")
              && memcmp(before, board.data, board.len) == 0,
          "a result without space changes nothing");
    board.capacity = sizeof board_text - 1U;
    /* A fault in the memory of the batch after the preview. */
    char *text = &batch.memory.data[batch.patches[0].new_text + 1U];
    char kept = *text;
    *text = '#';
    check(!cp_board_batch_apply(&batch, &board, &after, &error)
              && cp_text_is(error.reason, "result_mismatch")
              && memcmp(before, board.data, board.len) == 0,
          "a result that is not the preview is taken back");
    *text = kept;
    check(plan(&edit, 1U) && cp_board_batch_apply(&batch, &board, &after, &error),
          "the same edit without the fault");
    board.data[2] = '#';
    check(!cp_board_batch_undo(&batch, &board, &error)
              && cp_text_is(error.reason, "board_changed"),
          "undo refuses a board that changed after the batch");
}

/* A zone on another layer than copper needs a fill too. */
static void test_refill_mask(void)
{
    static char body[8192];
    if (!open_filled(false)) {
        return;
    }
    const char *start = strstr(board.data, "\t(footprint");
    const char *zone = strstr(board.data, "(layer \"F.Cu\")\n\t\t(uuid \"" NEW "60\")");
    (void)snprintf(body, sizeof body, "%.*s(layer \"F.Mask\")%.*s", (int)(zone - start), start,
                   (int)(strrchr(board.data, ')') - zone - 14), zone + 14);
    CpBoardOp edit = move_by(NEW "60", MM, 0);
    check(open_body("", body) && plan(&edit, 1U) && batch.refill_needed,
          "a zone on the mask needs a fill");
}

/* The outline and the margin of the board limit the copper of a zone too. */
static void test_refill_outline(void)
{
    static const char *const layers[] = {"Edge.Cuts", "Margin", "F.SilkS"};
    static char body[8192];
    for (size_t i = 0U; i < 3U; ++i) {
        if (!open_filled(false)) {
            return;
        }
        const char *start = strstr(board.data, "\t(footprint");
        (void)snprintf(body, sizeof body, "\t(gr_line (start 0 0) (end 9 0) (stroke (width 0.1)"
            " (type solid)) (layer \"%s\") (uuid \"" NEW "70\"))\n%.*s", layers[i],
            (int)(strstr(start, "\t(embedded_fonts") - start), start);
        CpBoardOp edit = move_by(NEW "70", MM, 0);
        check(open_body("", body) && plan(&edit, 1U) && batch.refill_needed == (i < 2U),
              "a line on the outline or the margin");
    }
}

/* Locks of a small group between the edits of a large group. A lock of the small
 * group must not make each member read the large group again, so these locks take
 * about the same time as locks of a track. */
static void test_many_locks(void)
{
    enum { MEMBERS = 24000, ROUNDS = 5000 };
    static char body[BOARD_CAP];
    static char uuids[ROUNDS][CP_OBJECT_UUID_CAP];
    static CpBoardOp edits[3 * ROUNDS];
    size_t len = 0U;
    for (size_t i = 0U; i < (size_t)ROUNDS; ++i) {
        (void)snprintf(uuids[i], sizeof uuids[i], "77777777-0000-4000-8000-%012lu",
                       (unsigned long)i);
        len += (size_t)snprintf(body + len, sizeof body - len,
            "\t(segment (start 0 1) (end 0 2) (width 0.2) (layer \"F.Cu\") (uuid \"%s\"))\n",
            uuids[i]);
        edits[3U * i] = edit_of(CP_EDIT_LOCK, NEW "41");
        edits[3U * i + 1U] = edit_of(CP_EDIT_UNLOCK, NEW "41");
        edits[3U * i + 2U] = move_by(uuids[i], MM, 0);
    }
    len += (size_t)snprintf(body + len, sizeof body - len,
        "\t(segment (start 0 1) (end 0 2) (width 0.2) (layer \"F.Cu\") (uuid \"" NEW "31\"))\n"
        "\t(group \"small\" (uuid \"" NEW "41\") (members \"" NEW "32\"))\n"
        "\t(group \"large\" (uuid \"" NEW "40\") (members");
    for (size_t i = 0U; i < (size_t)MEMBERS; ++i) {
        len += (size_t)snprintf(body + len, sizeof body - len,
                                " \"77777777-0000-4000-8000-%012lu\"", (unsigned long)i);
    }
    (void)snprintf(body + len, sizeof body - len, "))\n");
    if (!open_body("", body)) {
        return;
    }
    clock_t times[2] = {0, 0};
    for (size_t round = 0U; round < 2U; ++round) {
        for (size_t i = 0U; i < 3U * (size_t)ROUNDS; ++i) {
            edits[i].uuid = i % 3U == 2U ? edits[i].uuid : round == 0U ? NEW "31" : NEW "41";
        }
        clock_t start = clock();
        check(plan(edits, 3U * (size_t)ROUNDS) && batch.count == (size_t)ROUNDS,
              "locks between the edits of a large group");
        times[round] = clock() - start;
    }
    check(times[1] < 4 * times[0] + CLOCKS_PER_SEC, "the time for the locks of another group");
}

/* KiCad cuts a text or barcode with a knockout out of a filled zone. */
static void test_refill_knockout(void)
{
#define WORDS(layer, words) "\t(gr_text \"" words "\" (at 1 1) (layer \"F.SilkS\"" layer ")" \
    " (uuid \"" NEW "70\") " LETTERS ")\n"
#define CODE(hidden) "\t(barcode (at 1 1 0) (layer \"F.SilkS\") (size 5 5) (text \"a\")" \
    " (text_height 1) (type qr) (ecc_level L) (hide no) (knockout " hidden ") (uuid \"" NEW "70\"))\n"
    static const char *const objects_with[] = {WORDS(" knockout", "a"), CODE("yes"),
                                               WORDS("", "knockout"), CODE("no")};
    static char body[8192];
    for (size_t i = 0U; i < 4U; ++i) {
        if (!open_filled(false)) {
            return;
        }
        const char *begin = strstr(board.data, "\t(footprint");
        (void)snprintf(body, sizeof body, "%s%.*s", objects_with[i],
                       (int)(strstr(begin, "\t(embedded_fonts") - begin), begin);
        CpBoardOp edit = move_by(NEW "70", MM, 0);
        check(open_body("", body) && plan(&edit, 1U) && batch.refill_needed == (i < 2U),
              "only a knockout changes the fill");
    }
#undef WORDS
#undef CODE
}

/* Many edits of the members of nested groups. The time for the groups does not
 * grow with the number of edits. */
static void test_many_members(void)
{
    enum { MEMBERS = 12000, EACH = 3 };
    static char body[BOARD_CAP];
    static char uuids[MEMBERS][CP_OBJECT_UUID_CAP];
    static CpBoardOp edits[MEMBERS];
    size_t len = 0U;
    for (size_t i = 0U; i < (size_t)MEMBERS; ++i) {
        (void)snprintf(uuids[i], sizeof uuids[i], "77777777-0000-4000-8000-%012lu",
                       (unsigned long)i);
        len += (size_t)snprintf(body + len, sizeof body - len,
            "\t(segment (start %lu 1) (end 0 2) (width 0.2) (layer \"F.Cu\") (uuid \"%s\"))\n",
            (unsigned long)(i % 100U), uuids[i]);
        /* The even objects go, and the odd ones move. */
        edits[i] = i % 2U == 0U ? edit_of(CP_EDIT_DELETE, uuids[i]) : move_by(uuids[i], MM, 0);
    }
    /* The last object of each small group is the only one with an odd number, or
     * the only one with an even number. */
    for (size_t i = 0U; i < (size_t)MEMBERS; i += (size_t)EACH) {
        len += (size_t)snprintf(body + len, sizeof body - len,
            "\t(group \"\" (uuid \"88888888-0000-4000-8000-%012lu\") (members \"%s\" \"%s\" \"%s\"))\n",
            (unsigned long)i, uuids[i], uuids[i + 1U], uuids[i + 2U]);
    }
    len += (size_t)snprintf(body + len, sizeof body - len, "\t(group \"all\" (uuid \"" NEW "41\") (members");
    for (size_t i = 0U; i < (size_t)MEMBERS; i += (size_t)EACH) {
        len += (size_t)snprintf(body + len, sizeof body - len,
                                " \"88888888-0000-4000-8000-%012lu\"", (unsigned long)i);
    }
    (void)snprintf(body + len, sizeof body - len, "))\n");
    if (!open_body("", body)) {
        return;
    }
    clock_t start = clock();
    bool ok = apply(edits, (size_t)MEMBERS, "edit each member of many groups");
    check((clock() - start) / CLOCKS_PER_SEC < 20, "the time for the members of many groups");
    if (ok) {
        check(batch.count == (size_t)MEMBERS + (size_t)MEMBERS / (size_t)EACH,
              "each object and each small group changes one time");
        check(!has(uuids[0]) && has(uuids[1]) && has("(members \"77777777-0000-4000-8000-000000000001\")"),
              "the groups keep the objects that stay");
        undo();
    }
    CpBoardOp lock[2] = {edit_of(CP_EDIT_LOCK, NEW "41"), edits[1]};
    (void)refused(lock, 2U, "object_locked", 1U);
}

/* One edit in a footprint with many groups reads the footprint a few times, not
 * one time for each group. */
static void test_many_inner_groups(void)
{
    enum { GROUPS = 16000 };
    static char body[BOARD_CAP];
    size_t len = (size_t)snprintf(body, sizeof body,
        "\t(footprint \"L:G\"\n\t\t(layer \"F.Cu\")\n\t\t(uuid \"" NEW "20\")\n\t\t(at 50 40)\n"
        "\t\t(fp_line (start -1 0) (end 1 0) (layer \"F.SilkS\") (uuid \"" NEW "21\"))\n"
        "\t\t(fp_line (start -1 1) (end 1 1) (layer \"F.SilkS\") (uuid \"" NEW "22\"))\n");
    for (size_t i = 0U; i <= (size_t)GROUPS; ++i) {
        len += (size_t)snprintf(body + len, sizeof body - len,
            "\t\t(group \"\" (uuid \"88888888-0000-4000-8000-%012lu\") (members \"%s\"))\n",
            (unsigned long)i, i == (size_t)GROUPS ? NEW "21" : NEW "22");
    }
    (void)snprintf(body + len, sizeof body - len, "\t)\n");
    CpBoardOp edits[2] = {move_by(NEW "21", MM, 0), edit_of(CP_EDIT_DELETE, NEW "21")};
    if (open_body("", body) && apply(edits, 2U, "edit a footprint with many groups")) {
        check(!has(NEW "21") && has(NEW "22") && !has("88888888-0000-4000-8000-000000016000")
                  && has("88888888-0000-4000-8000-000000015999"),
              "only the group of the deleted line is gone");
        undo();
    }
}

/* Many edits in one batch, in a mixed order. */
static void test_many(void)
{
    enum { COUNT = 4000 };
    static char body[BOARD_CAP];
    static char uuids[COUNT][CP_OBJECT_UUID_CAP];
    static CpBoardOp edits[COUNT];
    size_t len = 0U;
    for (size_t i = 0U; i < (size_t)COUNT; ++i) {
        (void)snprintf(uuids[i], sizeof uuids[i], "77777777-0000-4000-8000-%012lu",
                       (unsigned long)i);
        len += (size_t)snprintf(body + len, sizeof body - len,
            "\t(segment\n\t\t(start %lu 1)\n\t\t(end %lu 2)\n\t\t(width 0.2)\n\t\t(layer \"F.Cu\")\n"
            "\t\t(net \"\")\n\t\t(uuid \"%s\")\n\t)\n",
            (unsigned long)(i % 100U), (unsigned long)(i % 90U), uuids[i]);
    }
    if (!open_body("", body)) {
        return;
    }
    for (size_t i = 0U; i < (size_t)COUNT; ++i) {
        size_t pick = (i * 1237U) % (size_t)COUNT;
        edits[i] = move_by(uuids[pick], (int32_t)(i % 7U) * 1111111, 123);
        if (i % 5U == 0U) {
            edits[i] = edit_of(CP_EDIT_DELETE, uuids[pick]);
        } else if (i % 5U == 1U) {
            edits[i] = size_edit(CP_EDIT_SET_WIDTH, uuids[pick], 123456, 0);
        }
    }
    if (apply(edits, (size_t)COUNT, "many edits")) {
        check(batch.count == (size_t)COUNT, "each object changes one time");
        undo();
    }
}

/* A copy of a changed board. The list of changes must explain every difference
 * to the source file. */
static void test_copy(const char *work)
{
    char source[CP_PATH_CAP];
    char copy[CP_PATH_CAP];
    char out[CP_PATH_CAP];
    (void)snprintf(source, sizeof source, "%s/batch-source.kicad_pcb", work);
    (void)snprintf(copy, sizeof copy, "%s/batch-copy.kicad_pcb", work);
    (void)remove(copy);
    /* The copy reads the file in parts. The changes are near the start and the
     * end of a longer board. */
    static char body[BOARD_CAP / 2];
    size_t used = 0U;
    const char *track = strstr(small_board, "\t(segment");
    (void)memcpy(body, small_board, (size_t)(track - small_board));
    used = (size_t)(track - small_board);
    for (int i = 0; i < 500; ++i) {
        used += (size_t)snprintf(body + used, sizeof body - used,
            "\t(segment\n\t\t(start %d 9)\n\t\t(end %d 9)\n\t\t(width 0.2)\n\t\t(layer \"B.Cu\")\n"
            "\t\t(net \"VCC\")\n\t\t(uuid \"99999999-0000-4000-9000-%012d\")\n\t)\n", i, i + 1, i);
    }
    (void)snprintf(body + used, sizeof body - used, "%s", track);
    if (!open_body("", body)) {
        return;
    }
    FILE *file = fopen(source, "wb");
    bool wrote = (bool)(file != NULL && fwrite(board.data, 1U, board.len, file) == board.len
                        && fclose(file) == 0);
    check(wrote, "write the source of the copy");
    make_specs();
    CpBoardOp edits[4] = {move_by(NEW "20", MM, 0), creates[0],
                          edit_of(CP_EDIT_DELETE, NEW "31"),
                          size_edit(CP_EDIT_SET_WIDTH, NEW "30", MM, 0)};
    CpBoardCopyRequest request = {source, copy, &board, board.hash, {0U, 0U, 0U}};
    check(cp_board_copy_write_batch(&request, NULL, 0U, out, &error),
          "a copy without a change");
    (void)remove(copy);
    if (!apply(edits, 4U, "edit the board before its copy")) {
        return;
    }
    check(batch.count == 5U, "the group of the via is a change too");
    check(!cp_board_copy_write_batch(&request, batch.changes, batch.count - 1U, out, &error)
              && cp_text_is(error.reason, "source_changed"),
          "a change that is not in the list is refused");
    check(cp_board_copy_write_batch(&request, batch.changes, batch.count, out, &error),
          "write the copy");
    file = fopen(copy, "rb");
    size_t len = file == NULL ? 0U : fread(expected, 1U, sizeof expected, file);
    check(file != NULL && fclose(file) == 0 && len == board.len
              && memcmp(expected, board.data, len) == 0, "the copy has the bytes of the board");
    check(!cp_board_copy_write_batch(&request, batch.changes, batch.count, out, &error)
              && cp_text_is(error.reason, "destination_exists"), "a copy is never replaced");
    (void)remove(copy);
    request.source_hash++;
    check(!cp_board_copy_write_batch(&request, batch.changes, batch.count, out, &error)
              && cp_text_is(error.reason, "source_changed"), "another source is refused");
}

int main(int argc, char **argv)
{
    char boards[CP_PATH_CAP];
    if (argc != 3) {
        printf("usage: copperline-board-batch-tests <boards-directory> <work-directory>\n");
        return 2;
    }
    (void)snprintf(boards, sizeof boards, "%s/kicad-10/current", argv[1]);
    cp_board_batch_init(&batch, memory, sizeof memory);
    test_track(boards);
    test_every_object(boards);
    test_return(boards);
    test_create(boards, true);
    test_create(boards, false);
    test_chain();
    test_setters();
    test_refusals();
    test_changed_board();
    test_difference();
    test_line_endings();
    test_order_of_parts();
    test_order_that_counts();
    test_many_names();
    test_space();
    test_stop();
    test_teardrops();
    test_large_difference();
    test_refill();
    test_refill_mask();
    test_refill_outline();
    test_refill_knockout();
    test_refill_library();
    test_no_change();
    test_locks();
    test_locked_parts();
    test_locked_dimension();
    test_two_groups();
    test_unlock_member();
    test_lock_after_move();
    test_deep_groups();
    test_group_edit();
    test_deep_part();
    test_equal_groups();
    test_group_like_footprint();
    test_part_like_footprint();
    test_pattern_lock(boards);
    test_large_letters();
    test_replace();
    test_library_links();
    test_pin_names();
    test_pad_number();
    test_new_arc();
    test_library_text();
    test_library_groups();
    test_zone_layers(boards);
    test_upright();
    test_limits();
    test_crlf(boards);
    test_capacity();
    test_inner_groups();
    test_two_inner_groups();
    test_absolute();
    test_wrong_new();
    test_exchange();
    test_many();
    test_many_members();
    test_many_locks();
    test_many_inner_groups();
    test_copy(argv[2]);
    printf("%d failures\n", failures);
    return failures == 0 ? 0 : 1;
}
