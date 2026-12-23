#include "board_batch_part.h"
#include "text.h"

/* The groups and tuning patterns of the board. The survey gives each object of
 * the edits a key. This file adds a key for each group, and each key gets the
 * group that contains its object. All steps read the groups from start to end,
 * so the time does not grow with the number of edits. */

enum {
    MAX_GROUP_DEPTH = 32
};

static bool too_deep(CpBatchPlanner *planner)
{
    return cp_batch_refuse(planner->error, "limit_exceeded",
                           "The groups of the object are nested too deeply.");
}

/* Read the next group or tuning pattern from the position *from, and set *from
 * to the end of it. */
static bool next_group(const CpBatchPlanner *planner, size_t *from, CpObjectSpan *group)
{
    CpObjectSpan range = {*from, planner->survey.groups.end};
    CpObjectWalk walk;
    if (range.start >= range.end) {
        return false;
    }
    cp_object_init(&walk, cp_object_part(planner->board, range));
    for (size_t step = 0U; step <= range.end - range.start; ++step) {
        if (cp_object_next(&walk) != CP_WALK_OPEN) {
            return false;
        }
        bool found = (bool)(cp_batch_class(walk.names[1]) == CP_CLASS_GROUP);
        group->start = range.start + walk.token.start;
        if (!cp_object_skip(&walk)) {
            return false;
        }
        group->end = range.start + walk.token.start + 1U;
        if (found) {
            *from = group->end;
            return true;
        }
    }
    return false;
}

static CpBatchKey *key_of(CpBatchPlanner *planner, CpObjectText object)
{
    CpObjectSpan uuid;
    return cp_object_child_value(object, CP_NAME_UUID, 0U, &uuid)
        ? cp_batch_find_token(planner->batch, cp_object_part(object, uuid), false) : NULL;
}

/* Read the next member. The walk starts in the text of the group. */
static bool next_member(CpObjectWalk *walk, CpObjectText group, CpObjectText *member)
{
    CpWalkEvent event = cp_object_next(walk);
    for (size_t step = 0U; step <= group.len && event != CP_WALK_END && event != CP_WALK_BAD
             && (event != CP_WALK_VALUE || walk->depth != 2U
                 || walk->names[2] != CP_NAME_MEMBERS); ++step) {
        event = cp_object_next(walk);
    }
    member->data = group.data + walk->token.start;
    member->len = walk->token.len;
    return (bool)(event == CP_WALK_VALUE);
}

/* KiCad puts an object that two groups name in the last one. */
static void mark_members(CpBatchPlanner *planner, CpObjectText group, size_t number)
{
    CpObjectWalk walk;
    CpObjectText member;
    cp_object_init(&walk, group);
    for (size_t i = 0U; i <= group.len && next_member(&walk, group, &member); ++i) {
        CpBatchKey *key = cp_batch_find_token(planner->batch, member, false);
        if (key != NULL) {
            key->group = number;
        }
    }
}

bool cp_batch_survey_groups(CpBatchPlanner *planner)
{
    CpBoardBatch *batch = planner->batch;
    CpObjectSpan span;
    CpObjectSpan uuid;
    size_t from = planner->survey.groups.start;
    size_t count = batch->key_count;
    for (size_t i = 0U; i <= planner->board.len && next_group(planner, &from, &span); ++i) {
        CpObjectText group = cp_object_part(planner->board, span);
        if (!cp_object_child_value(group, CP_NAME_UUID, 0U, &uuid)) {
            continue;
        }
        CpBatchKey *key = key_of(planner, group);
        if (key != NULL) {
            /* The key can be of a footprint whose part changes. */
            key->matches += key->start != span.start ? 1U : 0U;
            continue;
        }
        if (count >= (size_t)CP_BATCH_MAX_KEYS) {
            return cp_batch_refuse(planner->error, "limit_exceeded",
                                   "The board has too many groups for one batch.");
        }
        cp_batch_key_init(&batch->keys[count], cp_object_part(group, uuid), false);
        batch->keys[count].matches = 1U;
        batch->keys[count].start = span.start;
        count++;
    }
    batch->key_count = count;
    cp_batch_sort_keys(batch);
    from = planner->survey.groups.start;
    for (size_t i = 0U; i <= planner->board.len && next_group(planner, &from, &span); ++i) {
        CpObjectText group = cp_object_part(planner->board, span);
        const CpBatchKey *key = key_of(planner, group);
        if (key != NULL) {
            mark_members(planner, group, (size_t)(key - batch->keys) + 1U);
        }
    }
    return true;
}

static bool ambiguous(CpBatchPlanner *planner)
{
    return cp_batch_refuse(planner->error, "object_ambiguous",
                           "A group has the UUID of another object on the board.");
}

