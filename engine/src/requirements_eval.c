#include "requirements.h"

static void eval_copy_text(char *dst, size_t cap, const char *src)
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

void cp_requirement_result_init(CpRequirementResult *result)
{
    if (result == NULL) {
        return;
    }
    unsigned char *bytes = (unsigned char *)result;
    for (size_t i = 0U; i < sizeof *result; ++i) {
        bytes[i] = 0U;
    }
    result->state = CP_EVIDENCE_NOT_CHECKED;
    result->reason = CP_EVIDENCE_REASON_NONE;
}

static CpEvidenceReason reason_from_issue(CpRequirementIssue issue)
{
    switch (issue) {
    case CP_REQ_ISSUE_MISSING_CASE: return CP_EVIDENCE_REASON_MISSING_CASE;
    case CP_REQ_ISSUE_MISSING_CONDITION:
        return CP_EVIDENCE_REASON_MISSING_CONDITION;
    case CP_REQ_ISSUE_MISSING_LIMIT: return CP_EVIDENCE_REASON_MISSING_LIMIT;
    case CP_REQ_ISSUE_MISSING_MEASUREMENT:
        return CP_EVIDENCE_REASON_MISSING_MEASUREMENT;
    case CP_REQ_ISSUE_MISSING_UNIT:
    case CP_REQ_ISSUE_UNKNOWN_UNIT: return CP_EVIDENCE_REASON_MISSING_UNIT;
    case CP_REQ_ISSUE_INCOMPATIBLE_UNIT:
        return CP_EVIDENCE_REASON_INCOMPATIBLE_UNIT;
    case CP_REQ_ISSUE_VALUE_OVERFLOW: return CP_EVIDENCE_REASON_VALUE_OVERFLOW;
    case CP_REQ_ISSUE_AMBIGUOUS_LOAD_MODE:
        return CP_EVIDENCE_REASON_AMBIGUOUS_LOAD_MODE;
    default: return CP_EVIDENCE_REASON_INVALID_REQUIREMENT;
    }
}

static void find_evidence(const CpMeasuredPoint *points, size_t point_count, // NOLINT(bugprone-easily-swappable-parameters)
                          CpOperatingPoint point, // NOLINT(bugprone-easily-swappable-parameters)
                          bool *found, bool *duplicate, size_t *index) // NOLINT(bugprone-easily-swappable-parameters)
{
    *found = false;
    *duplicate = false;
    *index = 0U;
    for (size_t i = 0U; i < point_count && i < CP_REQ_MAX_EVIDENCE; ++i) {
        if (points[i].point != point) {
            continue;
        }
        if (*found) {
            *duplicate = true;
            return;
        }
        *found = true;
        *index = i;
    }
}

static void compare_limits(const CpRequirement *requirement,
                           const CpMeasuredPoint *evidence,
                           CpCaseResult *result)
{
    int64_t measured = 0;
    if (!cp_quantity_canonical(&evidence->measured, &measured)) {
        result->state = CP_EVIDENCE_NOT_CHECKED;
        result->reason = CP_EVIDENCE_REASON_VALUE_OVERFLOW;
        return;
    }
    if (requirement->limits.has_min) {
        int64_t min = 0;
        if (!cp_quantity_canonical(&requirement->limits.min, &min)) {
            result->state = CP_EVIDENCE_NOT_CHECKED;
            result->reason = CP_EVIDENCE_REASON_VALUE_OVERFLOW;
            return;
        }
        if (measured < min) {
            result->state = CP_EVIDENCE_FAIL;
            result->reason = CP_EVIDENCE_REASON_BELOW_MIN;
            return;
        }
    }
    if (requirement->limits.has_max) {
        int64_t max = 0;
        if (!cp_quantity_canonical(&requirement->limits.max, &max)) {
            result->state = CP_EVIDENCE_NOT_CHECKED;
            result->reason = CP_EVIDENCE_REASON_VALUE_OVERFLOW;
            return;
        }
        if (measured > max) {
            result->state = CP_EVIDENCE_FAIL;
            result->reason = CP_EVIDENCE_REASON_ABOVE_MAX;
            return;
        }
    }
    result->state = CP_EVIDENCE_PASS;
    result->reason = CP_EVIDENCE_REASON_NONE;
}

static void evaluate_case(const CpRequirement *requirement,
                          const CpMeasuredPoint *points,
                          size_t point_count, // NOLINT(bugprone-easily-swappable-parameters)
                          size_t case_index, CpCaseResult *result)
{
    CpOperatingPoint point = requirement->cases[case_index].point;
    result->point = point;
    result->state = CP_EVIDENCE_NOT_CHECKED;
    result->reason = CP_EVIDENCE_REASON_NONE;
    result->has_measured = false;
    result->measured.value_micro = 0;
    result->measured.unit = CP_UNIT_NONE;
    if (cp_requirement_case_is_load_ambiguous(
            &requirement->cases[case_index])) {
        result->reason = CP_EVIDENCE_REASON_AMBIGUOUS_LOAD_MODE;
        return;
    }
    bool found = false;
    bool duplicate = false;
    size_t index = 0U;
    find_evidence(points, point_count, point, &found, &duplicate, &index);
    if (duplicate) {
        result->reason = CP_EVIDENCE_REASON_DUPLICATE_MEASUREMENT;
        return;
    }
    if (!found) {
        result->reason = CP_EVIDENCE_REASON_MISSING_MEASUREMENT;
        return;
    }
    result->has_measured = true;
    result->measured = points[index].measured;
    if (result->measured.unit == CP_UNIT_NONE) {
        result->reason = CP_EVIDENCE_REASON_MISSING_UNIT;
        return;
    }
    CpDimension measured_dim = CP_DIM_NONE;
    CpDimension expected_dim = CP_DIM_NONE;
    if (!cp_unit_dimension(result->measured.unit, &measured_dim)
        || !cp_measurement_dimension(requirement->measurement, &expected_dim)
        || measured_dim != expected_dim) {
        result->reason = CP_EVIDENCE_REASON_INCOMPATIBLE_UNIT;
        return;
    }
    compare_limits(requirement, &points[index], result);
}

