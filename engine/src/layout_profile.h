#ifndef COPPERLINE_LAYOUT_PROFILE_H
#define COPPERLINE_LAYOUT_PROFILE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "layout_obligation.h"

/* The layout profile: a versioned list of default limits with cited sources.
 * profiles/layout-starter.json is the first one. Its limits have no
 * confirmation yet, so it cannot support an approval. */

enum {
    CP_PROFILE_VIEWS_EACH = 4,
    CP_PROFILE_MAX_SOURCES = 32
};

/* A document that the views cite. */
typedef struct {
    char id[CP_OBL_ID_CAP];
    char title[CP_OBL_TEXT_CAP];
} CpProfileSource;

/* What one source says about a rule. confirmed_by and confirmed_on show that a
 * person compared the limit with the printed book or the original document.
 * Both are empty before that. */
typedef struct {
    size_t source; /* The position in CpLayoutProfile.sources. */
    bool has_limit;
    CpOblLimit limit;
    char evidence[CP_OBL_TEXT_CAP];
    char statement[CP_OBL_TEXT_CAP];
    char confirmed_by[CP_OBL_PERSON_CAP];
    char confirmed_on[CP_OBL_ID_CAP];
} CpProfileView;

/* The profile keeps each view and says why it chose one. view_count is 0 for
 * a rule that the profile does not have. */
typedef struct {
    size_t view_count;
    size_t chosen;
    char reason[CP_OBL_TEXT_CAP];
    CpProfileView views[CP_PROFILE_VIEWS_EACH];
} CpProfileRule;

/* text and text_len are the bytes of the file, which an engineer adopts. The
 * caller keeps them while it uses the profile. */
typedef struct CpLayoutProfile {
    char id[CP_OBL_ID_CAP];
    char revision[CP_OBL_ID_CAP];
    CpProfileSource sources[CP_PROFILE_MAX_SOURCES];
    size_t source_count;
    CpProfileRule rules[CP_OBL_RULE_COUNT];
    size_t unconfirmed; /* Chosen limits without a confirmation. */
    uint64_t hash;      /* FNV-1a of text. It finds a change by mistake. */
    const char *text;
    size_t text_len;
} CpLayoutProfile;

/* Return the chosen view with a limit, or NULL. */
const CpProfileView *cp_profile_limit(const CpLayoutProfile *profile,
                                      CpOblRuleId rule);
/* True when an engineer adopted this profile for the project, and cp_obl_verify
 * or cp_obl_decide proved it with the bytes of the file. After that, only the
 * hash is compared, so prove it again for a release. */
bool cp_profile_adopted(const CpLayoutProfile *profile, const CpOblSet *set);

#endif
