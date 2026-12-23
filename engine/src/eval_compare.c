#include "eval.h"
#include "text.h"

/* What KiCad reads from each revision. The checks work on private copies. */

static CpCheckSide *side_of(CpEval *e, CpEvalRevisionId id)
{
    switch (id) {
    case CP_REV_BASELINE:
        return &e->sides[0];
    case CP_REV_PROPOSED:
        return &e->sides[1];
    case CP_REV_CURRENT:
        return &e->check->sides[0];
    case CP_REV_MERGED:
    case CP_REV_COUNT:
    default:
        return &e->check->sides[1];
    }
}

static const char *const side_names[CP_REV_COUNT] = {"baseline", "current",
                                                     "proposed", "merged"};

bool cp_eval_adds_place(const CpEval *e)
{
    for (size_t i = 0U; e != NULL && i < e->items.count; ++i) {
        const CpMergeItem *item = &e->items.items[i];
        if (item->class_of == CP_MERGE_SHEET && item->attribute[0] == '\0'
            && item->baseline[0] == '\0') {
            return true;
        }
    }
    return false;
}

/* A check does not know the revision. The merged project can have a reference
 * two times although the other three projects are correct. */
static void name_side(CpEval *e, CpEvalRevisionId id)
{
    CpText text;
    cp_text_init(&text, e->error.message, sizeof e->error.message);
    if (id == CP_REV_MERGED
        && cp_text_is(e->error.reason, "duplicate_reference")) {
        const bool place = cp_eval_adds_place(e);
        cp_text_add(&text, place
            ? "The person and the proposal gave the same reference to different parts, or one of them added this part to a sheet and the other one added a place of this sheet. "
            : "The person and the proposal gave the same reference to different parts. ");
        (void)cp_copy(e->error.recovery, sizeof e->error.recovery, place
            ? "Make the proposal again from the current project, and use the current project as the baseline."
            : "Change the reference of this part in the current project in KiCad, or use another one in the plan. Then make a new preview.");
    } else {
        cp_text_add(&text, "In the ");
        cp_text_add(&text, side_names[id]);
        cp_text_add(&text, " project: ");
    }
    cp_text_add(&text, e->check->error.message);
}

/* Without a revision, use CP_REV_COUNT. */
static bool take_error(CpEval *e, CpEvalRevisionId id)
{
    if (e->error.status == CP_STATUS_OK) {
        e->error = e->check->error;
        if (id != CP_REV_COUNT && e->error.status != CP_STATUS_OK) {
            name_side(e, id);
        }
    }
    return cp_eval_refuse(e, CP_STATUS_INTERNAL, "comparison_failed",
        "The comparison of the revisions stopped.",
        "Report this defect with the command that you used.");
}

static bool open_side(CpEval *e, CpEvalRevisionId id)
{
    CpCheckSide *side = side_of(e, id);
    cp_snap_reset(&side->snapshot);
    side->files.count = 0U;
    return (bool)((cp_copy(side->name, sizeof side->name, side_names[id])
                   && cp_side_copy(e->check, side,
                                   e->revisions[id].directory,
                                   CP_RT_MODE_ROUND_TRIP, false)
                   && cp_side_open(e->check, side))
                  || take_error(e, id));
}

static bool read_side(CpEval *e, CpEvalRevisionId id)
{
    CpCheckSide *side = side_of(e, id);
    if (!cp_side_netlist(e->check, side, "netlist")) {
        return take_error(e, id);
    }
    /* The findings of the two revisions that the person will compare. */
    if ((id == CP_REV_CURRENT || id == CP_REV_MERGED)
        && !cp_side_rules(e->check, side, "rules")) {
        return take_error(e, id);
    }
    return true;
}

static bool read_sides(CpEval *e, const CpEvalRevisionId *ids, size_t count)
{
    for (size_t i = 0U; i < count; ++i) {
        if (!open_side(e, ids[i])) {
            return false;
        }
    }
    if (!cp_kicad_configure(&e->check->kicad, &e->check->error)) {
        return take_error(e, CP_REV_COUNT);
    }
    for (size_t i = 0U; i < count; ++i) {
        if (!read_side(e, ids[i])) {
            return false;
        }
    }
    return true;
}

