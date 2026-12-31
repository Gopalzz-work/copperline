#include "requirements_operation.h"

static void op_zero(void *object, size_t size)
{
    if (object == NULL) {
        return;
    }
    unsigned char *bytes = (unsigned char *)object;
    for (size_t i = 0U; i < size; ++i) {
        bytes[i] = 0U;
    }
}

static void op_copy_text(char *dst, size_t cap, const char *src)
{
    if (dst == NULL || cap == 0U) {
        return;
    }
    size_t i = 0U;
    while (i + 1U < cap && src != NULL && src[i] != '\0') {
        dst[i] = src[i];
        i++;
    }
    dst[i] = '\0';
}

static bool op_text_equal(const char *left, const char *right, size_t cap)
{
    if (left == NULL || right == NULL) {
        return false;
    }
    for (size_t i = 0U; i < cap; ++i) {
        if (left[i] != right[i]) {
            return false;
        }
        if (left[i] == '\0') {
            return true;
        }
    }
    return false;
}

static void op_text_char(char *out, size_t cap, size_t *used, char value)
{
    if (out == NULL || used == NULL || cap == 0U || *used + 1U >= cap) {
        return;
    }
    out[*used] = value;
    *used = *used + 1U;
    out[*used] = '\0';
}

static void op_text_add(char *out, size_t cap, size_t *used, const char *text)
{
    if (out == NULL || used == NULL || cap == 0U) {
        return;
    }
    for (size_t i = 0U; text != NULL && text[i] != '\0'; ++i) {
        op_text_char(out, cap, used, text[i]);
    }
}

static void op_text_uint(char *out, size_t cap, size_t *used, size_t value)
{
    char digits[24] = {0};
    size_t count = 0U;
    if (value == 0U) {
        op_text_char(out, cap, used, '0');
        return;
    }
    while (value > 0U && count < sizeof digits) {
        digits[count] = (char)('0' + (int)(value % 10U));
        value /= 10U;
        count++;
    }
    while (count > 0U) {
        count--;
        op_text_char(out, cap, used, digits[count]);
    }
}

static void op_text_count(char *out, size_t cap, size_t *used, size_t count,
                          const char *singular, const char *plural)
{
    op_text_uint(out, cap, used, count);
    op_text_char(out, cap, used, ' ');
    op_text_add(out, cap, used, count == 1U ? singular : plural);
}

static void op_build_text(char *out, size_t cap, const char *prefix,
                          const char *middle, const char *suffix)
{
    if (out == NULL || cap == 0U) {
        return;
    }
    size_t used = 0U;
    out[0] = '\0';
    op_text_add(out, cap, &used, prefix);
    op_text_add(out, cap, &used, middle);
    op_text_add(out, cap, &used, suffix);
}

void cp_requirements_check_init(CpRequirementsCheckResult *result)
{
    if (result == NULL) {
        return;
    }
    op_zero(result, sizeof *result);
    result->status = CP_REQ_OP_NONE;
}

/* Describe an error. The caller clears each part of the result that is not
 * evidence for this error. */
static void op_fill_error(CpRequirementsCheckResult *result,
                          const char *category, const char *reason, // NOLINT(bugprone-easily-swappable-parameters)
                          const char *message)
{
    op_copy_text(result->error.category, sizeof result->error.category,
                 category);
    op_copy_text(result->error.reason, sizeof result->error.reason, reason);
    op_copy_text(result->error.message, sizeof result->error.message,
                 message);
    op_build_text(result->summary, sizeof result->summary,
                  "Requirements check failed: ",
                  reason == NULL || reason[0] == '\0' ? "error" : reason,
                  ".");
}

static void op_set_error(CpRequirementsCheckResult *result,
                         CpRequirementsOperationStatus status,
                         CpRequirementsLoadStatus load_status,
                         CpRequirementIssue issue, const char *reason,
                         const char *message)
{
    cp_requirements_check_init(result);
    result->status = status;
    result->load_status = load_status;
    result->resolution_issue = issue;
    op_fill_error(result, "invalid_input", reason, message);
}

