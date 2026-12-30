#ifndef COPPERLINE_TOOLCHAIN_H
#define COPPERLINE_TOOLCHAIN_H

#include <stdbool.h>
#include <stddef.h>
#include "kicad_adapter.h"
#include "platform/platform.h"
#include "status.h"

typedef struct {
    bool present;
    char schema[48];
    char adapter[32];
    char profile_id[48];
    char build_version[CP_VERSION_CAP];
    char build_commit[CP_COMMIT_CAP];
    char symbols_fingerprint[32];
    char footprints_fingerprint[32];
} RecordedProfile;

typedef struct {
    RecordedProfile recorded;
    CpCandidate candidates[CP_MAX_CANDIDATES];
    size_t candidate_count;
    int selected_index;
    char selection_reason[32];
    bool has_explicit_cli;
    bool has_explicit_share;
    bool explicit_missing;
    char explicit_cli[CP_PATH_CAP];
    char explicit_share[CP_PATH_CAP];
    unsigned timeout_ms;
    bool limit_exceeded;
    /* A standard directory could not be read. */
    bool search_failed;
    /* Work storage for the discovery. It is too large for the stack. */
    CpDiscoveredCli found[CP_MAX_DISCOVERY];
    CpDiscoveryWork work;
} CpToolchain;

/* Parse copperline-toolchain.json. Malformed fields are invalid input (exit 2). */
bool cp_recorded_profile_parse(const char *text, size_t len,
                               RecordedProfile *profile, CpError *error);

/* Resolve and select the toolchain before opening any design file. */
bool cp_toolchain_resolve(CpToolchain *toolchain, const char *project_root,
                          CpError *error);

/* List and check each installation, and select none. */
bool cp_toolchain_list(CpToolchain *toolchain, const char *project_root,
                       CpError *error);

/* True when the search found each installation and its libraries. A valid KICAD_CLI selects its
 * installation also without that, so a command that compares or protects the
 * other installations must ask first. False sets the error. */
bool cp_toolchain_is_complete(const CpToolchain *toolchain, CpError *error);

/* The own library directory of the installation at this index of the list.
 * KICAD_SHARE replaces library_root of each candidate, but not this directory.
 * The directory can be absent. out is empty if only KICAD_SHARE names the
 * libraries of the selected installation. False if they are not known. */
bool cp_toolchain_own_library(const CpToolchain *toolchain, size_t index,
                              char out[CP_PATH_CAP]);

/* Use this installation for each selection until a call with NULL. path is the
 * path of a candidate of cp_toolchain_list. The recorded profile and KICAD_CLI
 * then have no effect on the selection, and the record stays as it is. Only the
 * upgrade command uses this, for a preview of a copy. */
void cp_toolchain_pin(const char *path);

/* One operation can resolve the toolchain more than one time. Between a call
 * with true and a call with false, each installation that a machine setting
 * excludes gets its two version calls only one time. The result shows it, but
 * the operation does not use it. The selected installation always gets them
 * again. */
void cp_toolchain_reuse(bool on);

#endif
