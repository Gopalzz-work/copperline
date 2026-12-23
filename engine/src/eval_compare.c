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

static bool take_error(CpEval *e)
{
    if (e->error.status == CP_STATUS_OK) {
        e->error = e->check->error;
    }
    return cp_eval_refuse(e, CP_STATUS_INTERNAL, "comparison_failed",
        "The comparison of the revisions stopped.",
        "Report this defect with the command that you used.");
}

static bool open_side(CpEval *e, CpEvalRevisionId id)
{
    static const char *const names[CP_REV_COUNT] = {"baseline", "current",
                                                    "proposed", "merged"};
    CpCheckSide *side = side_of(e, id);
    cp_snap_reset(&side->snapshot);
    side->files.count = 0U;
    return (bool)((cp_copy(side->name, sizeof side->name, names[id])
                   && cp_side_copy(e->check, side,
                                   e->revisions[id].directory,
                                   CP_RT_MODE_ROUND_TRIP, false)
                   && cp_side_open(e->check, side))
                  || take_error(e));
}

static bool read_side(CpEval *e, CpEvalRevisionId id)
{
    CpCheckSide *side = side_of(e, id);
    if (!cp_side_netlist(e->check, side, "netlist")) {
        return take_error(e);
    }
    cp_eval_pins(&side->snapshot, &e->pin_work, &e->pins[id]);
    /* The findings of the two revisions that the person will compare. */
    if ((id == CP_REV_CURRENT || id == CP_REV_MERGED)
        && !cp_side_rules(e->check, side, "rules")) {
        return take_error(e);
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
        return take_error(e);
    }
    for (size_t i = 0U; i < count; ++i) {
        if (!read_side(e, ids[i])) {
            return false;
        }
    }
    return true;
}

/* Connections of the person */

static bool is_connection(const CpDifference *item)
{
    return (bool)(cp_diff_part(item->kind) == CP_PART_CONNECTIVITY);
}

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

static bool decide_link(CpEval *e, CpEvalLink *link)
{
    for (size_t i = 0U; i < e->choices.count; ++i) {
        CpMergeChoice *choice = &e->choices.items[i];
        if (!cp_text_is(choice->id, link->id)) {
            continue;
        }
        choice->used = true;
        link->kept = (bool)(choice->decision == CP_MERGE_KEEP);
        if (!link->kept) {
            return cp_eval_refuse(e, CP_STATUS_INPUT, "invalid_decision",
                "A changed connection has only the decision --keep.",
                "To use the connections of the proposal, restore them in KiCad and make a new preview.");
        }
    }
    return true;
}

