#include "command_text.h"
#include "review_decide.h"
#include "review_internal.h"
#include "text.h"

/* The text that a person reads before the signature, and the JSON report about
 * one record. */

/* Text for a person */

/* A text of a file in quotation marks. It cannot make a new line, change the
 * order of the characters or look like a label of Copperline. */
static void quoted(CpSink *out, const char *text)
{
    char shown[CP_JSON_CHAR_CAP];
    size_t used = 1U;
    cp_sink_char(out, '"');
    for (size_t i = 0U; used > 0U && !out->failed; i += used) {
        used = cp_json_char(&text[i], 4U, shown);
        cp_sink_text(out, shown);
    }
    cp_sink_char(out, '"');
}

static void field(CpSink *out, const char *label, const char *text) // NOLINT(bugprone-easily-swappable-parameters)
{
    cp_sink_text(out, label);
    if (text[0] == '\0') {
        cp_sink_text(out, "none");
    } else {
        quoted(out, text);
    }
    cp_sink_char(out, '\n');
}

static void number(CpSink *out, size_t value)
{
    char text[24];
    CpText digits;
    cp_text_init(&digits, text, sizeof text);
    cp_text_uint(&digits, (unsigned long long)value);
    cp_sink_text(out, text);
}

/* "record 3 (reject) of 2026-12-23 by "R. Example": "reason"" */
static void record_line(CpSink *out, const char *label,
                        const CpDecisionEntry *entry)
{
    cp_sink_text(out, label);
    cp_sink_text(out, "record ");
    number(out, entry->decision.sequence);
    cp_sink_text(out, " (");
    cp_sink_text(out, cp_decision_action_name(entry->decision.action));
    cp_sink_text(out, ") of ");
    cp_sink_text(out, entry->decision.date);
    cp_sink_text(out, " by ");
    quoted(out, entry->decision.reviewer);
    cp_sink_text(out, ": ");
    quoted(out, entry->decision.reason);
    cp_sink_char(out, '\n');
}

/* The digest that this entry has for the target, or NULL. */
static const char *digest_in(const CpDecisionEntry *entry, const char *id)
{
    for (size_t i = 0U; i < entry->decision.target_count; ++i) {
        if (cp_text_is(entry->decision.targets[i].id, id)) {
            return entry->decision.targets[i].digest;
        }
    }
    return NULL;
}

/* The last proved decision of the same kind about this target. */
static const CpDecisionEntry *last_proved(const CpReview *review,
                                          CpDecisionAction action,
                                          const char *id)
{
    for (size_t i = review->log.count; i > 0U; --i) {
        const CpDecisionEntry *entry = &review->log.entries[i - 1U];
        if (entry->authority.proved && entry->decision.action == action
            && digest_in(entry, id) != NULL) {
            return entry;
        }
    }
    return NULL;
}

static bool uses_input(const CpReview *review, const char *id, size_t input)
{
    const size_t row = cp_review_find_row(review, id);
    const size_t item = cp_review_find_item(review, id);
    if (row < review->row_count) {
        return cp_review_row_uses(&review->rows[row], input);
    }
    bool found = cp_text_is(id, CP_REVIEW_FINAL);
    for (size_t i = 0U; item < review->item_count
         && i < review->items[item].input_count; ++i) {
        found = (bool)(found || review->items[item].inputs[i] == input);
    }
    return found;
}

/* What is different after the last proved decision. A record has no hashes of
 * the inputs, so an input has a name here only when a result recorded another
 * hash for it. */
static void show_change(const CpReview *review, CpDecisionAction action,
                        const CpDecisionTarget *target, CpSink *out)
{
    const CpDecisionEntry *last = last_proved(review, action, target->id);
    size_t named = 0U;
    if (last == NULL) {
        cp_sink_text(out, "    Before:   no signed decision of this kind\n");
        return;
    }
    record_line(out, "    Before:   ", last);
    cp_sink_text(out, "    Changed:  ");
    if (cp_text_is(digest_in(last, target->id), target->digest)) {
        cp_sink_text(out, "nothing after that record\n");
        return;
    }
    for (size_t i = 0U; i < review->input_count; ++i) {
        if (uses_input(review, target->id, i)
            && cp_review_input_changed(review, i)) {
            cp_sink_text(out, named == 0U ? "" : ", ");
            quoted(out, review->inputs[i].id);
            named++;
        }
    }
    cp_sink_text(out, named == 0U
        ? "yes, but the results do not show which input\n" : "\n");
}

/* A newer rejection or reopening stays, also after the signature. */
static void show_newer(const CpReview *review, const CpDecisionEntry *entry,
                       const char *id, CpSink *out)
{
    const CpDecisionEntry *last = cp_decision_last(&review->log, id);
    if (last != NULL && last->decision.sequence > entry->decision.sequence) {
        record_line(out, "    NO EFFECT HERE: a newer record decides: ", last);
    }
}

