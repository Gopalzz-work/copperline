#include "board_batch_part.h"
#include "board_number.h"
#include "text.h"

enum {
    /* A line end and a tab before each new text. */
    PREFIX = 3,
    MAX_GROUP_DEPTH = 32,
    UUID_LENGTH = 36
};

static size_t text_length(const char *text)
{
    size_t len = 0U;
    while (text[len] != '\0') {
        len++;
    }
    return len;
}

/* The object of one edit. top is the text of the object on the board. part is
 * the text or graphic in a footprint that the edit names, or the complete
 * object. */
typedef struct {
    CpBatchPatch *patch;
    CpObjectText top;
    CpObjectSpan part;
    bool nested;
    size_t old_start;
    size_t old_len;
    CpObjectPlace place;
} Target;

static bool refuse(CpBatchPlanner *planner, const char *reason, const char *message)
{
    (void)cp_batch_refuse(planner->error, reason, message);
    return false;
}

static uint32_t *slot_of(CpBoardBatch *batch, size_t start)
{
    size_t place = (start * (size_t)2654435761U) % (size_t)CP_BATCH_SLOTS;
    for (size_t i = 0U; i < (size_t)CP_BATCH_SLOTS; ++i) {
        uint32_t *slot = &batch->slots[(place + i) % (size_t)CP_BATCH_SLOTS];
        if (*slot == 0U || batch->patches[*slot - 1U].old_start == start) {
            return slot;
        }
    }
    return &batch->slots[place];
}

/* The change of the object at this position of the board, or NULL. */
static CpBatchPatch *patch_at(CpBoardBatch *batch, size_t start)
{
    const uint32_t *slot = slot_of(batch, start);
    return *slot == 0U ? NULL : &batch->patches[*slot - 1U];
}

static CpObjectText memory_text(const CpBoardBatch *batch, size_t start, size_t len)
{
    CpObjectText text = {batch->memory.data + start, len};
    return text;
}

/* The object that starts at this position of the board. */
static bool original_object(const CpBatchPlanner *planner, size_t start, CpObjectText *object)
{
    CpObjectWalk walk;
    object->data = planner->board.data + start;
    object->len = planner->board.len - start;
    cp_walk_init(&walk, *object);
    if (cp_walk_next(&walk) != CP_WALK_OPEN || !cp_walk_skip(&walk)) {
        return false;
    }
    object->len = walk.token.start + 1U;
    return true;
}

/* Reserve the space for the line end before a new object. */
static size_t begin_text(CpBoardBatch *batch)
{
    cp_text_add(&batch->memory, "\r\n\t");
    return batch->memory.len;
}

/* Write CR LF for each line end after start. The bytes move from the end. */
static void add_returns(CpText *memory, size_t start)
{
    size_t added = 0U;
    for (size_t i = start; i < memory->len; ++i) {
        added += memory->data[i] == '\n' && memory->data[i - 1U] != '\r' ? 1U : 0U;
    }
    size_t from = memory->len;
    size_t to = memory->len + added;
    if (memory->failed || to >= memory->cap) {
        memory->failed = true;
        return;
    }
    memory->len = to;
    memory->data[to] = '\0';
    while (from < to) {
        from--;
        to--;
        memory->data[to] = memory->data[from];
        if (memory->data[from] == '\n' && memory->data[from - 1U] != '\r') {
            to--;
            memory->data[to] = '\r';
        }
    }
}

/* Reuse the space of the text before, when the new text comes right after it. */
static size_t reuse(CpBoardBatch *batch, const CpBatchPatch *patch, size_t start)
{
    if (patch->new_text + patch->new_len + (size_t)PREFIX != start) {
        return start;
    }
    cp_object_move_down(&batch->memory, patch->new_text, start);
    return patch->new_text;
}

static bool copy_uuid(CpObjectText object, char out[CP_OBJECT_UUID_CAP])
{
    CpObjectSpan span;
    CpText text;
    cp_text_init(&text, out, CP_OBJECT_UUID_CAP);
    if (!cp_object_child_value(object, CP_NAME_UUID, 0U, &span)
        && !cp_object_child_value(object, CP_NAME_TSTAMP, 0U, &span)) {
        return true;
    }
    size_t quote = object.data[span.start] == '"' ? 1U : 0U;
    cp_object_add(&text, object.data, span.start + quote, span.end - quote);
    return (bool)!text.failed;
}

