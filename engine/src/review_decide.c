#include "review_decide.h"
#include "command_text.h"
#include "review_internal.h"
#include "review_sign.h"
#include "text.h"

/* The rules for a new record are also the rules for the signature: a record can
 * come from another program, and a person signs only what is true now. */

#define REVISION "revision"

static bool refuse(CpReview *review, CpStatus status, const char *reason, // NOLINT(bugprone-easily-swappable-parameters)
                   const char *message, const char *name)
{
    char text[CP_ERROR_CAP];
    CpText out;
    cp_text_init(&out, text, sizeof text);
    cp_text_add(&out, message);
    if (name != NULL) {
        cp_text_add(&out, " Name: ");
        cp_text_add(&out, name);
    }
    cp_error_set(&review->error, status,
        status == CP_STATUS_INPUT ? "invalid_input" : reason, reason,
        out.failed ? message : text,
        "Nothing was written. Run 'copperline review <file>' to see the names, states and digests of this moment, and then decide again.");
    return false;
}

static bool is_action(const CpDecision *d, CpDecisionAction action)
{
    return (bool)(d->action == action);
}

static bool needs_signature(const CpDecision *d)
{
    return (bool)(is_action(d, CP_DECISION_APPROVE)
                  || is_action(d, CP_DECISION_WAIVE));
}

static bool has_target(const CpDecision *d, const char *id)
{
    size_t i = 0U;
    while (i < d->target_count && !cp_text_is(d->targets[i].id, id)) {
        i++;
    }
    return (bool)(i < d->target_count);
}

/* The current digest of an item or a row that this action can have, or NULL. */
static const char *digest_of(const CpReview *review, CpDecisionAction action,
                             const char *id)
{
    const size_t item = cp_review_find_item(review, id);
    const size_t row = cp_review_find_row(review, id);
    if (item < review->item_count && action != CP_DECISION_WAIVE) {
        return review->items[item].digest;
    }
    if (row < review->row_count
        && (action == CP_DECISION_WAIVE || action == CP_DECISION_REOPEN)) {
        return review->rows[row].digest;
    }
    return NULL;
}

/* Rules */

static bool approval_ok(CpReview *review, const CpDecision *d)
{
    if (!has_target(d, CP_REVIEW_FINAL)) {
        return true;
    }
    if (!cp_review_has_gate(review)) {
        return refuse(review, CP_STATUS_GATE, "approval_blocked",
            "The schematic cannot be approved: no mandatory requirement has a method for the schematic stage, so nothing was checked.",
            NULL);
    }
    for (size_t i = 0U; i < review->row_count; ++i) {
        if (cp_review_row_blocks(&review->rows[i])) {
            return refuse(review, CP_STATUS_GATE, "approval_blocked",
                "The schematic cannot be approved while a result blocks it. The other items can be approved by name.",
                review->rows[i].key);
        }
    }
    for (size_t i = 0U; i < review->input_count; ++i) {
        if (cp_review_input_blocks(review, i)) {
            return refuse(review, CP_STATUS_GATE, "approval_blocked",
                "The schematic cannot be approved while an input was made from another revision, or while a check did not pass. Correct the design, and make this file again. Its name follows.",
                review->inputs[i].id);
        }
    }
    for (size_t i = 0U; i + 1U < review->item_count; ++i) {
        if (review->items[i].state != CP_ITEM_APPROVED
            && !has_target(d, review->items[i].id)) {
            return refuse(review, CP_STATUS_GATE, "approval_blocked",
                "The schematic cannot be approved before each other item is approved, or without it in the same record.",
                review->items[i].id);
        }
    }
    return true;
}

/* The result as it is now. The waiver keeps it. */
static bool original_of(const CpReview *review, const CpReviewRow *row,
                        CpDecisionOriginal *out)
{
    char limits[CP_REVIEW_LIMITS_CAP];
    cp_zero_bytes(out, sizeof *out);
    return (bool)(cp_review_limits_text(
            &review->requirements.requirements.requirements[row->requirement],
            limits)
        && cp_copy(out->state, sizeof out->state,
                   cp_evidence_state_name(row->original))
        && cp_copy(out->reason, sizeof out->reason, row->reason)
        && cp_copy(out->expected, sizeof out->expected, limits)
        && (!row->has_measured
            || cp_quantity_format(&row->measured, out->measured,
                                  sizeof out->measured)));
}

