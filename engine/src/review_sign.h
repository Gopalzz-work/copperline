#ifndef COPPERLINE_REVIEW_SIGN_H
#define COPPERLINE_REVIEW_SIGN_H

#include <stdbool.h>
#include "decision.h"
#include "status.h"

/* The only place where the proof of a person joins the review. See "Authority"
 * in docs/review.md. */

/* The source that proves the records, or NULL while there is none. Without a
 * source, no record is proved, and each revision is a draft. */
const CpAuthoritySource *cp_review_authority(void);

/* Sign the record at this canonical path with the key of a person. The caller
 * showed the record first. The function must ask for the password of the key. */
bool cp_review_sign(const char *record, const char *key, CpError *error);

#endif