/* Record a change. The new text is at the end of the memory from start. */
static bool store(CpBatchPlanner *planner, const Target *target, size_t start)
{
    CpBoardBatch *batch = planner->batch;
    CpBatchPatch *patch = target->patch;
    CpObjectText now = memory_text(batch, start, batch->memory.len - start);
    if (batch->memory.failed) {
        return refuse(planner, "limit_exceeded",
            "The edits need more memory than the batch has. Use smaller batches.");
    }
    if (cp_object_same(target->top, now)) {
        batch->memory.len = start - (size_t)PREFIX;
        return true;
    }
    if (patch == NULL) {
        if (batch->count >= (size_t)CP_BATCH_MAX_EDITS) {
            return refuse(planner, "limit_exceeded", "The batch changes too many objects.");
        }
        patch = &batch->patches[batch->count];
        batch->count++;
        patch->action = target->old_len == 0U ? CP_BATCH_CREATED : CP_BATCH_CHANGED;
        patch->old_start = target->old_start;
        patch->old_len = target->old_len;
        patch->new_start = 0U;
        patch->old_text = 0U;
        patch->edit = planner->edit;
        patch->type = cp_object_type(target->old_len == 0U ? now : target->top);
        patch->new_text = start;
        if (!copy_uuid(target->old_len == 0U ? now : target->top, patch->uuid)) {
            return refuse(planner, "object_incomplete", "The UUID of the object is not valid.");
        }
        if (target->old_len > 0U) {
            *slot_of(batch, target->old_start) = (uint32_t)batch->count;
        }
    } else {
        start = reuse(batch, patch, start);
    }
    patch->new_text = start;
    patch->new_len = now.len;
    if (now.len == 0U) {
        patch->action = CP_BATCH_DELETED;
    }
    return true;
}

/* The current text of the object at a position of the board. */
static bool current_object(CpBatchPlanner *planner, size_t start, Target *target)
{
    CpObjectText original;
    target->patch = patch_at(planner->batch, start);
    if (!original_object(planner, start, &original)) {
        return refuse(planner, "object_incomplete", "The object on the board is not complete.");
    }
    target->old_start = start;
    target->old_len = original.len;
    target->top = target->patch == NULL ? original
        : memory_text(planner->batch, target->patch->new_text, target->patch->new_len);
    target->part.start = 0U;
    target->part.end = target->top.len;
    target->nested = false;
    return true;
}

static bool has_identity(CpObjectText object, const char *uuid)
{
    CpObjectSpan span;
    return (bool)((cp_object_child_value(object, CP_NAME_UUID, 0U, &span)
                   || cp_object_child_value(object, CP_NAME_TSTAMP, 0U, &span))
                  && cp_object_uuid_is(cp_object_part(object, span), uuid));
}

/* Find the direct children of the object with this UUID. Return their number, and
 * the first one. */
static size_t find_part(CpObjectText object, const char *uuid, CpObjectSpan *part)
{
    CpObjectWalk walk;
    size_t found = 0U;
    cp_walk_init(&walk, object);
    for (size_t step = 0U; step <= object.len; ++step) {
        CpWalkEvent event = cp_walk_next(&walk);
        if (event == CP_WALK_END || event == CP_WALK_BAD) {
            break;
        }
        if (event != CP_WALK_OPEN || walk.depth != 2U) {
            continue;
        }
        CpObjectSpan span = {walk.token.start, 0U};
        if (!cp_walk_skip(&walk)) {
            break;
        }
        span.end = walk.token.start + 1U;
        if (has_identity(cp_object_part(object, span), uuid)) {
            *part = found == 0U ? span : *part;
            found++;
        }
    }
    return found;
}

static bool not_found(CpBatchPlanner *planner)
{
    return refuse(planner, "object_not_found",
        "The board does not have this object, or an earlier edit of the batch deleted it.");
}

static bool ambiguous(CpBatchPlanner *planner)
{
    return refuse(planner, "object_ambiguous",
                  "More than one object on the board has this UUID.");
}

