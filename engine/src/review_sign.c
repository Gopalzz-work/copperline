#include "review_sign.h"

const CpAuthoritySource *cp_review_authority(void)
{
    return NULL;
}

bool cp_review_sign(const char *record, const char *key, CpError *error) // NOLINT(bugprone-easily-swappable-parameters)
{
    (void)record;
    (void)key;
    cp_error_set(error, CP_STATUS_ENV, "environment", "signing_not_available",
        "This version of Copperline cannot sign a decision. The record has no effect.",
        "Keep the record, and sign it with a version that can sign.");
    return false;
}
