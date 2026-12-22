#ifndef COPPERLINE_REQUIREMENTS_H
#define COPPERLINE_REQUIREMENTS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Fixed budgets for the typed requirements validation core.
 * Validation stays active in release builds. */
enum {
    CP_REQ_ID_CAP = 32,
    CP_REQ_SOURCE_CAP = 64,
    CP_REQ_EXCERPT_CAP = 160,
    CP_REQ_SUBJECT_CAP = 48,
    CP_REQ_CONDITION_CAP = 32,
    CP_REQ_METHOD_CAP = 48,
    CP_REQ_DETAIL_CAP = 96,
    CP_REQ_PROMPT_CAP = 192,
    CP_REQ_MAX_REQUIREMENTS = 32,
    CP_REQ_MAX_SOURCES = 4,
    CP_REQ_MAX_CONDITIONS = 12,
    CP_REQ_MAX_CASES = 3,
    CP_REQ_MAX_VERIFICATIONS = 8,
    CP_REQ_MAX_EVIDENCE = 8,
    CP_REQ_MAX_DIAGNOSTICS = 32,
    CP_REQ_MAX_QUESTIONS = 16,
    CP_REQ_MAX_RESOLUTIONS = 32,
    CP_REQ_BRIEF_CAP = 256,
    CP_REQ_JSON_MAX_BYTES = 131072,
    CP_REQ_JSON_MAX_DEPTH = 16,
    CP_REQ_JSON_MAX_TOKENS = 16384,
    CP_QUANTITY_SCALE = 1000000
};

/* Supported engineering units. Each unit belongs to one dimension. */
typedef enum {
    CP_UNIT_NONE = 0,
    CP_UNIT_UV = 1,
    CP_UNIT_MV = 2,
    CP_UNIT_V = 3,
    CP_UNIT_KV = 4,
    CP_UNIT_UA = 5,
    CP_UNIT_MA = 6,
    CP_UNIT_A = 7,
    CP_UNIT_DEGC = 8,
    CP_UNIT_UW = 9,
    CP_UNIT_MW = 10,
    CP_UNIT_W = 11,
    CP_UNIT_KW = 12,
    CP_UNIT_UOHM = 13,
    CP_UNIT_MOHM = 14,
    CP_UNIT_OHM = 15,
    CP_UNIT_KOHM = 16,
    CP_UNIT_MEGOHM = 17,
    CP_UNIT_PF = 18,
    CP_UNIT_NF = 19,
    CP_UNIT_UF = 20,
    CP_UNIT_MF = 21,
    CP_UNIT_F = 22,
    CP_UNIT_UH = 23,
    CP_UNIT_MH = 24,
    CP_UNIT_H = 25,
    CP_UNIT_HZ = 26,
    CP_UNIT_KHZ = 27,
    CP_UNIT_MHZ = 28,
    CP_UNIT_NS = 29,
    CP_UNIT_US = 30,
    CP_UNIT_MS = 31,
    CP_UNIT_S = 32,
    CP_UNIT_COUNT = 33
} CpUnit;

typedef enum {
    CP_DIM_NONE = 0,
    CP_DIM_VOLTAGE = 1,
    CP_DIM_CURRENT = 2,
    CP_DIM_TEMPERATURE = 3,
    CP_DIM_POWER = 4,
    CP_DIM_RESISTANCE = 5,
    CP_DIM_CAPACITANCE = 6,
    CP_DIM_INDUCTANCE = 7,
    CP_DIM_FREQUENCY = 8,
    CP_DIM_TIME = 9
} CpDimension;

/* A numeric value in the stated unit, scaled by CP_QUANTITY_SCALE. */
typedef struct {
    int64_t value_micro;
    CpUnit unit;
} CpQuantity;

typedef enum {
    CP_MEASUREMENT_NONE = 0,
    CP_MEASUREMENT_VOLTAGE = 1,
    CP_MEASUREMENT_STEADY_STATE_VOLTAGE = 2,
    CP_MEASUREMENT_VOLTAGE_DROP = 3,
    CP_MEASUREMENT_CURRENT = 4,
    CP_MEASUREMENT_POWER = 5,
    CP_MEASUREMENT_TEMPERATURE = 6,
    CP_MEASUREMENT_RESISTANCE = 7,
    CP_MEASUREMENT_CAPACITANCE = 8,
    CP_MEASUREMENT_INDUCTANCE = 9,
    CP_MEASUREMENT_FREQUENCY = 10,
    CP_MEASUREMENT_TIME = 11,
    CP_MEASUREMENT_COUNT = 12
} CpMeasurement;