static bool find_target(CpBatchPlanner *planner, const char *uuid, Target *target)
{
    CpBatchKey *key = cp_batch_find(planner->batch, uuid, false);
    if (key == NULL || (key->matches == 0U && key->patch == 0U)) {
        return not_found(planner);
    }
    if (key->matches > 1U) {
        return ambiguous(planner);
    }
    if (key->matches == 0U) {
        CpBatchPatch *patch = &planner->batch->patches[key->patch - 1U];
        target->patch = patch;
        target->old_start = patch->old_start;
        target->old_len = 0U;
        target->top = memory_text(planner->batch, patch->new_text, patch->new_len);
        target->part.start = 0U;
        target->part.end = target->top.len;
        target->nested = false;
    } else if (!current_object(planner, key->start, target)) {
        return false;
    }
    if (target->top.len == 0U) {
        return not_found(planner);
    }
    if (has_identity(target->top, uuid)) {
        return true;
    }
    target->nested = true;
    if (cp_object_type(target->top) != CP_NAME_FOOTPRINT
        || !cp_object_place(target->top, &target->place)) {
        return refuse(planner, "edit_unsupported",
            "The object is a part of another object. Copperline can change parts of a footprint only.");
    }
    size_t found = find_part(target->top, uuid, &target->part);
    if (found > 1U) {
        return ambiguous(planner);
    }
    return found == 1U ? true : not_found(planner);
}

static bool conflict(CpBatchPlanner *planner, CpObjectText object, const char *reason,
                     const char *message)
{
    CpText text;
    char uuid[CP_OBJECT_UUID_CAP];
    CpObjectWalk walk;
    cp_text_init(&text, planner->batch->conflict, sizeof planner->batch->conflict);
    cp_walk_init(&walk, object);
    if (cp_walk_next(&walk) == CP_WALK_OPEN && copy_uuid(object, uuid)) {
        cp_object_add(&text, object.data, walk.name.start, walk.name.start + walk.name.len);
        cp_text_char(&text, ' ');
        cp_text_add(&text, uuid);
    }
    return refuse(planner, reason, message);
}

static bool is_member(CpObjectText text, const CpObjectWalk *walk, const char *uuid)
{
    CpObjectSpan value = {walk->token.start, walk->token.start + walk->token.len};
    return (bool)(walk->names[walk->depth] == CP_NAME_MEMBERS
                  && cp_object_uuid_is(cp_object_part(text, value), uuid));
}

/* Find the group or tuning pattern that has the UUID as a member. from is the
 * position to start at, and becomes the position after it. */
static bool next_container(const CpBatchPlanner *planner, const char *uuid, size_t *from,
                           size_t *start)
{
    CpObjectSpan range = {*from, planner->survey.groups.end};
    CpObjectWalk walk;
    size_t object = 0U;
    bool found = false;
    if (range.start >= range.end) {
        return false;
    }
    CpObjectText text = cp_object_part(planner->board, range);
    cp_walk_init(&walk, text);
    for (size_t step = 0U; step <= text.len && !found; ++step) {
        CpWalkEvent event = cp_walk_next(&walk);
        if (event == CP_WALK_END || event == CP_WALK_BAD) {
            return false;
        }
        if (event == CP_WALK_VALUE) {
            found = is_member(text, &walk, uuid);
        }
        if (event != CP_WALK_OPEN || walk.depth != 1U) {
            continue;
        }
        object = walk.token.start;
        if (cp_batch_class(walk.names[1]) != CP_CLASS_GROUP && !cp_walk_skip(&walk)) {
            return false;
        }
    }
    *start = range.start + object;
    if (!found || !original_object(planner, *start, &text)) {
        return false;
    }
    *from = *start + text.len;
    return true;
}

/* Find the group in the text of a footprint that has the UUID as a member. */
static bool inner_group(CpObjectText footprint, const char *uuid, CpObjectSpan *group)
{
    for (size_t nth = 0U; uuid[0] != '\0' && nth <= footprint.len
             && cp_object_child(footprint, CP_NAME_GROUP, nth, group); ++nth) {
        if (cp_object_has_member(cp_object_part(footprint, *group), uuid)) {
            return true;
        }
    }
    return false;
}

static bool too_deep(CpBatchPlanner *planner)
{
    return refuse(planner, "limit_exceeded", "The groups of the object are nested too deeply.");
}

