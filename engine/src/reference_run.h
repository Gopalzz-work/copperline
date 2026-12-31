#ifndef COPPERLINE_REFERENCE_RUN_H
#define COPPERLINE_REFERENCE_RUN_H

#include <stdbool.h>
#include <stddef.h>
#include "reference_binding.h"
#include "reference_check.h"
#include "status.h"

/* The complete check: read the files, check each instance and compare an
 * earlier binding. It does not write a file. */

enum { CP_REF_MAX_PATTERNS = 8 };

typedef enum {
    CP_REF_REVIEW_NONE = 0,
    CP_REF_REVIEW_CURRENT = 1,
    CP_REF_REVIEW_STALE = 2
} CpRefReviewState;

/* reviewed_path is NULL without an earlier binding. */
typedef struct {
    const char *path;
    const char *reviewed_path;
} CpRefRequest;

/* The state is too large for the stack. The caller owns it. design_tree stays
 * parsed while tree holds each other file. has_design is false for a check of
 * one reference circuit. error applies to a check that could not run. */
typedef struct {
    CpJsonTree design_tree;
    CpJsonTree tree;
    char text[CP_JSON_TREE_MAX_BYTES + 2];
    char root[CP_PATH_CAP];
    CpPartRecord record;
    CpPartIssues issues;
    CpRefRequirements requirements;
    CpRefPattern patterns[CP_REF_MAX_PATTERNS];
    size_t pattern_count;
    bool has_design;
    CpRefDesign design;
    CpRefResult results[CP_REF_MAX_INSTANCES];
    CpRefBlockers blockers;
    CpRefBinding binding;
    CpRefBinding reviewed;
    CpRefReviewState review;
    size_t open_reviews;
    CpError error;
    CpRefError place;
} CpRefWork;

/* CP_STATUS_OK for a check without blockers, CP_STATUS_GATE with blockers. */
CpStatus cp_ref_run(const CpRefRequest *request, CpRefWork *work);

#endif
