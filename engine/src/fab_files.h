#ifndef COPPERLINE_FAB_FILES_H
#define COPPERLINE_FAB_FILES_H

#include "cp_limits.h"
#include "fab_result.h"
#include "gerber_read.h"
#include "sha256.h"

enum {
    CP_FAB_MAX_FILES = 128,
    CP_FAB_MAX_LAYERS = 64,
    /* The largest file that a check reads. A larger file gets only a hash. */
    CP_FAB_TEXT_BYTES = 67108864
};

typedef enum {
    CP_FAB_ROLE_UNKNOWN = 0,
    CP_FAB_ROLE_COPPER,
    CP_FAB_ROLE_MASK_TOP,
    CP_FAB_ROLE_MASK_BOTTOM,
    CP_FAB_ROLE_PASTE_TOP,
    CP_FAB_ROLE_PASTE_BOTTOM,
    CP_FAB_ROLE_SILK_TOP,
    CP_FAB_ROLE_SILK_BOTTOM,
    CP_FAB_ROLE_PROFILE,
    CP_FAB_ROLE_DRAWING,
    CP_FAB_ROLE_DRILL,
    CP_FAB_ROLE_JOB,
    CP_FAB_ROLE_PLACEMENT,
    CP_FAB_ROLE_BOM,
    CP_FAB_ROLE_NETLIST,
    CP_FAB_ROLE_STEP,
    CP_FAB_ROLE_ASSEMBLY,
    CP_FAB_ROLE_PICTURE,
    CP_FAB_ROLE_RECORD,
    CP_FAB_ROLE_COUNT
} CpFabRole;

/* One file. function, project and coordinates are its X2 attributes. layer is
 * the number of a copper layer, and is 0 for another file. */
typedef struct {
    char name[CP_NAME_CAP];
    char sha256[CP_SHA256_CAP];
    char function[CP_GERBER_FUNCTION_CAP];
    char project[CP_GERBER_PROJECT_CAP];
    char coordinates[CP_GERBER_FUNCTION_CAP];
    uint64_t bytes;
    CpFabRole role;
    uint16_t layer;
    /* A check could not use the file. */
    bool unreadable;
} CpFabFile;

typedef struct {
    char directory[CP_PATH_CAP];
    char names[CP_FAB_MAX_FILES][CP_NAME_CAP];
    CpFabFile files[CP_FAB_MAX_FILES];
    size_t count;
} CpFabFiles;

const char *cp_fab_role_name(CpFabRole role);
/* List the directory and find the function and the hash of each file. Return
 * false when the directory cannot be listed. buffer has CP_FAB_TEXT_BYTES. */
bool cp_fab_files_scan(CpFabFiles *files, const char *directory, char *buffer,
                       CpFabResults *results);
/* The first file with this role from the position start, or
 * CP_FAB_MAX_FILES. */
size_t cp_fab_file_find(const CpFabFiles *files, CpFabRole role, size_t start);
size_t cp_fab_file_layer(const CpFabFiles *files, uint32_t layer);
size_t cp_fab_file_named(const CpFabFiles *files, const char *name);
/* Read one complete file to the buffer. Return false for a file that is
 * larger than CP_FAB_TEXT_BYTES or that cannot be read. */
bool cp_fab_file_load(const CpFabFiles *files, size_t file, char *buffer, size_t *len);
/* Record a failure for one file, in the list of the files or another check. */
void cp_fab_file_fail(CpFabResults *results, CpFabCheckId check, CpFabCode code,
                      const char *name, const char *other);
/* Record that a reader refused the file. */
void cp_fab_file_bad(CpFabResults *results, CpFabFile *file, const CpGerberError *error);
/* Compare the content of a file with the function that another file gives. */
bool cp_fab_same_function(const char *left, const char *right);

#endif
