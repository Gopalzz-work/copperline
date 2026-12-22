#include "requirements_operation.h"

typedef struct {
    char *out;
    size_t cap;
    size_t used;
    bool failed;
} ReqWriter;

static void rw_init(ReqWriter *w, char *out, size_t cap)
{
    w->out = out;
    w->cap = cap;
    w->used = 0U;
    w->failed = (bool)(out == NULL || cap == 0U);
    if (out != NULL && cap > 0U) {
        out[0] = '\0';
    }
}

static void rw_char(ReqWriter *w, char value)
{
    if (w->failed) {
        return;
    }
    if (w->used + 1U >= w->cap) {
        w->failed = true;
        return;
    }
    w->out[w->used] = value;
    w->used = w->used + 1U;
    w->out[w->used] = '\0';
}

static void rw_raw(ReqWriter *w, const char *text)
{
    if (w->failed) {
        return;
    }
    for (size_t i = 0U; text != NULL && text[i] != '\0'; ++i) {
        rw_char(w, text[i]);
    }
}

static void rw_uint(ReqWriter *w, size_t value)
{
    char digits[24] = {0};
    size_t count = 0U;
    if (value == 0U) {
        rw_char(w, '0');
        return;
    }
    while (value > 0U && count < sizeof digits) {
        digits[count] = (char)('0' + (int)(value % 10U));
        value /= 10U;
        count++;
    }
    while (count > 0U) {
        count--;
        rw_char(w, digits[count]);
    }
}

static void rw_bool(ReqWriter *w, bool value)
{
    rw_raw(w, value ? "true" : "false");
}

static void rw_hex_escape(ReqWriter *w, unsigned char value)
{
    static const char hex[] = "0123456789abcdef";
    rw_raw(w, "\\u00");
    rw_char(w, hex[((unsigned int)value >> 4U) & 0x0FU]);
    rw_char(w, hex[(unsigned int)value & 0x0FU]);
}

static void rw_string(ReqWriter *w, const char *text, size_t cap)
{
    if (w->failed) {
        return;
    }
    if (text == NULL) {
        w->failed = true;
        return;
    }
    rw_char(w, '"');
    bool terminated = false;
    for (size_t i = 0U; i < cap; ++i) {
        unsigned char c = (unsigned char)text[i];
        if (c == 0U) {
            terminated = true;
            break;
        }
        if (c == (unsigned char)'"' || c == (unsigned char)'\\') {
            rw_char(w, '\\');
            rw_char(w, (char)c);
        } else if (c < 32U) {
            rw_hex_escape(w, c);
        } else {
            rw_char(w, (char)c);
        }
    }
    if (!terminated) {
        w->failed = true;
        return;
    }
    rw_char(w, '"');
}

static void rw_named(ReqWriter *w, const char *text)
{
    rw_string(w, text, 64U);
}

static void rw_key(ReqWriter *w, const char *key)
{
    rw_char(w, '"');
    rw_raw(w, key);
    rw_raw(w, "\":");
}

static void rw_sep(ReqWriter *w, bool *first)
{
    if (!*first) {
        rw_char(w, ',');
    }
    *first = false;
}

static void rw_pair_str(ReqWriter *w, bool *first, const char *key, // NOLINT(bugprone-easily-swappable-parameters)
                        const char *value, size_t cap)
{
    rw_sep(w, first);
    rw_key(w, key);
    rw_string(w, value, cap);
}

static void rw_pair_bool(ReqWriter *w, bool *first, const char *key,
                         bool value)
{
    rw_sep(w, first);
    rw_key(w, key);
    rw_bool(w, value);
}

static void rw_pair_uint(ReqWriter *w, bool *first, const char *key,
                         size_t value)
{
    rw_sep(w, first);
    rw_key(w, key);
    rw_uint(w, value);
}

static void rw_quantity(ReqWriter *w, const CpQuantity *quantity)
{
    char buffer[48] = {0};
    if (quantity->unit == CP_UNIT_NONE
        || !cp_quantity_format(quantity, buffer, sizeof buffer)) {
        rw_raw(w, "null");
        return;
    }
    rw_string(w, buffer, sizeof buffer);
}

static const char *question_kind_name(CpQuestionKind kind)
{
    switch (kind) {
    case CP_QUESTION_NONE: return "none";
    case CP_QUESTION_AMBIGUOUS_LOAD_MODE: return "ambiguous_load_mode";
    default: return "unknown";
    }
}