_Static_assert(CP_REQ_MAX_DIAGNOSTICS == 32,
               "The limit message states the diagnostic capacity.");

/* The loader has already cleared the document. Keep its bounded diagnostics,
 * so the report names each rejected requirement. */
static void op_set_load_error(CpRequirementsCheckResult *result,
                              CpRequirementsLoadStatus load_status)
{
    const char *reason = cp_requirements_load_status_name(load_status);
    result->status = CP_REQ_OP_LOAD_FAILED;
    result->load_status = load_status;
    result->counts.validation_issues = result->validation.count;
    if (load_status == CP_REQ_LOAD_MISSING_INFORMATION) {
        op_fill_error(result, reason, reason,
                      "The document lacks required information. See the "
                      "validation list for each requirement.");
        return;
    }
    if (load_status == CP_REQ_LOAD_LIMIT_EXCEEDED
        && result->validation.truncated) {
        op_fill_error(result, reason, reason,
                      "The document has more than 32 open diagnostics. Set "
                      "the listed load modes in the document or split it.");
        return;
    }
    char message[CP_REQ_OP_MESSAGE_CAP];
    op_build_text(message, sizeof message,
                  "Requirements input rejected: ", reason, ".");
    op_fill_error(result, "invalid_input", reason, message);
}

static void op_set_resolution_error(CpRequirementsCheckResult *result,
                                    CpRequirementIssue issue)
{
    const char *reason = cp_requirement_issue_name(issue);
    char message[CP_REQ_OP_MESSAGE_CAP];
    op_build_text(message, sizeof message,
                  "The load-mode resolution was rejected: ", reason, ".");
    op_set_error(result, CP_REQ_OP_RESOLUTION_FAILED, CP_REQ_LOAD_OK, issue,
                 reason, message);
}

static size_t op_find_requirement_index(const CpRequirementSet *set,
                                        const char *id)
{
    if (set == NULL || id == NULL) {
        return CP_REQ_MAX_REQUIREMENTS;
    }
    size_t limit = set->requirement_count < CP_REQ_MAX_REQUIREMENTS
        ? set->requirement_count : CP_REQ_MAX_REQUIREMENTS;
    for (size_t i = 0U; i < limit; ++i) {
        if (op_text_equal(set->requirements[i].id, id, CP_REQ_ID_CAP)) {
            return i;
        }
    }
    return CP_REQ_MAX_REQUIREMENTS;
}

static CpRequirement *op_find_requirement(CpRequirementSet *set,
                                          const char *id)
{
    size_t index = op_find_requirement_index(set, id);
    if (index >= CP_REQ_MAX_REQUIREMENTS) {
        return NULL;
    }
    return &set->requirements[index];
}

static bool op_validation_acceptable(const CpRequirementReport *report,
                                     bool report_ok)
{
    if (report_ok) {
        return true;
    }
    if (report->truncated || report->count == 0U
        || report->count > CP_REQ_MAX_DIAGNOSTICS) {
        return false;
    }
    for (size_t i = 0U; i < report->count; ++i) {
        if (report->items[i].issue != CP_REQ_ISSUE_AMBIGUOUS_LOAD_MODE) {
            return false;
        }
    }
    return true;
}

static CpRequirementIssue op_first_other_issue(
    const CpRequirementReport *report)
{
    if (report == NULL || report->truncated
        || report->count > CP_REQ_MAX_DIAGNOSTICS) {
        return CP_REQ_ISSUE_NONE;
    }
    for (size_t i = 0U; i < report->count; ++i) {
        if (report->items[i].issue != CP_REQ_ISSUE_AMBIGUOUS_LOAD_MODE) {
            return report->items[i].issue;
        }
    }
    return CP_REQ_ISSUE_NONE;
}

