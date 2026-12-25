#include "review_internal.h"
#include "project_files.h"
#include "text.h"

/* The rows of the matrix: the state from the evidence, and the digest that a
 * waiver is for. A waiver has no effect here. */

size_t cp_review_find_row(const CpReview *review, const char *key)
{
    size_t i = 0U;
    while (i < review->row_count && !cp_text_is(review->rows[i].key, key)) {
        i++;
    }
    return i;
}

bool cp_review_row_uses(const CpReviewRow *row, size_t input)
{
    size_t i = 0U;
    while (i < row->use_count && row->uses[i].input != input) {
        i++;
    }
    return (bool)(i < row->use_count);
}

bool cp_review_use_is_stale(const CpReview *review, const CpReviewUse *use)
{
    return (bool)!cp_text_is(use->hash, review->inputs[use->input].hash);
}

/* Limits */

static void add_number(CpText *text, const CpQuantity *quantity, bool unit)
{
    char value[48];
    if (!cp_quantity_format(quantity, value, sizeof value)) {
        text->failed = true;
        return;
    }
    for (size_t i = 0U; value[i] != '\0' && (unit || value[i] != ' '); ++i) {
        cp_text_char(text, value[i]);
    }
}

bool cp_review_limits_text(const CpRequirement *requirement,
                           char out[CP_REVIEW_LIMITS_CAP])
{
    const CpLimit *limits = &requirement->limits;
    CpText text;
    cp_text_init(&text, out, CP_REVIEW_LIMITS_CAP);
    if (limits->has_min && limits->has_max) {
        add_number(&text, &limits->min,
                   (bool)(limits->min.unit != limits->max.unit));
        cp_text_add(&text, "..");
        add_number(&text, &limits->max, true);
    } else if (limits->has_min) {
        cp_text_add(&text, ">= ");
        add_number(&text, &limits->min, true);
    } else if (limits->has_max) {
        cp_text_add(&text, "<= ");
        add_number(&text, &limits->max, true);
    }
    return (bool)!text.failed;
}

/* Rows */

static bool add_row(CpReview *review, size_t requirement, size_t point, // NOLINT(bugprone-easily-swappable-parameters)
                    size_t method)
{
    const CpRequirement *source =
        &review->requirements.requirements.requirements[requirement];
    const CpVerificationMethod *verification = &source->verifications[method];
    CpText text;
    if (review->row_count >= (size_t)CP_REVIEW_MAX_ROWS) {
        return false;
    }
    CpReviewRow *row = &review->rows[review->row_count];
    cp_zero_bytes(row, sizeof *row);
    row->requirement = requirement;
    row->point = source->cases[point].point;
    row->method = method;
    row->mandatory = (bool)(!source->has_mandatory || source->mandatory);
    row->due = (bool)((verification->stages & (unsigned)CP_STAGE_SCHEMATIC)
                      != 0U);
    cp_text_init(&text, row->key, sizeof row->key);
    cp_text_add(&text, source->id);
    cp_text_char(&text, '/');
    cp_text_add(&text, cp_operating_point_name(row->point));
    cp_text_char(&text, '/');
    cp_text_add(&text, verification->name);
    review->row_count++;
    return (bool)(!text.failed && cp_copy(row->reason, sizeof row->reason,
                                          "missing_result"));
}

static bool list_rows(CpReview *review)
{
    const CpRequirementSet *set = &review->requirements.requirements;
    bool good = true;
    for (size_t r = 0U; good && r < set->requirement_count; ++r) {
        const CpRequirement *source = &set->requirements[r];
        const size_t methods = source->verification_count;
        for (size_t i = 0U; good && i < source->case_count * methods; ++i) {
            good = add_row(review, r, i / methods, i % methods);
        }
    }
    return good;
}

/* Two results for one row prove nothing, also when they are equal. */
static bool place_result(CpReview *review, const CpReviewRow *result)
{
    const size_t at = cp_review_find_row(review, result->key);
    if (at >= review->row_count) {
        return cp_review_refuse(&review->error, "unknown_result",
            "The requirements have no such requirement, case or method for a result.",
            result->key);
    }
    CpReviewRow *row = &review->rows[at];
    if (!cp_text_is(row->reason, "missing_result")) {
        row->duplicate = true;
        return cp_copy(row->reason, sizeof row->reason, "duplicate_result");
    }
    const CpReviewRow place = *row;
    *row = *result;
    row->requirement = place.requirement;
    row->point = place.point;
    row->method = place.method;
    row->mandatory = place.mandatory;
    row->due = place.due;
    row->reason[0] = '\0';
    return true;
}

