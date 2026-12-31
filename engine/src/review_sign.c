#include "review_sign.h"
#include "authority_ssh.h"

const CpAuthoritySource *cp_review_authority(void)
{
    /* The engine has one thread. */
    static CpAuthoritySsh state; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    static CpAuthoritySource source; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    source = cp_authority_ssh_source(&state);
    return &source;
}

bool cp_review_person_ok(const char *name)
{
    return (bool)(name != NULL && cp_authority_ssh_name_ok(name));
}

bool cp_review_sign(const char *record, const char *key, const char *hash,
                    CpError *error)
{
    return cp_authority_ssh_sign(record, key, hash, error);
}
