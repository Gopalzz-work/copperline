#include "review_internal.h"
#include "text.h"

/* The digests of the items and of the manifest, and the effect of the history. */

size_t cp_review_find_item(const CpReview *review, const char *id)
{
    size_t i = 0U;
    while (i < review->item_count && !cp_text_is(review->items[i].id, id)) {
        i++;
    }
    return i;
}

bool cp_review_row_blocks(const CpReviewRow *row)
{
    return (bool)(row != NULL && row->mandatory && row->due
                  && row->state != CP_EVIDENCE_PASS
                  && row->state != CP_EVIDENCE_NOT_APPLICABLE
                  && row->state != CP_EVIDENCE_WAIVED);
}

const char *cp_review_input_problem(const CpReview *review, size_t input)
{
    if (review == NULL || input >= review->input_count) {
        return NULL;
    }
    const CpReviewInput *from = &review->inputs[input];
    if (from->failed) {
        return "check_not_passed";
    }
    size_t i = 0U;
    while (i < from->use_count
           && !cp_review_use_is_stale(review, &from->uses[i])) {
        i++;
    }
    return i < from->use_count ? "made_from_changed" : NULL;
}

bool cp_review_input_blocks(const CpReview *review, size_t input)
{
    return (bool)(cp_review_input_problem(review, input) != NULL);
}

bool cp_review_has_gate(const CpReview *review)
{
    size_t i = 0U;
    while (i < review->row_count
           && !(review->rows[i].mandatory && review->rows[i].due)) {
        i++;
    }
    return (bool)(i < review->row_count);
}

/* Digests */

static bool depends(const CpReviewRow *row, const CpReviewItem *item)
{
    size_t i = 0U;
    while (i < item->input_count && !cp_review_row_uses(row, item->inputs[i])) {
        i++;
    }
    return (bool)(i < item->input_count);
}

bool cp_review_item_has_row(const CpReview *review, size_t item, size_t row) // NOLINT(bugprone-easily-swappable-parameters)
{
    return (bool)(item < review->item_count && row < review->row_count
                  && (cp_text_is(review->items[item].id, CP_REVIEW_FINAL)
                      || depends(&review->rows[row], &review->items[item])));
}

static void item_digest(const CpReview *review, CpReviewItem *item)
{
    CpSha256 hash;
    cp_sha256_init(&hash);
    cp_sha256_line(&hash, "item");
    cp_sha256_line(&hash, item->id);
    cp_sha256_line(&hash, item->title);
    cp_sha256_line(&hash, item->risk);
    cp_sha256_line(&hash, "inputs");
    for (size_t i = 0U; i < item->input_count; ++i) {
        const CpReviewInput *input = &review->inputs[item->inputs[i]];
        cp_sha256_line(&hash, input->id);
        cp_sha256_line(&hash, input->hash);
    }
    cp_sha256_line(&hash, "rows");
    for (size_t i = 0U; i < review->row_count; ++i) {
        if (depends(&review->rows[i], item)) {
            cp_sha256_line(&hash, review->rows[i].digest);
        }
    }
    cp_sha256_line(&hash, "after");
    for (size_t i = 0U; i < item->after_count; ++i) {
        cp_sha256_line(&hash, review->items[item->after[i]].digest);
    }
    cp_sha256_final(&hash, item->digest);
}

static void manifest_digest(CpReview *review)
{
    CpSha256 hash;
    cp_sha256_init(&hash);
    cp_sha256_line(&hash, CP_REVIEW_SCHEMA);
    cp_sha256_line(&hash, review->file_hash);
    cp_sha256_line(&hash, "inputs");
    for (size_t i = 0U; i < review->input_count; ++i) {
        cp_sha256_line(&hash, review->inputs[i].id);
        cp_sha256_line(&hash, review->inputs[i].hash);
    }
    cp_sha256_line(&hash, "evidence");
    for (size_t i = 0U; i < review->row_count; ++i) {
        if (review->rows[i].evidence[0] != '\0') {
            cp_sha256_line(&hash, review->rows[i].evidence);
            cp_sha256_line(&hash, review->rows[i].evidence_current);
        }
    }
    cp_sha256_line(&hash, "rows");
    for (size_t i = 0U; i < review->row_count; ++i) {
        cp_sha256_line(&hash, review->rows[i].digest);
    }
    cp_sha256_final(&hash, review->manifest);
}