typedef enum {
    CP_OPERATING_NOMINAL = 0,
    CP_OPERATING_WORST_CASE = 1,
    CP_OPERATING_TRANSIENT = 2,
    CP_OPERATING_COUNT = 3
} CpOperatingPoint;

typedef enum {
    CP_LOAD_MODE_UNSPECIFIED = 0,
    CP_LOAD_MODE_CONTINUOUS = 1,
    CP_LOAD_MODE_PEAK = 2
} CpLoadMode;

typedef enum {
    CP_CONDITION_QUANTITY = 0,
    CP_CONDITION_LOAD_MODE = 1
} CpConditionKind;

/* Required members that a decoded document omits. The loader sets these bits
 * and validation reports each one as missing information. A structure without
 * bits omits nothing, so a zeroed structure needs no change. A member that a
 * structure can show as empty, such as a name, needs no bit there.
 * A set bit takes precedence over the member: the value counts as not stated,
 * also when the member has one. A set bit thus always gives a failing report.
 * It replaces only the checks that it explains. A bit that does not apply to
 * the structure, or that is not defined here, gives
 * CP_REQ_ISSUE_INVALID_OMISSION. */
typedef enum {
    CP_OMIT_UNIT = 1,
    CP_OMIT_MIN = 2,
    CP_OMIT_MAX = 4,
    CP_OMIT_VALUE = 8,
    CP_OMIT_MIN_VALUE = 16,
    CP_OMIT_MIN_UNIT = 32,
    CP_OMIT_MAX_VALUE = 64,
    CP_OMIT_MAX_UNIT = 128,
    CP_OMIT_VALUE_VALUE = 256,
    CP_OMIT_VALUE_UNIT = 512,
    CP_OMIT_ANY_BOUND = 1023, /* All bits above. */
    CP_OMIT_KIND = 1024,
    CP_OMIT_MODE = 2048,
    CP_OMIT_POINT = 4096,
    CP_OMIT_ID = 8192,
    CP_OMIT_SOURCE_REFERENCE = 16384,
    CP_OMIT_SOURCE_EXCERPT = 32768,
    CP_OMIT_SUBJECT = 65536,
    CP_OMIT_CONDITION_NAME = 131072,
    CP_OMIT_RESOLUTION_SOURCE = 262144,
    CP_OMIT_SCHEMA = 524288,
    CP_OMIT_REQUIREMENTS = 1048576
} CpOmission;

typedef struct {
    char name[CP_REQ_CONDITION_CAP];
    CpConditionKind kind;
    CpQuantity min;
    CpQuantity max;
    CpLoadMode load_mode;
    unsigned omitted;
} CpCondition;

typedef struct {
    char reference[CP_REQ_SOURCE_CAP];
    char excerpt[CP_REQ_EXCERPT_CAP];
} CpSourceClause;

typedef struct {
    bool has_min;
    unsigned omitted;
    CpQuantity min;
    bool has_max;
    CpQuantity max;
} CpLimit;

typedef enum {
    CP_VERIFICATION_CALCULATION = 0,
    CP_VERIFICATION_SIMULATION = 1,
    CP_VERIFICATION_BENCH = 2,
    CP_VERIFICATION_INSPECTION = 3,
    CP_VERIFICATION_REVIEW = 4,
    CP_VERIFICATION_KIND_COUNT = 5
} CpVerificationKind;

/* Approval stage bits used by CpVerificationMethod.stages. */
typedef enum {
    CP_STAGE_SCHEMATIC = 1,
    CP_STAGE_PRODUCTION = 2
} CpApprovalStage;

typedef struct {
    char name[CP_REQ_METHOD_CAP];
    CpVerificationKind kind;
    unsigned stages;
    unsigned omitted;
} CpVerificationMethod;

typedef struct {
    CpOperatingPoint point;
    unsigned omitted;
    CpCondition conditions[CP_REQ_MAX_CONDITIONS];
    size_t condition_count;
} CpOperatingCase;

typedef struct {
    char id[CP_REQ_ID_CAP];
    CpSourceClause sources[CP_REQ_MAX_SOURCES];
    size_t source_count;
    char subject[CP_REQ_SUBJECT_CAP];
    CpMeasurement measurement;
    CpLimit limits;
    CpOperatingCase cases[CP_REQ_MAX_CASES];
    size_t case_count;
    CpVerificationMethod verifications[CP_REQ_MAX_VERIFICATIONS];
    size_t verification_count;
    bool has_mandatory;
    bool mandatory;
} CpRequirement;

