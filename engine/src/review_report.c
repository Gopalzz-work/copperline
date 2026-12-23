#include "review_internal.h"
#include "command_text.h"
#include "json_write.h"
#include "text.h"

/* One JSON report of a review. It reads only the CpReview. */

const char *cp_review_item_state_name(CpReviewItemState state)
{
    static const char *const names[] = {"pending", "approved", "rejected",
                                        "superseded"};
    return names[state];
}

/* Summary */

static void add_count(CpText *text, size_t count, const char *one, // NOLINT(bugprone-easily-swappable-parameters)
                      const char *more)
{
    cp_text_uint(text, (unsigned long long)count);
    cp_text_add(text, count == 1U ? one : more);
}

void cp_review_summary(const CpReview *review, char out[CP_SUMMARY_CAP])
{
    size_t open = 0U;
    CpText text;
    cp_text_init(&text, out, CP_SUMMARY_CAP);
    for (size_t i = 0U; i < review->item_count; ++i) {
        open += review->items[i].state == CP_ITEM_APPROVED ? 0U : 1U;
    }
    if (review->approved) {
        cp_text_add(&text, "This exact revision is approved: each item has the approval of a person, and no result blocks it.");
        return;
    }
    cp_text_add(&text, "This revision is a draft: ");
    if (review->log.damaged) {
        cp_text_add(&text, "the decision history is damaged at ");
        cp_text_add(&text, review->log.problem);
    } else if (!cp_review_has_gate(review)) {
        cp_text_add(&text, "no mandatory requirement has a method for the schematic stage, so nothing was checked");
    } else {
        add_count(&text, review->blocking, " result blocks it, ",
                  " results block it, ");
        if (review->blocking_inputs > 0U) {
            add_count(&text, review->blocking_inputs,
                      " input is old or did not pass, ",
                      " inputs are old or did not pass, ");
        }
        cp_text_add(&text, "and ");
        add_count(&text, open, " item has no current approval",
                  " items have no current approval");
    }
    cp_text_char(&text, '.');
}

/* Only a command that exists now and that helps. */
void cp_review_next_command(const CpReview *review,
                            char out[CP_REVIEW_COMMAND_CAP])
{
    char path[CP_PATH_CAP];
    CpText text;
    bool question = cp_text_is(review->error.category, "invalid_requirements");
    out[0] = '\0';
    cp_text_init(&text, out, CP_REVIEW_COMMAND_CAP);
    if (cp_text_is(review->error.reason, "transaction_pending")) {
        cp_text_add(&text, "copperline tx");
        cp_command_argument(&text, review->project);
        return;
    }
    for (size_t i = 0U; i < review->row_count; ++i) {
        question = (bool)(question
            || cp_text_is(review->rows[i].reason, "ambiguous_load_mode"));
    }
    if ((question || (review->manifest[0] != '\0' && review->row_count == 0U))
        && cp_path_join(path, review->root,
                        review->inputs[CP_REVIEW_IN_REQUIREMENTS].path)) {
        cp_text_add(&text, "copperline check requirements");
        cp_command_argument(&text, path);
    }
}

/* Decisions */

static void write_person(CpJsonWriter *w, const CpDecisionEntry *entry)
{
    cp_json_write_uint(w, "sequence", entry->decision.sequence);
    cp_json_write_text(w, "action",
                       cp_decision_action_name(entry->decision.action));
    cp_json_write_bool(w, "proved", entry->authority.proved);
    /* Without a proof, the name is only a claim of the record. */
    cp_json_write_optional(w, "person", entry->authority.proved
        ? entry->authority.person : "");
    cp_json_write_optional(w, "key", entry->authority.proved
        ? entry->authority.key : "");
    cp_json_write_optional(w, "claimed_reviewer", entry->decision.reviewer);
    cp_json_write_text(w, "date", entry->decision.date);
    cp_json_write_optional(w, "reason", entry->decision.reason);
}

static void write_decision(CpJsonWriter *w, const char *key,
                           const CpDecisionEntry *entry)
{
    if (entry == NULL) {
        cp_json_write_null(w, key);
        return;
    }
    cp_json_write_object(w, key);
    write_person(w, entry);
    cp_json_write_end(w);
}

static void write_waiver(CpJsonWriter *w, const CpReview *review,
                         const CpReviewRow *row)
{
    const CpDecisionEntry *entry = cp_decision_last(&review->log, row->key);
    if (entry == NULL || entry->decision.action != CP_DECISION_WAIVE) {
        cp_json_write_null(w, "waiver");
        return;
    }
    const char *problem = cp_review_waiver_problem(review, row, entry);
    cp_json_write_object(w, "waiver");
    cp_json_write_bool(w, "valid", (bool)(problem == NULL));
    cp_json_write_optional(w, "problem", problem);
    write_person(w, entry);
    cp_json_write_text(w, "risk", entry->decision.risk);
    cp_json_write_text(w, "expires", entry->decision.expires);
    cp_json_write_end(w);
}

