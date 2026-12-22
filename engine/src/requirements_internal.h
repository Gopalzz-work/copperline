#ifndef COPPERLINE_REQUIREMENTS_INTERNAL_H
#define COPPERLINE_REQUIREMENTS_INTERNAL_H

#include "requirements.h"

/* Internal helpers shared by requirement validation and trace units. */
bool cp_requirement_source_matches_condition(const char *reference,
                                             const char *condition_name);
size_t cp_requirement_source_match_count(const CpRequirement *requirement,
                                         const char *condition_name);
size_t cp_requirement_case_mode_count(const CpOperatingCase *operating_case);
/* Store one diagnostic, or mark the report as truncated when it is full. The
 * class flags of the report are always updated. */
void cp_requirement_report_add(CpRequirementReport *report,
                               CpRequirementIssue issue, size_t index,
                               const char *requirement_id,
                               const char *detail);

/* The issue and detail that report one CpOmission bit. */
typedef struct {
    CpOmission omission;
    CpRequirementIssue issue;
    const char *detail;
} CpOmissionRule;

/* Report the omitted schema and requirements members of a document. */
void cp_requirements_document_omissions(unsigned omitted,
                                        CpRequirementReport *report);
/* Report the omitted members of each stored trace. */
void cp_resolution_traces_omissions(const CpResolutionTrace *traces,
                                    size_t trace_count,
                                    CpRequirementReport *report);
/* Compare stored traces with a validated requirement set. */
bool cp_resolution_traces_validate(const CpRequirementSet *set,
                                   const CpResolutionTrace *traces,
                                   size_t trace_count,
                                   CpRequirementReport *report);

#endif