static bool same_original(const CpDecisionOriginal *left,
                          const CpDecisionOriginal *right)
{
    return (bool)(cp_text_is(left->state, right->state)
                  && cp_text_is(left->reason, right->reason)
                  && cp_text_is(left->expected, right->expected)
                  && cp_text_is(left->measured, right->measured));
}

static bool end_ok(CpReview *review, const CpDecision *d,
                   const CpReviewRow *row)
{
    if (!cp_text_is(d->expires, REVISION) && !cp_decision_date_ok(d->expires)) {
        return refuse(review, CP_STATUS_INPUT, "invalid_expiry",
            "A waiver needs an end: a date in the form YYYY-MM-DD, or 'revision'.",
            NULL);
    }
    if (!cp_review_waiver_date_ok(row, d->expires)) {
        return refuse(review, CP_STATUS_INPUT, "date_not_permitted",
            "This row can have a waiver for this revision only: --expires revision. The row has no result, two or more results, or evidence for other conditions. Thus a later change could leave a waiver with a date valid.",
            row->key);
    }
    if (cp_decision_expired(d, review->manifest, review->today)) {
        return refuse(review, CP_STATUS_INPUT, "waiver_expired",
                      "The end of the waiver is in the past.", row->key);
    }
    return true;
}

static bool waiver_ok(CpReview *review, const CpDecision *d)
{
    CpDecisionOriginal original;
    const char *id = d->target_count == 1U ? d->targets[0].id : NULL;
    const size_t at = id == NULL ? review->row_count
                                 : cp_review_find_row(review, id);
    if (at >= review->row_count) {
        return refuse(review, CP_STATUS_INPUT, "cannot_waive",
                      "A waiver is for exactly one row.", id);
    }
    const CpReviewRow *row = &review->rows[at];
    if (row->original != CP_EVIDENCE_FAIL
        && row->original != CP_EVIDENCE_NOT_CHECKED) {
        return refuse(review, CP_STATUS_INPUT, "cannot_waive",
            "Only a result that is 'fail' or 'not_checked' can have a waiver.",
            id);
    }
    if (!original_of(review, row, &original)
        || !same_original(&original, &d->original)) {
        return refuse(review, CP_STATUS_SCOPE, "target_changed",
            "The record has another result than the review.", id);
    }
    return end_ok(review, d, row);
}

/* A record without a proof counts too. It can get its proof later. */
static bool reopening_ok(CpReview *review, const CpDecision *d)
{
    for (size_t i = 0U; i < d->target_count; ++i) {
        size_t n = review->log.count;
        while (n > 0U && !has_target(&review->log.entries[n - 1U].decision,
                                     d->targets[i].id)) {
            n--;
        }
        if (n == 0U || is_action(&review->log.entries[n - 1U].decision,
                                 CP_DECISION_REOPEN)) {
            return refuse(review, CP_STATUS_INPUT, "nothing_to_reopen",
                "This item or row has no decision to reopen.",
                d->targets[i].id);
        }
    }
    return true;
}

static bool rules_ok(CpReview *review, const CpDecision *d)
{
    for (size_t i = 0U; i < d->target_count; ++i) {
        const char *digest = digest_of(review, d->action, d->targets[i].id);
        if (digest != NULL && !cp_text_is(digest, d->targets[i].digest)) {
            return refuse(review, CP_STATUS_SCOPE, "target_changed",
                          "The record is for another state of this target.",
                          d->targets[i].id);
        }
        if (digest == NULL && !is_action(d, CP_DECISION_WAIVE)) {
            return refuse(review, CP_STATUS_INPUT, "unknown_target",
                is_action(d, CP_DECISION_REOPEN)
                    ? "The review has no item and no row with this name."
                    : "The review has no item with this name. A row can have a waiver only.",
                d->targets[i].id);
        }
    }
    switch (d->action) {
    case CP_DECISION_APPROVE:
        return approval_ok(review, d);
    case CP_DECISION_WAIVE:
        return waiver_ok(review, d);
    case CP_DECISION_REOPEN:
        return reopening_ok(review, d);
    case CP_DECISION_REJECT:
    default:
        return true;
    }
}

