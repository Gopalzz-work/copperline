#ifndef COPPERLINE_TX_FILES_H
#define COPPERLINE_TX_FILES_H

#include <stdbool.h>
#include <stddef.h>
#include "platform/platform.h"
#include "sha256.h"

/* The file steps of a transaction. Each step starts at a pinned directory and
 * follows no link. */

/* The directory of one file and its name there. dir can point to own, so do not
 * copy an open object. */
typedef struct {
    CpDirRef own;
    const CpDirRef *dir;
    char name[CP_NAME_CAP];
} CpTxSpot;

typedef enum {
    CP_TX_SPOT_OK = 0,
    /* A directory of the path does not exist. */
    CP_TX_SPOT_ABSENT = 1,
    /* An entry of the path is not a real directory, or the name is not good. */
    CP_TX_SPOT_REFUSED = 2
} CpTxSpotResult;

typedef enum {
    CP_TX_FILE_ABSENT = 0,
    CP_TX_FILE_SAME = 1,
    /* Other bytes, or an entry that is not a readable regular file. */
    CP_TX_FILE_OTHER = 2
} CpTxFileState;

/* Walk to the directory of the relative path. With make, a missing directory is
 * made. The caller closes the spot after each result. */
CpTxSpotResult cp_tx_spot_open(const CpDirRef *root, const char *path,
                               bool make, CpTxSpot *spot);
bool cp_tx_spot_close(CpTxSpot *spot);
/* Make a directory with the permission bits of its parent. An existing real
 * directory is a success. */
bool cp_tx_dir_make(const CpDirRef *parent, const char *name);
CpTxFileState cp_tx_file_state(const CpDirRef *dir, const char *name,
                               const char *hash);
/* CP_TX_FILE_SAME: hash gets the hash of the file. It is empty for each other
 * result. */
CpTxFileState cp_tx_file_read(const CpDirRef *dir, const char *name,
                              char hash[CP_SHA256_CAP]);
/* Copy one file to a new name, and flush it. The bytes that were written must
 * have the hash. mode is NULL, or the file that gives the permission bits. */
bool cp_tx_file_copy(const CpTxSpot *from, const CpDirRef *to,
                     const char *to_name, const char *hash,
                     const CpTxSpot *mode);
/* Write a new file and flush it. */
bool cp_tx_file_put(const CpDirRef *dir, const char *name, const char *text,
                    size_t length);

#endif
