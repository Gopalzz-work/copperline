#ifndef COPPERLINE_PREVIEW_FILES_H
#define COPPERLINE_PREVIEW_FILES_H

#include <stdbool.h>
#include <stddef.h>
#include "cp_limits.h"
#include "sha256.h"
#include "sink.h"
#include "status.h"

/* The directory of a preview. Its first file says that Copperline made it. A
 * new preview replaces an earlier one only at the default place, and only if
 * this file is there, nobody changed the staged project, and no KiCad editor
 * has it open. */
#define CP_PREVIEW_MARKER "README.txt"

typedef struct {
    /* The canonical project directory. */
    const char *project;
    /* The directory that the user named, or NULL for the default place:
     * "<project><suffix>". */
    const char *given;
    const char *suffix;
} CpPreviewPlace;

/* The path of the preview. The directory does not have to exist. */
bool cp_preview_path(const CpPreviewPlace *place, char out[CP_PATH_CAP],
                     CpError *error);
/* Make the empty directory with its first file. path becomes canonical. */
bool cp_preview_create(const CpPreviewPlace *place, char path[CP_PATH_CAP],
                       CpError *error);
/* Remove a directory that cp_preview_create made in this run. */
bool cp_preview_discard(const char *path, CpError *error);

/* Write one file below the canonical root. An existing file is replaced. The
 * directories of the name are made. */
bool cp_preview_put(const char *root, const char *name, const char *text,
                    size_t length, CpError *error);
bool cp_preview_take(const char *root, const char *name, CpError *error);
/* Remove the lock files of an editor from the staged project. */
bool cp_preview_unlock(const char *root, CpError *error);

/* Write a report of any length and find its hash. */
typedef bool (*CpPreviewWrite)(const void *context, CpSink *sink);
bool cp_preview_report(const char *directory, CpPreviewWrite write,
                       const void *context, char hash[CP_SHA256_CAP],
                       CpError *error);

#endif