static CpRequirementIssue op_validation_rejection(
    const CpRequirementReport *report)
{
    if (report == NULL) {
        return CP_REQ_ISSUE_INVALID_ARGUMENT;
    }
    CpRequirementIssue issue = op_first_other_issue(report);
    if (issue != CP_REQ_ISSUE_NONE) {
        return issue;
    }
    if (report->truncated || report->count > CP_REQ_MAX_DIAGNOSTICS) {
        return CP_REQ_ISSUE_LIMIT_EXCEEDED;
    }
    return CP_REQ_ISSUE_INVALID_ARGUMENT;
}

/* Find the stored trace of the case that a new trace describes. The loader has
 * rejected each document with an omission, so each point here is stated. */
static const CpResolutionTrace *op_find_trace(
    const CpRequirementsDocument *document, const CpResolutionTrace *trace)
{
    for (size_t i = 0U; i < document->resolution_count
                        && i < CP_REQ_MAX_RESOLUTIONS; ++i) {
        const CpResolutionTrace *stored = &document->resolutions[i];
        if (stored->point == trace->point
            && op_text_equal(stored->requirement_id, trace->requirement_id,
                             CP_REQ_ID_CAP)) {
            return stored;
        }
    }
    return NULL;
}

/* Keep one trace for each case. The loader has already compared the other
 * fields of a stored trace with the requirement. */
static CpRequirementIssue op_record_trace(CpRequirementsDocument *document,
                                          const CpResolutionTrace *trace)
{
    const CpResolutionTrace *stored = op_find_trace(document, trace);
    if (stored != NULL) {
        bool same = (bool)(stored->resolved_mode == trace->resolved_mode
            && op_text_equal(stored->resolution_source,
                             trace->resolution_source, CP_REQ_SOURCE_CAP));
        return same ? CP_REQ_ISSUE_NONE
                    : CP_REQ_ISSUE_CONFLICTING_RESOLUTION;
    }
    if (document->resolution_count >= CP_REQ_MAX_RESOLUTIONS) {
        return CP_REQ_ISSUE_LIMIT_EXCEEDED;
    }
    document->resolutions[document->resolution_count] = *trace;
    document->resolution_count++;
    return CP_REQ_ISSUE_NONE;
}

static CpRequirementIssue op_apply_resolution(
    CpRequirementsCheckResult *result,
    const CpRequirementsCheckRequest *request)
{
    CpRequirement *target = op_find_requirement(&result->document.requirements,
                                                request->requirement_id);
    if (target == NULL) {
        return CP_REQ_ISSUE_UNKNOWN_REQUIREMENT;
    }
    CpRequirement working = *target;
    CpRequirementReport report;
    CpResolutionTrace trace;
    if (!cp_requirement_resolve_load_mode(&working, request->point,
                                          request->mode,
                                          request->resolution_source,
                                          &report, &trace)) {
        return report.count > 0U ? report.items[0].issue
                                 : CP_REQ_ISSUE_INVALID_ARGUMENT;
    }
    if (!cp_requirement_validate_one(&working, &report)) {
        if (!op_validation_acceptable(&report, false)) {
            return op_validation_rejection(&report);
        }
    }
    CpRequirementIssue issue = op_record_trace(&result->document, &trace);
    if (issue != CP_REQ_ISSUE_NONE) {
        return issue;
    }
    *target = working;
    result->resolution_trace = trace;
    result->resolution_applied = true;
    return CP_REQ_ISSUE_NONE;
}

static bool op_validate_document(CpRequirementsCheckResult *result)
{
    CpRequirementReport *report = &result->validation;
    bool report_ok = cp_requirement_set_validate(
        &result->document.requirements, report);
    return op_validation_acceptable(report, report_ok);
}

