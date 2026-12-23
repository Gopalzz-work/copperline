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
#define CP_DECISION_SUFFIX ".decisions"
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

/* An input with its hash at an earlier time, for example the time of the
 * evidence. */
typedef struct {
    size_t input;
    char hash[CP_SHA256_CAP];
} CpReviewUse;

/* A file, or a directory with files. */
typedef struct {
    char id[CP_REVIEW_ID_CAP];
    char kind[16];
    char path[CP_SHEET_FILE_CAP];
    char hash[CP_SHA256_CAP];
    /* The earlier inputs that this file was made from, for example the design of
     * a bill of materials. */
    CpReviewUse uses[CP_REVIEW_MAX_USES];
    size_t use_count;
    /* The file is not the report of a complete check that passed, and the kind
     * says that it is one. */
    bool failed;
} CpReviewInput;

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
    /* There is a second result, which has no place in the row. */
    bool duplicate;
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
    /* The rows and the inputs that block the approval. */
    size_t blocking;
    size_t blocking_inputs;
    /* Each item is approved, no row and no input blocks, and the history is
     * complete. */
    bool approved;
    CpError error;
} CpReview;

/* Read the review file and all its inputs, calculate the rows and digests, and
 * apply the history. This writes nothing. The object is too large for the
 * stack. */
bool cp_review_read(const char *path, const CpAuthoritySource *source,
                    CpReview *review);
/* The same review for other project files, for example the staged project of a
 * preview: design is the canonical directory that gives the digests of the
 * inputs "design" and "toolchain". All other files are those of the review. */
bool cp_review_read_with(const char *path, const char *design,
                         const CpAuthoritySource *source, CpReview *review);
bool cp_review_report(const CpReview *review, CpSink *sink);

/* True if the row blocks the schematic approval. */
bool cp_review_row_blocks(const CpReviewRow *row);
/* Why an input blocks the approval: "check_not_passed", or "made_from_changed" if
 * the file was made from another revision of one of its inputs. NULL if it does
 * not block. A person cannot waive this: the file must be made again. */
const char *cp_review_input_problem(const CpReview *review, size_t input);
bool cp_review_input_blocks(const CpReview *review, size_t input);
size_t cp_review_find_item(const CpReview *review, const char *id);
size_t cp_review_find_row(const CpReview *review, const char *key);

enum { CP_REVIEW_MAX_FILES = 16 };

/* A review file next to a project. problem is empty when the file names this
 * project. Else it is "unreadable_review", "invalid_review" or "invalid_path", so
 * the file can be for each project. The path then has a "?" for each character
 * that Copperline cannot use. */
typedef struct {
    char path[CP_PATH_CAP];
    char problem[40];
    /* The file has a problem and a history, so an old approval could apply after a
     * repair. */
    bool can_return;
} CpReviewFound;

/* Find each review file next to the canonical project directory that names this
 * project, then each one with a problem and a history, and then the other ones with
 * a problem while the list has a place. After a failure the list has
 * the files that were found, and it is not complete. */
bool cp_review_find(const char *project,
                    CpReviewFound files[CP_REVIEW_MAX_FILES], size_t *count,
                    CpError *error);

typedef struct {
    /* The records in the history before the reopening. */
    size_t earlier;
    /* The new records. There is none when each decision was open already. */
    size_t added;
} CpReviewReopening;

/* True when the history can be read and has places for the reopening of each
 * decision. This writes nothing. */
bool cp_review_can_reopen(const char *file, CpError *error);
/* Add a reopening of each item and waiver with a decision. A review without a
 * decision gets no record. */
bool cp_review_reopen_all(const char *file, const char *reason,
                          CpReviewReopening *result, CpError *error);

#endif