static void show_values(const CpReview *review, const CpReviewRow *row,
                        CpSink *out)
{
    char limits[CP_REVIEW_LIMITS_CAP];
    char measured[CP_REVIEW_LIMITS_CAP];
    if (row->has_measured
        && cp_quantity_format(&row->measured, measured, sizeof measured)
        && cp_review_limits_text(
            &review->requirements.requirements.requirements[row->requirement],
            limits)) {
        field(out, "      Measured: ", measured);
        field(out, "      Expected: ", limits);
    }
    if (row->note[0] != '\0') {
        field(out, "      Claim:    ", row->note);
    }
}

/* Each row of the item that is not a calculated pass. */
static void show_rows(const CpReview *review, size_t item, CpSink *out)
{
    for (size_t i = 0U; i < review->row_count; ++i) {
        const CpReviewRow *row = &review->rows[i];
        if (!cp_review_item_has_row(review, item, i)
            || (row->state == CP_EVIDENCE_PASS && !row->claimed)) {
            continue;
        }
        cp_sink_text(out, "    Result:   ");
        quoted(out, row->key);
        cp_sink_text(out, " is ");
        cp_sink_text(out, cp_evidence_state_name(row->state));
        if (row->reason[0] != '\0') {
            cp_sink_text(out, ", ");
            cp_sink_text(out, row->reason);
        }
        cp_sink_text(out, row->due ? "" : ", for production");
        cp_sink_text(out, row->mandatory ? "" : ", not mandatory");
        cp_sink_char(out, '\n');
        show_values(review, row, out);
        if (row->waiver != NULL) {
            field(out, "      Waived risk:  ", row->waiver->decision.risk);
            field(out, "      Waived until: ", row->waiver->decision.expires);
        }
    }
}

static void show_item(const CpReview *review, const CpDecisionEntry *entry,
                      const CpDecisionTarget *target, CpSink *out)
{
    const size_t at = cp_review_find_item(review, target->id);
    if (at >= review->item_count) {
        return;
    }
    const CpReviewItem *item = &review->items[at];
    field(out, "  Item:       ", item->id);
    field(out, "    Title:    ", item->title);
    field(out, "    Risk:     ", item->risk);
    field(out, "    Digest:   ", target->digest);
    field(out, "    State:    ", cp_review_item_state_name(item->state));
    show_change(review, CP_DECISION_APPROVE, target, out);
    show_newer(review, entry, target->id, out);
    show_rows(review, at, out);
}

static void show_waiver(const CpReview *review, const CpDecisionEntry *entry,
                        CpSink *out)
{
    const CpDecision *d = &entry->decision;
    const size_t at = cp_review_find_row(review, d->targets[0].id);
    if (at >= review->row_count) {
        return;
    }
    const CpReviewRow *row = &review->rows[at];
    field(out, "  Row:        ", row->key);
    field(out, "    Result:   ", d->original.state);
    field(out, "    Because:  ", d->original.reason);
    field(out, "    Expected: ", d->original.expected);
    field(out, "    Measured: ", d->original.measured);
    field(out, "    Claim:    ", row->note);
    field(out, "    Digest:   ", d->targets[0].digest);
    field(out, "    Reason:   ", d->reason);
    field(out, "    Risk:     ", d->risk);
    field(out, "    Until:    ", d->expires);
    show_change(review, CP_DECISION_WAIVE, &d->targets[0], out);
    show_newer(review, entry, d->targets[0].id, out);
}

void cp_review_show_record(const CpReview *review, const CpDecisionEntry *entry,
                           const char *file, CpSink *display)
{
    if (review == NULL || entry == NULL || file == NULL || display == NULL) {
        return;
    }
    const CpDecision *d = &entry->decision;
    const bool waiver = (bool)(d->action == CP_DECISION_WAIVE);
    cp_sink_text(display, waiver
        ? "You are about to sign a WAIVER. A result that is not good will then not block the approval.\n"
        : "You are about to sign an APPROVAL.\n");
    cp_sink_text(display, "Read all of this text first. A text in quotation marks comes from a file.\n\n");
    field(display, "Review:       ", review->file);
    field(display, "Project:      ", review->project);
    field(display, "Manifest:     ", review->manifest);
    field(display, "Record:       ", file);
    field(display, "Record hash:  ", entry->hash);
    field(display, "Action:       ", cp_decision_action_name(d->action));
    field(display, "Person:       ", d->reviewer);
    field(display, "Date:         ", d->date);
    if (!waiver) {
        field(display, "Reason:       ", d->reason);
    }
    cp_sink_char(display, '\n');
    for (size_t i = 0U; !waiver && i < d->target_count; ++i) {
        show_item(review, entry, &d->targets[i], display);
    }
    if (waiver) {
        show_waiver(review, entry, display);
    }
    cp_sink_text(display, "\nDo not give the password if one of these lines is not what you decided.\n");
}