void cp_review_make_digests(CpReview *review)
{
    for (size_t i = 0U; i < review->item_count; ++i) {
        item_digest(review, &review->items[i]);
    }
    manifest_digest(review);
    /* The reader of the file keeps one place for this item. */
    if (review->item_count < (size_t)CP_REVIEW_MAX_ITEMS) {
        CpReviewItem *last = &review->items[review->item_count];
        (void)cp_copy(last->id, sizeof last->id, CP_REVIEW_FINAL);
        (void)cp_copy(last->title, sizeof last->title,
                      "Approve the schematic of this exact revision");
        (void)cp_copy(last->risk, sizeof last->risk,
                      "Each waiver, claim and later check in this report stays open");
        (void)cp_copy(last->digest, sizeof last->digest, review->manifest);
        review->item_count++;
    }
}

/* History */

/* The digest that the entry has for this item or row, or an empty text. */
static const char *digest_in(const CpDecisionEntry *entry, const char *id)
{
    for (size_t i = 0U; i < entry->decision.target_count
         && i < (size_t)CP_DECISION_TARGETS; ++i) {
        if (cp_text_is(entry->decision.targets[i].id, id)) {
            return entry->decision.targets[i].digest;
        }
    }
    return "";
}

bool cp_review_waiver_date_ok(const CpReviewRow *row, const char *expires)
{
    return (bool)(cp_text_is(expires, "revision")
                  || (row->use_count > 0U && !row->duplicate
                      && !cp_review_requirement_is_stale(row)));
}

const char *cp_review_waiver_problem(const CpReview *review,
                                     const CpReviewRow *row,
                                     const CpDecisionEntry *entry)
{
    if (review->log.damaged) {
        return "history_damaged";
    }
    if (!entry->authority.proved) {
        return "no_proof";
    }
    if (!cp_text_is(digest_in(entry, row->key), row->digest)) {
        return "result_changed";
    }
    if (!cp_review_waiver_date_ok(row, entry->decision.expires)) {
        return "date_not_permitted";
    }
    if (cp_decision_expired(&entry->decision, review->manifest,
                            review->today)) {
        return "waiver_expired";
    }
    return row->original == CP_EVIDENCE_FAIL
        || row->original == CP_EVIDENCE_NOT_CHECKED ? NULL : "not_necessary";
}

static void apply_waiver(const CpReview *review, CpReviewRow *row)
{
    const CpDecisionEntry *entry = cp_decision_last(&review->log, row->key);
    row->state = row->original;
    row->waiver = NULL;
    if (entry != NULL && entry->decision.action == CP_DECISION_WAIVE
        && cp_review_waiver_problem(review, row, entry) == NULL) {
        row->state = CP_EVIDENCE_WAIVED;
        row->waiver = entry;
    }
}

/* The last item is after each other item. */
static bool earlier_approved(const CpReview *review, size_t index)
{
    const CpReviewItem *item = &review->items[index];
    const bool last = (bool)(index + 1U == review->item_count);
    const size_t count = last ? index : item->after_count;
    for (size_t i = 0U; i < count; ++i) {
        if (review->items[last ? i : item->after[i]].state
            != CP_ITEM_APPROVED) {
            return false;
        }
    }
    return true;
}

static CpReviewItemState item_state(const CpReview *review, size_t index)
{
    const CpReviewItem *item = &review->items[index];
    const CpDecisionEntry *last = item->last;
    if (review->log.damaged || last == NULL
        || (last->decision.action != CP_DECISION_APPROVE
            && last->decision.action != CP_DECISION_REJECT)) {
        return CP_ITEM_PENDING;
    }
    if (!cp_text_is(digest_in(last, item->id), item->digest)) {
        return CP_ITEM_SUPERSEDED;
    }
    if (last->decision.action == CP_DECISION_REJECT) {
        return CP_ITEM_REJECTED;
    }
    return last->authority.proved && earlier_approved(review, index)
        ? CP_ITEM_APPROVED : CP_ITEM_PENDING;
}

void cp_review_apply(CpReview *review)
{
    bool all = (bool)(review->item_count > 0U);
    review->blocking = 0U;
    review->blocking_inputs = 0U;
    for (size_t i = 0U; i < review->input_count; ++i) {
        review->blocking_inputs += cp_review_input_blocks(review, i) ? 1U : 0U;
    }
    for (size_t i = 0U; i < review->row_count; ++i) {
        apply_waiver(review, &review->rows[i]);
        review->blocking += cp_review_row_blocks(&review->rows[i]) ? 1U : 0U;
    }
    for (size_t i = 0U; i < review->item_count; ++i) {
        CpReviewItem *item = &review->items[i];
        item->last = cp_decision_last(&review->log, item->id);
        item->state = item_state(review, i);
        all = (bool)(all && item->state == CP_ITEM_APPROVED);
    }
    /* A check with nothing to check does not pass. */
    review->approved = (bool)(all && review->blocking == 0U
                              && review->blocking_inputs == 0U
                              && !review->log.damaged
                              && cp_review_has_gate(review));
}
