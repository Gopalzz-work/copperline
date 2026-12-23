#ifndef COPPERLINE_REVIEW_AFFECTED_H
#define COPPERLINE_REVIEW_AFFECTED_H

#include <stdbool.h>
#include <stddef.h>
#include "json_write.h"
#include "review.h"

/* What a change of a project does to the decisions and results of its reviews.
 * See docs/review.md. This writes nothing, and it transfers no decision. */

enum { CP_AFFECTED_MAX_ENTRIES = 2048, CP_EFFECT_COUNT = 4 };

typedef enum {
    /* It applies to the files of now, and not to the changed ones. */
    CP_EFFECT_OBSOLETE = 0,
    /* It applies to both, because no input of it changes. */
    CP_EFFECT_UNCHANGED = 1,
    /* It applies to none of them. */
    CP_EFFECT_NOT_CURRENT = 2,
    /* It applies only to the changed files, for example because the change puts
     * an earlier revision back. */
    CP_EFFECT_CURRENT_AGAIN = 3
} CpEffect;

/* An item or a waiver with a decision, or a result. */
typedef struct {
    char id[CP_REVIEW_KEY_CAP];
    CpEffect effect;
    /* The number of the record, or 0 for a result. */
    unsigned sequence;
    CpDecisionAction action;
    /* A trusted person made the record. Without a proof, the record has no
     * effect, also when its digest is current. */
    bool proved;
} CpAffectedEntry;

typedef struct {
    /* The name of the file next to the project. It is empty when the directory
     * cannot be searched, or when it has too many reviews. */
    char file[CP_NAME_CAP];
    /* Why the decisions are not known, or an empty text. */
    char problem[40];
    bool design_changed;
    bool toolchain_changed;
    /* The entries of this review. omitted is the number of those that have no
     * place in the list. */
    size_t first;
    size_t count;
    size_t omitted;
    /* The decisions with each effect, also those without a place. */
    size_t decisions[CP_EFFECT_COUNT];
} CpAffectedReview;

typedef struct {
    CpAffectedReview reviews[CP_REVIEW_MAX_FILES + 1];
    size_t review_count;
    CpAffectedEntry entries[CP_AFFECTED_MAX_ENTRIES];
    size_t entry_count;
    /* It covers this list, each review file, its history and its inputs. It is
     * empty before the first calculation. */
    char digest[CP_SHA256_CAP];
} CpAffected;

/* Compare each review next to the canonical project directory with the same
 * review for the files in the canonical directory changed. source is NULL when
 * no proof is possible. A review that cannot be read gets a problem. The object
 * is too large for the stack. */
void cp_review_affected(const char *project, const char *changed,
                        const CpAuthoritySource *source, CpAffected *affected);
/* The number of the decisions with this effect in all reviews, also of those that
 * have no place in the list. */
size_t cp_review_affected_count(const CpAffected *affected, CpEffect effect);
/* Write one object for each review to the open array. */
void cp_review_affected_write(CpJsonWriter *w, const CpAffected *affected);
/* Add the sentences that a person must read, or nothing. */
void cp_review_affected_summary(const CpAffected *affected, CpText *out);

#endif