static void rw_counts(ReqWriter *w, const CpRequirementsCheckCounts *counts)
{
    rw_char(w, '{');
    bool first = true;
    rw_pair_uint(w, &first, "requirements", counts->requirements);
    rw_pair_uint(w, &first, "pass", counts->pass);
    rw_pair_uint(w, &first, "fail", counts->fail);
    rw_pair_uint(w, &first, "not_checked", counts->not_checked);
    rw_pair_uint(w, &first, "cases_pass", counts->cases_pass);
    rw_pair_uint(w, &first, "cases_fail", counts->cases_fail);
    rw_pair_uint(w, &first, "cases_not_checked", counts->cases_not_checked);
    rw_pair_uint(w, &first, "questions", counts->questions);
    rw_pair_uint(w, &first, "resolutions", counts->resolutions);
    rw_pair_uint(w, &first, "validation_issues", counts->validation_issues);
    rw_char(w, '}');
}

static void rw_case(ReqWriter *w, const CpCaseResult *case_result)
{
    rw_char(w, '{');
    bool first = true;
    rw_sep(w, &first);
    rw_key(w, "point");
    rw_named(w, cp_operating_point_name(case_result->point));
    rw_sep(w, &first);
    rw_key(w, "state");
    rw_named(w, cp_evidence_state_name(case_result->state));
    rw_sep(w, &first);
    rw_key(w, "reason");
    rw_named(w, cp_evidence_reason_name(case_result->reason));
    rw_sep(w, &first);
    rw_key(w, "measured");
    if (case_result->has_measured) {
        rw_quantity(w, &case_result->measured);
    } else {
        rw_raw(w, "null");
    }
    rw_char(w, '}');
}

static void rw_requirement(ReqWriter *w, const CpRequirement *requirement,
                           const CpRequirementResult *eval)
{
    rw_char(w, '{');
    bool first = true;
    rw_pair_str(w, &first, "id", requirement->id, CP_REQ_ID_CAP);
    rw_pair_str(w, &first, "subject", requirement->subject,
                CP_REQ_SUBJECT_CAP);
    rw_sep(w, &first);
    rw_key(w, "measurement");
    rw_named(w, cp_measurement_name(requirement->measurement));
    rw_pair_bool(w, &first, "mandatory", requirement->mandatory);
    rw_sep(w, &first);
    rw_key(w, "state");
    rw_named(w, cp_evidence_state_name(eval->state));
    rw_sep(w, &first);
    rw_key(w, "reason");
    rw_named(w, cp_evidence_reason_name(eval->reason));
    rw_sep(w, &first);
    rw_key(w, "cases");
    rw_char(w, '[');
    size_t case_count = eval->case_count < CP_REQ_MAX_CASES
        ? eval->case_count : CP_REQ_MAX_CASES;
    for (size_t i = 0U; i < case_count; ++i) {
        if (i > 0U) {
            rw_char(w, ',');
        }
        rw_case(w, &eval->cases[i]);
    }
    rw_char(w, ']');
    rw_char(w, '}');
}

static void rw_requirements(ReqWriter *w,
                            const CpRequirementsCheckResult *result)
{
    if (result->evaluation_count > CP_REQ_MAX_REQUIREMENTS
        || result->document.requirements.requirement_count
            < result->evaluation_count) {
        w->failed = true;
        return;
    }
    rw_char(w, '[');
    for (size_t i = 0U; i < result->evaluation_count; ++i) {
        if (i > 0U) {
            rw_char(w, ',');
        }
        rw_requirement(w,
                       &result->document.requirements.requirements[i],
                       &result->evaluations[i]);
    }
    rw_char(w, ']');
}

static void rw_question(ReqWriter *w, const CpQuestion *question)
{
    rw_char(w, '{');
    bool first = true;
    rw_sep(w, &first);
    rw_key(w, "kind");
    rw_named(w, question_kind_name(question->kind));
    rw_pair_str(w, &first, "requirement_id", question->requirement_id,
                CP_REQ_ID_CAP);
    rw_pair_str(w, &first, "subject", question->subject,
                CP_REQ_SUBJECT_CAP);
    rw_sep(w, &first);
    rw_key(w, "point");
    rw_named(w, cp_operating_point_name(question->point));
    rw_pair_str(w, &first, "condition_name", question->condition_name,
                CP_REQ_CONDITION_CAP);
    rw_pair_str(w, &first, "source_reference", question->source_reference,
                CP_REQ_SOURCE_CAP);
    rw_pair_str(w, &first, "source_excerpt", question->source_excerpt,
                CP_REQ_EXCERPT_CAP);
    rw_sep(w, &first);
    rw_key(w, "min");
    rw_quantity(w, &question->min);
    rw_sep(w, &first);
    rw_key(w, "max");
    rw_quantity(w, &question->max);
    rw_pair_str(w, &first, "prompt", question->prompt, CP_REQ_PROMPT_CAP);
    rw_char(w, '}');
}