/* A part of a footprint can be in a locked group of the footprint. */
static bool check_part(CpBatchPlanner *planner, const Target *target)
{
    char uuid[CP_OBJECT_UUID_CAP];
    CpObjectSpan group;
    CpObjectText part = cp_object_part(target->top, target->part);
    if (cp_object_is_locked(part)) {
        return conflict(planner, part, "object_locked",
            "The object is locked. Unlock it first if this change is intended.");
    }
    for (size_t level = 0U; level < (size_t)MAX_GROUP_DEPTH; ++level) {
        if (!copy_uuid(part, uuid) || !inner_group(target->top, uuid, &group)) {
            return true;
        }
        part = cp_object_part(target->top, group);
        if (cp_object_is_locked(part)) {
            return conflict(planner, part, "object_locked",
                "The object is in a locked group. Unlock the group first if this change is intended.");
        }
    }
    return too_deep(planner);
}

/* A locked object, or an object in a locked group, does not change. */
static bool check_free(CpBatchPlanner *planner, const Target *target)
{
    char uuid[CP_OBJECT_UUID_CAP];
    if (cp_object_is_locked(target->top)) {
        return conflict(planner, target->top, "object_locked",
            "The object is locked. Unlock it first if this change is intended.");
    }
    if (target->nested && !check_part(planner, target)) {
        return false;
    }
    if (target->old_len == 0U || !copy_uuid(target->top, uuid) || uuid[0] == '\0') {
        return true;
    }
    for (size_t level = 0U; level < (size_t)MAX_GROUP_DEPTH; ++level) {
        size_t from = planner->survey.groups.start;
        size_t start = 0U;
        Target group;
        if (!next_container(planner, uuid, &from, &start)) {
            return true;
        }
        if (!current_object(planner, start, &group)) {
            return false;
        }
        if (cp_object_type(group.top) == CP_NAME_GENERATED) {
            return conflict(planner, group.top, "object_in_pattern",
                "The object belongs to a tuning pattern. Change the pattern in KiCad.");
        }
        if (cp_object_is_locked(group.top)) {
            return conflict(planner, group.top, "object_locked",
                "The object is in a locked group. Unlock the group first if this change is intended.");
        }
        if (group.top.len == 0U || !copy_uuid(group.top, uuid)) {
            return true;
        }
    }
    return too_deep(planner);
}

static bool child_name(CpObjectText object, CpObjectName name, CpObjectText *value)
{
    CpObjectSpan span;
    if (!cp_object_child_value(object, name, 0U, &span)) {
        return false;
    }
    *value = cp_object_part(object, span);
    return true;
}

static bool ends_with(CpObjectText value, const char *end, size_t len)
{
    size_t quote = value.len > 0U && value.data[value.len - 1U] == '"' ? 1U : 0U;
    if (value.len < len + quote) {
        return false;
    }
    for (size_t i = 0U; i < len; ++i) {
        if (value.data[value.len - quote - len + i] != end[i]) {
            return false;
        }
    }
    return true;
}

/* Copper, the board outline and its margin change the fill of the zones. */
static void note_copper(CpBatchPlanner *planner, CpObjectText part)
{
    CpObjectText layer;
    bool plain = (bool)(child_name(part, CP_NAME_LAYER, &layer)
        && cp_object_type(part) != CP_NAME_FOOTPRINT && !ends_with(layer, ".Cu", 3U)
        && !ends_with(layer, "Edge.Cuts", 9U) && !ends_with(layer, "Margin", 6U));
    planner->batch->refill_needed = (bool)(planner->batch->refill_needed
                                           || (planner->survey.filled && !plain));
}

/* The first point of an object: its position, start, center or first corner. */
static bool first_point(const Target *target, CpObjectText part, CpBoardPoint *point)
{
    CpObjectWalk walk;
    if (target->nested ? cp_object_child_anchor(part, &target->place, point)
                       : cp_object_anchor(part, point)) {
        return true;
    }
    if (target->nested) {
        return false;
    }
    cp_walk_init(&walk, part);
    for (size_t step = 0U; step <= part.len; ++step) {
        CpWalkEvent event = cp_walk_next(&walk);
        if (event == CP_WALK_END || event == CP_WALK_BAD) {
            return false;
        }
        CpObjectName name = event == CP_WALK_VALUE ? walk.names[walk.depth] : CP_NAME_OTHER;
        if (name == CP_NAME_START || name == CP_NAME_CENTER || name == CP_NAME_XY) {
            size_t x = walk.token.start;
            size_t x_len = walk.token.len;
            return (bool)(cp_walk_next(&walk) == CP_WALK_VALUE
                && cp_board_length_nm(part.data + x, x_len, &point->x)
                && cp_board_length_nm(part.data + walk.token.start, walk.token.len, &point->y));
        }
    }
    return false;
}

