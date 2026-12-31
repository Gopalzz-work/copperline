#ifndef COPPERLINE_HANDOFF_INTERNAL_H
#define COPPERLINE_HANDOFF_INTERNAL_H

#include "handoff.h"
#include "review_internal.h"

/* The steps of a handoff. See docs/package.md. */

/* Forget the result of an earlier run. */
void cp_handoff_start(CpHandoff *h, bool generate);
bool cp_handoff_refuse(CpHandoff *h, CpStatus status, const char *reason,
                       const char *message, const char *recovery);
void cp_handoff_problem(CpHandoff *h, const char *reason, const char *subject);

/* The index of the file, or files->count. */
size_t cp_handoff_find(const CpHandoffFiles *files, const char *path);
bool cp_handoff_add(CpHandoff *h, CpHandoffFiles *files, const char *path,
                    const char *role, const char *id, const char *hash);
/* True if the text starts with this word, in capital or small letters. The place
 * after it is in end. */
bool cp_handoff_starts_as(const char *text, const char *word, size_t *end);
/* True for the name of a file that Copperline writes, in capital or small
 * letters. */
bool cp_handoff_is_derived(const char *path);
/* True for a relative path that Linux, macOS and Windows can have. */
bool cp_handoff_name_ok(const char *path);
/* True if a system that does not see capital letters gives this path and a
 * different one in the list the same file. */
bool cp_handoff_name_clashes(const CpHandoffFiles *files, const char *path);
/* "<name>.decisions", relative to the review file. */
bool cp_handoff_decisions(const CpReview *review, char out[CP_NAME_CAP]);
/* List each file that the review names, find the missing roles, and set
 * complete. */
bool cp_handoff_collect(CpHandoff *h);

/* The derived files. Their content comes from the result of the review and from
 * mark. The decisions are in them only if the mark is "approved", so the bytes of
 * a draft do not depend on the list of approvers of this computer. */
/* Make each one in h->text, with the size and digest of the earlier ones, and
 * give it to take. */
typedef bool (*CpHandoffTake)(CpHandoff *h, const char *name, size_t length,
                              const char *hash);
bool cp_handoff_derive_all(CpHandoff *h, CpHandoffTake take);
void cp_handoff_write_matrix(const CpHandoff *h, CpSink *sink);
void cp_handoff_write_page(const CpHandoff *h, CpSink *sink);
void cp_handoff_write_draft(const CpHandoff *h, CpSink *sink);
void cp_handoff_write_list(const CpHandoff *h, CpSink *sink);

/* A package has the mark "approved" only if a person approved each item. */
const char *cp_handoff_decision_state(const CpHandoff *h);

/* What a package is and is not for. */
extern const char cp_handoff_scope[];

#endif
