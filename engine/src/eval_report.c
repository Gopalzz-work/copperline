#include "eval.h"
#include "json_write.h"
#include "text.h"

/* What a preview does not examine. */
static const CpCheckLimit outstanding[] = {
    {"schematic_check", "Run 'copperline check schematic' on the changed project. It also examines the drawings and a new save by KiCad."},
    {"requirements", "Voltages, currents, power and temperatures of the changed parts are not calculated. Run 'copperline check requirements'."},
    {"readability", "Copperline did not examine if texts or symbols overlap. Open the staged project in KiCad."},
    {"approvals", "No approval of the earlier schematic is valid for the changed design. The member affected_approvals lists the decisions that become obsolete."}};

const char *cp_eval_plan_member(const CpMergeItem *item)
{
    if (item == NULL) {
        return NULL;
    }
    switch (item->class_of) {
    case CP_MERGE_VALUE:
        return "components.value";
    case CP_MERGE_FITTED:
        return "components.fitted";
    case CP_MERGE_REFERENCE:
        return "components.reference";
    case CP_MERGE_PART_NUMBER:
    case CP_MERGE_FOOTPRINT:
        return "components.part";
    case CP_MERGE_WIRING:
        return cp_text_is(item->object, "no_connect") ? "no_connects"
                                                      : "circuit";
    case CP_MERGE_GEOMETRY:
    case CP_MERGE_NOTE:
    case CP_MERGE_FIELD:
    case CP_MERGE_USE:
    case CP_MERGE_SYMBOL:
    case CP_MERGE_DEFINITION:
    case CP_MERGE_SHEET:
    case CP_MERGE_OTHER:
    case CP_MERGE_CLASS_COUNT:
    default:
        return NULL;
    }
}

const char *cp_eval_link_member(CpDiffKind kind)
{
    if (cp_eval_is_link(kind)) {
        return kind == CP_DIFF_NO_CONNECT ? "no_connects" : "circuit";
    }
    if (kind == CP_DIFF_VALUE) {
        return "components.value";
    }
    if (kind == CP_DIFF_FOOTPRINT) {
        return "components.part";
    }
    return kind == CP_DIFF_FITTED ? "components.fitted" : NULL;
}

static void write_member(CpJsonWriter *w, const char *member)
{
    cp_json_write_optional(w, "plan_member", member != NULL ? member : "");
    cp_json_write_bool(w, "both_sources_preserved", (bool)(member == NULL));
}

static const char *decision_name(CpMergeDecision decision)
{
    static const char *const names[] = {"", "keep", "take"};
    return names[decision];
}

/* What the merged project has for this item. */
static const char *result_name(const CpMergeItem *item)
{
    if (item->source == CP_MERGE_AGREED) {
        return "same_in_both";
    }
    if (item->decision == CP_MERGE_UNDECIDED
        && cp_merge_needs_decision(item)) {
        return "needs_decision";
    }
    const bool wanted = (bool)(item->decision == CP_MERGE_TAKE
        || (item->decision == CP_MERGE_UNDECIDED
            && item->source == CP_MERGE_PROPOSED));
    return wanted != item->overruled ? "proposed" : "current";
}

static void write_item(CpJsonWriter *w, const CpMergeItem *item)
{
    static const char *const actions[] = {"changed", "added", "removed"};
    const bool decided = cp_merge_needs_decision(item);
    cp_json_write_object(w, NULL);
    cp_json_write_text(w, "id", item->id);
    cp_json_write_text(w, "result", result_name(item));
    cp_json_write_text(w, "source", cp_merge_source_name(item->source));
    cp_json_write_text(w, "class", cp_merge_class_name(item->class_of));
    cp_json_write_text(w, "action", actions[item->action]);
    cp_json_write_text(w, "file", item->file);
    cp_json_write_text(w, "object", item->object);
    cp_json_write_optional(w, "uuid", item->uuid);
    cp_json_write_optional(w, "reference", item->reference);
    cp_json_write_optional(w, "attribute", item->attribute);
    cp_json_write_optional(w, "instance", item->instance);
    cp_json_write_optional(w, "baseline", item->baseline);
    cp_json_write_optional(w, "current", item->current);
    cp_json_write_optional(w, "proposed", item->proposed);
    cp_json_write_bool(w, "position_kept", item->position_kept);
    cp_json_write_bool(w, "overruled", item->overruled);
    cp_json_write_bool(w, "needs_decision", decided);
    cp_json_write_optional(w, "decision", decision_name(item->decision));
    if (item->source != CP_MERGE_PROPOSED && decided) {
        write_member(w, cp_eval_plan_member(item));
    }
    cp_json_write_end(w);
}