typedef struct {
    CpRequirement requirements[CP_REQ_MAX_REQUIREMENTS];
    size_t requirement_count;
} CpRequirementSet;

typedef struct {
    CpOperatingPoint point;
    CpQuantity measured;
} CpMeasuredPoint;

typedef enum {
    CP_EVIDENCE_NOT_CHECKED = 0,
    CP_EVIDENCE_PASS = 1,
    CP_EVIDENCE_FAIL = 2,
    CP_EVIDENCE_NOT_APPLICABLE = 3,
    CP_EVIDENCE_WAIVED = 4
} CpEvidenceState;

typedef enum {
    CP_EVIDENCE_REASON_NONE = 0,
    CP_EVIDENCE_REASON_INVALID_REQUIREMENT = 1,
    CP_EVIDENCE_REASON_MISSING_CASE = 2,
    CP_EVIDENCE_REASON_MISSING_CONDITION = 3,
    CP_EVIDENCE_REASON_MISSING_LIMIT = 4,
    CP_EVIDENCE_REASON_MISSING_MEASUREMENT = 5,
    CP_EVIDENCE_REASON_MISSING_UNIT = 6,
    CP_EVIDENCE_REASON_INCOMPATIBLE_UNIT = 7,
    CP_EVIDENCE_REASON_VALUE_OVERFLOW = 8,
    CP_EVIDENCE_REASON_BELOW_MIN = 9,
    CP_EVIDENCE_REASON_ABOVE_MAX = 10,
    CP_EVIDENCE_REASON_DUPLICATE_MEASUREMENT = 11,
    CP_EVIDENCE_REASON_AMBIGUOUS_LOAD_MODE = 12
} CpEvidenceReason;

typedef struct {
    CpOperatingPoint point;
    CpEvidenceState state;
    CpEvidenceReason reason;
    bool has_measured;
    CpQuantity measured;
} CpCaseResult;

typedef struct {
    CpEvidenceState state;
    CpEvidenceReason reason;
    char requirement_id[CP_REQ_ID_CAP];
    CpCaseResult cases[CP_REQ_MAX_CASES];
    size_t case_count;
} CpRequirementResult;

typedef enum {
    CP_QUESTION_NONE = 0,
    CP_QUESTION_AMBIGUOUS_LOAD_MODE = 1
} CpQuestionKind;

typedef struct {
    CpQuestionKind kind;
    char requirement_id[CP_REQ_ID_CAP];
    char source_reference[CP_REQ_SOURCE_CAP];
    char source_excerpt[CP_REQ_EXCERPT_CAP];
    char subject[CP_REQ_SUBJECT_CAP];
    CpOperatingPoint point;
    char condition_name[CP_REQ_CONDITION_CAP];
    CpQuantity min;
    CpQuantity max;
    char prompt[CP_REQ_PROMPT_CAP];
} CpQuestion;

typedef struct {
    CpQuestion items[CP_REQ_MAX_QUESTIONS];
    size_t count;
    bool truncated;
} CpQuestionList;

typedef struct {
    char requirement_id[CP_REQ_ID_CAP];
    char source_reference[CP_REQ_SOURCE_CAP];
    char source_excerpt[CP_REQ_EXCERPT_CAP];
    char subject[CP_REQ_SUBJECT_CAP];
    CpOperatingPoint point;
    char condition_name[CP_REQ_CONDITION_CAP];
    CpQuantity min;
    CpQuantity max;
    CpLoadMode resolved_mode;
    char resolution_source[CP_REQ_SOURCE_CAP];
    unsigned omitted;
} CpResolutionTrace;

typedef enum {
    CP_REQ_LOAD_OK = 0,
    CP_REQ_LOAD_INVALID_ARGUMENT = 1,
    CP_REQ_LOAD_SYNTAX = 2,
    CP_REQ_LOAD_ENCODING = 3,
    CP_REQ_LOAD_LIMIT_EXCEEDED = 4,
    CP_REQ_LOAD_DUPLICATE_KEY = 5,
    CP_REQ_LOAD_UNKNOWN_FIELD = 6,
    CP_REQ_LOAD_INVALID_SCHEMA = 7,
    CP_REQ_LOAD_INVALID_VALUE = 8,
    CP_REQ_LOAD_NUMBER_PRECISION = 9,
    CP_REQ_LOAD_NUMBER_OVERFLOW = 10,
    CP_REQ_LOAD_INVALID_REQUIREMENT = 11,
    CP_REQ_LOAD_INVALID_RESOLUTION = 12,
    CP_REQ_LOAD_MISSING_INFORMATION = 13
} CpRequirementsLoadStatus;

