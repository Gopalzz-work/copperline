#ifndef COPPERLINE_OUTPUT_STAGE_H
#define COPPERLINE_OUTPUT_STAGE_H

#include <stdbool.h>
#include <stddef.h>
#include "platform/platform.h"
#include "status.h"

/* A new output directory that a person never sees in part. All files go to
 * "<name>.copperline-stage" next to the destination. Then the directory gets
 * its final name in one step, and never over an existing one. After an
 * interruption the staging directory stays, and the final name does not exist. */
typedef struct {
    char parent_path[CP_PATH_CAP];
    char base[CP_NAME_CAP];
    char name[CP_NAME_CAP];
    char path[CP_PATH_CAP];
    CpDirRef parent;
    CpDirRef root;
    CpDirIdentity owned;
    bool open;
} CpOutputStage;

/* The parent of output exists and is not in the protected directory, which is
 * canonical. After success, call cp_output_close, also after a publication. */
bool cp_output_open(CpOutputStage *stage, const char *output,
                    const char *protected_root, CpError *error);
/* Write one new file, and read it back. The directories of the name are made. */
bool cp_output_put(const CpOutputStage *stage, const char *name,
                   const char *text, size_t length, CpError *error);
/* Give the directory its final name. False means that this name does not
 * exist. */
bool cp_output_publish(CpOutputStage *stage, CpError *error);
/* Remove the directory if it has no final name yet. */
bool cp_output_close(CpOutputStage *stage, CpError *error);

#endif