/* Items */

static void write_names(CpJsonWriter *w, const CpReview *review,
                        const CpReviewItem *item)
{
    const size_t index = (size_t)(item - review->items);
    const bool last = (bool)(index + 1U == review->item_count);
    cp_json_write_array(w, "inputs");
    for (size_t i = 0U; i < (last ? review->input_count : item->input_count);
         ++i) {
        cp_json_write_text(w, NULL,
            review->inputs[last ? i : item->inputs[i]].id);
    }
    cp_json_write_end(w);
    cp_json_write_array(w, "after");
    for (size_t i = 0U; i < (last ? index : item->after_count); ++i) {
        cp_json_write_text(w, NULL,
            review->items[last ? i : item->after[i]].id);
    }
    cp_json_write_end(w);
    cp_json_write_array(w, "blocks");
    for (size_t i = index + 1U; i < review->item_count; ++i) {
        const CpReviewItem *later = &review->items[i];
        bool named = (bool)(i + 1U == review->item_count);
        for (size_t k = 0U; k < later->after_count; ++k) {
            named = (bool)(named || later->after[k] == index);
        }
        if (named) {
            cp_json_write_text(w, NULL, later->id);
        }
    }
    cp_json_write_end(w);
}

bool cp_review_input_changed(const CpReview *review, size_t input)
{
    bool changed = false;
    for (size_t r = 0U; !changed && r < review->row_count; ++r) {
        const CpReviewRow *row = &review->rows[r];
        for (size_t i = 0U; i < row->use_count; ++i) {
            changed = (bool)(changed
                || (row->uses[i].input == input
                    && cp_review_use_is_stale(review, &row->uses[i])));
        }
    }
    return changed;
}

/* A record has only the digest of an item. An input has a name here when a
 * result recorded another hash for it. */
static void write_changed(CpJsonWriter *w, const CpReview *review,
                          const CpReviewItem *item)
{
    const bool last =
        (bool)(item == &review->items[review->item_count - 1U]);
    const size_t count = last ? review->input_count : item->input_count;
    size_t changed = 0U;
    for (size_t i = 0U; item->state == CP_ITEM_SUPERSEDED && i < count; ++i) {
        const size_t input = last ? i : item->inputs[i];
        if (!cp_review_input_changed(review, input)) {
            continue;
        }
        if (changed == 0U) {
            cp_json_write_array(w, "changed_inputs");
        }
        cp_json_write_text(w, NULL, review->inputs[input].id);
        changed++;
    }
    if (changed == 0U) {
        cp_json_write_null(w, "changed_inputs");
        return;
    }
    cp_json_write_end(w);
}