static void write_some(CpJsonWriter *w, const CpMergeList *list, bool decided)
{
    for (size_t i = 0U; i < list->count; ++i) {
        if (cp_merge_needs_decision(&list->items[i]) == decided) {
            write_item(w, &list->items[i]);
        }
    }
}

/* The items that need a decision are first. */
static void write_items(CpJsonWriter *w, const CpEval *e)
{
    cp_json_write_array(w, "items");
    write_some(w, &e->items, true);
    write_some(w, &e->items, false);
    cp_json_write_end(w);
}

/* One pin for each line of the text. */
static void write_pins(CpJsonWriter *w, const CpDifference *item)
{
    char name[CP_COMPARE_TEXT_CAP];
    size_t used = 0U;
    cp_json_write_array(w, "pins");
    for (size_t i = 0U; i < sizeof item->pins && item->pin_count > 0U; ++i) {
        const char next = item->pins[i];
        if (next != '\n' && next != '\0') {
            name[used] = next;
            used++;
            continue;
        }
        name[used] = '\0';
        used = 0U;
        cp_json_write_text(w, NULL, name);
        if (next == '\0') {
            break;
        }
    }
    cp_json_write_end(w);
}

/* A part or a field that is not there has no value. */
static void write_value(CpJsonWriter *w, const char *name, const char *value) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (value == NULL) {
        cp_json_write_null(w, name);
    } else {
        cp_json_write_text(w, name, value);
    }
}

