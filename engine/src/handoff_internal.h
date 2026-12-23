#ifndef COPPERLINE_HANDOFF_INTERNAL_H
#define COPPERLINE_HANDOFF_INTERNAL_H

#include "handoff.h"
#include "review_internal.h"

/* The steps of a handoff. See docs/handoff.md. */

/* Forget the result of an earlier run. */
void cp_handoff_start(CpHandoff *h, bool generate);
bool cp_handoff_refuse(CpHandoff *h, CpStatus status, const char *reason,
                       const char *message, const char *recovery);
void cp_handoff_problem(CpHandoff *h, const char *reason, const char *subject);

/* The index of the file, or files->count. */
size_t cp_handoff_find(const CpHandoffFiles *files, const char *path);
bool cp_handoff_add(CpHandoff *h, CpHandoffFiles *files, const char *path,
                    const char *role, const char *id, const char *hash);
/* True for the name of a file that Copperline writes, in capital or small
 * letters. */
bool cp_handoff_is_derived(const char *path);
/* "<name>.decisions", relative to the review file. */
bool cp_handoff_decisions(const CpReview *review, char out[CP_NAME_CAP]);
/* List each file that the review names, find the missing roles, and set
 * complete. */
bool cp_handoff_collect(CpHandoff *h);

/* The derived files. */
void cp_handoff_write_matrix(const CpHandoff *h, CpSink *sink);
void cp_handoff_write_page(const CpHandoff *h, CpSink *sink);
void cp_handoff_write_draft(const CpHandoff *h, CpSink *sink);
void cp_handoff_write_list(const CpHandoff *h, CpSink *sink);

/* What a package is and is not for. */
extern const char cp_handoff_scope[];

#endif