static void write_items(CpJsonWriter *w, const CpReview *review)
{
    cp_json_write_array(w, "items");
    for (size_t i = 0U; i < review->item_count; ++i) {
        const CpReviewItem *item = &review->items[i];
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "id", item->id);
        cp_json_write_text(w, "state", cp_review_item_state_name(item->state));
        cp_json_write_text(w, "digest", item->digest);
        cp_json_write_text(w, "title", item->title);
        cp_json_write_text(w, "risk", item->risk);
        write_names(w, review, item);
        write_decision(w, "decision", item->last);
        write_changed(w, review, item);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

/* Rows */

static void write_quantity(CpJsonWriter *w, const char *key, bool present,
                           const CpQuantity *quantity)
{
    if (!present) {
        cp_json_write_null(w, key);
        return;
    }
    cp_json_write_object(w, key);
    cp_json_write_micro(w, "value", quantity->value_micro);
    cp_json_write_text(w, "unit", cp_unit_name(quantity->unit));
    cp_json_write_end(w);
}

static void write_evidence(CpJsonWriter *w, const CpReviewRow *row)
{
    if (row->evidence[0] == '\0') {
        cp_json_write_null(w, "evidence");
        return;
    }
    cp_json_write_object(w, "evidence");
    cp_json_write_text(w, "path", row->evidence);
    cp_json_write_text(w, "recorded", row->evidence_hash);
    cp_json_write_optional(w, "current", row->evidence_current);
    cp_json_write_end(w);
}

static void write_uses(CpJsonWriter *w, const char *key,
                       const CpReview *review, const CpReviewUse *uses,
                       size_t count)
{
    cp_json_write_array(w, key);
    for (size_t i = 0U; i < count; ++i) {
        const CpReviewUse *use = &uses[i];
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "id", review->inputs[use->input].id);
        cp_json_write_text(w, "recorded", use->hash);
        cp_json_write_text(w, "current", review->inputs[use->input].hash);
        cp_json_write_bool(w, "stale", cp_review_use_is_stale(review, use));
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

static void write_row(CpJsonWriter *w, const CpReview *review,
                      const CpReviewRow *row)
{
    const CpRequirement *requirement =
        &review->requirements.requirements.requirements[row->requirement];
    char limits[CP_REVIEW_LIMITS_CAP];
    cp_json_write_object(w, NULL);
    cp_json_write_text(w, "key", row->key);
    cp_json_write_text(w, "requirement", requirement->id);
    cp_json_write_text(w, "case", cp_operating_point_name(row->point));
    cp_json_write_text(w, "method",
                       requirement->verifications[row->method].name);
    cp_json_write_text(w, "due", row->due ? "schematic" : "production");
    cp_json_write_bool(w, "mandatory", row->mandatory);
    cp_json_write_text(w, "state", cp_evidence_state_name(row->state));
    cp_json_write_text(w, "original_state",
                       cp_evidence_state_name(row->original));
    cp_json_write_optional(w, "reason", row->reason);
    cp_json_write_optional(w, "note", row->note);
    cp_json_write_bool(w, "blocks", cp_review_row_blocks(row));
    cp_json_write_text(w, "digest", row->digest);
    cp_json_write_optional(w, "expected",
        cp_review_limits_text(requirement, limits) ? limits : "");
    write_quantity(w, "minimum", requirement->limits.has_min,
                   &requirement->limits.min);
    write_quantity(w, "maximum", requirement->limits.has_max,
                   &requirement->limits.max);
    write_quantity(w, "measured", row->has_measured, &row->measured);
    cp_json_write_bool(w, "claimed", row->claimed);
    cp_json_write_optional(w, "tool", row->tool);
    cp_json_write_text(w, "requirement_sha256", row->requirement_current);
    cp_json_write_text(w, "claim_sha256", row->requirement_claim);
    write_evidence(w, row);
    write_uses(w, "inputs", review, row->uses, row->use_count);
    write_waiver(w, review, row);
    cp_json_write_end(w);
}

/* Each input with its hash now. A new result copies the hash from here. */
static void write_inputs(CpJsonWriter *w, const CpReview *review)
{
    cp_json_write_array(w, "inputs");
    for (size_t i = 0U; i < review->input_count; ++i) {
        const CpReviewInput *input = &review->inputs[i];
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "id", input->id);
        cp_json_write_text(w, "kind", input->kind);
        cp_json_write_optional(w, "path", input->path);
        cp_json_write_optional(w, "sha256", input->hash);
        cp_json_write_bool(w, "blocks", cp_review_input_blocks(review, i));
        cp_json_write_optional(w, "problem",
                               cp_review_input_problem(review, i));
        write_uses(w, "made_from", review, input->uses, input->use_count);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

static void write_later(CpJsonWriter *w, const CpReview *review)
{
    cp_json_write_array(w, "later");
    for (size_t i = 0U; i < review->row_count; ++i) {
        const CpReviewRow *row = &review->rows[i];
        if (!row->due) {
            cp_json_write_object(w, NULL);
            cp_json_write_text(w, "key", row->key);
            cp_json_write_text(w, "state",
                               cp_evidence_state_name(row->state));
            cp_json_write_bool(w, "mandatory", row->mandatory);
            cp_json_write_text(w, "due", "production");
            cp_json_write_end(w);
        }
    }
    cp_json_write_end(w);
}

/* Review */

static size_t count_items(const CpReview *review, CpReviewItemState state)
{
    size_t count = 0U;
    for (size_t i = 0U; i < review->item_count; ++i) {
        count += review->items[i].state == state ? 1U : 0U;
    }
    return count;
}

static size_t count_rows(const CpReview *review, CpEvidenceState state)
{
    size_t count = 0U;
    for (size_t i = 0U; i < review->row_count; ++i) {
        count += review->rows[i].state == state ? 1U : 0U;
    }
    return count;
}

static void write_counts(CpJsonWriter *w, const CpReview *review)
{
    size_t claimed = 0U;
    size_t later = 0U;
    for (size_t i = 0U; i < review->row_count; ++i) {
        claimed += review->rows[i].claimed ? 1U : 0U;
        later += review->rows[i].due ? 0U : 1U;
    }
    cp_json_write_object(w, "counts");
    cp_json_write_uint(w, "items", review->item_count);
    for (unsigned i = 0U; i <= (unsigned)CP_ITEM_SUPERSEDED; ++i) {
        cp_json_write_uint(w, cp_review_item_state_name((CpReviewItemState)i),
                           count_items(review, (CpReviewItemState)i));
    }
    cp_json_write_uint(w, "rows", review->row_count);
    for (unsigned i = 0U; i <= (unsigned)CP_EVIDENCE_WAIVED; ++i) {
        cp_json_write_uint(w, cp_evidence_state_name((CpEvidenceState)i),
                           count_rows(review, (CpEvidenceState)i));
    }
    cp_json_write_uint(w, "claimed", claimed);
    cp_json_write_uint(w, "blocking", review->blocking);
    cp_json_write_uint(w, "blocking_inputs", review->blocking_inputs);
    cp_json_write_uint(w, "later", later);
    cp_json_write_end(w);
}

static void write_blocking(CpJsonWriter *w, const CpReview *review)
{
    cp_json_write_object(w, "blocking");
    cp_json_write_array(w, "items");
    for (size_t i = 0U; i < review->item_count; ++i) {
        if (review->items[i].state != CP_ITEM_APPROVED) {
            cp_json_write_text(w, NULL, review->items[i].id);
        }
    }
    cp_json_write_end(w);
    cp_json_write_array(w, "rows");
    for (size_t i = 0U; i < review->row_count; ++i) {
        if (cp_review_row_blocks(&review->rows[i])) {
            cp_json_write_text(w, NULL, review->rows[i].key);
        }
    }
    cp_json_write_end(w);
    cp_json_write_array(w, "inputs");
    for (size_t i = 0U; i < review->input_count; ++i) {
        if (cp_review_input_blocks(review, i)) {
            cp_json_write_text(w, NULL, review->inputs[i].id);
        }
    }
    cp_json_write_end(w);
    cp_json_write_end(w);
}

/* The approvals and waivers without a proof. They have no effect. */
static void write_refused(CpJsonWriter *w, const CpReview *review)
{
    cp_json_write_array(w, "refused");
    for (size_t i = 0U; i < review->log.count; ++i) {
        const CpDecisionEntry *entry = &review->log.entries[i];
        if (entry->authority.proved
            || (entry->decision.action != CP_DECISION_APPROVE
                && entry->decision.action != CP_DECISION_WAIVE)) {
            continue;
        }
        cp_json_write_object(w, NULL);
        write_person(w, entry);
        cp_json_write_text(w, "refused_reason",
            entry->authority.reason[0] == '\0' ? "no_proof"
                                               : entry->authority.reason);
        cp_json_write_array(w, "targets");
        for (size_t k = 0U; k < entry->decision.target_count; ++k) {
            cp_json_write_text(w, NULL, entry->decision.targets[k].id);
        }
        cp_json_write_end(w);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

static void write_history(CpJsonWriter *w, const CpReview *review)
{
    cp_json_write_object(w, "history");
    cp_json_write_uint(w, "records", review->log.count);
    cp_json_write_bool(w, "damaged", review->log.damaged);
    cp_json_write_optional(w, "reason",
                           review->log.damaged ? "history_damaged" : "");
    cp_json_write_optional(w, "file", review->log.problem);
    cp_json_write_end(w);
}

void cp_review_write_error(CpJsonWriter *w, const CpError *error)
{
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
    cp_json_write_end(w);
}

bool cp_review_report(const CpReview *review, CpSink *sink)
{
    char summary[CP_SUMMARY_CAP];
    char next[CP_REVIEW_COMMAND_CAP];
    CpJsonWriter w;
    if (review == NULL || sink == NULL) {
        return false;
    }
    const bool good = (bool)(review->error.status == CP_STATUS_OK);
    cp_review_summary(review, summary);
    cp_review_next_command(review, next);
    cp_json_write_init_sink(&w, sink);
    cp_json_write_object(&w, NULL);
    cp_json_write_text(&w, "schema", CP_REVIEW_REPORT_SCHEMA);
    cp_json_write_text(&w, "operation", "review");
    cp_json_write_bool(&w, "ok", good);
    cp_json_write_bool(&w, "complete", (bool)(review->manifest[0] != '\0'));
    cp_json_write_text(&w, "summary", good ? summary : review->error.message);
    cp_json_write_optional(&w, "next", next);
    cp_json_write_optional(&w, "review", review->file);
    cp_json_write_optional(&w, "project", review->project);
    cp_json_write_optional(&w, "manifest", review->manifest);
    cp_json_write_text(&w, "authority", review->approved ? "approved"
                                                         : "draft");
    write_counts(&w, review);
    write_blocking(&w, review);
    write_inputs(&w, review);
    write_items(&w, review);
    cp_json_write_array(&w, "rows");
    for (size_t i = 0U; i < review->row_count; ++i) {
        write_row(&w, review, &review->rows[i]);
    }
    cp_json_write_end(&w);
    write_later(&w, review);
    write_refused(&w, review);
    write_history(&w, review);
    cp_review_write_error(&w, &review->error);
    cp_json_write_end(&w);
    return cp_json_write_finish(&w);
}
