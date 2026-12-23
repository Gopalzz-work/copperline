#ifndef COPPERLINE_FAB_REPORT_H
#define COPPERLINE_FAB_REPORT_H

#include "fab.h"
#include "json_write.h"

/* Write the result of cp_fab_check as copperline.fab-check.v1. Failures come
 * first, then the checks that are not complete. */
bool cp_fab_report(const CpFabWork *work, CpSink *sink);
/* Write what a profile covers as copperline.fab-profile-check.v1. */
bool cp_fab_profile_report(CpFabWork *work, CpSink *sink);
/* Each compared file is equal. */
bool cp_fab_same_ok(const CpFabSame *same);
/* Write the comparison of two exports as copperline.fab-same.v1. */
bool cp_fab_same_report(const CpFabSame *same, CpSink *sink);
/* Write the review state of each rotation record as
 * copperline.rotation-check.v1. */
bool cp_fab_rotation_report(const CpFabWork *work, CpSink *sink);
/* Write which parts of a placement file have a reviewed correction as
 * copperline.placement-export.v1. */
bool cp_fab_placement_report(const CpFabWork *work, const char *output, CpSink *sink);
/* Each record or part has a review. */
bool cp_fab_rotations_reviewed(const CpFabWork *work);
bool cp_fab_placement_reviewed(const CpFabWork *work);
/* Write an input error for one of these commands. */
bool cp_fab_error_report(const char *schema, const CpError *error, CpSink *sink);

#endif