/* The hash of the evidence file now. Rows can have one file together. */
static bool hash_evidence(CpReview *review, size_t index)
{
    char path[CP_PATH_CAP];
    bool missing = false;
    CpReviewRow *row = &review->rows[index];
    if (row->evidence[0] == '\0') {
        return true;
    }
    for (size_t i = 0U; i < index; ++i) {
        if (cp_text_is(review->rows[i].evidence, row->evidence)) {
            return cp_copy(row->evidence_current, sizeof row->evidence_current,
                           review->rows[i].evidence_current);
        }
    }
    if (!cp_review_resolve(review, row->evidence, path, &missing,
                           &review->error)) {
        return false;
    }
    if (missing || cp_project_file_hash(review->root, path,
                                        row->evidence_current)) {
        return true;
    }
    return cp_review_refuse(&review->error, "unreadable_evidence",
        "The evidence is not a file that can be read, or it is larger than 16 MiB (128 MiB for a board).",
        row->evidence);
}

/* Requirement */

static void quantity_line(CpSha256 *hash, bool present,
                          const CpQuantity *quantity)
{
    char text[48];
    if (!present || !cp_quantity_format(quantity, text, sizeof text)) {
        text[0] = '\0';
    }
    cp_sha256_line(hash, text);
}

/* What the requirement asks for in the case of the row. A result is for one
 * subject, measurement and set of conditions, and new limits do not change it.
 * A waiver is also for the limits: it must not accept the result of new ones. */
static void requirement_digest(const CpReview *review, const CpReviewRow *row,
                               bool limits, char out[CP_SHA256_CAP])
{
    const CpRequirement *source =
        &review->requirements.requirements.requirements[row->requirement];
    CpSha256 hash;
    cp_sha256_init(&hash);
    cp_sha256_line(&hash, source->subject);
    cp_sha256_line(&hash, cp_measurement_name(source->measurement));
    if (limits) {
        quantity_line(&hash, source->limits.has_min, &source->limits.min);
        quantity_line(&hash, source->limits.has_max, &source->limits.max);
    }
    for (size_t i = 0U; i < source->case_count; ++i) {
        const CpOperatingCase *operating = &source->cases[i];
        for (size_t k = 0U; operating->point == row->point
             && k < operating->condition_count; ++k) {
            const CpCondition *condition = &operating->conditions[k];
            const bool number =
                (bool)(condition->kind == CP_CONDITION_QUANTITY);
            cp_sha256_line(&hash, condition->name);
            quantity_line(&hash, number, &condition->min);
            quantity_line(&hash, number, &condition->max);
            cp_sha256_line(&hash, number
                ? "" : cp_load_mode_name(condition->load_mode));
        }
    }
    cp_sha256_final(&hash, out);
}

/* State */

static void set_state(CpReviewRow *row, CpEvidenceState state,
                      const char *reason)
{
    row->original = state;
    row->state = state;
    (void)cp_copy(row->reason, sizeof row->reason, reason);
}

/* The check of the requirements compares the value. This gives its result for
 * the case of the row. */
static CpCaseResult evaluate(const CpReview *review, const CpReviewRow *row)
{
    const CpMeasuredPoint point = {row->point, row->measured};
    CpRequirementResult result;
    CpCaseResult found = {row->point, CP_EVIDENCE_NOT_CHECKED,
        CP_EVIDENCE_REASON_INVALID_REQUIREMENT, false, {0, CP_UNIT_NONE}};
    if (!cp_requirement_evaluate(
            &review->requirements.requirements.requirements[row->requirement],
            &point, row->has_measured ? 1U : 0U, &result)) {
        return found;
    }
    found.reason = result.reason;
    for (size_t i = 0U; i < result.case_count; ++i) {
        if (result.cases[i].point == row->point) {
            found = result.cases[i];
        }
    }
    return found;
}

bool cp_review_requirement_is_stale(const CpReviewRow *row)
{
    return (bool)!cp_text_is(row->requirement_hash, row->claimed
        ? row->requirement_claim : row->requirement_current);
}