static void rw_questions(ReqWriter *w,
                         const CpRequirementsCheckResult *result)
{
    if (result->questions.count > CP_REQ_MAX_QUESTIONS) {
        w->failed = true;
        return;
    }
    rw_char(w, '[');
    for (size_t i = 0U; i < result->questions.count; ++i) {
        if (i > 0U) {
            rw_char(w, ',');
        }
        rw_question(w, &result->questions.items[i]);
    }
    rw_char(w, ']');
}

static void rw_trace(ReqWriter *w, const CpResolutionTrace *trace)
{
    rw_char(w, '{');
    bool first = true;
    rw_pair_str(w, &first, "requirement_id", trace->requirement_id,
                CP_REQ_ID_CAP);
    rw_pair_str(w, &first, "subject", trace->subject, CP_REQ_SUBJECT_CAP);
    rw_sep(w, &first);
    rw_key(w, "point");
    rw_named(w, cp_operating_point_name(trace->point));
    rw_pair_str(w, &first, "condition_name", trace->condition_name,
                CP_REQ_CONDITION_CAP);
    rw_pair_str(w, &first, "source_reference", trace->source_reference,
                CP_REQ_SOURCE_CAP);
    rw_pair_str(w, &first, "source_excerpt", trace->source_excerpt,
                CP_REQ_EXCERPT_CAP);
    rw_sep(w, &first);
    rw_key(w, "min");
    rw_quantity(w, &trace->min);
    rw_sep(w, &first);
    rw_key(w, "max");
    rw_quantity(w, &trace->max);
    rw_sep(w, &first);
    rw_key(w, "resolved_mode");
    rw_named(w, cp_load_mode_name(trace->resolved_mode));
    rw_pair_str(w, &first, "resolution_source", trace->resolution_source,
                CP_REQ_SOURCE_CAP);
    rw_char(w, '}');
}

static void rw_resolutions(ReqWriter *w,
                           const CpRequirementsCheckResult *result)
{
    if (result->document.resolution_count > CP_REQ_MAX_RESOLUTIONS) {
        w->failed = true;
        return;
    }
    rw_char(w, '[');
    for (size_t i = 0U; i < result->document.resolution_count; ++i) {
        if (i > 0U) {
            rw_char(w, ',');
        }
        rw_trace(w, &result->document.resolutions[i]);
    }
    rw_char(w, ']');
}

static void rw_validation(ReqWriter *w,
                          const CpRequirementsCheckResult *result)
{
    if (result->validation.count > CP_REQ_MAX_DIAGNOSTICS) {
        w->failed = true;
        return;
    }
    rw_char(w, '[');
    for (size_t i = 0U; i < result->validation.count; ++i) {
        const CpRequirementDiagnostic *item = &result->validation.items[i];
        if (i > 0U) {
            rw_char(w, ',');
        }
        rw_char(w, '{');
        bool first = true;
        rw_sep(w, &first);
        rw_key(w, "issue");
        rw_named(w, cp_requirement_issue_name(item->issue));
        rw_pair_str(w, &first, "requirement_id", item->requirement_id,
                    CP_REQ_ID_CAP);
        rw_pair_uint(w, &first, "index", item->requirement_index);
        rw_pair_str(w, &first, "detail", item->detail, CP_REQ_DETAIL_CAP);
        rw_sep(w, &first);
        rw_key(w, "class");
        rw_named(w, cp_requirement_issue_is_missing(item->issue)
                        ? "missing" : "invalid");
        rw_char(w, '}');
    }
    rw_char(w, ']');
}

static void rw_brief(ReqWriter *w, const CpRequirementsDocument *document)
{
    rw_key(w, "brief");
    if (document->has_brief) {
        rw_string(w, document->brief, CP_REQ_BRIEF_CAP);
    } else {
        rw_raw(w, "null");
    }
}