typedef struct {
    char brief[CP_REQ_BRIEF_CAP];
    bool has_brief;
    unsigned omitted;
    CpRequirementSet requirements;
    CpResolutionTrace resolutions[CP_REQ_MAX_RESOLUTIONS];
    size_t resolution_count;
} CpRequirementsDocument;


typedef enum {
    CP_REQ_ISSUE_NONE = 0,
    CP_REQ_ISSUE_INVALID_ARGUMENT = 1,
    CP_REQ_ISSUE_MISSING_ID = 2,
    CP_REQ_ISSUE_INVALID_ID = 3,
    CP_REQ_ISSUE_DUPLICATE_ID = 4,
    CP_REQ_ISSUE_MISSING_SOURCE = 5,
    CP_REQ_ISSUE_INVALID_SOURCE = 6,
    CP_REQ_ISSUE_DUPLICATE_SOURCE = 7,
    CP_REQ_ISSUE_MISSING_SUBJECT = 8,
    CP_REQ_ISSUE_INVALID_SUBJECT = 9,
    CP_REQ_ISSUE_MISSING_MEASUREMENT = 10,
    CP_REQ_ISSUE_INVALID_MEASUREMENT = 11,
    CP_REQ_ISSUE_MISSING_LIMIT = 12,
    CP_REQ_ISSUE_UNKNOWN_UNIT = 13,
    CP_REQ_ISSUE_INCOMPATIBLE_UNIT = 14,
    CP_REQ_ISSUE_CONTRADICTORY_RANGE = 15,
    CP_REQ_ISSUE_VALUE_OVERFLOW = 16,
    CP_REQ_ISSUE_MISSING_CASE = 17,
    CP_REQ_ISSUE_DUPLICATE_CASE = 18,
    CP_REQ_ISSUE_INVALID_OPERATING_POINT = 19,
    CP_REQ_ISSUE_MISSING_CONDITION = 20,
    CP_REQ_ISSUE_DUPLICATE_CONDITION = 21,
    CP_REQ_ISSUE_INVALID_CONDITION = 22,
    CP_REQ_ISSUE_AMBIGUOUS_LOAD_MODE = 23,
    CP_REQ_ISSUE_MISSING_VERIFICATION = 24,
    CP_REQ_ISSUE_INVALID_VERIFICATION = 25,
    CP_REQ_ISSUE_DUPLICATE_VERIFICATION = 26,
    CP_REQ_ISSUE_MISSING_APPROVAL_STAGE = 27,
    CP_REQ_ISSUE_INVALID_APPROVAL_STAGE = 28,
    CP_REQ_ISSUE_TOO_MANY_ITEMS = 29,
    CP_REQ_ISSUE_LIMIT_EXCEEDED = 30,
    CP_REQ_ISSUE_UNKNOWN_REQUIREMENT = 31,
    CP_REQ_ISSUE_UNKNOWN_CASE = 32,
    CP_REQ_ISSUE_NOT_AMBIGUOUS = 33,
    CP_REQ_ISSUE_INVALID_LOAD_MODE = 34,
    CP_REQ_ISSUE_MISSING_RESOLUTION_SOURCE = 35,
    CP_REQ_ISSUE_MULTIPLE_LOAD_MODE = 36,
    CP_REQ_ISSUE_AMBIGUOUS_SOURCE = 37,
    CP_REQ_ISSUE_MISSING_MANDATORY = 38,
    CP_REQ_ISSUE_DUPLICATE_RESOLUTION = 39,
    CP_REQ_ISSUE_CONFLICTING_RESOLUTION = 40,
    CP_REQ_ISSUE_MISSING_SOURCE_REFERENCE = 41,
    CP_REQ_ISSUE_MISSING_SOURCE_EXCERPT = 42,
    CP_REQ_ISSUE_MISSING_UNIT = 43,
    CP_REQ_ISSUE_MISSING_VALUE = 44,
    CP_REQ_ISSUE_MISSING_BOUND = 45,
    CP_REQ_ISSUE_MISSING_OPERATING_POINT = 46,
    CP_REQ_ISSUE_MISSING_CONDITION_NAME = 47,
    CP_REQ_ISSUE_MISSING_CONDITION_KIND = 48,
    CP_REQ_ISSUE_MISSING_LOAD_MODE = 49,
    CP_REQ_ISSUE_MISSING_VERIFICATION_NAME = 50,
    CP_REQ_ISSUE_MISSING_VERIFICATION_KIND = 51,
    CP_REQ_ISSUE_MISSING_SCHEMA = 52,
    CP_REQ_ISSUE_MISSING_REQUIREMENTS = 53,
    CP_REQ_ISSUE_INVALID_OMISSION = 54
} CpRequirementIssue;

