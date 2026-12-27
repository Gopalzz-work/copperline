#ifndef COPPERLINE_PROJECT_FILES_H
#define COPPERLINE_PROJECT_FILES_H

#include <stdbool.h>
#include <stddef.h>
#include "cp_limits.h"
#include "inspect.h"
#include "sha256.h"
#include "status.h"

/* The files of a project directory with the SHA-256 of their bytes, sorted by
 * name. Files that only the KiCad window uses are not in the list: the local
 * state, the lock files, the footprint cache and the backups. The history of the
 * project (".history" of KiCad and ".git") is not in the list, and is not read.
 * All these change without a change of the design. */
typedef struct {
    char names[CP_MAX_TREE_FILES][CP_SHEET_FILE_CAP];
    char hashes[CP_MAX_TREE_FILES][CP_SHA256_CAP];
    size_t count;
    bool board_present;
    /* The first lock file of an open KiCad editor, or an empty text. */
    char lock[CP_SHEET_FILE_CAP];
    /* The SHA-256 of one line with the hash and the name for each file. */
    char digest[CP_SHA256_CAP];
} CpProjectFiles;

/* Read all files below the canonical directory. A link and each other entry
 * that is not a regular file or a directory is refused (path_escape). */
bool cp_project_files_read(const char *directory, CpProjectFiles *files,
                           CpError *error);
/* True if each sheet of the opened project is in the list. A design with a sheet
 * outside the list can change without a change of the digest. */
bool cp_project_files_have_sheets(const CpProjectFiles *files,
                                  const CpContext *context, CpError *error);
/* The index of the file, or files->count. */
size_t cp_project_files_find(const CpProjectFiles *files, const char *name);
/* True for the name of the history of a project, relative to its directory. No
 * command reads, copies or changes it. */
bool cp_project_entry_is_history(const char *name);
/* True for a file that only the KiCad window uses. */
bool cp_project_file_is_local(const char *name);
/* True for a local file, and for a record of Copperline that KiCad never reads. A
 * change of it is no change of the design. */
bool cp_project_file_is_unread(const char *name);
/* True for the lock file of an open KiCad editor, for example
 * "~board.kicad_sch.lck". */
bool cp_project_file_is_lock(const char *name);
/* The most bytes of a file with this name. A board can be larger than the others. */
size_t cp_project_file_limit(const char *name);
/* The SHA-256 of one regular file below the root. */
bool cp_project_file_hash(const char *root, const char *path,
                          char out[CP_SHA256_CAP]);

#endif