static bool has_direction(CpObjectName type)
{
    return (bool)(type == CP_NAME_FOOTPRINT || type == CP_NAME_GR_TEXT
                  || type == CP_NAME_FP_TEXT || type == CP_NAME_PROPERTY
                  || type == CP_NAME_BARCODE);
}

static bool plan_motion(CpBatchPlanner *planner, const CpBoardOp *edit, const Target *target,
                        CpObjectMotion *motion)
{
    CpObjectText part = cp_object_part(target->top, target->part);
    CpBoardPoint point = {0, 0};
    CpObjectPlace now = {{0, 0}, 0};
    if (edit->kind == CP_EDIT_MOVE) {
        if (edit->absolute && !first_point(target, part, &point)) {
            return refuse(planner, "edit_unsupported",
                "The object has no position. Move it by a distance.");
        }
        if (!cp_object_add_nm(edit->point.x, -(int64_t)point.x, &motion->dx)
            || !cp_object_add_nm(edit->point.y, -(int64_t)point.y, &motion->dy)) {
            return refuse(planner, "outside_range", "The distance of the movement is too large.");
        }
        return true;
    }
    motion->mirror = (bool)(edit->kind == CP_EDIT_FLIP);
    if (!motion->mirror && !cp_object_angle_valid(edit->angle)) {
        return refuse(planner, "invalid_angle", "The angle is more than one turn.");
    }
    motion->angle = motion->mirror ? 0 : edit->angle;
    if (edit->absolute && !motion->mirror) {
        if (!has_direction(cp_object_type(part)) || !cp_object_place(part, &now)) {
            return refuse(planner, "edit_unsupported",
                "The object has no angle. Turn it by an angle around a center.");
        }
        motion->angle -= now.angle;
    }
    motion->center = edit->center;
    if (!edit->has_center
        && !(target->nested ? cp_object_child_anchor(part, &target->place, &motion->center)
                            : cp_object_anchor(part, &motion->center))) {
        return refuse(planner, "center_missing",
            "The object has no position. Name the center of the turn.");
    }
    return true;
}

static bool move_part(CpBatchPlanner *planner, const CpBoardOp *edit, const Target *target)
{
    CpBoardBatch *batch = planner->batch;
    CpObjectMotion motion = {false, 0, {0, 0}, 0, 0};
    CpObjectText part = cp_object_part(target->top, target->part);
    if (!plan_motion(planner, edit, target, &motion)) {
        return false;
    }
    return target->nested
        ? cp_object_move_child(part, &target->place, &motion, &batch->layers, &batch->memory,
                               planner->error)
        : cp_object_move(part, &motion, &batch->layers, &batch->memory, planner->error);
}

static bool set_layer(CpBatchPlanner *planner, const CpBoardOp *edit, CpObjectText part)
{
    CpObjectText name = {edit->text, 0U};
    CpObjectName type = cp_object_type(part);
    const CpObjectLayers *layers = &planner->batch->layers;
    while (edit->text != NULL && edit->text[name.len] != '\0') {
        name.len++;
    }
    if (name.len == 0U || !cp_object_layer_known(layers, name)) {
        return refuse(planner, "layer_not_found", "The board does not have this layer.");
    }
    if ((type == CP_NAME_SEGMENT || type == CP_NAME_ARC)
        && cp_object_layer_copper(layers, name) >= layers->copper_count) {
        return refuse(planner, "layer_not_copper", "A track needs a copper layer.");
    }
    return cp_object_set_layer(part, edit->text, &planner->batch->memory, planner->error);
}

static bool check_net(CpBatchPlanner *planner, const char *net)
{
    if (net == NULL || net[0] == '\0') {
        return true;
    }
    /* Each net of the edits is a key, so only a long name has none. */
    const CpBatchKey *key = cp_batch_find(planner->batch, net, true);
    if (key == NULL) {
        return refuse(planner, "limit_exceeded", "The net name is too long.");
    }
    return key->matches > 0U ? true : refuse(planner, "net_not_found",
        "No pad, track, via or zone of the board has this net.");
}

