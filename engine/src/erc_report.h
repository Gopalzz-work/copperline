#ifndef COPPERLINE_ERC_REPORT_H
#define COPPERLINE_ERC_REPORT_H

#include <stdbool.h>
#include <stddef.h>
#include "json_pull.h"
#include "snapshot.h"
#include "status.h"

/* The JSON report of "kicad-cli sch erc --severity-all". A finding is known by
 * its rule key, severity and items. The descriptions are texts for a person:
 * they can be in any language and have no effect on a result. */
typedef struct {
    CpJsonPull pull;
    bool sheet_seen[CP_SNAP_MAX_SHEETS];
    char path[CP_INSTANCE_CAP];
} CpErcWork;

/* Add the findings to a snapshot that has the sheets of the project files. The
 * report must be for this root sheet and release, have all severities and
 * exclusions, and have each sheet instance one time. Thus a partial, stale or
 * foreign report is refused, and an empty list of findings is a statement of
 * KiCad about each sheet. */
bool cp_erc_read(const char *text, size_t length, const char *version,
                 CpSnapshot *snapshot, CpErcWork *work, CpError *error);
/* Add each setting of the rules check that is not the default of KiCad 10: the
 * severities of the rules, the map of the pin conflicts and the connection
 * grid. text is the project file. A setting can hide a finding, and the report
 * does not show all of them, so an unknown form is refused. */
bool cp_erc_settings(const char *text, size_t length, CpSnapshot *snapshot,
                     CpErcWork *work, CpError *error);
/* Convert millimetres to nanometres, with the resolution of KiCad of 100 nm.
 * Return false for a number above one kilometre. */
bool cp_erc_position(const char *number, size_t length, int64_t *out);

#endif
