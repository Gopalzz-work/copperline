#ifndef COPPERLINE_BOARD_PROOF_FILES_H
#define COPPERLINE_BOARD_PROOF_FILES_H

#include <stdbool.h>
#include <stddef.h>
#include "board_proof.h"
#include "platform/platform.h"
#include "sink.h"
#include "status.h"

/* The files that KiCad reads for a proof, and their private copies. The files of
 * the user are opened for reading only. */
enum {
    CP_PROOF_MAX_COPIES = 4,
    CP_PROOF_BLOCK = 65536
};

/* The directories for the copies of one file. */
typedef struct {
    const char *paths[CP_PROOF_MAX_COPIES];
    size_t count;
} CpProofTargets;

/* Copy one file to each directory, and note its SHA-256. A sheet can be in a
 * directory of the project. Only an optional file can be missing. */
bool cp_proof_file_copy(CpProofFiles *files, const char *name, bool optional,
                        const CpProofTargets *to, CpError *error);
/* Note a file that the caller read. */
bool cp_proof_file_note(CpProofFiles *files, const char *name, const char *data,
                        size_t len, CpError *error);
/* True if the project has this file. */
bool cp_proof_file_exists(const CpProofFiles *files, const char *name);
/* Read all files again. False with an error if one of them changed. */
bool cp_proof_files_same(CpProofFiles *files, CpError *error);
/* Note the file that causes an error. */
void cp_proof_file_refuse(CpProofFiles *files, const char *name);

/* The copies are in another directory, so each ${KIPRJMOD} in the table of the
 * footprint libraries becomes the directory of the project. False with an error
 * for a table that cannot be read or that names another table. */
bool cp_proof_table_write(const char *text, size_t len, const char *root,
                          CpSink *sink, CpError *error);

/* A new file in a private directory, which the sink fills. The object must not
 * move while the file is open. */
typedef struct {
    CpPlatformFile file;
    CpSink sink;
    char block[CP_PROOF_BLOCK];
} CpProofOutput;

bool cp_proof_output_open(CpProofOutput *out, const char *directory,
                          const char *name, CpError *error);
bool cp_proof_output_close(CpProofOutput *out, CpError *error);

#endif