/* A direct edit has only two revisions, so the current one is also the
 * baseline and the proposal. */
static bool read_pins(CpEval *e)
{
    const CpSnapshot *sides[CP_REV_COUNT];
    for (size_t i = 0U; i < (size_t)CP_REV_COUNT; ++i) {
        sides[i] = &side_of(e, e->mode == CP_EVAL_EDIT
            && i != (size_t)CP_REV_MERGED ? CP_REV_CURRENT
                                          : (CpEvalRevisionId)i)->snapshot;
    }
    if (!cp_eval_identify(sides, &e->pin_work, &e->parts)) {
        CpText text;
        cp_text_init(&text, e->problem_part, sizeof e->problem_part);
        cp_text_add(&text, "The revisions have the units of this part in different parts, so the connections cannot be compared: ");
        cp_text_add(&text, cp_eval_unclear(sides, &e->parts));
        return cp_eval_refuse(e, CP_STATUS_INPUT, "units_exchanged",
            e->problem_part,
            "Give each unit the reference that it has in the baseline. To keep the change, accept the current project as the baseline first.");
    }
    for (size_t i = 0U; i < (size_t)CP_REV_COUNT; ++i) {
        cp_eval_pick(e, sides[i], e->pin_work.picks);
        cp_eval_pins(sides[i], cp_eval_keys(&e->parts, (CpEvalRevisionId)i),
                     &e->pin_work, &e->pins[i]);
    }
    return true;
}

/* Changes of the person that no item shows */

static void link_id(const CpDifference *item, char out[CP_MERGE_ID_CAP])
{
    char digest[CP_SHA256_CAP];
    CpSha256 hash;
    cp_sha256_init(&hash);
    cp_sha256_line(&hash, cp_diff_name(item->kind));
    cp_sha256_line(&hash, item->path);
    cp_sha256_line(&hash, item->subject);
    cp_sha256_line(&hash, item->expected);
    cp_sha256_line(&hash, item->actual);
    cp_sha256_line(&hash, item->pins);
    cp_sha256_final(&hash, digest);
    for (size_t i = 0U; i + 1U < (size_t)CP_MERGE_ID_CAP; ++i) {
        out[i] = digest[i];
    }
    out[CP_MERGE_ID_CAP - 1] = '\0';
}

/* These changes have only one decision. */
static bool accept(CpEval *e, const char *id, bool *kept)
{
    for (size_t i = 0U; i < e->choices.count; ++i) {
        CpMergeChoice *choice = &e->choices.items[i];
        if (!cp_text_is(choice->id, id)) {
            continue;
        }
        choice->used = true;
        *kept = (bool)(choice->decision == CP_MERGE_KEEP);
        if (!*kept) {
            return cp_eval_refuse(e, CP_STATUS_INPUT, "invalid_decision",
                "A change that no single statement shows has only the decision --keep.",
                "To use another state, correct the project in KiCad and make a new preview.");
        }
    }
    return true;
}

static CpEvalLink *add_link(CpEval *e, size_t difference)
{
    if (e->link_count >= (size_t)CP_EVAL_MAX_LINKS) {
        (void)cp_eval_refuse(e, CP_STATUS_INPUT, "limit_exceeded",
            "The change needs more decisions than the report can list.",
            "Use the last accepted revision as the baseline.");
        return NULL;
    }
    CpEvalLink *link = &e->links[e->link_count];
    link->difference = difference;
    link->kept = false;
    link->replaced = false;
    e->link_count++;
    return link;
}

/* One link for each item of the proposal that replaces the value. */
static bool link_items(CpEval *e, size_t difference, const CpMergeItem *item)
{
    const CpDifference *d = &e->human.items[difference];
    while (item != NULL) {
        CpEvalLink *link = add_link(e, difference);
        if (link == NULL) {
            return false;
        }
        link->replaced = true;
        (void)cp_copy(link->id, sizeof link->id, item->id);
        item = cp_eval_find_replacement(e, d,
            (size_t)(item - e->items.items) + 1U);
    }
    return true;
}