/* Report */

static const char *signature_name(CpSignatureState state)
{
    static const char *const names[] = {"not_necessary", "missing",
                                        "not_checked", "valid"};
    return names[state];
}

static void next_command(const CpReview *review, const CpReviewRecord *record,
                         char out[CP_REVIEW_COMMAND_CAP])
{
    CpText text;
    cp_review_next_command(review, out);
    if (out[0] != '\0' || review->manifest[0] == '\0') {
        return;
    }
    cp_text_init(&text, out, CP_REVIEW_COMMAND_CAP);
    cp_text_add(&text, "copperline review");
    cp_command_argument(&text, review->file);
    if (record->file[0] != '\0' && record->signature == CP_SIGNATURE_MISSING) {
        cp_text_add(&text, " --sign ");
        cp_text_uint(&text, record->decision.sequence);
        /* The person puts the name of the key file here. */
        cp_text_add(&text, " --key <key-file>");
    }
}

/* A newer rejection or reopening can decide, also after a signature. */
static bool has_effect(const CpReview *review, const CpReviewRecord *record)
{
    bool effect = (bool)(record->signature == CP_SIGNATURE_NOT_NECESSARY);
    for (size_t i = 0U; record->signature == CP_SIGNATURE_VALID
         && i < record->decision.target_count; ++i) {
        const CpDecisionEntry *last =
            cp_decision_last(&review->log, record->decision.targets[i].id);
        effect = (bool)(effect || (last != NULL && last->decision.sequence
                                                   == record->decision.sequence));
    }
    return effect;
}

static void write_record(CpJsonWriter *w, const CpReview *review,
                         const CpReviewRecord *record)
{
    const CpDecision *d = &record->decision;
    const bool waiver = (bool)(d->action == CP_DECISION_WAIVE);
    if (record->file[0] == '\0') {
        cp_json_write_null(w, "record");
        return;
    }
    cp_json_write_object(w, "record");
    cp_json_write_uint(w, "sequence", d->sequence);
    cp_json_write_text(w, "file", record->file);
    cp_json_write_text(w, "action", cp_decision_action_name(d->action));
    cp_json_write_bool(w, "has_effect", has_effect(review, record));
    cp_json_write_text(w, "signature", signature_name(record->signature));
    cp_json_write_text(w, "claimed_reviewer", d->reviewer);
    cp_json_write_text(w, "date", d->date);
    cp_json_write_text(w, "manifest", d->manifest);
    cp_json_write_array(w, "targets");
    for (size_t i = 0U; i < d->target_count; ++i) {
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "id", d->targets[i].id);
        cp_json_write_text(w, "digest", d->targets[i].digest);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
    cp_json_write_optional(w, "reason", d->reason);
    if (waiver) {
        cp_json_write_object(w, "original");
        cp_json_write_text(w, "state", d->original.state);
        cp_json_write_optional(w, "reason", d->original.reason);
        cp_json_write_optional(w, "expected", d->original.expected);
        cp_json_write_optional(w, "measured", d->original.measured);
        cp_json_write_end(w);
        cp_json_write_text(w, "risk", d->risk);
        cp_json_write_text(w, "expires", d->expires);
    }
    cp_json_write_end(w);
}

static const char *summary_of(const CpReview *review,
                              const CpReviewRecord *record)
{
    static const char *const texts[] = {
        "The record is in the history, and it has effect now. It gives no authority.",
        "The record is prepared. It has NO effect until the person that it names signs it.",
        "The record has a signature, but this version cannot check it. It has no effect here.",
        "The record has a valid signature. The review shows the state of each item and row."};
    return review->error.status == CP_STATUS_OK ? texts[record->signature]
                                                : review->error.message;
}

bool cp_review_record_report(const CpReview *review,
                             const CpReviewRecord *record, CpSink *sink)
{
    char next[CP_REVIEW_COMMAND_CAP];
    CpJsonWriter w;
    if (review == NULL || record == NULL || sink == NULL) {
        return false;
    }
    next_command(review, record, next);
    cp_json_write_init_sink(&w, sink);
    cp_json_write_object(&w, NULL);
    cp_json_write_text(&w, "schema", CP_REVIEW_RECORD_REPORT_SCHEMA);
    cp_json_write_text(&w, "operation", "review");
    cp_json_write_bool(&w, "ok",
                       (bool)(review->error.status == CP_STATUS_OK));
    cp_json_write_text(&w, "summary", summary_of(review, record));
    cp_json_write_optional(&w, "next", next);
    cp_json_write_optional(&w, "review", review->file);
    cp_json_write_optional(&w, "project", review->project);
    cp_json_write_optional(&w, "manifest", review->manifest);
    write_record(&w, review, record);
    cp_review_write_error(&w, &review->error);
    cp_json_write_end(&w);
    return cp_json_write_finish(&w);
}