/* The changed connections, or the other changes that no item shows. */
static void write_links(CpJsonWriter *w, const CpEval *e, bool connections)
{
    cp_json_write_array(w, connections ? "changed_connections"
                                       : "other_changes");
    for (size_t i = 0U; i < e->link_count; ++i) {
        const CpEvalLink *link = &e->links[i];
        const CpDifference *item = &e->human.items[link->difference];
        if (cp_eval_is_link(item->kind) != connections) {
            continue;
        }
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "id", link->id);
        cp_json_write_text(w, "kind", cp_diff_name(item->kind));
        cp_json_write_text(w, "subject", item->subject);
        cp_json_write_optional(w, "path", item->path);
        cp_json_write_text(w, "baseline", item->expected);
        cp_json_write_text(w, "current", item->actual);
        write_pins(w, item);
        if (!connections) {
            write_value(w, "proposed", cp_eval_value_in(e, &e->requested, item,
                                                        item->expected));
            write_value(w, "result", cp_eval_value_in(e, &e->effect, item,
                                                      item->actual));
        }
        cp_json_write_optional(w, "decision", link->kept ? "keep" : "");
        write_member(w, cp_eval_link_member(item->kind));
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

static void write_classes(CpJsonWriter *w, const CpEval *e)
{
    cp_json_write_array(w, "net_class_changes");
    for (size_t i = 0U; i < e->classes.count; ++i) {
        const CpEvalClassChange *change = &e->classes.items[i];
        const CpSnapshot *s = &e->check->sides[1].snapshot;
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "id", change->id);
        cp_json_write_text(w, "class", change->name);
        cp_json_write_text(w, "result", change->missing ? "missing" : "extra");
        cp_json_write_uint(w, "net_count", change->net_count);
        cp_json_write_array(w, "nets");
        for (size_t k = 0U; k < change->net_count
             && k < (size_t)CP_EVAL_CLASS_NETS; ++k) {
            cp_json_write_text(w, NULL,
                cp_snap_text(s, s->nets[change->nets[k]].name));
        }
        cp_json_write_end(w);
        cp_json_write_optional(w, "decision", change->kept ? "keep" : "");
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

/* "decided" says that a side lost a connection because of a decision, and
 * "open" that this decision is not made yet. */
static const char *connection_result(const CpEval *e)
{
    if (e->pin_result.wrong > 0U) {
        return e->person_connections && e->proposed_connections
            ? "connection_conflict" : "merge_breaks_connections";
    }
    if (e->pin_result.decided == 0U) {
        return "correct";
    }
    return e->open_decisions > 0U ? "open" : "decided";
}

static void write_connections(CpJsonWriter *w, const CpEval *e)
{
    if (!e->compared) {
        cp_json_write_null(w, "connections");
        return;
    }
    cp_json_write_object(w, "connections");
    cp_json_write_text(w, "result", connection_result(e));
    cp_json_write_bool(w, "changed_by_person", e->person_connections);
    cp_json_write_bool(w, "changed_by_proposal", e->proposed_connections);
    cp_json_write_uint(w, "compared_pins", e->pins[CP_REV_MERGED].count);
    cp_json_write_uint(w, "wrong_pins", e->pin_result.wrong);
    cp_json_write_optional(w, "first_wrong_pins", e->broken);
    cp_json_write_uint(w, "lost_requested_pins", e->pin_result.lost);
    cp_json_write_uint(w, "decided_pins", e->pin_result.decided);
    cp_json_write_optional(w, "first_decided_pins", e->decided);
    cp_json_write_end(w);
}

/* "design" is a change of the parts, the fields or the connections. */
static const char *level_name(CpDiffLevel level)
{
    static const char *const names[] = {"note", "review", "design"};
    return names[level];
}

static void write_difference(CpJsonWriter *w, const CpEval *e,
                             const CpDifference *item)
{
    const bool finding = (bool)(cp_diff_part(item->kind) == CP_PART_FINDINGS);
    cp_json_write_object(w, NULL);
    cp_json_write_text(w, "kind", cp_diff_name(item->kind));
    cp_json_write_text(w, "level", level_name(item->level));
    cp_json_write_text(w, "subject", item->subject);
    cp_json_write_optional(w, "path", item->path);
    cp_json_write_text(w, "before", item->expected);
    cp_json_write_text(w, "after", item->actual);
    write_pins(w, item);
    if (!finding) {
        cp_json_write_bool(w, "requested", cp_eval_is_requested(e, item));
    }
    cp_json_write_end(w);
}

/* The design differences, or the differences of the rules check. */
static void write_list(CpJsonWriter *w, const CpEval *e, bool findings)
{
    const CpComparison *c = &e->effect;
    cp_json_write_array(w, "items");
    for (size_t i = 0U; i < c->stored; ++i) {
        if ((cp_diff_part(c->items[i].kind) == CP_PART_FINDINGS)
            == findings) {
            write_difference(w, e, &c->items[i]);
        }
    }
    cp_json_write_end(w);
}

static void write_effect(CpJsonWriter *w, const CpEval *e)
{
    const CpComparison *c = &e->effect;
    const size_t findings = c->part_differences[CP_PART_FINDINGS];
    if (!e->compared) {
        cp_json_write_null(w, "design_changes");
        cp_json_write_null(w, "findings");
        return;
    }
    cp_json_write_object(w, "design_changes");
    cp_json_write_uint(w, "count", c->count - findings);
    cp_json_write_uint(w, "not_requested", e->incidental);
    cp_json_write_uint(w, "missing", e->missing);
    cp_json_write_uint(w, "omitted", c->count - c->stored);
    write_list(w, e, false);
    cp_json_write_end(w);
    cp_json_write_object(w, "findings");
    cp_json_write_uint(w, "new", c->classes[CP_FINDING_NEW]);
    cp_json_write_uint(w, "fixed", c->classes[CP_FINDING_FIXED]);
    cp_json_write_uint(w, "unchanged", c->classes[CP_FINDING_UNCHANGED]
                                           + c->classes[CP_FINDING_MOVED]);
    cp_json_write_uint(w, "excluded", c->classes[CP_FINDING_EXCLUDED]);
    write_list(w, e, true);
    cp_json_write_end(w);
}

static void write_files(CpJsonWriter *w, const CpEval *e)
{
    static const char *const actions[] = {"replace", "create", "delete"};
    size_t touched = 0U;
    /* An apply that failed changed nothing. */
    const size_t count = e->mode == CP_EVAL_APPLY
        && e->state != CP_EVAL_APPLIED ? 0U : e->plan.count;
    cp_json_write_array(w, "changed_files");
    for (size_t i = 0U; i < count; ++i) {
        const CpTxEntry *entry = &e->plan.entries[i];
        touched += entry->action == CP_TX_CREATE ? 0U : 1U;
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "file", entry->path);
        cp_json_write_text(w, "action", actions[entry->action]);
        cp_json_write_optional(w, "before", entry->before);
        cp_json_write_optional(w, "after", entry->after);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
    cp_json_write_array(w, "replaced_records");
    for (size_t i = 0U; i < count; ++i) {
        if (cp_eval_replaces_edit(e, e->plan.entries[i].path)) {
            cp_json_write_text(w, NULL, e->plan.entries[i].path);
        }
    }
    cp_json_write_end(w);
    cp_json_write_uint(w, "unchanged_files",
        e->revisions[CP_REV_CURRENT].files.count - touched);
}

static void write_scope(CpJsonWriter *w, const CpEval *e)
{
    const CpEvalRequest *r = e->request;
    if (e->mode == CP_EVAL_APPLY) {
        return;
    }
    cp_json_write_array(w, "scope");
    if (e->mode == CP_EVAL_EDIT) {
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "file", r->sheet);
        cp_json_write_text(w, "reference", r->reference);
        cp_json_write_end(w);
    }
    if (r->scope_all) {
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "file", "all");
        cp_json_write_null(w, "reference");
        cp_json_write_end(w);
    }
    for (size_t i = 0U; i < r->scope_count; ++i) {
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "file", r->scopes[i].file);
        cp_json_write_optional(w, "reference", r->scopes[i].reference);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
    cp_json_write_array(w, "outside_scope");
    for (size_t i = 0U; i < e->outside_count
         && i < (size_t)CP_EVAL_MAX_SCOPES; ++i) {
        cp_json_write_text(w, NULL, e->outside[i]);
    }
    cp_json_write_end(w);
}

