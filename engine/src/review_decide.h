#ifndef COPPERLINE_REVIEW_DECIDE_H
#define COPPERLINE_REVIEW_DECIDE_H

#include "review.h"

/* The commands that add a decision to the history or prepare its signature. See
 * docs/review.md. They never write to the project or to the review file. */

/* A text that the command does not have is NULL. */
typedef struct {
    const char *input;
    CpDecisionAction action;
    /* Items or rows. CP_REVIEW_ALL alone is each item, for an approval. */
    const char *targets[CP_DECISION_TARGETS];
    size_t target_count;
    /* The digest that the person saw. An approval and a waiver need it. */
    const char *manifest;
    const char *person;
    const char *reason;
    const char *risk;
    const char *expires;
} CpReviewRequest;

typedef struct {
    const char *input;
    /* The number of the record. */
    const char *number;
    const char *key;
} CpReviewSigning;

typedef enum {
    /* A rejection and a reopening remove authority only. */
    CP_SIGNATURE_NOT_NECESSARY = 0,
    CP_SIGNATURE_MISSING = 1,
    /* Signed, but there is no source that can check it. */
    CP_SIGNATURE_NOT_CHECKED = 2,
    CP_SIGNATURE_VALID = 3
} CpSignatureState;

/* One record of the history. file is empty when nothing was written or signed.
 * After a failure, file has a value only if the record has a signature now.
 * The object is large for a stack. */
typedef struct {
    CpDecision decision;
    char file[CP_PATH_CAP];
    CpSignatureState signature;
} CpReviewRecord;

#define CP_REVIEW_RECORD_REPORT_SCHEMA "copperline.review-record.v1"

typedef bool (*CpReviewSigner)(const char *record, const char *key,
                               const char *hash, CpError *error);

/* Read the review again, check the rules and add exactly one record. After a
 * refusal, nothing was written and the error is in review. */
bool cp_review_add(const CpReviewRequest *request,
                   const CpAuthoritySource *source, CpReview *review,
                   CpReviewRecord *record);

/* Check the record again, show it on display and call signer. The signer does
 * not run when a check fails or when the text cannot be shown. A failure after
 * the signature names the record in its message and in record. */
bool cp_review_sign_record(const CpReviewSigning *signing,
                           const CpAuthoritySource *source,
                           CpReviewSigner signer, CpSink *display,
                           CpReview *review, CpReviewRecord *record);

/* What a person must read before the signature. Each text of a file has
 * quotation marks, and its hidden characters are visible. */
void cp_review_show_record(const CpReview *review, const CpDecisionEntry *entry,
                           const char *file, CpSink *display);

/* One JSON report about the record, or about the error in review. */
bool cp_review_record_report(const CpReview *review,
                             const CpReviewRecord *record, CpSink *sink);

#endif