/* Read */

static bool read_review(const char *path, const CpAuthoritySource *source,
                        CpReview *review)
{
    if (!cp_review_read(path, source, review)) {
        return false;
    }
    if (review->log.damaged) {
        (void)refuse(review, CP_STATUS_GATE, "history_damaged",
            "The history of the decisions is damaged, so no decision can be added.",
            review->log.problem);
        (void)cp_copy(review->error.recovery, sizeof review->error.recovery,
            "Restore the complete '.decisions' directory from your version control. Copperline does not repair a history.");
        return false;
    }
    return true;
}

/* Add */

static bool copy_text(char *out, size_t cap, const char *text)
{
    return (bool)(text == NULL || cp_copy(out, cap, text));
}

static bool add_target(CpReview *review, CpDecision *d, const char *id)
{
    if (d->target_count >= (size_t)CP_DECISION_TARGETS || id == NULL) {
        return refuse(review, CP_STATUS_INPUT, "limit_exceeded",
                      "A decision needs from 1 to 64 targets.", NULL);
    }
    const char *digest = digest_of(review, d->action, id);
    CpDecisionTarget *target = &d->targets[d->target_count];
    d->target_count++;
    /* The rules refuse a name that is not known or too long. */
    (void)cp_copy(target->id, sizeof target->id, id);
    return cp_copy(target->digest, sizeof target->digest,
                   digest == NULL ? "" : digest);
}

static bool add_targets(CpReview *review, const CpReviewRequest *request,
                        CpDecision *d)
{
    const bool all = (bool)(d->action == CP_DECISION_APPROVE
        && request->target_count == 1U
        && cp_text_is(request->targets[0], CP_REVIEW_ALL));
    const size_t count = all ? review->item_count : request->target_count;
    bool good = (bool)(count > 0U
        || refuse(review, CP_STATUS_INPUT, "unknown_target",
                  "A decision needs an item or a row.", NULL));
    for (size_t i = 0U; good && i < count; ++i) {
        good = add_target(review, d, all ? review->items[i].id
                                         : request->targets[i]);
    }
    return good;
}

static bool fill(CpReview *review, const CpReviewRequest *request,
                 CpDecision *d)
{
    cp_zero_bytes(d, sizeof *d);
    d->action = request->action;
    if (!copy_text(d->review, sizeof d->review, review->name)
        || !copy_text(d->manifest, sizeof d->manifest, review->manifest)
        || !copy_text(d->date, sizeof d->date, review->today)
        || !copy_text(d->reviewer, sizeof d->reviewer, request->person)
        || !copy_text(d->reason, sizeof d->reason, request->reason)
        || !copy_text(d->risk, sizeof d->risk, request->risk)) {
        return refuse(review, CP_STATUS_INPUT, "limit_exceeded",
            "The name of the person can have 127 bytes. The reason and the risk can have 511 bytes.",
            NULL);
    }
    /* A long text is not a date, and the rules refuse it. */
    (void)copy_text(d->expires, sizeof d->expires, request->expires);
    if (request->expires != NULL && !cp_text_is(d->expires, request->expires)) {
        d->expires[0] = '\0';
    }
    if (!add_targets(review, request, d)) {
        return false;
    }
    const size_t row = cp_review_find_row(review, d->targets[0].id);
    return (bool)(d->action != CP_DECISION_WAIVE || row >= review->row_count
        || original_of(review, &review->rows[row], &d->original)
        || refuse(review, CP_STATUS_INTERNAL, "internal",
                  "The result cannot be copied to the record.", NULL));
}