static bool list_links(CpEval *e)
{
    if (e->human.count > e->human.stored) {
        return cp_eval_refuse(e, CP_STATUS_INPUT, "limit_exceeded",
            "The current project has more differences to the baseline than the report can list.",
            "Use the last accepted revision as the baseline.");
    }
    for (size_t i = 0U; i < e->human.stored; ++i) {
        const CpDifference *item = &e->human.items[i];
        if (!is_connection(item) || item->level != CP_LEVEL_BLOCKING) {
            continue;
        }
        CpEvalLink *link = &e->links[e->link_count];
        link->difference = i;
        link->kept = false;
        link_id(item, link->id);
        e->link_count++;
        if (!decide_link(e, link)) {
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

static void name_pins(CpEval *e, const CpSnapshot *s, const uint64_t *ids, // NOLINT(bugprone-easily-swappable-parameters)
                      size_t count, CpText *out)
{
    cp_eval_pins(s, &e->pin_work, &e->pins[CP_REV_BASELINE]);
    for (size_t i = 0U; i < s->pin_count && out->len + 64U < out->cap; ++i) {
        const CpSnapPin *pin = &s->pins[i];
        if (is_one_of(e->pin_work.ids[i], ids, count)) {
            cp_text_add(out, out->len == 0U ? "" : ", ");
            cp_text_add(out, cp_snap_text(s,
                s->components[pin->component].reference));
            cp_text_char(out, ' ');
            cp_text_add(out, cp_snap_text(s, pin->number));
        }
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

/* True when a person decided about a statement that can be a connection. */
static bool decided_wires(const CpEval *e)
{
    for (size_t i = 0U; i < e->items.count; ++i) {
        const CpMergeItem *item = &e->items.items[i];
        if (item->decision != CP_MERGE_UNDECIDED
            && (item->class_of == CP_MERGE_WIRING
                || item->class_of == CP_MERGE_SYMBOL
                || item->class_of == CP_MERGE_DEFINITION
                || item->class_of == CP_MERGE_SHEET
                || item->class_of == CP_MERGE_OTHER)) {
            return true;
        }
    }
    return false;
}

static void check_connections(CpEval *e)
{
    uint64_t ids[CP_EVAL_MAX_BROKEN];
    CpText text;
    e->person_connections = differs(&e->pins[CP_REV_BASELINE],
                                    &e->pins[CP_REV_CURRENT]);
    e->proposed_connections = differs(&e->pins[CP_REV_BASELINE],
                                      &e->pins[CP_REV_PROPOSED]);
    e->broken_pins = cp_eval_broken(e->pins, decided_wires(e), &e->pin_work,
                                    ids);
    if (e->broken_pins == 0U) {
        return;
    }
    const size_t listed = e->broken_pins < (size_t)CP_EVAL_MAX_BROKEN
        ? e->broken_pins : (size_t)CP_EVAL_MAX_BROKEN;
    cp_text_init(&text, e->broken, sizeof e->broken);
    name_pins(e, &side_of(e, CP_REV_MERGED)->snapshot, ids, listed, &text);
    if (text.len == 0U) {
        name_pins(e, &side_of(e, CP_REV_CURRENT)->snapshot, ids, listed,
                  &text);
    }
    if (text.failed) {
        e->broken[0] = '\0';
    }
}

/* The name of the field follows the reference, which can be another one. */
static const char *field_of(const CpDifference *item)
{
    if (cp_diff_part(item->kind) != CP_PART_FIELDS) {
        return "";
    }
    size_t at = 0U;
    while (item->subject[at] != '\0' && item->subject[at] != ' ') {
        at++;
    }
    return &item->subject[at];
}

static bool has_same(const CpComparison *list, const CpDifference *item)
{
    for (size_t i = 0U; i < list->stored; ++i) {
        const CpDifference *other = &list->items[i];
        if (other->kind == item->kind && cp_text_is(other->path, item->path)
            && cp_text_is(field_of(other), field_of(item))) {
            return true;
        }
    }
    return false;
}

/* Differences of list that neither first nor second has. */
static size_t count_other(const CpComparison *list, const CpComparison *first, // NOLINT(bugprone-easily-swappable-parameters)
                          const CpComparison *second)
{
    size_t count = list->count - list->stored;
    for (size_t i = 0U; i < list->stored; ++i) {
        const CpDifference *item = &list->items[i];
        if (!is_connection(item) && item->level == CP_LEVEL_BLOCKING
            && !has_same(first, item)
            && (second == NULL || !has_same(second, item))) {
            count++;
        }
    }
    return count;
}

bool cp_eval_is_requested(const CpEval *e, const CpDifference *item)
{
    return (bool)(e != NULL && item != NULL
                  && (is_connection(item) || has_same(&e->requested, item)));
}

/* True when a person decided about an item, or must still decide. */
static bool has_choice(const CpEval *e, CpMergeDecision decision)
{
    for (size_t i = 0U; i < e->items.count; ++i) {
        if (e->items.items[i].decision == decision
            && (decision != CP_MERGE_UNDECIDED
                || e->items.items[i].source == CP_MERGE_CONFLICT)) {
            return true;
        }
    }
    return false;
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
    compare_design(e, CP_REV_BASELINE, CP_REV_CURRENT, &e->human);
    compare_design(e, CP_REV_BASELINE, CP_REV_PROPOSED, &e->requested);
    compare_design(e, CP_REV_CURRENT, CP_REV_MERGED, &e->effect);
    if (!list_links(e)) {
        return false;
    }
    /* A change that the person asked back is one that the person made. */
    e->incidental = count_other(&e->effect, &e->requested,
        has_choice(e, CP_MERGE_TAKE) ? &e->human : NULL);
    if (!has_choice(e, CP_MERGE_KEEP)
        && !has_choice(e, CP_MERGE_UNDECIDED)) {
        e->missing = count_other(&e->requested, &e->effect, &e->human);
    }
    return true;
}

/* A direct edit changes no connection. */
static bool compare_edit(CpEval *e)
{
    static const CpEvalRevisionId ids[] = {CP_REV_CURRENT, CP_REV_MERGED};
    if (!read_sides(e, ids, sizeof ids / sizeof ids[0])) {
        return false;
    }
    compare_design(e, CP_REV_CURRENT, CP_REV_MERGED, &e->requested);
    compare_design(e, CP_REV_CURRENT, CP_REV_MERGED, &e->effect);
    e->pins[CP_REV_BASELINE] = e->pins[CP_REV_CURRENT];
    e->pins[CP_REV_PROPOSED] = e->pins[CP_REV_CURRENT];
    /* KiCad must read the changed statement. */
    e->missing = e->items.count > 0U && e->effect.count == 0U ? 1U : 0U;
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
    cp_compare_findings(&side_of(e, CP_REV_CURRENT)->snapshot,
                        &side_of(e, CP_REV_MERGED)->snapshot,
                        &e->check->compare_work, &e->effect);
    cp_eval_pair_findings(&e->effect);
    e->compared = true;
    return true;
}