/* An error report does not have this member. Its error object has a reason. */
static void rw_incomplete(ReqWriter *w, bool *first,
                          CpRequirementsIncomplete incomplete)
{
    const char *reason = cp_requirements_incomplete_name(incomplete);
    if (reason != NULL) {
        rw_pair_str(w, first, "incomplete_reason", reason,
                    CP_REQ_OP_REASON_CAP);
        return;
    }
    rw_sep(w, first);
    rw_key(w, "incomplete_reason");
    rw_raw(w, "null");
}

static void rw_success(ReqWriter *w,
                       const CpRequirementsCheckResult *result)
{
    bool first = true;
    rw_pair_bool(w, &first, "ok", result->passed);
    rw_pair_bool(w, &first, "complete", result->complete);
    rw_pair_bool(w, &first, "truncated", result->questions.truncated);
    rw_pair_bool(w, &first, "changed", false);
    rw_incomplete(w, &first, result->incomplete);
    rw_pair_str(w, &first, "summary", result->summary,
                CP_REQ_OP_SUMMARY_CAP);
    rw_sep(w, &first);
    rw_brief(w, &result->document);
    rw_sep(w, &first);
    rw_key(w, "counts");
    rw_counts(w, &result->counts);
    rw_sep(w, &first);
    rw_key(w, "requirements");
    rw_requirements(w, result);
    rw_sep(w, &first);
    rw_key(w, "questions");
    rw_questions(w, result);
    rw_sep(w, &first);
    rw_key(w, "resolutions");
    rw_resolutions(w, result);
    rw_sep(w, &first);
    rw_key(w, "validation");
    rw_validation(w, result);
}

static void rw_error(ReqWriter *w, const CpRequirementsCheckResult *result)
{
    bool first = true;
    rw_pair_bool(w, &first, "ok", false);
    rw_pair_bool(w, &first, "complete", false);
    rw_pair_bool(w, &first, "truncated", result->validation.truncated);
    rw_pair_bool(w, &first, "changed", false);
    rw_pair_str(w, &first, "summary", result->summary,
                CP_REQ_OP_SUMMARY_CAP);
    rw_sep(w, &first);
    rw_key(w, "error");
    rw_char(w, '{');
    bool error_first = true;
    rw_pair_str(w, &error_first, "category", result->error.category,
                CP_REQ_OP_CATEGORY_CAP);
    rw_pair_str(w, &error_first, "reason", result->error.reason,
                CP_REQ_OP_REASON_CAP);
    rw_pair_str(w, &error_first, "message", result->error.message,
                CP_REQ_OP_MESSAGE_CAP);
    rw_char(w, '}');
    rw_sep(w, &first);
    rw_key(w, "brief");
    rw_raw(w, "null");
    rw_sep(w, &first);
    rw_key(w, "counts");
    CpRequirementsCheckCounts counts = {0};
    counts.validation_issues = result->validation.count;
    rw_counts(w, &counts);
    rw_raw(w, ",\"requirements\":[],\"questions\":[],"
               "\"resolutions\":[],\"validation\":");
    rw_validation(w, result);
}

static bool rw_finish(ReqWriter *w)
{
    rw_char(w, '}');
    if (w->failed) {
        w->out[0] = '\0';
        return false;
    }
    return true;
}

bool cp_requirements_check_write_json(const CpRequirementsCheckResult *result,
                                      char *out, size_t cap, size_t *len_out)
{
    if (len_out != NULL) {
        *len_out = 0U;
    }
    if (out != NULL && cap > 0U) {
        out[0] = '\0';
    }
    if (result == NULL || out == NULL || cap == 0U || len_out == NULL
        || result->status == CP_REQ_OP_NONE
        || (result->status != CP_REQ_OP_OK
            && (result->status < CP_REQ_OP_INVALID_ARGUMENT
                || result->status > CP_REQ_OP_RESOLUTION_FAILED))) {
        return false;
    }
    ReqWriter w;
    rw_init(&w, out, cap);
    rw_char(&w, '{');
    bool first = true;
    rw_pair_str(&w, &first, "schema", "copperline.requirements.v1", 32U);
    rw_pair_str(&w, &first, "operation", "check_requirements", 32U);
    rw_char(&w, ',');
    if (result->status == CP_REQ_OP_OK) {
        rw_success(&w, result);
    } else {
        rw_error(&w, result);
    }
    if (!rw_finish(&w)) {
        return false;
    }
    *len_out = w.used;
    return true;
}
