#ifndef COPPERLINE_PREVIEW_BINDING_H
#define COPPERLINE_PREVIEW_BINDING_H

#include <stdbool.h>
#include <stddef.h>
#include "cp_limits.h"
#include "kicad_adapter.h"
#include "sha256.h"
#include "status.h"

#define CP_PREVIEW_SCHEMA "copperline.preview.v1"
#define CP_PREVIEW_FILE "preview.json"
#define CP_PREVIEW_REPORT "report.json"
#define CP_PREVIEW_PROJECT "project"

/* A preview is a directory with a staged project that KiCad can open
 * ("project"), a report for a person ("report.json") and the binding
 * ("preview.json"). The binding is written last, so a directory without it is
 * not a complete preview. The digest covers each member below. A command that
 * uses a preview computes the digests of the project, of the staged project and
 * of the report again, and reads the tool again. The baseline, the proposal, the
 * request and the state are only covered by the digest that the person gives. */
typedef struct {
    char version[CP_VERSION_CAP];
    char commit[CP_COMMIT_CAP];
    char symbols[32];
    char footprints[32];
} CpPreviewTool;

typedef struct {
    /* "edit" or "upgrade". */
    char kind[16];
    char project[CP_NAME_CAP];
    /* The digest of the files of the current project. */
    char source[CP_SHA256_CAP];
    /* The digests of the accepted baseline and of the proposed project, or
     * empty texts. */
    char baseline[CP_SHA256_CAP];
    char proposed[CP_SHA256_CAP];
    /* The request: scope, edits, decisions, target. */
    char request[CP_SHA256_CAP];
    /* The digest of the files of the staged project. */
    char output[CP_SHA256_CAP];
    /* The SHA-256 of the bytes of the report. */
    char report[CP_SHA256_CAP];
    /* "ready_for_confirmation", "needs_review" or "blocked". */
    char state[32];
    CpPreviewTool source_tool;
    CpPreviewTool target_tool;
} CpPreviewBinding;

void cp_preview_tool_set(CpPreviewTool *tool, const CpCandidate *candidate);
bool cp_preview_tool_equal(const CpPreviewTool *left,
                           const CpPreviewTool *right);
void cp_preview_digest(const CpPreviewBinding *binding,
                       char out[CP_SHA256_CAP]);
/* Write a new file to the canonical preview directory. */
bool cp_preview_store(const char *directory, const CpPreviewBinding *binding,
                      CpError *error);
/* Read the file. A file with another digest than its members is refused
 * (preview_changed). */
bool cp_preview_load(const char *directory, CpPreviewBinding *binding,
                     CpError *error);

#endif
