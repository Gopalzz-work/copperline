#include "board_batch_part.h"
#include "text.h"

/* The groups in a footprint. Each step reads the footprint one time. */

enum {
    MAX_DEPTH = 32,
    /* Groups that become empty after one edit. */
    MAX_EMPTY = 32
};

static bool too_deep(CpBatchPlanner *planner)
{
    return cp_batch_refuse(planner->error, "limit_exceeded",
                           "The groups of the object are nested too deeply.");
}

static bool ambiguous(CpBatchPlanner *planner)
{
    return cp_batch_refuse(planner->error, "object_ambiguous",
                           "Two groups in the footprint have the same UUID.");
}

/* The value is this UUID in the list of a group: its own UUID, or a member. */
static bool is_uuid(CpObjectText footprint, const CpObjectWalk *walk, CpObjectName list,
                    const char *uuid)
{
    CpObjectSpan value = {walk->token.start, walk->token.start + walk->token.len};
    return (bool)(walk->depth == 3U && walk->names[2] == CP_NAME_GROUP
                  && walk->names[3] == list
                  && cp_object_uuid_is(cp_object_part(footprint, value), uuid));
}

/* Find the group in the footprint that has the UUID as a member. As in KiCad, the
 * last one counts. *same is the number of groups with the UUID. */
static bool find_group(CpObjectText footprint, const char *uuid, CpObjectText *group,
                       size_t *same)
{
    CpObjectWalk walk;
    CpObjectSpan span = {0U, 0U};
    bool inside = false;
    bool found = false;
    *same = 0U;
    cp_object_init(&walk, footprint);
    for (size_t step = 0U; step <= footprint.len; ++step) {
        CpWalkEvent event = cp_object_next(&walk);
        if (event == CP_WALK_END || event == CP_WALK_BAD) {
            break;
        }
        if (event == CP_WALK_OPEN && walk.depth == 2U) {
            span.start = walk.token.start;
            inside = false;
        } else if (event == CP_WALK_VALUE) {
            inside = (bool)(inside || is_uuid(footprint, &walk, CP_NAME_MEMBERS, uuid));
            *same += is_uuid(footprint, &walk, CP_NAME_UUID, uuid) ? 1U : 0U;
        } else if (event == CP_WALK_CLOSE && walk.depth == 2U && inside) {
            span.end = walk.token.start + 1U;
            *group = cp_object_part(footprint, span);
            found = true;
        }
    }
    return found;
}

bool cp_batch_check_inner(CpBatchPlanner *planner, const CpBatchTarget *target)
{
    char uuid[CP_OBJECT_UUID_CAP];
    CpObjectText part = cp_object_part(target->top, target->part);
    for (size_t level = 0U; level < (size_t)MAX_DEPTH; ++level) {
        size_t same = 0U;
        if (!cp_batch_copy_uuid(part, uuid) || uuid[0] == '\0') {
            return true;
        }
        bool found = find_group(target->top, uuid, &part, &same);
        if (same > 1U) {
            return ambiguous(planner);
        }
        if (!found) {
            return true;
        }
        if (cp_object_is_locked(part)) {
            return cp_batch_conflict(planner, part, "object_locked",
                "The object is in a locked group. Unlock the group first if this change is intended.");
        }
    }
    return too_deep(planner);
}

/* UUIDs that must leave the groups: the deleted part, and each group that has no
 * member after it. */
typedef struct {
    char uuids[MAX_EMPTY][CP_OBJECT_UUID_CAP];
    size_t count;
} Leaving;

/* Write one group without the member. *copied is the end of the bytes that the
 * output already has. A group without members is not written. */
static bool write_group(CpBatchPlanner *planner, CpObjectText footprint, CpObjectSpan span,
                        const char *uuid, Leaving *leaving, size_t *copied)
{
    CpText *out = &planner->batch->memory;
    CpObjectText group = cp_object_part(footprint, span);
    bool empty = false;
    if (!cp_object_has_member(group, uuid)) {
        return true;
    }
    size_t place = cp_object_with_space(footprint.data, span).start;
    cp_object_add(out, footprint.data, *copied, span.start);
    size_t start = out->len;
    if (!cp_object_remove_member(group, uuid, &empty, out, planner->error)) {
        return false;
    }
    *copied = span.end;
    if (!empty) {
        return true;
    }
    out->len = out->failed ? out->len : start - (span.start - place);
    if (leaving->count == (size_t)MAX_EMPTY
        || !cp_batch_copy_uuid(group, leaving->uuids[leaving->count])) {
        return too_deep(planner);
    }
    leaving->count++;
    return true;
}

/* Remove the UUID from each group of the footprint. */
static bool leave(CpBatchPlanner *planner, size_t place, const char *uuid, Leaving *leaving)
{
    CpText *out = &planner->batch->memory;
    CpBatchTarget footprint;
    CpObjectWalk walk;
    size_t copied = 0U;
    if (!cp_batch_current(planner, place, &footprint)) {
        return false;
    }
    size_t start = cp_batch_begin(planner->batch);
    cp_object_init(&walk, footprint.top);
    for (size_t step = 0U; step <= footprint.top.len; ++step) {
        CpWalkEvent event = cp_object_next(&walk);
        if (event == CP_WALK_END || event == CP_WALK_BAD) {
            break;
        }
        CpObjectSpan span = {walk.token.start, 0U};
        if (event != CP_WALK_OPEN || walk.depth != 2U || walk.names[2] != CP_NAME_GROUP
            || !cp_object_skip(&walk)) {
            continue;
        }
        span.end = walk.token.start + 1U;
        CpObjectSpan own;
        CpObjectText group = cp_object_part(footprint.top, span);
        if (cp_object_child_value(group, CP_NAME_UUID, 0U, &own)
            && cp_object_uuid_is(cp_object_part(group, own), uuid)) {
            return ambiguous(planner);
        }
        if (!write_group(planner, footprint.top, span, uuid, leaving, &copied)) {
            return false;
        }
    }
    cp_object_add(out, footprint.top.data, copied, footprint.top.len);
    return cp_batch_store(planner, &footprint, start);
}

bool cp_batch_leave_inner(CpBatchPlanner *planner, const char *deleted, size_t footprint)
{
    Leaving leaving;
    leaving.count = 1U;
    if (!cp_copy(leaving.uuids[0], sizeof leaving.uuids[0], deleted)) {
        return true;
    }
    for (size_t i = 0U; i < (size_t)MAX_EMPTY && i < leaving.count; ++i) {
        if (leaving.uuids[i][0] != '\0'
            && !leave(planner, footprint, leaving.uuids[i], &leaving)) {
            return false;
        }
    }
    return true;
}