bool cp_review_add(const CpReviewRequest *request,
                   const CpAuthoritySource *source, CpReview *review,
                   CpReviewRecord *record)
{
    char directory[CP_PATH_CAP];
    if (request == NULL || review == NULL || record == NULL) {
        return false;
    }
    cp_zero_bytes(record, sizeof *record);
    if (!read_review(request->input, source, review)) {
        return false;
    }
    CpDecision *d = &record->decision;
    d->action = request->action;
    if ((needs_signature(d) || request->manifest != NULL)
        && !cp_text_is(request->manifest, review->manifest)) {
        return refuse(review, CP_STATUS_SCOPE, "stale_manifest",
            "The review has another manifest than the one that was seen. A file changed after that, or the digest is wrong.",
            NULL);
    }
    /* A signature for another name is never a proof, so say it before the
     * person signs. */
    if (needs_signature(d) && !cp_review_person_ok(request->person)) {
        return refuse(review, CP_STATUS_INPUT, "name_not_permitted",
            "The list of approvers cannot have this name. Use a name without spaces and special characters, for example r.example.",
            NULL);
    }
    if (!fill(review, request, d) || !rules_ok(review, d)) {
        return false;
    }
    if (!cp_decision_directory(review->file, directory)) {
        return refuse(review, CP_STATUS_INPUT, "limit_exceeded",
                      "The path of the decisions is too long.", NULL);
    }
    record->signature = needs_signature(d) ? CP_SIGNATURE_MISSING
                                           : CP_SIGNATURE_NOT_NECESSARY;
    return cp_decision_log_add(directory, d, record->file, &review->error);
}

/* Sign */

static bool read_number(const char *text, size_t *number)
{
    size_t value = 0U;
    size_t i = 0U;
    for (; text != NULL && i < 4U && text[i] >= '0' && text[i] <= '9'; ++i) {
        value = value * 10U + (size_t)(text[i] - '0');
    }
    *number = value;
    return (bool)(i > 0U && text[i] == '\0' && value > 0U);
}

/* The canonical path of a record that the history has. */
static bool record_path(const CpReview *review, size_t number,
                        char out[CP_PATH_CAP])
{
    char directory[CP_PATH_CAP];
    char name[CP_NAME_CAP];
    CpText text;
    cp_text_init(&text, name, sizeof name);
    for (size_t scale = 1000U; scale > number; scale /= 10U) {
        cp_text_char(&text, '0');
    }
    cp_text_uint(&text, (unsigned long long)number);
    cp_text_add(&text, ".json");
    return (bool)(!text.failed && cp_decision_directory(review->file, directory)
                  && cp_path_join(out, directory, name));
}

static bool signable(CpReview *review, size_t number)
{
    if (number == 0U || number > review->log.count) {
        return refuse(review, CP_STATUS_INPUT, "unknown_record",
                      "The history has no record with this number.", NULL);
    }
    const CpDecisionEntry *entry = &review->log.entries[number - 1U];
    if (!needs_signature(&entry->decision)) {
        return refuse(review, CP_STATUS_INPUT, "signature_not_necessary",
            "A rejection and a reopening have effect without a signature.",
            NULL);
    }
    if (entry->authority.proved) {
        return refuse(review, CP_STATUS_INPUT, "already_signed",
                      "This record has a valid signature.", NULL);
    }
    if (!cp_text_is(entry->decision.manifest, review->manifest)) {
        return refuse(review, CP_STATUS_SCOPE, "stale_manifest",
            "The record is for another manifest. A file changed after it, so its signature would approve nothing.",
            NULL);
    }
    return rules_ok(review, &entry->decision);
}

/* The signature exists from now on. It stays after a failure, and it can have
 * effect later. So the error and the report name the record. */
static bool signed_failure(CpReview *review, CpReviewRecord *record, // NOLINT(bugprone-easily-swappable-parameters)
                           const char *file, const char *recovery)
{
    char text[CP_ERROR_CAP];
    CpText out;
    cp_text_init(&out, text, sizeof text);
    cp_text_add(&out, "Record ");
    cp_text_uint(&out, record->decision.sequence);
    cp_text_add(&out, " has a signature now. ");
    const size_t start = out.len;
    cp_text_add(&out, review->error.message);
    if (out.failed) {
        text[start] = '\0';
    }
    (void)cp_copy(review->error.message, sizeof review->error.message, text);
    (void)cp_copy(review->error.recovery, sizeof review->error.recovery,
                  recovery);
    (void)cp_copy(record->file, sizeof record->file, file);
    record->signature = CP_SIGNATURE_NOT_CHECKED;
    return false;
}