static void write_sources(CpJsonWriter *w, const CpEval *e)
{
    static const char *const names[CP_REV_COUNT] = {"baseline", "current",
                                                    "proposed", "merged"};
    cp_json_write_object(w, "revisions");
    for (size_t i = 0U; i < (size_t)CP_REV_COUNT; ++i) {
        cp_json_write_optional(w, names[i], e->revisions[i].files.digest);
    }
    cp_json_write_end(w);
    if (e->tool.version[0] == '\0') {
        cp_json_write_null(w, "toolchain");
        return;
    }
    cp_json_write_object(w, "toolchain");
    cp_json_write_text(w, "version", e->tool.version);
    cp_json_write_text(w, "commit", e->tool.commit);
    cp_json_write_text(w, "symbols", e->tool.symbols);
    cp_json_write_text(w, "footprints", e->tool.footprints);
    cp_json_write_end(w);
}

static void write_outstanding(CpJsonWriter *w, const CpEval *e)
{
    cp_json_write_array(w, "outstanding_checks");
    for (size_t i = 0U; i < sizeof outstanding / sizeof outstanding[0]; ++i) {
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "code", outstanding[i].code);
        cp_json_write_text(w, "message", outstanding[i].message);
        cp_json_write_end(w);
    }
    if (e->revisions[CP_REV_CURRENT].files.board_present) {
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "code", "board");
        cp_json_write_text(w, "message",
            "The board has the earlier design. Update it from the schematic in KiCad.");
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