static bool link_change(CpEval *e, size_t difference)
{
    const CpDifference *d = &e->human.items[difference];
    const CpMergeItem *item = cp_eval_find_replacement(e, d, 0U);
    if (item != NULL) {
        return link_items(e, difference, item);
    }
    CpEvalLink *link = add_link(e, difference);
    if (link == NULL) {
        return false;
    }
    link_id(d, link->id);
    return accept(e, link->id, &link->kept);
}

/* A person must see each change that needs a decision. A note, for example
 * about another reference, needs none. A connection is never in one statement,
 * and a setting of the project can change a value in each sheet. */
static bool list_links(CpEval *e)
{
    if (cp_eval_omitted(&e->human) > 0U) {
        return cp_eval_refuse(e, CP_STATUS_INPUT, "limit_exceeded",
            "The current project has more differences to the baseline than the report can list.",
            "Use the last accepted revision as the baseline.");
    }
    for (size_t i = 0U; i < e->human.stored; ++i) {
        const CpDifference *d = &e->human.items[i];
        if (cp_eval_has_two_decisions(e, d)) {
            return cp_eval_refuse(e, CP_STATUS_INPUT, "invalid_decision",
                "The units of one part have different decisions, and then they would have different texts.",
                "Give the same decision for each unit of the part.");
        }
        if (d->level == CP_LEVEL_BLOCKING && !cp_eval_is_shown(e, d)
            && !link_change(e, i)) {
            return false;
        }
    }
    return true;
}

/* The merged project */

static bool is_one_of(uint64_t id, const uint64_t *ids, size_t count)
{
    for (size_t i = 0U; i < count; ++i) {
        if (ids[i] == id) {
            return true;
        }
    }
    return false;
}

static void name_pins(const CpSnapshot *s, const CpEvalPins *pins,
                      const uint64_t *ids, size_t count, CpText *out)
{
    for (size_t i = 0U; i < s->pin_count && out->len + 64U < out->cap; ++i) {
        const CpSnapPin *pin = &s->pins[i];
        if (is_one_of(pins->ids[i], ids, count)) {
            cp_text_add(out, out->len == 0U ? "" : ", ");
            cp_text_add(out, cp_snap_text(s,
                s->components[pin->component].reference));
            cp_text_char(out, ' ');
            cp_text_add(out, cp_snap_text(s, pin->number));
        }
    }
}

/* Name the first pins of a list. A pin that the result does not have has its
 * name in another revision. */
static void list_pins(CpEval *e, const uint64_t *ids, size_t count,
                      char out[CP_COMPARE_TEXT_CAP])
{
    static const CpEvalRevisionId from[] = {CP_REV_MERGED, CP_REV_CURRENT,
                                            CP_REV_PROPOSED};
    const size_t listed = count < (size_t)CP_EVAL_MAX_BROKEN
        ? count : (size_t)CP_EVAL_MAX_BROKEN;
    CpText text;
    cp_text_init(&text, out, (size_t)CP_COMPARE_TEXT_CAP);
    for (size_t i = 0U; i < sizeof from / sizeof from[0] && listed > 0U
         && text.len == 0U; ++i) {
        name_pins(&side_of(e, from[i])->snapshot, &e->pins[from[i]], ids,
                  listed, &text);
    }
    if (text.failed) {
        out[0] = '\0';
    }
}

static bool differs(const CpEvalPins *left, const CpEvalPins *right)
{
    if (left->count != right->count) {
        return true;
    }
    for (size_t i = 0U; i < left->count; ++i) {
        if (left->pins[i].id != right->pins[i].id
            || left->pins[i].net != right->pins[i].net
            || left->pins[i].no_connect != right->pins[i].no_connect) {
            return true;
        }
    }
    return false;
}

static bool has_open_item(const CpEval *e)
{
    for (size_t i = 0U; i < e->items.count; ++i) {
        if (cp_merge_needs_decision(&e->items.items[i])
            && e->items.items[i].decision == CP_MERGE_UNDECIDED) {
            return true;
        }
    }
    return false;
}

/* The decision about an open item can still change the classes, so the list
 * comes after the last one of these decisions. */