/* The points of a graphic in a footprint are relative to the footprint. */
static bool set_points(CpBatchPlanner *planner, const CpBoardOp *edit, const Target *target,
                       CpObjectText part)
{
    CpBoardPoint local[3];
    if (edit->points == NULL) {
        return refuse(planner, "invalid_points", "The edit has no points.");
    }
    if (!target->nested || cp_object_type(part) == CP_NAME_ZONE) {
        return cp_object_set_points(part, edit->points, edit->point_count,
                                    &planner->batch->memory, planner->error);
    }
    if (edit->point_count > 3U || cp_object_type(part) == CP_NAME_FP_POLY) {
        return refuse(planner, "edit_unsupported",
            "Copperline cannot change the corners of a polygon in a footprint.");
    }
    for (size_t i = 0U; i < edit->point_count; ++i) {
        if (!cp_object_unplace(&target->place, edit->points[i], &local[i])) {
            return refuse(planner, "outside_range", "A point is outside the range of KiCad coordinates.");
        }
    }
    return cp_object_set_points(part, local, edit->point_count, &planner->batch->memory,
                                planner->error);
}

static bool replace_footprint(CpBatchPlanner *planner, const CpBoardOp *edit,
                              CpObjectText part)
{
    CpBoardBatch *batch = planner->batch;
    CpObjectReplacement replacement = {edit->library, edit->text,
        planner->request->info->number, batch->base ^ ((uint64_t)planner->edit << 40U)};
    if (edit->library.data == NULL || edit->text == NULL || edit->text[0] == '\0') {
        return refuse(planner, "invalid_footprint",
                      "The edit does not have the text and the name of the new footprint.");
    }
    return cp_object_replace_footprint(part, &replacement, &batch->layers, &batch->pads,
                                       &batch->memory, planner->error);
}

/* Write the new text of the part that the edit names. */
static bool change_part(CpBatchPlanner *planner, const CpBoardOp *edit, const Target *target)
{
    CpText *out = &planner->batch->memory;
    CpError *error = planner->error;
    CpObjectText part = cp_object_part(target->top, target->part);
    switch (edit->kind) {
    case CP_EDIT_MOVE:
    case CP_EDIT_ROTATE:
    case CP_EDIT_FLIP:
        return move_part(planner, edit, target);
    case CP_EDIT_LOCK:
    case CP_EDIT_UNLOCK:
        return cp_object_set_locked(part, (bool)(edit->kind == CP_EDIT_LOCK), out, error);
    case CP_EDIT_HIDE:
    case CP_EDIT_SHOW:
        return cp_object_set_hidden(part, (bool)(edit->kind == CP_EDIT_HIDE), out, error);
    case CP_EDIT_SET_TEXT:
        return edit->text != NULL && cp_utf8_valid(edit->text, text_length(edit->text))
            ? cp_object_set_text(part, edit->text, out, error)
            : refuse(planner, "invalid_text", "The new text is missing or is not valid UTF-8.");
    case CP_EDIT_SET_LAYER:
        return set_layer(planner, edit, part);
    case CP_EDIT_SET_NET:
        return (bool)(check_net(planner, edit->text)
            && cp_object_set_net(part, edit->text == NULL ? "" : edit->text, out, error));
    case CP_EDIT_SET_WIDTH:
        return cp_object_set_width(part, edit->width, out, error);
    case CP_EDIT_SET_VIA:
        return cp_object_set_via(part, edit->width, edit->drill, out, error);
    case CP_EDIT_SET_POINTS:
        return set_points(planner, edit, target, part);
    case CP_EDIT_REPLACE_FOOTPRINT:
        return replace_footprint(planner, edit, part);
    default:
        return refuse(planner, "invalid_edit", "The batch does not have this kind of edit.");
    }
}

/* Remove the UUID of a deleted part from its group in the footprint. A group
 * without members is deleted too, and leaves its own group. */
static bool leave_inner_groups(CpBatchPlanner *planner, const char *deleted, size_t footprint)
{
    CpText *out = &planner->batch->memory;
    char uuid[CP_OBJECT_UUID_CAP];
    bool valid = cp_copy(uuid, sizeof uuid, deleted);
    for (size_t level = 0U; valid && level < (size_t)MAX_GROUP_DEPTH; ++level) {
        Target rest;
        CpObjectSpan group;
        bool empty = false;
        if (!current_object(planner, footprint, &rest)) {
            return false;
        }
        if (!inner_group(rest.top, uuid, &group)) {
            return true;
        }
        size_t start = begin_text(planner->batch);
        cp_object_add(out, rest.top.data, 0U, group.start);
        if (!cp_object_remove_member(cp_object_part(rest.top, group), uuid, &empty, out,
                                     planner->error)) {
            return false;
        }
        if (empty) {
            valid = copy_uuid(cp_object_part(rest.top, group), uuid);
            out->len = out->failed ? out->len
                : start + cp_object_with_space(rest.top.data, group).start;
        }
        cp_object_add(out, rest.top.data, group.end, rest.top.len);
        if (!store(planner, &rest, start)) {
            return false;
        }
        if (!empty) {
            return true;
        }
    }
    return true;
}

