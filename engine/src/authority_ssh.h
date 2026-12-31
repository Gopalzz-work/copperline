#ifndef COPPERLINE_AUTHORITY_SSH_H
#define COPPERLINE_AUTHORITY_SSH_H

#include <stdbool.h>
#include "decision.h"
#include "status.h"

/* An SSH signature as the proof of a person. See docs/review.md, "Authority".
 * This is one implementation of CpAuthoritySource. Only the caller that selects
 * a source includes this file, so another method can replace it.
 *
 * The proof of "<record>" is the file "<record>.sig". The reasons for a record
 * without a proof are:
 *   no_proof                 there is no "<record>.sig"
 *   signature_invalid        it is not a signature of these bytes for Copperline
 *   name_not_permitted       the list does not permit this key for the reviewer,
 *                            or the name has a character with a special meaning
 *   no_approvers             the list is missing or not readable
 *   approvers_not_protected  the current user can change the list
 *   verifier_missing         the system has no ssh-keygen
 *   verifier_failed          ssh-keygen did not give a clear answer in time */
#define CP_AUTHORITY_SSH_NAMESPACE "copperline-decision"

typedef struct {
    /* ssh-keygen reached its time limit. It does not run again, because a
     * history can have hundreds of records. */
    bool stopped;
} CpAuthoritySsh;

/* The state must live as long as the source. */
CpAuthoritySource cp_authority_ssh_source(CpAuthoritySsh *state);

/* True for a name that the list of approvers can have. */
bool cp_authority_ssh_name_ok(const char *name);

/* Let the person sign one record at the terminal, and verify the signature.
 * hash is the SHA-256 of the record that the person saw: the function refuses
 * other bytes, and it signs exactly these. key is the path of the private key.
 * An existing "<record>.sig" is never changed. */
bool cp_authority_ssh_sign(const char *record, const char *key,
                           const char *hash, CpError *error);

#ifdef COPPERLINE_TEST_FAULTS
/* Only a test program can select another list and another ssh-keygen. NULL
 * gives the paths of the system again. */
typedef struct {
    const char *approvers;
    const char *verifier;
    bool (*is_protected)(const char *path);
    unsigned timeout_ms;
    unsigned terminal_timeout_ms;
} CpAuthoritySshTest;
void cp_authority_ssh_test(const CpAuthoritySshTest *test);
/* Each reason for which there is no signature, or NULL after the last one. */
const char *cp_authority_ssh_test_reason(size_t index, CpStatus *status);
#endif

#endif