static void op_merge_questions(CpQuestionList *dst, const CpQuestionList *src)
{
    if (src->truncated) {
        dst->truncated = true;
    }
    for (size_t i = 0U; i < src->count && i < CP_REQ_MAX_QUESTIONS; ++i) {
        if (dst->count >= CP_REQ_MAX_QUESTIONS) {
            dst->truncated = true;
            return;
        }
        dst->items[dst->count] = src->items[i];
        dst->count++;
    }
}

static bool op_collect_questions(CpRequirementsCheckResult *result)
{
    size_t limit = result->document.requirements.requirement_count
            < CP_REQ_MAX_REQUIREMENTS
        ? result->document.requirements.requirement_count
        : CP_REQ_MAX_REQUIREMENTS;
    for (size_t i = 0U; i < limit; ++i) {
        CpQuestionList local;
        if (!cp_requirement_questions(
                &result->document.requirements.requirements[i], &local)) {
            cp_question_list_init(&result->questions);
            return false;
        }
        op_merge_questions(&result->questions, &local);
    }
    return true;
}

/* The document has passed validation, so no case omits its point. */
static bool op_case_declared(const CpRequirement *requirement,
                             CpOperatingPoint point)
{
    for (size_t i = 0U; i < requirement->case_count
                        && i < CP_REQ_MAX_CASES; ++i) {
        if (requirement->cases[i].point == point) {
            return true;
        }
    }
    return false;
}

static CpRequirementIssue op_validate_evidence(
    const CpRequirementsCheckResult *result,
    const CpRequirementsCheckRequest *request)
{
    size_t counts[CP_REQ_MAX_REQUIREMENTS] = {0};
    for (size_t i = 0U;
         i < request->evidence_count && i < CP_REQ_OP_MAX_EVIDENCE; ++i) {
        size_t index = op_find_requirement_index(
            &result->document.requirements,
            request->evidence[i].requirement_id);
        if (index >= CP_REQ_MAX_REQUIREMENTS) {
            return CP_REQ_ISSUE_UNKNOWN_REQUIREMENT;
        }
        if (!op_case_declared(
                &result->document.requirements.requirements[index],
                request->evidence[i].point)) {
            return CP_REQ_ISSUE_UNKNOWN_CASE;
        }
        if (counts[index] >= CP_REQ_MAX_EVIDENCE) {
            return CP_REQ_ISSUE_LIMIT_EXCEEDED;
        }
        counts[index]++;
    }
    return CP_REQ_ISSUE_NONE;
}

static bool op_requirement_points(
    const CpRequirement *requirement,
    const CpRequirementsCheckRequest *request,
    CpMeasuredPoint points[CP_REQ_MAX_EVIDENCE], size_t *count_out)
{
    size_t count = 0U;
    for (size_t k = 0U; k < request->evidence_count; ++k) {
        if (!op_text_equal(request->evidence[k].requirement_id,
                           requirement->id, CP_REQ_ID_CAP)) {
            continue;
        }
        if (count >= CP_REQ_MAX_EVIDENCE) {
            return false;
        }
        points[count].point = request->evidence[k].point;
        points[count].measured = request->evidence[k].measured;
        count++;
    }
    *count_out = count;
    return true;
}

static bool op_evaluate_all(CpRequirementsCheckResult *result,
                            const CpRequirementsCheckRequest *request)
{
    size_t limit = result->document.requirements.requirement_count
            < CP_REQ_MAX_REQUIREMENTS
        ? result->document.requirements.requirement_count
        : CP_REQ_MAX_REQUIREMENTS;
    for (size_t i = 0U; i < limit; ++i) {
        const CpRequirement *requirement =
            &result->document.requirements.requirements[i];
        CpMeasuredPoint points[CP_REQ_MAX_EVIDENCE];
        size_t count = 0U;
        if (!op_requirement_points(requirement, request, points, &count)
            || !cp_requirement_evaluate(
                requirement, count > 0U ? points : NULL, count,
                &result->evaluations[i])) {
            return false;
        }
    }
    result->evaluation_count = limit;
    return true;
}