/* Remove the UUID of a deleted object from its group. A group without members
 * is deleted too, and leaves its own group. */
static bool leave_groups(CpBatchPlanner *planner, const char *deleted)
{
    CpText *out = &planner->batch->memory;
    char uuid[CP_OBJECT_UUID_CAP];
    bool valid = cp_copy(uuid, sizeof uuid, deleted);
    for (size_t level = 0U; valid && level < (size_t)MAX_GROUP_DEPTH; ++level) {
        size_t from = planner->survey.groups.start;
        size_t place = 0U;
        bool empty = false;
        Target group;
        if (!next_container(planner, uuid, &from, &place)) {
            return true;
        }
        if (!current_object(planner, place, &group)) {
            return false;
        }
        size_t start = begin_text(planner->batch);
        if (!cp_object_remove_member(group.top, uuid, &empty, out, planner->error)) {
            return false;
        }
        if (empty) {
            valid = copy_uuid(group.top, uuid);
            out->len = out->failed ? out->len : start;
        }
        if (!store(planner, &group, start)) {
            return false;
        }
        if (!empty) {
            return true;
        }
    }
    return true;
}

static bool delete_part(CpBatchPlanner *planner, const char *uuid, const Target *target)
{
    CpText *out = &planner->batch->memory;
    CpObjectName type = cp_object_type(cp_object_part(target->top, target->part));
    if (cp_batch_class(type) == CP_CLASS_GROUP) {
        return refuse(planner, "edit_unsupported",
            "Delete the members of the group. The group goes with its last member.");
    }
    if (type == CP_NAME_PAD || type == CP_NAME_PROPERTY) {
        return refuse(planner, "edit_unsupported",
            "A pad or a field stays with its footprint. Hide the field or replace the footprint.");
    }
    size_t start = begin_text(planner->batch);
    if (target->nested) {
        CpObjectSpan span = cp_object_with_space(target->top.data, target->part);
        cp_object_splice(target->top, span, "", out);
    }
    if (!store(planner, target, start)) {
        return false;
    }
    if (target->nested) {
        return leave_inner_groups(planner, uuid, target->old_start);
    }
    return target->old_len == 0U || leave_groups(planner, uuid);
}

static bool change_object(CpBatchPlanner *planner, const CpBoardOp *edit)
{
    CpText *out = &planner->batch->memory;
    Target target;
    bool lock = (bool)(edit->kind == CP_EDIT_LOCK || edit->kind == CP_EDIT_UNLOCK);
    if (!find_target(planner, edit->uuid, &target)
        || (!lock && !check_free(planner, &target))) {
        return false;
    }
    if (!lock) {
        note_copper(planner, cp_object_part(target.top, target.part));
    }
    if (edit->kind == CP_EDIT_DELETE) {
        return delete_part(planner, edit->uuid, &target);
    }
    size_t start = begin_text(planner->batch);
    cp_object_add(out, target.top.data, 0U, target.part.start);
    size_t part = out->len;
    if (!change_part(planner, edit, &target)) {
        return false;
    }
    if (!lock && !out->failed) {
        note_copper(planner, memory_text(planner->batch, part, out->len - part));
    }
    cp_object_add(out, target.top.data, target.part.end, target.top.len);
    if (planner->survey.crlf && edit->kind == CP_EDIT_REPLACE_FOOTPRINT) {
        add_returns(out, start);
    }
    return store(planner, &target, start);
}