static bool check_classes(CpEval *e)
{
    const CpSnapshot *sides[CP_REV_COUNT];
    for (size_t i = 0U; i < (size_t)CP_REV_COUNT; ++i) {
        sides[i] = &side_of(e, (CpEvalRevisionId)i)->snapshot;
    }
    cp_eval_check_classes(sides, e->pins, &e->pin_work, &e->class_work,
                          &e->classes);
    e->wrong_classes = (bool)(e->classes.count > 0U || !e->classes.complete);
    if (has_open_item(e)) {
        e->classes.count = 0U;
        e->classes.complete = true;
        return true;
    }
    for (size_t i = 0U; i < e->classes.count; ++i) {
        CpEvalClassChange *change = &e->classes.items[i];
        if (!accept(e, change->id, &change->kept)) {
            return false;
        }
    }
    return true;
}

static void check_connections(CpEval *e)
{
    const CpEvalPinResult *r = &e->pin_result;
    e->person_connections = differs(&e->pins[CP_REV_BASELINE],
                                    &e->pins[CP_REV_CURRENT]);
    e->proposed_connections = differs(&e->pins[CP_REV_BASELINE],
                                      &e->pins[CP_REV_PROPOSED]);
    cp_eval_check_pins(e->pins, &e->pin_work, &e->pin_result);
    list_pins(e, r->wrong_ids, r->wrong, e->broken);
    list_pins(e, r->decided_ids, r->decided, e->decided);
}

static void compare_design(CpEval *e, CpEvalRevisionId left, // NOLINT(bugprone-easily-swappable-parameters)
                           CpEvalRevisionId right, CpComparison *out)
{
    cp_compare_design(&side_of(e, left)->snapshot,
                      &side_of(e, right)->snapshot, &e->check->compare_work,
                      out);
}

static bool compare_regeneration(CpEval *e)
{
    static const CpEvalRevisionId ids[] = {CP_REV_BASELINE, CP_REV_CURRENT,
                                           CP_REV_PROPOSED, CP_REV_MERGED};
    if (!read_sides(e, ids, sizeof ids / sizeof ids[0])) {
        return false;
    }
    if (!read_pins(e)) {
        return false;
    }
    compare_design(e, CP_REV_BASELINE, CP_REV_CURRENT, &e->human);
    compare_design(e, CP_REV_BASELINE, CP_REV_PROPOSED, &e->requested);
    compare_design(e, CP_REV_CURRENT, CP_REV_MERGED, &e->effect);
    return list_links(e);
}

/* A direct edit changes no connection. */
static bool compare_edit(CpEval *e)
{
    static const CpEvalRevisionId ids[] = {CP_REV_CURRENT, CP_REV_MERGED};
    if (!read_sides(e, ids, sizeof ids / sizeof ids[0])) {
        return false;
    }
    if (!read_pins(e)) {
        return false;
    }
    compare_design(e, CP_REV_CURRENT, CP_REV_MERGED, &e->requested);
    compare_design(e, CP_REV_CURRENT, CP_REV_MERGED, &e->effect);
    return true;
}

bool cp_eval_compare(CpEval *e)
{
    if (e == NULL) {
        return false;
    }
    if (!(e->mode == CP_EVAL_EDIT ? compare_edit(e)
                                  : compare_regeneration(e))) {
        return false;
    }
    if (e->pins[CP_REV_CURRENT].count == 0U
        && e->pins[CP_REV_MERGED].count == 0U) {
        return cp_eval_refuse(e, CP_STATUS_INPUT, "nothing_to_compare",
            "The project has no connected pin, so the change cannot be checked.",
            "Give a project with at least one part.");
    }
    check_connections(e);
    if (e->mode == CP_EVAL_REGENERATE && !check_classes(e)) {
        return false;
    }
    cp_eval_judge(e);
    cp_compare_findings(&side_of(e, CP_REV_CURRENT)->snapshot,
                        &side_of(e, CP_REV_MERGED)->snapshot,
                        &e->check->compare_work, &e->effect);
    cp_eval_pair_findings(&e->effect);
    e->compared = true;
    return true;
}