static void op_count_cases(CpRequirementsCheckCounts *counts,
                           const CpRequirementResult *eval)
{
    for (size_t i = 0U; i < eval->case_count && i < CP_REQ_MAX_CASES; ++i) {
        CpEvidenceState state = eval->cases[i].state;
        if (state == CP_EVIDENCE_PASS) {
            counts->cases_pass++;
        } else if (state == CP_EVIDENCE_FAIL) {
            counts->cases_fail++;
        } else if (state == CP_EVIDENCE_NOT_CHECKED) {
            counts->cases_not_checked++;
        }
    }
}

static void op_compute_counts(CpRequirementsCheckResult *result)
{
    op_zero(&result->counts, sizeof result->counts);
    result->counts.requirements = result->evaluation_count;
    result->counts.questions = result->questions.count;
    result->counts.resolutions = result->document.resolution_count;
    result->counts.validation_issues = result->validation.count;
    for (size_t i = 0U;
         i < result->evaluation_count && i < CP_REQ_MAX_REQUIREMENTS; ++i) {
        const CpRequirementResult *eval = &result->evaluations[i];
        if (eval->state == CP_EVIDENCE_PASS) {
            result->counts.pass++;
        } else if (eval->state == CP_EVIDENCE_FAIL) {
            result->counts.fail++;
        } else if (eval->state == CP_EVIDENCE_NOT_CHECKED) {
            result->counts.not_checked++;
        }
        op_count_cases(&result->counts, eval);
    }
}

static void op_build_summary(CpRequirementsCheckResult *result)
{
    char *out = result->summary;
    size_t cap = sizeof result->summary;
    size_t used = 0U;
    out[0] = '\0';
    op_text_add(out, cap, &used, "Requirements check: ");
    op_text_count(out, cap, &used, result->counts.requirements,
                  "requirement", "requirements");
    op_text_add(out, cap, &used, ", ");
    op_text_uint(out, cap, &used, result->counts.pass);
    op_text_add(out, cap, &used, " pass, ");
    op_text_uint(out, cap, &used, result->counts.fail);
    op_text_add(out, cap, &used, " fail, ");
    op_text_uint(out, cap, &used, result->counts.not_checked);
    op_text_add(out, cap, &used, " not checked, ");
    op_text_count(out, cap, &used, result->counts.questions,
                  "question", "questions");
    op_text_add(out, cap, &used, ", ");
    op_text_count(out, cap, &used, result->counts.resolutions,
                  "resolution", "resolutions");
    op_text_add(out, cap, &used, ", ");
    op_text_count(out, cap, &used, result->counts.validation_issues,
                  "validation issue", "validation issues");
    op_text_add(out, cap, &used, ".");
}

static bool op_request_valid(const CpRequirementsCheckRequest *request)
{
    if (request->text == NULL) {
        return false;
    }
    if (request->evidence_count > CP_REQ_OP_MAX_EVIDENCE) {
        return false;
    }
    return (bool)!(request->evidence_count > 0U
                    && request->evidence == NULL);
}

const char *cp_requirements_incomplete_name(CpRequirementsIncomplete reason)
{
    switch (reason) {
    case CP_REQ_INCOMPLETE_NO_REQUIREMENTS: return "no_requirements";
    case CP_REQ_INCOMPLETE_QUESTION_LIMIT: return "question_limit";
    case CP_REQ_INCOMPLETE_OPEN_QUESTIONS: return "open_questions";
    case CP_REQ_INCOMPLETE_NOT_CHECKED: return "not_checked";
    case CP_REQ_INCOMPLETE_NONE:
    default: return NULL;
    }
}

