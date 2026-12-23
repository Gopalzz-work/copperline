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
    cp_eval_pick(e, &side->snapshot, e->pin_work.picks);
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

/* A person must see each change that needs a decision. A note, for example
 * about another reference, needs none. */
static bool list_links(CpEval *e)
{
    if (cp_eval_omitted(&e->human) > 0U) {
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

static void name_pins(const CpSnapshot *s, const uint64_t *ids, size_t count,
                      CpText *out)
{
    for (size_t i = 0U; i < s->pin_count && out->len + 64U < out->cap; ++i) {
        const CpSnapPin *pin = &s->pins[i];
        if (is_one_of(cp_eval_pin_id(s, i), ids, count)) {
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
        name_pins(&side_of(e, from[i])->snapshot, ids, listed, &text);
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
    compare_design(e, CP_REV_CURRENT, CP_REV_MERGED, &e->requested);
    compare_design(e, CP_REV_CURRENT, CP_REV_MERGED, &e->effect);
    e->pins[CP_REV_BASELINE] = e->pins[CP_REV_CURRENT];
    e->pins[CP_REV_PROPOSED] = e->pins[CP_REV_CURRENT];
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
    cp_eval_judge(e);
    cp_compare_findings(&side_of(e, CP_REV_CURRENT)->snapshot,
                        &side_of(e, CP_REV_MERGED)->snapshot,
                        &e->check->compare_work, &e->effect);
    cp_eval_pair_findings(&e->effect);
    e->compared = true;
    return true;
}
