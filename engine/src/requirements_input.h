#ifndef COPPERLINE_REQUIREMENTS_INPUT_H
#define COPPERLINE_REQUIREMENTS_INPUT_H

#include <stdbool.h>
#include <stddef.h>
#include "requirements_operation.h"
#include "status.h"

/* The input steps of the requirements check that the command line and the MCP
 * server share: argument validation, the bounded file read and the errors.
 * Each interface adds only its own argument syntax. */
typedef struct {
    CpRequirementsCheckResult result;
    CpRequirementEvidence evidence[CP_REQ_OP_MAX_EVIDENCE];
    char text[CP_REQ_JSON_MAX_BYTES + 1U];
    char json[CP_REQ_OP_JSON_CAP];
} CpRequirementsWork;

typedef enum {
    CP_REQ_ARG_OK = 0,
    CP_REQ_ARG_ID = 1,
    CP_REQ_ARG_POINT = 2,
    CP_REQ_ARG_VALUE = 3,
    CP_REQ_ARG_MODE = 4,
    CP_REQ_ARG_SOURCE = 5,
    CP_REQ_ARG_LIMIT = 6,
    CP_REQ_ARG_REPEATED = 7
} CpRequirementsArgument;

typedef struct {
    const char *id;
    const char *point;
    const char *value;
    const char *unit;
} CpMeasureText;

typedef struct {
    const char *id;
    const char *point;
    const char *mode;
    const char *source;
} CpResolutionText;

/* When root is not NULL, the file must open inside this canonical directory. */
typedef struct {
    const char *root;
    const char *path;
} CpRequirementsFile;

/* Add one checked measurement to evidence, which holds
 * CP_REQ_OP_MAX_EVIDENCE items. */
CpRequirementsArgument cp_requirements_add_measure(
    const CpMeasureText *text, CpRequirementEvidence *evidence,
    CpRequirementsCheckRequest *request);
CpRequirementsArgument cp_requirements_set_resolution(
    const CpResolutionText *text, CpRequirementsCheckRequest *request);

/* Set an error result for an input that the operation did not check. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
void cp_requirements_fail(CpRequirementsCheckResult *result,
                          CpRequirementsOperationStatus status,
                          const char *reason, const char *message);

/* Read one bounded file and run the check. work->result has the result or the
 * error. The return value is the exit status. */
CpStatus cp_requirements_check_file(const CpRequirementsFile *file,
                                    CpRequirementsCheckRequest *request,
                                    CpRequirementsWork *work);

/* Parse one exact quantity value and unit into a CpQuantity value_micro.
 * Value grammar: optional '-', 1 to 13 decimal digits, optional '.' followed
 * by 1 to 6 decimal digits. Exponents, '+', spaces and precision loss are
 * rejected. The scaled value must fit int64_t. On failure out is zeroed. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
bool cp_requirements_parse_quantity(const char *value, const char *unit,
                                    CpQuantity *out);

#endif
