#ifndef COPPERLINE_SESSION_H
#define COPPERLINE_SESSION_H

#include <stdbool.h>
#include <stddef.h>
#include "inspect.h"
#include "sha256.h"
#include "sheet_read.h"

/* The last project that a native operation read, for the next operation of the
 * same process. Each request reads all files again and compares each byte, so a
 * time stamp has no meaning here. Only a changed sheet is parsed again. The
 * connections between the sheets are always joined again. A session writes no
 * file. A command that writes, or that runs KiCad, must not use it. */
enum {
    CP_SESSION_TEXT_BYTES = CP_MAX_TREE_TOTAL_BYTES,
    /* A model of the project, and one of the project with an edit. */
    CP_SESSION_MODELS = 2
};

typedef struct {
    size_t start;
    size_t length;
    char sha256[CP_SHA256_CAP];
} CpSessionText;

/* files has the texts in the order of project.files. settings is the project
 * file, and profile the recorded toolchain, which is empty without one.
 * revision is the digest of the names and bytes of all of them. */
typedef struct {
    CpReadProject project;
    CpSessionText files[CP_READ_MAX_FILES];
    size_t file_count;
    char texts[CP_SESSION_TEXT_BYTES];
    size_t text_bytes;
    char settings[CP_MAX_PROJECT_BYTES + 1];
    size_t settings_bytes;
    char profile[CP_MAX_PROFILE_BYTES + 1];
    size_t profile_bytes;
    char revision[CP_SHA256_CAP];
    bool ready;
} CpSessionModel;

/* What one request did. It is not a part of a report, because two requests with
 * different work must give the same report. */
typedef struct {
    bool full;
    size_t files_compared;
    size_t files_parsed;
    size_t files_reused;
    size_t installations_checked;
    size_t installations_reused;
    unsigned long long processes;
} CpSessionWork;

typedef struct {
    CpContext context;
    CpSessionModel models[CP_SESSION_MODELS];
    /* The model with the files of the disk. */
    size_t current;
    char root[CP_PATH_CAP];
    char name[CP_NAME_CAP];
    char scratch[CP_READ_FILE_BYTES + 1];
    CpSessionWork work;
    unsigned long long processes_before;
} CpSession;

/* allowed_root is NULL, or the canonical directory that must hold the project.
 * full forgets all earlier results first, also those of the KiCad
 * installations. revision is NULL, or the revision that the caller expects. */
typedef struct {
    const char *project;
    const char *allowed_root;
    const char *revision;
    bool full;
} CpSessionRequest;

/* One sheet with another text. */
typedef struct {
    const char *file;
    const char *text;
    size_t length;
} CpSessionEdit;

/* The session of this process. It is too large for the stack. */
CpSession *cp_session(void);
void cp_session_forget(CpSession *session);
/* Select the toolchain and make the current model equal to the files. */
bool cp_session_open(CpSession *session, const CpSessionRequest *request,
                     CpSchemError *error);
/* Read the project with one edited sheet into the other model. The files on the
 * disk do not change. */
bool cp_session_edit(CpSession *session, const CpSessionEdit *edit,
                     CpSchemError *error);
/* Compare all files with the current model one more time. A result from other
 * bytes than those on the disk is late, so the caller must discard it. */
bool cp_session_confirm(CpSession *session, CpSchemError *error);
void cp_session_finish(CpSession *session);
const CpSessionModel *cp_session_model(const CpSession *session);
/* The model of the last edit. */
const CpSessionModel *cp_session_edited(const CpSession *session);
/* The index of the file in the model, or CP_SCHEM_NONE. */
int cp_session_file(const CpSessionModel *model, const char *name);

#ifdef COPPERLINE_TEST_FAULTS
/* Called between the result and the last comparison. */
void cp_test_session_hook(void (*hook)(void));
#endif

#endif