static void write_error(CpJsonWriter *w, const CpEval *e)
{
    const CpError *error = &e->error;
    if (error->status == CP_STATUS_OK) {
        cp_json_write_null(w, "error");
        return;
    }
    cp_json_write_object(w, "error");
    cp_json_write_text(w, "category", error->category);
    cp_json_write_uint(w, "code", (unsigned long long)error->status);
    cp_json_write_text(w, "reason", error->reason);
    cp_json_write_text(w, "message", error->message);
    cp_json_write_text(w, "recovery", error->recovery);
    cp_json_write_optional(w, "file", e->problem_file);
    cp_json_write_end(w);
}

/* The members that depend on the place of the preview are not in the stored
 * report, because the digest covers its bytes. */
static void write_place(CpJsonWriter *w, const CpEval *e)
{
    static char next[65536]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    char undo[CP_PATH_CAP + CP_TX_NAME_CAP + 64];
    const bool good = (bool)(e->error.status == CP_STATUS_OK);
    const bool made = (bool)(good && e->state != CP_EVAL_NO_CHANGE);
    if (!cp_eval_next(e, next, sizeof next)) {
        next[0] = '\0';
    }
    cp_json_write_optional(w, "next", next);
    cp_json_write_optional(w, "preview", made ? e->preview : "");
    cp_json_write_optional(w, "digest", made ? e->digest : "");
    if (e->mode == CP_EVAL_APPLY) {
        cp_json_write_optional(w, "checkpoint", e->checkpoint);
        cp_json_write_optional(w, "undo",
            cp_eval_undo(e, undo, sizeof undo) ? undo : "");
    }
    cp_json_write_optional(w, "open_file",
                           e->revisions[CP_REV_CURRENT].files.lock);
}

/* A command that stopped before the comparison knows nothing about them. */
static void write_approvals(CpJsonWriter *w, const CpEval *e)
{
    if (e->affected.digest[0] == '\0') {
        cp_json_write_null(w, "affected_approvals");
        return;
    }
    cp_json_write_array(w, "affected_approvals");
    cp_review_affected_write(w, &e->affected);
    cp_json_write_end(w);
}

static void write_body(CpJsonWriter *w, const CpEval *e)
{
    cp_json_write_text(w, "project", e->project);
    write_sources(w, e);
    write_scope(w, e);
    if (e->mode != CP_EVAL_APPLY) {
        cp_json_write_uint(w, "open_decisions", e->open_decisions);
        cp_json_write_optional(w, "blocked_by", e->block_reason);
        write_items(w, e);
        write_links(w, e, true);
        write_links(w, e, false);
        write_classes(w, e);
        write_connections(w, e);
        write_effect(w, e);
        write_approvals(w, e);
    }
    write_files(w, e);
    write_outstanding(w, e);
}

bool cp_eval_report(const CpEval *e, bool stored, CpSink *sink)
{
    static const char *const operations[] = {"preview_edit",
        "preview_regeneration", "apply_preview"};
    CpJsonWriter w;
    if (e == NULL || sink == NULL) {
        return false;
    }
    cp_json_write_init_sink(&w, sink);
    cp_json_write_object(&w, NULL);
    cp_json_write_text(&w, "schema", "copperline.eval.v1");
    cp_json_write_text(&w, "operation", operations[e->mode]);
    cp_json_write_bool(&w, "ok", (bool)(e->error.status == CP_STATUS_OK
        && (e->state == CP_EVAL_READY || e->state == CP_EVAL_NO_CHANGE
            || e->state == CP_EVAL_APPLIED)));
    cp_json_write_text(&w, "state", cp_eval_state_name(e->state));
    cp_json_write_optional(&w, "summary", stored ? "" : e->summary);
    if (!stored) {
        write_place(&w, e);
    }
    cp_json_write_text(&w, "authority", "draft");
    cp_json_write_bool(&w, "approvals_carried_over", false);
    /* A refused command can have no project. */
    if (e->project[0] != '\0') {
        write_body(&w, e);
    }
    write_error(&w, e);
    cp_json_write_end(&w);
    return cp_json_write_finish(&w);
}