/* free saves the search for a lock in a group that an earlier edit read. */
static bool check_group(CpBatchPlanner *planner, CpBatchKey *key, bool patterns)
{
    CpBatchTarget group;
    if (key->matches > 1U) {
        return ambiguous(planner);
    }
    CpObjectSpan rest = {key->start, planner->board.len};
    bool pattern = (bool)(!patterns && cp_object_type(cp_object_part(planner->board, rest))
                                           == CP_NAME_GENERATED);
    if (key->free && !pattern) {
        return true;
    }
    if (!cp_batch_current(planner, key->start, &group)) {
        return false;
    }
    if (pattern) {
        return cp_batch_conflict(planner, group.top, "object_in_pattern",
            "The object belongs to a tuning pattern. Change the pattern in KiCad.");
    }
    if (cp_object_is_locked(group.top)) {
        return cp_batch_conflict(planner, group.top, "object_locked",
            "The object is in a locked group. Unlock the group first if this change is intended.");
    }
    key->free = true;
    return true;
}

bool cp_batch_check_groups(CpBatchPlanner *planner, CpObjectText object, bool patterns)
{
    CpBatchKey *keys = planner->batch->keys;
    const CpBatchKey *key = key_of(planner, object);
    size_t number = key == NULL ? 0U : key->group;
    size_t level = 0U;
    while (level < (size_t)MAX_GROUP_DEPTH && number > 0U) {
        if (!check_group(planner, &keys[number - 1U], patterns)) {
            return false;
        }
        number = keys[number - 1U].group;
        level++;
    }
    return level < (size_t)MAX_GROUP_DEPTH ? true : too_deep(planner);
}

/* The change that deleted the member, or NULL. An empty group has the number of
 * the edit that deleted its last member. */
static bool is_gone(CpBatchPlanner *planner, CpObjectText member, size_t *edit)
{
    const CpBatchKey *key = cp_batch_find_token(planner->batch, member, false);
    if (key == NULL || key->matches == 0U) {
        return false;
    }
    if (key->gone) {
        *edit = key->edit;
        return true;
    }
    const CpBatchPatch *patch = cp_batch_patch_at(planner->batch, key->start);
    if (patch == NULL || patch->new_len > 0U) {
        return false;
    }
    *edit = patch->last;
    return true;
}

/* Find the groups that lost members. Return true if a group is newly empty. */
static bool count_members(CpBatchPlanner *planner)
{
    CpObjectSpan span;
    size_t from = planner->survey.groups.start;
    bool emptied = false;
    for (size_t i = 0U; i <= planner->board.len && next_group(planner, &from, &span); ++i) {
        CpObjectText group = cp_object_part(planner->board, span);
        CpBatchKey *key = key_of(planner, group);
        CpObjectWalk walk;
        CpObjectText member;
        size_t left = 0U;
        if (key == NULL || key->gone) {
            continue;
        }
        cp_object_init(&walk, group);
        for (size_t j = 0U; j <= group.len && next_member(&walk, group, &member); ++j) {
            size_t edit = 0U;
            bool gone = is_gone(planner, member, &edit);
            key->edit = gone && (!key->changed || edit > key->edit) ? edit : key->edit;
            key->changed = (bool)(key->changed || gone);
            left += gone ? 0U : 1U;
        }
        key->gone = (bool)(key->changed && left == 0U);
        emptied = (bool)(emptied || key->gone);
    }
    return emptied;
}

/* Write a group again without the members that the batch deleted. */
static bool rewrite(CpBatchPlanner *planner, const CpBatchKey *key)
{
    CpText *out = &planner->batch->memory;
    CpBatchTarget group;
    CpObjectWalk walk;
    CpObjectText member;
    size_t copied = 0U;
    planner->edit = key->edit;
    if (key->matches > 1U) {
        return ambiguous(planner);
    }
    if (!cp_batch_current(planner, key->start, &group)) {
        return false;
    }
    size_t start = cp_batch_begin(planner->batch);
    cp_object_init(&walk, group.top);
    for (size_t i = 0U; !key->gone && i <= group.top.len
             && next_member(&walk, group.top, &member); ++i) {
        size_t edit = 0U;
        if (is_gone(planner, member, &edit)) {
            CpObjectSpan span = {walk.token.start, walk.token.start + walk.token.len};
            span = cp_object_with_space(group.top.data, span);
            cp_object_add(out, group.top.data, copied, span.start);
            copied = span.end;
        }
    }
    cp_object_add(out, group.top.data, copied, key->gone ? copied : group.top.len);
    return cp_batch_store(planner, &group, start);
}

bool cp_batch_leave_groups(CpBatchPlanner *planner)
{
    size_t level = 0U;
    while (level < (size_t)MAX_GROUP_DEPTH && count_members(planner)) {
        level++;
    }
    if (level == (size_t)MAX_GROUP_DEPTH) {
        return too_deep(planner);
    }
    /* A changed member of the groups is known now, and no later step adds one. */
    CpObjectSpan span;
    size_t from = planner->survey.groups.start;
    for (size_t i = 0U; i <= planner->board.len && next_group(planner, &from, &span); ++i) {
        const CpBatchKey *key = key_of(planner, cp_object_part(planner->board, span));
        if (key != NULL && key->changed && !rewrite(planner, key)) {
            return false;
        }
    }
    return true;
}