/* The signature must be for the bytes that the person saw. NULL after a
 * success. After a failure, the error is in review and the result says what the
 * person must do. */
static const char *confirm(CpReview *review, const CpAuthoritySource *source,
                           size_t number, const char *hash)
{
    char path[CP_PATH_CAP];
    if (!cp_copy(path, sizeof path, review->file)
        || !read_review(path, source, review)) {
        return "Correct the problem and read the review again. The decision has effect when the files are as they were. If you do not want this, delete the file of the signature (<number>.json.sig).";
    }
    if (number > review->log.count
        || !cp_text_is(review->log.entries[number - 1U].hash, hash)) {
        (void)refuse(review, CP_STATUS_SCOPE, "record_changed",
            "The record changed after it was shown, so the signature is not for the text that you read.",
            NULL);
        return "Delete the file of the signature (<number>.json.sig) now. Find out which program changed the record.";
    }
    const CpAuthority *authority =
        &review->log.entries[number - 1U].authority;
    if (source != NULL && !authority->proved) {
        (void)refuse(review, CP_STATUS_GATE, "signature_refused",
            "It is not a valid proof of this person.", authority->reason);
        return "The decision has no effect now. It can get effect when the list of approvers changes. Check the name in the record and the list, or delete the file of the signature (<number>.json.sig).";
    }
    return NULL;
}

/* Find the record and check it. hash and file get its digest and its path. */
static bool find_record(const CpReviewSigning *signing, // NOLINT(bugprone-easily-swappable-parameters)
                        const CpAuthoritySource *source, CpReview *review,
                        size_t *number, char hash[CP_SHA256_CAP],
                        char file[CP_PATH_CAP])
{
    if (!read_review(signing->input, source, review)) {
        return false;
    }
    if (!read_number(signing->number, number)) {
        *number = 0U;
    }
    if (!signable(review, *number)) {
        return false;
    }
    return (bool)((record_path(review, *number, file)
                   && cp_copy(hash, CP_SHA256_CAP,
                              review->log.entries[*number - 1U].hash))
        || refuse(review, CP_STATUS_INPUT, "limit_exceeded",
                  "The path of the record is too long.", NULL));
}

static bool show_record(CpReview *review, const CpDecisionEntry *entry,
                        const char *file, CpSink *display)
{
    cp_review_show_record(review, entry, file, display);
    if (cp_sink_flush(display) && !cp_sink_overflowed(display)) {
        return true;
    }
    (void)refuse(review, CP_STATUS_ENV, "display_failed",
        "The decision cannot be shown in a terminal, so it is not signed.",
        NULL);
    (void)cp_copy(review->error.recovery, sizeof review->error.recovery,
        "Run this command yourself in a terminal, in its foreground.");
    return false;
}

bool cp_review_sign_record(const CpReviewSigning *signing,
                           const CpAuthoritySource *source,
                           CpReviewSigner signer, CpSink *display,
                           CpReview *review, CpReviewRecord *record)
{
    char hash[CP_SHA256_CAP];
    char file[CP_PATH_CAP];
    size_t number = 0U;
    if (signing == NULL || signer == NULL || display == NULL || review == NULL
        || record == NULL) {
        return false;
    }
    cp_zero_bytes(record, sizeof *record);
    record->signature = CP_SIGNATURE_MISSING;
    if (!find_record(signing, source, review, &number, hash, file)
        || !show_record(review, &review->log.entries[number - 1U], file,
                        display)) {
        return false;
    }
    record->decision = review->log.entries[number - 1U].decision;
    if (!signer(file, signing->key, hash, &review->error)) {
        return (bool)(cp_text_is(review->error.reason, "signature_not_removed")
            && signed_failure(review, record, file,
                "Delete the file of the signature (<number>.json.sig) now. It can have effect later."));
    }
    const char *recovery = confirm(review, source, number, hash);
    if (recovery != NULL) {
        return signed_failure(review, record, file, recovery);
    }
    record->signature = source == NULL ? CP_SIGNATURE_NOT_CHECKED
                                       : CP_SIGNATURE_VALID;
    return cp_copy(record->file, sizeof record->file, file);
}
