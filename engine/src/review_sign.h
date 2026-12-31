#ifndef COPPERLINE_REVIEW_SIGN_H
#define COPPERLINE_REVIEW_SIGN_H

#include <stdbool.h>
#include "decision.h"
#include "status.h"

/* The only place where the proof of a person joins the review. See "Authority"
 * in docs/review.md. */

/* The source that proves the records. */
const CpAuthoritySource *cp_review_authority(void);

/* True for a name that can have a proof. */
bool cp_review_person_ok(const char *name);

/* Sign the record at this canonical path with the key of a person. The caller
 * showed the record with this hash first. The function asks for the password of
 * the key, and refuses other bytes. */
bool cp_review_sign(const char *record, const char *key, const char *hash,
                    CpError *error);

#endif
