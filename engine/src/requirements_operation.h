#ifndef COPPERLINE_REQUIREMENTS_OPERATION_H
#define COPPERLINE_REQUIREMENTS_OPERATION_H

#include <stdbool.h>
#include <stddef.h>
#include "requirements.h"

/* Fixed budgets for the reusable requirements check operation. */
enum {
    CP_REQ_OP_SUMMARY_CAP = 192,
    CP_REQ_OP_MESSAGE_CAP = 192,
    CP_REQ_OP_REASON_CAP = 48,
    CP_REQ_OP_CATEGORY_CAP = 24,
    CP_REQ_OP_JSON_CAP = 262144,
    CP_REQ_OP_MAX_EVIDENCE =
        CP_REQ_MAX_REQUIREMENTS * CP_REQ_MAX_EVIDENCE
};

typedef enum {
    CP_REQ_OP_NONE = 0,
    CP_REQ_OP_OK = 1,
    CP_REQ_OP_INVALID_ARGUMENT = 2,
    CP_REQ_OP_LOAD_FAILED = 3,
    CP_REQ_OP_VALIDATION_FAILED = 4,
    CP_REQ_OP_RESOLUTION_FAILED = 5
} CpRequirementsOperationStatus;

typedef struct {
    char category[CP_REQ_OP_CATEGORY_CAP];
    char reason[CP_REQ_OP_REASON_CAP];
    char message[CP_REQ_OP_MESSAGE_CAP];
} CpRequirementsOperationError;

typedef struct {
    size_t requirements;
    size_t pass;
    size_t fail;
    size_t not_checked;
    size_t cases_pass;
    size_t cases_fail;
    size_t cases_not_checked;
    size_t questions;
    size_t resolutions;
    size_t validation_issues;
} CpRequirementsCheckCounts;

typedef struct {
    char requirement_id[CP_REQ_ID_CAP];
    CpOperatingPoint point;
    CpQuantity measured;
} CpRequirementEvidence;

typedef struct {
    const char *text;
    size_t len;
    const CpRequirementEvidence *evidence;
    size_t evidence_count;
    bool apply_resolution;
    char requirement_id[CP_REQ_ID_CAP];
    CpOperatingPoint point;
    CpLoadMode mode;
    char resolution_source[CP_REQ_SOURCE_CAP];
} CpRequirementsCheckRequest;

typedef struct {
    CpRequirementsOperationStatus status;
    CpRequirementsLoadStatus load_status;
    CpRequirementIssue resolution_issue;
    bool complete;
    bool resolution_applied;
    char summary[CP_REQ_OP_SUMMARY_CAP];
    CpRequirementsOperationError error;
    CpRequirementsCheckCounts counts;
    CpRequirementsDocument document;
    CpRequirementReport validation;
    CpQuestionList questions;
    CpRequirementResult evaluations[CP_REQ_MAX_REQUIREMENTS];
    size_t evaluation_count;
    CpResolutionTrace resolution_trace;
} CpRequirementsCheckResult;

void cp_requirements_check_init(CpRequirementsCheckResult *result);
CpRequirementsOperationStatus cp_requirements_check_run(
    const CpRequirementsCheckRequest *request,
    CpRequirementsCheckResult *result);
bool cp_requirements_check_write_json(const CpRequirementsCheckResult *result,
                                      char *out, size_t cap, size_t *len_out);

#endif
