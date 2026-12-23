#ifndef COPPERLINE_DECISION_H
#define COPPERLINE_DECISION_H

#include <stdbool.h>
#include <stddef.h>
#include "cp_limits.h"
#include "sha256.h"
#include "status.h"

/* The history of the decisions about one review file. See docs/review.md. A
 * record never changes and is never removed. */
#define CP_DECISION_SCHEMA "copperline.decision.v1"

enum {
    CP_DECISION_MAX = 999,
    CP_DECISION_TARGETS = 64,
    CP_DECISION_ID_CAP = 160,
    CP_DECISION_TEXT_CAP = 512,
    CP_DECISION_PERSON_CAP = 128,
    CP_DECISION_DATE_CAP = 11,
    CP_DECISION_BYTES = 65536
};

typedef enum {
    CP_DECISION_APPROVE = 0,
    CP_DECISION_REJECT = 1,
    CP_DECISION_WAIVE = 2,
    CP_DECISION_REOPEN = 3
} CpDecisionAction;

/* An item or a row with the digest that the person saw. */
typedef struct {
    char id[CP_DECISION_ID_CAP];
    char digest[CP_SHA256_CAP];
} CpDecisionTarget;

/* The result that a waiver accepts. It stays as it was. */
typedef struct {
    char state[24];
    char reason[48];
    char expected[96];
    char measured[96];
} CpDecisionOriginal;

typedef struct {
    unsigned sequence;
    /* The SHA-256 of the bytes of the record before this one, or empty. */
    char previous[CP_SHA256_CAP];
    char review[CP_NAME_CAP];
    CpDecisionAction action;
    char manifest[CP_SHA256_CAP];
    CpDecisionTarget targets[CP_DECISION_TARGETS];
    size_t target_count;
    CpDecisionOriginal original;
    /* The name in the record. It is a claim. The proof is in CpAuthority. */
    char reviewer[CP_DECISION_PERSON_CAP];
    char date[CP_DECISION_DATE_CAP];
    char reason[CP_DECISION_TEXT_CAP];
    char risk[CP_DECISION_TEXT_CAP];
    /* A date, "revision", or empty. */
    char expires[CP_DECISION_DATE_CAP];
} CpDecision;

/* The answer to the question if a trusted person made exactly this record. */
typedef struct {
    bool proved;
    /* The trusted name and the key that made the proof. */
    char person[CP_DECISION_PERSON_CAP];
    char key[CP_NAME_CAP];
    /* Why there is no proof, for example "no_proof". Empty if proved. */
    char reason[40];
} CpAuthority;

/* path is the canonical path of the record file. bytes are its content. The
 * function never returns a proof after a failure. */
typedef void (*CpAuthorityCheck)(void *context, const char *path,
                                 const char *bytes, size_t length,
                                 CpAuthority *authority);

typedef struct {
    CpAuthorityCheck check;
    void *context;
} CpAuthoritySource;

typedef struct {
    CpDecision decision;
    CpAuthority authority;
    /* The SHA-256 of the bytes of the record. */
    char hash[CP_SHA256_CAP];
} CpDecisionEntry;

typedef struct {
    CpDecisionEntry entries[CP_DECISION_MAX];
    size_t count;
    /* The history has a gap, a changed record or an unknown file. Nothing is
     * then approved or waived. problem names the first file. */
    bool damaged;
    char problem[CP_NAME_CAP];
} CpDecisionLog;

const char *cp_decision_action_name(CpDecisionAction action);

/* "<name>.decisions" for the canonical path of "<name>.review.json". */
bool cp_decision_directory(const char *review, char out[CP_PATH_CAP]);

/* Read and check one record. Unknown, repeated and missing members, and a
 * record that the rules for its action do not permit, are refused. */
bool cp_decision_parse(const char *text, size_t length, CpDecision *decision,
                       CpError *error);
/* Write the exact bytes of a record. The same record gives the same bytes. */
bool cp_decision_write(const CpDecision *decision, char *out, size_t cap,
                       size_t *length, CpError *error);

/* Read the complete history. A missing directory is an empty history. A damaged
 * history is not an error: the function returns true and sets damaged. source
 * is NULL when no proof is possible. Then no record is proved. */
bool cp_decision_log_read(const char *directory,
                          const CpAuthoritySource *source, CpDecisionLog *log,
                          CpError *error);
/* Add the record as the next number. sequence and previous are set here. An
 * existing file is never replaced, and a damaged history is refused. file gets
 * the canonical path. */
bool cp_decision_log_add(const char *directory, CpDecision *decision,
                         char file[CP_PATH_CAP], CpError *error);

/* today is YYYY-MM-DD in UTC. */
bool cp_decision_today(char out[CP_DECISION_DATE_CAP]);
bool cp_decision_date_ok(const char *text);
/* True if the waiver is over: today is after its date, or it is for another
 * manifest. */
bool cp_decision_expired(const CpDecision *decision, const char *manifest,
                         const char *today);

/* The last record that has an effect on the target, or NULL. An approval or a
 * waiver without a proof has no effect. A damaged log gives NULL. */
const CpDecisionEntry *cp_decision_last(const CpDecisionLog *log,
                                        const char *id);

#endif