/* requirement_index is the position in the requirements. For a stored
 * resolution trace, detail starts with "resolution." and the index is the
 * position in the resolutions. For the document itself, detail starts with
 * "document." and the index is 0. */
typedef struct {
    CpRequirementIssue issue;
    size_t requirement_index;
    char requirement_id[CP_REQ_ID_CAP];
    char detail[CP_REQ_DETAIL_CAP];
} CpRequirementDiagnostic;

/* has_invalid and has_missing cover all diagnostics, also those that a
 * truncated list does not store. has_missing excludes ambiguous load modes. */
typedef struct {
    bool ok;
    bool truncated;
    bool has_invalid;
    bool has_missing;
    CpRequirementDiagnostic items[CP_REQ_MAX_DIAGNOSTICS];
    size_t count;
} CpRequirementReport;

const char *cp_unit_name(CpUnit unit);
bool cp_unit_parse(const char *name, CpUnit *unit);
bool cp_unit_dimension(CpUnit unit, CpDimension *dimension);
bool cp_quantity_canonical(const CpQuantity *quantity, int64_t *canonical);
bool cp_quantity_compare(const CpQuantity *left, const CpQuantity *right, int *order);
bool cp_quantity_format(const CpQuantity *quantity, char *out, size_t cap);
const char *cp_measurement_name(CpMeasurement measurement);
bool cp_measurement_parse(const char *name, CpMeasurement *measurement);
bool cp_measurement_dimension(CpMeasurement measurement,
                              CpDimension *dimension);
const char *cp_operating_point_name(CpOperatingPoint point);
const char *cp_load_mode_name(CpLoadMode mode);
void cp_requirement_init(CpRequirement *requirement);
void cp_requirement_set_init(CpRequirementSet *set);
void cp_requirement_report_init(CpRequirementReport *report);
bool cp_requirement_validate_one(const CpRequirement *requirement,
                                 CpRequirementReport *report);
bool cp_requirement_set_validate(const CpRequirementSet *set,
                                 CpRequirementReport *report);
bool cp_requirement_set_add(CpRequirementSet *set,
                            const CpRequirement *requirement,
                            CpRequirementReport *report);
bool cp_requirement_requires_stage(const CpRequirement *requirement,
                                   CpApprovalStage stage);
const char *cp_requirement_issue_name(CpRequirementIssue issue);
/* True when the issue asks for information that the document does not give.
 * False when the document gives invalid or contradictory information. */
bool cp_requirement_issue_is_missing(CpRequirementIssue issue);
void cp_requirement_result_init(CpRequirementResult *result);
bool cp_requirement_evaluate(const CpRequirement *requirement,
                             const CpMeasuredPoint *points, size_t point_count,
                             CpRequirementResult *result);
const char *cp_evidence_state_name(CpEvidenceState state);
const char *cp_evidence_reason_name(CpEvidenceReason reason);
bool cp_requirement_case_is_load_ambiguous(const CpOperatingCase *operating_case);
void cp_question_list_init(CpQuestionList *list);
/* Return false with an empty list when an ambiguous case has an omitted member
 * other than its load mode, so no question states a value of such a member. */
bool cp_requirement_questions(const CpRequirement *requirement,
                              CpQuestionList *list);
/* A case that omits its point matches no point. On rejection, requirement and
 * trace do not change. */
bool cp_requirement_resolve_load_mode(CpRequirement *requirement,
                                      CpOperatingPoint point, CpLoadMode mode,
                                      const char *resolution_source,
                                      CpRequirementReport *report,
                                      CpResolutionTrace *trace);
void cp_requirements_document_init(CpRequirementsDocument *document);
/* The schema of the input file. The report has another schema. */
#define CP_REQUIREMENTS_SCHEMA "copperline.requirements/1"
#define CP_REQUIREMENTS_REPORT_SCHEMA "copperline.requirements.v1"

CpRequirementsLoadStatus cp_requirements_load(const char *text, size_t len,
                                              CpRequirementsDocument *document);
/* Load a document and explain a rejection. When the decoded requirements or
 * traces are rejected, report holds the bounded diagnostics and its truncated
 * flag. For success and for all other failures the report has no items. */
CpRequirementsLoadStatus cp_requirements_load_report(
    const char *text, size_t len, CpRequirementsDocument *document,
    CpRequirementReport *report);
const char *cp_requirements_load_status_name(CpRequirementsLoadStatus status);

#endif