/* Why the result of the row is not current evidence, or NULL. */
static const char *evidence_problem(const CpReview *review,
                                    const CpReviewRow *row)
{
    if (row->reason[0] != '\0') {
        return row->reason;
    }
    const bool needed =
        (bool)(!row->claimed || row->original != CP_EVIDENCE_NOT_APPLICABLE);
    if ((needed || row->evidence[0] != '\0')
        && row->evidence_current[0] == '\0') {
        return "evidence_missing";
    }
    if (!cp_text_is(row->evidence_current, row->evidence_hash)) {
        return "evidence_changed";
    }
    if (review->inputs[CP_REVIEW_IN_TOOLCHAIN].path[0] == '\0'
        && cp_review_row_uses(row, (size_t)CP_REVIEW_IN_TOOLCHAIN)) {
        return "toolchain_not_recorded";
    }
    if (cp_review_requirement_is_stale(row)) {
        return "stale_requirement";
    }
    for (size_t i = 0U; i < row->use_count; ++i) {
        if (cp_review_use_is_stale(review, &row->uses[i])) {
            return "stale_input";
        }
    }
    return NULL;
}

static void decide(const CpReview *review, CpReviewRow *row)
{
    char reason[sizeof row->reason];
    const CpCaseResult result = evaluate(review, row);
    const char *problem = evidence_problem(review, row);
    /* An open question of the requirement is before each result. */
    if (result.state == CP_EVIDENCE_NOT_CHECKED
        && (row->has_measured
            || result.reason != CP_EVIDENCE_REASON_MISSING_MEASUREMENT)) {
        problem = cp_evidence_reason_name(result.reason);
    }
    if (problem != NULL) {
        (void)cp_copy(reason, sizeof reason, problem);
        set_state(row, CP_EVIDENCE_NOT_CHECKED, reason);
    } else if (row->claimed) {
        set_state(row, row->original, "claimed");
    } else {
        set_state(row, result.state,
            result.reason == CP_EVIDENCE_REASON_NONE
                ? "" : cp_evidence_reason_name(result.reason));
    }
}

/* Digest of a row */

/* It has each value of the result: the ones that the file states, and the
 * current ones. Thus no change of the result keeps a decision about it. */
static void row_digest(const CpReview *review, CpReviewRow *row)
{
    CpSha256 hash;
    cp_sha256_init(&hash);
    cp_sha256_line(&hash, "row");
    cp_sha256_line(&hash, row->key);
    cp_sha256_line(&hash, row->requirement_claim);
    cp_sha256_line(&hash, cp_evidence_state_name(row->original));
    cp_sha256_line(&hash, row->reason);
    cp_sha256_line(&hash, row->note);
    quantity_line(&hash, row->has_measured, &row->measured);
    cp_sha256_line(&hash, row->tool);
    cp_sha256_line(&hash, row->requirement_hash);
    cp_sha256_line(&hash, row->evidence);
    cp_sha256_line(&hash, row->evidence_hash);
    cp_sha256_line(&hash, row->evidence_current);
    for (size_t i = 0U; i < row->use_count; ++i) {
        const CpReviewInput *input = &review->inputs[row->uses[i].input];
        cp_sha256_line(&hash, input->id);
        cp_sha256_line(&hash, row->uses[i].hash);
        cp_sha256_line(&hash, input->hash);
    }
    cp_sha256_final(&hash, row->digest);
}

bool cp_review_make_rows(CpReview *review, const CpReviewFile *file)
{
    if (!list_rows(review)) {
        return cp_review_refuse(&review->error, "limit_exceeded",
            "The requirements have too many cases and methods.", NULL);
    }
    for (size_t i = 0U; i < file->result_count; ++i) {
        if (!place_result(review, &file->results[i])) {
            return false;
        }
    }
    for (size_t i = 0U; i < review->row_count; ++i) {
        if (!hash_evidence(review, i)) {
            return false;
        }
        requirement_digest(review, &review->rows[i], false,
                           review->rows[i].requirement_current);
        requirement_digest(review, &review->rows[i], true,
                           review->rows[i].requirement_claim);
        decide(review, &review->rows[i]);
        row_digest(review, &review->rows[i]);
    }
    return true;
}