static void aggregate_result(CpRequirementResult *result)
{
    bool any_fail = false;
    bool any_not_checked = false;
    CpEvidenceReason fail_reason = CP_EVIDENCE_REASON_NONE;
    CpEvidenceReason missing_reason = CP_EVIDENCE_REASON_NONE;
    for (size_t i = 0U; i < result->case_count && i < CP_REQ_MAX_CASES; ++i) {
        const CpCaseResult *item = &result->cases[i];
        if (item->state == CP_EVIDENCE_FAIL && !any_fail) {
            any_fail = true;
            fail_reason = item->reason;
        } else if (item->state == CP_EVIDENCE_NOT_CHECKED && !any_not_checked) {
            any_not_checked = true;
            missing_reason = item->reason;
        }
    }
    if (any_fail) {
        result->state = CP_EVIDENCE_FAIL;
        result->reason = fail_reason;
    } else if (any_not_checked) {
        result->state = CP_EVIDENCE_NOT_CHECKED;
        result->reason = missing_reason;
    } else {
        result->state = CP_EVIDENCE_PASS;
        result->reason = CP_EVIDENCE_REASON_NONE;
    }
}

static bool report_is_ambiguous_only(const CpRequirementReport *report,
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

static CpEvidenceReason rejection_reason(const CpRequirementReport *report)
{
    for (size_t i = 0U;
         i < report->count && i < CP_REQ_MAX_DIAGNOSTICS; ++i) {
        if (report->items[i].issue != CP_REQ_ISSUE_AMBIGUOUS_LOAD_MODE) {
            return reason_from_issue(report->items[i].issue);
        }
    }
    return CP_EVIDENCE_REASON_INVALID_REQUIREMENT;
}

static void evaluate_cases(const CpRequirement *requirement,
                           const CpMeasuredPoint *points,
                           size_t point_count, CpRequirementResult *result)
{
    result->case_count = requirement->case_count < CP_REQ_MAX_CASES
        ? requirement->case_count : CP_REQ_MAX_CASES;
    for (size_t i = 0U; i < result->case_count; ++i) {
        evaluate_case(requirement, points, point_count, i, &result->cases[i]);
    }
    aggregate_result(result);
}

bool cp_requirement_evaluate(const CpRequirement *requirement,
                             const CpMeasuredPoint *points, size_t point_count,
                             CpRequirementResult *result)
{
    if (result == NULL) {
        return false;
    }
    cp_requirement_result_init(result);
    if (requirement != NULL) {
        eval_copy_text(result->requirement_id, sizeof result->requirement_id,
                       requirement->id);
    }
    if (requirement == NULL || point_count > CP_REQ_MAX_EVIDENCE
        || (point_count > 0U && points == NULL)) {
        result->reason = CP_EVIDENCE_REASON_INVALID_REQUIREMENT;
        return false;
    }
    CpRequirementReport report;
    bool report_ok = cp_requirement_validate_one(requirement, &report);
    if (!report_is_ambiguous_only(&report, report_ok)) {
        result->state = CP_EVIDENCE_NOT_CHECKED;
        result->reason = rejection_reason(&report);
        return true;
    }
    evaluate_cases(requirement, points, point_count, result);
    return true;
}

const char *cp_evidence_state_name(CpEvidenceState state)
{
    switch (state) {
    case CP_EVIDENCE_NOT_CHECKED: return "not_checked";
    case CP_EVIDENCE_PASS: return "pass";
    case CP_EVIDENCE_FAIL: return "fail";
    case CP_EVIDENCE_NOT_APPLICABLE: return "not_applicable";
    case CP_EVIDENCE_WAIVED: return "waived";
    default: return "unknown";
    }
}

const char *cp_evidence_reason_name(CpEvidenceReason reason)
{
    switch (reason) {
    case CP_EVIDENCE_REASON_NONE: return "none";
    case CP_EVIDENCE_REASON_INVALID_REQUIREMENT: return "invalid_requirement";
    case CP_EVIDENCE_REASON_MISSING_CASE: return "missing_case";
    case CP_EVIDENCE_REASON_MISSING_CONDITION: return "missing_condition";
    case CP_EVIDENCE_REASON_MISSING_LIMIT: return "missing_limit";
    case CP_EVIDENCE_REASON_MISSING_MEASUREMENT: return "missing_measurement";
    case CP_EVIDENCE_REASON_MISSING_UNIT: return "missing_unit";
    case CP_EVIDENCE_REASON_INCOMPATIBLE_UNIT: return "incompatible_unit";
    case CP_EVIDENCE_REASON_VALUE_OVERFLOW: return "value_overflow";
    case CP_EVIDENCE_REASON_BELOW_MIN: return "below_min";
    case CP_EVIDENCE_REASON_ABOVE_MAX: return "above_max";
    case CP_EVIDENCE_REASON_DUPLICATE_MEASUREMENT: return "duplicate_measurement";
    case CP_EVIDENCE_REASON_AMBIGUOUS_LOAD_MODE: return "ambiguous_load_mode";
    default: return "unknown";
    }
}