/* Check the form of a UUID: 8-4-4-4-12 hexadecimal digits. */
static bool valid_uuid(const char *uuid)
{
    size_t i = 0U;
    for (; i < (size_t)UUID_LENGTH && uuid[i] != '\0'; ++i) {
        char c = uuid[i];
        bool dash = (bool)(i == 8U || i == 13U || i == 18U || i == 23U);
        bool digit = (bool)((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')
                            || (c >= 'A' && c <= 'F'));
        if (dash ? c != '-' : !digit) {
            return false;
        }
    }
    return (bool)(i == (size_t)UUID_LENGTH && uuid[i] == '\0');
}

static bool create_object(CpBatchPlanner *planner, const CpBoardOp *edit)
{
    static const CpObjectText label = {"new", 3U};
    CpBoardBatch *batch = planner->batch;
    char made[CP_OBJECT_UUID_CAP];
    CpBatchKey *key = NULL;
    Target target = {NULL, {"", 0U}, {0U, 0U}, false, 0U, 0U, {{0, 0}, 0}};
    if (edit->create == NULL) {
        return refuse(planner, "invalid_edit", "The edit does not describe the new object.");
    }
    CpObjectSpec spec = *edit->create;
    if (spec.text != NULL && !cp_utf8_valid(spec.text, text_length(spec.text))) {
        return refuse(planner, "invalid_text", "The new text is not valid UTF-8.");
    }
    if (spec.uuid == NULL) {
        cp_object_uuid_make(made, batch->base, label, planner->edit);
        spec.uuid = made;
    } else {
        key = cp_batch_find(batch, spec.uuid, false);
        if (key == NULL || key->matches > 0U || key->patch > 0U || !valid_uuid(spec.uuid)) {
            return refuse(planner, "invalid_uuid",
                "The UUID of the new object is not valid, or another object has it.");
        }
    }
    if (!check_net(planner, spec.net)) {
        return false;
    }
    size_t start = begin_text(batch);
    if (!cp_object_create(&spec, &batch->layers, &batch->memory, planner->error)) {
        return false;
    }
    if (planner->survey.crlf) {
        add_returns(&batch->memory, start);
    }
    if (!batch->memory.failed) {
        note_copper(planner, memory_text(batch, start, batch->memory.len - start));
    }
    target.old_start = planner->survey.ends[cp_batch_class(spec.type)];
    if (!store(planner, &target, start)) {
        return false;
    }
    if (key != NULL) {
        key->patch = batch->count;
    }
    return true;
}

/* The rules that KiCad uses when it fills a zone. */
static bool limits_fill(CpBoardLimit limit)
{
    return (bool)(limit == CP_LIMIT_MIN_CLEARANCE || limit == CP_LIMIT_MIN_CONNECTION
                  || limit == CP_LIMIT_MIN_COPPER_EDGE_CLEARANCE
                  || limit == CP_LIMIT_MIN_HOLE_CLEARANCE);
}

static bool set_project_limit(CpBatchPlanner *planner, const CpBoardOp *edit)
{
    CpBoardBatch *batch = planner->batch;
    CpObjectText project = batch->project_len == 0U ? planner->request->project
        : memory_text(batch, batch->project_start, batch->project_len);
    if (project.data == NULL) {
        return refuse(planner, "project_missing",
            "This limit is in the project file, and the batch has no project file.");
    }
    size_t start = batch->memory.len;
    if (!cp_project_set_limit(project, edit->limit, edit->width, &batch->memory,
                              planner->error)) {
        return false;
    }
    if (batch->memory.failed) {
        return refuse(planner, "limit_exceeded",
            "The edits need more memory than the batch has. Use smaller batches.");
    }
    batch->project_start = start;
    batch->project_len = batch->memory.len - start;
    batch->refill_needed = (bool)(batch->refill_needed
                                  || (planner->survey.filled && limits_fill(edit->limit)));
    return true;
}

static bool set_limit(CpBatchPlanner *planner, const CpBoardOp *edit)
{
    Target target;
    if (cp_board_limit_in_project(edit->limit)) {
        return set_project_limit(planner, edit);
    }
    if (!current_object(planner, planner->survey.setup.start, &target)) {
        return false;
    }
    size_t start = begin_text(planner->batch);
    if (!cp_object_set_limit(target.top, edit->limit, edit->width, &planner->batch->memory,
                             planner->error)) {
        return false;
    }
    if (planner->survey.crlf) {
        add_returns(&planner->batch->memory, start);
    }
    return store(planner, &target, start);
}

bool cp_batch_edit(CpBatchPlanner *planner, const CpBoardOp *edit)
{
    if (edit->kind == CP_EDIT_CREATE) {
        return create_object(planner, edit);
    }
    if (edit->kind == CP_EDIT_SET_LIMIT) {
        return set_limit(planner, edit);
    }
    return change_object(planner, edit);
}
