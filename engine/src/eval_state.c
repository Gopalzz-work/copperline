#include "eval.h"
#include "text.h"

const char *cp_eval_state_name(CpEvalState state)
{
    static const char *const names[] = {"incomplete",
        "ready_for_confirmation", "needs_review", "needs_reconciliation",
        "blocked", "no_change", "applied"};
    return (size_t)state < sizeof names / sizeof names[0] ? names[state]
                                                          : names[0];
}

/* A conflict without a decision explains a connection that is not complete. */
static bool has_open_conflict(const CpEval *e)
{
    for (size_t i = 0U; i < e->items.count; ++i) {
        if (e->items.items[i].source == CP_MERGE_CONFLICT
            && e->items.items[i].decision == CP_MERGE_UNDECIDED) {
            return true;
        }
    }
    return false;
}

static const char *find_block(const CpEval *e)
{
    if (e->broken_pins > 0U && !has_open_conflict(e)) {
        return e->person_connections && e->proposed_connections
            ? "connection_conflict" : "merge_breaks_connections";
    }
    if (e->incidental > 0U) {
        return "unexpected_change";
    }
    return e->missing > 0U ? "requested_change_missing" : "";
}

/* A new finding, or a finding that KiCad no longer reports as one. */
static bool has_new_finding(const CpEval *e)
{
    const CpComparison *c = &e->effect;
    for (size_t i = 0U; i < c->stored; ++i) {
        const CpDiffKind kind = c->items[i].kind;
        if (kind == CP_DIFF_FINDING_NEW || kind == CP_DIFF_EXCLUSION_ADDED
            || kind == CP_DIFF_RULE_IGNORED) {
            return true;
        }
    }
    return (bool)(c->classes[CP_FINDING_NEW] > 0U || c->count > c->stored);
}

void cp_eval_conclude(CpEval *e)
{
    if (e == NULL) {
        return;
    }
    for (size_t i = 0U; i < e->link_count; ++i) {
        e->open_decisions += e->links[i].kept ? 0U : 1U;
    }
    (void)cp_copy(e->block_reason, sizeof e->block_reason, find_block(e));
    if (e->block_reason[0] != '\0') {
        e->state = CP_EVAL_BLOCKED;
    } else if (e->open_decisions > 0U) {
        e->state = CP_EVAL_RECONCILE;
    } else if (e->plan.count == 0U) {
        e->state = CP_EVAL_NO_CHANGE;
    } else {
        e->state = has_new_finding(e) ? CP_EVAL_REVIEW : CP_EVAL_READY;
    }
}

/* Summary */

static void add_count(CpText *t, size_t count, const char *one, // NOLINT(bugprone-easily-swappable-parameters)
                      const char *many)
{
    cp_text_uint(t, count);
    cp_text_add(t, count == 1U ? one : many);
}

static void add_block(CpText *t, const CpEval *e)
{
    if (cp_text_is(e->block_reason, "connection_conflict")) {
        cp_text_add(t, "The person and the proposal both changed connections, and the result does not have both changes. Nothing can be applied. Correct the wires in KiCad.");
    } else if (cp_text_is(e->block_reason, "merge_breaks_connections")) {
        cp_text_add(t, "The merged sheet would not have the correct connections, for example because a part was moved away from its wires. Nothing can be applied.");
    } else if (cp_text_is(e->block_reason, "unexpected_change")) {
        cp_text_add(t, "The result changes more than the request asks for. Nothing can be applied.");
    } else {
        cp_text_add(t, "The result does not have each requested change. Nothing can be applied.");
    }
}

static void add_state(CpText *t, const CpEval *e)
{
    switch (e->state) {
    case CP_EVAL_READY:
    case CP_EVAL_REVIEW:
        cp_text_add(t, "The preview changes ");
        add_count(t, e->plan.count, " file. ", " files. ");
        cp_text_add(t, e->state == CP_EVAL_READY
            ? "The rules check has no new finding. Review the report, and apply it with its digest."
            : "The rules check has a new finding. Examine it before you apply the preview with its digest.");
        break;
    case CP_EVAL_RECONCILE:
        add_count(t, e->open_decisions, " item needs a decision. ",
                  " items need a decision. ");
        cp_text_add(t, "Nothing can be applied until each one has --keep or --take.");
        break;
    case CP_EVAL_BLOCKED:
        add_block(t, e);
        break;
    case CP_EVAL_NO_CHANGE:
        cp_text_add(t, "The project already has the requested state. There is no preview.");
        break;
    case CP_EVAL_APPLIED:
        cp_text_add(t, "The project has the files of the preview. The old files are in the checkpoint ");
        cp_text_add(t, e->checkpoint);
        cp_text_add(t, ".");
        break;
    case CP_EVAL_INCOMPLETE:
    default:
        cp_text_add(t, "The command is not complete.");
        break;
    }
}

CpStatus cp_eval_summarize(CpEval *e)
{
    CpText text;
    if (e == NULL) {
        return CP_STATUS_INTERNAL;
    }
    cp_text_init(&text, e->summary, sizeof e->summary);
    if (e->error.status != CP_STATUS_OK) {
        if (e->state != CP_EVAL_APPLIED) {
            e->state = CP_EVAL_INCOMPLETE;
        }
        cp_text_add(&text, e->error.message);
        return e->error.status;
    }
    add_state(&text, e);
    cp_review_affected_summary(&e->affected, &text);
    return e->state == CP_EVAL_READY || e->state == CP_EVAL_NO_CHANGE
        || e->state == CP_EVAL_APPLIED ? CP_STATUS_OK : CP_STATUS_GATE;
}
