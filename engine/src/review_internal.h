#ifndef COPPERLINE_REVIEW_INTERNAL_H
#define COPPERLINE_REVIEW_INTERNAL_H

#include "json_tree.h"
#include "json_write.h"
#include "review.h"

/* The steps of cp_review_read. See docs/review.md. */

/* The kinds of input that a handoff looks for. See docs/package.md. */
#define CP_REVIEW_KIND_BOM "bom"
#define CP_REVIEW_KIND_DRAWINGS "drawings"
#define CP_REVIEW_KIND_ASSUMPTIONS "assumptions"
#define CP_REVIEW_KIND_SIMULATION "simulation"
#define CP_REVIEW_KIND_CONSTRAINTS "constraints"
#define CP_REVIEW_KIND_TEST_POINTS "test_points"
#define CP_REVIEW_KIND_BENCH "bench_procedure"
/* The report of 'copperline check schematic', and of each other check. */
#define CP_REVIEW_KIND_SCHEMATIC "schematic_check"
#define CP_REVIEW_KIND_CHECK "check"

enum {
    CP_REVIEW_MAX_BYTES = CP_JSON_TREE_MAX_BYTES,
    CP_REVIEW_MAX_CHECK_BYTES = 4194304,
    /* The inputs that always exist, in this order. */
    CP_REVIEW_IN_REQUIREMENTS = 0,
    CP_REVIEW_IN_DESIGN = 1,
    CP_REVIEW_IN_TOOLCHAIN = 2,
    CP_REVIEW_IN_COUNT = 3,
    CP_REVIEW_LIMITS_CAP = 96
};

/* The members of a review file that are not in CpReview. A result uses the
 * members of a row that come from the file, and original is its outcome. */
typedef struct {
    char project[CP_NAME_CAP];
    CpReviewRow results[CP_REVIEW_MAX_ROWS];
    size_t result_count;
} CpReviewFile;

/* Set an input error. name is NULL, or the thing that the message is about. */
bool cp_review_refuse(CpError *error, const char *reason, const char *message,
                      const char *name);

/* Read the text of a review file. This opens no other file. */
bool cp_review_parse(const char *text, size_t length, CpReview *review,
                     CpReviewFile *file, CpError *error);
/* True for the name of a directory next to the review file. */
bool cp_review_project_name_ok(const char *name);
/* Read only the name of the project, or an empty text when there is none. The
 * other members are not checked. False for text that is not valid JSON. */
bool cp_review_parse_project(const char *text, size_t length,
                             char out[CP_NAME_CAP]);

/* True for a kind whose file is the report of a check of Copperline. */
bool cp_review_is_check_kind(const char *kind);
/* True for the report of a complete check that passed. */
bool cp_review_check_passed(const char *kind, const char *text, size_t length);
/* True for the 'drawings.json' of complete review drawings without an error. */
bool cp_review_drawings_passed(const char *text, size_t length);
/* A name that ends with '.json', in capital letters or not. */
bool cp_review_is_json_name(const char *name);
/* False for a report of 'copperline simulate' without a result, and for a file
 * with the name of such a report and other content. */
bool cp_review_simulation_passed(const char *name, const char *text,
                                 size_t length);

/* The canonical path of a file of the review. missing is set, and there is no
 * error, when nothing has this name. */
bool cp_review_resolve(const CpReview *review, const char *path,
                       char out[CP_PATH_CAP], bool *missing, CpError *error);

/* Make each row with its state from the evidence and its digest. */
bool cp_review_make_rows(CpReview *review, const CpReviewFile *file);
/* The limits of a requirement, for example "4.75..5.25 V". */
bool cp_review_limits_text(const CpRequirement *requirement,
                           char out[CP_REVIEW_LIMITS_CAP]);
bool cp_review_row_uses(const CpReviewRow *row, size_t input);
/* True when the input has another hash than this result recorded. */
bool cp_review_use_is_stale(const CpReview *review, const CpReviewUse *use);

/* True when the result is for other conditions, or a claim is for other limits. */
bool cp_review_requirement_is_stale(const CpReviewRow *row);

/* True when a result recorded another hash for this input. */
bool cp_review_input_changed(const CpReview *review, size_t input);

/* Add the last item, and calculate the manifest and the digest of each item. */
void cp_review_make_digests(CpReview *review);
/* Apply the history to the rows and items. */
void cp_review_apply(CpReview *review);
/* Why this waiver does not apply to the row, or NULL when it applies. */
const char *cp_review_waiver_problem(const CpReview *review,
                                     const CpReviewRow *row,
                                     const CpDecisionEntry *entry);
/* A waiver can have a date only if the digest of the row covers everything that
 * the waiver is about. It is for this revision only when there is no result, when
 * there are two results, or when the evidence is for other conditions. An open
 * question of the requirement can hide each of these, so the reason of the row is
 * not enough. */
bool cp_review_waiver_date_ok(const CpReviewRow *row, const char *expires);
/* True when the digest of the item has this row. The last item has each row. */
bool cp_review_item_has_row(const CpReview *review, size_t item, size_t row);
/* True when a mandatory requirement has a method for the schematic stage. */
bool cp_review_has_gate(const CpReview *review);
/* One sentence about the authority of this revision. */
void cp_review_summary(const CpReview *review, char out[CP_SUMMARY_CAP]);
/* A command that helps now, or an empty text. */
enum { CP_REVIEW_COMMAND_CAP = CP_PATH_CAP * 4 + 64 };
void cp_review_next_command(const CpReview *review,
                            char out[CP_REVIEW_COMMAND_CAP]);
const char *cp_review_item_state_name(CpReviewItemState state);
/* The member "error": the error, or null. */
void cp_review_write_error(CpJsonWriter *w, const CpError *error);

#endif