static CpRequirementsIncomplete op_incomplete(
    const CpRequirementsCheckResult *result)
{
    const CpRequirementsCheckCounts *counts = &result->counts;
    if (counts->requirements == 0U) {
        return CP_REQ_INCOMPLETE_NO_REQUIREMENTS;
    }
    if (result->questions.truncated) {
        return CP_REQ_INCOMPLETE_QUESTION_LIMIT;
    }
    if (counts->questions > 0U) {
        return CP_REQ_INCOMPLETE_OPEN_QUESTIONS;
    }
    /* A state other than pass and fail is not a result. */
    if (counts->pass + counts->fail != counts->requirements
        || counts->cases_not_checked > 0U) {
        return CP_REQ_INCOMPLETE_NOT_CHECKED;
    }
    return CP_REQ_INCOMPLETE_NONE;
}

static CpRequirementsOperationStatus op_finish_check(
    CpRequirementsCheckResult *result,
    const CpRequirementsCheckRequest *request)
{
    if (!op_validate_document(result)) {
        op_set_error(result, CP_REQ_OP_VALIDATION_FAILED, CP_REQ_LOAD_OK,
                     CP_REQ_ISSUE_NONE, "invalid_requirement",
                     "Requirements validation rejected the document.");
        return CP_REQ_OP_VALIDATION_FAILED;
    }
    CpRequirementIssue evidence_issue = op_validate_evidence(result, request);
    if (evidence_issue != CP_REQ_ISSUE_NONE) {
        const char *reason = cp_requirement_issue_name(evidence_issue);
        char message[CP_REQ_OP_MESSAGE_CAP];
        op_build_text(message, sizeof message,
                      "The measured evidence was rejected: ", reason, ".");
        op_set_error(result, CP_REQ_OP_VALIDATION_FAILED, CP_REQ_LOAD_OK,
                     CP_REQ_ISSUE_NONE, reason, message);
        return CP_REQ_OP_VALIDATION_FAILED;
    }
    if (!op_collect_questions(result)
        || !op_evaluate_all(result, request)) {
        op_set_error(result, CP_REQ_OP_VALIDATION_FAILED, CP_REQ_LOAD_OK,
                     CP_REQ_ISSUE_NONE, "invalid_requirement",
                     "Requirements validation rejected the document.");
        return CP_REQ_OP_VALIDATION_FAILED;
    }
    op_compute_counts(result);
    op_build_summary(result);
    result->incomplete = op_incomplete(result);
    result->complete = (bool)(result->incomplete == CP_REQ_INCOMPLETE_NONE);
    result->passed = (bool)(result->complete && result->counts.fail == 0U);
    result->status = CP_REQ_OP_OK;
    return CP_REQ_OP_OK;
}

CpRequirementsOperationStatus cp_requirements_check_run(
    const CpRequirementsCheckRequest *request,
    CpRequirementsCheckResult *result)
{
    if (result == NULL) {
        return CP_REQ_OP_INVALID_ARGUMENT;
    }
    cp_requirements_check_init(result);
    if (request == NULL || !op_request_valid(request)) {
        op_set_error(result, CP_REQ_OP_INVALID_ARGUMENT, CP_REQ_LOAD_OK,
                     CP_REQ_ISSUE_NONE, "invalid_argument",
                     "The requirements check request is invalid.");
        return CP_REQ_OP_INVALID_ARGUMENT;
    }
    CpRequirementsLoadStatus load = cp_requirements_load_report(
        request->text, request->len, &result->document, &result->validation);
    if (load != CP_REQ_LOAD_OK) {
        op_set_load_error(result, load);
        return CP_REQ_OP_LOAD_FAILED;
    }
    result->load_status = CP_REQ_LOAD_OK;
    if (request->apply_resolution) {
        CpRequirementIssue issue = op_apply_resolution(result, request);
        if (issue != CP_REQ_ISSUE_NONE) {
            op_set_resolution_error(result, issue);
            return CP_REQ_OP_RESOLUTION_FAILED;
        }
    }
    return op_finish_check(result, request);
}
