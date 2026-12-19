#ifndef COPPERLINE_REQUIREMENTS_INTERNAL_H
#define COPPERLINE_REQUIREMENTS_INTERNAL_H

#include "requirements.h"

/* Internal helpers shared by requirement validation and trace units. */
bool cp_requirement_source_matches_condition(const char *reference,
                                             const char *condition_name);
size_t cp_requirement_source_match_count(const CpRequirement *requirement,
                                         const char *condition_name);
size_t cp_requirement_case_mode_count(const CpOperatingCase *operating_case);

#endif
