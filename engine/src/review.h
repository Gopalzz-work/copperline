#ifndef COPPERLINE_REVIEW_H
#define COPPERLINE_REVIEW_H

#include <stdbool.h>
#include <stddef.h>
#include "cp_limits.h"
#include "decision.h"
#include "requirements.h"
#include "sha256.h"
#include "sink.h"
#include "status.h"

/* The requirements matrix and the open decisions of one design revision. See
 * docs/review.md. */
#define CP_REVIEW_SCHEMA "copperline.review.v1"
#define CP_REVIEW_REPORT_SCHEMA "copperline.review-report.v1"
#define CP_REVIEW_SUFFIX ".review.json"
/* The item that covers the complete manifest. */
#define CP_REVIEW_FINAL "schematic"
/* The word of the command for each item. No input and no item has this name. */
#define CP_REVIEW_ALL "all"

enum {
    CP_REVIEW_MAX_INPUTS = 128,
    CP_REVIEW_MAX_ROWS = CP_REQ_MAX_REQUIREMENTS * CP_REQ_MAX_CASES
        * CP_REQ_MAX_VERIFICATIONS,
    CP_REVIEW_MAX_ITEMS = CP_DECISION_TARGETS,
    CP_REVIEW_MAX_USES = 16,
    CP_REVIEW_ID_CAP = 64,
    CP_REVIEW_KEY_CAP = CP_DECISION_ID_CAP
};

typedef struct {
    char id[CP_REVIEW_ID_CAP];
    char kind[16];
    char path[CP_SHEET_FILE_CAP];
    char hash[CP_SHA256_CAP];
} CpReviewInput;

/* An input of a result with its hash at the time of the evidence. */
typedef struct {
    size_t input;
    char hash[CP_SHA256_CAP];
} CpReviewUse;

typedef struct {
    /* "REQUIREMENT/case/method". */
    char key[CP_REVIEW_KEY_CAP];
    size_t requirement;
    CpOperatingPoint point;
    size_t method;
    bool mandatory;
    /* Due for the schematic stage. */
    bool due;
    bool claimed;
    bool has_measured;
    CpQuantity measured;
    /* The state from the evidence. A waiver does not change it. */
    CpEvidenceState original;
    char reason[48];
    char note[CP_DECISION_TEXT_CAP];
    char tool[CP_NAME_CAP];
    /* The digest of the subject, the measurement and the conditions of the case:
     * at the time of the evidence, and now. */
    char requirement_hash[CP_SHA256_CAP];
    char requirement_current[CP_SHA256_CAP];
    /* The same with the limits. A claim is for the limits too, because
     * Copperline cannot compare it again. */
    char requirement_claim[CP_SHA256_CAP];
    char evidence[CP_SHEET_FILE_CAP];
    char evidence_hash[CP_SHA256_CAP];
    /* The hash of the evidence file now, or empty when there is no file. */
    char evidence_current[CP_SHA256_CAP];
    CpReviewUse uses[CP_REVIEW_MAX_USES];
    size_t use_count;
    char digest[CP_SHA256_CAP];
    /* original, or CP_EVIDENCE_WAIVED. */
    CpEvidenceState state;
    /* The valid waiver, or NULL. */
    const CpDecisionEntry *waiver;
} CpReviewRow;

typedef enum {
    CP_ITEM_PENDING = 0,
    CP_ITEM_APPROVED = 1,
    CP_ITEM_REJECTED = 2,
    CP_ITEM_SUPERSEDED = 3
} CpReviewItemState;

typedef struct {
    char id[CP_REVIEW_ID_CAP];
    char title[CP_DECISION_TEXT_CAP];
    char risk[CP_DECISION_TEXT_CAP];
    size_t inputs[CP_REVIEW_MAX_USES];
    size_t input_count;
    size_t after[CP_REVIEW_MAX_USES];
    size_t after_count;
    char digest[CP_SHA256_CAP];
    CpReviewItemState state;
    const CpDecisionEntry *last;
} CpReviewItem;

typedef struct {
    /* Canonical paths. */
    char file[CP_PATH_CAP];
    char root[CP_PATH_CAP];
    char project[CP_PATH_CAP];
    char name[CP_NAME_CAP];
    char file_hash[CP_SHA256_CAP];
    CpRequirementsDocument requirements;
    CpReviewInput inputs[CP_REVIEW_MAX_INPUTS];
    size_t input_count;
    CpReviewRow rows[CP_REVIEW_MAX_ROWS];
    size_t row_count;
    CpReviewItem items[CP_REVIEW_MAX_ITEMS];
    size_t item_count;
    char manifest[CP_SHA256_CAP];
    CpDecisionLog log;
    char today[CP_DECISION_DATE_CAP];
    size_t blocking;
    /* Each item is approved, no row blocks and the history is complete. */
    bool approved;
    CpError error;
} CpReview;

/* Read the review file and all its inputs, calculate the rows and digests, and
 * apply the history. This writes nothing. The object is too large for the
 * stack. */
bool cp_review_read(const char *path, const CpAuthoritySource *source,
                    CpReview *review);
bool cp_review_report(const CpReview *review, CpSink *sink);

/* True if the row blocks the schematic approval. */
bool cp_review_row_blocks(const CpReviewRow *row);
size_t cp_review_find_item(const CpReview *review, const char *id);
size_t cp_review_find_row(const CpReview *review, const char *key);

/* Find each review file next to the canonical project directory that names this
 * project. */
enum { CP_REVIEW_MAX_FILES = 16 };
bool cp_review_find(const char *project,
                    char files[CP_REVIEW_MAX_FILES][CP_PATH_CAP], size_t *count,
                    CpError *error);
/* Add a reopening of each item and waiver with a decision. A review without a
 * decision gets no record. */
bool cp_review_reopen_all(const char *file, const char *reason, CpError *error);

#endif
